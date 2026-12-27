#ifndef ACCU64_MEMORY_MAP_H
#define ACCU64_MEMORY_MAP_H

#include "accu64.h"

enum {
    MAP_FIRST = 1240,
    MAP_SP_DESTINATION = 1249,
    MAP_PI_DESTINATION,
    MAP_SI_DESTINATION,
    MAP_RDRAM_ABSENT_DEVICE,
    MAP_RDRAM_ABSENT_WRITE,
    MAP_DPC_CURRENT,
    MAP_DPC_BUFFER_BUSY,
    MAP_DPC_PIPE_BUSY,
    MAP_DPC_TMEM,
    MAP_RCP_HOLE_READ_STALL,
    MAP_PI_OPEN_BUS,
    MAP_RAM_WIDTHS,
    MAP_SP_MIRRORS,
    MAP_SP_WIDTHS,
    MAP_RCP_REGISTER_MIRRORS,
    MAP_PI_READ_WIDTHS,
    MAP_SI_WIDTHS,
    MAP_SI_POSTED_WRITE,
    MAP_PI_POSTED_WRITE,
    MAP_SP_HOLE_STALL,
    MAP_RCP_DOUBLE_READ_STALL,
    MAP_SI_DOUBLE_READ_STALL,
    MAP_PI_DOUBLE_READ_STALL,
    MAP_RCP_CACHED_STALL,
    MAP_SI_CACHED_STALL,
    MAP_PI_CACHED_STALL,
    MAP_EXTERNAL_SYSAD_STALL,
    MAP_PI_HIGH_OPEN_BUS,
    MAP_TLB_SEGMENTS,
    MAP_RDRAM_BROADCAST,
    MAP_RDRAM_BROADCAST_READ,
    MAP_DEVICE_TEST_REGISTERS,
    MAP_RDRAM_CACHED_REG_READ,
    MAP_SP_HOLE_WRITE,
    MAP_EXTERNAL_SYSAD_WRITE,
    MAP_PI_WRITE_WIDTHS,
    MAP_PI_SAVE_OPEN_BUS,
    MAP_PIF_BOOT_ROM,
    MAP_PI_DMA_MMIO_READ,
    MAP_PI_DMA_MMIO_WRITE,
    MAP_SI_DMA_ROM_READ,
    MAP_SI_DMA_ROM_WRITE,
    MAP_PIF_ROM_WRITE,
    MAP_CART_ROM_WRITE,
    MAP_RDRAM_WIDE_READ,
    MAP_RDRAM_WIDE_WRITE,
    MAP_RDRAM_BROADCAST_REFRESH_ROW,
    MAP_RDRAM_HIGH_READ,
    MAP_RDRAM_HIGH_WRITE,
    MAP_SP_IMEM_LD_STALL,
    MAP_SP_IMEM_LD_CONTROL,
    MAP_SP_DMEM_LD_STALL,
    MAP_END,
};

extern const struct accu_test accu_memory_map_tests[];
/* Enumerate every non-default numeric selector without changing active state. */

