/* Nintendo PR/rcp.h defines AI_LEN and the AI_STATUS BUSY and FULL
   bits. In the reserve scope the first descriptor is the same in
   both active arms. The second LEN store alone offers the reserve. */
/* The wide IMEM program supplies both the live RSP requester and its
   matched NOP-offer control. The CPU sampler makes one timed access. */
#define ARB_TEXT __attribute__((section(".text.accu64.after_scopes.final.3.wide_arbiter")))
#define ARB_DATA __attribute__((section(".rodata.accu64.after_scopes.final.3.wide_arbiter")))
enum {
    ARB_MAGIC = 0x57494131, /* WIA1 */
    ARB_RESERVE_MAGIC = 0x41515231, /* AQR1 */
    ARB_AI = 1, ARB_DMA = 2, ARB_PRIMARY = 4, ARB_VISITS = 2,
    ARB_BASE_ADDR = 0x275800, ARB_NEAR_ADDR = 0x276800,
    ARB_RATE = 1520,
    ARB_AI_LEN = 1, ARB_AI_CONTROL = 2, ARB_AI_STATUS = 3, ARB_AI_RATE = 4, ARB_AI_PRECISION = 5,
    ARB_AI_EMPTY = 0, ARB_BAD_AI = 1 << 13,
};
#define ARB_FIFO 0xc0000000u
static const uint16_t arb_leads[] ARB_DATA = {0, 384, 2560, 2624, 2688, 2752, 2816, 2944};
static const uint32_t arb_pcm[] ARB_DATA = {ARB_BASE_ADDR, ARB_NEAR_ADDR};
enum { ARB_LOAD, ARB_CURSOR, ARB_STATUS, ARB_LENGTH, ARB_REGISTER };
static const uint16_t arb_reserve_leads[] ARB_DATA = {
    0, 384, 768, 1280, 1792, 2048, 2304, 2432, 2560, 2624, 2688, 2752, 2816, 2944,
};
static const uint8_t arb_reserve_taps[] ARB_DATA = {ARB_LOAD, ARB_LENGTH, ARB_REGISTER};
static const uint8_t arb_reserve_modes[] ARB_DATA = {0, ARB_PRIMARY, ARB_AI};
enum {
    ARB_RESERVE_TAPS = sizeof arb_reserve_taps / sizeof *arb_reserve_taps,
    ARB_RESERVE_MODES = sizeof arb_reserve_modes / sizeof *arb_reserve_modes,
    ARB_RESERVE_VISIT = sizeof arb_reserve_leads / sizeof *arb_reserve_leads *
                        ARB_RESERVE_MODES * ARB_RESERVE_TAPS,
};
static const uint8_t arb_taps[][2] ARB_DATA = {
    {0, ARB_LOAD}, {ARB_AI, ARB_LOAD}, {ARB_DMA, ARB_LOAD}, {ARB_AI | ARB_DMA, ARB_LOAD},
    {ARB_DMA, ARB_CURSOR}, {ARB_AI | ARB_DMA, ARB_CURSOR},
    {ARB_DMA, ARB_STATUS}, {ARB_AI | ARB_DMA, ARB_STATUS},
    {ARB_AI, ARB_LENGTH}, {ARB_AI | ARB_DMA, ARB_LENGTH},
};
enum {
    ARB_PHASES = sizeof arb_leads / sizeof *arb_leads,
    ARB_TAPS = sizeof arb_taps / sizeof *arb_taps,
    ARB_PLACEMENTS = sizeof arb_pcm / sizeof *arb_pcm,
    ARB_PER_VISIT = ARB_PLACEMENTS * ARB_PHASES * ARB_TAPS,
    ARB_TRIALS = ARB_VISITS * ARB_PER_VISIT,
};
struct arb_sample {
    uint32_t previous_line, line;
    struct span beam, release, offer, access;
    uint32_t value;
    struct span irq;
    uint32_t cause;
    uint32_t tag_before, tag_after;
    struct span queued_offer;
};
struct arb_audio {
    struct span count;
    uint32_t status, length, mi;
};
struct arb_row {
    uint32_t visit, placement, lead, mode, tap, errors;
    struct arb_sample s;
    struct arb_audio before_offer, observed;
    uint32_t initial_dram, initial_mem, initial_len;
    struct span late_count;
    struct stage late;
    uint32_t final_sp, final_mi, ack_mi, work;
    uint32_t imem_hash, source_hash, resident_hash, guards;
};
struct arb_report {
    uint32_t magic, stride, trials, completed, errors, code, access_pc;
    uint32_t target, victim, source, length, local, pcm[2], next_pcm, pcm_bytes, rate;
    struct arb_row rows[ARB_TRIALS];
};

