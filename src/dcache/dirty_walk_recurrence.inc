enum { DWR_ID = 2447, DWR_MAGIC = 0x44575231 }; /* DWR1 */
static const uint32_t dwr_lengths[] = {1, 2, 3, 4, IPD_LINES};
enum {
    DWR_PERIODS = 2, DWR_SHIFTS = 2, DWR_LENGTHS = sizeof dwr_lengths / sizeof *dwr_lengths,
    DWR_CELLS = DWR_PERIODS * DWR_SHIFTS * DWR_LENGTHS * IPD_HALVES * IPD_MODES,
    DWR_VISITS = PASSES * DWR_CELLS,
};

struct dwr_row {
    uint32_t period;
    struct ipd_row pair;
};

struct dwr_packet {
    uint32_t magic, version, stride, count, done, flags, elapsed, code, body, close[2];
    uint32_t a, b, resident_b, walk[2], spill, hit, prime, origin, h_after;
    uint32_t video[VIDEO_WORDS];
    struct dwr_row rows[DWR_VISITS];
};

#define DWR_REPORT (*(struct dwr_packet *)ACCU_SCRATCH(probe_packet))

extern const uint32_t dwr_image[], dwr_close[], dwr_end[];

_Static_assert(sizeof(struct dwr_row) == 356 && offsetof(struct dwr_packet, rows) == 140 &&
    sizeof DWR_REPORT + 64 <= ACCU_probe_packet_BYTES, "DWR1 wire layout");

static void dwr_sweep(void)
{
    unsigned installed = DWR_PERIODS;
    for (unsigned pass = 0; pass < PASSES; ++pass)
        for (unsigned i = 0; i < DWR_CELLS; ++i) {
            unsigned cell = pass ? DWR_CELLS - 1 - i : i;
            const unsigned mode = cell % IPD_MODES;
            cell /= IPD_MODES;
            const unsigned phase = cell % IPD_HALVES;
            cell /= IPD_HALVES;
            const unsigned length = cell % DWR_LENGTHS;
            cell /= DWR_LENGTHS;
            const unsigned shift = cell % DWR_SHIFTS, extra = cell / DWR_SHIFTS;
            if (extra != installed) {
                const uint32_t *const image = extra ? dwr_image : ipd_image;
                const uint32_t *const end = extra ? dwr_end : ipd_end;
                accu_install_code((void *)IPD_CODE, image, 4 * (end - image));
                installed = extra;
            }
            if (i % (DWR_LENGTHS * IPD_HALVES * IPD_MODES) == 0)
                ipd_install(1, shift);
            struct dwr_row *const r = &DWR_REPORT.rows[DWR_REPORT.done++];
            *r = (struct dwr_row){.period = IPD_PERIOD + extra,
                .pair = {.pass = pass, .cut = length, .gap = 1, .delay = shift, .phase = phase, .mode = mode}};
            /* Leave room for setup and the whole walk inside V_START. */
            const unsigned beam = vi[4] & 0x3fe;
            if ((beam < 64 || beam > 400) && !wait_line(64)) {
                DWR_REPORT.flags |= BAD_BEAM;
                return;
            }
            ipd_measure(&r->pair, dwr_lengths[length], DWR_REPORT.origin);
            if (r->pair.live.beam[1] < 64 || r->pair.live.beam[1] >= 510)
                r->pair.flags |= BAD_BEAM;
            DWR_REPORT.flags |= r->pair.flags;
            if (r->pair.flags & (BAD_BEAM | BAD_DEVICE))
                return;
        }
}

struct dwr_sample {
    int32_t clocks[IPD_MODES];
    struct band opening;
};

static struct band dwr_overlap(struct band a, struct band b)
{
    return (struct band){a.lo > b.lo ? a.lo : b.lo, a.hi < b.hi ? a.hi : b.hi};
}

static struct dwr_sample dwr_at(unsigned pass, unsigned extra, unsigned shift, unsigned length, unsigned phase)
{
    const unsigned cell = ((((extra * DWR_SHIFTS + shift) * DWR_LENGTHS + length) *
                            IPD_HALVES + phase) * IPD_MODES);
    struct dwr_sample sample = {.opening = {0, INT32_MAX}};
    for (unsigned mode = 0; mode < IPD_MODES; ++mode) {
        const unsigned index = pass ? DWR_CELLS - 1 - (cell + mode) : cell + mode;
        const struct ipd_row *const r = &DWR_REPORT.rows[pass * DWR_CELLS + index].pair;
        const struct ipd_work *const w = &r->live;
        sample.clocks[mode] = r->clocks;
        sample.opening = dwr_overlap(sample.opening,
            (struct band){w->stamp[2] - w->edge[1], w->stamp[2] - w->edge[0]});
    }
    return sample;
}

/* Compare the change across repeated steps in each walk. Subtracting those
 * changes removes a fixed difference in the cost of starting the walks. */
static int32_t dwr_interaction(const struct dwr_sample *s)
{
    return s->clocks[IPD_BOTH] - s->clocks[IPD_DIRTY] - s->clocks[IPD_WALK] + s->clocks[IPD_WARM];
}

