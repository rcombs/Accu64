#define FIXTURE_BUFFER(name) ACCU_PROBE_BUFFER(name)
#define FIXTURE_CLEAR(name) ACCU_PROBE_CLEAR_BUFFERS(name)
#include "contention/device_overlap.h"
#include "fault.h"
#include "probe_capture.h"
#include "probe_devices.h"
#include "rdram_fixtures.h"
#include "test_overlay.h"

#include "../../tests/dcache_zero_phase/layout.h"
#include <rdk.h>
#include <stddef.h>
#ifdef ZERO_FIRST_STORE
#include "memory/kseg1_dwell.h"
#include "memory/memory_map.h"
#include "scratch_code.h"
#endif
#ifdef ZERO_CROSSING
#include <exception.h>
#endif

enum {
    VISITS = 2, STATES = 3, GUARDS = 4,
#ifdef ZERO_ORIGIN
    MODES = 2, PHASES = 3,
#ifdef ZERO_VICTIM
    MAGIC = 0x5a565632, PAIRS = 8, REGION_PAIRS = 2,
#else
    MAGIC = 0x5a4f5631, PAIRS = 4, REGION_PAIRS = 1,
#endif
    REGION_BYTES = 0x100000, TARGET_OFFSET = 0x6000, VICTIM_OFFSET = 0x4000, SCREEN_OFFSET = 0x18000,
#ifdef ZERO_VICTIM
    LOW_REGION = 0x400000,
#else
    /* Keep the qualified physical addresses. The first accessed
     * address is at VICTIM_OFFSET. */
    LOW_REGION = 0x0c8000,
#endif
#elif defined(ZERO_FIRST_STORE)
    MAGIC = 0x5a465331, MODES = 4, PHASES = 17,
#elif defined(ZERO_CROSSING)
    MAGIC = 0x5a435631, MODES = 2, PHASES = 2, REFRESH_MODES = 2, OBSERVERS = 2,
    PAUSE_MAX = 6000, V_EMPTY = 0x03ff0000, V_PASS = 0x002501ff, BAD_REFRESH = 32,
#else
    MAGIC = 0x5a505632, MODES = 4, PHASES = 5,
#endif
    VI_REGS = 14, VI_CONTROL = 0x13016,
    WARM = 0, CLEAN, DIRTY,
    BAD_REGION = 1, BAD_DEVICE = 2, BAD_VIDEO = 4, BAD_EDGE = 8, BAD_DATA = 16,
};
#ifdef ZERO_ORIGIN
static const uint32_t gate[MODES] = {0, 0x006c02ec};
static const uint32_t delays[PHASES] = {192, 512, 1632};
#elif defined(ZERO_FIRST_STORE)
/* Shift both 640-dot endpoints by the same amount. */
static const uint32_t gate[MODES] = {0, 0x002c02ac, 0x006c02ec, 0x00ac032c};
static const uint32_t delays[PHASES] = {
    152, 192, 232, 272, 312, 352, 392, 432, 472, 512, 592, 672, 832, 992, 1312, 1632, 2272,
};
#elif defined(ZERO_CROSSING)
static const uint32_t gate[MODES] = {0, 0};
static const uint32_t vertical[MODES] = {V_EMPTY, V_PASS};
static const uint32_t delays[PHASES] = {512, 1824};
#else
/* The visible windows all span 640 VI dots and share VI_ORIGIN. */
static const uint32_t gate[MODES] = {0, 0x006c02ec, 0x002c02ac, 0x00ac032c};
static const uint32_t delays[PHASES] = {192, 512, 992, 1632, 2272};
#endif

static volatile uint32_t *const vi = (void *)0xa4400000u, *const ai = (void *)0xa4500000u;
static volatile const uint32_t *const dp = (void *)0xa4100000u, *const sp = (void *)0xa4040010u;
static volatile const uint32_t *const mi = (void *)0xa4300008u, *const pi = (void *)0xa4600010u;
static volatile const uint32_t *const si = (void *)0xa4800018u;
#ifdef ZERO_ORIGIN
/* Two physical address ranges. This layout makes no chip or bank assumption. */
union region {
    uint32_t words[REGION_BYTES / 4];
    uint16_t pixels[REGION_BYTES / 2];
};
#define regions ((union region *)(uintptr_t)(0x80000000u | LOW_REGION))
#ifdef ZERO_VICTIM
_Static_assert(LOW_REGION >= ACCU_EXPANSION_FIXTURE_BASE &&
               LOW_REGION + (2 * REGION_PAIRS - 1) * REGION_BYTES + SCREEN_OFFSET + 320 * 240 * 2
                   <= ACCU_EXPANSION_FIXTURE_END, "Victim placements fit in expansion RAM");
#else
_Static_assert((0x80000000u | LOW_REGION) + VICTIM_OFFSET >= ACCU_OVERLAY_BASE + ACCU_OVERLAY_BYTES &&
               (0x80000000u | LOW_REGION) + SCREEN_OFFSET + 320 * 240 * 2
                   <= ACCU_RESIDENT_BASE,
               "The first placement fits below resident state");
_Static_assert((0x80000000u | LOW_REGION) + REGION_BYTES >= ACCU_SCRATCH_BASE &&
               (0x80000000u | LOW_REGION) + REGION_BYTES + SCREEN_OFFSET + 320 * 240 * 2
                   <= ACCU_SCRATCH_BASE + ACCU_PROBE_PACKET_OFFSET,
               "The second placement fits in scratch RAM");
#endif

static uint16_t *video_buffer(unsigned range)
{
    return &regions[range].pixels[SCREEN_OFFSET / 2];
}

#define framebuffer video_buffer(0)
#else
static _Alignas(64) uint16_t framebuffer[320 * 240] FIXTURE_BUFFER(PROBE_WORKSPACE);
static _Alignas(CACHE_BYTES) uint32_t victim[WINDOW_BYTES / 4] FIXTURE_BUFFER(PROBE_WORKSPACE);
static _Alignas(CACHE_BYTES) struct {
    uint32_t pad[CACHE_BYTES / 4 - GUARDS];
    uint32_t before[GUARDS], data[WINDOW_BYTES / 4], after[GUARDS];
} memory FIXTURE_BUFFER(PROBE_WORKSPACE);
#endif

struct devices {
    uint32_t sp, dpc, start, end, current, clock, cmd_busy, pipe_busy, ai_len, ai_status, pi, si, mi;
};
#include "../../tests/dcache_zero_vi/quiet-vi.inc"

#ifdef ZERO_CROSSING
static volatile uint32_t *const ri_refresh = (void *)0xa4700010u;
/* The assembly arms and clears this word via KSEG1. */
uint32_t zero_cross_saved_refresh;
static exception_handler_t previous_handler;

