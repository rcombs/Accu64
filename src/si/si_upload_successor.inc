#include "si_upload_successor_layout.h"

#define PUS_TEXT __attribute__((noipa, section(".text.accu64.after_scopes.final.3.si_upload_successor")))

enum { PUS_SW, PUS_WR, PUS_MODES };
enum { PUS_CUTS = 4, PUS_ARMS = PUS_CUTS * PUS_MODES, PUS_ROWS = 2 * PUS_ARMS };

struct pus_read {
    uint32_t close[3], value;
};
struct pus_trace {
    uint32_t reference[3], guard, pre_status, pre_mi;
    uint32_t first_offer[3], first_return[3];
    struct puc_edges first;
    struct puc_ack first_ack;
    uint32_t second_offer[3], second_return[3];
    struct puc_edges second;
    struct puc_ack second_ack;
    struct pus_read reads[PUS_READ_COUNT];
    uint32_t source, anchor;
};
struct pus_row {
    uint32_t mode, dwell, reverse, flags, fault;
    uint32_t ri_before, ri_after, final_status, final_mi;
    struct pus_trace trace;
    uint32_t packet[WORDS];
};
struct pus_packet {
    uint32_t magic, version, stride, expected, complete, flags;
    uint32_t code, first_pc, second_pc, read_pc, origin, elapsed, first_source;
    struct pus_row rows[PUS_ROWS];
};

_Static_assert(sizeof(struct pus_trace) == PUS_TRACE_BYTES &&
               offsetof(struct pus_trace, first) == PUS_FIRST_EDGES &&
               offsetof(struct pus_trace, second_offer) == PUS_SECOND_OFFER &&
               offsetof(struct pus_trace, second) == PUS_SECOND_EDGES &&
               offsetof(struct pus_trace, reads) == PUS_READS &&
               offsetof(struct pus_trace, source) == PUS_SOURCE &&
               offsetof(struct pus_trace, anchor) == PUS_ANCHOR,
               "PUS1 timed trace layout");
_Static_assert(ACCU_si_upload_trace_OFFSET + PUS_TRACE_BYTES <= ACCU_probe_packet_OFFSET &&
               sizeof(struct pus_packet) <= ACCU_probe_packet_BYTES &&
               offsetof(struct pus_packet, rows) == 52 && sizeof(struct pus_row) == 324,
               "PUS1 fixed workspace and packet layout");

extern const uint32_t pus_image[], pus_end[], pus_first[], pus_second[], pus_read[];
typedef unsigned pus_runner(struct pus_trace *, unsigned, unsigned);

static inline uint32_t pus_terminal_lower(const struct puc_edges *edges, uint32_t origin)
{
    return edges->idle_lo - origin > edges->irq_lo - origin ? edges->idle_lo : edges->irq_lo;
}

static inline uint32_t pus_dwell(unsigned cut)
{
    switch (cut) {
    case 0: return 0;
    case 1: return 16 * PUC_EPOCH;
    case 2: return 17 * PUC_EPOCH;
    default: return PUC_SETTLED;
    }
}

