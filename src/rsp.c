#include "accu64.h"

/* Each result is a failed-check bitmap. Bit 0 is the first setup/timeout
   check. The remaining bits follow the comparison order in each test. */
enum {
    SP_HALT = 0x01,
    SP_BROKE = 0x02,
    SP_DMA_FLAGS = 0x0c,
    SP_STEP = 0x20,
    SP_INTR_ON_BREAK = 0x40,
    SP_RELEASE = 0x01,
    SP_STOP = 0x02,
    SP_CLEAR_BROKE = 0x04,
    SP_ACK_IRQ = 0x08,
    SP_SET_IRQ = 0x10,
    SP_CLEAR_STEP = 0x20,
    SP_SET_STEP = 0x40,
    SP_CLEAR_BREAK_IRQ = 0x80,
    SP_SET_BREAK_IRQ = 0x100,
    DMA_OFFSET = 0x6c0,
    SAVED_REGISTER_OFFSET = 0x748,
    PROGRAM_OFFSET = 0x520,
    OBSERVATION_OFFSET = 0x700,
    PROGRAM_WORDS = 16,
    DATA_WORDS = 17,
    REGISTER_COUNT = 4,
    WAIT_POLLS = 65536,
};

static volatile uint32_t *const sp_dmem = (void *)0xa4000000u;
static volatile uint32_t *const sp_imem = (void *)0xa4001000u;
static volatile uint32_t *const sp_registers = (void *)0xa4040000u;
static volatile uint32_t *const sp_pc = (void *)0xa4080000u;
static volatile uint32_t *const mi_irq = (void *)0xa4300008u;
static volatile uint32_t *const mi_mask = (void *)0xa430000cu;

enum { MEM_ADDR, DRAM_ADDR, READ_LEN, WRITE_LEN, STATUS, DMA_FULL, DMA_BUSY };

struct rsp_state {
    uint32_t status;
    uint32_t pc;
    uint32_t mi_sp_enabled;
};

struct rsp_restore {
    struct rsp_state state;
    uint32_t mem_addr;
    uint32_t dram_addr;
    volatile uint32_t *data_address[DATA_WORDS];
    uint32_t data_word[DATA_WORDS];
    uint32_t program[PROGRAM_WORDS];
    uint32_t register_slot[REGISTER_COUNT];
    unsigned registers[REGISTER_COUNT];
    unsigned data_count;
    unsigned program_count;
    unsigned register_count;
    bool have_dma_addresses;
    bool have_saved_registers;
};

static uint32_t dma_scratch[32] __attribute__((aligned(16)));
static struct rsp_restore restore;
static void restore_rsp(void);

static void sync_access(void)
{
    __asm__ volatile("sync" ::: "memory");
}

static int claim_rsp(struct accu_result *result, struct rsp_state *state)
{
    state->status = sp_registers[STATUS];
    if ((state->status & (SP_HALT | SP_BROKE | SP_DMA_FLAGS)) != SP_HALT || (*mi_irq & 1u)) {
        accu_skip(result, 1);
        return 0;
    }
    state->pc = *sp_pc;
    state->mi_sp_enabled = *mi_mask & 1u;
    restore.data_count = 0;
    restore.program_count = 0;
    restore.register_count = 0;
    restore.have_dma_addresses = false;
    restore.have_saved_registers = false;
    accu_on_cleanup(restore_rsp);
    *mi_mask = 1u; /* Clear the SP mask while preserving the other interrupt masks. */
    return 1;
}

static void release_rsp(const struct rsp_state *state)
{
    uint32_t control = SP_STOP | SP_CLEAR_BROKE | SP_ACK_IRQ;
    control |= state->status & SP_STEP ? SP_SET_STEP : SP_CLEAR_STEP;
    control |= state->status & SP_INTR_ON_BREAK ? SP_SET_BREAK_IRQ : SP_CLEAR_BREAK_IRQ;
    sp_registers[STATUS] = control;
    *sp_pc = state->pc;
    *mi_mask = state->mi_sp_enabled ? 2u : 1u;
}

static int wait_for_dma(void)
{
    for (unsigned n = 0; n < WAIT_POLLS; ++n) {
        if (((sp_registers[DMA_BUSY] | sp_registers[DMA_FULL]) & 1u) == 0)
            return 1;
    }
    return 0;
}

static unsigned sample_changed(volatile const uint32_t *sample, uint32_t first, uint32_t second)
{
    uint32_t actual_first = sample[0];
    uint32_t actual_second = sample[1];
    return actual_first != first || actual_second != second;
}

static void save_dma_addresses(void)
{
    restore.mem_addr = sp_registers[MEM_ADDR];
    restore.dram_addr = sp_registers[DRAM_ADDR];
    restore.have_dma_addresses = true;
}

