#include "rdp_wrap_overlap_layout.h"

/* This RDP comparison always submits the same bulk draw and completes
 * the short RSP read. Opening SIG4 at release or after raw MI.DP moves
 * only the wrapping descriptor. #4013 keeps its separate SP experiment. */
enum {
    SWR_ID = 4014, SWR_MAGIC = 0x53575231, /* SWR1 */
    SWR_VISITS = 4, SWR_PAIRS = 2, SWR_PROGRAM_GATE = 16,
    SWR_CODE_OFFSET = 0x3000, SWR_LEDGER_OFFSET = 0x2000,
    BAD_GATE = 128, BAD_PAIR = 256, BAD_SWR_TIMING = 512,
    SWR_DELAY_MIN = 121000, SWR_DELAY_MAX = 126500,
};
enum { END_CURRENT, END_DP, CURRENT_DP, SWR_INTERVALS };

struct swr_window { int32_t lo, hi; };
struct swr_trace {
    struct launch launch;
    struct span gate, marks[EDGE_COUNT], busy_clear, current, irq;
    uint32_t events, reserved[3];
    struct sample scratch, first, busy_first, busy_tail, current_cut, irq_cut, terminal;
};
struct swr_row {
    uint32_t deferred, flags, ri_before, ri_after;
    struct swr_trace trace;
    struct span ack;
    uint32_t ack_before, ack_after, pc, wr_len, dma_full, dma_busy;
    uint32_t short_tag, row_hash, row_errors, color_hash, depth_hash, guards;
    struct swr_window windows[SWR_INTERVALS];
};
struct swr_pair {
    struct swr_window delta[SWR_INTERVALS];
    int32_t release_skew;
    uint32_t flags;
};
struct swr_packet {
    uint32_t magic, version, profile, complete, stride, flags, short_source, long_source, long_end;
    uint32_t start, end, observer, vi_mode, hstart, ai, elapsed;
    struct swr_pair pair[SWR_PAIRS];
    struct swr_row rows[SWR_VISITS];
};

#define SWR_PACKET (*(struct swr_packet *)ACCU_SCRATCH(trace_work))
#define SWR_LEDGER (*(struct swr_trace *)(ACCU_SCRATCH(trace_work) + SWR_LEDGER_OFFSET))
#define SWR_OBSERVER (accu_scratch + SWR_CODE_OFFSET)

extern const uint32_t swr_image[];

_Static_assert(offsetof(struct swr_trace, gate) == SWR_GATE &&
               offsetof(struct swr_trace, marks) == SWR_MARKERS &&
               offsetof(struct swr_trace, busy_clear) == SWR_BUSY_CLEAR &&
               offsetof(struct swr_trace, current) == SWR_CURRENT_EDGE &&
               offsetof(struct swr_trace, irq) == SWR_DP_EDGE &&
               offsetof(struct swr_trace, events) == SWR_EVENTS &&
               offsetof(struct swr_trace, scratch) == SWR_SAMPLE &&
               offsetof(struct swr_trace, first) == SWR_FIRST &&
               offsetof(struct swr_trace, busy_first) == SWR_BUSY_FIRST &&
               offsetof(struct swr_trace, busy_tail) == SWR_BUSY_TAIL &&
               offsetof(struct swr_trace, current_cut) == SWR_CURRENT &&
               offsetof(struct swr_trace, irq_cut) == SWR_DP &&
               offsetof(struct swr_trace, terminal) == SWR_TERMINAL &&
               sizeof(struct swr_trace) == SWR_TRACE_BYTES, "Fixed SWR1 sample and edge slots");
_Static_assert(offsetof(struct swr_packet, rows) == 128 && sizeof(struct swr_row) == 544 &&
               sizeof(struct swr_packet) <= SWR_LEDGER_OFFSET &&
               SWR_LEDGER_OFFSET + SWR_TRACE_BYTES <= ACCU_trace_work_BYTES &&
               SWR_CODE_OFFSET + SWR_IMAGE_BYTES <= 0x4000 &&
               SWR_LONG_BEGIN == LONG_SOURCE && SWR_LONG_END == LONG_END &&
               SWR_ROW_STRIDE == STRIDE, "SWR1 fixture placement and descriptor geometry");

static struct swr_window swr_between(struct span start, struct span end)
{
    return (struct swr_window){(int32_t)(end.lo - start.hi), (int32_t)(end.hi - start.lo)};
}

static struct swr_window swr_subtract(struct swr_window left, struct swr_window right)
{
    return (struct swr_window){left.lo - right.hi, left.hi - right.lo};
}

static bool swr_ordered(uint32_t earlier, uint32_t later)
{
    return later - earlier < SWR_TIMEOUT;
}

