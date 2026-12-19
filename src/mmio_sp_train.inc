#include "mmio_sp_train_layout.h"

enum { MST_MAGIC = 0x4d535431, MST_COMPACT_MAGIC = 0x4d535430, MST_COMPACT_OFFSET = 0x18000 };
enum { MST_QUIET, MST_IN, MST_OUT, MST_DIRECTIONS };
enum { MST_DRY, MST_MI, MST_STATUS, MST_CLOCK, MST_RAM, MST_TARGETS };
enum { MST_SETUP = 1, MST_PAYLOAD = 2, MST_SAMPLER = 4, MST_IRQ = 8 };

struct mst_clock {
    uint32_t target, phase;
    struct aperture edge;
    uint32_t ri_lo, ri_hi;
    struct aperture release, reserved_access;
    uint32_t value, cause_before, cause_after;
    struct aperture irq, reserved_cause;
    uint32_t period;
    struct aperture first, last;
    uint32_t sum, slip;
};

struct mst_row {
    struct mst_clock cpu;
    uint32_t visit, direction, target, flags, polls, busy, mi, status, cursor, ri_after, ack;
};

struct mst_packet {
    uint32_t magic, count, stride, flags, access_pc, rsp_offer_pc, dma, ram, bytes, samples;
    uint32_t video, h, v;
    struct mst_row rows[];
};


extern const uint32_t accu_mst_image[], accu_mst_image_end[], accu_mst_access[];
extern const uint32_t accu_mst_worker[], accu_mst_worker_end[], accu_mst_offer[], accu_mst_length[];

static const uint8_t mst_targets[] = {DRY, MI, T_SP_STATUS, T_DP_CLOCK, RAM};
static const uint8_t mst_periods[] = {24, 64};

_Static_assert(offsetof(struct mst_clock, slip) == MST_SLIP &&
               sizeof(struct mst_clock) <= ACCU_rdp_restart_offer_live_BYTES &&
               MST_TARGETS == PSP_COUNT(mst_targets) &&
               MST_BYTES + 20 < 0xc00 && 0xc04 <= ACCU_dcr_source_BYTES &&
               MST_LOCAL + MST_BYTES + 4 <= 4096 &&
               PSR_DEFAULT_OFFSET + sizeof(struct psr_packet) + PSR_DEFAULT_GROUPS *
                   PSP_COUNT(psp_phases) * PSP_COUNT(psr_default_cuts) * PSR_ARMS * sizeof(struct psr_row)
                   <= MST_COMPACT_OFFSET &&
               MST_COMPACT_OFFSET + sizeof(struct mst_packet) + PSP_COUNT(mst_periods) *
                   MST_DIRECTIONS * MST_TARGETS * sizeof(struct mst_row) <= ACCU_probe_packet_BYTES &&
               sizeof(struct mst_packet) + 2 * PSP_COUNT(psp_phases) * PSP_COUNT(mst_periods) *
                   MST_DIRECTIONS * MST_TARGETS * sizeof(struct mst_row) <= ACCU_probe_packet_BYTES,
               "MST1 code and data layout");

static void mst_stage(unsigned direction, volatile uint32_t *ram, unsigned bytes)
{
    volatile uint32_t *const work = imem + RSP_ENTRY / 4;
    const unsigned words = accu_mst_worker_end - accu_mst_worker;
    for (unsigned i = 0; i < words; ++i)
        work[i] = accu_mst_worker[i];
    /* A single row encodes bytes minus one (RSP Programmer's Guide, p. 84). */
    work[accu_mst_length - accu_mst_worker] = (*accu_mst_length & 0xffff0000u) | (bytes - 1);
    work[accu_mst_offer - accu_mst_worker] = direction == MST_IN ? 0x40881000 :
                                             direction == MST_OUT ? 0x40881800 : 0;
    ram[-1] = ram[bytes / 4] = GUARD;
    dmem[MST_LOCAL / 4 - 1] = dmem[(MST_LOCAL + bytes) / 4] = GUARD;
    for (unsigned i = 0; i < bytes / 4; ++i) {
        ram[i] = direction == MST_OUT ? NEW_TAG : source_word(i);
        dmem[MST_LOCAL / 4 + i] = direction == MST_OUT ? source_word(i) : NEW_TAG;
    }
    dmem[MST_RESULT / 4] = dmem[MST_RESULT / 4 + 1] = GUARD;
    *sp_pc = RSP_ENTRY;
    sp[0] = MST_LOCAL;
    sp[1] = PhysicalAddr(ram);
    *sp_status = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_INTR |
                 SP_WSTATUS_CLEAR_BROKE | SP_WSTATUS_CLEAR_SSTEP | SP_WSTATUS_SET_INTR_BREAK;
    dma_barrier();
    /* Give every direction the same last deliberate CPU access. */
    (void)ram[0];
}