static bool dwr_score(unsigned extra)
{
    /* VR4300 §§4.6.5–7 and 4.9 cover load-use, cache-port and write
       buffering interlocks. The resident control adds four exposed
       interlock clocks per iteration to the fixed instruction count.
       Refill and dirty recurrence bands come from the console. */
    static const struct band end_band[DWR_PERIODS][DWR_SHIFTS][IPD_MODES - 1] = {
        {{{1199, 1204}, {1165, 1217}, {1876, 1892}}, {{1199, 1204}, {1165, 1217}, {1857, 1870}}},
        {{{1200, 1205}, {1186, 1208}, {1879, 1894}}, {{1200, 1205}, {1185, 1208}, {1875, 1890}}},
    };
    static const struct band shift_end[DWR_PERIODS] = {{-33, -8}, {-15, 7}};
    static const struct band shift_tail[DWR_PERIODS] = {{-27, -3}, {-15, 15}};
    enum { MIDDLE = 3, END = DWR_LENGTHS - 1 };
    for (unsigned pass = 0; pass < PASSES; ++pass)
        for (unsigned phase = 0; phase < IPD_HALVES; ++phase) {
            struct dwr_sample mid[DWR_SHIFTS], end[DWR_SHIFTS];
            for (unsigned shift = 0; shift < DWR_SHIFTS; ++shift) {
                for (unsigned length = 0; length < DWR_LENGTHS; ++length) {
                    const struct dwr_sample s = dwr_at(pass, extra, shift, length, phase);
                    const unsigned warm = 1 + (IPD_PERIOD + extra + 4) * dwr_lengths[length];
                    accu_timing_in_range(s.clocks[IPD_WARM], warm, warm);
                    if (length == MIDDLE)
                        mid[shift] = s;
                    if (length == END)
                        end[shift] = s;
                }
                for (unsigned mode = IPD_WALK; mode < IPD_MODES; ++mode) {
                    const struct band band = end_band[extra][shift][mode - 1];
                    accu_timing_in_range(end[shift].clocks[mode], band.lo, band.hi);
                }
            }
            const struct band at_end = dwr_overlap(end[0].opening, end[1].opening);
            if (at_end.lo > at_end.hi)
                return false;
            accu_timing_in_range(end[1].clocks[IPD_BOTH] - end[0].clocks[IPD_BOTH],
                            shift_end[extra].lo, shift_end[extra].hi);
            const struct band tail = dwr_overlap(at_end, dwr_overlap(mid[0].opening, mid[1].opening));
            if (tail.lo <= tail.hi) {
                const int32_t before = dwr_interaction(&mid[1]) - dwr_interaction(&mid[0]);
                const int32_t after = dwr_interaction(&end[1]) - dwr_interaction(&end[0]);
                accu_timing_in_range(after - before, shift_tail[extra].lo, shift_tail[extra].hi);
            } else {
                return false;
            }
        }
    return true;
}

static void dwr_capture(struct accu_result *result)
{
    (void)result;
    DWR_REPORT.elapsed = TICKS_READ() - DWR_REPORT.elapsed;
    accu_probe_capture(DWR_ID, &DWR_REPORT,
                       offsetof(struct dwr_packet, rows) + DWR_REPORT.done * sizeof(struct dwr_row));
}

static void dirty_walk_recurrence(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    const uint32_t start = TICKS_READ();
    C0_WRITE_STATUS((C0_STATUS() | 0x24000000u) & ~1u);
    if (!accu_probe_claim_ai_video(result))
        return;
    DWR_REPORT = (struct dwr_packet){
        .magic = DWR_MAGIC, .version = 1, .stride = sizeof(struct dwr_row), .count = DWR_VISITS, .elapsed = start,
        .code = IPD_CODE, .body = IPD_PC(ipd_body),
        .close = {IPD_PC(ipd_close), IPD_CODE + 4 * (dwr_close - dwr_image)},
        .a = IPD_A, .b = IPD_B, .resident_b = IPD_B_HIT, .walk = {IPD_WALK0, IPD_WALK1},
        .spill = IPD_SPILL, .hit = IPD_HIT, .prime = IPD_PRIME, .origin = TICKS_READ(),
    };
    accu_after_cleanup(dwr_capture);

    if ((uintptr_t)ipd_overlay_limit + sizeof *ipd_overlay_limit > IPD_WALK1 ||
        ipd_end - ipd_image > IPD_MAX_CODE / 4 || dwr_end - dwr_image > IPD_MAX_CODE / 4 ||
        accu_refresh_devices_busy() || !configure_video(DWR_REPORT.video)) {
        DWR_REPORT.flags |= BAD_SETUP;
    } else {
        ipd_seed_walks();
        dwr_sweep();
        if (!ipd_walks_intact())
            DWR_REPORT.flags |= BAD_DATA;
    }
    DWR_REPORT.h_after = vi[9];

    if (DWR_REPORT.h_after || accu_refresh_devices_busy())
        DWR_REPORT.flags |= BAD_DEVICE;
    if (!DWR_REPORT.flags && DWR_REPORT.done == DWR_REPORT.count)
        for (unsigned extra = 0; extra < DWR_PERIODS; ++extra)
            if (!dwr_score(extra))
                DWR_REPORT.flags |= BAD_BEAM;
    if (DWR_REPORT.flags)
        accu_exact(result, DWR_REPORT.flags, 0);
    else
        accu_exact(result, DWR_REPORT.done, DWR_REPORT.count);
}
