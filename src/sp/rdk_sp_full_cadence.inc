/* RPF1 uses the RSW1 launch and first FULL loop. Change the bound
   in the installed image and take all measurements in registers. */
enum cadence_probe { CAD_NATURAL, CAD_FULL, CAD_BUSY, CAD_NOP };
struct cadence_arm { uint16_t polls; uint8_t probe, descriptors; };

static const uint16_t cadence_offsets[] = {0, 8, 136, 1032};
static const struct cadence_arm cadence_arms[] = {
    {1, CAD_NATURAL, 2}, {2, CAD_NATURAL, 2}, {4, CAD_NATURAL, 2},
    {16, CAD_NATURAL, 2}, {256, CAD_NATURAL, 2},
    {1, CAD_FULL, 0}, {1, CAD_FULL, 1}, {1, CAD_FULL, 2},
    {256, CAD_FULL, 0}, {256, CAD_FULL, 1}, {256, CAD_FULL, 2},
};
static const struct cadence_arm cadence_controls[] = {
    {256, CAD_BUSY, 0}, {256, CAD_BUSY, 1}, {256, CAD_BUSY, 2},
    {256, CAD_NOP, 0}, {256, CAD_NOP, 1}, {256, CAD_NOP, 2},
};
enum {
    CAD_MAGIC = 0x52504631, /* RPF1 */
    CAD_ARMS = sizeof cadence_arms / sizeof *cadence_arms,
    CAD_CONTROLS = sizeof cadence_controls / sizeof *cadence_controls,
    CAD_PLACEMENTS = sizeof cadence_offsets / sizeof *cadence_offsets,
    CAD_MAIN = CAD_PLACEMENTS * CAD_ARMS,
    CAD_GROUPS = CAD_MAIN + 2 * CAD_CONTROLS, CAD_VISITS = CAD_GROUPS * PHASES,
};

struct cadence_row {
    struct row sample;
    uint32_t polls, start_local, start_dram, live_full, live_busy;
};
struct cadence_packet {
    uint32_t magic, version, profile, stride, count, flags, elapsed, code, primer, vi[3];
    uint32_t origin[CAD_GROUPS];
    struct cadence_row rows[CAD_VISITS];
};
#define CADENCE (*(struct cadence_packet *)ACCU_SCRATCH(probe_packet))
_Static_assert(sizeof CADENCE <= ACCU_probe_packet_BYTES &&
               offsetof(struct cadence_packet, rows) == 48 + 4 * CAD_GROUPS &&
               sizeof(struct cadence_row) == 272, "RPF1 packet layout");
_Static_assert(RWB_PRIMER - GUARD_BYTES >= ACCU_EXPANSION_FIXTURE_BASE &&
               REGION_A + OFFSET_HIGH + 2 * RWB_BYTES + GUARD_BYTES <= ACCU_EXPANSION_FIXTURE_END,
               "RPF1 guarded destinations");

extern const uint32_t rsw_first_local_setup[], rsw_first_local_offer[];
extern const uint32_t rsw_second_local_setup[], rsw_second_local_offer[], rsw_choose_train[];
extern const uint32_t rsw_full_budget[], rsw_full_load[], rsw_full_clear_gate[];
extern const uint32_t rsw_save[], rsw_save_done[], rsw_poll_result[];

static struct cadence_arm cadence_plan(unsigned group, unsigned *offset)
{
    if (group < CAD_MAIN) {
        *offset = cadence_offsets[group / CAD_ARMS];
        return cadence_arms[group % CAD_ARMS];
    }
    const unsigned control = group - CAD_MAIN;
    *offset = control < CAD_CONTROLS ? cadence_offsets[0] : cadence_offsets[CAD_PLACEMENTS - 1];
    return cadence_controls[control % CAD_CONTROLS];
}

