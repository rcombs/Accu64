enum {
    SBP_ID = 2495, SBP_MAGIC = 0x53425031, /* SBP1 */
    SBP_MARKER = 0, SBP_TAPS = 1, SBP_OTHER = SOURCE + 0x800,
    SBP_BAD_PRIME = 1 << 14,
};
enum { SBP_NONE, SBP_SAME, SBP_DISPLACED, SBP_PRIMES };
enum { SBP_LEN, SBP_WORD, SBP_BUSY, SBP_OBSERVERS };
static const uint8_t sbp_slots[] = {16, 18, 24, 60};
static const int16_t sbp_default[] = {FAR_BEFORE, AT_EDGE, AFTER_EDGE};
static const int16_t sbp_full[] = {
    FAR_BEFORE, -24, -16, -12, AT_EDGE, -4, 0, 4, AFTER_EDGE, 16, 24, LATE, FAR_AFTER,
};
enum {
    SBP_ARMS = SBP_TAPS + ARRAY_COUNT(sbp_slots) * SBP_OBSERVERS, SBP_COHORT = 4 * SBP_ARMS,
    SBP_COMPACT_COHORT = 4 * (SBP_ARMS - SBP_OBSERVERS),
    SBP_COMPACT_PRIME = 4 * (SBP_TAPS + SBP_OBSERVERS),
};

struct sbp_work {
    struct sbe_trace trace;
    uint32_t prime_addr, prime_open, prime_close, prime_value;
    uint32_t condition_open, condition_close, condition_value;
};
struct sbp_row {
    uint32_t spacing, prime;
    uint32_t prime_open, prime_close, prime_value;
    uint32_t condition_age;
    struct sbe_row trial;
};

extern const uint32_t sbp_warm_end[], sbp_launch[], sbp_release_word[], sbp_tail[], sbp_terminal[];
extern const uint32_t sbp_prime[], sbp_prime_lw[], sbp_prime_sham[], sbp_wait[], sbp_record[];
extern const uint32_t sbp_condition[], sbp_condition_record[];
extern const uint32_t sbp_release_word_1508[], sbp_cpu_end[];
_Static_assert(sizeof(struct sbp_row) == 260 &&
               sizeof(struct sbe_packet) + SBP_COHORT *
                   (ARRAY_COUNT(sbp_full) + 2 * ARRAY_COUNT(sbp_default)) *
                   sizeof(struct sbp_row) <= ACCU_probe_packet_BYTES &&
               SBP_CPU_BYTES <= SBP_WORK_OFFSET &&
               SBP_WORK_OFFSET + sizeof(struct sbp_work) <= ACCU_grant_release_code_BYTES &&
               offsetof(struct sbp_work, prime_addr) == SBP_PRIME_ADDR &&
               offsetof(struct sbp_work, prime_open) == SBP_PRIME_OPEN &&
               offsetof(struct sbp_work, prime_close) == SBP_PRIME_CLOSE &&
               offsetof(struct sbp_work, prime_value) == SBP_PRIME_VALUE &&
               offsetof(struct sbp_work, condition_open) == SBP_CONDITION_OPEN &&
               offsetof(struct sbp_work, condition_close) == SBP_CONDITION_CLOSE &&
               offsetof(struct sbp_work, condition_value) == SBP_CONDITION_VALUE &&
               SBP_DISPLACED_BUS == (0xa0000000u | SBP_OTHER) &&
               SBP_OTHER + 16 < (ACCU_SCRATCH_BASE & 0x1fffffff) + ACCU_PROBE_PACKET_OFFSET,
               "SBP1 capture, sampler and prime layout");

static void sbp_image(uint32_t image[SBP_CPU_BYTES / 4], bool marker, bool prime)
{
    memcpy(image, sbe_cpu, SBP_CPU_BYTES);
    image[sbp_warm_end - sbe_cpu] += SBP_CPU_BYTES - SBE_CPU_BYTES;
    image[sbp_launch - sbe_cpu] = scg_branch(0x10000000, sbp_launch, sbp_prime);
    image[sbp_release_word - sbe_cpu] = *sbp_release_word_1508;
    image[sbp_tail - sbe_cpu] += RESPONSE_FINISH_WAIT - SBE_QUIET_TAIL;
    image[sbp_terminal - sbe_cpu] = scg_branch(0x10000000, sbp_terminal, sbp_record);
    if (!marker)
        image[sbe_cause_setup - sbe_cpu] = scg_branch(0x10000000, sbe_cause_setup, sbp_wait);

    if (!prime)
        image[sbp_prime_lw - sbe_cpu] = *sbp_prime_sham;
}

static void sbp_install(bool marker, bool prime)
{
    uint32_t image[SBP_CPU_BYTES / 4];
    sbp_image(image, marker, prime);
    image[sbp_launch - sbe_cpu] = scg_branch(0x10000000, sbp_launch, sbp_condition);
    image[sbp_terminal - sbe_cpu] = scg_branch(0x10000000, sbp_terminal, sbp_condition_record);
    accu_install_code(CODE, image, sizeof image);
}

