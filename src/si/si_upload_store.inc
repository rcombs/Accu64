#define PUC_TEXT __attribute__((noipa, section(".text.accu64.after_scopes.final.3.si_upload_store")))

enum {
    PUC_MAGIC = 0x50554331, /* PUC1 */
    PUC_CUTS = PUC_LAST_GAP / PUC_STEP + 2, PUC_PHASES = 2,
    PUC_COMPACT_LINE = SOW_GUARD_BANK_PERIOD / PXR_BANK_SCALE,
    PUC_COMPACT_LINES = 3, PUC_COMPACT_END_MARGIN = 128,
};
enum { PUC_WRITE_ONLY, PUC_READ_1536, PUC_READ_1792, PUC_IDLE_1536, PUC_IDLE_1792, PUC_ARMS };
enum { PUC_CELLS = PUC_CUTS * PUC_PHASES * PUC_ARMS, PUC_ROWS = 2 * PUC_CELLS,
       PUC_COMPACT_ROWS = 2 * PUC_PHASES * PUC_ARMS };

struct puc_edges {
    uint32_t idle_lo, idle_hi, irq_lo, irq_hi;
    uint32_t first_status, first_mi, status, mi;
};
struct puc_ack { uint32_t lo, hi, status, mi; };
struct puc_window { int lo, hi; };
struct puc_trace {
    uint32_t reference[3], guard, initial_status, initial_mi, upload[3];
    struct puc_edges upload_edges;
    struct puc_ack upload_ack;
    uint32_t open[3], close[3], read_open[3], read_close[3], read_value;
    struct puc_edges store_edges;
    uint32_t post_status, post_mi;
    uint32_t bank_lo, bank_hi, bank_word, reserved;
};
struct puc_row {
    uint32_t visit, gap, phase, arm, flags, word, neighbor;
    uint32_t ack_status, ack_mi, settled_status, settled_mi;
    struct puc_trace trace;
};
struct puc_header {
    uint32_t magic, version, profile, stride, complete, expected, flags, elapsed;
    uint32_t code, store_pc, read_pc, ri_before, ri_after;
};
struct puc_packet {
    struct puc_header header;
    struct puc_row rows[PUC_ROWS];
};
struct puc_compact_packet {
    struct puc_header header;
    struct puc_row rows[PUC_COMPACT_ROWS];
};
static volatile const struct puc_compact_packet *puc_compact_recent ACCU_TRACE_STATE;

enum {
    ACCU_si_upload_code_OFFSET = ACCU_SI_STREAM_CODE_OFFSET,
    ACCU_si_upload_code_BYTES = PUC_CODE_BYTES,
    ACCU_si_upload_trace_OFFSET = ACCU_si_upload_code_OFFSET + PUC_CODE_BYTES,
    ACCU_si_upload_trace_BYTES = PUC_TRACE_BYTES,
};
ACCU_SCRATCH_CHECK(si_upload_code, PUC_CODE_BYTES, 32);
ACCU_SCRATCH_CHECK(si_upload_trace, PUC_TRACE_BYTES, 16);
ACCU_SCRATCH_BEFORE(si_upload_code, si_upload_trace);
ACCU_SCRATCH_BEFORE(si_upload_trace, probe_packet);
ACCU_SCRATCH_BEFORE(si_scratch, si_upload_code);
_Static_assert(sizeof(struct puc_trace) == PUC_TRACE_BYTES &&
               offsetof(struct puc_trace, upload_edges) == PUC_UPLOAD_EDGES &&
               offsetof(struct puc_trace, upload_ack) == PUC_ACK &&
               offsetof(struct puc_trace, open) == PUC_OPEN &&
               offsetof(struct puc_trace, read_close) == PUC_READ_CLOSE &&
               offsetof(struct puc_trace, store_edges) == PUC_STORE_EDGES &&
               offsetof(struct puc_trace, post_mi) == PUC_POST_MI &&
               offsetof(struct puc_trace, bank_lo) == PUC_BANK_LO &&
               sizeof(struct puc_row) == 236 && sizeof(struct puc_header) == 52 &&
               sizeof(struct puc_packet) <= ACCU_probe_packet_BYTES,
               "PUC1 fixed image and packet layout");
_Static_assert(PUC_EPOCH == SIR_PERIOD && PUC_STEP % PUC_EPOCH == 0 &&
               PUC_SETTLED % PUC_EPOCH == 0, "Keep every gap on the requested serial phase");

