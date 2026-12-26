#define PST_TEXT __attribute__((noipa, section(".text.accu64.after_scopes.final.461.si_settled_store")))

enum {
    PST_MAGIC = 0x50535431, /* PST1 */
    PST_LANES = 3, PST_MODES = 7, PST_ROWS = PST_LANES * PST_MODES,
    PST_GUARD_POSITION = 76, PST_UPLOAD_SERVICE = 57, PST_STORE_SERVICE = 27,
    PST_PATHS = 16,
};

struct pst_trace {
    uint32_t reference[3], guard, bank[3], start, steps, history, previous;
    uint32_t upload[3];
    struct puc_edges upload_edges;
    struct puc_ack ack;
    uint32_t store[3], store_end[3];
    struct puc_edges store_edges;
    struct pus_read recovery[PST_RECOVERY_COUNT];
    uint32_t signatures[4][2], matched, candidates, final_ack[2], bank_next[3], offer_position;
};
struct pst_row {
    uint32_t mode, lane, reverse, flags, fault;
    uint32_t before_status, before_mi, ack_status, ack_mi, tail_status, tail_mi;
    uint32_t upload_candidate, upload_admission, store_candidate, store_admission, paths;
    struct pst_trace trace;
    uint32_t packet[WORDS];
};
struct pst_packet {
    uint32_t magic, version, profile, stride, complete, expected, flags, elapsed;
    uint32_t code, upload_pc, store_pc, poll_pc, read_pc, origin, ri_before, ri_after;
    struct pst_row rows[PST_ROWS];
};

extern const uint32_t pst_image[], pst_upload[], pst_store[], pst_poll[], pst_read[], pst_end[];
typedef unsigned pst_runner(struct pst_trace *, unsigned, unsigned, unsigned);

_Static_assert(sizeof(struct pst_trace) == PST_TRACE_BYTES &&
               offsetof(struct pst_trace, bank) == PST_BANK &&
               offsetof(struct pst_trace, upload_edges) == PST_UPLOAD_EDGES &&
               offsetof(struct pst_trace, ack) == PST_ACK &&
               offsetof(struct pst_trace, store) == PST_STORE &&
               offsetof(struct pst_trace, store_edges) == PST_STORE_EDGES &&
               offsetof(struct pst_trace, recovery) == PST_RECOVERY &&
               offsetof(struct pst_trace, signatures) == PST_SIGNATURES &&
               offsetof(struct pst_trace, matched) == PST_MATCHED &&
               offsetof(struct pst_trace, bank_next) == PST_BANK_NEXT &&
               offsetof(struct pst_trace, offer_position) == PST_OFFER_POSITION &&
               sizeof(struct pst_row) == 416 && offsetof(struct pst_packet, rows) == 64 &&
               sizeof(struct pst_packet) <= ACCU_probe_packet_BYTES,
               "PST1 scratch and packet layout");
_Static_assert(ACCU_SCRATCH_BASE + ACCU_si_scratch_OFFSET + ACCU_si_scratch_BYTES <= PST_CODE &&
               PST_CODE + PST_CODE_BYTES ==
                   ACCU_SCRATCH_BASE + ACCU_si_upload_trace_OFFSET &&
               ACCU_si_upload_trace_OFFSET + PST_TRACE_BYTES <= ACCU_probe_packet_OFFSET,
               "PST1 uses the existing SI image and adjacent trace space");

/* Eligibility starts at position 79, just after the I/O return. The
   first 27 words have the same mask used by pxs_next(); the remaining
   words go through the main-loop header and into its first delay block.
   See check_si_pif_admission.py and pif.sm5.asm MainLoop. */
static const char pst_background[] =
    "--xxx-xx-xxx-xxxxxxxx-xx-x-xxxxxx-xxxx-xx-xxx-xxxxxxxx-xx-x-xxxxxx-xxx"
    "xxx-xx"
    "xxxx.xxxx.xxxxxxxxxxx.x";

static unsigned pst_next(unsigned pos, unsigned path)
{
    const unsigned end = 79 + sizeof pst_background - 1;
    for (; pos < end; ++pos) {
        if (pos < 79)
            return pos;
        const unsigned word = pos - 79;
        const char code = pst_background[word];
        if (code == '-' || (word == 76 + 13 && (path & 8)))
            continue;
        if (code == '.') {
            const unsigned skip = word == 76 + 4 ? 0 : word == 76 + 9 ? 1 : 2;
            if (path & (1u << skip))
                continue;
        }
        return pos;
    }
    return 0;
}

