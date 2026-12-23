#include "cpu/semantic.h"
#include "probe_capture.h"
#include "rdp/rdp_test.h"
#include "rdp/rdp_vi.h"
#include "rdram_fixtures.h"
#include "scratch_code.h"
#include "test_policy.h"
#include "vi_kill_we_layout.h"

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
    PAD = 512, /* Words before the short scanouts for AA neighbors */
    SLOTS = 128, FRAME_WORDS = 5120, PASSES = 3,
    AA_ROWS_ID = 2717,
    ACCU_vlr_frame_OFFSET = 0x10000, ACCU_vlr_frame_BYTES = FRAME_WORDS * 4,
    ACCU_vlr_wait_OFFSET = 0x15000, ACCU_vlr_wait_BYTES = 128,
};
extern const uint32_t vlr_wait_image[];
ACCU_SCRATCH_CHECK(vlr_wait, 128, 32);
ACCU_SCRATCH_CHECK(vlr_frame, FRAME_WORDS * 4, 64);
ACCU_SCRATCH_BEFORE(vlr_frame, vlr_wait);
ACCU_SCRATCH_BEFORE(vlr_wait, probe_packet);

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

static void restore_video(uint32_t *owned, const uint32_t *saved, uint32_t *restored,
                          const uint32_t *original, uint32_t *restored_line, bool diagnostic_address)
{
    if (!*owned) return;
    accu_vi_stop_scanout();
    diagnostic_address &= *owned == BUFFER;
    if (*owned == BUFFER) {
        vi[CTRL] = DIAGNOSTIC;
        write_line(original);
        read_line(restored_line);
        if (diagnostic_address) {
            vi[TEST_ADDR] = saved[TEST_ADDR];
            restored[TEST_ADDR] = vi[TEST_ADDR];
        }
    }
    vi[CTRL] = 0;
    for (unsigned i = 1; i < DATA; ++i)
        if (i != CURRENT && !(i == TEST_ADDR && diagnostic_address)) vi[i] = saved[i];
    vi[CURRENT] = 0;
    vi[CTRL] = saved[CTRL];
    for (unsigned i = 0; i < DATA; ++i)
        if (i != TEST_ADDR || !diagnostic_address) restored[i] = vi[i];
    *owned = RELEASED;
}

static void restore(void)
{
    restore_video(&VLR->owned, VLR->saved, VLR->restored, VLR->original, VLR->restored_line, false);
}

static uint32_t tag(unsigned i)
{
    if (i % 4 == 3) return 0;
    if (i % 4 == 2) return 0x40 + i / 4;
    return 0xa5005a00u | (i << 16) | i;
}

/* Each run replaces consecutive diagnostic groups with pairs of words
 * relative to VI_ORIGIN. Omitted groups retain the previous checked pass.
 * The expected maps below are fixed, independent of the host predictor. */
struct group_run {
    uint8_t first, count;
    int16_t word;
};

struct scanout {
    uint16_t control, start, span, pitch;
    uint32_t dx, dy;
    struct group_run writes[8];
    uint16_t lines; /* zero selects the original full-height VLR1 fixture */
    uint16_t partial; /* positive word offset of a single partial AA pixel */
};

