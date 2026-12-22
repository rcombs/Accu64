#include "sp_fixed_work_register_layout.h"

enum {
    FWR_ID = 2540, FWR_MAGIC = 0x46575231, /* FWR1 */
    FWR_CPU_PHASE = 2, FWR_WIDTHS = 3, FWR_PADDINGS = 2, FWR_COMPACT_PHASES = 2,
    FWR_DRAIN_AGE = 940, FWR_BAD_ACTIVE = 128, FWR_BAD_MATCH = 256,
    FWR_SCALAR_COMPENSATION = 2,
};
enum { FWR_SCALAR, FWR_BUSY, FWR_ADDRESS, FWR_MODES };

struct fwr_row {
    uint32_t order, bank, width, phase, padding, observer, flags, work;
    uint32_t edge[2], ri[2], opening[3], release[2];
    struct soc_stamp negative, positive, post;
    uint32_t cause_polls;
    uint32_t marker, busy, value, mi, ack, pc, status, mem, dram, rd, wr, errors, hash;
};
struct fwr_packet {
    uint32_t magic, version, argument, stride, count, expected, flags, elapsed;
    uint32_t source, local, rows_per_dma, iterations, mask, initial_ri, video[4];
    uint32_t cpu_release, cpu_cause, rsp_entry, rsp_offer, rsp_read, cpu_phase;
    struct fwr_row rows[SOC_ORDERS * SOC_BANKS * FWR_WIDTHS * FWR_PADDINGS * FWR_PHASES * FWR_MODES];
};
#define FWR_PACKET (*(struct fwr_packet *)ACCU_SCRATCH(probe_packet))
_Static_assert(sizeof(struct fwr_row) == 160 && offsetof(struct fwr_packet, rows) == 96 &&
               sizeof(struct fwr_packet) <= ACCU_probe_packet_BYTES,
               "FWR1 packet layout");

extern const uint32_t accu_soc_wait[], accu_soc_return[];
extern const uint32_t accu_fwr_wait[], accu_fwr_cause[], accu_fwr_wait_end[];
extern const uint32_t accu_fwr_rsp[], accu_fwr_offer[], accu_fwr_first[], accu_fwr_read[];
extern const uint32_t accu_fwr_repeat[], accu_fwr_rsp_end[], accu_fwr_sham[], accu_fwr_addr[];

static void fwr_restore(void)
{
    soc_restore_devices(FWR_PACKET.mask);
}

static void fwr_capture(struct accu_result *r)
{
    (void)r;
    struct fwr_packet *const p = &FWR_PACKET;
    p->elapsed = TICKS_READ() - p->elapsed;
    accu_probe_capture(FWR_ID, p, offsetof(struct fwr_packet, rows) + p->count * sizeof p->rows[0]);
}

static unsigned fwr_pc(const uint32_t *word)
{
    return SOC_RSP_PC + ((uintptr_t)word - (uintptr_t)accu_fwr_rsp);
}

static unsigned fwr_descriptor(const struct fwr_row *r)
{
    return r->width ? ((SOC_ROWS - 1) << 12) | (r->width - 1) : 0;
}

static uint32_t fwr_instruction(const struct fwr_row *r, const uint32_t *word)
{
    const uint32_t instruction = *word;
    if (!r->width && word == accu_fwr_offer)
        return 0;
    if (word == accu_fwr_first || word == accu_fwr_repeat) {
        /* SGI RSP Programmer's Guide, pp. 43–44. Scalar results are
           bypassed, while coprocessor moves have a result hazard.
           Two ordinary slots match the scalar control to the measured
           dry register cadence without touching the dependent branch. */
        const unsigned scalar_slots = r->observer == FWR_SCALAR ? FWR_SCALAR_COMPENSATION : 0;
        const unsigned slots = word == accu_fwr_first ? r->phase : r->padding + scalar_slots;
        return (instruction & 0xffff0000u) | ((instruction - slots) & 0xffff);
    }
    if (word == accu_fwr_read) {
        static const uint32_t *const reads[FWR_MODES] = {accu_fwr_sham, accu_fwr_read, accu_fwr_addr};
        return *reads[r->observer];
    }
    return instruction;
}

