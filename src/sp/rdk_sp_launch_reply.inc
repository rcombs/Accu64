/* RPL1 takes one trip through the RPF1 FULL loop. Matched NOPs
   isolate each step of the second SP setup while the first
   descriptor is active. The final gap allows both to retire. */
enum {
    RPL_MAGIC = 0x52504c31, /* RPL1 */
    RPL_HEIGHT = 128,
    RPL_LOCAL_WRITE = 1, RPL_DRAM_WRITE = 2, RPL_LENGTH_WRITE = 4,
    RPL_ADDRESS = RPL_LOCAL_WRITE | RPL_DRAM_WRITE, RPL_LAUNCH = RPL_ADDRESS | RPL_LENGTH_WRITE,
    RPL_SECOND_SHIFT = 3,
};
enum launch_mode { LAUNCH_NONE, LAUNCH_FIRST, LAUNCH_LOCAL, LAUNCH_ADDRESSES, LAUNCH_BOTH, LAUNCH_SECOND };

static const uint8_t launch_writes[] = {
    0,
    RPL_LAUNCH,
    RPL_LAUNCH | (RPL_LOCAL_WRITE << RPL_SECOND_SHIFT),
    RPL_LAUNCH | (RPL_ADDRESS << RPL_SECOND_SHIFT),
    RPL_LAUNCH | (RPL_LAUNCH << RPL_SECOND_SHIFT),
    RPL_ADDRESS | (RPL_LAUNCH << RPL_SECOND_SHIFT),
};
static const uint32_t launch_gaps[] = {0, 4, 8, 16, 24, 32, 48, 64, RSW_LAUNCH_SHORT_CYCLES, RSW_LAUNCH_IDLE_CYCLES};
static const uint8_t launch_short_cuts[] = {0, 2, 3, 5, 7, 8, 9};
static const uint16_t launch_short_widths[] = {16, 32};
enum {
    RPL_MODES = sizeof launch_writes / sizeof *launch_writes,
    RPL_GAPS = sizeof launch_gaps / sizeof *launch_gaps,
    RPL_SHORT_CUTS = sizeof launch_short_cuts / sizeof *launch_short_cuts,
    RPL_LONG_GROUPS = RPL_GAPS * RPL_MODES,
    RPL_GROUPS = RPL_LONG_GROUPS + (sizeof launch_short_widths / sizeof *launch_short_widths) * RPL_SHORT_CUTS * RPL_MODES,
    RPL_VISITS = RPL_GROUPS * PHASES,
};

struct launch_arm { unsigned width, gap, writes; };
struct launch_reply_row {
    struct cadence_row cadence;
    uint32_t width, gap, writes;
};
struct launch_reply_packet {
    uint32_t magic, version, profile, stride, count, flags, elapsed, code, primer, vi[3];
    uint32_t origin[RPL_GROUPS];
    struct launch_reply_row rows[RPL_VISITS];
};
#define LAUNCH_REPLY (*(struct launch_reply_packet *)ACCU_SCRATCH(probe_packet))
_Static_assert(sizeof LAUNCH_REPLY <= ACCU_probe_packet_BYTES &&
               offsetof(struct launch_reply_packet, rows) == 48 + 4 * RPL_GROUPS &&
               sizeof(struct launch_reply_row) == 284 && RPL_HEIGHT * PAGE == RWB_BYTES,
               "RPL1 packet and guarded destination layout");

extern const uint32_t rsw_warm_extent[], rsw_full_prepare[];
extern const uint32_t rsw_launch_short_end[], rsw_launch_idle[], rsw_launch_end[];

static struct launch_arm launch_plan(unsigned group)
{
    const unsigned writes = launch_writes[group % RPL_MODES];
    if (group < RPL_LONG_GROUPS)
        return (struct launch_arm){PAGE, launch_gaps[group / RPL_MODES], writes};
    const unsigned cut = (group - RPL_LONG_GROUPS) / RPL_MODES;
    return (struct launch_arm){launch_short_widths[cut / RPL_SHORT_CUTS],
                               launch_gaps[launch_short_cuts[cut % RPL_SHORT_CUTS]], writes};
}

static unsigned launch_mask(unsigned writes)
{
    return ((writes & RPL_LENGTH_WRITE) != 0) |
           (((writes >> RPL_SECOND_SHIFT) & RPL_LENGTH_WRITE) != 0) << 1;
}

