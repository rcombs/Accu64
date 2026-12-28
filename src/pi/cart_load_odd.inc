enum {
    CLO_FORWARD = 0x0c, CLO_REVERSE, CLO_STORE_FORWARD, CLO_STORE_REVERSE,
    CLO_MAGIC = 0x434c4f31, /* CLO1 */
    CLO_LAT_COUNT = 4, CLO_STORE_LAT_COUNT = 2, CLO_SOURCES = CGT_SOURCES + 1,
    CLO_PAIRS = 4, CLO_READ_ARMS = 2 * CLO_PAIRS, CLO_STORE_ARMS = 3 * CLO_PAIRS,
    CLO_ROWS = (CLO_LAT_COUNT + 1) * CLO_SOURCES * CLO_READ_ARMS * CPW_PHASES,
    CLO_CLOCK = 0xa4100010u, CLO_TICK_MASK = 0xffffff, CLO_SHAM = 0x4b6d8971,
    CLO_ROM = ACCU_CART_PAYLOAD_BASE + ACCU_CLO_ROM_OFFSET,
    CLO_FIRST_BODY = CLO_ROM + CPW_COPY_OFF,
};

struct clo_reference {
    uint32_t open, value, close, half_tap;
};
struct clo_live {
    struct cvs_work w;
    struct clo_reference clock[2];
};
struct clo_row {
    struct cvs_row sample;
    struct clo_reference clock[2];
};
struct clo_packet {
    uint32_t magic, version, profile, expected, complete, flags, stride, rom, origin;
    struct accu_cart_identity identity;
    uint32_t vi_live[5], mi_version, domain_set, original[8], restored[8];
    uint32_t active[CLO_LAT_COUNT][8], closed[CLO_LAT_COUNT][8];
    uint32_t saved_imem[CVS_WORDS], saved_dmem, restored_dmem;
    struct clo_row rows[CLO_ROWS];
};

#define CLO_LIVE (*(struct clo_live *)ACCU_SCRATCH(cop1_zero_live))
#define CLO_PACKET (*(struct clo_packet *)ACCU_SCRATCH(probe_packet))
_Static_assert(offsetof(struct clo_live, clock) == CVS_WORK_BYTES &&
               sizeof CLO_LIVE <= ACCU_cop1_zero_live_BYTES &&
               offsetof(struct clo_packet, rows) == 444 && sizeof(struct clo_row) == 220 &&
               sizeof CLO_PACKET <= ACCU_probe_packet_BYTES, "CLO1 reference and packet layout");

_Static_assert(CLO_ROM % CDS_PAGE == 0 && CPW_COPY_OFF % CDS_PAGE == 0 &&
               CPW_COPY_OFF + CVS_COPY <= ACCU_cop1_zero_code_BYTES, "CLO1 ROM and scratch alignment");

static bool clo_reverse(const struct clo_packet *p)
{
    return p->profile == CLO_REVERSE || p->profile == CLO_STORE_REVERSE;
}

static bool clo_store(const struct clo_packet *p)
{
    return p->profile >= CLO_STORE_FORWARD;
}

static void clo_restore(void)
{
    if (CLO_PACKET.domain_set)
        cgt_domain(CLO_PACKET.original[0], CLO_PACKET.original);
    accu_probe_restore_rdp_sp_video();
}

static struct clo_row *clo_row(struct clo_packet *p, unsigned cell)
{
    return &p->rows[clo_reverse(p) ? p->expected - 1 - cell : cell];
}

static bool clo_aperture(struct clo_packet *p, unsigned cell, unsigned arms)
{
    uint32_t low = 0, high = UINT32_MAX;
    const uint32_t ri = clo_row(p, cell)->sample.w.ri[0];
    for (unsigned arm = 0; arm < arms; ++arm) {
        const struct cvs_work *w = &clo_row(p, cell + arm * CPW_PHASES)->sample.w;
        const uint32_t lo = w->stamps[2] - w->edge[1], hi = w->stamps[2] - w->edge[0];
        if (w->ri[0] != ri)
            return false;
        if (lo > low)
            low = lo;
        if (hi < high)
            high = hi;
    }
    return low <= high;
}

