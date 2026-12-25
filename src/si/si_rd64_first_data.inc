#define PFD_TEXT __attribute__((noipa, section(".text.accu64.after_scopes.final.353.si_rd64_first_data")))

enum { PFD_MAGIC = 0x50464431, PFD_ROUNDS = 64, PFD_ROW_BYTES = 2048 };
enum { PFD_TERMINAL_ONLY, PFD_NEIGHBOR, PFD_FIRST_WORD, PFD_ARMS };
enum { PFD_SAMPLE = 64 };

struct pfd_early {
    uint32_t neg_open, neg_close, pos_open, pos_close;
    uint32_t value, last_close, samples, unexpected;
};
struct pfd_trace {
    struct prd_trace base;
    union {
        struct pfd_early early;
        struct { uint32_t address, initial, target; } args;
    };
};
struct pfd_row {
    struct prd_row exchange;
    struct pfd_early early;
    uint32_t observer, automatic, ri_after, initial;
};
struct pfd_report {
    uint32_t magic, version, stride, expected, complete, flags, elapsed;
    uint32_t source, destination, code, wr_pc, rd_pc, load_pc, poll_pc, origin, video;
    struct pfd_row rows[];
};

_Static_assert(sizeof(struct pfd_trace) == PFD_TRACE_SIZE &&
               sizeof(struct pfd_trace) <= ACCU_si_upload_trace_BYTES &&
               offsetof(struct pfd_trace, args.address) == PFD_NEG_OPEN &&
               offsetof(struct pfd_trace, args.initial) == PFD_NEG_CLOSE &&
               offsetof(struct pfd_trace, args.target) == PFD_POS_OPEN &&
               offsetof(struct pfd_trace, early.pos_close) == PFD_POS_CLOSE &&
               offsetof(struct pfd_trace, early.value) == PFD_VALUE &&
               offsetof(struct pfd_trace, early.last_close) == PFD_LAST_CLOSE &&
               offsetof(struct pfd_trace, early.samples) == PFD_SAMPLES &&
               offsetof(struct pfd_trace, early.unexpected) == PFD_UNEXPECTED &&
               sizeof(struct pfd_report) + 2 * PFD_ROUNDS * PFD_ARMS * sizeof(struct pfd_row) <=
                   ACCU_probe_packet_BYTES,
               "PFD1 sampler and packet layout");
_Static_assert((ACCU_si_scratch_OFFSET + offsetof(struct si_scratch, right)) % PFD_ROW_BYTES +
                   (WORDS + 1) * sizeof(uint32_t) <= PFD_ROW_BYTES,
               "The observer and its control must share an RDRAM row");

extern const uint32_t si_rd64_first_data_image[], si_rd64_first_data_end[],
                      si_rd64_first_data_wr[], si_rd64_first_data_rd[],
                      si_rd64_first_data_load[], si_rd64_first_data_poll[];
typedef unsigned pfd_runner(struct pfd_trace *, unsigned, unsigned, uint32_t);

static PFD_TEXT unsigned pfd_check(const struct pfd_row *r, uint32_t origin)
{
    const struct prd_trace *const t = &r->exchange.trace;
    const struct pfd_early *const a = &r->early;
    const uint32_t offer = t->read_offer[0];
    const unsigned open = 2u * ((t->lw_close[0] - origin) % 3u) + puc_half(t->lw_close);
    const uint32_t last = a->last_close - offer;
    const uint32_t terminal = r->observer != PFD_TERMINAL_ONLY && last >= PFD_FIXED_LIMIT / 2
                            ? a->last_close + PFD_TERMINAL_DWELL / 2 : offer + PFD_TERMINAL / 2;
    unsigned flags = 0;
    if (!puc_taps(t->lw_close) || open != PFD_GUARD_TAP_PHASE || t->first_count != terminal ||
        (!!(r->ri_after & SIR_RI_ENABLE) != r->automatic) ||
        (!r->automatic && ((r->ri_after ^ r->exchange.ri) & SIR_RI_BANK)))
        flags |= PRD_PHASE;
    if (r->initial != guard_word(1, r->observer == PFD_NEIGHBOR ? WORDS : 0))
        flags |= PRD_DATA_ERROR;
    if (r->observer == PFD_TERMINAL_ONLY)
        return flags;
    if (a->unexpected || a->samples < 2 || !a->neg_open ||
        a->neg_open - offer < PFD_FIRST / 2 || a->neg_open - offer >= a->neg_close - offer ||
        a->neg_close - offer > last || last < PFD_LAST / 2 || last >= terminal - offer)
        flags |= PFD_SAMPLE;
    if (r->observer == PFD_NEIGHBOR) {
        if (a->pos_open || a->value)
            flags |= PFD_SAMPLE;
    } else if (!a->pos_open || a->neg_close - offer > a->pos_open - offer ||
               a->pos_open - offer > a->pos_close - offer ||
               a->pos_close - offer >= t->rd.idle_lo - offer ||
               a->pos_close - offer >= t->rd.irq_lo - offer ||
               a->value != prd_word(0, 0, true, PRD_UNSKIPPED)) {
        flags |= PFD_SAMPLE;
    }
    return flags;
}

