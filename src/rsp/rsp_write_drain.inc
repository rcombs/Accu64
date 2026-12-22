#include "rsp_write_drain_layout.h"

#define SWD_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.114.sp_drain_cursor")))
#define SWD_DATA __attribute__((section(".rodata.accu64.after_scopes.final.114.sp_drain_cursor")))

enum {
    SWD_MAGIC = 0x53574431, /* SWD1 */
    SWD_BASE = SCA_DEST, SWD_SECOND = SCA_DEST + 0x200, SWD_PRIME = SCA_DEST - 0x100,
    SWD_PRIME_LOCAL = 0x100, SWD_PRIME_WORD = 0xc76235af,
    SWD_SECOND_BYTES = 88, SWD_RAM_WORDS = 64, SWD_LOCAL_WORDS = SCA_LONG_BYTES / 4,
    SWD_PHASES = 6, SWD_MAX_ROWS = 1100,
};
enum {
    SWD_PRE, SWD_POST, SWD_SUCCESSOR, SWD_REGISTERS, SWD_HEAD, SWD_QWORD16, SWD_TAIL,
    SWD_SECOND_HEAD, SWD_SECOND_TAIL, SWD_IDLE, SWD_CURSOR, SWD_CASE_OBSERVERS, SWD_PHASE = SWD_CASE_OBSERVERS,
};

enum {
    SWL_LD_TAIL = SWD_PHASE + 1, SWL_LW_TAIL, SWL_LD_SHAM, SWL_LW_SHAM, SWL_REGISTER,
    SWL_BYTES = 176, SWL_SHAPE = 4, SWL_REGISTER_VALUE = 0x6ce2,
};
static const uint8_t swl_ages[] SWD_DATA = {40, 48, 54, 60, 68, 88};

enum {
    SWQ_HEAD = SWL_REGISTER + 1, SWQ_TAIL, SWQ_DISJOINT, SWQ_REGISTERS, SWQ_CURSOR,
    SWQ_FIRST_PRE, SWQ_FIRST_POST, SWQ_SECOND_PRE, SWQ_SECOND_POST,
    SWQ_UNTOUCHED = SWD_SECOND + 0x80,
};
static const uint8_t swq_ages[] SWD_DATA = {66, 68, 70, 72, 74, 72, 76, 78, 72, 80};

static const struct swd_case { uint8_t bytes, shift, gap; } swd_cases[] SWD_DATA = {
    {88, 0, 0}, {120, 0, 0}, {128, 0, 0}, {136, 0, 0}, {176, 0, 0}, {120, 8, 0}, {128, 8, 0},
    {88, 0, 8}, {128, 0, 8}, {136, 0, 8}, {176, 0, 8}, {136, 0, 16}, {136, 0, 28},
};
static const uint8_t swd_register_ages[] SWD_DATA = {40, 48, 54, 60, 68, 76, 88, 104, 128};
static const uint8_t swd_cursor_ages[] SWD_DATA = {32, 38, 44, 49, 54, 60};
static const uint8_t swd_head_ages[] SWD_DATA = {40, 48, 54, 60, 68};
static const uint8_t swd_middle_ages[] SWD_DATA = {40, 48, 54, 60, 68, 76, 88};
static const uint8_t swd_tail_ages[] SWD_DATA = {48, 54, 60, 68, 76, 88, 104, 144};
static const uint8_t swd_successor_head_ages[] SWD_DATA = {48, 60, 72, 88, 104, 128};
static const uint8_t swd_successor_tail_ages[] SWD_DATA = {60, 72, 88, 104, 128, 152};
static const uint8_t swd_phase_cases[] SWD_DATA = {2, 3};

struct swd_clock {
    uint32_t age, address, mode;
    uint32_t previous, beam, edge_lo, edge_hi, release_lo, release_hi;
    struct { uint32_t lo, hi, value; } sample[3];
    uint32_t negative_lo, negative_hi, qword_hi;
};