static bool pst_at(const struct puc_edges *edges, uint32_t start, int at)
{
    return (int32_t)(edges->idle_lo - start) <= at + 2 &&
           (int32_t)(edges->idle_hi - start) >= at - 2 &&
           (int32_t)(edges->irq_lo - start) <= at + 2 &&
           (int32_t)(edges->irq_hi - start) >= at - 2;
}

static PST_TEXT bool pst_score(struct pst_row *row)
{
    const struct pst_trace *const t = &row->trace;
    const uint32_t origin = t->reference[0];
    const unsigned guard = t->matched;
    const bool upload = row->mode != PST_SW_ONLY;
    const bool store = row->mode != PST_WR_ONLY;
    const bool chain = upload && store;
    unsigned position = PST_GUARD_POSITION + 2 + row->lane;
    unsigned service = PST_STORE_SERVICE;
    if (upload) {
        row->upload_candidate = position;
        const unsigned admitted = pst_next(position, 0);
        row->upload_admission = admitted;
        const int words = PST_UPLOAD_SERVICE + admitted - guard;
        if (!admitted || !pst_at(&t->upload_edges, origin, words * PUC_EPOCH + PUC_EPOCH / 2))
            return false;
        if (chain) {
            /* Immediate recovery controls count 64 occupied words for
               WR64B (57.5 + 36.5 - 30). The free remainder advances
               on the original serial lattice up to the settled gate. */
            const unsigned periods = puc_clocks(t->reference, t->store) / (2 * PUC_EPOCH);
            if (periods < PST_UPLOAD_WORDS + PST_DIRECT_LEAD)
                return false;
            position = guard + periods - PST_UPLOAD_WORDS - PST_DIRECT_LEAD;
            service += PST_UPLOAD_WORDS;
        } else {
            service = PST_UPLOAD_SERVICE;
        }
    }
    if (store)
        row->store_candidate = position;
    for (unsigned path = 0; path < PST_PATHS; ++path) {
        unsigned pos = pst_next(position, path);
        if (!pos)
            continue;
        const unsigned admitted = pos;
        const int words = service + pos - guard;
        if (store && !pst_at(&t->store_edges, origin, words * PUC_EPOCH + PUC_EPOCH / 2))
            continue;
        bool match = true;
        for (unsigned j = 0; j < PST_RECOVERY_COUNT; ++j) {
            pos = pos ? pst_next(pos + 1, path) : 0;
            if (!pos) {
                match = false;
                break;
            }
            const int predicted = 2 * (service + 37 + 30 * j + pos - guard) * PUC_EPOCH;
            const int observed = puc_clocks(t->reference, t->recovery[j].close);
            match &= observed >= predicted - 5 && observed <= predicted + 5;
        }
        if (match) {
            if (store && !row->paths)
                row->store_admission = admitted;
            else if (store && row->store_admission != admitted)
                row->store_admission = 0;
            row->paths |= 1u << path;
        }
    }
    return row->paths != 0;
}

static unsigned pst_bank_phase(const struct pst_trace *t, const uint32_t stamp[3])
{
    const uint32_t center = t->bank[0] + (t->bank[1] - t->bank[0]) / 2;
    return ((stamp[0] - center + PUC_STORE_CLOCK / 2) * PST_BANK_SCALE) % PST_BANK_PERIOD;
}

