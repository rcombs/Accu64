/* PI writes two clean-room SetFillColor versions. Both consumers
   witness the same qword in the shared arm. Raster work follows the
   measured aperture. The RTX1 gates and RSP offer slots stay fixed. */
enum {
    RVO_ID = 4130, RVO_MAGIC = 0x52564f31, /* RVO1 */
    RVO_LATE_FORWARD = 4, RVO_LAST_PROFILE = 9, RVO_BANK_DELAY = 63,
    RVO_FIRST_PI_AGE = 198, RVO_LAST_PI_AGE = 214,
    RVO_CAPACITY = 1100, RVO_FIRST_LIST = 0x1d1800, RVO_LIST_STRIDE = 0x200,
    RVO_PRIME_LIST = 0x1d3500, RVO_AUDIT = 0x1d3600, RVO_SURFACE = 0x1d3800,
    RVO_SEED_COLOR = 0xf801f801, RVO_CONTROL_COLOR = 0xffff1235,
    RVO_PAINT_GUARD = 0xbdefbdef, RVO_FILL = 0xf7000000,
};
enum rvo_layout { RVO_SHARED, RVO_SAME_ROW, RVO_DISJOINT, RVO_LAYOUTS };
enum rvo_mode { RVO_CALIBRATION, RVO_CROSSOVER, RVO_PI_WORD, RVO_END_SHAM };
enum rvo_version { RVO_ANY, RVO_OLD, RVO_NEW, RVO_PARKED };
static const uint32_t rvo_colors[] = {0x07c107c1, 0x003f003f};
static const uint16_t rvo_rom_offsets[] = {132, 260};

enum rvo_cut_index { RVO_EARLY_DPC, RVO_REVERSAL_SP_LAST, RVO_REVERSAL_DPC_LAST, RVO_MIDDLE_DPC, RVO_LATE_DPC };
struct rvo_cut {
    uint16_t dp_age;
    char pair[2][RVO_LAST_PI_AGE - RVO_FIRST_PI_AGE + 2];
};
/* Each character is a captured PI age, 198 through 214 Count. The two
   strings are DPC half -1 and 0 at the same guarded opening phase.
   o and n mean both old or both new; s and d identify the reader of
   the new version when the samples differ. See the RVO1 qualification. */
static const struct rvo_cut rvo_cuts[] = {
    [RVO_EARLY_DPC]          = {1360, {"ssssssssssooooooo", "sssssssssssoooooo"}},
    [RVO_REVERSAL_SP_LAST]   = {1363, {"sssssssssssssoooo", "nsssssssssssssooo"}},
    [RVO_REVERSAL_DPC_LAST]  = {1364, {"nndddddddddddddoo", "nndddddddddddddoo"}},
    [RVO_MIDDLE_DPC]         = {1365, {"nndddddddddddddoo", "nndddddddddddddoo"}},
    [RVO_LATE_DPC]           = {1368, {"nnndddddddddddddo", "nndddddddddddddoo"}},
};

struct rvo_key {
    uint16_t pi_age, dp_age, tap_age;
    int8_t half;
    uint8_t mask, layout, swap, mode, expect_sp, expect_dp, placement, expect_cpu, reserved;
};
struct rvo_row {
    struct rvo_key key;
    struct tc_trace time;
    uint32_t list, writer, source, sp_words[2], backing[2], color, control, pixel_guard[3];
    uint32_t sp_cursor, pi_cursor[2], pending, audit_irq, ack, flags;
};
struct rvo_packet {
    uint32_t magic, version, stride, profile, planned, count, flags, origin, elapsed;
    uint32_t asset, cart[2], launch[3], rsp_offer, rsp_marker, vi[3], ri, domain[4];
    struct rvo_row rows[RVO_CAPACITY];
};
#define RVO_PACKET (*(struct rvo_packet *)ACCU_SCRATCH(probe_packet))
extern const uint32_t accu_tc_bank_delay[];
_Static_assert(sizeof(struct rvo_row) == 220 && sizeof RVO_PACKET <= ACCU_probe_packet_BYTES,
               "RVO1 wire packet and scratch allocation");
_Static_assert(RVO_FIRST_LIST % 128 == 0 && TC_LENGTH == 128 && RVO_LIST_STRIDE >= 0x180 &&
               RVO_AUDIT + 80 < RVO_SURFACE && RVO_PRIME_LIST + 24 < RVO_AUDIT,
               "RVO1 disjoint commands, DMA spans and audit pixels");

