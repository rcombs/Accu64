#define PRD_TEXT __attribute__((noipa, section(".text.accu64.after_scopes.final.350.si_parser_rd64")))
#define PRD_DATA __attribute__((section(".rodata.accu64.after_scopes.final.350.si_parser_rd64_cases")))

enum { PRD_TRANSPORT, PRD_PARSE, PRD_CPU };
enum {
    PRD_MAGIC = 0x50524431, PRF_MAGIC = 0x50524631,
    PRD_SETUP = 1, PRD_STATE = 2, PRD_DATA_ERROR = 4,
    PRD_PHASE = 8, PRD_RESTORE = 16, PRD_TIMING = 32,
    PRD_UNSKIPPED = 0xff, PRD_GUARD_WORD = 14,
    PRD_EARLY = 2880,
    PRD_TRANSPORT_READY = 73, PRD_PARSER_BASE = 79,
    PRD_FF_WORDS = 11, PRD_CARRY_WORDS = 7,
    PRD_RD_TAIL = 139, PRD_LW_TAIL = 21,
};

struct prd_case { uint16_t age; uint8_t pad, mode, skip; };

#define PRD_PAIR(pad, mode, skip) \
    {PRD_EARLY, pad, mode, skip}, {PRD_SETTLED, pad, mode, skip}
#define PRD_PARSE_PAIR(pad) PRD_PAIR(pad, PRD_PARSE, PRD_UNSKIPPED)
static const struct prd_case prd_core[] PRD_DATA = {
    PRD_PAIR(0, PRD_TRANSPORT, PRD_UNSKIPPED),
    PRD_PARSE_PAIR(0), PRD_PARSE_PAIR(1), PRD_PARSE_PAIR(7), PRD_PARSE_PAIR(8),
    PRD_PARSE_PAIR(9), PRD_PARSE_PAIR(15), PRD_PARSE_PAIR(16),
    PRD_PAIR(0, PRD_CPU, PRD_UNSKIPPED), PRD_PAIR(8, PRD_CPU, PRD_UNSKIPPED),
    {7200, 0, PRD_PARSE, PRD_UNSKIPPED}, {7392, 0, PRD_PARSE, PRD_UNSKIPPED},
    {11760, 8, PRD_PARSE, PRD_UNSKIPPED}, {11952, 8, PRD_PARSE, PRD_UNSKIPPED},
};
static const struct prd_case prd_holdout[] PRD_DATA = {
    PRD_PARSE_PAIR(23), PRD_PARSE_PAIR(24), PRD_PARSE_PAIR(25),
    PRD_PAIR(24, PRD_TRANSPORT, PRD_UNSKIPPED),
    PRD_PAIR(8, PRD_PARSE, 6), PRD_PAIR(8, PRD_PARSE, 7),
};
#undef PRD_PARSE_PAIR
#undef PRD_PAIR

/* Two starts at each phase, plus a third around the half- and full-period
   boundaries and the observed transition. Both commands use every start. */
static const uint8_t prf_compact_phases[] PRD_DATA = {
    0, 1, 23, 24, 25, 46, 47, 48, 49, 50, 51, 52, 53, 54, 55, 71, 72, 94, 95,
};
static const uint8_t prf_extra_phases[] PRD_DATA = {0, 1, 46, 47, 48, 49, 50, 51, 52, 53, 54, 55, 94, 95};
static const uint8_t prf_starts[] PRD_DATA = {160, 198};
static const uint8_t prb_starts[] PRD_DATA = {160, 179, 198};
enum { PRF_EXTRA_START = 179, PRB_FIRST = 49, PRB_LAST = 56, PRB_PHASES = 3 };
enum {
    PRD_CORE = sizeof prd_core / sizeof *prd_core,
    PRD_ARMS = PRD_CORE + sizeof prd_holdout / sizeof *prd_holdout,
    PRF_COMPACT_ARMS = 4 * sizeof prf_compact_phases + 2 * sizeof prf_extra_phases,
    PRF_FULL_ARMS = 4 * PRF_PERIOD + 2 * sizeof prf_extra_phases,
    PRB_GROUP_ROWS = 2 * (PRB_LAST - PRB_FIRST + 1),
    PRB_GROUPS = 2 * sizeof prb_starts,
    PRB_ARMS = PRB_GROUP_ROWS * sizeof prb_starts,
};

