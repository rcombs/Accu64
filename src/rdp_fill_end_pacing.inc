#include "rdp_fill_end_pacing_layout.h"

#define FEP_CODE __attribute__((cold, noipa, section(".text.accu64.after_scopes.final.26.fill_end")))
#define FEP_DATA __attribute__((section(".rodata.accu64.after_scopes.final.26.fill_end")))

enum { FEP_STOPPED, FEP_CLOSED, FEP_VISIBLE, FEP_MODES };
enum { FEP_CURRENT, FEP_CMD, FEP_PIPE, FEP_IRQ, FEP_OBSERVERS };
enum {
    FEP_MAGIC = 0x46455031, /* FEP1 */
    FEP_ROWS = 2 * FEP_MODES * 2 * FEP_OBSERVERS,
    FEP_SETUP = 1, FEP_OFFER = 2, FEP_EDGE = 4, FEP_TERMINAL = 8, FEP_COLOR = 16,
    FEP_PIPE_BUSY = 0x20,
    FEP_GUARD = 0x19a719a7,
};

struct fep_plan {
    uint32_t address, mask, wanted, line;
    uint32_t ends[RDP_VI_OFFERS], stop, dwell;
};

struct fep_trace {
    uint32_t epoch;
    struct rdp_vi_bracket beam;
    uint32_t launch_vi;
    struct rdp_vi_bracket offers[RDP_VI_OFFERS], edge;
    uint32_t prior, observed, cause;
    struct rdp_vi_bracket stop;
    uint32_t run_vi, run_control;
    struct rdp_vi_bracket cause_irq;
};

struct fep_work {
    struct fep_plan plan;
    struct fep_trace trace;
    uint32_t saved_mask;
};

struct fep_row {
    uint32_t repeat, mode, paced, observer, failed;
    uint32_t control, h_start, v_start, origin, width, x_scale, y_scale;
    uint32_t sp, ai_len, ai_status, pi, si, ri_before, ri_after;
    struct fep_trace trace;
    struct rdp_vi_bracket settled;
    uint32_t start, end, current, status, raw_mi, after_ack;
    uint32_t colors[5], guards[2], list_hash;
};

struct fep_report {
    uint32_t magic, version, count, complete, failed, stride, start, end;
    uint32_t color, scanout, code, write, read, step, list_hash;
    struct rdp_vi_bracket field;
    struct fep_row rows[FEP_ROWS];
};

#define fep_work (*(struct fep_work *)ACCU_SCRATCH(fill_end_work))
#define fep_packet (*(struct fep_report *)ACCU_SCRATCH(probe_packet))

ACCU_SCRATCH_CHECK(fill_end_code, 0x400, 32);
ACCU_SCRATCH_CHECK(fill_end_work, 0x90, 16);
_Static_assert(ACCU_timed_scanout_OFFSET + ACCU_timed_scanout_BYTES == ACCU_timed_pixels_OFFSET &&
               ACCU_timed_pixels_OFFSET + ACCU_timed_pixels_BYTES == ACCU_timed_commands_OFFSET,
               "Immediate guards bracket the fill surface");
_Static_assert(sizeof fep_work <= ACCU_fill_end_work_BYTES &&
               sizeof fep_packet <= ACCU_probe_packet_BYTES &&
               offsetof(struct fep_plan, address) == FEP_PLAN_ADDRESS &&
               offsetof(struct fep_plan, mask) == FEP_PLAN_MASK &&
               offsetof(struct fep_plan, wanted) == FEP_PLAN_WANTED &&
               offsetof(struct fep_plan, line) == FEP_PLAN_LINE &&
               offsetof(struct fep_plan, ends) == FEP_PLAN_ENDS &&
               offsetof(struct fep_plan, stop) == FEP_PLAN_STOP &&
               offsetof(struct fep_plan, dwell) == FEP_PLAN_DWELL &&
               offsetof(struct fep_trace, epoch) == FEP_TRACE_EPOCH &&
               offsetof(struct fep_trace, beam) == FEP_TRACE_BEAM &&
               offsetof(struct fep_trace, launch_vi) == FEP_TRACE_VI &&
               offsetof(struct fep_trace, offers) == FEP_TRACE_OFFERS &&
               offsetof(struct fep_trace, edge) == FEP_TRACE_EDGE &&
               offsetof(struct fep_trace, prior) == FEP_TRACE_RAW &&
               offsetof(struct fep_trace, cause) == FEP_TRACE_CAUSE &&
               offsetof(struct fep_trace, stop) == FEP_TRACE_STOP &&
               offsetof(struct fep_trace, run_vi) == FEP_TRACE_RUN_VI &&
               offsetof(struct fep_trace, run_control) == FEP_TRACE_CONTROL &&
               offsetof(struct fep_trace, cause_irq) == FEP_TRACE_IRQ &&
               sizeof(struct fep_row) == 232 && offsetof(struct fep_report, rows) == 68 &&
               FEP_STEP == PACED_STEP, "Fixed fill offer timing layout");