static uint32_t source(const struct scanout *setup, unsigned pass, unsigned word)
{
    /* Carry the address above the coverage bits in conditional AA.
     * Every halfword low bit is set except in the selected halo word. */
    if ((setup->control & 0x300) == 0x100) {
        uint32_t tag = 0x400100e1u | (pass << 28) | ((word & 255) << 8) | ((word >> 8) << 17);
        if (setup->partial && word == PAD + setup->partial) tag &= ~0xe1u;
        return tag;
    }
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

static void grade_line(unsigned pass, const struct scanout *setup)
{
    const uint32_t *previous = pass ? VLR->pass[pass - 1].line : VLR->seeded;
    uint32_t expected[SLOTS];
    memcpy(expected, previous, sizeof expected);
    for (unsigned n = 0; n < 8; ++n) {
        const struct group_run *run = &setup->writes[n];
        for (unsigned j = 0; j < run->count; ++j) {
            const unsigned i = 4 * (run->first + j);
            const unsigned word = (setup->lines ? PAD : 0) + run->word + 2 * j;
            expected[i] = source(setup, pass, word);
            expected[i + 1] = source(setup, pass, word + 1);
            /* CPU stores duplicate each halfword's low bit into two
             * hidden bits. The port packs the four pairs in address order. */
            expected[i + 2] = 0xcc | ((expected[i] & 1) ? 0x30 : 0) |
                              ((expected[i + 1] & 1) ? 3 : 0);
            expected[i + 3] = 0;
        }
    }
    for (unsigned i = 0; i < SLOTS; ++i)
        semantic_check(&VLR->log, pass, i, VLR->pass[pass].line[i], expected[i]);
}

static bool scan(unsigned pass, const struct scanout *setup)
{
    struct vlr_pass *p = &VLR->pass[pass];
    const uint32_t mode[] = {
        setup->control, PhysicalAddr(ACCU_SCRATCH(vlr_frame)) + (setup->lines ? 4 * PAD : 0),
        setup->pitch, 1023, 0,
        0x03e52239, 525, 3093, 0x0c150c15,
        (setup->start << 16) | (setup->start + setup->span),
        setup->lines ? 0x00a100a1 + 2 * setup->lines : 0x002501ff,
        0x000e0204, setup->dx, setup->dy,
    };
    volatile uint32_t *frame = UncachedAddr(ACCU_SCRATCH(vlr_frame));
    for (unsigned i = 0; i < FRAME_WORDS; ++i) frame[i] = source(setup, pass, i);

    /* The shared launcher crosses a field with empty windows first.
     * Wait through the active interval and stop in vertical blank. */
    vi[CTRL] = 0;
    for (unsigned i = 1; i < TEST_ADDR; ++i)
        if (i != CURRENT && i != H_VIDEO && i != V_VIDEO) vi[i] = mode[i];
    p->started = accu_vi_start_scanout(mode[CTRL], mode[H_VIDEO], mode[V_VIDEO]);
    if (p->started) {
        /* Short windows sit entirely inside a register-only wait. The
         * full-height controls retain their original CURRENT poll. */
        typedef int (*quiet_wait)(void);
        p->completed = (!setup->lines || ((quiet_wait)ACCU_SCRATCH(vlr_wait))()) && wait_field();
    }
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
        const uint32_t actual = frame[i], expected = source(setup, pass, i);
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

    if (plan->lines)
        accu_install_code(ACCU_SCRATCH(vlr_wait), vlr_wait_image, ACCU_vlr_wait_BYTES);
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

#include "vi_unaligned_origin.inc"

/* Cross the H start threshold by one clock. Affected mode refreshes
 * only the upper half from the first 128 bytes. At the boundary the
 * last fetches replace both halves, in a format-dependent order. */
static void replicate16(struct accu_result *r)
{
    if (accu_test_argument()) {
        vi_unaligned_origins(r);
        return;
    }
    static const struct scanout plan[] = {
        {0x3302, 127, 608, 160, 256, 0, {{16, 16, 0}}, 0, 0},
        {0x3302, 128, 608, 160, 256, 0, {{0, 16, 32}, {16, 16, 64}}, 0, 0},
    };
    run(r, 2708, plan, 2);
}

static void replicate32(struct accu_result *r)
{
    static const struct scanout plan[] = {
        {0x3303, 63, 608, 160, 256, 0, {{16, 16, 0}}, 0, 0},
        {0x3303, 64, 608, 160, 256, 0, {{0, 16, 160}, {16, 16, 128}}, 0, 0},
    };
    run(r, 2709, plan, 2);
}

/* Recreate the chart, menu and replicate scanouts without depending on
 * the actual menu. The padding beyond the 160x60 image survives in the
 * second quarter even after two complete replacements of RDRAM. */
static void history(struct accu_result *r)
{
    static const struct scanout plan[] = {
        {0x3202, 108, 640, 160, 256, 256, {{0, 8, 4800}, {8, 8, 4800}, {16, 8, 4784}, {24, 8, 4784}}, 0, 0},
        {0x3202, 108, 640, 320, 512,   0, {{0, 8, 144}, {16, 8, 160}}, 0, 0},
        {0x3302, 108, 640, 160, 256,   0, {{16, 16, 0}}, 0, 0},
    };
    run(r, 2710, plan, 3);
}

/* Each short pass has a fixed map of {first group, groups, first word}.
 * See docs/vi-fetch-timing.md. The Programming Manual ch. 8 describes VI
 * DMA. The trigger equations refine N64brew's VI scale errata. We leave
 * at least 30 dots to H end and 31 between triggered blocks, even when
 * crossing the skip threshold. Only the stopped data is scored. */

/* D changes from 128 dots to 64 at dx=513. Moving H start to
 * 128 instead admits the same four post-head blocks at dx=512. */
static void scale_gate(struct accu_result *r)
{
    static const struct scanout plan[] = {
        {0x3302,  96, 512, 160, 512, 0, {{16, 16, 0}}, 1, 0},
        {0x3302,  96, 512, 160, 513, 0, {{0, 16, 96}, {16, 16, 128}}, 1, 0},
        {0x3302, 128, 512, 160, 512, 0, {{0, 16, 96}, {16, 16, 128}}, 1, 0},
    };
    run(r, 2711, plan, PASSES);
}

/* A half-pixel offset at a quarter-pixel step buys exactly two dots.
 * Both that offset and a two-dot extension admit block 2. */
static void x_fraction(struct accu_result *r)
{
    static const struct scanout plan[] = {
        {0x3302, 160, 380, 160, 256, 0, {{0, 16, 32}, {16, 16, 0}}, 1, 0},
        {0x3302, 160, 380, 160, (512 << 16) | 256, 0, {{0, 16, 32}, {16, 16, 64}}, 1, 0},
        {0x3302, 160, 382, 160, 256, 0, {{0, 16, 32}, {16, 16, 64}}, 1, 0},
    };
    run(r, 2712, plan, PASSES);
}

/* At 2176 the accumulator goes from 31.875 to 34, skipping [32,34).
 * Candidate 2 vanishes. One more dot admits candidate 3, which puts
 * source block 2 in the lower bank instead of the control's upper. */
static void skip_group(struct accu_result *r)
{
    static const struct scanout plan[] = {
        {0x3303, 160, 64, 160, 1024, 0, {{0, 16, 32}, {16, 16, 64}}, 1, 0},
        {0x3303, 160, 60, 160, 2176, 0, {{0, 16, 32}, {16, 16, 0}}, 1, 0},
        {0x3303, 160, 61, 160, 2176, 0, {{0, 16, 64}, {16, 16, 0}}, 1, 0},
    };
    run(r, 2713, plan, PASSES);
}

/* Two RGBA32 pixels move the aligned base by one group. The third
 * changes just the accumulator phase and advances the last crossing. */
static void x_alignment(struct accu_result *r)
{
    static const struct scanout plan[] = {
        {0x3303, 160, 314, 160, 256, 0, {{0, 16, 32}, {16, 16, 64}}, 1, 0},
        {0x3303, 160, 314, 160, (2048 << 16) | 256, 0, {{0, 16, 34}, {16, 16, 66}}, 1, 0},
        {0x3303, 160, 314, 160, (3072 << 16) | 256, 0, {{0, 16, 98}, {16, 16, 66}}, 1, 0},
    };
    run(r, 2714, plan, PASSES);
}

/* Even the lowest Y fraction fetches row 1. An integer initial Y
 * offset ignores that row and leaves its previous pass tags intact. */
static void y_fraction(struct accu_result *r)
{
    static const struct scanout plan[] = {
        {0x3202, 160, 384, 160, 256, 0, {{0, 8, 48}, {16, 8, 32}}, 1, 0},
        {0x3202, 160, 384, 160, 256, 1 << 16,
         {{0, 8, 48}, {8, 8, 128}, {16, 8, 32}, {24, 8, 112}}, 1, 0},
        {0x3202, 160, 384, 160, 256, 1024 << 16, {{0, 8, 48}, {16, 8, 32}}, 1, 0},
    };
    run(r, 2715, plan, PASSES);
}

/* The two-bit Y carry alternates between 3 and 0. The last integral
 * line of each pass keeps the preceding fractional line's second row. */
static void y_carry(struct accu_result *r)
{
    static const struct scanout plan[] = {
        {0x3203, 160, 320, 160, 256, 3584,
         {{0, 8, 560}, {8, 8, 720}, {16, 8, 544}, {24, 8, 704}}, 3, 0},
        {0x3203, 160, 320, 160, 256, 3584,
         {{0, 8, 1040}, {8, 8, 1200}, {16, 8, 1024}, {24, 8, 1184}}, 5, 0},
        {0x3203, 160, 320, 160, 256, 3584,
         {{0, 8, 1520}, {8, 8, 1680}, {16, 8, 1504}, {24, 8, 1664}}, 7, 0},
    };
    run(r, 2716, plan, PASSES);
}

#include "vi_contended_line.inc"
#include "vi_late_neighbor.inc"
#include "vi_bandwidth.inc"
#include "vi_fetch_train.inc"

static const struct accu_parameter_range aa_rows_ranges[] = {
    {VLC_SCOPE, VLC_SCOPE, 1, "Observe VI line buffers under matched CPU pressure"},
    {VLN_SCOPE, VLN_SCOPE, 1, "Sweep the final AA neighbor across the horizontal end"},
    {VBC_SCOPE, VBC_REVERSE, 1, "Trace the VI bandwidth crossover, forward or reverse"},
    {VFT_FORWARD, VFT_FORWARD, 1, "VI fetch train across a translated scanline"},
    {VFT_REVERSE, VFT_REVERSE, 1, "VI fetch train across a translated scanline, reverse order"},
};
static const struct accu_parameters aa_rows_parameters = {
    .ranges = aa_rows_ranges, .range_count = sizeof aa_rows_ranges / sizeof *aa_rows_ranges,
};
const struct accu_test_meta accu_meta_2717 = {.parameters = &aa_rows_parameters};

/* Always AA takes the center and both neighbors. The fourth run
 * changes only on fractional lines, surviving even a format change. */
static void aa_rows(struct accu_result *r)
{
    const unsigned profile = accu_test_argument();
    if (profile == VLC_SCOPE) {
        vlc_test(r);
        return;
    }
    if (profile == VLN_SCOPE) {
        vln_test(r);
        return;
    }
    if (profile == VBC_SCOPE || profile == VBC_REVERSE) {
        vbc_test(r, profile);
        return;
    }
    if (profile == VFT_FORWARD || profile == VFT_REVERSE) {
        vft_test(r, profile);
        return;
    }
    static const struct scanout plan[] = {
        {0x3002, 160, 64, 256, 192, 0,
         {{0, 4, 8}, {4, 4, -120}, {8, 4, 136},
          {16, 4, 0}, {20, 4, -128}, {24, 4, 128}}, 1, 0},
        {0x3002, 160, 64, 256, 192, 512 << 16,
         {{0, 4, 8}, {4, 4, -120}, {8, 4, 136}, {12, 4, 264},
          {16, 4, 0}, {20, 4, -128}, {24, 4, 128}, {28, 4, 256}}, 1, 0},
        {0x3003, 160, 48, 256, 192, 0,
         {{0, 4, 8}, {4, 4, -248}, {8, 4, 264},
          {16, 4, 0}, {20, 4, -256}, {24, 4, 256}}, 1, 0},
    };
    run(r, AA_ROWS_ID, plan, PASSES);
}

/* Conditional AA wraps the leading halo to group 15 of each bank.
 * Change just the last halo of the lower bank, then an upper center
 * pixel. Only the bank with partial coverage expands its footprint. */
static void halo16(struct accu_result *r)
{
    static const struct scanout plan[] = {
        {0x3102, 160, 64, 256, 192, 0,
         {{0, 5, 8}, {15, 1, 6}, {16, 5, 0}, {31, 1, -2}}, 1, 0},
        {0x3102, 160, 64, 256, 192, 0,
         {{0, 4, 8}, {4, 4, -120}, {8, 4, 136}, {15, 1, 6},
          {16, 5, 0}, {31, 1, -2}}, 1, 16},
        {0x3102, 160, 64, 256, 192, 0,
         {{0, 5, 8}, {15, 1, 6},
          {16, 4, 0}, {20, 4, -128}, {24, 4, 128}, {31, 1, -2}}, 1, 2},
    };
    run(r, 2718, plan, PASSES);
}

/* Here the partial halo is on the second center row, 256 words
 * later. Fractional AA replaces all sixteen groups in the affected bank. */
static void halo32(struct accu_result *r)
{
    static const struct scanout plan[] = {
        {0x3103, 160, 48, 256, 192, 512 << 16,
         {{0, 5, 8}, {7, 6, 262}, {15, 1, 6},
          {16, 5, 0}, {23, 6, 254}, {31, 1, -2}}, 1, 0},
        {0x3103, 160, 48, 256, 192, 512 << 16,
         {{0, 4, 8}, {4, 4, -248}, {8, 4, 264}, {12, 4, 520},
          {16, 5, 0}, {23, 6, 254}, {31, 1, -2}}, 1, 272},
        {0x3103, 160, 48, 256, 192, 512 << 16,
         {{0, 5, 8}, {7, 6, 262}, {15, 1, 6},
          {16, 4, 0}, {20, 4, -256}, {24, 4, 256}, {28, 4, 512}}, 1, 2},
    };
    run(r, 2719, plan, PASSES);
}

#include "vi_kill_we.inc"

ACCU_TEST_TABLE(accu_vi_replicate_tests) = {
    {2708, "vi.replicate.rgba16", replicate16, .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI,
     .meta = &accu_meta_2708},
    {2709, "vi.replicate.rgba32", replicate32, .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI},
    {2710, "vi.replicate.history", history, .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI},
    {2711, "vi.fetch.scale-gate", scale_gate, .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI},
    {2712, "vi.fetch.x-fraction", x_fraction, .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI},
    {2713, "vi.fetch.skip-group", skip_group, .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI},
    {2714, "vi.fetch.x-alignment", x_alignment, .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI},
    {2715, "vi.fetch.y-fraction", y_fraction, .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI},
    {2716, "vi.fetch.y-carry", y_carry, .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI},
    {AA_ROWS_ID, "vi.fetch.aa-rows", aa_rows, .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_2717},
    {2718, "vi.fetch.halo16", halo16, .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI},
    {2719, "vi.fetch.halo32", halo32, .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI},
    {VKW_ID, "vi.scanout.kill-write-enable", kill_write_enable,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI, .meta = &accu_vkw_meta},
    {0},
};
