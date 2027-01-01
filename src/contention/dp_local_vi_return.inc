/* DVC1 measures one CPU register reply during DLP1's local offers.
   The CPU runs the same cached load and dependent use in every case. */
enum {
    DVC_ID = 4139, DVC_MAGIC = 0x44564331, /* DVC1 */
    DVC_LIMIT = 1950, DVC_VI_TAG = 0x155,
    DVC_LAST_OPEN = 211 + RCS_LATE_PAD + 2,
    DVC_REPLY = 256,
};
enum { DVC_NOP, DVC_VI, DVC_MI, DVC_PROBES };
enum {
    DVC_PARKED, DVC_SHAM10, DVC_SHAM11, DVC_SP20_10, DVC_SP20_11,
    DVC_SP24_10, DVC_SP24_11, DVC_SP14_10, DVC_SP14_11, DVC_SP20, DVC_SP24, DVC_ROUTES,
};
static const struct dlp_key dvc_routes[] = {
    [DVC_PARKED] = {.sp_slot = 20},
    [DVC_SHAM10] = {.words = 10, .sp_slot = 20},
    [DVC_SHAM11] = {.words = 11, .sp_slot = 20},
    [DVC_SP20_10] = {.words = 10, .sp = 1, .sp_slot = 20},
    [DVC_SP20_11] = {.words = 11, .sp = 1, .sp_slot = 20},
    [DVC_SP24_10] = {.words = 10, .sp = 1, .sp_slot = 24},
    [DVC_SP24_11] = {.words = 11, .sp = 1, .sp_slot = 24},
    [DVC_SP14_10] = {.words = 10, .sp = 1, .sp_slot = 14},
    [DVC_SP14_11] = {.words = 11, .sp = 1, .sp_slot = 14},
    [DVC_SP20] = {.sp = 1, .sp_slot = 20},
    [DVC_SP24] = {.sp = 1, .sp_slot = 24},
};
static const uintptr_t dvc_ports[] = {0, 0xa440000cu, 0xa4300004u};
struct dvc_row {
    struct dlp_row base;
    uint16_t opening;
    uint8_t probe, route;
};
struct dvc_packet {
    uint32_t magic, version, stride, profile, count, flags, origin, reference, elapsed;
    uint32_t source, list, release_pc, end_pc, cpu_pc, vi_tag, mi_version;
    struct dvc_row rows[DVC_LIMIT];
};
#define DVC_PACKET (*(struct dvc_packet *)ACCU_SCRATCH(probe_packet))
_Static_assert(sizeof(struct dvc_row) == 124 && sizeof DVC_PACKET <= ACCU_probe_packet_BYTES,
               "DVC1 packet and scratch placement");

extern const uint32_t rcs_cpu_warm_end[], rcs_cpu_runway_select[], rcs_cpu_late[], rcs_cpu_late_end[];

static size_t dvc_image(uint32_t *image, size_t words)
{
    const size_t common = rcs_cpu_end - rcs_cpu;
    const size_t late = rcs_cpu_late_end - rcs_cpu_late;
    if (common + late > words)
        return 0;

    memcpy(image, rcs_cpu, common * 4);
    memcpy(image + common, rcs_cpu_late, late * 4);
    const unsigned warm = rcs_cpu_warm_end - rcs_cpu;
    image[warm] = (image[warm] & 0xffff0000u) | (common + late) * 4;
    const unsigned select = rcs_cpu_runway_select - rcs_cpu;
    image[select] = 0x10000000u | ((common - select - 1) & 0xffffu);
    image[select + 1] = 0;
    return common + late;
}

static bool dvc_install(void)
{
    uint32_t image[ACCU_rcs_cpu_BYTES / 4];
    const size_t words = dvc_image(image, sizeof image / sizeof *image);
    if (!words)
        return false;
    accu_install_code((void *)RCS_CPU, image, words * 4);
    return true;
}

static unsigned dvc_opening(const struct rcs_clock *c)
{
    return 2 * (c->access[2] - c->release[2]) + (c->access[1] - c->access[0]) -
           (c->release[1] - c->release[0]);
}