static void restore_refresh(void)
{
    volatile uint32_t *const saved = UncachedAddr(&zero_cross_saved_refresh);
    if (*saved) {
        *ri_refresh = *saved;
        fence();
        *saved = 0;
    }
}

static void restore_crossing(void)
{
    restore_refresh();
    register_exception_handler(previous_handler);
    accu_overlap_ai_restore();
    accu_probe_restore_video();
}

static void crossing_fault(exception_t *exception)
{
    restore_refresh();
    if (previous_handler)
        previous_handler(exception);
}
#endif

struct sample {
    uint32_t delay, edge_lo, edge_hi, previous, current, start, first_eight,
        end, end_beam, end_beam_count, alias_start, alias_end, target_start, target_end;
#ifdef ZERO_VICTIM
    uint32_t first_line;
#elif defined(ZERO_FIRST_STORE)
    uint32_t first_store;
#elif defined(ZERO_CROSSING)
    uint32_t pause_requested, beam_probe, refresh_before, refresh_during, refresh_after;
    uint32_t pause_start, pause_stop, open_lo, open_line, open_hi, mid_line, mid_hi, recovery;
#endif
};
struct row {
    uint32_t failure, h_start, window, fill_errors, alias_errors, guard_errors, h_end, reserved;
    struct sample timing;
#ifdef ZERO_ORIGIN
    uint32_t origin, target, victim;
#endif
};
struct dcache_zero_phase_report {
    uint32_t magic, version, ready, failures, tv, complete, target, alias, screen, line;
    uint32_t vi[VI_REGS];
#if defined(ZERO_VICTIM)
    struct row rows[REGION_PAIRS][VISITS][PAIRS][MODES][STATES][PHASES];
#elif defined(ZERO_ORIGIN)
    struct row rows[VISITS][PAIRS][MODES][STATES][PHASES];
#elif defined(ZERO_CROSSING)
    struct row rows[VISITS][REFRESH_MODES][MODES][OBSERVERS][STATES][PHASES];
#else
    struct row rows[VISITS][MODES][STATES][PHASES];
#endif
};
#define storage (*(struct dcache_zero_phase_report *)ACCU_SCRATCH(probe_packet))
#ifdef ZERO_FIRST_STORE
enum {
    SCALE_MAGIC = 0x5a585331, RING_MAGIC = 0x5a585231,
    SCALE_MODES = 2, SCALES = 2, SCALE_LOAD = STATES, SCALE_STATES = STATES + 1,
    RING_LOAD = SCALE_STATES, RING_SHAM, RING_STATES,
    SCALE_PREP_LINE = HALF_LINE - 4, SCALE_CONSUME_XOR = 0x5e37,
};
static const unsigned advances[SCALES] = {0x100, 0x1c0};
static const unsigned scale_delays[] = {152, 192, 232, 1312, 1632, 2272};
static const unsigned ring_delays[] = {192, 232, 1632};
enum {
    SCALE_PHASES = sizeof scale_delays / sizeof scale_delays[0],
    RING_PHASES = sizeof ring_delays / sizeof ring_delays[0],
    SCALE_TRIALS = VISITS * SCALE_MODES * SCALES * SCALE_STATES * SCALE_PHASES,
    RING_TRIALS = VISITS * SCALE_MODES * SCALES * RING_STATES * RING_PHASES,
    RING_NODES = WINDOW_BYTES / LINE_BYTES,
};
struct scale_details {
    uint32_t sequence, requested, x_before, x_after, origin_before, origin_after,
        width_before, width_after, vertical_after, prep_lo, prep_beam, prep_hi;
    struct devices before, after;
};
struct scale_trial {
    struct row row;
    struct scale_details scale;
};
enum { OVERLONG_MAGIC = 0x4f485344, OVERLONG_COMPACT_MAGIC = 0x4f484342 }; /* OHSD / OHCB */
/* RCP manual, VI_H_SYNC_REG / VI_H_VIDEO_REG: the 3093 quarter-pixel
 * line count lies between the pixel coordinates 773 and 774. */
static const uint32_t overlong_gates[] = {0, 172 << 16 | 773, 172 << 16 | 774, 172 << 16 | 812};
enum { OVERLONG_GATE = 3, LATE_FIRST = 9, LATE_BUSY = 27, LATE_LAST = 34, ONSET_LATE = 3 };
static const uint32_t overlong_delays[] = {
    152, 232, 312, 392, 472, 592, 672, 832, 952,
    [LATE_FIRST] = 984, 988, 989, 990, 991, 992, 993, 994, 995, 996,
    997, 998, 999, 1000, 1001, 1002, 1003, 1004, [LATE_BUSY] = OHC_BUSY_AGE, 1006, 1007, 1008,
    1009, 1010, 1011, [LATE_LAST] = 1012,
    1032, 1312,
};
static const uint32_t onset_delays[] = {232, 472, 832, [ONSET_LATE] = 992};
static const uint8_t overlong_compact_gates[] = {0, OVERLONG_GATE};
static const struct overlong_cut {
    uint16_t line, age;
    uint8_t state;
} overlong_compact[] = {
    /* Start with the controlled service aperture used by the full sweep.
     * Prepare the remaining dirty and warm controls later in that field. */
    {HALF_LINE, OHC_BUSY_AGE, CLEAN}, {440, 472, DIRTY}, {496, 232, WARM},
};
enum {
    ACCU_overlong_code_OFFSET = OHC_CODE_OFFSET,
    ACCU_overlong_code_BYTES = OHC_TIGHT_BYTES,
    ACCU_overlong_reset_OFFSET = OHC_CODE_OFFSET + OHC_TIGHT_BYTES,
    ACCU_overlong_reset_BYTES = OHC_RESET_BYTES,
};
ACCU_SCRATCH_CHECK(overlong_code, OHC_TIGHT_BYTES, 32);
ACCU_SCRATCH_CHECK(overlong_reset, OHC_RESET_BYTES, 32);
ACCU_SCRATCH_BEFORE(overlong_code, overlong_reset);
ACCU_SCRATCH_BEFORE(overlong_reset, probe_packet);
extern const uint32_t accu_dcache_zero_overlong_tight_image[];
extern const uint32_t accu_dcache_zero_overlong_reset[];
static volatile uint32_t *const overlong_mask = (void *)0xa430000cu;
static uint32_t overlong_saved_mask;

