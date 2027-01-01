/* A separate test using the fixed RGC1 launch and observation images.
   Both offers come from IMEM. The CPU's optional load stays annulled. */
enum {
    DLP_ID = 4136, DLP_MAGIC = 0x444c5031, /* DLP1 */
    DLP_LIMIT = 2100, DLP_WORDS = 20, DLP_UNUSED_SP = 96,
    DLP_FIRST_WIDTH = 10, DLP_ORDER_CUT = 27,
    DLP_ADDRESS_LOW = 9, DLP_ADDRESS_HIGH = 11, DLP_LAST_PROFILE = 12,
    DLP_ADDRESS_START = 11, DLP_ADDRESS_SPLIT = 19, DLP_ADDRESS_END = 25,
    DLP_ADDRESS_SOLO = 13, DLP_ADDRESS_QWORD11 = 15,
};
struct dlp_key {
    uint8_t words, sp, tap, slot;
    int8_t sp_slot;
    uint8_t reserved[3];
};
struct dlp_row {
    struct dlp_key key;
    struct rcs_clock clock;
    uint32_t observed, sp_status, dp_status, current, final_ri, sp_before, sp_after, flags;
};
struct dlp_packet {
    uint32_t magic, version, stride, profile, expected, count, flags, origin;
    uint32_t reference, elapsed, source, list, release_pc, end_pc;
    struct dlp_row rows[DLP_LIMIT];
};
struct dlp_patch {
    unsigned sp, tap;
};
#define DLP_PACKET (*(struct dlp_packet *)ACCU_SCRATCH(probe_packet))
_Static_assert(sizeof(struct dlp_row) == 120 && sizeof DLP_PACKET <= ACCU_probe_packet_BYTES,
               "DLP1 raw packet");
_Static_assert((DP_SAME & 2047) + DLP_WORDS * 8 + 4 <= 2048 &&
               RCS_OFFER + DLP_UNUSED_SP < RCS_RUN, "DLP1 mapped range and IMEM runway");

static void dlp_add(struct dlp_packet *p, unsigned words, bool sp, int offset, unsigned tap, unsigned slot)
{
    if (tap && (slot == 0 || (int)slot == offset))
        return; /* Reserve both offer PCs in the sham and dry visits. */
    if (p->expected >= DLP_LIMIT) {
        p->flags |= SETUP;
        return;
    }
    p->rows[p->expected++] = (struct dlp_row){.key = {.words = words, .sp = sp, .tap = tap,
                                                   .slot = slot, .sp_slot = offset}};
}

static unsigned dlp_publication(unsigned words, int offset)
{
    /* These are first visible DMEM and first clear BUSY slots in the
       qualified phase. The equality of the two edges is measured with
       independent visits. A full parcel adds one visible slot here. */
    if (words && offset <= 2)
        return 30 - offset + (words >= DLP_FIRST_WIDTH);
    if (words && offset >= DLP_ADDRESS_START && offset < DLP_ADDRESS_SOLO)
        return 30;
    if (words > DLP_FIRST_WIDTH && offset >= DLP_ORDER_CUT)
        return 55 + (words == DLP_WORDS);
    return offset + 17;
}

static unsigned dlp_head(unsigned words, bool sp, int offset, bool continuing)
{
    const unsigned first = sp && offset == 2 ? 15 : 16;
    if (!continuing)
        return first;
    if (sp && words > DLP_FIRST_WIDTH && offset >= DLP_ADDRESS_QWORD11 && offset < DLP_ORDER_CUT)
        return offset + 28;
    return first + 26;
}

static void dlp_compact_pair(struct dlp_packet *p, unsigned words, unsigned offset)
{
    const unsigned edge = dlp_publication(words, offset);
    for (unsigned sp = 0; sp < 2; ++sp) {
        dlp_add(p, words, sp, offset, UNTOUCHED, 0);
        for (unsigned tap = HEAD; tap <= BUSY; ++tap) {
            dlp_add(p, words, sp, offset, tap, edge - 1);
            dlp_add(p, words, sp, offset, tap, edge);
        }
        if (!words) {
            dlp_add(p, words, sp, offset, CURRENT, edge);
            continue;
        }
        const unsigned first = dlp_head(words, sp, offset, false);
        const unsigned width = words < DLP_FIRST_WIDTH ? words : DLP_FIRST_WIDTH;
        for (unsigned slot = first - 1; slot <= first; ++slot)
            dlp_add(p, words, sp, offset, CURRENT, slot);
        if (width > 1)
            dlp_add(p, words, sp, offset, CURRENT, first + width - 1);
        if (words > DLP_FIRST_WIDTH) {
            const unsigned second = dlp_head(words, sp, offset, true);
            dlp_add(p, words, sp, offset, CURRENT, second - 1);
            dlp_add(p, words, sp, offset, CURRENT, second);
            if (words > DLP_FIRST_WIDTH + 1)
                dlp_add(p, words, sp, offset, CURRENT, second + words - DLP_FIRST_WIDTH - 1);
        }
    }
}

