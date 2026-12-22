enum {
    SWB_ID = 2494, SWB_MAGIC = 0x53574231, /* SWB1 */
    SWB_ALT_SOURCE = SOURCE + 0x200000,
};
enum { SWB_TRAILING, SWB_RETIRED, SWB_DRY, SWB_TAPS };
enum { SWB_LEN, SWB_DATA, SWB_BUSY, SWB_OBSERVERS };
enum { SWB_BAD_CAUSE_PHASE = 1 << 19 };

extern const uint32_t swb_align_cause[];

static const uint8_t swb_slots[] = {4, 16, 24, 60};
static const int16_t swb_default[] = {FAR_BEFORE, AT_EDGE, AFTER_EDGE};
static const int16_t swb_sweep[] = {
    FAR_BEFORE, -40, -24, -16, -12, AT_EDGE, -4, 0, 4, AFTER_EDGE, 12, 16, 24, 32, LATE, FAR_AFTER,
};
enum { SWB_ARMS = SWB_TAPS + ARRAY_COUNT(swb_slots) * SWB_OBSERVERS };

struct swb_row {
    uint32_t source;
    struct sbe_row tap;
};
_Static_assert(SWB_ALT_SOURCE >= ACCU_EXPANSION_FIXTURE_BASE && SWB_ALT_SOURCE + 8 <= ACCU_BASE_RAM_BYTES &&
               !(SWB_ALT_SOURCE & 0x7ff) && (SWB_ALT_SOURCE & 0xfffff) == (SOURCE & 0xfffff) &&
               sizeof(struct swb_row) == 240 &&
               sizeof(struct sbe_packet) + 4 * SWB_ARMS * ARRAY_COUNT(swb_sweep) * sizeof(struct swb_row) <=
                   ACCU_probe_packet_BYTES, "SWB1 sources and packet fit");

static void swb_patch(unsigned arm)
{
    const unsigned offer = sbe_rsp_offer - sbe_rsp;
    const unsigned slots = sbe_rsp_slots - sbe_rsp;
    imem[offer] = arm == SWB_DRY ? 0 : *sbe_rsp_offer;
    for (unsigned i = 0; i <= RESPONSE_MAX_GAP; ++i)
        imem[slots + i] = 0;
    if (arm == SWB_TRAILING) {
        imem[slots] = *sbe_rsp_marker;
    } else if (arm < SWB_TAPS) {
        for (unsigned i = 0; i < sbe_rsp_wait_end - sbe_rsp_wait; ++i)
            imem[slots + i] = sbe_rsp_wait[i];
    } else {
        static const uint32_t taps[] = {
            0x400f1000,                  /* MFC0 RD_LEN, RSP Programmer's Guide Table 4-1. */
            0x8c0f0000 | RESPONSE_DESTINATION,
            0x400f3000,                  /* MFC0 DMA_BUSY. */
        };
        const unsigned tap = arm - SWB_TAPS;
        imem[slots + swb_slots[tap / SWB_OBSERVERS]] = taps[tap % SWB_OBSERVERS];
    }
    sync_bus();
}

static unsigned swb_observe(struct swb_row *row, const struct sbe_packet *p)
{
    if (!prepare(ADDRESS_LENGTH))
        return BAD_SETUP;
    struct sbe_row *const r = &row->tap;
    const unsigned arm = r->arm;
    dmem[0] = row->source;
    swb_patch(arm);
    volatile struct sbe_trace *const work = UncachedAddr(WORK);
    *work = (struct sbe_trace){0};
    ((sbe_run *)CODE)(work, r->offset, r->bank * BANK, CODE);
    r->trace = *work;

    unsigned errors = terminal_common(r, p->end_pc, row->source, arm == SWB_DRY, arm < SWB_TAPS) |
                      launch_checks(r, p->initial_ri);
    if (arm < SWB_TAPS) {
        if (r->sample != RESPONSE_SHAM_VALUE)
            errors |= BAD_SHAM;
        if ((r->trace.irq.hi - r->trace.release.lo) % 4 != 1)
            errors |= SWB_BAD_CAUSE_PHASE;
    } else {
        const unsigned observer = (arm - SWB_TAPS) % SWB_OBSERVERS;

        if (observer == SWB_LEN && r->sample != 0 && r->sample != 0xff8)
            errors |= BAD_SAMPLE_LEN;
        if (observer == SWB_DATA && r->sample != GUARD && r->sample != tag(0))
            errors |= BAD_SAMPLE_DATA;
        if (observer == SWB_BUSY && r->sample > 1)
            errors |= BAD_BUSY;
    }
    return errors;
}

