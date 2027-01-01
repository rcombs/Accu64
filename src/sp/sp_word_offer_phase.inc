enum {
    SOP_ID = 2856, SOP_MAGIC = 0x534f5031, /* SOP1 */
    SOP_MAX_PAD = 18, SOP_MARKER_SLOT = RESPONSE_MAX_GAP, SOP_IMEM_BYTES = 0x1000,
    SOP_PEER_GRADED_PAD = 16,
    SOP_BAD_CUT = 1 << 23,
};
enum {
    SRI_FORWARD = 11, SRI_REVERSE, SPS_FORWARD, SPS_REVERSE, SRL_FORWARD, SRL_REVERSE,
    SRP_FORWARD, SRP_REVERSE,
};
enum { SOP_FIXED_FORWARD = 0x1a, SOP_FIXED_REVERSE, SOP_COMPACT_REVERSE };
enum { SRA_ID = 4123, SRA_FIRST = 0x31, SRA_LAST = SRA_FIRST + 7 };
static void sri_scope(struct accu_result *, unsigned);
enum {
    SOP_MARKER, SOP_DRY, SOP_LEN_8, SOP_LEN_20, SOP_LEN_24, SOP_LEN_32,
    SOP_LEN_16, SOP_BUSY_24, SOP_DATA_24, SOP_ARMS,
};
static const int16_t sop_releases[] = {8, 10, 12};
static const uint8_t sop_slots[SOP_ARMS] = {
    [SOP_LEN_8] = 8, [SOP_LEN_16] = 16, [SOP_LEN_20] = 20,
    [SOP_LEN_24] = 24, [SOP_LEN_32] = 32, [SOP_BUSY_24] = 24, [SOP_DATA_24] = 24,
};

struct sop_row {
    struct sbe_row tap;
    uint32_t pad, slot;
};

_Static_assert(SOURCE == 0x1e0000 && sizeof(struct sop_row) == 244 &&
               sizeof(struct sbe_packet) + 2 * ARRAY_COUNT(sop_releases) * (SOP_MAX_PAD + 1) *
                   SOP_ARMS * sizeof(struct sop_row) + sizeof(uint32_t) <= ACCU_probe_packet_BYTES,
               "SOP1 source and complete capture fit");
_Static_assert(SOP_IMEM_BYTES - 4 * SOP_MAX_PAD >= 0x560 &&
               32 + SOP_MAX_PAD < SOP_MARKER_SLOT, "Runway and observations have disjoint IMEM slots");

static void sop_install_runway(void)
{
    for (unsigned i = SOP_IMEM_BYTES / 4 - SOP_MAX_PAD; i < SOP_IMEM_BYTES / 4; ++i)
        imem[i] = 0;
}

static unsigned sop_kind(unsigned arm)
{
    return arm == SOP_BUSY_24 ? SWB_BUSY : arm == SOP_DATA_24 ? SWB_DATA : SWB_LEN;
}

static bool sop_patch(struct sop_row *row)
{
    const unsigned arm = row->tap.arm;
    const unsigned slots = sbe_rsp_slots - sbe_rsp;
    imem[sbe_rsp_offer - sbe_rsp] = arm == SOP_DRY ? 0 : *sbe_rsp_offer;
    for (unsigned i = 0; i <= SOP_MARKER_SLOT; ++i)
        imem[slots + i] = 0;

    /* Only the final sample's spill follows this marker. Its nominal
       release-relative slot is constant in dry and active visits. */
    imem[slots + SOP_MARKER_SLOT - row->pad] = *sbe_rsp_marker;
    if (arm >= SOP_LEN_8) {
        if (!row->slot)
            row->slot = sop_slots[arm];
        imem[slots + row->slot] = swr_read(sop_kind(arm), 15);
    }
    /* The PC is twelve bits (RSP Programmer's Guide Table 4-7).
       Select a scalar NOP entry which wraps into the original program.
       Zero padding starts at its original entry PC. */
    const unsigned entry = (SOP_IMEM_BYTES - 4 * row->pad) & (SOP_IMEM_BYTES - 1);
    *pc = entry;
    sync_bus();
    return *pc == entry;
}