static void restore_overlong_irq(void)
{
    vi[4] = 0;
    uint32_t command = 0;
    for (unsigned source = 0; source < 6; ++source)
        command |= (overlong_saved_mask & (1u << source) ? 2u : 1u) << (2 * source);
    *overlong_mask = command;
    fence();
    accu_overlap_ai_restore();
    accu_probe_restore_video();
}
enum {
    OVERLONG_GATES = sizeof overlong_gates / sizeof *overlong_gates,
    OVERLONG_DELAYS = sizeof overlong_delays / sizeof *overlong_delays,
    ONSET_DELAYS = sizeof onset_delays / sizeof *onset_delays,
    ONSET_LINES = 3, ONSET_BEFORE = 36,
    OVERLONG_STEADY = OVERLONG_GATES * STATES * OVERLONG_DELAYS,
    OVERLONG_ONSET = OVERLONG_GATES * STATES * ONSET_DELAYS,
    OVERLONG_PER_VISIT = OVERLONG_STEADY + ONSET_LINES * OVERLONG_ONSET,
    OVERLONG_TRIALS = VISITS * OVERLONG_PER_VISIT,
    OVERLONG_COMPACT_GATES = sizeof overlong_compact_gates / sizeof *overlong_compact_gates,
    OVERLONG_CUTS = sizeof overlong_compact / sizeof *overlong_compact,
    OVERLONG_COMPACT_TRIALS = VISITS * OVERLONG_COMPACT_GATES * OVERLONG_CUTS,
};
struct refresh_cut {
    uint32_t low, value, high;
};
struct overlong_setup {
    uint32_t clear, restore, closed_beam, restored_beam;
};
_Static_assert(offsetof(struct overlong_setup, clear) == OHC_RESET_CLEAR &&
               offsetof(struct overlong_setup, restore) == OHC_RESET_RESTORE &&
               offsetof(struct overlong_setup, closed_beam) == OHC_RESET_BEFORE &&
               offsetof(struct overlong_setup, restored_beam) == OHC_RESET_AFTER,
               "Overlong H_START reset layout");
struct overlong_trial {
    struct row row;
    struct refresh_cut refresh[2];
    struct overlong_setup setup;
};
#define overlong_rows ((volatile struct overlong_trial *)UncachedAddr( \
    ACCU_SCRATCH(probe_packet) + offsetof(typeof(storage), rows)))
_Static_assert(sizeof(struct overlong_trial) == 132 &&
               offsetof(typeof(storage), rows) + OVERLONG_TRIALS * sizeof(struct overlong_trial) <=
                   ACCU_probe_packet_BYTES,
               "Horizontal end capture layout");

static void sample_refresh(volatile struct refresh_cut *cut)
{
    volatile const uint32_t *const refresh = (void *)0xa4700010u;
    cut->low = TICKS_READ();
    cut->value = *refresh;
    cut->high = TICKS_READ();
}

enum gate_preparation { HOLD_GATE, CLEAR_GATE, INITIAL_GATE };
enum edge_observer { BEAM_EDGE, COMPARE_EDGE, PRECISE_COMPARE_EDGE };

static bool program_overlong_gate(uint32_t horizontal, volatile struct overlong_setup *setup,
                                  enum gate_preparation preparation)
{
    /* Clear inherited fetch state over an empty field before resetting
     * pixel type. The first compact gate is already closed after
     * configure_vi's empty field. */
    if (preparation == CLEAR_GATE && !wait_line(522))
        return false;
    vi[9] = 0;
    vi[10] = 0x03ff0000;
    fence();
    if (preparation == CLEAR_GATE && !wait_line(0))
        return false;
    typedef bool (*reset_fn)(uint32_t, volatile struct overlong_setup *, uint32_t, uint32_t);
    const reset_fn reset = (reset_fn)ACCU_SCRATCH(overlong_reset);
    vi[3] = 514;
    vi[4] = 0;
    fence();

    if (!reset(horizontal, setup, TICKS_FROM_MS(40), VI_CONTROL))
        return false;
    vi[10] = 0x002501ff;
    fence();
    return vi[0] == VI_CONTROL && vi[9] == horizontal &&
           (setup->closed_beam & 0x3fe) == 514 && wait_line(0);
}

#define scale_rows ((volatile struct scale_trial *)UncachedAddr( \
    ACCU_SCRATCH(probe_packet) + offsetof(typeof(storage), rows)))
_Static_assert(RING_TRIALS <= SCALE_TRIALS &&
               offsetof(typeof(storage), rows) + SCALE_TRIALS * sizeof(struct scale_trial) <= ACCU_probe_packet_BYTES,
               "Scale capture storage");
_Static_assert(sizeof(struct scale_trial) == 244, "Scale wire format");
/* The 640 output dots traverse at most 280 of 320 backed source
 * pixels. Both X offsets are zero and keep room for filter taps. */
_Static_assert(640 * 0x1c0 / 1024 + 8 < 320, "Horizontal sample coverage fits in a row");
extern unsigned accu_dcache_zero_scale_load(uint32_t *, uint32_t *, volatile struct sample *);
extern unsigned accu_dcache_zero_scale_ring(uint32_t *, uint32_t *, volatile struct sample *, bool);

static uint32_t ring_pointer(const volatile uint32_t *base, unsigned node)
{
    return (uintptr_t)base + (node % RING_NODES) * LINE_BYTES;
}
#endif
_Static_assert(sizeof storage <= ACCU_probe_packet_BYTES, "Probe packet scratch capacity");

#ifdef ZERO_ORIGIN
_Static_assert(TARGET_OFFSET - VICTIM_OFFSET == CACHE_BYTES, "Cache index geometry");
_Static_assert(SCREEN_OFFSET + 320 * 240 * 2 <= REGION_BYTES, "Private framebuffer extent");
#ifdef ZERO_VICTIM
_Static_assert(sizeof storage == 60000, "Victim placement packet layout");
_Static_assert(offsetof(struct sample, first_line) == FIRST_LINE, "First-line timing offset");
#else
_Static_assert(sizeof storage == 14496, "Origin placement packet layout");
#endif
#else
_Static_assert(offsetof(typeof(memory), data) == CACHE_BYTES, "Cache index geometry");
#ifdef ZERO_FIRST_STORE
_Static_assert(sizeof storage == 37632, "First-store packet layout");
_Static_assert(offsetof(struct sample, first_store) == FIRST_STORE, "First-store timing offset");
#elif defined(ZERO_CROSSING)
_Static_assert(sizeof storage == 13536, "Crossing packet layout");
_Static_assert(offsetof(struct sample, pause_requested) == PAUSE_REQUEST &&
               offsetof(struct sample, refresh_before) == REFRESH_BEFORE &&
               offsetof(struct sample, refresh_during) == REFRESH_DURING &&
               offsetof(struct sample, pause_stop) == PAUSE_STOP &&
               offsetof(struct sample, open_lo) == OPEN_LO &&
               offsetof(struct sample, mid_hi) == MID_HI, "Crossing assembly offsets");
