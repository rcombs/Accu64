/* Uses the RSW1 sampler and guards in the #2536 overlay. */
enum { RWB_MAGIC = 0x52574231, RWB_BYTES = 1 << 18, RWB_OBSERVERS = 2, RWB_PRIMER = REGION_A };
struct boundary_geometry { uint16_t offset, width, skip, local; };

static const struct boundary_geometry boundary_geometries[] = {
    {0x000, 2048, 0, LOCAL}, {0x008, 2048, 0, LOCAL}, {0x078, 2048, 0, LOCAL},
    {0x080, 2048, 0, LOCAL}, {0x088, 2048, 0, LOCAL}, {0x3f8, 2048, 0, LOCAL},
    {0x400, 2048, 0, LOCAL}, {0x408, 2048, 0, LOCAL}, {0x478, 2048, 0, LOCAL},
    {0x7f8, 2048, 0, LOCAL},
    {0x008, 1024, 0, LOCAL}, {0x088, 1024, 0, LOCAL},
    {0x408, 1024, 0, LOCAL}, {0x7f8, 1024, 0, LOCAL},
    {0x008, 1024, 1024, LOCAL}, {0x088, 1024, 1024, LOCAL},
    {0x408, 1024, 1024, LOCAL}, {0x7f8, 1024, 1024, LOCAL},
    {0x008, 4096, 0, LOCAL}, {0x3f8, 4096, 0, LOCAL},
    {0x400, 4096, 0, LOCAL}, {0x408, 4096, 0, LOCAL},
    {0x008, 2048, 0, 0}, {0x408, 2048, 0, 0},
};

enum {
    RWB_GEOMETRIES = sizeof boundary_geometries / sizeof *boundary_geometries,
    RWB_PER_GEOMETRY = PHASES * RWB_OBSERVERS,
    RWB_VISITS = RWB_GEOMETRIES * RWB_PER_GEOMETRY,
};

struct boundary_packet {
    uint32_t magic, version, profile, stride, count, flags, elapsed, primer;
    uint32_t origin[RWB_GEOMETRIES], vi[3];
    struct row rows[RWB_VISITS];
};

#define BOUNDARY (*(struct boundary_packet *)ACCU_SCRATCH(probe_packet))

_Static_assert(sizeof(BOUNDARY) <= ACCU_probe_packet_BYTES &&
               offsetof(struct boundary_packet, rows) == 140, "RWB1 packet bounds");
_Static_assert(REGION_A - GUARD_BYTES >= ACCU_EXPANSION_FIXTURE_BASE &&
               REGION_A + PAGE + 6 * RWB_BYTES + GUARD_BYTES <= ACCU_EXPANSION_FIXTURE_END,
               "RWB1 guarded physical destinations");

extern const uint32_t rsw_primer_base[], rsw_prepared_primer[];
extern const uint32_t rsw_first_local[], rsw_second_local[], rsw_third_local[];

static void patch_sampler(const uint32_t *slot, uint32_t word)
{
    void *const address = (void *)(RSW_CODE + (uintptr_t)slot - (uintptr_t)rsw_image);
    accu_install_code(address, &word, sizeof word);
}

static void install_boundary_sampler(size_t bytes, unsigned local)
{
    accu_install_code(CODE, rsw_image, bytes);
    patch_sampler(rsw_primer_base, *rsw_prepared_primer);
    patch_sampler(rsw_first_local, (*rsw_first_local & 0xffff0000u) | local);
    patch_sampler(rsw_second_local, (*rsw_second_local & 0xffff0000u) | local);
    patch_sampler(rsw_third_local, (*rsw_third_local & 0xffff0000u) | local);
}

static void boundary_capture(struct accu_result *result)
{
    (void)result;
    BOUNDARY.elapsed = TICKS_READ() - BOUNDARY.elapsed;
    accu_probe_capture(ID, &BOUNDARY, offsetof(struct boundary_packet, rows) +
                                   BOUNDARY.count * sizeof *BOUNDARY.rows);
}

