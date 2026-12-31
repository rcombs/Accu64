/* SRW1's fixed cached worker and quiet row primers, with one RSP-initiated
   eight-byte DMA. VR4300 UM §12.6.8 describes the response protocol.
   The observation cuts below measure CPU-visible use and handback. */
enum {
    SRC_FIRST_ID = 4092, SRC_FOLLOW_ID = 4093, SRC_ENDPOINT_ID = 4094,
    SRC_MAGIC = 0x53524331, /* SRC1 */
    SRC_FORWARD = 1, SRC_REVERSE,
    SRC_ENTRY = 0x800, SRC_DEST = 0xe00,
    SRC_SAME = RAM + 0x80, SRC_OTHER = PEER + 0x80,
    SRC_RSP_REGS = 0xa4040000, SRC_RSP_PC = 0xa4080000,
    SRC_RSP_IMEM = 0xa4001000, SRC_RSP_DMEM = 0xa4000000,
    SRC_ROWS = 1650,
    SRC_BAD_ENDPOINT = 64, SRC_BAD_TIMING = 128,
};

enum src_mode { SRC_FIRST_USE, SRC_SUCCESSOR, SRC_ENDPOINT };
enum src_cpu { SRC_MISS, SRC_RESIDENT, SRC_PARK };
enum src_use { SRC_USE_FIRST, SRC_USE_MI, SRC_USE_SECOND };

struct src_case { uint32_t phase, lead, tap, bank, index, cpu, use, active; };

struct src_row {
    struct src_case q;
    uint32_t flags, clocks, launch[3], ordered[2], bank[4], stamp[6];
    uint32_t data[2], seeds[2], tags[2], bad_code;
    uint32_t dma[2], endpoint, stopped;
};

struct src_packet {
    uint32_t magic, version, stride, mode, profile, expected, count, flags, origin, elapsed;
    uint32_t first_pc, follow_pc, close_pc, rsp_offer_pc, ri, pending;
    struct src_row rows[SRC_ROWS];
};

#define SRC_PACKET (*(struct src_packet *)ACCU_SCRATCH(probe_packet))

_Static_assert(sizeof(struct src_row) == 144 && offsetof(struct src_packet, rows) == 64 &&
               sizeof SRC_PACKET + 64 <= ACCU_probe_packet_BYTES &&
               SRC_ORDERED + 8 <= sizeof LIVE &&
               (SRC_SAME & 0x7ff800) == (SRF_LINE & 0x7ff800) &&
               ((SRC_OTHER ^ SRF_LINE) & 0x700000) != 0 &&
               SRC_DEST + 16 < SRC_RSP_WORD,
               "SRC1 raw ledger, live cache, and DMA placement");

extern const uint32_t accu_src_image[], accu_src_end[], accu_src_demand[], accu_src_follow[], accu_src_close[];
extern const uint32_t accu_src_ops[], accu_src_rsp[], accu_src_offer[], accu_src_observe[], accu_src_rsp_end[];
extern const uint32_t accu_src_save[], accu_src_restore[], accu_src_helper_end[], accu_src_busy[];

static volatile uint32_t *const src_sp = (void *)SRC_RSP_REGS;
static volatile uint32_t *const src_imem = (void *)SRC_RSP_IMEM;
static volatile uint32_t *const src_dmem = (void *)SRC_RSP_DMEM;
static const uint32_t src_payload[2] = {0x58a13be7, 0x4c91d28f};
static const unsigned src_sources[2] = {SRC_SAME, SRC_OTHER};
static bool src_rsp_saved;

static void src_score(struct src_packet *p);

static unsigned src_rsp_pc(const uint32_t *label)
{
    return SRC_ENTRY + 4 * (label - accu_src_rsp);
}

static uint32_t src_word(unsigned index)
{
    return SRF_LINE + 4 * ((index + 1) % 4);
}