#else
_Static_assert(sizeof storage == 10656, "VI phase packet layout");
#endif
#endif
_Static_assert(sizeof(struct sample) == SAMPLE_BYTES &&
               offsetof(struct sample, first_eight) == FIRST_EIGHT &&
               offsetof(struct sample, target_end) == TARGET_END, "Assembly report layout");

extern unsigned zero_phase_work(uint32_t *, uint32_t *, volatile struct sample *, unsigned);

static unsigned measure(volatile struct row *r,
#ifdef ZERO_FIRST_STORE
                        uint32_t h,
#else
                        unsigned mode,
#endif
                        unsigned state, uint32_t delay
#ifdef ZERO_ORIGIN
                        , unsigned vi_range, unsigned cpu_range
#ifdef ZERO_VICTIM
                        , unsigned victim_range
#endif
#elif defined(ZERO_CROSSING)
                        , bool pause, bool probe
#elif defined(ZERO_FIRST_STORE)
                        , volatile struct scale_details *scale, volatile struct overlong_trial *overlong,
                          unsigned line, enum gate_preparation preparation, enum edge_observer observer
#endif
)
{
#ifdef ZERO_ORIGIN
    uint32_t *const destination = &regions[cpu_range].words[TARGET_OFFSET / 4];
#ifdef ZERO_VICTIM
    uint32_t *const victim_lines = &regions[victim_range].words[VICTIM_OFFSET / 4];
#else
    uint32_t *const victim_lines = &regions[cpu_range].words[VICTIM_OFFSET / 4];
#endif
    volatile uint32_t *const target = UncachedAddr(destination), *const alias = UncachedAddr(victim_lines);

    volatile uint32_t *const before = &target[-GUARDS], *const after = &target[WINDOW_BYTES / 4];
    const uint32_t origin = PhysicalAddr(video_buffer(vi_range));
    data_cache_hit_writeback_invalidate(destination, WINDOW_BYTES);
    data_cache_hit_writeback_invalidate(victim_lines, WINDOW_BYTES);
#else
    uint32_t *const destination = memory.data, *const victim_lines = victim;
    volatile uint32_t *const target = UncachedAddr(memory.data), *const alias = UncachedAddr(victim);
    volatile uint32_t *const before = UncachedAddr(memory.before), *const after = UncachedAddr(memory.after);
    data_cache_hit_writeback_invalidate(memory.data, sizeof memory.data);

    data_cache_hit_writeback_invalidate(victim, sizeof victim);
#endif
    for (unsigned i = 0; i < WINDOW_BYTES / 4; ++i) {
        target[i] = OLD_FILL;
        alias[i] = OLD_VICTIM;
    }
#ifdef ZERO_FIRST_STORE
    const bool ring = scale && state >= RING_LOAD;
    if (ring)
        for (unsigned node = 0; node < RING_NODES; ++node)
            target[node * LINE_BYTES / 4] = ring_pointer(target, node + 1);
#endif
    for (unsigned i = 0; i < GUARDS; ++i) {
        before[i] = 0x523d6ac0u + i;
        after[i] = 0x4105f8b0u + i;
#ifdef ZERO_VICTIM
        alias[(int)i - GUARDS] = 0x6ca27309u + i;
        alias[WINDOW_BYTES / 4 + i] = 0x15df8ac7u + i;
#endif
    }

    /* Set the horizontal gate at the same line in either arm and let it
     * pass a field boundary before anchoring the measured launch. */
#ifndef ZERO_FIRST_STORE
    const uint32_t h = gate[mode];
#else
    if (preparation != HOLD_GATE && overlong) {
        if (!program_overlong_gate(h, &overlong->setup, preparation))
            return BAD_VIDEO;
    } else if (preparation != HOLD_GATE)
#endif
    {
        if (!wait_line(522))
            return BAD_VIDEO;
#ifdef ZERO_ORIGIN
        vi[1] = origin;
#elif defined(ZERO_CROSSING)
        vi[10] = vertical[mode];
#endif
#ifdef ZERO_FIRST_STORE
        if (scale)
            vi[12] = scale->requested;
#endif
        vi[9] = h;
        fence();

        if (!wait_line(0))
            return BAD_VIDEO;
    }
    r->h_start = vi[9];
    r->window = vi[10];
#ifdef ZERO_ORIGIN
    r->origin = vi[1];
    r->target = PhysicalAddr(destination);
    r->victim = PhysicalAddr(victim_lines);

    if (r->origin != origin)
        return BAD_VIDEO;
#elif defined(ZERO_FIRST_STORE) || defined(ZERO_CROSSING)
    if (vi[1] != PhysicalAddr(framebuffer))
        return BAD_VIDEO;
#endif
#ifdef ZERO_CROSSING
    if (r->h_start != h || r->window != vertical[mode])
#else
    if (r->h_start != h || r->window != 0x002501ff)
#endif
        return BAD_VIDEO;

    struct devices prior, later;
    sample_devices(&prior);
    if (!quiet(&prior))
        return BAD_DEVICE;

#ifdef ZERO_FIRST_STORE
    const bool single_load = scale && state == SCALE_LOAD;
    if (scale) {
        scale->before = prior;
        scale->x_before = vi[12];
        scale->origin_before = vi[1];
        scale->width_before = vi[2];
        if (scale->x_before != scale->requested || scale->width_before != 320 ||
                !wait_line(SCALE_PREP_LINE))
            return BAD_VIDEO;
        scale->prep_lo = TICKS_READ();
        scale->prep_beam = vi[4];
        scale->prep_hi = TICKS_READ();
    }
#endif
    r->timing.delay = delay;
#ifdef ZERO_CROSSING
    r->timing.pause_requested = pause;
    r->timing.beam_probe = probe;
    r->timing.refresh_before = *ri_refresh;

    if (!(r->timing.refresh_before & REFRESH_BIT))
        return BAD_REFRESH;
    const unsigned work_failed = zero_phase_work(destination, victim_lines, &r->timing, state);
    restore_refresh();
    r->timing.refresh_after = *ri_refresh;
    if (pause) {
        const uint32_t begin = TICKS_READ();
        while (TICKS_READ() - begin < TICKS_FROM_MS(45)) {}
        r->timing.recovery = TICKS_READ() - begin;
    }

    if (work_failed)
        return BAD_EDGE;
    if (!!(r->timing.refresh_during & REFRESH_BIT) == pause ||
            !(r->timing.refresh_after & REFRESH_BIT) ||
            r->timing.pause_stop - r->timing.pause_start >= PAUSE_MAX)
        return BAD_REFRESH;
#else
#ifdef ZERO_FIRST_STORE
    if (observer != BEAM_EDGE) {
        vi[3] = observer == PRECISE_COMPARE_EDGE ? line - 2 : line;
        vi[4] = 0;
        fence();
    }

    if (overlong)
        sample_refresh(&overlong->refresh[0]);
    if (!ring && !single_load) {
        const uint32_t edge_flag = observer == PRECISE_COMPARE_EDGE ? OHC_PRECISE_EDGE : 0;
        r->timing.delay = delay | line << 16 | edge_flag;
    }
    typedef unsigned (*sampler)(uint32_t *, uint32_t *, volatile struct sample *, unsigned);
    const sampler work = observer != BEAM_EDGE
        ? (sampler)ACCU_SCRATCH(overlong_code) : zero_phase_work;

    const unsigned work_failed = ring
        ? accu_dcache_zero_scale_ring(destination, victim_lines, &r->timing, state == RING_SHAM)
        : single_load ? accu_dcache_zero_scale_load(destination, victim_lines, &r->timing)
                      : work(destination, victim_lines, &r->timing, state);
    r->timing.delay = delay;
    if (overlong)
        sample_refresh(&overlong->refresh[1]);
    if (work_failed)
#else
    if (zero_phase_work(destination, victim_lines, &r->timing, state))
#endif
        return BAD_EDGE;
#endif
    sample_devices(&later);
    r->h_end = vi[9];

    if (!quiet(&later) || prior.start != later.start || prior.end != later.end ||
            prior.current != later.current)
        return BAD_DEVICE;
#ifdef ZERO_ORIGIN
    if (vi[1] != origin)
        return BAD_VIDEO;
#elif defined(ZERO_CROSSING)
    if (vi[1] != PhysicalAddr(framebuffer) || vi[10] != vertical[mode])
        return BAD_VIDEO;
#elif defined(ZERO_FIRST_STORE)
    if (vi[1] != PhysicalAddr(framebuffer))
        return BAD_VIDEO;
#endif
    if (r->h_end != h)
        return BAD_VIDEO;
#ifdef ZERO_FIRST_STORE
    if (scale) {
        scale->after = later;
        scale->x_after = vi[12];
        scale->origin_after = vi[1];
        scale->width_after = vi[2];
        scale->vertical_after = vi[10];

        if (scale->x_after != scale->requested || scale->width_after != 320 ||
                scale->vertical_after != 0x002501ff)
            return BAD_VIDEO;
    }
#endif

    /* The alias stores become visible in either cold arm after
     * replacement. The warmed target uses the same setup and timing
     * instructions but leaves the untargeted alias entirely untouched. */
    unsigned fill_errors = 0, alias_errors = 0, guards = 0;
#ifdef ZERO_FIRST_STORE
    const uint32_t final_fill = single_load || ring ? OLD_FILL : 0;
    const bool alias_prepared = state && !single_load && !ring;
#else
    const uint32_t final_fill = 0;
    const bool alias_prepared = state;
#endif
    for (unsigned i = 0; i < WINDOW_BYTES / 4; ++i) {
        uint32_t expected_fill = final_fill;
#ifdef ZERO_FIRST_STORE
        if (ring && i % (LINE_BYTES / 4) == 0)
            expected_fill = ring_pointer(target, i / (LINE_BYTES / 4) + 1);
#endif
        fill_errors += target[i] != expected_fill;

        const uint32_t expected = alias_prepared && i % (LINE_BYTES / 4) == 0 ? VICTIM_TAG : OLD_VICTIM;
        alias_errors += alias[i] != expected;
    }
    for (unsigned i = 0; i < GUARDS; ++i) {
        guards += (before[i] != 0x523d6ac0u + i) + (after[i] != 0x4105f8b0u + i);
#ifdef ZERO_VICTIM
        guards += (alias[(int)i - GUARDS] != 0x6ca27309u + i)
                + (alias[WINDOW_BYTES / 4 + i] != 0x15df8ac7u + i);
#endif
    }
    r->fill_errors = fill_errors;
    r->alias_errors = alias_errors;
    r->guard_errors = guards;
#ifdef ZERO_FIRST_STORE
    if (ring)
        return fill_errors || alias_errors || guards ||
               r->timing.alias_start != ring_pointer(target, 1) ||
               r->timing.alias_end != ring_pointer(target, PREFIX_LINES) ||
               r->timing.target_start != ring_pointer(target, RING_NODES) ||
               r->timing.target_end != ring_pointer(target, 0) ? BAD_DATA : 0;

    if (single_load) {
        r->timing.target_start = target[0];
        r->timing.target_end = target[(WINDOW_BYTES - LINE_BYTES) / 4];
        return fill_errors || alias_errors || guards || r->timing.alias_start != OLD_FILL ||
               r->timing.alias_end != (OLD_FILL ^ SCALE_CONSUME_XOR) ? BAD_DATA : 0;
    }
#endif
    const uint32_t initial_alias = state == DIRTY ? OLD_VICTIM : VICTIM_TAG;
    const uint32_t initial_target = state == WARM ? VICTIM_TAG : OLD_FILL;
    return fill_errors || alias_errors || guards ||
        r->timing.alias_start != initial_alias || r->timing.alias_end != initial_alias ||
        r->timing.target_start != initial_target || r->timing.target_end != initial_target ? BAD_DATA : 0;
}