static PST_TEXT unsigned pst_check(struct pst_row *r)
{
    const struct pst_trace *const t = &r->trace;
    const bool upload = r->mode != PST_SW_ONLY;
    const bool store = r->mode != PST_WR_ONLY;
    const bool chain = upload && store;
    const uint32_t error = r->before_status & SI_ERROR;
    unsigned flags = 0;
    if (!puc_pending(r->before_status, r->before_mi, error, false) ||
        !puc_pending(r->ack_status, r->ack_mi, error, false) ||
        !puc_pending(r->tail_status, r->tail_mi, error, false) ||
        (upload && !puc_edge_seen(&t->upload_edges, t->upload[0], error)) ||
        (store && !puc_edge_seen(&t->store_edges, t->store[0], error)) ||
        (chain && !prd_ack_seen(&t->upload_edges, &t->ack, error)))
        flags |= OWNER_DIRECT;
    const unsigned entry = t->matched - 75;
    const uint32_t history = t->history & 0xfffffff;
    /* BANK polling can itself miss an opportunity. Use the full
       measured separation rather than inferring an ordinal from
       polarity. The assembly bounds acquisition to under four lines. */
    const unsigned gap = (t->bank_next[1] - t->bank[1]) * PST_BANK_SCALE;
    const unsigned periods = (gap + PST_BANK_PERIOD / 2) / PST_BANK_PERIOD;
    if (!(t->bank[2] & SIR_RI_ENABLE) || !!(t->bank[2] & SIR_RI_BANK) != !r->reverse ||
        (t->bank[2] ^ t->bank_next[2]) != SIR_RI_BANK ||
        !periods || periods > 3 || t->bank_next[1] - t->bank_next[0] > 128 ||
        (t->bank_next[0] - t->bank[1]) * PST_BANK_SCALE > periods * PST_BANK_PERIOD ||
        (t->bank_next[1] - t->bank[0]) * PST_BANK_SCALE < periods * PST_BANK_PERIOD ||
        t->bank[1] - t->bank[0] > 128 || t->start - t->bank_next[1] > 4096 ||
        t->steps < 28 || t->steps >= PXS_LIMIT || entry >= 4 || t->matched >= t->offer_position ||
        (history != pxs_history[entry][0] && history != pxs_history[entry][1]))
        flags |= OWNER_SETUP;
    if (t->guard != SI_POSTED_GUARD)
        flags |= OWNER_WORDS;
    for (unsigned j = 0; j < PST_RECOVERY_COUNT; ++j) {
        if (!puc_taps(t->recovery[j].close))
            flags |= OWNER_SETUP;
        if (t->recovery[j].value != SI_POSTED_GUARD)
            flags |= OWNER_WORDS;
    }
    if (t->final_ack[0] - t->recovery[PST_RECOVERY_COUNT - 1].close[0] > 256 ||
        t->final_ack[1] - t->final_ack[0] > 256)
        flags |= OWNER_SETUP;
    const int opening = (upload ? 480 : 528) + ((int)r->lane + PST_GUARD_POSITION - (int)t->matched) * PUC_EPOCH;
    const uint32_t *const first = upload ? t->upload : t->store;
    const unsigned first_phase = pst_bank_phase(t, first);
    if (!puc_taps(t->reference) || !puc_taps(first) ||
        puc_clocks(t->reference, first) != 2 * opening + PUC_EPOCH + (int)r->reverse ||
        (upload && (first_phase < (PST_BANK_MIN_UPLOAD - 64) * PST_BANK_SCALE ||
                    first_phase > (PST_BANK_MAX_UPLOAD + 64) * PST_BANK_SCALE)))
        flags |= OWNER_SETUP;
    if (store && (!puc_taps(t->store) || !puc_taps(t->store_end) ||
                  puc_clocks(t->store, t->store_end) != 9))
        flags |= OWNER_SETUP;
    if (chain) {
        const unsigned phase = pst_bank_phase(t, t->store);
        const int clocks = puc_clocks(t->reference, t->store);
        const int clock = clocks % (2 * PUC_EPOCH);
        if (clock != (r->mode == PST_CHAIN_24 ? PUC_EPOCH : 0) ||
            phase < (PST_BANK_MIN - 128) * PST_BANK_SCALE ||
            phase > (PST_BANK_MAX_STORE + 128) * PST_BANK_SCALE)
            flags |= OWNER_SETUP;
        if (r->mode < PST_CHAIN_TARGET) {
            if (t->store[0] - t->ack.hi < PUC_SETTLED || t->store[0] - t->ack.hi > PUC_SETTLED + 256)
                flags |= OWNER_SETUP;
        } else {
            const int target = PST_TARGET_POS + (int)r->mode - PST_CHAIN_TARGET;
            const int words = target - (int)t->matched + PST_UPLOAD_WORDS + PST_DIRECT_LEAD;
            if (clocks != 2 * words * PUC_EPOCH ||
                t->store[0] - t->upload_edges.idle_hi < 4000 ||
                t->store[0] - t->upload_edges.irq_hi < 4000)
                flags |= OWNER_SETUP;
        }
    }
    return flags;
}

