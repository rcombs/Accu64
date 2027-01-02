#include "memory_map.h"
#include "probe_capture.h"
#include "rdp/rdp_test.h"
#include <rdk.h>

enum {
    SP_DMEM_BASE = 0xa4000000u, SP_IMEM_BASE = 0xa4001000u,
    SP_STATUS_ADDRESS = 0xa4040010u, SP_SCRATCH_OFFSET = 0xfe0,
    SP_MIRROR_MASK = 0x3e000u,
    FIRST_WORD = 0x91a2b3c4, SECOND_WORD = 0x5a6b7c8d, STORE_WORD = 0x12345678,
};

static _Alignas(16) uint32_t ram_scratch[4];
static volatile uint32_t *sp_saved_base;
static uint32_t sp_saved[2][2];
static uint32_t saved_vi_origin;

static volatile uint32_t *bus_word(uint32_t addr)
{
    return (void *)(uintptr_t)addr;
}

static uint32_t irq_off(void)
{
    uint32_t sr;
    __asm__ volatile("mfc0 %0,$12" : "=r"(sr));
    __asm__ volatile("mtc0 %0,$12; nop; nop; nop" :: "r"(sr & ~1u) : "memory");
    return sr;
}

static void store_byte(volatile uint32_t *base, uint32_t value)
{
    __asm__ volatile("sb %0,2(%1)" :: "r"(value), "r"(base) : "memory");
}

static void store_half(volatile uint32_t *base, uint32_t value)
{
    __asm__ volatile("sh %0,2(%1)" :: "r"(value), "r"(base) : "memory");
}

static void store_double(volatile uint32_t *base, uint64_t value)
{
    __asm__ volatile("sd %0,0(%1)" :: "r"(value), "r"(base) : "memory");
}

static uint64_t load_double(volatile uint32_t *base)
{
    uint64_t value;
    __asm__ volatile("ld %0,0(%1)" : "=r"(value) : "r"(base) : "memory");
    return value;
}

static unsigned check_widths(unsigned id, volatile uint32_t *base, bool ram)
{
    const uint32_t address = (uintptr_t)base;
    const uint64_t pair = ((uint64_t)FIRST_WORD << 32) | SECOND_WORD;
    unsigned failed = 0;
    base[0] = FIRST_WORD;
    base[1] = SECOND_WORD;
    dma_barrier();
    uint32_t byte, half;
    __asm__ volatile("lbu %0,2(%2); lhu %1,2(%2)"
                     : "=&r"(byte), "=r"(half) : "r"(base) : "memory");
    accu_memory_map_record(id, address + 2, FIRST_WORD, byte, half);
    failed |= byte != 0xb3u || half != 0xb3c4u;

    if (ram)
        failed |= (unsigned)(load_double(base) != pair) << 1;

    store_byte(base, STORE_WORD);
    dma_barrier();
    uint32_t actual = base[0];
    uint32_t expected = ram ? 0x91a278c4u : 0x34567800u;
    accu_memory_map_record(id, address + 2, expected, STORE_WORD, actual);
    failed |= (unsigned)(actual != expected || base[1] != SECOND_WORD) << 2;

    base[0] = FIRST_WORD;
    dma_barrier();
    store_half(base, STORE_WORD);
    dma_barrier();
    actual = base[0];
    expected = ram ? 0x91a25678u : STORE_WORD;
    accu_memory_map_record(id, address + 2, expected, STORE_WORD, actual);
    failed |= (unsigned)(actual != expected || base[1] != SECOND_WORD) << 3;

    const uint64_t tag = UINT64_C(0x13579be02468acf1);
    store_double(base, tag);
    dma_barrier();
    uint32_t high = base[0], low = base[1];
    accu_memory_map_record(id, address, high, (uint32_t)(tag >> 32), low);
    failed |= (unsigned)(high != tag >> 32 ||
                         low != (ram ? (uint32_t)tag : SECOND_WORD)) << 4;
    return failed;
}

