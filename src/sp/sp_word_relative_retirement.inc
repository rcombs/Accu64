enum {
    SWR_ID = 2844, SWR_MAGIC = 0x53575231, /* SWR1 */
    SWR_SAMPLES = 4, SWR_STORE_BASE = 0x40, SWR_MARKER_SLOT = RESPONSE_MAX_GAP,
    SWR_UNTAPPED = 4, SWR_DRY, SWR_SLOT_24, SWR_PAIRED = SWR_SLOT_24 + SWB_OBSERVERS,
    SWR_COMPACT = SWR_PAIRED + 4, SWR_SINGLE = SWR_PAIRED + 6 * 4,
    SWR_BAD_ORDER = 1 << 20, SWR_BAD_MARKER = 1 << 21, SWR_BAD_MI = 1 << 22,
    SWR_BAD_LATE_WORD = 1 << 24,
    SWR_MI_SP = 1, SWR_MI_VI = 8,
};

static const int16_t swr_offsets[] = {FAR_BEFORE, AFTER_EDGE, 12};
/* Slot 24 also runs in Default. */
static const uint8_t swr_single_slots[] = {0, 4, 8, 12, 16, 20, 28, 32, 36, 40, 44, 48, 52, 56, 60};
enum {
    SWR_FULL = SWR_SINGLE + ARRAY_COUNT(swr_single_slots) * SWB_OBSERVERS,
    SWR_LATE_MARKER = SWR_FULL, SWR_WORD_BEFORE, SWR_WORD_AFTER, SWR_END,
    SWR_LATE_ARMS = SWR_END - SWR_LATE_MARKER, SWR_LATE_VISITS = 2 * 4 * SWR_LATE_ARMS,
    SWR_AFTER_EDGE_GROUP = 1,
};
/* Use the old-word tap clear of both transitions. The late tap
   accounts for the different source geometry. */
static const uint8_t swr_word_slots[2][2] = {{40, 56}, {40, 48}};
extern const uint32_t swr_align_release[], sbp_launch[];
#define SWR_GUARD (~GUARD)

struct swr_row {
    struct swb_row base;
    uint32_t slots, count, primary, secondary;
    uint32_t samples[SWR_SAMPLES];
};

_Static_assert(sizeof(struct swr_row) == 272 &&
               sizeof(struct sbe_packet) + (4 * ARRAY_COUNT(swr_offsets) * SWR_FULL + SWR_LATE_VISITS) *
                   sizeof(struct swr_row) + sizeof(uint32_t) <= ACCU_probe_packet_BYTES, "SWR1 fits capture arena");
_Static_assert(46 + 10 + 1 < SWR_MARKER_SLOT &&
               SWR_STORE_BASE + 4 * SWR_SAMPLES < RESPONSE_DESTINATION - 4,
               "All taps precede the marker and spills avoid the DMA payload");

static bool swr_single(unsigned arm)
{
    return (arm >= SWR_SLOT_24 && arm < SWR_PAIRED) || (arm >= SWR_SINGLE && arm != SWR_LATE_MARKER);
}

static unsigned swr_kind(const struct swr_row *row, unsigned i)
{
    /* A split visit brackets length twice, then brackets its peer twice. */
    return (row->base.tap.arm < SWR_UNTAPPED ? i >= 2 : i & 1) ? row->secondary : row->primary;
}