static bool swb_far(int32_t offset)
{
    return offset <= -40 || offset >= LATE;
}

/* Sample individual words to locate service within the bank. Identical final
 * payloads can result from different service orders. */
static unsigned swb_tap_checks(const struct swb_row *row)
{
    const struct sbe_row *const r = &row->tap;
    const unsigned tap = r->arm - SWB_TAPS;
    const unsigned slot = swb_slots[tap / SWB_OBSERVERS];
    const bool alt = row->source == SWB_ALT_SOURCE;
    const bool far = swb_far(r->offset);
    const bool peak = r->offset == AT_EDGE;
    const bool shoulder = r->offset == AFTER_EDGE;
    /* Leave the transition cohorts raw. At the peak the alternate
       source's slot 60 is close to local publication, so use the
       original source there for the separated terminal readback. */
    const bool delayed = (peak && (slot < 60 || !alt)) || (shoulder && slot < 60);
    const bool quiet = (far && (slot >= 24 || (slot == 16 && alt))) || (shoulder && slot == 60);
    switch (tap % SWB_OBSERVERS) {
    case SWB_DATA:
        if ((slot == 4 || delayed || (far && slot == 16 && !alt)) && r->sample != GUARD)
            return BAD_SAMPLE_DATA;
        return quiet && r->sample != tag(0) ? BAD_SAMPLE_DATA : 0;
    case SWB_BUSY:
        if ((slot == 4 || delayed || (far && slot == 16 && !alt)) && r->sample != 1)
            return BAD_BUSY;
        return quiet && r->sample != 0 ? BAD_BUSY : 0;
    default:
        if ((far || slot == 60 || (shoulder && slot == 24)) && r->sample != 0xff8)
            return BAD_SAMPLE_LEN;
        return ((peak && slot < 60) || (shoulder && slot == 4)) && r->sample != 0 ?
               BAD_SAMPLE_LEN : 0;
    }
}

static const struct sbe_row *swb_marker(const struct sbe_packet *p, const struct swb_row *rows,
                                         unsigned group, unsigned arm, unsigned bank, unsigned source)
{
    const unsigned cell = group * 4 * SWB_ARMS + 4 * arm +
                          2 * (source ^ (arm & 1)) + (bank ^ ((group ^ arm) & 1));
    return &rows[p->profile == 2 ? p->expected - 1 - cell : cell].tap;
}

static void swb_score(struct accu_result *result, struct sbe_packet *p,
                      const struct swb_row *rows, const int16_t *offsets, unsigned count)
{
    for (unsigned group = 0; group < count; ++group) {
        const int32_t offset = offsets[group];
        const bool far = swb_far(offset);
        if (!far && offset != AT_EDGE && offset != AFTER_EDGE)
            continue;
        for (unsigned bank = 0; bank < 2; ++bank)
            for (unsigned source = 0; source < 2; ++source) {
                const struct sbe_row *const active = swb_marker(p, rows, group, SWB_RETIRED, bank, source);
                const struct sbe_row *const dry = swb_marker(p, rows, group, SWB_DRY, bank, source);
                const int32_t active_width = active->trace.release.hi - active->trace.release.lo;
                const int32_t dry_width = dry->trace.release.hi - dry->trace.release.lo;
                const bool overlap = -active->edge_hi <= dry_width - dry->edge_lo &&
                                     -dry->edge_hi <= active_width - active->edge_lo;
                /* An edge-relative phase match is required before subtracting
                   the first positive CPU Cause polls (VR4300 UM §6.3.6). */
                const int32_t a = (int32_t)(active->trace.irq.hi - active->trace.release.lo);
                const int32_t d = (int32_t)(dry->trace.irq.hi - dry->trace.release.lo);
                if (!overlap) {
                    p->errors |= BAD_PHASE;
                    accu_exact(result, p->errors, 0);
                    return;
                }
                const int32_t source_offset = source ? 4 : 0;
                const int32_t min = (far ? 13 : offset == AT_EDGE ? 48 : 29) - source_offset;
                const int32_t max = (far ? 25 : offset == AT_EDGE ? 58 : 45) - source_offset;
                accu_timing_check(result, a - d, min, max);
            }
    }
}