#ifdef ZERO_CROSSING
static void measure_crossings(volatile typeof(storage) *r)
{
    for (unsigned visit = 0; visit < VISITS; ++visit)
        for (unsigned step = 0; step < REFRESH_MODES * MODES * OBSERVERS * STATES * PHASES; ++step) {
            const unsigned total = REFRESH_MODES * MODES * OBSERVERS * STATES * PHASES;
            const unsigned arm = visit ? total - 1 - step : step;
            const unsigned phase = arm % PHASES;
            const unsigned state = arm / PHASES % STATES;
            const unsigned probe = arm / (PHASES * STATES) % OBSERVERS;
            const unsigned mode = arm / (PHASES * STATES * OBSERVERS) % MODES;
            const unsigned pause = arm / (PHASES * STATES * OBSERVERS * MODES);
            volatile struct row *const row = &r->rows[visit][pause][mode][probe][state][phase];
            row->failure = measure(row, mode, state, delays[phase], pause, probe);
            r->failures |= row->failure;
            r->complete += !row->failure;
        }
}
#endif

#ifdef ZERO_FIRST_STORE
static void measure_scales(volatile typeof(storage) *r, bool ring)
{
    unsigned sequence = 0;
    const unsigned *const phase_delays = ring ? ring_delays : scale_delays;
    const unsigned phases = ring ? RING_PHASES : SCALE_PHASES;
    const unsigned states = ring ? RING_STATES : SCALE_STATES;
    const unsigned count = SCALE_MODES * SCALES * states * phases;
    for (unsigned visit = 0; visit < VISITS; ++visit)
        for (unsigned step = 0; step < count; ++step) {
            const unsigned arm = visit ? count - 1 - step : step;
            const unsigned phase = arm % phases;
            const unsigned state = arm / phases % states;
            const unsigned rate = arm / (phases * states) % SCALES;
            const unsigned mode = arm / (phases * states * SCALES);
            volatile struct scale_trial *const trial = &scale_rows[visit * count + arm];
            trial->scale.sequence = ++sequence;
            trial->scale.requested = advances[rate];
            /* Gate slot 2 is the unshifted visible window. */
            trial->row.failure = measure(&trial->row, gate[mode * 2], state, phase_delays[phase],
                                         &trial->scale, NULL, HALF_LINE, CLEAR_GATE, BEAM_EDGE);
            r->failures |= trial->row.failure;
            r->complete += !trial->row.failure;
        }
}