static void swr_schedule(struct swr_row *row)
{
    const struct sbe_row *const tap = &row->base.tap;
    const unsigned arm = tap->arm;
    if (arm == SWR_LATE_MARKER)
        return;
    if (arm >= SWR_WORD_BEFORE) {
        row->slots = swr_word_slots[row->base.source == SWB_ALT_SOURCE][arm - SWR_WORD_BEFORE];
        row->count = 1;
        row->primary = SWB_DATA;
        return;
    }
    if (swr_single(arm)) {
        const unsigned tap_index = arm < SWR_PAIRED ? arm - SWR_SLOT_24 : arm - SWR_SINGLE;
        row->slots = arm < SWR_PAIRED ? 24 : swr_single_slots[tap_index / SWB_OBSERVERS];
        row->count = 1;
        row->primary = tap_index % SWB_OBSERVERS;
        return;
    }
    if (arm == SWR_UNTAPPED || arm == SWR_DRY)
        return;

    const bool alt = row->base.source == SWB_ALT_SOURCE;
    const bool separated = tap->offset == FAR_BEFORE;
    const bool plus_eight = tap->offset == AFTER_EDGE;
    const unsigned early = separated ? 0 : plus_eight ? 18 : 14;
    const unsigned late = separated ? (alt ? 12 : 18) :
                          plus_eight ? (alt ? 42 : 46) :
                          alt ? 34 : (tap->bank ? 44 : 40);
    const unsigned visit = arm < SWR_UNTAPPED ? arm : arm - SWR_PAIRED;
    const unsigned peer = (visit & 2) ? SWB_DATA : SWB_BUSY;
    const unsigned parity = visit & 1;
    if (arm < SWR_UNTAPPED) {
        /* Four sparse taps after the dense scout advanced the apparent edge.
           Rotate the selected even/odd PCs across the same two brackets. */
        const unsigned len_before = early + parity;
        const unsigned len_after = early + (separated ? 4 : 8) + parity;
        const unsigned peer_before = late - 2 + parity;
        const unsigned peer_after = late + 10 + parity;
        row->slots = len_before | (len_after << 8) | (peer_before << 16) | (peer_after << 24);
        row->count = SWR_SAMPLES;
        row->primary = SWB_LEN;
        row->secondary = peer;
    } else {
        static const uint8_t steps[] = {4, 0, 2, 0, 2, 4};
        const unsigned window = visit / 4;
        const unsigned slot = (window < 3 ? early : late) + steps[window];
        row->slots = slot | ((slot + 1) << 8);
        row->count = 2;
        row->primary = parity ? peer : SWB_LEN;
        row->secondary = parity ? SWB_LEN : peer;
    }
}

static uint32_t swr_read(unsigned kind, unsigned reg)
{
    /* RSP Programmer's Guide Table 4-1, RSP view of RD_LEN and DMA_BUSY. */
    static const uint32_t opcodes[] = {0x40001000, 0x8c000000 | RESPONSE_DESTINATION, 0x40003000};
    return opcodes[kind] | (reg << 16);
}

static unsigned swr_tail_pc(void)
{
    /* Reuse the original RESULT_WORD store and extend the tail after it. */
    return (sbe_rsp_end - sbe_rsp - 2) * 4;
}

static void swr_patch(struct swr_row *row)
{
    const unsigned arm = row->base.tap.arm;
    const unsigned slots = sbe_rsp_slots - sbe_rsp;
    const unsigned tail = swr_tail_pc() / 4;
    imem[sbe_rsp_offer - sbe_rsp] = arm == SWR_DRY ? 0 : *sbe_rsp_offer;
    for (unsigned i = 0; i < SWR_MARKER_SLOT; ++i)
        imem[slots + i] = 0;
    imem[slots + SWR_MARKER_SLOT] = *sbe_rsp_marker;

    swr_schedule(row);
    for (unsigned i = 0; i < SWR_SAMPLES; ++i) {
        /* Preserve $15 and the original instruction in the single-tap arm. */
        const unsigned reg = swr_single(arm) ? 15 : i + 1;
        dmem[SWR_STORE_BASE / 4 + i] = SWR_GUARD;
        imem[tail + i] = 0;
        if (i < row->count) {
            const unsigned slot = (row->slots >> (i * 8)) & 0xff;
            imem[slots + slot] = swr_read(swr_kind(row, i), reg);
            imem[tail + i] = 0xac000000u | (reg << 16) | (SWR_STORE_BASE + i * 4);
        }
    }
    imem[tail + SWR_SAMPLES] = 0x0000000du; /* BREAK */
    imem[tail + SWR_SAMPLES + 1] = 0;
    sync_bus();
}

