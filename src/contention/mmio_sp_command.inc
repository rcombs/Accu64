enum { PSC_MAGIC = 0x50534331, /* PSC1 */
       PSC_SWEEP = 12, PSC_COMPACT_OFFSET = 0x1c000 };
enum { PSC_DRY_A, PSC_STATUS, PSC_MI, PSC_DPC, PSC_VI, PSC_DRY_B, PSC_PROBES };
enum { PSC_NO_TAP, PSC_HEAD, PSC_TAIL, PSC_BUSY };
enum { PSC_IN_8, PSC_IN_128, PSC_OUT_8, PSC_OUT_128, PSC_SHAPES };
enum { PSC_BAD_SETUP = 1, PSC_BAD_CLOCK = 2, PSC_BAD_REGISTER = 4,
       PSC_BAD_PAYLOAD = 8, PSC_BAD_TAP = 16, PSC_BAD_MATCH = 32, PSC_BAD_EDGE = 64 };

struct psc_row {
    struct psp_plan cpu;
    uint32_t source_ptr;
    struct aperture prime;
    uint32_t prime_word, gate;
    uint32_t shape, active, probe, tap, slot;
    int32_t shift;
    uint32_t clocks, flags, ri_after, status, cursor, mi, observed;
};

struct psc_report {
    uint32_t magic, version, count, stride, flags, pc, entry, offer_slot, source;
    uint32_t video, h, v;
    struct psc_row rows[];
};

static const uint16_t psc_lengths[] = {8, 128, 8, 128};
static const uint8_t psc_default_probes[] = {PSC_DPC, PSC_MI};
static const int8_t psc_long_shifts[] = {-8, -3, -2, -1, 0, 1, 2, 3, 8};
static const int8_t psc_tap_shifts[] = {-3, 0, 3};
static const uint8_t psc_tap_slots[PSC_SHAPES][3][4] = {
    [PSC_IN_8] = {{14, 18, 20, 24}, {14, 18, 20, 24}, {18, 22, 24, 26}},
    [PSC_IN_128] = {{14, 18, 20, 24}, {26, 30, 32, 35}, {24, 30, 34, 40}},
    [PSC_OUT_8] = {[PSC_BUSY - 1] = {8, 12, 16}},
    [PSC_OUT_128] = {[PSC_BUSY - 1] = {12, 16, 20, 26}},
};

extern const uint32_t accu_psc_image[], accu_psc_image_end[], accu_psc_access[], accu_psc_pad_end[];
enum {
    PSC_COMPACT_COUNT = 2 * PSP_COUNT(psc_default_probes),
    PSC_CPU_COUNT = PSP_COUNT(psp_phases) * 2 * PSC_PROBES *
                    (2 * PSC_SWEEP + 1 + 3 * PSP_COUNT(psc_long_shifts)),
    PSC_TAP_PROBES = PSC_PROBES - 1, /* Dry and four MMIO targets. */
    PSC_TAP_COUNT = (2 * 3 * 4 + 3 + 4) * PSP_COUNT(psc_tap_shifts) * PSC_TAP_PROBES,
};
_Static_assert(offsetof(struct psc_row, source_ptr) == PSR_SOURCE &&
               offsetof(struct psc_row, prime) == PSR_PRIME_LO &&
               offsetof(struct psc_row, prime_word) == PSR_PRIME_WORD &&
               offsetof(struct psc_row, gate) == PSR_CPU_GATE &&
               sizeof(struct psc_row) == 152 && sizeof(struct psc_report) == 48,
               "Reuse the PSR sampler argument and output layout");
_Static_assert(sizeof(struct psc_report) + (PSC_CPU_COUNT + PSC_TAP_COUNT) * sizeof(struct psc_row) <=
               ACCU_probe_packet_BYTES &&
               PSC_COMPACT_OFFSET + sizeof(struct psc_report) + PSC_COMPACT_COUNT * sizeof(struct psc_row) <=
               ACCU_probe_packet_BYTES &&
               MST_SINGLE_COMPACT_OFFSET + sizeof(struct mst_page_packet) +
                   PSP_COUNT(mst_compact_ages) * MST_DIRECTIONS * 2 * sizeof(struct mst_page_row) <= PSC_COMPACT_OFFSET,
               "PSC1 scope and compact packet capacity");