static bool fwr_stage(const struct fwr_row *r)
{
    const unsigned end = fwr_pc(accu_fwr_rsp_end);
    if (end + 4 >= SOC_LOCAL - SOC_GUARD_WORDS * 4)
        return false;
    soc_sp[SOC_SP_STATUS] = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_BROKE | SP_WSTATUS_CLEAR_INTR |
                           SP_WSTATUS_CLEAR_SSTEP | SP_WSTATUS_SET_INTR_BREAK;
    for (const uint32_t *word = accu_fwr_rsp; word < accu_fwr_rsp_end; ++word)
        soc_local[(SOC_BANK_BYTES + fwr_pc(word)) / 4] = fwr_instruction(r, word);
    soc_local[(SOC_BANK_BYTES + SOC_RSP_PC - 4) / 4] = SOC_GUARD;
    soc_local[(SOC_BANK_BYTES + end) / 4] = SOC_GUARD;
    soc_local[FWR_OUT_VALUE / 4] = soc_local[FWR_OUT_BUSY / 4] = SOC_GUARD;
    return ifg_prime(r->bank, fwr_descriptor(r), SOC_RSP_PC);
}

static void fwr_data(struct fwr_row *r)
{
    r->errors = ifg_payload(r->bank, SOC_ROWS * r->width / 4, &r->hash);
    for (const uint32_t *word = accu_fwr_rsp; word < accu_fwr_rsp_end; ++word)
        r->errors += soc_local[(SOC_BANK_BYTES + fwr_pc(word)) / 4] != fwr_instruction(r, word);
    r->errors += soc_local[(SOC_BANK_BYTES + SOC_RSP_PC - 4) / 4] != SOC_GUARD;
    r->errors += soc_local[(SOC_BANK_BYTES + fwr_pc(accu_fwr_rsp_end)) / 4] != SOC_GUARD;
    r->errors += soc_local[SOC_IN_DRAM / 4] != SOC_SOURCE;
    r->errors += soc_local[SOC_IN_LOCAL / 4] != SOC_LOCAL + r->bank * SOC_BANK_BYTES;
    r->errors += soc_local[SOC_IN_LENGTH / 4] != fwr_descriptor(r);
    if (r->errors)
        r->flags |= SOC_BAD_DATA;
}

static void fwr_apertures(struct fwr_row *r)
{
    const struct soc_work *const w = &SOC_WORK;
    memcpy(r->edge, w->edge, sizeof r->edge);
    memcpy(r->release, w->release, sizeof r->release);
    memcpy(r->opening, w->opening, sizeof r->opening);
    r->ri[0] = w->ri;
    r->negative = w->slot[0].cause;
    r->positive = w->slot[1].cause;
    r->cause_polls = w->count;

    const unsigned half = w->opening[1] - w->opening[0] - 1;
    const unsigned age = w->release[0] - w->edge[1];
    if ((w->ri & (SOC_RI_ENABLE | SOC_RI_BANK)) != (SOC_RI_ENABLE | SOC_RI_BANK) ||
        w->ri != r->ri[1] || w->edge[1] - w->edge[0] > 60 ||
        age < SOC_AGE + 44 || age > SOC_AGE + 70 || half > 1 ||
        2 * (w->opening[2] % 3) + half != FWR_CPU_PHASE ||
        w->opening[2] - w->opening[0] != 4 || w->release[1] - w->release[0] > 12 ||
        w->prime != soc_word(SOC_PRIME_LOCAL / 4))
        r->flags |= SOC_BAD_PHASE;

    if (!r->cause_polls || (w->initial & SOC_IP2) || (r->negative.value & SOC_IP2) ||
        !(r->positive.value & SOC_IP2) || r->positive.hi - r->negative.lo > 14 ||
        r->positive.hi - r->release[0] > 1800 ||
        r->post.lo - r->positive.hi > 64 || r->post.hi - r->post.lo > 24 ||
        !(r->mi & SOC_MI_SP) || (r->ack & SOC_MI_SP))
        r->flags |= SOC_BAD_IRQ;
}