static unsigned rvo_phase(unsigned profile)
{
    return profile >= RVO_LATE_FORWARD ? (profile - RVO_LATE_FORWARD) / 2 : 0;
}

static bool rvo_reverse(unsigned profile)
{
    return profile == 2 || (profile >= RVO_LATE_FORWARD && (profile & 1));
}

static unsigned rvo_bank_age(unsigned profile)
{
    return TC_BANK_AGE + (profile == RVO_LATE_FORWARD || profile == RVO_LATE_FORWARD + 1 ? RVO_BANK_DELAY : 0);
}

static struct rvo_key *rvo_add(struct rvo_packet *p, unsigned layout, unsigned swap, unsigned mask,
                    unsigned pi_age, unsigned dp_age, int half, unsigned tap_age,
                    unsigned cohort, unsigned sp_version, unsigned dp_version, unsigned placement)
{
    if (p->planned == RVO_CAPACITY) {
        p->flags |= BAD_SETUP;
        return NULL;
    }
    /* The shared scratch packet may retain data from an earlier test. */
    struct rvo_row *const row = &p->rows[p->planned++];
    *row = (struct rvo_row){.key = {
        pi_age, dp_age, tap_age, half, mask, layout, swap, cohort, sp_version, dp_version, placement, RVO_ANY, 0,
    }};
    return &row->key;
}

static void rvo_crossover(struct rvo_packet *p, unsigned swap, unsigned placement,
                          unsigned pi_age, enum rvo_cut_index index, int half)
{
    const struct rvo_cut *const cut = &rvo_cuts[index];
    unsigned sp_version = RVO_ANY, dp_version = RVO_ANY;

    /* Both BANK openings qualify the same signature at the stock
       DPC-relative phase. The other phases probe sensitivity. */
    if (!rvo_phase(p->profile)) {
        const char pair = cut->pair[half + 1][pi_age - RVO_FIRST_PI_AGE];
        sp_version = pair == 's' || pair == 'n' ? RVO_NEW : RVO_OLD;
        dp_version = pair == 'd' || pair == 'n' ? RVO_NEW : RVO_OLD;
    }
    rvo_add(p, RVO_SHARED, swap, SP | DP | TC_PI_CLIENT, pi_age, cut->dp_age, half,
            cut->dp_age + 40, RVO_CROSSOVER, sp_version, dp_version, placement);
}