struct prd_trace {
    uint32_t reference[3], guard, wr_offer[3];
    struct puc_edges wr;
    struct puc_ack wr_ack;
    uint32_t read_offer[3];
    struct puc_edges rd;
    struct puc_ack rd_ack;
    union { uint32_t lw_close[3], first_poll[3]; };
    union { uint32_t lw_value, first_count; };
    uint32_t dram, serial_slot;
};
struct prd_row {
    uint32_t age, pad, mode, skip, reverse, flags, fault;
    struct accu_refresh_edge bank;
    uint32_t ri, status_before, mi_before, status_after, mi_after;
    struct prd_trace trace;
    uint32_t packet[WORDS];
};
struct prd_report {
    uint32_t magic, version, stride, expected, complete, flags, elapsed;
    uint32_t source, destination, code, wr_pc, rd_pc, control_pc, video;
    struct prd_row rows[];
};
struct prb_sample { uint32_t open[3], close[3], status; };
struct prb_group {
    uint32_t origin, flags, status, mi, slow;
    struct prb_sample sample[PRB_PHASES];
};

_Static_assert(sizeof(struct prd_trace) == PRD_TRACE_SIZE &&
               sizeof(struct prd_trace) <= ACCU_si_upload_trace_BYTES &&
               offsetof(struct prd_trace, reference) == PRD_REFERENCE &&
               offsetof(struct prd_trace, guard) == PRD_GUARD &&
               offsetof(struct prd_trace, wr_offer) == PRD_WR_OFFER &&
               offsetof(struct prd_trace, wr) == PRD_WR_EDGE &&
               offsetof(struct prd_trace, wr_ack) == PRD_WR_ACK &&
               offsetof(struct prd_trace, read_offer) == PRD_READ_OFFER &&
               offsetof(struct prd_trace, rd) == PRD_RD_EDGE &&
               offsetof(struct prd_trace, rd_ack) == PRD_RD_ACK &&
               offsetof(struct prd_trace, lw_close) == PRD_LW_CLOSE &&
               offsetof(struct prd_trace, lw_value) == PRD_LW_VALUE &&
               offsetof(struct prd_trace, dram) == PRD_DRAM &&
               sizeof(struct prd_row) == 280 && offsetof(struct prd_report, rows) == 56 &&
               sizeof(struct prd_report) + 2 * PRF_FULL_ARMS * sizeof(struct prd_row) <= ACCU_probe_packet_BYTES,
               "PRD1 sampler and capture layout");
_Static_assert(offsetof(struct prb_sample, open) == PRB_OPEN &&
               offsetof(struct prb_sample, close) == PRB_CLOSE &&
               offsetof(struct prb_sample, status) == PRB_STATUS &&
               sizeof(struct prb_group) == 104 &&
               sizeof(struct prd_report) + 2 * PRB_ARMS * sizeof(struct prd_row) +
               PRB_GROUPS * sizeof(struct prb_group) <= ACCU_probe_packet_BYTES,
               "PRF1 bridge witness and capture layout");

extern const uint32_t si_parser_rd64_image[], si_parser_rd64_end[], si_parser_rd64_wr[], si_parser_rd64_rd[], si_parser_rd64_lw[];
extern const uint32_t si_parser_phase_image[], si_parser_phase_end[], si_parser_phase_wr[],
                      si_parser_phase_rd[], si_parser_phase_poll[];
extern const uint32_t si_parser_bridge_image[], si_parser_bridge_end[];
typedef unsigned prd_runner(struct prd_trace *, unsigned, unsigned, unsigned);
typedef unsigned prb_runner(struct prb_sample *, uint32_t, unsigned);

static PRD_TEXT uint32_t prd_word(unsigned word, unsigned pad, bool command, unsigned skip)
{
    /* FE terminates before any real command. The optional 00 advances
       the channel index once without issuing a command to that channel. */
    uint32_t value = 0;
    for (unsigned lane = 0; lane < 4; ++lane) {
        const unsigned pos = 4 * word + lane;
        const unsigned byte = pos == 63 ? command : pos == pad ? 0xfe :
                              pos < pad ? (pos == skip ? 0 : 0xff) : (0x5a ^ pos);
        value = (value << 8) | byte;
    }
    return value;
}

