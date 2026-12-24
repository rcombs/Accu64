enum {
    VSD_ID = 2521, VSD_MAGIC = 0x56534431, /* VSD1 */
};
enum { VSD_CUTS = 3, VSD_GAPS = 5, VSD_DRAIN = 64 };
enum {
    VSD_FEEDS = 3, VSD_ARMS = VSD_CUTS + 2 * VSD_GAPS * VSD_FEEDS,
    VSD_NOPS = VSD_CUTS + 2 * VSD_FEEDS,
    VSD_ROWS = PASSES * VWT_PHASES * (VSD_ARMS + VSD_NOPS),
};
static const unsigned vsd_gaps[VSD_GAPS] = {0, 1, 2, 4, VSD_DRAIN};

struct vsd_row {
    uint32_t visit, phase, arm, writes, state, variant, flags, before, after;
    struct vwt_work work;
    uint32_t control, origin, sink[2];
};
struct vsd_packet {
    uint32_t magic, version, id, stride, expected, complete, flags, elapsed;
    uint32_t code, body, feed, issue, age, vi[14];
    struct vsd_row row[VSD_ROWS];
};
#define VSD_PACKET (*(struct vsd_packet *)ACCU_SCRATCH(probe_packet))
_Static_assert(offsetof(struct vsd_packet, row) == 108 && sizeof(struct vsd_row) == 152 &&
               sizeof VSD_PACKET <= ACCU_probe_packet_BYTES, "VSD1 trace placement");

extern const uint32_t vwt_warm_limit[], vwt_read_open[];
extern const uint32_t vsd_cut[], vsd_cut_end[], vsd_read[], vsd_read_end[];

static bool vsd_reads(unsigned variant)
{
    return variant >= VSD_CUTS && (variant - VSD_CUTS) % 2;
}

static bool vsd_install(unsigned variant, unsigned state, bool writes)
{
    uint32_t image[ACCU_cop1_zero_code_BYTES / 4];
    const unsigned stores = variant < VSD_CUTS ? 5 + variant : sizeof vwt_slots;
    const unsigned prefix = variant < VSD_CUTS ?
        vwt_body - vwt_image + vwt_slots[stores - 1] + 1 : vwt_read_open - vwt_image;
    const unsigned gap = variant >= VSD_CUTS ? vsd_gaps[(variant - VSD_CUTS) / 2] : 0;
    const bool read = vsd_reads(variant);
    const uint32_t *const tail = read ? vsd_read : vsd_cut;

    const unsigned tail_words = read ? vsd_read_end - tail : vsd_cut_end - tail;
    const unsigned bytes = (4 * (prefix + gap + tail_words) + 31) & ~31u;
    if (bytes > sizeof image)
        return false;
    memset(image, 0, bytes);
    memcpy(image, vwt_image, 4 * prefix);
    memcpy(image + prefix + gap, tail, 4 * tail_words);
    if (!writes)
        for (unsigned i = 0; i < stores; ++i)
            image[vwt_body - vwt_image + vwt_slots[i]] = 0;

    if (variant >= VSD_CUTS && state == VWT_REGISTER)
        image[vwt_feed - vwt_image] = 0;
    /* Extend the original sampler's I-cache fill to the copied return. */
    uint32_t *const limit = &image[vwt_warm_limit - vwt_image];
    *limit = (*limit & 0xffff0000u) | bytes;
    accu_install_code((void *)VWT_CODE, image, bytes);
    return true;
}

static unsigned vsd_half(const uint32_t *stamp)
{
    return stamp[1] - stamp[0] - 1;
}

static int32_t vsd_clocks(const struct vsd_row *row)
{
    const uint32_t *const c = row->work.stamp;
    return (int32_t)(2 * (c[3] - c[2]) + vsd_half(c + 3) - vsd_half(c));
}