struct swd_row {
    uint32_t sequence, visit, shape, kind, phase, active, errors;
    uint32_t ri_before, ri_after, vi_control, vi_origin, vi_h, vi_v, vi_width, vi_x, vi_y;
    struct sdc_sp_state before, after;
    uint32_t pending, ack, current, dpc_status, ram_hash[2], local_hash[2];
    struct swd_clock clock;
};

struct swd_packet {
    uint32_t magic, version, count, complete, flags, stride, per_visit;
    uint32_t base, successor, local, local_successor, scan, dpc, line, release_age;
    uint32_t rsp_start, rsp_offer, rsp_post, rsp_break, cpu, cpu_release, cpu_regs, cpu_backing, cpu_irq;
    uint32_t scan_hash;
    struct swd_row rows[];
};

extern const uint32_t accu_sp_drain_rsp[], accu_sp_drain_rsp_end[], accu_sp_drain_rsp_pre[];
extern const uint32_t accu_sp_drain_rsp_second_length[];
extern const uint32_t accu_sp_drain_rsp_offer[], accu_sp_drain_rsp_post[], accu_sp_drain_rsp_wait[];
extern const uint32_t accu_sp_drain_rsp_break[], accu_sp_drain_queue[], accu_sp_drain_queue_end[];
extern const uint32_t accu_sp_drain_phase[], accu_sp_drain_phase_signal[], accu_sp_drain_phase_end[];
extern const uint32_t accu_sp_drain_cpu[], accu_sp_drain_cpu_end[], accu_sp_drain_cpu_release[];
extern const uint32_t accu_sp_drain_cpu_regs[], accu_sp_drain_cpu_backing[], accu_sp_drain_cpu_irq[];
extern const uint32_t accu_sp_drain_cpu_access[];
#define swd_live (*(struct swd_clock *)ACCU_SCRATCH(cache_pressure_live))

_Static_assert(sizeof(struct swd_clock) == 84 && offsetof(struct swd_clock, previous) == SWD_EDGE &&
               offsetof(struct swd_clock, release_lo) == SWD_RELEASE &&
               offsetof(struct swd_clock, sample) == SWD_SAMPLE &&
               offsetof(struct swd_clock, negative_lo) == SWD_NEGATIVE &&
               offsetof(struct swd_clock, qword_hi) == SWD_QWORD_HI &&
               sizeof swd_live <= ACCU_cache_pressure_live_BYTES && SWD_CODE_BYTES <= ACCU_cache_pressure_code_BYTES &&
               sizeof(struct swd_row) == 228 && offsetof(struct swd_packet, rows) == 100 &&
               offsetof(struct swd_packet, rows) + SWD_MAX_ROWS * sizeof(struct swd_row) + 64
                   <= ACCU_probe_packet_BYTES, "SP drain packet and scratch layouts");
_Static_assert(SWD_BASE % 2048 == 0 && SWD_RAM_WORDS * 4 < SWD_SECOND - SWD_BASE &&
               SWD_SECOND - SWD_BASE + SWD_RAM_WORDS * 4 < 2048 &&
               SWD_LOCAL0 + SCA_LONG_BYTES + 4 < SWD_LOCAL1 - 4 &&
               SWD_LOCAL1 + SCA_LONG_BYTES + 4 < 4096,
               "The aligned, shifted and successor writes stay on a single RDRAM page");

static inline bool swd_primary_active(const struct swd_row *r)
{
    return r->active || r->kind >= SWQ_HEAD;
}

static inline bool swd_successor_active(const struct swd_row *r, const struct swd_case *arm)
{
    return arm->gap && (r->active || r->kind < SWQ_HEAD);
}

static inline unsigned swd_pc(const uint32_t *instruction)
{
    return SWD_RSP_PC + 4 * (instruction - accu_sp_drain_rsp);
}

static inline uint32_t swd_word(unsigned buffer, unsigned word)
{
    return sca_write_word(word) ^ (buffer ? 0x5937842du : 0);
}