extern const uint32_t puc_image[], puc_end[], puc_store[], puc_read[];
typedef unsigned puc_runner(volatile struct puc_trace *, unsigned, unsigned, unsigned);

static unsigned puc_delay(unsigned arm)
{
    return arm == PUC_WRITE_ONLY ? 0 : arm == PUC_READ_1536 || arm == PUC_IDLE_1536 ? 1536 : 1792;
}

static unsigned puc_half(const volatile uint32_t taps[3])
{
    return taps[1] - taps[0] - 1;
}

static bool puc_taps(const volatile uint32_t taps[3])
{
    return puc_half(taps) <= 1 && taps[2] - taps[0] == 3;
}

static int puc_clocks(const volatile uint32_t start[3], const volatile uint32_t end[3])
{
    return 2 * (int32_t)(end[0] - start[0]) + (int)puc_half(end) - (int)puc_half(start);
}

static bool puc_pending(uint32_t status, uint32_t mi, uint32_t inherited_error, bool pending)
{
    return (status & (SI_BUSY | SI_ERROR)) == inherited_error &&
           ((status & SI_INTERRUPT) != 0) == pending && ((mi & MI_SI) != 0) == pending;
}

static inline __attribute__((always_inline))
bool puc_edge_within(const volatile struct puc_edges *e, uint32_t start,
                     uint32_t inherited_error, unsigned limit)
{
    return (e->first_status & SI_BUSY) &&
           (e->first_status & (SI_ERROR | SI_INTERRUPT)) == inherited_error &&
           !(e->first_mi & MI_SI) && puc_pending(e->status, e->mi, inherited_error, true) &&
           e->idle_lo != start && e->irq_lo != start &&
           e->idle_hi - start <= limit && e->irq_hi - start <= limit &&
           e->idle_hi - e->idle_lo <= 256 && e->irq_hi - e->irq_lo <= 256;
}

static bool puc_edge_seen(const volatile struct puc_edges *e, uint32_t start, uint32_t inherited_error)
{
    return puc_edge_within(e, start, inherited_error, 8192);
}

static PUC_TEXT unsigned puc_check(const volatile struct puc_row *r, uint32_t inherited_error, bool compact)
{
    const volatile struct puc_trace *const t = &r->trace;
    const bool store = r->arm < PUC_IDLE_1536;
    const unsigned delay = puc_delay(r->arm);
    unsigned flags = 0;
    if (!puc_pending(t->initial_status, t->initial_mi, inherited_error, false) ||
        !puc_edge_seen(&t->upload_edges, t->upload[0], inherited_error) ||
        !puc_pending(t->upload_ack.status, t->upload_ack.mi, inherited_error, false) ||
        !puc_pending(t->post_status, t->post_mi, inherited_error, store) ||
        !puc_pending(r->ack_status, r->ack_mi, inherited_error, false) ||
        !puc_pending(r->settled_status, r->settled_mi, inherited_error, false) ||
        (!delay && !puc_edge_seen(&t->store_edges, t->open[0], inherited_error)))
        flags |= OWNER_DIRECT;
    if (!puc_taps(t->reference) || !puc_taps(t->upload) || !puc_taps(t->open) || !puc_taps(t->close) ||
        puc_clocks(t->reference, t->upload) != 2 * PWC_UPLOAD_AT ||
        puc_clocks(t->reference, t->open) % (2 * PUC_EPOCH) != 2 * (int)r->phase ||
        t->upload_ack.lo - t->upload_edges.idle_hi > 256 ||
        t->upload_ack.lo - t->upload_edges.irq_hi > 256 ||
        t->upload_ack.hi - t->upload_ack.lo > 256 ||
        t->open[0] - t->upload_ack.hi - r->gap > 256 ||
        (delay && (!puc_taps(t->read_open) || !puc_taps(t->read_close) ||
                   puc_clocks(t->open, t->read_open) != 2 * (int)delay)))
        flags |= OWNER_SETUP;
    if (r->gap == PUC_SETTLED) {
        /* The compact visit also keeps the settled dependent read
           clear of the next BANK opportunity. The independent full
           profiles retain their parked NTSC line and fourth-edge gate. */
        const unsigned line = compact ? PUC_COMPACT_LINE : 2979;
        const unsigned lines = compact ? PUC_COMPACT_LINES : 4;
        const int32_t begin = (int32_t)(t->open[0] - t->bank_hi - lines * line);
        const int32_t end = (int32_t)(t->open[0] - t->bank_lo - lines * line);
        if (!(t->bank_word & SIR_RI_ENABLE) || t->bank_hi - t->bank_lo > 96 ||
            begin < 160 || end > 640)
            flags |= OWNER_SETUP;
        if (compact && delay &&
            t->read_close[2] - t->bank_lo > (lines + 1) * line - PUC_COMPACT_END_MARGIN)
            flags |= OWNER_SETUP;
    }
    const uint32_t word = store ? SI_POSTED_TAG : packet_word(1);
    if (t->guard != SI_POSTED_GUARD || r->word != word || r->neighbor != SI_POSTED_GUARD ||
        (delay && t->read_value != word))
        flags |= OWNER_WORDS;
    return flags;
}