static bool dvc_visit(struct dvc_packet *p, struct dlp_patch *prior, unsigned route, unsigned opening,
                      unsigned probe, unsigned tap, unsigned slot)
{
    if (p->count >= DVC_LIMIT || opening > DVC_LAST_OPEN || DVC_LAST_OPEN - opening > RCS_PAD) {
        p->flags |= SETUP;
        return false;
    }
    struct dvc_row *const r = &p->rows[p->count++];
    *r = (struct dvc_row){.base.key = dvc_routes[route], .opening = opening, .probe = probe, .route = route};
    r->base.key.tap = tap;
    r->base.key.slot = slot;
    dlp_sample(prior, &r->base, p->origin, DVC_LAST_OPEN - opening, dvc_ports[probe], 176);

    if (vi[3] != p->vi_tag)
        r->base.flags |= PAYLOAD;
    p->flags |= r->base.flags;
    return !(r->base.flags & SETUP);
}

/* First observed CPU issue in each distinct VI-return window. These
   constants describe sampled replies, independently of CURRENT. */
static const uint8_t dvc_sp_first[] = {
    [DVC_SP20_10] = 189, [DVC_SP20_11] = 189,
    [DVC_SP24_10] = 195, [DVC_SP24_11] = 195,
    [DVC_SP14_10] = 180, [DVC_SP14_11] = 180,
    [DVC_SP20] = 189, [DVC_SP24] = 195,
};
static const uint8_t dvc_dp_first[DVC_ROUTES] = {
    [DVC_SHAM10] = 198, [DVC_SHAM11] = 198,
    [DVC_SP20_10] = 207, [DVC_SP20_11] = 207,
    [DVC_SP24_10] = 213, [DVC_SP24_11] = 213,
    [DVC_SP14_10] = 198, [DVC_SP14_11] = 198,
};

static unsigned dvc_window(unsigned opening, unsigned first)
{
    static const uint8_t extra[] = {3, 3, 3, 3, 4, 4, 3, 1, 1};
    const unsigned offset = opening - first;
    return first && offset < sizeof extra ? extra[offset] : 0;
}

static unsigned dvc_grade_reply(const struct dvc_packet *p, const struct dvc_row *r)
{
    static const uint8_t vi_clocks[] = {27, 28, 27}, mi_clocks[] = {17, 17, 16};
    const uint32_t values[] = {0, p->vi_tag, p->mi_version};
    const struct rcs_clock *const c = &r->base.clock;
    const unsigned opening = dvc_opening(c);
    const unsigned phase = opening % 3;
    const unsigned route = r->route;
    uint32_t cycles;
    if (opening != r->opening || !accu_count_phase_cycles(c->access, &cycles))
        return CLOCK;
    if (c->value != values[r->probe])
        return PAYLOAD;
    unsigned expected = 5;
    if (r->probe == DVC_MI)
        expected = mi_clocks[phase];
    if (r->probe == DVC_VI) {
        expected = vi_clocks[phase] + dvc_window(opening, dvc_sp_first[route]);
        if (r->base.key.words)
            expected += dvc_window(opening, 159);
        if (r->base.key.words > DLP_FIRST_WIDTH)
            expected += dvc_window(opening, dvc_dp_first[route]);
    }
    return cycles == expected ? 0 : DVC_REPLY;
}

static unsigned dvc_local_delay(unsigned opening, unsigned first)
{
    /* The local response shifts from the dry edge by up to three RSP
       slots. The CPU opening at the start of its reply window leaves
       that edge at the dry slot. These are independent public taps. */
    static const uint8_t delay[] = {1, 1, 2, 3, 3, 0, 1, 1, 2};
    const unsigned offset = opening + 5 - first;
    return first && offset < sizeof delay ? delay[offset] : 0;
}

