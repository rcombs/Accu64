#include "console_output.h"
#include "test_policy.h"
#include "memory_map.h"
#include "cop1/cop1_pack.h"
#include "rsp/rsp_vector_issue.h"
#include "ai/ai_setup.h"
#include "refresh.h"
#include "refresh_pause.h"
#include "dcache/dcache_index_spacing.h"
#include "probe_capture.h"
#include "rdram_fixtures.h"
#include "rdp/rdp_test.h"
#include "rdp/rdp_vi.h"
#include "rdp/rdp_startup.h"
#include "rdp/rdp_medium_row_layout.h"
#include "sp/sp_dma_response.h"
#include "si/si_visibility.h"
#include "si/eeprom_timing.h"
#include "contention/device_overlap.h"

#include <inttypes.h>
#include <rdk.h>

void accu_memory_map_progress(unsigned id, uint32_t address)
{
    if (accu_console_interactive())
        accu_console_printf("ACCU64/1 MEMMAPTRY %u %08" PRIx32 "\n", id, address);
}

void accu_memory_map_sp_load_armed(unsigned id, uint32_t address, uint32_t pc,
                                 uint32_t opcode, uint32_t status, uint32_t word, uint64_t ram)
{
    if (!accu_console_interactive()) return;
    accu_console_printf("ACCU64/1 MEMMAPARM %u %08" PRIx32 " %08" PRIx32 " %08" PRIx32
                        " %08" PRIx32 " %08" PRIx32 " %08" PRIx32 " %08" PRIx32 "\n"
                        "ACCU64/1 MEMMAPTRY %u %08" PRIx32 "\n",
                        id, address, pc, opcode, status, word, (uint32_t)(ram >> 32), (uint32_t)ram, id, address);
}

enum {
    MAP_DPC_CLOCK = MAP_FIRST, MAP_RCP_READ_ONLY, MAP_OPEN_READ, MAP_OPEN_WRITE,
    MAP_RDRAM_REGISTERS, MAP_RDRAM_RESERVED_READ, MAP_RDRAM_RESERVED_WRITE,
    MAP_RAM_READ, MAP_RAM_WRITE,
    RDRAM_FIRST = 0xa3f00000u, RDRAM_ABSENT = 0xa3f7fc00u, RDRAM_BROADCAST = 0xa3f80000u,
    RDRAM_MODE_INDEX = 3, RDRAM_MODE_CURRENT_MASK = 0x00c0c0c0,
    RDRAM_REF_ROW = 0x14, RDRAM_RESERVED = 0x28, RDRAM_REGISTER_END = 0x40,
    RDRAM_ROW = 0x200, RDRAM_APERTURE_END = 0x400,
    MI_RDRAM_MODE = 0x200, MI_SET_RDRAM_MODE = 0x2000, MI_CLEAR_RDRAM_MODE = 0x1000,
    DPC_ACTIVE = DPC_BUSY | 0x38, DPC_CLOCK_INDEX = 4, DPC_CLOCK_MASK = 0x00ffffff,
    CLOCK_PROBE_TIMEOUT = 4096,
};

enum {
    RDRAM_DEFINED_RANGE, RDRAM_RESERVED_READ_RANGE, RDRAM_RESERVED_WRITE_RANGE,
    RDRAM_ABSENT_READ_RANGE, RDRAM_ABSENT_WRITE_RANGE,
    RDRAM_WIDE_READ_RANGE, RDRAM_WIDE_WRITE_RANGE,
};
struct map_sample { uint32_t address, before, operand, after; };
enum {
    TRACE_MAX = 32,
    LATE_MAP_TRACE = MAP_RDRAM_BROADCAST,
    DEFERRED_TRACES = LATE_MAP_TRACE - MAP_FIRST,
};
struct map_trace { unsigned count; struct map_sample sample[TRACE_MAX]; };
static struct map_trace *deferred_traces;
static struct map_trace late_traces[MAP_END - LATE_MAP_TRACE]
    __attribute__((section(".gnu.linkonce.b.accu64_late_map_traces")));

static struct map_trace *trace_for(unsigned id)
{
    if (id < MAP_FIRST + DEFERRED_TRACES)
        return deferred_traces ? &deferred_traces[id - MAP_FIRST] : NULL;
    return &late_traces[id - LATE_MAP_TRACE];
}

struct register_range { unsigned id; uint32_t first, end; bool write; };
static const struct register_range register_ranges[] = {
    [RDRAM_DEFINED_RANGE] = {MAP_RDRAM_REGISTERS, RDRAM_FIRST, RDRAM_FIRST + RDRAM_RESERVED, false},
    [RDRAM_RESERVED_READ_RANGE] = {MAP_RDRAM_RESERVED_READ, RDRAM_FIRST + RDRAM_RESERVED,
                                  RDRAM_FIRST + RDRAM_REGISTER_END, false},
    [RDRAM_RESERVED_WRITE_RANGE] = {MAP_RDRAM_RESERVED_WRITE, RDRAM_FIRST + RDRAM_RESERVED,
                                   RDRAM_FIRST + RDRAM_REGISTER_END, true},
    [RDRAM_ABSENT_READ_RANGE] = {MAP_RDRAM_ABSENT_DEVICE, RDRAM_ABSENT,
                                RDRAM_ABSENT + RDRAM_REGISTER_END, false},
    [RDRAM_ABSENT_WRITE_RANGE] = {MAP_RDRAM_ABSENT_WRITE, RDRAM_ABSENT,
                                 RDRAM_ABSENT + RDRAM_REGISTER_END, true},
    [RDRAM_WIDE_READ_RANGE] = {MAP_RDRAM_WIDE_READ, RDRAM_FIRST + RDRAM_REGISTER_END,
                              RDRAM_FIRST + RDRAM_APERTURE_END, false},
    [RDRAM_WIDE_WRITE_RANGE] = {MAP_RDRAM_WIDE_WRITE, RDRAM_FIRST + RDRAM_REGISTER_END,
                               RDRAM_FIRST + RDRAM_APERTURE_END, true},

};

static _Alignas(16) uint32_t ram_words[4];
static uint32_t saved_rdram_mode;
#define selected_address accu_test_selected_argument
static const uint32_t patterns[] = {0x13579be0u, 0xeca8641fu};
static const uint32_t open_addresses[] = {
    0xa4500008u, 0xa4500010u, 0xa4500014u, 0xa4800008u, 0xbfc00800u,
};
static const uint32_t rcp_hole = 0xa4900020u;
static const uint32_t rdram_high_bases[] = {0xa1000000u, 0xa2000000u, 0xa3800000u};

static bool rdram_reserved_slot(uint32_t address)
{
    return (address & (RDRAM_REGISTER_END - 1)) >= RDRAM_RESERVED;
}

static volatile uint32_t *word_at(uint32_t address)
{
    return (void *)(uintptr_t)address;
}

static void set_cpu_status(uint32_t status)
{
    __asm__ volatile("mtc0 %0,$12; nop; nop; nop" :: "r"(status) : "memory");
}

static uint32_t mask_cpu_interrupts(void)
{
    uint32_t status;
    __asm__ volatile("mfc0 %0,$12" : "=r"(status));
    set_cpu_status(status & ~1u);
    return status;
}

void accu_memory_map_begin(unsigned id)
{
    if (id < MAP_FIRST || id >= MAP_END)
        return;
    if (id < MAP_FIRST + DEFERRED_TRACES) {
        static struct map_trace layout[DEFERRED_TRACES] ACCU_TRACE_LAYOUT;
        deferred_traces = accu_trace_work(layout, sizeof layout);
    }
    struct map_trace *const trace = trace_for(id);
    if (trace)
        trace->count = 0;
}