void accu_map_ram_widths(struct accu_result *r)
{
    accu_exact(r, check_widths(MAP_RAM_WIDTHS, UncachedAddr(ram_scratch), true), 0);
}

static void restore_sp_memory(void)
{
    for (unsigned bank = 0; bank < 2; ++bank) {
        volatile uint32_t *p = sp_saved_base + bank * (0x1000 / 4);
        p[0] = sp_saved[bank][0];
        p[1] = sp_saved[bank][1];
    }
    dma_barrier();
}

static bool claim_sp_memory(struct accu_result *r, unsigned offset)
{
    irq_off();
    if ((*bus_word(SP_STATUS_ADDRESS) & 0xdu) != 1) {
        accu_skip(r, 1);
        return false;
    }
    sp_saved_base = bus_word(SP_DMEM_BASE + offset);
    for (unsigned bank = 0; bank < 2; ++bank) {
        volatile uint32_t *p = sp_saved_base + bank * (0x1000 / 4);
        sp_saved[bank][0] = p[0];
        sp_saved[bank][1] = p[1];
    }
    accu_on_cleanup(restore_sp_memory);
    return true;
}

void accu_map_sp_widths(struct accu_result *r)
{
    accu_memory_map_progress(MAP_SP_WIDTHS, SP_DMEM_BASE + SP_SCRATCH_OFFSET);
    if (claim_sp_memory(r, SP_SCRATCH_OFFSET))
        accu_exact(r, check_widths(MAP_SP_WIDTHS, sp_saved_base, false), 0);
}

void accu_map_sp_mirrors(struct accu_result *r)
{
    accu_memory_map_progress(MAP_SP_MIRRORS, SP_DMEM_BASE | 0x2000u | SP_SCRATCH_OFFSET);
    if (!claim_sp_memory(r, SP_SCRATCH_OFFSET))
        return;
    static const uint32_t offsets[] = {0x2000, 0x4000, 0x8000, 0x10000, 0x20000, SP_MIRROR_MASK};
    unsigned failed = 0;
    for (unsigned bank = 0; bank < 2; ++bank) {
        uint32_t address = (bank ? SP_IMEM_BASE : SP_DMEM_BASE) + SP_SCRATCH_OFFSET;

        volatile uint32_t *base = bus_word(address);
        for (unsigned i = 0; i < sizeof offsets / sizeof *offsets; ++i) {
            uint32_t tag = FIRST_WORD ^ offsets[i] ^ bank;
            volatile uint32_t *alias = bus_word(address | offsets[i]);
            *base = tag;
            dma_barrier();
            uint32_t forward = *alias;
            *alias = ~tag;
            dma_barrier();
            uint32_t reverse = *base;
            accu_memory_map_record(MAP_SP_MIRRORS, address | offsets[i], tag, forward, reverse);
            failed |= (unsigned)(forward != tag || reverse != ~tag) << (bank * 6 + i);
        }
    }

    accu_exact(r, failed, 0);
}

static void restore_vi_origin(void)
{
    *bus_word(0xa4400004u) = saved_vi_origin;
    dma_barrier();
}