static void measure_overlong_arm(volatile typeof(storage) *report, unsigned index,
                                 unsigned mode, unsigned state, uint32_t age, unsigned line,
                                 enum gate_preparation preparation)
{
    volatile struct overlong_trial *const trial = &overlong_rows[index];
    volatile struct row *const row = &trial->row;
    row->reserved = line;
    const enum edge_observer observer = state == CLEAN && age == OHC_BUSY_AGE
        ? PRECISE_COMPARE_EDGE : COMPARE_EDGE;
    row->failure = measure(row, overlong_gates[mode], state, age, NULL, trial, line, preparation, observer);

    if (!row->failure) {
        const volatile struct sample *const s = &row->timing;
        const uint32_t lo = s->start - s->edge_hi, hi = s->start - s->edge_lo;
        const uint32_t first = s->first_store - s->start, prefix = s->first_eight - s->start;
        const uint32_t beam_wait = s->end_beam_count - s->end;
        const uint32_t beam = s->end_beam & 0x3fe;
        if (lo < s->delay || hi < lo || hi - s->delay > 128 ||
            (s->edge_hi - s->edge_lo > 16) ||
            !first || first >= prefix ||
            prefix >= s->end - s->start || s->end - s->start >= 8000 ||
            !beam_wait || beam_wait >= 256 ||
            (s->previous & 0x3fe) != line - 2 || (s->current & 0x3fe) != line ||
            beam < line || beam > line + 8)
            row->failure = BAD_EDGE;

        if (!(trial->refresh[0].value & 0x20000) ||
            ((trial->refresh[0].value ^ trial->refresh[1].value) & ~0x10000))
            row->failure |= BAD_DEVICE;
    }
    report->failures |= row->failure;
    report->complete += !row->failure;
}

static void measure_overlong(volatile typeof(storage) *report)
{
    for (unsigned visit = 0; visit < VISITS; ++visit)
        for (unsigned step = 0; step < OVERLONG_PER_VISIT; ++step) {
            const unsigned arm = visit ? OVERLONG_PER_VISIT - 1 - step : step;
            const bool onset = arm >= OVERLONG_STEADY;
            const unsigned offset = onset ? arm - OVERLONG_STEADY : arm;
            const unsigned cell = onset ? offset % OVERLONG_ONSET : offset;
            const unsigned line = onset ? ONSET_BEFORE + 2 * (offset / OVERLONG_ONSET) : HALF_LINE;
            const unsigned phases = onset ? ONSET_DELAYS : OVERLONG_DELAYS;
            const unsigned mode = cell / (STATES * phases);
            const unsigned state = cell / phases % STATES;
            const uint32_t *const delays = onset ? onset_delays : overlong_delays;
            const unsigned age = delays[cell % phases];
            measure_overlong_arm(report, visit * OVERLONG_PER_VISIT + arm, mode, state, age,
                                 line, CLEAR_GATE);
            if (report->failures)
                return;
        }
}

static void measure_overlong_compact(volatile typeof(storage) *report)
{
    /* The aperture advances within each field, with gate order reciprocal. */
    for (unsigned visit = 0; visit < VISITS; ++visit)
        for (unsigned m = 0; m < OVERLONG_COMPACT_GATES; ++m) {
            const unsigned gate_slot = visit ? OVERLONG_COMPACT_GATES - 1 - m : m;
            const unsigned mode = overlong_compact_gates[gate_slot];
            const enum gate_preparation first = visit || m ? CLEAR_GATE : INITIAL_GATE;
            for (unsigned i = 0; i < OVERLONG_CUTS; ++i) {
                const struct overlong_cut *const cut = &overlong_compact[i];
                const unsigned index = (visit * OVERLONG_COMPACT_GATES + gate_slot) * OVERLONG_CUTS + i;
                measure_overlong_arm(report, index, mode, cut->state, cut->age, cut->line,
                                     i ? HOLD_GATE : first);
                if (i && !overlong_rows[index].row.failure && !overlong_rows[index - 1].row.failure) {
                    const uint32_t ticks = overlong_rows[index].row.timing.edge_hi -
                                           overlong_rows[index - 1].row.timing.edge_hi;
                    unsigned half_lines = cut->line - overlong_compact[i - 1].line;
                    if (ticks < half_lines * 1320 || ticks > half_lines * 1660)
                        report->failures |= BAD_EDGE;
                }
                if (report->failures)
                    return;
            }
        }
}

static bool inside_overlong_busy_cut(const volatile struct sample *s)
{
    return s->edge_hi - s->edge_lo == 1 &&
           s->start - s->edge_hi >= 1009 && s->start - s->edge_lo <= 1011;
}

/* Each edge is bracketed by two timestamps. Subtracting them from start gives a
 * range of possible launch ages. Compare first-store costs only if the two ranges
 * intersect on this visit. */
