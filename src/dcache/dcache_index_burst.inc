/* Run matched bursts through the original IWP1 CACHE and ordered LW PCs.
 * VR4300 User's Manual §4.9 explains deferred writes. The two observed CPU
 * spans separate issue from an ordered read without assuming a queue depth. */
enum {
    IWB_SCOPE = 5, IWB_MAGIC = 0x49574231, /* IWB1 */
    IWB_DENSE = 5, IWB_SHAPES = 9, IWB_PLACES = 3, IWB_GAPS = 2,
    IWB_CONTROLS = IWB_DENSE + IWB_SHAPES,
    IWB_ARMS = IWB_CONTROLS + IWB_SHAPES * IWB_PLACES * IWB_GAPS,
    IWB_CELLS = IWP_PHASES * IWB_ARMS, IWB_ROWS = IWP_VISITS * IWB_CELLS,
    IWB_NEAR = 0x4000, IWB_FAR = 0x80000, IWB_DIRTY = 0x99000000,
    IWB_LAUNCH_FLOOR_COUNT = 5120,
};

struct iwb_shape { uint8_t width, gap, invalid, place; bool gap_control; };
struct iwb_desc { uint32_t address, before, cached, tag; };
struct iwb_trial {
    struct iwp_trial timing;
    uint32_t width, gap, invalid, place, tags[IWB_LINES], hash[IWB_PLACES], first_words[2];
};
struct iwb_packet {
    uint32_t magic, version, stride, count, expected, flags, elapsed;
    uint32_t origin, reference, worker, issue, read, prime, ordered;
    uint32_t address[IWB_PLACES], lines;
    struct iwb_trial rows[IWB_ROWS];
};

static const unsigned iwb_displacement[IWB_PLACES] = {0, IWB_NEAR, IWB_FAR};
extern const struct iwp_code_patch iwb_patch[IWB_PATCHES];
extern const uint32_t iwb_prepare[], iwb_prepare_end[];
#define IWB_PACKET (*(struct iwb_packet *)ACCU_SCRATCH(probe_packet))
#define IWB_PLAN ((volatile struct iwb_desc *)UncachedAddr(ACCU_SCRATCH(dcache_index_burst_plan)))

ACCU_SCRATCH_CHECK(dcache_index_burst_plan, sizeof(struct iwb_desc) * IWB_LINES, 16);
ACCU_SCRATCH_BEFORE(dcache_index_sample, dcache_index_burst_plan);
_Static_assert(sizeof(struct iwb_desc) == 16 && sizeof(struct iwb_trial) == 224 &&
               offsetof(struct iwb_packet, rows) == 72 && sizeof(IWB_PACKET) <= ACCU_probe_packet_BYTES,
               "IWB1 packet layout");
_Static_assert(IWB_NEAR % CACHE_BYTES == 0 && IWB_FAR % CACHE_BYTES == 0 &&
               IWP_IN_PAGE + (IWB_LINES + 1) * LINE_BYTES < DCACHE_INDEX_RDRAM_PAGE_BYTES &&
               ACCU_dcache_scratch_OFFSET + IWB_FAR + IWP_IN_PAGE + (IWB_LINES + 1) * LINE_BYTES <
                   ACCU_PROBE_PACKET_OFFSET, "The three victim pages share cache indices and fit before the packet");

static struct iwb_shape iwb_shape(unsigned arm)
{
    if (arm < IWB_DENSE) {
        static const uint8_t width[] = {0, 0, 2, 4, 8};
        return (struct iwb_shape){.width = width[arm], .invalid = arm == 1};
    }
    if (arm < IWB_CONTROLS) {
        const unsigned shape = arm - IWB_DENSE;
        return (struct iwb_shape){.width = 2u << (shape / 3), .gap = 1u << (shape % 3),
                                  .invalid = true, .gap_control = true};
    }
    arm -= IWB_CONTROLS;
    const unsigned shape = arm / (IWB_PLACES * IWB_GAPS);
    return (struct iwb_shape){.width = 2u << (shape / 3), .gap = 1u << (shape % 3),
                              .invalid = arm % IWB_GAPS, .place = arm / IWB_GAPS % IWB_PLACES};
}

static bool iwb_dirty(struct iwb_shape s, unsigned index)
{
    return !s.gap_control && (index < s.width || index - s.width - s.gap < s.width);
}

static unsigned iwb_place(struct iwb_shape s, unsigned index)
{
    return index - s.width - s.gap < s.width ? s.place : 0;
}

static uint32_t iwb_old(unsigned place, int line, unsigned word)
{
    return iwp_word(line, word) | place << 16;
}