static unsigned sop_grade_row(struct sbe_row *tap, const struct sbe_packet *packet, uint32_t idle_mi)
{
    unsigned errors = terminal_common(tap, packet->end_pc, SOURCE, tap->arm == SOP_DRY, true) |
                      launch_checks(tap, packet->initial_ri);
    if (tap->raw != (idle_mi | SWR_MI_SP) || tap->acked != idle_mi)
        errors |= SWR_BAD_MI;
    if (tap->arm < SOP_LEN_8)
        return errors | (tap->sample == RESPONSE_SHAM_VALUE ? 0 : BAD_SHAM);
    switch (sop_kind(tap->arm)) {
    case SWB_BUSY:
        return errors | (tap->sample <= 1 ? 0 : BAD_BUSY);
    case SWB_DATA:
        return errors | (tap->sample == GUARD || tap->sample == tag(0) ? 0 : BAD_SAMPLE_DATA);
    default:
        return errors | (tap->sample == 0 || tap->sample == 0xff8 ? 0 : BAD_SAMPLE_LEN);
    }
}

static unsigned sop_observe(struct sop_row *row, const struct sbe_packet *packet, uint32_t idle_mi)
{
    if (!prepare(ADDRESS_LENGTH) || !sop_patch(row))
        return BAD_SETUP;
    struct sbe_row *const tap = &row->tap;
    volatile struct sbe_trace *const work = UncachedAddr(WORK);
    *work = (struct sbe_trace){0};
    /* Same copied and warmed CPU release and Cause loop as SWR1. All
       setup and the SP primer complete before the BANK reference. */
    ((sbe_run *)CODE)(work, tap->offset, tap->bank * BANK, CODE);
    tap->trace = *work;
    const unsigned errors = sop_grade_row(tap, packet, idle_mi);
    return errors | ((tap->trace.irq.hi - tap->trace.release.lo) % 4 == 1 ? 0 : SWB_BAD_CAUSE_PHASE);
}

static unsigned sop_order(unsigned expected, unsigned profile, unsigned cell)
{
    return profile == 2 ? expected - 1 - cell : cell;
}

static unsigned sop_marker_check(const struct sbe_row *tap, const struct sbe_row *control)
{
    const int32_t width = tap->trace.release.hi - tap->trace.release.lo;
    const int32_t control_width = control->trace.release.hi - control->trace.release.lo;
    if (-tap->edge_hi > control_width - control->edge_lo ||
            -control->edge_hi > width - tap->edge_lo)
        return BAD_PHASE;

    const int32_t sample = tap->trace.irq.hi - tap->trace.release.lo;
    const int32_t reference = control->trace.irq.hi - control->trace.release.lo;
    /* One step of the four-Count Cause grid, in quarter-Count units. */
    return accu_timing_in_range(4 * (sample - reference), -16, 16) ? 0 : SWR_BAD_MARKER;
}

static void sop_score_markers(struct sbe_packet *packet, struct sop_row *rows, unsigned arms, unsigned pads)
{
    for (unsigned i = 0; i < packet->count; ++i) {
        struct sbe_row *const tap = &rows[i].tap;
        const unsigned cell = sop_order(packet->expected, packet->profile, i);
        const unsigned group = cell / (2 * arms);
        const unsigned marker = 2 * (group * arms + SOP_MARKER) + (tap->bank ^ (group & 1));
        const struct sbe_row *const control = &rows[sop_order(packet->expected, packet->profile, marker)].tap;
        tap->errors |= sop_marker_check(tap, control);
        if (tap->arm == SOP_MARKER) {
            /* Compare the compensated marker with the original PC-zero
               route at the same release and BANK polarity. */
            const unsigned zero_group = group - group % pads;
            const unsigned zero = 2 * zero_group * arms + (tap->bank ^ (zero_group & 1));
            tap->errors |= sop_marker_check(tap, &rows[sop_order(packet->expected, packet->profile, zero)].tap);
        }
        packet->errors |= tap->errors;
    }
}

struct sop_cut { int8_t first_new_min, last_old_max; };