static uint32_t mst_collect(struct mst_row *row, volatile uint32_t *ram, unsigned bytes, unsigned samples,
                            unsigned age, uint32_t expected_word)
{
    const uint32_t physical = PhysicalAddr(ram);
    row->polls = dmem[MST_RESULT / 4];
    row->busy = dmem[MST_RESULT / 4 + 1];
    row->status = *sp_status;
    row->cursor = sp[1];
    row->mi = *mi_interrupt;
    row->ri_after = ri[4];
    *sp_status = SP_WSTATUS_CLEAR_INTR;
    dma_barrier();
    row->ack = *mi_interrupt;

    unsigned flags = 0;
    const struct mst_clock *const c = &row->cpu;
    if (!(c->ri_hi & PSP_BANK) || (c->ri_lo & PSP_BANK) ||
        c->release.lo - c->edge.hi < c->phase || c->release.lo - c->edge.hi > c->phase + 8 ||
        (row->status & 0xf) != 3 || row->busy ||
        !row->polls || row->polls > 0x4000 || (row->direction == MST_QUIET && row->polls != 1))
        flags |= MST_SETUP;
    if (!(row->mi & 1) || (row->ack & 1))
        flags |= MST_IRQ;
    if (c->first.lo - c->release.lo < age ||
        (samples > 1 && c->last.lo - c->first.lo < (samples - 1) * c->period - 8) ||
        c->last.hi - c->first.lo >= PSP_DONE_AGE || c->sum < samples ||
        (!row->target && (c->value != SEED || c->sum > 2 * samples)) ||
        (expected_word && c->value != expected_word))
        flags |= MST_SAMPLER;
    if (ram[-1] != GUARD || ram[bytes / 4] != GUARD ||
        dmem[MST_LOCAL / 4 - 1] != GUARD || dmem[(MST_LOCAL + bytes) / 4] != GUARD ||
        (row->direction && row->cursor != physical + bytes))
        flags |= MST_PAYLOAD;
    for (unsigned i = 0; i < bytes / 4; ++i)
        if (ram[i] != source_word(i) ||
            dmem[MST_LOCAL / 4 + i] != (row->direction ? source_word(i) : NEW_TAG))
            flags |= MST_PAYLOAD;
    return flags;
}

static uint32_t mst_trial(struct mst_row *row, volatile uint32_t *ram)
{
    struct mst_clock *const plan = (void *)ACCU_SCRATCH(rdp_restart_offer_live);
    void *const code = ACCU_SCRATCH(dcr_code);
    unsigned (*const sampler)(struct mst_clock *, void *) = code;
    const unsigned target = mst_targets[row->target];
    const uint32_t slot = target == DRY ? 0x00c01025u : *accu_mst_access; /* OR v0,a2,zero. */
    accu_install_code((uint32_t *)code + (accu_mst_access - accu_mst_image), &slot, sizeof slot);
    mst_stage(row->direction, ram, MST_BYTES);
    *plan = row->cpu;
    plan->target = addresses[target];
    if (sampler(plan, code))
        return MST_SETUP;

    /* The RSP whose loop is being counted sees no CPU status polling. */
    uint32_t tick, negative = plan->release.lo;
    bool irq = false;
    do {
        tick = TICKS_READ();
        if (C0_CAUSE() & PSP_IP2) {
            plan->irq = (struct aperture){negative, TICKS_READ()};
            irq = true;
            break;
        }
        negative = tick;
    } while (tick - plan->release.lo < PSP_DONE_AGE);
    row->cpu = *plan;
    if (!irq)
        return MST_IRQ;
    return mst_collect(row, ram, MST_BYTES, MST_SAMPLES, MST_START_AGE, target == RAM ? GUARD : 0);
}

/* The compact cohort keeps both rates, directions and all five CPU
   treatments. It uses the first RI launch stratum. */
static bool mst_matched(const struct mst_clock *a, const struct mst_clock *b)
{
    return a->ri_lo == b->ri_lo && a->ri_hi == b->ri_hi &&
        a->release.lo - a->edge.hi <= b->release.hi - b->edge.lo &&
        b->release.lo - b->edge.hi <= a->release.hi - a->edge.lo &&
        a->first.lo - a->release.hi <= b->first.lo - b->release.lo &&
        b->first.lo - b->release.hi <= a->first.lo - a->release.lo;
}

