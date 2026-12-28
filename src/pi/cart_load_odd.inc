enum {
    CLO_FORWARD = 0x0c, CLO_REVERSE, CLO_STORE_FORWARD, CLO_STORE_REVERSE,
    CLO_EDGE_FORWARD, CLO_EDGE_REVERSE,
    CLO_MAGIC = 0x434c4f31, /* CLO1 */
    CLO_LAT_COUNT = 4, CLO_STORE_LAT_COUNT = 2, CLO_SOURCES = CGT_SOURCES + 1,
    CLO_PAIRS = 4, CLO_READ_ARMS = 2 * CLO_PAIRS, CLO_STORE_ARMS = 3 * CLO_PAIRS,
    CLO_STREAM = 0, CLO_SLOT, CLO_BEFORE_JR, CLO_BEFORE_GAP, CLO_RESUMED, CLO_EDGE_FORMS,
    CLO_EDGE_ARMS = 2 * CLO_EDGE_FORMS, CLO_EDGE_CACHED_ARMS = 2 * CLO_RESUMED,
    CLO_ROWS = (CLO_LAT_COUNT * CLO_EDGE_ARMS + CLO_EDGE_CACHED_ARMS) * CLO_SOURCES * CPW_PHASES,
    CLO_CLOCK = 0xa4100010u, CLO_TICK_MASK = 0xffffff, CLO_SHAM = 0x4b6d8971,
    CLO_ROM = ACCU_CART_PAYLOAD_BASE + ACCU_CLO_ROM_OFFSET,
    CLO_FIRST_BODY = CLO_ROM + CPW_COPY_OFF,
    CLO_EDGE_RUNNER = CLO_FIRST_BODY + CLO_BASE_PAGES * CDS_PAGE,
    CLO_EDGE_BODY = CLO_EDGE_RUNNER + CLO_EDGE_ROM_OFF,
};

struct clo_reference {
    uint32_t open, value, close, half_tap;
};
struct clo_live {
    struct cvs_work w;
    struct clo_reference clock[2];
    uint32_t redirect, hot_pad;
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
               offsetof(struct clo_live, redirect) == CLO_REDIRECT &&
               offsetof(struct clo_live, hot_pad) == CLO_HOT_PAD &&
               sizeof CLO_LIVE <= ACCU_cop1_zero_live_BYTES &&
               offsetof(struct clo_packet, rows) == 444 && sizeof(struct clo_row) == 220 &&
               sizeof CLO_PACKET <= ACCU_probe_packet_BYTES, "CLO1 reference and packet layout");

_Static_assert(CLO_ROM % CDS_PAGE == 0 && CPW_COPY_OFF % CDS_PAGE == 0 &&
               CLO_EDGE_ROM_OFF % CDS_PAGE == 0 && CLO_EDGE_COPY_OFF % 32 == 0 &&
               CLO_EDGE_COPY_OFF + CVS_COPY <= ACCU_cop1_zero_code_BYTES, "CLO1 ROM and scratch alignment");

static bool clo_reverse(const struct clo_packet *p)
{
    return p->profile == CLO_REVERSE || p->profile == CLO_STORE_REVERSE ||
           p->profile == CLO_EDGE_REVERSE;
}

static bool clo_store(const struct clo_packet *p)
{
    return p->profile == CLO_STORE_FORWARD || p->profile == CLO_STORE_REVERSE;
}

static bool clo_edge(const struct clo_packet *p)
{
    return p->profile == CLO_EDGE_FORWARD || p->profile == CLO_EDGE_REVERSE;
}