static SWD_CODE unsigned swd_cuts(const struct swd_case *arm, unsigned kind)
{
    switch (kind) {
    case SWD_PRE:
    case SWD_POST:
    case SWD_IDLE: return 1;
    case SWD_SUCCESSOR: return !!arm->gap;
    case SWD_REGISTERS: return sizeof swd_register_ages;
    case SWD_CURSOR: return sizeof swd_cursor_ages;
    case SWD_HEAD: return sizeof swd_head_ages;
    case SWD_QWORD16: return arm->bytes > 128 ? sizeof swd_middle_ages : 0;
    case SWD_TAIL: return sizeof swd_tail_ages;
    case SWD_SECOND_HEAD: return arm->gap ? sizeof swd_successor_head_ages : 0;
    case SWD_SECOND_TAIL: return arm->gap ? sizeof swd_successor_tail_ages : 0;
    default: return 0;
    }
}

static SWD_CODE void swd_key(struct swd_row *r, unsigned cell)
{
    for (unsigned shape = 0; shape < sizeof swd_cases / sizeof swd_cases[0]; ++shape)
        for (unsigned kind = 0; kind < SWD_CASE_OBSERVERS; ++kind) {
            const unsigned count = swd_cuts(&swd_cases[shape], kind);
            if (cell < count) {
                r->shape = shape;
                r->kind = kind;
                r->phase = cell;
                r->active = 1;
                return;
            }
            cell -= count;
        }
    r->kind = SWD_PHASE;
    r->shape = swd_phase_cases[cell / (2 * SWD_PHASES)];
    r->phase = cell / 2 % SWD_PHASES;
    r->active = cell % 2;
}

static SWD_CODE void swd_plan(struct swd_row *r, const struct swd_case *arm)
{
    struct swd_clock *const c = &swd_live;
    *c = (struct swd_clock){.mode = SWD_IRQ};
    switch (r->kind) {
    case SWD_REGISTERS:
        c->mode = SWD_REGS;
        c->age = swd_register_ages[r->phase];
        break;
    case SWD_CURSOR:
        c->mode = SWD_DRAM;
        c->age = swd_cursor_ages[r->phase];
        break;
    case SWD_HEAD:
    case SWD_QWORD16:
    case SWD_TAIL:
    case SWD_SECOND_HEAD:
    case SWD_SECOND_TAIL: {
        const bool successor = r->kind == SWD_SECOND_HEAD || r->kind == SWD_SECOND_TAIL;
        const unsigned head = successor ? SWD_SECOND : SWD_BASE + arm->shift;
        c->mode = SWD_BACKING;
        switch (r->kind) {
        case SWD_HEAD:
            c->age = swd_head_ages[r->phase];
            c->address = head;
            break;
        case SWD_QWORD16:
            c->age = swd_middle_ages[r->phase];
            c->address = head + 15 * 8;
            break;
        case SWD_TAIL:
            c->age = swd_tail_ages[r->phase];
            c->address = head + arm->bytes - 8;
            break;
        case SWD_SECOND_HEAD:
            c->age = swd_successor_head_ages[r->phase];
            c->address = head;
            break;
        default:
            c->age = swd_successor_tail_ages[r->phase];
            c->address = head + SWD_SECOND_BYTES - 8;
            break;
        }
        c->address |= 0xa0000000u;
        break;
    }
    case SWL_LD_TAIL:
    case SWL_LW_TAIL:
    case SWL_LD_SHAM:
    case SWL_LW_SHAM:
    case SWL_REGISTER:
        c->mode = SWD_BACKING;
        c->age = swl_ages[r->phase];
        c->address = 0xa0000000u | ((r->kind == SWL_LD_SHAM || r->kind == SWL_LW_SHAM)
                                   ? SWD_SECOND : SWD_BASE + SWL_BYTES - 8);
        break;
    case SWQ_HEAD:
    case SWQ_TAIL:
    case SWQ_DISJOINT:
        c->mode = SWD_BACKING;
        c->age = swq_ages[r->phase];
        c->address = 0xa0000000u | (r->kind == SWQ_HEAD ? SWD_SECOND :
                                   r->kind == SWQ_TAIL ? SWD_SECOND + SWD_SECOND_BYTES - 8 : SWQ_UNTOUCHED);
        break;
    case SWQ_REGISTERS:
    case SWQ_CURSOR:
        c->mode = r->kind == SWQ_REGISTERS ? SWD_REGS : SWD_DRAM;
        c->age = swq_ages[r->phase];
        break;
    case SWD_IDLE:
        c->mode = SWD_SHAM;
        c->age = 68;
        break;
    default:
        break;
    }
}