static PRD_TEXT void prd_prepare(volatile struct si_scratch *work, const struct prd_case *c)
{
    for (unsigned word = 0; word < ZONE_WORDS; ++word) {
        work->left[word] = word < WORDS ? prd_word(word, c->pad, c->mode != PRD_TRANSPORT, c->skip)
                                       : guard_word(0, word);
        work->right[word] = guard_word(1, word);
    }
    fence();
}

static inline __attribute__((always_inline))
bool prd_ack_seen(const struct puc_edges *e, const struct puc_ack *ack, unsigned error)
{
    return puc_pending(ack->status, ack->mi, error, false) &&
           ack->lo - e->idle_hi <= 256 && ack->lo - e->irq_hi <= 256 && ack->hi - ack->lo <= 256;
}

static PRD_TEXT unsigned prd_check(struct prd_row *r, volatile const struct si_scratch *work,
                                  unsigned phase, unsigned poll, bool refresh_enabled)
{
    const struct prd_trace *const t = &r->trace;
    const unsigned error = r->status_before & SI_ERROR;
    const bool cpu = r->mode == PRD_CPU;
    unsigned flags = 0;
    if (!puc_pending(r->status_before, r->mi_before, error, false) ||
        !puc_pending(r->status_after, r->mi_after, error, false) ||
        !puc_edge_seen(&t->wr, t->wr_offer[0], error) || !prd_ack_seen(&t->wr, &t->wr_ack, error))
        flags |= PRD_STATE;
    if (!!(r->ri & SIR_RI_ENABLE) != refresh_enabled || r->bank.upper - r->bank.lower > 128 ||
        t->reference[0] - r->bank.upper > 16384 ||
        !puc_taps(t->reference) || !puc_taps(t->wr_offer) || !puc_taps(t->read_offer) ||
        puc_clocks(t->reference, t->wr_offer) != 2 * PRD_WR_GAP ||
        puc_clocks(t->wr_offer, t->read_offer) != (int)(2 * r->age + phase) ||
        t->read_offer[0] - t->wr_ack.hi > r->age + (phase + 1) / 2)
        flags |= PRD_PHASE;
    if (poll && (!puc_taps(t->first_poll) ||
                 puc_clocks(t->read_offer, t->first_poll) + PRF_POLL_SKEW != (int)poll ||
                 t->first_count - t->first_poll[0] != (puc_half(t->first_poll) + PRF_POLL_SKEW) / 2 ||
                 t->rd.idle_lo - t->first_count > PRD_LIMIT || t->rd.irq_lo - t->first_count > PRD_LIMIT))
        flags |= PRD_PHASE;
    if (t->guard != work->left[PRD_GUARD_WORD])
        flags |= PRD_DATA_ERROR;
    if (cpu) {
        if (!puc_taps(t->lw_close) || t->lw_close[0] - t->read_offer[2] > PRD_LIMIT)
            flags |= PRD_PHASE;
        if (t->lw_value != work->left[PRD_GUARD_WORD])
            flags |= PRD_DATA_ERROR;
    } else {
        if (!puc_edge_within(&t->rd, t->read_offer[0], error, PRD_LIMIT) ||
            !prd_ack_seen(&t->rd, &t->rd_ack, error))
            flags |= PRD_STATE;
        if (t->dram != physical(work->right) + 56)
            flags |= PRD_DATA_ERROR;
    }
    for (unsigned word = 0; word < WORDS; ++word) {
        const uint32_t sent = prd_word(word, r->pad, r->mode != PRD_TRANSPORT, r->skip);
        const uint32_t expected = word == WORDS - 1 ? sent & ~1u : sent;
        const uint32_t pif = pif_ram[word];
        const uint32_t dram = work->right[word];
        r->packet[word] = cpu ? pif : dram;
        if (pif != expected || work->left[word] != sent ||
            dram != (cpu ? guard_word(1, word) : expected))
            flags |= PRD_DATA_ERROR;
    }
    for (unsigned word = WORDS; word < ZONE_WORDS; ++word)
        if (work->left[word] != guard_word(0, word) || work->right[word] != guard_word(1, word))
            flags |= PRD_DATA_ERROR;
    return flags;
}