/* Compare the RDRAM pressure control to the same CPU train with
   the SP offer annulled. Keep the score in the owning row's Count
   unit. The RSP's local poll deltas have their own raw witness. */
static bool mst_score(struct accu_result *result, const struct mst_packet *report)
{
    enum { CELLS = MST_DIRECTIONS * MST_TARGETS };
    for (unsigned first = 0; first < report->count; first += CELLS) {
        const struct mst_row *const rows = &report->rows[first];
        const bool reverse = rows[0].visit != 0;
        const struct mst_clock *const parked = &rows[reverse ? CELLS - 1 - MST_RAM : MST_RAM].cpu;
        for (unsigned direction = MST_IN; direction <= MST_OUT; ++direction) {
            const unsigned cell = MST_TARGETS * direction + MST_RAM;
            const struct mst_clock *const live = &rows[reverse ? CELLS - 1 - cell : cell].cpu;
            if (!mst_matched(parked, live))
                return false;
            const int32_t extra = (int32_t)live->sum - (int32_t)parked->sum;
            accu_timing_check(result, extra, live->period == 24 ? 100 : 52, live->period == 24 ? 150 : 94);
        }
    }
    return true;
}

static void sp_register_train(struct accu_result *result, bool compact)
{
    void *const code = ACCU_SCRATCH(dcr_code);
    volatile uint32_t *const ram = BUFFER + 4;
    struct mst_packet *const report = (void *)(ACCU_SCRATCH(probe_packet) + (compact ? MST_COMPACT_OFFSET : 0));
    *report = (struct mst_packet){
        .magic = compact ? MST_COMPACT_MAGIC : MST_MAGIC, .stride = sizeof(struct mst_row), .dma = PhysicalAddr(ram),
        .ram = addresses[RAM] & 0x7fffff, .bytes = MST_BYTES, .samples = MST_SAMPLES,
        .access_pc = (uintptr_t)code + 4 * (accu_mst_access - accu_mst_image),
        .rsp_offer_pc = RSP_ENTRY + 4 * (accu_mst_offer - accu_mst_worker),
    };
    if (!accu_probe_quiet_ntsc_video() || (dpc[DPC_STATUS] & DPC_BUSY) ||
        (accu_mst_image_end - accu_mst_image) * 4 > ACCU_dcr_code_BYTES ||
        (accu_mst_worker_end - accu_mst_worker) * 4 > 4096 - RSP_ENTRY) {
        report->flags = MST_SETUP;
        goto export;
    }
    report->video = vi[0];
    report->h = vi[9];
    report->v = vi[10];
    data_cache_hit_writeback_invalidate(ACCU_SCRATCH(dcr_source), ACCU_dcr_source_BYTES);
    *(volatile uint32_t *)(uintptr_t)addresses[RAM] = GUARD;
    *(volatile uint32_t *)0xa430000cu = 0x556; /* SP alone drives IP2. */
    accu_install_code(code, accu_mst_image, 4 * (accu_mst_image_end - accu_mst_image));
    const unsigned phases = compact ? 1 : PSP_COUNT(psp_phases);
    const unsigned cohort = phases * PSP_COUNT(mst_periods) * MST_DIRECTIONS * MST_TARGETS;
    for (unsigned visit = 0; visit < (compact ? 1u : 2u); ++visit) {
        for (unsigned i = 0; i < cohort; ++i) {
            const unsigned arm = visit ? cohort - 1 - i : i;
            struct mst_row *const row = &report->rows[report->count++];
            *row = (struct mst_row){
                .visit = visit, .target = arm % MST_TARGETS,
                .direction = arm / MST_TARGETS % MST_DIRECTIONS,
                .cpu.phase = psp_phases[arm / (MST_TARGETS * MST_DIRECTIONS * PSP_COUNT(mst_periods))],
                .cpu.period = mst_periods[arm / (MST_TARGETS * MST_DIRECTIONS) % PSP_COUNT(mst_periods)],
            };
            row->flags = mst_trial(row, ram);
            report->flags |= row->flags;
            if (row->flags & (MST_SETUP | MST_IRQ))
                goto export;
        }
    }
export:
    if (!compact || report->flags)
        accu_exact(result, report->flags, 0);
    if (!report->flags && !mst_score(result, report)) {
        report->flags = MST_SAMPLER;
        accu_exact(result, report->flags, 0);
    }
    if (!compact || report->flags) {
        const size_t bytes = sizeof *report + report->count * sizeof(struct mst_row);
        data_cache_hit_writeback(report, bytes);
        accu_probe_capture(ID, report, bytes);
    }
}

#include "mmio_sp_train_pages.inc"