_Static_assert(PSR_RSP_RUNWAY >= PSC_SWEEP && 110 >= PSC_SWEEP + 44,
               "Keep DMA offer and observer between register save and export");

static bool psc_outgoing(const struct psc_row *row)
{
    return row->shape >= PSC_OUT_8;
}

static void psc_worker(const struct psc_row *row, unsigned length, bool outgoing, unsigned address)
{
    const unsigned base_offer = accu_psr_offer - accu_psr_worker;
    const unsigned offer = (int)base_offer + row->shift;
    volatile uint32_t *const worker = imem + RSP_ENTRY / 4;

    /* Keep the save sequence and BREAK at PSR1's original PCs. Move the
       length setup and offer together within its straight-line runway.
       SGI RSP guide ch. 2 describes one scalar issue slot per RCP clock. */
    for (unsigned i = 0; i < (unsigned)(accu_psr_worker_end - accu_psr_worker); ++i)
        worker[i] = i == base_offer - 1 || i == base_offer - 2 ? 0 : accu_psr_worker[i];
    worker[offer - 2] = accu_psr_worker[base_offer - 2] | (length - 1);
    if (row->active)
        worker[offer] = outgoing ? 0x40881800 : 0x40881000; /* MTC0 r8, WR_LEN or RD_LEN. */
    if (row->tap)
        worker[offer + row->slot] = row->tap == PSC_BUSY ? 0x400a3000 : 0x8c0a0000 | address;
}

static void psc_seed(uint32_t source, unsigned span, bool outgoing)
{

    /* Both directions use the same physical prime word and local address.
       The retained worker words are written only after the window. */
    for (unsigned i = 0; i < span / 4; ++i) {
        BUFFER[i] = outgoing ? NEW_TAG : source_word(i);
        dmem[PSP_LOCAL / 4 + i] = outgoing ? source_word(i) : NEW_TAG;
    }
    BUFFER[span / 4] = GUARD;
    dmem[PSP_LOCAL / 4 - 1] = GUARD;
    dmem[(PSP_LOCAL + span) / 4] = GUARD;
    dmem[PSP_RESULT / 4] = GUARD;
    *sp_pc = RSP_ENTRY;
    sp[0] = PSP_LOCAL;
    sp[1] = source;
    sp[4] = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_BROKE | SP_WSTATUS_CLEAR_INTR |
            SP_WSTATUS_CLEAR_SSTEP | SP_WSTATUS_SET_INTR_BREAK;
    dma_barrier();
}

static void psc_stage(const struct psc_row *row, uint32_t source)
{
    const unsigned length = psc_lengths[row->shape];
    const bool outgoing = psc_outgoing(row);
    const unsigned address = PSP_LOCAL + (row->tap == PSC_TAIL ? length - 4 : 0);
    psc_worker(row, length, outgoing, address);
    psc_seed(source, PSR_LONG, outgoing);
}

static unsigned psc_inspect_cpu(struct psc_row *row, bool outgoing, unsigned phase)
{
    row->status = sp[4];
    row->cursor = sp[1];
    row->mi = *mi_interrupt;
    row->ri_after = ri[4];
    if ((row->status & (SP_STATUS_HALTED | SP_STATUS_BROKE | SP_STATUS_DMA_BUSY)) !=
        (SP_STATUS_HALTED | SP_STATUS_BROKE) || !(row->mi & 1) ||
        (row->cpu.ri_lo & PSP_BANK) || !(row->cpu.ri_hi & PSP_BANK) ||
        row->prime_word != (outgoing ? NEW_TAG : source_word(0)))
        return PSC_BAD_SETUP;

    /* The same half-Count stamps and LW as PSR1 recover the total
       return bracket in CPU clocks (VR4300 User's Manual §6.3.3). */
    const unsigned before = row->cpu.access.lo - row->cpu.cause.lo;
    const unsigned after = row->cpu.cause.hi - row->cpu.access.hi;
    const bool dry = row->probe == PSC_DRY_A || row->probe == PSC_DRY_B;
    unsigned flags = 0;
    if (before < 1 || before > 2 || after < 1 || after > 2)
        flags |= PSC_BAD_CLOCK;
    else
        row->clocks = 2 * (row->cpu.access.hi - row->cpu.access.lo) + before + after - 3;
    if (2 * (row->cpu.access.lo % 3) + 2 - before != phase ||
        row->cpu.access.lo - row->cpu.release.lo != 116)
        flags |= PSC_BAD_MATCH;
    if (dry && (row->cpu.value || row->clocks != 4))
        flags |= PSC_BAD_CLOCK;
    if ((row->probe == PSC_MI && ((row->cpu.value ^ row->mi) & ~1u)) ||
        (row->probe == PSC_VI && row->cpu.value > 0x3ffu))
        flags |= PSC_BAD_REGISTER;
    return flags;
}