static void save_data(volatile uint32_t *address, unsigned words)
{
    for (unsigned n = 0; n < words; ++n) {
        unsigned dst = restore.data_count;
        restore.data_address[dst] = address + n;
        restore.data_word[dst] = address[n];
        restore.data_count = dst + 1;
    }
}

static uint32_t scratch_address(void)
{
    return (uint32_t)(uintptr_t)dma_scratch & 0x007fffffu;
}

static volatile uint32_t *scratch_uncached(uint32_t dram)
{
    return (void *)(uintptr_t)(0xa0000000u | dram);
}

static void dma_rows(struct accu_result *result, int outbound)
{
    if (!claim_rsp(result, &restore.state))
        return;

    /* The descriptor transfers two eight-byte rows. Skip 15 aligns down to 8. */
    const uint32_t descriptor = 0x00f01007u;
    const unsigned local = DMA_OFFSET / 4;
    const uint32_t dram = scratch_address();
    volatile uint32_t *const ram = scratch_uncached(dram);
    const uint32_t words[] = {0x71624f80u, 0x53168b25u, 0x0d3ae7c4u, 0x9a8402f6u};
    const uint32_t guard = 0x27965a3bu;
    save_dma_addresses();
    save_data(sp_dmem + local, 4);
    for (unsigned n = 0; n < 4; ++n) {
        sp_dmem[local + n] = outbound ? words[n] : guard;
    }
    for (unsigned n = 0; n < 8; ++n)
        ram[n] = guard;
    if (!outbound) {
        ram[0] = words[0];
        ram[1] = words[1];
        ram[4] = words[2];
        ram[5] = words[3];
    }
    sp_registers[MEM_ADDR] = DMA_OFFSET;
    sp_registers[DRAM_ADDR] = dram;
    sync_access();
    sp_registers[outbound ? WRITE_LEN : READ_LEN] = descriptor;
    sync_access();

    const int done = wait_for_dma();
    uint32_t failed = !done;
    if (done) {
        if (outbound) {
            failed |= sample_changed(ram, words[0], words[1]) << 1;
            failed |= sample_changed(ram + 4, words[2], words[3]) << 2;
        } else {
            failed |= sample_changed(sp_dmem + local, words[0], words[1]) << 1;
            failed |= sample_changed(sp_dmem + local + 2, words[2], words[3]) << 2;
        }
        unsigned guards_changed = sample_changed(ram + 2, guard, guard);
        guards_changed |= sample_changed(ram + 6, guard, guard);
        failed |= guards_changed << 3;
        failed |= (uint32_t)(sp_registers[MEM_ADDR] != DMA_OFFSET + 16) << 4;
        failed |= (uint32_t)(sp_registers[DRAM_ADDR] - dram != 24) << 5;
        failed |= (uint32_t)(sp_registers[READ_LEN] != 0x00800ff8u) << 6;
        if (!outbound)
            failed |= (uint32_t)(sp_registers[WRITE_LEN] != 0x00800ff8u) << 7;
    }
    accu_exact(result, failed, 0);
}

static void dma_read_rows(struct accu_result *result)
{
    dma_rows(result, 0);
}

static void dma_write_rows(struct accu_result *result)
{
    dma_rows(result, 1);
}

/* IPL3 seeds its RDRAM clear from an SP DMA read above the installed RAM.
 * A live pattern in the corresponding low-RAM slot distinguishes a mirror
 * from a zero-fill. The in-range case controls for the pattern and DMA path. */
static void dma_ram_boundary(struct accu_result *result, bool above_ram)
{
    if (!claim_rsp(result, &restore.state))
        return;

    const uint32_t ram_pattern = 0x51cf2de9;
    const uint32_t imem_pattern = 0xa36bd50f;
    const uint32_t dram = (uintptr_t)dma_scratch & 0x007fffffu;
    volatile uint32_t *const ram = (void *)(uintptr_t)(0xa0000000u | dram);
    volatile uint32_t *const imem = sp_imem + DMA_OFFSET / 4;
    save_dma_addresses();
    save_data(ram, 2);
    save_data(imem, 2);
    ram[0] = ram_pattern;
    ram[1] = ~ram_pattern;
    imem[0] = imem_pattern;
    imem[1] = ~imem_pattern;
    sync_access();
    sp_registers[MEM_ADDR] = 0x1000 | DMA_OFFSET;
    sp_registers[DRAM_ADDR] = dram | (above_ram ? 0x00800000u : 0);
    sp_registers[READ_LEN] = 7;
    sync_access();
    if (!wait_for_dma()) {
        accu_exact(result, 1, 0);
        return;
    }

    const uint32_t first = imem[0], second = imem[1];
    if (!above_ram) {
        accu_exact(result, (uint32_t)(first != ram_pattern) << 1 |
                           (uint32_t)(second != ~ram_pattern) << 2, 0);
        return;
    }
    uint32_t outcome = 3; /* Other data. */
    if (first == 0 && second == 0)
        outcome = 0;
    else if (first == ram_pattern && second == ~ram_pattern)
        outcome = 1;
    else if (first == imem_pattern && second == ~imem_pattern)
        outcome = 2;
    accu_observe(result, outcome);
}