/* Keep the post-run scorer outside the page-heavy cartridge overlay. */
static void __attribute__((noipa, optimize("Os"), section(".accu64_scope_score.text")))
clo_score(struct accu_result *result, struct clo_packet *p)
{
    /* Provisional from the matched CTP1 and original-console CLO1 runs.
       The fetch cadence repeats every two LAT codes. The cached control
       rolls the issue phase by one CPU clock when moving the LW. */
    static const uint16_t cart_sham[2][3] = {{2594, 2593, 2595}, {2595, 2597, 2596}};
    static const uint8_t cart_load[] = {21, 27, 9, 21};
    static const uint8_t hot_load[4][3] = {{21, 22, 21}, {27, 28, 27}, {11, 11, 10}, {21, 22, 21}};
    static const uint8_t store_cost[2][4][3] = {
        {{6, 3, 3}, {9, 3, 3}, {9, 6, 3}, {6, 3, 3}},
        {{3, 3, 6}, {9, 3, 6}, {9, 6, 6}, {3, 3, 6}},
    };
    /* These are observable projections from the common reference tap,
       in half CPU clocks. The sample aperture still covers the common
       request-to-reference latency and a sampled DPC tick. */
    static const uint8_t hot_clock[2][3] = {{5, 6, 4}, {8, 6, 7}};
    static const int8_t clock_phase[2][3] = {{0, -2, 2}, {0, 4, 2}};
    static const uint8_t clock_store[2][3] = {{12, 9, 6}, {9, 9, 12}};
    const bool stores = clo_store(p);
    const unsigned arms = stores ? CLO_STORE_ARMS : CLO_READ_ARMS;
    for (unsigned i = 0; i < p->expected; ++i) {
        const struct clo_row *const row = &p->rows[i];
        const struct cvs_row *const r = &row->sample;
        const unsigned phase = r->cell % CPW_PHASES % 3;
        const unsigned shape = r->cell / CPW_PHASES;
        const unsigned lat = shape / (CLO_SOURCES * arms);
        const unsigned source = shape / arms % CLO_SOURCES;
        const unsigned arm = shape % arms, gap = arm / CLO_PAIRS;
        const bool cached = lat == CLO_LAT_COUNT, load = arm & 1, extra = arm & 2;
        const unsigned odd = lat & 1;

        const int sham = cached ? 15 : cart_sham[odd][phase] + 36 * (int)(lat / 2);
        const int load_cost = cached ? hot_load[source][(phase + gap) % 3] : cart_load[source] + 3 * (int)odd;
        const int consumer = cached ? 1 : 3 * (!odd && source == CGT_MI);
        const int additional = stores ? (load ? store_cost[odd][source][gap] : 3 + 3 * (int)odd)
                                     : load * consumer;
        const int total = sham + load * load_cost + extra * additional;
        accu_timing_check(result, r->clocks, total, total);

        if (load) {
            const unsigned control = r->cell - CPW_PHASES;
            const int paired = (int)r->clocks - (int)clo_row(p, control)->sample.clocks;
            const int want = load_cost + extra * (additional - (stores ? 3 + 3 * (int)odd : 0));
            accu_timing_check(result, paired, want, want);
        }
        if (source == CGT_SOURCES && load) {
            const struct clo_reference *const before = &row->clock[0];
            const int half = r->w.stamps[1] - r->w.stamps[0] - 1;
            const int tick = (r->w.reads[1] - before->value) & CLO_TICK_MASK;
            const int projection = 3 * tick - 4 * (int)(r->w.stamps[2] - before->open) - 2 * half;
            const int expected = cached ? hot_clock[gap][phase] :
                2153 + 3 * (int)odd + 30 * (int)(lat / 2) + clock_phase[odd][phase] +
                (432 + 6 * (int)(lat / 2)) * (int)gap + (stores && extra ? clock_store[odd][gap] : 0);
            accu_timing_check(result, projection, expected, expected);
        }
    }
}