static void boundary_measure(struct row *r, struct boundary_geometry g, uint32_t origin)
{
    const unsigned rows = RWB_BYTES / g.width;
    const bool queued = r->cell % RWB_PER_GEOMETRY < PHASES;
    r->schedule = queued ? QUEUE_TIGHT : SINGLE_QUIET;
    WORK = (struct work){
        .dest = REGION_A + g.offset, .command = ((uint32_t)g.skip << 20) |
                                              ((rows - 1) << 12) | (g.width - 1),
        .bytes = rows * (g.width + g.skip), .delay = queued ? 0 : 28000,
        .descriptors = queued ? 3 : 1, .phase = r->cell % PHASES,
        .primer_word = 0xa0000000u | (RWB_PRIMER + 8),
    };
    measure_plan(r, origin, g.local, RWB_PRIMER);
}

static struct row *boundary_at(unsigned cell, bool reverse)
{
    return &BOUNDARY.rows[reverse ? RWB_VISITS - 1 - cell : cell];
}

static void boundary_grade(bool reverse)
{
    /* Count at the first FULL fall, from FULL fall to FULL fall, from
       the second FULL fall to BUSY clear, and at the quiet BUSY fall.
       Row-offset recurrence and CPU observation both affect service. */
    static const uint16_t duration[RWB_GEOMETRIES][4] = {
        {28680, 28750, 28690, 28695}, {29085, 29150, 29165, 29090},
        {29320, 29360, 29320, 29300}, {28680, 28735, 28715, 28690},
        {29700, 29850, 29860, 29720}, {29310, 29330, 29365, 29295},
        {28700, 28725, 28695, 28720}, {29795, 29765, 29700, 29710},
        {29305, 29375, 29360, 29295}, {29335, 29325, 29435, 29300},
        {29080, 29155, 29170, 29090}, {29690, 29855, 29860, 29720},
        {29080, 29150, 29165, 29085}, {29305, 29320, 29355, 29295},
        {29355, 29400, 29425, 29360}, {29355, 29400, 29425, 29360},
        {30520, 30230, 30190, 30195}, {31105, 30560, 30745, 30575},
        {28885, 28945, 28955, 28900}, {28985, 29035, 29045, 29005},
        {28700, 28725, 28695, 28720}, {29230, 29225, 29225, 29180},
        {29080, 29155, 29170, 29090}, {29795, 29765, 29700, 29710},
    };
    for (unsigned i = 0; i < RWB_VISITS; ++i) {
        struct row *const r = &BOUNDARY.rows[i];
        if (r->flags)
            continue;
        const uint16_t *const center = duration[r->cell / RWB_PER_GEOMETRY];
        const struct work *w = &r->clock;
        const bool queued = w->descriptors == 3;
        if (!overlaps(first_service(r), center[queued ? 0 : 3], 125))
            r->flags |= BAD_TIMING;
        if (queued) {
            const struct span release0 = retirement(w->full_last[0], w->full_free[0]);
            const struct span release1 = retirement(w->full_last[1], w->full_free[1]);
            const struct span idle = retirement(w->busy_last, w->busy_free);
            if (!overlaps(interval(release0, release1), center[1], 125) ||
                !overlaps(interval(release1, idle), center[2], 125) ||
                !overlaps(interval(w->full_free[0], w->offer[2]), 14, 12))
                r->flags |= BAD_TIMING;
        }
    }

    /* Check the measured transitions against their immediately adjacent
       or fixed-phase controls. Every launch phase has its own verdict. */
    static const struct {
        uint8_t high, low;
        int16_t queue, quiet;
    } contrasts[] = {
        {3, 0, 0, 0},         /* aligned 0x080 − 0x000 */
        {3, 2, -640, -610},   /* 0x080 − 0x078 */
        {4, 3, 1020, 1030},   /* 0x088 − 0x080 */
        {6, 5, -610, -575},   /* 0x400 − 0x3f8 */
        {7, 6, 1100, 985},    /* 0x408 − 0x400 */
        {12, 10, 0, 0},       /* 1 KiB alternating offsets */
        {16, 14, 1165, 835},  /* 1 KiB fixed offsets with SKIP */
        {21, 18, 345, 280},   /* 4 KiB rows */
        {22, 1, 0, 0},        /* DMEM − IMEM at 0x008 */
        {23, 7, 0, 0},        /* DMEM − IMEM at 0x408 */
    };
    for (unsigned d = 0; d < sizeof contrasts / sizeof *contrasts; ++d) {
        for (unsigned slot = 0; slot < RWB_PER_GEOMETRY; ++slot) {
            struct row *const high = boundary_at(contrasts[d].high * RWB_PER_GEOMETRY + slot, reverse);
            const struct row *const low = boundary_at(contrasts[d].low * RWB_PER_GEOMETRY + slot, reverse);
            if ((high->flags | low->flags) & ~BAD_TIMING)
                continue;
            const struct count_band a = interval(high->clock.bank, high->clock.offer[0]);
            const struct count_band b = interval(low->clock.bank, low->clock.offer[0]);
            const int32_t center = slot < PHASES ? contrasts[d].queue : contrasts[d].quiet;
            if (a.lo > b.hi || b.lo > a.hi)
                high->flags |= BAD_PHASE;
            else if (!overlaps(difference(first_service(high), first_service(low)), center, 125))
                high->flags |= BAD_TIMING;
        }
    }
    for (unsigned i = 0; i < RWB_VISITS; ++i)
        BOUNDARY.flags |= BOUNDARY.rows[i].flags;
}

