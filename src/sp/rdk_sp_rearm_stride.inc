/* All rows fit a single physical 2 KiB RDRAM page. Changing only
   SKIP for a given width moves the next row to the same page or
   the next page, while the IMEM source and packet tail stay fixed. */
enum { RWS_HEIGHT = 128, RWS_LATE_DELAY = 1024 };
static const uint16_t rearm_strides[] = {256, 1024, PAGE};
static const uint16_t rearm_widths[] = {120, 128, 136, 152, 168, 192, 200};
enum {
    RWS_STRIDES = sizeof rearm_strides / sizeof *rearm_strides,
    RWS_WIDTHS = sizeof rearm_widths / sizeof *rearm_widths,
    RWS_FULL_WIDTH = 1, RWS_QUEUE_WIDTHS = 2,
    RWS_LATE = RWS_STRIDES * RWS_WIDTHS,
    RWS_GROUPS = RWS_LATE + RWS_STRIDES * RWS_QUEUE_WIDTHS,
    RWS_VISITS = RWS_GROUPS * PHASES,
};

struct rearm_stride_packet {
    uint32_t magic, version, profile, stride, count, flags, elapsed, primer;
    uint32_t origin[RWS_GROUPS], vi[3];
    struct row rows[RWS_VISITS];
};
#define STRIDE_PACKET (*(struct rearm_stride_packet *)ACCU_SCRATCH(probe_packet))

_Static_assert(sizeof(STRIDE_PACKET) <= ACCU_probe_packet_BYTES &&
               offsetof(struct rearm_stride_packet, rows) == 44 + 4 * RWS_GROUPS &&
               RWS_HEIGHT * PAGE == RWB_BYTES && PAGE % 256 == 0 && PAGE % 1024 == 0,
               "RWB1 contained-row report and guarded destinations");

static void rearm_stride_capture(struct accu_result *result)
{
    (void)result;
    STRIDE_PACKET.elapsed = TICKS_READ() - STRIDE_PACKET.elapsed;
    accu_probe_capture(ID, &STRIDE_PACKET, offsetof(struct rearm_stride_packet, rows) +
                                          STRIDE_PACKET.count * sizeof *STRIDE_PACKET.rows);
}

static void rearm_stride_measure(struct row *r, unsigned group, uint32_t origin)
{
    const bool queued = group >= RWS_LATE;
    const unsigned which = queued ? group - RWS_LATE : group;
    const unsigned widths = queued ? RWS_QUEUE_WIDTHS : RWS_WIDTHS;
    const unsigned pitch = rearm_strides[which / widths];
    const unsigned width = rearm_widths[which % widths + (queued ? RWS_FULL_WIDTH : 0)];
    /* RSP Programmer's Guide pp. 83–84. The command carries the
       full effective LEN, COUNT and SKIP. RSW1 verifies the source
       wrap, every payload and sentinel word, and the terminal cursors. */
    r->schedule = queued ? QUEUE_TIGHT : SINGLE_QUIET;
    WORK = (struct work){
        .dest = REGION_A, .command = ((pitch - width) << 20) | ((RWS_HEIGHT - 1) << 12) | (width - 1),
        .bytes = RWS_HEIGHT * pitch, .delay = queued ? 0 : RWS_LATE_DELAY,
        .descriptors = queued ? 3 : 1, .phase = r->cell % PHASES,
        .primer_word = 0xa0000000u | (RWB_PRIMER + 8),
    };
    measure_plan(r, origin, LOCAL, RWB_PRIMER);
}

static struct row *rearm_stride_at(unsigned group, unsigned phase, bool reverse)
{
    const unsigned cell = group * PHASES + phase;
    return &STRIDE_PACKET.rows[reverse ? RWS_VISITS - 1 - cell : cell];
}

enum rearm_cut { RWS_FIRST, RWS_MIDDLE, RWS_FINAL, RWS_TOTAL, RWS_CUTS };

static struct count_band rearm_stride_service(const struct row *r, enum rearm_cut cut)
{
    const struct work *const w = &r->clock;
    const struct span idle = retirement(w->busy_last, w->busy_free);
    const struct span first = retirement(w->full_last[0], w->full_free[0]);
    const struct span second = retirement(w->full_last[1], w->full_free[1]);
    switch (cut) {
        case RWS_MIDDLE: return interval(first, second);
        case RWS_FINAL: return interval(second, idle);
        case RWS_TOTAL: return interval(w->offer[0], idle);
        default: return first_service(r);
    }
}

