#include "si/si_sp_publication.h"
#include "accu64.h"
#include "memory/memory_map.h"
#include "cpu/cpu_rsp_timing.h"
#include "imem_observer.h"
#include "imem_turn.h"
#include "probe_capture.h"
#include "scratch_code.h"
#include "imem_short_write.h"
#include "contention/device_overlap.h"
#include "dmem_bandwidth.h"
#include "rsp_active_mem.h"
#include "rsp_beam_bank.h"
#include "rsp_cache.h"
#include "rsp_fc0_timing.h"
#include "rsp_irq.h"
#include "rsp_prefix.h"
#include "rsp_progress.h"
#include "rsp_store_alias.h"
#include "rdp/rdp_test.h"
#include "rdp/rdp_startup.h"
#include "rdp/rdp_vi.h"
#include "rdram_fixtures.h"

#include <inttypes.h>
#include <rdk.h>
#include <string.h>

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
    OBSERVATION_OFFSET = RSP_GFX_OBSERVATION,
    PROGRAM_WORDS = 32,
    DATA_WORDS = 17,
    REGISTER_COUNT = 7,
    WITNESS_HEADER = 8,
    WITNESS_WORDS = WITNESS_HEADER + 5 * RSP_ACTIVE_SAMPLES,
    WAIT_POLLS = 65536,
};

static volatile uint32_t *const sp_dmem = (void *)0xa4000000u;
static volatile uint32_t *const sp_imem = (void *)0xa4001000u;
static volatile uint32_t *const sp_registers = (void *)0xa4040000u;
static volatile uint32_t *const sp_pc = (void *)0xa4080000u;
static volatile uint32_t *const mi_irq = (void *)0xa4300008u;
static volatile uint32_t *const mi_mask = (void *)0xa430000cu;
static volatile uint32_t *const vi_control = (void *)0xa4400000u;

enum { MEM_ADDR, DRAM_ADDR, READ_LEN, WRITE_LEN, STATUS, DMA_FULL, SP_DMA_BUSY_REG };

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
    bool have_witness;
    volatile uint32_t *dma_bank;
    uint32_t dma_register[REGISTER_COUNT];
    uint32_t vi_control;
    bool have_vi_control;
};

#define dma_scratch ACCU_SCRATCH_ARRAY(rsp_dma_scratch, uint32_t)
ACCU_SCRATCH_CHECK(rsp_dma_scratch, (32) * sizeof(uint32_t), 16);
/* Place RSP backups and trace buffers after the timed RDRAM working sets. */
static uint32_t saved_dma_bank[4096 / 4]
    __attribute__((section(".gnu.linkonce.b.accu64_saved_dma_bank")));
static uint32_t saved_witness[WITNESS_WORDS];
static struct rsp_restore restore;
#define progress_source ACCU_SCRATCH_ARRAY(rsp_progress_source, uint32_t)
ACCU_SCRATCH_CHECK(rsp_progress_source, ACCU_rsp_progress_source_BYTES, 2048);

static void restore_rsp(void);
static void restore_irq_dispatch(void);

static void sync_access(void)
{
    __asm__ volatile("sync" ::: "memory");
}

/* Set/clear command bits alternate for each of the eight status signals. */
#define SP_CLEAR_SIGNALS (SP_WSTATUS_CLEAR_SIG0 * 0x5555u)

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
    restore.have_witness = false;
    restore.dma_bank = NULL;
    restore.have_vi_control = false;
    accu_on_cleanup(restore_rsp);
    *mi_mask = 1u; /* Clear the SP mask while preserving the other interrupt masks. */
    sp_registers[STATUS] = SP_CLEAR_BROKE | SP_CLEAR_STEP | SP_CLEAR_BREAK_IRQ | SP_CLEAR_SIGNALS;
    sync_access();
    return 1;
}

static void release_rsp(const struct rsp_state *state)
{
    uint32_t control = SP_STOP | SP_CLEAR_BROKE | SP_ACK_IRQ;
    control |= state->status & SP_STEP ? SP_SET_STEP : SP_CLEAR_STEP;
    control |= state->status & SP_INTR_ON_BREAK ? SP_SET_BREAK_IRQ : SP_CLEAR_BREAK_IRQ;
    for (unsigned i = 0; i < 8; ++i)
        control |= (SP_WSTATUS_CLEAR_SIG0 << (2 * i)) << !!(state->status & (SP_STATUS_SIG0 << i));
    sp_registers[STATUS] = control;
    *sp_pc = state->pc;
    *mi_mask = state->mi_sp_enabled ? 2u : 1u;
}