static void dlp_address_compact(struct dlp_packet *p)
{
    /* Last delayed SP offer, first solo-speed offer, the qword-11
       boundary, and the original issue-24/25 comparison. */
    static const uint8_t offsets[] = {12, 13, 14, 15, 24, 25};
    static const uint8_t lengths[] = {0, 10, 11};
    for (unsigned i = 0; i < sizeof offsets; ++i) {
        const unsigned offset = offsets[i];
        for (unsigned j = 0; j < sizeof lengths; ++j) {
            const unsigned words = lengths[j], edge = dlp_publication(words, offset);
            dlp_add(p, words, true, offset, UNTOUCHED, 0);
            for (unsigned slot = edge - 1; slot <= edge; ++slot)
                for (unsigned tap = HEAD; tap <= BUSY; ++tap)
                    dlp_add(p, words, true, offset, tap, slot);
            if (!words) {
                dlp_add(p, words, true, offset, CURRENT, edge);
                continue;
            }
            dlp_add(p, words, false, offset, UNTOUCHED, 0);
            for (unsigned sp = 0; sp < 2; ++sp) {
                dlp_add(p, words, sp, offset, CURRENT, offset + 2);
                if (offset < DLP_ADDRESS_END)
                    dlp_add(p, words, sp, offset, CURRENT, offset + 3);
                if (words > DLP_FIRST_WIDTH) {
                    const unsigned second = dlp_head(words, sp, offset, true);
                    dlp_add(p, words, sp, offset, CURRENT, second - 1);
                    dlp_add(p, words, sp, offset, CURRENT, second);
                }
            }
        }
    }
}

static void dlp_compact(struct dlp_packet *p)
{
    static const uint8_t first[] = {0, 1, 9, 10, 11};
    static const uint8_t continuing[] = {0, 10, 11, 20};
    for (unsigned w = 0; w < sizeof first; ++w)
        for (unsigned offset = 1; offset <= 2; ++offset)
            dlp_compact_pair(p, first[w], offset);
    for (unsigned w = 0; w < sizeof continuing; ++w)
        for (unsigned offset = DLP_ORDER_CUT - 1; offset <= DLP_ORDER_CUT; ++offset)
            dlp_compact_pair(p, continuing[w], offset);
    dlp_address_compact(p);
}

static void dlp_address_sweep(struct dlp_packet *p)
{
    const unsigned first = p->profile < DLP_ADDRESS_HIGH ? DLP_ADDRESS_START : DLP_ADDRESS_SPLIT;
    const unsigned last = p->profile < DLP_ADDRESS_HIGH ? DLP_ADDRESS_SPLIT - 1 : DLP_ADDRESS_END;
    for (unsigned offset = first; offset <= last; ++offset) {
        static const uint8_t lengths[] = {0, 10, 11};
        for (unsigned i = 0; i < sizeof lengths; ++i) {
            const unsigned words = lengths[i];
            dlp_add(p, words, true, offset, UNTOUCHED, 0);
            for (unsigned slot = offset + 9; slot <= offset + 29; ++slot)
                for (unsigned tap = HEAD; tap <= BUSY; ++tap)
                    dlp_add(p, words, true, offset, tap, slot);
            if (!words) {
                dlp_add(p, words, true, offset, CURRENT, offset + 17);
                continue;
            }
            dlp_add(p, words, false, offset, UNTOUCHED, 0);
            for (unsigned sp = 0; sp < 2; ++sp) {
                for (unsigned slot = 13; slot <= 27; ++slot)
                    dlp_add(p, words, sp, offset, CURRENT, slot);
                if (words > DLP_FIRST_WIDTH)
                    for (unsigned slot = 37; slot <= 55; ++slot)
                        dlp_add(p, words, sp, offset, CURRENT, slot);
            }
        }
    }
}