static unsigned clo_arms(const struct clo_packet *p, bool cached)
{
    if (clo_edge(p))
        return cached ? CLO_EDGE_CACHED_ARMS : CLO_EDGE_ARMS;
    return clo_store(p) ? CLO_STORE_ARMS : CLO_READ_ARMS;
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

static const uint16_t clo_cart_sham[2][3] = {{2594, 2593, 2595}, {2595, 2597, 2596}};
static const uint8_t clo_hot_load[4][3] = {{21, 22, 21}, {27, 28, 27}, {11, 11, 10}, {21, 22, 21}};
static const uint8_t clo_hot_clock[2][3] = {{5, 6, 4}, {8, 6, 7}};
static const int8_t clo_clock_phase[2][3] = {{0, -2, 2}, {0, 4, 2}};

static int clo_projection(const struct clo_row *row)
{
    const struct cvs_work *const w = &row->sample.w;
    const struct clo_reference *const before = &row->clock[0];
    const int half = w->stamps[1] - w->stamps[0] - 1;
    const int tick = (w->reads[1] - before->value) & CLO_TICK_MASK;
    return 3 * tick - 4 * (int)(w->stamps[2] - before->open) - 2 * half;
}

/* Keep the post-run scorer outside the page-heavy cartridge overlay. */
static void __attribute__((noipa, optimize("Os"), section(".accu64_scope_score.text")))
clo_score(struct accu_result *result, struct clo_packet *p)
{
    /* Provisional from the matched CTP1 and original-console CLO1 runs.
       The fetch cadence repeats every two LAT codes. The cached control
       rolls the issue phase by one CPU clock when moving the LW. */
    static const uint8_t cart_load[] = {21, 27, 9, 21};
    static const uint8_t store_cost[2][4][3] = {
        {{6, 3, 3}, {9, 3, 3}, {9, 6, 3}, {6, 3, 3}},
        {{3, 3, 6}, {9, 3, 6}, {9, 6, 6}, {3, 3, 6}},
    };
    /* These are observable projections from the common reference tap,
       in half CPU clocks. The sample aperture still covers the common
       request-to-reference latency and a sampled DPC tick. */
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

        const int sham = cached ? 15 : clo_cart_sham[odd][phase] + 36 * (int)(lat / 2);
        const int load_cost = cached ? clo_hot_load[source][(phase + gap) % 3] : cart_load[source] + 3 * (int)odd;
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
            const int expected = cached ? clo_hot_clock[gap][phase] :
                2153 + 3 * (int)odd + 30 * (int)(lat / 2) + clo_clock_phase[odd][phase] +
                (432 + 6 * (int)(lat / 2)) * (int)gap + (stores && extra ? clock_store[odd][gap] : 0);
            accu_timing_check(result, clo_projection(row), expected, expected);
        }
    }
}

static void __attribute__((noipa, optimize("Os"), section(".accu64_scope_score.text")))
clo_score_edge(struct accu_result *result, struct clo_packet *p)
{
    /* Original-console reciprocal scopes. Moving one instruction from
       cartridge to the cached pad removes 215 clocks at LAT 0x40/41.
       Each LAT pair adds three clocks per cartridge instruction. */
    static const uint8_t cart_words[] = {12, 4, 6, 7, 6};
    static const uint8_t external[2][CLO_EDGE_FORMS] = {{21, 22, 21, 21, 21}, {24, 21, 23, 24, 23}};
    static const uint8_t mi_cycles[2][CLO_EDGE_FORMS] = {{9, 11, 10, 9, 10}, {12, 10, 12, 12, 12}};
    const unsigned group = CLO_SOURCES * CLO_EDGE_ARMS * CPW_PHASES;
    for (unsigned i = 0; i < p->expected; ++i) {
        const struct clo_row *const row = &p->rows[i];
        const struct cvs_row *const r = &row->sample;
        const unsigned lat = r->cell / group, odd = lat & 1, phase = r->cell % CPW_PHASES % 3;
        const bool cached = lat == CLO_LAT_COUNT;
        const unsigned arms = cached ? CLO_EDGE_CACHED_ARMS : CLO_EDGE_ARMS;
        const unsigned shape = (r->cell % group) / CPW_PHASES;
        const unsigned source = shape / arms, arm = shape % arms, form = arm / 2;
        const bool load = arm & 1;

        const int count = cart_words[form];
        const int sham = cached ? 15 : clo_cart_sham[odd][phase] - 215 * (12 - count) + 3 * (int)(lat / 2) * count;
        int cost = external[odd][form] + 6 * (source == CGT_DMEM);
        if (source == CGT_MI)
            cost = mi_cycles[odd][form];
        if (cached)
            cost = clo_hot_load[source][phase];
        const int total = sham + load * cost;
        accu_timing_check(result, r->clocks, total, total);

        const struct cvs_work *const w = &r->w;
        if (form != CLO_STREAM) {
            /* The pad's first Count and the outer closing triplet have
               no intervening memory access. Recover its Count span
               using the half at the first closing stamp. */
            const unsigned half = w->stamps[4] - w->stamps[3] - 1;
            const unsigned tail = (12 - count + 1 - half) / 2;
            accu_timing_check(result, w->stamps[3] - w->taps[1], tail, tail);
        }
        if (load) {
            const struct cvs_row *const control = &clo_row(p, r->cell - CPW_PHASES)->sample;
            accu_timing_check(result, (int)r->clocks - (int)control->clocks, cost, cost);
            const unsigned entry = control->w.taps[0] - control->w.stamps[2];
            accu_timing_check(result, w->taps[0] - w->stamps[2], entry, entry);
        }
        if (load && source == CGT_SOURCES) {
            int projection = 2153 + 3 * (int)odd + 30 * (int)(lat / 2) + clo_clock_phase[odd][phase];
            if (form == CLO_SLOT)
                projection -= 429 + 3 * (int)odd + 6 * (int)(lat / 2);
            if (cached)
                projection = clo_hot_clock[0][phase];
            accu_timing_check(result, clo_projection(row), projection, projection);
        }
    }
}

