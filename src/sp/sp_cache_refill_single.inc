/* The six-load scope shares this arena and RSP program. */
enum {
    SV_CODE_OFFSET = 0x18000, SV_REPORT_OFFSET = 0x20000,
    SV_DIRTY = 1, SV_DISJOINT = 2,
    SV_WORDS = LINE / sizeof(uint32_t), SV_PLACES = 4, SV_CURSOR = SV_PLACES,
    SV_MODES = SV_PLACES + 1, SV_PRIMER_LOCAL = 0x300,
    SV_BAD_SETUP = 1, SV_BAD_PRIMER = 2, SV_BAD_CPU = 4, SV_BAD_TAG = 8,
    SV_BAD_PAYLOAD = 16, SV_BAD_TERMINAL = 32, SV_BAD_IRQ = 64, SV_BAD_VISIBILITY = 128,
};

#define SV_LATE __attribute__((section(".text.accu64.after_scopes.single_victim")))
static const uint16_t single_deadlines[] __attribute__((section(".rodata.accu64.after_scopes.single_victim"))) = {
    176, 208, 216, 224, 228, 232, 236, 240, 244, 248,
    252, 256, 260, 264, 268, 272, 276, 280, 288, 304, 336,
};
enum { SV_PHASES = sizeof single_deadlines / sizeof *single_deadlines, SV_TRIALS = VISITS * SV_PHASES * SV_MODES };

struct single_victim_cpu {
    struct bracket release, load;
    uint32_t value, cause_before, cause_after;
    struct bracket irq;
};

struct single_victim_row {
    uint32_t visit, phase, delay, mode, errors, initial_dram, tag_before, tag_after;
    struct single_victim_cpu cpu;
    uint32_t status, pc, raw_mi, ack_mi, first_busy, busy_reads;
    uint32_t rsp_mem, rsp_dram, rsp_len, cpu_mem, cpu_dram, cpu_len;
    uint32_t donor_before[SV_WORDS], donor_after[SV_WORDS], copied[SV_WORDS];
    uint32_t other_before[SV_WORDS], other_after[SV_WORDS], guard_errors;
};

struct single_victim_report {
    uint32_t magic, stride, rows, completed, errors, source, target, other, primer_end;
    uint32_t local, length, rsp_delay, cpu_pc, vi_control, vi_h_start, vi_v_start;
    struct single_victim_row trials[SV_TRIALS];
};

#define sv_report (*(struct single_victim_report *)(accu_scratch + SV_REPORT_OFFSET))

_Static_assert(0xc000 + sizeof arena <= SV_CODE_OFFSET && SV_CODE_OFFSET % 32 == 0 &&
               SV_REPORT_OFFSET + sizeof sv_report <= ACCU_SCRATCH_BYTES &&
               sizeof(struct single_victim_cpu) == 36 && sizeof(struct single_victim_row) == 200,
               "Single victim arena and wire layout");

extern const uint32_t accu_sp_single_victim[], accu_sp_single_victim_access[], accu_sp_single_victim_end[];
typedef void (*single_sampler)(volatile uint32_t *, volatile struct single_victim_cpu *, unsigned);

static volatile uint32_t *const single_mi_mask = (void *)0xa430000c;
static uint32_t victims_saved_mask;

static SV_LATE void victims_restore_sp_video_mask(void)
{
    accu_probe_restore_sp_video();
    uint32_t command = 0;
    for (unsigned i = 0; i < 6; ++i)
        command |= ((victims_saved_mask & (1u << i)) ? 2u : 1u) << (2 * i);
    *single_mi_mask = command;
    fence();
}

static SV_LATE bool victims_claim_sp_video_mask(struct accu_result *result)
{
    victims_saved_mask = *single_mi_mask;
    if (!accu_probe_claim_sp_video(result))
        return false;
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    accu_on_cleanup(victims_restore_sp_video_mask);
    *single_mi_mask = 0x556; /* Set only the SP mask. */
    fence();
    return true;
}