extern const uint32_t accu_wide_arbiter[], accu_wide_arbiter_access[], accu_wide_arbiter_end[];
extern const uint32_t accu_wide_arbiter_queue[];
struct arb_work {
    struct arb_sample sample;
    uint32_t pcm, queued;
};
typedef void (*arb_sampler)(struct arb_work *, const volatile uint32_t *, unsigned, const uint32_t *);
static volatile uint32_t *const arb_ai = (void *)0xa4500000;
#define arb_state (*(struct arb_work *)ACCU_SCRATCH(wide_arbiter_sample))
#define ARB_PACKET_OFFSET 0x1a000

ACCU_SCRATCH_CHECK(wide_arbiter_code, 0x1000, 32);
ACCU_SCRATCH_CHECK(wide_arbiter_sample, sizeof arb_state, 32);
ACCU_SCRATCH_BEFORE(wide_arbiter_code, wide_arbiter_sample);
_Static_assert(offsetof(struct arb_work, pcm) == 72 && offsetof(struct arb_sample, beam) == 8 && offsetof(struct arb_sample, tag_before) == 56 &&
               ARB_PACKET_OFFSET + sizeof(struct arb_report) <= ACCU_probe_packet_BYTES &&
               (ACCU_SCRATCH_BASE & 0x1fffffffu) + ACCU_wide_arbiter_sample_OFFSET +
                    ACCU_wide_arbiter_sample_BYTES < WIDE_ARBITER_NEXT_ADDR - 4 &&
               (SINGLE_LOCAL_DEMAND & 0x1ff0) < (ACCU_wide_arbiter_sample_OFFSET & 0x1ff0) &&
               WIDE_ARBITER_NEXT_ADDR + WIDE_ARBITER_NEXT_BYTES + 4 < ARB_BASE_ADDR &&
               ARB_BASE_ADDR + WIDE_ARBITER_PCM_BYTES + 4 < ARB_NEAR_ADDR &&
               ARB_NEAR_ADDR + WIDE_ARBITER_PCM_BYTES + 4 < SINGLE_LOCAL_DEMAND &&
               SINGLE_LOCAL_DEMAND + WIDE_REFILL_STRIDE <
                    (ACCU_SCRATCH_BASE & 0x1fffffffu) + ACCU_PROBE_PACKET_OFFSET + ARB_PACKET_OFFSET &&
               (ARB_NEAR_ADDR & ~0x7ff) == (SINGLE_LOCAL_DEMAND & ~0x7ff) &&
               (ARB_BASE_ADDR & ~0x7ff) != (SINGLE_LOCAL_DEMAND & ~0x7ff),
               "Arbiter sample ABI and disjoint RDRAM placements");

static ARB_TEXT unsigned arb_pcm_guard(uint32_t address, unsigned bytes, bool seed)
{
    volatile uint32_t *const guard = (void *)(uintptr_t)(0xa0000000 | (address - 4));
    volatile uint32_t *const buffer = guard + 1;
    if (seed) {
        *guard = left_guard;
        buffer[bytes / 4] = right_guard;
        for (unsigned i = 0; i < bytes / 4; ++i)
            buffer[i] = 0;
        return 0;
    }
    unsigned errors = (*guard != left_guard) + (buffer[bytes / 4] != right_guard);
    for (unsigned i = 0; i < bytes / 4; ++i)
        errors += buffer[i] != 0;
    return errors;
}

static ARB_TEXT struct arb_audio arb_audio_sample(void)
{
    struct arb_audio s;
    s.count.lo = TICKS_READ();
    s.status = arb_ai[ARB_AI_STATUS];
    s.length = arb_ai[ARB_AI_LEN];
    s.mi = *mi_interrupt;
    s.count.hi = TICKS_READ();
    return s;
}