void accu_memory_map_record(unsigned id, uint32_t address,
                            uint32_t before, uint32_t operand, uint32_t after)
{
    struct map_trace *const trace = trace_for(id);
    if (!trace)
        return;
    assert(trace->count < TRACE_MAX);
    if (trace->count < TRACE_MAX)
        trace->sample[trace->count++] = (struct map_sample){address, before, operand, after};
}

void accu_memory_map_emit(unsigned id, struct text_chunk *chunk,
                          void (*emit)(struct text_chunk *, const char *, ...))
{
    if (id < MAP_FIRST || id >= MAP_END)
        return;
    const struct map_trace *const trace = trace_for(id);
    if (!trace)
        return;
    for (unsigned i = 0; i < trace->count; ++i) {
        const struct map_sample *s = &trace->sample[i];
        emit(chunk, "ACCU64/1 MEMMAP %u %08" PRIx32 " %08" PRIx32 " %08" PRIx32 " %08" PRIx32 "\n",
             id, s->address, s->before, s->operand, s->after);
    }
}

static unsigned check_ignored_stores(unsigned id, uint32_t address)
{
    accu_memory_map_progress(id, address);
    volatile uint32_t *reg = word_at(address);
    uint32_t before = *reg;
    unsigned changed = 0;
    for (unsigned i = 0; i < sizeof patterns / sizeof *patterns; ++i) {
        *reg = patterns[i];
        dma_barrier();

        uint32_t after = *reg;
        accu_memory_map_record(id, address, before, patterns[i], after);
        changed |= before != after;
    }
    return changed;
}

static unsigned check_clock_stores(uint32_t address)
{
    accu_memory_map_progress(MAP_DPC_CLOCK, address);
    volatile uint32_t *clock = word_at(address);
    unsigned failed = 0;
    uint32_t status = mask_cpu_interrupts();
    for (unsigned i = 0; i < sizeof patterns / sizeof *patterns; ++i) {
        uint32_t start, stop;
        __asm__ volatile("mfc0 %0,$9" : "=r"(start) :: "memory");

        uint32_t before = *clock;
        uint32_t operand = ((before ^ (0x00800000u >> i)) & DPC_CLOCK_MASK) | (patterns[i] & 0xff000000u);
        *clock = operand;
        dma_barrier();
        uint32_t after = *clock;
        __asm__ volatile("mfc0 %0,$9" : "=r"(stop) :: "memory");
        uint32_t elapsed = stop - start;
        accu_memory_map_record(MAP_DPC_CLOCK, address, before, operand, after);

        /* Count advances every two CPU clocks and DPC_CLOCK advances
           twice every three CPU clocks. Round up both the Count bracket
           and its conversion to encompass every relative phase. */
        uint32_t advance = (after - before) & DPC_CLOCK_MASK;
        uint32_t bound = (4 * (elapsed + 1) + 2) / 3;
        failed |= (unsigned)(elapsed >= CLOCK_PROBE_TIMEOUT) << 3;
        failed |= (unsigned)(!advance || advance > bound ||
                             ((before | after) & ~DPC_CLOCK_MASK)) << 1;
    }
    set_cpu_status(status);
    return failed;
}

static bool dpc_read_only_settled(uint32_t start, uint32_t end)
{
    return dpc[DPC_START] == start && dpc[DPC_END] == end && dpc[DPC_CURRENT] == end &&
           !(dpc[DPC_STATUS] & DPC_ACTIVE) && !(*mi_interrupt & MI_DP);
}

/* Park the DPC at a known completed list so cursor movement cannot hide
 * a write to a read-only register. CLOCK has its own store check. Each row
 * also requires the command range, status and DP interrupt to stay put. */
static void dpc_read_only(struct accu_result *r, unsigned id, unsigned index)
{
    if (!accu_rdp_claim(r))
        return;

    /* The guard normally leaves the cursor parked and the counters idle.
       It can defer preparation when another device is active. */
    uint32_t start = PhysicalAddr(ACCU_SCRATCH(rdp_entry_list));
    uint32_t end = start + 8;
    if (!dpc_read_only_settled(start, end) &&
        (accu_rdp_prepare_entry() != ACCU_RDP_ENTRY_SETTLED || !dpc_read_only_settled(start, end))) {
        accu_exact(r, 1, 0);
        return;
    }
    uint32_t status = dpc[DPC_STATUS];
    uint32_t address = (uintptr_t)&dpc[index];

    unsigned failed = id == MAP_DPC_CLOCK ? check_clock_stores(address)
                                          : check_ignored_stores(id, address) << 1;
    failed |= (unsigned)(dpc[DPC_START] != start || dpc[DPC_END] != end ||
                        dpc[DPC_STATUS] != status || (*mi_interrupt & MI_DP)) << 2;
    accu_exact(r, failed, 0);
}

static void dpc_clock(struct accu_result *r) { dpc_read_only(r, MAP_DPC_CLOCK, DPC_CLOCK_INDEX); }
static void dpc_current(struct accu_result *r) { dpc_read_only(r, MAP_DPC_CURRENT, DPC_CURRENT); }
static void dpc_buffer_busy(struct accu_result *r) { dpc_read_only(r, MAP_DPC_BUFFER_BUSY, 5); }
static void dpc_pipe_busy(struct accu_result *r) { dpc_read_only(r, MAP_DPC_PIPE_BUSY, 6); }
static void dpc_tmem(struct accu_result *r) { dpc_read_only(r, MAP_DPC_TMEM, 7); }

static void rcp_read_only(struct accu_result *r)
{
    volatile uint32_t *sp = word_at(0xa4040000u);
    uint32_t status = sp[4];
    if ((status & (SP_STATUS_HALTED | SP_STATUS_DMA_BUSY | SP_STATUS_DMA_FULL)) != SP_STATUS_HALTED) {
        accu_skip(r, 1);
        return;
    }
    unsigned failed = check_ignored_stores(MAP_RCP_READ_ONLY, 0xa4300004u);
    failed |= check_ignored_stores(MAP_RCP_READ_ONLY, 0xa4040014u) << 1;
    failed |= check_ignored_stores(MAP_RCP_READ_ONLY, 0xa4040018u) << 2;
    failed |= (unsigned)(sp[4] != status) << 3;

    accu_exact(r, failed, 0);
}

static __attribute__((noinline)) uint32_t load_after_ram(volatile uint32_t *seed, volatile uint32_t *target)
{
    uint32_t ignored, value;
    /* Keep the two uncached data transactions adjacent. The instruction
       stream runs cached and has no intervening stack access or MMIO read. */
    __asm__ volatile("lw %0, 0(%2)\n\tlw %1, 0(%3)"
                     : "=&r"(ignored), "=r"(value) : "r"(seed), "r"(target) : "memory");
    return value;
}

static void open_read(struct accu_result *r)
{
    volatile uint32_t *seed = UncachedAddr(ram_words);
    unsigned failed = 0;
    for (unsigned a = 0; a < sizeof open_addresses / sizeof *open_addresses; ++a) {
        uint32_t address = open_addresses[a];
        if (selected_address && address != selected_address)
            continue;
        volatile uint32_t *target = word_at(address);
        accu_memory_map_progress(MAP_OPEN_READ, address);

        for (unsigned i = 0; i < sizeof patterns / sizeof *patterns; ++i) {
            *seed = patterns[i];
            dma_barrier();
            /* Warm the cached two-load sequence using an installed RAM control. */
            if (load_after_ram(seed, seed) != patterns[i]) {
                accu_exact(r, 1u << 31, 0);
                return;
            }
            uint32_t status = mask_cpu_interrupts();
            uint32_t value = load_after_ram(seed, target);
            set_cpu_status(status);
            accu_memory_map_record(MAP_OPEN_READ, address, value, patterns[i], value);
            failed |= (unsigned)(value != 0) << (2 * a + i);
        }
    }

    accu_exact(r, failed, 0);
}