static unsigned psc_inspect_data(const struct psc_row *row, uint32_t source, unsigned length,
                                 unsigned span, bool outgoing)
{
    unsigned flags = 0;
    if ((row->active && row->cursor != source + length) ||
        BUFFER[span / 4] != GUARD || dmem[PSP_LOCAL / 4 - 1] != GUARD ||
        dmem[(PSP_LOCAL + span) / 4] != GUARD)
        flags |= PSC_BAD_PAYLOAD;
    for (unsigned i = 0; i < span / 4; ++i) {
        const bool changed = row->active && i < length / 4;
        const uint32_t word = source_word(i);
        if (BUFFER[i] != (!outgoing || changed ? word : NEW_TAG) ||
            dmem[PSP_LOCAL / 4 + i] != (outgoing || changed ? word : NEW_TAG))
            flags |= PSC_BAD_PAYLOAD;
    }
    return flags;
}

static unsigned psc_inspect_at_phase(struct psc_row *row, uint32_t source, unsigned phase)
{
    const unsigned length = psc_lengths[row->shape];
    const bool outgoing = psc_outgoing(row);
    unsigned flags = psc_inspect_cpu(row, outgoing, phase);
    if (flags & PSC_BAD_SETUP)
        return flags;
    flags |= psc_inspect_data(row, source, length, PSR_LONG, outgoing);
    if (row->tap) {
        row->observed = dmem[PSP_RESULT / 4];
        if (row->tap == PSC_BUSY ? row->observed > 1 :
            row->observed != NEW_TAG && row->observed !=
                source_word(row->tap == PSC_TAIL ? length / 4 - 1 : 0))
            flags |= PSC_BAD_TAP;
    }
    return flags;
}

static unsigned psc_inspect(struct psc_row *row, uint32_t source)
{
    return psc_inspect_at_phase(row, source, 3);
}

static unsigned psc_trial(struct psc_row *row, uint32_t source)
{
    typedef unsigned (*sampler)(struct psc_row *, void *);
    void *const scratch = ACCU_SCRATCH(dcr_code);
    psc_stage(row, source);
    return ((sampler)scratch)(row, scratch) ? PSC_BAD_SETUP : psc_inspect(row, source);
}

static void psc_run(struct psc_report *p, const struct psc_row *plan)
{
    uint8_t *const code = ACCU_SCRATCH(dcr_code);
    struct psc_row *const row = &p->rows[p->count++];
    *row = *plan;
    static const uint32_t target[] = {
        [PSC_STATUS] = 0xa4040010, [PSC_MI] = 0xa4300008,
        [PSC_DPC] = 0xa4100010, [PSC_VI] = 0xa4400010,
    };
    row->cpu.target = row->probe < PSP_COUNT(target) ? target[row->probe] : 0;
    row->cpu.si_target = (uintptr_t)code + 4 * (accu_psc_pad_end - accu_psc_image - PSC_CPU_PAD);
    row->source_ptr = (uintptr_t)BUFFER;
    row->gate = PSR_GATE;
    row->flags = psc_trial(row, p->source);
    p->flags |= row->flags;
}