static void sop_score_cuts(struct sbe_packet *packet, struct sop_row *rows)
{
    /* Each row allows for the observed variation over both BANK polarities
       and sweep orders. Near the crossover a tap can legitimately read
       either state. These bounds apply to the added runway slots only. */
    static const struct sop_cut length_8[] = {{13, 17}, {10, 13}, {7, 10}};
    static const struct sop_cut length_16[] = {{6, 8}, {3, 4}, {0, 2}};
    static const struct sop_cut length_20[] = {{2, 4}, {0, 1}, {0, 0}};
    for (unsigned i = 0; i < packet->count; ++i) {
        struct sop_row *const r = &rows[i];
        struct sbe_row *const tap = &r->tap;
        if (tap->arm < SOP_LEN_8)
            continue;

        /* The 3:2 CPU:RCP clock ratio makes each runway slot three
           quarters of Count. An old value puts the transition later
           than this slot. A new value bounds it in the other direction. */
        const unsigned age = (tap->offset - sop_releases[0]) / 2;
        const unsigned kind = sop_kind(tap->arm);
        if (kind != SWB_LEN && r->pad > SOP_PEER_GRADED_PAD)
            continue;
        struct sop_cut cut = {0, -1};
        bool new_value = tap->sample == 0xff8;
        if (kind != SWB_LEN) {
            cut = (struct sop_cut){SOP_PEER_GRADED_PAD + 1, SOP_PEER_GRADED_PAD};
            new_value = kind == SWB_BUSY ? tap->sample == 0 : tap->sample == tag(0);
        } else if (tap->arm == SOP_LEN_8) {
            cut = length_8[age];
        } else if (tap->arm == SOP_LEN_16) {
            cut = length_16[age];
        } else if (tap->arm == SOP_LEN_20) {
            cut = length_20[age];
        }
        const int32_t tap_age = 3 * (int32_t)r->pad;
        if (!accu_timing_in_range(tap_age, new_value ? 3 * cut.first_new_min : -3,
                                  new_value ? 3 * (SOP_MAX_PAD + 1) : 3 * cut.last_old_max))
            tap->errors |= SOP_BAD_CUT;
        packet->errors |= tap->errors;
    }
}

#include "sp_word_offer_precise.inc"
#include "sp_word_offer_fixed.inc"
#include "sp_release_marker_phase.inc"