static SWD_CODE void swd_seed(unsigned first_local_words)
{
    for (unsigned bank = 0; bank < 2; ++bank) {
        const unsigned local_words = bank ? SWD_LOCAL_WORDS : first_local_words;
        const uint32_t dest = bank ? SWD_SECOND : SWD_BASE;
        data_cache_hit_writeback_invalidate(pressure_ram(dest - 16), (SWD_RAM_WORDS + 8) * 4);
        volatile uint32_t *const guard_ram = sca_ram(dest - 4);
        volatile uint32_t *const guard_local = sca_dmem + ((bank ? SWD_LOCAL1 : SWD_LOCAL0) - 4) / 4;
        volatile uint32_t *const ram = guard_ram + 1, *const local = guard_local + 1;
        *guard_ram = ram[SWD_RAM_WORDS] = *guard_local = local[local_words] = SCA_GUARD;
        for (unsigned i = 0; i < SWD_RAM_WORDS; ++i)
            ram[i] = SCA_UNWRITTEN;
        for (unsigned i = 0; i < local_words; ++i)
            local[i] = swd_word(bank, i);
    }
}

static SWD_CODE void swd_stage(const struct swd_row *r, const struct swd_case *arm)
{
    volatile uint32_t *const code = (void *)(uintptr_t)(0xa4001000u + SWD_RSP_PC);
    const unsigned pre = accu_sp_drain_rsp_pre - accu_sp_drain_rsp;
    const unsigned offer = accu_sp_drain_rsp_offer - accu_sp_drain_rsp;
    const unsigned post = accu_sp_drain_rsp_post - accu_sp_drain_rsp;
    const uint32_t irq = *accu_sp_drain_phase_signal;
    for (unsigned i = 0; i < accu_sp_drain_rsp_end - accu_sp_drain_rsp; ++i)
        code[i] = accu_sp_drain_rsp[i];

    sca_dmem[SWD_INPUT / 4] = SWD_BASE + arm->shift;
    sca_dmem[SWD_INPUT / 4 + 1] = arm->bytes - 1;
    sca_dmem[SWD_INPUT / 4 + 2] = SWD_SECOND;
    if (!swd_primary_active(r))
        code[offer] = 0;
    if (arm->gap) {
        for (unsigned i = 0; i < accu_sp_drain_queue_end - accu_sp_drain_queue; ++i)
            code[offer + arm->gap - 2 + i] = accu_sp_drain_queue[i];
        if (!swd_successor_active(r, arm))
            code[offer + arm->gap] = 0;
    }
    switch (r->kind) {
    case SWD_PRE:
    case SWQ_FIRST_PRE:
        code[pre] = irq;
        break;
    case SWD_POST:
    case SWQ_FIRST_POST:
        code[post] = irq;
        break;
    case SWQ_SECOND_PRE:
        code[offer + arm->gap - 3] = irq;
        break;
    case SWD_SUCCESSOR:
    case SWQ_SECOND_POST:
        code[post + arm->gap] = irq;
        break;
    case SWD_PHASE:
        code[post] = 0;
        for (unsigned i = 0; i < accu_sp_drain_phase_end - accu_sp_drain_phase; ++i)
            code[post + r->phase + i] = accu_sp_drain_phase[i];
        break;
    default:
        break;
    }
    *sca_pc = SWD_RSP_PC;
    fence();
}