static void psc_cpu_visits(struct psc_report *p, bool compact, bool reverse)
{
    for (unsigned g = 0; g < (compact ? 1u : PSC_SHAPES); ++g) {
        const unsigned shape = reverse ? PSC_SHAPES - 1 - g : g;
        const unsigned shifts = compact ? 1 : shape == PSC_IN_8 ? 2 * PSC_SWEEP + 1 : PSP_COUNT(psc_long_shifts);
        for (unsigned r = 0; r < (compact ? 1u : PSP_COUNT(psp_phases)); ++r) {
            const unsigned phase = psp_phases[reverse || compact ? 1 - r : r];
            for (unsigned i = 0; i < shifts; ++i) {
                const unsigned step = reverse ? shifts - 1 - i : i;
                const int shift = compact ? 0 : shape == PSC_IN_8 ? (int)step - PSC_SWEEP : psc_long_shifts[step];
                const unsigned arms = compact ? PSC_COMPACT_COUNT : 2 * PSC_PROBES;
                for (unsigned a = 0; a < arms; ++a) {
                    const unsigned order = reverse ? 2 * PSC_PROBES - 1 - a : a;
                    const unsigned probe = compact ? psc_default_probes[order / 2] : order / 2;
                    psc_run(p, &(struct psc_row){.cpu.phase = phase, .shape = shape, .active = order % 2,
                                               .probe = probe, .shift = shift});
                    if (p->flags & PSC_BAD_SETUP)
                        return;
                }
            }
        }
    }
}

static void psc_progress_visits(struct psc_report *p, bool reverse)
{
    for (unsigned g = 0; g < PSC_SHAPES; ++g) {
        const unsigned shape = reverse ? PSC_SHAPES - 1 - g : g;
        const unsigned first = shape >= PSC_OUT_8 ? PSC_BUSY : PSC_HEAD;
        const unsigned slots = shape == PSC_OUT_8 ? 3 : 4;
        for (unsigned i = 0; i < PSP_COUNT(psc_tap_shifts); ++i)
            for (unsigned o = first; o <= PSC_BUSY; ++o)
                for (unsigned r = 0; r < slots * PSC_TAP_PROBES; ++r) {
                    const unsigned order = reverse ? slots * PSC_TAP_PROBES - 1 - r : r;
                    const unsigned tap = reverse ? PSC_BUSY + first - o : o;
                    const unsigned shift = reverse ? PSP_COUNT(psc_tap_shifts) - 1 - i : i;
                    psc_run(p, &(struct psc_row){.cpu.phase = psp_phases[1], .shape = shape, .active = 1,
                                .probe = order % PSC_TAP_PROBES, .tap = tap,
                                .slot = psc_tap_slots[shape][tap - 1][order / PSC_TAP_PROBES],
                                .shift = psc_tap_shifts[shift]});
                    if (p->flags & PSC_BAD_SETUP)
                        return;
                }
    }
}

static bool psc_matched(const struct psc_row *a, const struct psc_row *b)
{
    const struct psp_plan *const x = &a->cpu, *const y = &b->cpu;
    /* The opening half-phase and age were checked independently. Require
       intersecting RI-to-release, prime-to-release and CPU opening intervals. */
    return x->phase == y->phase && x->ri_lo == y->ri_lo && x->ri_hi == y->ri_hi &&
           x->release.lo - x->edge.hi <= y->release.hi - y->edge.lo &&
           y->release.lo - y->edge.hi <= x->release.hi - x->edge.lo &&
           x->release.lo - a->prime.hi <= y->release.hi - b->prime.lo &&
           y->release.lo - b->prime.hi <= x->release.hi - a->prime.lo &&
           x->access.lo - x->release.hi <= y->access.lo - y->release.lo &&
           y->access.lo - y->release.hi <= x->access.lo - x->release.lo;
}

static bool psc_publication_matches(const struct psc_row *row)
{
    const bool delayed = row->probe == PSC_STATUS || row->probe == PSC_DPC || row->probe == PSC_VI;
    if (psc_outgoing(row)) {
        /* Reciprocal visits witness a later publication cut at +3.
           BUSY stays set through slot 12 or 26 with one MMIO read. */
        const unsigned cut = row->shape == PSC_OUT_8 ? 12 : 26;
        return row->shift != 3 || row->slot != cut || row->observed == delayed;
    }

    /* At shift zero and +3 the first incoming word, the 128-byte
       tail and the short BUSY flag have independent transition
       witnesses. Other taps retain edge and observer variation. */
    const unsigned cut = row->tap == PSC_TAIL && row->shape == PSC_IN_128 ? 32 : 18;
    if ((row->shift != 0 && row->shift != 3) || row->slot != cut)
        return true;
    const unsigned tail = psc_lengths[row->shape] / 4 - 1;
    const uint32_t want = row->tap == PSC_BUSY ? delayed :
                          delayed ? NEW_TAG : source_word(row->tap == PSC_TAIL ? tail : 0);
    return row->observed == want;
}

