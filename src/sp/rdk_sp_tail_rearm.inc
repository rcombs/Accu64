/* Keep the source and destination stride fixed while moving
   the short row fragment relative to the external 2 KiB boundary. */
enum { RWT_HEIGHT = 128, RWT_ROW_STRIDE = PAGE };

struct rearm_geometry { uint16_t offset, width, delay; };

#define RWT_PAIR(offset) {offset, 2048, 28000}, {128 + (offset), 2048, 28000}
static const struct rearm_geometry rearm_geometries[] = {
    RWT_PAIR(0), RWT_PAIR(8), RWT_PAIR(16), RWT_PAIR(24), RWT_PAIR(32), RWT_PAIR(48),
    RWT_PAIR(64), RWT_PAIR(96), RWT_PAIR(112), RWT_PAIR(120), {0x408, 2048, 28000},
    /* At 0x408 a 1 KiB row crosses the seam by one beat. The final
       group changes the payload by one beat on each side of 128. */
    {0, 1024, 13000}, {8, 1024, 13000}, {0x408, 1024, 13000},
    {0, 120, 1024}, {0, 128, 1024}, {0, 136, 1024},
    /* The paired difference shrinks between 64 and 96 bytes. */
    RWT_PAIR(72), RWT_PAIR(80), RWT_PAIR(88),
};
#undef RWT_PAIR

/* Tight three-descriptor visits cover the first fragment lengths, the
   approach to the 128-byte boundary and the established 0x408 control. */
static const uint8_t rearm_tight[] = {0, 1, 2, 3, 4, 5, 18, 19, 20};
enum {
    RWT_QUIET = sizeof rearm_geometries / sizeof *rearm_geometries,
    RWT_GROUPS = RWT_QUIET + sizeof rearm_tight / sizeof *rearm_tight,
    RWT_VISITS = RWT_GROUPS * PHASES,
};

struct rearm_packet {
    uint32_t magic, version, profile, stride, count, flags, elapsed, primer;
    uint32_t origin[RWT_GROUPS], vi[3];
    struct row rows[RWT_VISITS];
};
#define REARM (*(struct rearm_packet *)ACCU_SCRATCH(probe_packet))

_Static_assert(sizeof(REARM) <= ACCU_probe_packet_BYTES &&
               offsetof(struct rearm_packet, rows) == 44 + 4 * RWT_GROUPS &&
               RWT_ROW_STRIDE * RWT_HEIGHT == RWB_BYTES,
               "RWB1 tail rearm packet and guarded destinations");

static void rearm_capture(struct accu_result *result)
{
    (void)result;
    REARM.elapsed = TICKS_READ() - REARM.elapsed;
    accu_probe_capture(ID, &REARM, offsetof(struct rearm_packet, rows) + REARM.count * sizeof *REARM.rows);
}

static void rearm_measure(struct row *r, unsigned group, uint32_t origin)
{
    const bool tight = group >= RWT_QUIET;
    const unsigned geometry = tight ? rearm_tight[group - RWT_QUIET] : group;
    const struct rearm_geometry arm = rearm_geometries[geometry];
    /* RSP Programmer's Guide pp. 83–84. When the payload is
       shortened, SKIP preserves the same 2 KiB stride. */
    const uint32_t skip = RWT_ROW_STRIDE - arm.width;
    r->schedule = tight ? QUEUE_TIGHT : SINGLE_QUIET;
    WORK = (struct work){
        .dest = REGION_A + arm.offset,
        .command = (skip << 20) | ((RWT_HEIGHT - 1) << 12) | (arm.width - 1),
        .bytes = RWT_ROW_STRIDE * RWT_HEIGHT, .delay = tight ? 0 : arm.delay,
        .descriptors = tight ? 3 : 1, .phase = r->cell % PHASES,
        .primer_word = 0xa0000000u | (RWB_PRIMER + 8),
    };
    measure_plan(r, origin, LOCAL, RWB_PRIMER);
}

static struct row *rearm_at(unsigned group, unsigned phase, bool reverse)
{
    const unsigned cell = group * PHASES + phase;
    return &REARM.rows[reverse ? RWT_VISITS - 1 - cell : cell];
}

static bool rearm_matched(const struct row *a, const struct row *b)
{
    const struct count_band left = interval(a->clock.bank, a->clock.offer[0]);
    const struct count_band right = interval(b->clock.bank, b->clock.offer[0]);
    return left.lo <= right.hi && right.lo <= left.hi;
}

