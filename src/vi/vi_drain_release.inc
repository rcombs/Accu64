enum {
    VSD_RELEASE = 1, VSD_RELEASE_REVERSE = 2,
    VSD_RELEASE_MIN = 9,
    ACCU_vsd_release_code_OFFSET = ACCU_cop1_zero_code_OFFSET, ACCU_vsd_release_code_BYTES = 0x520,
};
enum { VSD_VI, VSD_MI, VSD_OBSERVERS };

static const uint8_t vsd_release_gaps[] = {
    VSD_RELEASE_MIN, 16, 24, 30, 31, 32, 33, 34, 35, 36, 37, 38, 39, 40,
    41, 42, 43, 44, 45, 46, 47, 48, 49, 56, VSD_DRAIN,
};
enum {
    VSD_RELEASE_GAPS = sizeof vsd_release_gaps,
    VSD_RELEASE_CELLS = VSD_RELEASE_GAPS * VWT_MODES * VSD_OBSERVERS * VWT_PHASES,
    VSD_RELEASE_ROWS = PASSES * VSD_RELEASE_CELLS,
};

struct vsd_release_row {
    struct vsd_row base;  /* arm selects the delay, variant selects the read. */
    uint32_t vi_tail, read_early, ordered;
};
struct vsd_release_packet {
    uint32_t magic, version, id, stride, expected, complete, flags, elapsed;
    uint32_t code, body, feed, read, age, vi[14];
    uint32_t parameter, phase_origin, mi_version;
    struct vsd_release_row row[VSD_RELEASE_ROWS];
};
struct vsd_release_live {
    struct vwt_work work;
    uint32_t phase_origin, vi_tail, read_early, ordered;
};
#define VSD_RELEASE_PACKET (*(struct vsd_release_packet *)ACCU_SCRATCH(probe_packet))
#define VSD_RELEASE_LIVE (*(struct vsd_release_live *)ACCU_SCRATCH(cop1_zero_live))
ACCU_SCRATCH_CHECK(vsd_release_code, ACCU_vsd_release_code_BYTES, 32);
ACCU_SCRATCH_BEFORE(vsd_release_code, cop1_zero_live);
_Static_assert(VWT_CODE + ACCU_vsd_release_code_BYTES < VWT_TARGET - 16,
               "VSD1 release code must leave the target guards intact");
_Static_assert(sizeof VSD_RELEASE_PACKET <= ACCU_probe_packet_BYTES &&
               offsetof(struct vsd_release_packet, row) == 120 &&
               sizeof(struct vsd_release_row) == 164 &&
               sizeof VSD_RELEASE_LIVE <= ACCU_cop1_zero_live_BYTES &&
               offsetof(struct vsd_release_live, phase_origin) == VSD_PHASE_ORIGIN &&
               offsetof(struct vsd_release_live, vi_tail) == VSD_VI_TAIL &&
               offsetof(struct vsd_release_live, read_early) == VSD_READ_EARLY &&
               offsetof(struct vsd_release_live, ordered) == VSD_ORDERED,
               "VSD1 release packet and scratch layout");

extern const uint32_t vwt_tag_wait[], vwt_phase_gate[], vwt_phase_gate_end[];
extern const uint32_t vsd_release_prepare[], vsd_release_gate[], vsd_release_gate_end[];
extern const uint32_t vsd_release_tail[], vsd_release_branch[];
extern const uint32_t vsd_release_echo[], vsd_release_end[], vsd_release_mi[];

static bool vsd_release_install(unsigned observer, unsigned gap, bool writes)
{
    uint32_t image[ACCU_vsd_release_code_BYTES / 4];
    const size_t prefix = vwt_read_open - vwt_image;
    const size_t words = vsd_release_end - vsd_release_tail;
    const size_t bytes = (4 * (prefix + words) + 31) & ~31u;
    const size_t gate_words = vsd_release_gate_end - vsd_release_gate;
    if (bytes > sizeof image || gate_words != (size_t)(vwt_phase_gate_end - vwt_phase_gate))
        return false;

    memset(image, 0, bytes);
    memcpy(image, vwt_image, 4 * prefix);
    memcpy(image + prefix, vsd_release_tail, 4 * words);
    memcpy(image + (vwt_tag_wait - vwt_image), vsd_release_prepare, 2 * sizeof *image);
    memcpy(image + (vwt_phase_gate - vwt_image), vsd_release_gate, 4 * gate_words);
    image[vwt_feed - vwt_image] = 0;
    if (!writes)
        for (unsigned i = 0; i < sizeof vwt_slots / sizeof *vwt_slots; ++i)
            image[vwt_body - vwt_image + vwt_slots[i]] = 0;
    if (observer == VSD_MI)
        image[prefix + (vsd_release_echo - vsd_release_tail)] = *vsd_release_mi;

    /* Each arm executes the same branch and delay slot. Move the landing
       back one NOP per extra clock, leaving the read PC unchanged. */
    image[prefix + (vsd_release_branch - vsd_release_tail)] -= gap - VSD_RELEASE_MIN;
    uint32_t *const limit = &image[vwt_warm_limit - vwt_image];
    *limit = (*limit & 0xffff0000u) | bytes;
    accu_install_code((void *)VWT_CODE, image, bytes);
    return true;
}