static unsigned dvc_grade_local(const struct dvc_row *r)
{
    const struct dlp_key *const k = &r->base.key;
    const unsigned sp_delay = r->probe == DVC_VI ? dvc_local_delay(r->opening, dvc_sp_first[r->route]) : 0;
    const unsigned edge = dlp_publication(k->words, k->sp_slot) + sp_delay;
    uint32_t value;
    switch (k->tap) {
    case HEAD:
        value = k->slot < edge ? ~word(0) : word(0);
        break;
    case BUSY:
        value = k->slot < edge;
        break;
    case CURRENT: {
        const unsigned delay = r->probe == DVC_VI ? dvc_local_delay(r->opening, dvc_dp_first[r->route]) : 0;
        const unsigned next = dlp_head(11, k->sp, k->sp_slot, true) + sp_delay + delay;
        const unsigned visible = DLP_FIRST_WIDTH + (k->words > DLP_FIRST_WIDTH && k->slot >= next);
        value = DP_SAME + 8 * visible;
        break;
    }
    default:
        value = RCS_UNTAPPED;
        break;
    }
    return r->base.observed == value ? 0 : PROGRESS;
}

static bool dvc_clocks_match(const struct rcs_clock *a, const struct rcs_clock *b)
{
    return a->ri[1] == b->ri[1] &&
           a->released - a->release[2] == b->released - b->release[2] &&
           a->release[2] - a->edge[1] <= b->release[2] - b->edge[0] &&
           b->release[2] - b->edge[1] <= a->release[2] - a->edge[0];
}

static void dvc_grade_group(struct dvc_packet *p, unsigned start)
{
    const struct rcs_clock *const reference = &p->rows[start].base.clock;
    for (unsigned i = start; i < p->count; ++i) {
        struct dvc_row *const r = &p->rows[i];
        if (!dvc_clocks_match(reference, &r->base.clock))
            r->base.flags |= ANCHOR;
        if (!r->base.flags)
            r->base.flags = dvc_grade_reply(p, r) | dvc_grade_local(r);
        p->flags |= r->base.flags;
    }
}

static bool dvc_group(struct dvc_packet *p, struct dlp_patch *prior, unsigned route, unsigned opening,
                      unsigned tap, unsigned slot, bool mi, bool reverse)
{
    const unsigned start = p->count;
    const unsigned probes = mi ? DVC_PROBES : DVC_MI;
    for (unsigned i = 0; i < probes; ++i) {
        const unsigned probe = reverse ? probes - i - 1 : i;
        if (!dvc_visit(p, prior, route, opening, probe, tap, slot))
            return false;
    }
    dvc_grade_group(p, start);
    return true;
}

enum { DVC_CPU_FIRST = 148, DVC_CPU_LAST = 225 };

static void dvc_reply_sweep(struct dvc_packet *p, struct dlp_patch *prior, bool reverse)
{
    static const uint8_t mi_clocks[] = {158, 165, 181, 191, 197, 200, 209, 216, 220};
    enum { STEPS = DVC_CPU_LAST - DVC_CPU_FIRST + 1, COHORTS = STEPS * DVC_ROUTES };
    _Static_assert(2 * COHORTS + sizeof mi_clocks * DVC_ROUTES <= DVC_LIMIT, "DVC1 reply schedule fits");
    for (unsigned i = 0; i < COHORTS; ++i) {
        const unsigned n = reverse ? COHORTS - i - 1 : i;
        const unsigned opening = DVC_CPU_FIRST + n / DVC_ROUTES;
        bool mi = false;
        for (unsigned j = 0; j < sizeof mi_clocks; ++j)
            mi |= opening == mi_clocks[j];
        if (!dvc_group(p, prior, n % DVC_ROUTES, opening, UNTOUCHED, 0, mi, reverse))
            return;
    }
}