static unsigned swr_observe(struct swr_row *row, const struct sbe_packet *packet, uint32_t idle_mi)
{
    if (!prepare(ADDRESS_LENGTH))
        return BAD_SETUP;
    struct sbe_row *const tap = &row->base.tap;
    dmem[0] = row->base.source;
    swr_patch(row);

    volatile struct sbe_trace *const work = UncachedAddr(WORK);
    *work = (struct sbe_trace){.stage = tap->arm >= SWR_LATE_MARKER ? row->secondary : 0};
    ((sbe_run *)CODE)(work, tap->offset, tap->bank * BANK, CODE);
    tap->trace = *work;

    unsigned errors = terminal_common(tap, packet->end_pc, row->base.source, tap->arm == SWR_DRY, true) |
                      launch_checks(tap, packet->initial_ri);
    if (tap->arm >= SWR_LATE_MARKER && tap->trace.release.lo - tap->trace.gate != 2 + row->secondary)
        errors |= BAD_PHASE;
    if (tap->raw != (idle_mi | SWR_MI_SP) || tap->acked != idle_mi)
        errors |= SWR_BAD_MI;
    const uint32_t result_word = swr_single(tap->arm) ? dmem[SWR_STORE_BASE / 4] : RESPONSE_SHAM_VALUE;
    if (tap->sample != result_word)
        errors |= BAD_SHAM;
    if ((tap->trace.irq.hi - tap->trace.release.lo) % 4 != 1)
        errors |= SWB_BAD_CAUSE_PHASE;
    for (unsigned i = 0; i < SWR_SAMPLES; ++i) {
        const uint32_t value = dmem[SWR_STORE_BASE / 4 + i];
        row->samples[i] = value;
        if (i >= row->count) {
            if (value != SWR_GUARD)
                errors |= BAD_SHAM;
            continue;
        }
        const unsigned kind = swr_kind(row, i);
        if (kind == SWB_LEN && value != 0 && value != 0xff8)
            errors |= BAD_SAMPLE_LEN;
        if (kind == SWB_DATA && value != GUARD && value != tag(0))
            errors |= BAD_SAMPLE_DATA;
        if (kind == SWB_BUSY && value > 1)
            errors |= BAD_BUSY;
    }
    if (tap->arm >= SWR_SLOT_24 && tap->arm < SWR_PAIRED) {
        const bool separated = tap->offset == FAR_BEFORE;
        const uint32_t expected[] = {0xff8, separated ? tag(0) : GUARD, separated ? 0 : 1};
        if (row->samples[0] != expected[row->primary])
            errors |= SWR_BAD_ORDER;
    }
    if (tap->arm < SWR_UNTAPPED) {
        const uint32_t old_peer = row->secondary == SWB_BUSY ? 1 : GUARD;
        const uint32_t new_peer = row->secondary == SWB_BUSY ? 0 : tag(0);
        if (row->samples[0] != 0 || row->samples[1] != 0xff8 ||
                row->samples[2] != old_peer || row->samples[3] != new_peer)
            errors |= SWR_BAD_ORDER;
    }
    return errors;
}

static void swr_score_marker(struct sbe_packet *packet, struct swr_row *rows, unsigned arms)
{
    const unsigned sweep = packet->count - SWR_LATE_VISITS;
    for (unsigned i = 0; i < sweep; ++i) {
        struct swr_row *const row = &rows[i];
        struct sbe_row *const tap = &row->base.tap;
        const unsigned cell = packet->profile == 2 ? sweep - 1 - i : i;
        const unsigned group = cell / (4 * arms);
        const unsigned source = row->base.source == SWB_ALT_SOURCE;
        const unsigned match = group * 4 * arms + 4 * SWR_UNTAPPED +
                               2 * (source ^ (SWR_UNTAPPED & 1)) + (tap->bank ^ ((group ^ SWR_UNTAPPED) & 1));
        const struct sbe_row *const control =
            &rows[packet->profile == 2 ? sweep - 1 - match : match].base.tap;
        const int32_t width = tap->trace.release.hi - tap->trace.release.lo;
        const int32_t control_width = control->trace.release.hi - control->trace.release.lo;
        if (-tap->edge_hi > control_width - control->edge_lo ||
                -control->edge_hi > width - tap->edge_lo) {
            tap->errors |= BAD_PHASE;
        } else {
            /* On the common CP0 Cause poll grid, allow one four-Count
               poll step in either direction. A dense train moved five
               or six steps despite retaining its samples in registers. */
            const int32_t marker = tap->trace.irq.hi - tap->trace.release.lo;
            const int32_t reference = control->trace.irq.hi - control->trace.release.lo;
            if (!accu_timing_in_range(marker - reference, -4, 4))
                tap->errors |= SWR_BAD_MARKER;
        }
        packet->errors |= tap->errors;
    }
}

enum {
    SWR_WORD_DRY, SWR_WORD_MARKER, SWR_WORD_LENGTH, SWR_WORD_OLD, SWR_WORD_NEW, SWR_WORD_COHORT,
};