static void dlp_schedule(struct dlp_packet *p)
{
    static const uint8_t first[] = {0, 1, 2, 5, 9, 10, 11};
    static const uint8_t continuing[] = {11, 12, 15, 19, 20};
    static const uint8_t sp_taps[] = {1, 2, 3, 4, 8, 11, 12, 13, 14, 15, 16,
                                      17, 18, 19, 20, 24, 25, 26, 27, 28, 29, 30, 31, 36, 48};
    static const uint8_t dp_taps[] = {4, 8, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22,
                                      23, 24, 25, 26, 27, 40, 41, 42, 43, 48, 56};
    if (!p->profile) {
        dlp_compact(p);
        return;
    }
    if (p->profile >= DLP_ADDRESS_LOW) {
        dlp_address_sweep(p);
        return;
    }
    if (p->profile >= 5) {
        static const uint8_t return_cuts[] = {5, 8, 10, 12, 13, 14, 15, 16, 17, 18, 19, 20,
                                              21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 32};
        static const uint8_t early_dp[] = {14, 15, 16, 24, 25, 26};
        /* The sham sees qword 11 at slot 42. Slots 26 and 27
           put the SP read on opposite sides of the observed cut. */
        const unsigned first_offset = p->profile >= 7 ? 27 : 24;
        for (unsigned w = 0; w < sizeof continuing + 2; ++w)
            for (unsigned offset = first_offset; offset < first_offset + 3; ++offset) {
                const unsigned words = w < 2 ? 10 * w : continuing[w - 2];
                dlp_add(p, words, true, offset, UNTOUCHED, 0);
                for (unsigned i = 0; i < sizeof return_cuts; ++i)
                    for (unsigned tap = HEAD; tap <= BUSY; ++tap)
                        dlp_add(p, words, true, offset, tap, offset + return_cuts[i]);
                if (!words)
                    continue;
                dlp_add(p, words, false, offset, UNTOUCHED, 0);
                for (unsigned sp = 0; sp < 2; ++sp) {
                    for (unsigned i = 0; i < sizeof early_dp; ++i)
                        dlp_add(p, words, sp, offset, CURRENT, early_dp[i]);
                    for (unsigned slot = 38; slot <= (sp ? 66u : 52u); ++slot)
                        dlp_add(p, words, sp, offset, CURRENT, slot);
                }
            }
        return;
    }
    if (p->profile >= 3) {
        for (unsigned w = 0; w < sizeof continuing; ++w) {
            dlp_add(p, continuing[w], false, DLP_UNUSED_SP, UNTOUCHED, 0);
            for (unsigned slot = 1; slot <= 90; ++slot)
                dlp_add(p, continuing[w], false, DLP_UNUSED_SP, CURRENT, slot);
        }
        return;
    }
    for (unsigned w = 0; w < sizeof first; ++w)
        for (unsigned offset = 1; offset <= 2; ++offset)
            for (unsigned sp = 0; sp < 2; ++sp) {
                dlp_add(p, first[w], sp, offset, UNTOUCHED, 0);
                for (unsigned tap = HEAD; tap <= BUSY; ++tap)
                    for (unsigned i = 0; i < sizeof sp_taps; ++i)
                        dlp_add(p, first[w], sp, offset, tap, sp_taps[i]);
                for (unsigned i = 0; i < sizeof dp_taps; ++i)
                    dlp_add(p, first[w], sp, offset, CURRENT, dp_taps[i]);
            }
}

static bool dlp_seed(void)
{
    volatile uint32_t *const source = UncachedAddr(cached(SP_ADDRESS));
    volatile uint32_t *const list = UncachedAddr(cached(DP_SAME));
    data_cache_hit_writeback_invalidate(cached(SP_ADDRESS - 16), 32);
    source[-1] = source[2] = GUARD;
    source[0] = word(0);
    source[1] = word(1);
    data_cache_hit_writeback_invalidate(cached(DP_SAME - 16), DLP_WORDS * 8 + 32);
    list[-1] = list[DLP_WORDS * 2] = GUARD;
    for (unsigned i = 0; i < DLP_WORDS * 2; ++i)
        list[i] = 0;

    /* Establish the same public idle SP cursor on active and sham
       visits with an isolated preflight outside the timed aperture. */
    regs[0] = RCS_LOCAL + 32;
    regs[1] = SP_ADDRESS;
    regs[2] = 7;
    dma_barrier();
    const uint32_t start = TICKS_READ();
    while (regs[6] && TICKS_READ() - start < 4096) {}
    return !regs[6] && regs[1] == SP_ADDRESS + 8;
}

