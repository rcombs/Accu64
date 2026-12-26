#include "manual_capture.h"
#include "vi_clock_recorder.h"

static struct accu_saved_trace *vdr_retained;
static uint32_t vdr_serial;
#define VDR_PACKET ((struct vdr_packet *)ACCU_SCRATCH(probe_packet))

_Static_assert(sizeof(struct vdr_sample) == 16 && offsetof(struct vdr_packet, samples) == 308 &&
               sizeof(struct vdr_packet) <= ACCU_probe_packet_BYTES && (unsigned)CLOCK_FIELDS == VDR_FIELDS,
               "Two-hour VI recorder packet");
_Static_assert(CLOCK_EDGES * sizeof(struct clock_edge) <= ACCU_trace_work_BYTES,
               "VI recorder edge brackets fit in the independent trace workspace");

static const void *vdr_raw(unsigned id, size_t *bytes)
{
    if (!vdr_retained || !vdr_retained->raw_id)
        return NULL;
    *bytes = vdr_retained->bytes;
    return vdr_retained->data;
}

static bool vdr_window(struct vdr_sample *sample, uint64_t epoch)
{
    struct clock_edge *const edges = (void *)ACCU_SCRATCH(trace_work);
    typedef unsigned (*clock_poll)(struct clock_edge *, unsigned);
    const uint32_t sr = C0_STATUS();
    C0_WRITE_STATUS(sr & ~1u);
    struct leap_edge warmup;
    const bool ready = leap_edge_at(&warmup, 16);
    uint8_t *const code = ACCU_SCRATCH(clock_poll);
    for (unsigned i = 0; i < ACCU_clock_poll_BYTES; i += 32)
        __asm__ volatile("cache 0x14,0(%0)" :: "r"(code + i) : "memory");
    __asm__ volatile("sync" ::: "memory");
    unsigned count = ready ? ((clock_poll)ACCU_SCRATCH(clock_poll))(edges, CLOCK_EDGES) : 0;
    C0_WRITE_STATUS(sr);
    if (count != CLOCK_EDGES)
        return false;
    for (unsigned i = 0; i < count; ++i) {
        const struct clock_edge *const e = &edges[i];
        if (e->before > 524 || e->after != (e->before == 524 ? 0 : e->before + 2) ||
            e->hi - e->lo >= 1024 || (i && e->before != edges[i - 1].after))
            return false;
    }
    uint32_t lo = 0, hi = UINT32_MAX, outer_lo = UINT32_MAX, outer_hi = 0;
    for (unsigned i = 0; i < CLOCK_PAIRS; ++i) {
        const struct clock_edge *const a = &edges[i], *const b = a + CLOCK_SPAN;
        const uint32_t lower = b->lo - a->hi - 1, upper = b->hi - a->lo + 1;
        if (!lower || lower > upper || upper >= (1u << 24))
            return false;
        if (lower > lo) lo = lower;
        if (upper < hi) hi = upper;
        if (lower < outer_lo) outer_lo = lower;
        if (upper > outer_hi) outer_hi = upper;
    }
    sample->opening = edges[0].lo - (uint32_t)epoch;
    sample->aperture = edges[0].hi - edges[0].lo;
    if (lo > hi) {
        lo = outer_lo;
        hi = outer_hi;
        sample->aperture |= VDR_DISJOINT;
    }
    sample->lo = lo;
    sample->hi = hi;
    return true;
}

static void vdr_finish(struct accu_result *out)
{
    struct vdr_packet *const p = VDR_PACKET;
    const uint64_t epoch = ((uint64_t)p->start_hi << 32) | p->start_lo;
    const uint64_t end = get_ticks();
    const uint64_t elapsed = end - epoch;
    p->elapsed_hi = elapsed >> 32;
    p->elapsed_lo = elapsed;
    p->wraps = (end >> 32) - p->start_hi;
    if (!p->reason) {
        p->reason = ACCU_CAPTURE_FAULT;
        p->flags |= VDR_INTERRUPTED;
    }
    leap_vi_snapshot(p->restored);
    for (unsigned i = 0; i < VI_REGS; ++i)
        if (i != 4 && p->restored[i] != saved[i])
            p->flags |= VDR_BAD_RESTORE;
    if (!p->count || p->gaps == p->count)
        p->flags |= VDR_BAD_EDGE;
    vdr_fit_trace(p, ACCU_SCRATCH(trace_work));
    const size_t bytes = offsetof(struct vdr_packet, samples) + p->count * sizeof p->samples[0];
    vdr_retained->bytes = bytes;
    vdr_retained->raw_id = VDR_ID;
    vdr_retained->argument = accu_test_selected_argument;
    vdr_retained->failed = p->flags || out->kind == ACCU_FAULT;
    memcpy(vdr_retained->data, p, bytes);
    data_cache_hit_writeback(vdr_retained->data, bytes);
    accu_probe_capture(VDR_ID, vdr_retained->data, bytes);
    if (out->kind == ACCU_FAULT)
        return;
    if (p->flags)
        accu_exact(out, p->flags, 0);
    else
        clock_ratio(out, p->vi_hz, VDR_FIELDS, p->samples[0].lo, p->samples[0].hi);
    vdr_retained->kind = out->kind;
}