static SWD_CODE unsigned swd_payload(struct swd_row *r, const struct swd_case *arm, unsigned first_local_words,
                                    unsigned second_bytes)
{
    unsigned errors = 0;
    for (unsigned bank = 0; bank < 2; ++bank) {
        const unsigned local_words = bank ? SWD_LOCAL_WORDS : first_local_words;
        const unsigned skip = bank ? 0 : arm->shift / 4;
        const unsigned written = bank ? second_bytes / 4 :
                                        (swd_primary_active(r) ? arm->bytes / 4 : 0);
        const volatile uint32_t *const guard_ram = sca_ram((bank ? SWD_SECOND : SWD_BASE) - 4);
        const volatile uint32_t *const guard_local = sca_dmem + ((bank ? SWD_LOCAL1 : SWD_LOCAL0) - 4) / 4;
        const volatile uint32_t *const ram = guard_ram + 1, *const local = guard_local + 1;
        errors |= *guard_ram != SCA_GUARD || ram[SWD_RAM_WORDS] != SCA_GUARD ||
                  *guard_local != SCA_GUARD || local[local_words] != SCA_GUARD;
        for (unsigned i = 0; i < SWD_RAM_WORDS; ++i)
            errors |= ram[i] != (i - skip < written ? swd_word(bank, i - skip) : SCA_UNWRITTEN);
        for (unsigned i = 0; i < local_words; ++i)
            errors |= local[i] != swd_word(bank, i);
        r->ram_hash[bank] = hash(ram, SWD_RAM_WORDS);
        r->local_hash[bank] = hash(local, SWD_LOCAL_WORDS);
    }
    if (r->kind >= SWL_LD_TAIL && r->kind <= SWL_REGISTER) {
        const uint32_t first = r->clock.qword_hi, last = r->clock.sample[0].value;
        const bool tail = r->kind == SWL_LD_TAIL || r->kind == SWL_LW_TAIL;
        const unsigned index = (SWL_BYTES - 8) / 4;
        const uint32_t old = SCA_UNWRITTEN;
        const uint32_t new_first = tail && r->active ? swd_word(0, index) : old;
        const uint32_t new_last = tail && r->active ? swd_word(0, index + 1) : old;
        if (r->kind == SWL_REGISTER)
            errors |= first != 0 || last != SWL_REGISTER_VALUE;
        else if (r->kind == SWL_LW_TAIL || r->kind == SWL_LW_SHAM)
            errors |= (last != old && last != new_first) || first != (last & 0x80000000u ? UINT32_MAX : 0);
        else
            errors |= (first != old && first != new_first) || (last != old && last != new_last);
    } else if (r->clock.mode == SWD_BACKING) {
        const unsigned address = PhysicalAddr((void *)(uintptr_t)r->clock.address);
        const bool successor = address >= SWD_SECOND;
        const unsigned base = successor ? SWD_SECOND : SWD_BASE + arm->shift;
        const unsigned index = (address - base) / 4;
        const uint32_t lo = r->clock.sample[0].value, hi = r->clock.qword_hi;
        const bool may_write = r->kind != SWQ_DISJOINT &&
                               (successor ? swd_successor_active(r, arm) : swd_primary_active(r));
        const uint32_t expected_hi = may_write ? swd_word(successor, index) : SCA_UNWRITTEN;
        const uint32_t expected_lo = may_write ? swd_word(successor, index + 1) : SCA_UNWRITTEN;
        errors |= (hi != SCA_UNWRITTEN && hi != expected_hi) ||
                  (lo != SCA_UNWRITTEN && lo != expected_lo);
    }
    return errors ? SCA_BAD_PAYLOAD : 0;
}