static void __attribute__((optimize("Os"))) clo_capture(struct accu_result *result)
{
    struct clo_packet *const p = &CLO_PACKET;
    const volatile uint32_t *const sink = cpw_sink(true) - CPW_GUARDS;
    cpw_pi_timing(p->restored);
    p->restored_dmem = *cgt_dmem;
    for (unsigned i = 0; i < CVS_WORDS; ++i)
        if (sink[i] != p->saved_imem[i])
            p->flags |= BAD_RESTORE;
    if (p->restored_dmem != p->saved_dmem || memcmp(p->original, p->restored, sizeof p->original))
        p->flags |= BAD_RESTORE;
    if (p->complete != p->expected)
        p->flags |= BAD_SETUP;

    /* Require a shared physical BANK aperture for both load positions
       or all three store gaps. Scoring uses every visit in each group. */
    const unsigned arms = clo_store(p) ? CLO_STORE_ARMS : CLO_READ_ARMS;
    if (!p->flags)
        for (unsigned group = 0; group < p->expected; group += arms * CPW_PHASES)
            for (unsigned phase = 0; phase < CPW_PHASES; ++phase)
                if (!clo_aperture(p, group + phase, arms))
                    p->flags |= BAD_FIT;
    if (result->kind != ACCU_FAULT) {
        accu_exact(result, p->flags, 0);
        if (!p->flags)
            clo_score(result, p);
    }
    accu_probe_capture(CPW_ID, p, offsetof(struct clo_packet, rows) + p->complete * sizeof *p->rows);
}

static int clo_tick_delta(uint32_t first, uint32_t last)
{
    return (last - first) & CLO_TICK_MASK;
}

static bool clo_clock_ok(const struct clo_row *row, uint32_t origin, bool load_clock)
{
    const struct cvs_row *const r = &row->sample;
    const struct clo_reference *const before = &row->clock[0], *const after = &row->clock[1];
    const unsigned width = before->close - before->open;
    if (before->value > CLO_TICK_MASK || after->value > CLO_TICK_MASK ||
        !width || width > 64 || width != after->close - after->open ||
        before->half_tap - before->open != 1 || after->half_tap - after->open != 1 ||
        (before->open - origin) % 3 != 2 || (after->open - origin) % 3 != 2 ||
        r->w.stamps[0] - before->close > 128 || after->open - r->w.after > 256 ||
        after->close - r->w.edge[0] >= CDS_QUIET_LIMIT)
        return false;

    /* The gate selects phase zero eight CPU clocks after the first tap.
       Both reference brackets begin at phase four. DPC ticks are three
       half CPU clocks, Count ticks are four. */
    const int advance = clo_tick_delta(before->value, after->value);
    if (!advance || 3 * advance != 4 * (int)(after->open - before->open))
        return false;
    if (!load_clock)
        return true;
    if (r->w.reads[1] > CLO_TICK_MASK)
        return false;

    /* Bracket the latch using the reference read's duration and the
       two half-clock positions inside a sampled DPC tick. */
    const int tick = 3 * clo_tick_delta(before->value, r->w.reads[1]);
    const int open = 4 * (int)(r->w.taps[0] - before->open);
    const int close = 4 * (int)(r->w.taps[1] - before->open) + 2;
    return tick - 2 <= close && tick + 4 * (int)width + 2 >= open;
}

static void clo_visit(struct clo_packet *p, unsigned cell, unsigned source, uint32_t entry,
                      bool load, bool dependent, bool store)
{
    struct clo_row *const row = &p->rows[p->complete++];
    struct cvs_row *const r = &row->sample;
    const unsigned phase = cell % CPW_PHASES;
    const uint32_t address = source == CGT_SOURCES ? CLO_CLOCK : cgt_source[source];
    const uint32_t values[] = {p->vi_live[0], CGT_DMEM_VALUE, p->mi_version, CLO_SHAM};
    volatile uint32_t *const target = cpw_sink(true);

    *row = (struct clo_row){.sample.cell = cell};
    *cgt_dmem = CGT_DMEM_VALUE;
    cvs_seed(r, target);
    CLO_LIVE = (struct clo_live){.w = {
        .entry = entry, .origin = p->origin, .phase = phase,
        .addr = {address, address, address, address},
        .expected = {CPW_VALUE, values[source], values[source], phase},
    }};
    cvs_measure(r, target);
    row->clock[0] = CLO_LIVE.clock[0];
    row->clock[1] = CLO_LIVE.clock[1];

    r->flags = cvs_inspect_state(r, p->origin, phase, store);
    const bool clock = source == CGT_SOURCES && load;
    if (!r->flags && !clo_clock_ok(row, p->origin, clock))
        r->flags |= BAD_ANCHOR;
    const uint32_t *const reads = r->w.reads;
    if (*cgt_dmem != CGT_DMEM_VALUE || r->beam[0] || r->beam[1] ||
        reads[0] != CPW_VALUE || (!clock && reads[1] != values[source]) ||
        reads[2] != (dependent ? reads[1] : values[source]) || reads[3] != phase)
        r->flags |= BAD_SAMPLE;
    p->flags |= r->flags;
}