/* The first stable word in the DMA destination is a data witness. A cursor
   can advance before RDRAM returns that word. Poll an untouched word in
   the same destination row to control for the extra RDRAM load traffic.
   Start the shared SI/MI terminal poll at the same cut in every arm. */
static PFD_TEXT void si_rd64_first_data_scope(struct accu_result *result)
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
    struct pfd_report *const p = (void *)ACCU_SCRATCH(probe_packet);
    struct pfd_trace *const live = (void *)ACCU_SCRATCH(si_upload_trace);
    volatile const uint32_t *const ri = (void *)0xa4700010u;
    const struct prd_case c = {PRD_SETTLED, 0, PRD_PARSE, PRD_UNSKIPPED};
    const size_t bytes = 4 * (si_rd64_first_data_end - si_rd64_first_data_image);
    const uint32_t start = count_now();
    *p = (struct pfd_report){
        .magic = PFD_MAGIC, .version = 1, .stride = sizeof p->rows[0],
        .expected = 2 * PFD_ROUNDS * PFD_ARMS,
        .source = physical(work->left), .destination = physical(work->right), .code = PUC_CODE,
        .wr_pc = PUC_CODE + 4 * (si_rd64_first_data_wr - si_rd64_first_data_image),
        .rd_pc = PUC_CODE + 4 * (si_rd64_first_data_rd - si_rd64_first_data_image),
        .load_pc = PUC_CODE + 4 * (si_rd64_first_data_load - si_rd64_first_data_image),
        .poll_pc = PUC_CODE + 4 * (si_rd64_first_data_poll - si_rd64_first_data_image),
    };
    if (bytes > PUC_CODE_BYTES || !accu_probe_quiet_ntsc_video() || accu_refresh_devices_busy() ||
        !accu_rdp_entry_phase(&p->origin) || !accu_refresh_begin(result)) {
        p->flags = PRD_SETUP;
        goto finish;
    }
    p->video = *(volatile const uint32_t *)0xa4400000u;
    accu_install_code((void *)PUC_CODE, si_rd64_first_data_image, bytes);

    prd_prepare(work, &c);
    changed_packet = true;
    if (!write_packet(work->left)) {
        p->flags = PRD_SETUP;
        goto finish;
    }
    for (unsigned i = 0; i < p->expected; ++i) {
        const bool reverse = (i / (2 * PFD_ARMS)) & 1u;
        const unsigned order = i % (2 * PFD_ARMS);
        const unsigned arm = reverse ? 2 * PFD_ARMS - 1 - order : order;
        const unsigned observer = arm % PFD_ARMS;
        const unsigned word = observer == PFD_NEIGHBOR ? WORDS : 0;
        const bool automatic = arm < PFD_ARMS;
        struct pfd_row *const r = &p->rows[p->complete++];
        struct prd_row *const x = &r->exchange;
        *r = (struct pfd_row){.exchange = {.age = c.age, .mode = c.mode, .skip = c.skip, .reverse = reverse},
                              .observer = observer, .automatic = automatic};
        prd_prepare(work, &c);
        r->initial = work->right[word];
        *live = (struct pfd_trace){0};
        if (observer != PFD_TERMINAL_ONLY) {
            live->args.address = (uintptr_t)&work->right[word];
            live->args.initial = guard_word(1, word);
            live->args.target = observer == PFD_NEIGHBOR ? live->args.initial : prd_word(0, 0, true, c.skip);
        }
        while (count_now() >= UINT32_MAX - 0x40000u)
            ;
        if (!accu_refresh_rising_window(result, automatic, &x->bank)) {
            x->flags = PRD_SETUP;
        } else {
            x->ri = *ri;
            x->status_before = si[SI_STATUS];
            x->mi_before = *mi_irq;
            x->fault = ((pfd_runner *)PUC_CODE)(live, p->source, p->destination, p->origin);
            if (!x->fault)
                r->ri_after = *ri;
            const bool resumed = accu_refresh_resume(result);
            x->trace = live->base;
            r->early = live->early;
            x->status_after = si[SI_STATUS];
            x->mi_after = *mi_irq;
            x->flags = resumed && !x->fault ? prd_check(x, work, PFD_PHASE, 0, automatic) : PRD_SETUP;
            if (!x->fault)
                x->flags |= pfd_check(r, p->origin);
        }
        p->flags |= x->flags;
        if (x->flags & (PRD_SETUP | PRD_STATE))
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
    p->elapsed = count_now() - start;
    accu_probe_capture(SI_COMPLETION_OWNER, p, sizeof *p + p->complete * p->stride);
    accu_exact_scored(result, p->flags, PRD_TIMING | PFD_SAMPLE);
}

#undef PFD_TEXT
