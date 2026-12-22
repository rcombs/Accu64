/* A single RSP source beat can change the CPU's next refill history
   even after the transfer and local visibility marker have completed. */
#define ROW_TEXT __attribute__((section(".text.accu64.after_scopes.final.3.sp_row")))
#define ROW_DATA __attribute__((section(".rodata.accu64.after_scopes.final.3.sp_row")))
enum {
    ROW_MAGIC = 0x57495231, /* WIR1 */
    ROW_PRIME = 0x276b40, ROW_SAME = 0x276c40, ROW_PAGE = 0x277440, ROW_REGION = 0x476c40,
    ROW_PACKET_OFFSET = 0x1a000, ROW_VISITS = 2, ROW_MODES = 2, ROW_WORDS = WIDE_ROW_LENGTH / 4,
};
static const uint32_t row_sources[] ROW_DATA = {ROW_SAME, ROW_PAGE, ROW_REGION};
static const uint16_t row_ages[] ROW_DATA = {56, 72, 96, 144};
static const uint32_t row_prime_word = 0xc448122b;
enum {
    ROW_PLACEMENTS = sizeof row_sources / sizeof *row_sources,
    ROW_AGES = sizeof row_ages / sizeof *row_ages,
    ROW_ARMS = ROW_PLACEMENTS * ROW_AGES * ROW_MODES,
    ROW_TRIALS = ROW_VISITS * ROW_ARMS,
};

struct row_sample {
    uint32_t previous_line, line;
    struct span beam, prime, release, irq, demand;
    uint32_t prime_word, demand_word, initial_cause, cause, tag_before, tag_after;
    uint32_t prime_address, pad;
};
struct row_trial {
    uint32_t visit, placement, age, dma, errors;
    struct row_sample s;
    uint32_t initial_mem, initial_dram, initial_len;
    struct span late_count;
    struct stage late;
    uint32_t final_sp, final_pc, final_mi, ack_mi;
    uint32_t rsp_words[ROW_WORDS], dmem_words[ROW_WORDS], guards;
    uint32_t ai_before, ai_after, ai_len_before, ai_len_after;
};
struct row_report {
    uint32_t magic, stride, trials, completed, errors, code, access;
    uint32_t demand, victim, prime, source[ROW_PLACEMENTS], length, local, terminal_pc;
    struct row_trial rows[ROW_TRIALS];
};

extern const uint32_t accu_wide_row[], accu_wide_row_access[], accu_wide_row_end[];
extern const uint32_t accu_wide_row_rsp[], accu_wide_row_rsp_offer[], accu_wide_row_rsp_halted[], accu_wide_row_rsp_end[];
typedef void (*row_sampler)(struct row_sample *, const uint32_t *, unsigned, const uint32_t *);
#define row_work (*(struct row_sample *)ACCU_SCRATCH(sp_row_sample))

ACCU_SCRATCH_CHECK(sp_row_sample, sizeof row_work, 32);
ACCU_SCRATCH_BEFORE(wide_arbiter_code, sp_row_sample);
_Static_assert(offsetof(struct row_sample, prime_address) == 72 && offsetof(struct row_sample, beam) == 8 &&
               ROW_PACKET_OFFSET + sizeof(struct row_report) <= ACCU_probe_packet_BYTES &&
               (ROW_PRIME >> 11) == (SINGLE_LOCAL_DEMAND >> 11) &&
               (ROW_SAME >> 11) == (SINGLE_LOCAL_DEMAND >> 11) &&
               (ROW_PAGE >> 11) != (SINGLE_LOCAL_DEMAND >> 11) &&
               (ROW_PAGE >> 20) == (SINGLE_LOCAL_DEMAND >> 20) &&
               (ROW_REGION >> 20) != (SINGLE_LOCAL_DEMAND >> 20) &&
               (ROW_SAME & 0x7ff) == (ROW_PAGE & 0x7ff) && (ROW_SAME & 0x7ff) == (ROW_REGION & 0x7ff) &&
               (SINGLE_LOCAL_DEMAND & 0x1ff0) < (ACCU_sp_row_sample_OFFSET & 0x1ff0) &&
               ROW_PAGE + WIDE_ROW_LENGTH + 4 < (ACCU_SCRATCH_BASE & 0x1fffffffu) +
                    ACCU_PROBE_PACKET_OFFSET + ROW_PACKET_OFFSET,
               "SP row-history packet, page placement and disjoint scratch ranges");