/* Give the public cursor a distinct prior value on every visit. */
static SV_LATE bool single_primer(uint32_t source)
{
    const uint32_t prior = source - 0x1000;
    sp[MEM_REG] = SV_PRIMER_LOCAL;
    sp[DRAM_REG] = prior;
    sp[RD_LEN_REG] = 7;
    fence();
    const uint32_t start = TICKS_READ();
    do {
        if (!(sp[STATUS_REG] & 0xc) && sp[DRAM_REG] == prior + 8)
            return true;
    } while (TICKS_READ() - start < TICKS_FROM_MS(3));
    return false;
}

static SV_LATE __attribute__((noipa)) uint32_t single_tag(const volatile uint32_t *index)
{
    uint32_t saved_lo, saved_hi, tag;
    __asm__ volatile(".set push; .set noreorder;"
                     "mfc0 %0,$28; mfc0 %1,$29; cache 0x05,0(%3); nop; nop; nop;"
                     "mfc0 %2,$28; nop; mtc0 %0,$28; mtc0 %1,$29; nop; nop; nop; .set pop"
                     : "=&r"(saved_lo), "=&r"(saved_hi), "=&r"(tag) : "r"(index) : "memory");
    return tag;
}

static SV_LATE uint32_t single_expected_tag(const volatile uint32_t *address)
{
    return ((PhysicalAddr(address) & ~0xfffu) >> 4) | 0xc0;
}

static SV_LATE void single_prepare(volatile struct single_victim_row *row, volatile uint32_t *source,
                           volatile uint32_t *target, volatile uint32_t *other)
{
    volatile uint32_t *const backing = UncachedAddr(source);
    volatile uint32_t *const alias = UncachedAddr(target);
    volatile uint32_t *const separate = UncachedAddr(other);
    data_cache_hit_writeback_invalidate(arena, sizeof arena);
    backing[-1] = backing[WORDS] = alias[-1] = alias[WORDS] =
        separate[-1] = separate[WORDS] = GUARD;
    for (unsigned i = 0; i < WORDS; ++i) {
        backing[i] = OLD + i;
        alias[i] = ALIAS + i;
        separate[i] = OTHER_OLD + i;
        dmem[LOCAL / 4 + i] = GUARD;
    }
    dmem[LOCAL / 4 - 1] = dmem[LOCAL / 4 + WORDS] = GUARD;
    dmem[0] = PhysicalAddr(source);
    dmem[1] = RSP_DELAY;
    for (unsigned i = 2; i < 7; ++i)
        dmem[i] = GUARD;
    *pc = 0;
    fence();

    volatile uint32_t *const victim = row->mode & SV_DISJOINT ? other : source;
    const uint32_t new_word = row->mode & SV_DISJOINT ? OTHER_NEW : NEW;
    if (row->mode & SV_DIRTY)
        for (unsigned i = 0; i < SV_WORDS; ++i)
            victim[i] = new_word + i;
    else
        (void)*victim;
    fence();
    for (unsigned i = 0; i < SV_WORDS; ++i) {
        row->donor_before[i] = backing[i];
        row->other_before[i] = separate[i];
    }
}