static PRD_TEXT void prd_score(struct prd_report *p)
{
    for (unsigned i = 0; i < p->complete; ++i) {
        struct prd_row *const r = &p->rows[i];
        const struct prd_trace *const t = &r->trace;
        const unsigned period = SIR_PERIOD_COUNT;
        /* The first service can start once both the offer and the quiet
           serial slot are ready. A channel skip has its own parser path. */
        unsigned ready = PRD_TRANSPORT_READY;
        if (r->mode != PRD_TRANSPORT && r->skip == PRD_UNSKIPPED)
            ready += PRD_PARSER_BASE + PRD_FF_WORDS * r->pad + PRD_CARRY_WORDS * (r->pad / 8);
        ready *= period;
        if (ready < r->age)
            ready = r->age;

        /* Allow one serial word at each boundary between the CPU taps,
           the SI bridge and the PIF. An extra stall can only add time. */
        bool pass;
        if (r->mode == PRD_CPU) {
            const int latency = puc_clocks(t->read_offer, t->lw_close) - 6;
            const int close = puc_clocks(t->wr_offer, t->lw_close);
            pass = latency >= 1957 && close >= (int)(2 * (ready + (PRD_LW_TAIL - 2) * period));
        } else {
            const unsigned floor = ready + (PRD_RD_TAIL - 2) * period;
            pass = t->rd.idle_hi - t->wr_offer[0] >= floor &&
                   t->rd.irq_hi - t->wr_offer[0] >= floor;
        }
        if (!pass) {
            r->flags |= PRD_TIMING;
            p->flags |= PRD_TIMING;
        }
    }
}

static PRD_TEXT void prf_score(struct prd_report *p)
{
    enum {
        PRF_FIRST_SLOT = 717,
        PRF_WARM_CUT = 54,
        PRF_GUARD_SKEW = 3,
        PRF_PUBLICATION_SKEW = 3,
    };
    for (unsigned i = 0; i < p->complete; ++i) {
        struct prd_row *const r = &p->rows[i];
        struct prd_trace *const t = &r->trace;
        const struct puc_edges *const rd = &t->rd;
        const uint32_t anchor = t->reference[0];
        const int half = puc_half(t->reference);
        const uint32_t busy_lo = rd->idle_lo - anchor, irq_lo = rd->irq_lo - anchor;
        const uint32_t busy_hi = rd->idle_hi - anchor, irq_hi = rd->irq_hi - anchor;
        const uint32_t last_negative = busy_lo > irq_lo ? busy_lo : irq_lo;
        const uint32_t first_positive = busy_hi < irq_hi ? busy_hi : irq_hi;

        /* Count endpoints include both CPU halves (VR4300 UM §6.3.3).
           Either latch can publish one bridge beat after the common
           serial response. Intersect those windows before moving the
           shared word-14 reference by its own possible bridge beat. */
        const int lo = 2 * (int)last_negative - half - PRF_PUBLICATION_SKEW;
        const int hi = 2 * (int)first_positive + 1 - half;
        const int phase = puc_clocks(t->wr_offer, t->read_offer) - 2 * PRD_SETTLED;
        /* Phase 53 straddles the cold/warm boundary. Give the later
           observed cut its full guard uncertainty before raising the floor. */
        const int floor = PRF_FIRST_SLOT + (phase >= PRF_WARM_CUT + PRF_GUARD_SKEW);
        const int next = (lo - PRF_GUARD_SKEW + PRF_PERIOD - 1) / PRF_PERIOD;
        const int slot = next > floor ? next : floor;
        if (lo <= hi && slot * PRF_PERIOD <= hi + PRF_GUARD_SKEW) {
            t->serial_slot = slot;
        } else {
            r->flags |= PRD_TIMING;
            p->flags |= PRD_TIMING;
        }
    }
}