static bool dvc_local_window(struct dvc_packet *p, struct dlp_patch *prior, unsigned route, unsigned kind,
                             bool reverse)
{
    const struct dlp_key *const k = &dvc_routes[route];
    /* Observe the old sample, the dry edge, and the following sample.
       Take the same local taps before, within and after each CPU window. */
    const bool cursor = kind < 2;
    const unsigned wave = kind == 1 || kind == 2 || kind == 3 ? dvc_sp_first[route] : dvc_dp_first[route];
    if (!wave || (cursor && !k->words) || (!cursor && !k->sp))
        return true;
    const unsigned edge = cursor ? dlp_head(11, k->sp, k->sp_slot, true) : dlp_publication(k->words, k->sp_slot);
    const unsigned tap = cursor ? CURRENT : HEAD + (kind & 1u);
    const unsigned openings = kind < 4 ? 14 : 2;
    for (unsigned i = 0; i < openings; ++i) {
        const unsigned n = reverse ? openings - i - 1 : i;
        const unsigned opening = wave + (kind < 4 ? (int)n - 7 : 4 * n);
        const unsigned delay = dvc_local_delay(opening, wave);
        const unsigned taps = 3 + (delay == 2) + 3 * (delay == 3);
        for (unsigned j = 0; j < taps; ++j) {
            const unsigned slot = edge - 1 + (reverse ? taps - j - 1 : j);
            if (!dvc_group(p, prior, route, opening, tap, slot, false, reverse))
                return false;
        }
    }
    return true;
}

static void dvc_local_sweep(struct dvc_packet *p, struct dlp_patch *prior, bool controls, bool reverse)
{
    const unsigned first = controls ? DVC_SP14_10 : DVC_SHAM10;
    const unsigned last = controls ? DVC_SP24 : DVC_SP24_11;
    for (unsigned i = 0; i <= last - first; ++i) {
        const unsigned route = reverse ? last - i : first + i;
        for (unsigned k = 0; k < 6; ++k)
            if (!dvc_local_window(p, prior, route, reverse ? 5 - k : k, reverse))
                return;
    }
}

static void dvc_choose(bool *selected, unsigned wave)
{
    if (wave) {
        selected[wave - 1 - DVC_CPU_FIRST] = true;
        selected[wave - DVC_CPU_FIRST] = true;
        selected[wave + 4 - DVC_CPU_FIRST] = true;
        selected[wave + 8 - DVC_CPU_FIRST] = true;
        selected[wave + 9 - DVC_CPU_FIRST] = true;
    }
}

static bool dvc_compact_local(struct dvc_packet *p, struct dlp_patch *prior, unsigned route, unsigned opening,
                              unsigned tap, unsigned edge, unsigned shift)
{
    const unsigned slots[] = {edge - 1, edge, edge + shift - 1, edge + shift};
    const unsigned count = shift ? 4 : 2;
    for (unsigned i = 0; i < count; ++i)
        if (!dvc_group(p, prior, route, opening, tap, slots[i], false, false))
            return false;
    return true;
}

static void dvc_compact(struct dvc_packet *p, struct dlp_patch *prior)
{
    static const uint8_t early[] = {158, 159, 163, 165, 166, 167, 168};
    for (unsigned route = 0; route <= DVC_SP14_11; ++route) {
        const struct dlp_key *const k = &dvc_routes[route];
        bool selected[DVC_CPU_LAST - DVC_CPU_FIRST + 1] = {0};
        const unsigned wave = dvc_sp_first[route], successor = dvc_dp_first[route];
        if (!k->sp)
            for (unsigned i = 0; i < sizeof early; ++i)
                selected[early[i] - DVC_CPU_FIRST] = true;
        dvc_choose(selected, wave);
        dvc_choose(selected, successor);
        /* Check the quiet successor position even when the SP offer
           moves the eleven-word arm's second parcel later. */
        selected[198 - DVC_CPU_FIRST] = true;
        for (unsigned i = 0; i < sizeof selected / sizeof *selected; ++i)
            if (selected[i] && !dvc_group(p, prior, route, DVC_CPU_FIRST + i, UNTOUCHED, 0,
                                         i == 198 - DVC_CPU_FIRST, false))
                return;
        if (k->words > DLP_FIRST_WIDTH) {
            const unsigned next = dlp_head(11, k->sp, k->sp_slot, true);
            if (!dvc_compact_local(p, prior, route, successor - 1, CURRENT, next, 3) ||
                !dvc_compact_local(p, prior, route, successor, CURRENT, next, 0))
                return;
            if (wave && !dvc_compact_local(p, prior, route, wave - 1, CURRENT, next, 3))
                return;
            if (k->sp) {
                const unsigned end = dlp_publication(k->words, k->sp_slot);
                for (unsigned tap = HEAD; tap <= BUSY; ++tap)
                    if (!dvc_compact_local(p, prior, route, wave - 1, tap, end, 3) ||
                        !dvc_compact_local(p, prior, route, wave, tap, end, 0))
                        return;
            }
        } else if (k->words) {
            const unsigned next = dlp_head(11, k->sp, k->sp_slot, true);
            if (!dvc_compact_local(p, prior, route, successor, CURRENT, next, 0))
                return;
        }
    }
}