void accu_map_register_mirrors(struct accu_result *r)
{
    /* Sample two aliases inside each block. Avoid PIF and RDP test commands
       and use state that should stay stable while the devices are parked. */
    static const struct { uint32_t address, far_offset; } cases[] = {
        {0xa4040010, 0x3ffe0}, {0xa4100008, 0xfffe0}, {0xa4300004, 0xffff0},
        {0xa4400004, 0xfffc0}, {0xa450000c, 0xfffe0}, {0xa4600014, 0xfffc0},
        {0xa470000c, 0xfffe0}, {0xa4800000, 0xfffc0},
    };
    accu_memory_map_progress(MAP_RCP_REGISTER_MIRRORS, cases[0].address);
    irq_off();
    if ((*bus_word(SP_STATUS_ADDRESS) & 0xdu) != 1 ||
        (*bus_word(0xa410000cu) & 0x740u) ||
        (*bus_word(0xa4400000u) & 3u) || (*bus_word(0xa450000cu) & 0xc0000000u) ||
        (*bus_word(0xa4600010u) & 3u) || (*bus_word(0xa4800018u) & 3u)) {
        accu_skip(r, 1);
        return;
    }

    unsigned failed = 0;
    for (unsigned i = 0; i < sizeof cases / sizeof *cases; ++i) {
        uint32_t address = cases[i].address, far = cases[i].far_offset;
        accu_memory_map_progress(MAP_RCP_REGISTER_MIRRORS, address | far);
        uint32_t canonical = *bus_word(address);
        uint32_t near_value = *bus_word(address | (far & -far));
        uint32_t far_value = *bus_word(address | far);
        accu_memory_map_record(MAP_RCP_REGISTER_MIRRORS, address, canonical, near_value, far_value);
        /* AI_STATUS has changing undocumented bits even with DMA idle.
           Compare only its documented DMA flags. */
        uint32_t read_mask = address == 0xa450000cu ? 0xc0000000u : UINT32_MAX;
        uint32_t mismatch = ((canonical ^ near_value) | (canonical ^ far_value)) & read_mask;
        failed |= (unsigned)(mismatch != 0) << i;
    }
    const uint32_t origin = 0xa4400004u, mirror = origin | 0x40u;
    saved_vi_origin = *bus_word(origin);
    accu_on_cleanup(restore_vi_origin);
    uint32_t tag = saved_vi_origin ^ 0x20u;
    *bus_word(mirror) = tag;
    dma_barrier();

    uint32_t actual = *bus_word(origin);
    accu_memory_map_record(MAP_RCP_REGISTER_MIRRORS, mirror, saved_vi_origin, tag, actual);
    failed |= (unsigned)(actual != tag) << 8;
    accu_exact(r, failed, 0);
}

static void read_expected_stall(struct accu_result *r, unsigned id, uint32_t address, bool doubleword)
{
    accu_memory_map_progress(id, address);
    irq_off();
    volatile uint32_t *target = bus_word(address);
    uint64_t value = doubleword ? load_double(target) : *target;
    accu_memory_map_record(id, address, 0, (uint32_t)(value >> 32), (uint32_t)value);
    accu_exact(r, 1, 0);
}

void accu_map_sp_hole_stall(struct accu_result *r)
{
    read_expected_stall(r, MAP_SP_HOLE_STALL, 0xa40c0020, false);
}

void accu_map_rcp_double_stall(struct accu_result *r)
{
    read_expected_stall(r, MAP_RCP_DOUBLE_READ_STALL, 0xa4300000, true);
}

void accu_map_si_double_stall(struct accu_result *r)
{
    read_expected_stall(r, MAP_SI_DOUBLE_READ_STALL, 0xbfc007c0, true);
}

void accu_map_pi_double_stall(struct accu_result *r)
{
    read_expected_stall(r, MAP_PI_DOUBLE_READ_STALL, 0xb0000000, true);
}

enum {
    SP_LOAD_OFFSET = 0x240,
    SLOT_LW = 0x8c820000u, SLOT_LD = 0xdc820000u,
    /* RDK reserves code 0 for scheduling and codes below 0x10000 for
       its own handlers. An unclaimed application code reaches the
       critical exception handler with the original Cause and EPC. */
    SLOT_SYSCALL = (0x10000u << 6) | 0x0c,
    SP_LOAD_MAGIC = 0x534c5831, /* SLX1 */
    RAM_HIGH = 0x2e3d4c5b, RAM_LOW = 0xa4b3c2d1u,
    SP_IDLE_MASK = SP_STATUS_HALTED | SP_STATUS_DMA_BUSY | SP_STATUS_DMA_FULL,
};