static PRD_TEXT void prb_group_witness(struct prb_group *g)
{
    const bool aligned = accu_rdp_entry_phase(&g->origin);
    if (!aligned) {
        g->flags = PRD_SETUP;
        g->origin = count_now();
    }
    g->status = si[SI_STATUS];
    g->mi = *mi_irq;
    const unsigned error = g->status & SI_ERROR;
    if (!puc_pending(g->status, g->mi, error, false))
        g->flags |= PRD_STATE;

    /* All three loads use the same PC. The 25-clock reply labels the
       slow SI residue, independently of the PIF word-14 return. */
    unsigned slow = 0;
    for (unsigned phase = 0; phase < PRB_PHASES; ++phase) {
        struct prb_sample *const s = &g->sample[phase];
        if (((prb_runner *)PRB_CODE)(s, g->origin, phase)) {
            g->flags |= PRD_SETUP;
            continue;
        }
        const unsigned opening = 2 * ((s->open[0] - g->origin) % 3) + puc_half(s->open) + PRB_TAP_TO_LW;
        const int latency = puc_clocks(s->open, s->close) - PRB_TAP_TO_LW;
        if (!puc_taps(s->open) || !puc_taps(s->close) || opening % 3 != phase ||
            latency < 24 || latency > 25)
            g->flags |= PRD_PHASE;
        if (latency == 25) {
            g->slow = phase;
            slow |= 1u << phase;
        }
        if (!puc_pending(s->status, g->mi, error, false))
            g->flags |= PRD_STATE;
    }
    if (slow != 1u << g->slow)
        g->flags |= PRD_PHASE;
    if (!puc_pending(si[SI_STATUS], *mi_irq, error, false))
        g->flags |= PRD_STATE;
}