struct vsd_release_time {
    int32_t train, issue, read, total;
    unsigned read_phase;
};

static bool vsd_release_time(const struct vsd_release_row *r, uint32_t origin,
                             struct vsd_release_time *time)
{
    const uint32_t *const c = r->base.work.stamp;
    const uint32_t opening_half = vsd_half(c), ending_half = vsd_half(c + 3);
    const uint32_t cached_half = vsd_half(c + 6);
    const uint32_t read_half = 2 - (c[8] - r->read_early);
    const uint32_t gap = vsd_release_gaps[r->base.arm];
    if (opening_half > 1 || ending_half > 1 || cached_half > 1 || read_half > 1 ||
        c[2] - c[0] != 4 || c[5] - c[3] != 3 || c[3] - c[2] > 1024 ||
        2 * ((c[2] - origin) % 3) + opening_half != r->base.phase ||
        c[6] - r->vi_tail < 1 || c[6] - r->vi_tail > 2 ||
        r->ordered - c[5] < 1 || r->ordered - c[5] > 2)
        return false;

    /* Each bracket has its own half-Count witness (VR4300 UM §6.3.3).
       c[6] follows the last cached SW, c[8] precedes the LW, and
       c[3] follows the dependent consumer. */
    *time = (struct vsd_release_time){
        .train = 2 * (c[6] - c[2]) + cached_half - opening_half,
        .issue = 2 * (c[8] - c[6]) + read_half - cached_half + 2,
        .read = 2 * (c[3] - c[8]) + ending_half - read_half - 1,
        .total = vsd_clocks(&r->base),
        .read_phase = (2 * ((c[8] - origin) % 3) + read_half + 1) % 3,
    };
    return time->issue == (int32_t)gap + 2 && time->read >= 2;
}

static unsigned vsd_release_index(unsigned observer, unsigned writes, unsigned gap, unsigned phase)
{
    return ((observer * VWT_MODES + writes) * VSD_RELEASE_GAPS + gap) * VWT_PHASES + phase;
}

static int32_t vsd_release_grade(struct accu_result *result, const struct vsd_release_row *r,
                                 const struct vsd_release_time *time)
{
    const bool vi_read = r->base.variant == VSD_VI;
    const unsigned phase = r->base.phase % 3;
    const int32_t gap = vsd_release_gaps[r->base.arm];
    const int32_t train = r->base.writes ? 96 - (phase == 2) : 56;
    const int32_t idle = vi_read ? 24 + (time->read_phase == 1) : 14 - (time->read_phase == 2);
    const int32_t blocked = (vi_read ? 61 : 53 + (phase != 0)) - gap;
    const int32_t read = r->base.writes && blocked > idle ? blocked : idle;

    /* A blocked read finishes at a fixed clock while the issue moves.
       After release it follows the same phase-dependent floor as a NOP. */
    vsd_exact_clocks(result, time->train, train);
    vsd_exact_clocks(result, time->read, read);
    vsd_exact_clocks(result, time->total, train + gap + 1 + read);
    return time->read - read;
}

static void vsd_release_score(struct accu_result *result, struct vsd_release_packet *p)
{
    accu_exact(result, 0, 0);
    for (unsigned visit = 0; visit < PASSES; ++visit) {
        const bool reverse = (visit != 0) ^ (p->parameter == VSD_RELEASE_REVERSE);
        const struct vsd_release_row *const rows = p->row + visit * VSD_RELEASE_CELLS;
        for (unsigned gap = 0; gap < VSD_RELEASE_GAPS; ++gap)
            for (unsigned phase = 0; phase < VWT_PHASES; ++phase) {
                const struct vsd_row *group[VSD_OBSERVERS * VWT_MODES];
                for (unsigned observer = 0; observer < VSD_OBSERVERS; ++observer) {
                    int32_t excess[VWT_MODES] = {0};
                    for (unsigned writes = 0; writes < VWT_MODES; ++writes) {
                        const unsigned i = vsd_release_index(observer, writes, gap, phase);
                        const struct vsd_release_row *const r = &rows[reverse ? VSD_RELEASE_CELLS - 1 - i : i];
                        group[observer * VWT_MODES + writes] = &r->base;
                        struct vsd_release_time time;
                        if (!vsd_release_time(r, p->phase_origin, &time))
                            p->flags |= BAD_SAMPLE;
                        else
                            excess[writes] = vsd_release_grade(result, r, &time);
                    }
                    vsd_exact_clocks(result, excess[1] - excess[0], 0);
                }
                if (!vsd_match(group, VSD_OBSERVERS * VWT_MODES))
                    p->flags |= BAD_FIT;
            }
    }
    if (p->flags)
        accu_exact(result, p->flags, 0);
}