static bool score_overlong_cut(struct accu_result *result, unsigned rows_per_visit,
                               unsigned probe, unsigned reference, int32_t minimum, int32_t maximum)
{
    for (unsigned visit = 0; visit < VISITS; ++visit) {
        const unsigned base = visit * rows_per_visit;
        const volatile struct sample *const a = &overlong_rows[base + probe].row.timing;
        const volatile struct sample *const b = &overlong_rows[base + reference].row.timing;
        if (a->delay != b->delay || a->start - a->edge_hi > b->start - b->edge_lo ||
            b->start - b->edge_hi > a->start - a->edge_lo)
            return false;

        /* Overlap alone also admits a pair that missed the busy interval
         * together. Require each launch to land inside it. */
        if (a->delay == OHC_BUSY_AGE && (!inside_overlong_busy_cut(a) || !inside_overlong_busy_cut(b)))
            return false;
        const int32_t delta = (int32_t)(a->first_store - a->start) -
                              (int32_t)(b->first_store - b->start);
        accu_timing_check(result, delta, minimum, maximum);
    }
    return true;
}

static void score_overlong(struct accu_result *result, volatile typeof(storage) *report,
                           unsigned expected)
{
    if (report->complete != expected) {
        accu_exact(result, BAD_EDGE, 0);
        return;
    }
    for (unsigned i = 0; i < expected; ++i) {
        const volatile struct row *const row = &overlong_rows[i].row;

        const volatile struct sample *const s = &row->timing;

        /* A resident target costs one Count tick. With no horizontal window or
         * before its onset the miss costs 23–24 ticks. The comparisons below
         * isolate the additional delay during scanout. */
        if (s->target_start == VICTIM_TAG)
            accu_timing_check(result, s->first_store - s->start, 1, 1);
        else if (!row->h_start || row->reserved == ONSET_BEFORE)
            accu_timing_check(result, s->first_store - s->start, 23, 24);
    }

    if (expected == OVERLONG_COMPACT_TRIALS) {
        const unsigned stride = OVERLONG_COMPACT_GATES * OVERLONG_CUTS;
        if (!score_overlong_cut(result, stride, OVERLONG_CUTS, 0, 16, 32))
            accu_exact(result, BAD_EDGE, 0);
        return;
    }
    /* The selected cut witnesses settled scanout contention. The other
     * cuts span the shoulders of that service interval. */
    for (unsigned i = LATE_FIRST; i <= LATE_LAST; ++i) {
        const unsigned settled = CLEAN * OVERLONG_DELAYS + i;
        const unsigned overlong = settled + OVERLONG_GATE * STATES * OVERLONG_DELAYS;
        const int32_t minimum = i == LATE_BUSY ? 16 : -24;
        if (!score_overlong_cut(result, OVERLONG_PER_VISIT, overlong, settled, minimum, 32)) {
            accu_exact(result, BAD_EDGE, 0);
            return;
        }
    }

    const unsigned first = OVERLONG_STEADY + OVERLONG_ONSET + CLEAN * ONSET_DELAYS + ONSET_LATE;
    const unsigned next = first + OVERLONG_ONSET;
    const unsigned overlong_onset = OVERLONG_GATE * STATES * ONSET_DELAYS;
    if (!score_overlong_cut(result, OVERLONG_PER_VISIT, first + overlong_onset, first, -1, 1) ||
        !score_overlong_cut(result, OVERLONG_PER_VISIT, next + overlong_onset, next, -1, 1))
        accu_exact(result, BAD_EDGE, 0);
}
#endif

