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
};
enum { SPD_BAD_TAP = 1 << 13, SPD_BAD_TIMING = 1 << 14 };

struct spd_tap { uint16_t bytes, target; };
static const struct spd_tap spd_taps[] = {
    {SPD_SHORT, 120}, {SPD_SHORT, SPD_BUSY},
    {SPD_WIDE, 120}, {SPD_WIDE, 128}, {SPD_WIDE, 248}, {SPD_WIDE, SPD_BUSY},
};
static const int16_t spd_compact[] = {FAR_BEFORE, SPD_BETWEEN, SPD_BEFORE, FAR_AFTER};
static const int16_t spd_full[] = {
    FAR_BEFORE, -28, -26, -24, -22, -20, SPD_BETWEEN, -16, -14, -12, -10, SPD_BEFORE, FAR_AFTER,
};
struct spd_row {
    int32_t offset, edge_lo, edge_hi;
    uint16_t bytes, target, slot, bank;
    uint32_t errors, sample, status, raw, mem, dram, rd_len, wr_len, pc;
    uint32_t left, right, bad_word, bad_value;
    struct sbe_trace trace;
};

struct spd_packet {
    uint32_t magic, version, profile, count, expected, stride, errors, period;
    uint32_t source, local, offer, first_slot, end, release, initial_ri, final_ri;
    uint32_t vi_before[14], vi_after[14];
    uint32_t payload_present, payload[2][SPD_WIDE / 4];
    struct spd_row rows[];
};

#define SPD_PACKET (*(struct spd_packet *)ACCU_SCRATCH(probe_packet))
_Static_assert(sizeof(struct spd_row) == 196 && offsetof(struct spd_packet, rows) == 692 &&
               sizeof(struct spd_packet) + 2 * ARRAY_COUNT(spd_taps) *
                   ARRAY_COUNT(spd_full) * (SPD_BOOKENDS + SPD_BISECTIONS) * sizeof(struct spd_row) <=
                   ACCU_probe_packet_BYTES, "SPD1 wire layout and scope capacity");
_Static_assert((SPD_PAGE & 2047) == 0 && (SPD_SOURCE & 127) == 0 &&
               SPD_SOURCE + SPD_WIDE + 4 <= SPD_PAGE + 2048 &&
               RESPONSE_DESTINATION + SPD_WIDE + 4 < 4096, "SPD1 aligned in-page transfer");

static bool spd_prepare(unsigned bytes)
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
    return !(*mi & 1);
}

static uint32_t spd_old(const struct spd_row *r)
{
    return r->target == SPD_BUSY ? 1 : GUARD;
}

