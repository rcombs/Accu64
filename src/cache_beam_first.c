#include "cache_beam_copy.h"
#include "cache_probe_short.h"
#include "cache_victim.h"

#include <libdragon.h>
#include <string.h>

#define BEAM_LATE(name) __attribute__((section(".text.accu64.after_timing.beam_first." #name)))
#define CACHE_PROBE_PLATFORM(name) BEAM_LATE(name)
#define beam_edge beam_first_anchor
#include "cache_probe_short_shared.inc"
#undef beam_edge
#undef CACHE_PROBE_PLATFORM

#define code_area ACCU_SCRATCH_ARRAY(beam_copy_code, uint8_t)
#define source_area ACCU_SCRATCH_ARRAY(beam_copy_source, uint32_t)
#include "cache_beam_lines.inc"

enum { SOURCE_STATES = 2 };
enum {
    BEAM_FIRST_VERSION = 11,
    FIRST_BASE = 102, FIRST_LINE = 104,
    FIRST_CAL_BEFORE = 98, FIRST_CAL_AFTER = 114,
    FIRST_CAL_LINES = (FIRST_CAL_AFTER - FIRST_CAL_BEFORE) / 2,
};
enum { FIRST_VI, FIRST_CAUSE, FIRST_SAME, FIRST_OTHER, FIRST_SAME_AGED, FIRST_OTHER_AGED, FIRST_PREDECESSORS };
enum { FIRST_PHASES = 2, FIRST_CELLS = FIRST_PHASES * FIRST_PREDECESSORS * 2 * SOURCE_STATES };
#define FIRST_NEW UINT32_C(0x13579be0)
#define FIRST_NEAR UINT32_C(0x518a6d24)
#define FIRST_REMOTE UINT32_C(0xc523489a)
#define first_same ACCU_SCRATCH_ARRAY(beam_first_same, uint32_t)
#define first_other ACCU_SCRATCH_ARRAY(beam_first_other, uint32_t)

extern const uint8_t accu_cache_beam_first_work[], accu_cache_beam_first_work_end[];
extern const uint8_t accu_cache_beam_first_pre_slot[], accu_cache_beam_first_demand_slot[];
extern const uint8_t accu_cache_beam_first_cause[], accu_cache_beam_first_sw[];

struct first_calibration {
    struct edge begin, end;
    uint32_t period_lo, period_hi;
};

struct first_window {
    uint32_t addr, predecessor, phase, lead, timeout, write_value;
    uint32_t tag_before, tag_after;
    struct edge edge;
    struct bracket pre;
    uint32_t pre_value;
    struct bracket demand;
    uint32_t value;
    struct bracket end;
    uint32_t end_vi;
};

struct first_trial {
    struct first_window timed;
    struct sound before, after;
    uint32_t devices_before[DEVICES], devices_after[DEVICES];
    uint32_t errors, failed;
};

_Static_assert(offsetof(struct first_window, tag_before) == BEAM_FIRST_TAG_BEFORE &&
               offsetof(struct first_window, edge) == BEAM_FIRST_EDGE &&
               offsetof(struct first_window, pre) == BEAM_FIRST_PRE &&
               offsetof(struct first_window, demand) == BEAM_FIRST_DEMAND &&
               offsetof(struct first_window, end) == BEAM_FIRST_END &&
               sizeof(struct first_window) == BEAM_FIRST_WINDOW_BYTES &&
               sizeof(struct first_trial) == 180 &&
               sizeof(struct first_trial) <= ACCU_beam_store_trial_BYTES &&
               sizeof(struct packet) + sizeof(struct first_calibration) +
                   VISITS * FIRST_CELLS * sizeof(struct first_trial) <= ACCU_probe_packet_BYTES,
               "Beam first-access packet and assembly layout");
_Static_assert((ACCU_beam_copy_source_OFFSET >> 11) == (ACCU_beam_first_same_OFFSET >> 11) &&
               (ACCU_beam_first_same_OFFSET >> 11) != (ACCU_beam_first_other_OFFSET >> 11) &&
               (ACCU_beam_first_same_OFFSET % 2048) == (ACCU_beam_first_other_OFFSET % 2048),
               "Matched RDRAM page offsets for the first-access predecessor");