static void open_write(struct accu_result *r)
{
    volatile uint32_t *seed = UncachedAddr(ram_words);
    accu_memory_map_progress(MAP_OPEN_WRITE, rcp_hole);
    *seed = patterns[0];
    dma_barrier();
    uint32_t status = mask_cpu_interrupts();
    *word_at(rcp_hole) = patterns[1];
    dma_barrier();

    uint32_t after = *seed;
    set_cpu_status(status);
    accu_memory_map_record(MAP_OPEN_WRITE, rcp_hole, patterns[0], patterns[1], after);
    accu_exact(r, after, patterns[0]);
}

static void rcp_hole_read_stall(struct accu_result *r)
{
    volatile uint32_t *seed = UncachedAddr(ram_words);
    accu_memory_map_progress(MAP_RCP_HOLE_READ_STALL, rcp_hole);
    *seed = patterns[0];
    dma_barrier();
    if (load_after_ram(seed, seed) != patterns[0]) {
        accu_exact(r, 2, 0);
        return;
    }

    uint32_t status = mask_cpu_interrupts();
    uint32_t value = load_after_ram(seed, word_at(rcp_hole));
    set_cpu_status(status);
    accu_memory_map_record(MAP_RCP_HOLE_READ_STALL, rcp_hole, 0, patterns[0], value);
    accu_exact(r, 1, 0); /* Reaching this point means the load returned. */
}

static void restore_rdram_mode(void)
{
    *mi_mode = saved_rdram_mode;
    dma_barrier();
}

static uint32_t read_rdram_register(volatile uint32_t *target, uint32_t select)
{
    uint32_t value;
    __asm__ volatile("sw %[set], 0(%[mi])\n\tsync\n\tlw %[value], 0(%[reg])\n\t"
                     "sw %[restore], 0(%[mi])\n\tsync"
                     : [value] "=&r"(value)
                     : [mi] "r"(mi_mode), [reg] "r"(target), [set] "r"(select),
                       [restore] "r"(saved_rdram_mode) : "memory");
    return value;
}

static void write_rdram_register(volatile uint32_t *target, uint32_t select, uint32_t value)
{
    __asm__ volatile("sw %[set], 0(%[mi])\n\tsync\n\tsw %[tag], 0(%[reg])\n\tsync\n\t"
                     "sw %[restore], 0(%[mi])\n\tsync"
                     :: [mi] "r"(mi_mode), [reg] "r"(target), [set] "r"(select),
                        [restore] "r"(saved_rdram_mode), [tag] "r"(value) : "memory");
}

static void read_rdram_configuration(uint32_t values[], uint32_t select)
{
    for (unsigned offset = 0; offset < RDRAM_RESERVED; offset += 4) {
        if (offset != RDRAM_REF_ROW)
            values[offset / 4] = read_rdram_register(word_at(RDRAM_FIRST + offset), select);
    }
}

static bool rdram_configuration_changed(unsigned index, uint32_t before, uint32_t after)
{
    uint32_t changed = before ^ after;
    // Automatic drive-current adjustment can change MODE without a register write.
    if (index == RDRAM_MODE_INDEX)
        changed &= ~((uint32_t)RDRAM_MODE_CURRENT_MASK);
    return changed != 0;
}

static void rdram_registers(struct accu_result *r, unsigned range_index)
{
    const struct register_range *range = &register_ranges[range_index];
    unsigned id = range->id;
    uint32_t mode = *mi_mode;
    uint32_t select = (mode & 0x7f) | MI_SET_RDRAM_MODE;
    saved_rdram_mode = (mode & 0x7f) |
        ((mode & MI_RDRAM_MODE) ? MI_SET_RDRAM_MODE : MI_CLEAR_RDRAM_MODE);
    accu_on_cleanup(restore_rdram_mode);

    uint32_t first = selected_address ? selected_address : range->first;
    uint32_t end = selected_address ? selected_address + 4 : range->end;
    volatile uint32_t *guard = UncachedAddr(ram_words);
    for (uint32_t address = first; address < end; address += 4) {
        volatile uint32_t *target = word_at(address);
        accu_memory_map_progress(id, address);
        /* A mode command is active only across the target access. Avoid
           compiler spills and preserve other MI mode controls. */
        uint32_t status = mask_cpu_interrupts();
        if (range->write) {
            uint32_t before_config[RDRAM_RESERVED / 4] = {0};
            uint32_t control_config[RDRAM_RESERVED / 4] = {0};
            uint32_t after_config[RDRAM_RESERVED / 4] = {0};
            if (id == MAP_RDRAM_RESERVED_WRITE) {
                read_rdram_configuration(control_config, select);
                read_rdram_configuration(before_config, select);
            }
            *guard = patterns[1];
            dma_barrier();
            write_rdram_register(target, select, patterns[0]);
            uint32_t after = *guard;
            if (id == MAP_RDRAM_RESERVED_WRITE)
                read_rdram_configuration(after_config, select);
            set_cpu_status(status);
            accu_memory_map_record(id, address, patterns[1], patterns[0], after);
            uint32_t changed = 0, control_changed = 0;
            if (id == MAP_RDRAM_RESERVED_WRITE) {
                for (unsigned i = 0; i < RDRAM_RESERVED / 4; ++i) {
                    changed |= (uint32_t)rdram_configuration_changed(i, before_config[i], after_config[i]) << i;
                    control_changed |= (uint32_t)rdram_configuration_changed(i, control_config[i], before_config[i]) << i;
                    if (i == RDRAM_MODE_INDEX || control_config[i] != before_config[i] ||
                        before_config[i] != after_config[i])
                        accu_memory_map_record(id, RDRAM_FIRST + 4 * i,
                                               control_config[i], before_config[i], after_config[i]);
                }
                accu_memory_map_record(id, address, control_changed, 0, changed);
            }
            if (after != patterns[1]) {
                accu_exact(r, after, patterns[1]);
                return;
            }
            if (changed) {
                accu_exact(r, changed, 0);
                return;
            }
            if (control_changed) {
                accu_exact(r, control_changed << 16, 0);
                return;
            }
        } else {
            uint32_t value = read_rdram_register(target, select);
            set_cpu_status(status);
            accu_memory_map_record(id, address, 0, 0, value);
        }
    }

    if (range->write)
        accu_exact(r, 0, 0);
    else
        accu_observe(r, (end - first) / 4);
}

static void rdram_defined(struct accu_result *r)
{
    rdram_registers(r, RDRAM_DEFINED_RANGE);
}

static void rdram_reserved_read(struct accu_result *r)
{
    rdram_registers(r, RDRAM_RESERVED_READ_RANGE);
}

static void rdram_reserved_write(struct accu_result *r)
{
    rdram_registers(r, RDRAM_RESERVED_WRITE_RANGE);
}

static void rdram_absent(struct accu_result *r)
{
    rdram_registers(r, RDRAM_ABSENT_READ_RANGE);
}

static void rdram_absent_write(struct accu_result *r)
{
    rdram_registers(r, RDRAM_ABSENT_WRITE_RANGE);
}