static void rvo_schedule(struct rvo_packet *p)
{
    static const struct {
        uint16_t pi_age, dp_age;
        uint8_t mask, sp_version, dp_version;
    } controls[] = {
        {100, 1400, SP | DP | TC_PI_CLIENT, RVO_NEW, RVO_NEW},
        {270, 1300, SP | DP | TC_PI_CLIENT, RVO_OLD, RVO_OLD},
        {230, 1540, SP | DP | TC_PI_CLIENT, RVO_OLD, RVO_NEW},
        {100, 1220, SP | DP | TC_PI_CLIENT, RVO_NEW, RVO_OLD},
        {100, 1400, SP | TC_PI_CLIENT, RVO_NEW, RVO_PARKED},
        {270, 1300, SP | TC_PI_CLIENT, RVO_OLD, RVO_PARKED},
        {100, 1400, DP | TC_PI_CLIENT, RVO_PARKED, RVO_NEW},
        {270, 1300, DP | TC_PI_CLIENT, RVO_PARKED, RVO_OLD},
        {178, 1400, SP | DP, RVO_OLD, RVO_OLD},
        {178, 1300, TC_PI_CLIENT, RVO_PARKED, RVO_PARKED},
        {178, 1300, 0, RVO_PARKED, RVO_PARKED},
    };
    static const uint16_t control_cuts[] = {1360, 1364, 1368};
    static const uint16_t control_pi[] = {194, 202, 208, 214};
    static const uint16_t publication_cuts[] = {1336, 1344, 1348, 1360};
    for (unsigned swap = 0; swap < COUNT(rvo_colors); ++swap) {
        for (unsigned layout = 0; layout < RVO_LAYOUTS; ++layout)
            for (unsigned i = 0; i < COUNT(controls); ++i)
                rvo_add(p, layout, swap, controls[i].mask, controls[i].pi_age, controls[i].dp_age,
                        0, controls[i].dp_age + 40, RVO_CALIBRATION,
                        controls[i].sp_version, controls[i].dp_version, i & 1);
        if (p->profile == 3) {
            for (unsigned tap = 1280; tap <= 1456; tap += 4)
                rvo_add(p, RVO_SHARED, swap, TC_PI_CLIENT, 178, 1240, 0, tap,
                        RVO_PI_WORD, RVO_PARKED, RVO_PARKED, 0);
            for (unsigned dp_age = 1344; dp_age <= 1384; dp_age += 8)
                for (unsigned pi_age = 162; pi_age <= 226; pi_age += 4)
                    rvo_add(p, RVO_SHARED, swap, SP | DP | TC_PI_CLIENT, pi_age, dp_age, 0,
                            dp_age + 40, RVO_CROSSOVER, RVO_ANY, RVO_ANY, 0);
            continue;
        }

        for (unsigned placement = 0; placement < 2; ++placement) {
            if (!p->profile) {
                for (int half = -1; half <= 0; ++half)
                    rvo_crossover(p, swap, placement, 202, RVO_EARLY_DPC, half);
                for (int half = -1; half <= 0; ++half)
                    rvo_crossover(p, swap, placement, 202, RVO_LATE_DPC, half);
                rvo_crossover(p, swap, placement, 200, RVO_REVERSAL_SP_LAST, 0);
                rvo_crossover(p, swap, placement, 200, RVO_REVERSAL_DPC_LAST, -1);
                /* Two one-clock controls that change only one reader's
                   version, away from the original mixed reversal. */
                for (int half = -1; half <= 0; ++half)
                    rvo_crossover(p, swap, placement, 208, RVO_EARLY_DPC, half);
                for (int half = -1; half <= 0; ++half)
                    rvo_crossover(p, swap, placement, 213, RVO_LATE_DPC, half);
                continue;
            }
            for (unsigned i = 0; i < COUNT(rvo_cuts); ++i)
                for (unsigned pi_age = RVO_FIRST_PI_AGE; pi_age <= RVO_LAST_PI_AGE; ++pi_age)
                    for (int half = -1; half <= 0; ++half)
                        rvo_crossover(p, swap, placement, pi_age, i, half);
            for (unsigned layout = 0; layout < RVO_LAYOUTS; ++layout) {
                for (unsigned tap = 0; tap < COUNT(publication_cuts); ++tap)
                    rvo_add(p, layout, swap, TC_PI_CLIENT, 178, 1240, 0, publication_cuts[tap],
                            RVO_PI_WORD, RVO_PARKED, RVO_PARKED, placement);
                if (layout == RVO_SHARED)
                    continue;
                for (unsigned i = 0; i < COUNT(control_cuts); ++i)
                    for (unsigned a = 0; a < COUNT(control_pi); ++a)
                        for (int half = -1; half <= 0; ++half)
                            rvo_add(p, layout, swap, SP | DP | TC_PI_CLIENT, control_pi[a], control_cuts[i],
                                    half, control_cuts[i] + 40, RVO_CROSSOVER, RVO_OLD, RVO_OLD, placement);
            }
        }
    }
}

static bool rvo_run_list(unsigned address, unsigned bytes)
{
    dp[0] = address;
    dma_barrier();
    dp[1] = address + bytes;
    dma_barrier();
    const uint32_t start = TICKS_READ();
    while (!(*mi & MI_DP) && TICKS_READ() - start < LIMIT) {}
    return (*mi & MI_DP) && wait_current(address + bytes) && !(dp[3] & TLS_IDLE);
}

static bool rvo_prime(void)
{
    if (!rvo_run_list(RVO_PRIME_LIST, 24))
        return false;
    *mode = 0x800;
    dma_barrier();
    return !(*mi & MI_DP);
}

static bool rvo_autonomous_idle(void)
{
    return !*ram(0x04500004) && !(*ram(0x0450000c) & 0xc0000000u) &&
           !(*ram(0x04800018) & 3u);
}