static PUC_TEXT bool puc_measure(volatile struct puc_row *r, bool compact)
{
    volatile struct si_scratch *const work = uncached_scratch();
    struct puc_trace *const live = (void *)ACCU_SCRATCH(si_upload_trace);
    const bool store = r->arm < PUC_IDLE_1536;
    const uint32_t inherited_error = si[SI_STATUS] & SI_ERROR;
    if (!upload_packet()) {
        r->flags = OWNER_SETUP;
        return false;
    }
    si[SI_DRAM] = physical(work->packet);
    fence();
    memset(live, 0, sizeof *live);
    const unsigned fault = ((puc_runner *)PUC_CODE)(live, r->gap, r->phase | store, puc_delay(r->arm));
    r->trace = *live;
    if (fault) {
        r->flags = OWNER_DIRECT;
        return false;
    }
    acknowledge();
    r->ack_status = si[SI_STATUS];
    r->ack_mi = *mi_irq;
    for (unsigned i = 0; i < WORDS; ++i) {
        const uint32_t actual = pif_ram[i];
        if (i == 1)
            r->word = actual;
        if (i == 2)
            r->neighbor = actual;
        const uint32_t want = i == 1 && store ? SI_POSTED_TAG : work->packet[i];
        if (actual != want)
            r->flags |= OWNER_WORDS;
    }
    const uint32_t start = count_now();
    while (count_now() - start < 2 * PUC_EPOCH)
        ;
    r->settled_status = si[SI_STATUS];
    r->settled_mi = *mi_irq;
    r->flags |= puc_check(r, inherited_error, compact);
    return !(r->flags & OWNER_DIRECT);
}