static int32_t rearm_stride_reference(unsigned group, enum rearm_cut cut)
{
    /* CPU Count brackets from both original-console orders. The
       8-, 24- and 40-byte tails share each stride's first plateau. */
    static const uint16_t late[RWS_STRIDES][RWS_WIDTHS] = {
        {1722, 1818, 2896, 2896, 2896, 2945, 2960},
        {1998, 2060, 3009, 3009, 3009, 3141, 3184},
        {2332, 2427, 3124, 3124, 3124, 3426, 3518},
    };
    static const uint16_t tight[RWS_STRIDES * RWS_QUEUE_WIDTHS][3] = {
        {1807, 1857, 1832}, {2879, 2890, 2869},
        {2057, 2106, 2120}, {3006, 3005, 3040},
        {2388, 2436, 2483}, {3106, 3144, 3119},
    };
    if (group < RWS_LATE)
        return late[group / RWS_WIDTHS][group % RWS_WIDTHS];
    const uint16_t *const c = tight[group - RWS_LATE];
    return cut == RWS_TOTAL ? c[0] + c[1] + c[2] : c[cut];
}

static bool rearm_stride_common_opening(const struct row *const *rows, unsigned count)
{
    struct count_band common = interval(rows[0]->clock.bank, rows[0]->clock.offer[0]);
    for (unsigned i = 1; i < count; ++i) {
        const struct count_band next = interval(rows[i]->clock.bank, rows[i]->clock.offer[0]);
        if (next.lo > common.lo)
            common.lo = next.lo;
        if (next.hi < common.hi)
            common.hi = next.hi;
    }
    return common.lo <= common.hi;
}

static void rearm_stride_pairs(struct row *row, unsigned group, unsigned phase, bool reverse)
{
    const bool queued = group >= RWS_LATE;
    const unsigned widths = queued ? RWS_QUEUE_WIDTHS : RWS_WIDTHS;
    const unsigned local = queued ? group - RWS_LATE : group;
    const unsigned width = local % widths;
    const unsigned full_width = queued ? 0 : RWS_FULL_WIDTH;
    const unsigned full_group = group - width + full_width;
    const struct row *const full = rearm_stride_at(full_group, phase, reverse);
    if (width == full_width || ((row->flags | full->flags) & ~BAD_TIMING))
        return;
    if (!rearm_matched(row, full)) {
        row->flags |= BAD_PHASE;
        return;
    }
    const unsigned cuts = queued ? RWS_CUTS : 1;
    for (unsigned cut = 0; cut < cuts; ++cut) {
        const int32_t center = rearm_stride_reference(group, cut) - rearm_stride_reference(full_group, cut);
        const struct count_band contrast = difference(rearm_stride_service(row, cut), rearm_stride_service(full, cut));
        if (!overlaps(contrast, center, queued ? 28 : 18))
            row->flags |= BAD_TIMING;
    }

    /* Require one BANK-relative opening shared by the four
       arms, so a width penalty measured at one refresh age
       is never subtracted from a differently opened control. */
    for (unsigned delta = widths; delta <= local; delta += widths) {
        const struct row *const lower = rearm_stride_at(group - delta, phase, reverse);
        const struct row *const lower_full = rearm_stride_at(full_group - delta, phase, reverse);
        if ((lower->flags | lower_full->flags) & ~BAD_TIMING)
            continue;
        const struct row *const rows[] = {row, full, lower, lower_full};
        if (!rearm_stride_common_opening(rows, sizeof rows / sizeof *rows)) {
            row->flags |= BAD_PHASE;
            return;
        }
        for (unsigned cut = 0; cut < cuts; ++cut) {
            const int32_t center = rearm_stride_reference(group, cut) - rearm_stride_reference(full_group, cut) -
                                   rearm_stride_reference(group - delta, cut) + rearm_stride_reference(full_group - delta, cut);
            const struct count_band high = difference(rearm_stride_service(row, cut), rearm_stride_service(full, cut));
            const struct count_band low = difference(rearm_stride_service(lower, cut), rearm_stride_service(lower_full, cut));
            const struct count_band interaction = difference(high, low);
            if (!overlaps(interaction, center, queued ? 40 : 24))
                row->flags |= BAD_TIMING;
        }
    }
}