static unsigned spd_observe(struct spd_row *r, struct spd_packet *p)
{
    if (!spd_prepare(r->bytes))
        return BAD_SETUP;
    /* RSP Programmer's Guide Table 4-1. Exactly one MFC0 DMA_BUSY
       or LW replaces a NOP. Every visit has the same BREAK slot. */
    volatile uint32_t *const tap = imem + p->first_slot / 4 + r->slot;
    *tap = r->target == SPD_BUSY ? 0x400f3000 : 0x8c0f0000 | (p->local + r->target);
    sync_bus();
    volatile struct sbe_trace *const work = UncachedAddr(WORK);
    *work = (struct sbe_trace){0};

    /* Copied SBE image warms itself before polling RI. From SP release
       through the fixed tail it uses only registers and cached code.
       The CPU Cause polls are internal. RI resumes after HALT and idle. */
    ((sbe_run *)CODE)(work, r->offset, r->bank * BANK, CODE);
    r->trace = *work;
    *tap = 0;
    sync_bus();

    struct sbe_row witness = {.bank = r->bank, .trace = r->trace};
    unsigned errors = launch_checks(&witness, p->initial_ri);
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

/* The first and last cuts enclose every arm. In the separated visits
 * move the first cut closer to the earliest observed wide-read words.
 * In the between-packets setting, probe the tail after the quiet end
 * and before the earliest observed delayed byte 248 or BUSY clear. */
static void spd_cuts(int offset, struct spd_tap tap, unsigned slots[SPD_BOOKENDS])
{
    slots[0] = SPD_FIRST;
    slots[1] = SPD_CHECK;
    slots[2] = SPD_LAST;
    const bool far = offset == FAR_BEFORE || offset == FAR_AFTER;
    if (tap.bytes == SPD_WIDE && tap.target == 120 && (far || offset == SPD_BETWEEN))
        slots[0] = 24;
    if (tap.bytes == SPD_WIDE && (tap.target == 248 || tap.target == SPD_BUSY)) {
        if (far)
            slots[0] = 42;
        if (offset == SPD_BETWEEN)
            slots[1] = 96;
    }
}

/* Intermediate cuts in the transition ranges and all bisections stay
 * observational. The separated cuts have explicit per-visit outcomes. */
static unsigned spd_check_tap(const struct spd_row *r, unsigned cut)
{
    const bool old = r->sample == spd_old(r);
    if (cut == 0 || cut == 2)
        return old == (cut == 0) ? 0 : SPD_BAD_TIMING;
    if (r->offset == FAR_BEFORE || r->offset == FAR_AFTER)
        return old ? SPD_BAD_TIMING : 0;
    if (r->offset == SPD_BEFORE)
        return old ? 0 : SPD_BAD_TIMING;
    if (r->offset == SPD_BETWEEN) {
        const bool prefix_ready = r->bytes == SPD_SHORT || r->target == 120;
        return old == prefix_ready ? SPD_BAD_TIMING : 0;
    }
    return 0;
}

static bool spd_sweep(struct spd_packet *p, int offset, unsigned bank, struct spd_tap tap)
{
    /* Keep the three shared fixed cuts with either order. Choose the
       remaining slots between launches to focus on the visible edge.
       Every launch, even the points that moved the search bounds, is
       retained. This search does not supply any scored timing bounds. */
    unsigned slots[SPD_BOOKENDS];
    spd_cuts(offset, tap, slots);
    unsigned low = slots[0], high = slots[2];
    const unsigned visits = p->profile ? SPD_BOOKENDS + SPD_BISECTIONS : SPD_BOOKENDS;
    for (unsigned i = 0; i < visits; ++i) {
        const unsigned cut = p->profile == 2 && i < SPD_BOOKENDS ? SPD_BOOKENDS - 1 - i : i;
        const unsigned slot = i < SPD_BOOKENDS ? slots[cut] : (low + high) / 2;
        struct spd_row *const r = &p->rows[p->count++];
        r->offset = offset;
        r->bank = bank;
        r->slot = slot;
        r->bytes = tap.bytes;
        r->target = tap.target;
        r->errors = spd_observe(r, p);
        if (!r->errors) {
            if (i < SPD_BOOKENDS)
                r->errors = spd_check_tap(r, cut);
            if (slot > low && slot < high) {
                if (r->sample == spd_old(r))
                    low = slot;
                else
                    high = slot;
            }
        }
        p->errors |= r->errors;
        if (r->errors & (BAD_SETUP | BAD_STOP))
            return false;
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
    const unsigned per_phase = 2 * ARRAY_COUNT(spd_taps);
    const unsigned visits = profile ? SPD_BOOKENDS + SPD_BISECTIONS : SPD_BOOKENDS;
    struct spd_packet *const p = &SPD_PACKET;
    memset(p, 0, sizeof(*p) + phases * per_phase * visits * sizeof(*p->rows));
    p->magic = SPD_MAGIC;
    p->version = 2;
    p->profile = profile;
    p->expected = phases * per_phase * visits;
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
    accu_install_code(CODE, sbe_cpu, SBE_CPU_BYTES);

    for (unsigned i = 0; i < phases * per_phase; ++i) {
        const unsigned cell = profile == 2 ? phases * per_phase - 1 - i : i;
        const unsigned group = cell / per_phase;
        const unsigned arm = cell / 2 % ARRAY_COUNT(spd_taps);
        if (!spd_sweep(p, offsets[group], (cell ^ group ^ arm) & 1, spd_taps[arm]))
            break;
    }
finished:
    for (unsigned i = 0; i < 14; ++i)
        p->vi_after[i] = vi[i];
    p->final_ri = *ri;
    if (!address_video_guard(device_state(), false) || p->vi_before[7] != 3093 ||
            p->vi_after[7] != p->vi_before[7] || ((p->initial_ri ^ p->final_ri) & ~(uint32_t)BANK))
        p->errors |= BAD_VIDEO;
    if (p->count != p->expected)
        p->errors |= BAD_SETUP;
    accu_exact_scored(result, p->errors, SPD_BAD_TIMING);
    accu_probe_capture(SPD_ID, p, sizeof(*p) + p->count * sizeof(*p->rows));
}

static const struct accu_parameter_range spd_ranges[] = {{1, 2, 1, "BANK phase sweep, forward or reverse"}};
static const struct accu_parameters spd_parameters = {.ranges = spd_ranges, .range_count = 1};
const struct accu_test_meta accu_meta_2541 = {.parameters = &spd_parameters};