static void launch_install(size_t bytes, struct launch_arm arm)
{
    cadence_install(bytes, (struct cadence_arm){1, CAD_FULL, 2});
    const uint32_t *const start[] = {rsw_first_local_setup, rsw_second_local_setup};
    const uint32_t *const offer[] = {rsw_first_local_offer, rsw_second_local_offer};
    for (unsigned i = 0; i < 2; ++i) {
        const unsigned writes = arm.writes >> (i * RPL_SECOND_SHIFT);
        if (!(writes & RPL_LOCAL_WRITE))
            patch_sampler(start[i], 0);
        if (!(writes & RPL_DRAM_WRITE))
            patch_sampler(start[i] + 1, 0);
        if (!(writes & RPL_LENGTH_WRITE))
            patch_sampler(offer[i], 0);
    }
    /* Every arm warms the same larger image, including the zero cut.
       The branch replaces an initialization overwritten by the one-
       trip loop, leaving its original budget and opening slots intact. */
    patch_sampler(rsw_warm_extent, (*rsw_warm_extent & 0xffff0000u) | bytes);
    if (arm.gap) {
        const uintptr_t entry = arm.gap == RSW_LAUNCH_IDLE_CYCLES ? (uintptr_t)rsw_launch_idle :
                                (uintptr_t)rsw_launch_short_end - (arm.gap - 2) * sizeof(uint32_t);
        const unsigned distance = (entry - (uintptr_t)rsw_full_prepare) / sizeof(uint32_t) - 1;
        patch_sampler(rsw_full_prepare, 0x10000000u | (distance & 0xffffu));
    }
}

static void launch_verify(struct row *sample, const uint32_t *ram, unsigned mask, unsigned width)
{
    const uint32_t base = sample->clock.dest - GUARD_BYTES;
    const unsigned bytes = 2 * RWB_BYTES + 2 * GUARD_BYTES;
    uint32_t signature = 0x216146b3u;
    for (unsigned i = 0; i < bytes; i += 4) {
        const unsigned offset = i - GUARD_BYTES;
        const unsigned slot = offset / RWB_BYTES;
        const unsigned row = offset % RWB_BYTES / PAGE;
        const unsigned column = offset % PAGE;
        const bool written = slot < 2 && (mask & (1u << slot)) && column < width;
        const uint32_t expected = written ? source_word(row * width + column) : seed_word(base + i);
        if (!verify_word(sample, base + i, ram[i / 4], expected))
            return;
        if (written)
            signature = (signature >> 1 | signature << 31) ^ expected;
    }
    sample->hash = signature;
    for (unsigned i = 0; i < LOCAL; i += 4)
        if (!verify_word(sample, 0xa4001000u + i, imem[i / 4], source_word(i)))
            return;
}

static void launch_measure(struct launch_reply_row *r, struct launch_arm arm, uint32_t origin)
{
    struct cadence_row *const cadence = &r->cadence;
    struct row *const sample = &cadence->sample;
    const unsigned mask = launch_mask(arm.writes);
    const bool idle = arm.gap == RSW_LAUNCH_IDLE_CYCLES;
    /* RSP Programmer's Guide pp. 83–84. SKIP holds the second
       starting address fixed even for the contained short rows. */
    WORK = (struct work){
        .dest = REGION_A, .bytes = RWB_BYTES, .phase = sample->cell % PHASES,
        .command = ((PAGE - arm.width) << 20) | ((RPL_HEIGHT - 1) << 12) | (arm.width - 1),
        .descriptors = (mask & 1) + (mask >> 1), .primer_word = 0xa0000000u | (RWB_PRIMER + 8),
    };
    r->width = arm.width;
    r->gap = arm.gap;
    r->writes = arm.writes;
    cadence->polls = 1;
    sample->schedule = CAD_FULL;
    sample->before = snapshot();
    cadence->start_local = sp[0] & 0x1ff8;
    cadence->start_dram = sp[1];
    const uint32_t seed_start = WORK.dest - GUARD_BYTES;
    const uint32_t seed_bytes = 2 * RWB_BYTES + 2 * GUARD_BYTES;
    uint32_t *const ram = accu_expansion_workspace(seed_start, seed_bytes);
    if (!ram || !quiet(sample->before)) {
        sample->flags = BAD_SETUP;
        return;
    }
    for (unsigned i = 0; i < seed_bytes; i += 4)
        ram[i / 4] = seed_word(seed_start + i);
    data_cache_hit_writeback_invalidate(ram, seed_bytes);

    /* RSW1 preloads the plan and warms the entire image before BANK
       and DPC gating. The offers, delay and single FULL bracket use
       only registers until the shared epilogue publishes the result. */
    ((void (*)(struct work *, uint32_t))CODE)(&WORK, origin);
    cadence->live_full = sp[5];
    cadence->live_busy = sp[6];
    const bool drained = cadence_drain();
    sample->after = snapshot();
    sample->mem_addr = sp[0] & 0x1ff8;
    sample->dram_addr = sp[1];
    sample->clock = WORK;
    if (!drained || !quiet(sample->after)) {
        sample->flags = BAD_STATE;
        return;
    }
    const struct work *const w = &sample->clock;
    grade_opening(sample, w, origin);
    const struct span poll = w->first_poll;
    const struct span end = w->full_free[0];
    const unsigned want_full = mask == 3 && !idle;
    const unsigned want_busy = mask != 0 && !idle;
    if (!observed(w->offer[0]) || !observed(w->offer[1]) || !before(w->offer[0], w->offer[1]) ||
        !observed(poll) || !before(w->offer[1], poll) || w->remaining[0] || w->done != want_full ||
        cadence->live_full != want_full || cadence->live_busy != want_busy ||
        poll.lo != end.lo || poll.hi != end.hi || w->full_last[0].lo != end.lo || w->full_last[0].hi != end.hi ||
        poll.hi - w->offer[0].lo > arm.gap / 2 + 256)
        sample->flags |= BAD_OBSERVATION;
    const uint32_t dram = mask ? w->dest + (mask >= 2 ? 2 : 1) * RWB_BYTES - (PAGE - arm.width) : cadence->start_dram;
    const uint32_t local = mask ? LOCAL | ((arm.width * RPL_HEIGHT) & (LOCAL - 1)) : cadence->start_local;
    /* A partial second setup leaves the first command's terminal
       cursors after retirement. Only WR_LEN commits a descriptor. */
    if (sample->after.current != sample->before.current || sample->after.status != sample->before.status ||
        ((sample->after.mi ^ sample->before.mi) & ~MI_INTERRUPT_VI) ||
        sample->mem_addr != local || sample->dram_addr != dram)
        sample->flags |= BAD_STATE;
    if (w->primer_word != seed_word(RWB_PRIMER))
        sample->flags |= BAD_DATA;
    launch_verify(sample, ram, mask, arm.width);
}

