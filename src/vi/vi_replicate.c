#include "cpu/semantic.h"
#include "probe_capture.h"
#include "rdp/rdp_vi.h"
#include "rdram_fixtures.h"
#include "test_policy.h"

#include <string.h>

/* Does the VI replace both halves of its line buffer, or keep the old
 * lower half when replicate mode starts too early? N64brew Video Interface
 * rev 5791 (VI_CTRL, VI_TEST_ADDR, VI_STAGED_DATA and X scale errata).
 * See docs/vi-replicate.md for the address map and matched video controls.
 * We only compare stopped VI state. No CPU latency or poll count is scored. */
enum {
    CTRL, ORIGIN, WIDTH, INTR, CURRENT, BURST, VSYNC, HSYNC, LEAP,
    H_VIDEO, V_VIDEO, V_BURST, X_SCALE, Y_SCALE, TEST_ADDR, DATA,
    DIAGNOSTIC = 0x3880, /* blank, TEST_MODE, KILL_WE, pixel advance 3 */
    SLOTS = 128, FRAME_WORDS = 5120, PASSES = 3,
    ACCU_vlr_frame_OFFSET = 0x10000, ACCU_vlr_frame_BYTES = FRAME_WORDS * 4,
};
ACCU_SCRATCH_CHECK(vlr_frame, FRAME_WORDS * 4, 64);
ACCU_SCRATCH_BEFORE(vlr_frame, probe_packet);

struct vlr_pass {
    uint32_t registers[TEST_ADDR], started, completed;
    uint32_t line[SLOTS];
};

struct vlr_packet {
    uint32_t magic, version, id, passes;
    struct semantic_log log;
    uint32_t saved[DATA], restored[DATA];
    uint32_t original[SLOTS], seeded[SLOTS], restored_line[SLOTS];
    struct vlr_pass pass[PASSES];
    uint32_t owned, complete;
};
_Static_assert(sizeof(struct vlr_packet) <= ACCU_probe_packet_BYTES, "VLR1 packet");
#define VLR ((struct vlr_packet *)ACCU_SCRATCH(probe_packet))
static volatile uint32_t *const vi = (void *)0xa4400000;

static void read_line(uint32_t *dst)
{
    for (unsigned i = 0; i < SLOTS; ++i) {
        vi[TEST_ADDR] = i;
        dst[i] = vi[DATA];
    }
}

/* Write a complete group in order. The fourth access commits the
 * two data words and auxiliary byte even though it reads back zero. */
static void write_line(const uint32_t *src)
{
    for (unsigned i = 0; i < SLOTS; ++i) {
        vi[TEST_ADDR] = i;
        vi[DATA] = src[i];
    }
}

enum { RELEASED, REGISTERS, BUFFER };

static void restore(void)
{
    if (!VLR->owned) return;
    accu_vi_stop_scanout();
    if (VLR->owned == BUFFER) {
        vi[CTRL] = DIAGNOSTIC;
        write_line(VLR->original);
        read_line(VLR->restored_line);
    }
    vi[CTRL] = 0;
    for (unsigned i = 1; i < DATA; ++i)
        if (i != CURRENT) vi[i] = VLR->saved[i];
    vi[CURRENT] = 0;
    vi[CTRL] = VLR->saved[CTRL];
    for (unsigned i = 0; i < DATA; ++i) VLR->restored[i] = vi[i];
    VLR->owned = RELEASED;
}

static uint32_t tag(unsigned i)
{
    if (i % 4 == 3) return 0;
    if (i % 4 == 2) return 0x40 + i / 4;
    return 0xa5005a00u | (i << 16) | i;
}

/* Distinct words throughout the visible line and the fetch padding.
 * Set both halfword low bits so CPU stores also define hidden bits. */
static uint32_t source(unsigned pass, unsigned word)
{
    return 0x40010001u | (pass << 28) | (word << 1);
}

static bool wait_field(void)
{
    const uint32_t start = TICKS_READ();
    unsigned previous = vi[CURRENT] & 0x3fe;
    do {
        const unsigned line = vi[CURRENT] & 0x3fe;
        if (previous >= 510 && line < 16) return true;
        previous = line;
    } while (TICKS_READ() - start < TICKS_FROM_MS(40));
    return false;
}

/* Each quarter of the port holds 16 source words. KEEP compares
 * every slot with the preceding independently graded snapshot. */
enum { KEEP = 0xffff };
struct scanout {
    uint16_t control, start, span, pitch, dx, dy;
    uint16_t first_word[4];
};

static void grade_line(unsigned pass, const struct scanout *setup)
{
    const uint32_t *previous = pass ? VLR->pass[pass - 1].line : VLR->seeded;
    for (unsigned i = 0; i < SLOTS; ++i) {
        const unsigned base = setup->first_word[i / 32];
        uint32_t expected;
        if (base == KEEP) {
            expected = previous[i];
        } else if (i % 4 < 2) {
            const unsigned word = base + (i % 32) / 4 * 2 + i % 4;
            expected = source(pass, word);
        } else {
            expected = i % 4 == 2 ? 0xff : 0;
        }
        semantic_check(&VLR->log, pass, i, VLR->pass[pass].line[i], expected);
    }
}