static void swr_prime_gate(void)
{
    static const uint32_t gate[] = {
        MFC0(5, 4), 0, 0x30a50800u, 0x10a0fffcu, 0,
    };
    /* The first 16 instructions match #4013 through SIG1, after the
       short word is captured in r19. Both schedules execute this gate. */
    for (unsigned i = 0; i < sizeof gate / sizeof *gate; ++i)
        imem[SP_ENTRY / 4 + SWR_PROGRAM_GATE + i] = gate[i];
    for (unsigned i = SWR_PROGRAM_GATE; i < sizeof program / sizeof *program; ++i)
        imem[SP_ENTRY / 4 + i + sizeof gate / sizeof *gate] = program[i];
    dma_barrier();
}

static bool swr_check_opening(const struct swr_trace *t)
{
    const struct launch *const l = &t->launch;
    return (t->events & SWR_FIRST_CUT) && (l->beam & 0x3fe) == SWD_BEAM &&
           !(l->mi & (SP_IRQ | MI_DP)) &&
           l->end.lo - l->edge.hi <= LAUNCH_LIMIT &&
           l->release.lo - l->edge.hi <= LAUNCH_LIMIT &&
           swr_ordered(l->end.hi, l->release.lo);
}

static void swr_check_trace(struct swr_row *r)
{
    const struct swr_trace *const t = &r->trace;
    const struct sample *const raw = &t->irq_cut;
    const unsigned required = SWR_COMPLETE | SWR_FETCHED | SWR_IRQ | SWR_IDLE |
                              SWR_FIRST_CUT | SWR_BUSY | 15;
    if ((t->events & required) != required) {
        r->flags |= BAD_EDGE;
        return;
    }
    const unsigned gate_signals = SIG(LONG_PRE) | SIG(LONG_POST) | SIG(4);
    struct span bytes;
    if (!swr_ordered(t->marks[SHORT_RETURN].hi, t->irq.lo) ||
        !swr_ordered(raw->time.hi, t->gate.lo) || !swr_ordered(t->gate.lo, t->gate.hi) ||
        !(raw->mi & MI_DP) || t->current_cut.current != DRAW_END ||
        !payload(&t->busy_first, &bytes) || !payload(&t->busy_tail, &bytes))
        r->flags |= BAD_GATE;
    if (r->deferred) {
        if ((raw->status_after & gate_signals) ||
            !swr_ordered(t->gate.lo, t->marks[LONG_PRE].hi) ||
            !swr_ordered(t->gate.hi, t->busy_first.time.lo) ||
            !(t->busy_first.mi & MI_DP))
            r->flags |= BAD_GATE;
    } else if ((raw->status_after & gate_signals) != gate_signals ||
               !swr_ordered(t->marks[LONG_PRE].hi, t->irq.lo) || owner(&t->busy_first) != UNREAD) {
        r->flags |= BAD_GATE;
    }

    r->windows[END_CURRENT] = swr_between(t->launch.end, t->current);
    r->windows[END_DP] = swr_between(t->launch.end, t->irq);
    r->windows[CURRENT_DP] = swr_between(t->current, t->irq);
    if (r->windows[END_CURRENT].lo <= 0 || r->windows[END_DP].lo <= 0 ||
        r->windows[END_CURRENT].hi >= SWR_TIMEOUT || r->windows[END_DP].hi >= SWR_TIMEOUT)
        r->flags |= BAD_DP;
}

static bool swr_measure(struct swr_row *r)
{
    if (!prime()) {
        r->flags |= BAD_SETUP;
        return false;
    }
    swr_prime_gate();
    memset(&SWR_LEDGER, 0, sizeof SWR_LEDGER);
    r->ri_before = refresh_read(0xa4700010u);
    rdp_live = true;
    ((void (*)(struct swr_trace *, unsigned, void *, unsigned))SWR_OBSERVER)(
        &SWR_LEDGER, LIVE, SWR_OBSERVER, r->deferred ? 5 : 5 | SWR_SET_SIG4);
    r->trace = SWR_LEDGER;
    if (!swr_check_opening(&r->trace) || !(r->trace.events & SWR_COMPLETE)) {
        r->flags |= BAD_PHASE | BAD_EDGE;
        return false;
    }

    acknowledge(&r->ack, &r->ack_before, &r->ack_after);
    rdp_live = false;
    r->ri_after = refresh_read(0xa4700010u);
    if (vi[9] || ai[2] || ((r->ri_before ^ r->ri_after) & ~0x10000u))
        r->flags |= BAD_SETUP;
    swr_check_trace(r);
    struct visit v = {
        .mode = LIVE, .terminal = r->trace.terminal,
        .final_mi = r->ack_before, .final_echo = r->ack_after,
    };
    const unsigned dp_events = SWR_FETCHED | SWR_IRQ;
    witnesses(&v, 0x390, (r->trace.events & dp_events) == dp_events);
    if (!(v.terminal.status_after & SIG(4)) || !swr_ordered(r->trace.gate.hi, r->ack.lo))
        v.flags |= BAD_GATE;
    r->flags |= v.flags;
    r->pc = v.pc;
    r->wr_len = v.wr_len;
    r->dma_full = v.dma_full;
    r->dma_busy = v.dma_busy;
    r->short_tag = v.short_tag;
    r->row_hash = v.row_hash;
    r->row_errors = v.row_errors;
    r->color_hash = v.color_hash;
    r->depth_hash = v.depth_hash;
    r->guards = v.guards;
    return true;
}