extern const uint32_t accu_fill_end_pacing[], accu_fill_end_pacing_end[];
extern const uint32_t accu_fill_end_write[], accu_fill_end_read[];

static volatile uint32_t *const fep_mi_mask = (void *)0xa430000cu;
#define fep_saved_mask (fep_work.saved_mask)

static const uint32_t fep_vi_mode[14] FEP_DATA = {
    PACED_VI_CONTROL, 0, PACED_WIDTH, 1023, 0, 0x03e52239, 0x20d, 0xc15,
    0x0c150c15, 0, 0x002501ff, 0x000e0204, 0x200, 0x400,
};
static const unsigned fep_color_words[5] FEP_DATA = {
    0, PACED_WIDTH / 2 - 1, PACED_WIDTH * (PACED_HEIGHT / 2) / 2,
    PACED_WIDTH * (PACED_HEIGHT - 1) / 2, PACED_WIDTH * PACED_HEIGHT / 2 - 1,
};

static FEP_CODE uint32_t fep_command_hash(void)
{
    volatile const uint32_t *const commands = UncachedAddr(timed_commands);
    uint32_t hash = 2166136261u;
    for (unsigned i = 0; i < PACED_COMMAND_WORDS; ++i)
        hash = (hash ^ commands[i]) * 16777619u;
    return hash;
}

static FEP_CODE void fep_restore(void)
{
    uint32_t command = 0;
    for (unsigned i = 0; i < 6; ++i)
        command |= (fep_saved_mask & (1u << i) ? 2u : 1u) << (2 * i);
    *fep_mi_mask = command;
    restore_paced();
}

static FEP_CODE bool fep_wait_line(unsigned line)
{
    const uint32_t opening = TICKS_READ();
    do {
        if ((paced_vi[4] & 0x3feu) == line)
            return true;
    } while (TICKS_READ() - opening < TICKS_FROM_MS(40));
    return false;
}

static FEP_CODE bool fep_active_beam(void)
{
    if (paced_vi[0] & 3u)
        return true;
    paced_vi[0] = PACED_VI_CONTROL;
    dma_barrier();
    return fep_wait_line(2) && fep_wait_line(0) && fep_wait_line(2);
}

static FEP_CODE bool fep_settled_vi(unsigned mode)
{
    if (!fep_active_beam() || !fep_wait_line(522) ||
        !accu_vi_start_scanout(PACED_VI_CONTROL, mode == FEP_VISIBLE ? PACED_VI_H : 0, fep_vi_mode[10]))
        return false;
    return fep_wait_line(2) && fep_wait_line(0) && fep_wait_line(2);
}

static FEP_CODE bool fep_line_edge(struct rdp_vi_bracket *stamp)
{
    if (!fep_wait_line(FILL_PHASE - 2))
        return false;
    const uint32_t opening = TICKS_READ();
    stamp->lo = opening;
    do {
        const uint32_t before = TICKS_READ();
        if ((paced_vi[4] & 0x3feu) == FILL_PHASE) {
            stamp->hi = TICKS_READ();
            return true;
        }
        stamp->lo = before;
    } while (TICKS_READ() - opening < TICKS_FROM_MS(40));
    return false;
}

static FEP_CODE bool fep_measure_field(struct rdp_vi_bracket *field)
{
    struct rdp_vi_bracket a, b;
    if (!fep_line_edge(&a) || !fep_line_edge(&b))
        return false;
    field->lo = b.lo - a.hi;
    field->hi = b.hi - a.lo;
    return field->lo >= 770000 && field->hi <= 800000 && field->hi - field->lo <= 128;
}

