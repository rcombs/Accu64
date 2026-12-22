#include "memory/memory_map.h"
#include "probe_capture.h"
#include "rdp_resume_edges_layout.h"
#include "scratch_code.h"

#define RESUME_EDGE_CODE __attribute__((cold, noipa, section(".text.accu64.after_scopes.final.10.rdp_resume_edges")))

enum {
    RESUME_EDGE_MAGIC = 0x56595231, /* VYR1 */
    RESUME_PHASES = 8, RESUME_PHASE_STEP = 6, RESUME_EDGE_ROWS = RESUME_PHASES * RESUME_ARMS,
    RESUME_BAD_APERTURE = 0x100,
};

struct resume_triplet {
    uint32_t open, status_before, status_close, mi, mi_close, status_after, close;
};
struct resume_edge_trace {
    uint32_t poll_open, last_busy, idle;
    struct resume_triplet negative, positive;
};
struct resume_edge_row {
    uint32_t visit, arm, phase, epoch, failed;
    struct resume_edge_trace edge;
    struct rdp_vi_bracket ack;
    struct resume_run run;
};
struct resume_edge_report {
    uint32_t magic, stride, count, complete, failed, phases, code, work, base, version;
    struct resume_edge_row rows[RESUME_EDGE_ROWS];
};

#define resume_edge_work (*(struct resume_edge_trace *)ACCU_SCRATCH(resume_edges_work))
#define resume_edge_packet (*(struct resume_edge_report *)ACCU_SCRATCH(probe_packet))

ACCU_SCRATCH_CHECK(resume_edges_code, 0x400, 32);
ACCU_SCRATCH_CHECK(resume_edges_work, sizeof resume_edge_work, 16);
_Static_assert(offsetof(struct resume_edge_trace, poll_open) == RESUME_EDGE_OPEN &&
               offsetof(struct resume_edge_trace, last_busy) == RESUME_EDGE_LAST_BUSY &&
               offsetof(struct resume_edge_trace, idle) == RESUME_EDGE_IDLE &&
               offsetof(struct resume_edge_trace, negative) == RESUME_EDGE_BEFORE &&
               offsetof(struct resume_edge_trace, positive) == RESUME_EDGE_IRQ &&
               sizeof(struct resume_edge_trace) == RESUME_EDGE_BYTES &&
               sizeof(struct resume_run) == 408 && sizeof(struct resume_edge_row) == 504 &&
               offsetof(struct resume_edge_report, rows) == 40 &&
               sizeof resume_edge_packet <= ACCU_probe_packet_BYTES, "Visible resume edge packet");

extern const uint32_t accu_rdp_resume_edges[], accu_rdp_resume_edges_end[];

RESUME_EDGE_CODE static bool resume_drain_edges(struct resume_run *r, struct yield_poll *p,
                                                uint32_t end, struct resume_edge_row *row)
{
    const uint32_t start = p->start;
    const uint32_t deadline = start + TICKS_FROM_MS(30);
    row->epoch = start;
    ((void (*)(struct resume_edge_trace *, uint32_t, unsigned))ACCU_SCRATCH(resume_edges_code))
        (&resume_edge_work, deadline, row->phase);
    row->edge = resume_edge_work;

    const struct resume_edge_trace *const t = &row->edge;
    const struct resume_triplet *const pos = &t->positive;
    if (!(pos->mi & MI_DP))
        return false;
    if (!t->idle)
        row->failed |= RESUME_BAD_APERTURE;
    r->dp = (struct rdp_vi_bracket){
        t->negative.mi_close ? t->negative.status_close - start : p->last_dp_clear,
        pos->mi_close - start,
    };

    /* Preserve the exact adjacent observations before reading the settled
       tuple. The original producer checks use the latter's END and CURRENT. */
    r->state[RESUME_TERMINAL] = wrap_snapshot(start);
    r->beam[RESUME_TERMINAL] = paced_vi[4];
    if (r->state[RESUME_TERMINAL].current == end) {
        const struct wrap_snapshot *const final = &r->state[RESUME_FINAL];
        r->current = (struct rdp_vi_bracket){final->current == end ? 0 : final->tick.lo,
                                           r->state[RESUME_TERMINAL].tick.hi};
    }

    uint32_t before, after, mi;
    __asm__ volatile(
        ".set push\n\t"
        ".set noreorder\n\t"
        "mfc0 %0, $9\n\t"
        "sw %3, 0(%4)\n\t"
        "sync\n\t"
        "lw %2, 8(%4)\n\t"
        "or %2, %2, $zero\n\t"
        "mfc0 %1, $9\n\t"
        ".set pop"
        : "=&r"(before), "=&r"(after), "=&r"(mi)
        : "r"(0x800u), "r"(mi_mode)
        : "memory");
    row->ack = (struct rdp_vi_bracket){before - start, after - start};
    r->after_dp_ack = mi;
    paced_inflight = false;
    return true;
}

