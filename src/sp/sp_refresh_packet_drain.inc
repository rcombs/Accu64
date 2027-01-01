/* Does refresh move the next part of an in-page SP read independently of
 * its prefix, or does its delay move with the prefix? Separate launches
 * observe one DMEM word or BUSY at a fixed RSP slot. The visible words
 * bracket publication. The physical memory grants are unobservable here. */
enum {
    SPD_ID = 2541, SPD_MAGIC = 0x53504431, /* SPD1 */
    SPD_PAGE = 0x400000, SPD_SOURCE = SPD_PAGE + 0x100,
    SPD_PRIME = SPD_PAGE + 0x80, SPD_SHORT = 128, SPD_WIDE = 256,
    SPD_BUSY = 0x1000, SPD_TAIL = 136, SPD_FIRST = 16, SPD_CHECK = 60, SPD_LAST = 128,
    SPD_BETWEEN = -18, SPD_BEFORE = -8, SPD_BOOKENDS = 3, SPD_BISECTIONS = 5,
    SPD_LEGACY_PHASE = UINT16_MAX,
};
enum { SPD_BAD_TAP = 1 << 13, SPD_BAD_TIMING = 1 << 14 };
enum { SPD_UNSCORED, SPD_OLD, SPD_NEW };

struct spd_tap { uint16_t bytes, target; };
static const struct spd_tap spd_taps[] = {
    {SPD_SHORT, 120}, {SPD_SHORT, SPD_BUSY},
    {SPD_WIDE, 120}, {SPD_WIDE, 128}, {SPD_WIDE, 248}, {SPD_WIDE, SPD_BUSY},
};
struct spd_cut { uint16_t bytes, target; uint8_t slot, expect; };

/* The far controls retain the original bookends and add adjacent
 * delivery cuts. At slot 42 the wide head is new and the tail is old. */
static const struct spd_cut spd_far[] = {
    {SPD_SHORT, 120, 16, SPD_OLD}, {SPD_SHORT, 120, 29, SPD_OLD},
    {SPD_SHORT, 120, 30, SPD_NEW}, {SPD_SHORT, 120, 60, SPD_NEW}, {SPD_SHORT, 120, 128, SPD_NEW},
    {SPD_SHORT, SPD_BUSY, 16, SPD_OLD}, {SPD_SHORT, SPD_BUSY, 60, SPD_NEW}, {SPD_SHORT, SPD_BUSY, 128, SPD_NEW},
    {SPD_WIDE, 120, 23, SPD_OLD}, {SPD_WIDE, 120, 24, SPD_OLD}, {SPD_WIDE, 120, 29, SPD_OLD},
    {SPD_WIDE, 120, 30, SPD_NEW}, {SPD_WIDE, 120, 60, SPD_NEW}, {SPD_WIDE, 120, 128, SPD_NEW},
    {SPD_WIDE, 128, 16, SPD_OLD}, {SPD_WIDE, 128, 34, SPD_OLD}, {SPD_WIDE, 128, 35, SPD_NEW},
    {SPD_WIDE, 128, 42, SPD_NEW}, {SPD_WIDE, 128, 60, SPD_NEW}, {SPD_WIDE, 128, 128, SPD_NEW},
    {SPD_WIDE, 248, 42, SPD_OLD}, {SPD_WIDE, 248, 48, SPD_OLD}, {SPD_WIDE, 248, 49, SPD_NEW},
    {SPD_WIDE, 248, 60, SPD_NEW}, {SPD_WIDE, 248, 128, SPD_NEW},
    {SPD_WIDE, SPD_BUSY, 42, SPD_OLD}, {SPD_WIDE, SPD_BUSY, 60, SPD_NEW}, {SPD_WIDE, SPD_BUSY, 128, SPD_NEW},
};
static const struct spd_cut spd_beats[] = {
    {SPD_SHORT, 0, 15, SPD_OLD}, {SPD_SHORT, 0, 16, SPD_NEW},
    {SPD_SHORT, 64, 23, SPD_OLD}, {SPD_SHORT, 64, 24, SPD_NEW},
    {SPD_WIDE, 0, 15, SPD_OLD}, {SPD_WIDE, 0, 16, SPD_NEW},
    {SPD_WIDE, 64, 23, SPD_OLD}, {SPD_WIDE, 64, 24, SPD_NEW},
    {SPD_WIDE, 192, 42, SPD_OLD}, {SPD_WIDE, 192, 43, SPD_NEW},
};
static const int16_t spd_compact[] = {SPD_BETWEEN, SPD_BEFORE};
static const int16_t spd_full[] = {
    -28, -26, -24, -22, -20, SPD_BETWEEN, -16, -14, -12, -10, SPD_BEFORE,
};
enum {
    SPD_BANKS = 2, SPD_FAR_CONTROLS = 2, SPD_BUSY_ARMS = 2,
    SPD_COMPACT_ROWS = SPD_FAR_CONTROLS * SPD_BANKS * ARRAY_COUNT(spd_far) +
                       ARRAY_COUNT(spd_compact) * SPD_BANKS * ARRAY_COUNT(spd_taps) * SPD_BOOKENDS,
    SPD_FULL_ROWS = SPD_FAR_CONTROLS * SPD_BANKS * (ARRAY_COUNT(spd_far) + ARRAY_COUNT(spd_beats)) +
                    ARRAY_COUNT(spd_full) * SPD_BANKS *
                        (ARRAY_COUNT(spd_taps) * (SPD_BOOKENDS + SPD_BISECTIONS) - SPD_BUSY_ARMS),
};
struct spd_row {
    int32_t offset, edge_lo, edge_hi;
    uint16_t bytes, target, slot, bank;
    uint32_t errors, sample, status, raw, mem, dram, rd_len, wr_len, pc;
    uint32_t left, right, bad_word, bad_value;
    struct sbe_trace trace;
    uint16_t expect, phase;
    uint32_t marks[5];
};