static ARB_TEXT uint32_t arb_measure(struct arb_row *row, uint32_t source, bool reserve)
{
    struct trial *const r = &register_temp;
    memset(r, 0, offsetof(struct trial, samples));
    r->source = source;
    uint32_t *const target = (void *)(uintptr_t)(0x80000000 | SINGLE_LOCAL_DEMAND);
    uint32_t *const victim = (void *)(uintptr_t)(0x80000000 | SINGLE_ALT_VICTIM);
    volatile uint32_t *const ram = (void *)(uintptr_t)(0xa0000000 | source);
    const bool live = row->mode & ARB_DMA, queued = row->mode & ARB_AI;
    const bool active = queued || (row->mode & ARB_PRIMARY);
    memset(&arb_state, 0, sizeof arb_state);
    if (!configure_video())
        return BAD_SETUP;

    stage(r, ram);
    if (!live)
        imem[accu_wide_imem_offer - accu_wide_imem_begin] = 0;
    data_cache_hit_writeback_invalidate(target, WIDE_REFILL_STRIDE);
    data_cache_hit_writeback_invalidate(victim, WIDE_REFILL_STRIDE);
    volatile uint32_t *const demand_ram = UncachedAddr(target);
    volatile uint32_t *const victim_ram = UncachedAddr(victim);
    for (unsigned word = 0; word < WIDE_REFILL_STRIDE / 4; ++word) {
        demand_ram[word] = demand_word(word);
        victim_ram[word] = alias_word(word);
    }
    arb_ai[ARB_AI_CONTROL] = 1;
    arb_ai[ARB_AI_STATUS] = 0;
    arb_state.pcm = arb_pcm[row->placement];
    arb_state.queued = active;
    if (reserve) {
        uint32_t *const code = (void *)ACCU_SCRATCH(wide_arbiter_code);
        const uint32_t load = row->tap == ARB_REGISTER ? 0x00a05025u : *accu_wide_arbiter_access;
        const uint32_t offer = queued ? *accu_wide_arbiter_queue : 0;
        accu_install_code(code + (accu_wide_arbiter_access - accu_wide_arbiter), &load, sizeof load);
        accu_install_code(code + (accu_wide_arbiter_queue - accu_wide_arbiter), &offer, sizeof offer);
    }
    dma_barrier();
    row->before_offer = arb_audio_sample();
    row->initial_mem = sp[SP_MEM];
    row->initial_dram = r->initial_dram = sp[SP_DRAM];
    row->initial_len = sp[SP_RD_LEN];
    r->initial_dpc = dpc[DPC_STATUS];
    r->initial_current = dpc[DPC_CURRENT];
    r->initial_mi = *mi_interrupt;

    const volatile uint32_t *const taps[] = {target, sp + SP_DRAM, sp_status, arb_ai + ARB_AI_LEN, target};
    ((arb_sampler)ACCU_SCRATCH(wide_arbiter_code))(&arb_state, taps[row->tap], row->lead, victim);
    row->s = arb_state.sample;
    row->s.value ^= WIDE_SINGLE_COOKIE;
    row->observed = arb_audio_sample();

    uint32_t failed = 0;
    if (!row->s.irq.hi || !finish_devices(r)) {
        *sp_status = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_INTR;
        failed |= BAD_END;
    }
    row->late_count = r->late_count;
    row->late = r->late;
    row->final_sp = r->final_sp;
    row->final_mi = r->final_mi;
    row->ack_mi = r->ack_mi;
    row->work = r->work;
    r->beam = row->s.beam;
    r->release = row->s.release;
    r->release_line = row->s.line;
    r->due = WIDE_ARBITER_RELEASE;
    grade_wide_state(r);
    if ((r->late.before | r->late.after) & (BUSY | FULL | 3) ||
        r->late.mem != (live ? 0x1000 : row->initial_mem) ||
        r->late.dram != (live ? source + WIDE_IMEM_LENGTH : row->initial_dram) ||
        r->late.rd_len != (live ? 0xff8 : row->initial_len) ||
        (r->final_sp & (BUSY | FULL | 3)) != 1 ||
        r->final_pc != (accu_wide_imem_halted - accu_wide_imem_begin + 1) * 4 ||
        !r->work || (!live && r->work != 1))
        failed |= BAD_END;

    const struct arb_sample *const s = &row->s;
    const uint32_t due = s->beam.hi + WIDE_ARBITER_RELEASE + WIDE_ARBITER_DEMAND;
    if ((s->line & 0x3fe) != HALF_LINE || (s->previous_line & 0x3fe) != HALF_LINE - 2 ||
        s->access.lo - due > 32 || s->access.hi - s->access.lo > 256 ||
        (row->lead ? (s->offer.lo - (due - row->lead) > 40 || s->access.lo - s->queued_offer.hi > row->lead + 32)
                   : s->offer.lo - s->access.hi > 48) || vi[0] || vi[9] || vi[10] != 0x03ff0000)
        failed |= BAD_PHASE;
    if ((row->before_offer.status & ARB_FIFO) || row->before_offer.length || (row->before_offer.mi & 4) ||
        (row->observed.status & ARB_FIFO) != (queued ? ARB_FIFO : active ? 0x40000000u : ARB_AI_EMPTY) ||
        (active ? (!row->observed.length || row->observed.length > WIDE_ARBITER_PCM_BYTES)
                : row->observed.length || ((row->before_offer.mi | row->observed.mi) & 4)) ||
        (row->tap == ARB_LENGTH && (row->lead && active ? !s->value || s->value > WIDE_ARBITER_PCM_BYTES : s->value)))
        failed |= ARB_BAD_AI;

    if ((row->tap == ARB_STATUS && !(s->value & BUSY)) ||
        (row->tap == ARB_CURSOR && (s->value <= source || s->value >= source + WIDE_IMEM_LENGTH)))
        failed |= BAD_PROGRESS;

    const bool load = row->tap == ARB_LOAD;
    if ((s->tag_before & 0xffffffc0u) != refill_expected_tag(victim) ||
        (s->tag_after & 0xffffffc0u) != refill_expected_tag(load ? target : victim) ||
        (load && s->value != demand_word(0)) ||
        (row->tap == ARB_REGISTER && s->value != (uintptr_t)target) ||
        (row->tap == ARB_CURSOR && s->value != row->initial_dram &&
         (s->value < source || s->value > source + WIDE_IMEM_LENGTH || s->value & 7)) ||
        (row->tap == ARB_STATUS && (s->value & (SP_STATUS_HALTED | FULL))))
        failed |= BAD_DATA;

    check_wide_image(r, ram, !live, WORDS, 0, WORDS, 0);
    row->imem_hash = r->imem_hash;
    row->source_hash = r->source_hash;
    row->resident_hash = r->resident_hash;
    row->guards = r->imem_errors + r->resident_errors + r->source_errors;
    for (unsigned word = 0; word < WIDE_REFILL_STRIDE / 4; ++word)
        row->guards += (demand_ram[word] != demand_word(word)) + (victim_ram[word] != alias_word(word));
    row->guards += arb_pcm_guard(arb_pcm[row->placement], WIDE_ARBITER_PCM_BYTES, false) +
                   arb_pcm_guard(WIDE_ARBITER_NEXT_ADDR, WIDE_ARBITER_NEXT_BYTES, false);
    if (row->guards)
        failed |= BAD_DATA;
    arb_ai[ARB_AI_CONTROL] = 1;
    if (!accu_overlap_ai_drain())
        failed |= ARB_BAD_AI;
    if (((*pi | *si) & 3) || (*mi_interrupt & (MI_DP | 5)) || (dpc[DPC_STATUS] & DPC_BUSY))
        failed |= BAD_STATE;
    return failed | r->failed;
}