static PST_TEXT void si_settled_store_admission(struct accu_result *result, unsigned profile)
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
    struct pst_packet *const p = (void *)ACCU_SCRATCH(probe_packet);
    struct pst_trace *const live = (void *)ACCU_SCRATCH(si_upload_trace);
    volatile const uint32_t *const ri = (void *)0xa4700010u;
    const uint32_t start = count_now();
    *p = (struct pst_packet){
        .magic = PST_MAGIC, .version = 5, .profile = profile, .expected = PST_ROWS,
        .stride = sizeof(struct pst_row), .code = PST_CODE,
        .upload_pc = PST_CODE + 4 * (pst_upload - pst_image), .store_pc = PST_CODE + 4 * (pst_store - pst_image),
        .poll_pc = PST_CODE + 4 * (pst_poll - pst_image), .read_pc = PST_CODE + 4 * (pst_read - pst_image),
    };
    const size_t bytes = 4 * (pst_end - pst_image);
    if (bytes > PST_CODE_BYTES || !accu_probe_quiet_ntsc_video() || !accu_rdp_entry_phase(&p->origin)) {
        p->flags = OWNER_SETUP;
        goto finish;
    }
    struct refresh_vi_horizontal horizontal;
    refresh_vi_match_ntsc(&horizontal, PST_H_SYNC);
    const uint32_t changed = count_now();
    while (count_now() - changed < TICKS_FROM_US(180))
        ;
    p->ri_before = *ri;
    if (!(p->ri_before & SIR_RI_ENABLE)) {
        p->flags = OWNER_SETUP;
        refresh_vi_restore_horizontal(&horizontal);
        goto finish;
    }
    accu_install_code((void *)PST_CODE, pst_image, bytes);
    for (unsigned j = 0; j < WORDS; ++j)
        work->packet[j] = j == 2 ? SI_POSTED_GUARD : packet_word(j);

    const bool reverse = profile == PST_REVERSE;
    for (unsigned i = 0; i < PST_ROWS; ++i) {
        const unsigned cell = reverse ? PST_ROWS - 1 - i : i;
        struct pst_row *const r = &p->rows[p->complete++];
        *r = (struct pst_row){.mode = cell / PST_LANES, .lane = cell % PST_LANES, .reverse = reverse};
        if (!upload_packet()) {
            p->flags |= r->flags = OWNER_SETUP;
            break;
        }
        si[SI_DRAM] = physical(work->packet);
        fence();
        r->before_status = si[SI_STATUS];
        r->before_mi = *mi_irq;
        *live = (struct pst_trace){.offer_position = PST_GUARD_POSITION + 2 + r->lane};
        memcpy(live->signatures, pxs_history, sizeof live->signatures);
        const unsigned age = (r->mode == PST_SW_ONLY ? 528 : 480) + r->lane * PUC_EPOCH;
        r->fault = ((pst_runner *)PST_CODE)(live, 2 * age + PUC_EPOCH + reverse, r->mode, reverse);
        if (r->fault) {
            r->trace = *live;
            p->flags |= r->flags = r->fault == PST_TERMINAL ? OWNER_DIRECT : OWNER_SETUP;
            break;
        }
        const uint32_t before_ack = count_now();
        acknowledge();
        r->ack_status = si[SI_STATUS];
        r->ack_mi = *mi_irq;
        const uint32_t after_ack = count_now();
        r->trace = *live;
        r->trace.final_ack[0] = before_ack;
        r->trace.final_ack[1] = after_ack;
        r->flags = 0;
        for (unsigned j = 0; j < WORDS; ++j) {
            r->packet[j] = pif_ram[j];
            const uint32_t want = j == 1 && r->mode != PST_WR_ONLY ? SI_POSTED_TAG : work->packet[j];
            if (r->packet[j] != want)
                r->flags |= OWNER_WORDS;
        }
        r->tail_status = si[SI_STATUS];
        r->tail_mi = *mi_irq;
        r->flags |= pst_check(r);
        if (!(r->flags & (OWNER_SETUP | OWNER_DIRECT)) && !pst_score(r))
            r->flags |= OWNER_TIMING;
        p->flags |= r->flags;
    }

    p->ri_after = *ri;
    if ((p->ri_before ^ p->ri_after) & ~SIR_RI_BANK)
        p->flags |= OWNER_SETUP;
    refresh_vi_restore_horizontal(&horizontal);
    if (changed_packet) {
        if (!wait_idle() || !accu_si_restore_idle_packet(work->saved)) {
            p->flags |= OWNER_WR64B;
        } else {
            bool restored = true;
            for (unsigned j = 0; j < WORDS; ++j)
                restored &= pif_ram[j] == work->saved[j];
            if (restored)
                changed_packet = false;
            else
                p->flags |= OWNER_WORDS;
        }
    }
finish:
    p->elapsed = count_now() - start;
    accu_probe_capture(SI_COMPLETION_OWNER, p, offsetof(struct pst_packet, rows) + p->complete * sizeof p->rows[0]);
    accu_exact(result, p->flags, 0);
}

#undef PST_TEXT