static bool swr_word_phase(struct swr_row *const cohort[SWR_WORD_COHORT])
{
    int32_t release_lo = INT32_MIN, release_hi = INT32_MAX;
    int32_t offer_lo = INT32_MIN, offer_hi = INT32_MAX;
    for (unsigned i = 0; i < SWR_WORD_COHORT; ++i) {
        if (!cohort[i])
            return false;
        const struct sbe_row *const tap = &cohort[i]->base.tap;
        if (tap->errors & ~SWR_BAD_ORDER)
            return false;
        if (i >= SWR_WORD_OLD) {
            const struct sbe_trace *const marker = &cohort[SWR_WORD_MARKER]->base.tap.trace;
            const int32_t moved = (tap->trace.irq.hi - tap->trace.release.lo) -
                                  (marker->irq.hi - marker->release.lo);
            if (moved < -4 || moved > 4)
                return false;
        }
        const int32_t open_lo = -tap->edge_hi, open_hi = -tap->edge_lo;
        const int32_t mark_lo = (int32_t)(tap->trace.irq.lo - tap->trace.release.lo) + open_lo;
        const int32_t mark_hi = (int32_t)(tap->trace.irq.hi - tap->trace.release.lo) + open_hi;
        /* The fixed marker is slot 64 after slot zero, which follows
           the offer. An RCP clock is three quarters of Count. Project
           the offer using the same interrupt path in all five arms. */
        const int32_t first_offer = 4 * mark_lo - 3 * (SWR_MARKER_SLOT + 1);
        const int32_t last_offer = 4 * mark_hi - 3 * (SWR_MARKER_SLOT + 1);
        if (open_lo > release_lo)
            release_lo = open_lo;
        if (open_hi < release_hi)
            release_hi = open_hi;
        if (first_offer > offer_lo)
            offer_lo = first_offer;
        if (last_offer < offer_hi)
            offer_hi = last_offer;
    }
    return release_lo <= release_hi && offer_lo <= offer_hi;
}

static void swr_score_words(struct sbe_packet *packet, struct swr_row *rows)
{
    struct swr_row *cohorts[2][2][2][SWR_WORD_COHORT] = {0};
    for (unsigned i = 0; i < packet->count; ++i) {
        struct swr_row *const row = &rows[i];
        const struct sbe_row *const tap = &row->base.tap;
        if (tap->offset != AFTER_EDGE)
            continue;
        const unsigned source = row->base.source == SWB_ALT_SOURCE;
        struct swr_row *(*const bank)[SWR_WORD_COHORT] = cohorts[source][tap->bank];
        if (tap->arm == SWR_DRY) {
            bank[0][SWR_WORD_DRY] = bank[1][SWR_WORD_DRY] = row;
        } else if (tap->arm == SWR_SLOT_24 + SWB_LEN) {
            bank[0][SWR_WORD_LENGTH] = bank[1][SWR_WORD_LENGTH] = row;
        } else if (tap->arm == SWR_LATE_MARKER) {
            bank[row->secondary][SWR_WORD_MARKER] = row;
        } else if (tap->arm >= SWR_WORD_BEFORE) {
            bank[row->secondary][SWR_WORD_OLD + tap->arm - SWR_WORD_BEFORE] = row;
        }
    }
    for (unsigned source = 0; source < 2; ++source)
        for (unsigned bank = 0; bank < 2; ++bank)
            for (unsigned launch = 0; launch < 2; ++launch) {
                struct swr_row **const cohort = cohorts[source][bank][launch];
                if (!swr_word_phase(cohort)) {
                    packet->errors |= BAD_PHASE;
                    if (cohort[SWR_WORD_NEW])
                        cohort[SWR_WORD_NEW]->base.tap.errors |= BAD_PHASE;
                    continue;
                }
                /* Length has retired by the separately graded slot 24.
                   Only the two independent local loads grade publication. */
                struct swr_row *const before = cohort[SWR_WORD_OLD];
                struct swr_row *const after = cohort[SWR_WORD_NEW];
                if (before->samples[0] != GUARD)
                    before->base.tap.errors |= SWR_BAD_LATE_WORD;
                if (after->samples[0] != tag(0))
                    after->base.tap.errors |= SWR_BAD_LATE_WORD;
                packet->errors |= before->base.tap.errors | after->base.tap.errors;
            }
}