static _Alignas(32) uint32_t sp_load_code[8];
static volatile uint32_t *sp_load_target;
static uint32_t sp_load_saved[2];
static struct sp_load_report {
    uint32_t magic, version, address, slot, opcode, status, word, peer, ram_hi, ram_lo, cause, epc;
} sp_load_report;
typedef uint64_t (*sp_load_slot)(volatile uint32_t *);

static void restore_sp_load_words(void)
{
    sp_load_target[0] = sp_load_saved[0];
    sp_load_target[1] = sp_load_saved[1];
    dma_barrier();
}

static sp_load_slot stage_sp_load_slot(uint32_t opcode)
{
    sp_load_code[0] = opcode;
    sp_load_code[1] = 0x03e00008; /* JR RA */
    sp_load_code[2] = 0;
    data_cache_hit_writeback(sp_load_code, sizeof sp_load_code);
    dma_barrier();
    inst_cache_hit_invalidate(sp_load_code, sizeof sp_load_code);
    return (sp_load_slot)(uintptr_t)sp_load_code;
}

static void verify_sp_load_syscall(struct accu_result *r)
{
    if (r->kind == ACCU_EXPECTED_FAULT || r->kind == ACCU_FAULT) {
        sp_load_report.cause = r->value;
        sp_load_report.epc = r->lower;
        accu_memory_map_record(MAP_SP_IMEM_LD_CONTROL, r->lower, r->value, r->upper,
                              (uintptr_t)sp_load_code);
    }
    /* VR4300 UM §6.4.10. The guard checks ExcCode. The slot has no
       preceding branch, so require its exact EPC and a clear BD bit. */
    if (r->kind == ACCU_EXPECTED_FAULT)
        accu_exact(r, (r->value & 0x80000000u) || r->lower != (uintptr_t)sp_load_code, 0);
    accu_probe_capture(MAP_SP_IMEM_LD_CONTROL, &sp_load_report, sizeof sp_load_report);
}

__attribute__((noinline)) static void sp_load_probe(struct accu_result *r, unsigned id, uint32_t address)
{
    const bool syscall = id == MAP_SP_IMEM_LD_CONTROL;
    volatile uint32_t *const status = bus_word(SP_STATUS_ADDRESS);
    irq_off();
    const uint32_t initial_status = *status;
    if (syscall) {
        sp_load_report = (struct sp_load_report){
            .magic = SP_LOAD_MAGIC, .version = 1, .address = address,
            .slot = (uintptr_t)sp_load_code, .status = initial_status,
        };
        accu_after_cleanup(verify_sp_load_syscall);
    }
    if ((initial_status & SP_IDLE_MASK) != SP_STATUS_HALTED) {
        accu_skip(r, 1);
        return;
    }

    volatile uint32_t *const local = bus_word(address);
    volatile uint32_t *const ram = UncachedAddr(ram_scratch);
    sp_load_target = local;
    sp_load_saved[0] = local[0];
    sp_load_saved[1] = local[1];
    accu_on_cleanup(restore_sp_load_words);
    local[0] = FIRST_WORD;
    local[1] = SECOND_WORD;
    ram[0] = RAM_HIGH;
    ram[1] = RAM_LOW;
    dma_barrier();

    const uint32_t word = stage_sp_load_slot(SLOT_LW)(local);
    const uint64_t ram_pair = stage_sp_load_slot(SLOT_LD)(ram);
    const uint32_t sp_status = *status;
    const uint32_t peer = local[1];
    if (syscall) {
        sp_load_report.status = sp_status;
        sp_load_report.word = word;
        sp_load_report.peer = peer;
        sp_load_report.ram_hi = ram_pair >> 32;
        sp_load_report.ram_lo = ram_pair;
    }
    if (word != FIRST_WORD || peer != SECOND_WORD ||
            ram_pair != ((uint64_t)RAM_HIGH << 32 | RAM_LOW) ||
            (sp_status & SP_IDLE_MASK) != SP_STATUS_HALTED) {
        accu_memory_map_record(id, address, sp_status, word, peer);
        accu_memory_map_record(id, (uintptr_t)ram, 0, (uint32_t)(ram_pair >> 32), (uint32_t)ram_pair);
        accu_exact(r, 2, 0);
        return;
    }

    const uint32_t opcode = syscall ? SLOT_SYSCALL : SLOT_LD;
    const sp_load_slot access = stage_sp_load_slot(opcode);
    if (syscall) {
        sp_load_report.opcode = opcode;
        accu_expect_exception(8);
    }
    accu_memory_map_sp_load_armed(id, address, (uintptr_t)access, opcode, sp_status, word, ram_pair);
    const uint64_t value = access(local);
    accu_memory_map_record(id, address, sp_status, (uint32_t)(value >> 32), (uint32_t)value);

    accu_exact(r, 1, 0);
}