static uint32_t *iwb_target(unsigned place)
{
    return (void *)(accu_scratch + ACCU_dcache_scratch_OFFSET + IWP_IN_PAGE + iwb_displacement[place]);
}

static void iwb_stage(struct iwb_shape s)
{
    for (unsigned place = 0; place < IWB_PLACES; ++place) {
        uint32_t *const guard = iwb_target(place) - LINE_BYTES / sizeof(uint32_t);
        data_cache_hit_writeback_invalidate(guard, (IWB_LINES + 2) * LINE_BYTES);
        volatile uint32_t *const ram = UncachedAddr(guard);
        for (unsigned i = 0; i < IWB_LINES + 2; ++i)
            for (unsigned word = 0; word < 4; ++word)
                ram[4 * i + word] = iwb_old(place, (int)i - 1, word);
    }
    volatile struct iwb_desc *const plan = IWB_PLAN;
    for (unsigned i = 0; i < IWB_LINES; ++i) {
        const unsigned place = iwb_place(s, i);
        const bool empty = s.invalid && (!s.width || i - s.width < s.gap);
        const uint32_t before = iwb_old(place, i, 0);
        plan[i].address = empty ? 0 : (uintptr_t)iwb_target(place) + LINE_BYTES * i;
        plan[i].before = before;
        plan[i].cached = iwb_dirty(s, i) ? IWB_DIRTY | i : before;
    }
    __asm__ volatile("sync" ::: "memory");
}

static void iwb_backing(struct iwb_trial *row, struct iwb_shape s)
{
    for (unsigned place = 0; place < IWB_PLACES; ++place) {
        const volatile uint32_t *const ram = UncachedAddr(iwb_target(place) - LINE_BYTES / sizeof(uint32_t));
        uint32_t hash = 2166136261u;
        for (unsigned i = 0; i < IWB_LINES + 2; ++i)
            for (unsigned word = 0; word < 4; ++word) {
                const unsigned index = i - 1;
                const bool written = !word && iwb_dirty(s, index) && iwb_place(s, index) == place;
                const uint32_t value = ram[4 * i + word];
                const uint32_t want = written ? IWB_DIRTY | index : iwb_old(place, (int)i - 1, word);
                row->timing.backing += value != want;
                hash = (hash ^ value) * 16777619u;
                if (written && index == 0)
                    row->first_words[0] = value;
                if (written && index == s.width + s.gap)
                    row->first_words[1] = value;
            }
        row->hash[place] = hash;
    }
}

static bool iwb_install(void)
{
    const size_t bytes = (iwp_end - iwp_image) * sizeof(uint32_t);
    const size_t prepare = (iwb_prepare_end - iwb_prepare) * sizeof(uint32_t);
    if (IWP_CODE + bytes > IWB_PREP_CODE ||
        IWB_PREP_CODE + prepare > IWP_CODE + ACCU_refresh_field_code_BYTES)
        return false;
    uint32_t image[(IWB_PREP_CODE - IWP_CODE) / sizeof(uint32_t)];
    memcpy(image, iwp_image, bytes);
    for (unsigned i = 0; i < IWB_PATCHES; ++i)
        image[iwb_patch[i].word] = iwb_patch[i].instruction;
    accu_install_code((void *)IWP_CODE, image, bytes);
    accu_install_code((void *)IWB_PREP_CODE, iwb_prepare, prepare);
    return true;
}