static void rdram_broadcast(struct accu_result *r, bool write)
{
    unsigned id = write ? MAP_RDRAM_BROADCAST : MAP_RDRAM_BROADCAST_READ;
    accu_memory_map_progress(id, RDRAM_BROADCAST);
    uint32_t mode = *mi_mode;
    uint32_t select = (mode & 0x7f) | MI_SET_RDRAM_MODE;
    saved_rdram_mode = (mode & 0x7f) |
        ((mode & MI_RDRAM_MODE) ? MI_SET_RDRAM_MODE : MI_CLEAR_RDRAM_MODE);
    accu_on_cleanup(restore_rdram_mode);

    uint32_t status = mask_cpu_interrupts();
    uint32_t before = read_rdram_register(word_at(RDRAM_FIRST), select);
    if (write) {
        /* DEVICE_TYPE is read-only. The broadcast skips timing and address
           registers, whose modification would affect installed memory. */
        write_rdram_register(word_at(RDRAM_BROADCAST), select, patterns[0]);
        uint32_t after = read_rdram_register(word_at(RDRAM_FIRST), select);
        set_cpu_status(status);
        accu_memory_map_record(id, RDRAM_BROADCAST, before, patterns[0], after);
        accu_exact(r, after, before);
    } else {
        uint32_t after = read_rdram_register(word_at(RDRAM_BROADCAST), select);
        set_cpu_status(status);
        accu_memory_map_record(id, RDRAM_BROADCAST, before, 0, after);

        accu_observe(r, after);
    }
}

static void rdram_broadcast_write(struct accu_result *r) { rdram_broadcast(r, true); }
static void rdram_broadcast_read(struct accu_result *r) { rdram_broadcast(r, false); }

static void rdram_cached_read(struct accu_result *r)
{
    const uint32_t address = 0x83f00000u;
    accu_memory_map_progress(MAP_RDRAM_CACHED_REG_READ, address);
    uint32_t mode = *mi_mode;
    saved_rdram_mode = (mode & 0x7f) |
        ((mode & MI_RDRAM_MODE) ? MI_SET_RDRAM_MODE : MI_CLEAR_RDRAM_MODE);
    accu_on_cleanup(restore_rdram_mode);
    uint32_t status = mask_cpu_interrupts();

    uint32_t select = (mode & 0x7f) | MI_SET_RDRAM_MODE;
    uint32_t first = read_rdram_register(word_at(RDRAM_FIRST), select);
    data_cache_hit_invalidate((void *)(uintptr_t)address, 16);
    *mi_mode = select;
    dma_barrier();
    uint32_t value = *word_at(address);
    restore_rdram_mode();
    data_cache_hit_invalidate((void *)(uintptr_t)address, 16);
    set_cpu_status(status);
    accu_memory_map_record(MAP_RDRAM_CACHED_REG_READ, address, first, 0, value);

    if (!first)
        accu_exact(r, 1, 0);
    else
        accu_exact(r, value, first);
}

static void unmapped_ram(struct accu_result *r, bool write)
{
    unsigned id = write ? MAP_RAM_WRITE : MAP_RAM_READ;
    const uint32_t bytes = get_memory_size();
    if (bytes != 0x400000 && bytes != 0x800000) {
        accu_skip(r, 1);
        return;
    }
    volatile uint32_t *seed = UncachedAddr(ram_words);

    uint32_t address = (uintptr_t)seed | bytes;
    volatile uint32_t *target = word_at(address);
    accu_memory_map_progress(id, address);
    *seed = patterns[0];
    dma_barrier();
    uint32_t status = mask_cpu_interrupts();
    if (write) {
        *target = patterns[1];
        dma_barrier();
    }

    uint32_t value = write ? *seed : load_after_ram(seed, target);
    set_cpu_status(status);
    accu_memory_map_record(id, address, patterns[0], write ? patterns[1] : patterns[0], value);
    if (write)
        accu_exact(r, value, patterns[0]);
    else
        accu_observe(r, value);
}

static void ram_read(struct accu_result *r) { unmapped_ram(r, false); }
static void ram_write(struct accu_result *r) { unmapped_ram(r, true); }

static void rdram_high_access(struct accu_result *r, bool write)
{
    unsigned id = write ? MAP_RDRAM_HIGH_WRITE : MAP_RDRAM_HIGH_READ;
    volatile uint32_t *guard = UncachedAddr(ram_words);
    unsigned accesses = 0, failures = 0;
    for (unsigned i = 0; i < sizeof rdram_high_bases / sizeof *rdram_high_bases; ++i) {
        uint32_t base = rdram_high_bases[i];
        if (selected_address && selected_address != base)
            continue;

        uint32_t address = base | ((uint32_t)(uintptr_t)guard & 0x007fffffu);
        volatile uint32_t *target = word_at(address);
        accu_memory_map_progress(id, address);
        *guard = patterns[0];
        dma_barrier();
        uint32_t status = mask_cpu_interrupts();
        if (write) {
            *target = patterns[1];
            dma_barrier();
        }

        uint32_t value = write ? *guard : load_after_ram(guard, target);
        set_cpu_status(status);
        accu_memory_map_record(id, address, patterns[0], write ? patterns[1] : patterns[0], value);
        failures |= (unsigned)(write && value != patterns[0]) << i;
        ++accesses;
    }
    if (write)
        accu_exact(r, failures, 0);
    else
        accu_observe(r, accesses);
}

static void rdram_high_read(struct accu_result *r) { rdram_high_access(r, false); }
static void rdram_high_write(struct accu_result *r) { rdram_high_access(r, true); }

static void rdram_wide_sweep(struct accu_result *r, unsigned range_index)
{
    const struct register_range *range = &register_ranges[range_index];
    uint32_t mode = *mi_mode;
    uint32_t select = (mode & 0x7f) | MI_SET_RDRAM_MODE;
    saved_rdram_mode = (mode & 0x7f) |
        ((mode & MI_RDRAM_MODE) ? MI_SET_RDRAM_MODE : MI_CLEAR_RDRAM_MODE);
    accu_on_cleanup(restore_rdram_mode);
    uint32_t first = selected_address ? selected_address : range->first;

    uint32_t end = selected_address ? selected_address + 4 : range->end;
    volatile uint32_t *guard = UncachedAddr(ram_words);
    unsigned accesses = 0;
    for (uint32_t block = first; block < end; block += 0x80) {
        accu_memory_map_progress(range->id, block);
        uint32_t hash = 0x811c9dc5u, nonzero = 0;
        for (uint32_t address = block; address < end && address - block < 0x80; address += 4) {
            uint32_t status = mask_cpu_interrupts();
            if (!range->write) {
                uint32_t value = read_rdram_register(word_at(address), select);
                set_cpu_status(status);
                if (address == RDRAM_FIRST + RDRAM_ROW || selected_address)
                    accu_memory_map_record(range->id, address, 0, 0, value);
                nonzero += value != 0;
                hash = (hash ^ value) * 0x01000193u;
            } else {
                if (!rdram_reserved_slot(address)) {
                    set_cpu_status(status);
                    continue;
                }
                uint32_t preflight = read_rdram_register(word_at(address), select);
                if (preflight) {
                    set_cpu_status(status);
                    accu_memory_map_record(range->id, address, 0, 0, preflight);
                    accu_exact(r, 1u << 17, 0);
                    return;
                }
                uint32_t before[RDRAM_RESERVED / 4] = {0};
                uint32_t after[RDRAM_RESERVED / 4] = {0};
                *guard = patterns[1];
                dma_barrier();
                read_rdram_configuration(before, select);
                write_rdram_register(word_at(address), select, patterns[0]);
                read_rdram_configuration(after, select);
                uint32_t sentinel = *guard;
                set_cpu_status(status);
                unsigned mismatch = (sentinel != patterns[1]) << 16;
                for (unsigned i = 0; i < RDRAM_RESERVED / 4; ++i) {
                    if (rdram_configuration_changed(i, before[i], after[i])) {
                        mismatch |= 1u << i;
                        accu_memory_map_record(range->id, RDRAM_FIRST + 4 * i, before[i], address, after[i]);
                    }
                }
                if (mismatch) {
                    accu_memory_map_record(range->id, address, patterns[1], patterns[0], sentinel);
                    accu_exact(r, mismatch, 0);
                    return;
                }
            }
            ++accesses;
        }
        accu_memory_map_record(range->id, block, accesses, nonzero, range->write ? 0 : hash);
    }

    if (range->write)
        accu_exact(r, 0, 0);
    else
        accu_observe(r, accesses);
}