static PUS_TEXT unsigned pus_check_row(struct pus_row *r)
{
    const struct pus_trace *const t = &r->trace;
    const uint32_t error = t->pre_status & SI_ERROR;
    const uint32_t guard = t->reference[0];
    const uint32_t second = t->second_offer[0];
    const uint32_t last = t->reads[PUS_READ_COUNT - 1].close[0];
    unsigned flags = 0;
    if (!puc_pending(t->pre_status, t->pre_mi, error, false) ||
        !puc_edge_seen(&t->first, t->first_offer[0], error) ||
        !prd_ack_seen(&t->first, &t->first_ack, error) ||
        !puc_edge_seen(&t->second, second, error) ||
        !puc_pending(t->second_ack.status, t->second_ack.mi, error, false) ||
        !puc_pending(r->final_status, r->final_mi, error, false) ||
        t->second_ack.lo - last > 256 || t->second_ack.hi - t->second_ack.lo > 256)
        flags |= OWNER_DIRECT;
    if (!puc_taps(t->reference) || !puc_taps(t->first_offer) || !puc_taps(t->first_return) ||
        !puc_taps(t->second_offer) || !puc_taps(t->second_return) ||
        puc_clocks(t->reference, t->first_offer) + 6 != 2 * PWC_UPLOAD_AT ||
        puc_clocks(t->first_offer, t->first_return) <= 7 ||
        puc_clocks(t->second_offer, t->second_return) <= 7 ||
        second - t->first_ack.hi >= 8192 ||
        (r->dwell && (t->second_offer[2] - t->anchor != r->dwell ||
                      puc_half(t->second_offer) != puc_half(t->reference))) ||
        !(r->ri_before & SIR_RI_ENABLE) || ((r->ri_before ^ r->ri_after) & ~SIR_RI_BANK))
        flags |= OWNER_SETUP;

    if (t->guard != pur_packet_word(2, false))
        flags |= OWNER_WORDS;
    uint32_t previous = t->second.idle_hi - guard > t->second.irq_hi - guard ?
                        t->second.idle_hi : t->second.irq_hi;
    for (unsigned i = 0; i < PUS_READ_COUNT; ++i) {
        const struct pus_read *const read = &t->reads[i];
        if (!puc_taps(read->close) || read->close[0] - previous > 8192 || read->close[0] == previous)
            flags |= OWNER_SETUP;
        if (read->value != SI_POSTED_TAG)
            flags |= OWNER_WORDS;
        previous = read->close[0];
    }
    return flags;
}

static PUS_TEXT unsigned pus_check_payload(struct pus_row *r, volatile const struct si_scratch *work)
{
    unsigned flags = 0;
    for (unsigned i = 0; i < ZONE_WORDS; ++i) {
        const uint32_t left = i < WORDS ? pur_packet_word(i, false) : guard_word(0, i);
        const uint32_t right = i < WORDS ? pur_packet_word(i, true) : guard_word(1, i);
        if (work->left[i] != left || work->right[i] != right)
            flags |= OWNER_WORDS;
        if (i < WORDS) {
            r->packet[i] = pif_ram[i];
            if (r->packet[i] != right)
                flags |= OWNER_WORDS;
        }
    }
    return flags;
}

static PUS_TEXT void pus_score(struct accu_result *result, const struct pus_packet *p)
{
    for (unsigned i = 0; i < p->complete; ++i) {
        const struct pus_trace *const t = &p->rows[i].trace;
        /* Independent completion bounds keep this lower limit valid
           when the exact half-period is ambiguous. Use PUR1's
           qualified direct-read recovery and close phase. */
        const uint32_t lo = pus_terminal_lower(&t->second, t->reference[0]);
        const int recovery = 2 * (int)(t->reads[0].close[0] - lo) + puc_half(t->reads[0].close);
        const int floor = PUR_WRITE_RECOVERY + PUR_READ_FLOOR;
        accu_timing_check(result, recovery < floor ? recovery - floor : 0, 0, 0);
        for (unsigned j = 0; j < PUS_READ_COUNT; ++j) {
            const int clocks = puc_clocks(t->reference, t->reads[j].close);
            const int phase = (clocks + PUR_CLOSE_SKEW) % PUR_PERIOD - PUR_CLOSE_SKEW;
            accu_timing_check(result, phase, -PUR_CLOSE_SKEW, PUR_CLOSE_SKEW);
        }
    }
    for (unsigned visit = 0; visit < 2; ++visit) {
        for (unsigned mode = 0; mode < PUS_MODES; ++mode) {
            const unsigned settled = (PUS_CUTS - 1) * PUS_MODES + mode;
            const struct pus_trace *const early = &p->rows[visit ? PUS_ROWS - 1 - mode : mode].trace;
            const struct pus_trace *const late = &p->rows[visit ? PUS_ROWS - 1 - settled : settled].trace;
            /* Measure from each actual offer. Use the closest ends of
               each observer's brackets, including both Count halves,
               as in PUC1's eight-word recent-minus-settled check. */
            const int phase = (int)puc_half(late->second_offer) - (int)puc_half(early->second_offer) - 1;
            const int early_idle = early->second.idle_lo - early->second_offer[0];
            const int early_irq = early->second.irq_lo - early->second_offer[0];
            const int late_idle = late->second.idle_hi - late->second_offer[0];
            const int late_irq = late->second.irq_hi - late->second_offer[0];
            accu_timing_check(result, 2 * (early_idle - late_idle) + phase, 8 * PUR_PERIOD, INT32_MAX);
            accu_timing_check(result, 2 * (early_irq - late_irq) + phase, 8 * PUR_PERIOD, INT32_MAX);
        }
    }
}