static unsigned vsd_inspect_state(const struct vsd_row *r, bool full, uint32_t echo)
{
    const struct vwt_work *const w = &r->work;
    const uint32_t *const c = w->stamp;
    const uint32_t age = c[2] - w->ri[1];
    unsigned flags = 0;
    if ((!w->ri[0] && !w->ri[1]) || (w->ri[2] & 0x30000) != 0x30000 ||
        w->ri[1] - w->ri[0] > 128 || age < VWT_AGE || age > VWT_AGE + 96 || w->ri[2] != w->ri[5])
        flags |= VWT_BAD_RI;
    if (!vwt_tag(w->tag[0], r->state == VWT_CLEAN ? VWT_VICTIM : VWT_TARGET) ||
        !vwt_tag(w->tag[1], VWT_TARGET))
        flags |= VWT_BAD_TAG;
    if (((r->before | r->after) & MI_VI) || r->before != r->after)
        flags |= BAD_IRQ;
    if (w->loaded != VWT_VERTICAL || w->echo != echo)
        flags |= BAD_SAMPLE;

    for (unsigned i = 0; i < sizeof vwt_video / sizeof *vwt_video; ++i) {
        if (i == 4)
            continue;
        uint32_t expected = vwt_video[i];
        if ((i == 0 && (!full || !r->writes)) || (i == 1 && !r->writes))
            expected = i ? 0 : VWT_PREPARED;
        if (vi[i] != expected)
            flags |= BAD_SAMPLE;
    }
    return flags;
}

static void vsd_prepare(struct vsd_row *r)
{
    vi[0] = VWT_PREPARED;
    vi[1] = 0;
    ack_vi();
    r->before = *pending;
    vwt_seed(VWT_TARGET, VWT_VERTICAL);
    vwt_seed(VWT_VICTIM, VWT_GUARD);
    vwt_seed(VWT_SINK, VWT_GUARD);
    VWT_LIVE = (struct vwt_work){.phase = r->phase, .state = r->state};
}

static void vsd_readback(struct vsd_row *r)
{
    r->work = VWT_LIVE;
    r->after = *pending;
    r->control = vi[0];
    r->origin = vi[1];
}

static unsigned vsd_guard_lines(struct vsd_row *r, bool cached)
{
    static const uint32_t target[] = {VWT_VERTICAL, VWT_GUARD ^ 1, VWT_GUARD ^ 2, VWT_GUARD ^ 3};
    static const uint32_t guards[] = {VWT_GUARD, VWT_GUARD ^ 1, VWT_GUARD ^ 2, VWT_GUARD ^ 3};
    static const uint32_t marked[] = {VWT_MARK0, VWT_MARK1, VWT_GUARD ^ 2, VWT_GUARD ^ 3};

    data_cache_hit_writeback_invalidate((void *)VWT_SINK, 16);
    const volatile uint32_t *const sink = UncachedAddr((void *)VWT_SINK);
    r->sink[0] = sink[0];
    r->sink[1] = sink[1];
    return !vwt_check_line(VWT_TARGET, target) || !vwt_check_line(VWT_VICTIM, guards) ||
           !vwt_check_line(VWT_SINK, cached ? marked : guards) ? BAD_SAMPLE : 0;
}

static void vsd_visit(struct vsd_row *r)
{
    const bool full = r->variant >= VSD_CUTS;
    vsd_prepare(r);
    ((void (*)(struct vwt_work *))VWT_CODE)(&VWT_LIVE);
    vsd_readback(r);
    r->flags = vsd_inspect_state(r, full, r->control);
    r->flags |= vsd_guard_lines(r, full);
    const uint32_t *const c = r->work.stamp;
    if (vsd_half(c) > 1 || vsd_half(c + 3) > 1 || c[2] - c[0] != 4 || c[5] - c[3] != 3 ||
        (2 * (c[2] % 3) + vsd_half(c)) % 6 != r->phase || c[3] - c[2] > 1024)
        r->flags |= BAD_SAMPLE;
}

static bool vsd_match(const struct vsd_row *const rows[], unsigned count)
{
    uint32_t lo = 0, hi = UINT32_MAX;
    for (unsigned i = 0; i < count; ++i) {
        const struct vwt_work *const w = &rows[i]->work;
        if (rows[i]->phase != rows[0]->phase || w->ri[2] != rows[0]->work.ri[2])
            return false;
        const uint32_t a = w->stamp[2] - w->ri[1], b = w->stamp[2] - w->ri[0];
        if (a > lo)
            lo = a;

        if (b < hi)
            hi = b;
    }
    return lo <= hi;
}

typedef const struct vsd_row *vsd_visit_cells[VWT_PHASES][VWT_MODES][VSD_ARMS];