static void rdram_wide_read(struct accu_result *r) { rdram_wide_sweep(r, RDRAM_WIDE_READ_RANGE); }
static void rdram_wide_write(struct accu_result *r) { rdram_wide_sweep(r, RDRAM_WIDE_WRITE_RANGE); }

enum { RDRAM_DEVICE_STRIDE = 0x800, REF_ROW_TEST_BIT = 1u << 25 };
static volatile uint32_t *const ri_refresh = (void *)0xa4700010u;
static volatile uint32_t saved_refresh;
static uint32_t broadcast_select, saved_rows[4];
static unsigned saved_row_count;

/* A broadcast can change several devices in one operation. Restore each saved
 * value individually so devices that started out different stay different. */
static void restore_broadcast_rows(void)
{
    for (unsigned i = 0; i < saved_row_count; ++i)
        write_rdram_register(word_at(RDRAM_FIRST + i * RDRAM_DEVICE_STRIDE + RDRAM_REF_ROW),
                             broadcast_select, saved_rows[i]);
    saved_row_count = 0;
    if (saved_refresh) {
        *ri_refresh = saved_refresh;
        dma_barrier();
        saved_refresh = 0;
    }
    restore_rdram_mode();
}

static void rdram_broadcast_refresh_row(struct accu_result *r)
{
    const unsigned id = MAP_RDRAM_BROADCAST_REFRESH_ROW;
    unsigned chips = get_memory_size() / 0x200000u;
    uint32_t mode = *mi_mode;
    broadcast_select = (mode & 0x7f) | MI_SET_RDRAM_MODE;
    saved_rdram_mode = (mode & 0x7f) |
        ((mode & MI_RDRAM_MODE) ? MI_SET_RDRAM_MODE : MI_CLEAR_RDRAM_MODE);
    if (chips != 2 && chips != 4) {
        accu_skip(r, 1);
        return;
    }
    accu_on_cleanup(restore_rdram_mode);

    for (unsigned i = 0; i < chips; ++i) {
        uint32_t type = read_rdram_register(word_at(RDRAM_FIRST + i * RDRAM_DEVICE_STRIDE), broadcast_select);
        uint32_t manufacturer = read_rdram_register(word_at(RDRAM_FIRST + i * RDRAM_DEVICE_STRIDE + 0x24), broadcast_select);
        if (type != 0xb4190010u || manufacturer != 0x00000500u) {
            accu_memory_map_record(id, RDRAM_FIRST + i * RDRAM_DEVICE_STRIDE, type, manufacturer, 0);
            accu_skip(r, 2);
            return;
        }
    }

    uint32_t address = RDRAM_BROADCAST + RDRAM_REF_ROW;
    accu_memory_map_progress(id, address);
    saved_refresh = 0;
    saved_row_count = 0;
    accu_on_cleanup(restore_broadcast_rows);
    uint32_t status = mask_cpu_interrupts();
    struct refresh_pause pause;
    if (!refresh_pause_interior(&saved_refresh, &pause) ||
        pause.written - pause.lower >= 512 || (*ri_refresh & (1u << 17))) {
        restore_broadcast_rows();
        set_cpu_status(status);
        accu_exact(r, 1, 0);
        return;
    }
    for (unsigned i = 0; i < chips; ++i) {
        saved_rows[i] = read_rdram_register(word_at(RDRAM_FIRST + i * RDRAM_DEVICE_STRIDE + RDRAM_REF_ROW), broadcast_select);
        ++saved_row_count;
    }

    uint32_t low[4], high[4];
    // Drive the tested row bit both ways and preserve the other row bits.
    uint32_t tag = saved_rows[0] & ~REF_ROW_TEST_BIT;
    write_rdram_register(word_at(address), broadcast_select, tag);
    for (unsigned i = 0; i < chips; ++i)
        low[i] = read_rdram_register(word_at(RDRAM_FIRST + i * RDRAM_DEVICE_STRIDE + RDRAM_REF_ROW), broadcast_select);
    write_rdram_register(word_at(address), broadcast_select, tag | REF_ROW_TEST_BIT);
    for (unsigned i = 0; i < chips; ++i)
        high[i] = read_rdram_register(word_at(RDRAM_FIRST + i * RDRAM_DEVICE_STRIDE + RDRAM_REF_ROW), broadcast_select);
    restore_broadcast_rows();
    set_cpu_status(status);

    unsigned failed = 0;
    for (unsigned i = 0; i < chips; ++i) {
        accu_memory_map_record(id, RDRAM_FIRST + i * RDRAM_DEVICE_STRIDE + RDRAM_REF_ROW,
                               saved_rows[i], low[i], high[i]);
        failed |= (unsigned)((low[i] & REF_ROW_TEST_BIT) || !(high[i] & REF_ROW_TEST_BIT)) << i;
    }
    accu_exact(r, failed, 0);
}

void accu_memory_map_report(unsigned, const struct accu_result *, struct text_chunk *, accu_text_line);

static const uint32_t values_1242[] = {0xa4500008u, 0xa4500010u, 0xa4500014u, 0xa4800008u, 0xbfc00800u};

static const struct accu_parameters parameters_1242 = {
    .values = values_1242,
    .value_count = 5
};

static const struct accu_parameter_range ranges_1244[] = {
    {0xa3f00000, 0xa3f00027, 4, "Register address"},
};

static const struct accu_parameters parameters_1244 = {
    .ranges = ranges_1244,
    .range_count = 1
};

static const struct accu_parameter_range ranges_1245[] = {
    {0xa3f00028, 0xa3f0003f, 4, "Register address"},
};

static const struct accu_parameters parameters_1245 = {
    .ranges = ranges_1245,
    .range_count = 1
};

static const struct accu_parameter_range ranges_1246[] = {
    {0xa3f00028, 0xa3f0003f, 4, "Register address"},
};

static const struct accu_parameters parameters_1246 = {
    .ranges = ranges_1246,
    .range_count = 1
};

static const struct accu_parameter_range ranges_1252[] = {
    {0xa3f7fc00, 0xa3f7fc3f, 4, "Register address"},
};

static const struct accu_parameters parameters_1252 = {
    .ranges = ranges_1252,
    .range_count = 1
};

static const struct accu_parameter_range ranges_1253[] = {
    {0xa3f7fc00, 0xa3f7fc3f, 4, "Register address"},
};

static const struct accu_parameters parameters_1253 = {
    .ranges = ranges_1253,
    .range_count = 1
};

static const struct accu_parameter_range ranges_1293[] = {
    {0xa3f00040, 0xa3f003ff, 4, "Register address"},
};

static const struct accu_parameters parameters_1293 = {
    .ranges = ranges_1293,
    .range_count = 1
};