static ROW_TEXT uint32_t row_source_word(uint32_t address, unsigned word)
{
    return 0x839ae150u ^ (address << 1) ^ (word * 0x1974b6a1u);
}

static ROW_TEXT bool row_devices_quiet(void)
{
    return !(dpc[DPC_STATUS] & DPC_BUSY) && !((*pi | *si) & 3u) &&
           !(*mi_interrupt & (MI_DP | 1u));
}

static ROW_TEXT void row_stage_rsp(bool live)
{
    const size_t offer = accu_wide_row_rsp_offer - accu_wide_row_rsp;
    for (size_t i = 0; i < (size_t)(accu_wide_row_rsp_end - accu_wide_row_rsp); ++i)
        imem[i] = (!live && i == offer) ? 0 : accu_wide_row_rsp[i];
    *sp_status = SP_WSTATUS_CLEAR_BROKE | SP_WSTATUS_CLEAR_INTR | SP_WSTATUS_CLEAR_SSTEP |
        SP_WSTATUS_CLEAR_INTR_BREAK | SP_WSTATUS_CLEAR_SIG0 | SP_WSTATUS_CLEAR_SIG1 |
        SP_WSTATUS_CLEAR_SIG2 | SP_WSTATUS_CLEAR_SIG3;
    *pc = 0;
    dma_barrier();
}