static bool dlp_stage(const struct dlp_key *k, struct dlp_patch *prior)
{
    volatile uint32_t *const local = dmem + RCS_LOCAL / 4;
    if (accu_refresh_devices_busy() || vi[0] || vi[9] || (*mi_interrupt & (1 | MI_DP)))
        return false;
    *sp_status = SP_STAGE;
    *pc = RCS_IMEM;
    local[-1] = local[2] = ~GUARD;
    local[0] = ~word(0);
    local[1] = ~word(1);
    regs[0] = RCS_LOCAL;
    regs[1] = SP_ADDRESS;
    dmem[RCS_LENGTH / 4] = 7;
    dmem[RCS_END / 4] = DP_SAME + 8 * k->words;
    dmem[RCS_OBSERVED / 4] = GUARD;

    if (prior->sp)
        imem[prior->sp] = 0;
    if (prior->tap)
        imem[prior->tap] = 0;
    prior->sp = RCS_OFFER + k->sp_slot;
    prior->tap = k->tap ? RCS_OFFER + k->slot : 0;
    imem[RCS_OFFER] = k->words ? *rcs_dp_end : 0;
    imem[prior->sp] = k->sp ? *rcs_dma_read : 0;
    if (prior->tap) {
        const uint32_t *const ops[] = {NULL, rcs_head, rcs_busy, rcs_current};
        imem[prior->tap] = *ops[k->tap];
    }
    dpc[DPC_START] = DP_SAME;
    dpc[DPC_END] = DP_SAME;
    dma_barrier();
    return dpc[DPC_START] == DP_SAME && dpc[DPC_END] == DP_SAME && dpc[DPC_CURRENT] == DP_SAME &&
           !(dpc[DPC_STATUS] & DPC_BUSY) && (*sp_status & 0x7f) == (SP_STATUS_HALTED | 0x40) &&
           *pc == RCS_IMEM && !regs[5] && !regs[6];
}

static unsigned dlp_inspect(uint32_t origin, const struct dlp_row *r, unsigned access_age,
                            unsigned phase, unsigned stop, bool polled)
{
    const struct dlp_key *const k = &r->key;
    const struct rcs_clock *const t = &r->clock;
    const unsigned end = DP_SAME + 8 * k->words;
    unsigned flags = 0;
    uint32_t cycles;
    const unsigned half = t->release[1] - t->release[0] - 1;
    if (!accu_count_phase_cycles(t->access, &cycles) || half > 1 || t->release[2] - t->release[0] != 4 ||
        accu_count_phase_elapsed(t->release[2], origin, half) != phase || t->released - t->release[2] > 64 ||
        t->access[2] - t->released > access_age ||
        (polled && (t->irq[1] - t->irq[0] > 32 || t->irq[1] - t->release[2] > 512)))
        flags |= CLOCK;
    if ((t->ri[0] ^ t->ri[1]) != RI_BANK || !(t->ri[1] & RI_ENABLE) ||
        t->ri[1] != r->final_ri || t->edge[1] - t->edge[0] > 128 ||
        t->prime[0] - t->edge[1] < 768 || t->prime[0] - t->edge[0] > 896 ||
        t->prime[2] != word(0))
        flags |= ANCHOR;
    if ((r->sp_status & 0x7f) != (SP_STATUS_HALTED | SP_STATUS_BROKE | 0x40) ||
        *pc != RCS_IMEM + 4 * (stop + 1) ||
        r->sp_before != SP_ADDRESS + 8 || r->sp_after != r->sp_before ||
        r->current != end || dpc[DPC_START] != DP_SAME || dpc[DPC_END] != end ||
        (r->dp_status & DPC_BUSY) || (*mi_interrupt & (1 | MI_DP)) != 1 || vi[0] || vi[9])
        flags |= RETIRE;
    const volatile uint32_t *const source = UncachedAddr(cached(SP_ADDRESS));
    const volatile uint32_t *const list = UncachedAddr(cached(DP_SAME));
    const volatile uint32_t *const local = dmem + RCS_LOCAL / 4;
    if (source[-1] != GUARD || source[2] != GUARD || source[0] != word(0) || source[1] != word(1) ||
        local[-1] != ~GUARD || local[2] != ~GUARD || list[-1] != GUARD || list[DLP_WORDS * 2] != GUARD ||
        local[0] != (k->sp ? word(0) : ~word(0)) || local[1] != (k->sp ? word(1) : ~word(1)))
        flags |= PAYLOAD;
    for (unsigned i = 0; i < DLP_WORDS * 2; ++i)
        if (list[i])
            flags |= PAYLOAD;
    switch (k->tap) {
    case UNTOUCHED:
        if (r->observed != (stop == (unsigned)(rcs_rsp_break - rcs_rsp) ? RCS_UNTAPPED : GUARD))
            flags |= TAP;
        break;
    case HEAD:
        if (r->observed != ~word(0) && (!k->sp || r->observed != word(0)))
            flags |= TAP;
        break;
    case BUSY:
        if (r->observed > k->sp)
            flags |= TAP;
        break;
    case CURRENT:
        if (r->observed < DP_SAME || r->observed > end || (r->observed & 7))
            flags |= TAP;
        break;
    }
    return flags;
}