static void dvc_capture(struct accu_result *result)
{
    (void)result;
    struct dvc_packet *const p = &DVC_PACKET;
    p->elapsed = TICKS_READ() - p->elapsed;
    accu_probe_capture(DVC_ID, p, offsetof(struct dvc_packet, rows) + p->count * sizeof(*p->rows));
}

static void dvc_test(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    if (!accu_probe_claim_rdp_sp_video(result))
        return;

    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    struct dvc_packet *const p = &DVC_PACKET;
    memset(p, 0, offsetof(struct dvc_packet, rows));
    p->magic = DVC_MAGIC;
    p->version = 1;
    p->stride = sizeof(*p->rows);
    p->profile = accu_test_argument();
    p->elapsed = TICKS_READ();
    p->source = SP_ADDRESS;
    p->list = DP_SAME;
    p->release_pc = RCS_CPU + 4 * (rcs_cpu_release - rcs_cpu);
    p->end_pc = RCS_IMEM + 4 * RCS_OFFER;
    p->cpu_pc = RCS_CPU + 4 * (rcs_cpu_load - rcs_cpu);
    accu_after_cleanup(dvc_capture);
    if (!accu_probe_quiet_ntsc_video() || accu_refresh_devices_busy()) {
        p->flags = SETUP;
        goto done;
    }
    *mask = 0x5556u;
    p->reference = accu_rdp_entry_phase(&p->origin);
    vi[3] = DVC_VI_TAG;
    p->vi_tag = vi[3];
    p->mi_version = *(volatile const uint32_t *)dvc_ports[DVC_MI];
    if (!p->reference || p->vi_tag != DVC_VI_TAG || !dlp_seed() || !dvc_install()) {
        p->flags = SETUP | ANCHOR;
        goto done;
    }
    for (unsigned i = 0; i < (unsigned)(rcs_rsp_end - rcs_rsp); ++i)
        imem[i] = rcs_rsp[i];
    dma_barrier();
    struct dlp_patch prior = {0};
    if (!p->profile)
        dvc_compact(p, &prior);
    else if (p->profile <= 2)
        dvc_reply_sweep(p, &prior, p->profile == 2);
    else if (p->profile <= 6)
        dvc_local_sweep(p, &prior, p->profile >= 5, !(p->profile & 1));
    else
        p->flags |= SETUP;

done:
    if (!p->count)
        p->flags |= SETUP;
    if (result->kind != ACCU_FAULT)
        accu_exact(result, p->flags, 0);
}

static const struct accu_parameter_range dvc_ranges[] = {
    {1, 2, 1, "Single-clock reciprocal CPU reply sweep"},
    {3, 4, 1, "Reciprocal local word, BUSY and cursor taps around the displaced successor"},
    {5, 6, 1, "Reciprocal nonoverlapping SP offer and SP-only local controls"},
};
static const struct accu_parameters dvc_parameters = {
    .ranges = dvc_ranges, .range_count = sizeof dvc_ranges / sizeof *dvc_ranges,
};
const struct accu_test_meta accu_meta_4139 = {.parameters = &dvc_parameters};