static void sp_word_offer_phase(struct accu_result *result)
{
    const unsigned profile = accu_test_argument();
    if (!profile || (profile >= SOP_FIXED_FORWARD && profile <= SOP_COMPACT_REVERSE)) {
        sop_fixed(result, profile);
        return;
    }
    if (profile >= SMI_FIRST && profile <= SMI_LAST) {
        smp_scope(result, profile);
        return;
    }
    if (profile >= SRI_FORWARD && profile <= SRP_REVERSE) {
        sri_scope(result, profile);
        return;
    }
    if (profile >= SMP_FORWARD) {
        smp_scope(result, profile);
        return;
    }
    if (profile >= 3) {
        sop_precise(result, profile);
        return;
    }
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    if (!accu_probe_claim_rdp_sp_video(result))
        return;
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    volatile uint32_t *const mask = (void *)0xa430000cu;
    volatile const uint32_t *const ri = (void *)0xa4700010u;
    *mask = 0x5556;

    const unsigned arms = SOP_ARMS;
    const unsigned pads = SOP_MAX_PAD + 1;
    const unsigned expected = 2 * arms * pads * ARRAY_COUNT(sop_releases);
    struct sbe_packet *const packet = &PACKET;
    struct sop_row *const rows = (void *)packet->rows;
    memset(packet, 0, sizeof(*packet) + expected * sizeof(*rows));
    packet->magic = SOP_MAGIC;
    packet->version = 3;
    packet->profile = profile;
    packet->expected = expected;
    packet->stride = sizeof(*rows);
    packet->period = SBE_REFRESH_PERIOD;
    packet->source = SOURCE;
    packet->destination = RESPONSE_DESTINATION;
    packet->offer_pc = (sbe_rsp_offer - sbe_rsp) * 4;
    packet->dram_pc = packet->offer_pc - 4;
    packet->sample_pc = (sbe_rsp_slots - sbe_rsp) * 4;
    packet->end_pc = (sbe_rsp_end - sbe_rsp - 1) * 4;
    packet->code = (uintptr_t)CODE;
    packet->release_pc = packet->code + (sbe_release_pc - sbe_cpu) * 4;

    uint32_t idle_mi = 0;
    if (!address_video(false) || !address_video_guard(device_state(), false)) {
        packet->errors |= BAD_VIDEO;
        goto finished;
    }
    for (unsigned i = 0; i < 14; ++i)
        packet->vi_before[i] = vi[i];
    vi[4] = 0;
    sync_bus();
    idle_mi = *mi;
    if (idle_mi & (SWR_MI_SP | SWR_MI_VI)) {
        packet->errors |= SWR_BAD_MI;
        goto finished;
    }
    packet->initial_ri = *ri;
    if (!(packet->initial_ri & REFRESH_ENABLE)) {
        packet->errors |= BAD_SETUP;
        goto finished;
    }
    install_rsp(packet->dram_pc);
    sop_install_runway();
    uint32_t image[SBE_CPU_BYTES / sizeof(uint32_t)];
    memcpy(image, sbe_cpu, sizeof image);
    image[sbe_cause_setup - sbe_cpu] = scg_branch(0x10000000, sbe_cause_setup, swb_align_cause);
    accu_install_code(CODE, image, sizeof image);

    for (unsigned i = 0; i < expected; ++i) {
        const unsigned cell = sop_order(expected, profile, i);
        const unsigned group = cell / (2 * arms);
        const unsigned arm = cell / 2 % arms;
        const unsigned pad = group % pads;
        struct sop_row *const row = &rows[packet->count++];
        row->pad = pad;
        row->tap.offset = sop_releases[group / pads];
        row->tap.bank = (cell ^ group ^ arm) & 1;
        row->tap.arm = arm;
        row->tap.errors = sop_observe(row, packet, idle_mi);
        packet->errors |= row->tap.errors;
        if (row->tap.errors & (BAD_SETUP | BAD_STOP))
            break;
    }
finished:
    for (unsigned i = 0; i < 14; ++i)
        packet->vi_after[i] = vi[i];
    packet->final_ri = *ri;
    if (!address_video_guard(device_state(), false) ||
            packet->vi_before[7] != 3093 || packet->vi_after[7] != packet->vi_before[7] ||
            ((packet->initial_ri ^ packet->final_ri) & ~(uint32_t)BANK))
        packet->errors |= BAD_VIDEO;
    if (packet->count != packet->expected)
        packet->errors |= BAD_SETUP;
    if (!packet->errors) {
        sop_score_markers(packet, rows, arms, pads);
        sop_score_cuts(packet, rows);
    }
    accu_exact_scored(result, packet->errors, SWR_BAD_MARKER | SOP_BAD_CUT);
    const size_t bytes = sizeof(*packet) + packet->count * sizeof(*rows);
    memcpy((uint8_t *)packet + bytes, &idle_mi, sizeof idle_mi);
    accu_probe_capture(SOP_ID, packet, bytes + sizeof idle_mi);
}

static const struct accu_parameter_range sop_ranges[] = {
    {1, SRL_REVERSE, 1, "SP offer phase"},
    {SRP_FORWARD, SRP_REVERSE, 1, "SP length observation prefix"},
    {SOP_FIXED_FORWARD, SOP_FIXED_REVERSE, 1, "SOP1 fixed-PC six-phase length cuts"},
    {SOP_COMPACT_REVERSE, SOP_COMPACT_REVERSE, 1, "SOP1 Default cells in reverse order"},
    {SMI_FIRST, SMI_LAST, 1, "Exact phase"},
};
static const struct accu_parameters sop_parameters = {.ranges = sop_ranges, .range_count = ARRAY_COUNT(sop_ranges)};
const struct accu_test_meta accu_meta_2856 = {.parameters = &sop_parameters};

#include "sp_return_refresh_intersection.inc"