static void __attribute__((noipa, optimize("Os"))) clo_run(struct accu_result *result, unsigned profile)
{
    struct clo_packet *const p = &CLO_PACKET;
    memset(p, 0, offsetof(struct clo_packet, rows));
    p->magic = CLO_MAGIC;
    p->version = 1;
    p->profile = profile;
    const bool stores = clo_store(p), reverse = clo_reverse(p);
    const unsigned lat_count = stores ? CLO_STORE_LAT_COUNT : CLO_LAT_COUNT;
    const unsigned arms = stores ? CLO_STORE_ARMS : CLO_READ_ARMS;
    const unsigned group_rows = CLO_SOURCES * arms * CPW_PHASES;
    const unsigned groups = lat_count + !stores;
    p->expected = groups * group_rows;
    p->stride = sizeof *p->rows;
    p->identity = *accu_boot_cart_identity();
    if (!accu_probe_claim_rdp_sp_video(result))
        return;

    C0_WRITE_STATUS(C0_STATUS() & ~INTERRUPT_MASK);
    const volatile uint32_t *const sink = cpw_sink(true) - CPW_GUARDS;
    for (unsigned i = 0; i < CVS_WORDS; ++i)
        p->saved_imem[i] = sink[i];
    p->saved_dmem = *cgt_dmem;
    cpw_pi_timing(p->original);
    accu_on_cleanup(clo_restore);
    accu_after_cleanup(clo_capture);
    if (!cgt_prepare_video(p->vi_live, &p->mi_version, &p->origin)) {
        p->flags = BAD_SETUP;
        return;
    }

    p->rom = CLO_FIRST_BODY;
    uint32_t caller[(CPW_COPY_OFF + CVS_COPY) / 4] __attribute__((aligned(16)));
    if (!accu_read_rom(caller, CLO_ROM, sizeof caller)) {
        p->flags = BAD_SETUP;
        return;
    }
    accu_install_code((void *)CPW_CODE, caller, sizeof caller);
    p->domain_set = true;

    /* The cached control uses LAT 0x40. Each cartridge copy starts at the
       same page offset. All code installs finish before the assembly gate. */
    for (unsigned visit = 0; visit < groups; ++visit) {
        const unsigned group = reverse ? groups - 1 - visit : visit;
        const bool cached = group == lat_count;
        const unsigned index = cached ? 0 : group;
        const unsigned lat = CGT_LAT_MIN + index;
        cgt_domain(lat, cds_dom1);
        cpw_pi_timing(p->active[index]);
        if (p->active[index][0] != lat ||
            memcmp(&p->active[index][1], &cds_dom1[1], 3 * sizeof(uint32_t)) ||
            memcmp(&p->active[index][4], &p->original[4], sizeof cds_dom1)) {
            p->flags |= BAD_SETUP;
            return;
        }

        for (unsigned i = 0; i < group_rows; i += CPW_PHASES) {
            const unsigned local = reverse ? group_rows - 1 - i : i;
            const unsigned shape = local / CPW_PHASES;
            const unsigned arm = shape % arms;
            const bool load = arm & 1, dependent = !stores && (arm & 2), store = stores && (arm & 2);
            const unsigned variant = 6 * (arm / CLO_PAIRS) + 4 * store + 2 * dependent + load;
            const uint32_t cart = p->rom + variant * CDS_PAGE;
            if (cached) {
                uint32_t body[CVS_COPY / 4] __attribute__((aligned(16)));
                if (!accu_read_rom(body, cart, sizeof body)) {
                    p->flags |= BAD_SETUP;
                    return;
                }
                accu_install_code((void *)(CPW_CODE + CPW_COPY_OFF), body, sizeof body);
            }
            const uint32_t entry = cached ? CPW_CODE + CPW_COPY_OFF : cart + 0xa0000000u;
            for (unsigned j = 0; j < CPW_PHASES; ++j)
                clo_visit(p, group * group_rows + (reverse ? local - j : local + j), shape / arms,
                          entry, load, dependent, store);
        }

        cpw_pi_timing(p->closed[index]);
        if (memcmp(p->active[index], p->closed[index], sizeof p->active[index]))
            p->flags |= BAD_RESTORE;
    }
    if (!quiet() || vi[0] || vi[9] || vi[10] != CVS_EMPTY)
        p->flags |= BAD_SETUP;
}
