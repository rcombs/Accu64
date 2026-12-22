#include "probe_devices.h"
#include "probe_capture.h"
#include "rdram_fixtures.h"

#include "../../tests/dcache_zero_vi/layout.h"
#include <rdk.h>
#include <stddef.h>

enum {
    MAGIC = DCACHE_ZERO_MAGIC, VISITS = 4, MODES = 3, STATES = 2, GUARDS = 4,
    VI_REGS = 14, VI_CONTROL = 0x13016, H_VISIBLE = 0x006c02ec,
    BLANK = 0, VISIBLE, CLOSE,
    BAD_REGION = 1, BAD_DEVICE = 2, BAD_VIDEO = 4, BAD_EDGE = 8, BAD_DATA = 16,
};

static volatile uint32_t *const vi = (void *)0xa4400000u, *const ai = (void *)0xa4500000u;
static volatile const uint32_t *const dp = (void *)0xa4100000u, *const sp = (void *)0xa4040010u;
static volatile const uint32_t *const mi = (void *)0xa4300008u, *const pi = (void *)0xa4600010u;
static volatile const uint32_t *const si = (void *)0xa4800018u;
/* Use the qualified relative layout, including the original offsets
 * of the scanout, target, and victim within the RDRAM device.
 * On 4 MiB, the suite scratch arena provides a base-RAM control. */
enum { EXPANSION_LAYOUT = 0x420000 };
struct zero_vi_buffers {
    uint8_t before_screen[0x1a00];
    uint16_t screen[320 * 240];
    uint8_t before_fill[0x2a000 - 0x1a00 - sizeof(uint16_t) * 320 * 240 - GUARDS * 4];
    uint32_t before[GUARDS], fill[STORE_BYTES / 4], after[GUARDS];
    uint8_t before_victim[0x6c000 - 0x2a000 - STORE_BYTES - GUARDS * 4];
    uint32_t victim[CACHE_BYTES / 4];
};
_Static_assert(offsetof(struct zero_vi_buffers, fill) == 0x2a000 &&
               offsetof(struct zero_vi_buffers, victim) == 0x6c000, "Cache and RDRAM layout");
_Static_assert(sizeof(struct zero_vi_buffers) <= ACCU_PROBE_PACKET_OFFSET,
               "Zero-fill buffers must fit before the RAW packet");

struct edge { uint32_t lo, hi, previous, current; };
struct work {
    struct edge launch;
    uint32_t start;
    struct edge crossing;
    uint32_t write_lo, write_hi, cursor, h_readback, line_after;
    uint32_t checkpoint[3], end, synced;
    uint32_t backing[3], drain_start, drain_end, drain_sync, victim_backing[2], next_h;
};
_Static_assert(sizeof(struct work) == WORK_BYTES &&
               offsetof(struct work, crossing) == CROSS_EDGE &&
               offsetof(struct work, checkpoint) == CHECKPOINTS &&
               offsetof(struct work, next_h) == NEXT_H, "Assembly report layout");

struct devices {
    uint32_t sp, dpc, start, end, current, clock, cmd_busy, pipe_busy, ai_len, ai_status, pi, si, mi;
};
struct trial {
    uint32_t failed, mode, dirty, mode_line, h_start, guards, fill_errors, victim_errors, h_end, vi_control;
    struct devices before, after;
    struct work work;
};
struct dcache_zero_vi_report {
    uint32_t magic, version, ready, failed, tv, complete, bytes, group, target, victim, screen, launch;
    uint32_t vi[VI_REGS];
    struct trial rows[VISITS][MODES][STATES];
};
#define storage (*(struct dcache_zero_vi_report *)ACCU_SCRATCH(probe_packet))
_Static_assert(sizeof storage <= ACCU_probe_packet_BYTES, "Probe packet scratch capacity");
_Static_assert(sizeof(struct trial) == 256 && sizeof storage == 6248, "USB packet layout");

extern unsigned zero_vi_work(uint32_t *, uint32_t *, volatile struct work *, unsigned);

#include "../../tests/dcache_zero_vi/quiet-vi.inc"

/* The delay selects where the store sequence falls relative to VI activity. Keep
 * the launch observations with the timing so a late start is distinguishable from
 * a slow store. */