static bool src_stopped(void)
{
    const uint32_t start = TICKS_READ();
    do {
        if ((src_sp[4] & (SP_STATUS_HALTED | SP_STATUS_BROKE)) == (SP_STATUS_HALTED | SP_STATUS_BROKE) &&
            !(src_sp[5] | src_sp[6]))
            return true;
    } while (TICKS_READ() - start < 48000);
    return false;
}

static void src_arm(unsigned pc)
{
    src_sp[4] = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_BROKE |
                SP_WSTATUS_CLEAR_INTR_BREAK | SP_WSTATUS_CLEAR_SSTEP;
    *word(SRC_RSP_PC) = pc;
    __asm__ volatile("sync" ::: "memory");
}

static bool src_helper(const uint32_t *label)
{
    src_arm(src_rsp_pc(label));
    src_sp[4] = SP_WSTATUS_CLEAR_HALT;
    return src_stopped();
}

static void src_cleanup(void)
{
    if (src_rsp_saved && !src_helper(accu_src_restore))
        SRC_PACKET.flags |= BAD_RESTORE;
    accu_probe_restore_sp_video();
}

static void src_finish(struct accu_result *result)
{
    struct src_packet *const p = &SRC_PACKET;
    p->elapsed = TICKS_READ() - p->elapsed;
    if (p->count != p->expected)
        p->flags |= BAD_SETUP;
    if (result->kind != ACCU_FAULT) {
        if (!p->flags)
            src_score(p);
        accu_exact_scored(result, p->flags, SRC_BAD_TIMING);
    }
    const unsigned id[] = {SRC_FIRST_ID, SRC_FOLLOW_ID, SRC_ENDPOINT_ID};
    accu_probe_capture(id[p->mode], p, offsetof(struct src_packet, rows) + p->count * sizeof p->rows[0]);
}

static void src_install(const struct src_case *q, unsigned bytes)
{
    uint32_t image[ACCU_cop1_zero_code_BYTES / 4];
    memcpy(image, accu_src_image, bytes);
    if (q->cpu == SRC_PARK)
        image[accu_src_demand - accu_src_image] = accu_src_ops[0];
    if (q->use != SRC_USE_FIRST)
        image[accu_src_follow - accu_src_image] = accu_src_ops[q->use];
    accu_install_code(CODE, image, bytes);
}

static unsigned src_check(const struct src_packet *p, const struct src_row *r)
{
    const struct src_case q = r->q;
    unsigned flags = 0;
    if (half(r->stamp) > 1 || r->stamp[2] - r->stamp[0] != 3 ||
        r->stamp[0] - r->ordered[0] < SRC_RUNWAY / 2 ||
        r->stamp[3] - r->stamp[0] > 128 ||
        (r->ordered[1] & (SP_STATUS_HALTED | SP_STATUS_BROKE | SP_STATUS_DMA_BUSY | SP_STATUS_DMA_FULL)) ||
        !srw_aperture(p->origin, q.phase,
                     (uint32_t[]){r->launch[0], r->launch[1], r->launch[2],
                                  r->stamp[3], r->stamp[4], r->stamp[5]}, r->bank))
        flags |= BAD_OPEN;

    if (!demand_tag(r->tags[0], q.cpu == SRC_RESIDENT) ||
        !demand_tag(r->tags[1], q.cpu != SRC_PARK) || r->bad_code)
        flags |= BAD_CACHE;

    const uint32_t first = q.cpu == SRC_PARK ? SRF_LINE + 4 * q.index : src_word(q.index);
    const uint32_t follower = q.use == SRC_USE_MI ? VERSION_WORD :
                              q.use == SRC_USE_SECOND ? src_word((q.index + 1) % 4) : first;
    if (r->seeds[0] != PEER_SEED || r->seeds[1] != RAM_SEED ||
        r->data[0] != first || r->data[1] != follower ||
        r->dma[0] != (q.active ? src_payload[0] : BEFORE_GUARD) ||
        r->dma[1] != (q.active ? src_payload[1] : AFTER_GUARD))
        flags |= BAD_WORD;

    if (!r->stopped || (q.tap && r->endpoint > 1) || (!q.tap && r->endpoint))
        flags |= SRC_BAD_ENDPOINT;
    return flags;
}

