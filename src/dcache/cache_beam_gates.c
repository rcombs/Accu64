#include "cache_beam_copy.h"
#include "cache_probe_short.h"
#include "cache_victim.h"
#include "memory/memory_map.h"
#include "refresh_hw.h"

#include <rdk.h>
#include <string.h>

#define BEAM_LATE(name) __attribute__((section(".text.accu64.after_scopes.beam_gates." #name)))
#define BEAM_TABLE __attribute__((section(".rodata.accu64.after_scopes.beam_gates")))
#define CACHE_PROBE_PLATFORM(name) BEAM_LATE(name)
#define beam_edge beam_first_anchor
#include "cache_probe_short_shared.inc"
#undef beam_edge
#undef CACHE_PROBE_PLATFORM

#define code_area ACCU_SCRATCH_ARRAY(beam_copy_code, uint8_t)
#define source_area ACCU_SCRATCH_ARRAY(beam_copy_source, uint32_t)
#include "cache_beam_lines.inc"
#include "cache_beam_first_base.inc"

enum {
    BEAM_GATES_VERSION = 12,
    RI_REFRESH = 0xa4700010u, RI_ENABLE = 1u << 17, RI_BANK = 1u << 16,
    V_PASS = 0x002501ff, V_EMPTY = 0x03ff0000,
    BAD_REFRESH = 32,
    ARM_DELAY = 1792, ARM_TIMEOUT = 2100, DEMAND_PHASE = 3040,
    VERTICAL_MODES = 2, REFRESH_MODES = 2, GATE_PREDECESSORS = 3, ACCESSES = 2,
};
static const uint32_t phases[] BEAM_TABLE = {2928, 2952, 2976, 3000, 3024};
enum {
    GATE_PHASES = sizeof phases / sizeof *phases,
    GATE_ARMS = REFRESH_MODES * GATE_PHASES * GATE_PREDECESSORS * ACCESSES,
};

struct gate_trial {
    struct first_trial first;
    struct edge entry, next;
    struct bracket gate;
    uint32_t ri_before, ri_during, ri_leave, ri_after;
    uint32_t h_start, v_start, control, sequence;
};

struct gate_guard {
    uint32_t armed;
    exception_handler_t previous;
};

_Static_assert(sizeof(struct gate_trial) == 252 &&
               sizeof(struct gate_trial) <= ACCU_beam_store_trial_BYTES &&
               sizeof(struct gate_guard) <= ACCU_beam_gates_guard_BYTES &&
               sizeof(struct packet) + VISITS * VERTICAL_MODES *
                  (sizeof(struct first_calibration) + GATE_ARMS * sizeof(struct gate_trial)) <= ACCU_probe_packet_BYTES,
               "Beam gates scratch layout and packet size");

#define guard ((volatile struct gate_guard *)UncachedAddr(ACCU_SCRATCH(beam_gates_guard)))

static BEAM_LATE(resume) void restore_gate(void)
{
    const uint32_t saved = guard->armed;
    if (saved) {
        refresh_write(RI_REFRESH, saved);
        guard->armed = 0;
    }
}

static BEAM_LATE(fault) void gate_fault(exception_t *exception)
{
    restore_gate();
    guard->previous(exception);
}

static BEAM_LATE(cleanup) void release_gate(struct accu_result *result)
{
    restore_gate();
    register_exception_handler(guard->previous);
    if (!(refresh_read(RI_REFRESH) & RI_ENABLE) && result->kind != ACCU_FAULT)
        accu_exact(result, BAD_REFRESH, 0);
}

static BEAM_LATE(vertical) bool select_vertical(uint32_t window)
{
    if (!wait_line(522))
        return false;
    vi[10] = window;
    sync_bus();
    /* Cross one full field with the new V_START and H_START closed. */
    return wait_line(0) && wait_line(522) && vi[9] == 0 && vi[10] == window;
}

static inline __attribute__((always_inline)) void wait_gate(uint32_t start, uint32_t delay)
{
    while (TICKS_READ() - start < delay) {}
}

static BEAM_LATE(guards) unsigned check_gate_words(volatile struct first_trial *r, unsigned predecessor,
                                                   bool store)
{
    volatile const struct first_window *const w = &r->timed;
    unsigned errors = (w->tag_before & 0x80) != 0;
    errors += (w->tag_after & 0xffffff80u) != valid_tag(w->addr);
    errors += w->value != (store ? FIRST_NEW : OLD_WORD);
    if (predecessor != FIRST_CAUSE)
        errors += w->pre_value != (predecessor == FIRST_SAME ? FIRST_NEAR : FIRST_REMOTE);
    data_cache_hit_writeback(source_area, sizeof source_area);
    volatile const uint32_t *const backing = UncachedAddr(source_area);
    volatile const uint32_t *const same = UncachedAddr(first_same);
    volatile const uint32_t *const other = UncachedAddr(first_other);
    for (unsigned i = 0; i < 8; ++i)
        errors += backing[i] != (!i && store ? FIRST_NEW : OLD_WORD + i);
    for (unsigned i = 0; i < 4; ++i) {
        errors += same[i] != FIRST_NEAR + i;
        errors += other[i] != FIRST_REMOTE + i;
    }
    r->errors = errors;
    return errors ? BAD_DATA : 0;
}