static void fwr_measure(struct fwr_row *r)
{
    if (!fwr_stage(r)) {
        r->flags |= SOC_BAD_SETUP;
        return;
    }

    const struct soc_plan plan = {FWR_CPU_PHASE, 0, 0, 0xa0000000u | (SOC_SOURCE + SOC_PRIME_LOCAL)};
    memset(&SOC_WORK, 0, sizeof SOC_WORK);
    void *const entry = ACCU_SCRATCH(grant_release_code);
    ((void (*)(struct soc_work *, const struct soc_plan *, void *))entry)(&SOC_WORK, &plan, entry);

    /* This is a separate post-IRQ read. No SP MMIO belongs to the
       Count bracket or to the fixed-work interval. */
    const uint32_t lo = TICKS_READ();
    const uint32_t value = soc_sp[SOC_SP_STATUS];
    const uint32_t hi = TICKS_READ();
    r->post = (struct soc_stamp){lo, value, hi};
    if (!(SOC_WORK.slot[1].cause.value & SOC_IP2))
        soc_sp[SOC_SP_STATUS] = SP_WSTATUS_SET_HALT;
    while (SOC_WORK.count && TICKS_READ() - SOC_WORK.release[0] < FWR_DRAIN_AGE) {}
    if (!soc_drain()) {
        r->flags |= SOC_BAD_FINAL;
        return;
    }
    /* RI is sampled only after drain. The earlier BUSY witnesses do
       not poll RI or inject traffic into the timed register loop. */
    r->ri[1] = *soc_ri;
    r->pc = *soc_pc;
    r->mi = *soc_mi;
    r->status = soc_sp[SOC_SP_STATUS];
    r->mem = soc_sp[SOC_MEM];
    r->dram = soc_sp[SOC_DRAM];
    r->rd = soc_sp[SOC_RD_LEN];
    r->wr = soc_sp[SOC_WR_LEN];
    if (soc_sp[SOC_BUSY] || soc_sp[SOC_FULL])
        r->flags |= SOC_BAD_FINAL;
    soc_sp[SOC_SP_STATUS] = SP_WSTATUS_CLEAR_INTR;
    sync_bus();
    r->ack = *soc_mi;
    r->work = soc_local[SOC_OUT_POLLS / 4];
    r->marker = soc_local[SOC_OUT_DONE / 4];
    r->busy = soc_local[FWR_OUT_BUSY / 4];
    r->value = soc_local[FWR_OUT_VALUE / 4];
    fwr_apertures(r);
    fwr_data(r);

    const bool live = r->width != 0;
    const unsigned bytes = SOC_ROWS * r->width;
    const unsigned mem = live ? SOC_LOCAL + r->bank * SOC_BANK_BYTES + bytes : SOC_PRIME_LOCAL + 8;
    const unsigned dram = SOC_SOURCE + (live ? bytes : SOC_PRIME_LOCAL + 8);
    const unsigned stopped = SOC_STOPPED | (live ? SP_STATUS_DMA_BUSY : 0);
    if ((r->post.value & (SOC_STOPPED | SOC_DMA)) != stopped || r->busy != live)
        r->flags |= FWR_BAD_ACTIVE;
    if (r->observer == FWR_BUSY && r->value != live)
        r->flags |= FWR_BAD_ACTIVE;
    if (r->observer == FWR_SCALAR && r->value)
        r->flags |= SOC_BAD_FINAL;
    if (r->observer == FWR_ADDRESS) {
        const unsigned progress = r->value - SOC_SOURCE;
        if (live ? progress >= bytes || (progress & 7) : progress != 0 && progress != SOC_PRIME_LOCAL + 8)
            r->flags |= SOC_BAD_FINAL;
    }
    if ((r->status & (SOC_STOPPED | SOC_DMA)) != SOC_STOPPED ||
        r->pc != fwr_pc(accu_fwr_rsp_end) - 4 || r->work != FWR_ITERATIONS || r->marker != SOC_DONE ||
        r->mem != mem || r->dram != dram || r->rd != 0xff8 || r->wr != 0xff8)
        r->flags |= SOC_BAD_FINAL;
}

static struct soc_band fwr_irq(const struct fwr_row *r)
{
    return (struct soc_band){r->negative.lo - r->release[1], r->positive.hi - r->release[0]};
}

static struct soc_band fwr_difference(struct soc_band a, struct soc_band b)
{
    return (struct soc_band){a.lo - b.hi, a.hi - b.lo};
}

static void fwr_bound(struct fwr_packet *p, struct soc_band window, int lo, int hi)
{
    if (!accu_timing_overlaps(window.lo, window.hi, lo, hi))
        p->flags |= SOC_BAD_TIMING;
}

static bool fwr_match(struct fwr_packet *p, const struct fwr_row *const *rows, unsigned count)
{
    unsigned lo = 0, hi = UINT32_MAX;
    for (unsigned i = 0; i < count; ++i) {
        const struct fwr_row *const r = rows[i];
        if (r->flags || r->ri[0] != rows[0]->ri[0]) {
            p->flags |= FWR_BAD_MATCH;
            return false;
        }
        const unsigned lower = r->release[0] - r->edge[1], upper = r->release[1] - r->edge[0];
        if (lower > lo)
            lo = lower;
        if (upper < hi)
            hi = upper;
    }
    if (lo <= hi)
        return true;
    p->flags |= FWR_BAD_MATCH;
    return false;
}