static BEAM_LATE(first_patch) void patch_first(unsigned predecessor, bool store)
{
    const size_t pre = (uintptr_t)accu_cache_beam_first_pre_slot - (uintptr_t)accu_cache_beam_first_work;
    const size_t demand = (uintptr_t)accu_cache_beam_first_demand_slot - (uintptr_t)accu_cache_beam_first_work;
    const uint8_t *pre_code = predecessor == FIRST_CAUSE ? accu_cache_beam_first_cause
                                                         : accu_cache_beam_first_pre_slot;
    const uint8_t *demand_code = store ? accu_cache_beam_first_sw : accu_cache_beam_first_demand_slot;
    memcpy(code_area + pre, pre_code, 4);
    memcpy(code_area + demand, demand_code, 4);
    data_cache_hit_writeback(code_area + pre, demand - pre + 4);
    inst_cache_hit_invalidate(code_area + pre, demand - pre + 4);
}

static BEAM_LATE(first_calibrate) bool calibrate_first(volatile struct first_calibration *cal)
{
    if (!beam_first_anchor(&cal->begin, FIRST_CAL_BEFORE) ||
        !beam_first_anchor(&cal->end, FIRST_CAL_AFTER))
        return false;
    cal->period_lo = (cal->end.count.lo - cal->begin.count.hi) / FIRST_CAL_LINES;
    cal->period_hi = (cal->end.count.hi - cal->begin.count.lo + FIRST_CAL_LINES - 1) / FIRST_CAL_LINES;
    return cal->period_lo >= 2800 && cal->period_hi <= 3100 &&
           cal->period_hi - cal->period_lo < 64;
}

static BEAM_LATE(first_measure) __attribute__((noinline, noclone)) uint32_t
measure_first(volatile struct first_trial *trial, uint32_t period_hi, size_t length,
              unsigned predecessor, uint32_t phase, bool store, bool warm)
{
    volatile struct first_window *const w = &trial->timed;
    devices(trial->devices_before);
    if (!quiet(trial->devices_before))
        return BAD_DEVICE;
    patch_first(predecessor, store);
    prepare_lines(source_area, warm, OLD_WORD);
    volatile uint32_t *const same = UncachedAddr(first_same);
    volatile uint32_t *const other = UncachedAddr(first_other);
    for (unsigned i = 0; i < 4; ++i) {
        same[i] = FIRST_NEAR + i;
        other[i] = FIRST_REMOTE + i;
    }
    sync_bus();

    const bool ram = predecessor >= FIRST_SAME;
    const bool near = predecessor == FIRST_SAME || predecessor == FIRST_SAME_AGED;
    w->addr = (uintptr_t)source_area;
    w->predecessor = (uintptr_t)(ram ? (near ? same : other) : vi + 4);
    w->phase = phase;
    w->lead = predecessor >= FIRST_SAME_AGED ? 128 : ram ? 32 : 20;
    w->timeout = TICKS_FROM_MS(40);
    w->write_value = FIRST_NEW;
    trial->before = sample();
    for (size_t offset = 0; offset < length; offset += 32)
        __asm__ volatile("cache 0x14,0(%0)" :: "r"(code_area + offset) : "memory");
    typedef bool (*run_fn)(volatile struct first_window *);
    const bool observed = ((run_fn)(uintptr_t)code_area)(w);
    trial->after = sample();
    devices(trial->devices_after);
    unsigned failed = 0;
    if (!quiet(trial->devices_after))
        failed |= BAD_DEVICE;
    if (!store_audio_matches(&trial->before, false) || !store_audio_matches(&trial->after, false))
        failed |= BAD_AUDIO;
    if (!observed)
        return failed | BAD_VIDEO;

    if ((w->edge.previous & 0x3fe) != FIRST_BASE - 2 || (w->edge.current & 0x3fe) != FIRST_BASE ||
        (w->end_vi & 0x3fe) != FIRST_LINE || (trial->after.beam & 0x3fe) != FIRST_LINE || vi[9] ||
        (predecessor == FIRST_VI && (w->pre_value & 0x3fe) != FIRST_LINE))
        failed |= BAD_VIDEO;
    const uint32_t opening = w->edge.count.hi;
    if (w->edge.count.hi - w->edge.count.lo >= 128 || w->demand.lo - opening < period_hi ||
        w->demand.lo - opening - phase >= 48 ||
        w->pre.lo - opening - (phase - w->lead) >= 16 ||
        w->pre.hi - w->pre.lo >= 128 || w->demand.lo - w->pre.hi >= 256 ||
        w->demand.hi - w->demand.lo >= 256 || w->end.lo - w->demand.hi >= 8 ||
        w->end.hi - w->end.lo >= 128)
        failed |= BAD_TIMING;

    unsigned errors = 0;
    errors += (warm ? (w->tag_before & 0xffffff80u) != valid_tag(w->addr) : (w->tag_before & 0x80) != 0);
    errors += (w->tag_after & 0xffffff80u) != valid_tag(w->addr);
    errors += w->value != (store ? FIRST_NEW : OLD_WORD);
    errors += ram && w->pre_value != (near ? FIRST_NEAR : FIRST_REMOTE);
    data_cache_hit_writeback(source_area, sizeof source_area);
    volatile const uint32_t *const backing = UncachedAddr(source_area);
    for (unsigned i = 0; i < 8; ++i)
        errors += backing[i] != (!i && store ? FIRST_NEW : OLD_WORD + i);
    for (unsigned i = 0; i < 4; ++i) {
        errors += same[i] != FIRST_NEAR + i;
        errors += other[i] != FIRST_REMOTE + i;
    }
    trial->errors = errors;
    return failed | (errors ? BAD_DATA : 0);
}