static void src_visit(struct src_packet *p, struct src_case q, unsigned bytes)
{
    struct src_row *const r = &p->rows[p->count++];
    *r = (struct src_row){.q = q};
    src_install(&q, bytes);
    LIVE = (struct live){.origin = p->origin, .phase = q.phase, .first = SRF_LINE + 4 * q.index,
                         .prime = {PEER, RAM + 16}, .cache_hit = q.cpu == SRC_RESIDENT};

    const unsigned offer = src_rsp_pc(accu_src_offer) / 4;
    const unsigned observer = src_rsp_pc(accu_src_observe) / 4;
    src_imem[offer] = q.active ? *accu_src_offer : 0;
    if (q.tap)
        src_imem[observer + q.tap - 1] = *accu_src_busy;
    src_sp[0] = SRC_DEST;
    src_sp[1] = src_sources[q.bank] & 0x1fffffffu;
    volatile uint32_t *const destination = src_dmem + SRC_DEST / 4;
    destination[-1] = RAM_SEED;
    destination[0] = BEFORE_GUARD;
    destination[1] = AFTER_GUARD;
    destination[2] = PEER_SEED;
    src_dmem[SRC_RSP_WORD / 4] = UINT32_MAX;
    src_arm(SRC_ENTRY + 4 * (SRC_RSP_PREFIX - q.lead));

    ((void (*)(struct live *))CODE)(&LIVE);
    const bool stopped = src_stopped();
    memcpy(r->launch, (char *)&LIVE + SRC_LAUNCH, sizeof r->launch);
    memcpy(r->ordered, (char *)&LIVE + SRC_ORDERED, sizeof r->ordered);
    memcpy(r->bank, LIVE.bank, sizeof r->bank);
    memcpy(r->stamp, LIVE.stamp, sizeof r->stamp);
    memcpy(r->seeds, LIVE.seeds, sizeof r->seeds);
    memcpy(r->data, LIVE.words, sizeof r->data);
    r->tags[0] = LIVE.victim.data.tag_before;
    r->tags[1] = LIVE.victim.data.tag_after;
    r->bad_code = srw_bad_code_tags();
    r->dma[0] = destination[0];
    r->dma[1] = destination[1];
    r->endpoint = src_dmem[SRC_RSP_WORD / 4];
    r->stopped = stopped;
    r->clocks = 2 * (r->stamp[3] - r->stamp[0]) + half(r->stamp + 3) - half(r->stamp);
    r->flags = src_check(p, r);
    if (!stopped || destination[-1] != RAM_SEED || destination[2] != PEER_SEED || *mi_pending != p->pending)
        r->flags |= BAD_SETUP;
    if (stopped && q.tap)
        src_imem[observer + q.tap - 1] = 0;
    p->flags |= r->flags;
}

static unsigned src_launch_span(const struct src_row *r)
{
    return 2 * (r->stamp[0] - r->launch[0]) + half(r->stamp) - half(r->launch);
}

static unsigned src_expected_excess(struct src_case q)
{
    if (q.cpu != SRC_MISS || q.lead < 41 || q.lead > 51)
        return 0;
    /* An RSP slot is 3/2 CPU clocks. The independent MI read
       rounds at a different residue than the two cache consumers. */
    const unsigned slots = q.lead - 40;
    const bool round_up = q.use == SRC_USE_MI ? q.phase % 3 == 1 : q.phase % 3 != 1;
    return (3 * slots + round_up) / 2;
}

static unsigned src_expected_clock(struct src_case q)
{
    static const uint8_t cache[2][3] = {{46, 59, 49}, {13, 24, 14}};
    if (q.cpu == SRC_PARK)
        return 12;
    return cache[q.cpu][q.use] - (q.cpu == SRC_MISS && q.use == SRC_USE_MI && q.phase % 3 == 1);
}