static void sbp_worker(unsigned spacing, unsigned arm)
{
    const unsigned offer = sbe_rsp_offer - sbe_rsp;
    const unsigned slots = sbe_rsp_slots - sbe_rsp;
    imem[sbe_rsp_early - sbe_rsp] = spacing ? *sbe_rsp_early : 0;
    imem[offer - 1] = spacing ? 0 : *sbe_rsp_early;
    imem[64] = arm == SBP_MARKER ? *sbe_rsp_marker_init : 0;
    for (unsigned i = 0; i <= RESPONSE_MAX_GAP; ++i)
        imem[slots + i] = 0;

    if (arm == SBP_MARKER) {
        imem[slots] = *sbe_rsp_marker;
    } else {
        /* RSP Programmer's Guide, table 4-1 and chapter 4 DMA setup. */
        static const uint32_t taps[] = {0x400f1000, 0x8c0f0000 | RESPONSE_DESTINATION, 0x400f3000};
        const unsigned tap = arm - SBP_TAPS;
        imem[slots + sbp_slots[tap / SBP_OBSERVERS]] = taps[tap % SBP_OBSERVERS];
    }
    sync_bus();
}

static unsigned sbp_visit(struct sbp_row *row, const struct sbe_packet *p)
{
    if (!prepare(ADDRESS_LENGTH))
        return BAD_SETUP;
    struct sbe_row *const r = &row->trial;
    const bool marker = r->arm == SBP_MARKER;
    sbp_worker(row->spacing, r->arm);
    sbp_install(marker, row->prime != SBP_NONE);
    volatile struct sbp_work *const work = UncachedAddr(CODE + SBP_WORK_OFFSET);
    *work = (struct sbp_work){.prime_addr = 0xa0000000u |
                                (row->prime == SBP_DISPLACED ? SBP_OTHER : SOURCE)};
    ((sbe_run *)CODE)(&work->trace, r->offset, r->bank * BANK, CODE);
    r->trace = work->trace;
    row->prime_open = work->prime_open;
    row->prime_close = work->prime_close;
    row->prime_value = work->prime_value;

    const unsigned condition_open = r->trace.release.lo - work->condition_open;
    const unsigned condition_close = r->trace.release.lo - work->condition_close;
    row->condition_age = (condition_open & 0xffff) * 0x10000 + (condition_close & 0xffff);
    unsigned errors = terminal_common(r, p->end_pc, SOURCE, false, true) |
                      launch_checks(r, p->initial_ri);
    if (work->condition_value != tag(0) || condition_open > SBP_CONDITION_LEAD + 12 ||
            condition_close >= condition_open || condition_close <= r->trace.release.lo - row->prime_open ||
            row->prime_value != (row->prime ? tag(0) : 0) ||
            r->trace.release.lo - row->prime_open > SBP_PRIME_LEAD + 12 ||
            r->trace.release.lo - row->prime_close > SBP_PRIME_LEAD + 12 ||
            row->prime_close - row->prime_open >= SBP_PRIME_LEAD)
        errors |= SBP_BAD_PRIME;

    if (marker)
        return errors | (r->sample == RESPONSE_SHAM_VALUE ? 0 : BAD_SHAM);
    switch ((r->arm - SBP_TAPS) % SBP_OBSERVERS) {
    case SBP_LEN:
        return errors | (r->sample == 0 || r->sample == 0xff8 ? 0 : BAD_SAMPLE_LEN);
    case SBP_WORD:
        return errors | (r->sample == GUARD || r->sample == tag(0) ? 0 : BAD_SAMPLE_DATA);
    default:
        return errors | (r->sample <= 1 ? 0 : BAD_BUSY);
    }
}

/* Check the bank bit at each observation point. The low address can be correct
 * even if the switch between DMEM and IMEM becomes visible too early. */
static unsigned sbp_grade_tap(const struct sbp_row *row)
{
    const struct sbe_row *const r = &row->trial;
    const unsigned tap = r->arm - SBP_TAPS;
    const unsigned slot = sbp_slots[tap / SBP_OBSERVERS];
    const bool peak = r->offset == AT_EDGE;
    const bool shoulder = r->offset == AFTER_EDGE;
    const bool far = r->offset == FAR_BEFORE || r->offset >= LATE;
    if (!far && !peak && !shoulder)
        return 0;

    const bool visible = far ? slot >= 24 || row->prime == SBP_SAME : shoulder && slot == 60;
    switch (tap % SBP_OBSERVERS) {
    case SBP_LEN: {
        /* At +8 the length transition starts near slot 24. The
           earlier busy and old-word cuts remain well separated. */
        if (shoulder && slot == 24)
            return 0;
        const bool length = far || slot == 60;
        return r->sample == (length ? 0xff8 : 0) ? 0 : BAD_SAMPLE_LEN;
    }
    case SBP_WORD:
        return r->sample == (visible ? tag(0) : GUARD) ? 0 : BAD_SAMPLE_DATA;
    default:
        return r->sample == !visible ? 0 : BAD_BUSY;
    }
}