static void fwr_compare(struct fwr_packet *p, const struct fwr_row *a, const struct fwr_row *b, int lo, int hi)
{
    const struct fwr_row *const pair[] = {a, b};
    if (fwr_match(p, pair, 2))
        fwr_bound(p, fwr_difference(fwr_irq(a), fwr_irq(b)), lo, hi);
}

static bool fwr_dmem_stall(const struct fwr_row *r)
{
    return !r->bank && r->width && r->padding == 2;
}

static bool fwr_imem_scalar_stall(const struct fwr_row *r)
{
    return r->bank && r->width == 16 && r->padding == 3;
}

static void fwr_grade(struct fwr_packet *p)
{
    /* Measured Count apertures for each bank, transfer size, cadence,
       and scalar or register treatment. Score separate signed contrasts
       below so a common offset cannot satisfy the register result. */
    static const unsigned centers[SOC_BANKS][FWR_WIDTHS][FWR_PADDINGS][2] = {
        {{{554, 554}, {604, 604}}, {{554, 603}, {604, 604}}, {{554, 603}, {604, 604}}},
        {{{554, 554}, {604, 604}}, {{603, 604}, {609, 608}}, {{606, 608}, {700, 608}}},
    };
    const unsigned arms = FWR_WIDTHS * FWR_MODES;
    for (unsigned start = 0; start < p->count; start += arms) {
        const struct fwr_row *const group = &p->rows[start];
        const struct fwr_row *at[FWR_WIDTHS][FWR_MODES];
        for (unsigned i = 0; i < arms; ++i) {
            const struct fwr_row *const r = &group[i];
            const unsigned w = r->width / 8;
            at[w][r->observer] = r;
            if (!r->flags) {
                const int center = centers[r->bank][w][r->padding - 2][r->observer != FWR_SCALAR];
                fwr_bound(p, fwr_irq(r), center - 16, center + 16);
            }
        }
        if (group->padding == 3) {
            const struct fwr_row *const previous = group->order ? group + arms : group - arms;
            for (unsigned mode = 0; mode < FWR_MODES; ++mode) {
                const unsigned cell = group->order ? arms - 1 - mode : mode;
                fwr_compare(p, at[0][mode], &previous[cell], 36, 61);
            }
        }
        for (unsigned w = 0; w < FWR_WIDTHS; ++w) {
            const struct fwr_row *const scalar = at[w][FWR_SCALAR];
            fwr_compare(p, at[w][FWR_ADDRESS], at[w][FWR_BUSY], -5, 5);
            const bool dmem = fwr_dmem_stall(scalar);
            const bool imem = fwr_imem_scalar_stall(scalar);
            for (unsigned mode = FWR_BUSY; mode < FWR_MODES; ++mode) {
                const struct fwr_row *const read = at[w][mode];
                fwr_compare(p, read, scalar, dmem ? 34 : imem ? -107 : -16, dmem ? 61 : imem ? -76 : 16);
                if (w) {
                    const struct fwr_row *const dry_read = at[0][mode], *const dry_scalar = at[0][FWR_SCALAR];
                    const struct fwr_row *const quartet[] = {read, scalar, dry_read, dry_scalar};
                    if (fwr_match(p, quartet, 4)) {
                        const struct soc_band live = fwr_difference(fwr_irq(read), fwr_irq(scalar));
                        const struct soc_band dry = fwr_difference(fwr_irq(dry_read), fwr_irq(dry_scalar));
                        fwr_bound(p, fwr_difference(live, dry),
                                  dmem ? 28 : imem ? -116 : -30, dmem ? 68 : imem ? -67 : 25);
                    }
                }
            }
        }
    }
}