static int vsd_phase_origin(const vsd_visit_cells cells)
{
    /* A NOP train has a single 26-clock return in each three-phase
       cycle. Use this independent read to resolve the bus phase even
       if a preceding test changed the raw Count epoch. */
    int origin = -1;
    for (unsigned phase = 0; phase < VWT_PHASES / 2; ++phase) {
        const struct vsd_row *const a = cells[phase][0][VSD_CUTS];
        const struct vsd_row *const b = cells[phase][0][VSD_CUTS + VSD_FEEDS];
        const struct vsd_row *const c = cells[phase + 3][0][VSD_CUTS];
        const struct vsd_row *const d = cells[phase + 3][0][VSD_CUTS + VSD_FEEDS];
        const int32_t cycles = vsd_clocks(b) - vsd_clocks(a);
        if (cycles != vsd_clocks(d) - vsd_clocks(c) || (cycles != 25 && cycles != 26))
            return -1;

        if (cycles == 26) {
            if (origin >= 0)
                return -1;
            origin = (int)phase;
        }
    }
    return origin;
}

static void vsd_exact_clocks(struct accu_result *result, int32_t clocks, int32_t expected)
{
    accu_timing_check(result, clocks, expected, expected);
}

static void vsd_score_cut(struct accu_result *result, struct vsd_packet *p,
                          const struct vsd_row *const cells[VWT_MODES][VSD_ARMS], unsigned phase)
{
    static const uint8_t excess[3][VSD_CUTS] = {{0, 1, 10}, {0, 2, 10}, {0, 1, 9}};
    int32_t previous = 0;
    for (unsigned cut = 0; cut < VSD_CUTS; ++cut) {
        const struct vsd_row *const nop = cells[0][cut], *const stores = cells[1][cut];
        const struct vsd_row *const group[] = {nop, stores, cells[0][cut ? cut - 1 : 0],
                                              cells[1][cut ? cut - 1 : 0]};

        if (!vsd_match(group, cut ? 4 : 2))
            p->flags |= BAD_FIT;
        const int32_t scaffold = vwt_slots[4 + cut] + 2;
        const int32_t difference = vsd_clocks(stores) - vsd_clocks(nop);
        vsd_exact_clocks(result, vsd_clocks(nop), scaffold);
        vsd_exact_clocks(result, difference, excess[phase][cut]);
        vsd_exact_clocks(result, difference - previous, excess[phase][cut] - (cut ? excess[phase][cut - 1] : 0));
        previous = difference;
    }
}

/* Space the requests apart to allow outstanding work to drain. Compare the
 * remaining cost at each spacing to locate where that work stops affecting the
 * next request. */
static void vsd_score_drains(struct accu_result *result, struct vsd_packet *p,
                             const struct vsd_row *const cells[VWT_MODES][VSD_ARMS], unsigned phase)
{
    static const uint8_t issue_zero[VWT_MODES][2][3] = {
        {{56, 56, 56}, {97, 97, 96}}, {{96, 96, 95}, {146, 147, 146}},
    };
    static const uint8_t drained[2][3] = {{25, 25, 25}, {26, 25, 25}};
    for (unsigned writes = 0; writes < VWT_MODES; ++writes)
        for (unsigned state = 0; state < VSD_FEEDS; ++state) {
            const bool clean = state == VWT_CLEAN;
            for (unsigned gap = 0; gap < (writes ? VSD_GAPS : 1); ++gap) {
                const unsigned arm = VSD_CUTS + 2 * gap * VSD_FEEDS + state;
                const struct vsd_row *const issue = cells[writes][arm], *const full = cells[writes][arm + VSD_FEEDS];
                const struct vsd_row *const pair[] = {issue, full};
                const int32_t cycles = vsd_clocks(issue);
                const uint32_t read_open = full->work.stamp[6] - full->work.stamp[2];
                if (!vsd_match(pair, 2) || read_open != (cycles + vsd_half(full->work.stamp)) / 2u) {
                    p->flags |= BAD_FIT;
                    continue;
                }
                const int32_t expected_issue = issue_zero[writes][clean][phase] + vsd_gaps[gap];
                const int32_t expected_read = !writes ? 25 + (!clean && phase == 1) :
                    vsd_gaps[gap] == VSD_DRAIN ? drained[clean][phase] :
                    (clean ? 52 : 62) - (int32_t)vsd_gaps[gap];
                vsd_exact_clocks(result, cycles, expected_issue);
                vsd_exact_clocks(result, vsd_clocks(full) - cycles, expected_read);
                vsd_exact_clocks(result, vsd_clocks(full), expected_issue + expected_read);
            }
        }
}