static void cadence_install(size_t bytes, struct cadence_arm arm)
{
    install_boundary_sampler(bytes, LOCAL);
    /* ORI t4,zero,budget occupies the first loop's original budget
       instruction. The normal FULL test and loop-carried state stay
       in place. The early-clear path also returns without a third offer. */
    patch_sampler(rsw_full_budget, 0x340c0000u | arm.polls);
    patch_sampler(rsw_third_local, 0x10000000u | ((rsw_save - rsw_third_local - 1) & 0xffffu));
    patch_sampler(rsw_third_local + 1, 0);
    patch_sampler(rsw_save_done, *rsw_poll_result);
    if (arm.probe == CAD_NATURAL)
        return;

    /* Match the instruction positions with only the setup writes
       suppressed. Keep the register branch untaken in each arm. */
    patch_sampler(rsw_choose_train, 0x10000000u | (*rsw_choose_train & 0xffffu));
    patch_sampler(rsw_full_clear_gate, 0x14000000u | (*rsw_full_clear_gate & 0xffffu));
    if (arm.descriptors == 0) {
        patch_sampler(rsw_first_local_setup, 0);
        patch_sampler(rsw_first_local_setup + 1, 0);
        patch_sampler(rsw_first_local_offer, 0);
    }
    if (arm.descriptors < 2) {
        patch_sampler(rsw_second_local_setup, 0);
        patch_sampler(rsw_second_local_setup + 1, 0);
        patch_sampler(rsw_second_local_offer, 0);
    }
    if (arm.probe == CAD_BUSY)
        patch_sampler(rsw_full_load, (*rsw_full_load & 0xffff0000u) | 24);
    if (arm.probe == CAD_NOP) {
        patch_sampler(rsw_full_load, 0);
        patch_sampler(rsw_save_done, *rsw_poll_result & ~0x001f0000u);
    }
}

static bool cadence_drain(void)
{
    const uint32_t start = TICKS_READ();
    while (TICKS_READ() - start < TICKS_FROM_MS(10))
        if (!sp[5] && !sp[6])
            return true;
    return false;
}

static void cadence_measure(struct cadence_row *r, unsigned offset, uint32_t origin, struct cadence_arm arm)
{
    struct row *const sample = &r->sample;
    WORK = (struct work){
        .dest = REGION_A + offset,
        /* RSP Programmer's Guide pp. 83–84. Count is 128 rows,
           length is 2048 bytes and SKIP is zero. */
        .command = (127u << 12) | 2047u,
        .bytes = RWB_BYTES, .descriptors = arm.descriptors, .phase = sample->cell % PHASES,
        .primer_word = 0xa0000000u | (RWB_PRIMER + 8),
    };
    r->polls = arm.polls;
    sample->schedule = arm.probe;
    sample->before = snapshot();
    r->start_local = sp[0];
    r->start_dram = sp[1];
    /* Seed the same extent in every visit. This also guards DMA
       descriptors whose writes were suppressed in the fixed loop. */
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
    if (RWB_PRIMER < seed_start)
        *(volatile uint32_t *)(uintptr_t)(0xa0000000u | RWB_PRIMER) = seed_word(RWB_PRIMER);

    /* Entry warms the complete cached image. Count, posted offers
       and all timed poll state live in GPRs until the last stamp. */
    ((void (*)(struct work *, uint32_t))CODE)(&WORK, origin);
    r->live_full = sp[5];
    r->live_busy = sp[6];
    const bool drained = cadence_drain();
    sample->after = snapshot();
    sample->mem_addr = sp[0] & 0x1ff8;
    sample->dram_addr = sp[1];
    sample->clock = WORK;
    const struct work *const w = &sample->clock;
    if (!drained || !quiet(sample->after)) {
        sample->flags = BAD_STATE;
        return;
    }
    grade_opening(sample, w, origin);
    const struct span last = w->full_free[0];
    const unsigned want_full = arm.descriptors == 2;
    const unsigned want_busy = arm.descriptors != 0;
    const unsigned value = arm.probe == CAD_NOP ? 0 : arm.probe == CAD_BUSY ? want_busy : want_full;
    if (!observed(w->offer[0]) || !observed(w->offer[1]) || !before(w->offer[0], w->offer[1]) ||
        !observed(w->first_poll) || !observed(last) || !before(w->offer[1], w->first_poll) ||
        w->remaining[0] || w->done != value || r->live_full != want_full || r->live_busy != want_busy ||
        w->full_last[0].lo != last.lo || w->full_last[0].hi != last.hi ||
        (arm.polls == 1 ? w->first_poll.lo != last.lo || w->first_poll.hi != last.hi :
                         !before(w->first_poll, last)) ||
        last.hi - w->offer[0].lo > 7000)
        sample->flags |= BAD_OBSERVATION;
    const unsigned local = want_busy ? LOCAL : r->start_local & 0x1ff8;
    const unsigned dram = want_busy ? w->dest + w->bytes * arm.descriptors : r->start_dram;
    if (sample->after.current != sample->before.current || sample->after.status != sample->before.status ||
        ((sample->after.mi ^ sample->before.mi) & ~MI_INTERRUPT_VI) ||
        sample->mem_addr != local || sample->dram_addr != dram)
        sample->flags |= BAD_STATE;
    if (w->primer_word != seed_word(RWB_PRIMER))
        sample->flags |= BAD_DATA;
    verify(sample, ram, LOCAL);
    for (unsigned i = GUARD_BYTES + w->bytes * arm.descriptors;
         i < seed_bytes && !(sample->flags & BAD_DATA); i += 4)
        if (!verify_word(sample, seed_start + i, ram[i / 4], seed_word(seed_start + i)))
            break;
}