static int wait_for_dma(void)
{
    for (unsigned n = 0; n < WAIT_POLLS; ++n) {
        if (((sp_registers[SP_DMA_BUSY_REG] | sp_registers[DMA_FULL]) & 1u) == 0)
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

/* Use guards to distinguish the skipped bytes in RDRAM from the packed
 * rows in DMEM. Both directions must move the payload, leave the gaps
 * intact and advance the local and DRAM cursors by 16 and 24 bytes. The
 * last row contributes no trailing skip to the final DRAM address. */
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

void accu_sp_unmapped_destination(struct accu_result *r)
{
    const uint32_t dram = (uintptr_t)dma_scratch & 0x007fffffu;
    const uint32_t absent = dram | 0x00800000u;
    accu_memory_map_progress(MAP_SP_DESTINATION, 0xa0000000u | absent);
    if (!claim_rsp(r, &restore.state))
        return;

    volatile uint32_t *ram = UncachedAddr(dma_scratch);
    volatile uint32_t *dmem = sp_dmem + DMA_OFFSET / 4;
    const uint32_t first = 0x1369ade7, second = ~first;
    save_dma_addresses();
    save_data(ram, 2);
    save_data(dmem, 2);
    dmem[0] = first;
    dmem[1] = second;
    for (unsigned arm = 0; arm < 2; ++arm) {
        ram[0] = ~first;
        ram[1] = ~second;
        sync_access();
        sp_registers[MEM_ADDR] = DMA_OFFSET;
        sp_registers[DRAM_ADDR] = arm ? absent : dram;
        sp_registers[WRITE_LEN] = 7;
        sync_access();

        bool completed = wait_for_dma();
        uint32_t address = 0xa0000000u | (arm ? absent : dram);
        accu_memory_map_record(MAP_SP_DESTINATION, address, sp_registers[STATUS],
                               sp_registers[DRAM_ADDR], completed);
        accu_memory_map_record(MAP_SP_DESTINATION, address, first, ram[0], ram[1]);
        if (!arm && (!completed || sample_changed(ram, first, second))) {
            accu_exact(r, 1, 0);
            return;
        }

        if (arm)
            accu_exact(r, (unsigned)!completed |
                       ((unsigned)sample_changed(ram, ~first, ~second) << 1), 0);
    }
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
    restore_irq_dispatch();
    sp_registers[STATUS] = SP_STOP;
    if (wait_for_dma()) {
        if (restore.dma_bank == sp_dmem && restore.have_saved_registers)
            for (unsigned n = 0; n < restore.register_count; ++n)
                sp_dmem[SAVED_REGISTER_OFFSET / 4 + n] = restore.dma_register[n];
        if (restore.have_saved_registers)
            restore_registers();
        sp_registers[STATUS] = SP_STOP;
        write_program(restore.program, restore.program_count);

        for (unsigned n = 0; n < restore.register_count; ++n)
            sp_dmem[SAVED_REGISTER_OFFSET / 4 + n] = restore.register_slot[n];
        for (unsigned n = 0; n < restore.data_count; ++n)
            *restore.data_address[n] = restore.data_word[n];
        if (restore.dma_bank)
            for (unsigned n = 0; n < sizeof saved_dma_bank / sizeof *saved_dma_bank; ++n)
                restore.dma_bank[n] = saved_dma_bank[n];
        if (restore.have_witness)
            for (unsigned n = 0; n < WITNESS_WORDS; ++n)
                sp_dmem[n] = saved_witness[n];

        if (restore.have_dma_addresses) {
            /* Writing these registers stages address latches. The completed
               DMA's architectural cursor and residual LEN remain observable. */
            sp_registers[MEM_ADDR] = restore.mem_addr;
            sp_registers[DRAM_ADDR] = restore.dram_addr;
        }
    }
    release_rsp(&restore.state);
    if (restore.have_vi_control)
        *vi_control = restore.vi_control;
}

enum break_arrangement { NEXT, DELAY_SLOT, BEFORE_BRANCH, STATUS_READ };

/* Vary the distance and branch path between a status operation and BREAK.
 * The final interrupt-enable bit and the IRQ actually delivered can differ.
 * Grade them separately along with HALT/BROKE, the stopped PC, any in-program
 * status read and the effect of acknowledging the interrupt. */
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

enum cache_store_arm {
    STORE_CACHED, STORE_UNCACHED, WRITEBACK_NEIGHBOR, WRITEBACK_TAG = RSP_CACHE_TAG_ARM,
    WRITEBACK_CONFLICT = RSP_CACHE_CONFLICT_ARM, DIRTY_CONFLICT = RSP_CACHE_DIRTY_CONFLICT_ARM,
    CACHE_ARMS,
};


static struct rsp_cache_trace coherence_traces[CACHE_ARMS] __attribute__((aligned(16)))
    __attribute__((section(".gnu.linkonce.b.accu64_coherence_traces")));
static bool coherence_ready[CACHE_ARMS];

extern unsigned accu_rsp_cache_probe(uint32_t *cached, volatile uint32_t *uncached,
                                     unsigned arm, volatile struct rsp_cache_trace *trace);

_Static_assert(offsetof(struct rsp_cache_trace, before) == 12 &&
               offsetof(struct rsp_cache_trace, after) == 56 &&
               offsetof(struct rsp_cache_trace, tag_before) == RSP_CACHE_TAG_BEFORE_OFFSET &&
               offsetof(struct rsp_cache_trace, tag_after) == RSP_CACHE_TAG_AFTER_OFFSET &&
               offsetof(struct rsp_cache_trace, tag_fresh) == RSP_CACHE_TAG_FRESH_OFFSET &&
               offsetof(struct rsp_cache_trace, conflict) == RSP_CACHE_CONFLICT_OFFSET &&
               sizeof(struct rsp_cache_trace) == 128 &&
               offsetof(struct rsp_cache_sample, backing_after_cache) == 8 &&
               offsetof(struct rsp_cache_sample, dmem) == 12 &&
               offsetof(struct rsp_cache_sample, pc) == 40, "Assembly readback layout");
_Static_assert(PROGRAM_OFFSET == 0x520 && DMA_OFFSET == 0x6c0, "Assembly SP offsets");

volatile const struct rsp_cache_trace *accu_rsp_cache_trace(unsigned id)
{
    unsigned arm;
    if (id >= RSP_CACHE_WRITEBACK_TAG && id <= RSP_CACHE_DIRTY_CONFLICT)
        arm = WRITEBACK_TAG + id - RSP_CACHE_WRITEBACK_TAG;
    else if (id >= RSP_CACHE_CACHED && id <= RSP_CACHE_SEPARATE)
        arm = id - RSP_CACHE_CACHED;
    else
        return NULL;
    return coherence_ready[arm] ? UncachedAddr(&coherence_traces[arm]) : NULL;
}

static void cache_publication(struct accu_result *result, enum cache_store_arm arm)
{
    coherence_ready[arm] = false;
    if (!claim_rsp(result, &restore.state))
        return;

    /* The cache and progress tests run serially under the same SP claim. */
    uint32_t *const coherence_lines = progress_source;
    const uint32_t old = 0x719435b2, new = 0x71946a1d;
    const uint32_t words[] = {old, 0xbedc4207, 0x182fa590, 0x4de07631, 0x287aea53};
    const uint32_t dram = (uintptr_t)coherence_lines & 0x007fffffu;
    volatile uint32_t *const ram = UncachedAddr(coherence_lines);
    volatile uint32_t *const local = sp_dmem + DMA_OFFSET / 4;
    volatile struct rsp_cache_trace *const trace = UncachedAddr(&coherence_traces[arm]);
    const unsigned registers[] = {8};
    const uint32_t code[] = {
        0x34080000u | DMA_OFFSET, 0x40880000u,
        0x3c080000u | (dram >> 16), 0x35080000u | (dram & 0xffffu), 0x40880800u,
        0x3408000fu, 0x40881000u, /* MTC0 r8, SP_RD_LEN. */
        0, 13,
    };
    const unsigned code_words = sizeof code / sizeof *code;
    save_dma_addresses();
    save_data(local, 4);
    if (!save_registers(registers, 1, code_words)) {
        accu_exact(result, 1, 0);
        return;
    }
    write_program(code, code_words);

    data_cache_hit_writeback_invalidate(coherence_lines, 32);
    data_cache_hit_writeback_invalidate(&coherence_traces[arm], sizeof *trace);
    if (arm >= WRITEBACK_CONFLICT) {
        data_cache_hit_writeback_invalidate(coherence_lines + RSP_CACHE_CONFLICT_DISTANCE / 4, 16);
        ram[RSP_CACHE_CONFLICT_DISTANCE / 4] = RSP_CACHE_REPLACEMENT_WORD;
    }
    for (unsigned i = 0; i < sizeof words / sizeof *words; ++i)
        ram[i] = words[i];
    sync_access();

    uint32_t sr;
    __asm__ volatile("mfc0 %0,$12" : "=r"(sr));
    __asm__ volatile("mtc0 %0,$12; nop; nop; nop" :: "r"(sr & ~1u) : "memory");
    if (!accu_rsp_cache_probe(coherence_lines, ram, arm, trace)) {
        accu_exact(result, 2, 0);
        return;
    }
    coherence_ready[arm] = true;

    const uint32_t cached = arm == STORE_UNCACHED ? old : new;
    const uint32_t before = arm == STORE_UNCACHED ? new : old;
    const uint32_t after = arm == WRITEBACK_NEIGHBOR || arm == DIRTY_CONFLICT ? old : new;
    const uint32_t refilled = arm == WRITEBACK_CONFLICT ? RSP_CACHE_EXTERNAL_WORD :
                              arm == DIRTY_CONFLICT ? new : after;
    uint32_t failed = 0;
    failed |= (uint32_t)(trace->initial != old || trace->neighbor != words[4] ||
                         ram[4] != words[4]) << 2;
    failed |= (uint32_t)(trace->before.cached != cached) << 3;
    failed |= (uint32_t)(trace->before.backing_before_cache != before) << 4;
    failed |= (uint32_t)(trace->before.dmem[0] != before) << 5;
    failed |= (uint32_t)(trace->after.cached != cached) << 6;
    failed |= (uint32_t)(trace->after.backing_before_cache != after) << 7;
    failed |= (uint32_t)(trace->after.dmem[0] != after) << 8;

    for (unsigned i = 1; i < 4; ++i)
        failed |= (uint32_t)(trace->before.dmem[i] != words[i] ||
                             trace->after.dmem[i] != words[i] || ram[i] != words[i]) << 9;
    volatile const struct rsp_cache_sample *const samples[] = {&trace->before, &trace->after};
    for (unsigned i = 0; i < sizeof samples / sizeof *samples; ++i) {
        volatile const struct rsp_cache_sample *s = samples[i];
        failed |= (uint32_t)(s->mem != DMA_OFFSET + 16 || s->dram != dram + 16 ||
                             s->length != 0xff8 || (s->pc & 0xffcu) != PROGRAM_OFFSET + 4 * code_words) << 10;
    }
    failed |= (uint32_t)(trace->refilled != refilled) << 11;
    failed |= (uint32_t)(trace->before.backing_after_cache != before) << 12;
    failed |= (uint32_t)(trace->after.backing_after_cache != after) << 13;

    if (arm == WRITEBACK_TAG) {
        const uint32_t valid_tag = ((dram >> 12) << 8) | 0xc0;
        failed |= (uint32_t)(trace->tag_before != valid_tag) << 14;
        failed |= (uint32_t)(trace->tag_after != valid_tag) << 15;
        failed |= (uint32_t)(trace->tag_fresh != valid_tag) << 16;
    }
    if (arm >= WRITEBACK_CONFLICT) {
        failed |= (uint32_t)(trace->conflict.external != RSP_CACHE_EXTERNAL_WORD) << 17;
        failed |= (uint32_t)(trace->conflict.cached != new) << 18;
        failed |= (uint32_t)(trace->conflict.replacement != RSP_CACHE_REPLACEMENT_WORD) << 19;
        failed |= (uint32_t)(trace->conflict.backing != refilled) << 20;
    }

    accu_exact(result, failed, 0);
}

static void cache_cached_store(struct accu_result *result)
{
    cache_publication(result, STORE_CACHED);
}

static void cache_uncached_store(struct accu_result *result)
{
    cache_publication(result, STORE_UNCACHED);
}

static void cache_separate_line(struct accu_result *result)
{
    cache_publication(result, WRITEBACK_NEIGHBOR);
}

static void cache_writeback_tag(struct accu_result *result)
{
    cache_publication(result, WRITEBACK_TAG);
}

static void cache_writeback_conflict(struct accu_result *result)
{
    cache_publication(result, WRITEBACK_CONFLICT);
}

static void cache_dirty_conflict(struct accu_result *result)
{
    cache_publication(result, DIRTY_CONFLICT);
}

enum {
    PROGRESS_WIDTH = 4096,
    PROGRESS_ROWS = 64,
    PROGRESS_SKIP = 4088,
    PROGRESS_STRIDE = PROGRESS_WIDTH + PROGRESS_SKIP,
    PROGRESS_SPAN = (PROGRESS_ROWS - 1) * PROGRESS_STRIDE + PROGRESS_WIDTH,
    PROGRESS_OFFSET = 0xe8,
    PROGRESS_MARKER = PROGRESS_WIDTH - 8,
};

_Static_assert(sizeof progress_source == PROGRESS_OFFSET + PROGRESS_SPAN,
               "SP progress source size");
_Static_assert(sizeof progress_source >= RSP_CACHE_CONFLICT_DISTANCE + 16,
               "Scratch must also hold the two cache-publication tags");
static struct rsp_progress_trace progress_traces[2]
    __attribute__((section(".gnu.linkonce.b.accu64_progress_traces")));
static const uint32_t progress_guard = 0xae814acdu;

const struct rsp_progress_trace *accu_rsp_progress_trace(unsigned id)
{
    if (id == RSP_PROGRESS_DMEM || id == RSP_PROGRESS_IMEM)
        return &progress_traces[id == RSP_PROGRESS_IMEM];
    return NULL;
}

static uint32_t progress_count(void)
{
    uint32_t count;
    __asm__ volatile("mfc0 %0,$9" : "=r"(count) :: "memory");
    return count;
}

static void capture_progress(struct rsp_progress_trace *trace, uint32_t start)
{
    uint32_t before = progress_count() - start;
    uint32_t status_before = sp_registers[STATUS];
    uint32_t dram_before = sp_registers[DRAM_ADDR];
    uint32_t mem = sp_registers[MEM_ADDR];
    uint32_t dram_after = sp_registers[DRAM_ADDR];
    uint32_t status_after = sp_registers[STATUS];
    uint32_t after = progress_count() - start;
    trace->samples[trace->count++] = (struct rsp_progress_sample){
        before, after, status_before, status_after, dram_before, dram_after, mem,
    };
}

/* Convert either side of a row boundary to the same number of payload
 * bytes. A cursor inside a skipped gap cannot describe a completed beat. */
static int progress_bytes(uint32_t source, uint32_t cursor)
{
    uint32_t offset = cursor - source;
    if (offset > PROGRESS_SPAN || (offset & 7u) || offset % PROGRESS_STRIDE > PROGRESS_WIDTH)
        return -1;
    return offset / PROGRESS_STRIDE * PROGRESS_WIDTH + offset % PROGRESS_STRIDE;
}

/* A CPU access to payload waits for the SP DMA to drain, so keep the RSP
 * marker and its status bracket in scalar registers until after the DMA. */
static bool read_progress_marker(struct rsp_progress_trace *trace)
{
    const uint32_t code[] = {
        0xac080000u | SAVED_REGISTER_OFFSET,        /* SW r8, marker */
        0xac090000u | (SAVED_REGISTER_OFFSET + 4),  /* SW r9, status before */
        0xac0a0000u | (SAVED_REGISTER_OFFSET + 8),  /* SW r10, status after */
        13,
    };
    write_program(code, sizeof code / sizeof *code);
    if (!run_rsp(PROGRAM_OFFSET, SP_CLEAR_BREAK_IRQ))
        return false;
    volatile const uint32_t *slot = sp_dmem + SAVED_REGISTER_OFFSET / 4;
    trace->marker = slot[0];
    trace->marker_status_before = slot[1];
    trace->marker_status_after = slot[2];
    trace->have_marker = true;
    return true;
}

static void rsp_dma_progress(struct accu_result *result, bool imem)
{
    static const uint32_t checkpoints[] = {1024, 6144, 14336, 22528};
    _Static_assert(sizeof checkpoints / sizeof *checkpoints + 1 == RSP_PROGRESS_SAMPLES,
                   "Include the terminal sample");
    struct rsp_progress_trace *trace = &progress_traces[imem];
    trace->count = 0;
    trace->have_marker = false;
    if (!claim_rsp(result, &restore.state))
        return;

    const unsigned target = imem ? 0x1000 : 0;
    volatile uint32_t *const bank = imem ? sp_imem : sp_dmem;
    uint32_t *const ram = progress_source + PROGRESS_OFFSET / 4;
    const uint32_t dram = (uintptr_t)ram & 0x007fffffu;
    const uint32_t descriptor = (PROGRESS_SKIP << 20) |
                                ((PROGRESS_ROWS - 1) << 12) | (PROGRESS_WIDTH - 1);
    const unsigned registers[] = {8, 9, 10};
    const uint32_t code[] = {
        0x34080000u | target, 0x40880000u,
        0x3c080000u | (dram >> 16), 0x35080000u | (dram & 0xffffu), 0x40880800u,
        0x3c080000u | (descriptor >> 16), 0x35080000u | (descriptor & 0xffffu), 0x40881000u,
        0, imem ? 13 : 0, 0,
        0x40092000u,                   /* MFC0 r9, SP_STATUS */
        0x8c080000u | PROGRESS_MARKER, /* LW r8, end-of-row marker */
        0x400a2000u,                   /* MFC0 r10, SP_STATUS */
        0, 13,
    };
    const unsigned words = imem ? 10 : sizeof code / sizeof *code;
    const unsigned register_count = imem ? 1 : sizeof registers / sizeof *registers;
    trace->source = dram;
    save_dma_addresses();
    for (unsigned i = 0; i < PROGRESS_WIDTH / 4; ++i)
        saved_dma_bank[i] = bank[i];
    restore.dma_bank = bank;

    if (!save_registers(registers, register_count, words)) {
        accu_exact(result, 1, 0);
        return;
    }
    for (unsigned n = 0; n < register_count; ++n)
        restore.dma_register[n] = sp_dmem[SAVED_REGISTER_OFFSET / 4 + n];

    for (unsigned i = 0; i < PROGRESS_SPAN / 4; ++i)
        ram[i] = progress_guard;
    for (unsigned row = 0; row < PROGRESS_ROWS; ++row) {
        uint32_t *const payload = ram + row * PROGRESS_STRIDE / 4;
        for (unsigned i = 0; i < PROGRESS_WIDTH / 4; ++i)
            payload[i] = stride_tag(row * (PROGRESS_WIDTH / 4) + i);
        /* Each incoming IMEM row preserves the launcher's instructions,
         * even if the model delivers the row before the RSP reaches BREAK. */
        if (imem)
            for (unsigned i = 0; i < words; ++i)
                payload[PROGRAM_OFFSET / 4 + i] = code[i];
    }
    data_cache_hit_writeback(ram, PROGRESS_SPAN);
    for (unsigned i = 0; i < PROGRESS_WIDTH / 4; ++i)
        bank[i] = progress_guard;
    write_program(code, words);
    *sp_pc = PROGRAM_OFFSET;

    uint32_t sr;
    __asm__ volatile("mfc0 %0,$12" : "=r"(sr));
    __asm__ volatile("mtc0 %0,$12; nop; nop; nop" :: "r"(sr & ~1u) : "memory");
    restore.vi_control = *vi_control;
    restore.have_vi_control = true;
    *vi_control = 0;
    sync_access();
    uint32_t start = progress_count();
    sp_registers[STATUS] = SP_RELEASE | SP_CLEAR_BROKE | SP_ACK_IRQ | SP_CLEAR_STEP | SP_CLEAR_BREAK_IRQ;
    sync_access();

    for (unsigned i = 0; i < sizeof checkpoints / sizeof *checkpoints; ++i) {
        for (unsigned n = 0; n < WAIT_POLLS && progress_count() - start < checkpoints[i]; ++n) {}
        capture_progress(trace, start);
    }
    bool drained = wait_for_dma();
    bool stopped = wait_for_break();
    capture_progress(trace, start);

    uint32_t failed = 0;
    int previous = 0;
    bool mid_row = false;
    for (unsigned i = 0; i < sizeof checkpoints / sizeof *checkpoints; ++i) {
        const struct rsp_progress_sample *s = &trace->samples[i];
        int first = progress_bytes(dram, s->dram_before);
        int last = progress_bytes(dram, s->dram_after);
        failed |= (uint32_t)(s->count_before < checkpoints[i] || s->count_after < s->count_before) << 1;
        failed |= (uint32_t)((s->status_before & SP_DMA_FLAGS) != 4 ||
                             (s->status_after & SP_DMA_FLAGS) != 4) << 2;

        if (first <= previous || last < first || last >= PROGRESS_ROWS * PROGRESS_WIDTH) {
            failed |= 1u << 3;
            continue;
        }
        previous = last;
        mid_row |= (first % PROGRESS_WIDTH) || (last % PROGRESS_WIDTH);
        unsigned local_gap = (s->mem - (unsigned)first) & (PROGRESS_WIDTH - 1);
        failed |= (uint32_t)((s->mem & ~0xff8u) != target ||
                             (unsigned)first + local_gap > (unsigned)last) << 4;
    }
    failed |= (uint32_t)!mid_row << 6;

    const struct rsp_progress_sample *end = &trace->samples[RSP_PROGRESS_SAMPLES - 1];
    failed |= (uint32_t)(!drained || !stopped ||
                         ((end->status_before | end->status_after) & SP_DMA_FLAGS)) << 7;
    failed |= (uint32_t)(end->dram_before != dram + PROGRESS_SPAN ||
                         end->dram_after != dram + PROGRESS_SPAN || end->mem != target) << 8;
    failed |= (uint32_t)(sp_registers[READ_LEN] != ((PROGRESS_SKIP << 20) | 0xff8u) ||
                         (*sp_pc & 0xffcu) != PROGRAM_OFFSET + 4 * words || (*mi_irq & 1u)) << 9;
    const uint32_t *last = ram + (PROGRESS_ROWS - 1) * PROGRESS_STRIDE / 4;
    for (unsigned i = 0; i < PROGRESS_WIDTH / 4; ++i)
        failed |= (uint32_t)(bank[i] != last[i]) << 10;

    if (!imem && drained && stopped) {
        failed |= (uint32_t)(!read_progress_marker(trace) ||
                             (trace->marker_status_before & SP_DMA_FLAGS) != 4 ||
                             (trace->marker_status_after & SP_DMA_FLAGS) != 4 ||
                             trace->marker != progress_guard) << 5;
    }
    accu_exact(result, failed, 0);
}

static void rsp_progress_dmem(struct accu_result *result)
{
    rsp_dma_progress(result, false);
}

static void rsp_progress_imem(struct accu_result *result)
{
    rsp_dma_progress(result, true);
}

enum {
    ACTIVE_CODE = 0x300,
    ACTIVE_LOCAL = 0x13f0,
    ACTIVE_LONG_BYTES = 0xe80,
    ACTIVE_SOURCE_BOUNDARY = 0x7f8,
    ACTIVE_SOURCE_LONG = 0x588,
    ACTIVE_DONE = 0x51a7,
};

#define active_source ACCU_SCRATCH_ARRAY(rsp_active_source, uint32_t)
ACCU_SCRATCH_CHECK(rsp_active_source, ((ACTIVE_SOURCE_BOUNDARY + ACTIVE_LONG_BYTES) / 4) * sizeof(uint32_t), 2048);
static struct rsp_active_trace active_traces[3]
    __attribute__((section(".gnu.linkonce.b.accu64_active_traces")));
static bool active_ready[3];

const struct rsp_active_trace *accu_rsp_active_trace(unsigned id)
{
    if (id < RSP_ACTIVE_SHORT || id > RSP_ACTIVE_BOUNDARY)
        return NULL;
    unsigned arm = id - RSP_ACTIVE_SHORT;
    return active_ready[arm] ? &active_traces[arm] : NULL;
}

#define ACTIVE_MFC0(rt, rd) (0x40000000u | (rt) << 16 | (rd) << 11)
#define ACTIVE_MTC0(rt, rd) (0x40800000u | (rt) << 16 | (rd) << 11)
#define ACTIVE_ORI(rt, rs, value) (0x34000000u | (rs) << 21 | (rt) << 16 | (value))
#define ACTIVE_SW(rt, base, offset) (0xac000000u | (base) << 21 | (rt) << 16 | (offset))
_Static_assert(WITNESS_WORDS * 4 <= SAVED_REGISTER_OFFSET, "Witness must preserve saved registers");

static uint32_t active_local(unsigned progress)
{
    return 0x1000 | ((ACTIVE_LOCAL + progress) & 0xfffu);
}

static uint32_t active_tag(unsigned i)
{
    return 0x79e8692bu ^ (0x01010101u * i);
}

static bool active_dram_parcel(uint32_t source, uint32_t end, uint32_t cursor)
{
    enum { PARCEL = 128, PAGE = 2048 };
    /* The first parcel starts at the submitted address. A page boundary
     * restarts the 128-byte spacing, and the last parcel can be short. */
    if (cursor < source || cursor > end)
        return false;
    uint32_t anchor = (source & ~(PAGE - 1)) == (cursor & ~(PAGE - 1)) ?
                      source : cursor & ~(PAGE - 1);
    return cursor == end || (cursor - anchor) % PARCEL == 0;
}

static void active_imem(struct accu_result *result, unsigned arm)
{
    static const uint32_t left_guard = 0x51a7f00d, right_guard = 0x4ee9c9a1;
    static const unsigned registers[] = {5, 8, 9, 10, 12, 16, 17};
    struct rsp_active_trace *trace = &active_traces[arm];
    active_ready[arm] = false;
    if (!claim_rsp(result, &restore.state))
        return;
    unsigned length = arm ? ACTIVE_LONG_BYTES : 8;

    unsigned offset = arm == RSP_ACTIVE_BOUNDARY - RSP_ACTIVE_SHORT ?
                      ACTIVE_SOURCE_BOUNDARY : ACTIVE_SOURCE_LONG;
    uint32_t base = (uintptr_t)active_source & 0x007fffffu;
    uint32_t bus = base + offset;
    volatile uint32_t *const ram = scratch_uncached(bus);
    unsigned first = (ACTIVE_LOCAL & 0xfffu) / 4;
    unsigned right = (active_local(length) & 0xfffu) / 4;
    const uint32_t active_program[] = {
        ACTIVE_ORI(8, 0, ACTIVE_LOCAL), ACTIVE_MTC0(8, MEM_ADDR),
        0x3c090000u | (bus >> 16), ACTIVE_ORI(9, 9, bus & 0xffffu), ACTIVE_MTC0(9, DRAM_ADDR),
        ACTIVE_MFC0(12, MEM_ADDR), ACTIVE_MFC0(8, DRAM_ADDR), ACTIVE_MFC0(5, SP_DMA_BUSY_REG),
        ACTIVE_SW(12, 0, 0), ACTIVE_SW(8, 0, 4), ACTIVE_SW(5, 0, 8),
        ACTIVE_ORI(16, 0, WITNESS_HEADER * 4), ACTIVE_ORI(17, 0, RSP_ACTIVE_SAMPLES),
        ACTIVE_ORI(9, 0, length - 1), ACTIVE_MTC0(9, READ_LEN),
        ACTIVE_MFC0(5, SP_DMA_BUSY_REG), ACTIVE_MFC0(8, DRAM_ADDR), ACTIVE_MFC0(12, MEM_ADDR),
        ACTIVE_MFC0(9, DRAM_ADDR), ACTIVE_MFC0(10, SP_DMA_BUSY_REG),
        ACTIVE_SW(5, 16, 0), ACTIVE_SW(8, 16, 4), ACTIVE_SW(12, 16, 8),
        ACTIVE_SW(9, 16, 12), ACTIVE_SW(10, 16, 16),
        0x26100014u, 0x2631ffffu,       /* Advance sample pointer and count. */
        0x1620fff3u, 0,               /* BNEZ r17, first MFC0 in the bracket. */
        ACTIVE_MFC0(5, SP_DMA_BUSY_REG), 0,
        0x14a0fffdu, 0,               /* Wait for drain; CPU owns timeout. */
        ACTIVE_MFC0(12, MEM_ADDR), ACTIVE_MFC0(8, DRAM_ADDR), ACTIVE_MFC0(5, SP_DMA_BUSY_REG),
        ACTIVE_SW(12, 0, 12), ACTIVE_SW(8, 0, 16), ACTIVE_SW(5, 0, 20),
        ACTIVE_ORI(8, 0, ACTIVE_DONE), ACTIVE_SW(8, 0, 24), 13,
    };
    _Static_assert(ACTIVE_CODE + sizeof active_program <= (ACTIVE_LOCAL & 0xfffu) - 4 &&
                   ((ACTIVE_LOCAL + ACTIVE_LONG_BYTES) & 0xfffu) + 4 <= ACTIVE_CODE,
                   "DMA and guards must stay clear of the running IMEM region");

    save_dma_addresses();
    save_data(sp_dmem + 0x920 / 4, 2);
    for (unsigned i = 0; i < sizeof saved_dma_bank / sizeof *saved_dma_bank; ++i)
        saved_dma_bank[i] = sp_imem[i];
    restore.dma_bank = sp_imem;
    for (unsigned i = 0; i < WITNESS_WORDS; ++i)
        saved_witness[i] = sp_dmem[i];
    restore.have_witness = true;
    if (!save_registers(registers, sizeof registers / sizeof *registers, REGISTER_COUNT + 2)) {
        accu_exact(result, 1, 0);
        return;
    }

    /* Leave a distinct completed DMEM cursor before staging the test. */
    volatile uint32_t *const prior = scratch_uncached(base);
    prior[0] = 0x13572468u;
    prior[1] = 0x24681357u;
    sync_access();
    sp_registers[MEM_ADDR] = 0x920;
    sp_registers[DRAM_ADDR] = base;
    sp_registers[READ_LEN] = 7;
    if (!wait_for_dma() || sp_registers[MEM_ADDR] != 0x928 ||
        sp_registers[DRAM_ADDR] != base + 8 || sample_changed(sp_dmem + 0x920 / 4, prior[0], prior[1])) {
        accu_exact(result, 2, 0);
        return;
    }

    for (unsigned i = 0; i < length / 4; ++i) {
        ram[i] = active_tag(i);
        sp_imem[(first + i) & 0x3ffu] = 0xdeadc0deu;
    }
    sp_imem[first - 1] = left_guard;
    sp_imem[right] = right_guard;
    for (unsigned i = 0; i < sizeof active_program / sizeof *active_program; ++i)
        sp_imem[ACTIVE_CODE / 4 + i] = active_program[i];
    for (unsigned i = 0; i < WITNESS_WORDS; ++i)
        sp_dmem[i] = UINT32_MAX;

    uint32_t sr;
    __asm__ volatile("mfc0 %0,$12" : "=r"(sr));
    __asm__ volatile("mtc0 %0,$12; nop; nop; nop" :: "r"(sr & ~1u) : "memory");
    restore.vi_control = *vi_control;
    restore.have_vi_control = true;
    *vi_control = 0;
    *sp_pc = ACTIVE_CODE;
    sync_access();
    uint32_t start = progress_count();
    sp_registers[STATUS] = SP_RELEASE | SP_CLEAR_BROKE | SP_ACK_IRQ | SP_CLEAR_STEP | SP_CLEAR_BREAK_IRQ;

    for (unsigned i = 0; i < WAIT_POLLS && progress_count() - start < 16000; ++i) {}
    if (!wait_for_break() || !wait_for_dma() || sp_dmem[6] != ACTIVE_DONE) {
        accu_exact(result, 4, 0);
        return;
    }

    trace->readback_count = progress_count() - start;
    trace->source = bus;
    trace->length = length;
    trace->prior_dram = base + 8;
    trace->rsp_staged_dram = sp_dmem[1];
    trace->busy = trace->qualifying = trace->matching = 0;
    trace->base_reads = trace->progress_reads = trace->page_reads = 0;
    const uint32_t terminal_dram = bus + length, first_page = (bus + 0x800u) & ~0x7ffu;
    uint32_t previous = bus;

    uint32_t failed = (uint32_t)(sp_dmem[2] != 0 || sp_dmem[5] != 0) << 3;
    for (unsigned i = 0; i < RSP_ACTIVE_SAMPLES; ++i) {
        volatile const uint32_t *sample = sp_dmem + WITNESS_HEADER + 5 * i;
        struct rsp_active_sample s = {sample[0], sample[1], sample[2], sample[3], sample[4]};
        trace->samples[i] = s;
        failed |= (uint32_t)(s.busy_before > 1 || s.busy_after > 1) << 3;
        if (s.busy_before != 1 || s.busy_after != 1)
            continue;
        ++trace->busy;

        uint32_t cursors[] = {s.dram_before, s.dram_after};
        for (unsigned j = 0; j < 2; ++j) {
            uint32_t cursor = cursors[j];
            if (cursor < previous || !active_dram_parcel(bus, terminal_dram, cursor))
                failed |= 1u << 12;
            trace->base_reads += cursor == bus;
            trace->progress_reads += cursor > bus && cursor < terminal_dram;
            trace->page_reads += cursor == first_page && cursor < terminal_dram;
            previous = cursor;
        }

        if (s.dram_before != s.dram_after || s.dram_before <= bus || s.dram_before >= terminal_dram)
            continue;
        ++trace->qualifying;
        unsigned progress = s.dram_before - bus;
        if (!(progress & 7u) && s.mem == active_local(progress))
            ++trace->matching;
    }
    active_ready[arm] = true;
    failed |= (uint32_t)(trace->matching != trace->qualifying) << 4;
    failed |= (uint32_t)(trace->rsp_staged_dram != trace->prior_dram) << 10;
    failed |= (uint32_t)!trace->base_reads << 11;
    failed |= (uint32_t)(arm && !trace->progress_reads) << 13;
    failed |= (uint32_t)(arm == RSP_ACTIVE_BOUNDARY - RSP_ACTIVE_SHORT && !trace->page_reads) << 14;

    uint32_t terminal_mem = active_local(length);
    failed |= (uint32_t)(sp_registers[MEM_ADDR] != terminal_mem || sp_dmem[3] != terminal_mem ||
                         sp_registers[DRAM_ADDR] != terminal_dram || sp_dmem[4] != terminal_dram) << 5;
    failed |= (uint32_t)(sp_registers[READ_LEN] != 0xff8u ||
                         (*sp_pc & 0xffcu) != ACTIVE_CODE + sizeof active_program || (*mi_irq & 1u)) << 6;
    for (unsigned i = 0; i < length / 4; ++i)
        failed |= (uint32_t)(sp_imem[(first + i) & 0x3ffu] != active_tag(i)) << 7;
    failed |= (uint32_t)(sp_imem[first - 1] != left_guard || sp_imem[right] != right_guard) << 8;
    for (unsigned i = 0; i < sizeof active_program / sizeof *active_program; ++i)
        failed |= (uint32_t)(sp_imem[ACTIVE_CODE / 4 + i] != active_program[i]) << 9;

    if (failed)
        accu_exact(result, failed, 0);
    else
        accu_observe(result, (trace->busy << 16) | (trace->qualifying << 8) | trace->matching);
}

enum { IRQ_ARMS = RSP_IRQ_DP_AFTER - RSP_IRQ_FAST + 1, IRQ_SP = 1, IRQ_DP = 0x20 };
enum irq_dp_arm { IRQ_POLL, IRQ_NO_DP, IRQ_DP_BEFORE, IRQ_DP_AFTER };
static struct rsp_irq_trace irq_traces[IRQ_ARMS]
    __attribute__((section(".gnu.linkonce.b.accu64_irq_traces")));
static bool irq_ready[IRQ_ARMS];
static struct rsp_irq_trace *dispatch_trace;
static uint32_t dispatch_start, saved_irq_mask, saved_dpc_flags;
static volatile uint32_t *const irq_dpc = (void *)0xa4100000u;
static volatile uint32_t *const irq_mi_mode = (void *)0xa4300000u;
static uint64_t full_sync_command __attribute__((aligned(16))) = UINT64_C(0xe900000000000000);

enum { IRQ_DPC_START, IRQ_DPC_END, IRQ_DPC_CURRENT, IRQ_DPC_STATUS };

const struct rsp_irq_trace *accu_rsp_irq_trace(unsigned id)
{
    if (id < RSP_IRQ_FAST || id > RSP_IRQ_DP_AFTER)
        return NULL;
    unsigned arm = id - RSP_IRQ_FAST;
    return irq_ready[arm] ? &irq_traces[arm] : NULL;
}

static bool wait_for_status_bit(uint32_t bit)
{
    for (unsigned n = 0; n < WAIT_POLLS; ++n)
        if (sp_registers[STATUS] & bit)
            return true;
    return false;
}

static void capture_irq(struct rsp_irq_sample *sample, uint32_t start)
{
    uint32_t before = progress_count() - start;
    uint32_t mi = *mi_irq;
    uint32_t status = sp_registers[STATUS];
    *sample = (struct rsp_irq_sample){before, progress_count() - start, mi, status};
}

static void record_irq_delivery(uint32_t source)
{
    unsigned i = dispatch_trace->delivered;
    if (i < RSP_IRQ_DELIVERY_MAX) {
        dispatch_trace->delivery[i].source = source;
        capture_irq(&dispatch_trace->delivery[i].post_ack, dispatch_start);
    }
    dispatch_trace->delivered = i + 1;
}

static void deliver_sp(void) { record_irq_delivery(IRQ_SP); }
static void deliver_dp(void) { record_irq_delivery(IRQ_DP); }

static bool claim_irq_dispatch(struct rsp_irq_trace *trace)
{
    uint32_t flags = irq_dpc[IRQ_DPC_STATUS];
    if ((flags & 0x740u) || (*mi_irq & IRQ_DP))
        return false;
    saved_dpc_flags = flags & 7u;
    saved_irq_mask = *mi_mask;
    *mi_mask = 0x555;                 /* Only the dispatch window enables the two sources. */
    dispatch_trace = trace;
    register_SP_handler(deliver_sp);
    register_DP_handler(deliver_dp);
    irq_dpc[IRQ_DPC_STATUS] = 0x15;  /* Clear XBUS, FREEZE and FLUSH. */
    data_cache_hit_writeback(&full_sync_command, sizeof full_sync_command);
    return true;
}

static void restore_irq_dispatch(void)
{
    if (!dispatch_trace)
        return;
    *mi_mask = 0x555;
    unregister_SP_handler(deliver_sp);
    unregister_DP_handler(deliver_dp);
    dispatch_trace = NULL;
    uint32_t start = progress_count();

    while ((irq_dpc[IRQ_DPC_STATUS] & 0x740u) &&
           progress_count() - start < TICKS_FROM_MS(10)) {}
    *irq_mi_mode = 0x800; /* Clear any test-owned DP pending bit. */
    uint32_t flags = 0, mask = 0;
    for (unsigned i = 0; i < 3; ++i)
        flags |= (saved_dpc_flags & (1u << i) ? 2u : 1u) << (2 * i);
    for (unsigned i = 0; i < 6; ++i)
        mask |= (saved_irq_mask & (1u << i) ? 2u : 1u) << (2 * i);
    irq_dpc[IRQ_DPC_STATUS] = flags;
    *mi_mask = mask; /* The outer RSP cleanup restores the original SP mask. */
}

static bool stage_full_sync(void)
{
    uint32_t command = (uintptr_t)&full_sync_command & 0x007fffffu;
    irq_dpc[IRQ_DPC_START] = command;
    irq_dpc[IRQ_DPC_END] = command + sizeof full_sync_command;
    uint32_t start = progress_count();
    do {
        if ((*mi_irq & IRQ_DP) && irq_dpc[IRQ_DPC_CURRENT] == command + sizeof full_sync_command)
            return true;
    } while (progress_count() - start < TICKS_FROM_MS(10));
    return false;
}

static void dispatch_irqs(uint32_t sr, unsigned events, bool enable_dp)
{
    *mi_mask = enable_dp ? 0x802 : 2; /* RDK acknowledges before each callback. */
    sync_access();
    __asm__ volatile("mtc0 %0,$12; nop; nop; nop" :: "r"((sr & ~0xff01u) | 0x401u) : "memory");
    for (unsigned n = 0; n < WAIT_POLLS && dispatch_trace->delivered < events; ++n) {}
    __asm__ volatile("mtc0 %0,$12; nop; nop; nop" :: "r"(sr & ~1u) : "memory");
    *mi_mask = 0x555;
}

static void rsp_dma_irq(struct accu_result *result, unsigned arm, unsigned delay, bool second_irq,
                        enum irq_dp_arm dp_arm)
{
    enum {
        WIDTH = 1024, ROWS = 64, SKIP = 4088, STRIDE = WIDTH + SKIP,
        SPAN = (ROWS - 1) * STRIDE + WIDTH,
        SIGNALS = SP_STATUS_SIG1 | SP_STATUS_SIG2,
    };
    _Static_assert(SPAN <= sizeof progress_source && 4096 % WIDTH == 0 &&
                   (ROWS * WIDTH) % 4096 == 0, "DMA layout");

    struct rsp_irq_trace *trace = &irq_traces[arm];
    irq_ready[arm] = false;
    if (!claim_rsp(result, &restore.state))
        return;
    bool dispatch = dp_arm != IRQ_POLL;
    bool with_dp = dp_arm == IRQ_DP_BEFORE || dp_arm == IRQ_DP_AFTER;
    *trace = (struct rsp_irq_trace){0};
    if (dispatch && !claim_irq_dispatch(trace)) {
        accu_skip(result, 2);
        return;
    }

    uint32_t *const ram = progress_source;
    const uint32_t dram = (uintptr_t)ram & 0x007fffffu;
    const uint32_t descriptor = (SKIP << 20) | ((ROWS - 1) << 12) | (WIDTH - 1);
    const unsigned registers[] = {8, 9};
    const uint32_t code[] = {
        ACTIVE_MTC0(0, MEM_ADDR),
        0x3c080000u | (dram >> 16), ACTIVE_ORI(8, 8, dram & 0xffffu), ACTIVE_MTC0(8, DRAM_ADDR),
        0x3c080000u | (descriptor >> 16), ACTIVE_ORI(8, 8, descriptor & 0xffffu),
        ACTIVE_MTC0(8, READ_LEN),
        ACTIVE_ORI(8, 0, SP_WSTATUS_SET_SIG2 | SP_SET_IRQ), ACTIVE_MTC0(8, STATUS),
        ACTIVE_ORI(9, 0, 0x4000),                     /* Bound the wait even if the CPU cannot run. */
        ACTIVE_MFC0(8, STATUS),                         /* Wait for CPU to clear SIG0 after ACK. */
        0x31080000u | SP_STATUS_SIG0,                   /* ANDI r8, r8, SIG0 */
        0x11000006u, 0x2529ffffu,                      /* BEQ r8, zero, second phase; ADDIU r9,-1 */
        0x1520fffbu, 0,                                 /* BNE r9, zero, back to MFC0. */
        ACTIVE_ORI(8, 0, SP_STOP), ACTIVE_MTC0(8, STATUS), 0,
        ACTIVE_ORI(8, 0, SP_WSTATUS_SET_SIG1 | SP_STOP | (second_irq ? SP_SET_IRQ : 0)),
        ACTIVE_MTC0(8, STATUS),
        0,
    };
    const unsigned words = sizeof code / sizeof *code;
    save_dma_addresses();
    for (unsigned i = 0; i < 4096 / 4; ++i)
        saved_dma_bank[i] = sp_dmem[i];
    restore.dma_bank = sp_dmem;

    const unsigned register_count = sizeof registers / sizeof *registers;
    if (!save_registers(registers, register_count, words)) {
        accu_exact(result, 1, 0);
        return;
    }
    for (unsigned i = 0; i < register_count; ++i)
        restore.dma_register[i] = sp_dmem[SAVED_REGISTER_OFFSET / 4 + i];
    for (unsigned row = 0; row < ROWS; ++row)
        for (unsigned i = 0; i < WIDTH / 4; ++i)
            ram[row * STRIDE / 4 + i] = stride_tag(row * WIDTH / 4 + i);

    data_cache_hit_writeback(ram, SPAN);
    write_program(code, words);
    *sp_pc = PROGRAM_OFFSET;

    uint32_t sr;
    __asm__ volatile("mfc0 %0,$12" : "=r"(sr));
    __asm__ volatile("mtc0 %0,$12; nop; nop; nop" :: "r"(sr & ~1u) : "memory");
    restore.vi_control = *vi_control;
    restore.have_vi_control = true;
    *vi_control = 0;
    /* A RDRAM FullSync submitted during this DMA can wait until drain.
       Stage the early command first and keep DP masked through SP1. */
    bool dp_ready = dp_arm != IRQ_DP_BEFORE || stage_full_sync();
    sync_access();
    uint32_t start = progress_count();
    dispatch_start = start;
    sp_registers[STATUS] = SP_RELEASE | SP_CLEAR_BROKE | SP_ACK_IRQ | SP_CLEAR_STEP | SP_CLEAR_BREAK_IRQ |
                           SP_WSTATUS_SET_SIG0 | SP_WSTATUS_CLEAR_SIG1 | SP_WSTATUS_CLEAR_SIG2;
    sync_access();

    bool first_seen = wait_for_status_bit(SP_STATUS_SIG2);
    uint32_t seen = progress_count();
    trace->first_seen = seen - start;
    trace->ack_delay = delay;
    for (unsigned n = 0; n < WAIT_POLLS && progress_count() - seen < delay; ++n) {}
    capture_irq(&trace->samples[RSP_IRQ_FIRST], start);
    if (dispatch)
        dispatch_irqs(sr, 1, false);
    else {
        sp_registers[STATUS] = SP_ACK_IRQ;
        sync_access();
    }
    capture_irq(&trace->samples[RSP_IRQ_FIRST_ACK], start);

    if (dp_arm == IRQ_DP_BEFORE)
        capture_irq(&trace->staged, start);
    sp_registers[STATUS] = SP_WSTATUS_CLEAR_SIG0;
    sync_access();

    bool halted = wait_for_status_bit(SP_HALT);
    if (dp_arm == IRQ_DP_AFTER || dp_arm == IRQ_NO_DP)
        capture_irq(&trace->staged, start);
    if (dp_arm == IRQ_DP_AFTER)
        dp_ready = stage_full_sync();
    capture_irq(&trace->samples[RSP_IRQ_SECOND], start);
    if (dispatch)
        dispatch_irqs(sr, with_dp ? 3 : 2, true);
    else {
        sp_registers[STATUS] = SP_ACK_IRQ;
        sync_access();
    }
    capture_irq(&trace->samples[RSP_IRQ_SECOND_ACK], start);

    bool drained = wait_for_dma();
    capture_irq(&trace->samples[RSP_IRQ_DRAINED], start);
    irq_ready[arm] = true;

    const struct rsp_irq_sample *s = trace->samples;
    uint32_t failed = 0;
    failed |= (uint32_t)(!first_seen || s[RSP_IRQ_FIRST].count_before - trace->first_seen < delay) << 1;
    failed |= (uint32_t)(!(s[RSP_IRQ_FIRST].mi & 1u)) << 2;
    failed |= (s[RSP_IRQ_FIRST_ACK].mi & 1u) << 3;
    failed |= (uint32_t)((bool)(s[RSP_IRQ_SECOND].mi & 1u) != second_irq) << 4;
    failed |= (s[RSP_IRQ_SECOND_ACK].mi & 1u) << 5;
    for (unsigned i = RSP_IRQ_FIRST; i <= RSP_IRQ_SECOND_ACK; ++i) {
        bool second = i >= RSP_IRQ_SECOND;
        failed |= (uint32_t)((s[i].status & SIGNALS) != (second ? SIGNALS : SP_STATUS_SIG2)) << 6;
        failed |= (uint32_t)((s[i].status & (SP_HALT | SP_BROKE)) != (second ? SP_HALT : 0)) << 7;

        uint32_t expected_dma = second && dp_arm == IRQ_DP_AFTER ? 0 : SP_STATUS_DMA_BUSY;
        failed |= (uint32_t)((s[i].status & SP_DMA_FLAGS) != expected_dma) << 8;
    }
    failed |= (uint32_t)(!halted || !drained || (s[RSP_IRQ_DRAINED].mi & 1u) ||
                         (s[RSP_IRQ_DRAINED].status & (SP_HALT | SP_BROKE | SP_DMA_FLAGS)) != SP_HALT) << 9;
    if (drained) {
        failed |= (uint32_t)(sp_registers[MEM_ADDR] != 0 || sp_registers[DRAM_ADDR] != dram + SPAN ||
                             sp_registers[READ_LEN] != ((SKIP << 20) | 0xff8u)) << 10;
        for (unsigned i = 0; i < 4096 / 4; ++i)
            failed |= (uint32_t)(sp_dmem[i] != stride_tag((ROWS - 4096 / WIDTH) * (WIDTH / 4) + i)) << 11;
    }

    if (dispatch) {
        const struct rsp_irq_delivery *d = trace->delivery;
        const unsigned pending = IRQ_SP | IRQ_DP;
        unsigned early_dp = dp_arm == IRQ_DP_BEFORE ? IRQ_DP : 0;
        unsigned expected_lead = dp_arm == IRQ_DP_BEFORE ? IRQ_DP : IRQ_SP;
        unsigned expected_joint = IRQ_SP | (with_dp ? IRQ_DP : 0);
        uint32_t status_mask = SIGNALS | SP_HALT | SP_BROKE | SP_DMA_FLAGS;
        uint32_t first_status = SP_STATUS_SIG2 | SP_STATUS_DMA_BUSY;
        uint32_t second_status = SIGNALS | SP_HALT | SP_STATUS_DMA_BUSY;

        uint32_t delivered_second = second_status & (dp_arm == IRQ_DP_AFTER ? ~SP_STATUS_DMA_BUSY : ~0u);
        failed |= (uint32_t)(!dp_ready || (trace->staged.mi & pending) != expected_lead ||
                             (trace->staged.status & status_mask) !=
                             (dp_arm == IRQ_DP_BEFORE ? first_status : second_status)) << 12;
        failed |= (uint32_t)((s[RSP_IRQ_FIRST].mi & pending) != (IRQ_SP | early_dp) ||
                             (s[RSP_IRQ_FIRST_ACK].mi & pending) != early_dp ||
                             (s[RSP_IRQ_SECOND].mi & pending) != expected_joint ||
                             (s[RSP_IRQ_SECOND_ACK].mi & pending) ||
                             (s[RSP_IRQ_DRAINED].mi & pending)) << 13;
        failed |= (uint32_t)(trace->delivered != (with_dp ? 3u : 2u) ||
                             d[0].source != IRQ_SP || d[1].source != IRQ_SP ||
                             (with_dp && d[2].source != IRQ_DP)) << 14;
        failed |= (uint32_t)((d[0].post_ack.mi & pending) != early_dp ||
                             (d[1].post_ack.mi & pending) != (with_dp ? IRQ_DP : 0) ||
                             (with_dp && (d[2].post_ack.mi & pending))) << 15;
        failed |= (uint32_t)((d[0].post_ack.status & status_mask) != first_status ||
                             (d[1].post_ack.status & status_mask) != delivered_second ||
                             (with_dp && (d[2].post_ack.status & status_mask) != delivered_second)) << 16;
    }

    accu_exact(result, failed, 0);
}

static void rsp_irq_fast(struct accu_result *r) { rsp_dma_irq(r, 0, 0, true, IRQ_POLL); }
static void rsp_irq_delayed(struct accu_result *r) { rsp_dma_irq(r, 1, 512, true, IRQ_POLL); }
static void rsp_irq_single(struct accu_result *r) { rsp_dma_irq(r, 2, 512, false, IRQ_POLL); }
static void rsp_irq_no_dp(struct accu_result *r) { rsp_dma_irq(r, 3, 512, true, IRQ_NO_DP); }
static void rsp_irq_dp_before(struct accu_result *r) { rsp_dma_irq(r, 4, 512, true, IRQ_DP_BEFORE); }
static void rsp_irq_dp_after(struct accu_result *r) { rsp_dma_irq(r, 5, 512, true, IRQ_DP_AFTER); }

enum {
    CPU_DMA_WIDTH = 4096, CPU_DMA_ROWS = 32, CPU_DMA_SKIP = 4088,
    CPU_DMA_STRIDE = CPU_DMA_WIDTH + CPU_DMA_SKIP,
    CPU_DMA_SPAN = (CPU_DMA_ROWS - 1) * CPU_DMA_STRIDE + CPU_DMA_WIDTH,
};

static struct cpu_rsp_trace cpu_rsp_traces[2]
    __attribute__((section(".gnu.linkonce.b.accu64_cpu_rsp_traces")));
static bool cpu_rsp_ready[2];
#define cpu_rsp_words ACCU_SCRATCH_ARRAY(rsp_cpu_words, uint32_t)
ACCU_SCRATCH_CHECK(rsp_cpu_words, (8) * sizeof(uint32_t), 32);
extern unsigned accu_cpu_rsp_compute(uint32_t *words, uint32_t *values);
extern unsigned accu_cpu_rsp_mixed(uint32_t *words, uint32_t *values);

const struct cpu_rsp_trace *accu_cpu_rsp_trace(unsigned id)
{
    if (id < CPU_RSP_COMPUTE || id > CPU_RSP_MIXED || !cpu_rsp_ready[id - CPU_RSP_COMPUTE])
        return NULL;
    return &cpu_rsp_traces[id - CPU_RSP_COMPUTE];
}

static struct cpu_rsp_cursor cpu_rsp_cursor(void)
{
    return (struct cpu_rsp_cursor){
        sp_registers[STATUS], sp_registers[MEM_ADDR], sp_registers[DRAM_ADDR], *sp_pc & 0xffcu,
    };
}

static void prepare_cpu_rsp_dma(unsigned arm, volatile uint32_t *ram)
{
    if (arm == CPU_RSP_WRITE)
        for (unsigned i = 0; i < CPU_DMA_WIDTH / 4; ++i)
            sp_dmem[i] = stride_tag(i);
    for (unsigned row = 0; row < CPU_DMA_ROWS; ++row) {
        volatile uint32_t *line = ram + row * CPU_DMA_STRIDE / 4;
        for (unsigned i = 0; i < CPU_DMA_WIDTH / 4; ++i)
            line[i] = arm == CPU_RSP_READ ? stride_tag(row * CPU_DMA_WIDTH / 4 + i) : progress_guard;

        if (row + 1 < CPU_DMA_ROWS)
            line[CPU_DMA_WIDTH / 4] = progress_guard;
    }
}

static bool check_cpu_rsp_dma(unsigned arm, volatile const uint32_t *ram)
{
    if (arm == CPU_RSP_READ) {
        for (unsigned i = 0; i < CPU_DMA_WIDTH / 4; ++i)
            if (sp_dmem[i] != stride_tag((CPU_DMA_ROWS - 1) * CPU_DMA_WIDTH / 4 + i))
                return false;
        return true;
    }
    for (unsigned row = 0; row < CPU_DMA_ROWS; ++row) {
        volatile const uint32_t *line = ram + row * CPU_DMA_STRIDE / 4;

        for (unsigned i = 0; i < CPU_DMA_WIDTH / 4; ++i)
            if (line[i] != stride_tag(i))
                return false;
        if (row + 1 < CPU_DMA_ROWS && line[CPU_DMA_WIDTH / 4] != progress_guard)
            return false;
    }
    return true;
}

static void cpu_rsp_timing(struct accu_result *result, bool mixed)
{
    _Static_assert(CPU_DMA_SPAN <= sizeof progress_source, "Reuse private DMA memory");
    struct cpu_rsp_trace *trace = &cpu_rsp_traces[mixed];
    cpu_rsp_ready[mixed] = false;
    if (!claim_rsp(result, &restore.state))
        return;
    const uint32_t dram = (uintptr_t)progress_source & 0x007fffffu;
    const uint32_t descriptor = (CPU_DMA_SKIP << 20) | ((CPU_DMA_ROWS - 1) << 12) | (CPU_DMA_WIDTH - 1);

    const unsigned registers[] = {8, 9};
    enum { CODE_WORDS = 16 };
    save_dma_addresses();
    for (unsigned i = 0; i < CPU_DMA_WIDTH / 4; ++i)
        saved_dma_bank[i] = sp_dmem[i];
    restore.dma_bank = sp_dmem;
    if (!save_registers(registers, 2, CODE_WORDS)) {
        accu_exact(result, 1, 0);
        return;
    }

    for (unsigned i = 0; i < 2; ++i)
        restore.dma_register[i] = sp_dmem[SAVED_REGISTER_OFFSET / 4 + i];
    data_cache_hit_writeback_invalidate(progress_source, CPU_DMA_SPAN);
    volatile uint32_t *const ram = UncachedAddr(progress_source);

    uint32_t sr;
    __asm__ volatile("mfc0 %0,$12" : "=r"(sr));
    __asm__ volatile("mtc0 %0,$12; nop; nop; nop" :: "r"(sr & ~1u) : "memory");
    restore.vi_control = *vi_control;
    restore.have_vi_control = true;
    *vi_control = 0;

    uint32_t failed = 0;
    for (unsigned repeat = 0; repeat < CPU_RSP_REPEATS; ++repeat) {
        for (unsigned i = 0; i < CPU_RSP_ARMS; ++i) {
            unsigned arm = (i + repeat) % CPU_RSP_ARMS;
            bool dma = arm >= CPU_RSP_READ;
            bool running = arm != CPU_RSP_IDLE;
            const uint32_t code[CODE_WORDS] = {
                dma ? ACTIVE_MTC0(0, MEM_ADDR) : 0,
                0x3c080000u | (dram >> 16), ACTIVE_ORI(8, 8, dram & 0xffffu),
                dma ? ACTIVE_MTC0(8, DRAM_ADDR) : 0,
                0x3c080000u | (descriptor >> 16), ACTIVE_ORI(8, 8, descriptor & 0xffffu),
                dma ? ACTIVE_MTC0(8, arm == CPU_RSP_READ ? READ_LEN : WRITE_LEN) : 0,
                ACTIVE_ORI(8, 0, 0x7fff), ACTIVE_ORI(9, 0, 0x100),
                0x25290003u, 0x392900b7u, 0x2508ffffu, 0x1500fffcu, 0,
                0, 13,  /* Two scalar operations, loop count, branch and BREAK. */
            };
            if (dma)
                prepare_cpu_rsp_dma(arm, ram);
            write_program(code, CODE_WORDS);
            *sp_pc = PROGRAM_OFFSET;
            cpu_rsp_words[0] = 0x151;
            cpu_rsp_words[4] = 0x269;
            uint32_t values[2];
            sp_registers[STATUS] = SP_CLEAR_BROKE | SP_CLEAR_STEP | SP_CLEAR_BREAK_IRQ | SP_ACK_IRQ |
                                   (running ? SP_RELEASE : SP_STOP);
            sync_access();
            uint32_t start = progress_count();
            for (unsigned n = 0; n < WAIT_POLLS && progress_count() - start < 256; ++n) {}
            struct cpu_rsp_sample *sample = &trace->samples[repeat][arm];
            sample->before = cpu_rsp_cursor();
            sample->count = mixed ? accu_cpu_rsp_mixed(cpu_rsp_words, values) :
                                    accu_cpu_rsp_compute(cpu_rsp_words, values);
            sample->after = cpu_rsp_cursor();
            failed |= (uint32_t)(values[0] != 0x151 + CPU_RSP_ITERATIONS ||
                                 values[1] != 0x269 + 3 * CPU_RSP_ITERATIONS ||
                                 (mixed && (cpu_rsp_words[0] != values[0] || cpu_rsp_words[4] != values[1]))) << 1;
            uint32_t expected = dma ? SP_STATUS_DMA_BUSY : running ? 0 : SP_HALT;
            uint32_t mask = SP_HALT | SP_BROKE | SP_DMA_FLAGS;
            failed |= (uint32_t)((sample->before.status & mask) != expected ||
                                 (sample->after.status & mask) != expected) << (2 + arm);
            if (dma) {
                failed |= (uint32_t)(sample->before.dram < dram ||
                                     sample->before.dram >= sample->after.dram ||
                                     sample->after.dram >= dram + CPU_DMA_SPAN) << 6;
            } else {
                failed |= (uint32_t)(sample->before.dram != sample->after.dram ||
                                     sample->before.mem != sample->after.mem) << 7;
            }
            bool drained = wait_for_dma();
            bool completed = !running || wait_for_break();
            sample->final = cpu_rsp_cursor();
            if (!drained || !completed) {
                accu_exact(result, failed | (1u << 8), 0);
                return;
            }
            failed |= (uint32_t)(sample->final.pc != PROGRAM_OFFSET + (running ? 4 * CODE_WORDS : 0) ||
                                 (*mi_irq & 1u)) << 8;
            if (dma) {
                failed |= (uint32_t)(sample->final.dram != dram + CPU_DMA_SPAN || sample->final.mem != 0 ||
                                     sp_registers[arm == CPU_RSP_READ ? READ_LEN : WRITE_LEN] !=
                                     ((CPU_DMA_SKIP << 20) | 0xff8u)) << 9;
                failed |= (uint32_t)!check_cpu_rsp_dma(arm, ram) << 10;
            }
        }
    }

    for (unsigned arm = CPU_RSP_RESIDENT; arm < CPU_RSP_ARMS; ++arm) {
        uint32_t biased[CPU_RSP_REPEATS];
        for (unsigned repeat = 0; repeat < CPU_RSP_REPEATS; ++repeat) {
            const struct cpu_rsp_sample *pair = trace->samples[repeat];
            const int32_t delta = (int32_t)pair[arm].count - (int32_t)pair[CPU_RSP_IDLE].count;
            biased[repeat] = 0x100000 + delta;
            if (!accu_timing_in_range(delta, -1, 1))
                failed |= 1u << (10 + arm);
        }
        /* Preserve the USB summary independently of the per-pair verdict. */
        trace->median_delta2[arm] = accu_twice_median(biased, CPU_RSP_REPEATS) - 0x200000;
    }
    cpu_rsp_ready[mixed] = true;
    accu_exact_scored(result, failed, 7u << 11);
}

static void cpu_rsp_compute(struct accu_result *r) { cpu_rsp_timing(r, false); }
static void cpu_rsp_mixed(struct accu_result *r) { cpu_rsp_timing(r, true); }

/* The VI phase is the treatment. Both arms run the same CPU and RSP code
 * during the same incoming IMEM transfer. */
enum {
    BEAM_VI_REGS = 14, BEAM_VI_PERIOD = 526,
    BEAM_VISIBLE = 142, BEAM_BLANK = 522,
    BEAM_RSP_VALUE = 0x625,
    BEAM_BAD_PHASE = 1u << 2, BEAM_BAD_LOAD = 1u << 3,
};
static const uint32_t beam_cpu_value = 0xb58327e1u;
static uint32_t beam_saved_vi[BEAM_VI_REGS], beam_saved_sr;
#define beam_scanout ACCU_SCRATCH_ARRAY(rsp_beam_scanout, uint16_t)
ACCU_SCRATCH_CHECK(rsp_beam_scanout, (320 * 240) * sizeof(uint16_t), 64);
#define beam_load_words ACCU_SCRATCH_ARRAY(rsp_beam_load, uint32_t)
ACCU_SCRATCH_CHECK(rsp_beam_load, (1024) * sizeof(uint32_t), 64);
static struct cpu_rsp_beam_trace beam_traces[4]
    __attribute__((section(".gnu.linkonce.b.accu64_beam_traces")));

extern uint32_t accu_cpu_rsp_uncached(volatile const uint32_t *ram, uint32_t *elapsed,
                                     uint32_t *checksum);

const struct cpu_rsp_beam_trace *accu_cpu_rsp_beam_trace(unsigned id)
{
    if (id < CPU_RSP_VISIBLE_LOADS || id > CPU_RSP_BLANK_DMA)
        return NULL;
    const struct cpu_rsp_beam_trace *trace = &beam_traces[id - CPU_RSP_VISIBLE_LOADS];
    return trace->count ? trace : NULL;
}

static void restore_beam_vi(void)
{
    for (unsigned i = 1; i < BEAM_VI_REGS; ++i)
        if (i != 4)
            vi_control[i] = beam_saved_vi[i];
    *vi_control = beam_saved_vi[0];
    sync_access();
    __asm__ volatile("mtc0 %0,$12; nop; nop; nop" :: "r"(beam_saved_sr) : "memory");
}

static void restore_beam(void)
{
    accu_vi_stop_scanout();
    restore_rsp();
    restore_beam_vi();
}

static unsigned beam_line(void)
{
    return vi_control[4] & 0x3feu;
}

static bool wait_beam_line(unsigned target)
{
    uint32_t start = progress_count();
    while (progress_count() - start < TICKS_FROM_MS(40))
        if (beam_line() == target)
            return true;
    return false;
}

enum {
    BRANCH_PHASE = 192, BRANCH_ITERS = 2048, BRANCH_WORDS = 19, BRANCH_WARM_BYTES = 1024,
    BRANCH_FAST_REPEATS = 2, BRANCH_REPEATS = 4, BRANCH_POLL_GAP = 96, BRANCH_ARMS = 3, BRANCH_CASES = 4,
};
struct branch_sample {
    uint32_t release, lo, hi, beam, status, pc, checksum, dma_seen;
};
static struct branch_sample branch_samples[BRANCH_CASES][BRANCH_REPEATS][BRANCH_ARMS]
    __attribute__((section(".gnu.linkonce.b.accu64_branch_samples")));
static bool branch_ready;
ACCU_SCRATCH_CHECK(rsp_branch_trials, sizeof branch_samples, 8);
/* Preserve the calibrated data-cache indices used by the tight polls. */
_Static_assert((ACCU_SCRATCH_BASE + ACCU_rsp_branch_trials_OFFSET) % 0x2000 == 0x10e8,
               "RSP branch trial data-cache placement");

static inline __attribute__((always_inline)) void stage_branch_program(unsigned kind, unsigned arm)
{
    const bool taken = kind & 1, bne = kind & 2;
    const unsigned input = arm == 2 ? 9 : 8;
    const uint32_t producer = 0x24080001; /* ADDIU r8, zero, 1 */
    const uint32_t code[BRANCH_WORDS] = {
        ACTIVE_ORI(4, 0, BRANCH_ITERS), ACTIVE_ORI(9, 0, 1),
        ACTIVE_ORI(10, 0, !(taken == bne)), ACTIVE_ORI(11, 0, 0),
        ACTIVE_ORI(8, 0, 0), /* Initialize a deliberately different old value. */
        arm == 1 ? producer : 0,
        arm == 1 ? 0 : producer,
        (bne ? 0x14000000u : 0x10000000u) | input << 21 | 10 << 16 | 3,
        0x256b0001,              /* Common branch delay slot. */
        0x10000003, 0x256b0002,  /* Untaken path. */
        0x10000001, 0x256b0004,  /* Taken path. */
        0x2484ffff, 0,           /* Outer loop counter, with its dependency separated. */
        0x1480fff5, ACTIVE_ORI(8, 0, 0), /* BNE to word 5, reset in delay slot. */
        ACTIVE_SW(11, 0, OBSERVATION_OFFSET), 13,
    };
    sp_dmem[OBSERVATION_OFFSET / 4] = 0xffffffff;
    write_program(code, BRANCH_WORDS);
    *sp_pc = PROGRAM_OFFSET;
    sync_access();
}

static void branch_trial(struct branch_sample *t, unsigned kind, unsigned arm, bool spaced)
{
    stage_branch_program(kind, arm);
    if (!wait_beam_line(BRANCH_PHASE - 2) || !wait_beam_line(BRANCH_PHASE))
        return;
    t->beam = vi_control[4];
    uint32_t start = TICKS_READ();
    sp_registers[STATUS] = SP_RELEASE | SP_CLEAR_BROKE | SP_CLEAR_STEP | SP_CLEAR_BREAK_IRQ | SP_ACK_IRQ;
    sync_access();
    t->release = TICKS_READ() - start;

    uint32_t last_running = 0, dma_seen = 0;
    /* Keep the current trial's state in registers during the status polls. */
    do {
        uint32_t before = TICKS_READ() - start;
        uint32_t status = sp_registers[STATUS];
        dma_seen |= status & SP_DMA_FLAGS;
        if (status & SP_HALT) {
            t->hi = TICKS_READ() - start;
            t->status = status;
            t->pc = *sp_pc;
            t->checksum = sp_dmem[OBSERVATION_OFFSET / 4];
            break;
        }
        last_running = before;

        if (spaced)
            while ((uint32_t)(TICKS_READ() - start) - before < BRANCH_POLL_GAP) {}
    } while (last_running < TICKS_FROM_MS(2));
    t->lo = last_running;
    t->dma_seen = dma_seen;
}

enum { BRANCH_VI_CONTROL = 0x13016 };

static void configure_branch_beam(void (*restore_fixture)(void))
{
    static const uint32_t mode[BEAM_VI_REGS] = {
        BRANCH_VI_CONTROL, 0, 320, 1023, 0, 0x03e52239, 0x20d, 0xc15, 0x0c150c15,
        0, 0x002501ff, 0x000e0204, 0x200, 0x400,
    };
    for (unsigned i = 0; i < BEAM_VI_REGS; ++i)
        beam_saved_vi[i] = vi_control[i];
    __asm__ volatile("mfc0 %0,$12" : "=r"(beam_saved_sr));
    accu_on_cleanup(restore_fixture);
    __asm__ volatile("mtc0 %0,$12; nop; nop; nop" :: "r"(beam_saved_sr & ~1u) : "memory");
    *vi_control = 0;

    for (unsigned i = 2; i < BEAM_VI_REGS; ++i)
        if (i != 4)
            vi_control[i] = mode[i];
    vi_control[1] = (uintptr_t)beam_scanout & 0x1fffffff;
    *vi_control = mode[0];
    sync_access();
}

__attribute__((cold)) static void scalar_branch(struct accu_result *result)
{
    __asm__(".globl accu_rsp_branch_warm_bytes\n.set accu_rsp_branch_warm_bytes, %0"
            :: "i"(BRANCH_WARM_BYTES));
    static const unsigned regs[] = {4, 8, 9, 10, 11};
    branch_ready = false;
    if (!claim_rsp(result, &restore.state))
        return;
    save_data(sp_dmem + OBSERVATION_OFFSET / 4, 1);

    if (!save_registers(regs, sizeof regs / sizeof *regs, BRANCH_WORDS)) {
        accu_exact(result, 1, 0);
        return;
    }
    configure_branch_beam(restore_beam);

    struct branch_sample (*const trials)[BRANCH_REPEATS][BRANCH_ARMS] =
        (void *)ACCU_SCRATCH(rsp_branch_trials);
    memset(trials, 0, sizeof branch_samples);
    uint32_t failed = 0;
    for (unsigned k = 0; k < BRANCH_CASES; ++k) {
        const uint32_t center = (k & 1) ? 19976 : 18440;
        for (unsigned rep = 0; rep < BRANCH_REPEATS; ++rep) {
            const bool spaced = rep >= BRANCH_FAST_REPEATS;
            const uint32_t margin = spaced ? 224 : 128, contrast = spaced ? 224 : 96;
            for (unsigned i = 0; i < BRANCH_ARMS; ++i) {
                unsigned arm = (i + rep) % BRANCH_ARMS;
                struct branch_sample *t = &trials[k][rep][arm];
                /* Include the release store, both poll cadences and the return.
                 * The build checks this window covers branch_trial and survives
                 * its caller and the setup/alignment helpers. */
                const uintptr_t code = (uintptr_t)branch_trial & ~(uintptr_t)31;
                for (unsigned offset = 0; offset < BRANCH_WARM_BYTES; offset += 32)
                    __asm__ volatile("cache 0x14,0(%0)" :: "r"(code + offset) : "memory");
                __asm__ volatile("sync" ::: "memory");
                branch_trial(t, k, arm, spaced);
                if (!t->hi || !t->release || t->release > 128 || t->beam != BRANCH_PHASE || t->dma_seen ||
                    (t->status & 0xfu) != (SP_HALT | SP_BROKE) ||
                    t->pc != PROGRAM_OFFSET + BRANCH_WORDS * 4 ||
                    t->checksum != BRANCH_ITERS * ((k & 1) ? 5 : 3))
                    failed |= 1u << (2 * k);
                if (!t->hi)
                    goto scored;
                if ((!accu_timing_at_least(t->lo, center - margin) || !accu_timing_at_most(t->hi, center + margin)))
                    failed |= 2u << (2 * k);
            }
            const struct branch_sample *samples = trials[k][rep];
            for (unsigned arm = 0; arm < 2; ++arm) {
                if ((!accu_timing_at_least(samples[arm].lo + contrast, samples[2].hi) ||
                     !accu_timing_at_most(samples[arm].hi, samples[2].lo + contrast)))
                    failed |= 2u << (2 * k);
            }
        }
    }

    for (unsigned k = 0; k < BRANCH_CASES; k += 2) {
        for (unsigned rep = 0; rep < BRANCH_REPEATS; ++rep) {
            for (unsigned arm = 0; arm < BRANCH_ARMS; ++arm) {
                const struct branch_sample *a = &trials[k][rep][arm];
                const struct branch_sample *b = &trials[k + 1][rep][arm];
                if ((!accu_timing_at_least(b->lo, a->hi + 1280) || !accu_timing_at_most(b->hi, a->lo + 1792)))
                    failed |= 2u << (2 * (k + 1));
            }
        }
    }
scored:
    memcpy(branch_samples, trials, sizeof branch_samples);
    branch_ready = true;

    accu_exact_scored(result, failed, UINT32_C(0xaaaaaaaa));
}

enum {
    FC0_PAIRS = 4, FC0_OFFSET = 0xfc0, FC0_ITERS = 8192,
    /* Two cold NTSC boots put both arms near 30,745 Count. */
    FC0_MIN_COUNT = 30650, FC0_MAX_COUNT = 30850, FC0_MAX_DELTA = 96,
};
static const uint32_t fc0_values[] = {2, 0x01600160};
struct fc0_sample {
    uint32_t release, lo, hi, beam, pending, ack, status, pc;
    uint32_t value, work, payload[2], local, dram;
};
_Static_assert(offsetof(struct fc0_sample, release) == FC0_RELEASE_COUNT &&
               offsetof(struct fc0_sample, lo) == FC0_LAST_CLEAR &&
               offsetof(struct fc0_sample, hi) == FC0_FIRST_SET &&
               offsetof(struct fc0_sample, beam) == FC0_BEAM &&
               offsetof(struct fc0_sample, pending) == FC0_PENDING,
               "FC0 sampler record layout");
_Static_assert(FC0_BEAM_LINE == BRANCH_PHASE &&
               FC0_RELEASE_COMMAND == (SP_RELEASE | SP_CLEAR_BROKE | SP_CLEAR_STEP | SP_SET_BREAK_IRQ | SP_ACK_IRQ),
               "FC0 beam line and release command");
extern const uint32_t accu_fc0_timing[], accu_fc0_timing_end[];
typedef bool (*fc0_sampler)(struct fc0_sample *, const void *, uint32_t, uint32_t);

static struct fc0_sample fc0_samples[FC0_PAIRS][2]
    __attribute__((section(".gnu.linkonce.b.accu64_fc0_samples")));

__attribute__((cold)) static void fc0_scheduler(struct accu_result *result)
{
    static const unsigned regs[] = {4, 5, 6, 7};
    static const uint32_t code[] = {
        /* Read the same eight bytes once. r4 carries both the source
           address and the later FC0 input, at adjacent DMEM words. */
        ACTIVE_ORI(4, 0, DMA_OFFSET), ACTIVE_MTC0(4, MEM_ADDR),
        0x8c040700, ACTIVE_MTC0(4, DRAM_ADDR),
        ACTIVE_ORI(5, 0, 7), ACTIVE_MTC0(5, READ_LEN),
        0x8c040704, 0, ACTIVE_SW(4, 0, FC0_OFFSET),
        ACTIVE_ORI(6, 0, FC0_ITERS), ACTIVE_ORI(7, 0, 0),
        /* r7 is independent of the branch. No instruction reads FC0. */
        0x24c6ffff, 0x24e70003, 0x14c0fffd, 0,
        ACTIVE_SW(7, 0, OBSERVATION_OFFSET + 8), 13,
    };
    const unsigned words = sizeof code / sizeof *code;
    const uint32_t dram = scratch_address();
    const uint32_t poll_limit = TICKS_FROM_MS(4), beam_limit = TICKS_FROM_MS(40);
    void *const sampler_code = ACCU_SCRATCH(grant_release_code);
    const size_t sampler_bytes = (accu_fc0_timing_end - accu_fc0_timing) * sizeof(uint32_t);
    const fc0_sampler sample = (fc0_sampler)sampler_code;
    volatile uint32_t *source = scratch_uncached(dram);
    volatile uint32_t *mailbox = sp_dmem + OBSERVATION_OFFSET / 4;
    volatile uint32_t *payload = sp_dmem + DMA_OFFSET / 4;

    volatile uint32_t *fc0 = sp_dmem + FC0_OFFSET / 4;
    memset(fc0_samples, 0, sizeof fc0_samples);
    if (sampler_bytes > ACCU_grant_release_code_BYTES) {
        accu_exact(result, 1, 0);
        return;
    }
    if (!claim_rsp(result, &restore.state))
        return;
    save_dma_addresses();
    save_data(source, 2);
    save_data(payload, 2);
    save_data(mailbox, 3);
    save_data(fc0, 1);

    if (!save_registers(regs, sizeof regs / sizeof *regs, words)) {
        accu_exact(result, 1, 0);
        return;
    }
    configure_branch_beam(restore_beam);
    source[0] = 0xe71964a3;
    source[1] = 0x9f50bc8a;
    write_program(code, words);
    accu_install_code(sampler_code, accu_fc0_timing, sampler_bytes);

    uint32_t failed = 0;
    for (unsigned pair = 0; pair < FC0_PAIRS; ++pair) {
        for (unsigned slot = 0; slot < 2; ++slot) {
            unsigned arm = (pair + slot) & 1;
            struct fc0_sample *t = &fc0_samples[pair][arm];
            *fc0 = 2;
            mailbox[0] = dram;
            mailbox[1] = fc0_values[arm];
            mailbox[2] = 0;
            payload[0] = 0;
            payload[1] = 0;
            *sp_pc = PROGRAM_OFFSET;
            sync_access();
            if (!sample(t, sampler_code, beam_limit, poll_limit)) {
                accu_exact(result, failed | (1u << 5), 0);
                return;
            }
            t->status = sp_registers[STATUS];
            t->pc = *sp_pc;
            t->value = *fc0;
            t->work = mailbox[2];
            t->payload[0] = payload[0];
            t->payload[1] = payload[1];
            t->local = sp_registers[MEM_ADDR];
            t->dram = sp_registers[DRAM_ADDR];
            sp_registers[STATUS] = SP_ACK_IRQ;
            sync_access();
            t->ack = *mi_irq;
            if (!t->hi || t->lo < t->release || t->beam != BRANCH_PHASE || (t->ack & 1u) ||
                (t->status & (SP_HALT | SP_BROKE | SP_INTR_ON_BREAK | SP_DMA_FLAGS)) !=
                    (SP_HALT | SP_BROKE | SP_INTR_ON_BREAK) ||
                t->pc != PROGRAM_OFFSET + words * 4)
                failed |= 1u << 1;
            if (t->value != fc0_values[arm] || t->work != FC0_ITERS * 3 ||
                t->payload[0] != source[0] || t->payload[1] != source[1] ||
                t->local != DMA_OFFSET + 8 || t->dram != dram + 8)
                failed |= 1u << 2;
            if (!t->hi) {
                accu_exact_scored(result, failed, (1u << 3) | (1u << 4));
                return;
            }
            if ((!accu_timing_at_least(t->lo, FC0_MIN_COUNT) || !accu_timing_at_most(t->hi, FC0_MAX_COUNT)))
                failed |= 1u << 3;
        }

        const struct fc0_sample *a = fc0_samples[pair];
        if ((!accu_timing_at_least((int32_t)(a[1].lo - a[0].hi), -FC0_MAX_DELTA) ||
             !accu_timing_at_most((int32_t)(a[1].hi - a[0].lo), FC0_MAX_DELTA)))
            failed |= 1u << 4;
    }
    accu_exact_scored(result, failed, (1u << 3) | (1u << 4));
}

__attribute__((cold)) static void fc0_emit(struct text_chunk *chunk, rsp_timing_text_line emit)
{
    for (unsigned pair = 0; pair < FC0_PAIRS; ++pair) {
        const struct fc0_sample *a = fc0_samples[pair];
        for (unsigned arm = 0; arm < 2; ++arm) {
            const struct fc0_sample *t = &a[arm];
            if (t->release)
                emit(chunk, "ACCU64/1 SPFC0 %u %u %u %u %u %u %u %02x %02x %03x %03x %08x %u %08x %08x %03x %06x\n",
                     RSP_FC0_ID, pair, arm, t->release, t->lo, t->hi, t->beam, t->pending, t->ack, t->status, t->pc,
                     t->value, t->work, t->payload[0], t->payload[1], t->local, t->dram);
        }

        if (a[0].hi && a[1].hi)
            emit(chunk, "ACCU64/1 SPFC0DELTA %u %u %+d %+d\n", RSP_FC0_ID, pair,
                 (int32_t)(a[1].lo - a[0].hi), (int32_t)(a[1].hi - a[0].lo));
    }
}

enum { PREFIX_IDLE, PREFIX_READ, PREFIX_WRITE, PREFIX_SERIAL, PREFIX_FIFO, PREFIX_ARMS };
enum { PREFIX_NOP, PREFIX_IN, PREFIX_OUT };
enum {
    PREFIX_REPEATS = 4, PREFIX_LOCAL = 0x80, PREFIX_WIDTH = 16, PREFIX_ROWS = 4, PREFIX_SKIP = 16,
    PREFIX_DMEM_STEP = PREFIX_WIDTH * PREFIX_ROWS,
    PREFIX_ROW_STEP = PREFIX_WIDTH + PREFIX_SKIP, PREFIX_RDRAM_STEP = PREFIX_ROW_STEP * PREFIX_ROWS,
    PREFIX_RAM_WORDS = RSP_PREFIX_COUNT * PREFIX_RDRAM_STEP / 4, PREFIX_GUARD_WORDS = 4,
    PREFIX_LENGTH = PREFIX_SKIP << 20 | (PREFIX_ROWS - 1) << 12 | (PREFIX_WIDTH - 1),
    PREFIX_RESIDUAL = PREFIX_SKIP << 20 | 0xff8,
    PREFIX_IP2 = 0x400, PREFIX_MI_ONLY_SP = 0x556,
    PREFIX_SETUP_FAIL = 1, PREFIX_BREAK_FAIL = 2, PREFIX_DRAIN_FAIL = 4,
    PREFIX_CURSOR_FAIL = 8, PREFIX_PAYLOAD_FAIL = 16, PREFIX_WAIT_FAIL = 32,
};

static const uint8_t prefix_directions[PREFIX_ARMS][2] = {
    {PREFIX_NOP, PREFIX_NOP}, {PREFIX_IN, PREFIX_IN}, {PREFIX_OUT, PREFIX_OUT},
    {PREFIX_IN, PREFIX_OUT}, {PREFIX_IN, PREFIX_OUT},
};

struct prefix_trial {
    struct prefix_irq_window irq;
    uint32_t beam, mask, before_cause, status, pc, pending, ack, after_cause;
    uint32_t local, dram, rd_len, wr_len, tally, before_drain, table_end, hashes[2], failed;
};

struct prefix_trace {
    uint32_t source;
    struct prefix_trial trial[PREFIX_REPEATS][PREFIX_ARMS];
};

static struct prefix_trace *prefix_trace
    __attribute__((section(".gnu.linkonce.b.accu64_rsp_prefix_trace")));
#define prefix_ram ACCU_SCRATCH_ARRAY(rsp_prefix_ram, uint32_t)
ACCU_SCRATCH_CHECK(rsp_prefix_ram, (PREFIX_RAM_WORDS + 2 * PREFIX_GUARD_WORDS) * sizeof(uint32_t), 2048);
static uint32_t prefix_saved_mask;

extern const uint32_t accu_rsp_prefix_begin[], accu_rsp_prefix_end[];
extern const uint32_t accu_rsp_prefix_first[], accu_rsp_prefix_second[];
extern const uint32_t accu_rsp_prefix_wait_first[], accu_rsp_prefix_wait_second[];

static inline uint32_t prefix_cause(void)
{
    uint32_t cause;
    __asm__ volatile("mfc0 %0,$13" : "=r"(cause) :: "memory");
    return cause;
}

static void restore_prefix(void)
{
    *mi_mask = 0x555;
    accu_vi_stop_scanout();
    restore_rsp();
    uint32_t commands = 0;
    for (unsigned i = 0; i < 6; ++i)
        commands |= (prefix_saved_mask & (1u << i) ? 2u : 1u) << (2 * i);
    *mi_mask = commands;
    restore_beam_vi();
}

static uint32_t prefix_tag(bool dmem, unsigned word)
{
    return (dmem ? 0xf2e8c401u : 0x71b0e649u) ^ (word * 0x9e3779b1u);
}

static uint32_t prefix_guard(bool dmem, unsigned word)
{
    return (dmem ? 0x42b5ddc7u : 0x56e27b10u) ^ (word * 0x01010501u);
}

/* With a null result, stage both arenas. With a result, compare every
 * word and hash each arena, including the skipped RDRAM gaps. */
static void prefix_payload(volatile uint32_t *ram, uint32_t source, unsigned arm, struct prefix_trial *t)
{
    uint32_t dmem_hash = 2166136261u, ram_hash = 2166136261u;
    unsigned bad = 0;
    for (unsigned i = 0; i < 4096 / 4; ++i) {
        const unsigned byte = i * 4;
        const unsigned word = i - PREFIX_LOCAL / 4;
        const unsigned desc = word / (PREFIX_DMEM_STEP / 4);
        uint32_t expected = prefix_guard(true, i);

        if (desc < RSP_PREFIX_COUNT) {
            const bool incoming = t && prefix_directions[arm][desc & 1] == PREFIX_IN;
            expected = prefix_tag(!incoming, word);
        } else if (byte >= RSP_PREFIX_TABLE && byte < RSP_PREFIX_TABLE + 8 * RSP_PREFIX_COUNT) {
            const unsigned field = (byte - RSP_PREFIX_TABLE) / 4;
            expected = field & 1 ? source + field / 2 * PREFIX_RDRAM_STEP :
                                   PREFIX_LOCAL + field / 2 * PREFIX_DMEM_STEP;
        } else if (byte == RSP_PREFIX_LENGTH) {
            expected = PREFIX_LENGTH;
        } else if (!t && byte >= RSP_PREFIX_RESULT && byte < RSP_PREFIX_RESULT + 12) {
            expected = UINT32_MAX;
        }

        if (!t) {
            sp_dmem[i] = expected;
        } else if (byte < RSP_PREFIX_RESULT || byte >= RSP_PREFIX_RESULT + 12) {
            const uint32_t actual = sp_dmem[i];
            bad |= actual != expected;
            dmem_hash = (dmem_hash ^ actual) * 16777619u;
        }
    }
    for (unsigned i = 0; i < PREFIX_RAM_WORDS + 2 * PREFIX_GUARD_WORDS; ++i) {
        const unsigned word = i - PREFIX_GUARD_WORDS;

        uint32_t expected = prefix_guard(false, i);
        if (word < PREFIX_RAM_WORDS && word % (PREFIX_ROW_STEP / 4) < PREFIX_WIDTH / 4) {
            const unsigned desc = word / (PREFIX_RDRAM_STEP / 4);
            const bool outgoing = t && prefix_directions[arm][desc & 1] == PREFIX_OUT;
            const unsigned packed = word / (PREFIX_ROW_STEP / 4) * (PREFIX_WIDTH / 4) +
                                    word % (PREFIX_ROW_STEP / 4);
            expected = prefix_tag(outgoing, packed);
        }
        if (!t) {
            ram[i] = expected;
        } else {
            const uint32_t actual = ram[i];
            bad |= actual != expected;
            ram_hash = (ram_hash ^ actual) * 16777619u;
        }
    }

    if (t) {
        t->hashes[0] = dmem_hash;
        t->hashes[1] = ram_hash;
        if (bad)
            t->failed |= PREFIX_PAYLOAD_FAIL;
    }
}

static void set_prefix_arm(unsigned arm)
{
    const uint32_t op[] = {0, ACTIVE_MTC0(4, READ_LEN), ACTIVE_MTC0(4, WRITE_LEN)};
    volatile uint32_t *const program = sp_imem + PROGRAM_OFFSET / 4;
    program[accu_rsp_prefix_first - accu_rsp_prefix_begin] = op[prefix_directions[arm][0]];
    program[accu_rsp_prefix_second - accu_rsp_prefix_begin] = op[prefix_directions[arm][1]];
    const uint32_t wait = arm == PREFIX_FIFO ? ACTIVE_MFC0(5, DMA_FULL) : ACTIVE_MFC0(5, SP_DMA_BUSY_REG);
    program[accu_rsp_prefix_wait_first - accu_rsp_prefix_begin] = wait;
    program[accu_rsp_prefix_wait_second - accu_rsp_prefix_begin] = wait;
    *sp_pc = PROGRAM_OFFSET;
    sync_access();
}

static bool measure_prefix(struct prefix_trial *t, volatile uint32_t *ram,
                           uint32_t source, unsigned arm, unsigned words)
{
    prefix_payload(ram, source, arm, NULL);
    set_prefix_arm(arm);
    if (!wait_beam_line(BRANCH_PHASE - 2) || !wait_beam_line(BRANCH_PHASE)) {
        t->failed = PREFIX_SETUP_FAIL;
        return false;
    }
    t->beam = vi_control[4];
    t->mask = *mi_mask;
    t->before_cause = prefix_cause();

    if (t->mask != 1 || (t->before_cause & PREFIX_IP2)) {
        t->failed = PREFIX_SETUP_FAIL;
        return false;
    }
    accu_rsp_prefix_cause(&t->irq, TICKS_FROM_MS(4));
    t->pending = *mi_irq;
    t->status = sp_registers[STATUS];
    t->pc = *sp_pc;
    t->local = sp_registers[MEM_ADDR];
    t->dram = sp_registers[DRAM_ADDR];
    t->rd_len = sp_registers[READ_LEN];
    t->wr_len = sp_registers[WRITE_LEN];
    sp_registers[STATUS] = SP_ACK_IRQ;
    sync_access();
    t->ack = *mi_irq;
    t->after_cause = prefix_cause();

    if (!t->irq.hi || !(t->irq.cause & PREFIX_IP2) || !(t->pending & 1u) ||
        (t->ack & 1u) || (t->after_cause & PREFIX_IP2) ||
        (t->status & (SP_HALT | SP_BROKE | SP_STEP | SP_INTR_ON_BREAK)) !=
            (SP_HALT | SP_BROKE | SP_INTR_ON_BREAK) ||
        t->pc != PROGRAM_OFFSET + words * 4)
        t->failed |= PREFIX_BREAK_FAIL;
    if (t->status & SP_DMA_FLAGS)
        t->failed |= PREFIX_DRAIN_FAIL;
    if (!t->irq.hi || !(t->status & SP_HALT) || (t->status & SP_DMA_FLAGS))
        return false;
    t->tally = sp_dmem[RSP_PREFIX_RESULT / 4];
    t->table_end = sp_dmem[RSP_PREFIX_RESULT / 4 + 1];
    t->before_drain = sp_dmem[RSP_PREFIX_RESULT / 4 + 2];

    if (t->table_end != RSP_PREFIX_TABLE + 8 * RSP_PREFIX_COUNT)
        t->failed |= PREFIX_PAYLOAD_FAIL;
    if (arm != PREFIX_IDLE &&
        (t->local != PREFIX_LOCAL + RSP_PREFIX_COUNT * PREFIX_DMEM_STEP ||
         t->dram != source + RSP_PREFIX_COUNT * PREFIX_RDRAM_STEP - PREFIX_SKIP ||
         t->rd_len != PREFIX_RESIDUAL || t->wr_len != PREFIX_RESIDUAL))
        t->failed |= PREFIX_CURSOR_FAIL;
    const uint32_t full = t->tally >> 24, wait = t->before_drain & 0x00ffffff;
    if (full > RSP_PREFIX_COUNT / 2 || full != t->before_drain >> 24 || t->tally < t->before_drain ||
        (arm == PREFIX_FIFO ? (!full || !wait) : full != 0) || (arm == PREFIX_IDLE && t->tally))
        t->failed |= PREFIX_WAIT_FAIL;
    prefix_payload(ram, source, arm, t);
    return true;
}

__attribute__((cold)) static void rsp_dma_prefix(struct accu_result *result)
{
    const unsigned words = accu_rsp_prefix_end - accu_rsp_prefix_begin;
    const unsigned regs[] = {1, 2, 3, 4, 5, 6, 7};
    static __typeof__(*prefix_trace) layout ACCU_TRACE_LAYOUT;
    prefix_trace = accu_trace_work(&layout, sizeof layout);
    memset(prefix_trace, 0, sizeof *prefix_trace);
    prefix_saved_mask = *mi_mask;
    if (!claim_rsp(result, &restore.state))
        return;
    save_dma_addresses();

    for (unsigned i = 0; i < 4096 / 4; ++i)
        saved_dma_bank[i] = sp_dmem[i];
    restore.dma_bank = sp_dmem;
    if (words > PROGRAM_WORDS || !save_registers(regs, sizeof regs / sizeof *regs, words)) {
        accu_exact(result, PREFIX_SETUP_FAIL, 0);
        return;
    }
    for (unsigned i = 0; i < sizeof regs / sizeof *regs; ++i)
        restore.dma_register[i] = sp_dmem[SAVED_REGISTER_OFFSET / 4 + i];
    configure_branch_beam(restore_prefix);
    *mi_mask = PREFIX_MI_ONLY_SP;

    const uint32_t base = (uintptr_t)prefix_ram & 0x007fffffu;
    volatile uint32_t *const ram = scratch_uncached(base);
    const uint32_t source = base + PREFIX_GUARD_WORDS * 4;
    prefix_trace->source = source;
    write_program(accu_rsp_prefix_begin, words);
    uint32_t failed = 0;
    for (unsigned repeat = 0; repeat < PREFIX_REPEATS; ++repeat) {
        for (unsigned i = 0; i < PREFIX_ARMS; ++i) {
            const unsigned arm = (i + repeat) % PREFIX_ARMS;
            struct prefix_trial *const t = &prefix_trace->trial[repeat][arm];
            const bool complete = measure_prefix(t, ram, source, arm, words);
            failed |= t->failed;
            if (!complete)
                goto done;
        }
    }
done:
    data_cache_hit_writeback(prefix_trace, sizeof *prefix_trace);

    data_cache_hit_writeback(&prefix_trace, sizeof prefix_trace);
    accu_exact(result, failed, 0);
}

__attribute__((cold)) static void emit_prefix(struct text_chunk *chunk, rsp_timing_text_line emit)
{
    if (!prefix_trace || !prefix_trace->source)
        return;
    for (unsigned repeat = 0; repeat < PREFIX_REPEATS; ++repeat) {
        const struct prefix_trial *const row = prefix_trace->trial[repeat];
        for (unsigned arm = 0; arm < PREFIX_ARMS; ++arm) {
            const struct prefix_trial *const t = &row[arm];
            if (!t->irq.release && !t->failed)
                continue;
            emit(chunk, "ACCU64/1 SPPREFIX %u %u %u %u %u %u %u %02x %08x %08x %02x %02x %08x %03x %03x %02x\n",
                 RSP_DMA_PREFIX_ID, repeat, arm, t->beam, t->irq.release, t->irq.lo, t->irq.hi, t->mask,
                 t->before_cause, t->irq.cause, t->pending, t->ack, t->after_cause, t->status, t->pc, t->failed);
            emit(chunk, "ACCU64/1 SPPREFIXDATA %u %u %u %06x %04x %06x %08x %08x %08x %08x %04x %08x %08x\n",
                 RSP_DMA_PREFIX_ID, repeat, arm, prefix_trace->source, t->local, t->dram, t->rd_len,
                 t->wr_len, t->tally, t->before_drain, t->table_end, t->hashes[0], t->hashes[1]);
            if (arm && t->irq.hi && row[0].irq.hi)
                emit(chunk, "ACCU64/1 SPPREFIXDELTA %u %u %u %+d %+d\n",
                     RSP_DMA_PREFIX_ID, repeat, arm,
                     (int32_t)t->irq.lo - (int32_t)row[0].irq.hi, (int32_t)t->irq.hi - (int32_t)row[0].irq.lo);
        }
    }
}

static void emit_dma_seam(struct text_chunk *chunk, rsp_timing_text_line emit);
static void emit_dma_row(struct text_chunk *chunk, rsp_timing_text_line emit);
static void emit_release_phase(struct text_chunk *, rsp_timing_text_line);
static void emit_release_length(struct text_chunk *, rsp_timing_text_line);

__attribute__((cold)) void accu_rsp_timing_emit(unsigned id, struct text_chunk *chunk, rsp_timing_text_line emit)
{
    if (id == RSP_RELEASE_LENGTH_ID) {
        emit_release_length(chunk, emit);
        return;
    }
    if (id == RSP_RELEASE_PHASE_ID) {
        emit_release_phase(chunk, emit);
        return;
    }

    if (id == RSP_DMA_SEAM_ID) {
        emit_dma_seam(chunk, emit);
        return;
    }
    if (id == RSP_DMA_ROW_ID) {
        emit_dma_row(chunk, emit);
        return;
    }
    if (id == RSP_DMA_PREFIX_ID) {
        emit_prefix(chunk, emit);
        return;
    }

    if (id == RSP_FC0_ID) {
        fc0_emit(chunk, emit);
        return;
    }
    if (id != RSP_SCALAR_BRANCH_ID || !branch_ready)
        return;
    for (unsigned k = 0; k < BRANCH_CASES; ++k) {
        for (unsigned rep = 0; rep < BRANCH_REPEATS; ++rep) {
            const struct branch_sample *a = branch_samples[k][rep];
            for (unsigned i = 0; i < BRANCH_ARMS; ++i) {
                const struct branch_sample *s = &a[i];
                if (!s->release)
                    continue;
                emit(chunk, "ACCU64/1 SPBRANCH %u %u %u %u %u %u %u %u %03x %03x %u %x\n",
                     id,k,rep,i,s->release,s->lo,s->hi,s->beam,s->status,s->pc,s->checksum,s->dma_seen);
            }
            if (a[0].hi && a[1].hi && a[2].hi)
                emit(chunk, "ACCU64/1 SPBRANCHDELTA %u %u %u %+d %+d %+d %+d\n", id,k,rep,
                     (int32_t)(a[0].lo - a[2].hi), (int32_t)(a[0].hi - a[2].lo),
                     (int32_t)(a[1].lo - a[2].hi), (int32_t)(a[1].hi - a[2].lo));
            if (k & 1) {
                const struct branch_sample *u = branch_samples[k - 1][rep];
                for (unsigned arm = 0; arm < BRANCH_ARMS; ++arm)
                    if (u[arm].hi && a[arm].hi)
                        emit(chunk, "ACCU64/1 SPBRANCHTAKEN %u %u %u %u %+d %+d\n",
                             id, k, rep, arm, (int32_t)(a[arm].lo - u[arm].hi),
                             (int32_t)(a[arm].hi - u[arm].lo));
            }
        }
    }
}

static struct cpu_rsp_beam_edge sample_beam_edge(void)
{
    struct cpu_rsp_beam_edge edge;
    edge.count = progress_count();
    edge.vi = vi_control[4];
    edge.status = sp_registers[STATUS];
    edge.mem = sp_registers[MEM_ADDR];
    edge.dram = sp_registers[DRAM_ADDR];
    return edge;
}

/* The Jumper Pak fixture keeps the sustained-DMA Count window and
 * the original scanout and CPU read addresses. */
enum {
    BEAM_COMPACT_ROWS = 40,
    BEAM_COMPACT_SPAN = (BEAM_COMPACT_ROWS - 1) * PROGRESS_STRIDE + PROGRESS_WIDTH,
    BEAM_FULL_LOAD = ((ACCU_SCRATCH_BASE & 0x1fffffffu) + ACCU_rsp_beam_load_OFFSET) + ACCU_EXPANSION_BASE,
    BEAM_FULL_SCANOUT = ((ACCU_SCRATCH_BASE & 0x1fffffffu) + ACCU_beam_counter_scanout_OFFSET) + ACCU_EXPANSION_BASE,
    BEAM_FULL_SOURCE = BBS_SOURCE,
};
#define beam_counter_source ACCU_SCRATCH_ARRAY(beam_counter_source, uint32_t)
#define beam_counter_scanout ACCU_SCRATCH_ARRAY(beam_counter_scanout, uint16_t)
ACCU_SCRATCH_CHECK(beam_counter_source, BEAM_COMPACT_SPAN, 2048);
ACCU_SCRATCH_CHECK(beam_counter_scanout, sizeof beam_scanout, 64);
_Static_assert(BEAM_FULL_LOAD >= ACCU_EXPANSION_BASE &&
               BEAM_FULL_LOAD + sizeof beam_load_words <= BEAM_FULL_SCANOUT &&
               BEAM_FULL_SCANOUT + sizeof beam_counter_scanout <= BEAM_FULL_SOURCE &&
               BEAM_FULL_SOURCE + PROGRESS_SPAN <= ACCU_EXPANSION_FIXTURE_END,
               "The full beam fixture stays in reserved Expansion Pak RAM");

static int32_t beam_dma_position(uint32_t cursor, uint32_t source, unsigned span)
{
    if (cursor < source || cursor >= source + span || (cursor & 7))
        return -1;
    uint32_t offset = cursor - source;
    uint32_t row = offset / PROGRESS_STRIDE, parcel = offset % PROGRESS_STRIDE;
    return parcel <= PROGRESS_WIDTH ? (int32_t)(row * PROGRESS_WIDTH + parcel) : -1;
}

static void cpu_rsp_beam(struct accu_result *result, unsigned id)
{
    static const uint32_t mode[BEAM_VI_REGS] = {
        0x13016, 0, 320, 1023, 0, 0x03e52239, 0x20d, 0xc15, 0x0c150c15,
        0x006c02ec, 0x002501ff, 0x000e0204, 0x200, 0x400,
    };
    static const uint32_t program[] = {0x34080000u | BEAM_RSP_VALUE, 0xac080000};
    const uint32_t last_first = 0x24080000u | BEAM_RSP_VALUE; /* Same result via ADDIU. */
    uint8_t *const full = accu_expansion_workspace(BEAM_FULL_LOAD, BEAM_FULL_SOURCE - BEAM_FULL_LOAD + PROGRESS_SPAN);
    uint32_t *const load = full ? (uint32_t *)full : beam_load_words;
    uint16_t *const scanout = full ? (uint16_t *)(full + (BEAM_FULL_SCANOUT - BEAM_FULL_LOAD)) : beam_counter_scanout;
    uint32_t *const dma_source = full ? (uint32_t *)(full + (BEAM_FULL_SOURCE - BEAM_FULL_LOAD)) : beam_counter_source;
    const unsigned rows = full ? PROGRESS_ROWS : BEAM_COMPACT_ROWS;
    const unsigned span = (rows - 1) * PROGRESS_STRIDE + PROGRESS_WIDTH;
    const uint32_t descriptor = (PROGRESS_SKIP << 20) | ((rows - 1) << 12) |
                                (PROGRESS_WIDTH - 1);
    const bool blank = (id - CPU_RSP_VISIBLE_LOADS) & 1;

    const bool dma_metric = id >= CPU_RSP_VISIBLE_DMA;
    const struct cpu_rsp_beam_bounds bounds =
        accu_cpu_rsp_beam_bounds(id, get_tv_type() == TV_PAL);
    const unsigned line = blank ? BEAM_BLANK : BEAM_VISIBLE;
    struct cpu_rsp_beam_trace *trace = &beam_traces[id - CPU_RSP_VISIBLE_LOADS];
    *trace = (struct cpu_rsp_beam_trace){.line = line};
    if (!claim_rsp(result, &restore.state))
        return;

    for (unsigned i = 0; i < BEAM_VI_REGS; ++i)
        beam_saved_vi[i] = vi_control[i];
    __asm__ volatile("mfc0 %0,$12" : "=r"(beam_saved_sr));
    accu_on_cleanup(restore_beam);
    __asm__ volatile("mtc0 %0,$12; nop; nop; nop" :: "r"(beam_saved_sr & ~1u) : "memory");
    *vi_control = 0;
    save_dma_addresses();
    save_data(sp_dmem, 1);
    for (unsigned i = 0; i < PROGRESS_WIDTH / 4; ++i)
        saved_dma_bank[i] = sp_imem[i];
    restore.dma_bank = sp_imem;

    const unsigned reg = 8;
    if (!save_registers(&reg, 1, 2)) {
        accu_exact(result, 1, 0);
        return;
    }

    const uint32_t source = (uintptr_t)dma_source & 0x007fffffu;
    trace->source = source;
    volatile uint32_t *const ram = UncachedAddr(dma_source);
    data_cache_hit_writeback_invalidate(dma_source, span);
    for (unsigned row = 0; row < rows; ++row) {
        volatile uint32_t *dst = ram + row * PROGRESS_STRIDE / 4;
        for (unsigned i = 0; i < PROGRESS_WIDTH / 4; ++i)
            dst[i] = program[i & 1];
        if (row == rows - 1)
            dst[0] = last_first;
    }

    for (unsigned i = 0; i < 1024; ++i)
        load[i] = beam_cpu_value;
    data_cache_hit_writeback_invalidate(load, sizeof beam_load_words);
    memset(scanout, 0, sizeof beam_counter_scanout);
    data_cache_hit_writeback(scanout, sizeof beam_counter_scanout);
    for (unsigned i = 2; i < BEAM_VI_REGS; ++i)
        if (i != 4)
            vi_control[i] = mode[i];
    vi_control[1] = (uintptr_t)scanout & 0x007fffffu;

    if (!accu_vi_start_scanout(mode[0], mode[9], mode[10])) {
        accu_exact(result, 2, 0);
        return;
    }

    uint32_t failed = 0, values[CPU_RSP_BEAM_REPEATS];
    for (unsigned n = 0; n < CPU_RSP_BEAM_REPEATS; ++n) {
        struct cpu_rsp_beam_sample *sample = &trace->samples[n];
        for (unsigned i = 0; i < PROGRESS_WIDTH / 4; ++i)
            sp_imem[i] = program[i & 1];
        sp_dmem[0] = 0;
        *sp_pc = 0;
        sp_registers[MEM_ADDR] = 0x1000;
        sp_registers[DRAM_ADDR] = source;
        sync_access();

        if (!wait_beam_line(line - 2) || !wait_beam_line(line)) {
            accu_exact(result, 2, 0);
            return;
        }

        sp_registers[STATUS] = SP_RELEASE | SP_CLEAR_BROKE | SP_CLEAR_STEP | SP_CLEAR_BREAK_IRQ;
        sp_registers[READ_LEN] = descriptor;
        sync_access();
        sample->before = sample_beam_edge();
        sample->loads = accu_cpu_rsp_uncached(UncachedAddr(load),
                                             &sample->elapsed, &sample->checksum);
        sample->after = sample_beam_edge();
        sp_registers[STATUS] = SP_STOP;
        bool drained = wait_for_dma();
        sample->final_mem = sp_registers[MEM_ADDR];
        sample->final_dram = sp_registers[DRAM_ADDR];
        trace->count = n + 1;

        unsigned first = sample->before.vi & 0x3feu, last = sample->after.vi & 0x3feu;
        unsigned advance = (last + BEAM_VI_PERIOD - first) % BEAM_VI_PERIOD;
        if (first != line || advance < 4 || advance > 12 || (blank ? last > 36 : last > 510))
            sample->failed |= BEAM_BAD_PHASE;
        if (sample->elapsed < CPU_RSP_BEAM_BUDGET ||
            sample->elapsed >= CPU_RSP_BEAM_BUDGET + 300 ||
            !sample->loads || sample->checksum != (sample->loads & 1 ? beam_cpu_value : 0))
            sample->failed |= BEAM_BAD_LOAD;
        const uint32_t mask = SP_HALT | SP_BROKE | SP_DMA_FLAGS;

        int32_t start = beam_dma_position(sample->before.dram, source, span);
        int32_t end = beam_dma_position(sample->after.dram, source, span);
        bool active = (sample->before.status & mask) == SP_STATUS_DMA_BUSY &&
                      (sample->after.status & mask) == SP_STATUS_DMA_BUSY;
        sample->bytes = active && start >= 0 && end > start ? end - start : -1;
        if (sample->bytes < 0)
            sample->failed |= 1u << 4;
        if (!drained || (sp_registers[STATUS] & mask) != SP_HALT)
            sample->failed |= 1u << 5;

        if (sample->final_mem != 0x1000 || sample->final_dram != source + span)
            sample->failed |= 1u << 6;
        if (drained) {
            for (unsigned i = 0; i < PROGRESS_WIDTH / 4; ++i)
                if (sp_imem[i] != (i ? program[i & 1] : last_first))
                    sample->failed |= 1u << 7;
            if (sp_dmem[0] != BEAM_RSP_VALUE)
                sample->failed |= 1u << 8;
        }
        failed |= sample->failed;
        values[n] = dma_metric ? sample->bytes : sample->loads;

        if (!drained)
            break;
    }
    const uint32_t controls = dma_metric ? ~0u : BEAM_BAD_PHASE | BEAM_BAD_LOAD;
    if (trace->count != CPU_RSP_BEAM_REPEATS || (failed & controls))
        accu_exact(result, failed, 0);
    else
        for (unsigned n = 0; n < CPU_RSP_BEAM_REPEATS; ++n)
            accu_timing_check(result, 2 * values[n], bounds.lower, bounds.upper);
}

#define BEAM_CASE(name, id) \
    static void name(struct accu_result *r) { cpu_rsp_beam(r, id); }
BEAM_CASE(beam_visible_loads, CPU_RSP_VISIBLE_LOADS)
BEAM_CASE(beam_blank_loads, CPU_RSP_BLANK_LOADS)
BEAM_CASE(beam_visible_dma, CPU_RSP_VISIBLE_DMA)
BEAM_CASE(beam_blank_dma, CPU_RSP_BLANK_DMA)
#undef BEAM_CASE

enum {
    OVERLAP_SECOND_OFFSET = 4096,
    OVERLAP_FIRST_STRIDE = OVERLAP_FIRST_WIDTH + OVERLAP_FIRST_SKIP,
    OVERLAP_SECOND_STRIDE = OVERLAP_SECOND_WIDTH + OVERLAP_SECOND_SKIP,
    OVERLAP_FIRST_SPAN = (OVERLAP_FIRST_ROWS - 1) * OVERLAP_FIRST_STRIDE + OVERLAP_FIRST_WIDTH,
    OVERLAP_SECOND_SPAN = (OVERLAP_SECOND_ROWS - 1) * OVERLAP_SECOND_STRIDE + OVERLAP_SECOND_WIDTH,
    OVERLAP_CODE_WORDS = 29,
};

bool accu_overlap_sp_claim(struct accu_result *r)
{
    return claim_rsp(r, &restore.state);
}

bool accu_overlap_sp_prepare(struct overlap_sp_geometry *g, bool normal)
{
    _Static_assert(OVERLAP_TAG_BYTES / 4 + 1 <= DATA_WORDS &&
                   OVERLAP_SECOND_OFFSET + OVERLAP_FIRST_SPAN <= sizeof progress_source &&
                   OVERLAP_SECOND_SPAN <= OVERLAP_SECOND_OFFSET &&
                   (int)OVERLAP_CODE_WORDS <= PROGRAM_WORDS, "Overlap uses existing SP scratch");
    const uint32_t second = (uintptr_t)progress_source & 0x007fffffu;
    const uint32_t first = second + OVERLAP_SECOND_OFFSET;
    const uint32_t desc1 = (OVERLAP_FIRST_SKIP << 20) | ((OVERLAP_FIRST_ROWS - 1) << 12) |
                           (OVERLAP_FIRST_WIDTH - 1);

    const uint32_t strided = (OVERLAP_SECOND_SKIP << 20) | ((OVERLAP_SECOND_ROWS - 1) << 12) |
                             (OVERLAP_SECOND_WIDTH - 1);
    const uint32_t desc2 = normal ? OVERLAP_TAG_BYTES - 1 : strided;
    const uint32_t code[OVERLAP_CODE_WORDS] = {
        /* Give the earlier RDP list a chance to drain while SI is active. */
        ACTIVE_ORI(8, 0, 4096), 0x2508ffffu, 0x1500fffeu, 0,
        ACTIVE_MTC0(0, MEM_ADDR),
        0x3c090000u | (first >> 16), ACTIVE_ORI(9, 9, first & 0xffffu), ACTIVE_MTC0(9, DRAM_ADDR),
        0x3c080000u | (desc1 >> 16), ACTIVE_ORI(8, 8, desc1 & 0xffffu), ACTIVE_MTC0(8, READ_LEN),
        ACTIVE_MFC0(8, SP_DMA_BUSY_REG), 0x1500fffeu, 0, /* Wait for the first descriptor to drain. */
        ACTIVE_ORI(8, 0, normal ? 1 : 256), 0x2508ffffu, 0x1500fffeu, 0,
        0x2529f000u, ACTIVE_MTC0(9, DRAM_ADDR),
        ACTIVE_ORI(9, 0, normal ? OVERLAP_TAG_DEST : OVERLAP_SECOND_DEST), ACTIVE_MTC0(9, MEM_ADDR),
        0x3c080000u | (desc2 >> 16), ACTIVE_ORI(8, 8, desc2 & 0xffffu), ACTIVE_MTC0(8, READ_LEN),
        ACTIVE_MFC0(8, SP_DMA_BUSY_REG), 0x1500fffeu,
        normal ? ACTIVE_ORI(8, 0, SP_WSTATUS_SET_SIG1 | SP_WSTATUS_SET_SIG2 | SP_SET_IRQ | SP_STOP) : 0,
        normal ? ACTIVE_MTC0(8, STATUS) : 13,
    };
    const unsigned registers[] = {8, 9};
    save_dma_addresses();

    for (unsigned i = 0; i < 1024; ++i)
        saved_dma_bank[i] = sp_dmem[i];
    restore.dma_bank = sp_dmem;
    if (!save_registers(registers, 2, OVERLAP_CODE_WORDS))
        return false;
    for (unsigned i = 0; i < 2; ++i)
        restore.dma_register[i] = sp_dmem[SAVED_REGISTER_OFFSET / 4 + i];
    if (normal) {
        volatile uint32_t *next = sp_imem + PROGRAM_OFFSET / 4 + OVERLAP_CODE_WORDS;
        save_data(next, 1);
        save_data(sp_imem + (OVERLAP_TAG_DEST & 0xfff) / 4, OVERLAP_TAG_BYTES / 4);
        *next = 0; /* Pad the normal HALT with a NOP. */
    }
    write_program(code, OVERLAP_CODE_WORDS);

    uint32_t *ram = progress_source;
    if (normal) {
        for (unsigned i = 0; i < OVERLAP_TAG_BYTES / 4; ++i)
            ram[i] = stride_tag(0xf000u + i);
    } else {
        for (unsigned row = 0; row < OVERLAP_SECOND_ROWS; ++row)
            for (unsigned i = 0; i < OVERLAP_SECOND_WIDTH / 4; ++i)
                ram[row * OVERLAP_SECOND_STRIDE / 4 + i] = stride_tag(0xf000u + row * OVERLAP_SECOND_WIDTH / 4 + i);
    }
    ram += OVERLAP_SECOND_OFFSET / 4;

    for (unsigned row = 0; row < OVERLAP_FIRST_ROWS; ++row)
        for (unsigned i = 0; i < OVERLAP_FIRST_WIDTH / 4; ++i)
            ram[row * OVERLAP_FIRST_STRIDE / 4 + i] = stride_tag(row * OVERLAP_FIRST_WIDTH / 4 + i);
    data_cache_hit_writeback(progress_source, OVERLAP_SECOND_OFFSET + OVERLAP_FIRST_SPAN);
    *g = (struct overlap_sp_geometry){first, first + OVERLAP_FIRST_SPAN, second,
                                      second + (normal ? OVERLAP_TAG_BYTES : OVERLAP_SECOND_SPAN), PROGRAM_OFFSET,
                                      PROGRAM_OFFSET + sizeof code + (normal ? 4 : 0)};
    return true;
}

void accu_overlap_sp_reset(bool normal)
{
    for (unsigned i = 0; i < 1024; ++i)
        sp_dmem[i] = progress_guard;
    if (normal)
        for (unsigned i = 0; i < OVERLAP_TAG_BYTES / 4; ++i)
            sp_imem[(OVERLAP_TAG_DEST & 0xfff) / 4 + i] = progress_guard;
    *sp_pc = PROGRAM_OFFSET;
    sync_access();
}

void accu_overlap_sp_delay(unsigned loops)
{
    sp_imem[PROGRAM_OFFSET / 4] = ACTIVE_ORI(8, 0, loops);
    sync_access();
}

void accu_overlap_sp_launch(bool normal)
{
    sp_registers[STATUS] = SP_RELEASE | SP_CLEAR_BROKE | SP_ACK_IRQ | SP_CLEAR_STEP |
                           (normal ? SP_CLEAR_BREAK_IRQ : SP_SET_BREAK_IRQ) |
                           SP_WSTATUS_CLEAR_SIG1 | SP_WSTATUS_CLEAR_SIG2;
    sync_access();
}

bool accu_overlap_sp_payload(uint32_t *tags)
{
    const unsigned start = OVERLAP_SECOND_DEST / 4;
    const unsigned words = OVERLAP_SECOND_ROWS * OVERLAP_SECOND_WIDTH / 4;
    bool valid = true;
    if (tags) {
        volatile const uint32_t *local = sp_imem + (OVERLAP_TAG_DEST & 0xfff) / 4;
        tags[0] = sp_dmem[0];
        tags[1] = sp_dmem[1023];
        tags[2] = local[0];
        tags[3] = local[OVERLAP_TAG_BYTES / 4 - 1];

        for (unsigned i = 0; i < OVERLAP_TAG_BYTES / 4; ++i)
            valid &= local[i] == stride_tag(0xf000u + i);
    }
    for (unsigned i = 0; i < 1024; ++i) {
        uint32_t expected = !tags && i >= start && i < start + words ? stride_tag(0xf000u + i - start) :
                            stride_tag((OVERLAP_FIRST_ROWS - 1) * OVERLAP_FIRST_WIDTH / 4 + i);
        valid &= sp_dmem[i] == expected;
    }
    return valid;
}

void accu_overlap_sp_restore(void)
{
    restore_rsp();
}

bool accu_sp_resume_prepare(void)
{
    const unsigned registers[] = {8};
    const uint32_t code[] = {
        ACTIVE_ORI(8, 0, SP_WSTATUS_SET_SIG2 | SP_SET_IRQ | SP_STOP),
        ACTIVE_MTC0(8, STATUS),
        0,
    };
    if (!save_registers(registers, 1, sizeof code / sizeof *code))
        return false;
    write_program(code, sizeof code / sizeof *code);
    accu_sp_resume_park();
    return true;
}

void accu_sp_resume_park(void)
{
    sp_registers[STATUS] = SP_STOP | SP_CLEAR_BROKE | SP_ACK_IRQ |
                           SP_CLEAR_BREAK_IRQ | SP_CLEAR_STEP | SP_WSTATUS_CLEAR_SIG2;
    *sp_pc = PROGRAM_OFFSET;
    sync_access();
}

__attribute__((cold)) uint32_t accu_prior_dp_rsp_prepare(void)
{
    const unsigned registers[] = {8, 9};
    const uint32_t code[] = {
        ACTIVE_ORI(8, 0, PRIOR_SP_ITERATIONS), ACTIVE_ORI(9, 0, 0),
        0x2508ffffu, 0x1500fffeu, 0x25290007u, /* Decrement, taken loop, add 7 in delay slot. */
        ACTIVE_SW(9, 0, OBSERVATION_OFFSET), 13,
    };
    if (!save_registers(registers, 2, sizeof code / sizeof *code))
        return 0;
    save_data(sp_dmem + OBSERVATION_OFFSET / 4, 1);
    write_program(code, sizeof code / sizeof *code);
    return PROGRAM_OFFSET + sizeof code;
}

void accu_prior_dp_rsp_reset(void)
{
    sp_registers[STATUS] = SP_STOP | SP_CLEAR_BROKE | SP_ACK_IRQ;
    sp_dmem[OBSERVATION_OFFSET / 4] = UINT32_MAX;
    *sp_pc = PROGRAM_OFFSET;
    sync_access();
}

uint32_t accu_prior_dp_rsp_work(void)
{
    return sp_dmem[OBSERVATION_OFFSET / 4];
}

bool accu_vi_rollover_rsp_prepare(uint32_t iterations)
{
    const unsigned registers[] = {8};
    const uint32_t code[] = {
        0x3c080000u | (iterations >> 16), ACTIVE_ORI(8, 8, iterations & 0xffffu),
        0x2508ffffu, 0x1500fffeu, /* Decrement and branch back to the decrement. */
        ACTIVE_SW(8, 0, OBSERVATION_OFFSET), 13,
    };
    if (!save_registers(registers, 1, sizeof code / sizeof *code))
        return false;
    save_data(sp_dmem + OBSERVATION_OFFSET / 4, 1);
    write_program(code, sizeof code / sizeof *code);
    return true;
}

void accu_vi_rollover_rsp_run(bool active)
{
    accu_prior_dp_rsp_reset();
    if (active) {
        sp_registers[STATUS] = SP_RELEASE | SP_CLEAR_BROKE | SP_CLEAR_STEP | SP_CLEAR_BREAK_IRQ;
        sync_access();
    }
}

enum { GFX_OFFER_TABLE = OBSERVATION_OFFSET + 8 };

__attribute__((cold, noinline)) static bool install_graphics_yield(const uint32_t *graphics,
                                                                  unsigned words, bool paced)
{
    const unsigned regs[] = {4, 6, 7, 8, 9, 10};
    /* Audio uses only r7. The resumed graphics segment resets it. */
    const uint32_t audio[] = {ACTIVE_ORI(7, 0, 1024), 0x24e7ffff, 0x14e0fffe, 0, 13, 0};
    if (!save_registers(regs, sizeof regs / sizeof *regs, words))
        return false;
    save_data(sp_dmem + OBSERVATION_OFFSET / 4, 1);
    if (paced)
        save_data(sp_dmem + GFX_OFFER_TABLE / 4, 2 * RSP_GFX_SEGMENTS);
    save_data(sp_imem + RSP_AUDIO_ENTRY / 4, sizeof audio / sizeof *audio);
    write_program(graphics, words);
    for (unsigned i = 0; i < sizeof audio / sizeof *audio; ++i)
        sp_imem[RSP_AUDIO_ENTRY / 4 + i] = audio[i];
    sync_access();
    return true;
}

__attribute__((cold)) bool accu_rsp_yield_prepare(uint32_t start, uint32_t end)
{
    enum { GRAPHICS_WORDS = 28 };
    const uint32_t graphics[GRAPHICS_WORDS] = {
        ACTIVE_ORI(4, 0, RSP_GFX_SEGMENTS), ACTIVE_ORI(6, 0, 0),
        ACTIVE_ORI(7, 0, RSP_GFX_LOOPS), 0x24e7ffff, 0x14e0fffe, 0,
        0x2484ffff, 0x10800009, 0x24c60001, /* Final segment branches to submission. */
        ACTIVE_MFC0(8, STATUS), 0x31080080, 0x1100fff6, /* Live CPU yield request. */
        ACTIVE_ORI(8, 0, SP_WSTATUS_SET_SIG1 | SP_WSTATUS_SET_SIG2),
        ACTIVE_MTC0(8, STATUS), 13, /* BREAK, then resume at the segment backedge. */
        0x1000fff2, 0,
        0x3c090000u | start >> 16, ACTIVE_ORI(9, 9, start & 0xffff), ACTIVE_MTC0(9, 8),
        0x3c0a0000u | end >> 16, ACTIVE_ORI(10, 10, end & 0xffff), ACTIVE_MTC0(10, 9),
        ACTIVE_SW(6, 0, OBSERVATION_OFFSET),
        ACTIVE_ORI(8, 0, SP_WSTATUS_SET_SIG2), ACTIVE_MTC0(8, STATUS), 13, 0,
    };
    _Static_assert((int)RSP_GFX_ENTRY == PROGRAM_OFFSET && (int)GRAPHICS_WORDS <= PROGRAM_WORDS,
                   "Use the saved graphics program slot");
    return install_graphics_yield(graphics, GRAPHICS_WORDS, false);
}

__attribute__((cold)) bool accu_rsp_yield_paced_prepare(void)
{
    const uint32_t graphics[] = {
        ACTIVE_ORI(4, 0, RSP_GFX_SEGMENTS), ACTIVE_ORI(6, 0, 0),
        ACTIVE_ORI(7, 0, RSP_GFX_LOOPS), 0x24e7ffff, 0x14e0fffe, 0,
        0x000648c0, /* SLL r9,r6,3. Each segment reads one START/END pair. */
        0x8d2a0000 | GFX_OFFER_TABLE, 0x8d290000 | (GFX_OFFER_TABLE + 4),
        0x11400002, 0, /* START=0 means extend the current range. */
        ACTIVE_MTC0(10, 8), ACTIVE_MTC0(9, 9),
        0x2484ffff, 0x10800009, 0x24c60001, /* Last segment goes to final completion. */
        ACTIVE_MFC0(8, STATUS), 0x31080080, 0x1100ffef,
        ACTIVE_ORI(8, 0, SP_WSTATUS_SET_SIG1 | SP_WSTATUS_SET_SIG2),
        ACTIVE_MTC0(8, STATUS), 13,
        0x1000ffeb, 0, /* Resume at the scalar loop. */
        ACTIVE_SW(6, 0, OBSERVATION_OFFSET),
        ACTIVE_ORI(8, 0, SP_WSTATUS_SET_SIG2), ACTIVE_MTC0(8, STATUS), 13, 0,
    };
    _Static_assert(RSP_GFX_PACED_RESUME == PROGRAM_OFFSET + 22 * 4 &&
                   RSP_GFX_PACED_HALT == PROGRAM_OFFSET + 28 * 4 &&
                   sizeof graphics / sizeof *graphics <= PROGRAM_WORDS &&
                   GFX_OFFER_TABLE + 2 * RSP_GFX_SEGMENTS * 4 <= SAVED_REGISTER_OFFSET,
                   "Paced graphics slots fit in the saved IMEM and DMEM ranges");
    return install_graphics_yield(graphics, sizeof graphics / sizeof *graphics, true);
}

__attribute__((cold)) void accu_rsp_yield_paced_offers(const uint32_t *starts, const uint32_t *ends)
{
    for (unsigned i = 0; i < RSP_GFX_SEGMENTS; ++i) {
        sp_dmem[GFX_OFFER_TABLE / 4 + 2 * i] = starts[i];
        sp_dmem[GFX_OFFER_TABLE / 4 + 2 * i + 1] = ends[i];
    }
    sync_access();
}

void accu_rsp_yield_loops(unsigned loops)
{
    sp_imem[PROGRAM_OFFSET / 4 + 2] = ACTIVE_ORI(7, 0, loops);
    sync_access();
}

void accu_rsp_yield_start(unsigned pc, bool request)
{
    if (pc == RSP_GFX_ENTRY)
        sp_dmem[OBSERVATION_OFFSET / 4] = 0;
    *sp_pc = pc;
    sync_access();
    sp_registers[STATUS] = SP_RELEASE | SP_CLEAR_BROKE | SP_CLEAR_STEP | SP_SET_BREAK_IRQ |
                           SP_ACK_IRQ | SP_WSTATUS_CLEAR_SIG1 | SP_WSTATUS_CLEAR_SIG2 |
                           (request ? SP_WSTATUS_SET_SIG0 : SP_WSTATUS_CLEAR_SIG0);
    sync_access();
}

uint32_t accu_rsp_yield_segments(void)
{
    return sp_dmem[OBSERVATION_OFFSET / 4];
}

__attribute__((cold)) bool accu_rsp_producer_prepare(uint32_t start, uint32_t end, uint32_t prefix)
{
    const unsigned regs[] = {7, 8, 9, 10};
    uint32_t code[PROGRAM_WORDS] = {
        ACTIVE_ORI(7, 0, 2048), 0x24e7ffff, 0x14e0fffe, 0, /* Fixed scalar loop. */
        0x3c090000u | start >> 16, ACTIVE_ORI(9, 9, start & 0xffff), ACTIVE_MTC0(9, 8),
        0x3c0a0000u | end >> 16, ACTIVE_ORI(10, 10, end & 0xffff), ACTIVE_MTC0(10, 9),
        ACTIVE_ORI(8, 0, SP_WSTATUS_SET_SIG1), ACTIVE_MTC0(8, STATUS),
        0, 0, /* Optional unconditional branch to BREAK. */
        ACTIVE_MFC0(8, 10), 0x150afffe, 0, /* CURRENT must reach the submitted END. */
        ACTIVE_MFC0(8, 11), 0x31080740, 0x1500fffa, 0, /* Recheck until range and renderer are idle. */
        13, 0,
    };
    _Static_assert(PROGRAM_OFFSET + 22 * 4 == (int)RSP_PRODUCER_HALT &&
                   sizeof code / sizeof *code <= PROGRAM_WORDS, "Producer program fits saved IMEM");
    if (prefix) {
        /* Offer the first half of the list, then submit the rest while it renders. */
        const uint32_t overlap[] = {
            code[4], code[5], code[6],
            0x3c0a0000u | prefix >> 16, ACTIVE_ORI(10, 10, prefix & 0xffff), ACTIVE_MTC0(10, 9),
            ACTIVE_ORI(7, 0, 30000), code[1], code[2], 0,
            code[7], code[8], code[9],
            ACTIVE_ORI(7, 0, 30000), code[1], code[2], 0,
            0, 0, /* Optional branch to the completion signal. */
            code[14], code[15], code[16], code[17], code[18], code[19], code[20],
            code[10], code[11], 13,
        };
        _Static_assert(PROGRAM_OFFSET + sizeof overlap == (int)RSP_CENSUS_HALT &&
                       sizeof overlap <= sizeof code, "Sampling program fits saved IMEM");
        memcpy(code, overlap, sizeof overlap);
    }
    if (!save_registers(regs, sizeof regs / sizeof *regs, sizeof code / sizeof *code))
        return false;
    save_data(sp_dmem + OBSERVATION_OFFSET / 4, 1);

    volatile uint32_t *const task_type = sp_dmem + 0xfc0 / 4;
    save_data(task_type, 1);
    *task_type = 1; /* Graphics task classification for low-level RSP schedulers. */
    write_program(code, sizeof code / sizeof *code);
    sync_access();
    return true;
}

__attribute__((cold)) void accu_rsp_producer_configure(unsigned loops, bool wait)
{
    sp_imem[PROGRAM_OFFSET / 4] = ACTIVE_ORI(7, 0, loops);
    sp_imem[PROGRAM_OFFSET / 4 + 12] = wait ? 0 : 0x10000008;
    sync_access();
}

__attribute__((cold)) void accu_rsp_census_wait(bool wait)
{
    sp_imem[PROGRAM_OFFSET / 4 + 17] = wait ? 0 : 0x10000008;
    sync_access();
}

enum { IMEM_DPC_WRITER = 0x620, IMEM_DPC_POISON = 0x700, IMEM_DPC_GATE = 0xff8 };

static uint32_t imem_dpc_jump(unsigned pc)
{
    return 0x08000000u | pc / 4;
}

__attribute__((cold)) bool accu_rsp_dpc_prepare(uint32_t start, uint32_t prefix, uint32_t end)
{
    const unsigned regs[] = {7, 8, 9};
    const uint32_t writer[] = {
        ACTIVE_SW(7, 0, OBSERVATION_OFFSET),
        0x3c080000u | start >> 16, ACTIVE_ORI(8, 8, start & 0xffff), ACTIVE_MTC0(8, 8),
        ACTIVE_ORI(8, 0, SP_WSTATUS_SET_SIG1), ACTIVE_MTC0(8, STATUS),
        ACTIVE_MFC0(8, STATUS), 0x31080080, 0x1100fffd, 0, /* Wait for CPU SET_SIG0. */
        0x3c080000u | prefix >> 16, ACTIVE_ORI(8, 8, prefix & 0xffff), ACTIVE_MTC0(8, 9),
        ACTIVE_ORI(8, 0, SP_WSTATUS_SET_SIG2), ACTIVE_MTC0(8, STATUS),
        ACTIVE_MFC0(8, STATUS), 0x31080080, 0x1500fffd, 0, /* Wait for CPU CLEAR_SIG0. */
        0x3c080000u | end >> 16, ACTIVE_ORI(8, 8, end & 0xffff), ACTIVE_MTC0(8, 9),
        13,
    };
    _Static_assert(IMEM_DPC_WRITER + sizeof writer == IMEM_DPC_NEW_PC &&
                   IMEM_DPC_POISON + 8 == IMEM_DPC_OLD_PC &&
                   IMEM_DPC_BYTES <= sizeof active_source, "IMEM writer and poison are outside DMA");
    for (unsigned i = 0; i < sizeof saved_dma_bank / sizeof *saved_dma_bank; ++i)
        saved_dma_bank[i] = sp_imem[i];
    restore.dma_bank = sp_imem;
    save_dma_addresses();
    save_data(sp_dmem + OBSERVATION_OFFSET / 4, 1);

    if (!save_registers(regs, sizeof regs / sizeof *regs, 13))
        return false;
    for (unsigned i = 0; i < sizeof writer / sizeof *writer; ++i)
        sp_imem[IMEM_DPC_WRITER / 4 + i] = writer[i];
    sp_imem[IMEM_DPC_POISON / 4] = ACTIVE_SW(7, 0, OBSERVATION_OFFSET);
    sp_imem[IMEM_DPC_POISON / 4 + 1] = 13;
    memset(active_source, 0, IMEM_DPC_BYTES);
    active_source[IMEM_DPC_BYTES / 4 - 2] = imem_dpc_jump(IMEM_DPC_WRITER);
    active_source[IMEM_DPC_BYTES / 4 - 1] = ACTIVE_ORI(7, 0, IMEM_DPC_NEW);

    data_cache_hit_writeback(active_source, IMEM_DPC_BYTES);
    sync_access();
    return true;
}

__attribute__((cold)) uint32_t accu_rsp_dpc_stage(unsigned arm)
{
    const uint32_t bus = (uintptr_t)active_source & 0x007fffffu;
    const uint32_t boot[] = {
        arm ? ACTIVE_ORI(8, 0, IMEM_DPC_LOCAL) : imem_dpc_jump(IMEM_DPC_GATE),
        arm ? ACTIVE_MTC0(8, MEM_ADDR) : 0,
        0x3c090000u | bus >> 16, ACTIVE_ORI(9, 9, bus & 0xffff), ACTIVE_MTC0(9, DRAM_ADDR),
        ACTIVE_ORI(8, 0, IMEM_DPC_BYTES - 1), ACTIVE_MTC0(8, READ_LEN), 0,
        arm == IMEM_DPC_DRAIN ? ACTIVE_MFC0(8, SP_DMA_BUSY_REG) : 0,
        arm == IMEM_DPC_DRAIN ? 0x1500fffe : 0, 0,
        imem_dpc_jump(IMEM_DPC_GATE), 0,
    };
    write_program(boot, sizeof boot / sizeof *boot);
    sp_imem[IMEM_DPC_GATE / 4] = imem_dpc_jump(arm ? IMEM_DPC_POISON : IMEM_DPC_WRITER);
    sp_imem[IMEM_DPC_GATE / 4 + 1] = ACTIVE_ORI(7, 0, arm ? IMEM_DPC_OLD : IMEM_DPC_NEW);
    sync_access();
    return bus;
}

__attribute__((cold)) bool accu_rsp_dpc_payload(unsigned arm)
{
    if (sp_imem[0] != saved_dma_bank[0] || sp_imem[0x7fc / 4] != saved_dma_bank[0x7fc / 4])
        return false;
    const unsigned first = (IMEM_DPC_LOCAL & 0xfff) / 4;
    const unsigned words = IMEM_DPC_BYTES / 4;
    unsigned i = arm ? 0 : words - 2;
    for (; i < words; ++i)
        if (sp_imem[first + i] != active_source[i])
            return false;
    return true;
}

enum {
    MAX_IMEM_ROWS = 256, MAX_IMEM_SPAN = (MAX_IMEM_ROWS - 1) * PROGRESS_STRIDE + PROGRESS_WIDTH,
    MAX_IMEM_LOCAL = 0x13f0, MAX_IMEM_RESIDENT = 0x4d31, MAX_IMEM_REPLACEMENT = 0x4d32,
};
enum { COMPACT_IMEM_ROWS = 64, MAX_IMEM_MARKS = 5 };
static const unsigned max_imem_rows[2][MAX_IMEM_MARKS] = {
    {0, 4, 64, 192, MAX_IMEM_ROWS - 1},
    {0, 4, 16, 48, COMPACT_IMEM_ROWS - 1},
};
_Static_assert((COMPACT_IMEM_ROWS - 1) * PROGRESS_STRIDE + PROGRESS_WIDTH + 8 <= sizeof progress_source,
               "Compact IMEM transfer and guards must fit the SP scratch view");

struct max_imem_run {
    struct rsp_progress_sample marks[MAX_IMEM_MARKS];
    uint32_t irq_lo, irq_hi, irq_status, irq_pc, irq_mem, irq_dram;
    uint32_t drain_lo, drain_hi, final_status, final_mem, final_dram, len;
    uint32_t early, late, failed;
};
static struct {
    struct max_imem_run runs[OVERLAP_REPEATS];
    unsigned count;
    uint32_t base;
} max_imem_trace[2];
static uint32_t *max_imem_source;

void accu_wrapping_imem_restore(void)
{
    restore_rsp();
    if (!(sp_registers[STATUS] & SP_DMA_FLAGS))
        max_imem_source = NULL;
}

static uint32_t *acquire_max_imem_source(void)
{
    return max_imem_source = accu_expansion_workspace(ACCU_EXPANSION_BASE, MAX_IMEM_SPAN + 8);
}

static bool save_wrapping_imem(const unsigned *regs, unsigned count, unsigned words,
                               unsigned dmem, unsigned dmem_words)
{
    save_dma_addresses();
    save_data(sp_dmem + dmem / 4, dmem_words);
    for (unsigned i = 0; i < PROGRESS_WIDTH / 4; ++i)
        saved_dma_bank[i] = sp_imem[i];
    restore.dma_bank = sp_imem;
    return save_registers(regs, count, words);
}

static void stage_wrapping_imem_at(const uint32_t *code, unsigned words, unsigned local_word,
                                   unsigned pc, unsigned patch_word, uint32_t replacement, unsigned rows)
{
    unsigned entry = (pc / 4 - local_word) & 1023u;
    for (unsigned row = 0; row < rows; ++row) {
        uint32_t *payload = max_imem_source + row * PROGRESS_STRIDE / 4;
        const unsigned tag = row * (PROGRESS_WIDTH / 4);
        const uint32_t first = 0x34000000u | ((tag & 0x1f0000u) << 5) | (tag & 0xffffu);
        /* Both big-endian words are inert ORIs to r0. Within a row the
           tag's lowest ten bits are the word index. Seed two at a time. */
        if ((uintptr_t)payload & 7) {
            for (unsigned word = 0; word < PROGRESS_WIDTH / 4; ++word)
                payload[word] = first + word;
        } else {
            uint64_t *pairs = __builtin_assume_aligned(payload, 8);
            uint64_t pair = ((uint64_t)first << 32) | (first + 1);
            for (unsigned i = 0; i < PROGRESS_WIDTH / 8; ++i) {
                __builtin_memcpy(pairs + i, &pair, sizeof(pair));
                pair += UINT64_C(0x0000000200000002);
            }
        }
        memcpy(payload + entry, code, words * 4);
        if (patch_word < words)
            payload[entry + patch_word] = replacement;
        if (row + 1 < rows)
            memset(payload + PROGRESS_WIDTH / 4, 0xa5, PROGRESS_SKIP);
    }
    data_cache_hit_writeback(max_imem_source, (rows - 1) * PROGRESS_STRIDE + PROGRESS_WIDTH);
}

static void stage_wrapping_imem(const uint32_t *code, unsigned words, unsigned local_word,
                                unsigned patch_word, uint32_t replacement)
{
    stage_wrapping_imem_at(code, words, local_word, PROGRAM_OFFSET, patch_word, replacement, MAX_IMEM_ROWS);
}

extern const uint32_t accu_imem_break_begin[], accu_imem_break_end[];

__attribute__((cold)) bool accu_imem_break_prepare(struct accu_result *r, struct imem_break_geometry *g)
{
    const unsigned words = accu_imem_break_end - accu_imem_break_begin;
    const unsigned regs[] = {8, 9, 10};
    if (!acquire_max_imem_source()) {
        accu_skip(r, 2);
        return false;
    }
    if (!save_wrapping_imem(regs, 3, words, 0, 10)) {
        accu_exact(r, 1, 0);
        return false;
    }
    save_data(sp_dmem + 0x100 / 4, 2);
    g->source = (uintptr_t)max_imem_source & 0x007fffffu;
    g->end = g->source + MAX_IMEM_SPAN;
    g->break_pc = PROGRAM_OFFSET + (words - 2) * 4;
    write_program(accu_imem_break_begin, words);
    stage_wrapping_imem(accu_imem_break_begin, words, 0, words, 0);
    return true;
}

void accu_imem_break_reset(const struct imem_break_geometry *g, bool dma)
{
    sp_dmem[0x100 / 4] = g->source;
    sp_dmem[0x104 / 4] = dma ? UINT32_MAX : 0;
    for (unsigned i = 0; i < 10; ++i)
        sp_dmem[i] = 0;
    *sp_pc = PROGRAM_OFFSET;
    sync_access();
}

bool accu_imem_break_payload(void)
{
    if (sp_registers[MEM_ADDR] != 0x1000 || sp_registers[READ_LEN] != 0xff800ff8)
        return false;
    const uint32_t *last = max_imem_source + (MAX_IMEM_ROWS - 1) * PROGRESS_STRIDE / 4;
    for (unsigned i = 0; i < PROGRESS_WIDTH / 4; ++i)
        if (sp_imem[i] != last[i])
            return false;
    return true;
}

enum { DMA_PAIR_GATE = 0x7e0, DMA_PAIR_SOURCE_BIAS = 8 };
extern const uint32_t accu_dma_pair_begin[], accu_dma_pair_writer[], accu_dma_pair_end[];
extern const uint32_t accu_dma_pair_park_branch[], accu_dma_pair_after_second_offer[];
static uint32_t pair_dmem_backup[1024]
    __attribute__((section(".gnu.linkonce.b.accu64_dma_pair")));
static bool pair_saved;

__attribute__((cold)) static bool dma_pair_prepare(struct dma_pair_geometry *g, bool admission)
{
    const unsigned regs[] = {1, 2, 3, 4, 5, 6, 7};
    const unsigned words = accu_dma_pair_end - accu_dma_pair_begin;
    pair_saved = false;
    if (PROGRAM_OFFSET + words * 4 > DMA_PAIR_GATE || !acquire_max_imem_source())
        return false;
    for (unsigned i = 0; i < 1024; ++i)
        pair_dmem_backup[i] = sp_dmem[i];

    if (!save_wrapping_imem(regs, 7, REGISTER_COUNT + 2, 0, 0))
        return false;
    pair_saved = true;
    for (unsigned i = 0; i < 7; ++i)
        restore.dma_register[i] = sp_dmem[SAVED_REGISTER_OFFSET / 4 + i];
    g->source = (uintptr_t)max_imem_source & 0x007fffffu;
    g->dmem_end = g->source + MAX_IMEM_SPAN;
    g->imem_end = g->dmem_end + DMA_PAIR_SOURCE_BIAS;
    g->pc = PROGRAM_OFFSET + words * 4;

    const unsigned local = (MAX_IMEM_LOCAL & 0xfffu) - DMA_PAIR_SOURCE_BIAS;
    stage_wrapping_imem(accu_dma_pair_begin, words, local / 4, words, 0);
    const uint32_t gate = imem_dpc_jump(admission ? g->pc - 4 :
        PROGRAM_OFFSET + (accu_dma_pair_writer - accu_dma_pair_begin) * 4);
    const unsigned signal_word = (PROGRAM_OFFSET - local) / 4 +
                                 (accu_dma_pair_after_second_offer - accu_dma_pair_begin);
    for (unsigned row = 0; row < MAX_IMEM_ROWS; ++row) {
        uint32_t *payload = max_imem_source + row * PROGRESS_STRIDE / 4;
        /* SIG2 must survive an immediate overwrite of the first post-RD_LEN fetch. */
        if (admission)
            payload[signal_word] = ACTIVE_MTC0(7, STATUS);
        payload[(DMA_PAIR_GATE - local) / 4] = gate;
        payload[(DMA_PAIR_GATE - local) / 4 + 1] = ACTIVE_ORI(6, 0, DMA_PAIR_NEW);
        payload[PROGRESS_WIDTH / 4] = 0x34000000u | row;
        payload[PROGRESS_WIDTH / 4 + 1] = 0x34010000u | row;
    }
    data_cache_hit_writeback(max_imem_source, MAX_IMEM_SPAN + DMA_PAIR_SOURCE_BIAS);
    return true;
}

bool accu_dma_pair_prepare(struct dma_pair_geometry *g)
{
    return dma_pair_prepare(g, false);
}

bool accu_dma_pair_admission_prepare(struct dma_pair_geometry *g)
{
    return dma_pair_prepare(g, true);
}

void accu_dma_pair_restore(void)
{
    /* The first DMA replaced the DMEM slots that held the saved GPRs. */
    if (pair_saved) {
        sp_registers[STATUS] = SP_STOP;
        if (wait_for_dma())
            for (unsigned i = 0; i < 7; ++i)
                sp_dmem[SAVED_REGISTER_OFFSET / 4 + i] = restore.dma_register[i];
    }
    accu_wrapping_imem_restore();
    if (pair_saved && !(sp_registers[STATUS] & SP_DMA_FLAGS))
        for (unsigned i = 0; i < 1024; ++i)
            sp_dmem[i] = pair_dmem_backup[i];
    pair_saved = false;
}

void accu_dma_pair_stage(const struct dma_pair_geometry *g, uint32_t dpc_base, unsigned spacing, bool drained)
{
    write_program(accu_dma_pair_begin, accu_dma_pair_end - accu_dma_pair_begin);
    sp_imem[DMA_PAIR_GATE / 4] = imem_dpc_jump(PROGRAM_OFFSET + (accu_dma_pair_writer - accu_dma_pair_begin) * 4);
    sp_imem[DMA_PAIR_GATE / 4 + 1] = ACTIVE_ORI(6, 0, DMA_PAIR_OLD);
    sp_dmem[0x100 / 4] = g->source;
    sp_dmem[0x104 / 4] = dpc_base;
    sp_dmem[0x108 / 4] = spacing;
    sp_dmem[0x10c / 4] = drained;
    sync_access();
}

void accu_dma_pair_admission_stage(const struct dma_pair_geometry *g, bool autonomous)
{
    accu_dma_pair_stage(g, 0, 0, true);
    if (autonomous)
        sp_imem[PROGRAM_OFFSET / 4 + (accu_dma_pair_park_branch - accu_dma_pair_begin)] = 0;
    /* Replace the branch around the drain wait with a post-RD_LEN signal. */
    sp_dmem[0x10c / 4] = SP_WSTATUS_SET_SIG2;
    sp_imem[PROGRAM_OFFSET / 4 + (accu_dma_pair_after_second_offer - accu_dma_pair_begin)] =
        ACTIVE_MTC0(7, STATUS);
    sync_access();
}

bool accu_dma_pair_payload(uint32_t *words)
{
    const unsigned witness = OBSERVATION_OFFSET / 4;
    const unsigned local = (MAX_IMEM_LOCAL & 0xfffu) / 4;
    const uint32_t *last = max_imem_source + (MAX_IMEM_ROWS - 1) * PROGRESS_STRIDE / 4;
    words[0] = sp_dmem[witness];
    words[1] = sp_dmem[witness + 1];
    words[2] = sp_dmem[witness + 2];
    words[3] = sp_imem[DMA_PAIR_GATE / 4];
    words[4] = sp_imem[DMA_PAIR_GATE / 4 + 1];

    bool passed = words[0] == last[0] && words[1] == last[1023];
    for (unsigned i = 0; i < 1024; ++i) {
        if (i < witness || i > witness + 2)
            passed &= sp_dmem[i] == last[i];
        passed &= sp_imem[(local + i) & 1023u] == last[i + 2];
    }
    return passed;
}

extern const uint32_t accu_dma_pair_park[], accu_dma_serial_begin[], accu_dma_serial_issue[], accu_dma_serial_end[];

uint32_t accu_dma_serial_stage(const struct dma_pair_geometry *g, bool serial)
{
    enum { ENTRY = 0x700, SHORT_SOURCE = 128 * PROGRESS_STRIDE, SENTINEL = 0x85e2374f };
    const unsigned words = accu_dma_serial_end - accu_dma_serial_begin;
    accu_dma_pair_stage(g, 0, 0, false);
    for (unsigned i = 0; i < words; ++i)
        sp_imem[ENTRY / 4 + i] = accu_dma_serial_begin[i];
    if (!serial)
        sp_imem[ENTRY / 4 + (accu_dma_serial_issue - accu_dma_serial_begin)] = 0;

    const unsigned park = PROGRAM_OFFSET / 4 + (accu_dma_pair_park - accu_dma_pair_begin);
    sp_imem[park] = ACTIVE_SW(7, 0, OBSERVATION_OFFSET + 12);
    sp_imem[park + 1] = 13; /* End at a real BREAK so the next launch starts cleanly. */
    sp_dmem[0x110 / 4] = g->source + SHORT_SOURCE;
    sp_dmem[0x800 / 4] = SENTINEL;
    *sp_pc = ENTRY;
    sync_access();
    return serial ? max_imem_source[(SHORT_SOURCE + 255 * 128) / 4] : SENTINEL;
}

bool accu_dma_serial_payload(uint32_t *word, uint32_t expected)
{
    enum { WITNESS = OBSERVATION_OFFSET / 4 };
    const uint32_t *last = max_imem_source + (MAX_IMEM_ROWS - 1) * PROGRESS_STRIDE / 4;
    *word = sp_dmem[WITNESS + 3];
    bool passed = *word == expected && sp_dmem[WITNESS] == last[0] &&
                  sp_dmem[WITNESS + 1] == last[1023];
    for (unsigned i = 0; i < PROGRESS_WIDTH / 4; ++i)
        if (i < WITNESS || i > WITNESS + 3 || i == WITNESS + 2)
            passed &= sp_dmem[i] == last[i];
    return passed;
}

static int max_imem_bytes(uint32_t base, uint32_t cursor)
{
    uint32_t offset = cursor - base;
    if (offset > MAX_IMEM_SPAN || (offset & 7u) || offset % PROGRESS_STRIDE > PROGRESS_WIDTH)
        return -1;
    return offset / PROGRESS_STRIDE * PROGRESS_WIDTH + offset % PROGRESS_STRIDE;
}

static void max_imem_observe(struct max_imem_run *r, uint32_t base, uint32_t start,
                             unsigned span, const unsigned *marks)
{
    unsigned mark = 0;
    uint32_t last_no_irq = 0, last_busy = 0;
    while (progress_count() - start < TICKS_FROM_MS(20)) {
        uint32_t status = sp_registers[STATUS];
        uint32_t dram = sp_registers[DRAM_ADDR];
        uint32_t mi = *mi_irq;

        uint32_t now = progress_count() - start;
        if (!r->irq_hi) {
            if (mi & 1u) {
                r->irq_lo = last_no_irq;
                r->irq_hi = now;
                /* Sample after MI.SP so a pre-BREAK status read cannot
                 * erase the HALT/BROKE witness. */
                r->irq_status = sp_registers[STATUS];
                r->irq_pc = *sp_pc;
                r->irq_mem = sp_registers[MEM_ADDR];
                r->irq_dram = sp_registers[DRAM_ADDR];
            } else {
                last_no_irq = now;
            }
        }
        if (status & SP_STATUS_DMA_BUSY) {
            last_busy = now;
            if (mark < MAX_IMEM_MARKS &&
                dram - base >= marks[mark] * PROGRESS_STRIDE + PROGRESS_WIDTH / 4 &&
                dram - base < span) {
                struct rsp_progress_sample s;
                s.count_before = now;
                s.status_before = sp_registers[STATUS];
                s.dram_before = sp_registers[DRAM_ADDR];
                s.mem = sp_registers[MEM_ADDR];
                s.dram_after = sp_registers[DRAM_ADDR];
                s.status_after = sp_registers[STATUS];
                s.count_after = progress_count() - start;
                /* Retry if the sampling reads straddle a row boundary. */
                unsigned offset = s.dram_before - base;
                unsigned row = offset / PROGRESS_STRIDE;
                if (row <= marks[mark] + 2 &&
                    offset % PROGRESS_STRIDE >= PROGRESS_WIDTH / 4 &&
                    s.dram_after - base < row * PROGRESS_STRIDE + PROGRESS_WIDTH)
                    r->marks[mark++] = s;
            }
        } else if (dram == base + span && !r->drain_hi) {
            r->drain_lo = last_busy;
            r->drain_hi = now;
        }

        if (r->drain_hi && r->irq_hi)
            break;
    }
    r->final_status = sp_registers[STATUS];
    r->final_mem = sp_registers[MEM_ADDR];
    r->final_dram = sp_registers[DRAM_ADDR];
    r->len = sp_registers[READ_LEN];
}

#define MAX_IMEM_PROGRAM(base, compact, desc) { \
    0x3c070000u | ((desc) >> 16), \
    ACTIVE_ORI(8, 0, MAX_IMEM_LOCAL | 5), ACTIVE_MTC0(8, MEM_ADDR), \
    0x3c090000u | (base) >> 16, ACTIVE_ORI(9, 9, ((base) & 0xffffu) | 4), ACTIVE_MTC0(9, DRAM_ADDR), \
    (compact) ? ACTIVE_ORI(8, 7, (desc) & 0xffffu) : 0x2408fffe, ACTIVE_MTC0(8, READ_LEN), \
    ACTIVE_ORI(7, 0, MAX_IMEM_RESIDENT), ACTIVE_SW(7, 0, OBSERVATION_OFFSET), 13, \
}

__attribute__((cold)) static void run_max_imem(struct accu_result *result, bool compact)
{
    enum { LOCAL_WORD = (MAX_IMEM_LOCAL & 0xfff) / 4 };
    const unsigned next = 7 + compact;
    const unsigned rows = compact ? COMPACT_IMEM_ROWS : MAX_IMEM_ROWS;
    const unsigned span = (rows - 1) * PROGRESS_STRIDE + PROGRESS_WIDTH;
    const unsigned *marks = max_imem_rows[compact];
    max_imem_trace[compact].count = 0;
    if (!claim_rsp(result, &restore.state))
        return;

    if (compact)
        max_imem_source = progress_source;
    else if (!acquire_max_imem_source()) {
        accu_skip(result, 2);
        return;
    }
    accu_on_cleanup(accu_wrapping_imem_restore);
    const uint32_t base = max_imem_trace[compact].base = (uintptr_t)max_imem_source & 0x007fffffu;
    const unsigned regs[] = {7, 8, 9};

    const uint32_t desc = (PROGRESS_SKIP << 20) | ((COMPACT_IMEM_ROWS - 1) << 12) | 0xffeu;
    const uint32_t program[] = MAX_IMEM_PROGRAM(base, compact, desc);
    const uint32_t *code = program + !compact;
    const unsigned words = sizeof program / sizeof *program - !compact;
    _Static_assert(PROGRESS_WIDTH == 4096 && PROGRESS_SKIP == 4088, "Maximal descriptor geometry");
    if (!save_wrapping_imem(regs, sizeof regs / sizeof *regs, words,
                            OBSERVATION_OFFSET, 2)) {
        accu_exact(result, 1, 0);
        return;
    }
    /* The two copies differ only at the instruction immediately after RD_LEN. */
    stage_wrapping_imem_at(code, words, LOCAL_WORD, PROGRAM_OFFSET, next,
                           ACTIVE_ORI(7, 0, MAX_IMEM_REPLACEMENT), rows);
    unsigned failed = 0;
    for (unsigned n = 0; n < OVERLAP_REPEATS; ++n) {
        struct max_imem_run *r = &max_imem_trace[compact].runs[n];
        *r = (struct max_imem_run){0};
        max_imem_trace[compact].count = n + 1;
        /* Prime the visible cursors so an earlier trial's terminal address
         * cannot be mistaken for this trial's drain before RSP launch. */
        sp_registers[MEM_ADDR] = OBSERVATION_OFFSET;
        sp_registers[DRAM_ADDR] = base;
        sync_access();
        sp_registers[READ_LEN] = 7;
        if (!wait_for_dma() || sp_registers[DRAM_ADDR] != base + 8) {
            failed |= r->failed = 1;
            break;
        }
        write_program(code, words);
        sp_dmem[OBSERVATION_OFFSET / 4] = 0;
        *sp_pc = PROGRAM_OFFSET;
        sync_access();

        uint32_t sr;
        __asm__ volatile("mfc0 %0,$12" : "=r"(sr));
        __asm__ volatile("mtc0 %0,$12; nop; nop; nop" :: "r"(sr & ~1u) : "memory");
        uint32_t start = progress_count();
        sp_registers[STATUS] = SP_RELEASE | SP_CLEAR_BROKE | SP_CLEAR_STEP | SP_SET_BREAK_IRQ | SP_ACK_IRQ;
        sync_access();
        max_imem_observe(r, base, start, span, marks);
        __asm__ volatile("mtc0 %0,$12; nop; nop; nop" :: "r"(sr) : "memory");
        if (r->final_status & SP_DMA_FLAGS) {
            failed |= r->failed = 1;
            break;
        }
        r->early = sp_dmem[OBSERVATION_OFFSET / 4];

        if (r->early != MAX_IMEM_RESIDENT)
            r->failed |= 2;
        if (!r->irq_hi || !r->drain_hi || r->irq_hi > r->drain_lo ||
            (r->irq_status & (SP_HALT | SP_BROKE | SP_DMA_FLAGS)) != (SP_HALT | SP_BROKE | SP_STATUS_DMA_BUSY) ||
            r->irq_pc != PROGRAM_OFFSET + words * 4)
            r->failed |= 128;
        for (unsigned j = 0; j < MAX_IMEM_MARKS; ++j) {
            const struct rsp_progress_sample *s = &r->marks[j];
            int first = max_imem_bytes(base, s->dram_before);
            int last = max_imem_bytes(base, s->dram_after);
            const unsigned row = (s->dram_before - base) / PROGRESS_STRIDE;
            const int row_start = row * PROGRESS_WIDTH;
            unsigned local_gap = (s->mem - MAX_IMEM_LOCAL - (unsigned)first) & 0xfffu;
            if (!s->count_after || (s->status_before & SP_DMA_FLAGS) != SP_STATUS_DMA_BUSY ||
                (s->status_after & SP_DMA_FLAGS) != SP_STATUS_DMA_BUSY ||
                row < marks[j] || row > marks[j] + 2 ||
                first < row_start + PROGRESS_WIDTH / 4 || last < first ||
                last >= row_start + PROGRESS_WIDTH || (s->mem & ~0xff8u) != 0x1000 ||
                (unsigned)first + local_gap > (unsigned)last)
                r->failed |= 4;
        }

        if (!r->drain_hi || r->final_mem != MAX_IMEM_LOCAL || r->final_dram != base + span ||
            r->len != (PROGRESS_SKIP << 20 | 0xff8u))
            r->failed |= 8;
        const uint32_t *last = max_imem_source + (rows - 1) * PROGRESS_STRIDE / 4;
        for (unsigned word = 0; word < PROGRESS_WIDTH / 4; ++word)
            if (sp_imem[(LOCAL_WORD + word) & 1023u] != last[word])
                r->failed |= 16;
        if (sp_dmem[OBSERVATION_OFFSET / 4 + 1] != max_imem_source[1])
            r->failed |= 64;

        if (!(r->failed & 16)) {
            sp_dmem[OBSERVATION_OFFSET / 4] = 0;
            if (run_rsp(PROGRAM_OFFSET + next * 4, SP_CLEAR_BREAK_IRQ))
                r->late = sp_dmem[OBSERVATION_OFFSET / 4];
            if (r->late != MAX_IMEM_REPLACEMENT || (*mi_irq & 1u))
                r->failed |= 32;
        }
        failed |= r->failed;
    }

    accu_exact(result, failed, 0);
}

void accu_rsp_max_imem(struct accu_result *result)
{
    run_max_imem(result, false);
}

#include "imem_cursor_bracket.inc"
#undef MAX_IMEM_PROGRAM

void accu_rsp_compact_imem(struct accu_result *result)
{
    const unsigned profile = accu_test_argument();
    if (profile)
        wic_scope(result, profile);
    else
        run_max_imem(result, true);
}

__attribute__((cold)) void accu_rsp_max_imem_emit(unsigned id, struct text_chunk *chunk, overlap_text_line emit)
{
    const bool compact = id == SP_IMEM_COMPACT_ID;
    const unsigned *marks = max_imem_rows[compact];
    for (unsigned n = 0; n < max_imem_trace[compact].count; ++n) {
        const struct max_imem_run *r = &max_imem_trace[compact].runs[n];
        emit(chunk, "ACCU64/1 IMEMMAX %u %u %x %06x %04x %04x %u %u %03x %03x %04x %06x %u %u %03x %04x %06x %08x\n",
             id, n, r->failed, max_imem_trace[compact].base, r->early, r->late, r->irq_lo, r->irq_hi, r->irq_status, r->irq_pc,
             r->irq_mem, r->irq_dram, r->drain_lo, r->drain_hi, r->final_status, r->final_mem, r->final_dram, r->len);

        for (unsigned j = 0; j < MAX_IMEM_MARKS; ++j) {
            const struct rsp_progress_sample *s = &r->marks[j];
            if (s->count_after)
                emit(chunk, "ACCU64/1 IMEMMAXROW %u %u %u %u %u %03x %06x %04x %06x %03x\n",
                     id, n, marks[j], s->count_before, s->count_after, s->status_before,
                     s->dram_before, s->mem, s->dram_after, s->status_after);
        }
    }
}

enum {
    IQ_BYTES = 2048, IQ_LOCAL = 0x1800, IQ_OFFSET = PROGRESS_WIDTH + 0x100,
    IQ_MIN_DRAIN = 126000, IQ_MAX_DRAIN = 134000, IQ_MAX_PROMOTE_BRACKET = 1400,
};
_Static_assert(IQ_OFFSET - 8 >= PROGRESS_WIDTH &&
               IQ_OFFSET + IQ_BYTES + 8 <= PROGRESS_STRIDE, "Successor fits inside a source gap");
enum { IQ_PREQUEUE, IQ_FIRST_ROW, IQ_MIDDLE_ROW, IQ_LAST_ROW, IQ_SUCCESSOR, IQ_DRAIN, IQ_BREAK, IQ_SAMPLES };
static const unsigned iq_rows[] = {4, 128, 255};
#define IQ_ROW_COUNT (sizeof iq_rows / sizeof *iq_rows)

struct imem_queue_sample {
    struct rsp_progress_sample sp;
    uint32_t current, mi, pc;
};

struct imem_queue_run {
    struct imem_queue_sample samples[IQ_SAMPLES];
    uint32_t source, successor, launch_current, launch_status, full, request, irq_seen;
    uint32_t ack, read_len, write_len, first, last, failed;
    uint32_t full_lo, active_lo, busy_lo, pending_word;
};

static struct imem_queue_run imem_queue_runs[OVERLAP_REPEATS][2]
    __attribute__((section(".gnu.linkonce.b.accu64_imem_queue")));
#define imem_queue_work (*(typeof(imem_queue_runs) *)ACCU_SCRATCH(rsp_imem_queue_work))
ACCU_SCRATCH_CHECK(rsp_imem_queue_work, sizeof imem_queue_work, 16);
/* Keep the live CPU samples at the qualified data-cache indices. */
_Static_assert(((ACCU_SCRATCH_BASE + ACCU_rsp_imem_queue_work_OFFSET) & 0x1fff) == 0x720,
               "IMEM queue workspace cache placement");

enum { IQ_CONTROL, IQ_POLL, IQ_WAIT, IQ_ARMS, IQ_WAIT_COUNT = 12000 };
#ifdef ACCU64_CURSOR_STUDY
unsigned accu_cursor_mode, accu_cursor_offset, accu_cursor_delay, accu_cursor_pad;
unsigned accu_cursor_period = 64;
#else
/* Quiet VI, register-only observer, equal-PC RSP control and fixed source
 * offset within a 1 MiB-aligned allocation. Study knobs compile away here. */
enum { accu_cursor_mode = 63, accu_cursor_offset = 16, accu_cursor_delay = 0,
       accu_cursor_pad = 0, accu_cursor_period = 1 };
#endif
_Static_assert(offsetof(struct imem_observer, failure) == IO_FAILURE &&
               offsetof(struct imem_observer, stamps[2]) == IO_START,
               "Observer assembly record layout");
_Static_assert((SP_RELEASE | SP_CLEAR_BROKE | SP_CLEAR_STEP | SP_ACK_IRQ |
                SP_WSTATUS_CLEAR_SIG0 | SP_WSTATUS_CLEAR_SIG1 | SP_SET_BREAK_IRQ) == 0xb2d,
               "Observer SP release command");

struct imem_cursor_run {
    uint32_t arm, beam, cursor, full, failed, full_lo, full_hi, drain_hi;
    uint32_t source, phase_ticks, resume_flags;
    int32_t bytes;
    struct imem_observer observer;
    uint32_t ri_after;
};

static struct imem_cursor_run imem_cursor_runs[OVERLAP_REPEATS][IQ_ARMS]
    __attribute__((section(".gnu.linkonce.b.accu64_imem_cursor")));
static uint32_t imem_cursor_vi[4];

extern const uint32_t accu_imem_queue_begin[], accu_imem_queue_end[];

static void imem_queue_sample(struct imem_queue_sample *s, uint32_t start, uint32_t lo)
{
    s->sp.count_before = lo;
    s->sp.status_before = sp_registers[STATUS];
    s->sp.dram_before = sp_registers[DRAM_ADDR];
    s->sp.mem = sp_registers[MEM_ADDR];
    s->sp.dram_after = sp_registers[DRAM_ADDR];
    s->sp.status_after = sp_registers[STATUS];
    s->current = irq_dpc[IRQ_DPC_CURRENT];
    s->mi = *mi_irq;
    s->pc = *sp_pc;
    s->sp.count_after = progress_count() - start;
}

static void imem_queue_output_init(void)
{
    uint32_t *output = max_imem_source + IQ_OFFSET / 4;
    memset(output - 2, 0x5a, IQ_BYTES + 16);
    data_cache_hit_writeback_invalidate(output - 2, IQ_BYTES + 16);
}

static bool imem_queue_output_matches(uint32_t successor, uint32_t *first, uint32_t *last)
{
    const uint32_t *tail = max_imem_source + (MAX_IMEM_ROWS - 1) * PROGRESS_STRIDE / 4;
    volatile const uint32_t *data = scratch_uncached(successor);
    *first = data[0];
    *last = data[IQ_BYTES / 4 - 1];
    for (unsigned i = 0; i < IQ_BYTES / 4; ++i)
        if (data[i] != tail[(IQ_LOCAL & 0xfff) / 4 + i])
            return false;
    return data[-1] == 0x5a5a5a5a && data[IQ_BYTES / 4] == 0x5a5a5a5a;
}

enum { IMEM_HALT_WAIT = 19, IMEM_HALT_STOP = 23, IMEM_HALT_WORDS = 28 };

__attribute__((cold)) bool accu_imem_halt_prepare(struct imem_halt_geometry *g)
{
    const unsigned regs[] = {7, 8, 9, 10, 11};
    if (!acquire_max_imem_source() ||
        !save_wrapping_imem(regs, sizeof regs / sizeof *regs, IMEM_HALT_WORDS, 0x100, 6))
        return false;
    const uint32_t source = (uintptr_t)max_imem_source & 0x007fffffu;
    *g = (struct imem_halt_geometry){
        source, source + MAX_IMEM_SPAN, source + IQ_OFFSET, source + IQ_OFFSET + IQ_BYTES,
        PROGRAM_OFFSET + 4 * IMEM_HALT_WAIT, PROGRAM_OFFSET + 4 * IMEM_HALT_STOP,
    };
    return true;
}

__attribute__((cold)) uint32_t accu_imem_halt_stage(const struct imem_halt_geometry *g, unsigned arm)
{
    const uint32_t stop[] = {0, ACTIVE_MTC0(7, STATUS), 13, ACTIVE_MTC0(7, STATUS)};
    const uint32_t code[IMEM_HALT_WORDS] = {
        0x8c080100, 0x8c090104, 0x8c07010c, /* Source, successor and stop command. */
        ACTIVE_ORI(10, 0, 0x1000), ACTIVE_MTC0(10, MEM_ADDR), ACTIVE_MTC0(8, DRAM_ADDR),
        0x240afffe, ACTIVE_MTC0(10, READ_LEN), /* 256 × 4 KiB, skip 4088 bytes. */
        ACTIVE_ORI(10, 0, 256), 0x254affff, 0x1540fffe, ACTIVE_ORI(11, 0, 0),
        ACTIVE_ORI(10, 0, IQ_LOCAL), ACTIVE_MTC0(10, MEM_ADDR), ACTIVE_MTC0(9, DRAM_ADDR),
        ACTIVE_ORI(10, 0, IQ_BYTES - 1), ACTIVE_MTC0(10, WRITE_LEN),
        ACTIVE_MFC0(10, DMA_FULL), ACTIVE_SW(10, 0, 0x108),
        ACTIVE_MFC0(10, STATUS), 0x314a0080, 0x1140fffd, 0, /* Wait for CPU SIG0. */
        stop[arm], ACTIVE_ORI(11, 0, IMEM_HALT_OLD), ACTIVE_SW(11, 0, 0x110), 13, 0,
    };
    _Static_assert((int)IMEM_HALT_WORDS <= PROGRAM_WORDS, "Saved IMEM window");
    stage_wrapping_imem(code, IMEM_HALT_WORDS, 0, IMEM_HALT_WORDS, 0);
    /* The early rows preserve the resident follower through the halt
     * bracket. The later rows install the distinct instruction. */
    for (unsigned row = MAX_IMEM_ROWS / 2; row < MAX_IMEM_ROWS; ++row) {
        uint32_t *word = max_imem_source + row * PROGRESS_STRIDE / 4 + g->stop_pc / 4 + 1;
        *word = ACTIVE_ORI(11, 0, IMEM_HALT_NEW);
        data_cache_hit_writeback(word, sizeof *word);
    }
    imem_queue_output_init();
    write_program(code, IMEM_HALT_WORDS);
    sp_dmem[0x100 / 4] = g->source;
    sp_dmem[0x104 / 4] = g->successor;
    sp_dmem[0x108 / 4] = UINT32_MAX;
    sp_dmem[0x10c / 4] = SP_STOP | (arm == IMEM_HALT_NORMAL ? SP_SET_IRQ | SP_WSTATUS_SET_SIG2 : 0);
    sp_dmem[0x110 / 4] = 0;
    sp_dmem[0x114 / 4] = UINT32_MAX;
    *sp_pc = PROGRAM_OFFSET;
    sync_access();
    return sp_imem[g->stop_pc / 4 + 1];
}

__attribute__((cold)) bool accu_imem_halt_payload(const struct imem_halt_geometry *g, uint32_t *words)
{
    words[0] = sp_dmem[0x108 / 4];
    words[1] = sp_imem[g->stop_pc / 4 + 1];
    words[2] = sp_dmem[0x110 / 4];
    bool copied = imem_queue_output_matches(g->successor, &words[3], &words[4]);
    const uint32_t *tail = max_imem_source + (MAX_IMEM_ROWS - 1) * PROGRESS_STRIDE / 4;
    for (unsigned i = 0; i < PROGRESS_WIDTH / 4; ++i)
        copied &= sp_imem[i] == tail[i];
    return copied && words[0] == 1 && words[1] == ACTIVE_ORI(11, 0, IMEM_HALT_NEW);
}

void accu_imem_halt_replay(const struct imem_halt_geometry *g)
{
    enum { ENTRY = 0x4c0 };
    /* Capture the halted GPR before re-running the copied instruction.
     * If a CPU halt left a loop branch pending, route its target here too. */
    sp_imem[ENTRY / 4] = ACTIVE_SW(11, 0, 0x114);
    sp_imem[ENTRY / 4 + 1] = imem_dpc_jump(g->stop_pc + 4);
    sp_imem[ENTRY / 4 + 2] = 0;
    sp_imem[g->wait_pc / 4] = imem_dpc_jump(ENTRY);
    sp_imem[g->wait_pc / 4 + 1] = 0;
    *sp_pc = ENTRY;
    sync_access();
}

uint32_t accu_imem_halt_witness(uint32_t *adjacent)
{
    *adjacent = sp_dmem[0x114 / 4];
    return sp_dmem[0x110 / 4];
}

static void imem_queue_quiet(void)
{
    save_data(sp_dmem + 0xfc0 / 4, 1);
    restore.vi_control = vi_control[0];
    restore.have_vi_control = true;
    vi_control[0] = 0;
    uint32_t sr;
    __asm__ volatile("mfc0 %0,$12" : "=r"(sr));
    __asm__ volatile("mtc0 %0,$12; nop; nop; nop" :: "r"(sr & ~1u) : "memory");
}

enum {
    MIXED_MAILBOX_WORDS = 11, MIXED_CODE_WORDS = 31, MIXED_MIRROR_WORDS = 33, MIXED_GUARD = 0x69b47c23,
    MIXED_DMEM_FIRST = (MIXED_DMEM_LOCAL - 8) / 4,
    MIXED_DMEM_WORDS = MIXED_ROWS * 2 + 4,
    MIXED_SHORT_WORDS = ((MIXED_ROWS - 1) * MIXED_STRIDE + 16) / 4,
    MIXED_SHORT_OFFSET = (MAX_IMEM_SPAN + 8 + 15) & ~15,
};
static uint32_t mixed_dmem[MIXED_DMEM_WORDS]
    __attribute__((section(".gnu.linkonce.b.accu64_mixed_dmem")));
static uint32_t *mixed_source __attribute__((section(".gnu.linkonce.b.accu64_mixed_source")));
static bool mixed_saved __attribute__((section(".gnu.linkonce.b.accu64_mixed_saved")));

static void mixed_restore(void)
{
    accu_wrapping_imem_restore();
    if (sp_registers[STATUS] & SP_DMA_FLAGS)
        return;
    if (mixed_saved)
        for (unsigned i = 0; i < MIXED_DMEM_WORDS; ++i)
            sp_dmem[MIXED_DMEM_FIRST + i] = mixed_dmem[i];
    mixed_source = NULL;
    mixed_saved = false;
}

__attribute__((cold)) bool accu_mixed_imem_prepare(struct mixed_imem_geometry *g)
{
    const unsigned regs[] = {8, 9, 10, 11, 12, 13, 14};
    _Static_assert((int)MIXED_CODE_WORDS <= PROGRAM_WORDS, "Saved IMEM window");
    _Static_assert(MIXED_MAILBOX_WORDS + 1 <= DATA_WORDS, "Saved DMEM words and FC0");
    accu_on_cleanup(mixed_restore);
    max_imem_source = accu_expansion_workspace(ACCU_EXPANSION_BASE,
                                               MIXED_SHORT_OFFSET + MIXED_SHORT_WORDS * 4);
    if (!max_imem_source ||
        !save_wrapping_imem(regs, sizeof regs / sizeof *regs, MIXED_CODE_WORDS, 0, MIXED_MAILBOX_WORDS))
        return false;
    mixed_source = max_imem_source + MIXED_SHORT_OFFSET / 4;

    for (unsigned i = 0; i < MIXED_DMEM_WORDS; ++i)
        mixed_dmem[i] = sp_dmem[MIXED_DMEM_FIRST + i];
    mixed_saved = true;
    imem_queue_quiet();
    for (unsigned i = 0; i < MIXED_SHORT_WORDS; ++i)
        mixed_source[i] = 0x87e65d0fu;
    for (unsigned row = 0; row < MIXED_ROWS; ++row) {
        uint32_t *words = mixed_source + row * MIXED_STRIDE / 4;
        words[0] = 0xb1500000u | row;
        words[1] = 0xb2600000u | row;
    }

    data_cache_hit_writeback(mixed_source, MIXED_SHORT_WORDS * 4);
    const uint32_t first = (uintptr_t)max_imem_source & 0x007fffffu;
    const uint32_t next = (uintptr_t)mixed_source & 0x007fffffu;
    *g = (struct mixed_imem_geometry){
        first, first + MAX_IMEM_SPAN, next, next + (MIXED_ROWS - 1) * MIXED_STRIDE + 8,
    };
    return true;
}

__attribute__((cold)) void accu_mixed_imem_stage(const struct mixed_imem_geometry *g, bool late, unsigned local,
                                               bool reuse_primary)
{
    const bool mirror = local == MIXED_MIRROR_LOCAL;
    uint32_t code[MIXED_MIRROR_WORDS] = {
        0x8c080000, 0x3c0affff, ACTIVE_ORI(10, 10, 0xfffe), ACTIVE_ORI(9, 0, MAX_IMEM_LOCAL),
        ACTIVE_MTC0(9, MEM_ADDR), ACTIVE_MTC0(8, DRAM_ADDR), ACTIVE_MTC0(10, READ_LEN),
        ACTIVE_ORI(12, 0, 0x2547), ACTIVE_SW(12, 0, 0x0c),
        ACTIVE_MFC0(11, SP_DMA_BUSY_REG), late ? 0x1560fffe : 0, 0,
        0x8c080004, 0x8c090008, 0x3c0a4316, ACTIVE_MTC0(9, MEM_ADDR), ACTIVE_MTC0(8, DRAM_ADDR),
        ACTIVE_MFC0(11, STATUS), ACTIVE_MFC0(12, READ_LEN), ACTIVE_MFC0(13, WRITE_LEN),
        ACTIVE_MTC0(10, READ_LEN), ACTIVE_MFC0(14, STATUS),
        ACTIVE_SW(11, 0, 0x10), ACTIVE_MFC0(11, READ_LEN),
        ACTIVE_SW(12, 0, 0x14), ACTIVE_MFC0(12, WRITE_LEN),
        ACTIVE_SW(13, 0, 0x18), ACTIVE_SW(14, 0, 0x1c),
        ACTIVE_SW(11, 0, 0x20), ACTIVE_SW(12, 0, 0x24), 13,
    };

    const unsigned pc = mirror ? MIXED_MIRROR_PC : PROGRAM_OFFSET;
    const unsigned words = mirror ? MIXED_MIRROR_WORDS : MIXED_CODE_WORDS;
    if (mirror) {
        code[30] = ACTIVE_ORI(12, 0, 0x4268);
        code[31] = ACTIVE_SW(12, 0, 0x28);
        code[32] = 13;
    }
    if (!reuse_primary)
        stage_wrapping_imem_at(code, words, (MAX_IMEM_LOCAL & 0xfff) / 4, pc, words, 0, MAX_IMEM_ROWS);
    for (unsigned i = 0; i < words; ++i)
        sp_imem[pc / 4 + i] = code[i];

    for (unsigned i = 0; i < (mirror ? MIXED_MAILBOX_WORDS : MIXED_MAILBOX_WORDS - 1); ++i)
        sp_dmem[i] = UINT32_MAX;
    for (unsigned i = 0; i < MIXED_DMEM_WORDS; ++i)
        sp_dmem[MIXED_DMEM_FIRST + i] = MIXED_GUARD;
    sp_dmem[0] = g->first;
    sp_dmem[1] = g->next | (mirror ? 0 : 4);
    sp_dmem[2] = local | (mirror ? 0 : 5);
    sp_dmem[0xfc0 / 4] = 0;
    *sp_pc = pc;
    sync_access();
}

__attribute__((cold)) uint32_t accu_mixed_imem_payload(unsigned local, uint32_t *witness, uint32_t *payload)
{
    for (unsigned i = 0; i < 7; ++i)
        witness[i] = sp_dmem[3 + i];
    const uint32_t *tail = max_imem_source + (MAX_IMEM_ROWS - 1) * PROGRESS_STRIDE / 4;
    payload[0] = sp_imem[0x3f0 / 4];
    payload[1] = sp_imem[0x7c0 / 4];
    const bool same_bank = local & 0x1000;
    local &= 0xfff;

    volatile const uint32_t *bank = same_bank ? sp_imem : sp_dmem;
    payload[2] = bank[local / 4];
    payload[3] = bank[((local + MIXED_ROWS * 8 - 4) & 0xfff) / 4];
    payload[4] = sp_dmem[MIXED_DMEM_FIRST + 1];
    payload[5] = sp_dmem[MIXED_DMEM_FIRST + MIXED_DMEM_WORDS - 2];

    uint32_t failed = 0;
    for (unsigned i = 0; i < PROGRESS_WIDTH / 4; ++i) {
        unsigned primary = (i - (MAX_IMEM_LOCAL & 0xfff) / 4) & 1023u;
        unsigned next = (i - local / 4) & 1023u;
        uint32_t expected = same_bank && next < MIXED_ROWS * 2 ?
                            mixed_source[next / 2 * MIXED_STRIDE / 4 + next % 2] : tail[primary];
        if (sp_imem[i] != expected)
            failed |= 1;
    }

    for (unsigned i = 0; i < MIXED_DMEM_WORDS; ++i) {
        unsigned next = i - 2;
        uint32_t expected = !same_bank && next < MIXED_ROWS * 2 ?
                            mixed_source[next / 2 * MIXED_STRIDE / 4 + next % 2] : MIXED_GUARD;
        if (sp_dmem[MIXED_DMEM_FIRST + i] != expected)
            failed |= next < MIXED_ROWS * 2 ? 2 : 4;
    }
    return failed;
}

static bool imem_queue_reached(unsigned row, uint32_t base, uint32_t dram)
{
    return dram - base >= row * PROGRESS_STRIDE + PROGRESS_WIDTH / 4 && dram - base < MAX_IMEM_SPAN;
}

/* The cursor reads are sequential. Accept the local position anywhere
 * inside the two DRAM readings while the same descriptor owns the engine. */
static bool imem_queue_cursor(const struct rsp_progress_sample *s, unsigned local,
                              int before, int after, unsigned flags)
{
    if (before < 0 || after < before || (s->mem & ~0xff8u) != 0x1000)
        return false;
    unsigned offset = (s->mem - local - (unsigned)before) & 0xfffu;
    return (s->status_before & SP_DMA_FLAGS) == flags && offset <= (unsigned)(after - before);
}

static bool imem_queue_rows(const struct imem_queue_run *r, bool deferred)
{
    for (unsigned i = deferred ? IQ_MIDDLE_ROW : IQ_PREQUEUE; i <= IQ_LAST_ROW; ++i) {
        const struct rsp_progress_sample *s = &r->samples[i].sp;
        unsigned row = (s->dram_before - r->source) / PROGRESS_STRIDE;
        unsigned target = i == IQ_PREQUEUE ? 0 : iq_rows[i - IQ_FIRST_ROW];
        unsigned flags = i == IQ_PREQUEUE ? SP_STATUS_DMA_BUSY : SP_DMA_FLAGS;
        int before = max_imem_bytes(r->source, s->dram_before);
        int after = max_imem_bytes(r->source, s->dram_after);
        /* A bracket can enter the next row without changing descriptors. */
        if (row < target || row > target + (i != IQ_PREQUEUE ? 2 : 0) ||
            s->dram_after - r->source > row * PROGRESS_STRIDE + PROGRESS_STRIDE + PROGRESS_WIDTH ||
            !(s->status_after & SP_STATUS_DMA_BUSY) ||
            (i != IQ_PREQUEUE && (s->status_after & SP_DMA_FLAGS) != SP_DMA_FLAGS) ||
            !imem_queue_cursor(s, 0x1000, before, after, flags))
            return false;
    }
    return true;
}

static inline __attribute__((always_inline)) void imem_queue_run(struct imem_queue_run *r, bool irq,
                                                               unsigned words, struct imem_cursor_run *probe)
{
    const uint32_t limit = TICKS_FROM_MS(20);
    const uint32_t source = r->source = (uintptr_t)max_imem_source & 0x007fffffu;
    const uint32_t successor = r->successor = source + IQ_OFFSET;
    const unsigned flags = (irq ? SP_SET_BREAK_IRQ : SP_CLEAR_BREAK_IRQ) |
                           (probe ? SP_WSTATUS_CLEAR_SIG1 : 0);
    volatile uint32_t *mailbox = sp_dmem + 0x100 / 4;

    volatile const uint32_t *backing = scratch_uncached(successor);
    imem_queue_output_init();
    mailbox[0] = source;
    mailbox[1] = successor;
    mailbox[2] = UINT32_MAX;
    mailbox[3] = 0;
    sp_dmem[0xfc0 / 4] = 0;
    *sp_pc = PROGRAM_OFFSET;
    r->launch_current = irq_dpc[IRQ_DPC_CURRENT];
    r->launch_status = irq_dpc[IRQ_DPC_STATUS];

    const bool modern = probe && (accu_cursor_mode & 1u);
    uint32_t phase_start = 0;
    if (probe)
        mailbox[4] = UINT32_MAX;
    if (probe && !modern) {
        if (!wait_beam_line(BRANCH_PHASE - 2) || !wait_beam_line(BRANCH_PHASE)) {
            r->failed = 1;
            return;
        }
        phase_start = progress_count();
        probe->beam = vi_control[4];
    }
    sync_access();

    struct imem_queue_sample *samples = r->samples;
    const bool deferred = modern || (probe && probe->arm == IQ_WAIT);
    unsigned mark = deferred;
    uint32_t full_lo = 0, active_lo = 0, busy_lo = 0, irq_seen = 0;
    uint32_t start, resume = 0;
    if (modern) {
        struct imem_observer *o = &probe->observer;
        *o = (struct imem_observer){.period = probe->arm == IQ_WAIT ? 0 : accu_cursor_period,
                                   .delay = accu_cursor_delay,
                                   .cpu_pad = accu_cursor_pad | ((accu_cursor_mode & 16u) ? 0x100u : 0)};

        if (accu_cursor_mode & 32u) {
            o->cpu_pad |= 0x200u;
            *vi_control = 0x13016;
            sync_access();
        }
        accu_imem_observe(o);
        if (o->failure) {
            r->failed = 1;
            return;
        }
        start = o->stamps[2];
        phase_start = o->edge_hi;
        probe->beam = o->beam;
        resume = o->status & SP_DMA_FLAGS;
        full_lo = o->full_lo;
        active_lo = o->full_hi;
        busy_lo = o->busy_hi;
        irq_seen = o->irq & 1u;
        r->pending_word = backing[0];
    } else {
        start = progress_count();
        sp_registers[STATUS] = SP_RELEASE | SP_CLEAR_BROKE | SP_CLEAR_STEP | SP_ACK_IRQ |
                               SP_WSTATUS_CLEAR_SIG0 | flags;

        if (deferred) {
            while (progress_count() - start < IQ_WAIT_COUNT) {}
            resume = sp_registers[STATUS] & SP_DMA_FLAGS;
        }
    }
    static const uint32_t checkpoints[] = {16000, 88000, 137000};
    uint32_t lo;
    do {
        lo = progress_count() - start;

        uint32_t status = sp_registers[STATUS] & SP_DMA_FLAGS;
        uint32_t dram = sp_registers[DRAM_ADDR];
        irq_seen |= *mi_irq & 1u;
        if (status & SP_STATUS_DMA_BUSY)
            busy_lo = lo;
        if (status == SP_DMA_FLAGS) {
            if (!full_lo)
                full_lo = lo;
            active_lo = lo;
        }

        if (!deferred && !samples[IQ_PREQUEUE].sp.count_after &&
            ((status == SP_STATUS_DMA_BUSY && dram - source < PROGRESS_WIDTH) || lo >= 10000))
            imem_queue_sample(&samples[IQ_PREQUEUE], start, lo);
        if (mark < IQ_ROW_COUNT &&
            ((status == SP_DMA_FLAGS && imem_queue_reached(iq_rows[mark], source, dram)) ||
             (!probe && lo >= checkpoints[mark]))) {
            imem_queue_sample(&samples[IQ_FIRST_ROW + mark], start, lo);
            if (mark == 1)
                r->pending_word = backing[0];
            ++mark;
        }

        if (status == SP_STATUS_DMA_BUSY && !samples[IQ_SUCCESSOR].sp.count_after &&
            dram - successor < IQ_BYTES)
            imem_queue_sample(&samples[IQ_SUCCESSOR], start, lo);
        /* Leave DMEM alone until drain. A CPU read just before the RSP
         * launch can wait behind the whole transfer on hardware. */
        if (!status && dram == successor + IQ_BYTES && (busy_lo || lo >= limit / 2)) {
            imem_queue_sample(&samples[IQ_DRAIN], start, lo);
            break;
        }
    } while (lo < limit);

    r->full_lo = full_lo;
    r->active_lo = active_lo;
    r->busy_lo = busy_lo;
    r->irq_seen = irq_seen;
    r->full = mailbox[2];
    r->read_len = sp_registers[READ_LEN];
    r->write_len = sp_registers[WRITE_LEN];
    if (!samples[IQ_DRAIN].sp.count_after || mailbox[3] != successor) {
        r->failed = 1;
        return;
    }

    if (probe) {
        probe->phase_ticks = start - phase_start;
        probe->resume_flags = resume;
        probe->cursor = mailbox[4];
        probe->full = r->full;
        probe->full_lo = modern ? probe->observer.full_lo : r->full_lo;
        probe->full_hi = modern ? (probe->observer.full_hi ? probe->observer.full_hi :
                                  probe->observer.finish - start) : samples[IQ_FIRST_ROW].sp.count_after;
        probe->ri_after = *(volatile uint32_t *)0xa4700010u;
        probe->drain_hi = samples[IQ_DRAIN].sp.count_after;
    }
    /* Hold a drained, still-running RSP before requesting its BREAK. */
    while (progress_count() - start - samples[IQ_DRAIN].sp.count_after < 128)
        r->irq_seen |= *mi_irq & 1u;
    r->request = progress_count() - start;
    sp_registers[STATUS] = SP_WSTATUS_SET_SIG0;
    uint32_t last = r->request;
    do {
        if (irq ? (*mi_irq & 1u) : (sp_registers[STATUS] & SP_BROKE)) {
            imem_queue_sample(&samples[IQ_BREAK], start, last);
            break;
        }
        last = progress_count() - start;
    } while (last - r->request < limit);
    sp_registers[STATUS] = SP_ACK_IRQ;
    sync_access();
    r->ack = *mi_irq;

    const uint32_t *tail = max_imem_source + (MAX_IMEM_ROWS - 1) * PROGRESS_STRIDE / 4;
    for (unsigned i = 0; i < PROGRESS_WIDTH / 4; ++i)
        if (sp_imem[i] != tail[i])
            r->failed |= 2;
    if (!imem_queue_output_matches(successor, &r->first, &r->last))
        r->failed |= 2;

    const struct imem_queue_sample *drain = &samples[IQ_DRAIN], *brk = &samples[IQ_BREAK];
    if (r->irq_seen || (drain->mi & 1u) || !brk->sp.count_after || (brk->mi & 1u) != irq ||
        (brk->sp.status_after & (SP_HALT | SP_BROKE | SP_INTR_ON_BREAK | SP_DMA_FLAGS)) !=
            (SP_HALT | SP_BROKE | (irq ? SP_INTR_ON_BREAK : 0)) ||
        brk->pc != PROGRAM_OFFSET + words * 4 || (r->ack & 1u))
        r->failed |= 4;
    if ((drain->sp.status_after & (SP_HALT | SP_BROKE | SP_DMA_FLAGS)) ||
        drain->sp.mem != 0x1000 || drain->sp.dram_after != successor + IQ_BYTES)
        r->failed |= 8;

    for (unsigned i = deferred ? IQ_MIDDLE_ROW : IQ_PREQUEUE; i <= IQ_DRAIN; ++i) {
        const struct imem_queue_sample *s = &samples[i];
        if (!s->sp.count_after || (s->mi & 1u) || s->current != r->launch_current)
            r->failed |= 16;
    }
    if (r->full != 1 || r->pending_word != 0x5a5a5a5a ||
        (r->launch_status & 0x740u) || brk->current != r->launch_current || !imem_queue_rows(r, deferred))
        r->failed |= 16;

    const struct rsp_progress_sample *next = &samples[IQ_SUCCESSOR].sp;
    if (!r->active_lo || r->active_lo > next->count_before ||
        next->count_after - r->active_lo > IQ_MAX_PROMOTE_BRACKET ||
        !imem_queue_cursor(next, IQ_LOCAL, (int32_t)(next->dram_before - successor),
                           (int32_t)(next->dram_after - successor), SP_STATUS_DMA_BUSY) ||
        (next->status_after & SP_STATUS_DMA_FULL) || next->dram_after - successor > IQ_BYTES ||
        r->read_len != 0xff8 || r->write_len != 0xff8)
        r->failed |= 32;
    /* 393 scores its fixed collector's completion band. In 396 the cursor
     * is already latched before the C collector starts; collector cache
     * placement can change later DMA bandwidth without changing that score.
     * Require the common handoff, actual row witnesses and the hard timeout. */
    if (probe ? r->active_lo < IQ_WAIT_COUNT
              : (!accu_timing_at_least(r->active_lo, IQ_MIN_DRAIN) ||
                 !accu_timing_at_most(drain->sp.count_after, IQ_MAX_DRAIN)))
        r->failed |= 64;
}

__attribute__((cold, noinline)) static void imem_queue_trial(struct imem_queue_run *r, bool irq, unsigned words)
{
    imem_queue_run(r, irq, words, NULL);
}

__attribute__((cold, noinline)) static void imem_cursor_trial(struct imem_queue_run *r, unsigned words,
                                                             struct imem_cursor_run *probe)
{
    imem_queue_run(r, true, words, probe);
}

static void restore_imem_queue(void)
{
    accu_wrapping_imem_restore();
    memcpy(imem_queue_runs, imem_queue_work, sizeof imem_queue_runs);
}

__attribute__((cold)) void accu_rsp_imem_queue(struct accu_result *result)
{
    memset(imem_queue_runs, 0, sizeof imem_queue_runs);
    if (!claim_rsp(result, &restore.state))
        return;
    if (!acquire_max_imem_source()) {
        accu_skip(result, 2);
        return;
    }

    memset(imem_queue_work, 0, sizeof imem_queue_work);
    accu_on_cleanup(restore_imem_queue);
    const unsigned regs[] = {8, 9, 10};
    const unsigned words = accu_imem_queue_end - accu_imem_queue_begin;
    if (!save_wrapping_imem(regs, sizeof regs / sizeof *regs, words, 0x100, 4)) {
        accu_exact(result, 1, 0);
        return;
    }
    imem_queue_quiet();
    stage_wrapping_imem(accu_imem_queue_begin, words, 0, words, 0);

    uint32_t failed = 0;
    for (unsigned n = 0; n < OVERLAP_REPEATS; ++n) {
        for (unsigned i = 0; i < 2; ++i) {
            const unsigned arm = (n + i) & 1;
            struct imem_queue_run *r = &imem_queue_work[n][arm];
            write_program(accu_imem_queue_begin, words);
            imem_queue_trial(r, arm, words);
            failed |= r->failed;
            if (r->failed & 1) {
                accu_exact_scored(result, failed, 64);
                return;
            }
        }
    }

    accu_exact_scored(result, failed, 64);
}

extern const uint32_t accu_imem_cursor_begin[], accu_imem_cursor_end[];
extern const uint32_t accu_imem_cursor_control_begin[], accu_imem_cursor_control_end[];
extern const uint32_t accu_imem_cursor_sample[], accu_imem_cursor_publish[];

static void restore_wrapping_beam(void)
{
    *vi_control = 0;
    accu_wrapping_imem_restore();
    restore_beam_vi();
}

__attribute__((cold)) void accu_rsp_imem_cursor(struct accu_result *result)
{
    memset(imem_cursor_runs, 0, sizeof imem_cursor_runs);
    if (!claim_rsp(result, &restore.state))
        return;
    if ((accu_cursor_mode & 4u) &&
        (accu_imem_cursor_end - accu_imem_cursor_begin !=
             accu_imem_cursor_control_end - accu_imem_cursor_control_begin ||
         !accu_imem_programs_match(accu_imem_cursor_begin, accu_imem_cursor_control_begin,
                                  accu_imem_cursor_end - accu_imem_cursor_begin,
                                  accu_imem_cursor_sample - accu_imem_cursor_begin,
                                  accu_imem_cursor_publish - accu_imem_cursor_begin))) {
        accu_exact(result, 0x434f4445, 0); /* CODE: equal-PC control changed. */
        return;
    }
    if (accu_cursor_mode & 2u) {
        const uint32_t base = ACCU_EXPANSION_BASE + ((accu_cursor_mode & 8u) ? 0 : 0x2000);
        if (accu_cursor_offset >= ACCU_EXPANSION_FIXTURE_END - base) {
            accu_skip(result, 2);
            return;
        }
        max_imem_source = accu_expansion_workspace(base + accu_cursor_offset,
                                                   MAX_IMEM_SPAN + 8);
    } else {
        acquire_max_imem_source();
    }

    if (!max_imem_source) {
        accu_skip(result, 2);
        return;
    }
    accu_on_cleanup(accu_wrapping_imem_restore);
    const unsigned regs[] = {8, 9, 10, 11, 12};
    if (!save_wrapping_imem(regs, sizeof regs / sizeof *regs, 0, 0x100, 5)) {
        accu_exact(result, 1, 0);
        return;
    }
    save_data(sp_dmem + 0xfc0 / 4, 1);
    configure_branch_beam(restore_wrapping_beam);

    if (accu_cursor_mode & 32u) {
        /* H_START alone does not clear inherited vertical fetch state.
         * Cross a field with no visible vertical interval before observing. */
        vi_control[10] = 0x03ff0000;
        if (!wait_beam_line(0) || !wait_beam_line(2)) {
            accu_exact(result, 0x5649, 0);
            return;
        }
    }
    /* Blanking the horizontal window keeps scanout paused while the
     * VI counter remains available to align each release. */
    for (unsigned i = 0; i < 4; ++i)
        imem_cursor_vi[i] = vi_control[((const unsigned[]){0, 2, 6, 9})[i]];

    uint32_t failed = 0;
    for (unsigned n = 0; n < OVERLAP_REPEATS; ++n) {
        for (unsigned i = 0; i < IQ_ARMS; ++i) {
            unsigned arm = (n + i) % IQ_ARMS;
            struct imem_cursor_run *p = &imem_cursor_runs[n][arm];
            *p = (struct imem_cursor_run){.arm = arm, .bytes = -1};
            const uint32_t *control = accu_cursor_mode & 4u ? accu_imem_cursor_control_begin : accu_imem_queue_begin;
            const uint32_t *control_end = accu_cursor_mode & 4u ? accu_imem_cursor_control_end : accu_imem_queue_end;
            const uint32_t *code = arm == IQ_CONTROL ? control : accu_imem_cursor_begin;
            unsigned words = (arm == IQ_CONTROL ? control_end : accu_imem_cursor_end) - code;
            stage_wrapping_imem(code, words, 0, words, 0);
            write_program(code, words);
            struct imem_queue_run r = {0};
            imem_cursor_trial(&r, words, p);
            p->source = r.source;
            if (arm != IQ_CONTROL)
                p->bytes = max_imem_bytes(r.source, p->cursor);
            p->failed = r.failed;
            if ((accu_cursor_mode & 1u) &&
                !accu_imem_observer_valid(&p->observer, arm != IQ_CONTROL || (accu_cursor_mode & 4u)))
                p->failed |= 128;
            if ((p->beam & 0x3feu) != BRANCH_PHASE ||
                p->phase_ticks > ((accu_cursor_mode & 1u) ? accu_cursor_delay + 256 : 192) ||
                ((arm == IQ_WAIT || (accu_cursor_mode & 1u)) && p->resume_flags != SP_DMA_FLAGS) ||
                (arm == IQ_CONTROL && p->cursor != UINT32_MAX))
                p->failed |= 128;
#ifndef ACCU64_CURSOR_STUDY
            if (arm != IQ_CONTROL) {
                struct cpu_rsp_beam_bounds bounds = accu_imem_cursor_bounds(arm == IQ_WAIT);
                if (p->bytes < bounds.lower || p->bytes > bounds.upper)
                    p->failed |= 128;
            }
#endif
            failed |= p->failed << (arm * 8);
        }

        const struct imem_cursor_run *a = imem_cursor_runs[n];
        int32_t delta = a[IQ_WAIT].bytes - a[IQ_POLL].bytes;
        /* Bound the contrast using independent absolute-arm endpoints. */
#ifndef ACCU64_CURSOR_STUDY
        if (!accu_timing_in_range(delta, CPU_RSP_CURSOR_DELTA_MIN, CPU_RSP_CURSOR_DELTA_MAX))
            failed |= 1u << 24;
#else
        (void)delta;
#endif
    }
    accu_exact_scored(result, failed, 1u << 24);
}

__attribute__((cold)) void accu_rsp_imem_cursor_emit(struct text_chunk *chunk, overlap_text_line emit)
{
    unsigned id = SP_IMEM_CURSOR_ID;
    if (!imem_cursor_runs[0][0].source)
        return;
    emit(chunk, "ACCU64/1 CURSORCFG %u %u %u %u %u %u %u\n",id,accu_cursor_mode,
         accu_cursor_offset,accu_cursor_delay,accu_cursor_pad,accu_cursor_period,IMEM_OBSERVER_VERSION);
    emit(chunk, "ACCU64/1 IMEMCURSORVI %u %08x %u %u %08x\n", id,
         imem_cursor_vi[0], imem_cursor_vi[1], imem_cursor_vi[2], imem_cursor_vi[3]);

    for (unsigned n = 0; n < OVERLAP_REPEATS; ++n) {
        const struct imem_cursor_run *a = imem_cursor_runs[n];
        for (unsigned arm = 0; arm < IQ_ARMS; ++arm) {
            const struct imem_cursor_run *p = &a[arm];
            if (p->source)
                emit(chunk, "ACCU64/1 IMEMCURSOR %u %u %u %u %u %06x %08x %+d %u %u %u %u %x %x\n",
                     id, n, arm, p->beam, p->phase_ticks, p->source, p->cursor, p->bytes,
                     p->full, p->full_lo, p->full_hi, p->drain_hi, p->resume_flags, p->failed);
            if (p->source && (accu_cursor_mode & 1u)) {
                const uint32_t *o = (const void *)&p->observer;
                emit(chunk, "ACCU64/1 CURSOROBS %u %u %u", id,n,arm);
                for (unsigned i = 0; i < sizeof p->observer / 4; ++i)
                    emit(chunk, " %08" PRIx32, o[i]);
                emit(chunk, " %08" PRIx32 "\n", p->ri_after);
            }
        }

        if (a[IQ_WAIT].bytes >= 0 && a[IQ_POLL].bytes >= 0)
            emit(chunk, "ACCU64/1 IMEMCURSORDELTA %u %u %+d\n", id, n,
                 a[IQ_WAIT].bytes - a[IQ_POLL].bytes);
    }
}

static __attribute__((cold)) void imem_queue_emit_edges(unsigned id, unsigned repeat, unsigned arm,
                                                     const struct imem_queue_sample *samples, unsigned count,
                                                     struct text_chunk *chunk, overlap_text_line emit)
{
    const char *tag = id == SP_IMEM_QUEUE_ID ? "IMEMQUEUEEDGE" : "IMEMOFFEREDGE";
    for (unsigned i = 0; i < count; ++i) {
        const struct imem_queue_sample *s = &samples[i];
        if (s->sp.count_after)
            emit(chunk, "ACCU64/1 %s %u %u %u %u %u %u %03x %06x %04x %06x %03x %06x %02x %03x\n",
                 tag, id, repeat, arm, i, s->sp.count_before, s->sp.count_after, s->sp.status_before,
                 s->sp.dram_before, s->sp.mem, s->sp.dram_after, s->sp.status_after, s->current, s->mi, s->pc);
    }
}

__attribute__((cold)) void accu_rsp_imem_queue_emit(struct text_chunk *chunk, overlap_text_line emit)
{
    for (unsigned n = 0; n < OVERLAP_REPEATS; ++n)
        for (unsigned arm = 0; arm < 2; ++arm) {
            const struct imem_queue_run *r = &imem_queue_runs[n][arm];
            if (!r->source)
                continue;
            emit(chunk, "ACCU64/1 IMEMQUEUE %u %u %u %x %06x %06x %06x %03x %x %u %02x %02x %08x %08x %08x %08x\n",
                 SP_IMEM_QUEUE_ID, n, arm, r->failed, r->source, r->successor, r->launch_current, r->launch_status,
                 r->full, r->request, r->irq_seen, r->ack, r->read_len, r->write_len, r->first, r->last);
            emit(chunk, "ACCU64/1 IMEMQUEUETIME %u %u %u %u %u %u %08x\n",
                 SP_IMEM_QUEUE_ID, n, arm, r->full_lo, r->active_lo, r->busy_lo, r->pending_word);
            imem_queue_emit_edges(SP_IMEM_QUEUE_ID, n, arm, r->samples, IQ_SAMPLES, chunk, emit);
        }
}

enum {
    OFFER_EARLY = 0x080, OFFER_LATE = 0xf00,
    OFFER_LIST = 0x1a00, OFFER_BYTES = 16,
};
_Static_assert(OFFER_LIST >= IQ_OFFSET + IQ_BYTES + 8 &&
               OFFER_LIST + 2 * OFFER_BYTES <= PROGRESS_STRIDE, "DPC lists fit in the source gap");
enum { OFFER_QUEUE, OFFER_DRAIN, OFFER_BREAK, OFFER_SAMPLES };

struct imem_offer_run {
    struct imem_queue_sample samples[OFFER_SAMPLES];
    uint32_t source, successor, gate, offer, request, start, end, status, raw_before, raw_after;
    uint32_t before_busy, before_dram, after_dram, after_busy, fetched, offered_end, prior_full, after_full;
    uint32_t first, last, failed;
};
static struct imem_offer_run imem_offer_runs[OVERLAP_REPEATS][2]
    __attribute__((section(".gnu.linkonce.b.accu64_imem_offer")));

extern const uint32_t accu_imem_offer_begin[], accu_imem_offer_end[];

static void imem_offer_gate(volatile uint32_t *bank, unsigned pc, bool copied)
{
    bank[pc / 4] = copied ? 0x8c0c0130 : 0x8c0c0134; /* LW r12, selected list pointer. */
    bank[pc / 4 + 1] = 0x01c00008;                  /* JR r14. */
    bank[pc / 4 + 2] = 0;
}

static void imem_offer_ack_dp(void)
{
    *irq_mi_mode = 0x800;
    sync_access();
}

static void imem_offer_restore(void)
{
    restore_rsp();
    if (irq_dpc[IRQ_DPC_STATUS] & 0x740u)
        accu_rdp_wait_dp();
    accu_rdp_restore();
    if (!(sp_registers[STATUS] & SP_DMA_FLAGS) && !(irq_dpc[IRQ_DPC_STATUS] & 0x740u)) {
        max_imem_source = NULL;
    }
}

__attribute__((cold)) static void imem_offer_trial(struct imem_offer_run *r, unsigned arm, unsigned words)
{
    const uint32_t limit = TICKS_FROM_MS(20);
    const uint32_t base = r->source = (uintptr_t)max_imem_source & 0x007fffffu;
    const uint32_t successor = r->successor = base + IQ_OFFSET;
    const uint32_t list = base + OFFER_LIST;
    r->gate = arm ? OFFER_LATE : OFFER_EARLY;
    r->offer = list + arm * OFFER_BYTES;
    imem_queue_output_init();

    volatile uint32_t *mail = sp_dmem + 0x100 / 4;
    for (unsigned i = 0; i < 14; ++i)
        mail[i] = 0;
    mail[0] = base;
    mail[1] = successor;
    mail[4] = r->gate;
    mail[12] = list;
    mail[13] = list + OFFER_BYTES;
    sp_dmem[0xfc0 / 4] = 0;
    write_program(accu_imem_offer_begin, words);
    imem_offer_gate(sp_imem, OFFER_EARLY, false);
    imem_offer_gate(sp_imem, OFFER_LATE, false);
    imem_offer_ack_dp();
    *sp_pc = PROGRAM_OFFSET;
    sync_access();

    uint32_t start = progress_count();
    sp_registers[STATUS] = SP_RELEASE | SP_CLEAR_BROKE | SP_CLEAR_STEP | SP_ACK_IRQ |
                           SP_WSTATUS_CLEAR_SIG0 | SP_SET_BREAK_IRQ;
    uint32_t raw = 0;
    bool saw_busy = false;
    while (true) {
        uint32_t lo = progress_count() - start;
        unsigned status = sp_registers[STATUS] & SP_DMA_FLAGS;
        uint32_t dram = sp_registers[DRAM_ADDR];
        raw |= *mi_irq & 1u;
        saw_busy |= !!(status & SP_STATUS_DMA_BUSY);

        if (status == SP_DMA_FLAGS && !r->samples[OFFER_QUEUE].sp.count_after) {
            struct imem_queue_sample *const queue = &r->samples[OFFER_QUEUE];
            imem_queue_sample(queue, start, lo);
            /* A single early status read can show FULL before the offer.
             * Require the confirming read and keep looking if it disagrees. */
            if ((queue->sp.status_before & SP_DMA_FLAGS) != SP_DMA_FLAGS)
                queue->sp.count_after = 0;
        }
        if (!status && dram == successor + IQ_BYTES && (saw_busy || lo >= limit / 2)) {
            imem_queue_sample(&r->samples[OFFER_DRAIN], start, lo);
            break;
        }
        if (lo >= limit) {
            r->failed = 1;
            return;
        }
    }
    r->before_busy = mail[5];
    r->before_dram = mail[6];
    r->after_dram = mail[7];
    r->after_busy = mail[8];
    r->fetched = mail[9];
    r->offered_end = mail[10];
    r->prior_full = mail[11];
    r->after_full = mail[2];
    r->start = irq_dpc[IRQ_DPC_START];
    r->end = irq_dpc[IRQ_DPC_END];
    r->status = irq_dpc[IRQ_DPC_STATUS];
    r->raw_before = *mi_irq;

    if (mail[3] != successor) {
        r->failed = 1;
        return;
    }

    r->request = progress_count() - start;
    sp_registers[STATUS] = SP_WSTATUS_SET_SIG0;
    uint32_t lo = r->request;
    do {
        if (*mi_irq & 1u) {
            imem_queue_sample(&r->samples[OFFER_BREAK], start, lo);
            break;
        }
        lo = progress_count() - start;
    } while (lo - r->request < limit);
    sp_registers[STATUS] = SP_ACK_IRQ;
    sync_access();
    r->raw_after = *mi_irq;

    unsigned a = r->before_dram - base, b = r->after_dram - base;
    if (r->before_busy != 1 || r->after_busy != 1 || a < 0x600 || b < a ||
        b >= PROGRESS_WIDTH || (arm ? b >= r->gate : a < r->gate + 12))
        r->failed |= 2;
    const struct imem_queue_sample *queued = &r->samples[OFFER_QUEUE];
    if (r->prior_full || r->after_full != 1 || !queued->sp.count_after ||
        (queued->sp.status_before & SP_DMA_FLAGS) != SP_DMA_FLAGS)
        r->failed |= 4;
    if (r->fetched != r->offer || r->offered_end != r->offer + OFFER_BYTES ||
        r->start != r->offer || r->end != r->offered_end ||
        (r->status & 0x740u) || r->samples[OFFER_DRAIN].current != r->offered_end ||
        !(r->raw_before & IRQ_DP))
        r->failed |= 8;

    const struct imem_queue_sample *brk = &r->samples[OFFER_BREAK];
    if (raw || (r->raw_before & 1u) || !brk->sp.count_after ||
        (brk->mi & (IRQ_DP | 1u)) != (IRQ_DP | 1u) ||
        (r->raw_after & (IRQ_DP | 1u)) != IRQ_DP ||
        (brk->sp.status_after & (SP_HALT | SP_BROKE | SP_DMA_FLAGS)) != (SP_HALT | SP_BROKE) ||
        brk->pc != PROGRAM_OFFSET + 4 * words)
        r->failed |= 16;
    if (!imem_queue_output_matches(successor, &r->first, &r->last))
        r->failed |= 32;
}

__attribute__((cold)) void accu_rsp_imem_offer(struct accu_result *result)
{
    memset(imem_offer_runs, 0, sizeof imem_offer_runs);
    if (!claim_rsp(result, &restore.state) || !accu_rdp_claim(result))
        return;
    accu_on_cleanup(imem_offer_restore);
    if (!acquire_max_imem_source()) {
        accu_skip(result, 2);
        return;
    }

    const unsigned regs[] = {8, 9, 10, 11, 12, 13, 14};
    const unsigned words = accu_imem_offer_end - accu_imem_offer_begin;
    /* Full-bank IMEM backup covers the driver and both slots. */
    if (!save_wrapping_imem(regs, sizeof regs / sizeof *regs, 0, 0x100, 14)) {
        accu_exact(result, 1, 0);
        return;
    }
    imem_queue_quiet();

    stage_wrapping_imem(accu_imem_offer_begin, words, 0, words, 0);
    for (unsigned row = 0; row < MAX_IMEM_ROWS; ++row) {
        uint32_t *bank = max_imem_source + row * PROGRESS_STRIDE / 4;
        imem_offer_gate(bank, OFFER_EARLY, true);
        imem_offer_gate(bank, OFFER_LATE, true);
    }
    uint32_t *lists = max_imem_source + OFFER_LIST / 4;
    for (unsigned arm = 0; arm < 2; ++arm) {
        lists[4 * arm] = lists[4 * arm + 1] = lists[4 * arm + 3] = 0;
        lists[4 * arm + 2] = 0xe9000000; /* NOP, then FullSync. */
    }
    data_cache_hit_writeback(max_imem_source, MAX_IMEM_SPAN);

    uint32_t failed = 0;
    for (unsigned n = 0; n < OVERLAP_REPEATS; ++n)
        for (unsigned i = 0; i < 2; ++i) {
            const unsigned arm = (n + i) & 1;
            struct imem_offer_run *r = &imem_offer_runs[n][arm];
            imem_offer_trial(r, arm, words);
            failed |= r->failed;
            if (r->failed & 1u) {
                accu_exact(result, failed, 0);
                return;
            }
        }

    accu_exact(result, failed, 0);
}

__attribute__((cold)) void accu_rsp_imem_offer_emit(struct text_chunk *chunk, overlap_text_line emit)
{
    for (unsigned n = 0; n < OVERLAP_REPEATS; ++n)
        for (unsigned arm = 0; arm < 2; ++arm) {
            const struct imem_offer_run *r = &imem_offer_runs[n][arm];
            if (!r->source)
                continue;
            emit(chunk, "ACCU64/1 IMEMOFFER %u %u %u %x %06x %03x %06x %x %06x %06x %x %06x %06x %x %x\n",
                 SP_IMEM_OFFER_ID, n, arm, r->failed, r->source, r->gate, r->offer, r->before_busy,
                 r->before_dram, r->after_dram, r->after_busy, r->fetched, r->offered_end, r->prior_full, r->after_full);
            emit(chunk, "ACCU64/1 IMEMOFFEREND %u %u %u %u %06x %06x %03x %02x %02x %08x %08x\n",
                 SP_IMEM_OFFER_ID, n, arm, r->request, r->start, r->end, r->status, r->raw_before, r->raw_after,
                 r->first, r->last);
            const struct imem_queue_sample *queued = &r->samples[OFFER_QUEUE];
            if (queued->sp.count_after)
                emit(chunk, "ACCU64/1 IMEMOFFERQUEUE %u %u %u %+d %u %u\n",
                     SP_IMEM_OFFER_ID, n, arm, (int32_t)queued->current - (int32_t)r->offer,
                     (unsigned)!!(queued->mi & IRQ_DP), (unsigned)!!(queued->mi & 1u));
            else
                emit(chunk, "ACCU64/1 IMEMOFFERQUEUE %u %u %u UNOBSERVED\n",
                     SP_IMEM_OFFER_ID, n, arm);
            imem_queue_emit_edges(SP_IMEM_OFFER_ID, n, arm, r->samples, OFFER_SAMPLES, chunk, emit);
        }
}

enum {
    SLOT_PC = 0x7fc, SLOT_LISTS = 16, SLOT_WORDS = 4,
    SLOT_RESIDENT_FIRST = 16, SLOT_RESIDENT_SECOND = 64,
    SLOT_COPIED_FIRST = 32, SLOT_COPIED_SECOND = 128,
};
_Static_assert(OFFER_LIST + SLOT_LISTS * OFFER_BYTES <= PROGRESS_STRIDE,
               "Slot lists fit inside the primary source gap");

static const uint16_t imem_slot_targets[] = {0x580, 0x680, 0x700, 0x780, 0x800, 0x880, 0x980};

struct imem_slot_run {
    uint32_t base, target, failed;
    uint32_t dram_before, busy_before, dram_after, busy_after;
    uint32_t operand_first, operand_second, offer, end, full;
    struct imem_queue_sample queued, sp, dp;
    uint32_t payload_first, payload_last, ack;
};

static struct imem_slot_run imem_slot_runs[OVERLAP_REPEATS][sizeof imem_slot_targets / sizeof *imem_slot_targets]
    __attribute__((section(".gnu.linkonce.b.accu64_imem_slot")));

extern const uint32_t accu_imem_slot_begin[], accu_imem_slot_end[];
extern const uint32_t accu_imem_slot_resident[], accu_imem_slot_replacement[];

__attribute__((cold)) static void imem_slot_trial(struct imem_slot_run *r, unsigned target, unsigned words)
{
    const uint32_t base = r->base = (uintptr_t)max_imem_source & 0x007fffffu;
    const uint32_t successor = base + IQ_OFFSET;
    const uint32_t lists = base + OFFER_LIST;
    r->target = target;
    imem_queue_output_init();
    volatile uint32_t *mail = sp_dmem + 0x100 / 4;
    mail[0] = base;
    mail[1] = successor;
    mail[2] = base + target;
    mail[3] = lists;

    for (unsigned i = 4; i < 13; ++i)
        mail[i] = 0;
    write_program(accu_imem_slot_begin, words);
    for (unsigned i = 0; i < SLOT_WORDS; ++i)
        sp_imem[SLOT_PC / 4 + i] = accu_imem_slot_resident[i];
    imem_offer_ack_dp();
    *sp_pc = PROGRAM_OFFSET;
    sync_access();

    uint32_t start = progress_count();
    sp_registers[STATUS] = SP_RELEASE | SP_CLEAR_BROKE | SP_CLEAR_STEP | SP_ACK_IRQ | SP_SET_BREAK_IRQ;
    while (true) {
        uint32_t lo = progress_count() - start;
        uint32_t status = sp_registers[STATUS];
        uint32_t mi = *mi_irq;
        if ((status & SP_DMA_FLAGS) == SP_DMA_FLAGS && !r->queued.sp.count_after)
            imem_queue_sample(&r->queued, start, lo);
        if ((mi & IRQ_DP) && !r->dp.sp.count_after)
            imem_queue_sample(&r->dp, start, lo);

        if ((mi & 1u) && !r->sp.sp.count_after)
            imem_queue_sample(&r->sp, start, lo);
        if (r->sp.sp.count_after && r->dp.sp.count_after)
            break;
        if (lo >= TICKS_FROM_MS(20)) {
            r->failed = 1;
            return;
        }
    }

    r->dram_before = mail[4];
    r->busy_before = mail[5];
    r->dram_after = mail[6];
    r->busy_after = mail[7];
    r->operand_first = mail[8];
    r->operand_second = mail[9];
    r->offer = mail[10];
    r->end = mail[11];
    r->full = mail[12];

    const struct rsp_progress_sample *sp = &r->sp.sp;
    if (r->busy_before != 1 || r->busy_after != 1 || r->dram_before - base < target ||
        r->dram_after < r->dram_before || r->dram_after - base > PROGRESS_WIDTH)
        r->failed |= 2;
    if ((r->operand_first != SLOT_RESIDENT_FIRST && r->operand_first != SLOT_COPIED_FIRST) ||
        (r->operand_second != SLOT_RESIDENT_SECOND && r->operand_second != SLOT_COPIED_SECOND))
        r->failed |= 4;
    if (r->offer != lists + (r->operand_first | r->operand_second) ||
        r->end != r->offer + OFFER_BYTES ||
        irq_dpc[IRQ_DPC_START] != r->offer || irq_dpc[IRQ_DPC_END] != r->end ||
        irq_dpc[IRQ_DPC_CURRENT] != r->end || (irq_dpc[IRQ_DPC_STATUS] & 0x740u))
        r->failed |= 8;

    if (r->full != 1 || !r->queued.sp.count_after ||
        (sp->status_after & (SP_HALT | SP_BROKE | SP_DMA_FLAGS)) != (SP_HALT | SP_BROKE) ||
        r->sp.pc != PROGRAM_OFFSET + 4 * words ||
        sp->mem != 0x1000 || sp->dram_after != successor + IQ_BYTES)
        r->failed |= 16;
    if (!imem_queue_output_matches(successor, &r->payload_first, &r->payload_last))
        r->failed |= 32;
    for (unsigned i = 0; i < SLOT_WORDS; ++i)
        if (sp_imem[SLOT_PC / 4 + i] != accu_imem_slot_replacement[i])
            r->failed |= 32;

    sp_registers[STATUS] = SP_ACK_IRQ;
    sync_access();
    r->ack = *mi_irq;
    if ((r->ack & (IRQ_DP | 1u)) != IRQ_DP)
        r->failed |= 64;
}

__attribute__((cold)) void accu_rsp_imem_slot(struct accu_result *result)
{
    memset(imem_slot_runs, 0, sizeof imem_slot_runs);
    if (!claim_rsp(result, &restore.state) || !accu_rdp_claim(result))
        return;
    accu_on_cleanup(imem_offer_restore);
    if (!acquire_max_imem_source()) {
        accu_skip(result, 2);
        return;
    }

    const unsigned regs[] = {8, 9, 10, 11, 12, 13, 14};
    const unsigned words = accu_imem_slot_end - accu_imem_slot_begin;
    if (!save_wrapping_imem(regs, sizeof regs / sizeof *regs, 0, 0x100, 13)) {
        accu_exact(result, 1, 0);
        return;
    }
    imem_queue_quiet();

    stage_wrapping_imem(accu_imem_slot_begin, words, 0, words, 0);
    for (unsigned row = 0; row < MAX_IMEM_ROWS; ++row) {
        uint32_t *gate = max_imem_source + (row * PROGRESS_STRIDE + SLOT_PC) / 4;
        for (unsigned i = 0; i < SLOT_WORDS; ++i)
            gate[i] = accu_imem_slot_replacement[i];
    }
    uint32_t *lists = max_imem_source + OFFER_LIST / 4;
    for (unsigned arm = 0; arm < SLOT_LISTS; ++arm) {
        lists[4 * arm] = lists[4 * arm + 1] = lists[4 * arm + 3] = 0;
        lists[4 * arm + 2] = 0xe9000000; /* NOP, then FullSync. */
    }
    data_cache_hit_writeback(max_imem_source, MAX_IMEM_SPAN);

    uint32_t failed = 0;
    const unsigned arms = sizeof imem_slot_targets / sizeof *imem_slot_targets;
    for (unsigned n = 0; n < OVERLAP_REPEATS; ++n)
        for (unsigned i = 0; i < arms; ++i) {
            unsigned arm = n & 1 ? arms - 1 - i : i;
            struct imem_slot_run *r = &imem_slot_runs[n][arm];
            imem_slot_trial(r, imem_slot_targets[arm], words);
            /* Keep definite controls at the ends of the sweep. The interior
             * can cross the two instruction-fetch landmarks between reads. */
            if ((arm == 0 && (r->operand_first != SLOT_RESIDENT_FIRST ||
                              r->operand_second != SLOT_RESIDENT_SECOND)) ||
                (arm == arms - 1 && (r->operand_first != SLOT_COPIED_FIRST ||
                                     r->operand_second != SLOT_COPIED_SECOND)))
                r->failed |= 128;
            failed |= r->failed;
            if (r->failed & 1u) {
                accu_exact(result, failed, 0);
                return;
            }
        }

    accu_exact(result, failed, 0);
}

__attribute__((cold)) void accu_rsp_imem_slot_emit(struct text_chunk *chunk, overlap_text_line emit)
{
    for (unsigned n = 0; n < OVERLAP_REPEATS; ++n)
        for (unsigned arm = 0; arm < sizeof imem_slot_targets / sizeof *imem_slot_targets; ++arm) {
            const struct imem_slot_run *r = &imem_slot_runs[n][arm];
            if (!r->base)
                continue;
            emit(chunk, "ACCU64/1 IMEMSLOT %u %u %u %03x %06x %06x %u %06x %u %08x %08x %06x %06x %u %02x\n",
                 SP_IMEM_SLOT_ID, n, arm, r->target, r->base, r->dram_before, r->busy_before,
                 r->dram_after, r->busy_after, r->operand_first, r->operand_second, r->offer, r->end, r->full, r->failed);
            emit(chunk, "ACCU64/1 IMEMSLOTEDGE %u %u %u %u %u %06x %02x %u %u %06x %02x %u %u %06x %02x %02x %08x %08x\n",
                 SP_IMEM_SLOT_ID, n, arm, r->queued.sp.count_before, r->queued.sp.count_after, r->queued.current, r->queued.mi,
                 r->dp.sp.count_before, r->dp.sp.count_after, r->dp.current, r->dp.mi,
                 r->sp.sp.count_before, r->sp.sp.count_after, r->sp.sp.dram_after, r->sp.mi, r->ack,
                 r->payload_first, r->payload_last);
        }
}

enum { RETIRE_TAKEN, RETIRE_LINEAR, RETIRE_IDLE, RETIRE_MODES };
enum { RETIRE_POLL, RETIRE_WAIT, RETIRE_OBSERVERS };
enum retire_vi { RETIRE_VI_STOPPED, RETIRE_VI_BLANK, RETIRE_VI_SCANOUT, RETIRE_VI_STATES };
enum { RETIRE_ITERATIONS = 256, RETIRE_TAIL_PC = 0x200, RETIRE_RESUME_COUNT = 8500 };
enum { RETIRE_VI_H = 0x006c02ec, RETIRE_VI_V = 0x002501ff, RETIRE_VI_EMPTY = 0x03ff0000 };
static const unsigned imem_retire_lines[] = {96, BRANCH_PHASE, 320};
_Static_assert(sizeof imem_retire_lines / sizeof *imem_retire_lines == OVERLAP_REPEATS,
               "One VI half-line per retirement cohort");

struct imem_retire_run {
    uint32_t source, beam, phase, failed;
    uint32_t initial, cursor, checksum, counter, full;
    uint32_t first_status, full_lo, full_hi, promote_lo, promote_hi, drain_hi;
    uint32_t idle_lo, idle_hi, idle_status, idle_cursor, irq, ack;
    struct imem_queue_sample bands[2];
    int32_t bytes;
    uint32_t beam_end;
};

static struct imem_retire_run imem_retire_runs[RETIRE_VI_STATES][OVERLAP_REPEATS][RETIRE_MODES][RETIRE_OBSERVERS]
    __attribute__((section(".gnu.linkonce.b.accu64_imem_retire")));
struct imem_retire_warmup {
    uint32_t source, phase, full, drain, failed, ack;
    int32_t bytes;
};
static struct imem_retire_warmup imem_retire_layout ACCU_TRACE_LAYOUT;
static struct imem_retire_warmup *imem_retire_sample;
#define imem_retire_warmup (*imem_retire_sample)

extern const uint32_t accu_imem_retire_head[], accu_imem_retire_head_end[];
extern const uint32_t accu_imem_retire_taken[], accu_imem_retire_linear[], accu_imem_retire_idle[];
extern const uint32_t accu_imem_retire_exit[], accu_imem_retire_tail[], accu_imem_retire_tail_end[];

__attribute__((cold)) static void imem_retire_stage(unsigned mode)
{
    const unsigned head = accu_imem_retire_head_end - accu_imem_retire_head;
    const unsigned tail = accu_imem_retire_tail_end - accu_imem_retire_tail;
    const uint32_t *const body[] = {accu_imem_retire_taken, accu_imem_retire_linear, accu_imem_retire_idle};
    const unsigned iterations = mode == RETIRE_LINEAR ? RETIRE_ITERATIONS : 1;
    stage_wrapping_imem(accu_imem_retire_head, head, 0, head, 0);
    for (unsigned row = 0; row < MAX_IMEM_ROWS; ++row) {
        uint32_t *bank = max_imem_source + row * PROGRESS_STRIDE / 4;

        unsigned pc = PROGRAM_OFFSET / 4 + head;
        /* Sequential fetch wraps at 0x1000. Both paths use the same exit jump. */
        for (unsigned n = 0; n < iterations; ++n)
            for (unsigned j = 0; j < 3; ++j)
                bank[pc++ & 1023u] = body[mode][j];
        for (unsigned j = 0; j < 2; ++j)
            bank[pc++ & 1023u] = accu_imem_retire_exit[j];
        memcpy(bank + RETIRE_TAIL_PC / 4, accu_imem_retire_tail, tail * 4);
    }
    data_cache_hit_writeback(max_imem_source, MAX_IMEM_SPAN);
}

__attribute__((cold)) static void imem_retire_trial(struct imem_retire_run *r, unsigned mode,
                                                   unsigned observer, unsigned line, bool stop_vi)
{
    const uint32_t source = r->source = (uintptr_t)max_imem_source & 0x007fffffu;
    const uint32_t successor = source + IQ_OFFSET;
    const uint32_t limit = TICKS_FROM_MS(20);
    const bool idle = mode == RETIRE_IDLE;
    volatile uint32_t *mail = sp_dmem + 0x100 / 4;
    imem_queue_output_init();
    mail[0] = source;
    mail[1] = successor;

    for (unsigned n = 2; n < 8; ++n)
        mail[n] = UINT32_MAX;
    sp_dmem[0xfc0 / 4] = 0;
    for (unsigned n = 0; n < PROGRESS_WIDTH / 4; ++n)
        sp_imem[n] = max_imem_source[n];
    *sp_pc = PROGRAM_OFFSET;
    if (stop_vi) {
        *vi_control = BRANCH_VI_CONTROL;
        sync_access();
    }

    if (!wait_beam_line(line - 2) || !wait_beam_line(line)) {
        r->failed = 1;
        return;
    }
    const uint32_t phase = progress_count();
    r->beam = vi_control[4];
    if (stop_vi)
        *vi_control = 0;
    sync_access();

    const uint32_t start = progress_count();
    sp_registers[STATUS] = SP_RELEASE | SP_CLEAR_BROKE | SP_CLEAR_STEP | SP_ACK_IRQ | SP_SET_BREAK_IRQ;

    r->phase = start - phase;
    unsigned mark = 0;
    uint32_t clear = 0, pending = 0;
    bool resumed = !idle;
    bool first = true;
    for (uint32_t lo = 0; lo < limit; lo = progress_count() - start) {
        if (!resumed && lo >= RETIRE_RESUME_COUNT) {
            r->idle_lo = lo;
            r->idle_status = sp_registers[STATUS];
            r->idle_cursor = sp_registers[DRAM_ADDR];
            sp_registers[STATUS] = SP_RELEASE;
            r->idle_hi = progress_count() - start;
            resumed = true;
        }

        if (observer == RETIRE_WAIT && lo < IQ_WAIT_COUNT)
            continue;

        uint32_t status = sp_registers[STATUS];
        uint32_t dram = sp_registers[DRAM_ADDR];
        if (first) {
            r->first_status = status;
            first = false;
        }
        if ((status & SP_DMA_FLAGS) == SP_DMA_FLAGS) {
            if (!r->full_hi) {
                r->full_lo = clear;
                r->full_hi = progress_count() - start;
            }
            pending = lo;
        } else if (!r->full_hi) {
            clear = lo;
        } else if (!r->promote_hi && dram - successor <= IQ_BYTES) {
            r->promote_lo = pending;
            r->promote_hi = progress_count() - start;
        }

        /* Derive the deadline in a register. A table at the live result's
         * D-cache index can make this poll itself contend with SP DMA. */
        if (mark < 2 && lo >= (UINT32_C(32768) << mark)) {
            imem_queue_sample(&r->bands[mark], start, lo);
            ++mark;
        }
        /* The prelude can still expose the preceding trial's terminal cursor. */
        if ((r->full_hi || (status & SP_BROKE)) &&
            !(status & SP_DMA_FLAGS) && dram == successor + IQ_BYTES) {
            if (!r->drain_hi)
                r->drain_hi = progress_count() - start;
            if (status & SP_BROKE)
                break;
        }
    }

    r->irq = *mi_irq;
    r->full = mail[2];
    r->cursor = mail[4];
    r->checksum = mail[5];
    r->counter = mail[6];
    r->initial = mail[7];
    r->bytes = max_imem_bytes(source, r->cursor);
    if (!r->drain_hi || mail[3] != successor || !(r->irq & 1u))
        r->failed |= 1;

    if ((r->beam & 0x3feu) != line || r->phase > 192 ||
        r->checksum != (mode == RETIRE_LINEAR ? 0u : 0x4a3cu) ||
        r->counter != (idle ? RETIRE_ITERATIONS : 0))
        r->failed |= 2;
    if (!stop_vi) {
        r->beam_end = vi_control[4];
        const unsigned end = r->beam_end & 0x3feu;
        /* The same aperture covers the complete sample in both running modes. */
        if (*vi_control != BRANCH_VI_CONTROL || end <= line || end >= (RETIRE_VI_V & 0x3ffu))
            r->failed |= 2;
    }

    const int initial = max_imem_bytes(source, r->initial);
    const int idle_pos = max_imem_bytes(source, r->idle_cursor);
    if (idle && ((r->idle_status & (SP_HALT | SP_BROKE | SP_DMA_FLAGS)) != (SP_HALT | SP_STATUS_DMA_BUSY) ||
                 initial < 0 || idle_pos <= initial || r->bytes < idle_pos))
        r->failed |= 4;
    if (r->full != 1 || !r->full_hi || r->bytes <= initial || initial < 0 ||
        r->bytes >= (int)(MAX_IMEM_ROWS * PROGRESS_WIDTH) ||
        (observer == RETIRE_WAIT && (r->first_status & SP_DMA_FLAGS) != SP_DMA_FLAGS))
        r->failed |= 8;

    int prev = r->bytes;
    for (unsigned n = 0; n < 2; ++n) {
        const struct rsp_progress_sample *s = &r->bands[n].sp;
        int before = max_imem_bytes(source, s->dram_before);
        int after = max_imem_bytes(source, s->dram_after);
        if (!s->count_after || before <= prev ||
            !imem_queue_cursor(s, 0x1000, before, after, SP_DMA_FLAGS) ||
            (s->status_after & SP_DMA_FLAGS) != SP_DMA_FLAGS)
            r->failed |= 16;
        prev = after;
    }

    uint32_t first_word, last_word;
    const uint32_t *last = max_imem_source + (MAX_IMEM_ROWS - 1) * PROGRESS_STRIDE / 4;
    if (!r->promote_hi || sp_registers[MEM_ADDR] != 0x1000 ||
        !imem_queue_output_matches(successor, &first_word, &last_word))
        r->failed |= 32;
    for (unsigned i = 0; i < PROGRESS_WIDTH / 4; ++i)
        if (sp_imem[i] != last[i])
            r->failed |= 32;
    sp_registers[STATUS] = SP_ACK_IRQ;
    sync_access();
    r->ack = *mi_irq;

    if (r->ack & 1u)
        r->failed |= 32;
}

static void restore_imem_retire_scanout(void)
{
    accu_vi_stop_scanout();
    accu_wrapping_imem_restore();
    restore_beam_vi();
}

__attribute__((cold)) static void imem_retire(struct accu_result *result, enum retire_vi vi)
{
    imem_retire_sample = accu_trace_work(&imem_retire_layout, sizeof imem_retire_layout);
    imem_retire_warmup.source = 0;
    struct imem_retire_run (*const runs)[RETIRE_MODES][RETIRE_OBSERVERS] = imem_retire_runs[vi];
    const bool stop_vi = vi == RETIRE_VI_STOPPED;
    if (stop_vi)
        imem_retire_warmup.source = 0;
    memset(runs, 0, sizeof imem_retire_runs[vi]);

    if (!claim_rsp(result, &restore.state))
        return;
    if (!acquire_max_imem_source()) {
        accu_skip(result, 2);
        return;
    }
    accu_on_cleanup(accu_wrapping_imem_restore);
    const unsigned regs[] = {8, 9, 10, 11, 12, 13, 14};
    if (!save_wrapping_imem(regs, sizeof regs / sizeof *regs, 0, 0x100, 8)) {
        accu_exact(result, 1, 0);
        return;
    }
    save_data(sp_dmem + 0xfc0 / 4, 1);
    configure_branch_beam(stop_vi ? restore_wrapping_beam : restore_imem_retire_scanout);

    if (stop_vi) {
        /* Cross a vertically empty field to clear inherited video fetches.
         * Each trial then stops VI after beam alignment and before SP release. */
        vi_control[10] = RETIRE_VI_EMPTY;
        sync_access();
        if (!wait_beam_line(BRANCH_PHASE) || !wait_beam_line(0) || !wait_beam_line(2)) {
            accu_exact(result, 0x5649, 0);
            return;
        }
        /* Run the initial observer at the address it will use in the
         * measured visit. This fixes its incoming cache and DMA history. */
        struct imem_retire_run *const warm = &runs[0][RETIRE_TAKEN][RETIRE_POLL];
        imem_retire_stage(RETIRE_TAKEN);
        imem_retire_trial(warm, RETIRE_TAKEN, RETIRE_POLL, BRANCH_PHASE, true);
        imem_retire_warmup.source = warm->source;
        imem_retire_warmup.phase = warm->phase;
        imem_retire_warmup.bytes = warm->bytes;
        imem_retire_warmup.full = warm->full_hi;
        imem_retire_warmup.drain = warm->drain_hi;
        imem_retire_warmup.failed = warm->failed;
        imem_retire_warmup.ack = warm->ack;

        if (warm->failed) {
            accu_exact(result, warm->failed, 0);
            return;
        }
        memset(warm, 0, sizeof *warm);
    } else {
        const uint32_t vertical = vi == RETIRE_VI_SCANOUT ? RETIRE_VI_V : RETIRE_VI_EMPTY;
        memset(beam_scanout, 0, sizeof beam_scanout);
        data_cache_hit_writeback(beam_scanout, sizeof beam_scanout);

        const uint32_t origin = (uintptr_t)beam_scanout & 0x1fffffffu;
        if (!accu_vi_start_scanout(BRANCH_VI_CONTROL, RETIRE_VI_H, vertical) ||
            vi_control[1] != origin || vi_control[2] != 320 ||
            vi_control[9] != RETIRE_VI_H || vi_control[10] != vertical) {
            accu_exact(result, 0x5649, 0);
            return;
        }
    }

    uint32_t failed = 0;
    int32_t min_delta = INT32_MAX;
    for (unsigned n = 0; n < OVERLAP_REPEATS; ++n) {
        const unsigned line = stop_vi ? BRANCH_PHASE : imem_retire_lines[n];
        for (unsigned i = 0; i < RETIRE_MODES; ++i) {
            unsigned mode = (n + i) % RETIRE_MODES;
            imem_retire_stage(mode);
            for (unsigned j = 0; j < RETIRE_OBSERVERS; ++j) {
                unsigned observer = (n + j) % RETIRE_OBSERVERS;
                struct imem_retire_run *r = &runs[n][mode][observer];
                imem_retire_trial(r, mode, observer, line, stop_vi);
                failed |= r->failed << (6 * mode);
                if (r->failed & 1u) {
                    accu_exact(result, failed, 0);
                    return;
                }
            }
        }

        for (unsigned observer = 0; observer < RETIRE_OBSERVERS; ++observer) {
            const int taken = runs[n][RETIRE_TAKEN][observer].bytes;
            const int linear = runs[n][RETIRE_LINEAR][observer].bytes;
            const int delta = taken - linear;
            /* Compare the schedules at a matched CPU observation cadence. */
            if (taken < 0 || linear < 0)
                failed |= 1u << (6 * RETIRE_MODES);
            else if (stop_vi)
                (void)accu_timing_in_range(delta, 1024, 3328);
            if (delta < min_delta)
                min_delta = delta;
        }
    }
    if (failed || stop_vi)
        accu_exact(result, failed, 0);
    else
        accu_observe(result, min_delta);
}

void accu_rsp_imem_retire(struct accu_result *result)
{
    imem_retire(result, RETIRE_VI_STOPPED);
}

void accu_rsp_imem_retire_blank(struct accu_result *result)
{
    imem_retire(result, RETIRE_VI_BLANK);
}

void accu_rsp_imem_retire_scanout(struct accu_result *result)
{
    imem_retire(result, RETIRE_VI_SCANOUT);
}

__attribute__((cold)) void accu_rsp_imem_retire_emit(unsigned id, struct text_chunk *chunk, overlap_text_line emit)
{
    const enum retire_vi vi = id == SP_IMEM_RETIRE_SCANOUT_ID ? RETIRE_VI_SCANOUT :
                              id == SP_IMEM_RETIRE_BLANK_ID ? RETIRE_VI_BLANK : RETIRE_VI_STOPPED;
    if (vi == RETIRE_VI_STOPPED && imem_retire_warmup.source)
        emit(chunk, "ACCU64/1 IMEMRETIREWARM %u %06x %u %+d %u %u %02x %02x\n", id,
             imem_retire_warmup.source, imem_retire_warmup.phase, imem_retire_warmup.bytes,
             imem_retire_warmup.full, imem_retire_warmup.drain, imem_retire_warmup.ack,
             imem_retire_warmup.failed);

    for (unsigned n = 0; n < OVERLAP_REPEATS; ++n) {
        const struct imem_retire_run (*r)[RETIRE_OBSERVERS] = imem_retire_runs[vi][n];
        for (unsigned mode = 0; mode < RETIRE_MODES; ++mode) {
            for (unsigned observer = 0; observer < RETIRE_OBSERVERS; ++observer) {
                const struct imem_retire_run *p = &r[mode][observer];
                if (!p->source)
                    continue;
                emit(chunk, "ACCU64/1 IMEMRETIRE %u %u %u %u %06x %u %u %06x %06x %+d %04x %u %u %02x\n",
                     id, n, mode, observer, p->source, p->beam, p->phase, p->initial, p->cursor,
                     p->bytes, p->checksum, p->counter, p->full, p->failed);
                if (vi != RETIRE_VI_STOPPED)
                    emit(chunk, "ACCU64/1 IMEMRETIREBEAM %u %u %u %u %u %u\n",
                         id, n, mode, observer, imem_retire_lines[n], p->beam_end);
                emit(chunk, "ACCU64/1 IMEMRETIRETIME %u %u %u %u %03x %u %u %u %u %u %03x %06x %u %u %02x %02x\n",
                     id, n, mode, observer, p->first_status, p->full_lo, p->full_hi, p->promote_lo, p->promote_hi,
                     p->drain_hi, p->idle_status, p->idle_cursor, p->idle_lo, p->idle_hi, p->irq, p->ack);
                for (unsigned k = 0; k < 2; ++k) {
                    const struct rsp_progress_sample *s = &p->bands[k].sp;
                    if (s->count_after)
                        emit(chunk, "ACCU64/1 IMEMRETIREBW %u %u %u %u %u %u %u %03x %06x %04x %06x %03x\n",
                             id, n, mode, observer, k, s->count_before, s->count_after, s->status_before,
                             s->dram_before, s->mem, s->dram_after, s->status_after);
                }
            }
            if (r[mode][RETIRE_POLL].bytes >= 0 && r[mode][RETIRE_WAIT].bytes >= 0 &&
                r[mode][RETIRE_POLL].source && r[mode][RETIRE_WAIT].source)
                emit(chunk, "ACCU64/1 IMEMRETIREOBSERVER %u %u %u %+d\n",
                     id, n, mode, r[mode][RETIRE_WAIT].bytes - r[mode][RETIRE_POLL].bytes);
        }

        for (unsigned observer = 0; observer < RETIRE_OBSERVERS; ++observer)
            if (r[RETIRE_LINEAR][observer].bytes >= 0 && r[RETIRE_TAKEN][observer].bytes >= 0 &&
                r[RETIRE_LINEAR][observer].source && r[RETIRE_TAKEN][observer].source)
                emit(chunk, "ACCU64/1 IMEMRETIREPAIR %u %u %u %+d\n",
                     id, n, observer, r[RETIRE_TAKEN][observer].bytes - r[RETIRE_LINEAR][observer].bytes);
    }
}

enum { FETCH_UNTAKEN, FETCH_TAKEN, FETCH_REDIRECT, FETCH_ARMS };
enum { FETCH_LANES = 2, FETCH_MODES = 2 };
enum { FETCH_ITERATIONS = 2048, FETCH_WAIT = 12000, FETCH_SAMPLE_PERIOD = 96 };

struct imem_branch_run {
    uint32_t source, beam, instruction_pc, instruction, break_pc, work;
    uint32_t busy_before, cursor, busy_after;
    uint32_t irq_lo, irq_hi, mi, pc, ack, final_status, final_mem, final_dram, failed;
    struct rsp_progress_sample before, after;
    int32_t bytes;
};
static struct imem_branch_run imem_branch_runs[OVERLAP_REPEATS][FETCH_LANES][FETCH_MODES][FETCH_ARMS]
    __attribute__((section(".gnu.linkonce.b.accu64_imem_branch")));

extern const uint32_t accu_imem_branch0[], accu_imem_branch_end0[], accu_imem_branch_slot0[];
extern const uint32_t accu_imem_branch1[], accu_imem_branch_end1[], accu_imem_branch_slot1[];

static bool imem_branch_active_cursor(const struct imem_branch_run *r)
{
    return r->busy_before == 1 && r->busy_after == 1 && r->bytes > 0 &&
           r->bytes < (int)(MAX_IMEM_ROWS * PROGRESS_WIDTH);
}

static void imem_branch_sample(struct rsp_progress_sample *s, uint32_t start)
{
    s->count_before = progress_count() - start;
    s->status_before = sp_registers[STATUS];
    s->dram_before = sp_registers[DRAM_ADDR];
    s->mem = sp_registers[MEM_ADDR];
    s->dram_after = sp_registers[DRAM_ADDR];
    s->status_after = sp_registers[STATUS];
    s->count_after = progress_count() - start;
}

__attribute__((cold)) static void imem_branch_trial(struct imem_branch_run *r, unsigned arm, bool dma)
{
    const uint32_t source = r->source = (uintptr_t)max_imem_source & 0x007fffffu;
    const uint32_t limit = TICKS_FROM_MS(20);
    volatile uint32_t *mail = sp_dmem + 0x100 / 4;
    mail[0] = source;
    mail[1] = dma;
    mail[2] = arm != FETCH_UNTAKEN;
    for (unsigned i = 3; i < 7; ++i)
        mail[i] = UINT32_MAX;
    sp_dmem[0xfc0 / 4] = 0;

    for (unsigned i = 0; i < PROGRESS_WIDTH / 4; ++i)
        sp_imem[i] = max_imem_source[i];
    *sp_pc = PROGRAM_OFFSET;
    sync_access();
    if (!wait_beam_line(BRANCH_PHASE - 2) || !wait_beam_line(BRANCH_PHASE)) {
        r->failed = 1;
        return;
    }

    r->beam = vi_control[4];
    const uint32_t start = progress_count();
    sp_registers[STATUS] = SP_RELEASE | SP_CLEAR_BROKE | SP_CLEAR_STEP | SP_ACK_IRQ | SP_SET_BREAK_IRQ;
    while (progress_count() - start < FETCH_WAIT) {}
    imem_branch_sample(&r->before, start);
    for (uint32_t next = FETCH_WAIT; next < limit; next += FETCH_SAMPLE_PERIOD) {
        uint32_t lo;
        do {
            lo = progress_count() - start;
        } while (lo < next);
        r->mi = *mi_irq;

        if (r->mi & 1u) {
            r->irq_hi = progress_count() - start;
            break;
        }
        r->irq_lo = lo;
    }
    imem_branch_sample(&r->after, start);
    r->pc = *sp_pc;
    r->busy_before = mail[3];
    r->cursor = mail[4];
    r->busy_after = mail[5];
    r->work = mail[6];
    r->bytes = dma ? max_imem_bytes(source, r->cursor) : -1;

    const unsigned break_flags = SP_HALT | SP_BROKE | SP_INTR_ON_BREAK;
    if (!r->irq_hi || (r->after.status_after & break_flags) != break_flags || r->pc != r->break_pc) {
        r->failed = 1;
        return;
    }
    uint32_t expected_work = FETCH_ITERATIONS | (arm == FETCH_REDIRECT ? 0x8000u : 0x4000u);
    if (r->beam != BRANCH_PHASE || !r->irq_lo || r->work != expected_work ||
        (r->before.status_before & (SP_HALT | SP_BROKE)))
        r->failed |= 2;

    if (dma) {
        const struct rsp_progress_sample *brackets[] = {&r->before, &r->after};
        int before[2], after[2];
        for (unsigned i = 0; i < 2; ++i) {
            const struct rsp_progress_sample *s = brackets[i];
            before[i] = max_imem_bytes(source, s->dram_before);
            after[i] = max_imem_bytes(source, s->dram_after);
            if (!imem_queue_cursor(s, 0x1000, before[i], after[i], SP_STATUS_DMA_BUSY) ||
                (s->status_after & SP_DMA_FLAGS) != SP_STATUS_DMA_BUSY)
                r->failed |= 4;
        }

        if (!imem_branch_active_cursor(r) || after[0] > r->bytes || before[1] < r->bytes)
            r->failed |= 4;
    } else if (r->busy_before || r->busy_after ||
               ((r->before.status_before | r->after.status_after) & SP_DMA_FLAGS)) {
        r->failed |= 4;
    }

    do {
        r->final_status = sp_registers[STATUS];
    } while ((r->final_status & SP_DMA_FLAGS) && progress_count() - start < limit);
    if (r->final_status & SP_DMA_FLAGS) {
        r->failed |= 1;
        return;
    }
    r->final_mem = sp_registers[MEM_ADDR];
    r->final_dram = sp_registers[DRAM_ADDR];

    const uint32_t *expected = max_imem_source + (dma ? MAX_IMEM_SPAN - PROGRESS_WIDTH : 0) / 4;
    if (dma && (r->final_mem != 0x1000 || r->final_dram != source + MAX_IMEM_SPAN))
        r->failed |= 8;
    for (unsigned i = 0; i < PROGRESS_WIDTH / 4; ++i)
        if (sp_imem[i] != expected[i])
            r->failed |= 8;
    sp_registers[STATUS] = SP_ACK_IRQ;
    sync_access();
    r->ack = *mi_irq;

    if (r->ack & 1u)
        r->failed |= 8;
}

/* Both clock bounds include the uncertainty from the two sampled MI edges. */
static bool imem_branch_timing(const struct imem_branch_run *base, const struct imem_branch_run *r,
                               int min, int max)
{
    return (base->irq_lo && r->irq_lo && accu_timing_at_least((int32_t)r->irq_lo - (int32_t)base->irq_hi, min) &&
            accu_timing_at_most((int32_t)r->irq_hi - (int32_t)base->irq_lo, max));
}

__attribute__((cold)) void accu_rsp_imem_branch(struct accu_result *result)
{
    accu_timing_relative();
    memset(imem_branch_runs, 0, sizeof imem_branch_runs);
    if (!claim_rsp(result, &restore.state))
        return;
    if (!acquire_max_imem_source()) {
        accu_skip(result, 2);
        return;
    }
    accu_on_cleanup(accu_wrapping_imem_restore);

    const unsigned regs[] = {8, 9, 10, 11, 12, 13, 15};
    _Static_assert(sizeof regs / sizeof *regs <= REGISTER_COUNT, "RSP register backup capacity");
    if (!save_wrapping_imem(regs, sizeof regs / sizeof *regs, 0, 0x100, 7)) {
        accu_exact(result, 1, 0);
        return;
    }
    save_data(sp_dmem + 0xfc0 / 4, 1);
    configure_branch_beam(restore_wrapping_beam);

    const uint32_t *const code[] = {accu_imem_branch0, accu_imem_branch1};
    const uint32_t *const end[] = {accu_imem_branch_end0, accu_imem_branch_end1};
    const uint32_t *const slot[] = {accu_imem_branch_slot0, accu_imem_branch_slot1};
    uint32_t failed = 0;
    for (unsigned lane = 0; lane < FETCH_LANES; ++lane) {
        unsigned words = end[lane] - code[lane];
        unsigned index = slot[lane] - code[lane];
        for (unsigned redirect = 0; redirect < 2; ++redirect) {
            /* The alternate target is two words past the same-address target. */
            uint32_t instruction = *slot[lane] + redirect * 2;
            stage_wrapping_imem(code[lane], words, 0, index, instruction);
            for (unsigned n = 0; n < OVERLAP_REPEATS; ++n) {
                for (unsigned i = 0; i < FETCH_MODES; ++i) {
                    unsigned dma = (n + i) & 1;
                    for (unsigned j = 0; j < (redirect ? 1u : 2u); ++j) {
                        unsigned arm = redirect ? FETCH_REDIRECT : (n + j) & 1;
                        struct imem_branch_run *r = &imem_branch_runs[n][lane][dma][arm];
                        r->instruction_pc = PROGRAM_OFFSET + index * 4;
                        r->instruction = instruction;
                        r->break_pc = PROGRAM_OFFSET + words * 4;
                        imem_branch_trial(r, arm, dma);
                        failed |= r->failed << (4 * arm + 12 * dma);
                        if (r->failed & 1u) {
                            accu_exact_scored(result, failed, UINT32_C(0x0f000000));
                            return;
                        }
                    }
                }
            }
        }
    }
    /* Paired bands cover both qualified instruction lanes and observation brackets. */
    for (unsigned n = 0; n < OVERLAP_REPEATS; ++n)
        for (unsigned lane = 0; lane < FETCH_LANES; ++lane) {
            const struct imem_branch_run *idle = imem_branch_runs[n][lane][0];
            const struct imem_branch_run *active = imem_branch_runs[n][lane][1];
            if (!imem_branch_timing(&idle[FETCH_UNTAKEN], &idle[FETCH_TAKEN], 1152, 1920) ||
                !imem_branch_timing(&idle[FETCH_TAKEN], &idle[FETCH_REDIRECT], -256, 256))
                failed |= 1u << 24;
            if (!imem_branch_timing(&active[FETCH_UNTAKEN], &active[FETCH_TAKEN], 896, 2240) ||
                !imem_branch_timing(&active[FETCH_TAKEN], &active[FETCH_REDIRECT], -384, 384))
                failed |= 1u << 25;
            if (imem_branch_active_cursor(&active[FETCH_UNTAKEN]) &&
                imem_branch_active_cursor(&active[FETCH_TAKEN])) {
                int advance = active[FETCH_TAKEN].bytes - active[FETCH_UNTAKEN].bytes;
                if (!accu_timing_in_range(advance, 8192, 18432))
                    failed |= 1u << 26;
            }
            if (imem_branch_active_cursor(&active[FETCH_TAKEN]) &&
                imem_branch_active_cursor(&active[FETCH_REDIRECT])) {
                int advance = active[FETCH_REDIRECT].bytes - active[FETCH_TAKEN].bytes;
                if (!accu_timing_in_range(advance, -3072, 3072))
                    failed |= 1u << 27;
            }
        }

    accu_exact_scored(result, failed, UINT32_C(0x0f000000));
}

__attribute__((cold)) void accu_rsp_imem_branch_emit(struct text_chunk *chunk, overlap_text_line emit)
{
    const unsigned id = SP_IMEM_BRANCH_ID;
    for (unsigned n = 0; n < OVERLAP_REPEATS; ++n)
        for (unsigned lane = 0; lane < FETCH_LANES; ++lane)
            for (unsigned dma = 0; dma < FETCH_MODES; ++dma) {
                const struct imem_branch_run *a = imem_branch_runs[n][lane][dma];
                for (unsigned arm = 0; arm < FETCH_ARMS; ++arm) {
                    const struct imem_branch_run *r = &a[arm];
                    if (!r->source)
                        continue;
                    emit(chunk, "ACCU64/1 IMEMBRANCH %u %u %u %u %u %06x %u %03x %08x %06x %+d %u %u %u %u %u %03x %02x %02x %03x %04x %06x %02x\n",
                         id, n, lane, dma, arm, r->source, r->beam, r->instruction_pc, r->instruction,
                         r->cursor, r->bytes, r->busy_before, r->busy_after, r->work,
                         r->irq_lo, r->irq_hi, r->pc, r->mi, r->ack, r->final_status, r->final_mem,
                         r->final_dram, r->failed);
                    const struct rsp_progress_sample *edges[] = {&r->before, &r->after};
                    for (unsigned i = 0; i < 2; ++i) {
                        const struct rsp_progress_sample *s = edges[i];
                        if (s->count_after)
                            emit(chunk, "ACCU64/1 IMEMBRANCHEDGE %u %u %u %u %u %u %u %u %03x %06x %04x %06x %03x\n",
                                 id, n, lane, dma, arm, i, s->count_before, s->count_after, s->status_before,
                                 s->dram_before, s->mem, s->dram_after, s->status_after);
                    }
                }
                for (unsigned arm = FETCH_TAKEN; arm < FETCH_ARMS; ++arm) {
                    const struct imem_branch_run *base = &a[arm - 1], *r = &a[arm];
                    if (base->irq_hi && r->irq_hi) {
                        unsigned valid = !!(base->irq_lo && r->irq_lo);
                        if (dma && imem_branch_active_cursor(base) && imem_branch_active_cursor(r))
                            valid |= 2;
                        emit(chunk, "ACCU64/1 IMEMBRANCHPAIR %u %u %u %u %u %u %+d %+d %+d\n",
                             id, n, lane, dma, arm, valid,
                             (int32_t)r->irq_lo - (int32_t)base->irq_hi,
                             (int32_t)r->irq_hi - (int32_t)base->irq_lo, r->bytes - base->bytes);
                    }
                }
            }
}

enum {
    VIS_WIDTH = PROGRESS_WIDTH, VIS_STRIDE = PROGRESS_STRIDE, VIS_ROWS = 16, VIS_LOCAL = 0x1000,
    VIS_SPAN = (VIS_ROWS - 1) * VIS_STRIDE + VIS_WIDTH,
    VIS_ENTRY = 0x80, VIS_RETURN = 0xf80, VIS_RESIDENT = 0x31,
    VIS_CONFIG = 0x100, VIS_ARMS = 3, VIS_SAMPLES = 4,
};
struct imem_visibility_sample {
    uint32_t busy_before, dram_before, entry, delay, dram_after, busy_after;
};
struct imem_visibility_trace {
    uint32_t source, mem, dram, len, pc, status, failed;
    struct imem_visibility_sample samples[VIS_ARMS][VIS_SAMPLES];
};
static struct imem_visibility_trace imem_visibility
    __attribute__((section(".gnu.linkonce.b.accu64_imem_visibility")));

extern const uint32_t accu_rsp_imem_visibility_begin[], accu_rsp_imem_visibility_end[];

static uint32_t imem_visibility_tag(unsigned row, bool delay)
{
    return ((delay ? 0x6e00u : 0x5300u) + row) << 16;
}

static void imem_visibility_slot(volatile uint32_t *bank, unsigned row)
{
    bank[VIS_ENTRY / 4] = 0x3c070000u | imem_visibility_tag(row, false) >> 16;
    bank[VIS_ENTRY / 4 + 1] = 0x03e00008u; /* JR r31. */
    bank[VIS_ENTRY / 4 + 2] = 0;
    bank[VIS_RETURN / 4] = 0x03e00008u;
    bank[VIS_RETURN / 4 + 1] = 0x3c1d0000u | imem_visibility_tag(row, true) >> 16;
}

static bool imem_visibility_run(unsigned arm, uint32_t source)
{
    static const unsigned rows[] = {1, 5, 9, 13};
    unsigned count = arm == 1 ? VIS_SAMPLES : 1;
    sp_dmem[VIS_CONFIG / 4] = source;
    sp_dmem[VIS_CONFIG / 4 + 1] = arm == 1 ? (PROGRESS_SKIP << 20) | ((VIS_ROWS - 1) << 12) | (VIS_WIDTH - 1) : 0;
    for (unsigned i = 0; i < count; ++i)
        sp_dmem[VIS_CONFIG / 4 + 2 + i * 6] = arm == 1 ? source + rows[i] * VIS_STRIDE + VIS_WIDTH / 2 : 1;
    sp_dmem[VIS_CONFIG / 4 + 2 + count * 6] = 0;

    for (unsigned i = 0; i < count * 6; ++i)
        sp_dmem[i] = 0;
    if (!run_rsp(PROGRAM_OFFSET, SP_CLEAR_BREAK_IRQ) || !wait_for_dma())
        return false;
    for (unsigned i = 0; i < count; ++i) {
        volatile const uint32_t *p = sp_dmem + i * 6;
        imem_visibility.samples[arm][i] = (struct imem_visibility_sample){p[0], p[1], p[2], p[3], p[4], p[5]};
    }
    return true;
}

__attribute__((cold)) void accu_rsp_imem_visibility(struct accu_result *r)
{
    struct imem_visibility_trace *t = &imem_visibility;
    *t = (struct imem_visibility_trace){0};
    if (!claim_rsp(r, &restore.state))
        return;
    uint32_t *const ram = progress_source;
    const uint32_t source = (uintptr_t)ram & 0x007fffffu;
    const unsigned regs[] = {6, 7, 8, 9, 10, 29, 31};

    const unsigned words = accu_rsp_imem_visibility_end - accu_rsp_imem_visibility_begin;
    const unsigned local = (VIS_LOCAL & 0xfff) / 4;
    _Static_assert(VIS_SPAN <= sizeof progress_source &&
                   VIS_CONFIG / 4 + 3 + VIS_SAMPLES * 6 <= WITNESS_WORDS,
                   "Reuse the DMA source and witness scratch");
    save_dma_addresses();
    for (unsigned i = 0; i < 1024; ++i)
        saved_dma_bank[i] = sp_imem[i];
    restore.dma_bank = sp_imem;

    for (unsigned i = 0; i < WITNESS_WORDS; ++i)
        saved_witness[i] = sp_dmem[i];
    restore.have_witness = true;
    if (!save_registers(regs, sizeof regs / sizeof *regs, REGISTER_COUNT + 2)) {
        accu_exact(r, 1, 0);
        return;
    }
    write_program(accu_rsp_imem_visibility_begin, words);
    for (unsigned row = 0; row < VIS_ROWS; ++row) {
        uint32_t *payload = ram + row * VIS_STRIDE / 4;

        for (unsigned i = 0; i < VIS_WIDTH / 4; ++i)
            payload[i] = 0;
        /* The driver itself is identical in every wrapping IMEM row. */
        memcpy(payload + PROGRAM_OFFSET / 4, accu_rsp_imem_visibility_begin, words * 4);
        imem_visibility_slot(payload, row);
    }
    data_cache_hit_writeback(ram, VIS_SPAN);
    imem_visibility_slot(sp_imem + local, VIS_RESIDENT);
    t->source = source;
    for (unsigned arm = 0; arm < VIS_ARMS; ++arm) {
        if (!imem_visibility_run(arm, source)) {
            t->failed |= 1;
            break;
        }

        unsigned count = arm == 1 ? VIS_SAMPLES : 1;
        for (unsigned i = 0; i < count; ++i) {
            const struct imem_visibility_sample *s = &t->samples[arm][i];
            unsigned row = arm ? VIS_ROWS - 1 : VIS_RESIDENT;
            unsigned late = row;
            if (arm == 1) {
                unsigned before = s->dram_before - source;
                unsigned after = s->dram_after - source;
                row = before / VIS_STRIDE;
                late = row - 1;
                if (s->busy_before != 1 || s->busy_after != 1 || row != 1 + i * 4 ||
                    before % VIS_STRIDE < VIS_WIDTH / 2 || after < before ||
                    after % VIS_STRIDE >= VIS_RETURN || after / VIS_STRIDE != row)
                    t->failed |= 2;
            } else if (s->busy_before || s->busy_after) {
                t->failed |= 4;
            }
            if (s->entry != imem_visibility_tag(row, false) ||
                s->delay != imem_visibility_tag(late, true))
                t->failed |= 8u << arm;
        }
    }
    t->mem = sp_registers[MEM_ADDR];
    t->dram = sp_registers[DRAM_ADDR];
    t->len = sp_registers[READ_LEN];
    t->pc = *sp_pc;
    t->status = sp_registers[STATUS];

    if (t->mem != VIS_LOCAL || t->dram != source + VIS_SPAN ||
        t->len != ((PROGRESS_SKIP << 20) | 0xff8u) || (t->status & (SP_HALT | SP_BROKE | SP_DMA_FLAGS)) != (SP_HALT | SP_BROKE) ||
        t->pc != PROGRAM_OFFSET + words * 4 || (*mi_irq & 1u))
        t->failed |= 64;
    const uint32_t *last = ram + (VIS_ROWS - 1) * VIS_STRIDE / 4;
    for (unsigned i = 0; i < VIS_WIDTH / 4; ++i)
        if (sp_imem[local + i] != last[i])
            t->failed |= 128;
    accu_exact(r, t->failed, 0);
}

__attribute__((cold)) void accu_rsp_imem_visibility_emit(struct text_chunk *chunk, overlap_text_line emit)
{
    const struct imem_visibility_trace *t = &imem_visibility;
    if (!t->source)
        return;
    emit(chunk, "ACCU64/1 IMEMVIS %u %02x %06x %04x %06x %08x %03x %03x\n",
         SP_IMEM_VIS_ID, t->failed, t->source, t->mem, t->dram, t->len, t->pc, t->status);
    for (unsigned arm = 0; arm < VIS_ARMS; ++arm)
        for (unsigned i = 0; i < (arm == 1 ? VIS_SAMPLES : 1); ++i) {
            const struct imem_visibility_sample *s = &t->samples[arm][i];
            emit(chunk, "ACCU64/1 IMEMVISROW %u %u %u %u %06x %08x %08x %06x %u\n",
                 SP_IMEM_VIS_ID, arm, i, s->busy_before, s->dram_before, s->entry, s->delay,
                 s->dram_after, s->busy_after);
        }
}

/* Use the same source, row geometry and payload as progressive read 277. */
bool accu_dmem_bw_prepare(struct dmem_bw_geometry *g)
{
    uint32_t *const ram = progress_source + PROGRESS_OFFSET / 4;
    const uint32_t source = (uintptr_t)ram & 0x007fffffu;
    const uint32_t desc = PROGRESS_SKIP << 20 | (PROGRESS_ROWS - 1) << 12 |
                          (PROGRESS_WIDTH - 1);
    const uint32_t code[] = {
        ACTIVE_MTC0(0, MEM_ADDR),
        0x3c080000u | (source >> 16), ACTIVE_ORI(8, 8, source & 0xffffu), ACTIVE_MTC0(8, DRAM_ADDR),
        0x3c080000u | (desc >> 16), ACTIVE_ORI(8, 8, desc & 0xffffu), ACTIVE_MTC0(8, READ_LEN),
        0, 13,
    };
    save_dma_addresses();

    for (unsigned i = 0; i < PROGRESS_WIDTH / 4; ++i)
        saved_dma_bank[i] = sp_dmem[i];
    restore.dma_bank = sp_dmem;
    const unsigned reg = 8;
    if (!save_registers(&reg, 1, sizeof code / sizeof *code))
        return false;
    restore.dma_register[0] = sp_dmem[SAVED_REGISTER_OFFSET / 4];
    write_program(code, sizeof code / sizeof *code);
    for (unsigned row = 0; row < PROGRESS_ROWS; ++row)
        for (unsigned i = 0; i < PROGRESS_WIDTH / 4; ++i)
            ram[row * PROGRESS_STRIDE / 4 + i] = stride_tag(row * PROGRESS_WIDTH / 4 + i);

    data_cache_hit_writeback(ram, PROGRESS_SPAN);
    *g = (struct dmem_bw_geometry){source, PROGRESS_SPAN, PROGRESS_WIDTH, PROGRESS_STRIDE,
                                   PROGRESS_ROWS, PROGRAM_OFFSET + sizeof code};
    return true;
}

void accu_dmem_bw_reset(void)
{
    for (unsigned i = 0; i < PROGRESS_WIDTH / 4; ++i)
        sp_dmem[i] = progress_guard;
    *sp_pc = PROGRAM_OFFSET;
    sp_registers[STATUS] = SP_STOP | SP_CLEAR_BROKE | SP_CLEAR_STEP | SP_CLEAR_BREAK_IRQ | SP_ACK_IRQ;
    sync_access();
}

void accu_dmem_bw_start(void)
{
    sp_registers[STATUS] = SP_RELEASE;
    sync_access();
}

bool accu_dmem_bw_finish(const struct dmem_bw_geometry *g, bool running)
{
    if (!wait_for_dma() || (running && !wait_for_break()) || (*mi_irq & 1u))
        return false;
    if (running && (*sp_pc != g->terminal_pc || sp_registers[MEM_ADDR] != 0 ||
                    sp_registers[DRAM_ADDR] != g->source + g->span ||
                    sp_registers[READ_LEN] != ((PROGRESS_SKIP << 20) | 0xff8u)))
        return false;
    for (unsigned i = 0; i < PROGRESS_WIDTH / 4; ++i) {
        uint32_t expected = running ? stride_tag((PROGRESS_ROWS - 1) * PROGRESS_WIDTH / 4 + i) :
                                      progress_guard;

        if (sp_dmem[i] != expected)
            return false;
    }
    return true;
}

static bool save_dmem_bw_program(unsigned words)
{
    const unsigned reg = 8;
    save_dma_addresses();
    for (unsigned i = 0; i < PROGRESS_WIDTH / 4; ++i)
        saved_dma_bank[i] = sp_dmem[i];
    restore.dma_bank = sp_dmem;
    if (!save_registers(&reg, 1, words))
        return false;
    restore.dma_register[0] = sp_dmem[SAVED_REGISTER_OFFSET / 4];
    return true;
}

__attribute__((cold)) bool accu_dmem_bw_max_stage(struct dmem_bw_geometry *g, uint32_t *ram, bool save)
{
    const uint32_t source = (uintptr_t)ram & 0x007fffffu;
    const uint32_t code[] = {
        ACTIVE_MTC0(0, MEM_ADDR),
        0x3c080000u | (source >> 16), ACTIVE_ORI(8, 8, source & 0xffffu),
        ACTIVE_MTC0(8, DRAM_ADDR),
        0x2408ffffu, ACTIVE_MTC0(8, READ_LEN), /* 256 x 4096, effective skip 4088. */
        ACTIVE_MFC0(8, SP_DMA_BUSY_REG), 0x1500fffeu, 0,
        13,
    };
    if (save && !save_dmem_bw_program(sizeof code / sizeof *code))
        return false;
    write_program(code, sizeof code / sizeof *code);
    for (unsigned row = 0; row < MAX_IMEM_ROWS; ++row)
        for (unsigned i = 0; i < PROGRESS_WIDTH / 4; ++i)
            ram[row * PROGRESS_STRIDE / 4 + i] = stride_tag(row * PROGRESS_WIDTH / 4 + i);

    data_cache_hit_writeback(ram, MAX_IMEM_SPAN);
    *g = (struct dmem_bw_geometry){source, MAX_IMEM_SPAN, PROGRESS_WIDTH, PROGRESS_STRIDE,
                                   MAX_IMEM_ROWS, PROGRAM_OFFSET + sizeof code};
    return true;
}

__attribute__((cold)) bool accu_dmem_bw_max_prepare(struct dmem_bw_geometry *g)
{
    return acquire_max_imem_source() && accu_dmem_bw_max_stage(g, max_imem_source, true);
}

__attribute__((cold)) bool accu_dmem_bw_max_reserve(uint32_t first, uint32_t last)
{
    max_imem_source = accu_expansion_workspace(first, last - first + MAX_IMEM_SPAN);
    return max_imem_source != NULL;
}

__attribute__((cold)) bool accu_dmem_bw_match_stage(struct dmem_bw_geometry *g, uint32_t source,
                                                   unsigned rows, bool save)
{
    const uint32_t span = (rows - 1) * PROGRESS_STRIDE + PROGRESS_WIDTH;
    const uint32_t desc = (PROGRESS_SKIP << 20) | ((rows - 1) << 12) | (PROGRESS_WIDTH - 1);
    const uint32_t code[] = {
        ACTIVE_MTC0(0, MEM_ADDR),
        0x3c080000u | (source >> 16), ACTIVE_ORI(8, 8, source & 0xffffu), ACTIVE_MTC0(8, DRAM_ADDR),
        0x3c080000u | (desc >> 16), ACTIVE_ORI(8, 8, desc & 0xffffu), ACTIVE_MTC0(8, READ_LEN),
        ACTIVE_MFC0(8, SP_DMA_BUSY_REG), 0x1500fffeu, 0, 13,
    };

    if (save && !save_dmem_bw_program(sizeof code / sizeof *code))
        return false;
    write_program(code, sizeof code / sizeof *code);

    *g = (struct dmem_bw_geometry){source, span, PROGRESS_WIDTH, PROGRESS_STRIDE,
                                   rows, PROGRAM_OFFSET + sizeof code};
    return true;
}

__attribute__((cold)) unsigned accu_dmem_bw_payload(unsigned rows, const uint32_t *expected,
                                                     uint32_t *first, uint32_t *last)
{
    *first = sp_dmem[0];
    *last = sp_dmem[PROGRESS_WIDTH / 4 - 1];
    unsigned wrong = 0;
    for (unsigned i = 0; i < PROGRESS_WIDTH / 4; ++i) {
        const uint32_t word = expected ? expected[i] : stride_tag((rows - 1) * PROGRESS_WIDTH / 4 + i);
        wrong += sp_dmem[i] != word;
    }
    return wrong;
}

#undef ACTIVE_MFC0
#undef ACTIVE_MTC0
#undef ACTIVE_ORI
#undef ACTIVE_SW

static void active_imem_short(struct accu_result *result) { active_imem(result, 0); }
static void active_imem_long(struct accu_result *result) { active_imem(result, 1); }
static void active_imem_boundary(struct accu_result *result) { active_imem(result, 2); }

static void imem_address_alignment(struct accu_result *result, unsigned mem_low, unsigned dram_low)
{
    if (!claim_rsp(result, &restore.state))
        return;

    enum { PAYLOAD_WORDS = 4, GUARD_WORDS = 2 };
    static const uint32_t expected[] = {
        0x82e71b56, 0xf3b7dd98,                 /* Leading IMEM guard. */
        0x10213243, 0x54657687, 0x98a9bacb, 0xdcedfe0f,
        0x590db46c, 0x3ac85df1,                 /* Trailing IMEM guard. */
    };
    const unsigned total_words = sizeof expected / sizeof *expected;
    const unsigned bytes = PAYLOAD_WORDS * 4;
    const uint32_t dram = scratch_address() + GUARD_WORDS * 4;
    const uint32_t raw_dram = dram | dram_low;
    volatile uint32_t *const source = scratch_uncached(scratch_address());
    volatile uint32_t *const destination = sp_imem + (ACTIVE_LOCAL & 0xfffu) / 4 - GUARD_WORDS;
    const unsigned registers[] = {8};
    const uint32_t code[] = {
        0x34080000u | ACTIVE_LOCAL | mem_low, 0x40880000u, /* MTC0 SP_MEM_ADDR. */
        0x3c080000u | (raw_dram >> 16), 0x35080000u | (raw_dram & 0xffffu),
        0x40880800u,                                     /* MTC0 SP_DRAM_ADDR. */
        0x34080000u | (bytes - 1), 0x40881000u,            /* MTC0 SP_RD_LEN. */
        0, 13,
    };
    const unsigned code_words = sizeof code / sizeof *code;
    save_dma_addresses();
    save_data(destination, total_words);
    if (!save_registers(registers, 1, code_words)) {
        accu_exact(result, 1, 0);
        return;
    }

    for (unsigned i = 0; i < total_words; ++i) {
        bool payload = i >= GUARD_WORDS && i < GUARD_WORDS + PAYLOAD_WORDS;
        source[i] = payload ? expected[i] : ~expected[i];
        destination[i] = payload ? 0xdeadc0deu : expected[i];
    }
    write_program(code, code_words);
    if (!run_rsp(PROGRAM_OFFSET, SP_CLEAR_BREAK_IRQ) || !wait_for_dma()) {
        accu_exact(result, 2, 0);
        return;
    }

    uint32_t failed = 0;
    /* Compare all 32 bytes of the guarded window even if the published
     * cursors already agree with the aligned addresses. */
    for (unsigned i = 0; i < PAYLOAD_WORDS; ++i)
        failed |= (uint32_t)(destination[i + GUARD_WORDS] != expected[i + GUARD_WORDS]) << (2 + i);
    for (unsigned i = 0; i < GUARD_WORDS; ++i) {
        unsigned trailing = GUARD_WORDS + PAYLOAD_WORDS + i;
        failed |= (uint32_t)(destination[i] != expected[i]) << 6;
        failed |= (uint32_t)(destination[trailing] != expected[trailing]) << 7;
    }
    failed |= (uint32_t)(sp_registers[MEM_ADDR] != ACTIVE_LOCAL + bytes ||
                         sp_registers[DRAM_ADDR] != dram + bytes) << 8;
    failed |= (uint32_t)(sp_registers[READ_LEN] != 0xff8u ||
                         (*sp_pc & 0xffcu) != PROGRAM_OFFSET + 4u * code_words || (*mi_irq & 1u)) << 9;
    failed |= (uint32_t)!restore_registers() << 10;

    accu_exact(result, failed, 0);
}

static void imem_align_control(struct accu_result *r) { imem_address_alignment(r, 0, 0); }
static void imem_align_local(struct accu_result *r) { imem_address_alignment(r, 5, 0); }
static void imem_align_dram(struct accu_result *r) { imem_address_alignment(r, 0, 4); }
static void imem_align_both(struct accu_result *r) { imem_address_alignment(r, 5, 4); }

/* A row transfer advances through SP memory and RDRAM at different rates. The
 * skip belongs to the RDRAM side, so verify the boundary between rows as well as
 * their contents. */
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

#include "rsp_dma_row.inc"
#include "rsp_dma_seam.inc"
#include "rsp_release_phase.inc"
#include "rsp_release_length.inc"
#include "rsp_beam_bank.inc"
void accu_rsp_report(unsigned, const struct accu_result *, struct text_chunk *, accu_text_line);

ACCU_TEST_TABLE(accu_rsp_tests) = {
    {200, "sp.dma.read-row-stride", dma_read_rows, .emit = accu_rsp_report},
    {201, "sp.dma.write-row-stride", dma_write_rows, .emit = accu_rsp_report},
    {204, "rsp.break." "clear-adjacent", clear_adjacent},
    {205, "rsp.break." "clear-one-nop", clear_one_nop},
    {206, "rsp.break." "set-adjacent", set_adjacent},
    {207, "rsp.break." "set-one-nop", set_one_nop},
    {210, "rsp.mem-addr." "literal-dmem", literal_dmem},
    {211, "rsp.mem-addr." "literal-imem", literal_imem},
    {212, "rsp.mem-addr." "canonical-dmem", canonical_dmem},
    {213, "rsp.mem-addr." "canonical-imem", canonical_imem},
    {214, "rsp.mem-addr." "nop-dmem", nop_dmem},
    {215, "rsp.mem-addr." "nop-imem", nop_imem},
    {216, "rsp.mem-addr." "cop0-literal", cop0_literal},
    {217, "rsp.mem-addr." "rd16-literal", rd16_literal},
    {218, "rsp.mem-addr." "mfc0-control", mfc0_control},
    {219, "rsp.mem-addr." "cop1-rs4-tail000", cop1_rs4_tail000},
    {220, "rsp.mem-addr." "cop1-rs4-tail443", cop1_rs4_tail443},
    {221, "rsp.mem-addr." "cop1-rs5-tail000", cop1_rs5_tail000},
    {222, "rsp.mem-addr." "cop1-rs5-tail7ff", cop1_rs5_tail7ff},
    {223, "rsp.mem-addr." "cop1-rs12-tail443", cop1_rs12_tail443},
    {224, "rsp.mem-addr." "cop1-rs13-tail443", cop1_rs13_tail443},
    {225, "rsp.mem-addr." "cop1-rs6-tail443", cop1_rs6_tail443},
    {226, "rsp.mem-addr." "cop1-rs7-tail443", cop1_rs7_tail443},
    {227, "rsp.mem-addr." "cop1-rs14-tail443", cop1_rs14_tail443},
    {228, "rsp.mem-addr." "cop1-rs15-tail443", cop1_rs15_tail443},
    {229, "rsp.mem-addr.after-halt-cpu-dma", after_halt_cpu_dma, 1, .emit = accu_rsp_report},
    {230, "rsp.dma.short-read-busy-samples", short_dma_samples, 1, .emit = accu_rsp_report},
    {231, "rsp.mem-addr.immediate-cop1-operand", immediate_cop1, 1, .emit = accu_rsp_report},
    {232, "rsp.mem-addr.immediate-canonical-operand", immediate_canonical, 1, .emit = accu_rsp_report},
    {240, "rsp.dma.stride-" "read-" "8x1-s0", read_8x1_s0},
    {240 + 1, "rsp.dma.stride-" "read-" "8x1-s7", read_8x1_s7},
    {240 + 2, "rsp.dma.stride-" "read-" "8x1-s3ff", read_8x1_shi},
    {240 + 3, "rsp.dma.stride-" "read-" "8x2-s0", read_8x2_s0},
    {240 + 4, "rsp.dma.stride-" "read-" "8x2-s7", read_8x2_s7},
    {240 + 5, "rsp.dma.stride-" "read-" "8x2-s8", read_8x2_s8},
    {240 + 6, "rsp.dma.stride-" "read-" "8x2-s15", read_8x2_s15},
    {240 + 7, "rsp.dma.stride-" "read-" "8x3-s16", read_8x3_s16},
    {240 + 8, "rsp.dma.stride-" "read-" "16x2-s15", read_16x2_s15},
    {240 + 9, "rsp.dma.stride-" "read-" "16x3-s8", read_16x3_s8},
    {250, "rsp.dma.stride-" "write-" "8x1-s0", write_8x1_s0},
    {250 + 1, "rsp.dma.stride-" "write-" "8x1-s7", write_8x1_s7},
    {250 + 2, "rsp.dma.stride-" "write-" "8x1-s3ff", write_8x1_shi},
    {250 + 3, "rsp.dma.stride-" "write-" "8x2-s0", write_8x2_s0},
    {250 + 4, "rsp.dma.stride-" "write-" "8x2-s7", write_8x2_s7},
    {250 + 5, "rsp.dma.stride-" "write-" "8x2-s8", write_8x2_s8},
    {250 + 6, "rsp.dma.stride-" "write-" "8x2-s15", write_8x2_s15},
    {250 + 7, "rsp.dma.stride-" "write-" "8x3-s16", write_8x3_s16},
    {250 + 8, "rsp.dma.stride-" "write-" "16x2-s15", write_16x2_s15},
    {250 + 9, "rsp.dma.stride-" "write-" "16x3-s8", write_16x3_s8},
    {260, "rsp.break." "clear-eight-nops", clear_eight},
    {261, "rsp.break." "already-disabled", already_disabled},
    {262, "rsp.break." "preserve-enabled", preserve_enabled},
    {263, "rsp.break." "preasserted-irq", preasserted_irq},
    {264, "rsp.break." "clear-without-step", clear_without_step},
    {265, "rsp.break." "set-without-step", set_without_step},
    {266, "rsp.break." "clear-in-delay-slot", clear_delay_slot},
    {267, "rsp.break." "set-in-delay-slot", set_delay_slot},
    {268, "rsp.break." "clear-before-branch", clear_before_branch},
    {269, "rsp.break." "read-clear-adjacent", read_clear_adjacent},
    {270, "rsp.break." "read-clear-one-nop", read_clear_one_nop},
    {271, "rsp.break." "read-set-adjacent", read_set_adjacent},
    {272, "rsp.break." "read-set-one-nop", read_set_one_nop},
    {273, "rsp.break." "read-preserve-enabled", read_keep_enabled},
    {274, "rsp.break." "read-preserve-disabled", read_keep_disabled},
    {275, "sp.dma.read-installed-ram", dma_installed_ram, .emit = accu_rsp_report},
    {276, "sp.dma.read-above-8mib", dma_above_ram, 1, .emit = accu_rsp_report},
    {RSP_PROGRESS_DMEM, "rsp.dma.progress-dmem", rsp_progress_dmem, .emit = accu_rsp_report},
    {RSP_PROGRESS_IMEM, "rsp.dma.progress-imem", rsp_progress_imem, .emit = accu_rsp_report},
    {RSP_CACHE_CACHED, "rsp.cache.cached-store", cache_cached_store, .emit = accu_rsp_report},
    {RSP_CACHE_UNCACHED, "rsp.cache.uncached-store", cache_uncached_store, .emit = accu_rsp_report},
    {RSP_CACHE_SEPARATE, "rsp.cache.separate-line", cache_separate_line, .emit = accu_rsp_report},
    {RSP_ACTIVE_SHORT, "rsp.mem-addr.active-imem-short", active_imem_short, 1, .emit = accu_rsp_report},
    {RSP_ACTIVE_LONG, "rsp.mem-addr.active-imem-long", active_imem_long, 1, .emit = accu_rsp_report},
    {RSP_ACTIVE_BOUNDARY, "rsp.mem-addr.active-imem-boundary", active_imem_boundary, 1, .emit = accu_rsp_report},
    {285, "rsp.imem.align-control", imem_align_control, .emit = accu_rsp_report},
    {286, "rsp.imem.align-local", imem_align_local, .emit = accu_rsp_report},
    {287, "rsp.imem.align-dram", imem_align_dram, .emit = accu_rsp_report},
    {288, "rsp.imem.align-both", imem_align_both, .emit = accu_rsp_report},
    {RSP_FC0_ID, "rsp.fc0-data-scheduler", fc0_scheduler, .emit = accu_rsp_report, .flags = ACCU_TEST_QUIET},
    {RSP_SCALAR_BRANCH_ID, "rsp.scalar-branch-issue", scalar_branch, .emit = accu_rsp_report, .flags = ACCU_TEST_QUIET | ACCU_TEST_SLOW},
    {RSP_DMA_PREFIX_ID, "rsp.ordinary-dma-prefix", rsp_dma_prefix, .emit = accu_rsp_report, .flags = ACCU_TEST_QUIET},
    {RSP_DMA_ROW_ID, "rsp.dma.single-row-page-split", rsp_dma_row_boundary, .emit = accu_rsp_report, .flags = ACCU_TEST_QUIET | ACCU_TEST_SLOW},
    {RSP_DMA_SEAM_ID, "rsp.dma.single-row-page-seam", rsp_dma_seam, .emit = accu_rsp_report, .flags = ACCU_TEST_QUIET | ACCU_TEST_SLOW},
    {RSP_RELEASE_PHASE_ID, "rsp.branch.idle-release-phase", rsp_release_phase, .emit = accu_rsp_report, .flags = ACCU_TEST_QUIET | ACCU_TEST_SLOW},
    {RSP_RELEASE_LENGTH_ID, "rsp.branch.idle-release-length", rsp_release_length, .emit = accu_rsp_report, .flags = ACCU_TEST_QUIET | ACCU_TEST_SLOW},
    {RSP_CACHE_WRITEBACK_TAG, "cpu.dcache.hit-writeback-tag", cache_writeback_tag, .emit = accu_rsp_report},
    {RSP_CACHE_WRITEBACK_CONFLICT, "cpu.dcache.hit-writeback-conflict", cache_writeback_conflict, .emit = accu_rsp_report},
    {RSP_CACHE_DIRTY_CONFLICT, "cpu.dcache.dirty-conflict", cache_dirty_conflict, .emit = accu_rsp_report},
    {RSP_IRQ_FAST, "rsp.irq.dma-reassert", rsp_irq_fast, .emit = accu_rsp_report},
    {RSP_IRQ_DELAYED, "rsp.irq.dma-reassert-delay", rsp_irq_delayed, .emit = accu_rsp_report},
    {RSP_IRQ_SINGLE, "rsp.irq.dma-single", rsp_irq_single, .emit = accu_rsp_report},
    {RSP_IRQ_NO_DP, "rsp.irq.dispatch-no-dp", rsp_irq_no_dp, .emit = accu_rsp_report},
    {RSP_IRQ_DP_BEFORE, "rsp.irq.fullsync-before-sp2", rsp_irq_dp_before, .emit = accu_rsp_report},
    {RSP_IRQ_DP_AFTER, "rsp.irq.fullsync-after-sp2", rsp_irq_dp_after, .emit = accu_rsp_report},
    {CPU_RSP_COMPUTE, "rsp.cpu-overlap.compute", cpu_rsp_compute, .emit = accu_rsp_report},
    {CPU_RSP_MIXED, "rsp.cpu-overlap.cached-mix", cpu_rsp_mixed, .emit = accu_rsp_report},
    {CPU_RSP_VISIBLE_LOADS, "rsp.cpu-overlap.vi-visible-loads", beam_visible_loads, .emit = accu_rsp_report, .flags = ACCU_TEST_QUIET},
    {CPU_RSP_BLANK_LOADS, "rsp.cpu-overlap.vi-blank-loads", beam_blank_loads, .emit = accu_rsp_report, .flags = ACCU_TEST_QUIET},
    {CPU_RSP_VISIBLE_DMA, "rsp.cpu-overlap.vi-visible-dma", beam_visible_dma, .emit = accu_rsp_report, .flags = ACCU_TEST_QUIET},
    {CPU_RSP_BLANK_DMA, "rsp.cpu-overlap.vi-blank-dma", beam_blank_dma, .emit = accu_rsp_report, .flags = ACCU_TEST_QUIET},
    {RSP_STORE_ALIAS_ID, "rsp.scalar.store-opcode-aliases", accu_rsp_store_alias, .emit = accu_rsp_report},
    ACCU_ON_DEMAND(BBS_ID, "rsp.cpu-overlap.vi-blank-bank-spacing", beam_bank_spacing, .expansion = true,
                   .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI | ACCU_TEST_RCP_PHASE_ENTRY, .meta = &accu_bbs_meta),
    ACCU_EXPANSION_TEST(BBV_ID, "rsp.cpu-overlap.vi-bank-spacing", bbv_default,
                        .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI | ACCU_TEST_RCP_PHASE_ENTRY),
    ACCU_EXPANSION_TEST(BBR_ID, "vi.cpu-read.parked-bank-prefix (CPU clocks)", bbr_default,
                        .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI | ACCU_TEST_RCP_PHASE_ENTRY),
    {0},
};

static void restore_partial_triangle(void)
{
    /* On timeout, stop test-owned traffic before restoring the DPC flags. */
    if (dpc[DPC_STATUS] & DPC_BUSY) {
        dpc[DPC_STATUS] = 0x20;
        sync_access();
    }
    restore_rsp();
    accu_rdp_restore();
}

__attribute__((cold)) bool accu_rdp_partial_rsp_prepare(struct accu_result *result)
{
    static const unsigned registers[] = {1, 2, 3, 4, 5, 6};
    if (!accu_rdp_claim(result) || !accu_overlap_sp_claim(result))
        return false;
    accu_on_cleanup(restore_partial_triangle);
    if (!save_wrapping_imem(registers, sizeof registers / sizeof *registers, 8, 0, 6)) {
        accu_skip(result, 2);
        return false;
    }
    return true;
}

__attribute__((cold)) bool accu_rdp_partial_rsp_run(uint32_t start, uint32_t end, unsigned delay,
                                                   uint32_t status, uint32_t *launch, uint32_t witness[3])
{
    static const uint32_t submit[] = {
        0x8c010000, 0x8c020004, 0x8c030008, 0, /* Load START, END and the status strobe. */
        0x40814000, 0x40824800,               /* MTC0 START and MTC0 END. */
    };
    static const uint32_t observe[] = {
        0x40045000, 0x40835800, 0x40055000, 0x40065800, /* CURRENT, status write, CURRENT, STATUS. */
        0xac04000c, 0xac050010, 0xac060014, 13,
    };
    unsigned pc = 0;
    for (unsigned word = 0; word < sizeof submit / sizeof *submit; ++word)
        sp_imem[pc++] = submit[word];
    for (unsigned slot = 0; slot < delay; ++slot)
        sp_imem[pc++] = 0;
    for (unsigned word = 0; word < sizeof observe / sizeof *observe; ++word)
        sp_imem[pc++] = observe[word];

    sp_dmem[0] = start;
    sp_dmem[1] = end;
    sp_dmem[2] = status;
    sp_registers[STATUS] = SP_STOP | SP_CLEAR_BROKE | SP_ACK_IRQ | SP_CLEAR_STEP | SP_CLEAR_BREAK_IRQ;
    *sp_pc = 0;
    sync_access();
    *launch = TICKS_READ();
    sp_registers[STATUS] = SP_RELEASE;
    do {
        if ((sp_registers[STATUS] & (SP_HALT | SP_BROKE)) == (SP_HALT | SP_BROKE)) {
            for (unsigned i = 0; i < 3; ++i)
                witness[i] = sp_dmem[3 + i];
            return true;
        }
    } while (TICKS_READ() - *launch < 8192);
    return false;
}

__attribute__((cold)) bool accu_rsp_dma_work_prepare(const uint32_t *code, unsigned words)
{
    const unsigned regs[] = {1, 2, 3, 4, 5, 6, 7};
    _Static_assert(RSP_STARTUP_IMEM == PROGRAM_OFFSET, "Startup program uses the saved IMEM slot");
    save_dma_addresses();
    for (unsigned i = 0; i < sizeof saved_dma_bank / sizeof *saved_dma_bank; ++i)
        saved_dma_bank[i] = sp_dmem[i];
    restore.dma_bank = sp_dmem;
    if (words > PROGRAM_WORDS || !save_registers(regs, sizeof regs / sizeof *regs, words))
        return false;

    for (unsigned i = 0; i < sizeof regs / sizeof *regs; ++i)
        restore.dma_register[i] = sp_dmem[SAVED_REGISTER_OFFSET / 4 + i];
    write_program(code, words);
    sync_access();
    return true;
}

__attribute__((cold)) bool accu_rsp_startup_prepare(void)
{
    return accu_rsp_dma_work_prepare(accu_rsp_startup_code, accu_rsp_startup_end - accu_rsp_startup_code);
}

/* Each trial family owns one full DMA bank. The other bank only needs
 * the ordinary program or configuration/witness backup. */
__attribute__((cold)) uint32_t *accu_si_sp_prepare(bool imem)
{
    const unsigned regs[] = {1, 2, 3, 4, 5, 6, 31};
    const unsigned words = accu_si_sp_code_end - accu_si_sp_code;
    _Static_assert(SI_SP_DISJOINT + 128 <= sizeof progress_source,
                   "Both SI destinations must fit the private SP source arena");
    if (words > PROGRAM_WORDS)
        return NULL;
    save_dma_addresses();
    restore.dma_bank = imem ? sp_imem : sp_dmem;

    for (unsigned i = 0; i < sizeof saved_dma_bank / sizeof *saved_dma_bank; ++i)
        saved_dma_bank[i] = restore.dma_bank[i];
    if (!save_registers(regs, sizeof regs / sizeof *regs, words))
        return NULL;
    if (imem)
        save_data(sp_dmem + SI_SP_CONFIG / 4, 10);
    else
        for (unsigned i = 0; i < sizeof regs / sizeof *regs; ++i)
            restore.dma_register[i] = sp_dmem[SAVED_REGISTER_OFFSET / 4 + i];
    write_program(accu_si_sp_code, words);

    if (!imem) {
        const uint32_t load = 0x8c020000u | SI_SP_GATE;
        sp_imem[PROGRAM_OFFSET / 4 + (accu_si_sp_early - accu_si_sp_code)] = load;
        sp_imem[PROGRAM_OFFSET / 4 + (accu_si_sp_late - accu_si_sp_code)] = load;
    }
    for (unsigned row = 0; row < SI_SP_ROWS; ++row) {
        uint32_t *const bank = progress_source + row * SI_SP_STRIDE / 4;
        memset(bank, 0, SI_SP_WIDTH);
        memcpy(bank + PROGRAM_OFFSET / 4, accu_si_sp_code, words * 4);
        bank[SI_SP_GATE / 4] = SI_SP_ORI(0x5300 + row);
        bank[SI_SP_GATE / 4 + 1] = 0x03e00008; /* JR r31. */
    }
    data_cache_hit_writeback_invalidate(progress_source, SI_SP_DISJOINT + 128);
    return UncachedAddr(progress_source);
}

__attribute__((cold)) void accu_si_sp_stage(uint32_t source, uint32_t threshold, bool imem)
{
    volatile uint32_t *const bank = imem ? sp_imem : sp_dmem;
    bank[SI_SP_GATE / 4] = SI_SP_ORI(SI_SP_RESIDENT);
    bank[SI_SP_GATE / 4 + 1] = 0x03e00008;
    bank[SI_SP_GATE / 4 + 2] = 0;
    sp_dmem[SI_SP_CONFIG / 4] = source;
    sp_dmem[SI_SP_CONFIG / 4 + 1] = (SI_SP_SKIP << 20) | ((SI_SP_ROWS - 1) << 12) | (SI_SP_WIDTH - 1);
    sp_dmem[SI_SP_CONFIG / 4 + 2] = threshold;
    sp_dmem[SI_SP_CONFIG / 4 + 3] = imem ? 0x1000 : 0;
    *sp_pc = PROGRAM_OFFSET;
    sp_registers[STATUS] = SP_STOP | SP_ACK_IRQ | SP_CLEAR_BROKE | SP_CLEAR_STEP | SP_SET_BREAK_IRQ;
    sync_access();
}

__attribute__((cold)) bool accu_imem_short_write_prepare(struct imem_short_write_geometry *g,
                                                         const uint32_t *code, unsigned words)
{
    enum { DESTINATION_OFFSET = PROGRESS_WIDTH + 0x180 };
    _Static_assert(MAX_IMEM_LOCAL == ISW_LOCAL && PROGRESS_WIDTH == 4096 &&
                   PROGRESS_SKIP == 4088 && MAX_IMEM_ROWS == 256, "Short-write primary DMA geometry");
    _Static_assert(DESTINATION_OFFSET % 8 == 0 && DESTINATION_OFFSET - 8 >= PROGRESS_WIDTH &&
                   DESTINATION_OFFSET + 16 <= PROGRESS_STRIDE, "Guarded write fits in the first source gap");
    const unsigned regs[] = {8, 9, 10};

    if (words > PROGRAM_WORDS || !acquire_max_imem_source() ||
        !save_wrapping_imem(regs, sizeof regs / sizeof *regs, words, 0, ISW_MAILBOX_BYTES / 4))
        return false;
    imem_queue_quiet();
    const uint32_t base = (uintptr_t)max_imem_source & 0x007fffffu;
    *g = (struct imem_short_write_geometry){base, base + MAX_IMEM_SPAN, base + DESTINATION_OFFSET};
    stage_wrapping_imem(code, words, (MAX_IMEM_LOCAL & 0xfff) / 4, words, 0);
    return true;
}

__attribute__((cold)) bool accu_imem_short_write_payload(void)
{
    const uint32_t *last = max_imem_source + (MAX_IMEM_ROWS - 1) * PROGRESS_STRIDE / 4;
    const unsigned local = (MAX_IMEM_LOCAL & 0xfff) / 4;
    for (unsigned i = 0; i < PROGRESS_WIDTH / 4; ++i)
        if (sp_imem[(local + i) & 1023u] != last[i])
            return false;
    return true;
}

void accu_rsp_report(unsigned id, const struct accu_result *r, struct text_chunk *chunk, accu_text_line line)
{
    if (r->kind == ACCU_SKIPPED || r->kind == ACCU_PENDING)
        return;
    accu_rsp_detail_emit(id, chunk, line);
    volatile const struct rsp_cache_trace *cache = accu_rsp_cache_trace(id);
    if (cache) {
        for (unsigned after = 0; after < 2; ++after) {
            volatile const struct rsp_cache_sample *m = after ? &cache->after : &cache->before;
            line(chunk, "ACCU64/1 SPCACHE %u %s %08" PRIx32 " %08" PRIx32 " %08" PRIx32 " %08" PRIx32 "\n",
                      id, after ? "after" : "before", m->cached, m->backing_before_cache,
                      m->dmem[0], m->backing_after_cache);
        }
        line(chunk, "ACCU64/1 SPCACHE %u refill %08" PRIx32 "\n", id, cache->refilled);

        if (id == RSP_CACHE_WRITEBACK_TAG) {
            line(chunk, "ACCU64/1 SPCACHE %u tag %08" PRIx32 " %08" PRIx32 "\n",
                      id, cache->tag_before, cache->tag_after);
            line(chunk, "ACCU64/1 SPCACHE %u fresh-tag %08" PRIx32 "\n",
                      id, cache->tag_fresh);
        }
        if (id == RSP_CACHE_WRITEBACK_CONFLICT || id == RSP_CACHE_DIRTY_CONFLICT)
            line(chunk, "ACCU64/1 SPCACHE %u conflict %08" PRIx32 " %08" PRIx32 " %08" PRIx32 " %08" PRIx32 "\n",
                      id, cache->conflict.external, cache->conflict.cached,
                      cache->conflict.replacement, cache->conflict.backing);
    }

    const struct rsp_active_trace *active = accu_rsp_active_trace(id);
    if (active) {
        const char *status = !active->qualifying ? "unobserved" :
                             active->matching == active->qualifying ? "matched" : "mismatch";
        line(chunk, "ACCU64/1 SPACT %u %s %06" PRIx32 " %" PRIu32 " %u %u %u\n",
                  id, status, active->source, active->length,
                  active->busy, active->qualifying, active->matching);
        line(chunk, "ACCU64/1 SPACTDRAM %u %06" PRIx32 " %06" PRIx32
                  " %u %u %u %" PRIu32 "\n",
                  id, active->prior_dram, active->rsp_staged_dram, active->base_reads,
                  active->progress_reads, active->page_reads, active->readback_count);

        for (unsigned j = 0; j < RSP_ACTIVE_SAMPLES; ++j) {
            const struct rsp_active_sample *s = &active->samples[j];
            if (s->busy_before == 1 && s->busy_after == 1)
                line(chunk, "ACCU64/1 SPACTROW %u %u %06" PRIx32 " %04" PRIx32 " %06" PRIx32 "\n",
                          id, j, s->dram_before, s->mem, s->dram_after);
        }
    }
    const struct cpu_rsp_trace *overlap = accu_cpu_rsp_trace(id);
    if (overlap) {
        for (unsigned arm = 0; arm < CPU_RSP_ARMS; ++arm) {
            line(chunk, "ACCU64/1 CPUSP %u %u %+" PRId32 "\n",
                      id, arm, overlap->median_delta2[arm]);
            for (unsigned repeat = 0; repeat < CPU_RSP_REPEATS; ++repeat) {
                const struct cpu_rsp_sample *s = &overlap->samples[repeat][arm];
                int32_t delta = (int32_t)(s->count - overlap->samples[repeat][CPU_RSP_IDLE].count);
                line(chunk, "ACCU64/1 CPUSPROW %u %u %u %" PRIu32 " %+" PRId32
                          " %08" PRIx32 " %04" PRIx32 " %06" PRIx32 " %03" PRIx32
                          " %08" PRIx32 " %04" PRIx32 " %06" PRIx32 " %03" PRIx32
                          " %08" PRIx32 " %04" PRIx32 " %06" PRIx32 " %03" PRIx32 "\n",
                          id, arm, repeat, s->count, delta,
                          s->before.status, s->before.mem, s->before.dram, s->before.pc,
                          s->after.status, s->after.mem, s->after.dram, s->after.pc,
                          s->final.status, s->final.mem, s->final.dram, s->final.pc);
            }
        }
    }

    const struct cpu_rsp_beam_trace *beam = accu_cpu_rsp_beam_trace(id);
    if (beam) {
        line(chunk, "ACCU64/1 CPUBEAM %u %u %06" PRIx32 "\n", id, beam->line, beam->source);
        for (unsigned j = 0; j < beam->count; ++j) {
            const struct cpu_rsp_beam_sample *s = &beam->samples[j];
            line(chunk, "ACCU64/1 CPUBEAMROW %u %u %" PRIu32 " %" PRIu32
                      " %08" PRIx32 " %+" PRId32 " %04" PRIx32 " %06" PRIx32 " %03" PRIx32 "\n",
                      id, j, s->elapsed, s->loads, s->checksum, s->bytes,
                      s->final_mem, s->final_dram, s->failed);
            for (unsigned edge = 0; edge < 2; ++edge) {
                const struct cpu_rsp_beam_edge *e = edge ? &s->after : &s->before;
                line(chunk, "ACCU64/1 CPUBEAMEDGE %u %u %u %" PRIu32 " %" PRIu32
                          " %08" PRIx32 " %04" PRIx32 " %06" PRIx32 "\n",
                          id, j, edge, e->count, e->vi, e->status, e->mem, e->dram);
            }
        }
    }

    const struct rsp_irq_trace *irq = accu_rsp_irq_trace(id);
    if (irq) {
        line(chunk, "ACCU64/1 SPIRQ %u %" PRIu32 " %" PRIu32 "\n",
                  id, irq->first_seen, irq->ack_delay);
        for (unsigned j = 0; j < RSP_IRQ_SAMPLES; ++j) {
            const struct rsp_irq_sample *s = &irq->samples[j];
            line(chunk, "ACCU64/1 SPIRQROW %u %u %" PRIu32 " %" PRIu32 " %08" PRIx32 " %08" PRIx32 "\n",
                      id, j, s->count_before, s->count_after, s->mi, s->status);
        }

        if (id >= RSP_IRQ_NO_DP) {
            const struct rsp_irq_sample *s = &irq->staged;
            line(chunk, "ACCU64/1 SPIRQSTAGE %u %" PRIu32 " %" PRIu32 " %08" PRIx32 " %08" PRIx32 " %u\n",
                      id, s->count_before, s->count_after, s->mi, s->status, irq->delivered);
            for (unsigned j = 0; j < irq->delivered && j < RSP_IRQ_DELIVERY_MAX; ++j) {
                const struct rsp_irq_delivery *event = &irq->delivery[j];
                s = &event->post_ack;
                line(chunk, "ACCU64/1 SPIRQDELIVERY %u %u %02" PRIx32 " %" PRIu32 " %" PRIu32
                          " %08" PRIx32 " %08" PRIx32 "\n",
                          id, j, event->source, s->count_before, s->count_after, s->mi, s->status);
            }
        }
    }

    const struct rsp_progress_trace *trace = accu_rsp_progress_trace(id);
    if (!trace)
        return;
    for (unsigned j = 0; j < trace->count; ++j) {
        const struct rsp_progress_sample *s = &trace->samples[j];
        line(chunk, "ACCU64/1 SPDMA %u %u %06" PRIx32 " %" PRIu32 " %" PRIu32
                  " %08" PRIx32 " %06" PRIx32 " %04" PRIx32 " %06" PRIx32 " %08" PRIx32 "\n",
                  id, j, trace->source, s->count_before, s->count_after,
                  s->status_before, s->dram_before, s->mem, s->dram_after, s->status_after);
    }

    if (trace->have_marker)
        line(chunk, "ACCU64/1 SPDMARK %u %08" PRIx32 " %08" PRIx32 " %08" PRIx32 "\n",
                  id, trace->marker_status_before, trace->marker, trace->marker_status_after);
}

/* The inbound image is read-only across visits. Reload the pinned worker
 * from its first incoming row and reset only the writable gap and state. */
__attribute__((section(".text.accu64.after_scopes.final.51.imem_write_aperture_stage")))
uint32_t accu_imem_halt_aperture_stage(const struct imem_halt_geometry *g, bool idle)
{
    imem_queue_output_init();
    write_program(max_imem_source + PROGRAM_OFFSET / 4, IMEM_HALT_WORDS);
    if (idle) {
        /* Keep the same WLEN PC and outgoing bytes, with a short prologue. */
        const uint32_t *const tail = max_imem_source + (MAX_IMEM_ROWS - 1) * PROGRESS_STRIDE / 4;
        for (unsigned i = (IQ_LOCAL & 0xfff) / 4; i < PROGRESS_WIDTH / 4; ++i)
            sp_imem[i] = tail[i];
        sp_imem[PROGRAM_OFFSET / 4 + 7] = 0;
        sp_imem[PROGRAM_OFFSET / 4 + 8] = 0x340a0001u; /* ori $10,$0,1 */
        sp_registers[MEM_ADDR] = IQ_LOCAL;
        sp_registers[DRAM_ADDR] = g->successor;
    }
    sp_dmem[0x100 / 4] = g->source;
    sp_dmem[0x104 / 4] = g->successor;
    sp_dmem[0x108 / 4] = UINT32_MAX;
    sp_dmem[0x10c / 4] = SP_STOP;
    sp_dmem[0x110 / 4] = 0;
    sp_dmem[0x114 / 4] = UINT32_MAX;
    *sp_pc = PROGRAM_OFFSET;
    sync_access();
    return sp_imem[g->stop_pc / 4 + 1];
}

__attribute__((section(".text.accu64.after_scopes.final.51.imem_write_aperture_payload")))
bool accu_imem_halt_idle_payload(const struct imem_halt_geometry *g, uint32_t *words)
{
    words[0] = sp_dmem[0x108 / 4];
    words[1] = sp_imem[g->stop_pc / 4 + 1];
    words[2] = sp_dmem[0x110 / 4];
    return imem_queue_output_matches(g->successor, &words[3], &words[4]) &&
           words[0] <= 1 && words[1] == (0x340b0000u | IMEM_HALT_OLD);
}

#include "rsp_imem_turn.inc"