static void sp_address_bank_publication(struct accu_result *result)
{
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

    const unsigned profile = accu_test_argument();
    const unsigned width = profile ? ARRAY_COUNT(sbp_full) : ARRAY_COUNT(sbp_default);
    const unsigned base_cohort = profile ? SBP_COHORT : SBP_COMPACT_COHORT;
    const unsigned baseline = base_cohort * width;
    const unsigned prime_cohort = profile ? SBP_COHORT : SBP_COMPACT_PRIME;
    const unsigned expected = baseline +
        prime_cohort * (SBP_PRIMES - 1) * (profile ? ARRAY_COUNT(sbp_default) : 1);
    struct sbe_packet *const p = &PACKET;
    struct sbp_row *const rows = (void *)p->rows;

    memset(p, 0, sizeof(*p) + expected * sizeof(*rows));
    p->magic = SBP_MAGIC;
    p->version = 3;
    p->profile = profile;
    p->expected = expected;
    p->stride = sizeof(struct sbp_row);
    p->period = SBE_REFRESH_PERIOD;
    p->source = SOURCE;
    p->destination = RESPONSE_DESTINATION;
    p->offer_pc = (sbe_rsp_offer - sbe_rsp) * 4;
    p->dram_pc = (sbe_rsp_early - sbe_rsp) * 4;
    p->sample_pc = (sbe_rsp_slots - sbe_rsp) * 4;
    p->end_pc = (sbe_rsp_end - sbe_rsp - 1) * 4;
    p->code = (uintptr_t)CODE;
    p->release_pc = p->code + (sbe_release_pc - sbe_cpu) * 4;

    if (!address_video(false) || !address_video_guard(device_state(), false)) {
        p->errors |= BAD_VIDEO;
        goto done;
    }
    for (unsigned i = 0; i < 14; ++i)
        p->vi_before[i] = vi[i];
    p->initial_ri = *ri;
    if (!(p->initial_ri & REFRESH_ENABLE)) {
        p->errors |= BAD_SETUP;
        goto done;
    }

    data_cache_hit_writeback_invalidate((void *)(0x80000000u | SBP_OTHER), 16);
    *(volatile uint32_t *)(0xa0000000u | SBP_OTHER) = tag(0);
    install_rsp(p->offer_pc - 4);
    for (unsigned i = 0; i < expected; ++i) {
        const unsigned cell = profile == 2 ? expected - 1 - i : i;
        const unsigned group = cell < baseline ? cell / base_cohort :
                              width + (cell - baseline) / prime_cohort;
        unsigned arm = cell < baseline ? cell % base_cohort / 4 :
                       (cell - baseline) % prime_cohort / 4;
        /* Slot 18 repeats the qualified slot-16 control outcomes in
           Default. Both remain in the phase and prime sweep. */
        if (!profile && cell < baseline && arm >= SBP_TAPS + SBP_OBSERVERS)
            arm += SBP_OBSERVERS;
        const unsigned choice = group < width ? 0 : group - width;
        struct sbp_row *const row = &rows[p->count++];
        row->spacing = (((cell / 2) ^ arm) & 1) ? RESPONSE_ADDRESS_GAP : 0;
        row->prime = group < width ? SBP_NONE : SBP_SAME + choice % (SBP_PRIMES - 1);
        row->trial.offset = group < width ? (profile ? sbp_full[group] : sbp_default[group]) :
                            sbp_default[choice / (SBP_PRIMES - 1)];
        row->trial.bank = (cell ^ group ^ arm) & 1;
        row->trial.arm = arm;
        row->trial.errors = sbp_visit(row, p);
        p->errors |= row->trial.errors;

        if (row->trial.errors & (BAD_SETUP | BAD_STOP))
            break;
    }
done:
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
        if (!rows[i].trial.errors && rows[i].trial.arm != SBP_MARKER) {
            rows[i].trial.errors = sbp_grade_tap(&rows[i]);
            p->errors |= rows[i].trial.errors;
        }
    accu_exact(result, p->errors, 0);
    if (!p->errors)
        for (unsigned i = 0; i < p->count; ++i)
            if (rows[i].trial.arm == SBP_MARKER) {
                const struct sbe_trace *const t = &rows[i].trial.trace;
                /* Include one complete original Cause poll around the
                   scout bounds to account for CPU/RSP sampling phase. */
                const int32_t lower = rows[i].spacing ? 216 : 220;
                accu_timing_check(result, (int32_t)(t->irq.hi - t->release.lo), lower, lower + 9);
            }
    accu_probe_capture(SBP_ID, p, sizeof(*p) + p->count * sizeof(*rows));
}

static const struct accu_parameter_range sbp_ranges[] = {{1, 2, 1, "Full BANK and prime sweep, forward or reverse"}};
static const struct accu_parameters sbp_parameters = {.ranges = sbp_ranges, .range_count = 1};
const struct accu_test_meta accu_meta_2495 = {.parameters = &sbp_parameters};