void accu_rdk_sp_write_boundary(struct accu_result *result, unsigned arg)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }

    const bool reverse = arg == LRP_RDK_BOUNDARY_REVERSE;
    const size_t code_bytes = (uintptr_t)rsw_image_end - (uintptr_t)rsw_image;
    accu_probe_clear_buffers(&BOUNDARY, sizeof BOUNDARY);
    BOUNDARY.magic = RWB_MAGIC;
    BOUNDARY.version = 1;
    BOUNDARY.profile = arg;
    BOUNDARY.stride = sizeof *BOUNDARY.rows;
    BOUNDARY.primer = RWB_PRIMER;
    BOUNDARY.elapsed = TICKS_READ();
    accu_after_cleanup(boundary_capture);

    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    if (code_bytes > RSW_CODE_BYTES || !(*ri & RI_AUTO) || accu_refresh_devices_busy())
        goto bad_setup;
    if (!accu_probe_claim_rdp_sp_video(result)) {
        BOUNDARY.flags = BAD_SETUP;
        return;
    }
    if (!accu_probe_quiet_ntsc_video())
        goto bad_setup;
    BOUNDARY.vi[0] = vi[0];
    BOUNDARY.vi[1] = vi[9];
    BOUNDARY.vi[2] = vi[10];
    if (BOUNDARY.vi[0] || BOUNDARY.vi[1] || BOUNDARY.vi[2] != 0x03ff0000)
        goto bad_setup;

    volatile uint32_t *const dmem = (void *)0xa4000000u;
    for (unsigned i = 0; i < LOCAL; i += 4) {
        imem[i / 4] = source_word(i);
        dmem[i / 4] = source_word(i);
    }
    for (unsigned i = 0; i < RWB_VISITS; ++i) {
        const unsigned cell = reverse ? RWB_VISITS - 1 - i : i;
        const unsigned geometry = cell / RWB_PER_GEOMETRY;
        const struct boundary_geometry g = boundary_geometries[geometry];
        if (i % RWB_PER_GEOMETRY == 0) {
            if (!accu_rdp_entry_phase(&BOUNDARY.origin[geometry]))
                break;
            install_boundary_sampler(code_bytes, g.local);
        }
        struct row *const r = &BOUNDARY.rows[BOUNDARY.count++];
        r->cell = cell;
        boundary_measure(r, g, BOUNDARY.origin[geometry]);
        BOUNDARY.flags |= r->flags;
        if (!r->clock.done || r->after.full || r->after.busy)
            break;
    }
    if (BOUNDARY.count == RWB_VISITS) {
        boundary_grade(reverse);
        accu_exact_scored(result, BOUNDARY.flags, BAD_TIMING);
        return;
    }

bad_setup:
    BOUNDARY.flags |= BAD_SETUP;
    accu_exact_scored(result, BOUNDARY.flags, BAD_TIMING);
}