struct spd_packet {
    uint32_t magic, version, profile, count, expected, stride, errors, period;
    uint32_t source, local, offer, first_slot, end, release, initial_ri, final_ri;
    uint32_t vi_before[14], vi_after[14];
    uint32_t payload_present, payload[2][SPD_WIDE / 4];
    uint32_t origin;
    struct spd_row rows[];
};

#define SPD_PACKET (*(struct spd_packet *)ACCU_SCRATCH(probe_packet))
_Static_assert(sizeof(struct spd_row) == 220 && offsetof(struct spd_packet, rows) == 696 &&
               sizeof(struct spd_packet) + SPD_FULL_ROWS * sizeof(struct spd_row) <=
                   ACCU_probe_packet_BYTES, "SPD1 wire layout and scope capacity");
_Static_assert((SPD_PAGE & 2047) == 0 && (SPD_SOURCE & 127) == 0 &&
               SPD_SOURCE + SPD_WIDE + 4 <= SPD_PAGE + 2048 &&
               RESPONSE_DESTINATION + SPD_WIDE + 4 < 4096, "SPD1 aligned in-page transfer");

static bool spd_prepare(unsigned bytes, unsigned target)
{
    if ((sp[4] & (SP_STATUS_HALTED | DMA_FLAGS)) != SP_STATUS_HALTED)
        return false;
    sp[4] = SP_WSTATUS_CLEAR_BROKE | SP_WSTATUS_CLEAR_INTR |
            SP_WSTATUS_SET_INTR_BREAK | SP_WSTATUS_CLEAR_SSTEP;
    sp[0] = PRIME_LOCAL;
    sp[1] = SPD_PRIME;
    sp[2] = 7;
    sync_bus();
    if (!drain() || dmem[PRIME_LOCAL / 4] != tag(64) || dmem[PRIME_LOCAL / 4 + 1] != tag(65) ||
            sp[0] != PRIME_LOCAL + 8 || sp[1] != SPD_PRIME + 8 || sp[2] != 0xff8)
        return false;

    for (unsigned i = RESPONSE_DESTINATION / 4 - 1; i <= (RESPONSE_DESTINATION + SPD_WIDE) / 4; ++i)
        dmem[i] = GUARD;
    dmem[0] = SPD_SOURCE;
    dmem[1] = bytes - 1;
    dmem[RESULT_WORD] = GUARD;
    *pc = 0;
    sync_bus();
    return dmem[(RESPONSE_DESTINATION + (target == SPD_BUSY ? 0 : target)) / 4] == GUARD && !(*mi & 1);
}

static uint32_t spd_old(const struct spd_row *r)
{
    return r->target == SPD_BUSY ? 1 : GUARD;
}