enum {
    ACCU_KSEG1_DWELL_MODE = 1,
    ACCU_CACHE_SUSTAIN_PROFILE = 1,
    ACCU_CACHE_SUSTAIN_SPACING = 2,
    ACCU_CACHE_BEAM_COPY = 3,
    ACCU_CACHE_BEAM_STORES = 4,
    ACCU_CACHE_BEAM_FIRST = 5,
    ACCU_CACHE_BEAM_GATES = 6,
    ACCU_CACHE_ROW_AGE = 7,
    ACCU_SP_READ_PHASE_MODE = 1,
    ACCU_SP_STORE_BURST_MODE = 2,
    ACCU_RDRAM_MODE_ROUTE = 4,
    ACCU_RDRAM_MODE_WIDTH = 5,
    ACCU_RDRAM_MODE_PLACEMENT = 6,
    ACCU_RDRAM_MODE_ROUTE_SHAM = 7,
    ACCU_RDP_PUBLICATION_CADENCE = 1,
    ACCU_RDP_PUBLICATION_RASTER = 2,
    ACCU_RDP_PUBLICATION_FOOTPRINT = 3,
    ACCU_RDP_PUBLICATION_NARROW = 4,
    ACCU_RDP_PUBLICATION_EDGE = 5,
    ACCU_RDP_PUBLICATION_EDGE_COVERAGE = 6,
    ACCU_RDP_PUBLICATION_EDGE_ALIGNMENT = 7,
    ACCU_RDP_PUBLICATION_RIGHT_EDGE = 8,
    ACCU_RDP_PUBLICATION_EDGE_HEIGHT = 9,
    ACCU_RDP_PUBLICATION_TEXTURE_COMPOSITION = 10,
    ACCU_RDP_PUBLICATION_TEXTURE_SCANOUT = 11,
    ACCU_RDP_PUBLICATION_TEXTURE_EMPTY = 12,
    ACCU_RDP_PUBLICATION_MIXED_Z = 13,
    ACCU_RDP_PUBLICATION_LOADBLOCK_CLOCK = 14,
    ACCU_RDP_PUBLICATION_LOADBLOCK_LIVE_BEAM = 15,
    ACCU_RDP_PUBLICATION_LOADBLOCK_INTAKE = 16,
    ACCU_RDP_PUBLICATION_CPU_COVERAGE_RESTORE = 17,
    ACCU_RDP_PUBLICATION_IA16_INTAKE = 18,
    ACCU_RDP_PUBLICATION_NO_Z_CONTENTION = 19,
    ACCU_RDP_PUBLICATION_NO_Z_PAGES = 20,
    ACCU_RDP_PUBLICATION_NO_Z_WIDTH = 21,
    ACCU_RDP_PUBLICATION_CACHE_PRESSURE = 22,
    ACCU_RDP_PUBLICATION_TRIANGLE_PIPELINE = 23,
    ACCU_RDP_PUBLICATION_ISOLATED_FILL = 24,
    ACCU_RDP_PUBLICATION_TERMINAL_BURST = 25,
    ACCU_RDP_PUBLICATION_SHORT_DEPTH = 26,
    ACCU_RDP_PUBLICATION_DENSE_FILL = 27,
    ACCU_RDP_PUBLICATION_DEPTH_WIDTH = 28,
    ACCU_RDP_PUBLICATION_HORIZONTAL_REFILL = 29,
    ACCU_RDP_PUBLICATION_POPULATED_TILE_PAIRS = 30,
    ACCU_RDP_PUBLICATION_LOADBLOCK_PAGE_OFFSETS = 31,
    ACCU_RDP_PUBLICATION_SUSTAINED_RSP = 32,
    ACCU_RDP_PUBLICATION_SP_DESCRIPTORS = 33,
    ACCU_RDP_PUBLICATION_NO_Z_CREDIT = 34,
    ACCU_RDP_PUBLICATION_LOADBLOCK_RECURRENCE = 35,
    ACCU_RDP_PUBLICATION_SP_WRITE_DRAIN = 36,
    ACCU_RDP_PUBLICATION_LOADSYNC_SERVICE = 37,
    ACCU_RDP_PUBLICATION_NO_Z_TALL_CREDIT = 38,
    ACCU_RDP_PUBLICATION_NO_Z_HORIZONTAL_CREDIT = 39,
    ACCU_RDP_PUBLICATION_SP_DRAIN_CURSOR = 40,
    ACCU_RDP_PUBLICATION_NO_Z_FREEZE = 41,
    ACCU_RDP_PUBLICATION_SPAN_BUFFER_COHERENCY = 42,
    ACCU_RDP_PUBLICATION_FIXED_SPAN_LENGTH = 43,
    ACCU_RDP_PUBLICATION_SP_PARCEL_REFILL = 44,
    ACCU_RDP_PUBLICATION_SP_PARCEL_HORIZONTAL = 45,
    ACCU_RDP_PUBLICATION_SP_WRITE_LOAD_WIDTH = 46,
    ACCU_RDP_PUBLICATION_SP_PARCEL_LENGTH = 47,
    ACCU_RDP_PUBLICATION_SP_WRITE_QUEUE_ADMISSION = 48,
    ACCU_RDP_PUBLICATION_MIXED_TILE_PAIRS = 49,
    ACCU_RDP_PUBLICATION_SP_CPU_PRESSURE = 50,
    ACCU_RDP_PUBLICATION_SP_ROW_WIDTH = 51,
    ACCU_RDP_PUBLICATION_SP_WRITE_FULL_LOCAL = 52,
    ACCU_RDP_PUBLICATION_SP_ROW_PAGE_ORDER = 53,
    ACCU_RDP_PUBLICATION_SP_WRITE_THIRD_OFFER = 54,
    ACCU_RDP_PUBLICATION_SP_INSTRUCTION_MISS = 55,
    ACCU_RDP_PUBLICATION_SP_LINE_EDGE = 56,
    ACCU_RDP_PUBLICATION_SP_THIRD_ADDRESS = 57,
    ACCU_RDP_PUBLICATION_SP_INSTRUCTION_EDGE = 58,
    ACCU_RDP_PUBLICATION_SP_LOCAL_TAP = 59,
    ACCU_RDP_PUBLICATION_SP_OUTGOING_CURSOR = 60,
    ACCU_RDP_PUBLICATION_HORIZONTAL_REFILL_ROW = 61,
    ACCU_RDP_PUBLICATION_SP_TAP_EDGES = 62,
    ACCU_RDP_PUBLICATION_HORIZONTAL_REFILL_PREFIX = 63,
    ACCU_RDP_PUBLICATION_SP_LOCAL_SECOND_END = 64,
    ACCU_RDP_PUBLICATION_UNCACHED_PRIOR_ROW = 65,
    ACCU_RDP_PUBLICATION_SP_LOCAL_BEAT_PHASE = 66,
    ACCU_RDP_PUBLICATION_SP_CLEAN_REFILL_PREFIX = 67,
    ACCU_RDP_PUBLICATION_SP_FIRST_REFILL_HANDOFF = 68,
    ACCU_RDP_PUBLICATION_SP_SECOND_ADDRESS_PHASE = 69,
    ACCU_RDP_PUBLICATION_PRIMED_INSTRUCTION_EDGES = 70,
    ACCU_RDP_PUBLICATION_SP_VISIBLE_WRITE_PHASE = 71,
    ACCU_RDP_PUBLICATION_SP_REFILL_REGION = 72,
    ACCU_RDP_PUBLICATION_SP_OUTGOING_ADDRESS_ISSUE = 73,
    ACCU_RDP_PUBLICATION_SP_WRITE_LAST_GROUP = 74,
    ACCU_RDP_PUBLICATION_SP_WRITE_ISSUE_APERTURE = 76,
    ACCU_RDP_PUBLICATION_SP_WRITE_SUCCESSOR_LENGTH = 77,
    ACCU_RDP_PUBLICATION_VI_FINAL_FETCH = 78,
    ACCU_RDP_OFFERS_WIDE = 2,
    ACCU_RDP_OFFERS_NARROW = 3,
    ACCU_RDP_OFFERS_LONG = 4,
    ACCU_RDP_OFFERS_LONG_NEAR = 5,
    ACCU_RDP_OFFERS_LONG_SPLIT = 6,
    ACCU_RDP_OFFERS_LONG_SPLIT_NEAR = 7,
    ACCU_RDP_OFFERS_LONG_COLOR = 8,
    ACCU_RDP_OFFERS_LONG_COLOR_NEAR = 9,
    ACCU_RDP_OFFERS_LONG_BOTH = 10,
    ACCU_RDP_OFFERS_LONG_BOTH_NEAR = 11,
    ACCU_RDP_OFFERS_LONG_SCANOUT = 12,
};
void accu_memory_map_begin(unsigned id);
void accu_memory_map_progress(unsigned id, uint32_t address);
void accu_memory_map_sp_load_armed(unsigned id, uint32_t address, uint32_t pc,
                                   uint32_t opcode, uint32_t status, uint32_t word, uint64_t ram);