static PUC_TEXT void puc_score(const volatile struct puc_row *rows, unsigned count, unsigned profile)
{
    const volatile struct puc_row *first[2][PUC_PHASES], *settled[2][PUC_PHASES];
    for (unsigned i = 0; i < count; ++i) {
        const volatile struct puc_row *const r = &rows[i];
        const volatile struct puc_trace *const t = &r->trace;
        const uint32_t sw = t->open[0] + PUC_STORE_CLOCK / 2;
        const volatile struct puc_edges *const u = &t->upload_edges;
        const uint32_t ready_lo = (int32_t)(u->idle_lo - u->irq_lo) < 0 ? u->irq_lo : u->idle_lo;
        const uint32_t ready_hi = (int32_t)(u->idle_hi - u->irq_hi) < 0 ? u->irq_hi : u->idle_hi;
        const struct puc_window age = {sw - ready_hi, sw - ready_lo + 1};
        const bool early = age.hi <= 12 * PUC_EPOCH;
        const bool late = age.lo >= 20 * PUC_EPOCH;

        /* The three-clock retirement includes the branch and its delay
           slot. Report errors in Count, rounding a half away from zero. */
        const int error = puc_clocks(t->open, t->close) - 9;
        accu_timing_in_range((error + (error > 0) - (error < 0)) / 2, 0, 0);
        accu_timing_at_least(age.lo, r->gap);
        accu_timing_at_most(age.hi, r->gap + 320);
        if (r->arm == PUC_WRITE_ONLY) {
            const unsigned phase = r->phase / (PUC_EPOCH / 2);
            if (!r->gap)
                first[r->visit][phase] = r;
            else if (r->gap == PUC_SETTLED)
                settled[r->visit][phase] = r;

            const volatile struct puc_edges *const e = &t->store_edges;
            if (early) {
                /* Resolve the early plateau from upload completion. Both
                   edge brackets include their own polling uncertainty. */
                accu_timing_overlaps(e->idle_lo - ready_hi, e->idle_hi - ready_lo + 1,
                                     33 * PUC_EPOCH, 37 * PUC_EPOCH);
                accu_timing_overlaps(e->irq_lo - ready_hi, e->irq_hi - ready_lo + 1,
                                     33 * PUC_EPOCH, 37 * PUC_EPOCH);
            } else if (late) {
                accu_timing_overlaps(e->idle_lo - sw - 1, e->idle_hi - sw + 1,
                                     16 * PUC_EPOCH, 20 * PUC_EPOCH);
                accu_timing_overlaps(e->irq_lo - sw - 1, e->irq_hi - sw + 1,
                                     16 * PUC_EPOCH, 20 * PUC_EPOCH);
            }
            continue;
        }

        const int cpu_phase = puc_clocks(t->reference, t->read_close) % (2 * PUC_EPOCH);
        const int residual = cpu_phase < PUC_EPOCH ? cpu_phase : cpu_phase - 2 * PUC_EPOCH;
        /* As in PWC1, the guarded dependent-use witnesses can differ by
           three CPU clocks. The exact offer halves are checked above. */
        accu_timing_in_range(residual / 2, -PWC_CLOSE_SKEW / 2, PWC_CLOSE_SKEW / 2);
        const unsigned latency = t->read_close[0] - t->read_open[2];
        accu_timing_at_least(latency, SIR_MIN_READ);
        if (r->arm >= PUC_IDLE_1536) {
            accu_timing_at_most(latency, 23 * PUC_EPOCH);
        } else if (early) {
            accu_timing_overlaps(t->read_close[0] - ready_hi, t->read_close[0] - ready_lo + 1,
                                 70 * PUC_EPOCH, 76 * PUC_EPOCH);
        } else if (late) {
            const int epoch = r->arm == PUC_READ_1536 ? 56 * PUC_EPOCH - r->phase :
                                                       58 * PUC_EPOCH + r->phase;
            accu_timing_in_range((int32_t)(t->read_close[0] - sw),
                                  epoch - 2 * PUC_EPOCH, epoch + 2 * PUC_EPOCH);
        }
    }

    const unsigned visits = count == PUC_COMPACT_ROWS ? 1 : 2;
    for (unsigned visit = 0; visit < visits; ++visit) {
        const int step = (visit != 0) != (profile == PUC_REVERSE) ? -1 : 1;
        for (unsigned phase = 0; phase < PUC_PHASES; ++phase) {
            const volatile struct puc_row *const a = first[visit][phase];
            const volatile struct puc_row *const b = settled[visit][phase];
            const volatile struct puc_edges *const recent = &a->trace.store_edges;
            const volatile struct puc_edges *const quiet = &b->trace.store_edges;
            const uint32_t a_open = a->trace.open[0], b_open = b->trace.open[0];
            accu_timing_at_least((int32_t)(recent->idle_lo - a_open) -
                                 (int32_t)(quiet->idle_hi - b_open), 8 * PUC_EPOCH);
            accu_timing_at_least((int32_t)(recent->irq_lo - a_open) -
                                 (int32_t)(quiet->irq_hi - b_open), 8 * PUC_EPOCH);
            for (int cut = PUC_READ_1536; cut <= PUC_READ_1792; ++cut) {
                const int idle = PUC_IDLE_1536 + cut - PUC_READ_1536;
                const volatile struct puc_trace *const ar = &(a + step * cut)->trace;
                const volatile struct puc_trace *const ai = &(a + step * idle)->trace;
                const volatile struct puc_trace *const br = &(b + step * cut)->trace;
                const volatile struct puc_trace *const bi = &(b + step * idle)->trace;
                const int recent_extra = (int32_t)(ar->read_close[0] - ar->open[0]) -
                                         (int32_t)(ai->read_close[0] - ai->open[0]);
                const int quiet_extra = (int32_t)(br->read_close[0] - br->open[0]) -
                                        (int32_t)(bi->read_close[0] - bi->open[0]);
                accu_timing_at_least(recent_extra, 6 * PUC_EPOCH);
                if (cut == PUC_READ_1536)
                    accu_timing_at_least(quiet_extra, PUC_EPOCH);
                else
                    accu_timing_in_range(quiet_extra, -2 * PUC_EPOCH, 2 * PUC_EPOCH);
            }
        }
    }
}