static void dma_installed_ram(struct accu_result *result)
{
    dma_ram_boundary(result, false);
}

static void dma_above_ram(struct accu_result *result)
{
    dma_ram_boundary(result, true);
}

static int wait_for_break(void)
{
    for (unsigned n = 0; n < WAIT_POLLS; ++n) {
        if ((sp_registers[STATUS] & (SP_HALT | SP_BROKE)) == (SP_HALT | SP_BROKE))
            return 1;
    }
    return 0;
}

static int run_rsp_pending(unsigned pc, uint32_t flags, bool pending)
{
    *sp_pc = pc;
    if (pending)
        sp_registers[STATUS] = SP_SET_IRQ;
    sync_access();
    sp_registers[STATUS] = SP_RELEASE | SP_CLEAR_BROKE | SP_CLEAR_STEP | flags | (pending ? 0 : SP_ACK_IRQ);
    sync_access();
    return wait_for_break();
}

static int run_rsp(unsigned pc, uint32_t flags)
{
    return run_rsp_pending(pc, flags, false);
}

static void write_program(const uint32_t *words, unsigned count)
{
    for (unsigned n = 0; n < count; ++n)
        sp_imem[PROGRAM_OFFSET / 4 + n] = words[n];
}

static int save_registers(const unsigned *registers, unsigned count, unsigned program_words)
{
    uint32_t program[REGISTER_COUNT + 1];
    for (unsigned n = 0; n < program_words; ++n)
        restore.program[n] = sp_imem[PROGRAM_OFFSET / 4 + n];
    restore.program_count = program_words;
    for (unsigned n = 0; n < count; ++n) {
        restore.registers[n] = registers[n];
        restore.register_slot[n] = sp_dmem[SAVED_REGISTER_OFFSET / 4 + n];
        program[n] = 0xac000000u | registers[n] << 16 | (SAVED_REGISTER_OFFSET + n * 4);
    }
    restore.register_count = count;
    program[count] = 13;
    write_program(program, count + 1);
    restore.have_saved_registers = run_rsp(PROGRAM_OFFSET, SP_CLEAR_BREAK_IRQ);
    return restore.have_saved_registers;
}

static int restore_registers(void)
{
    uint32_t program[REGISTER_COUNT + 2];
    sp_registers[STATUS] = SP_STOP;
    for (unsigned n = 0; n < restore.register_count; ++n)
        program[n] = 0x8c000000u | restore.registers[n] << 16 | (SAVED_REGISTER_OFFSET + n * 4);
    program[restore.register_count] = 0;
    program[restore.register_count + 1] = 13;
    write_program(program, restore.register_count + 2);
    if (!run_rsp(PROGRAM_OFFSET, SP_CLEAR_BREAK_IRQ))
        return 0;
    restore.have_saved_registers = false;
    return 1;
}

static void restore_rsp(void)
{
    sp_registers[STATUS] = SP_STOP;
    if (wait_for_dma()) {
        if (restore.have_saved_registers)
            restore_registers();
        sp_registers[STATUS] = SP_STOP;
        write_program(restore.program, restore.program_count);
        for (unsigned n = 0; n < restore.register_count; ++n)
            sp_dmem[SAVED_REGISTER_OFFSET / 4 + n] = restore.register_slot[n];
        for (unsigned n = 0; n < restore.data_count; ++n)
            *restore.data_address[n] = restore.data_word[n];
        if (restore.have_dma_addresses) {
            /* Writing these registers stages address latches. The completed
               DMA's architectural cursor and residual LEN remain observable. */
            sp_registers[MEM_ADDR] = restore.mem_addr;
            sp_registers[DRAM_ADDR] = restore.dram_addr;
        }
    }
    release_rsp(&restore.state);
}

enum break_arrangement { NEXT, DELAY_SLOT, BEFORE_BRANCH, STATUS_READ };

static void break_order(struct accu_result *result, bool enabled, unsigned operand,
                        enum break_arrangement arrangement, unsigned gap, bool irq, bool pending)
{
    if (!claim_rsp(result, &restore.state))
        return;
    const unsigned registers[] = {8, 9};
    const bool reads_status = arrangement == STATUS_READ;
    const uint32_t mtc0 = 0x40882000u;
    volatile uint32_t *const observation = sp_dmem + OBSERVATION_OFFSET / 4;
    uint32_t program[PROGRAM_WORDS] = {0};
    unsigned end = 2 + gap;
    program[0] = 0x34080000u | operand;
    program[1] = mtc0;
    if (arrangement == DELAY_SLOT) {
        program[1] = 0x10000008u; /* Taken branch to word 10. */
        program[2] = mtc0;
        end = 10;
    } else if (arrangement == BEFORE_BRANCH) {
        program[2] = 0x10000007u; /* Taken branch to word 10. */
        end = 10;
    } else if (reads_status) {
        program[end] = 0x40092000u; /* mfc0 r9,SP_STATUS */
        program[end + 3] = 0xac090000u | OBSERVATION_OFFSET;
        end += 5;
        save_data(observation, 1);
    }
    program[end] = 13;