static FEP_CODE bool fep_prime(uint32_t start)
{
    if (*mi_interrupt & MI_DP)
        return false;
    dpc[DPC_START] = start;
    dma_barrier();
    dpc[DPC_END] = start;
    dma_barrier();
    const uint32_t opening = TICKS_READ();
    while (dpc[DPC_CURRENT] != start || dpc[DPC_STATUS] & DPC_BUSY)
        if (TICKS_READ() - opening >= TICKS_FROM_MS(10))
            return false;
    dpc[DPC_START] = start;
    dma_barrier();
    return true;
}

static FEP_CODE bool fep_capture(struct fep_row *r, uint32_t start, uint32_t end, uint32_t scanout,
                                 uint32_t field_dwell, bool require_negative)
{
    r->control = paced_vi[0];
    r->h_start = paced_vi[9];
    r->v_start = paced_vi[10];
    r->origin = paced_vi[1];
    r->width = paced_vi[2];
    r->x_scale = paced_vi[12];
    r->y_scale = paced_vi[13];
    r->sp = *sp_status;
    r->ai_len = paced_ai[2];
    r->ai_status = paced_ai[3];
    r->pi = *(volatile const uint32_t *)0xa4600010u;
    r->si = *(volatile const uint32_t *)0xa4800018u;
    r->ri_before = *(volatile const uint32_t *)0xa4700010u;
    if (r->control != PACED_VI_CONTROL || r->h_start != (r->mode == FEP_VISIBLE ? PACED_VI_H : 0) ||
        r->v_start != fep_vi_mode[10] || r->origin != scanout || r->width != PACED_WIDTH ||
        r->x_scale != fep_vi_mode[12] || r->y_scale != fep_vi_mode[13] || (r->sp & 0xfu) != 1 ||
        r->ai_len || (r->ai_status & 0xc0000000u) || ((r->pi | r->si) & 3) || *fep_mi_mask != MI_DP ||
        !fep_prime(start)) {
        r->failed = FEP_SETUP;
        r->start = dpc[DPC_START];
        r->end = dpc[DPC_END];
        r->current = dpc[DPC_CURRENT];
        r->status = dpc[DPC_STATUS];
        r->raw_mi = *mi_interrupt;
        return false;
    }

    struct fep_plan plan = {.line = FILL_PHASE};
    if (r->mode == FEP_STOPPED) {
        /* Pixel type zero stops the hardware beam readback. Use a measured
           whole field after the real line-192 anchor as the stopped dwell. */
        plan.stop = PACED_VI_CONTROL & ~3u;
        plan.dwell = field_dwell;
    }
    switch (r->observer) {
    case FEP_CURRENT:
        plan.address = (uintptr_t)&dpc[DPC_CURRENT];
        plan.mask = UINT32_MAX;
        plan.wanted = end;
        break;
    case FEP_CMD:
    case FEP_PIPE:
        plan.address = (uintptr_t)&dpc[DPC_STATUS];
        plan.mask = r->observer == FEP_CMD ? COMMAND_BUSY : FEP_PIPE_BUSY;
        break;
    case FEP_IRQ:
        plan.address = (uintptr_t)mi_interrupt;
        plan.mask = MI_DP;
        plan.wanted = MI_DP;
        break;
    }
    if (r->paced) {
        for (unsigned i = 0; i < RDP_VI_OFFERS; ++i)
            plan.ends[i] = start + 4 * offer_words[i];
    } else {
        plan.ends[0] = end;
    }
    fep_work.plan = plan;
    fep_work.trace = (struct fep_trace){0};
    typedef void (*runner)(const struct fep_plan *, struct fep_trace *, const void *);
    const void *const code = ACCU_SCRATCH(fill_end_code);
    paced_inflight = true;
    ((runner)(uintptr_t)code)(&fep_work.plan, &fep_work.trace, code);
    r->trace = fep_work.trace;

    const struct fep_trace *const t = &r->trace;
    if ((t->launch_vi & 0x3feu) != FILL_PHASE || t->beam.hi - t->beam.lo > 128 ||
        t->run_control != (plan.stop ? plan.stop : PACED_VI_CONTROL))
        r->failed |= FEP_SETUP;
    if (plan.stop) {
        if (t->stop.hi - t->stop.lo > 128 || t->stop.lo - t->beam.hi > 128 ||
            t->epoch - t->stop.hi < plan.dwell || t->epoch - t->stop.hi > plan.dwell + 128)
            r->failed |= FEP_SETUP;
    } else if ((t->run_vi & 0x3feu) != FILL_PHASE || t->stop.hi) {
        r->failed |= FEP_SETUP;
    }
    for (unsigned i = 0; i < RDP_VI_OFFERS; ++i) {
        if (t->offers[i].lo < PACED_STEP * i || t->offers[i].hi > PACED_STEP * i + 128 ||
            t->offers[i].lo >= t->offers[i].hi)
            r->failed |= FEP_OFFER;
    }
    if ((require_negative && !t->edge.lo) || t->edge.lo >= t->edge.hi || !(t->cause & 0x400) ||
        !t->cause_irq.lo || t->cause_irq.lo >= t->cause_irq.hi || t->cause_irq.hi >= FEP_DRAW_LIMIT ||
        t->edge.hi >= FEP_DRAW_LIMIT || (t->edge.lo && (t->prior & plan.mask) == plan.wanted) ||
        (t->observed & plan.mask) != plan.wanted)
        r->failed |= FEP_EDGE;

    const uint32_t opening = TICKS_READ();
    r->settled.lo = opening - t->epoch;
    do {
        r->end = dpc[DPC_END];
        r->current = dpc[DPC_CURRENT];
        r->status = dpc[DPC_STATUS];
        r->raw_mi = *mi_interrupt;
        if (r->end == end && r->current == end && (r->raw_mi & MI_DP) &&
            !(r->status & (DPC_BUSY | FEP_PIPE_BUSY))) {
            r->settled.hi = TICKS_READ() - t->epoch;
            break;
        }
    } while (TICKS_READ() - opening < TICKS_FROM_MS(10));
    r->start = dpc[DPC_START];
    r->ri_after = *(volatile const uint32_t *)0xa4700010u;
    if (!r->settled.hi) {
        r->failed |= FEP_TERMINAL;
        return false;
    }
    *mi_mode = 0x800;
    dma_barrier();
    r->after_ack = *mi_interrupt;
    paced_inflight = false;
    if (r->after_ack & MI_DP)
        r->failed |= FEP_TERMINAL;
    return true;
}