static unsigned measure(volatile struct trial *r, struct zero_vi_buffers *buffers,
                        unsigned mode, unsigned dirty)
{
    volatile uint32_t *const fill = UncachedAddr(buffers->fill), *const alias = UncachedAddr(buffers->victim);
    volatile uint32_t *const before = UncachedAddr(buffers->before), *const after = UncachedAddr(buffers->after);
    data_cache_hit_writeback_invalidate(buffers->fill, sizeof buffers->fill);
    data_cache_hit_writeback_invalidate(buffers->victim, sizeof buffers->victim);
    for (unsigned i = 0; i < STORE_BYTES / 4; ++i)
        fill[i] = OLD_FILL;

    for (unsigned i = 0; i < CACHE_BYTES / 4; ++i)
        alias[i] = OLD_VICTIM;
    for (unsigned i = 0; i < GUARDS; ++i) {
        before[i] = 0x523d6ac0u + i;
        after[i] = 0x4105f8b0u + i;
    }
    fence();
    r->mode = mode;
    r->dirty = dirty;
    r->work.next_h = mode == VISIBLE ? H_VISIBLE : 0;

    if (!wait_line(522))
        return BAD_VIDEO;
    r->mode_line = vi[4];
    vi[9] = mode == BLANK ? 0 : H_VISIBLE;
    fence();
    if (!wait_line(0) || !wait_line(522))
        return BAD_VIDEO;
    r->h_start = vi[9];
    r->vi_control = vi[0];

    if (r->h_start != (mode == BLANK ? 0 : H_VISIBLE) || r->vi_control != VI_CONTROL)
        return BAD_VIDEO;
    sample_devices(&r->before);
    if (!quiet(&r->before))
        return BAD_DEVICE;

    if (zero_vi_work(buffers->fill, buffers->victim, &r->work, dirty))
        return BAD_EDGE;
    r->h_end = vi[9];
    sample_devices(&r->after);
    unsigned failed = 0;
    if (!quiet(&r->after) || r->before.start != r->after.start ||
            r->before.end != r->after.end || r->before.current != r->after.current)
        failed |= BAD_DEVICE;
    if (!r->work.cursor)
        failed |= BAD_EDGE;

    if (r->h_end != r->work.next_h || r->work.h_readback != r->work.next_h)
        failed |= BAD_VIDEO;
    unsigned fill_errors = 0, victim_errors = 0, guards = 0;
    for (unsigned i = 0; i < STORE_BYTES / 4; ++i)
        fill_errors += fill[i] != 0;
    for (unsigned i = 0; i < CACHE_BYTES / 4; ++i)
        victim_errors += alias[i] != (i % (LINE_BYTES / 4) ? OLD_VICTIM : VICTIM_TAG);
    for (unsigned i = 0; i < GUARDS; ++i)
        guards += (before[i] != 0x523d6ac0u + i) + (after[i] != 0x4105f8b0u + i);
    r->fill_errors = fill_errors;
    r->victim_errors = victim_errors;
    r->guards = guards;

    const uint32_t expected_victim = dirty ? OLD_VICTIM : VICTIM_TAG;
    if (fill_errors || victim_errors || guards || r->work.backing[0] ||
            r->work.backing[1] != OLD_FILL || r->work.backing[2] != OLD_FILL ||
            r->work.victim_backing[0] != expected_victim || r->work.victim_backing[1] != expected_victim)
        failed |= BAD_DATA;
    return failed;
}

static void test(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_ai_video(result))
        return;
    struct zero_vi_buffers *buffers = accu_expansion_workspace(EXPANSION_LAYOUT, sizeof *buffers);

    if (!buffers)
        buffers = (struct zero_vi_buffers *)accu_scratch;
    memset(&storage, 0, sizeof storage);
    data_cache_hit_writeback_invalidate(&storage, sizeof storage);
    volatile typeof(storage) *const r = UncachedAddr(&storage);
    r->magic = MAGIC;
    r->version = 1;
    r->tv = get_tv_type();
    r->bytes = STORE_BYTES;
    r->group = GROUP_BYTES;
    r->target = PhysicalAddr(buffers->fill);
    r->victim = PhysicalAddr(buffers->victim);
    r->screen = PhysicalAddr(buffers->screen);
    r->launch = LAUNCH_LINE;

    if (r->tv == TV_NTSC) {
        C0_WRITE_STATUS(C0_STATUS() & ~1u);
        uint32_t saved[VI_REGS];
        for (unsigned i = 0; i < VI_REGS; ++i)
            saved[i] = vi[i];
        volatile uint16_t *const scan = UncachedAddr(buffers->screen);
        for (unsigned i = 0; i < 320 * 240; ++i)
            scan[i] = i / 320 & 16 ? 0x2151 : 0x39ad;
        fence();

        if (!drain_empty_ai())
            r->failed = BAD_DEVICE;
        else if (!configure_vi_at(r->vi, r->screen))
            r->failed = BAD_VIDEO;
        else
            for (unsigned visit = 0; visit < VISITS && !r->failed; ++visit)
                for (unsigned m = 0; m < MODES && !r->failed; ++m)
                    for (unsigned d = 0; d < STATES && !r->failed; ++d) {
                        const unsigned mode = visit & 1 ? MODES - 1 - m : m;
                        const unsigned dirty = d ^ ((visit + mode) & 1);
                        volatile struct trial *const trial = &r->rows[visit][mode][dirty];
                        trial->failed = measure(trial, buffers, mode, dirty);
                        r->failed |= trial->failed;
                        r->complete += !trial->failed;
                    }

        if ((vi[0] & 3) && vi[9])
            (void)wait_line(2);
        vi[0] = 0;
        for (unsigned i = 1; i < VI_REGS; ++i)
            if (i != 4)
                vi[i] = saved[i];
        vi[0] = saved[0];
        fence();
    } else
        r->failed = BAD_REGION;
    r->ready = 1;
    fence();

    accu_probe_capture(PROBE_ID, &storage, sizeof storage);
    accu_exact(result, r->failed, 0);
}