void accu_map_sp_imem_ld_stall(struct accu_result *r)
{
    sp_load_probe(r, MAP_SP_IMEM_LD_STALL, SP_IMEM_BASE + SP_LOAD_OFFSET);
}

void accu_map_sp_imem_ld_control(struct accu_result *r)
{
    sp_load_probe(r, MAP_SP_IMEM_LD_CONTROL, SP_IMEM_BASE + SP_LOAD_OFFSET);
}

void accu_map_sp_dmem_ld_stall(struct accu_result *r)
{
    sp_load_probe(r, MAP_SP_DMEM_LD_STALL, SP_DMEM_BASE + SP_LOAD_OFFSET);
}

void accu_map_rcp_cached_stall(struct accu_result *r)
{
    read_expected_stall(r, MAP_RCP_CACHED_STALL, 0x84300004, false);
}

void accu_map_si_cached_stall(struct accu_result *r)
{
    read_expected_stall(r, MAP_SI_CACHED_STALL, 0x9fc007c0, false);
}

void accu_map_pi_cached_stall(struct accu_result *r)
{
    read_expected_stall(r, MAP_PI_CACHED_STALL, 0x90000000, false);
}

static uint32_t xkphys_word(uint32_t physical, uint32_t sr)
{
    uint32_t value;
    const uint64_t address = UINT64_C(0x9000000000000000) | physical;
    __asm__ volatile("mtc0 %[enabled],$12; nop; nop; nop\n\t"
                     "lw %[value],0(%[address])\n\t"
                     "mtc0 %[disabled],$12; nop; nop; nop"
                     : [value] "=&r"(value)
                     : [address] "r"(address), [enabled] "r"((sr & ~1u) | 0x80u),
                       [disabled] "r"(sr & ~1u) : "memory");
    return value;
}

void accu_map_external_sysad_stall(struct accu_result *r)
{
    const uint32_t address = 0x80000020u;
    accu_memory_map_progress(MAP_EXTERNAL_SYSAD_STALL, address);
    uint32_t value = xkphys_word(address, irq_off());
    accu_memory_map_record(MAP_EXTERNAL_SYSAD_STALL, address, 0, 0, value);
    accu_exact(r, 1, 0);
}

void accu_map_pi_high_open_bus(struct accu_result *r)
{
    const uint32_t physical = 0x20000124u;
    accu_memory_map_progress(MAP_PI_HIGH_OPEN_BUS, physical);
    uint32_t sr = irq_off();
    uint32_t first = *bus_word(0xbfd00124u);
    uint32_t second = xkphys_word(physical, sr);
    accu_memory_map_record(MAP_PI_HIGH_OPEN_BUS, 0x1fd00124u, 0x01240124, 0, first);
    accu_memory_map_record(MAP_PI_HIGH_OPEN_BUS, physical, 0x01240124, 0, second);

    accu_observe(r, (uint32_t)(first == 0x01240124) | ((uint32_t)(second == 0x01240124) << 1));
}