static bool iwb_visit(struct accu_result *result, struct iwb_packet *p, unsigned visit, unsigned cell)
{
    const unsigned phase = cell / IWB_ARMS, arm = cell % IWB_ARMS;
    const struct iwb_shape s = iwb_shape(arm);
    struct iwb_trial *const row = &p->rows[p->count];
    struct iwp_trial *const r = &row->timing;
    *row = (struct iwb_trial){
        .timing = {.visit = visit, .phase = phase, .plan = arm,
                   .dirty = s.gap_control ? 0 : 2u * s.width, .target = p->address[0]},
        .width = s.width, .gap = s.gap, .invalid = s.invalid, .place = s.place,
    };
    iwb_stage(s);

    struct accu_refresh_edge edge;
    if (!accu_refresh_rising_window(result, false, &edge))
        return false;
    IWP_LIVE->origin = p->origin;
    IWP_LIVE->phase = phase;
    IWP_LIVE->ordered = 0xa0000000u | p->ordered;
    IWP_LIVE->ri = *iwp_ri;
    IWP_LIVE->busy = iwp_activity();
    IWP_LIVE->burst_launch_floor = edge.upper + IWB_LAUNCH_FLOOR_COUNT;
    ((iwp_worker *)IWP_CODE)(iwb_target(0), (const volatile uint32_t *)(0xa0000000u | p->prime),
                             (uintptr_t)IWB_PLAN, IWP_LIVE);
    if (!accu_refresh_resume(result))
        return false;

    r->edge[0] = edge.lower;
    r->edge[1] = edge.upper;
    r->ri_before = IWP_LIVE->ri;
    r->ri_after = *iwp_ri;
    r->busy = IWP_LIVE->busy;
    r->pre = IWP_LIVE->pre;
    r->post = IWP_LIVE->post;
    r->prime = IWP_LIVE->prime;
    r->value = IWP_LIVE->value;
    for (unsigned i = 0; i < sizeof r->stamp / sizeof *r->stamp; ++i)
        r->stamp[i] = IWP_LIVE->stamp[i];
    for (unsigned i = 0; i < IWB_LINES; ++i)
        row->tags[i] = IWB_PLAN[i].tag;
    iwb_backing(row, s);
    r->flags = iwp_check(r, p->origin, false);
    /* Match the bounded refresh pause after the layout-dependent
       preparation. The primer and six-phase gate follow this target. */
    if (r->stamp[2] - (edge.upper + IWB_LAUNCH_FLOOR_COUNT) > 80)
        r->flags |= IWP_CLOCK;
    p->flags |= r->flags;
    ++p->count;
    return true;
}

static void iwb_capture(struct accu_result *result)
{
    (void)result;
    struct iwb_packet *const p = &IWB_PACKET;
    p->elapsed = TICKS_READ() - p->elapsed;
    accu_probe_capture(IWP_ID, p, offsetof(struct iwb_packet, rows) + p->count * sizeof(*p->rows));
}

struct iwb_clocks { int issue[3], drain[3]; };

/* The qualification packets resolve the phase-specific CPU spans. The
 * idle gaps measure the invalid index cost independently. For split valid
 * arms the far region repeats the local result. Invalid gaps can move the
 * suffix even in idle arms, and wider dirty bursts can change issue time. */
static const struct iwb_clocks iwb_dense[] = {
    {{202, 202, 202}, {50, 51, 50}}, {{162, 162, 162}, {50, 50, 51}},
    {{218, 218, 218}, {54, 53, 53}}, {{251, 250, 250}, {54, 54, 53}},
    {{339, 338, 338}, {53, 53, 53}},
};
static const struct iwb_clocks iwb_split[IWB_SHAPES][2] = {
    {{{218, 218, 218}, {54, 53, 53}}, {{218, 218, 218}, {54, 53, 53}}},
    {{{218, 218, 218}, {54, 53, 53}}, {{218, 218, 218}, {54, 53, 53}}},
    {{{218, 218, 218}, {54, 53, 53}}, {{218, 218, 218}, {54, 53, 53}}},
    {{{241, 240, 240}, {53, 53, 54}}, {{251, 250, 251}, {54, 54, 53}}},
    {{{234, 234, 234}, {53, 53, 54}}, {{241, 240, 241}, {53, 53, 53}}},
    {{{234, 234, 234}, {53, 53, 54}}, {{234, 234, 234}, {53, 53, 54}}},
    {{{329, 328, 328}, {57, 57, 57}}, {{339, 338, 339}, {57, 57, 57}}},
    {{{319, 318, 318}, {67, 67, 67}}, {{329, 328, 329}, {67, 67, 67}}},
    {{{299, 298, 298}, {87, 87, 87}}, {{309, 308, 309}, {87, 87, 87}}},
};

static void iwb_time(struct accu_result *result, int issue, int drain, int want_issue, int want_drain)
{
    accu_timing_check(result, issue, want_issue, want_issue);
    accu_timing_check(result, drain, want_drain, want_drain);
}

static const struct iwp_trial *iwb_cell(const struct iwb_packet *p, unsigned visit, unsigned phase, unsigned arm)
{
    const unsigned cell = phase * IWB_ARMS + arm;
    return &p->rows[visit ? IWB_ROWS - 1 - cell : cell].timing;
}