static PUC_TEXT bool puc_install(volatile struct puc_header *h, unsigned profile, unsigned expected)
{
    *h = (struct puc_header){.magic = PUC_MAGIC, .version = 2, .profile = profile,
                             .stride = sizeof(struct puc_row), .expected = expected,
                             .code = PUC_CODE, .store_pc = PUC_CODE + 4 * (puc_store - puc_image),
                             .read_pc = PUC_CODE + 4 * (puc_read - puc_image)};
    volatile const uint32_t *const ri = (void *)0xa4700010u;
    h->ri_before = *ri;
    const size_t bytes = 4 * (puc_end - puc_image);
    if (bytes > PUC_CODE_BYTES || !(h->ri_before & SIR_RI_ENABLE)) {
        h->flags = OWNER_SETUP;
        return false;
    }
    accu_install_code((void *)PUC_CODE, puc_image, bytes);
    volatile struct si_scratch *const work = uncached_scratch();
    for (unsigned i = 0; i < WORDS; ++i)
        work->packet[i] = i == 2 ? SI_POSTED_GUARD : packet_word(i);
    return true;
}

static PUC_TEXT void puc_finish(volatile struct puc_header *h, volatile struct puc_row *rows)
{
    volatile const uint32_t *const ri = (void *)0xa4700010u;
    h->ri_after = *ri;
    if (h->complete != h->expected || ((h->ri_after ^ h->ri_before) & ~SIR_RI_BANK))
        h->flags |= OWNER_SETUP;
    if (!h->flags)
        puc_score(rows, h->complete, h->profile);
    volatile const uint32_t *const saved = uncached_scratch()->saved;
    const uint32_t inherited_error = si[SI_STATUS] & SI_ERROR;
    if (!wait_idle() || !accu_si_restore_idle_packet(saved)) {
        h->flags |= OWNER_WR64B;
        return;
    }
    for (unsigned i = 0; i < WORDS; ++i)
        if (pif_ram[i] != saved[i])
            h->flags |= OWNER_WR64B;
    if ((si[SI_STATUS] & SI_ERROR) != inherited_error)
        h->flags |= OWNER_WR64B;
    if (!(h->flags & OWNER_WR64B))
        changed_packet = false;
}

static PUC_TEXT void puc_collect(volatile struct puc_header *h, volatile struct puc_row *rows)
{
    const bool compact = h->profile == 0;
    for (unsigned i = 0; i < h->expected; ++i) {
        const unsigned visit = i / PUC_CELLS;
        const bool reverse = (visit != 0) != (h->profile == PUC_REVERSE);
        const unsigned cell = reverse ? PUC_CELLS - 1 - i % PUC_CELLS : i % PUC_CELLS;
        const unsigned cut = cell / (PUC_PHASES * PUC_ARMS);
        const unsigned last_cut = compact ? 1 : PUC_CUTS - 1;
        volatile struct puc_row *const r = &rows[h->complete++];
        r->visit = visit;
        r->gap = cut < last_cut ? cut * PUC_STEP : PUC_SETTLED;
        r->phase = cell / PUC_ARMS % PUC_PHASES * (PUC_EPOCH / 2);
        r->arm = cell % PUC_ARMS;
        const bool done = puc_measure(r, compact);
        h->flags |= r->flags;
        if (!done)
            break;
    }
    puc_finish(h, rows);
}

/* Run the earliest and settled phases inside Default's existing SI/VI
   ownership. Retain its SOW1 RAW payload and expose this phase evidence
   in the owning row's text diagnostics. */
static PUC_TEXT unsigned puc_run_compact(void)
{
    static struct puc_compact_packet layout ACCU_TRACE_LAYOUT;
    struct puc_compact_packet *const work = accu_trace_work(&layout, sizeof layout);
    data_cache_hit_writeback_invalidate(work, sizeof *work);
    volatile struct puc_compact_packet *const p = UncachedAddr(work);
    puc_compact_recent = p;
    const uint32_t start = count_now();
    if (puc_install(&p->header, 0, PUC_COMPACT_ROWS)) {
        struct refresh_vi_horizontal saved;
        refresh_vi_match_ntsc(&saved, SOW_GUARD_TOTAL);
        const uint32_t changed = refresh_count();
        while (refresh_count() - changed < TICKS_FROM_US(180)) {}
        if (refresh_read(0xa440001cu) == SOW_GUARD_TOTAL &&
            refresh_read(0xa4400020u) == (SOW_GUARD_TOTAL << 16 | SOW_GUARD_TOTAL))
            puc_collect(&p->header, p->rows);
        else
            p->header.flags |= OWNER_SETUP;
        refresh_vi_restore_horizontal(&saved);
        const uint32_t restored = refresh_count();
        while (refresh_count() - restored < TICKS_FROM_US(180)) {}
    }
    p->header.elapsed = count_now() - start;
    return p->header.flags;
}