void accu_memory_map_record(unsigned id, uint32_t address,
                            uint32_t before, uint32_t operand, uint32_t after);

void accu_sp_unmapped_destination(struct accu_result *);
void accu_pi_unmapped_destination(struct accu_result *);
void accu_pi_open_bus(struct accu_result *);
void accu_pi_save_open_bus(struct accu_result *);
void accu_pi_read_widths(struct accu_result *);
void accu_pi_posted_write(struct accu_result *);
void accu_pi_write_widths(struct accu_result *);
void accu_si_widths(struct accu_result *);
void accu_si_posted_write(struct accu_result *);
void accu_map_ram_widths(struct accu_result *);
void accu_map_sp_mirrors(struct accu_result *);
void accu_map_sp_widths(struct accu_result *);
void accu_map_register_mirrors(struct accu_result *);
void accu_map_sp_hole_stall(struct accu_result *);
void accu_map_sp_imem_ld_stall(struct accu_result *);
void accu_map_sp_imem_ld_control(struct accu_result *);
void accu_map_sp_dmem_ld_stall(struct accu_result *);
void accu_map_rcp_double_stall(struct accu_result *);
void accu_map_si_double_stall(struct accu_result *);
void accu_map_pi_double_stall(struct accu_result *);
void accu_map_rcp_cached_stall(struct accu_result *);
void accu_map_si_cached_stall(struct accu_result *);
void accu_map_pi_cached_stall(struct accu_result *);
void accu_map_external_sysad_stall(struct accu_result *);
void accu_map_pi_high_open_bus(struct accu_result *);
void accu_map_tlb_segments(struct accu_result *);
void accu_map_device_test_registers(struct accu_result *);
void accu_map_sp_hole_write(struct accu_result *);
void accu_map_external_sysad_write(struct accu_result *);
void accu_map_pif_boot_rom(struct accu_result *);
void accu_pif_rom_read_test(struct accu_result *);
extern const struct accu_test_meta accu_pif_rom_read_meta;
void accu_si_unmapped_destination(struct accu_result *);
void accu_pi_dma_mmio_read(struct accu_result *);
void accu_pi_dma_mmio_write(struct accu_result *);
void accu_pi_cart_rom_write(struct accu_result *);
void accu_si_dma_rom_read(struct accu_result *);
void accu_si_dma_rom_write(struct accu_result *);
void accu_si_pif_rom_write(struct accu_result *);

struct text_chunk;
void accu_memory_map_emit(unsigned id, struct text_chunk *,
                          void (*emit)(struct text_chunk *, const char *, ...));

#endif