static SWD_CODE bool swd_prime(void)
{
    volatile uint32_t *const ram = sca_ram(SWD_PRIME);
    data_cache_hit_writeback_invalidate(pressure_ram(SWD_PRIME), 16);
    ram[0] = SWD_PRIME_WORD;
    ram[1] = ~SWD_PRIME_WORD;
    fence();
    sca_regs[0] = SWD_PRIME_LOCAL;
    sca_regs[1] = SWD_PRIME;
    sca_regs[2] = 7;
    fence();
    const uint32_t start = TICKS_READ();
    while ((sca_regs[5] | sca_regs[6]) && TICKS_READ() - start < 512) {}
    return quiet() && !(sca_regs[5] | sca_regs[6]) &&
           sca_dmem[SWD_PRIME_LOCAL / 4] == SWD_PRIME_WORD &&
           sca_dmem[SWD_PRIME_LOCAL / 4 + 1] == ~SWD_PRIME_WORD;
}

static SWD_CODE void swd_visit(struct swd_row *r)
{
    const struct swd_case *const arm = &swd_cases[r->shape];
    const bool marker = r->kind <= SWD_SUCCESSOR || r->kind == SWD_PHASE || r->kind >= SWQ_FIRST_PRE;
    if (!quiet() || dp[2] != PRESS_COMMAND || dp[3] & SCA_IDLE_DPC || *mi & (SCA_MI_SP | MI_DP)) {
        r->errors = BAD_SETUP;
        return;
    }
    volatile uint32_t *const status = sca_regs + 4;
    *status = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_BROKE | SP_WSTATUS_CLEAR_INTR |
              SP_WSTATUS_CLEAR_SSTEP | SP_WSTATUS_CLEAR_SIG0 | SP_WSTATUS_CLEAR_SIG1 |
              (marker ? SP_WSTATUS_CLEAR_INTR_BREAK : SP_WSTATUS_SET_INTR_BREAK);
    sca_regs[0] = SWD_PRIME_LOCAL;
    sca_regs[1] = SWD_PRIME;
    swd_seed(SWD_LOCAL_WORDS);
    swd_stage(r, arm);
    swd_plan(r, arm);
    r->before = sdc_sp();
    r->ri_before = *(const volatile uint32_t *)FOOTPRINT_RI;
    const void *const code = ACCU_SCRATCH(cache_pressure_code);
    typedef unsigned (*run_fn)(struct swd_clock *, const void *);
    if (((run_fn)(uintptr_t)code)(&swd_live, code)) {
        r->errors = BAD_PHASE;
        return;
    }
    r->clock = swd_live;
    const struct swd_clock *const c = &r->clock;
    r->after = sdc_sp();
    r->pending = *mi;
    r->current = dp[2];
    r->dpc_status = dp[3];
    r->ri_after = *(const volatile uint32_t *)FOOTPRINT_RI;
    r->vi_control = vi[0];
    r->vi_origin = vi[1];
    r->vi_h = vi[9];
    r->vi_v = vi[10];
    r->vi_width = vi[2];
    r->vi_x = vi[12];
    r->vi_y = vi[13];

    const bool first = swd_primary_active(r), second = swd_successor_active(r, arm);
    const bool inert_second = r->kind >= SWQ_HEAD && !second;
    const unsigned local = second ? SWD_LOCAL1 + SWD_SECOND_BYTES :
                           SWD_LOCAL0 + (first ? arm->bytes : 0);
    const uint32_t dest = second ? SWD_SECOND + SWD_SECOND_BYTES :
                          SWD_BASE + arm->shift + (first ? arm->bytes : 0);
    /* Programming the inert descriptor can leave the second address latched. */
    const bool local_valid = r->after.mem == local || (!first && r->after.mem == r->before.mem) ||
                             (inert_second && r->after.mem == SWD_LOCAL1);
    const bool dest_valid = r->after.dram == dest || (!first && r->after.dram == r->before.dram) ||
                            (inert_second && r->after.dram == SWD_SECOND);
    if ((r->before.status & 15u) != 1 || (r->after.status & 15u) != 3 ||
        r->after.pc != swd_pc(accu_sp_drain_rsp_break) + 4 || !local_valid ||
        !dest_valid || r->after.rd != 0xff8 || r->after.wr != 0xff8)
        r->errors |= SCA_BAD_SP;
    if ((r->pending & (SCA_MI_SP | MI_DP)) != SCA_MI_SP ||
        (marker && (!(c->sample[0].value & 0x400) || !c->negative_hi)))
        r->errors |= BAD_IRQ;
    if (r->current != PRESS_COMMAND || r->dpc_status & SCA_IDLE_DPC)
        r->errors |= BAD_DMA;
    if ((c->previous & 0x3fe) != SWD_LINE - 2 || (c->beam & 0x3fe) != SWD_LINE ||
        c->edge_hi - c->edge_lo >= 128 || c->release_lo - c->edge_hi < SWD_RELEASE_AGE ||
        c->release_lo - c->edge_hi >= SWD_RELEASE_AGE + 32 || c->release_hi - c->release_lo >= 64 ||
        c->sample[0].hi - c->sample[0].lo >= 128 ||
        (c->mode != SWD_IRQ && (c->sample[0].lo - c->release_lo < c->age ||
                               c->sample[0].lo - c->release_lo >= c->age + 32)))
        r->errors |= BAD_PHASE;
    if (c->mode == SWD_REGS || c->mode == SWD_DRAM) {
        const uint32_t cursor = c->sample[c->mode == SWD_REGS ? 2 : 0].value;
        if ((c->mode == SWD_REGS && (c->sample[0].value > 1 || c->sample[1].value > 1)) || cursor & 7 ||
            (cursor != r->before.dram && cursor - (SWD_BASE + arm->shift) > arm->bytes &&
             (!arm->gap || cursor - SWD_SECOND > SWD_SECOND_BYTES)))
            r->errors |= BAD_DMA;
    }
    if (!(r->ri_before & r->ri_after & 0x20000) || r->vi_control != VI_CONTROL ||
        r->vi_origin != PRESS_SCAN || r->vi_h || r->vi_v != V_WINDOW ||
        r->vi_width != PRESS_WIDTH || r->vi_x != 512 || r->vi_y != 1024)
        r->errors |= BAD_SETUP;

    *status = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_INTR | SP_WSTATUS_CLEAR_BROKE;
    fence();
    r->ack = *mi;
    if (r->ack & (SCA_MI_SP | MI_DP))
        r->errors |= BAD_IRQ;
    if (!(r->errors & SCA_BAD_SP))
        r->errors |= swd_payload(r, arm, SWD_LOCAL_WORDS, second ? SWD_SECOND_BYTES : 0);
}