static void swr_compare(struct swr_pair *pair, const struct swr_row *first, const struct swr_row *second)
{
    if (first->flags || second->flags)
        return;
    const struct swr_row *const active = first->deferred ? second : first;
    const struct swr_row *const deferred = first->deferred ? first : second;
    for (unsigned i = 0; i < SWR_INTERVALS; ++i)
        pair->delta[i] = swr_subtract(active->windows[i], deferred->windows[i]);
    pair->release_skew = (int32_t)((active->trace.launch.release.lo - active->trace.launch.edge.hi) -
                                  (deferred->trace.launch.release.lo - deferred->trace.launch.edge.hi));
    if (pair->release_skew < -96 || pair->release_skew > 96)
        pair->flags |= BAD_PAIR;
}

static void swr_grade(struct accu_result *result, struct swr_pair *pair)
{
    /* The original captures and the reciprocal scouts place the extra
       END-relative time near the measured wrapping DMA service interval.
       Grade both ends of each signed aperture. Keep the terminal-to-DP
       contrast as an observation because its aperture includes zero. */
    for (unsigned i = END_CURRENT; i <= END_DP; ++i) {
        const struct swr_window delay = pair->delta[i];
        accu_timing_check(result, delay.lo, SWR_DELAY_MIN, SWR_DELAY_MAX);
        accu_timing_check(result, delay.hi, SWR_DELAY_MIN, SWR_DELAY_MAX);
        if (delay.lo < SWR_DELAY_MIN || delay.hi > SWR_DELAY_MAX)
            pair->flags |= BAD_SWR_TIMING;
    }
}

static void swr_test(struct accu_result *result)
{
    if (!begin(result))
        return;
    const unsigned profile = accu_test_argument();
    const unsigned visits = profile ? SWR_VISITS : 2;
    const uint32_t start = count();
    memset(&SWR_PACKET, 0, sizeof SWR_PACKET);
    SWR_PACKET.magic = SWR_MAGIC;
    SWR_PACKET.version = 1;
    SWR_PACKET.profile = profile;
    SWR_PACKET.stride = sizeof(struct swr_row);
    SWR_PACKET.short_source = SHORT_SOURCE;
    SWR_PACKET.long_source = LONG_SOURCE;
    SWR_PACKET.long_end = LONG_END;
    SWR_PACKET.start = COMMANDS;
    SWR_PACKET.end = DRAW_END;
    SWR_PACKET.observer = (uintptr_t)SWR_OBSERVER;
    if (!accu_probe_quiet_ntsc_video()) {
        SWR_PACKET.flags = BAD_SETUP;
    } else {
        setup();
        accu_install_code(SWR_OBSERVER, swr_image, SWR_IMAGE_BYTES);
        SWR_PACKET.vi_mode = vi[0];
        SWR_PACKET.hstart = vi[9];
        SWR_PACKET.ai = ai[2];
        for (unsigned i = 0; i < visits; ++i) {
            struct swr_row *const r = &SWR_PACKET.rows[SWR_PACKET.complete++];
            r->deferred = (i ^ (i / 2) ^ (profile == 2)) & 1u;
            const bool complete = swr_measure(r);
            SWR_PACKET.flags |= r->flags;
            if (!complete)
                break;
        }
    }
    for (unsigned i = 0; i < SWR_PACKET.complete / 2; ++i) {
        swr_compare(&SWR_PACKET.pair[i], &SWR_PACKET.rows[2 * i], &SWR_PACKET.rows[2 * i + 1]);
        SWR_PACKET.flags |= SWR_PACKET.pair[i].flags;
    }
    if (SWR_PACKET.complete != visits)
        SWR_PACKET.flags |= BAD_SETUP;
    accu_exact(result, SWR_PACKET.flags, 0);
    if (!SWR_PACKET.flags) {
        for (unsigned i = 0; i < SWR_PACKET.complete / 2; ++i) {
            swr_grade(result, &SWR_PACKET.pair[i]);
            SWR_PACKET.flags |= SWR_PACKET.pair[i].flags;
        }
    }
    SWR_PACKET.elapsed = count() - start;
    accu_probe_capture(SWR_ID, &SWR_PACKET, offsetof(struct swr_packet, rows) +
                       SWR_PACKET.complete * sizeof(struct swr_row));
}

const struct accu_test_meta accu_meta_4014 = {.parameters = &options};