static void fwr_test(struct accu_result *r)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(r, ACCU_SKIP_TV_REGION);
        return;
    }
    uint32_t *const source = accu_expansion_workspace(SOC_SOURCE, SOC_PAGE);
    if (!source) {
        accu_skip(r, ACCU_SKIP_RUNTIME_CONFIG);
        return;
    }
    const uint32_t mask = soc_mi[1];
    if (!accu_probe_claim_sp_video(r))
        return;
    C0_WRITE_STATUS(C0_STATUS() & ~1u);

    struct fwr_packet *const p = &FWR_PACKET;
    memset(p, 0, offsetof(struct fwr_packet, rows));
    p->magic = FWR_MAGIC;
    p->version = 2;
    p->argument = accu_test_argument();
    p->stride = sizeof(struct fwr_row);
    p->source = SOC_SOURCE;
    p->local = SOC_LOCAL;
    p->rows_per_dma = SOC_ROWS;
    p->iterations = FWR_ITERATIONS;
    p->mask = mask;
    p->elapsed = TICKS_READ();
    const unsigned phases = p->argument ? FWR_PHASES : FWR_COMPACT_PHASES;
    const unsigned arms = SOC_BANKS * phases * FWR_PADDINGS * FWR_WIDTHS * FWR_MODES;
    p->expected = SOC_ORDERS * arms;
    accu_on_cleanup(fwr_restore);
    accu_after_cleanup(fwr_capture);
    const size_t tail_bytes = (uintptr_t)accu_fwr_wait_end - (uintptr_t)accu_fwr_wait;
    if (tail_bytes > (uintptr_t)accu_soc_return - (uintptr_t)accu_soc_wait ||
        !accu_probe_quiet_ntsc_video() || accu_refresh_devices_busy()) {
        p->flags = SOC_BAD_SETUP;
        goto done;
    }
    p->video[0] = soc_vi[0];
    p->video[1] = soc_vi[9];
    p->video[2] = soc_vi[10];
    p->video[3] = soc_vi[7];
    p->initial_ri = *soc_ri;
    if (p->video[0] || p->video[1] || p->video[2] != 0x03ff0000 ||
        p->video[3] != REFRESH_NTSC_TOTAL || !(p->initial_ri & SOC_RI_ENABLE)) {
        p->flags = SOC_BAD_SETUP;
        goto done;
    }
    soc_mi[1] = 0x555;
    soc_mi[1] = 2;
    for (unsigned i = 0; i < SOC_PAGE / 4; ++i)
        source[i] = soc_word(i);
    data_cache_hit_writeback_invalidate(source, SOC_PAGE);
    const uintptr_t entry = (uintptr_t)ACCU_SCRATCH(grant_release_code);
    const uintptr_t tail = entry + ((uintptr_t)accu_soc_wait - (uintptr_t)accu_soc_cpu);
    accu_install_code((void *)entry, accu_soc_cpu, SOC_CODE_BYTES);
    accu_install_code((void *)tail, accu_fwr_wait, tail_bytes);
    p->cpu_release = entry + ((uintptr_t)accu_soc_release - (uintptr_t)accu_soc_cpu);
    p->cpu_cause = tail + ((uintptr_t)accu_fwr_cause - (uintptr_t)accu_fwr_wait);
    p->rsp_entry = SOC_RSP_PC;
    p->rsp_offer = fwr_pc(accu_fwr_offer);
    p->rsp_read = fwr_pc(accu_fwr_read);
    p->cpu_phase = FWR_CPU_PHASE;

    for (unsigned pass = 0; pass < SOC_ORDERS; ++pass) {
        const unsigned order = pass ^ (p->argument == 2);
        for (unsigned visit = 0; visit < arms; ++visit) {
            const unsigned cell = order ? arms - 1 - visit : visit;
            const unsigned group = cell / (FWR_WIDTHS * FWR_MODES);
            struct fwr_row *const row = &p->rows[p->count++];
            *row = (struct fwr_row){
                .order = order, .bank = group / (phases * FWR_PADDINGS), .width = cell / FWR_MODES % FWR_WIDTHS * 8,
                .phase = group / FWR_PADDINGS % phases * (p->argument ? 1 : 6),
                .padding = 2 + group % FWR_PADDINGS, .observer = cell % FWR_MODES,
            };
            fwr_measure(row);
            p->flags |= row->flags;
            if ((row->flags & SOC_BAD_SETUP) || (soc_sp[SOC_SP_STATUS] & SOC_DMA))
                goto done;
        }
    }
done:
    if (p->count != p->expected)
        p->flags |= SOC_BAD_SETUP;
    else
        fwr_grade(p);
    accu_exact_scored(r, p->flags, SOC_BAD_TIMING);
}

static const struct accu_parameter_range fwr_ranges[] = {
    {1, 1, 1, "All twelve first-read phases, both banks"},
    {2, 2, 1, "All twelve first-read phases, reverse first"},
};
static const struct accu_parameters fwr_parameters = {
    .ranges = fwr_ranges, .range_count = sizeof fwr_ranges / sizeof *fwr_ranges,
};
const struct accu_test_meta accu_meta_2540 = {.parameters = &fwr_parameters};

ACCU_TEST_TABLE(accu_sp_fixed_work_register_tests) = {
    ACCU_EXPANSION_TEST(FWR_ID, "sp.fixed-work-register-turn (Count)", fwr_test,
                        .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_2540),
    {0},
};