static BEAM_LATE(measure) __attribute__((noinline, noclone)) unsigned
measure_gate(volatile struct gate_trial *r, size_t length, unsigned predecessor, bool store,
             bool pause, uint32_t phase, uint32_t window)
{
    volatile struct first_trial *const t = &r->first;
    volatile struct first_window *const w = &t->timed;
    devices(t->devices_before);
    if (!quiet(t->devices_before))
        return BAD_DEVICE;

    patch_first(predecessor, store);
    prepare_lines(source_area, false, OLD_WORD);
    volatile uint32_t *const same = UncachedAddr(first_same);
    volatile uint32_t *const other = UncachedAddr(first_other);
    for (unsigned i = 0; i < 4; ++i) {
        same[i] = FIRST_NEAR + i;
        other[i] = FIRST_REMOTE + i;
    }
    sync_bus();
    w->addr = (uintptr_t)source_area;
    w->predecessor = (uintptr_t)(predecessor == FIRST_CAUSE ? vi + 4 : predecessor == FIRST_SAME ? same : other);
    w->phase = DEMAND_PHASE;
    w->lead = DEMAND_PHASE - phase;
    w->timeout = ARM_TIMEOUT;
    w->write_value = FIRST_NEW;
    r->h_start = vi[9];
    r->v_start = vi[10];
    r->control = vi[0];
    t->before = sample();

    if (!beam_first_anchor(&r->entry, FIRST_BASE - 2))
        return BAD_VIDEO;
    /* Fill the instruction lines before measuring or pausing refresh.
     * The warmed body needs to enter while halfline 100 is still readable. */
    for (size_t offset = 0; offset < length; offset += 32)
        __asm__ volatile("cache 0x14,0(%0)" :: "r"(code_area + offset) : "memory");
    wait_gate(r->entry.count.hi, ARM_DELAY);
    const uint32_t before = refresh_read(RI_REFRESH);
    if (!(before & RI_ENABLE))
        return BAD_REFRESH;
    const uint32_t begin = TICKS_READ();
    if (pause) {
        guard->armed = before;
        refresh_write(RI_REFRESH, before & ~RI_ENABLE);
    }
    wait_gate(TICKS_READ(), TICKS_FROM_US(2));
    const uint32_t during = refresh_read(RI_REFRESH);
    const bool correct_gate = !!(during & RI_ENABLE) == !pause;

    bool measured = false;
    if (correct_gate) {
        typedef bool (*run_fn)(volatile struct first_window *);
        measured = ((run_fn)(uintptr_t)code_area)(w);
    }
    const uint32_t leave = refresh_read(RI_REFRESH);
    restore_gate();
    const uint32_t finish = TICKS_READ(), after = refresh_read(RI_REFRESH);

    r->gate = (struct bracket){begin, finish};
    r->ri_before = before;
    r->ri_during = during;
    r->ri_leave = leave;
    r->ri_after = after;
    t->after = sample();
    devices(t->devices_after);
    const bool next = measured && beam_first_anchor(&r->next, FIRST_LINE + 2);
    if (pause) {
        /* Allow at least 512 full refresh opportunities before another pause. */
        wait_gate(finish, TICKS_FROM_MS(45));
    }

    unsigned failed = 0;
    if (!correct_gate || finish - begin >= TICKS_FROM_US(125) ||
        ((before ^ during) & ~(RI_ENABLE | RI_BANK)) ||
        ((during ^ leave) & ~RI_BANK) || ((before ^ after) & ~RI_BANK))
        failed |= BAD_REFRESH;
    if (!quiet(t->devices_after))
        failed |= BAD_DEVICE;
    if (!store_audio_matches(&t->before, false) || !store_audio_matches(&t->after, false))
        failed |= BAD_AUDIO;
    if (!next || r->h_start || r->v_start != window || r->control != VI_MODE ||
        (w->edge.previous & 0x3fe) != FIRST_BASE - 2 || (w->edge.current & 0x3fe) != FIRST_BASE ||
        (w->end_vi & 0x3fe) != FIRST_LINE || (t->after.beam & 0x3fe) != FIRST_LINE)
        failed |= BAD_VIDEO;
    if (!measured)
        return failed;
    const uint32_t opening = w->edge.count.hi;
    if ((!accu_timing_at_most(w->edge.count.hi - w->edge.count.lo, (160) - 1) ||
         !accu_timing_at_most(w->pre.lo - opening - phase, (16) - 1) ||
         !accu_timing_at_most(w->demand.lo - opening - DEMAND_PHASE, (160) - 1) ||
         !accu_timing_at_most(w->pre.hi - w->pre.lo, (160) - 1) ||
         !accu_timing_at_most(w->demand.lo - w->pre.hi, (256) - 1) ||
         !accu_timing_at_most(w->demand.hi - w->demand.lo, (160) - 1) ||
         !accu_timing_at_most(w->end.lo - w->demand.hi, (8) - 1) ||
         !accu_timing_at_most(w->end.hi - w->end.lo, (128) - 1) ||
         !accu_timing_at_most(r->next.count.hi - r->next.count.lo, (160) - 1) ||
         !accu_timing_at_most(r->next.count.hi - opening, (6500) - 1)))
        failed |= BAD_TIMING;
    return failed | check_gate_words(t, predecessor, store);
}