struct map_tlb_state {
    uint32_t index, mask, lo0, lo1;
    uint64_t hi;
};
static struct map_tlb_state tlb_caller, tlb_slot;
static bool tlb_borrowed;

#define TLB_READ(op, reg, output) __asm__ volatile(op " %0,$" #reg : "=r"(output))
#define TLB_WRITE(op, reg, input) __asm__ volatile(op " %0,$" #reg "\n\tnop; nop; nop" :: "r"(input) : "memory")

static void read_tlb_state(struct map_tlb_state *state)
{
    TLB_READ("mfc0", 0, state->index);
    TLB_READ("mfc0", 5, state->mask);
    TLB_READ("mfc0", 2, state->lo0);
    TLB_READ("mfc0", 3, state->lo1);
    TLB_READ("dmfc0", 10, state->hi);
}

static void write_tlb_state(const struct map_tlb_state *state)
{
    TLB_WRITE("mtc0", 0, state->index);
    TLB_WRITE("mtc0", 5, state->mask);
    TLB_WRITE("mtc0", 2, state->lo0);
    TLB_WRITE("mtc0", 3, state->lo1);
    TLB_WRITE("dmtc0", 10, state->hi);
}

static void restore_tlb(void)
{
    if (tlb_borrowed) {
        write_tlb_state(&tlb_slot);
        __asm__ volatile("tlbwi; nop; nop; nop" ::: "memory");
    }
    write_tlb_state(&tlb_caller);
}

/* Use translation to reach the bus through a different virtual segment. A
 * translation fault must be distinguished from an access that reached the mapped
 * device. */
void accu_map_tlb_segments(struct accu_result *r)
{
    enum { SLOT = 31 };
    static const uint32_t bases[] = {0x02000000, 0xc2000000, 0xe2000000};
    accu_memory_map_progress(MAP_TLB_SEGMENTS, bases[0]);
    irq_off();
    uint32_t wired;
    TLB_READ("mfc0", 6, wired);
    if (wired > SLOT) {
        accu_skip(r, 1);
        return;
    }
    tlb_borrowed = false;
    read_tlb_state(&tlb_caller);
    accu_on_cleanup(restore_tlb);

    /* Any matching VPN in the caller's ASID would make installing a second
       entry unsafe, including a match against an invalid entry. */
    for (unsigned i = 0; i < sizeof bases / sizeof *bases; ++i) {
        uint64_t hi = (uint64_t)(int64_t)(int32_t)bases[i] | (tlb_caller.hi & 0xff);
        TLB_WRITE("dmtc0", 10, hi);
        __asm__ volatile("tlbp; nop; nop; nop" ::: "memory");
        int32_t index;
        TLB_READ("mfc0", 0, index);
        if (index >= 0) {
            accu_skip(r, 2);
            return;
        }
    }

    TLB_WRITE("mtc0", 0, (uint32_t)SLOT);
    __asm__ volatile("tlbr; nop; nop; nop" ::: "memory");
    read_tlb_state(&tlb_slot);
    tlb_borrowed = true;

    uint32_t physical = (uintptr_t)ram_scratch & 0x1fffffff;
    volatile uint32_t *backing = UncachedAddr(ram_scratch);
    enum { UNCACHED_VALID_DIRTY = (2 << 3) | (1 << 2) | (1 << 1) };
    struct map_tlb_state entry = {
        .index = SLOT, .lo0 = ((physical >> 12) << 6) | UNCACHED_VALID_DIRTY,
    };
    unsigned failed = 0;
    for (unsigned i = 0; i < sizeof bases / sizeof *bases; ++i) {
        entry.hi = (uint64_t)(int64_t)(int32_t)bases[i] | (tlb_caller.hi & 0xff);
        write_tlb_state(&entry);
        __asm__ volatile("tlbwi; nop; nop; nop" ::: "memory");

        uint32_t address = bases[i] | (physical & 0xfff);
        volatile uint32_t *alias = bus_word(address);
        uint32_t tag = FIRST_WORD + i;
        *backing = tag;
        dma_barrier();
        uint32_t forward = *alias;
        *alias = ~tag;
        dma_barrier();
        uint32_t reverse = *backing;
        accu_memory_map_record(MAP_TLB_SEGMENTS, address, tag, forward, reverse);
        failed |= (unsigned)(tag != forward || ~tag != reverse) << i;
    }

    accu_exact(r, failed, 0);
}