static void rvo_prepare(void)
{
    static const uint32_t prime[] = {0xe7000000, 0, RVO_FILL, RVO_SEED_COLOR, 0xe9000000, 0};
    static const uint32_t audit[] = {
        0xe7000000, 0, 0xff100007, RVO_SURFACE, 0xed000000, 0x00020008,
        0xef300000, 0, 0xf6004000, 0,
        0xe7000000, 0, RVO_FILL, RVO_CONTROL_COLOR, 0xf6014000, 0x00010000, 0xe9000000, 0,
    };
    data_cache_hit_writeback_invalidate((void *)(uintptr_t)0x801cfff0, 0x4010);
    for (unsigned i = 0; i < COUNT(prime); ++i)
        ram(RVO_PRIME_LIST)[i] = prime[i];
    for (unsigned i = 0; i < COUNT(audit); ++i)
        ram(RVO_AUDIT)[i] = audit[i];
    *ram(PRIME) = PRIME_TAG;
    dma_barrier();
}

static unsigned rvo_grade(const struct rvo_row *r)
{
    const struct rvo_key *const k = &r->key;
    const uint32_t initial = rvo_colors[k->swap], replacement = rvo_colors[k->swap ^ 1];
    const uint32_t word[] = {0, initial, replacement, GUARD};
    const uint32_t paint[] = {0, initial, replacement, RVO_SEED_COLOR};
    const unsigned mode_sp = !(k->mask & SP) ? RVO_PARKED : k->layout != RVO_SHARED ? RVO_OLD : k->expect_sp;
    const unsigned mode_dp = !(k->mask & DP) ? RVO_PARKED : k->layout != RVO_SHARED ? RVO_OLD : k->expect_dp;
    unsigned flags = 0;
    if (mode_sp ? r->sp_words[1] != word[mode_sp] : r->sp_words[1] != initial && r->sp_words[1] != replacement)
        flags |= BAD_WORD;
    if (mode_dp ? r->color != paint[mode_dp] : r->color != initial && r->color != replacement)
        flags |= BAD_WORD;
    const uint32_t cpu_word = r->time.cpu_word;
    if (k->mode != RVO_PI_WORD && cpu_word != 0)
        flags |= BAD_WORD;
    if (k->mode == RVO_PI_WORD && (k->expect_cpu ? cpu_word != word[k->expect_cpu] :
                                                   cpu_word != initial && cpu_word != replacement))
        flags |= BAD_WORD;
    if (r->sp_words[0] != (k->mask & SP ? RVO_FILL : GUARD) || r->control != RVO_CONTROL_COLOR ||
        r->backing[0] != RVO_FILL || r->backing[1] != (k->mask & TC_PI_CLIENT ? replacement : initial) ||
        r->pixel_guard[0] != RVO_PAINT_GUARD || r->pixel_guard[1] != RVO_PAINT_GUARD ||
        r->pixel_guard[2] != RVO_PAINT_GUARD)
        flags |= BAD_WORD;
    return flags;
}