#define RESUME_TRIAL_CODE RESUME_EDGE_CODE
#define RESUME_TRIAL_NAME resume_trial_edges
#define RESUME_TRIAL_EXTRA , struct resume_edge_row *row
#define RESUME_TRIAL_DRAIN(r, p, end) resume_drain_edges(r, p, end, row)
#include "rdp_visible_resume_trial.inc"
#undef RESUME_TRIAL_DRAIN
#undef RESUME_TRIAL_EXTRA
#undef RESUME_TRIAL_NAME
#undef RESUME_TRIAL_CODE

RESUME_EDGE_CODE static bool resume_valid_triplet(const struct resume_triplet *t)
{
    return t->status_close - t->open <= 128 && t->mi_close - t->status_close <= 128 &&
           t->close - t->mi_close <= 128;
}

/* Opening the display changes the demand for memory. Locate the transition from
 * observations on both sides of the resume point. */
RESUME_EDGE_CODE static void score_resume_edges(struct resume_edge_row *row)
{
    const struct resume_edge_trace *const t = &row->edge;
    const uint32_t epoch = row->epoch;
    const struct resume_run *const r = &row->run;
    const struct resume_triplet *const neg = &t->negative, *const pos = &t->positive;
    if (!neg->mi_close || !t->last_busy || !t->idle ||
        !resume_valid_triplet(neg) || !resume_valid_triplet(pos) ||
        (neg->mi & MI_DP) || !(pos->mi & MI_DP) ||
        (int32_t)(neg->open - t->poll_open) < 0 || (int32_t)(pos->open - neg->close) < 0 ||
        (int32_t)(t->idle - t->last_busy) < 0 ||
        (int32_t)(row->ack.lo - (pos->close - epoch)) < 0 ||
        (int32_t)(row->ack.lo - (t->idle - epoch)) < 0 ||
        row->ack.hi - row->ack.lo > 128 ||
        (r->after_dp_ack & MI_DP))
        row->failed |= RESUME_BAD_APERTURE;
}

RESUME_EDGE_CODE static void visible_resume_edges(struct accu_result *result)
{
    resume_count = 0;
#include "rdp_visible_resume_setup.inc"

    struct resume_edge_report *const report = &resume_edge_packet;
    memset(report, 0, sizeof *report);
    report->magic = RESUME_EDGE_MAGIC;
    report->stride = sizeof(struct resume_edge_row);
    report->count = RESUME_EDGE_ROWS;
    report->phases = RESUME_PHASES;
    report->code = (uintptr_t)ACCU_SCRATCH(resume_edges_code);
    report->work = (uintptr_t)&resume_edge_work;
    report->base = wrap_base;
    report->version = 1;

    const size_t bytes = (accu_rdp_resume_edges_end - accu_rdp_resume_edges) * sizeof(uint32_t);
    if (bytes > ACCU_resume_edges_code_BYTES) {
        report->failed = WRAP_SETUP;
    } else {
        accu_install_code(ACCU_SCRATCH(resume_edges_code), accu_rdp_resume_edges, bytes);
        for (unsigned i = 0; i < RESUME_EDGE_ROWS; ++i) {
            struct resume_edge_row *const row = &report->rows[i];
            row->visit = i / RESUME_ARMS;
            const unsigned slot = i % RESUME_ARMS;
            row->arm = row->visit & 1 ? RESUME_ARMS - 1 - slot : slot;
            row->phase = RESUME_PHASE_STEP * row->visit;
            const bool complete = resume_trial_edges(&row->run, row->arm, row);
            if (complete)
                score_resume_edges(row);
            row->failed |= row->run.failed;
            report->failed |= row->failed;
            ++report->complete;
            if (!complete)
                break;
        }
    }

    data_cache_hit_writeback(report, sizeof *report);
    accu_probe_capture(RDP_VI_VISIBLE_RESUME, report, sizeof *report);
    accu_exact(result, report->failed, 0);
}

RESUME_EDGE_CODE static void select_visible_resume(struct accu_result *result)
{
    if (accu_test_argument() == RDP_VI_RESUME_EDGES)
        visible_resume_edges(result);
    else
        visible_resume_case(result);
}