static SV_LATE void single_finish(volatile struct single_victim_row *row, const volatile struct single_victim_report *out,
                          const volatile uint32_t *source, const volatile uint32_t *target,
                          const volatile uint32_t *other)
{
    const bool probe = row->mode == SV_CURSOR;
    const bool dirty = row->mode & SV_DIRTY;
    const bool disjoint = row->mode & SV_DISJOINT;
    const volatile uint32_t *const backing = UncachedAddr(source);
    const volatile uint32_t *const alias = UncachedAddr(target);
    const volatile uint32_t *const separate = UncachedAddr(other);
    row->status = sp[STATUS_REG];
    row->pc = *pc;
    row->raw_mi = *mi;
    row->first_busy = dmem[2];
    row->busy_reads = dmem[3];
    row->rsp_mem = dmem[4];
    row->rsp_dram = dmem[5];
    row->rsp_len = dmem[6];
    row->cpu_mem = sp[MEM_REG];
    row->cpu_dram = sp[DRAM_REG];
    row->cpu_len = sp[RD_LEN_REG];
    sp[STATUS_REG] = SP_WSTATUS_CLEAR_INTR;
    fence();
    row->ack_mi = *mi;

    if (!row->cpu.irq.hi || !(row->raw_mi & MI_SP) || (row->ack_mi & MI_SP) ||
        !quiet() || row->cpu.irq.hi - row->cpu.release.lo > 4096)
        row->errors |= SV_BAD_IRQ;
    if ((row->status & 0x1cf) != 0x1c3 || (row->pc & 0xffc) !=
        (unsigned)(refill_program_end - refill_program) * 4 || row->first_busy != !!row->busy_reads ||
        row->rsp_mem != LOCAL + WORDS * 4 || row->cpu_mem != row->rsp_mem ||
        row->rsp_dram != out->source + WORDS * 4 || row->cpu_dram != row->rsp_dram ||
        row->rsp_len != 0xff8 || row->cpu_len != row->rsp_len)
        row->errors |= SV_BAD_TERMINAL;

    if (row->cpu.load.lo - row->cpu.release.hi < row->delay ||
        row->cpu.load.lo - row->cpu.release.hi > row->delay + 16 ||
        row->cpu.load.hi - row->cpu.load.lo > 512 ||
        (!probe && row->cpu.value != ALIAS) ||
        (probe && row->cpu.value != row->initial_dram &&
         (row->cpu.value < out->source || row->cpu.value > row->cpu_dram || (row->cpu.value & 7))))
        row->errors |= SV_BAD_CPU;

    for (unsigned i = 0; i < WORDS; ++i) {
        const bool donor_write = dirty && !disjoint && i < SV_WORDS;
        const bool other_write = dirty && disjoint && i < SV_WORDS;
        const uint32_t copied = dmem[LOCAL / 4 + i];
        if (i < SV_WORDS) {
            row->donor_after[i] = backing[i];
            row->other_after[i] = separate[i];
            row->copied[i] = copied;
            row->guard_errors += (row->donor_before[i] != OLD + i) + (row->other_before[i] != OTHER_OLD + i);
        }
        row->guard_errors += (backing[i] != (donor_write ? NEW : OLD) + i) +
                             (separate[i] != (other_write ? OTHER_NEW : OTHER_OLD) + i) +
                             (alias[i] != ALIAS + i) +
                             (copied != OLD + i && (!donor_write || copied != NEW + i));
    }
    row->guard_errors += (backing[-1] != GUARD) + (backing[WORDS] != GUARD) +
                         (alias[-1] != GUARD) + (alias[WORDS] != GUARD) +
                         (separate[-1] != GUARD) + (separate[WORDS] != GUARD) +
                         (dmem[LOCAL / 4 - 1] != GUARD) + (dmem[LOCAL / 4 + WORDS] != GUARD);
    if (row->guard_errors)
        row->errors |= SV_BAD_PAYLOAD;
}

static SV_LATE void single_check_visibility(volatile struct single_victim_report *out)
{
    bool saw_old[VISITS] = {false}, saw_new[VISITS] = {false};
    for (unsigned i = 0; i < SV_TRIALS; ++i) {
        const volatile struct single_victim_row *const row = &out->trials[i];
        if (row->mode != SV_DIRTY)
            continue;
        bool old = true, fresh = true;
        for (unsigned word = 0; word < SV_WORDS; ++word) {
            old &= row->copied[word] == OLD + word;
            fresh &= row->copied[word] == NEW + word;
        }
        saw_old[row->visit] |= old;
        saw_new[row->visit] |= fresh;
    }
    for (unsigned visit = 0; visit < VISITS; ++visit)
        if (!saw_old[visit] || !saw_new[visit])
            out->errors |= SV_BAD_VISIBILITY;
}