static struct launch_reply_row *launch_at(unsigned group, unsigned phase, bool reverse)
{
    const unsigned cell = group * PHASES + phase;
    return &LAUNCH_REPLY.rows[reverse ? RPL_VISITS - 1 - cell : cell];
}

static void launch_grade_reply(struct launch_reply_row *r, unsigned mode)
{
    static const uint8_t early[][RPL_MODES] = {
        {11, 13, 18, 25, 29, 23},
        {11, 13, 16, 23, 27, 21},
        {11, 11, 14, 21, 25, 19},
        {11, 11, 11, 17, 21, 15},
        {11, 13, 13, 13, 17, 13},
        {11, 11, 11, 11, 13, 11},
    };
    struct row *const sample = &r->cadence.sample;
    const struct work *const w = &sample->clock;
    const struct span read = w->first_poll;
    if (w->offer[0].hi - w->offer[0].lo != 1 || w->offer[1].lo - w->offer[0].hi != 6 ||
        w->offer[1].hi - w->offer[1].lo != 1 || read.lo - w->offer[1].hi != 4 + r->gap / 2) {
        sample->flags |= BAD_TIMING;
        return;
    }

    /* Each calibrated reply allows the two integer Count readings
       from its half-cycle quantization. Later active cuts can meet
       new DMA beats and retain their reply durations as observations. */
    unsigned low;
    if (r->gap <= 32) {
        const unsigned cut = r->gap <= 8 ? r->gap / 4 : r->gap / 8 + 1;
        low = early[cut][mode];
        if (r->width != PAGE &&
            (mode == LAUNCH_BOTH || (r->gap == 32 && mode != LAUNCH_NONE) ||
             (r->gap == 16 && (mode == LAUNCH_FIRST || mode == LAUNCH_LOCAL))))
            low += 2;
    } else if (mode == LAUNCH_NONE || r->gap == RSW_LAUNCH_IDLE_CYCLES) {
        low = 11;
    } else {
        return;
    }
    if (read.hi - read.lo < low || read.hi - read.lo > low + 1)
        sample->flags |= BAD_TIMING;
}