static ROW_TEXT uint32_t row_measure(struct row_trial *out, uint32_t source, uint32_t terminal_pc)
{
    struct trial *const r = &register_temp;
    memset(r, 0, offsetof(struct trial, samples));
    memset(&row_work, 0, sizeof row_work);
    uint32_t *const target = (void *)(uintptr_t)(0x80000000 | SINGLE_LOCAL_DEMAND);
    uint32_t *const victim = (void *)(uintptr_t)(0x80000000 | SINGLE_ALT_VICTIM);
    volatile uint32_t *const prime = (void *)(uintptr_t)(0xa0000000 | ROW_PRIME);
    volatile uint32_t *const guard = (void *)(uintptr_t)(0xa0000000 | (source - 4));
    volatile uint32_t *const ram = guard + 1;
    out->ai_before = ai[3];
    out->ai_len_before = ai[1];
    if ((out->ai_before & ARB_FIFO) || out->ai_len_before || !row_devices_quiet() || !configure_video())
        return BAD_SETUP;

    data_cache_hit_writeback_invalidate(target, WIDE_REFILL_STRIDE);
    data_cache_hit_writeback_invalidate(victim, WIDE_REFILL_STRIDE);
    volatile uint32_t *const demand_ram = UncachedAddr(target);
    volatile uint32_t *const victim_ram = UncachedAddr(victim);
    for (unsigned i = 0; i < WIDE_REFILL_STRIDE / 4; ++i) {
        demand_ram[i] = demand_word(i);
        victim_ram[i] = alias_word(i);
    }
    *prime = row_prime_word;
    *guard = left_guard;
    ram[ROW_WORDS] = right_guard;
    dmem[WIDE_ROW_LOCAL / 4 - 1] = left_guard;
    dmem[WIDE_ROW_LOCAL / 4 + ROW_WORDS] = right_guard;
    for (unsigned i = 0; i < ROW_WORDS; ++i) {
        ram[i] = row_source_word(source, i);
        dmem[WIDE_ROW_LOCAL / 4 + i] = ~row_source_word(source, i);
        dmem[WIDE_ROW_COPIED / 4 + i] = 0;
    }
    dmem[WIDE_IMEM_SOURCE / 4] = source;
    row_stage_rsp(out->dma);

    row_work.prime_address = (uintptr_t)prime;
    out->initial_mem = sp[SP_MEM];
    out->initial_dram = sp[SP_DRAM];
    out->initial_len = sp[SP_RD_LEN];
    r->initial_dpc = dpc[DPC_STATUS];
    r->initial_current = dpc[DPC_CURRENT];
    r->initial_mi = *mi_interrupt;
    dma_barrier();
    ((row_sampler)ACCU_SCRATCH(wide_arbiter_code))(&row_work, target, out->age, victim);
    out->s = row_work;
    struct row_sample *const s = &out->s;
    s->prime_word ^= WIDE_SINGLE_COOKIE;
    s->demand_word ^= WIDE_SINGLE_COOKIE;

    uint32_t failed = 0;
    if (!s->irq.hi || !finish_devices(r)) {
        *sp_status = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_INTR;
        failed |= BAD_END;
    }
    out->late_count = r->late_count;
    out->late = r->late;
    out->final_sp = r->final_sp;
    out->final_pc = r->final_pc;
    out->final_mi = r->final_mi;
    out->ack_mi = r->ack_mi;
    out->ai_after = ai[3];
    out->ai_len_after = ai[1];
    r->beam = s->beam;
    r->release = s->release;
    r->release_line = s->line;
    r->due = WIDE_ROW_PRIME_GATE + 64;
    grade_wide_state(r);
    if ((out->ai_after & ARB_FIFO) || out->ai_len_after || !row_devices_quiet() ||
        ((r->initial_mi ^ r->ack_mi) & 4) || vi[0] || vi[9] || vi[10] != 0x03ff0000)
        failed |= BAD_STATE;

    if ((s->previous_line & 0x3fe) != HALF_LINE - 2 || (s->line & 0x3fe) != HALF_LINE ||
        s->prime.lo - s->beam.hi - WIDE_ROW_PRIME_GATE > 32 || s->prime.hi - s->prime.lo > 128 ||
        s->release.lo - s->prime.hi > 16 || (s->initial_cause & 0x400) || !(s->cause & 0x400) ||
        s->irq.hi - s->release.lo > 512 || s->demand.lo - s->irq.hi > 192 ||
        s->demand.lo - s->prime.hi - out->age > 32 || s->demand.hi - s->demand.lo > 128)
        failed |= BAD_PHASE;

    if ((r->late.before | r->late.after) & (BUSY | FULL | 3) ||
        (r->late.before & (SP_STATUS_SIG0 | SP_STATUS_SIG1 | SP_STATUS_SIG2)) !=
            (SP_STATUS_SIG0 | SP_STATUS_SIG1 | SP_STATUS_SIG2) ||
        r->late.mem != (out->dma ? WIDE_ROW_LOCAL + WIDE_ROW_LENGTH : out->initial_mem) ||
        r->late.dram != (out->dma ? source + WIDE_ROW_LENGTH : out->initial_dram) ||
        r->late.rd_len != (out->dma ? 0xff8 : out->initial_len) ||
        (r->final_sp & (BUSY | FULL | 3)) != 1 || r->final_pc != terminal_pc)
        failed |= BAD_END;

    if (s->prime_word != row_prime_word || s->demand_word != demand_word(0) ||
        (s->tag_before & 0xffffffc0u) != refill_expected_tag(victim) ||
        (s->tag_after & 0xffffffc0u) != refill_expected_tag(target))
        failed |= BAD_DATA;
    out->guards = (*guard != left_guard) + (ram[ROW_WORDS] != right_guard) + (*prime != row_prime_word) +
                  (dmem[WIDE_ROW_LOCAL / 4 - 1] != left_guard) +
                  (dmem[WIDE_ROW_LOCAL / 4 + ROW_WORDS] != right_guard);
    for (unsigned i = 0; i < ROW_WORDS; ++i) {
        const uint32_t word = row_source_word(source, i);
        const uint32_t expected = out->dma ? word : ~word;
        out->rsp_words[i] = dmem[WIDE_ROW_COPIED / 4 + i];
        out->dmem_words[i] = dmem[WIDE_ROW_LOCAL / 4 + i];
        out->guards += (ram[i] != word) + (out->rsp_words[i] != expected) + (out->dmem_words[i] != expected);
    }
    for (unsigned i = 0; i < WIDE_REFILL_STRIDE / 4; ++i)
        out->guards += (demand_ram[i] != demand_word(i)) + (victim_ram[i] != alias_word(i));
    if (out->guards)
        failed |= BAD_DATA;
    return failed | r->failed;
}