static PUS_TEXT void si_upload_successor_scope(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    accu_probe_save_video();
    volatile struct si_scratch *const work = uncached_scratch();
    if (!claim_si_at(result, work, release_si_and_restore_video))
        return;
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    struct pus_packet *const p = (void *)ACCU_SCRATCH(probe_packet);
    const uint32_t start = count_now();
    *p = (struct pus_packet){
        .magic = 0x50555331, .version = 1, .stride = sizeof(struct pus_row), .expected = PUS_ROWS,
        .code = PUC_CODE, .first_pc = PUC_CODE + 4 * (pus_first - pus_image),
        .second_pc = PUC_CODE + 4 * (pus_second - pus_image), .read_pc = PUC_CODE + 4 * (pus_read - pus_image),
        .first_source = physical(work->left),
    };
    const size_t bytes = 4 * (pus_end - pus_image);
    if (bytes > PUC_CODE_BYTES || !accu_probe_quiet_ntsc_video() || !accu_rdp_entry_phase(&p->origin))
        p->flags = OWNER_SETUP;
    else
        accu_install_code((void *)PUC_CODE, pus_image, bytes);

    struct pus_trace *const live = (void *)ACCU_SCRATCH(si_upload_trace);
    volatile const uint32_t *const ri = (void *)0xa4700010;
    for (unsigned i = 0; i < p->expected && !p->flags; ++i) {
        const bool reverse = i >= PUS_ARMS;
        const unsigned cell = reverse ? p->expected - 1 - i : i;
        struct pus_row *const r = &p->rows[p->complete++];
        *r = (struct pus_row){.mode = cell % PUS_MODES, .reverse = reverse,
                             .dwell = pus_dwell(cell / PUS_MODES)};
        for (unsigned j = 0; j < ZONE_WORDS; ++j) {
            work->left[j] = j < WORDS ? pur_packet_word(j, false) : guard_word(0, j);
            work->right[j] = j < WORDS ? pur_packet_word(j, true) : guard_word(1, j);
            if (j < WORDS)
                work->packet[j] = j == 3 ? ~work->left[j] : work->left[j];
        }
        if (!upload_packet()) {
            p->flags |= r->flags = OWNER_SETUP;
            break;
        }
        *live = (struct pus_trace){.source = physical(work->right)};
        si[SI_DRAM] = p->first_source;
        fence();
        /* The completion sampler uses zero as its unset upper tap. */
        while (count_now() >= UINT32_MAX - 0x10000u)
            ;
        r->ri_before = *ri;
        r->fault = ((pus_runner *)PUC_CODE)(live, r->mode, r->dwell);
        r->trace = *live;
        r->ri_after = *ri;
        r->final_status = si[SI_STATUS];
        r->final_mi = *mi_irq;
        r->flags = r->fault ? OWNER_SETUP : pus_check_row(r) | pus_check_payload(r, work);
        p->flags |= r->flags;
    }
    if (changed_packet) {
        if (!wait_idle()) {
            p->flags |= OWNER_WR64B;
        } else {
            acknowledge();
            if (!accu_si_restore_idle_packet(work->saved)) {
                p->flags |= OWNER_WR64B;
            } else {
                bool restored = true;
                for (unsigned i = 0; i < WORDS; ++i)
                    restored &= pif_ram[i] == work->saved[i];
                if (restored)
                    changed_packet = false;
                else
                    p->flags |= OWNER_WORDS;
            }
        }
    }
    p->elapsed = count_now() - start;
    accu_probe_capture(SI_COMPLETION_OWNER, p, sizeof *p - (PUS_ROWS - p->complete) * sizeof p->rows[0]);
    accu_exact(result, p->flags, 0);
    if (!p->flags)
        pus_score(result, p);
}

#undef PUS_TEXT