/* Each Count read can be on either CPU half. Keep the full uncertainty
   of both sampled endpoints when pairing elapsed intervals. */
static struct count_band cadence_ticks(uint32_t start, uint32_t end)
{
    const int32_t ticks = (int32_t)(end - start);
    return (struct count_band){ticks - 1, ticks + 1};
}

static struct count_band cadence_openings(const struct cadence_row *r)
{
    return cadence_ticks(r->sample.clock.first_poll.lo, r->sample.clock.full_free[0].lo);
}

static struct cadence_row *cadence_at(unsigned group, unsigned phase, bool reverse)
{
    const unsigned cell = group * PHASES + phase;
    return &CADENCE.rows[reverse ? CAD_VISITS - 1 - cell : cell];
}

static void cadence_compare(struct cadence_row *r, const struct cadence_row *control, int center, int margin)
{
    if ((r->sample.flags | control->sample.flags) & ~BAD_TIMING)
        return;
    const struct work *const w = &r->sample.clock;
    const struct work *const ref = &control->sample.clock;
    const struct count_band age = interval(w->bank, w->opening);
    const struct count_band peer_age = interval(ref->bank, ref->opening);
    if (w->phase != ref->phase || age.lo > peer_age.hi || peer_age.lo > age.hi)
        r->sample.flags |= BAD_PHASE;
    else if (!overlaps(difference(cadence_openings(r), cadence_openings(control)), center, margin))
        r->sample.flags |= BAD_TIMING;
}

static void cadence_grade(bool reverse)
{
    /* Per-visit endpoint windows. One loop trip bounds the long
       comparison without treating a mean polling rate as a verdict. */
    static const int16_t opening_256[][CAD_PLACEMENTS] = {
        {4974, 4974, 4974, 4974}, {5132, 5183, 5142, 5093}, {5150, 5201, 5162, 5112},
    };
    static const int16_t closing_256[][CAD_PLACEMENTS] = {
        {4974, 4974, 4974, 4974}, {5130, 5181, 5142, 5091}, {5132, 5184, 5144, 5096},
    };
    static const unsigned first_low[] = {11, 13, 29};
    for (unsigned i = 0; i < CAD_VISITS; ++i) {
        struct cadence_row *const r = &CADENCE.rows[i];
        if (r->sample.flags)
            continue;
        const struct work *const w = &r->sample.clock;
        const unsigned group = r->sample.cell / PHASES;
        const unsigned placement = group < CAD_MAIN ? group / CAD_ARMS :
            group < CAD_MAIN + CAD_CONTROLS ? 0 : CAD_PLACEMENTS - 1;
        const struct span first = w->first_poll;
        const struct span last = w->full_free[0];
        const unsigned low = r->sample.schedule == CAD_NOP ? 1 : first_low[w->descriptors];
        const unsigned high = low + (r->sample.schedule != CAD_NOP);
        if (w->offer[0].hi - w->offer[0].lo != 1 || w->offer[1].lo - w->offer[0].hi != 6 ||
            w->offer[1].hi - w->offer[1].lo != 1 || first.lo - w->offer[1].hi != 4 ||
            first.hi - first.lo < low || first.hi - first.lo > high)
            r->sample.flags |= BAD_TIMING;

        const struct count_band open = cadence_openings(r);
        const struct count_band close = cadence_ticks(first.hi, last.hi);
        if (r->polls == 256) {
            const bool nop = r->sample.schedule == CAD_NOP;
            const int margin = nop ? 1 : w->descriptors == 0 ? 2 : 20;
            if (!overlaps(open, nop ? 2296 : opening_256[w->descriptors][placement], margin) ||
                !overlaps(close, nop ? 2296 : closing_256[w->descriptors][placement], margin))
                r->sample.flags |= BAD_TIMING;
        } else if (r->polls == 2 && (!overlaps(open, 38, 1) || !overlaps(close, 22, 1))) {
            r->sample.flags |= BAD_TIMING;
        } else if (r->polls == 4 && (!overlaps(open, 79, 1) || !overlaps(close, 62, 1))) {
            r->sample.flags |= BAD_TIMING;
        } else if (r->polls == 16 && (!overlaps(open, 322, 5) || !overlaps(close, 304, 5))) {
            r->sample.flags |= BAD_TIMING;
        }
    }

    enum { NATURAL_256 = 4, IDLE_256 = 8, SINGLE_256 = 9, QUEUE_256 = 10 };
    for (unsigned phase = 0; phase < PHASES; ++phase) {
        struct cadence_row *const first = cadence_at(NATURAL_256, phase, reverse);
        for (unsigned offset = 0; offset < CAD_PLACEMENTS; ++offset) {
            const unsigned group = offset * CAD_ARMS;
            struct cadence_row *const natural = cadence_at(group + NATURAL_256, phase, reverse);
            struct cadence_row *const idle = cadence_at(group + IDLE_256, phase, reverse);
            struct cadence_row *const single = cadence_at(group + SINGLE_256, phase, reverse);
            struct cadence_row *const queue = cadence_at(group + QUEUE_256, phase, reverse);
            if (offset)
                cadence_compare(natural, first, opening_256[2][offset] - opening_256[2][0], 20);
            cadence_compare(queue, natural, 0, 6);
            cadence_compare(single, idle, opening_256[1][offset] - opening_256[0][offset], 20);
            cadence_compare(queue, idle, opening_256[2][offset] - opening_256[0][offset], 20);
        }
    }
    for (unsigned i = 0; i < CAD_VISITS; ++i)
        CADENCE.flags |= CADENCE.rows[i].sample.flags;
}