static void sp_word_relative_retirement(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    volatile uint32_t *const alt = accu_expansion_workspace(SWB_ALT_SOURCE, 8);
    if (!alt) {
        accu_skip(result, ACCU_SKIP_EXPANSION);
        return;
    }
    if (!accu_probe_claim_rdp_sp_video(result))
        return;
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    volatile uint32_t *const mask = (void *)0xa430000cu;
    volatile const uint32_t *const ri = (void *)0xa4700010u;
    *mask = 0x5556;

    const unsigned profile = accu_test_argument();
    const unsigned arms = profile ? SWR_FULL : SWR_COMPACT;
    const unsigned sweep = 4 * arms * ARRAY_COUNT(swr_offsets);
    const unsigned expected = sweep + SWR_LATE_VISITS;
    struct sbe_packet *const packet = &PACKET;
    struct swr_row *const rows = (void *)packet->rows;
    memset(packet, 0, sizeof(*packet) + expected * sizeof(*rows));
    packet->magic = SWR_MAGIC;
    packet->version = 5;
    packet->profile = profile;
    packet->expected = expected;
    packet->stride = sizeof(*rows);
    packet->period = SBE_REFRESH_PERIOD;
    packet->source = SOURCE;
    packet->destination = RESPONSE_DESTINATION;
    packet->offer_pc = (sbe_rsp_offer - sbe_rsp) * 4;
    packet->dram_pc = packet->offer_pc - 4;
    packet->sample_pc = (sbe_rsp_slots - sbe_rsp) * 4;
    packet->end_pc = swr_tail_pc() + 4 * (SWR_SAMPLES + 1);
    packet->code = (uintptr_t)CODE;
    packet->release_pc = packet->code + (sbe_release_pc - sbe_cpu) * 4;

    uint32_t idle_mi = 0;
    if (!address_video(false) || !address_video_guard(device_state(), false)) {
        packet->errors |= BAD_VIDEO;
        goto finished;
    }
    for (unsigned i = 0; i < 14; ++i)
        packet->vi_before[i] = vi[i];
    /* Own the stopped VI latch separately from the SP acknowledgment.
       Other already pending MI sources belong to the caller. Compare
       the full words against that baseline. */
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

    data_cache_hit_writeback_invalidate((void *)alt, 16);
    volatile uint32_t *const bus = UncachedAddr(alt);
    bus[0] = tag(0);
    bus[1] = tag(1);
    install_rsp(packet->dram_pc);
    uint32_t image[SBE_CPU_BYTES / sizeof(uint32_t)];
    memcpy(image, sbe_cpu, sizeof image);
    image[sbe_cause_setup - sbe_cpu] = scg_branch(0x10000000, sbe_cause_setup, swb_align_cause);
    accu_install_code(CODE, image, sizeof image);

    for (unsigned i = 0; i < expected; ++i) {
        if (i == sweep) {
            image[sbp_launch - sbe_cpu] = scg_branch(0x10000000, sbp_launch, swr_align_release);
            accu_install_code(CODE, image, sizeof image);
        }
        const bool late = i >= sweep;
        const unsigned size = late ? SWR_LATE_VISITS : sweep;
        const unsigned index = late ? i - sweep : i;
        const unsigned cell = profile == 2 ? size - 1 - index : index;
        const unsigned group = late ? SWR_AFTER_EDGE_GROUP : cell / (4 * arms);
        const unsigned arm = late ? SWR_LATE_MARKER + cell / 4 % SWR_LATE_ARMS : cell / 4 % arms;
        struct swr_row *const row = &rows[packet->count++];
        row->base.source = ((cell / 2) ^ arm) & 1 ? SWB_ALT_SOURCE : SOURCE;
        row->base.tap.offset = swr_offsets[group];
        row->base.tap.bank = (cell ^ group ^ arm) & 1;
        row->base.tap.arm = arm;
        if (late)
            row->secondary = cell / (4 * SWR_LATE_ARMS);
        row->base.tap.errors = swr_observe(row, packet, idle_mi);
        packet->errors |= row->base.tap.errors;
        if (row->base.tap.errors & (BAD_SETUP | BAD_STOP))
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
    if (packet->count == packet->expected && !(packet->errors & BAD_VIDEO)) {
        if (!packet->errors)
            swr_score_marker(packet, rows, arms);
        swr_score_words(packet, rows);
    }
    accu_exact_scored(result, packet->errors, SWR_BAD_MARKER);
    const size_t bytes = sizeof(*packet) + packet->count * sizeof(*rows);
    memcpy((uint8_t *)packet + bytes, &idle_mi, sizeof idle_mi);
    accu_probe_capture(SWR_ID, packet, bytes + sizeof idle_mi);
}

static const struct accu_parameter_range swr_ranges[] = {{1, 2, 1, "Full paired and isolated taps, forward or reverse"}};
static const struct accu_parameters swr_parameters = {.ranges = swr_ranges, .range_count = 1};
const struct accu_test_meta accu_meta_2844 = {.parameters = &swr_parameters};