static unsigned psc_reply_delay(int shift)
{
    static const uint8_t extra[] = {1, 3, 4, 3, 3, 3};
    const unsigned offset = shift + 3;
    return offset < PSP_COUNT(extra) ? extra[offset] : 0;
}

static void psc_score(struct accu_result *result, struct psc_report *p, bool compact, bool reverse)
{
    /* Physical live-minus-parked contrasts, in CPU clocks, at the
       fixed opening. These bands describe the observed CPU reply.
       Command acceptance and the DMA grant are unobserved. */
    const unsigned cpu_count = compact ? PSC_COMPACT_COUNT : PSC_CPU_COUNT;
    if (p->flags || p->count < cpu_count)
        return;
    for (unsigned i = 0; i < cpu_count; ++i) {
        struct psc_row *const row = &p->rows[i];
        if (!row->active)
            continue;
        const struct psc_row *const parked = &p->rows[i ^ 1];
        if (!psc_matched(row, parked)) {
            row->flags |= PSC_BAD_MATCH;
            p->flags |= PSC_BAD_MATCH;
            continue;
        }
        const bool shared = row->probe == PSC_STATUS || row->probe == PSC_DPC || row->probe == PSC_VI;
        const int32_t delay = shared ? psc_reply_delay(row->shift) : 0;
        /* Full-suite order shifts both replies by a clock at the same
           captured openings. The paired check isolates the DMA cost. */
        accu_timing_check(result, (int32_t)row->clocks - (int32_t)parked->clocks, delay, delay);
    }
    for (unsigned base = cpu_count; base < p->count; base += PSC_TAP_PROBES) {
        const struct psc_row *const dry = &p->rows[base + (reverse ? PSC_TAP_PROBES - 1 : 0)];
        for (unsigned i = base; i < base + PSC_TAP_PROBES; ++i) {
            struct psc_row *const row = &p->rows[i];
            if (!psc_matched(row, dry)) {
                row->flags |= PSC_BAD_MATCH;
                p->flags |= PSC_BAD_MATCH;
            }
            if (!psc_publication_matches(row)) {
                row->flags |= PSC_BAD_EDGE;
                p->flags |= PSC_BAD_EDGE;
            }
        }
    }
}

static void sp_command_phase(struct accu_result *result, bool compact, bool reverse)
{
    uint8_t *const code = ACCU_SCRATCH(dcr_code);
    struct psc_report *const p = (void *)(ACCU_SCRATCH(probe_packet) + (compact ? PSC_COMPACT_OFFSET : 0));
    *p = (struct psc_report){
        .magic = PSC_MAGIC, .version = 4, .stride = sizeof(struct psc_row),
        .pc = (uintptr_t)code + 4 * (accu_psc_access - accu_psc_image),
        .entry = RSP_ENTRY, .offer_slot = accu_psr_offer - accu_psr_worker, .source = PhysicalAddr(BUFFER),
    };
    if (!mbc_quiet_sp(compact) || (dpc[DPC_STATUS] & DPC_BUSY) ||
        4 * (accu_psc_image_end - accu_psc_image) > ACCU_dcr_code_BYTES) {
        p->flags = PSC_BAD_SETUP;
        goto export;
    }
    p->video = vi[0];
    p->h = vi[9];
    p->v = vi[10];
    data_cache_hit_writeback_invalidate(ACCU_SCRATCH(dcr_source), ACCU_dcr_source_BYTES);
    *(volatile uint32_t *)0xa430000cu = 0x556;
    accu_install_code(code, accu_psc_image, 4 * (accu_psc_image_end - accu_psc_image));
    psc_cpu_visits(p, compact, reverse);
    if (!compact && !(p->flags & PSC_BAD_SETUP))
        psc_progress_visits(p, reverse);
    if (p->count != (compact ? PSC_COMPACT_COUNT : PSC_CPU_COUNT + PSC_TAP_COUNT))
        p->flags |= PSC_BAD_SETUP;

export:
    if (!compact)
        accu_exact(result, p->flags, 0);
    psc_score(result, p, compact, reverse);
    if (!compact || p->flags) {
        const size_t bytes = sizeof *p + p->count * sizeof(struct psc_row);
        data_cache_hit_writeback(p, bytes);
        accu_probe_capture(ID, p, bytes);
        if (p->flags)
            accu_exact(result, p->flags, 0);
    }
}