static void cadence_capture(struct accu_result *result)
{
    (void)result;
    CADENCE.elapsed = TICKS_READ() - CADENCE.elapsed;
    accu_probe_capture(ID, &CADENCE, offsetof(struct cadence_packet, rows) + CADENCE.count * sizeof *CADENCE.rows);
}

void accu_rdk_sp_full_cadence(struct accu_result *result, unsigned arg)
{
    const bool reverse = arg == LRP_RDK_CADENCE_REVERSE;
    const size_t code_bytes = (uintptr_t)rsw_image_end - (uintptr_t)rsw_image;
    accu_probe_clear_buffers(&CADENCE, sizeof CADENCE);
    CADENCE.magic = CAD_MAGIC;
    CADENCE.version = 1;
    CADENCE.profile = arg;
    CADENCE.stride = sizeof *CADENCE.rows;
    CADENCE.elapsed = TICKS_READ();
    CADENCE.code = RSW_CODE;
    CADENCE.primer = RWB_PRIMER;
    accu_after_cleanup(cadence_capture);

    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    if (code_bytes > RSW_CODE_BYTES || !(*ri & RI_AUTO) || accu_refresh_devices_busy())
        goto bad_setup;
    if (!accu_probe_claim_rdp_sp_video(result)) {
        CADENCE.flags = BAD_SETUP;
        return;
    }
    if (!accu_probe_quiet_ntsc_video())
        goto bad_setup;
    CADENCE.vi[0] = vi[0];
    CADENCE.vi[1] = vi[9];
    CADENCE.vi[2] = vi[10];
    if (CADENCE.vi[0] || CADENCE.vi[1] || CADENCE.vi[2] != 0x03ff0000)
        goto bad_setup;

    for (unsigned i = 0; i < LOCAL; i += 4)
        imem[i / 4] = source_word(i);
    for (unsigned i = 0; i < CAD_VISITS; ++i) {
        const unsigned cell = reverse ? CAD_VISITS - 1 - i : i;
        const unsigned group = cell / PHASES;
        unsigned offset;
        const struct cadence_arm arm = cadence_plan(group, &offset);
        if (i % PHASES == 0) {
            if (!accu_rdp_entry_phase(&CADENCE.origin[group]))
                break;
            cadence_install(code_bytes, arm);
        }
        struct cadence_row *const r = &CADENCE.rows[CADENCE.count++];
        r->sample.cell = cell;
        cadence_measure(r, offset, CADENCE.origin[group], arm);
        CADENCE.flags |= r->sample.flags;
        if (r->sample.flags & (BAD_SETUP | BAD_STATE))
            break;
    }
    if (CADENCE.count == CAD_VISITS) {
        cadence_grade(reverse);
        accu_exact_scored(result, CADENCE.flags, BAD_TIMING);
        return;
    }

bad_setup:
    CADENCE.flags |= BAD_SETUP;
    accu_exact_scored(result, CADENCE.flags, BAD_TIMING);
}