static unsigned src_expected_last_busy(struct src_case q)
{
    /* Late offers see the CPU's unshifted completion. Shifting the
       offer one RSP slot therefore removes one observed busy slot. */
    if (q.cpu == SRC_MISS && q.lead >= 52 && q.lead <= 63)
        return 79 - q.lead;
    return 15;
}

static bool src_match_pair(const struct src_row *r, const struct src_row *other, bool endpoint)
{
    const struct src_case q = r->q, a = other->q;
    if (q.phase != a.phase || q.bank != a.bank || q.lead != a.lead || q.index != a.index ||
        q.tap != a.tap || q.use != a.use || (endpoint ? q.cpu == a.cpu : q.cpu != a.cpu || q.active == a.active))
        return false;
    const unsigned opening = src_launch_span(r);
    if (opening != (q.phase % 3 ? 96u : 95u) || src_launch_span(other) != opening)
        return false;
    return r->stamp[0] - r->bank[1] <= other->stamp[0] - other->bank[0] &&
           other->stamp[0] - other->bank[1] <= r->stamp[0] - r->bank[0];
}

static void src_score(struct src_packet *p)
{
    const bool endpoint = p->mode == SRC_ENDPOINT;
    for (unsigned i = 0; i < p->count; i += 2) {
        struct src_row *a = &p->rows[i], *b = &p->rows[i + 1];
        if (!src_match_pair(a, b, endpoint))
            a->flags |= BAD_MATCH;
        else if (endpoint) {
            /* CPU time is an independent observation in the BUSY sweep.
               Each software RSP sample grades one side of the endpoint. */
            const unsigned first = a->q.tap <= src_expected_last_busy(a->q);
            const unsigned second = b->q.tap <= src_expected_last_busy(b->q);
            if (!accu_timing_in_range(a->endpoint, first, first))
                a->flags |= SRC_BAD_TIMING;
            if (!accu_timing_in_range(b->endpoint, second, second))
                b->flags |= SRC_BAD_TIMING;
        } else {
            struct src_row *const changed = a->q.active ? a : b;
            struct src_row *const control = a->q.active ? b : a;
            const unsigned clocks = src_expected_clock(control->q);
            const unsigned excess = src_expected_excess(changed->q);
            if (!accu_timing_in_range(control->clocks, clocks, clocks))
                control->flags |= SRC_BAD_TIMING;
            if (!accu_timing_in_range((int32_t)changed->clocks - (int32_t)control->clocks, excess, excess))
                changed->flags |= SRC_BAD_TIMING;
        }
        p->flags |= a->flags | b->flags;
    }
}

static void src_add(struct src_packet *p, struct src_case q)
{
    if (p->expected < SRC_ROWS)
        p->rows[p->expected++].q = q;
    else
        p->flags |= BAD_SETUP;
}

static void src_add_cpu(struct src_packet *p, unsigned lead, unsigned cpu, unsigned phases, unsigned words)
{
    const unsigned first = p->mode == SRC_SUCCESSOR ? SRC_USE_MI : SRC_USE_FIRST;
    const unsigned last = p->mode == SRC_SUCCESSOR ? SRC_USE_SECOND : SRC_USE_FIRST;
    for (unsigned b = 0; b < 2; ++b)
        for (unsigned phase = 0; phase < phases; ++phase)
            for (unsigned index = 0; index < words; ++index)
                for (unsigned use = first; use <= last; ++use)
                    for (unsigned arm = 0; arm < 2; ++arm)
                        src_add(p, (struct src_case){.phase = phase, .lead = lead, .bank = b,
                            .index = words == 2 ? 3 * index : index, .cpu = cpu, .use = use, .active = arm});
}

static void src_add_endpoint(struct src_packet *p, unsigned lead, unsigned tap,
                             unsigned phase_begin, unsigned phase_end)
{
    for (unsigned phase = phase_begin; phase < phase_end; ++phase)
        for (unsigned b = 0; b < 2; ++b) {
            struct src_case q = {.phase = phase, .lead = lead, .tap = tap, .bank = b,
                                 .cpu = SRC_PARK, .use = SRC_USE_FIRST, .active = 1};
            src_add(p, q);
            q.cpu = SRC_MISS;
            src_add(p, q);
        }
}