static void vsd_release_capture(struct accu_result *result)
{
    struct vsd_release_packet *const p = &VSD_RELEASE_PACKET;
    p->elapsed = TICKS_READ() - p->elapsed;
    if (result->kind != ACCU_FAULT) {
        if (p->complete != p->expected)
            accu_exact(result, p->complete, p->expected);
        else if (p->flags)
            accu_exact(result, p->flags, 0);
        else
            vsd_release_score(result, p);
    }
    const size_t bytes = offsetof(struct vsd_release_packet, row) + p->complete * sizeof *p->row;
    data_cache_hit_writeback(p, bytes);
    accu_probe_capture(p->id, p, bytes);
}

static void vsd_release_run(struct accu_result *result, unsigned parameter)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }

    struct vsd_release_packet *const p = &VSD_RELEASE_PACKET;
    memset(p, 0, offsetof(struct vsd_release_packet, row));
    p->magic = VSD_MAGIC;
    p->version = 3;
    p->id = VSD_ID;
    p->stride = sizeof *p->row;
    p->expected = VSD_RELEASE_ROWS;
    p->elapsed = TICKS_READ();
    p->code = VWT_CODE;
    p->body = VWT_CODE + 4 * (vwt_body - vwt_image);
    p->feed = VWT_CODE + 4 * (vwt_feed - vwt_image);
    p->read = VWT_CODE + 4 * (vwt_read_open - vwt_image + (vsd_release_echo - vsd_release_tail));
    p->age = VWT_AGE;
    p->parameter = parameter;
    accu_after_cleanup(vsd_release_capture);

    if (!quiet() || !(*vrc_refresh & VRC_REFRESH_ENABLE) || !vwt_start_video(p->vi) ||
        !accu_rdp_entry_phase(&p->phase_origin)) {
        p->flags = BAD_SETUP;
        return;
    }
    const volatile uint32_t *const mi_version = (void *)0xa4300004;
    p->mi_version = *mi_version;

    for (unsigned visit = 0; visit < PASSES; ++visit) {
        const bool reverse = (visit != 0) ^ (parameter == VSD_RELEASE_REVERSE);
        const unsigned arms = VSD_RELEASE_CELLS / VWT_PHASES;
        for (unsigned i = 0; i < arms; ++i) {
            const unsigned arm = reverse ? arms - 1 - i : i;
            const unsigned gap = arm % VSD_RELEASE_GAPS;
            const unsigned writes = (arm / VSD_RELEASE_GAPS) % VWT_MODES;
            const unsigned observer = arm / (VSD_RELEASE_GAPS * VWT_MODES);
            if (!vsd_release_install(observer, vsd_release_gaps[gap], writes)) {
                p->flags |= BAD_SETUP;
                return;
            }
            for (unsigned j = 0; j < VWT_PHASES; ++j) {
                const unsigned phase = reverse ? VWT_PHASES - 1 - j : j;
                struct vsd_release_row *const r = &p->row[p->complete++];
                r->base = (struct vsd_row){.visit = visit, .phase = phase, .writes = writes,
                                           .arm = gap, .variant = observer, .state = VWT_REGISTER};
                vsd_prepare(&r->base);
                VSD_RELEASE_LIVE.phase_origin = p->phase_origin;
                ((void (*)(struct vwt_work *))VWT_CODE)(&VWT_LIVE);
                r->vi_tail = VSD_RELEASE_LIVE.vi_tail;
                r->read_early = VSD_RELEASE_LIVE.read_early;
                r->ordered = VSD_RELEASE_LIVE.ordered;
                vsd_readback(&r->base);
                const uint32_t echo = observer == VSD_MI ? p->mi_version : r->base.control;
                r->base.flags = vsd_inspect_state(&r->base, true, echo);
                r->base.flags |= vsd_guard_lines(&r->base, true);
                p->flags |= r->base.flags;
            }
        }
    }
    if (!quiet() || *mi_version != p->mi_version)
        p->flags |= BAD_SETUP;
}

static void vsd_test(struct accu_result *result)
{
    const unsigned parameter = accu_test_argument();
    if (parameter == VSD_RELEASE || parameter == VSD_RELEASE_REVERSE)
        vsd_release_run(result, parameter);
    else
        vsd_run(result, VSD_ID);
}

static const struct accu_parameter_range vsd_ranges[] = {
    {VSD_RELEASE, VSD_RELEASE, 1, "Posted-write release sweep"},
    {VSD_RELEASE_REVERSE, VSD_RELEASE_REVERSE, 1, "Posted-write release sweep, reverse first"},
};
static const struct accu_parameters vsd_parameters = {
    .ranges = vsd_ranges, .range_count = sizeof vsd_ranges / sizeof *vsd_ranges,
};
const struct accu_test_meta accu_meta_2521 = {.parameters = &vsd_parameters};