void accu_map_device_test_registers(struct accu_result *r)
{
    static const uint32_t registers[] = {0xa4080004, 0xa4200000, 0xa4200004, 0xa4200008};
    for (unsigned i = 0; i < sizeof registers / sizeof *registers; ++i) {
        uint32_t address = registers[i];
        accu_memory_map_progress(MAP_DEVICE_TEST_REGISTERS, address);
        uint32_t value = *bus_word(address);
        accu_memory_map_record(MAP_DEVICE_TEST_REGISTERS, address, 0, 0, value);
    }

    accu_observe(r, sizeof registers / sizeof *registers);
}

void accu_map_sp_hole_write(struct accu_result *r)
{
    const uint32_t address = 0xa40c0020u;
    accu_memory_map_progress(MAP_SP_HOLE_WRITE, address);
    if (!claim_sp_memory(r, address & 0xfff))
        return;
    volatile uint32_t *dmem = sp_saved_base, *imem = dmem + 0x1000 / 4;
    *dmem = FIRST_WORD;
    *imem = SECOND_WORD;
    dma_barrier();
    *bus_word(address) = STORE_WORD;
    dma_barrier();
    accu_memory_map_record(MAP_SP_HOLE_WRITE, address, FIRST_WORD, STORE_WORD, *dmem);
    accu_memory_map_record(MAP_SP_HOLE_WRITE, SP_IMEM_BASE + (address & 0xfff), SECOND_WORD, STORE_WORD, *imem);

    accu_exact(r, (unsigned)(*dmem != FIRST_WORD) | ((unsigned)(*imem != SECOND_WORD) << 1), 0);
}

void accu_map_external_sysad_write(struct accu_result *r)
{
    const uint32_t physical = 0x80000020u;
    const uint64_t address = UINT64_C(0x9000000000000000) | physical;
    volatile uint32_t *sentinel = UncachedAddr(ram_scratch);
    accu_memory_map_progress(MAP_EXTERNAL_SYSAD_WRITE, physical);
    *sentinel = FIRST_WORD;
    dma_barrier();
    uint32_t disabled = irq_off() & ~1u;
    __asm__ volatile("mtc0 %[enabled],$12; nop; nop; nop\n\t"
                     "sw %[value],0(%[address]); sync\n\t"
                     "mtc0 %[disabled],$12; nop; nop; nop"
                     :: [address] "r"(address), [value] "r"((uint32_t)STORE_WORD),
                        [enabled] "r"(disabled | 0x80u), [disabled] "r"(disabled) : "memory");

    uint32_t observed = *sentinel;
    accu_memory_map_record(MAP_EXTERNAL_SYSAD_WRITE, physical, FIRST_WORD, STORE_WORD, observed);
    accu_exact(r, observed, FIRST_WORD);
}

void accu_map_pif_boot_rom(struct accu_result *r)
{
    static const uint32_t addresses[] = {0xbfc00000, 0xbfc007bc};
    unsigned failed = 0;
    for (unsigned i = 0; i < sizeof addresses / sizeof *addresses; ++i) {
        uint32_t address = addresses[i];
        accu_memory_map_progress(MAP_PIF_BOOT_ROM, address);
        uint32_t first = *bus_word(address);
        uint32_t second = *bus_word(address);
        accu_memory_map_record(MAP_PIF_BOOT_ROM, address, 0, first, second);
        failed |= (unsigned)((first | second) != 0) << i;
    }

    accu_exact(r, failed, 0);
}