    const int saved = save_registers(registers, reads_status ? 2 : 1, end + 1);
    uint32_t failed = !saved;
    if (saved) {
        if (reads_status)
            *observation = UINT32_MAX;
        write_program(program, end + 1);
        const int halted = run_rsp_pending(PROGRAM_OFFSET, enabled ? SP_SET_BREAK_IRQ : SP_CLEAR_BREAK_IRQ, pending);
        failed |= (uint32_t)!halted << 1;
        if (halted) {
            bool final_enable = operand & SP_SET_BREAK_IRQ || (enabled && !(operand & SP_CLEAR_BREAK_IRQ));
            const uint32_t relevant = SP_HALT | SP_BROKE | SP_STEP | SP_INTR_ON_BREAK;
            const uint32_t expected = SP_HALT | SP_BROKE | (final_enable ? SP_INTR_ON_BREAK : 0);
            failed |= (uint32_t)((sp_registers[STATUS] & relevant) != expected) << 2;
            failed |= (uint32_t)((*sp_pc & 0xffcu) != PROGRAM_OFFSET + 4u * (end + 1)) << 3;
            failed |= (uint32_t)((*mi_irq & 1u) != irq) << 4;
            sp_registers[STATUS] = SP_ACK_IRQ;
            sync_access();
            failed |= (*mi_irq & 1u) << 5;
            if (reads_status) {
                uint32_t measured = *observation;
                failed |= (uint32_t)(measured == UINT32_MAX || !!(measured & SP_INTR_ON_BREAK) != final_enable) << 7;
            }
        }
        failed |= (uint32_t)!restore_registers() << 6;
    }
    accu_exact(result, failed, 0);
}

/* Opposite starting enables separate retention of the old state from a
   decoder that always raises or always suppresses an adjacent interrupt. */
#define BREAK_BASE(X) \
    X(204, clear_adjacent, "clear-adjacent", true, 0xa0, NEXT, 0, true, false) \
    X(205, clear_one_nop,  "clear-one-nop",  true, 0xa0, NEXT, 1, false, false) \
    X(206, set_adjacent,   "set-adjacent",   false, 0x120, NEXT, 0, false, false) \
    X(207, set_one_nop,    "set-one-nop",    false, 0x120, NEXT, 1, true, false)

/* Controls isolate the step bits, an already-pending IRQ, a branch redirect
   and MFC0 visibility from the IRQ decision made by BREAK. */
#define BREAK_EXTRA(X) \
    X(260, clear_eight,         "clear-eight-nops",         true, 0xa0, NEXT, 8, false, false) \
    X(261, already_disabled,    "already-disabled",        false, 0xa0, NEXT, 0, false, false) \
    X(262, preserve_enabled,    "preserve-enabled",        true, 0x20, NEXT, 0, true, false) \
    X(263, preasserted_irq,      "preasserted-irq",          true, 0xa0, NEXT, 0, true, true) \
    X(264, clear_without_step,  "clear-without-step",       true, 0x80, NEXT, 0, true, false) \
    X(265, set_without_step,    "set-without-step",         false, 0x100, NEXT, 0, false, false) \
    X(266, clear_delay_slot,    "clear-in-delay-slot",      true, 0xa0, DELAY_SLOT, 0, false, false) \
    X(267, set_delay_slot,      "set-in-delay-slot",        false, 0x120, DELAY_SLOT, 0, true, false) \
    X(268, clear_before_branch, "clear-before-branch",      true, 0xa0, BEFORE_BRANCH, 0, false, false) \
    X(269, read_clear_adjacent, "read-clear-adjacent",      true, 0xa0, STATUS_READ, 0, false, false) \
    X(270, read_clear_one_nop,  "read-clear-one-nop",       true, 0xa0, STATUS_READ, 1, false, false) \
    X(271, read_set_adjacent,   "read-set-adjacent",        false, 0x120, STATUS_READ, 0, true, false) \
    X(272, read_set_one_nop,    "read-set-one-nop",         false, 0x120, STATUS_READ, 1, true, false) \
    X(273, read_keep_enabled,  "read-preserve-enabled",    true, 0x20, STATUS_READ, 0, true, false) \
    X(274, read_keep_disabled, "read-preserve-disabled",   false, 0x20, STATUS_READ, 0, false, false)