static void vdr_record(struct accu_result *out)
{
    const unsigned tv = get_tv_type();
    if (tv != TV_NTSC && tv != TV_PAL) {
        accu_skip(out, ACCU_SKIP_TV_REGION);
        return;
    }
    if (!vdr_retained)
        vdr_retained = accu_saved_trace_reserve(VDR_ID, sizeof(struct vdr_packet), true);
    if (!vdr_retained) {
        accu_exact(out, VDR_INTERRUPTED, 0);
        return;
    }
    vdr_retained->raw_id = 0;
    struct vdr_packet *const p = VDR_PACKET;
    memset(p, 0, offsetof(struct vdr_packet, samples));
    p->magic = VDR_MAGIC;
    p->version = 1;
    p->id = VDR_ID;
    p->limit_seconds = accu_test_selected_argument ? accu_test_selected_argument : VDR_MAX_SECONDS;
    p->tv = tv;
    p->vi_hz = tv == TV_PAL ? CLOCK_PAL_HZ : CLOCK_NTSC_HZ;
    p->count_hz = VDR_COUNT_HZ;
    p->lines = VDR_FIELD_LINES;
    p->line_clocks = VDR_LINE_CLOCKS;
    p->fields = VDR_FIELDS;
    p->step = VDR_STEP;
    p->serial = ++vdr_serial;
    p->rom_crc1 = io_read(0x10000010);
    p->rom_crc2 = io_read(0x10000014);
    p->reset = sys_reset_type();

    leap_vi_snapshot(saved);
    accu_on_cleanup(restore_video);
    accu_install_code(ACCU_SCRATCH(clock_poll), vi_clock_poll_image, ACCU_clock_poll_BYTES);
    const uint64_t epoch = get_ticks();
    p->start_hi = epoch >> 32;
    p->start_lo = epoch;
    accu_after_cleanup(vdr_finish);
    program_video(0);
    vi[0] = LEAP_CONTROL;
    __asm__ volatile("sync" ::: "memory");
    leap_vi_snapshot(p->programmed);
    const uint32_t leap = (LEAP_H << 16) | LEAP_H;
    if (!leap_mode_echo(p->programmed, LEAP_H, leap)) {
        p->flags |= VDR_BAD_MODE;
        return;
    }

    const uint64_t cap = (uint64_t)p->limit_seconds * VDR_COUNT_HZ;
    uint64_t next = 0;
    unsigned announced = 0;
    int32_t latest_ppb = 0;
    for (;;) {
        const uint64_t elapsed = get_ticks() - epoch;
        if (elapsed >= cap) {
            p->reason = ACCU_CAPTURE_CAP;
            break;
        }
        if (elapsed >= next) {
            struct vdr_sample row = {.opening = (uint32_t)next};
            if (elapsed >= next + VDR_STEP) {
                row.aperture = VDR_MISSED;
                p->flags |= VDR_BAD_SCHEDULE;
            } else if (!vdr_window(&row, epoch)) {
                row.aperture = VDR_NO_EDGE;
                p->flags |= VDR_BAD_EDGE;
            } else {
                struct accu_result rate;
                clock_ratio(&rate, p->vi_hz, VDR_FIELDS, row.lo, row.hi);
                latest_ppb = rate.value;
                if (rate.kind != ACCU_OBSERVED ||
                    (uint32_t)(row.opening - (uint32_t)next) >= VDR_STEP)
                    p->flags |= VDR_BAD_SCHEDULE;
            }
            if (row.aperture & (VDR_MISSED | VDR_NO_EDGE))
                ++p->gaps;
            p->samples[p->count++] = row;
            next += VDR_STEP;
            const unsigned seconds = elapsed / VDR_COUNT_HZ;
            if (p->count == 1 || seconds >= announced + 10) {
                accu_capture_progress(VDR_ID, seconds, p->limit_seconds,
                                      p->count - p->gaps, latest_ppb);
                announced = seconds;
            }
        } else {
            const enum accu_capture_stop command = accu_capture_poll();
            if (command != ACCU_CAPTURE_RUNNING) {
                p->reason = command;
                break;
            }
            wait_ms(15);
        }
    }
    leap_vi_snapshot(p->final);
    if (!leap_mode_echo(p->final, LEAP_H, leap))
        p->flags |= VDR_BAD_MODE;
    if (p->reason == ACCU_CAPTURE_CAP && p->count != 2 * p->limit_seconds)
        p->flags |= VDR_BAD_SCHEDULE;
}

static const struct accu_parameter_range vdr_ranges[] = {
    {3, 3, 1, "3 seconds"},
    {10, 10, 1, "10 seconds"},
    {30, 30, 1, "30 seconds"},
    {300, 300, 1, "5 minutes"},
};
static const struct accu_parameters vdr_parameters = {
    .ranges = vdr_ranges, .range_count = sizeof vdr_ranges / sizeof *vdr_ranges,
};
static const struct accu_trace_action vdr_trace = {
    .name = "last", .label = "Last", .kind = ACCU_TRACE_RETAINED,
};
static const struct accu_detail vdr_detail = {"Initial CPU/VI ppm", ACCU_DETAIL_SIGNED_MILLI};
const struct accu_test_meta accu_meta_vdr = {
    .parameters = &vdr_parameters, .capture = vdr_raw, .detail = &vdr_detail, .trace = &vdr_trace,
};

#undef VDR_PACKET