static unsigned spd_observe(struct spd_row *r, struct spd_packet *p)
{
    if (!spd_prepare(r->bytes, r->target))
        return BAD_SETUP;
    /* RSP Programmer's Guide Table 4-1. Exactly one MFC0 DMA_BUSY
       or LW replaces a NOP. Every visit has the same BREAK slot. */
    volatile uint32_t *const tap = imem + p->first_slot / 4 + r->slot;
    *tap = r->target == SPD_BUSY ? 0x400f3000 : 0x8c0f0000 | (p->local + r->target);
    sync_bus();
    volatile struct sop_work *const work = UncachedAddr(ACCU_SCRATCH(sop_fixed_live));
    *work = (struct sop_work){.origin = p->origin, .clock = {.phase = r->phase}};

    /* Both copied images warm before polling RI. From SP release
       through the fixed tail they use only registers and cached code.
       The CPU Cause polls are internal. RI resumes after HALT and idle. */
    ((sbe_run *)CODE)(&work->base, r->offset, r->bank * BANK, CODE);
    r->trace = work->base;
    *tap = 0;
    sync_bus();

    struct sbe_row witness = {.bank = r->bank, .trace = r->trace};
    unsigned errors = launch_checks(&witness, p->initial_ri);
    if (r->phase != SPD_LEGACY_PHASE) {
        r->marks[0] = work->clock.bank_check;
        r->marks[1] = work->clock.open_first;
        r->marks[2] = work->clock.open_second;
        r->marks[3] = work->clock.close_second;
        r->marks[4] = work->clock.close_third;
        if (!sop_launch_valid(&r->trace, p->origin, r->marks, r->phase))
            errors |= SOP_BAD_OPEN;
    }
    r->edge_lo = witness.edge_lo;
    r->edge_hi = witness.edge_hi;
    r->sample = dmem[RESULT_WORD];
    r->status = sp[4];
    r->raw = *mi;
    r->mem = sp[0];
    r->dram = sp[1];
    r->rd_len = sp[2];
    r->wr_len = sp[3];
    r->pc = *pc;
    if ((r->status & (SP_STATUS_HALTED | SP_STATUS_BROKE | DMA_FLAGS)) !=
            (SP_STATUS_HALTED | SP_STATUS_BROKE) || r->pc != p->end)
        errors |= BAD_STOP;
    if (!(r->raw & 1) || !(r->trace.cause & 0x400) ||
            r->trace.irq.hi == r->trace.irq.lo || r->trace.irq.hi - r->trace.irq.lo > 16)
        errors |= BAD_IRQ;
    if (r->mem != p->local + r->bytes || r->dram != p->source + r->bytes ||
            r->rd_len != 0xff8 || r->wr_len != 0xff8)
        errors |= BAD_CURSOR;

    const uint32_t new_value = r->target == SPD_BUSY ? 0 : tag(r->target / 4);
    if (r->sample != spd_old(r) && r->sample != new_value)
        errors |= SPD_BAD_TAP;

    volatile const uint32_t *const dst = dmem + p->local / 4;
    r->left = dst[-1];
    r->right = dst[SPD_WIDE / 4];
    r->bad_word = UINT32_MAX;
    if (r->left != GUARD || r->right != GUARD)
        errors |= BAD_PAYLOAD;
    const unsigned payload_index = r->bytes == SPD_WIDE;
    const unsigned payload_bit = 1u << payload_index;
    const bool save_payload = !(p->payload_present & payload_bit);
    for (unsigned word = 0; word < SPD_WIDE / 4; ++word) {
        const uint32_t actual = dst[word];
        if (save_payload)
            p->payload[payload_index][word] = actual;
        if (actual != (word < r->bytes / 4 ? tag(word) : GUARD) && r->bad_word == UINT32_MAX) {
            r->bad_word = word;
            r->bad_value = actual;
            errors |= BAD_PAYLOAD;
        }
    }
    p->payload_present |= payload_bit;
    sp[4] = SP_WSTATUS_CLEAR_INTR | SP_WSTATUS_CLEAR_BROKE | SP_WSTATUS_CLEAR_INTR_BREAK;
    sync_bus();
    return errors | ((*mi & 1) ? BAD_IRQ : 0);
}

static struct spd_row *spd_visit(struct spd_packet *p, int offset, unsigned bank,
                                 unsigned phase, struct spd_cut cut)
{
    struct spd_row *const r = &p->rows[p->count++];
    *r = (struct spd_row){
        .offset = offset, .bytes = cut.bytes, .target = cut.target, .slot = cut.slot,
        .bank = bank, .expect = cut.expect, .phase = phase,
    };
    r->errors = spd_observe(r, p);
    p->errors |= r->errors;
    return r;
}