static void rearm_stride_grade(bool reverse)
{
    for (unsigned cell = 0; cell < RWS_VISITS; ++cell) {
        const unsigned group = cell / PHASES;
        const unsigned phase = cell % PHASES;
        struct row *const r = rearm_stride_at(group, phase, reverse);
        if (r->flags)
            continue;
        const bool queued = group >= RWS_LATE;
        const unsigned cuts = queued ? RWS_CUTS : 1;
        for (unsigned cut = 0; cut < cuts; ++cut)
            if (!overlaps(rearm_stride_service(r, cut), rearm_stride_reference(group, cut), queued ? 24 : 12))
                r->flags |= BAD_TIMING;
        const struct work *const w = &r->clock;
        if (queued && !overlaps(interval(w->full_free[0], w->offer[2]), 14, 12))
            r->flags |= BAD_TIMING;
        rearm_stride_pairs(r, group, phase, reverse);
    }
    for (unsigned cell = 0; cell < RWS_VISITS; ++cell)
        STRIDE_PACKET.flags |= STRIDE_PACKET.rows[cell].flags;
}

void accu_rdk_sp_rearm_stride(struct accu_result *result, unsigned arg)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }

    const bool reverse = arg == LRP_RDK_STRIDE_REVERSE;
    const size_t code_bytes = (uintptr_t)rsw_image_end - (uintptr_t)rsw_image;
    accu_probe_clear_buffers(&STRIDE_PACKET, sizeof STRIDE_PACKET);
    STRIDE_PACKET.magic = RWB_MAGIC;
    STRIDE_PACKET.version = 4;
    STRIDE_PACKET.profile = arg;
    STRIDE_PACKET.stride = sizeof *STRIDE_PACKET.rows;
    STRIDE_PACKET.primer = RWB_PRIMER;
    STRIDE_PACKET.elapsed = TICKS_READ();
    accu_after_cleanup(rearm_stride_capture);

    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    if (code_bytes > RSW_CODE_BYTES || !(*ri & RI_AUTO) || accu_refresh_devices_busy())
        goto bad_setup;
    if (!accu_probe_claim_rdp_sp_video(result)) {
        STRIDE_PACKET.flags = BAD_SETUP;
        return;
    }
    if (!accu_probe_quiet_ntsc_video())
        goto bad_setup;
    STRIDE_PACKET.vi[0] = vi[0];
    STRIDE_PACKET.vi[1] = vi[9];
    STRIDE_PACKET.vi[2] = vi[10];
    if (STRIDE_PACKET.vi[0] || STRIDE_PACKET.vi[1] || STRIDE_PACKET.vi[2] != 0x03ff0000)
        goto bad_setup;

    volatile uint32_t *const dmem = (void *)0xa4000000u;
    for (unsigned i = 0; i < LOCAL; i += 4) {
        imem[i / 4] = source_word(i);
        dmem[i / 4] = source_word(i);
    }
    for (unsigned i = 0; i < RWS_VISITS; ++i) {
        const unsigned cell = reverse ? RWS_VISITS - 1 - i : i;
        const unsigned group = cell / PHASES;
        if (i % PHASES == 0) {
            /* Establish RCP phase outside the sampler. After seeding,
               RSW1 preloads its plan and warms its full code image
               before bracketing the independent RI BANK rise. */
            if (!accu_rdp_entry_phase(&STRIDE_PACKET.origin[group]))
                break;
            install_boundary_sampler(code_bytes, LOCAL);
        }
        struct row *const r = &STRIDE_PACKET.rows[STRIDE_PACKET.count++];
        r->cell = cell;
        rearm_stride_measure(r, group, STRIDE_PACKET.origin[group]);
        STRIDE_PACKET.flags |= r->flags;
        if (!r->clock.done || r->after.full || r->after.busy)
            break;
    }
    if (STRIDE_PACKET.count == RWS_VISITS) {
        rearm_stride_grade(reverse);
        accu_exact_scored(result, STRIDE_PACKET.flags, BAD_TIMING);
        return;
    }

bad_setup:
    STRIDE_PACKET.flags |= BAD_SETUP;
    accu_exact_scored(result, STRIDE_PACKET.flags, BAD_TIMING);
}