static void rvo_visit(const struct rvo_packet *p, struct rvo_row *r)
{
    const struct rvo_key *const k = &r->key;
    const bool spi = k->mask & SP, pii = k->mask & TC_PI_CLIENT;
    const bool end_sham = k->mode == RVO_END_SHAM;
    const uint32_t cart = p->cart[k->swap ^ 1], initial = rvo_colors[k->swap];
    r->list = RVO_FIRST_LIST + k->placement * RVO_LIST_STRIDE;
    const unsigned offset = r->list & 0x7ff;
    r->writer = k->layout == RVO_SHARED ? r->list :
                k->layout == RVO_SAME_ROW ? r->list + 0x80 : PAGE_A + offset;
    r->source = k->layout == RVO_SHARED ? r->list :
                k->layout == RVO_SAME_ROW ? r->list + 0x140 : PAGE_B + offset;
    const uint32_t end = r->list + (k->mask & DP ? 8 : 0);
    if (!tc_idle() || !rvo_prime()) {
        r->flags = BAD_SETUP;
        return;
    }
    const unsigned sites[] = {r->list, r->source, r->writer};
    for (unsigned i = 0; i < COUNT(sites); ++i) {
        volatile uint32_t *const location = ram(sites[i]);
        location[-1] = location[2] = GUARD;
        location[0] = RVO_FILL;
        location[1] = initial;
    }
    for (unsigned i = 2; i < TC_LENGTH / 4; ++i)
        ram(r->writer)[i] = 0;
    ram(r->writer)[TC_LENGTH / 4] = GUARD;
    for (unsigned i = 0; i < 8; ++i)
        ram(RVO_SURFACE)[i] = RVO_PAINT_GUARD;

    const struct tc_row setup = {.key = {.mask = spi ? SP : 0, .slots = 4, .observer = TC_DRY}};
    tc_rsp(&setup, r->source);
    const unsigned offer = accu_rtc_rsp_offer - accu_rtc_rsp;
    const unsigned marker = accu_rtc_rsp_marker - accu_rtc_rsp;
    imem[offer + 2] = 0; /* No SP_STATUS read in the request window. */
    imem[marker + 8] = 0; /* Keep the original long quiet drain runway. */
    dp[0] = r->list;
    dma_barrier();
    dp[1] = r->list;
    dma_barrier();
    if (!wait_current(r->list)) {
        r->flags = BAD_DP;
        return;
    }
    const unsigned before_sp = sp[1];
    tc_pi[0] = r->writer;
    tc_pi[1] = cart;

    const uint32_t origin = p->origin + (p->magic == RVO_MAGIC ? rvo_phase(p->profile) : 0);
    const unsigned bank_age = p->magic == RVO_MAGIC ? rvo_bank_age(p->profile) : TC_BANK_AGE;
    TC_LIVE = (struct tc_live){.plan = {
        .origin = origin, .prime = (uintptr_t)ram(PRIME), .probe = (uintptr_t)ram(PRIME),
        .observe = (uintptr_t)ram(r->writer + 4), .pi_age = k->pi_age, .sp_age = TC_SP_RELEASE,
        .dp_age = k->dp_age, .tap_age = k->tap_age, .start = r->list, .end = end, .dp_half = k->half,
    }};
    tc_code(accu_tc_pi, pii);
    tc_code(accu_tc_dp, !end_sham);
    tc_code(accu_tc_read, k->mode == RVO_PI_WORD);
    dma_barrier();
    inst_cache_hit_invalidate(CODE, (accu_tc_cpu_end - accu_tc_cpu) * 4);
    typedef void (*worker)(const struct tc_plan *, struct tc_trace *, const void *);
    ((worker)(uintptr_t)CODE)(&TC_LIVE.plan, &TC_LIVE.trace, CODE);

    r->time = TC_LIVE.trace;
    r->sp_words[0] = dmem[PGO_SP_OWNER_DEST / 4];
    r->sp_words[1] = dmem[PGO_SP_OWNER_DEST / 4 + 1];
    r->sp_cursor = sp[1];
    r->pi_cursor[0] = tc_pi[0];
    r->pi_cursor[1] = tc_pi[1];
    r->pending = *mi;
    const struct tc_trace *const t = &r->time;
    const uint32_t open = t->open[2];
    if (t->open[1] - t->open[0] != 1 || open - t->open[0] != 4 || (open - origin) % 3 ||
        t->bank[1] - t->bank[0] > 128 || open - t->bank[1] < bank_age ||
        open - t->bank[1] > bank_age + 128 ||
        (t->bank[2] & (RI_ENABLE | RI_BANK)) != (RI_ENABLE | RI_BANK) ||
        t->ri_end != t->bank[2] || t->row.hi - t->bank[0] >= 2910 ||
        t->pi.lo - open != k->pi_age || t->sp.lo - open != TC_SP_RELEASE ||
        t->dp.lo - open != k->dp_age || t->cpu.lo - open != k->tap_age ||
        t->pi.hi - t->pi.lo != 3 || t->sp.hi - t->sp.lo != 3 || t->dp.hi - t->dp.lo != 3 ||
        t->half_tap[0] - t->pi.lo != 2 || t->half_tap[1] - t->sp.lo != 2 ||
        t->half_tap[2] - t->dp.lo != (unsigned)(2 + k->half) ||
        t->retire.lo - open != TC_RETIRE_AGE || t->row.lo - open != TC_PROBE_AGE ||
        !t->marker.hi || t->prime_word != PRIME_TAG || t->row_word != PRIME_TAG)
        r->flags |= BAD_PHASE;
    if ((t->state[0] & 15) != 3 || r->sp_cursor != (spi ? r->source + 8 : before_sp) ||
        !(r->pending & MI_SP))
        r->flags |= BAD_SP;
    /* The annulled END leaves only START_VALID set. Close that empty
       range after the recorded retirement, before the raster audit. */
    const uint32_t dpc_start_valid = 0x400;
    if (t->state[1] != end || (t->state[2] & TLS_IDLE) != (end_sham ? dpc_start_valid : 0) ||
        (r->pending & MI_DP))
        r->flags |= BAD_DP;
    if (r->pi_cursor[0] != r->writer + (pii ? TC_LENGTH : 0) ||
        r->pi_cursor[1] != cart + (pii ? TC_LENGTH : 0) ||
        t->state[3] != (pii ? 8u : 0) || (r->pending & TC_PI_IRQ) != (pii ? TC_PI_IRQ : 0))
        r->flags |= BAD_SETUP;
    if (dmem[PGO_SP_OWNER_DEST / 4 - 1] != GUARD || dmem[PGO_SP_OWNER_DEST / 4 + 2] != GUARD)
        r->flags |= BAD_WORD;
    for (unsigned i = 0; i < COUNT(sites); ++i) {
        const volatile uint32_t *const location = ram(sites[i]);
        if (location[-1] != GUARD)
            r->flags |= BAD_WORD;
        if (sites[i] != r->writer && (location[0] != RVO_FILL || location[1] != initial || location[2] != GUARD))
            r->flags |= BAD_WORD;
    }
    for (unsigned i = 2; i < TC_LENGTH / 4; ++i)
        if (ram(r->writer)[i])
            r->flags |= BAD_WORD;
    if (ram(r->writer)[TC_LENGTH / 4] != GUARD)
        r->flags |= BAD_WORD;
    r->backing[0] = ram(r->writer)[0];
    r->backing[1] = ram(r->writer)[1];

    if (end_sham) {
        dp[1] = end;
        dma_barrier();
        if (!wait_current(end))
            r->flags |= BAD_DP;
    }
    if (!(r->flags & BAD_DP) && !rvo_run_list(RVO_AUDIT, 72))
        r->flags |= BAD_DP;
    r->audit_irq = *mi;
    r->color = ram(RVO_SURFACE)[0];
    r->control = ram(RVO_SURFACE)[2];
    r->pixel_guard[0] = ram(RVO_SURFACE)[1];
    r->pixel_guard[1] = ram(RVO_SURFACE)[3];
    r->pixel_guard[2] = ram(RVO_SURFACE)[4];
    sp[4] = SP_WSTATUS_CLEAR_INTR | SP_WSTATUS_CLEAR_BROKE;
    tc_pi[4] = 2;
    *mode = 0x800;
    dma_barrier();
    r->ack = *mi;
    if (r->ack & (MI_SP | MI_DP | TC_PI_IRQ))
        r->flags |= BAD_SETUP;
}