static bool scan(unsigned pass, const struct scanout *setup)
{
    struct vlr_pass *p = &VLR->pass[pass];
    const uint32_t mode[] = {
        setup->control, PhysicalAddr(ACCU_SCRATCH(vlr_frame)), setup->pitch, 1023, 0,
        0x03e52239, 525, 3093, 0x0c150c15,
        (setup->start << 16) | (setup->start + setup->span),
        0x002501ff, 0x000e0204, setup->dx, setup->dy,
    };
    volatile uint32_t *frame = UncachedAddr(ACCU_SCRATCH(vlr_frame));
    for (unsigned i = 0; i < FRAME_WORDS; ++i) frame[i] = source(pass, i);

    /* The shared launcher crosses a field with empty windows first.
     * Wait through the active interval and stop in vertical blank. */
    vi[CTRL] = 0;
    for (unsigned i = 1; i < TEST_ADDR; ++i)
        if (i != CURRENT && i != H_VIDEO && i != V_VIDEO) vi[i] = mode[i];
    p->started = accu_vi_start_scanout(mode[CTRL], mode[H_VIDEO], mode[V_VIDEO]);
    if (p->started) p->completed = wait_field();
    for (unsigned i = 0; i < TEST_ADDR; ++i) p->registers[i] = vi[i];
    accu_vi_stop_scanout();
    vi[CTRL] = DIAGNOSTIC;
    read_line(p->line);

    semantic_check(&VLR->log, pass, 0x100, p->started, 1);
    semantic_check(&VLR->log, pass, 0x101, p->completed, 1);
    for (unsigned i = 0; i < TEST_ADDR; ++i)
        if (i != CURRENT) semantic_check(&VLR->log, pass, 0x110 + i, p->registers[i], mode[i]);
    unsigned bad = 0;
    for (unsigned i = 0; i < FRAME_WORDS; ++i) {
        const uint32_t actual = frame[i], expected = source(pass, i);
        if (actual != expected) {
            if (!bad) semantic_check(&VLR->log, pass, 0x200 + i, actual, expected);
            ++bad;
        }
    }
    semantic_check(&VLR->log, pass, 0x102, bad, 0);
    grade_line(pass, setup);
    ++VLR->passes;
    return p->started && p->completed;
}

/* Seed both halves before any launch so the verdict is independent of
 * boot, menu and previous test state. Keep each pass's frame distinct. */
static void run(struct accu_result *r, unsigned id, const struct scanout *plan, unsigned count)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(r, ACCU_SKIP_TV_REGION);
        return;
    }
    memset(VLR, 0, sizeof *VLR);
    VLR->magic = 0x564c5231;
    VLR->version = 1;
    VLR->id = id;
    semantic_reset(&VLR->log, id);
    accu_probe_capture(id, VLR, sizeof *VLR);

    for (unsigned i = 0; i < DATA; ++i) VLR->saved[i] = vi[i];
    VLR->owned = REGISTERS;
    accu_on_cleanup(restore);
    accu_vi_stop_scanout();
    vi[CTRL] = DIAGNOSTIC;
    read_line(VLR->original);
    VLR->owned = BUFFER;
    data_cache_hit_writeback_invalidate(ACCU_SCRATCH(vlr_frame), ACCU_vlr_frame_BYTES);

    for (unsigned i = 0; i < SLOTS; ++i) VLR->seeded[i] = tag(i);
    write_line(VLR->seeded);
    read_line(VLR->seeded);
    for (unsigned i = 0; i < SLOTS; ++i)
        semantic_check(&VLR->log, 3, i, VLR->seeded[i], tag(i));

    for (unsigned pass = 0; pass < count; ++pass)
        if (!scan(pass, &plan[pass])) break;

    /* Restore both the incoming line buffer and programmed registers.
     * CURRENT advances autonomously and writing it acknowledges VI. */
    restore();
    for (unsigned i = 0; i < DATA; ++i)
        if (i != CURRENT) semantic_check(&VLR->log, 4, i, VLR->restored[i], VLR->saved[i]);
    for (unsigned i = 0; i < SLOTS; ++i)
        semantic_check(&VLR->log, 5, i, VLR->restored_line[i], VLR->original[i]);
    semantic_check(&VLR->log, 6, 0, VLR->passes, count);
    semantic_finish(r, &VLR->log);
    VLR->complete = 1;
    accu_probe_capture(id, VLR, sizeof *VLR);
}

/* Cross the H start threshold by one clock. Affected mode refreshes
 * only the upper half from the first 128 bytes. At the boundary the
 * last fetches replace both halves, in a format-dependent order. */
static void replicate16(struct accu_result *r)
{
    static const struct scanout plan[] = {
        {0x3302, 127, 608, 160, 256, 0, {KEEP, KEEP, 0, 16}},
        {0x3302, 128, 608, 160, 256, 0, {32, 48, 64, 80}},
    };
    run(r, 2708, plan, 2);
}

static void replicate32(struct accu_result *r)
{
    static const struct scanout plan[] = {
        {0x3303, 63, 608, 160, 256, 0, {KEEP, KEEP, 0, 16}},
        {0x3303, 64, 608, 160, 256, 0, {160, 176, 128, 144}},
    };
    run(r, 2709, plan, 2);
}

/* Recreate the chart, menu and replicate scanouts without depending on
 * the actual menu. The padding beyond the 160x60 image survives in the
 * second quarter even after two complete replacements of RDRAM. */
static void history(struct accu_result *r)
{
    static const struct scanout plan[] = {
        {0x3202, 108, 640, 160, 256, 256, {4800, 4800, 4784, 4784}},
        {0x3202, 108, 640, 320, 512,   0, {144, KEEP, 160, KEEP}},
        {0x3302, 108, 640, 160, 256,   0, {KEEP, KEEP, 0, 16}},
    };
    run(r, 2710, plan, 3);
}

ACCU_TEST_TABLE(accu_vi_replicate_tests) = {
    {2708, "vi.replicate.rgba16", replicate16, .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI},
    {2709, "vi.replicate.rgba32", replicate32, .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI},
    {2710, "vi.replicate.history", history, .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI},
    {0},
};