static SWD_CODE void swd_header(struct swd_packet *p, uint32_t magic, unsigned per_visit)
{
    const void *const code = ACCU_SCRATCH(cache_pressure_code);
    *p = (struct swd_packet){
        .magic = magic, .version = 1, .count = VISITS * per_visit, .stride = sizeof(struct swd_row),
        .per_visit = per_visit, .base = SWD_BASE, .successor = SWD_SECOND, .local = SWD_LOCAL0,
        .local_successor = SWD_LOCAL1, .scan = PRESS_SCAN, .dpc = PRESS_COMMAND,
        .line = SWD_LINE, .release_age = SWD_RELEASE_AGE, .rsp_start = SWD_RSP_PC,
        .rsp_offer = swd_pc(accu_sp_drain_rsp_offer), .rsp_post = swd_pc(accu_sp_drain_rsp_post),
        .rsp_break = swd_pc(accu_sp_drain_rsp_break), .cpu = (uintptr_t)code,
        .cpu_release = (uintptr_t)code + 4 * (accu_sp_drain_cpu_release - accu_sp_drain_cpu),
        .cpu_regs = (uintptr_t)code + 4 * (accu_sp_drain_cpu_regs - accu_sp_drain_cpu),
        .cpu_backing = (uintptr_t)code + 4 * (accu_sp_drain_cpu_backing - accu_sp_drain_cpu),
        .cpu_irq = (uintptr_t)code + 4 * (accu_sp_drain_cpu_irq - accu_sp_drain_cpu),
    };
}