static void src_plan_cpu(struct src_packet *p)
{
    if (!p->profile) {
        src_add_cpu(p, 40, SRC_MISS, 1, 1);
        src_add_cpu(p, 41, SRC_MISS, 2, 1);
        src_add_cpu(p, 48, SRC_MISS, 1, 2);
        src_add_cpu(p, 51, SRC_MISS, 2, 1);
        src_add_cpu(p, 52, SRC_MISS, 1, 1);
        src_add_cpu(p, 56, SRC_MISS, 1, 1);
        src_add_cpu(p, 48, SRC_RESIDENT, 1, 1);
        return;
    }
    src_add_cpu(p, 24, SRC_MISS, 3, 1);
    for (unsigned lead = 40; lead <= 54; ++lead) {
        const bool focus = lead == 41 || lead == 48 || lead == 51 || lead == 52;
        src_add_cpu(p, lead, SRC_MISS, focus ? PHASES : 3, focus ? 4 : 1);
    }
    src_add_cpu(p, 56, SRC_MISS, PHASES, 4);
    src_add_cpu(p, 72, SRC_MISS, 3, 1);
    src_add_cpu(p, 48, SRC_RESIDENT, PHASES, 2);
    src_add_cpu(p, 56, SRC_RESIDENT, 3, 1);
}

static void src_plan_endpoint(struct src_packet *p)
{
    static const uint8_t controls[] = {40, 48, 51, 64, 72};
    if (!p->profile) {
        src_add_endpoint(p, 48, 15, 0, 1);
        src_add_endpoint(p, 48, 16, 0, 1);
        src_add_endpoint(p, 56, 15, 0, 1);
        src_add_endpoint(p, 56, 16, 0, 1);
        src_add_endpoint(p, 56, 23, 0, 1);
        src_add_endpoint(p, 56, 24, 0, 1);
        src_add_endpoint(p, 63, 16, 0, 1);
        src_add_endpoint(p, 64, 16, 0, 1);
        return;
    }
    for (unsigned i = 0; i < sizeof controls; ++i) {
        src_add_endpoint(p, controls[i], 15, 0, PHASES);
        src_add_endpoint(p, controls[i], 16, 0, PHASES);
    }
    for (unsigned lead = 52; lead <= 63; ++lead) {
        const unsigned last = src_expected_last_busy((struct src_case){.cpu = SRC_MISS, .lead = lead});
        src_add_endpoint(p, lead, 15, 0, PHASES);
        src_add_endpoint(p, lead, 16, 0, PHASES);
        if (last > 16)
            src_add_endpoint(p, lead, last, 0, PHASES);
        src_add_endpoint(p, lead, last + 1, 0, PHASES);
    }
    src_add_endpoint(p, 48, 1, 0, PHASES);
    src_add_endpoint(p, 56, 1, 0, PHASES);
}

static void src_qualified_sweep(struct src_packet *p, unsigned bytes)
{
    if (p->mode == SRC_ENDPOINT)
        src_plan_endpoint(p);
    else
        src_plan_cpu(p);
    if (p->profile == SRC_REVERSE)
        for (unsigned i = 0; i < p->expected / 2; ++i) {
            struct src_row *const a = &p->rows[i], *const b = &p->rows[p->expected - 1 - i];
            const struct src_case q = a->q;
            a->q = b->q;
            b->q = q;
        }
    for (unsigned i = 0; i < p->expected && !p->flags; ++i)
        src_visit(p, p->rows[i].q, bytes);
}