#define DECLARE_BREAK(id, function, label, enabled, operand, arrangement, gap, irq, pending) \
    static void function(struct accu_result *result) \
    { \
        break_order(result, enabled, operand, arrangement, gap, irq, pending); \
    }
BREAK_BASE(DECLARE_BREAK)
BREAK_EXTRA(DECLARE_BREAK)

#define REGISTER_BREAK(id, function, label, enabled, operand, arrangement, gap, irq, pending) \
    {id, "rsp.break." label, function},

static unsigned transfer_target(volatile uint32_t *ordinary, volatile uint32_t *alternate,
                                uint32_t first, uint32_t second, uint32_t guard)
{
    if (!sample_changed(alternate, first, second) && !sample_changed(ordinary, guard, guard))
        return 1;
    if (!sample_changed(ordinary, first, second) && !sample_changed(alternate, guard, guard))
        return 0;
    return 2;
}

enum address_test { ADDRESS_EXACT, ADDRESS_AFTER_HALT, ADDRESS_IMMEDIATE };

static void mem_addr(struct accu_result *result, uint32_t instruction, unsigned candidate,
                     bool redirects, enum address_test mode)
{
    if (!claim_rsp(result, &restore.state))
        return;

    const unsigned regular = 0x2a0;
    const unsigned old_operand = 0x640;
    const bool cpu_after_halt = mode == ADDRESS_AFTER_HALT;
    const unsigned redirected = candidate & 0x1ff8u;
    volatile uint32_t *const ordinary = sp_dmem + regular / 4;
    volatile uint32_t *const alternate = (void *)(uintptr_t)(0xa4000000u | redirected);
    volatile uint32_t *const previous = sp_dmem + old_operand / 4;
    const uint32_t tag[] = {0xe4937a85, 0x056dd12b};
    const uint32_t guard = 0x717da656;
    const uint32_t dram = scratch_address();
    volatile uint32_t *const ram = scratch_uncached(dram);
    const unsigned registers[] = {8, 23};
    const uint32_t setup[] = {
        0x34170000u | old_operand, 0, /* Known earlier r23 if the alias misses forwarding. */
        0x34080000u | regular,  /* ori r8,zero,ordinary */
        0x40880000u,            /* mtc0 r8,MEM_ADDR */
        0x3c080000u | (dram >> 16),
        0x35080000u | (dram & 0xffffu),
        0x40880800u,            /* mtc0 r8,DRAM_ADDR */
        0x34170000u | candidate,
    };
    uint32_t code[PROGRAM_WORDS];
    unsigned words = 0;
    for (unsigned n = 0; n < sizeof setup / sizeof *setup; ++n)
        code[words++] = setup[n];
    /* The previous cartridge primed r23 well before the tested COP1 word.
       Four NOPs preserve that precondition and the instruction's issue lane. */
    if (mode != ADDRESS_IMMEDIATE)
        for (unsigned n = 0; n < 4; ++n)
            code[words++] = 0;
    code[words++] = instruction;
    code[words++] = 0;
    code[words++] = cpu_after_halt ? 0u : 0x40801000u; /* mtc0 zero,RD_LEN */
    code[words++] = 13u;
    save_dma_addresses();
    save_data(ordinary, 2);
    save_data(alternate, 2);
    save_data(previous, 2);
    if (!save_registers(registers, 2, words)) {
        accu_exact(result, 1, 0);
        return;
    }
    ram[0] = tag[0];
    ram[1] = tag[1];
    ordinary[0] = ordinary[1] = guard;
    alternate[0] = alternate[1] = guard;
    previous[0] = previous[1] = guard;
    if (cpu_after_halt)
        sp_registers[MEM_ADDR] = regular;
    write_program(code, words);

    uint32_t failed = 0;
    const bool halted = run_rsp(PROGRAM_OFFSET, SP_SET_BREAK_IRQ);
    if (!halted) {
        accu_exact(result, 2, 0);
        return;
    }
    failed |= (uint32_t)((*sp_pc & 0xffcu) != PROGRAM_OFFSET + 4u * words) << 2;
    failed |= (uint32_t)((*mi_irq & 1u) == 0) << 3;
    if (cpu_after_halt && !failed) {
        failed |= sample_changed(ordinary, guard, guard) << 4;
        failed |= sample_changed(alternate, guard, guard) << 4;
        failed |= sample_changed(previous, guard, guard) << 4;
        sp_registers[DRAM_ADDR] = dram;
        sync_access();
        sp_registers[READ_LEN] = 0;
        sync_access();
    }
    if (!wait_for_dma()) {
        accu_exact(result, failed | (1u << 5), 0);
        return;
    }
    unsigned transfer = transfer_target(ordinary, alternate, tag[0], tag[1], guard);
    if (transfer == 2 && !sample_changed(previous, tag[0], tag[1]) &&
        !sample_changed(ordinary, guard, guard) && !sample_changed(alternate, guard, guard)) {
        transfer = 3;
    } else if (sample_changed(previous, guard, guard)) {
        transfer = 2;
    }
    failed |= (uint32_t)(transfer == 2) << 6;
    if (mode == ADDRESS_EXACT)
        failed |= (uint32_t)(transfer != redirects) << 6;
    unsigned target = transfer == 1 ? redirected : transfer == 3 ? old_operand : regular;
    uint32_t cursor = sp_registers[MEM_ADDR] & 0x1fffu;
    failed |= (uint32_t)(cursor != target + 8) << 7;
    failed |= (uint32_t)(sp_registers[DRAM_ADDR] != dram + 8) << 8;
    failed |= (uint32_t)(sp_registers[READ_LEN] != 0xff8u || sp_registers[WRITE_LEN] != 0xff8u) << 9;
    failed |= (uint32_t)!restore_registers() << 10;
    if (mode != ADDRESS_EXACT) {
        accu_observe(result, (cursor << 19) | (failed << 8) | transfer);
        return;
    }
    accu_exact(result, failed ? (cursor << 16) | failed : 0, 0);
}