static unsigned dlp_visible_words(unsigned slot, unsigned first, unsigned width)
{
    if (slot < first)
        return 0;
    const unsigned advance = slot - first + 1;
    return advance < width ? advance : width;
}

static unsigned dlp_grade_row(const struct dlp_row *r)
{
    const struct dlp_key *const k = &r->key;
    const struct rcs_clock *const t = &r->clock;
    const unsigned visible = dlp_publication(k->words, k->sp_slot);
    const bool complete = k->sp && k->slot >= visible;

    switch (k->tap) {
    case HEAD:
        return r->observed == (complete ? word(0) : ~word(0)) ? 0 : PROGRESS;
    case BUSY:
        return r->observed == (k->sp && (int)k->slot > k->sp_slot && !complete) ? 0 : PROGRESS;
    case CURRENT: {
        /* CURRENT publishes one qword per sampled slot in these two
           segments. Their public gap is independent of the SP result. */
        const unsigned width = k->words < DLP_FIRST_WIDTH ? k->words : DLP_FIRST_WIDTH;
        const unsigned first = dlp_head(k->words, k->sp, k->sp_slot, false);
        const unsigned second = dlp_head(k->words, k->sp, k->sp_slot, true);
        unsigned head = dlp_visible_words(k->slot, first, width);
        /* During the first parcel one sample can lead the sham by
           one qword. The following sample returns to the same cursor. */
        if (k->sp && k->sp_slot >= DLP_ADDRESS_SOLO && k->sp_slot <= DLP_ADDRESS_END &&
            k->slot == k->sp_slot + 2 && head < width)
            ++head;
        const unsigned words = head + dlp_visible_words(k->slot, second, k->words - width);
        return r->observed == DP_SAME + 8 * words ? 0 : PROGRESS;
    }
    default: {
        const bool late = k->sp && k->words && k->sp_slot == 2;
        return t->irq[0] - t->release[2] == (late ? 183u : 178u) &&
               t->irq[1] - t->release[2] == (late ? 189u : 185u) ? 0 : CLOCK;
    }
    }
}

static void dlp_grade(struct accu_result *result, struct dlp_packet *p)
{
    for (unsigned i = 0; i < p->count; ++i) {
        struct dlp_row *const r = &p->rows[p->profile && !(p->profile & 1) ? p->expected - 1 - i : i];
        if (!r->flags)
            r->flags = dlp_grade_row(r);
        p->flags |= r->flags;
    }
    if (result->kind != ACCU_FAULT)
        accu_exact(result, p->flags, 0);
}

static bool dlp_run(struct dlp_row *r, uint32_t origin, unsigned phase, unsigned advance, uintptr_t port)
{
    r->sp_before = regs[1];
    LIVE.origin = origin;
    LIVE.advance = advance;
    const unsigned failed = ((rcs_runner *)RCS_CPU)(&LIVE, (uintptr_t)UncachedAddr(cached(SP_ADDRESS)), port, phase);
    if (failed) {
        r->flags = SETUP | ANCHOR;
        return false;
    }
    r->clock = LIVE.clock;
    r->observed = dmem[RCS_OBSERVED / 4];
    r->sp_status = *sp_status;
    r->dp_status = dpc[DPC_STATUS];
    r->current = dpc[DPC_CURRENT];
    r->final_ri = *ri;
    r->sp_after = regs[1];
    return true;
}