static void iwb_score(struct accu_result *result, const struct iwb_packet *p)
{
    for (unsigned visit = 0; visit < IWP_VISITS; ++visit)
        for (unsigned phase = 0; phase < IWP_PHASES; ++phase) {
            const unsigned rp = phase % 3;
            const struct iwp_trial *const clean = iwb_cell(p, visit, phase, 0);
            for (unsigned arm = 0; arm < IWB_DENSE; ++arm) {
                const struct iwp_trial *const r = iwb_cell(p, visit, phase, arm);
                iwb_time(result, r->issue, r->drain, iwb_dense[arm].issue[rp], iwb_dense[arm].drain[rp]);
            }
            for (unsigned shape = 0; shape < IWB_SHAPES; ++shape) {
                const int gap_cost = -2 * (1 << (shape % 3));
                const struct iwp_trial *const idle_gap = iwb_cell(p, visit, phase, IWB_DENSE + shape);
                accu_timing_check(result, (int)idle_gap->issue - (int)clean->issue, gap_cost, gap_cost);
                const unsigned start = IWB_CONTROLS + shape * IWB_PLACES * IWB_GAPS;
                const struct iwp_trial *const local = iwb_cell(p, visit, phase, start);
                const unsigned dense = 2 + shape / 3;
                const struct iwp_trial *const contiguous = iwb_cell(p, visit, phase, dense);
                for (unsigned place = 0; place < IWB_PLACES; ++place) {
                    const struct iwb_clocks *const want = &iwb_split[shape][place == 1];
                    const unsigned arm = start + place * IWB_GAPS;
                    const struct iwp_trial *const r = iwb_cell(p, visit, phase, arm);
                    iwb_time(result, (int)r->issue - (int)contiguous->issue, (int)r->drain - (int)contiguous->drain,
                             want->issue[rp] - iwb_dense[dense].issue[rp], want->drain[rp] - iwb_dense[dense].drain[rp]);
                    if (place)
                        iwb_time(result, (int)r->issue - (int)local->issue, (int)r->drain - (int)local->drain,
                                 want->issue[rp] - iwb_split[shape][0].issue[rp],
                                 want->drain[rp] - iwb_split[shape][0].drain[rp]);
                    if (shape < 3) {
                        const struct iwp_trial *const invalid = iwb_cell(p, visit, phase, arm + 1);
                        const int exposure = (int)invalid->issue - (int)r->issue;
                        const int cadence = (int)idle_gap->issue - (int)clean->issue;
                        accu_timing_check(result, exposure - cadence, 0, 0);
                    }
                }
            }
        }
}

static void iwb_test(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    struct iwb_packet *const p = &IWB_PACKET;
    memset(p, 0, offsetof(struct iwb_packet, rows));
    p->magic = IWB_MAGIC;
    p->version = 1;
    p->stride = sizeof(*p->rows);
    p->expected = IWB_ROWS;
    p->elapsed = TICKS_READ();
    p->worker = IWP_CODE;
    p->issue = IWP_CODE + 4 * (iwp_issue - iwp_image);
    p->read = IWP_CODE + 4 * (iwp_read - iwp_image);
    p->prime = PhysicalAddr(accu_dcache_scratch) + IWP_PRIME;
    p->ordered = PhysicalAddr(accu_dcache_scratch) + IWP_ORDERED;
    p->lines = IWB_LINES;
    for (unsigned i = 0; i < IWB_PLACES; ++i)
        p->address[i] = PhysicalAddr(iwb_target(i));
    accu_after_cleanup(iwb_capture);

    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    saved_ai = (ai[3] & AI_ENABLED) != 0;
    accu_probe_save_video();
    accu_on_cleanup(iwp_restore);
    ai[2] = 0;
    if (!accu_probe_quiet_ntsc_video() || iwp_activity() || !iwb_install()) {
        p->flags = IWP_DEVICE;
        accu_exact(result, p->flags, 0);
        return;
    }
    p->reference = accu_rdp_entry_phase(&p->origin);
    if (!p->reference) {
        p->flags = IWP_CLOCK;
        accu_exact(result, p->flags, 0);
        return;
    }
    if (!accu_refresh_begin(result))
        return;
    uint32_t *const prime = (void *)(0x80000000u | p->prime);
    uint32_t *const ordered = (void *)(0x80000000u | p->ordered);
    data_cache_hit_writeback_invalidate(prime, sizeof *prime);
    data_cache_hit_writeback_invalidate(ordered, sizeof *ordered);
    *(volatile uint32_t *)UncachedAddr(prime) = IWP_PRIME_VALUE;
    *(volatile uint32_t *)UncachedAddr(ordered) = IWP_ORDERED_VALUE;

    for (unsigned visit = 0; visit < IWP_VISITS; ++visit)
        for (unsigned i = 0; i < IWB_CELLS; ++i)
            if (!iwb_visit(result, p, visit, visit ? IWB_CELLS - 1 - i : i))
                return;
    accu_exact(result, p->flags, 0);
    if (!p->flags)
        iwb_score(result, p);
}