/* Canonical and inert encodings bracket the historical COP1 alias selectors. */
#define MEM_ADDR_CASES(X) \
    X(210, literal_dmem,        "literal-dmem",        0x44b70443u, 0x06a3, true) \
    X(211, literal_imem,        "literal-imem",        0x44b70443u, 0x1725, true) \
    X(212, canonical_dmem,      "canonical-dmem",      0x40970000u, 0x06a3, true) \
    X(213, canonical_imem,      "canonical-imem",      0x40970000u, 0x1725, true) \
    X(214, nop_dmem,            "nop-dmem",            0x00000000u, 0x06a3, false) \
    X(215, nop_imem,            "nop-imem",            0x00000000u, 0x1725, false) \
    X(216, cop0_literal,        "cop0-literal",        0x40b70443u, 0x06a3, true) \
    X(217, rd16_literal,        "rd16-literal",        0x44b78443u, 0x06a3, true) \
    X(218, mfc0_control,        "mfc0-control",        0x40170000u, 0x06a3, false) \
    X(219, cop1_rs4_tail000,    "cop1-rs4-tail000",    0x44970000u, 0x06a3, true) \
    X(220, cop1_rs4_tail443,    "cop1-rs4-tail443",    0x44970443u, 0x06a3, true) \
    X(221, cop1_rs5_tail000,    "cop1-rs5-tail000",    0x44b70000u, 0x06a3, true) \
    X(222, cop1_rs5_tail7ff,    "cop1-rs5-tail7ff",    0x44b707ffu, 0x06a3, true) \
    X(223, cop1_rs12_tail443,   "cop1-rs12-tail443",   0x45970443u, 0x06a3, true) \
    X(224, cop1_rs13_tail443,   "cop1-rs13-tail443",   0x45b70443u, 0x06a3, true) \
    X(225, cop1_rs6_tail443,    "cop1-rs6-tail443",    0x44d70443u, 0x06a3, false) \
    X(226, cop1_rs7_tail443,    "cop1-rs7-tail443",    0x44f70443u, 0x06a3, false) \
    X(227, cop1_rs14_tail443,   "cop1-rs14-tail443",   0x45d70443u, 0x06a3, false) \
    X(228, cop1_rs15_tail443,   "cop1-rs15-tail443",   0x45f70443u, 0x06a3, false)

#define DECLARE_MEM_ADDR(id, function, label, opcode, operand, redirects) \
    static void function(struct accu_result *result) \
    { \
        mem_addr(result, opcode, operand, redirects, ADDRESS_EXACT); \
    }
MEM_ADDR_CASES(DECLARE_MEM_ADDR)

static void after_halt_cpu_dma(struct accu_result *result)
{
    mem_addr(result, 0x44b70443u, 0x6a3, true, ADDRESS_AFTER_HALT);
}

/* Both controls write the same r23 value immediately before the candidate.
   A tag at the known earlier address distinguishes stale r23 from a NOP. */
static void immediate_cop1(struct accu_result *result)
{
    mem_addr(result, 0x44b70443u, 0x6a3, true, ADDRESS_IMMEDIATE);
}

static void immediate_canonical(struct accu_result *result)
{
    mem_addr(result, 0x40970000u, 0x6a3, true, ADDRESS_IMMEDIATE);
}

static uint32_t count_now(void)
{
    uint32_t result;
    __asm__ volatile("mfc0 %0,$9" : "=r"(result));
    return result;
}