static void src_run(struct accu_result *result, enum src_mode mode)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    struct src_packet *const p = &SRC_PACKET;
    const uint32_t bytes = 4 * (accu_src_end - accu_src_image);
    *p = (struct src_packet){
        .magic = SRC_MAGIC, .version = 1, .stride = sizeof p->rows[0], .mode = mode,
        .profile = accu_test_argument(), .elapsed = TICKS_READ(),
        .first_pc = SRW_CODE + 4 * (accu_src_demand - accu_src_image),
        .follow_pc = SRW_CODE + 4 * (accu_src_follow - accu_src_image),
        .close_pc = SRW_CODE + 4 * (accu_src_close - accu_src_image),
        .rsp_offer_pc = src_rsp_pc(accu_src_offer), .ri = *ri, .pending = *mi_pending,
    };
    if (bytes > ACCU_cop1_zero_code_BYTES || src_rsp_pc(accu_src_helper_end) > 0x1000 ||
        !accu_guard_rcp_origin(&p->origin) || (p->ri & ~RI_BANK) != RI_NTSC_REFRESH ||
        accu_refresh_devices_busy()) {
        p->flags = BAD_SETUP;
        src_finish(result);
        return;
    }
    if (!accu_probe_claim_sp_video(result))
        return;
    src_rsp_saved = false;
    accu_on_cleanup(src_cleanup);
    accu_after_cleanup(src_finish);
    C0_WRITE_STATUS(C0_STATUS() & ~0xff01u);
    /* Crossing the empty field must leave the VI comparator outside the field. */
    vi[3] = 0x3ff;
    if (!accu_probe_quiet_ntsc_video()) {
        p->flags = BAD_SETUP;
        return;
    }
    p->pending = *mi_pending;

    for (const uint32_t *op = accu_src_rsp; op != accu_src_helper_end; ++op)
        src_imem[src_rsp_pc(op) / 4] = *op;
    src_rsp_saved = src_helper(accu_src_save);
    if (!src_rsp_saved) {
        p->flags = BAD_SETUP;
        return;
    }

    volatile uint32_t *const line = word(SRF_LINE | 0x20000000u);
    data_cache_hit_writeback_invalidate((void *)(SRF_LINE - 16), 48);
    line[-1] = BEFORE_GUARD;
    line[4] = AFTER_GUARD;
    for (unsigned i = 0; i < 4; ++i)
        line[i] = src_word(i);
    *word(PEER) = PEER_SEED;
    *word(RAM + 16) = RAM_SEED;
    for (unsigned b = 0; b < 2; ++b) {
        volatile uint32_t *const source = word(src_sources[b]);
        data_cache_hit_writeback_invalidate((void *)(uintptr_t)(src_sources[b] & 0x9fffffffu), 16);
        source[0] = src_payload[0];
        source[1] = src_payload[1];
    }
    __asm__ volatile("sync" ::: "memory");
    src_qualified_sweep(p, bytes);
    for (unsigned i = 0; i < 4; ++i)
        if (line[i] != src_word(i))
            p->flags |= BAD_WORD;
    if (line[-1] != BEFORE_GUARD || line[4] != AFTER_GUARD || vi[0] ||
        (*ri & ~RI_BANK) != RI_NTSC_REFRESH || accu_refresh_devices_busy())
        p->flags |= BAD_RESTORE;
}

static void src_first(struct accu_result *r) { src_run(r, SRC_FIRST_USE); }
static void src_follow(struct accu_result *r) { src_run(r, SRC_SUCCESSOR); }
static void src_endpoint(struct accu_result *r) { src_run(r, SRC_ENDPOINT); }

static const struct accu_parameter_range src_ranges[] = {
    {SRC_FORWARD, SRC_REVERSE, 1, "SP DMA competing with a cached demand, forward and reverse"},
};
static const struct accu_parameters src_parameters = {.ranges = src_ranges, .range_count = sizeof src_ranges / sizeof *src_ranges};
const struct accu_test_meta accu_meta_4092 = {.parameters = &src_parameters};
const struct accu_test_meta accu_meta_4093 = {.parameters = &src_parameters};
const struct accu_test_meta accu_meta_4094 = {.parameters = &src_parameters};

#undef SRC_PACKET