static ARB_TEXT __attribute__((noipa)) void wide_arbiter_observer(struct accu_result *result, bool reserve)
{
    if (get_tv_type() != TV_NTSC || !accu_expansion_workspace(SINGLE_ALT_VICTIM, WIDE_REFILL_STRIDE)) {
        accu_skip(result, get_tv_type() == TV_NTSC ? ACCU_SKIP_EXPANSION : ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_sp_video(result) || !accu_overlap_ai_claim(result))
        return;
    struct arb_report *const report = (void *)(ACCU_SCRATCH(probe_packet) + ARB_PACKET_OFFSET);
    memset(report, 0, sizeof *report);
    const unsigned per_visit = reserve ? ARB_RESERVE_VISIT : ARB_PER_VISIT;
    report->magic = reserve ? ARB_RESERVE_MAGIC : ARB_MAGIC;
    report->stride = sizeof(struct arb_row);
    report->trials = ARB_VISITS * per_visit;
    report->code = (uintptr_t)ACCU_SCRATCH(wide_arbiter_code);
    report->access_pc = report->code + (accu_wide_arbiter_access - accu_wide_arbiter) * 4;
    report->target = SINGLE_LOCAL_DEMAND;
    report->victim = SINGLE_ALT_VICTIM;
    report->source = PhysicalAddr(source_page) + phases[0];
    report->length = WIDE_IMEM_LENGTH;
    report->local = WIDE_IMEM_LOCAL;
    report->pcm[0] = ARB_BASE_ADDR;
    report->pcm[1] = ARB_NEAR_ADDR;
    report->next_pcm = WIDE_ARBITER_NEXT_ADDR;
    report->pcm_bytes = WIDE_ARBITER_PCM_BYTES;
    report->rate = ARB_RATE;

    disable_interrupts();
    saved_mask = *mi_mask;
    accu_on_cleanup(restore_mask);
    *mi_mask = 0x556;
    dma_barrier();
    const size_t code_bytes = (accu_wide_arbiter_end - accu_wide_arbiter) * sizeof(uint32_t);
    if (code_bytes > ACCU_wide_arbiter_code_BYTES || ((*pi | *si) & 3) ||
        (dpc[DPC_STATUS] & DPC_BUSY) || (*mi_interrupt & (MI_DP | 1))) {
        report->errors = BAD_SETUP;
    } else {
        accu_install_code(ACCU_SCRATCH(wide_arbiter_code), accu_wide_arbiter, code_bytes);
        arb_pcm_guard(ARB_BASE_ADDR, WIDE_ARBITER_PCM_BYTES, true);
        arb_pcm_guard(ARB_NEAR_ADDR, WIDE_ARBITER_PCM_BYTES, true);
        arb_pcm_guard(WIDE_ARBITER_NEXT_ADDR, WIDE_ARBITER_NEXT_BYTES, true);
        arb_ai[ARB_AI_RATE] = ARB_RATE;
        arb_ai[ARB_AI_PRECISION] = 15;
        for (unsigned i = 0; i < report->trials; ++i) {
            struct arb_row *const row = &report->rows[i];
            const unsigned visit = i / per_visit, ordinal = i % per_visit;
            const unsigned arm = visit ? per_visit - 1 - ordinal : ordinal;
            row->visit = visit;
            if (reserve) {
                row->placement = 1;
                row->lead = arb_reserve_leads[arm / (ARB_RESERVE_TAPS * ARB_RESERVE_MODES)];
                row->mode = arb_reserve_modes[arm / ARB_RESERVE_TAPS % ARB_RESERVE_MODES];
                row->tap = arb_reserve_taps[arm % ARB_RESERVE_TAPS];
            } else {
                row->placement = arm / (ARB_PHASES * ARB_TAPS);
                row->lead = arb_leads[arm / ARB_TAPS % ARB_PHASES];
                row->mode = arb_taps[arm % ARB_TAPS][0];
                row->tap = arb_taps[arm % ARB_TAPS][1];
            }
            row->errors = arb_measure(row, report->source, reserve);
            ++report->completed;
            report->errors |= row->errors;
            if (row->errors & (BAD_SETUP | BAD_END))
                break;
        }
    }
    enable_interrupts();
    const size_t bytes = offsetof(struct arb_report, rows) + report->trials * sizeof(struct arb_row);
    data_cache_hit_writeback(report, bytes);
    accu_probe_capture(ACCU_RDP_DMA_START, report, bytes);
    accu_exact(result, report->errors, 0);
    if (reserve && !report->errors)
        for (unsigned i = 0; i < report->completed; ++i) {
            const struct arb_row *const row = &report->rows[i];
            /* Every delayed-offer arm opens before AI can fetch.
               Both cold calibrations take 22–23 Count at this PC. */
            if (!row->lead && row->tap == ARB_LOAD)
                accu_timing_check(result, row->s.access.hi - row->s.access.lo, 21, 24);
        }
}