static const struct accu_parameter_range ranges_1294[] = {
    {0xa3f00040, 0xa3f003ff, 4, "Register address"},
};

static bool accu_rdram_reserved_parameter(uint32_t value) { return rdram_reserved_slot(value); }

static const struct accu_parameters parameters_1294 = {
    .ranges = ranges_1294,
    .range_count = 1,
    .filter = accu_rdram_reserved_parameter
};

static const uint32_t values_1296[] = {0xa1000000u, 0xa2000000u, 0xa3800000u};

static const struct accu_parameters parameters_1296 = {
    .values = values_1296,
    .value_count = 3
};

static const uint32_t values_1297[] = {0xa1000000u, 0xa2000000u, 0xa3800000u};

static const struct accu_parameters parameters_1297 = {
    .values = values_1297,
    .value_count = 3
};

const struct accu_test_meta accu_meta_1240 = {
    .begin = accu_memory_map_begin
};

const struct accu_test_meta accu_meta_1241 = {
    .begin = accu_memory_map_begin
};

const struct accu_test_meta accu_meta_1242 = {
    .parameters = &parameters_1242,
    .begin = accu_memory_map_begin
};

const struct accu_test_meta accu_meta_1243 = {
    .begin = accu_memory_map_begin
};

const struct accu_test_meta accu_meta_1244 = {
    .parameters = &parameters_1244,
    .begin = accu_memory_map_begin
};

const struct accu_test_meta accu_meta_1245 = {
    .parameters = &parameters_1245,
    .begin = accu_memory_map_begin
};

const struct accu_test_meta accu_meta_1246 = {
    .parameters = &parameters_1246,
    .begin = accu_memory_map_begin
};

const struct accu_test_meta accu_meta_1247 = {
    .begin = accu_memory_map_begin
};

const struct accu_test_meta accu_meta_1248 = {
    .begin = accu_memory_map_begin
};

const struct accu_test_meta accu_meta_1249 = {
    .begin = accu_memory_map_begin
};

const struct accu_test_meta accu_meta_1250 = {
    .begin = accu_memory_map_begin
};

const struct accu_test_meta accu_meta_1251 = {
    .begin = accu_memory_map_begin
};

const struct accu_test_meta accu_meta_1252 = {
    .parameters = &parameters_1252,
    .begin = accu_memory_map_begin
};

const struct accu_test_meta accu_meta_1253 = {
    .parameters = &parameters_1253,
    .begin = accu_memory_map_begin
};

const struct accu_test_meta accu_meta_1254 = {
    .begin = accu_memory_map_begin
};

const struct accu_test_meta accu_meta_1255 = {
    .begin = accu_memory_map_begin
};

const struct accu_test_meta accu_meta_1256 = {
    .begin = accu_memory_map_begin
};

const struct accu_test_meta accu_meta_1257 = {
    .begin = accu_memory_map_begin
};

const struct accu_test_meta accu_meta_1258 = {
    .begin = accu_memory_map_begin
};

const struct accu_test_meta accu_meta_1259 = {
    .begin = accu_memory_map_begin
};

const struct accu_test_meta accu_meta_1260 = {
    .begin = accu_memory_map_begin
};

const struct accu_test_meta accu_meta_1261 = {
    .begin = accu_memory_map_begin
};

const struct accu_test_meta accu_meta_1262 = {
    .begin = accu_memory_map_begin
};

const struct accu_test_meta accu_meta_1263 = {
    .begin = accu_memory_map_begin
};

const struct accu_test_meta accu_meta_1264 = {
    .begin = accu_memory_map_begin
};

const struct accu_test_meta accu_meta_1265 = {
    .begin = accu_memory_map_begin
};

const struct accu_test_meta accu_meta_1266 = {
    .begin = accu_memory_map_begin
};

const struct accu_test_meta accu_meta_1267 = {
    .begin = accu_memory_map_begin
};

const struct accu_test_meta accu_meta_1268 = {
    .begin = accu_memory_map_begin
};

const struct accu_test_meta accu_meta_1269 = {
    .begin = accu_memory_map_begin
};

const struct accu_test_meta accu_meta_1270 = {
    .begin = accu_memory_map_begin
};

const struct accu_test_meta accu_meta_1271 = {
    .begin = accu_memory_map_begin
};

const struct accu_test_meta accu_meta_1272 = {
    .begin = accu_memory_map_begin
};

const struct accu_test_meta accu_meta_1273 = {
    .begin = accu_memory_map_begin
};

const struct accu_test_meta accu_meta_1274 = {
    .begin = accu_memory_map_begin
};

const struct accu_test_meta accu_meta_1275 = {
    .begin = accu_memory_map_begin
};

const struct accu_test_meta accu_meta_1276 = {
    .begin = accu_memory_map_begin
};

const struct accu_test_meta accu_meta_1277 = {
    .begin = accu_memory_map_begin
};

const struct accu_test_meta accu_meta_1278 = {
    .begin = accu_memory_map_begin
};

const struct accu_test_meta accu_meta_1279 = {
    .begin = accu_memory_map_begin
};

const struct accu_test_meta accu_meta_1280 = {
    .begin = accu_memory_map_begin
};

const struct accu_test_meta accu_meta_1281 = {
    .begin = accu_memory_map_begin
};

const struct accu_test_meta accu_meta_1282 = {
    .begin = accu_memory_map_begin
};

const struct accu_test_meta accu_meta_1283 = {
    .begin = accu_memory_map_begin
};

const struct accu_test_meta accu_meta_1284 = {
    .begin = accu_memory_map_begin
};

const struct accu_test_meta accu_meta_1285 = {
    .begin = accu_memory_map_begin
};

const struct accu_test_meta accu_meta_1286 = {
    .begin = accu_memory_map_begin
};

const struct accu_test_meta accu_meta_1287 = {
    .begin = accu_memory_map_begin
};

const struct accu_test_meta accu_meta_1288 = {
    .begin = accu_memory_map_begin
};

const struct accu_test_meta accu_meta_1289 = {
    .begin = accu_memory_map_begin
};

const struct accu_test_meta accu_meta_1290 = {
    .begin = accu_memory_map_begin
};

const struct accu_test_meta accu_meta_1291 = {
    .begin = accu_memory_map_begin
};

const struct accu_test_meta accu_meta_1292 = {
    .begin = accu_memory_map_begin
};

const struct accu_test_meta accu_meta_1293 = {
    .parameters = &parameters_1293,
    .begin = accu_memory_map_begin
};

const struct accu_test_meta accu_meta_1294 = {
    .parameters = &parameters_1294,
    .begin = accu_memory_map_begin
};

const struct accu_test_meta accu_meta_1295 = {
    .begin = accu_memory_map_begin
};

const struct accu_test_meta accu_meta_1296 = {
    .parameters = &parameters_1296,
    .begin = accu_memory_map_begin
};

const struct accu_test_meta accu_meta_1297 = {
    .parameters = &parameters_1297,
    .begin = accu_memory_map_begin
};

const struct accu_test_meta accu_meta_1298 = {
    .begin = accu_memory_map_begin
};

const struct accu_test_meta accu_meta_1299 = {
    .begin = accu_memory_map_begin
};

const struct accu_test_meta accu_meta_1300 = {
    .begin = accu_memory_map_begin
};