static void rearm_grade(bool reverse)
{
    /* Per-descriptor Count windows from the reciprocal scopes.
       Each visit must intersect its own window with both raw ends. */
    static const uint16_t late[RWT_QUIET] = {
        28695, 28690, 29085, 29720, 29000, 29605, 28905, 29475, 28905, 29365,
        28905, 29190, 28905, 29015, 29005, 29015, 29185, 29185, 29300, 29295,
        29710, 14695, 14695, 15090, 2330, 2425, 3125,
        28905, 28905, 28905, 28905, 28905, 28905,
    };
    static const uint16_t tight[][3] = {
        {28680, 28745, 28685}, {28680, 28735, 28715}, {29085, 29150, 29175},
        {29700, 29855, 29860}, {28990, 29080, 29080}, {29640, 29855, 29805},
        {29320, 29360, 29320}, {29310, 29315, 29345}, {29795, 29765, 29700},
    };
    _Static_assert(sizeof tight / sizeof *tight == sizeof rearm_tight / sizeof *rearm_tight,
                   "one timing triple per tight geometry");

    for (unsigned i = 0; i < RWT_VISITS; ++i) {
        struct row *const r = &REARM.rows[i];
        const unsigned group = r->cell / PHASES;
        if (r->flags)
            continue;
        if (group < RWT_QUIET) {
            if (!overlaps(first_service(r), late[group], 96))
                r->flags |= BAD_TIMING;
            continue;
        }
        const uint16_t *const center = tight[group - RWT_QUIET];
        const struct work *const w = &r->clock;
        const struct span first = retirement(w->full_last[0], w->full_free[0]);
        const struct span second = retirement(w->full_last[1], w->full_free[1]);
        const struct span idle = retirement(w->busy_last, w->busy_free);
        if (!overlaps(first_service(r), center[0], 96) ||
            !overlaps(interval(first, second), center[1], 96) ||
            !overlaps(interval(second, idle), center[2], 96) ||
            !overlaps(interval(w->full_free[0], w->offer[2]), 14, 12))
            r->flags |= BAD_TIMING;
    }

    /* Check selected contrasts at the same DPC phase and only with
       a common BANK-to-offer interval. CPU polling counts are raw. */
    static const struct { uint8_t high, low; int16_t center; } pairs[] = {
        {1, 0, 0}, {3, 2, 635}, {5, 4, 610}, {13, 12, 110},
        {28, 27, 0}, {30, 29, 0}, {32, 31, 0}, {19, 18, 0}, {20, 3, -12},
        {22, 21, 0}, {23, 22, 395}, {25, 24, 95}, {26, 25, 700},
        {RWT_QUIET + 3, RWT_QUIET + 2, 620},
        {RWT_QUIET + 7, RWT_QUIET + 6, -5},
    };
    for (unsigned phase = 0; phase < PHASES; ++phase) {
        for (unsigned pair = 0; pair < sizeof pairs / sizeof *pairs; ++pair) {
            struct row *const high = rearm_at(pairs[pair].high, phase, reverse);
            struct row *const low = rearm_at(pairs[pair].low, phase, reverse);
            if ((high->flags | low->flags) & ~BAD_TIMING)
                continue;
            if (!rearm_matched(high, low))
                high->flags |= BAD_PHASE;
            else if (!overlaps(difference(first_service(high), first_service(low)), pairs[pair].center, 50))
                high->flags |= BAD_TIMING;
        }

        /* Both width steps add one beat. The second step also adds a
           short packet without a page crossing inside the row. */
        struct row *const below = rearm_at(24, phase, reverse);
        struct row *const full = rearm_at(25, phase, reverse);
        struct row *const above = rearm_at(26, phase, reverse);
        if ((below->flags | full->flags | above->flags) & ~BAD_TIMING)
            continue;
        if (!rearm_matched(below, full) || !rearm_matched(full, above) || !rearm_matched(below, above))
            above->flags |= BAD_PHASE;
        else if (!overlaps(difference(difference(first_service(above), first_service(full)),
                                      difference(first_service(full), first_service(below))), 605, 80))
            above->flags |= BAD_TIMING;
    }
    for (unsigned i = 0; i < RWT_VISITS; ++i)
        REARM.flags |= REARM.rows[i].flags;
}

void accu_rdk_sp_tail_rearm(struct accu_result *result, unsigned arg)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }

    const bool reverse = arg == LRP_RDK_REARM_REVERSE;
    const size_t code_bytes = (uintptr_t)rsw_image_end - (uintptr_t)rsw_image;
    accu_probe_clear_buffers(&REARM, sizeof REARM);
    REARM.magic = RWB_MAGIC;
    REARM.version = 3;
    REARM.profile = arg;
    REARM.stride = sizeof *REARM.rows;
    REARM.primer = RWB_PRIMER;
    REARM.elapsed = TICKS_READ();
    accu_after_cleanup(rearm_capture);

    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    if (code_bytes > RSW_CODE_BYTES || !(*ri & RI_AUTO) || accu_refresh_devices_busy())
        goto bad_setup;
    if (!accu_probe_claim_rdp_sp_video(result)) {
        REARM.flags = BAD_SETUP;
        return;
    }
    if (!accu_probe_quiet_ntsc_video())
        goto bad_setup;
    REARM.vi[0] = vi[0];
    REARM.vi[1] = vi[9];
    REARM.vi[2] = vi[10];
    if (REARM.vi[0] || REARM.vi[1] || REARM.vi[2] != 0x03ff0000)
        goto bad_setup;

    volatile uint32_t *const dmem = (void *)0xa4000000u;
    for (unsigned i = 0; i < LOCAL; i += 4) {
        imem[i / 4] = source_word(i);
        dmem[i / 4] = source_word(i);
    }
    for (unsigned i = 0; i < RWT_VISITS; ++i) {
        const unsigned cell = reverse ? RWT_VISITS - 1 - i : i;
        const unsigned group = cell / PHASES;
        if (i % PHASES == 0) {
            if (!accu_rdp_entry_phase(&REARM.origin[group]))
                break;
            install_boundary_sampler(code_bytes, LOCAL);
        }
        struct row *const r = &REARM.rows[REARM.count++];
        r->cell = cell;
        rearm_measure(r, group, REARM.origin[group]);
        REARM.flags |= r->flags;
        if (!r->clock.done || r->after.full || r->after.busy)
            break;
    }
    if (REARM.count == RWT_VISITS) {
        rearm_grade(reverse);
        accu_exact_scored(result, REARM.flags, BAD_TIMING);
        return;
    }

bad_setup:
    REARM.flags |= BAD_SETUP;
    accu_exact_scored(result, REARM.flags, BAD_TIMING);
}