static void short_dma_samples(struct accu_result *result)
{
    if (!claim_rsp(result, &restore.state))
        return;
    enum { SAMPLE_LOCAL = 0x7c0, LENGTH = 48 };
    volatile uint32_t *const outcome = sp_dmem + OBSERVATION_OFFSET / 4;
    volatile uint32_t *const payload = sp_dmem + SAMPLE_LOCAL / 4;
    const unsigned registers[] = {8, 9, 10, 11};
    const uint32_t dram = scratch_address();
    volatile uint32_t *const ram = scratch_uncached(dram);
    /* The first MFC0 follows one scalar instruction after the RD_LEN write.
       The branch delay counts every BUSY sample, including the final zero. */
    const uint32_t code[] = {
        0x34080000u | SAMPLE_LOCAL, 0x40880000u,
        0x3c080000u | (dram >> 16), 0x35080000u | (dram & 0xffffu), 0x40880800u,
        0x34090000u | (LENGTH - 1), 0x40891000u,
        0x340b0000u, 0x400a3000u, 0x1540fffeu, 0x256b0001u,
        0xac0b0000u | OBSERVATION_OFFSET, 13u,
    };
    const unsigned words = sizeof code / sizeof *code;
    save_dma_addresses();
    save_data(payload, LENGTH / 4);
    save_data(outcome, 1);
    if (!save_registers(registers, 4, words)) {
        accu_exact(result, 1, 0);
        return;
    }
    for (unsigned n = 0; n < LENGTH / 4; ++n) {
        payload[n] = 0;
        ram[n] = 0x924ea311u + n * 0x11317903u;
    }
    *outcome = 0;
    write_program(code, words);
    *sp_pc = PROGRAM_OFFSET;
    sync_access();
    sp_registers[STATUS] = SP_RELEASE | SP_CLEAR_BROKE | SP_ACK_IRQ | SP_CLEAR_STEP | SP_CLEAR_BREAK_IRQ;
    sync_access();
    /* Give the RSP 512 Count without CPU SP register traffic. The finite
       loop limit is a second bound if Count itself is broken. */
    const uint32_t start = count_now();
    for (unsigned n = 0; n < WAIT_POLLS && count_now() - start < 512; ++n) {}
    if (!wait_for_break() || !wait_for_dma()) {
        accu_exact(result, 2, 0);
        return;
    }
    uint32_t failed = 0;
    const uint32_t samples = *outcome;
    failed |= (uint32_t)((*sp_pc & 0xffcu) != PROGRAM_OFFSET + 4u * words) << 2;
    failed |= (uint32_t)(sp_registers[MEM_ADDR] != SAMPLE_LOCAL + LENGTH) << 3;
    failed |= (uint32_t)(sp_registers[DRAM_ADDR] != dram + LENGTH) << 4;
    failed |= (uint32_t)(samples == 0) << 5;
    for (unsigned n = 0; n < LENGTH / 4; ++n)
        failed |= (uint32_t)(payload[n] != 0x924ea311u + n * 0x11317903u) << 6;
    failed |= (uint32_t)!restore_registers() << 7;
    if (failed)
        accu_exact(result, failed, 0);
    else
        accu_observe(result, samples);
}

static uint32_t stride_tag(unsigned word)
{
    return 0xde5b9031u + word * 0x1725b83du;
}

static void rsp_stride(struct accu_result *result, bool outbound, unsigned width, unsigned rows, unsigned skip)
{
    if (!claim_rsp(result, &restore.state))
        return;
    const unsigned stride = width + (skip & ~7u);
    const unsigned span = (rows - 1) * stride + width;
    const unsigned transferred_words = width * rows / 4;
    const uint32_t descriptor = (skip << 20) | ((rows - 1) << 12) | (width - 1);
    const uint32_t residual = ((skip & ~7u) << 20) | 0xff8u;
    const uint32_t guard = 0xae814acdu;
    const uint32_t dram = scratch_address();
    volatile uint32_t *const ram = scratch_uncached(dram);
    volatile uint32_t *const local = sp_dmem + DMA_OFFSET / 4;
    const unsigned registers[] = {8};
    const uint32_t code[] = {
        0x34080000u | DMA_OFFSET, 0x40880000u,
        0x3c080000u | (dram >> 16), 0x35080000u | (dram & 0xffffu), 0x40880800u,
        0x3c080000u | (descriptor >> 16), 0x35080000u | (descriptor & 0xffffu),
        outbound ? 0x40881800u : 0x40881000u,
        0, 13,
    };
    const unsigned words = sizeof code / sizeof *code;
    save_dma_addresses();
    save_data(local, transferred_words + 2);
    if (!save_registers(registers, 1, words)) {
        accu_exact(result, 1, 0);
        return;
    }
    for (unsigned i = 0; i < transferred_words + 2; ++i)
        local[i] = outbound && i < transferred_words ? stride_tag(i) : guard;
    for (unsigned i = 0; i < span / 4 + 2; ++i)
        ram[i] = guard;
    if (!outbound) {
        for (unsigned row = 0; row < rows; ++row)
            for (unsigned i = 0; i < width / 4; ++i)
                ram[row * stride / 4 + i] = stride_tag(row * width / 4 + i);
    }
    write_program(code, words);
    if (!run_rsp(PROGRAM_OFFSET, SP_CLEAR_BREAK_IRQ) || !wait_for_dma()) {
        accu_exact(result, 2, 0);
        return;
    }
    uint32_t failed = 0;
    for (unsigned i = 0; i < transferred_words; ++i)
        failed |= (uint32_t)(local[i] != stride_tag(i)) << 2;
    for (unsigned i = transferred_words; i < transferred_words + 2; ++i)
        failed |= (uint32_t)(local[i] != guard) << 3;
    for (unsigned i = 0; i < span / 4 + 2; ++i) {
        unsigned row = i / (stride / 4);
        unsigned word = i % (stride / 4);
        uint32_t expected = row < rows && word < width / 4 ? stride_tag(row * width / 4 + word) : guard;
        failed |= (uint32_t)(ram[i] != expected) << 4;
    }
    failed |= (uint32_t)(sp_registers[MEM_ADDR] != DMA_OFFSET + width * rows) << 5;
    failed |= (uint32_t)(sp_registers[DRAM_ADDR] != dram + span) << 6;
    failed |= (uint32_t)(sp_registers[READ_LEN] != residual) << 7;
    failed |= (uint32_t)((*sp_pc & 0xffcu) != PROGRAM_OFFSET + 4u * words) << 8;
    failed |= (*mi_irq & 1u) << 9;
    failed |= (uint32_t)!restore_registers() << 10;
    accu_exact(result, failed, 0);
}