static void puc_emit(struct text_chunk *chunk, accu_text_line emit)
{
    const volatile struct puc_compact_packet *const p = puc_compact_recent;
    if (!p || p->header.magic != PUC_MAGIC || p->header.profile ||
        p->header.complete > PUC_COMPACT_ROWS)
        return;
    emit(chunk, "ACCU64/1 PUCCOMPACT %u %u %u %08x %08x\n", p->header.complete,
         p->header.flags, p->header.elapsed, p->header.store_pc, p->header.read_pc);
    for (unsigned i = 0; i < p->header.complete; ++i) {
        const volatile struct puc_row *const r = &p->rows[i];
        const volatile struct puc_trace *const t = &r->trace;
        emit(chunk, "ACCU64/1 PUCOPEN %u %u %u %u %u %u %u %u %u %u %u %u %u %u\n",
             i, r->gap, r->phase, r->arm, r->flags, t->reference[0], puc_half(t->reference),
             t->upload_edges.idle_hi, t->upload_edges.irq_hi, t->upload_ack.hi,
             t->open[0], puc_half(t->open), t->read_open[0], t->read_close[0]);
        emit(chunk, "ACCU64/1 PUCSTATUS %u %u %u %u %u %u %u %u %u\n", i, t->initial_status,
             t->initial_mi, t->upload_ack.status, t->upload_ack.mi,
             t->post_status, t->post_mi, r->settled_status, r->settled_mi);
        if (r->gap == PUC_SETTLED)
            emit(chunk, "ACCU64/1 PUCBANK %u %u %u %08x\n", i, t->bank_lo, t->bank_hi, t->bank_word);
        if (r->arm == PUC_WRITE_ONLY) {
            emit(chunk, "ACCU64/1 PUCWRITE %u %u %u %u %u %u %u\n", i,
                 t->upload_edges.idle_lo, t->upload_edges.irq_lo, t->store_edges.idle_lo,
                 t->store_edges.idle_hi, t->store_edges.irq_lo, t->store_edges.irq_hi);
            if (r->gap == PUC_SETTLED && t->store_edges.idle_hi && t->store_edges.irq_hi) {
                const uint32_t sw = t->open[0] + PUC_STORE_CLOCK / 2;
                const struct puc_edges edges = t->store_edges;
                const int32_t busy_lo = edges.idle_lo - sw - 1, busy_hi = edges.idle_hi - sw + 1;
                const int32_t irq_lo = edges.irq_lo - sw - 1, irq_hi = edges.irq_hi - sw + 1;
                const unsigned miss = (busy_lo > 20 * PUC_EPOCH || busy_hi < 16 * PUC_EPOCH) |
                                      (irq_lo > 20 * PUC_EPOCH || irq_hi < 16 * PUC_EPOCH) << 1;
                if (miss)
                    emit(chunk, "ACCU64/1 PUCLATEFAIL %u %u %u %u %u %u %u %d %d %d %d\n",
                         i, r->phase, miss, t->upload[0], puc_half(t->upload), sw, puc_half(t->open),
                         busy_lo, busy_hi, irq_lo, irq_hi);
            }
        }
    }
}

static PUC_TEXT void si_upload_store_scope(struct accu_result *result, unsigned profile)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    if (!claim_si(result))
        return;
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    accu_probe_save_video();
    accu_on_cleanup(release_si_and_restore_video);
    volatile struct puc_packet *const p = UncachedAddr(ACCU_SCRATCH(probe_packet));
    data_cache_hit_writeback_invalidate(ACCU_SCRATCH(probe_packet), sizeof *p);
    memset((void *)p, 0, sizeof *p);
    const uint32_t start = count_now();
    if (puc_install(&p->header, profile, PUC_ROWS) && accu_probe_quiet_ntsc_video())
        puc_collect(&p->header, p->rows);
    else
        p->header.flags |= OWNER_SETUP;
    p->header.elapsed = count_now() - start;
    accu_probe_capture(SI_COMPLETION_OWNER, ACCU_SCRATCH(probe_packet),
                       sizeof p->header + p->header.complete * sizeof p->rows[0]);
    accu_exact(result, p->header.flags, 0);
}