static FEP_CODE bool fep_observe(struct fep_row *r, const struct fep_report *report)
{
    volatile uint32_t *const color = UncachedAddr(timed_pixels);
    volatile const uint32_t *const scanout = UncachedAddr(timed_scanout);
    volatile const uint32_t *const commands = UncachedAddr(timed_commands);
    if (!fep_active_beam()) {
        r->failed = FEP_SETUP;
        return false;
    }
    for (unsigned i = 0; i < 5; ++i)
        color[fep_color_words[i]] = 0x56ab56abu;
    dma_barrier();
    if (!fep_capture(r, report->start, report->end, report->scanout, report->field.hi, true))
        return false;
    for (unsigned i = 0; i < 5; ++i) {
        r->colors[i] = color[fep_color_words[i]];
        if (r->colors[i] != PACED_PIXEL)
            r->failed |= FEP_COLOR;
    }
    r->guards[0] = scanout[sizeof timed_scanout / 4 - 1];
    r->guards[1] = commands[0];
    r->list_hash = fep_command_hash();
    if (r->guards[0] != FEP_GUARD || r->guards[1] != (0xff100000u | (PACED_WIDTH - 1)) ||
        r->list_hash != report->list_hash)
        r->failed |= FEP_COLOR;
    return true;
}

static FEP_CODE void fill_end_pacing(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    if (!accu_rdp_claim(result))
        return;
    for (unsigned i = 0; i < 14; ++i)
        paced_saved_vi[i] = paced_vi[i];
    paced_saved_sr = C0_STATUS();
    paced_inflight = false;
    /* Claim masks DP only. Restore the remaining original MI bits here. */
    fep_saved_mask = *fep_mi_mask;
    accu_on_cleanup(fep_restore);
    C0_WRITE_STATUS(paced_saved_sr & ~1u);
    *fep_mi_mask = 0x955;
    dma_barrier();

    struct fep_report *const report = &fep_packet;
    memset(report, 0, sizeof *report);
    report->magic = FEP_MAGIC;
    report->version = 1;
    report->count = FEP_ROWS;
    report->stride = sizeof(struct fep_row);
    report->start = PhysicalAddr(timed_commands);
    report->color = PhysicalAddr(timed_pixels);
    report->scanout = PhysicalAddr(timed_scanout);
    report->end = setup_fill_list(timed_commands, timed_pixels, PACED_FILL_COUNT, PACED_HEIGHT, false);
    report->list_hash = fep_command_hash();
    report->step = PACED_STEP;
    report->code = (uintptr_t)ACCU_SCRATCH(fill_end_code);
    report->read = report->code + 4 * (accu_fill_end_read - accu_fill_end_pacing);
    report->write = report->code + 4 * (accu_fill_end_write - accu_fill_end_pacing);
    const size_t image_bytes = 4 * (accu_fill_end_pacing_end - accu_fill_end_pacing);
    if (image_bytes > ACCU_fill_end_code_BYTES) {
        report->failed = FEP_SETUP;
        goto done;
    }
    accu_install_code(ACCU_SCRATCH(fill_end_code), accu_fill_end_pacing, image_bytes);

    for (unsigned i = 0; i < sizeof timed_scanout / sizeof *timed_scanout; ++i)
        timed_scanout[i] = 1;
    timed_scanout[sizeof timed_scanout / sizeof *timed_scanout - 2] = FEP_GUARD >> 16;
    timed_scanout[sizeof timed_scanout / sizeof *timed_scanout - 1] = (uint16_t)FEP_GUARD;
    data_cache_hit_writeback(timed_scanout, sizeof timed_scanout);
    paced_vi[0] = 0;
    for (unsigned i = 2; i < 14; ++i)
        if (i != 4)
            paced_vi[i] = fep_vi_mode[i];
    paced_vi[1] = report->scanout;
    if (!accu_vi_start_scanout(PACED_VI_CONTROL, 0, 0x03ff0000) || !fep_measure_field(&report->field)) {
        report->failed = FEP_SETUP;
        goto done;
    }

    for (unsigned repeat = 0; repeat < 2; ++repeat)
        for (unsigned i = 0; i < FEP_MODES; ++i) {
            const unsigned mode = repeat ? FEP_MODES - i - 1 : i;
            if (!fep_settled_vi(mode)) {
                report->failed |= FEP_SETUP;
                goto done;
            }
            for (unsigned j = 0; j < 2; ++j) {
                const unsigned paced = j ^ repeat;
                struct fep_row warm = {.repeat = repeat, .mode = mode, .paced = paced, .observer = FEP_IRQ};
                if (!fep_observe(&warm, report) ||
                    (warm.failed & (FEP_SETUP | FEP_TERMINAL | FEP_COLOR))) {
                    report->rows[report->complete++] = warm;
                    report->failed |= warm.failed;
                    goto done;
                }
                for (unsigned k = 0; k < FEP_OBSERVERS; ++k) {
                    struct fep_row *const r = &report->rows[report->complete++];
                    r->repeat = repeat;
                    r->mode = mode;
                    r->paced = paced;
                    r->observer = repeat ? FEP_OBSERVERS - k - 1 : k;
                    const bool complete = fep_observe(r, report);
                    report->failed |= r->failed;
                    if (!complete)
                        goto done;
                }
            }
        }
done:
    if (report->complete != report->count)
        report->failed |= FEP_SETUP;
    data_cache_hit_writeback(report, sizeof *report);
    accu_probe_capture(RDP_VI_FIRST, report, sizeof *report);
    accu_exact(result, report->failed, 0);
}

static FEP_CODE void select_fill_end_pacing(struct accu_result *result)
{
    if (accu_memory_map_argument() == RDP_VI_FILL_END_PACING) {
        paced_traces[0].count = 0;
        fill_end_pacing(result);
    } else {
        void (*legacy)(struct accu_result *) = paced_192;
        /* Keep the old entry's compiler call graph and section order. */
        __asm__ volatile("" : "+r"(legacy));
        legacy(result);
    }
}