static void sp_word_bank_service(struct accu_result *result)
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
    const int16_t *const offsets = profile ? swb_sweep : swb_default;
    const unsigned count = profile ? ARRAY_COUNT(swb_sweep) : ARRAY_COUNT(swb_default);
    struct sbe_packet *const p = &PACKET;
    struct swb_row *const rows = (void *)p->rows;
    const unsigned expected = 4 * SWB_ARMS * count;
    memset(p, 0, sizeof(*p) + expected * sizeof(*rows));
    p->magic = SWB_MAGIC;
    p->version = 1;
    p->profile = profile;
    p->expected = expected;
    p->stride = sizeof(struct swb_row);
    p->period = SBE_REFRESH_PERIOD;
    p->source = SOURCE;
    p->destination = RESPONSE_DESTINATION;
    p->offer_pc = (sbe_rsp_offer - sbe_rsp) * 4;
    p->dram_pc = p->offer_pc - 4;
    p->sample_pc = (sbe_rsp_slots - sbe_rsp) * 4;
    p->end_pc = (sbe_rsp_end - sbe_rsp - 1) * 4;
    p->code = (uintptr_t)CODE;
    p->release_pc = p->code + (sbe_release_pc - sbe_cpu) * 4;

    if (!address_video(false) || !address_video_guard(device_state(), false)) {
        p->errors |= BAD_VIDEO;
        goto finished;
    }
    for (unsigned i = 0; i < 14; ++i)
        p->vi_before[i] = vi[i];
    p->initial_ri = *ri;
    if (!(p->initial_ri & REFRESH_ENABLE)) {
        p->errors |= BAD_SETUP;
        goto finished;
    }

    data_cache_hit_writeback_invalidate((void *)alt, 16);
    volatile uint32_t *const bus = UncachedAddr(alt);
    bus[0] = tag(0);
    bus[1] = tag(1);
    install_rsp(p->dram_pc);
    uint32_t image[SBE_CPU_BYTES / sizeof(uint32_t)];
    memcpy(image, sbe_cpu, sizeof image);
    image[sbe_cause_setup - sbe_cpu] = scg_branch(0x10000000, sbe_cause_setup, swb_align_cause);
    accu_install_code(CODE, image, sizeof image);

    for (unsigned i = 0; i < expected; ++i) {
        const unsigned cell = profile == 2 ? expected - 1 - i : i;
        const unsigned group = cell / (4 * SWB_ARMS);
        const unsigned arm = cell / 4 % SWB_ARMS;
        struct swb_row *const row = &rows[p->count++];
        row->source = ((cell / 2) ^ arm) & 1 ? SWB_ALT_SOURCE : SOURCE;
        row->tap.offset = offsets[group];
        row->tap.bank = (cell ^ group ^ arm) & 1;
        row->tap.arm = arm;
        row->tap.errors = swb_observe(row, p);
        p->errors |= row->tap.errors;

        if (row->tap.errors & (BAD_SETUP | BAD_STOP))
            break;
    }
finished:
    for (unsigned i = 0; i < 14; ++i)
        p->vi_after[i] = vi[i];
    p->final_ri = *ri;
    if (!address_video_guard(device_state(), false) ||
            p->vi_before[7] != 3093 || p->vi_after[7] != p->vi_before[7] ||
            ((p->initial_ri ^ p->final_ri) & ~(uint32_t)BANK))
        p->errors |= BAD_VIDEO;

    if (p->count != p->expected)
        p->errors |= BAD_SETUP;
    for (unsigned i = 0; i < p->count; ++i)
        if (!rows[i].tap.errors && rows[i].tap.arm >= SWB_TAPS) {
            rows[i].tap.errors = swb_tap_checks(&rows[i]);
            p->errors |= rows[i].tap.errors;
        }
    accu_exact(result, p->errors, 0);
    if (!p->errors)
        swb_score(result, p, rows, offsets, count);

    accu_probe_capture(SWB_ID, p, sizeof(*p) + p->count * sizeof(*rows));
}

static const struct accu_parameter_range swb_ranges[] = {{1, 2, 1, "Full BANK sweep, forward or reverse"}};
static const struct accu_parameters swb_parameters = {.ranges = swb_ranges, .range_count = 1};
const struct accu_test_meta accu_meta_2494 = {.parameters = &swb_parameters};