/* Single rows isolate the residual skip field. Multirow arms distinguish
   skip alignment and between-row spacing from an extra trailing skip. */
#define STRIDE_FOR_DIRECTION(X, base, prefix, name, outbound)     \
    X(base,      prefix##8x1_s0,  name "8x1-s0",    outbound, 8,  1, 0) \
    X(base + 1,  prefix##8x1_s7,  name "8x1-s7",    outbound, 8,  1, 7) \
    X(base + 2,  prefix##8x1_shi, name "8x1-s3ff",  outbound, 8,  1, 0x3ff) \
    X(base + 3,  prefix##8x2_s0,  name "8x2-s0",    outbound, 8,  2, 0) \
    X(base + 4,  prefix##8x2_s7,  name "8x2-s7",    outbound, 8,  2, 7) \
    X(base + 5,  prefix##8x2_s8,  name "8x2-s8",    outbound, 8,  2, 8) \
    X(base + 6,  prefix##8x2_s15, name "8x2-s15",   outbound, 8,  2, 15) \
    X(base + 7,  prefix##8x3_s16, name "8x3-s16",   outbound, 8,  3, 16) \
    X(base + 8,  prefix##16x2_s15,name "16x2-s15",  outbound, 16, 2, 15) \
    X(base + 9,  prefix##16x3_s8, name "16x3-s8",   outbound, 16, 3, 8)

#define STRIDE_CASES(X) \
    STRIDE_FOR_DIRECTION(X, 240, read_,  "read-",  false) \
    STRIDE_FOR_DIRECTION(X, 250, write_, "write-", true)

#define DECLARE_STRIDE(id, function, label, direction, width, rows, skip) \
    static void function(struct accu_result *result) \
    { \
        rsp_stride(result, direction, width, rows, skip); \
    }
STRIDE_CASES(DECLARE_STRIDE)

#define REGISTER_MEM_ADDR(id, function, label, opcode, operand, redirects) \
    {id, "rsp.mem-addr." label, function},
#define REGISTER_STRIDE(id, function, label, direction, width, rows, skip) \
    {id, "rsp.dma.stride-" label, function},

const struct accu_test accu_rsp_tests[] = {
    /* CPU MMIO provides a control independent of the RSP length decoder. */
    {200, "sp.dma.read-row-stride", dma_read_rows},
    {201, "sp.dma.write-row-stride", dma_write_rows},
    BREAK_BASE(REGISTER_BREAK)
    MEM_ADDR_CASES(REGISTER_MEM_ADDR)
    ACCU_OBSERVATION(229, "rsp.mem-addr.after-halt-cpu-dma", after_halt_cpu_dma),
    ACCU_OBSERVATION(230, "rsp.dma.short-read-busy-samples", short_dma_samples),
    /* These encodings use the same adjacent producer and data controls. */
    ACCU_OBSERVATION(231, "rsp.mem-addr.immediate-cop1-operand", immediate_cop1),
    ACCU_OBSERVATION(232, "rsp.mem-addr.immediate-canonical-operand", immediate_canonical),
    STRIDE_CASES(REGISTER_STRIDE)
    BREAK_EXTRA(REGISTER_BREAK)
    {275, "sp.dma.read-installed-ram", dma_installed_ram},
    ACCU_OBSERVATION(276, "sp.dma.read-above-8mib", dma_above_ram),
    {0},
};