ACCU_TEST_TABLE(accu_memory_map_tests) = {
    {MAP_DPC_CLOCK, "map.dpc.clock-write", dpc_clock, .emit = accu_memory_map_report, .flags = ACCU_TEST_QUIET, .meta = &accu_meta_1240},
    {MAP_RCP_READ_ONLY, "map.rcp.read-only-word-writes", rcp_read_only, .emit = accu_memory_map_report, .flags = ACCU_TEST_QUIET, .meta = &accu_meta_1241},
    {MAP_OPEN_READ, "map.mmio-hole.open-bus-read", open_read, .emit = accu_memory_map_report, .flags = ACCU_TEST_QUIET, .meta = &accu_meta_1242},
    {MAP_OPEN_WRITE, "map.mmio-hole.ignored-write", open_write, .emit = accu_memory_map_report, .flags = ACCU_TEST_QUIET, .meta = &accu_meta_1243},
    ACCU_OBSERVATION(MAP_RDRAM_REGISTERS, "map.rdram-registers.defined-read", rdram_defined, .emit = accu_memory_map_report, .flags = ACCU_TEST_QUIET, .meta = &accu_meta_1244),
    ACCU_OBSERVATION(MAP_RDRAM_RESERVED_READ, "map.rdram-registers.reserved-read", rdram_reserved_read, .emit = accu_memory_map_report, .flags = ACCU_TEST_QUIET, .meta = &accu_meta_1245),
    {MAP_RDRAM_RESERVED_WRITE, "map.rdram-registers.reserved-write", rdram_reserved_write, .emit = accu_memory_map_report, .flags = ACCU_TEST_QUIET, .meta = &accu_meta_1246},
    ACCU_OBSERVATION(MAP_RAM_READ, "map.unmapped-ram.cpu-read", ram_read, .emit = accu_memory_map_report, .flags = ACCU_TEST_QUIET, .meta = &accu_meta_1247),
    {MAP_RAM_WRITE, "map.unmapped-ram.cpu-write", ram_write, .emit = accu_memory_map_report, .flags = ACCU_TEST_QUIET, .meta = &accu_meta_1248},
    {MAP_SP_DESTINATION, "map.unmapped-ram.sp-destination", accu_sp_unmapped_destination, .emit = accu_memory_map_report, .flags = ACCU_TEST_QUIET, .meta = &accu_meta_1249},
    {MAP_PI_DESTINATION, "map.unmapped-ram.pi-destination", accu_pi_unmapped_destination, .emit = accu_memory_map_report, .flags = ACCU_TEST_QUIET, .meta = &accu_meta_1250},
    {MAP_SI_DESTINATION, "map.unmapped-ram.si-destination-stall", accu_si_unmapped_destination, .emit = accu_memory_map_report, .flags = ACCU_TEST_QUIET | ACCU_TEST_COLD, .meta = &accu_meta_1251},
    ACCU_OBSERVATION(MAP_RDRAM_ABSENT_DEVICE, "map.rdram-registers.absent-device-read", rdram_absent, .emit = accu_memory_map_report, .flags = ACCU_TEST_QUIET, .meta = &accu_meta_1252),
    {MAP_RDRAM_ABSENT_WRITE, "map.rdram-registers.absent-device-write", rdram_absent_write, .emit = accu_memory_map_report, .flags = ACCU_TEST_QUIET, .meta = &accu_meta_1253},
    {MAP_DPC_CURRENT, "map.dpc.current-write", dpc_current, .emit = accu_memory_map_report, .flags = ACCU_TEST_QUIET, .meta = &accu_meta_1254},
    {MAP_DPC_BUFFER_BUSY, "map.dpc.buffer-busy-write", dpc_buffer_busy, .emit = accu_memory_map_report, .flags = ACCU_TEST_QUIET, .meta = &accu_meta_1255},
    {MAP_DPC_PIPE_BUSY, "map.dpc.pipe-busy-write", dpc_pipe_busy, .emit = accu_memory_map_report, .flags = ACCU_TEST_QUIET, .meta = &accu_meta_1256},
    {MAP_DPC_TMEM, "map.dpc.tmem-write", dpc_tmem, .emit = accu_memory_map_report, .flags = ACCU_TEST_QUIET, .meta = &accu_meta_1257},
    {MAP_RCP_HOLE_READ_STALL, "map.mmio-hole.read-stall", rcp_hole_read_stall, .emit = accu_memory_map_report, .flags = ACCU_TEST_QUIET | ACCU_TEST_COLD, .meta = &accu_meta_1258},
    {MAP_PI_OPEN_BUS, "map.pi.cartridge-open-bus", accu_pi_open_bus, .emit = accu_memory_map_report, .flags = ACCU_TEST_QUIET | ACCU_TEST_COLD, .meta = &accu_meta_1259},
    {MAP_RAM_WIDTHS, "map.rdram.access-widths", accu_map_ram_widths, .emit = accu_memory_map_report, .flags = ACCU_TEST_QUIET, .meta = &accu_meta_1260},
    {MAP_SP_MIRRORS, "map.sp.memory-mirrors", accu_map_sp_mirrors, .emit = accu_memory_map_report, .flags = ACCU_TEST_QUIET, .meta = &accu_meta_1261},
    {MAP_SP_WIDTHS, "map.sp.access-widths", accu_map_sp_widths, .emit = accu_memory_map_report, .flags = ACCU_TEST_QUIET, .meta = &accu_meta_1262},
    {MAP_RCP_REGISTER_MIRRORS, "map.rcp.register-mirrors", accu_map_register_mirrors, .emit = accu_memory_map_report, .flags = ACCU_TEST_QUIET, .meta = &accu_meta_1263},
    {MAP_PI_READ_WIDTHS, "map.pi.halfword-offset", accu_pi_read_widths, .emit = accu_memory_map_report, .flags = ACCU_TEST_QUIET, .meta = &accu_meta_1264},
    {MAP_SI_WIDTHS, "map.si.pif-access-widths", accu_si_widths, .emit = accu_memory_map_report, .flags = ACCU_TEST_QUIET, .meta = &accu_meta_1265},
    {MAP_SI_POSTED_WRITE, "map.si.posted-write", accu_si_posted_write, .emit = accu_memory_map_report, .flags = ACCU_TEST_QUIET, .meta = &accu_meta_1266},
    {MAP_PI_POSTED_WRITE, "map.pi.posted-write", accu_pi_posted_write, .emit = accu_memory_map_report, .flags = ACCU_TEST_QUIET, .meta = &accu_meta_1267},
    {MAP_SP_HOLE_STALL, "map.sp.unmapped-read-stall", accu_map_sp_hole_stall, .emit = accu_memory_map_report, .flags = ACCU_TEST_QUIET | ACCU_TEST_COLD, .meta = &accu_meta_1268},
    {MAP_RCP_DOUBLE_READ_STALL, "map.rcp.double-read-stall", accu_map_rcp_double_stall, .emit = accu_memory_map_report, .flags = ACCU_TEST_QUIET | ACCU_TEST_COLD, .meta = &accu_meta_1269},
    {MAP_SI_DOUBLE_READ_STALL, "map.si.double-read-stall", accu_map_si_double_stall, .emit = accu_memory_map_report, .flags = ACCU_TEST_QUIET | ACCU_TEST_COLD, .meta = &accu_meta_1270},
    {MAP_PI_DOUBLE_READ_STALL, "map.pi.double-read-stall", accu_map_pi_double_stall, .emit = accu_memory_map_report, .flags = ACCU_TEST_QUIET | ACCU_TEST_COLD, .meta = &accu_meta_1271},
    {MAP_RCP_CACHED_STALL, "map.rcp.cached-read-stall", accu_map_rcp_cached_stall, .emit = accu_memory_map_report, .flags = ACCU_TEST_QUIET | ACCU_TEST_COLD, .meta = &accu_meta_1272},
    {MAP_SI_CACHED_STALL, "map.si.cached-read-stall", accu_map_si_cached_stall, .emit = accu_memory_map_report, .flags = ACCU_TEST_QUIET | ACCU_TEST_COLD, .meta = &accu_meta_1273},
    {MAP_PI_CACHED_STALL, "map.pi.cached-read-stall", accu_map_pi_cached_stall, .emit = accu_memory_map_report, .flags = ACCU_TEST_QUIET | ACCU_TEST_COLD, .meta = &accu_meta_1274},
    {MAP_EXTERNAL_SYSAD_STALL, "map.sysad.unmapped-read-stall", accu_map_external_sysad_stall, .emit = accu_memory_map_report, .flags = ACCU_TEST_QUIET | ACCU_TEST_COLD, .meta = &accu_meta_1275},
    ACCU_OBSERVATION(MAP_PI_HIGH_OPEN_BUS, "map.pi.high-open-bus", accu_map_pi_high_open_bus, .emit = accu_memory_map_report, .flags = ACCU_TEST_QUIET, .meta = &accu_meta_1276),
    {MAP_TLB_SEGMENTS, "map.cpu.tlb-segments", accu_map_tlb_segments, .emit = accu_memory_map_report, .flags = ACCU_TEST_QUIET, .meta = &accu_meta_1277},
    {MAP_RDRAM_BROADCAST, "map.rdram.broadcast-type-write", rdram_broadcast_write, .emit = accu_memory_map_report, .flags = ACCU_TEST_QUIET, .meta = &accu_meta_1278},
    ACCU_OBSERVATION(MAP_RDRAM_BROADCAST_READ, "map.rdram.broadcast-type-read", rdram_broadcast_read, .emit = accu_memory_map_report, .flags = ACCU_TEST_QUIET, .meta = &accu_meta_1279),
    ACCU_OBSERVATION(MAP_DEVICE_TEST_REGISTERS, "map.rcp.bist-span-read", accu_map_device_test_registers, .emit = accu_memory_map_report, .flags = ACCU_TEST_QUIET, .meta = &accu_meta_1280),
    {MAP_RDRAM_CACHED_REG_READ, "map.rdram.cached-register-read", rdram_cached_read, .emit = accu_memory_map_report, .flags = ACCU_TEST_QUIET, .meta = &accu_meta_1281},
    {MAP_SP_HOLE_WRITE, "map.sp.unmapped-write", accu_map_sp_hole_write, .emit = accu_memory_map_report, .flags = ACCU_TEST_QUIET, .meta = &accu_meta_1282},
    {MAP_EXTERNAL_SYSAD_WRITE, "map.sysad.unmapped-write", accu_map_external_sysad_write, .emit = accu_memory_map_report, .flags = ACCU_TEST_QUIET, .meta = &accu_meta_1283},
    {MAP_PI_WRITE_WIDTHS, "map.pi.posted-write-widths", accu_pi_write_widths, .emit = accu_memory_map_report, .flags = ACCU_TEST_QUIET, .meta = &accu_meta_1284},
    ACCU_OBSERVATION(MAP_PI_SAVE_OPEN_BUS, "map.pi.save-window-read", accu_pi_save_open_bus, .emit = accu_memory_map_report, .flags = ACCU_TEST_QUIET, .meta = &accu_meta_1285),
    {MAP_PIF_BOOT_ROM, "map.si.pif-boot-rom-read", accu_map_pif_boot_rom, .emit = accu_memory_map_report, .flags = ACCU_TEST_QUIET, .meta = &accu_meta_1286},
    {MAP_PI_DMA_MMIO_READ, "map.pi.dma-rcp-address-read", accu_pi_dma_mmio_read, .emit = accu_memory_map_report, .flags = ACCU_TEST_QUIET, .meta = &accu_meta_1287},
    {MAP_PI_DMA_MMIO_WRITE, "map.pi.dma-rcp-address-write", accu_pi_dma_mmio_write, .emit = accu_memory_map_report, .flags = ACCU_TEST_QUIET, .meta = &accu_meta_1288},
    ACCU_OBSERVATION(MAP_SI_DMA_ROM_READ, "map.si.dma-rom-read", accu_si_dma_rom_read, .emit = accu_memory_map_report, .flags = ACCU_TEST_QUIET | ACCU_TEST_COLD, .meta = &accu_meta_1289),
    ACCU_OBSERVATION(MAP_SI_DMA_ROM_WRITE, "map.si.dma-rom-write", accu_si_dma_rom_write, .emit = accu_memory_map_report, .flags = ACCU_TEST_QUIET | ACCU_TEST_COLD, .meta = &accu_meta_1290),
    {MAP_PIF_ROM_WRITE, "map.si.pif-boot-rom-write", accu_si_pif_rom_write, .emit = accu_memory_map_report, .flags = ACCU_TEST_QUIET, .meta = &accu_meta_1291},
    {MAP_CART_ROM_WRITE, "map.pi.cart-rom-write", accu_pi_cart_rom_write, .emit = accu_memory_map_report, .flags = ACCU_TEST_QUIET | ACCU_TEST_RELOCK_CART, .meta = &accu_meta_1292},
    ACCU_OBSERVATION(MAP_RDRAM_WIDE_READ, "map.rdram-registers.aperture-read", rdram_wide_read, .emit = accu_memory_map_report, .flags = ACCU_TEST_QUIET, .meta = &accu_meta_1293),
    {MAP_RDRAM_WIDE_WRITE, "map.rdram-registers.aperture-write", rdram_wide_write, .emit = accu_memory_map_report, .flags = ACCU_TEST_QUIET | ACCU_TEST_COLD, .meta = &accu_meta_1294},
    {MAP_RDRAM_BROADCAST_REFRESH_ROW, "map.rdram.broadcast-refresh-row", rdram_broadcast_refresh_row, .emit = accu_memory_map_report, .flags = ACCU_TEST_QUIET | ACCU_TEST_COLD, .meta = &accu_meta_1295},
    ACCU_OBSERVATION(MAP_RDRAM_HIGH_READ, "map.unmapped-ram.high-cpu-read", rdram_high_read, .emit = accu_memory_map_report, .flags = ACCU_TEST_QUIET, .meta = &accu_meta_1296),
    {MAP_RDRAM_HIGH_WRITE, "map.unmapped-ram.high-cpu-write", rdram_high_write, .emit = accu_memory_map_report, .flags = ACCU_TEST_QUIET, .meta = &accu_meta_1297},
    {MAP_SP_IMEM_LD_STALL, "map.sp.imem-double-read-stall", accu_map_sp_imem_ld_stall, .emit = accu_memory_map_report, .flags = ACCU_TEST_QUIET | ACCU_TEST_COLD, .meta = &accu_meta_1298},
    {MAP_SP_IMEM_LD_CONTROL, "map.sp.imem-double-read-controls", accu_map_sp_imem_ld_control, .emit = accu_memory_map_report, .flags = ACCU_TEST_QUIET | ACCU_TEST_COLD, .meta = &accu_meta_1299},
    {MAP_SP_DMEM_LD_STALL, "map.sp.dmem-double-read-stall", accu_map_sp_dmem_ld_stall, .emit = accu_memory_map_report, .flags = ACCU_TEST_QUIET | ACCU_TEST_COLD, .meta = &accu_meta_1300},
    {0},
};

void accu_memory_map_report(unsigned id, const struct accu_result *r, struct text_chunk *chunk, accu_text_line line)
{
    if (r->kind == ACCU_SKIPPED || r->kind == ACCU_PENDING)
        return;
    accu_memory_map_emit(id, chunk, line);
}