static SWD_CODE bool swd_prepare(struct swd_packet *p)
{
    uint32_t *const scan = pressure_ram(PRESS_SCAN);
    void *const code = ACCU_SCRATCH(cache_pressure_code);
    if (p->count > SWD_MAX_ROWS || swd_pc(accu_sp_drain_rsp_end) > 4096 ||
        4 * (accu_sp_drain_cpu_end - accu_sp_drain_cpu) != SWD_CODE_BYTES ||
        !quiet() || !swd_prime()) {
        p->flags = BAD_SETUP;
        return false;
    }
    *sca_mi_mask = 0x556;
    fence();
    dp[0] = PRESS_COMMAND;
    dp[1] = PRESS_COMMAND;
    fence();
    const uint32_t start = TICKS_READ();
    while ((dp[2] != PRESS_COMMAND || dp[3] & SCA_IDLE_DPC) && TICKS_READ() - start < SCA_LIMIT) {}
    for (unsigned i = 0; i < PRESS_PIXELS / 2; ++i)
        scan[i] = 0x39cf39cf;
    data_cache_hit_writeback(scan, PRESS_PIXELS * 2);
    p->scan_hash = hash(UncachedAddr(scan), PRESS_PIXELS / 2);
    if (!texture_scanout_video(PRESS_SCAN, 0) || *sca_mi_mask != SCA_MI_SP) {
        p->flags = BAD_SETUP;
        return false;
    }
    accu_install_code(code, accu_sp_drain_cpu, SWD_CODE_BYTES);
    return true;
}

static SWD_CODE void swd_capture(const struct swd_packet *p, struct accu_result *result)
{
    accu_probe_capture(ACCU_RDP_SECOND_YIELD_PUBLICATION, p,
                       offsetof(struct swd_packet, rows) + p->complete * p->stride);
    accu_exact(result, p->flags, 0);
    if (!p->flags)
        accu_exact(result, p->complete, p->count);
}

static SWD_CODE void raster_sp_drain_cursor(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC || get_memory_size() != 0x800000) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_rdp_sp_video(result))
        return;
    C0_WRITE_STATUS(C0_STATUS() & ~1u);

    unsigned per_visit = 2 * SWD_PHASES * sizeof swd_phase_cases;
    for (unsigned i = 0; i < sizeof swd_cases / sizeof swd_cases[0]; ++i)
        for (unsigned j = 0; j < SWD_CASE_OBSERVERS; ++j)
            per_visit += swd_cuts(&swd_cases[i], j);
    struct swd_packet *const p = (void *)ACCU_SCRATCH(probe_packet);
    swd_header(p, SWD_MAGIC, per_visit);
    if (!swd_prepare(p))
        goto done;
    for (unsigned visit = 0; visit < VISITS; ++visit)
        for (unsigned i = 0; i < per_visit; ++i) {
            struct swd_row *const r = &p->rows[p->complete++];
            *r = (struct swd_row){.sequence = p->complete, .visit = visit};
            swd_key(r, visit ? per_visit - 1 - i : i);
            swd_visit(r);
            p->flags |= r->errors;
            if (r->errors & (BAD_SETUP | SCA_BAD_SP))
                goto done;
        }
    if (hash(UncachedAddr(pressure_ram(PRESS_SCAN)), PRESS_PIXELS / 2) != p->scan_hash)
        p->flags |= BAD_RENDER;
done:
    swd_capture(p, result);
}

#include "rsp_write_load_width.inc"
#include "rsp_write_queue_admission.inc"

#undef SWD_DATA
#undef SWD_CODE