static unsigned spd_score_tap(const struct spd_row *r)
{
    if (r->errors || r->expect == SPD_UNSCORED)
        return 0;
    const bool expect_new = r->expect == SPD_NEW;
    const bool actual_new = r->sample != spd_old(r);
    return accu_timing_in_range(actual_new, expect_new, expect_new) ? 0 : SPD_BAD_TIMING;
}

static bool spd_far_control(struct spd_packet *p, int offset)
{
    if (!sop_fixed_install(false))
        return false;
    const unsigned count = ARRAY_COUNT(spd_far) + (p->profile ? ARRAY_COUNT(spd_beats) : 0);
    const unsigned cells = SPD_BANKS * count;
    for (unsigned i = 0; i < cells; ++i) {
        const unsigned cell = p->profile == 2 ? cells - 1 - i : i;
        const unsigned arm = cell / SPD_BANKS;
        const struct spd_cut cut = arm < ARRAY_COUNT(spd_far) ?
                                   spd_far[arm] : spd_beats[arm - ARRAY_COUNT(spd_far)];
        const unsigned bank = (cell ^ arm) & 1;
        /* Compare all words within the same checked opening for this
         * offset and BANK. Both directions of the RI edge are sampled. */
        const unsigned phase = (offset == FAR_BEFORE ? 0 : 3) + bank;
        const struct spd_row *const r = spd_visit(p, offset, bank, phase, cut);
        if (r->errors & (BAD_SETUP | BAD_STOP))
            return false;
    }
    return true;
}

static bool spd_crossing(struct spd_packet *p, int offset, unsigned bank, struct spd_tap tap)
{
    /* Keep the original scored crossing slots. Only the fixed bookends
     * and the middle cut at the two stable release settings are graded. */
    unsigned first = SPD_FIRST, middle = SPD_CHECK, expect_middle = SPD_UNSCORED;
    const bool wide_tail = tap.bytes == SPD_WIDE && (tap.target == 248 || tap.target == SPD_BUSY);
    if (offset == SPD_BETWEEN) {
        if (tap.bytes == SPD_WIDE && tap.target == 120)
            first = 24;
        if (wide_tail)
            middle = 96;
        expect_middle = tap.bytes == SPD_SHORT || tap.target == 120 ? SPD_NEW : SPD_OLD;
    } else if (offset == SPD_BEFORE) {
        expect_middle = SPD_OLD;
    }
    const unsigned slots[] = {first, middle, SPD_LAST};
    const unsigned expect[] = {SPD_OLD, expect_middle, SPD_NEW};
    unsigned low = first, high = SPD_LAST;
    /* Each search point is a separate launch. BUSY has one fewer
     * diagnostic point to allow room for the extended word cuts. */
    const unsigned visits = SPD_BOOKENDS + (p->profile ? SPD_BISECTIONS - (tap.target == SPD_BUSY) : 0);
    for (unsigned i = 0; i < visits; ++i) {
        const unsigned cut = p->profile == 2 && i < SPD_BOOKENDS ? SPD_BOOKENDS - 1 - i : i;
        const unsigned slot = i < SPD_BOOKENDS ? slots[cut] : (low + high) / 2;
        const unsigned expected = i < SPD_BOOKENDS ? expect[cut] : SPD_UNSCORED;
        const struct spd_row *const r = spd_visit(p, offset, bank, SPD_LEGACY_PHASE,
                                                 (struct spd_cut){tap.bytes, tap.target, slot, expected});
        if (r->errors & (BAD_SETUP | BAD_STOP))
            return false;
        if (!r->errors && slot > low && slot < high) {
            if (r->sample == spd_old(r))
                low = slot;
            else
                high = slot;
        }
    }
    return true;
}