static void launch_grade(bool reverse)
{
    static const uint8_t compare[][2] = {
        {LAUNCH_FIRST, LAUNCH_NONE}, {LAUNCH_LOCAL, LAUNCH_FIRST},
        {LAUNCH_ADDRESSES, LAUNCH_LOCAL}, {LAUNCH_BOTH, LAUNCH_ADDRESSES},
        {LAUNCH_BOTH, LAUNCH_SECOND}, {LAUNCH_SECOND, LAUNCH_NONE},
    };
    for (unsigned group = 0; group < RPL_GROUPS; ++group) {
        for (unsigned phase = 0; phase < PHASES; ++phase) {
            struct launch_reply_row *const r = launch_at(group, phase, reverse);
            if (!r->cadence.sample.flags)
                launch_grade_reply(r, group % RPL_MODES);
            LAUNCH_REPLY.flags |= r->cadence.sample.flags;
        }
    }
    for (unsigned group = 0; group < RPL_GROUPS; group += RPL_MODES) {
        for (unsigned phase = 0; phase < PHASES; ++phase) {
            for (unsigned i = 0; i < sizeof compare / sizeof *compare; ++i) {
                struct row *const high = &launch_at(group + compare[i][0], phase, reverse)->cadence.sample;
                const struct row *const low = &launch_at(group + compare[i][1], phase, reverse)->cadence.sample;
                if (!((high->flags | low->flags) & ~BAD_TIMING) && !rearm_matched(high, low)) {
                    high->flags |= BAD_PHASE;
                    LAUNCH_REPLY.flags |= BAD_PHASE;
                }
                if ((high->flags | low->flags) & ~BAD_TIMING)
                    continue;
                const struct span a = high->clock.first_poll;
                const struct span b = low->clock.first_poll;
                const struct count_band contrast = difference(cadence_ticks(a.lo, a.hi), cadence_ticks(b.lo, b.hi));
                const unsigned gap = launch_at(group, phase, reverse)->gap;
                /* The zero-gap setup increments after FIRST and
                   the isolated second launch all exceed Count's
                   endpoint uncertainty. The retired controls agree. */
                if ((!gap && i != 0 && contrast.lo <= 0) ||
                    (gap == RSW_LAUNCH_IDLE_CYCLES && !overlaps(contrast, 0, 0))) {
                    high->flags |= BAD_TIMING;
                    LAUNCH_REPLY.flags |= BAD_TIMING;
                }
            }
        }
    }
}

static void launch_capture(struct accu_result *result)
{
    (void)result;
    LAUNCH_REPLY.elapsed = TICKS_READ() - LAUNCH_REPLY.elapsed;
    accu_probe_capture(ID, &LAUNCH_REPLY, offsetof(struct launch_reply_packet, rows) +
                                         LAUNCH_REPLY.count * sizeof *LAUNCH_REPLY.rows);
}

void accu_rdk_sp_launch_reply(struct accu_result *result, unsigned arg)
{
    const bool reverse = arg == LRP_RDK_LAUNCH_REVERSE;
    const size_t code_bytes = (uintptr_t)rsw_launch_end - (uintptr_t)rsw_image;
    accu_probe_clear_buffers(&LAUNCH_REPLY, sizeof LAUNCH_REPLY);
    LAUNCH_REPLY.magic = RPL_MAGIC;
    LAUNCH_REPLY.version = 1;
    LAUNCH_REPLY.profile = arg;
    LAUNCH_REPLY.stride = sizeof *LAUNCH_REPLY.rows;
    LAUNCH_REPLY.elapsed = TICKS_READ();
    LAUNCH_REPLY.code = RSW_CODE;
    LAUNCH_REPLY.primer = RWB_PRIMER;
    accu_after_cleanup(launch_capture);

    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    if (code_bytes > RSW_CODE_BYTES || !(*ri & RI_AUTO) || accu_refresh_devices_busy())
        goto bad_setup;
    if (!accu_probe_claim_rdp_sp_video(result)) {
        LAUNCH_REPLY.flags = BAD_SETUP;
        return;
    }
    if (!accu_probe_quiet_ntsc_video())
        goto bad_setup;
    LAUNCH_REPLY.vi[0] = vi[0];
    LAUNCH_REPLY.vi[1] = vi[9];
    LAUNCH_REPLY.vi[2] = vi[10];
    if (LAUNCH_REPLY.vi[0] || LAUNCH_REPLY.vi[1] || LAUNCH_REPLY.vi[2] != 0x03ff0000)
        goto bad_setup;

    for (unsigned i = 0; i < LOCAL; i += 4)
        imem[i / 4] = source_word(i);
    for (unsigned i = 0; i < RPL_VISITS; ++i) {
        const unsigned cell = reverse ? RPL_VISITS - 1 - i : i;
        const unsigned group = cell / PHASES;
        const struct launch_arm arm = launch_plan(group);
        if (i % PHASES == 0) {
            if (!accu_rdp_entry_phase(&LAUNCH_REPLY.origin[group]))
                break;
            launch_install(code_bytes, arm);
        }
        struct launch_reply_row *const r = &LAUNCH_REPLY.rows[LAUNCH_REPLY.count++];
        r->cadence.sample.cell = cell;
        launch_measure(r, arm, LAUNCH_REPLY.origin[group]);
        LAUNCH_REPLY.flags |= r->cadence.sample.flags;
        if (r->cadence.sample.flags & (BAD_SETUP | BAD_STATE))
            break;
    }
    if (LAUNCH_REPLY.count == RPL_VISITS) {
        launch_grade(reverse);
        accu_exact_scored(result, LAUNCH_REPLY.flags, BAD_TIMING);
        return;
    }

bad_setup:
    LAUNCH_REPLY.flags |= BAD_SETUP;
    accu_exact_scored(result, LAUNCH_REPLY.flags, BAD_TIMING);
}