static void dlp_sample(struct dlp_patch *prior, struct dlp_row *r, uint32_t origin,
                       unsigned advance, uintptr_t port, unsigned access_age)
{
    if (!dlp_stage(&r->key, prior)) {
        r->flags = SETUP;
        return;
    }
    if (!dlp_run(r, origin, 0, advance, port))
        return;
    r->flags = dlp_inspect(origin, r, access_age, 0, rcs_rsp_break - rcs_rsp, true);
    *sp_status = SP_WSTATUS_CLEAR_INTR;
    dma_barrier();
}

static void dlp_visit(struct dlp_packet *p, struct dlp_patch *prior, struct dlp_row *r)
{
    dlp_sample(prior, r, p->origin, 0, 0, 128);
    uint32_t cycles;
    if (!(r->flags & (SETUP | CLOCK)) &&
        (!accu_count_phase_cycles(r->clock.access, &cycles) || cycles != 5 || r->clock.value))
        r->flags |= CLOCK;
}

static void dlp_capture(struct accu_result *result)
{
    (void)result;
    struct dlp_packet *const p = &DLP_PACKET;
    p->elapsed = TICKS_READ() - p->elapsed;
    accu_probe_capture(DLP_ID, p, offsetof(struct dlp_packet, rows) + p->expected * sizeof(*p->rows));
}

static void dp_local_parcel(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    if (!accu_probe_claim_rdp_sp_video(result))
        return;
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    struct dlp_packet *const p = &DLP_PACKET;
    memset(p, 0, offsetof(struct dlp_packet, rows));
    p->magic = DLP_MAGIC;
    p->version = 1;
    p->stride = sizeof(*p->rows);
    p->profile = accu_test_argument();
    p->elapsed = TICKS_READ();
    p->source = SP_ADDRESS;
    p->list = DP_SAME;
    p->release_pc = RCS_CPU + 4 * (rcs_cpu_release - rcs_cpu);
    p->end_pc = RCS_IMEM + 4 * RCS_OFFER;
    accu_after_cleanup(dlp_capture);
    const size_t bytes = (rcs_cpu_end - rcs_cpu) * 4;
    if (p->profile > DLP_LAST_PROFILE || bytes > ACCU_rcs_cpu_BYTES ||
        !accu_probe_quiet_ntsc_video() || accu_refresh_devices_busy()) {
        p->flags = SETUP;
        goto done;
    }
    *mask = 0x5556u;
    p->reference = accu_rdp_entry_phase(&p->origin);
    if (!p->reference || !dlp_seed()) {
        p->flags = SETUP | ANCHOR;
        goto done;
    }
    accu_install_code((void *)RCS_CPU, rcs_cpu, bytes);
    for (unsigned i = 0; i < (unsigned)(rcs_rsp_end - rcs_rsp); ++i)
        imem[i] = rcs_rsp[i];
    dma_barrier();
    dlp_schedule(p);
    struct dlp_patch prior = {0};
    for (unsigned i = 0; i < p->expected && !(p->flags & SETUP); ++i) {
        const bool reverse = p->profile && !(p->profile & 1);
        struct dlp_row *const r = &p->rows[reverse ? p->expected - 1 - i : i];
        dlp_visit(p, &prior, r);
        p->flags |= r->flags;
        ++p->count;
    }
done:
    if (!p->expected || p->count != p->expected)
        p->flags |= SETUP;
    dlp_grade(result, p);
}

static const struct accu_parameter_range dlp_ranges[] = {
    {1, 2, 1, "First mapped parcel with local SP offsets in both traversal orders"},
    {3, 4, 1, "Continuing mapped parcel with SP shammed"},
    {5, 6, 1, "Local SP offers before the continuing parcel cut"},
    {7, 8, 1, "Local SP offers after the continuing parcel cut"},
    {DLP_ADDRESS_LOW, DLP_ADDRESS_HIGH - 1, 1, "Local SP offers at slots 11-18"},
    {DLP_ADDRESS_HIGH, DLP_LAST_PROFILE, 1, "Local SP offers at slots 19-25"},
};
static const struct accu_parameters dlp_parameters = {
    .ranges = dlp_ranges, .range_count = sizeof dlp_ranges / sizeof *dlp_ranges,
};
const struct accu_test_meta accu_meta_4136 = {.parameters = &dlp_parameters};