static ROW_TEXT __attribute__((noipa)) void sp_row_history(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC || !accu_expansion_workspace(SINGLE_ALT_VICTIM, WIDE_REFILL_STRIDE) ||
        !accu_expansion_workspace(ROW_REGION - 4, WIDE_ROW_LENGTH + 8)) {
        accu_skip(result, get_tv_type() == TV_NTSC ? ACCU_SKIP_EXPANSION : ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_sp_video(result))
        return;
    struct row_report *const report = (void *)(ACCU_SCRATCH(probe_packet) + ROW_PACKET_OFFSET);
    memset(report, 0, sizeof *report);
    report->magic = ROW_MAGIC;
    report->stride = sizeof(struct row_trial);
    report->trials = ROW_TRIALS;
    report->code = (uintptr_t)ACCU_SCRATCH(wide_arbiter_code);
    report->access = report->code + (accu_wide_row_access - accu_wide_row) * sizeof(uint32_t);
    report->demand = SINGLE_LOCAL_DEMAND;
    report->victim = SINGLE_ALT_VICTIM;
    report->prime = ROW_PRIME;
    memcpy(report->source, row_sources, sizeof row_sources);
    report->length = WIDE_ROW_LENGTH;
    report->local = WIDE_ROW_LOCAL;
    report->terminal_pc = (accu_wide_row_rsp_halted - accu_wide_row_rsp + 1) * sizeof(uint32_t);

    disable_interrupts();
    saved_mask = *mi_mask;
    accu_on_cleanup(restore_mask);
    *mi_mask = 0x556;
    dma_barrier();
    const size_t code_bytes = (accu_wide_row_end - accu_wide_row) * sizeof(uint32_t);
    if (code_bytes > ACCU_wide_arbiter_code_BYTES) {
        report->errors = BAD_SETUP;
    } else {
        accu_install_code(ACCU_SCRATCH(wide_arbiter_code), accu_wide_row, code_bytes);
        for (unsigned i = 0; i < ROW_TRIALS; ++i) {
            struct row_trial *const out = &report->rows[i];
            const unsigned visit = i / ROW_ARMS, ordinal = i % ROW_ARMS;
            const unsigned key = visit ? ROW_ARMS - 1 - ordinal : ordinal;
            out->visit = visit;
            out->placement = key / (ROW_MODES * ROW_AGES);
            out->age = row_ages[key / ROW_MODES % ROW_AGES];
            out->dma = key % ROW_MODES;
            out->errors = row_measure(out, row_sources[out->placement], report->terminal_pc);
            ++report->completed;
            report->errors |= out->errors;
            if (out->errors & (BAD_SETUP | BAD_END))
                break;
        }
    }
    enable_interrupts();
    data_cache_hit_writeback(report, sizeof *report);
    accu_probe_capture(ACCU_RDP_DMA_START, report, sizeof *report);
    accu_exact(result, report->errors, 0);
}