static BEAM_LATE(run) void run_gates(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC || get_memory_size() <= ACCU_BASE_RAM_BYTES) {
        accu_skip(result, 1);
        return;
    }
    if (!accu_cache_probe_claim(result))
        return;
    if (!(refresh_read(RI_REFRESH) & RI_ENABLE)) {
        accu_exact(result, BAD_REFRESH, 0);
        return;
    }
    guard->armed = 0;
    guard->previous = register_exception_handler(gate_fault);
    accu_after_cleanup(release_gate);

    const size_t bytes = sizeof storage + VISITS * VERTICAL_MODES *
                                          (sizeof(struct first_calibration) + GATE_ARMS * sizeof(struct gate_trial));
    memset(&storage, 0, bytes);
    data_cache_hit_writeback_invalidate(&storage, bytes);
    volatile struct packet *const r = UncachedAddr(&storage);
    volatile struct first_calibration *const cal = (volatile void *)r->trials;
    volatile struct gate_trial *const rows = (volatile void *)(cal + VISITS * VERTICAL_MODES);
    volatile struct gate_trial *const live = UncachedAddr(ACCU_SCRATCH(beam_store_trial));
    const size_t length = (uintptr_t)accu_cache_beam_first_work_end - (uintptr_t)accu_cache_beam_first_work;
    r->magic = MAGIC;
    r->version = BEAM_GATES_VERSION;
    r->tv = get_tv_type();
    r->code = (uintptr_t)code_area;
    r->scan = PhysicalAddr(scan_buffer);
    memcpy(code_area, accu_cache_beam_first_work, length);
    data_cache_hit_writeback(code_area, length);
    inst_cache_hit_invalidate(code_area, length);
    for (unsigned i = 0; i < sizeof scan_buffer / sizeof *scan_buffer; ++i)
        scan_buffer[i] = 0x294b;
    data_cache_hit_writeback(scan_buffer, sizeof scan_buffer);
    if (!drain_audio()) {
        r->failed = BAD_AUDIO;
        goto done;
    }
    ai[AI_STATUS] = 0;
    sync_bus();
    if (!configure_video(r) || !video_aperture(false)) {
        r->failed = BAD_VIDEO;
        goto done;
    }

    for (unsigned visit = 0; visit < VISITS; ++visit)
        for (unsigned group = 0; group < VERTICAL_MODES; ++group) {
            const unsigned vertical = group ^ visit;
            const uint32_t window = vertical ? V_PASS : V_EMPTY;
            const unsigned cohort = visit * VERTICAL_MODES + vertical;
            if (!select_vertical(window) || !calibrate_first(&cal[cohort])) {
                r->failed |= BAD_VIDEO;
                goto done;
            }
            for (unsigned step = 0; step < GATE_ARMS; ++step) {
                const unsigned arm = visit ? GATE_ARMS - 1 - step : step;
                const unsigned predecessor = FIRST_CAUSE + arm % GATE_PREDECESSORS;
                const bool store = arm / GATE_PREDECESSORS % ACCESSES;
                const uint32_t phase = phases[arm / (GATE_PREDECESSORS * ACCESSES) % GATE_PHASES];
                const bool pause = arm / (GATE_PREDECESSORS * ACCESSES * GATE_PHASES);
                memset((void *)live, 0, sizeof(*live));
                live->sequence = r->completed + 1;
                live->first.failed = measure_gate(live, length, predecessor, store, pause, phase, window);
                rows[cohort * GATE_ARMS + arm] = *live;
                r->failed |= live->first.failed;
                ++r->completed;
                if (live->first.failed & BAD_REFRESH)
                    goto done;
            }
        }

done:
    sync_bus();
    r->ready = 1;
    sync_bus();
    accu_probe_capture(CACHE_VICTIM_SHORT, &storage, bytes);
    accu_exact_scored(result, r->failed, BAD_TIMING);
}

#include "cache_row_age.inc"

extern void accu_cache_beam_first(struct accu_result *);

BEAM_LATE(dispatch) void accu_cache_beam_first_profile(struct accu_result *result, unsigned scope)
{
    if (scope == ACCU_CACHE_ROW_AGE)
        row_age_scope(result);
    else if (scope == ACCU_CACHE_BEAM_GATES)
        run_gates(result);
    else
        accu_cache_beam_first(result);
}

#undef BEAM_TABLE
#undef BEAM_LATE