static void __attribute__((optimize("Os"), section(".accu64_scope_score.text")))
clo_capture(struct accu_result *result)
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
    const unsigned cart_arms = clo_arms(p, false);
    const unsigned cached_start = (clo_store(p) ? CLO_STORE_LAT_COUNT : CLO_LAT_COUNT) *
                                  CLO_SOURCES * cart_arms * CPW_PHASES;
    if (!p->flags)
        for (unsigned group = 0; group < p->expected;) {
            const unsigned arms = clo_arms(p, group >= cached_start);
            for (unsigned phase = 0; phase < CPW_PHASES; ++phase)
                if (!clo_aperture(p, group + phase, arms))
                    p->flags |= BAD_FIT;
            group += arms * CPW_PHASES;
        }
    if (result->kind != ACCU_FAULT) {
        accu_exact(result, p->flags, 0);
        if (!p->flags) {
            if (clo_edge(p))
                clo_score_edge(result, p);
            else
                clo_score(result, p);
        }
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

/* C prepares and validates the visit outside the warmed assembly path.
   Keep this code resident so the overlay has room for its PI pages. */
static void __attribute__((noipa, optimize("Os"), section(".accu64_scope_score.text")))
clo_visit(struct clo_packet *p, unsigned cell, unsigned source, uint32_t entry,
          bool load, bool dependent, bool store, unsigned form)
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
    if (form != CLO_STREAM) {
        const unsigned pad = form == CLO_RESUMED ? CLO_BEFORE_JR : form;
        CLO_LIVE.hot_pad = CPW_CODE + CLO_PAD_OFFSET + (pad - CLO_SLOT) * CLO_PAD_STRIDE;
        CLO_LIVE.redirect = form == CLO_RESUMED ? entry + CLO_RESUME_OFFSET : CLO_LIVE.hot_pad;
    }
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
    const bool edges = clo_edge(p);
    const unsigned cart_rows = CLO_SOURCES * clo_arms(p, false) * CPW_PHASES;
    const unsigned groups = lat_count + !stores;
    p->expected = lat_count * cart_rows + !stores * CLO_SOURCES * clo_arms(p, true) * CPW_PHASES;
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
    uint32_t caller[CLO_EDGE_COPY_OFF / 4] __attribute__((aligned(16)));
    if (!accu_read_rom(caller, CLO_ROM, CPW_COPY_OFF + CVS_COPY)) {
        p->flags = BAD_SETUP;
        return;
    }
    accu_install_code((void *)CPW_CODE, caller, CPW_COPY_OFF + CVS_COPY);
    bool edge_runner = false;
    p->domain_set = true;

    /* The cached control uses LAT 0x40. Each cartridge copy starts at the
       same page offset. All code installs finish before the assembly gate. */
    for (unsigned visit = 0; visit < groups; ++visit) {
        const unsigned group = reverse ? groups - 1 - visit : visit;
        const bool cached = group == lat_count;
        const unsigned arms = clo_arms(p, cached);
        const unsigned group_rows = CLO_SOURCES * arms * CPW_PHASES;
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
            const bool load = arm & 1, dependent = !edges && !stores && (arm & 2), store = stores && (arm & 2);
            const unsigned form = edges ? arm / 2 : CLO_STREAM;
            const bool use_edge_runner = form != CLO_STREAM;
            const unsigned body_offset = use_edge_runner ? CLO_EDGE_COPY_OFF : CPW_COPY_OFF;
            if (use_edge_runner != edge_runner) {
                const uint32_t image = use_edge_runner ? CLO_EDGE_RUNNER : CLO_ROM;
                if (!accu_read_rom(caller, image, body_offset)) {
                    p->flags |= BAD_SETUP;
                    return;
                }
                accu_install_code((void *)CPW_CODE, caller, body_offset);
                edge_runner = use_edge_runner;
            }
            const unsigned variant = 6 * (arm / CLO_PAIRS) + 4 * store + 2 * dependent + load;
            const uint32_t cart = use_edge_runner ? CLO_EDGE_BODY + (arm - 2) * CDS_PAGE :
                                  p->rom + variant * CDS_PAGE;
            if (cached) {
                uint32_t body[CVS_COPY / 4] __attribute__((aligned(16)));
                if (!accu_read_rom(body, cart, sizeof body)) {
                    p->flags |= BAD_SETUP;
                    return;
                }
                accu_install_code((void *)(CPW_CODE + body_offset), body, sizeof body);
            }
            const uint32_t entry = cached ? CPW_CODE + body_offset : cart + 0xa0000000u;
            for (unsigned j = 0; j < CPW_PHASES; ++j)
                clo_visit(p, group * cart_rows + (reverse ? local - j : local + j), shape / arms,
                          entry, load, dependent, store, form);
        }

        cpw_pi_timing(p->closed[index]);
        if (memcmp(p->active[index], p->closed[index], sizeof p->active[index]))
            p->flags |= BAD_RESTORE;
    }
    if (!quiet() || vi[0] || vi[9] || vi[10] != CVS_EMPTY)
        p->flags |= BAD_SETUP;
}