static void sp_refresh_packet_drain(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    uint32_t *const backing = accu_expansion_workspace(SPD_PAGE, 2048);
    if (!backing) {
        accu_skip(result, ACCU_SKIP_EXPANSION);
        return;
    }
    if (!accu_probe_claim_rdp_sp_video(result))
        return;
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    volatile uint32_t *const mask = (void *)0xa430000cu;
    volatile const uint32_t *const ri = (void *)0xa4700010u;
    *mask = 0x5556;

    const unsigned profile = accu_test_argument();
    const int16_t *const offsets = profile ? spd_full : spd_compact;
    const unsigned phases = profile ? ARRAY_COUNT(spd_full) : ARRAY_COUNT(spd_compact);
    const unsigned per_phase = SPD_BANKS * ARRAY_COUNT(spd_taps);
    struct spd_packet *const p = &SPD_PACKET;
    const unsigned expected = profile ? SPD_FULL_ROWS : SPD_COMPACT_ROWS;
    memset(p, 0, sizeof(*p) + expected * sizeof(*p->rows));
    p->magic = SPD_MAGIC;
    p->version = 3;
    p->profile = profile;
    p->expected = expected;
    p->stride = sizeof(*p->rows);
    p->period = SBE_REFRESH_PERIOD;
    p->source = SPD_SOURCE;
    p->local = RESPONSE_DESTINATION;
    p->offer = 4 * (sbe_rsp_offer - sbe_rsp);
    p->first_slot = 4 * (sbe_rsp_slots - sbe_rsp);
    p->end = p->first_slot + 4 * (SPD_TAIL + 2);
    p->release = (uintptr_t)CODE + 4 * (sbe_release_pc - sbe_cpu);

    if (!address_video(false) || !address_video_guard(device_state(), false)) {
        p->errors |= BAD_VIDEO;
        goto finished;
    }
    for (unsigned i = 0; i < 14; ++i)
        p->vi_before[i] = vi[i];
    p->initial_ri = *ri;
    if (!(p->initial_ri & REFRESH_ENABLE)) {
        p->errors |= BAD_SETUP;
        goto finished;
    }
    if (!accu_rdp_entry_phase(&p->origin)) {
        p->errors |= BAD_SETUP;
        goto finished;
    }

    data_cache_hit_writeback_invalidate(backing, 2048);
    volatile uint32_t *const bus = UncachedAddr(backing);
    bus[(SPD_PRIME - SPD_PAGE) / 4] = tag(64);
    bus[(SPD_PRIME - SPD_PAGE) / 4 + 1] = tag(65);
    for (unsigned i = 0; i < SPD_WIDE / 4; ++i)
        bus[(SPD_SOURCE - SPD_PAGE) / 4 + i] = tag(i);

    for (unsigned i = 0; i < p->first_slot / 4; ++i)
        imem[i] = sbe_rsp[i];
    imem[sbe_rsp_early - sbe_rsp] = 0;
    imem[p->offer / 4 - 1] = *sbe_rsp_early;
    for (unsigned i = 0; i < SPD_TAIL; ++i)
        imem[p->first_slot / 4 + i] = 0;
    imem[p->first_slot / 4 + SPD_TAIL] = 0xac0f0008; /* SW t7,8(zero). */
    imem[p->first_slot / 4 + SPD_TAIL + 1] = 0x0000000d; /* BREAK. */
    imem[p->end / 4] = 0;
    sync_bus();
    const bool reverse = profile == 2;
    const int first_far = reverse ? FAR_AFTER : FAR_BEFORE;
    const int last_far = reverse ? FAR_BEFORE : FAR_AFTER;
    if (!spd_far_control(p, first_far))
        goto finished;
    accu_install_code(CODE, sbe_cpu, SBE_CPU_BYTES);
    for (unsigned i = 0; i < phases * per_phase; ++i) {
        const unsigned cell = reverse ? phases * per_phase - 1 - i : i;
        const unsigned group = cell / per_phase;
        const unsigned arm = cell / SPD_BANKS % ARRAY_COUNT(spd_taps);
        if (!spd_crossing(p, offsets[group], (cell ^ (group + 1) ^ arm) & 1, spd_taps[arm]))
            goto finished;
    }
    if (!spd_far_control(p, last_far))
        goto finished;
finished:
    for (unsigned i = 0; i < 14; ++i)
        p->vi_after[i] = vi[i];
    p->final_ri = *ri;
    if (!address_video_guard(device_state(), false) || p->vi_before[7] != 3093 ||
            p->vi_after[7] != p->vi_before[7] || ((p->initial_ri ^ p->final_ri) & ~(uint32_t)BANK))
        p->errors |= BAD_VIDEO;
    if (p->count != p->expected)
        p->errors |= BAD_SETUP;
    for (unsigned i = 0; i < p->count; ++i) {
        struct spd_row *const r = &p->rows[i];
        const unsigned timing = spd_score_tap(r);
        r->errors |= timing;
        p->errors |= timing;
    }
    accu_exact_scored(result, p->errors, SPD_BAD_TIMING);
    accu_probe_capture(SPD_ID, p, sizeof(*p) + p->count * sizeof(*p->rows));
}

static const struct accu_parameter_range spd_ranges[] = {{1, 2, 1, "BANK phase sweep"}};
static const struct accu_parameters spd_parameters = {.ranges = spd_ranges, .range_count = 1};
const struct accu_test_meta accu_meta_2541 = {.parameters = &spd_parameters};