#ifdef ZERO_FIRST_STORE
static void test_mode(struct accu_result *result, bool compact)
#else
static void test(struct accu_result *result)
#endif
{
    if (get_tv_type() != TV_NTSC) {
#ifdef ZERO_FIRST_STORE
        accu_skip(result, compact ? ACCU_SKIP_TV_REGION : ACCU_SKIP_TARGETED);
#else
        accu_skip(result, ACCU_SKIP_TARGETED);
#endif
        return;
    }
#ifdef ZERO_VICTIM
    if (get_memory_size() != 0x800000u) {
        accu_skip(result, ACCU_SKIP_EXPANSION);
        return;
    }
#endif
#ifdef ZERO_FIRST_STORE
    if (accu_test_argument() == ACCU_KSEG1_DWELL_MODE) {
        /* The other prime is in the reserved pad one 2 KiB page below. */
        accu_kseg1_dwell(result, &memory.data[0], &memory.data[16],
                         &memory.pad[(CACHE_BYTES - 0x800 + 64) / 4]);
        return;
    }
    if (accu_test_argument() == ACCU_VI_H_START_CADENCE) {
        extern void accu_vi_h_start_cadence(struct accu_result *);
        accu_vi_h_start_cadence(result);
        return;
    }

    if (accu_test_argument() == ACCU_VI_H_START_DPC) {
        extern void accu_vi_h_start_dpc(struct accu_result *);
        accu_vi_h_start_dpc(result);
        return;
    }
    if (accu_test_argument() - ACCU_VI_H_START_EDGE_SCOPE <=
        ACCU_VI_H_START_CLEAR - ACCU_VI_H_START_EDGE_SCOPE) {
        extern void accu_vi_h_start_edge(struct accu_result *);
        accu_vi_h_start_edge(result);
        return;
    }
#endif
    if (!accu_probe_claim_ai_video(result))
        return;
#ifdef ZERO_FIRST_STORE
    const bool overlong = compact || accu_test_argument() == ZERO_OVERLONG_GATE;

    if (overlong) {
        C0_WRITE_STATUS(C0_STATUS() & ~1u);
        overlong_saved_mask = *overlong_mask;
        accu_on_cleanup(restore_overlong_irq);
        *overlong_mask = 0x555;
        *overlong_mask = 0x080;
        fence();
        accu_install_code(ACCU_SCRATCH(overlong_code), accu_dcache_zero_overlong_tight_image, OHC_TIGHT_BYTES);
        accu_install_code(ACCU_SCRATCH(overlong_reset), accu_dcache_zero_overlong_reset,
                          ACCU_overlong_reset_BYTES);
    }
#endif
#ifndef ZERO_ORIGIN
#ifdef ZERO_FIRST_STORE
    /* Compact fills the complete framebuffer and primes each victim. */
    if (compact)
        accu_probe_clear_buffers(&memory, sizeof memory);
    else
#endif
    {
        FIXTURE_CLEAR(PROBE_WORKSPACE);
    }
#endif
    size_t capture_bytes = sizeof storage;
#ifdef ZERO_FIRST_STORE
    const bool ring = accu_dcache_zero_profile == ACCU_ZERO_RING;

    const unsigned trials = compact ? OVERLONG_COMPACT_TRIALS : OVERLONG_TRIALS;
    if (overlong)
        capture_bytes = offsetof(typeof(storage), rows) + trials * sizeof(struct overlong_trial);
    else if (accu_dcache_zero_profile)
        capture_bytes = offsetof(typeof(storage), rows) +
                        (ring ? RING_TRIALS : SCALE_TRIALS) * sizeof(struct scale_trial);
#endif
    memset(&storage, 0, capture_bytes);
    data_cache_hit_writeback_invalidate(&storage, capture_bytes);

    volatile typeof(storage) *const r = UncachedAddr(&storage);
    r->magic = MAGIC;
#ifdef ZERO_FIRST_STORE
    if (overlong)
        r->magic = compact ? OVERLONG_COMPACT_MAGIC : OVERLONG_MAGIC;
    else if (accu_dcache_zero_profile)
        r->magic = ring ? RING_MAGIC : SCALE_MAGIC;
#endif
    r->version = 1;
    r->tv = get_tv_type();
#ifdef ZERO_ORIGIN
    r->target = PhysicalAddr(&regions[0].words[TARGET_OFFSET / 4]);
    r->alias = PhysicalAddr(&regions[0].words[VICTIM_OFFSET / 4]);

    const bool placement_ok = PhysicalAddr(regions) == LOW_REGION && get_memory_size() >= LOW_REGION + 2 * REGION_PAIRS * REGION_BYTES;
#else
    r->target = PhysicalAddr(memory.data);
    r->alias = PhysicalAddr(victim);
    const bool placement_ok = true;
#endif
    r->screen = PhysicalAddr(framebuffer);
    r->line = HALF_LINE;
    if (r->tv == TV_NTSC && placement_ok) {
        C0_WRITE_STATUS(C0_STATUS() & ~1u);
#ifdef ZERO_CROSSING
        previous_handler = register_exception_handler(crossing_fault);
        accu_on_cleanup(restore_crossing);
#endif
        uint32_t saved[VI_REGS];
#ifdef ZERO_FIRST_STORE
        if (!compact)
#endif
        {
            for (unsigned i = 0; i < VI_REGS; ++i)
                saved[i] = vi[i];
        }
#ifdef ZERO_ORIGIN
        for (unsigned range = 0; range < 2 * REGION_PAIRS; ++range) {
            volatile uint16_t *const pixels = UncachedAddr(video_buffer(range));
            for (unsigned i = 0; i < 320 * 240; ++i)
                pixels[i] = i / 320 & 16 ? 0x2151 : 0x39ad;
        }
#else
#ifdef ZERO_FIRST_STORE
        volatile uint16_t *const pixels = compact ? framebuffer : UncachedAddr(framebuffer);
#else
        volatile uint16_t *const pixels = UncachedAddr(framebuffer);
#endif
        for (unsigned i = 0; i < 320 * 240; ++i)
            pixels[i] = i / 320 & 16 ? 0x2151 : 0x39ad;
#ifdef ZERO_FIRST_STORE
        if (compact)
            data_cache_hit_writeback(framebuffer, sizeof framebuffer);
#endif
#endif
        fence();

        if (!drain_empty_ai())
            r->failures = BAD_DEVICE;
        else if (!configure_vi(r->vi))
            r->failures = BAD_VIDEO;
        else
#if defined(ZERO_CROSSING)
            measure_crossings(r);
#else
#ifdef ZERO_FIRST_STORE
        if (compact)
            measure_overlong_compact(r);
        else if (overlong)
            measure_overlong(r);
        else if (accu_dcache_zero_profile)
            measure_scales(r, ring);
        else
#endif
#ifdef ZERO_ORIGIN
            for (unsigned step = 0; step < REGION_PAIRS * VISITS * PAIRS; ++step)
#else
            for (unsigned visit = 0; visit < VISITS; ++visit)
#endif
                for (unsigned m = 0; m < MODES; ++m)
                    for (unsigned p = 0; p < PHASES; ++p)
                        for (unsigned s = 0; s < STATES; ++s) {
#ifdef ZERO_ORIGIN
#ifdef ZERO_VICTIM
                            const unsigned visit = step / PAIRS % VISITS;
#else
                            const unsigned visit = step / PAIRS;
#endif
                            const unsigned pair = (step % PAIRS) ^ (visit ? PAIRS - 1 : 0);
#endif
                            const unsigned mode = visit ? MODES - 1 - m : m;
                            const unsigned phase = visit ? PHASES - 1 - p : p;
#ifdef ZERO_FIRST_STORE
                            const unsigned state = visit ? STATES - 1 - s : s;
#else
                            const unsigned state = (s + visit + mode) % STATES;
#endif
#if defined(ZERO_VICTIM)
                            const unsigned region_pair = step / (VISITS * PAIRS);
                            const unsigned region = 2 * region_pair;
                            volatile struct row *const row = &r->rows[region_pair][visit][pair][mode][state][phase];
                            row->failure = measure(row, mode, state, delays[phase], region + (pair >> 2),
                                                   region + ((pair >> 1) & 1), region + (pair & 1));
#elif defined(ZERO_ORIGIN)
                            volatile struct row *const row = &r->rows[visit][pair][mode][state][phase];
                            row->failure = measure(row, mode, state, delays[phase], pair >> 1, pair & 1);
#else
                            volatile struct row *const row = &r->rows[visit][mode][state][phase];
#ifdef ZERO_FIRST_STORE
                                row->failure = measure(row, gate[mode], state, delays[phase],
                                                       NULL, NULL, HALF_LINE, CLEAR_GATE, BEAM_EDGE);
#else
                            row->failure = measure(row, mode, state, delays[phase]);
#endif
#endif
                            r->failures |= row->failure;
                            r->complete += !row->failure;
                        }
#endif
#ifdef ZERO_FIRST_STORE
        /* The compact case restores VI once in its guarded cleanup. */
        if (!compact)
#endif
        {
            if ((vi[0] & 3) && vi[9])
                (void)wait_line(2);
            vi[0] = 0;
            for (unsigned i = 1; i < VI_REGS; ++i)
                if (i != 4)
                    vi[i] = saved[i];
            vi[0] = saved[0];
            fence();
        }
#ifdef ZERO_CROSSING
        restore_refresh();
#endif
    } else {
        r->failures = BAD_REGION;
    }
    r->ready = 1;
    fence();
#ifdef ZERO_FIRST_STORE
    accu_probe_capture(compact ? ZERO_OVERLONG_DEFAULT_ID : PROBE_ID, &storage, capture_bytes);
#else
    accu_probe_capture(PROBE_ID, &storage, capture_bytes);
#endif
    accu_exact(result, r->failures, 0);
#ifdef ZERO_FIRST_STORE
    if (overlong && !r->failures)
        score_overlong(result, r, trials);
#endif
}

#ifdef ZERO_FIRST_STORE
static void test(struct accu_result *result)
{
    test_mode(result, false);
}

static void test_overlong_default(struct accu_result *result)
{
    test_mode(result, true);
}
#endif