BEAM_LATE(first_run) void accu_cache_beam_first(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC || get_memory_size() <= ACCU_BASE_RAM_BYTES) {
        accu_skip(result, 1);
        return;
    }
    if (!accu_cache_probe_claim(result))
        return;
    const size_t bytes = sizeof storage + sizeof(struct first_calibration) +
                         VISITS * FIRST_CELLS * sizeof(struct first_trial);
    memset(&storage, 0, bytes);
    data_cache_hit_writeback_invalidate(&storage, bytes);
    volatile struct packet *const r = UncachedAddr(&storage);
    volatile struct first_calibration *const cal = (volatile void *)r->trials;
    volatile struct first_trial *const rows = (volatile void *)(cal + 1);
    const size_t length = (uintptr_t)accu_cache_beam_first_work_end - (uintptr_t)accu_cache_beam_first_work;
    r->magic = MAGIC;
    r->version = BEAM_FIRST_VERSION;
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
    if (!configure_video(r) || !video_aperture(false) || !calibrate_first(cal)) {
        r->failed = BAD_VIDEO;
        goto done;
    }

    static const uint32_t phases[FIRST_PHASES] __attribute__((section(".rodata.accu64.after_timing.beam_first"))) = {
        3008, 3120,
    };
    volatile struct first_trial *const live = UncachedAddr(ACCU_SCRATCH(beam_store_trial));
    for (unsigned visit = 0; visit < VISITS; ++visit)
        for (unsigned step = 0; step < FIRST_CELLS; ++step) {
            const unsigned arm = visit ? FIRST_CELLS - 1 - step : step;
            const unsigned predecessor = arm % FIRST_PREDECESSORS;
            const bool store = arm / FIRST_PREDECESSORS % 2 == 1;
            const bool warm = arm / (FIRST_PREDECESSORS * 2) % SOURCE_STATES;
            const unsigned phase = arm / (FIRST_PREDECESSORS * 2 * SOURCE_STATES);
            memset((void *)live, 0, sizeof(*live));
            live->failed = measure_first(live, cal->period_hi, length, predecessor, phases[phase], store, warm);
            rows[visit * FIRST_CELLS + arm] = *live;
            r->failed |= live->failed;
            r->completed++;
        }

done:
    sync_bus();
    r->ready = 1;
    sync_bus();
    accu_probe_capture(CACHE_VICTIM_SHORT, &storage, bytes);
    accu_exact(result, r->failed, 0);
}