static PRD_TEXT void si_parser_rd64_scope(struct accu_result *result, unsigned scope)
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

    struct prd_report *const p = (void *)ACCU_SCRATCH(probe_packet);
    const bool bridge = scope == PRB_SCOPE;
    const bool sweep = bridge || scope == PRF_COMPACT || scope == PRF_FULL;
    const bool full = scope == PRF_FULL || scope == PRD_FULL;
    const unsigned arms = bridge ? PRB_ARMS : sweep ? (full ? PRF_FULL_ARMS : PRF_COMPACT_ARMS)
                                                   : (full ? PRD_ARMS : PRD_CORE);
    const uint32_t *const image = sweep ? si_parser_phase_image : si_parser_rd64_image;
    const uint32_t *const end = sweep ? si_parser_phase_end : si_parser_rd64_end;
    const uint32_t *const write = sweep ? si_parser_phase_wr : si_parser_rd64_wr;
    const uint32_t *const read = sweep ? si_parser_phase_rd : si_parser_rd64_rd;
    const uint32_t *const control = sweep ? si_parser_phase_poll : si_parser_rd64_lw;
    const size_t bytes = 4 * (end - image);
    const uint32_t start = count_now();
    memset(p, 0, sizeof *p);
    p->magic = sweep ? PRF_MAGIC : PRD_MAGIC;
    p->version = bridge ? 3 : sweep ? 2 : 1;
    p->stride = sizeof p->rows[0];
    p->expected = 2 * arms;
    p->source = physical(work->left);
    p->destination = physical(work->right);
    p->code = PUC_CODE;
    p->wr_pc = p->code + 4 * (write - image);
    p->rd_pc = p->code + 4 * (read - image);
    p->control_pc = p->code + 4 * (control - image);
    struct prb_group *const groups = (void *)&p->rows[p->expected];
    const size_t group_bytes = bridge ? PRB_GROUPS * sizeof *groups : 0;
    if (bridge) {
        memset(groups, 0, group_bytes);
        const size_t witness_bytes = 4 * (si_parser_bridge_end - si_parser_bridge_image);
        if (bytes > PRB_CODE - PUC_CODE || witness_bytes > PRB_CODE_BYTES) {
            p->flags = PRD_SETUP;
            goto finish;
        }
        accu_install_code((void *)PRB_CODE, si_parser_bridge_image, witness_bytes);
    }
    if (bytes > PUC_CODE_BYTES || !accu_probe_quiet_ntsc_video() || !accu_refresh_begin(result)) {
        p->flags = PRD_SETUP;
        goto finish;
    }
    p->video = *(volatile const uint32_t *)0xa4400000u;
    accu_install_code((void *)PUC_CODE, image, bytes);
    struct prd_trace *const live = (void *)ACCU_SCRATCH(si_upload_trace);

    /* All packets share this tail word, including the quiet phase reference. */
    prd_prepare(work, &prd_core[0]);
    changed_packet = true;
    if (!write_packet(work->left)) {
        p->flags = PRD_SETUP;
        goto finish;
    }
    for (unsigned i = 0; i < p->expected; ++i) {
        const unsigned slot = i < arms ? i : p->expected - 1 - i;
        struct prd_case c;
        unsigned phase = 0, poll = 0;
        if (sweep) {
            const unsigned paired = 4 * (full ? PRF_PERIOD : sizeof prf_compact_phases);
            c = (struct prd_case){.age = PRD_SETTLED, .mode = (slot & 1) ? PRD_PARSE : PRD_TRANSPORT,
                                  .skip = PRD_UNSKIPPED};
            if (bridge) {
                phase = PRB_FIRST + slot / 2 % (PRB_LAST - PRB_FIRST + 1);
                poll = prb_starts[slot / PRB_GROUP_ROWS];
                if (i % PRB_GROUP_ROWS == 0) {
                    struct prb_group *const g = &groups[i / PRB_GROUP_ROWS];
                    prb_group_witness(g);
                    p->flags |= g->flags;
                }
            } else if (slot < paired) {
                phase = full ? slot / 4 : prf_compact_phases[slot / 4];
                poll = prf_starts[slot / 2 % 2];
            } else {
                phase = prf_extra_phases[(slot - paired) / 2];
                poll = PRF_EXTRA_START;
            }
        } else {
            c = slot < PRD_CORE ? prd_core[slot] : prd_holdout[slot - PRD_CORE];
        }
        struct prd_row *const r = &p->rows[p->complete++];
        *r = (struct prd_row){.age = c.age, .pad = c.pad, .mode = c.mode,
                              .skip = c.skip, .reverse = i >= arms};
        prd_prepare(work, &c);
        *live = (struct prd_trace){0};
        /* The shared completion sampler uses zero as its unset edge. */
        while (count_now() >= UINT32_MAX - 0x40000u)
            ;
        if (!accu_refresh_rising_window(result, true, &r->bank)) {
            r->flags = PRD_SETUP;
        } else {
            r->ri = *(volatile const uint32_t *)0xa4700010u;
            r->status_before = si[SI_STATUS];
            r->mi_before = *mi_irq;
            const unsigned setup = sweep ? phase | poll << PRF_SAMPLE_SHIFT
                                         : c.age | (c.mode == PRD_CPU ? PRD_LW_MODE : 0);
            r->fault = ((prd_runner *)PUC_CODE)(live, p->source, p->destination, setup);
            const bool resumed = accu_refresh_resume(result);
            r->trace = *live;
            r->status_after = si[SI_STATUS];
            r->mi_after = *mi_irq;
            r->flags = resumed && !r->fault ? prd_check(r, work, phase, poll, true) : PRD_SETUP;
        }
        p->flags |= r->flags;
        if (r->flags & (PRD_SETUP | PRD_STATE))
            break;
    }
finish:
    accu_refresh_cleanup(result);
    if (p->complete != p->expected || p->video || result->kind == ACCU_DIFFERENT)
        p->flags |= PRD_SETUP;
    if (changed_packet && wait_idle()) {
        acknowledge();
        if (accu_si_restore_idle_packet(work->saved)) {
            changed_packet = false;
            for (unsigned word = 0; word < WORDS; ++word)
                changed_packet |= pif_ram[word] != work->saved[word];
        }
    }
    if (changed_packet)
        p->flags |= PRD_RESTORE;
    if (!p->flags) {
        if (sweep)
            prf_score(p);
        else
            prd_score(p);
    }
    p->elapsed = count_now() - start;
    if (bridge && p->complete != p->expected)
        memmove(&p->rows[p->complete], groups, group_bytes);
    accu_probe_capture(SI_COMPLETION_OWNER, p,
                       offsetof(struct prd_report, rows) + p->complete * p->stride + group_bytes);
    accu_exact_scored(result, p->flags, PRD_TIMING);
}

#undef PRD_TEXT
#undef PRD_DATA