static void vsd_score(struct accu_result *result, struct vsd_packet *p)
{
    vsd_visit_cells cells[PASSES] = {0};
    for (unsigned i = 0; i < p->complete; ++i) {
        const struct vsd_row *const r = &p->row[i];
        cells[r->visit][r->phase][r->writes][r->arm] = r;
    }
    accu_exact(result, 0, 0);
    for (unsigned visit = 0; visit < PASSES; ++visit) {
        const int origin = vsd_phase_origin(cells[visit]);

        if (origin < 0) {
            p->flags |= BAD_FIT;
            continue;
        }
        for (unsigned phase = 0; phase < VWT_PHASES; ++phase) {
            const unsigned bus_phase = (phase + 4 - (unsigned)origin) % 3;
            vsd_score_cut(result, p, cells[visit][phase], bus_phase);
            vsd_score_drains(result, p, cells[visit][phase], bus_phase);
        }
    }

    if (p->flags)
        accu_exact(result, p->flags, 0);
}

static void vsd_capture(struct accu_result *result)
{
    struct vsd_packet *const p = &VSD_PACKET;
    p->elapsed = TICKS_READ() - p->elapsed;
    if (result->kind != ACCU_FAULT) {
        if (p->complete != p->expected)
            accu_exact(result, p->complete, p->expected);
        else if (p->flags)
            accu_exact(result, p->flags, 0);
        else
            vsd_score(result, p);
    }

    const size_t bytes = offsetof(struct vsd_packet, row) + p->complete * sizeof(struct vsd_row);
    data_cache_hit_writeback(p, bytes);
    accu_probe_capture(p->id, p, bytes);
}

static void vsd_run(struct accu_result *result, unsigned id)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    struct vsd_packet *const p = &VSD_PACKET;
    memset(p, 0, offsetof(struct vsd_packet, row));
    p->magic = VSD_MAGIC;
    p->version = 2;
    p->id = id;
    p->stride = sizeof(struct vsd_row);
    p->expected = VSD_ROWS;
    p->elapsed = TICKS_READ();
    p->code = VWT_CODE;
    p->body = VWT_CODE + 4 * (vwt_body - vwt_image);
    p->feed = VWT_CODE + 4 * (vwt_feed - vwt_image);
    p->issue = VWT_CODE + 4 * (vwt_read_open - vwt_image);
    p->age = VWT_AGE;
    accu_after_cleanup(vsd_capture);

    if (!quiet() || !(*vrc_refresh & VRC_REFRESH_ENABLE)) {
        p->flags = BAD_SETUP;
        return;
    }
    if (!vwt_start_video(p->vi)) {
        p->flags = BAD_SETUP;
        return;
    }
    for (unsigned visit = 0; visit < PASSES; ++visit)
        for (unsigned i = 0; i < VSD_NOPS + VSD_ARMS; ++i) {
            const unsigned cell = visit ? VSD_NOPS + VSD_ARMS - 1 - i : i;
            const unsigned writes = cell >= VSD_NOPS, arm = cell - writes * VSD_NOPS;
            const unsigned variant = arm < VSD_CUTS ? arm : VSD_CUTS + (arm - VSD_CUTS) / VSD_FEEDS;
            const unsigned state = arm < VSD_CUTS ? VWT_REGISTER : (arm - VSD_CUTS) % VSD_FEEDS;
            if (!vsd_install(variant, state, writes)) {
                p->flags |= BAD_SETUP;
                return;
            }
            for (unsigned j = 0; j < VWT_PHASES; ++j) {
                const unsigned phase = visit ? VWT_PHASES - 1 - j : j;
                struct vsd_row *const r = &p->row[p->complete++];
                *r = (struct vsd_row){.visit = visit, .phase = phase, .arm = arm,
                    .writes = writes, .state = state, .variant = variant};
                vsd_visit(r);
                p->flags |= r->flags;
            }
        }

    if (!quiet())
        p->flags |= BAD_SETUP;
}