static SV_LATE __attribute__((noipa)) void single_victim(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (get_memory_size() != 0x800000u) {
        accu_skip(result, ACCU_SKIP_EXPANSION);
        return;
    }
    if (!victims_claim_sp_video_mask(result))
        return;

    data_cache_hit_writeback_invalidate(&sv_report, sizeof sv_report);
    volatile struct single_victim_report *const out = UncachedAddr(&sv_report);
    memset((void *)out, 0, sizeof *out);
    volatile uint32_t *const source = arena + INDEX_PERIOD / 4;
    volatile uint32_t *const target = source + INDEX_PERIOD / 4;
    volatile uint32_t *const other = target + INDEX_PERIOD / 4;
    uint8_t *const cpu_code = accu_scratch + SV_CODE_OFFSET;
    const unsigned cpu_bytes = (accu_sp_single_victim_end - accu_sp_single_victim) * 4;
    out->magic = 0x53525631;
    out->stride = sizeof(struct single_victim_row);
    out->rows = SV_TRIALS;
    out->source = PhysicalAddr(source);
    out->target = PhysicalAddr(target);
    out->other = PhysicalAddr(other);
    out->primer_end = out->source - 0x1000 + 8;
    out->local = LOCAL;
    out->length = WORDS * 4;
    out->rsp_delay = RSP_DELAY;
    out->cpu_pc = (uintptr_t)cpu_code + (accu_sp_single_victim_access - accu_sp_single_victim) * 4;
    if (!quiet() || !park_video() || cpu_bytes > SV_REPORT_OFFSET - SV_CODE_OFFSET) {
        out->errors = SV_BAD_SETUP;
    } else {
        out->vi_control = vi[0];
        out->vi_h_start = vi[9];
        out->vi_v_start = vi[10];
        memcpy(cpu_code, accu_sp_single_victim, cpu_bytes);
        data_cache_hit_writeback(cpu_code, cpu_bytes);
        inst_cache_hit_invalidate(cpu_code, cpu_bytes);
        for (unsigned i = 0; i < (unsigned)(refill_program_end - refill_program); ++i)
            imem[i] = refill_program[i];

        for (unsigned i = 0; i < SV_TRIALS && !out->errors; ++i) {
            const unsigned visit = i / (SV_PHASES * SV_MODES), ordinal = i % (SV_PHASES * SV_MODES);
            const unsigned arm = visit ? SV_PHASES * SV_MODES - 1 - ordinal : ordinal;
            volatile struct single_victim_row *const row = &out->trials[i];
            row->visit = visit;
            row->phase = arm / SV_MODES;
            row->delay = single_deadlines[row->phase];
            row->mode = arm % SV_MODES;
            sp[STATUS_REG] = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_BROKE | SP_WSTATUS_CLEAR_INTR |
                            SP_WSTATUS_CLEAR_SSTEP | SP_WSTATUS_CLEAR_SIG0 | SP_WSTATUS_CLEAR_SIG1;
            if (!single_primer(out->source)) {
                out->errors |= SV_BAD_PRIMER;
                break;
            }
            row->initial_dram = sp[DRAM_REG];
            for (unsigned n = 0; n < cpu_bytes; n += 32)
                __asm__ volatile("cache 0x14,0(%0)" :: "r"(cpu_code + n) : "memory");
            single_prepare(row, source, target, other);
            const bool probe = row->mode == SV_CURSOR;
            volatile uint32_t *const victim = row->mode & SV_DISJOINT ? other : source;
            row->tag_before = single_tag(target);
            ((single_sampler)cpu_code)(probe ? sp + DRAM_REG : target, &row->cpu, row->delay);
            row->tag_after = single_tag(target);
            if ((row->tag_before & 0xffffffc0) != single_expected_tag(victim) ||
                (row->tag_after & 0xffffffc0) != single_expected_tag(probe ? victim : target))
                row->errors |= SV_BAD_TAG;
            single_finish(row, out, source, target, other);
            out->errors |= row->errors;
            ++out->completed;
        }
        if (!out->errors)
            single_check_visibility(out);
    }
    sp[STATUS_REG] = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_BROKE | SP_WSTATUS_CLEAR_INTR |
                    SP_WSTATUS_CLEAR_INTR_BREAK | SP_WSTATUS_CLEAR_SIG0 | SP_WSTATUS_CLEAR_SIG1;
    fence();
    data_cache_hit_writeback_invalidate(arena, sizeof arena);
    accu_probe_capture(PROBE_ID, &sv_report, sizeof sv_report);
    accu_exact(result, out->errors, 0);
}