static void rvo_score(struct accu_result *result, struct rvo_packet *p)
{
    if (!p->planned || p->count != p->planned)
        p->flags |= BAD_SETUP;
    for (unsigned i = 0; i < p->count; ++i) {
        struct rvo_row *const r = &p->rows[i];
        if (!r->flags)
            r->flags = rvo_grade(r);
        p->flags |= r->flags;
    }
    if (result->kind != ACCU_FAULT)
        accu_exact(result, p->flags, 0);
}

static void rvo_scope(struct accu_result *result, unsigned id, unsigned magic, unsigned last_profile,
                      bool reverse, void (*schedule)(struct rvo_packet *))
{
    if (get_tv_type() != TV_NTSC || get_memory_size() != 0x800000) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    struct rvo_packet *const p = &RVO_PACKET;
    memset(p, 0, offsetof(struct rvo_packet, rows));
    p->magic = magic;
    p->version = magic == RVO_MAGIC ? 3 : 2;
    p->stride = sizeof p->rows[0];
    p->profile = accu_test_argument();
    const uint32_t state = C0_STATUS(), start = TICKS_READ();
    const size_t bytes = (accu_tc_cpu_end - accu_tc_cpu) * 4;
    if (p->profile > last_profile || bytes > ACCU_grant_inc_code_BYTES || !accu_guard_rcp_origin(&p->origin) ||
        dfs_init(DFS_DEFAULT_LOCATION) != DFS_ESUCCESS || dfs_rom_size("/0pad") != 444 ||
        !tc_idle() || !accu_probe_claim_rdp_sp_video(result)) {
        p->flags = BAD_SETUP;
        goto capture;
    }
    p->asset = dfs_rom_addr("/0pad") & 0x1fffffffu;
    C0_WRITE_STATUS(state & ~1u);
    *mask = 0x554;
    *mask = 2;
    tc_pi_saved[0] = tc_pi[0];
    tc_pi_saved[1] = tc_pi[1];
    for (unsigned i = 0; i < COUNT(tc_domain); ++i)
        tc_pi_saved[2 + i] = tc_pi[5 + i];
    accu_on_cleanup(tc_restore);
    for (unsigned i = 0; i < COUNT(tc_domain); ++i) {
        tc_pi[5 + i] = tc_domain[i];
        p->domain[i] = tc_pi[5 + i];
        if (p->domain[i] != tc_domain[i])
            p->flags |= BAD_SETUP;
    }
    for (unsigned i = 0; i < COUNT(rvo_colors); ++i) {
        const unsigned cart = p->asset + rvo_rom_offsets[i];
        p->cart[i] = cart;
        if (cart < 0x10000000u || (cart & 127) || rvo_rom_offsets[i] + TC_LENGTH > 444 ||
            ram(cart)[0] != RVO_FILL || ram(cart)[1] != rvo_colors[i])
            p->flags |= BAD_SETUP;
    }
    if (p->flags || !accu_probe_quiet_ntsc_video() || !(*ri & RI_ENABLE) || !rvo_autonomous_idle()) {
        p->flags |= BAD_SETUP;
        goto capture;
    }
    p->vi[0] = vi[0];
    p->vi[1] = vi[9];
    p->vi[2] = vi[10];
    p->ri = *ri;
    dp[3] = 0x15;
    rvo_prepare();
    for (unsigned i = 0; i < (unsigned)(accu_rtc_rsp_end - accu_rtc_rsp); ++i)
        imem[i] = accu_rtc_rsp[i];
    dma_barrier();
    accu_install_code(CODE, accu_tc_cpu, bytes);
    tc_code(accu_tc_owner, false);
    /* Keep the worker and offer sites fixed. Only the pre-primer wait
       immediate differs in the later BANK control. */
    if (magic == RVO_MAGIC && rvo_bank_age(p->profile) != TC_BANK_AGE) {
        volatile uint32_t *const wait = UncachedAddr(CODE + (accu_tc_bank_delay - accu_tc_cpu));
        *wait = (*accu_tc_bank_delay & 0xffff0000u) | rvo_bank_age(p->profile);
    }
    p->launch[0] = (uintptr_t)CODE + 4 * (accu_tc_pi - accu_tc_cpu);
    p->launch[1] = (uintptr_t)CODE + 4 * (accu_tc_sp - accu_tc_cpu);
    p->launch[2] = (uintptr_t)CODE + 4 * (accu_tc_dp - accu_tc_cpu);
    p->rsp_offer = 4 * (accu_rtc_rsp_offer - accu_rtc_rsp);
    p->rsp_marker = 4 * (accu_rtc_rsp_marker - accu_rtc_rsp + 1);
    schedule(p);
    for (unsigned j = 0; j < p->planned && !(p->flags & (BAD_SETUP | BAD_SP | BAD_DP)); ++j) {
        const unsigned i = order(j, p->planned, reverse);
        rvo_visit(p, &p->rows[i]);
        p->flags |= p->rows[i].flags;
        ++p->count;
    }
    if (vi[0] & 3 || vi[9] || vi[10] != 0x03ff0000 || !rvo_autonomous_idle())
        p->flags |= BAD_PHASE;
capture:
    C0_WRITE_STATUS(state);
    p->elapsed = TICKS_READ() - start;
    rvo_score(result, p);
    const unsigned size = offsetof(struct rvo_packet, rows) + p->planned * sizeof p->rows[0];
    data_cache_hit_writeback(p, size);
    accu_probe_capture(id, p, size);
}

static void two_reader_versions(struct accu_result *result)
{
    rvo_scope(result, RVO_ID, RVO_MAGIC, RVO_LAST_PROFILE, rvo_reverse(accu_test_argument()), rvo_schedule);
}

static const struct accu_parameter_range rvo_ranges[] = {
    {1, 2, 1, "Two readers around PI publication, forward and reverse"},
    {3, 3, 1, "PI-only and shared-qword calibration"},
    {4, 5, 1, "Later BANK opening, forward and reverse"},
    {6, 7, 1, "Guarded Count origin plus one, forward and reverse"},
    {8, 9, 1, "Guarded Count origin plus two, forward and reverse"},
};
static const struct accu_parameters rvo_parameters = {.ranges = rvo_ranges, .range_count = COUNT(rvo_ranges)};
const struct accu_test_meta accu_meta_4130 = {.parameters = &rvo_parameters};
