#include "accu64.h"
#include "ai_setup.h"
#include "badvaddr.h"
#include "boot_probe.h"
#include "cop1_pack.h"
#include "cop1_convert.h"
#include "contention.h"
#include "refill_page.h"
#include "ram.h"
#include "memory_map.h"
#include "refresh.h"
#include "refresh_hw.h"
#include "refresh_contention.h"
#include "cpu_rsp_timing.h"
#include "cpu_copy64.h"
#include "dcache_index.h"
#include "device_overlap.h"
#include "dmem_bandwidth.h"
#include "eeprom_timing.h"
#include "cart_rom.h"
#include "eret_probe.h"
#include "fault.h"
#include "imem_short_write.h"
#include "ifetch_demand.h"
#include "report.h"
#include "probe_capture.h"
#include "rdp_vi.h"
#include "rdp_test.h"
#include "rdp_startup.h"
#include "datamatrix.h"
#include "optical_grid.h"
#include "rsp_active_mem.h"
#include "rsp_cache.h"
#include "rsp_irq.h"
#include "rsp_progress.h"
#include "rsp_store_alias.h"
#include "si_visibility.h"
#include "vr4300_reuse.h"
#include "watch_probe.h"
#include "sp_io_full.h"
#include "test_overlay.h"
#include "scope_mailbox.h"
#include "rdram_fixtures.h"

#include <assert.h>
#include <inttypes.h>
#include <libdragon.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <usb.h>
#include "build_id.inc"

enum { BOOT_REGISTER_ROWS = 17, ARENA_VARIANT_ROWS = 3, SHADE_CARRYOVER_ROWS = 1, GRAPHICS_RESUME_ROWS = 1, RETIRE_VI_ROWS = 2 };
enum { CPU_INTEGER_ROWS = 17, SI_IRQ_WAIT_ROWS = 2, FROZEN_RDP_ROWS = 1 };
/* Two AI setup rows, CPU traversal, late SP, and terminal ownership. */
enum { CONFIG_TESTS = 5 };
/* Include the optional rows even when several are enabled together. */
enum { DEFAULT_SCOPE_ROWS = 8 };
enum {
    PROBE_ROWS = FILL4_SCISSOR_LAST - FILL4_SCISSOR_FIRST + 1 +
                 FILL4_TRIANGLE_LAST - FILL4_TRIANGLE_FIRST + 1 +
                 CACHE_VICTIM_LAST - CACHE_VICTIM_FIRST + 1 + FROZEN_RDP_ROWS + ACCU_BOOT_PROBE_ROWS + 3 +
                 ACCU_ROM_PROBE_END - ACCU_ROM_PROBE_FIRST + 1,
};
#define MAX_TESTS (764 + PROBE_ROWS + ERET_TESTS + BOOT_REGISTER_ROWS + ARENA_VARIANT_ROWS + \
                   SHADE_CARRYOVER_ROWS + GRAPHICS_RESUME_ROWS + RETIRE_VI_ROWS + CPU_INTEGER_ROWS + \
                   SI_IRQ_WAIT_ROWS + EEPROM_ADDED_ROWS + ACCU_CART_HEADER_ROWS + \
                   ACCU_SHORT_CONTENTION_ROWS + ACCU_SHORT_DAC_ROWS + RSP_STORE_ALIAS_INCLUDED + 1 + MAP_END - MAP_FIRST + \
                   CONFIG_TESTS + RSP_DMA_512_COUNT_ROWS + DEFAULT_SCOPE_ROWS)
#define MAX_PAGES ((MAX_TESTS + ACCU_PAGE_SIZE - 1) / ACCU_PAGE_SIZE)
#define GRID_X 10
#define GRID_Y 178
#define GRID_PITCH 3
#define SUMMARY_MS 4000
#define PAGE_MS 3000
#define TRACE_PAGE_MS 250
#define TRACE_FIRST_PAGE_MS 2000
#define TRACE_GRIDS 4
#define HUE_PAGE_FIELDS 10
#define STARTUP_SECONDS 5
#define TEXT_CHUNK_BYTES 2048
#define COMPLETE_MAGIC 0x41433634
#define LIST_NAME_COLUMNS 20
#define DETAIL_NAME_COLUMNS 31

enum { USB_COMMAND_BYTES = 256 };
static const unsigned default_batch_skip_ids[] = {
#include "batch_config.inc"
    0,
};
static uint16_t batch_skip_ids[MAX_TESTS];
static unsigned batch_skip_count;
/* Build-time exclusions occupy the first entries until overridden. */
static unsigned build_skip_count;
static bool ai_setup_diagnostic, cpu_traversal;
static bool rdp_terminal_owner = true;

static struct accu_row *rows;
static uint16_t shuffled_order[MAX_TESTS] __attribute__((section(".gnu.linkonce.b.accu64_order")));
static unsigned row_count;
static uint32_t generation;
static uint32_t suite_trace_generation;
static unsigned suite_trace_next;
static unsigned selected;
static bool rotating;
static bool detail;
static bool show_summary;
enum export_view { EXPORT_TEXT, EXPORT_HUE, EXPORT_BINARY, EXPORT_DATAMATRIX, EXPORT_VIEW_COUNT };
static enum export_view results_view;
static uint32_t last_page_change;
static bool usb_available, isviewer_available;
static bool usb_progress;
static bool pads_running;
static bool fast_mode;
static bool choosing_set;
static const surface_t *presented_screen;
static bool screenshot_pending;
static struct {
    const uint8_t *data;
    const char *label;
    uint32_t crc, generation;
    uint16_t bytes, id, chunks, screen;
    bool playing, automatic;
} trace_view;
enum test_set { TEST_SET_DEFAULT, TEST_SET_FAST, TEST_SET_COUNT };
static enum test_set selected_set;
static const char *const test_sets[TEST_SET_COUNT] = {
    [TEST_SET_DEFAULT] = "Default suite",
    [TEST_SET_FAST] = "Fast suite",
};
static volatile uint32_t drained_token;
static uint32_t drain_token;

/* A headless debugger can locate this symbol in the ELF. Completion is
 * published after the page bytes have been written back to physical RDRAM. */
struct accu_export_block {
    volatile uint32_t ready;
    uint32_t version, generation, pages;
    uint8_t page[MAX_PAGES][ACCU_PACKET_MAX];
};
/* Report storage is read after the batch. Keep it outside the timed
 * RDRAM working sets as the exported page count grows. */
struct accu_export_block accu_export
    __attribute__((aligned(4096), section(".gnu.linkonce.b.accu64_export")));

/* Generated by the build, in ascending test ID order. */
extern const struct accu_test *const accu_test_registry[];

static bool test_enabled(unsigned id)
{
    switch (id) {
    case AI_SETUP_ID:
    case AI_BOOT_SETUP_ID:
        return ai_setup_diagnostic;
    case CPU_WALK_ID:
        return cpu_traversal;
    case RDP_TERMINAL_OWNER_ID:
        return rdp_terminal_owner;
    case RDP_FETCH_DMA_ID:
        return accu_rdp_fetch_mode == RDP_FETCH_DEFAULT;
    case RDP_LATE_SP_ID:
        return accu_rdp_fetch_mode != RDP_FETCH_DEFAULT;
    default:
        return true;
    }
}

static void register_tests(void)
{
    /* Merge the active catalog into the result rows, retaining unchanged tests. */
    unsigned i = 0;
    for (const struct accu_test *const *entry = accu_test_registry; *entry; ++entry) {
        const struct accu_test *test = *entry;
        const bool present = i < row_count && rows[i].test == test;
        if (!test_enabled(test->id)) {
            if (present) {
                --row_count;
                memmove(rows + i, rows + i + 1, (row_count - i) * sizeof *rows);
            }
            continue;
        }
        if (!present) {
            assert(test->name && (!!test->overlay != !!test->run) && row_count < MAX_TESTS);
            memmove(rows + i + 1, rows + i, (row_count - i) * sizeof *rows);
            rows[i] = (struct accu_row){.test = test};
            ++row_count;
        }
        ++i;
    }
}

static unsigned page_count(void)
{
    return (row_count + ACCU_PAGE_SIZE - 1) / ACCU_PAGE_SIZE;
}

static unsigned page_rows(unsigned page)
{
    unsigned remaining = row_count - page * ACCU_PAGE_SIZE;
    return remaining < ACCU_PAGE_SIZE ? remaining : ACCU_PAGE_SIZE;
}

static void joybus_drained(uint64_t *reply, void *token)
{
    (void)reply;
    drained_token = (uintptr_t)token;
}

static bool quiesce_joybus(void)
{
    static const uint64_t idle_packet[8] = {UINT64_C(0xFE00000000000000), 0, 0, 0, 0, 0, 0, 1};
    /* An empty Joybus transaction relinquishes the reset command in PIF
     * RAM before raw tests claim SI. At runtime it also drains queued work. */
    uint32_t token = ++drain_token;
    joybus_exec_async(idle_packet, joybus_drained, (void *)(uintptr_t)token);
    uint32_t start = TICKS_READ();
    while (drained_token != token) {
        if ((uint32_t)(TICKS_READ() - start) >= TICKS_FROM_MS(50))
            return false;
    }
    return true;
}

static unsigned batch_skip_index(unsigned id)
{
    for (unsigned i = 0; i < batch_skip_count; ++i)
        if (batch_skip_ids[i] == id)
            return i;
    return batch_skip_count;
}

static bool batch_disabled(unsigned id)
{
    return batch_skip_index(id) < batch_skip_count;
}

static bool fast_omits(unsigned id)
{
    static const struct { uint16_t first, last; } omissions[] = {
#define ACCU_FAST_OMIT(first, last) {first, last},
#include "fast_tests.def"
#undef ACCU_FAST_OMIT
    };
    for (unsigned i = 0; i < sizeof omissions / sizeof *omissions; ++i)
        if (id >= omissions[i].first && id <= omissions[i].last)
            return true;
    return false;
}

static void toggle_batch_skip(unsigned id)
{
    const unsigned index = batch_skip_index(id);
    if (index < batch_skip_count) {
        if (index < build_skip_count)
            --build_skip_count;
        --batch_skip_count;
        memmove(batch_skip_ids + index, batch_skip_ids + index + 1,
                (batch_skip_count - index) * sizeof *batch_skip_ids);
    } else {
        assert(batch_skip_count < MAX_TESTS);
        batch_skip_ids[batch_skip_count++] = id;
    }
}

static void init_batch_skips(void)
{
    for (unsigned i = 0; i + 1 < sizeof default_batch_skip_ids / sizeof *default_batch_skip_ids; ++i) {
        const unsigned id = default_batch_skip_ids[i];
        const struct accu_test *const *entry = accu_test_registry;
        while (*entry && (*entry)->id < id)
            ++entry;
        assertf(*entry && (*entry)->id == id, "Unknown ACCU64_SKIP_TESTS ID %u", id);
        if (!batch_disabled(id))
            batch_skip_ids[batch_skip_count++] = id;
    }
    build_skip_count = batch_skip_count;
}

static bool relock_x7(void)
{
    if (accu_boot_flashcart != CART_EVERDRIVE || io_read(0x1f800014u) != 0xed640013u)
        return false;
    io_write(0x1f808004u, 0);
    return true;
}

static void clear_idle_pi_interrupt(void)
{
    volatile uint32_t *const status = (void *)0xa4600010u;
    if ((*status & 0xf) == 8) {
        *status = 2;
        dma_barrier();
    }
}

static void init_display(void)
{
    presented_screen = NULL;
    unsigned framebuffers = get_memory_size() <= ACCU_BASE_RAM_BYTES ? 1 : 2;
    display_init(RESOLUTION_320x240, DEPTH_16_BPP, framebuffers, GAMMA_NONE, FILTERS_RESAMPLE);
}

static __attribute__((noinline)) void write_progress(const char *stage, unsigned value)
{
    char line[64];
    int length = snprintf(line, sizeof line, "ACCU64/1 PROGRESS %s %u\n", stage, value);
    if (length > 0 && (size_t)length < sizeof line)
        usb_write(DATATYPE_TEXT, line, length);
}

static inline void progress(const char *stage, unsigned value)
{
    if (usb_progress && usb_available)
        write_progress(stage, value);
}

static __attribute__((always_inline)) inline void run_range_impl(
    unsigned first, unsigned last, bool batch, const uint16_t *order, bool trace_progress)
{
    if (trace_progress && batch)
        progress("SUITE BEGIN", generation + 1);
    accu_probe_clear();
    const bool reopen_display = pads_running && !batch && first + 1 == last &&
                                rows[first].test->id == ACCU_VI_CADENCE_FULL && get_tv_type() == TV_NTSC;
    /* The SDK display callback owns VI_ORIGIN on each interrupt. */
    if (reopen_display)
        display_close();
    volatile uint32_t *const vi = (void *)0xa4400000;
    volatile uint32_t *const mi_mask = (void *)0xa430000c;
    uint32_t saved_control = vi[0];
    uint32_t saved_h_video = vi[9], saved_v_video = vi[10];
    bool saved_vi_mask = (*mi_mask & 8u) != 0;
    if (batch || (first < last && rows[first].test->id == VI_SETUP_WITNESS))
        accu_vi_setup_before_park();
    /* Give each test the same idle scanout state at startup and from the
     * menu. Fixtures that need VI configure their own clocks and scanout. */
    *mi_mask = 0x40; /* Mask the SDK display callback during test execution. */
    accu_vi_stop_scanout();
    accu_dma_pair_reset();
    accu_memory_batch(batch);
    accu_contention_batch(batch);
    accu_refresh_contention_batch(batch);
    accu_rsp_dma512_batch(batch);
    const bool fast = batch && fast_mode;
    const bool expansion = get_memory_size() > ACCU_BASE_RAM_BYTES;
    bool si_prepared = false;
    bool available = true;
    bool overlay_failed = false;
    for (unsigned position = first; position < last; ++position) {
        unsigned i = order ? order[position] : position;
        unsigned id = rows[i].test->id;
        accu_memory_map_begin(id);
        const bool manual_rdp = accu_rdp_manual_case(id);
        if (batch && id == VI_ROLLOVER_WITNESS) {
            accu_skip(&rows[i].result, ACCU_SKIP_TARGETED);
            continue;
        }
        if (batch && (manual_rdp || accu_memory_map_manual(id))) {
            accu_skip(&rows[i].result, ACCU_SKIP_COLD_RESTART);
            continue;
        }
        if (batch) {
            unsigned skip = batch_skip_index(id);
            if (skip < batch_skip_count) {
                accu_skip(&rows[i].result, skip < build_skip_count ? ACCU_SKIP_BATCH_CONFIG : ACCU_SKIP_RUNTIME_CONFIG);
                continue;
            }
        }
        if (batch && rows[i].test->on_demand) {
            accu_skip(&rows[i].result, ACCU_SKIP_ON_DEMAND);
            continue;
        }
        if (rows[i].test->expansion && !expansion) {
            accu_skip(&rows[i].result, ACCU_SKIP_EXPANSION);
            continue;
        }
        if (fast && fast_omits(id)) {
            accu_skip(&rows[i].result, ACCU_SKIP_FAST_MODE);
            continue;
        }
        if (overlay_failed) {
            accu_skip(&rows[i].result, ACCU_SKIP_OVERLAY_ABORT);
            continue;
        }
        if (!accu_refresh_contention_workspace_available() || !accu_contention_workspace_available()) {
            accu_skip(&rows[i].result, 1); /* A transfer still owns shared RDRAM. */
            continue;
        }
        bool quiet_bus = id == IFETCH_DEMAND_ID || id == CPU_COPY64_ID || id == RDP_DRAINED_FREEZE_ID || id == RDP_STARTUP_ID || id == RDP_SHADE_BLEND_ID || id == RDP_SHADE_NARROW_ID || id == RDP_END_ISSUE_ID || id == RDP_SHORT_SP_ID || id == RDP_SHORT_ROWS_ID || id == RDP_FETCH_DMA_ID || id == RDP_LATE_SP_ID || id == RDP_RING_RESTART_ID || id == RSP_DMA_512_ID || id == RSP_DMA_512_VIS_ID || id == RSP_DMEM_READ_ID || id == RSP_DMEM_ROLLOVER_ID || (id >= MAP_FIRST && id < MAP_END) ||
                         (id >= DCACHE_INDEX_FIRST && id < DCACHE_INDEX_FIRST + DCACHE_INDEX_ARMS) ||
                         (id >= 500 && id < 600) || (id >= COP1_FR_ID && id <= REFILL_PAGE_QUIET_ID) ||
                         (id >= 1200 && id <= VI_ROLLOVER_WITNESS) || (id >= 800 && id < 1000) || (id >= REUSE_FIRST && id <= REUSE_LAST) ||
                         id == CPU_WALK_ID ||
                         (id >= RDP_VI_RETRACE && id <= RDP_VI_CENSUS) || id == SI_SP_DP_ID || id == SP_IMEM_DPC_ID || id == RDP_FILL_COST || id == RDP_VI_YIELD_WRAP || id == RDP_VI_RENDERER_TAIL ||
                         id == RDP_TERMINAL_OWNER_ID || id == RDP_VI_VISIBLE_RESUME ||
                         id == AI_CONTINUITY_ID || id == SI_SP_AI_ID || id == RSP_SCALAR_BRANCH_ID || id == RSP_FC0_ID || id == RSP_DMA_PREFIX_ID || id == RSP_DMA_ROW_ID || id == RSP_DMA_SEAM_ID || id == RSP_RELEASE_PHASE_ID || id == RSP_RELEASE_LENGTH_ID || id == SP_IMEM_COMPACT_ID || id == SP_IMEM_QUEUE_ID || id == SP_IMEM_OFFER_ID || id == SP_IMEM_CURSOR_ID || id == SI_AI_DP_ID || id == PRIOR_DP_SP_ID || id == SI_DP_VI_ID || id == SI_SP_PUBLICATION_ID || id == SI_SP_HALTED_ID || id == SP_IO_FULL_ID ||
                         id == SP_IMEM_SLOT_ID || id == SP_IMEM_RETIRE_ID || id == SP_IMEM_BRANCH_ID || id == RDP_WRAP_ID || id == RDP_WRAP_QUEUE_ID || id == RDP_TEXTURE_LOAD_ID || id == RDP_TEXTURE_DXT_ID || id == RDP_TEXTURE_WIDTH_ID || id == RDP_OPAQUE_TRIANGLE_ID || id == RDP_OPAQUE_MODE_ID || id == RDP_OPAQUE_PLACEMENT_ID || id == RDP_OPAQUE_DEVICE_PLACEMENT_ID || id == RDP_END_EXTENSIONS_ID || id == RDP_TEXTURE_USE_ID || id == RDP_FIRST_EXTENSION_ID || id == RDP_TRIANGLE_VISIBILITY_ID || id == RDP_DISJOINT_TRIANGLE_ID || id == RDP_BLEND_FIFO_ID || id == RDP_OPAQUE_OPCODE_ID || id == RDP_DP_IP2_ID || id == RDP_NOP_LOOKAHEAD_ID || id == RSP_GRAPHICS_BREAK_ID || id == RSP_IMEM_HALT_ID || id == SP_IMEM_MIXED_ID || id == SP_IMEM_MIRROR_ID || id == SP_IMEM_SHORT_WRITE_ID || id == SP_IMEM_REFRESH_ID || manual_rdp || (id >= CACHE_VICTIM_FIRST && id <= CACHE_VICTIM_LAST) ||
                         id == SP_IMEM_RETIRE_BLANK_ID || id == SP_IMEM_RETIRE_SCANOUT_ID ||
                         id == DMEM_BW_MAX_ID || id == DMEM_BW_BANK_ID || id == DMEM_BW_MATCH_ID ||
                         id == DMEM_BW_ORIGINAL_CPU_ID || id == RDP_OPAQUE_CROSS_PLACEMENT_ID || id == RDP_SHADE_CARRYOVER_ID ||
                         id == ACCU_VI_CADENCE_FULL || id == CACHE_VICTIM_SHORT || id == SP_RESUME_ID ||
                         (id >= RSP_DMA_512_COUNT_FIRST && id <= ACCU_ICACHE_FILL) ||
                         (id >= ACCU_ROM_PROBE_FIRST && id < ACCU_ROM_PROBE_END) ||
                         (id >= DMEM_BW_FIRST && id <= DMEM_BW_LAST);
        /* Drain SDK Joybus before the first batch case, whichever test the
         * schedule selects. Individual runs drain only for bus-sensitive cases. */
        if ((batch || quiet_bus) && !si_prepared) {
            si_prepared = true;
            if (pads_running)
                joypad_close();
            available = quiesce_joybus();
        }
        if (!quiet_bus || available) {
            if (trace_progress)
                progress("TEST BEGIN", id);
            if (id >= ACCU_ROM_PROBE_FIRST && id < ACCU_ROM_PROBE_END) {
                /* A completed flashcart transfer can leave raw MI.PI set
                 * between USB commands. The runner owns that idle PI. */
                clear_idle_pi_interrupt();
            }
            bool relocked = id == MAP_CART_ROM_WRITE &&
                            usb_available && relock_x7();
            if (relocked)
                usb_available = false;
            accu_run_guarded(&rows[i]);
            overlay_failed = rows[i].result.kind == ACCU_SKIPPED && rows[i].result.value == ACCU_SKIP_OVERLAY;
            /* Reopen the X7 before publishing, including after a guarded fault. */
            if (relocked && !(usb_available = usb_initialize()) && !overlay_failed)
                accu_exact(&rows[i].result, 8, 0);
            if (trace_progress)
                progress("TEST END", id);
        } else
            accu_skip(&rows[i].result, 0x100); /* SDK Joybus queue failed to drain. */
    }
    accu_memory_batch(false);
    accu_contention_batch(false);
    accu_refresh_contention_batch(false);
    accu_rsp_dma512_batch(false);
    if (!(saved_control & 3u) || !accu_vi_start_scanout(saved_control, saved_h_video, saved_v_video)) {
        vi[9] = saved_h_video;
        vi[10] = saved_v_video;
        vi[0] = saved_control;
        dma_barrier();
    }
    *mi_mask = saved_vi_mask ? 0x80 : 0x40;
    if (reopen_display)
        init_display();
    if (si_prepared && pads_running)
        joypad_init();
    if (trace_progress && batch)
        progress("SUITE END", generation + 1);
}

/* Keep the timing-sensitive dispatcher frame independent of diagnostic USB writes. */
static __attribute__((noinline)) void run_range(unsigned first, unsigned last,
                                                bool batch, const uint16_t *order)
{
    run_range_impl(first, last, batch, order, false);
}

static __attribute__((noinline)) void run_range_with_progress(unsigned first, unsigned last,
                                                              bool batch, const uint16_t *order)
{
    run_range_impl(first, last, batch, order, true);
}

static inline void dispatch_range(unsigned first, unsigned last, bool batch, const uint16_t *order)
{
    if (usb_progress && usb_available)
        run_range_with_progress(first, last, batch, order);
    else
        run_range(first, last, batch, order);
}

static void run_all(const uint16_t *order)
{
    dispatch_range(0, row_count, true, order);
    suite_trace_generation = fast_mode ? 0 : generation + 1;
    selected = 0;
    choosing_set = false;
    detail = false;
    rotating = true;
    show_summary = true;
    results_view = EXPORT_TEXT;
    last_page_change = TICKS_READ();
}

struct text_chunk {
    char bytes[TEXT_CHUNK_BYTES];
    size_t used;
};

typedef void (*trace_emitter)(unsigned, struct text_chunk *, rdp_vi_text_line);

static trace_emitter calibration_text(unsigned id)
{
    if (id == RDP_VI_RETRACE || id == RDP_VI_PRODUCER)
        return accu_rdp_vi_emit;
    if (id == DMEM_BW_MAX_ID)
        return accu_dmem_bw_emit;
    if (id == RSP_DMA_512_ID)
        return accu_rdp_end_extensions_emit;
    if (id == RDP_FETCH_DMA_ID)
        return accu_rdp_fetch_trace_emit;
    if (id >= REUSE_FIRST && id <= REUSE_LAST)
        return accu_reuse_emit;
    return NULL;
}

static bool has_calibration_trace(unsigned id)
{
    return id == AI_CONTINUITY_ID || id == ACCU_REFILL_STREAM || calibration_text(id);
}

static bool has_last_trace(const struct accu_row *row)
{
    const unsigned id = row->test->id;
    return (id == RDP_VI_PRODUCER || id == RDP_FETCH_DMA_ID) &&
           row->result.kind != ACCU_PENDING && row->result.kind != ACCU_SKIPPED;
}

static bool has_refresh_cadence_trace(unsigned id)
{
    return (id >= REUSE_FIRST && id <= REUSE_LAST) || id == RSP_DMA_512_ID;
}

struct optical_text_chunk {
    struct text_chunk chunk;
    char *data;
    bool truncated;
};

static const char trace_truncated[] = "ACCU64/1 TRACETRUNCATED\n";
_Static_assert(ACCU_probe_packet_BYTES >= UINT16_MAX, "Optical text capture storage");

static void optical_text_line(struct text_chunk *chunk, const char *format, ...)
    __attribute__((format(printf, 2, 3)));

static void optical_text_line(struct text_chunk *chunk, const char *format, ...)
{
    struct optical_text_chunk *const trace = (void *)chunk;
    if (trace->truncated)
        return;
    const size_t remaining = UINT16_MAX - sizeof trace_truncated - chunk->used;
    va_list arguments;
    va_start(arguments, format);
    const int length = vsnprintf(trace->data + chunk->used, remaining, format, arguments);
    va_end(arguments);
    if (length < 0 || (size_t)length >= remaining)
        trace->truncated = true;
    else
        chunk->used += length;
}

static size_t finish_optical_text(struct optical_text_chunk *trace)
{
    size_t bytes = trace->chunk.used;
    if (trace->truncated) {
        memcpy(trace->data + bytes, trace_truncated, sizeof trace_truncated - 1);
        bytes += sizeof trace_truncated - 1;
    }
    return bytes;
}

static __attribute__((noinline)) const void *capture_calibration_text(const struct accu_row *row,
                                                                      bool edge, size_t *bytes)
{
    const unsigned id = row->test->id;
    trace_emitter emit = calibration_text(id);
    struct optical_text_chunk trace = {.data = (char *)ACCU_SCRATCH(probe_packet)};
    struct text_chunk *const chunk = &trace.chunk;
    const struct accu_result *r = &row->result;
    optical_text_line(chunk, "ACCU64/1 TRACE 1 %u %u %s %08" PRIx32 " %08" PRIx32 " %08" PRIx32 " %u\n",
                      id, (unsigned)get_tv_type(), accu_kind_name(r->kind),
                      (uint32_t)r->value, (uint32_t)r->lower, (uint32_t)r->upper, (unsigned)edge);
    if (emit && r->kind != ACCU_SKIPPED && r->kind != ACCU_PENDING)
        emit(id, chunk, optical_text_line);
    *bytes = finish_optical_text(&trace);
    return trace.data;
}

static void flush_text(struct text_chunk *chunk)
{
    if (!chunk->used)
        return;
    if (usb_available)
        usb_write(DATATYPE_TEXT, chunk->bytes, chunk->used);
    if (isviewer_available) {
        fwrite(chunk->bytes, 1, chunk->used, stderr);
        fflush(stderr);
    }
    chunk->used = 0;
}

static void text_line(struct text_chunk *chunk, const char *format, ...)
    __attribute__((format(printf, 2, 3)));

static void text_line(struct text_chunk *chunk, const char *format, ...)
{
    char line[160];
    va_list arguments;
    va_start(arguments, format);
    int length = vsnprintf(line, sizeof line, format, arguments);
    va_end(arguments);
    if (length < 0 || (size_t)length >= sizeof line)
        return;
    /* Full lines are transmitted in large bursts. USB completion has no
     * dependency on display frames, page timers or a connected controller. */
    if (chunk->used + length > sizeof chunk->bytes)
        flush_text(chunk);
    memcpy(chunk->bytes + chunk->used, line, length);
    chunk->used += length;
}

void accu_memory_map_progress(unsigned id, uint32_t address)
{
    /* Keep debug DMA out of the cold batch. Menu runs can emit progress. */
    if (!pads_running || (!usb_available && !isviewer_available))
        return;
    struct text_chunk chunk = {0};
    text_line(&chunk, "ACCU64/1 MEMMAPTRY %u %08" PRIx32 "\n", id, address);
    flush_text(&chunk);
}

void accu_memory_map_sp_load_armed(unsigned id, uint32_t address, uint32_t pc,
                                   uint32_t opcode, uint32_t status, uint32_t word, uint64_t ram)
{
    if (!pads_running || (!usb_available && !isviewer_available))
        return;
    struct text_chunk chunk = {0};
    text_line(&chunk, "ACCU64/1 MEMMAPARM %u %08" PRIx32 " %08" PRIx32 " %08" PRIx32
              " %08" PRIx32 " %08" PRIx32 " %08" PRIx32 " %08" PRIx32 "\n",
              id, address, pc, opcode, status, word, (uint32_t)(ram >> 32), (uint32_t)ram);
    text_line(&chunk, "ACCU64/1 MEMMAPTRY %u %08" PRIx32 "\n", id, address);
    flush_text(&chunk);
}

static void publish_pages(void)
{
    progress("EXPORT BEGIN", generation);
    accu_export.ready = 0;
    data_cache_hit_writeback(&accu_export, 16);
    accu_export.version = 1;
    accu_export.generation = generation;
    accu_export.pages = page_count();
    for (unsigned page = 0; page < page_count(); ++page) {
        progress("EXPORT PAGE", page + 1);
        memset(accu_export.page[page], 0, ACCU_PACKET_MAX);
        accu_packet(accu_export.page[page], rows + page * ACCU_PAGE_SIZE, page_rows(page),
                    page, page_count(), generation);
    }
    data_cache_hit_writeback(&accu_export, sizeof accu_export);
    accu_export.ready = COMPLETE_MAGIC;
    data_cache_hit_writeback(&accu_export, 16);
    progress("EXPORT END", generation);
}

static void publish(void)
{
    publish_pages();
    if (!usb_available && !isviewer_available)
        return;
    progress("REPORT BEGIN", generation);
    struct text_chunk chunk = {0};
    text_line(&chunk, "ACCU64/1 BEGIN %" PRIu32 " %u\n", generation, row_count);
    for (unsigned i = 0; i < row_count; ++i) {
        const struct accu_test *test = rows[i].test;
        unsigned id = test->id;
        const struct accu_result *r = &rows[i].result;
        if (r->kind == ACCU_SKIPPED && r->value == ACCU_SKIP_OVERLAY)
            text_line(&chunk, "ACCU64/1 ERROR overlay load failed for test %u (group %u)\n", id, test->overlay);
        if (r->kind == ACCU_TIMING) {
            text_line(&chunk, "ACCU64/1 %u TIMING %" PRId32 " %" PRId32 " %" PRId32
                      " %+" PRId64 " %+" PRId64 " %.80s\n",
                      id, (int32_t)r->value, (int32_t)r->lower, (int32_t)r->upper,
                      accu_offset(r), accu_outside(r), test->name);
        } else {
            text_line(&chunk, "ACCU64/1 %u %s %08" PRIx32 " %08" PRIx32 " %08" PRIx32 " %.80s\n",
                      id, accu_kind_name(r->kind),
                      r->value, r->lower, r->upper, test->name);
        }
        if (r->kind == ACCU_SKIPPED && r->value == ACCU_SKIP_FAST_MODE)
            continue;
        accu_refresh_contention_emit(rows[i].test->id, &chunk, text_line);
        accu_refresh_bank_emit(id, &chunk, text_line);
        if (r->kind == ACCU_OBSERVED || r->kind == ACCU_TIMING) {
            unsigned count = 0;
            const struct accu_si_poll_window *windows = accu_si_poll_windows(id, &count);
            for (unsigned sample = 0; sample < count; ++sample)
                text_line(&chunk, "ACCU64-SI/1 %u %u %" PRIu32 " %" PRIu32 "\n",
                          id, sample, windows[sample].lower, windows[sample].upper);
        }
        if (r->kind == ACCU_SKIPPED || r->kind == ACCU_PENDING)
            continue;
        accu_memory_map_emit(id, &chunk, text_line);
        accu_refill_page_emit(id, &chunk, text_line);
        accu_si_burst_emit(id, &chunk, text_line);
        accu_si_owner_emit(id, &chunk, text_line);
        if (id == EEPROM_TIMING_ID)
            accu_eeprom_timing_emit(&chunk, text_line);
        volatile const struct si_visibility_trace *visibility = accu_si_visibility_trace(id);
        if (visibility) {
            text_line(&chunk, "ACCU64/1 SIVIS %u %" PRIu32 " %08" PRIx32 " %" PRIu32 " %" PRId32 " %" PRId32 "\n",
                      id, visibility->connected, visibility->info, visibility->seen,
                      visibility->change_lower, visibility->irq_lower);
            for (unsigned j = 0; j < SI_VIS_SAMPLES; ++j) {
                volatile const struct si_visibility_sample *s = &visibility->samples[j];
                text_line(&chunk, "ACCU64/1 SIVISROW %u %u %" PRId32 " %" PRId32 " %" PRId32 " %" PRId32
                          " %08" PRIx32 " %08" PRIx32 " %08" PRIx32 "\n",
                          id, j, s->word_begin, s->word_end, s->mi_begin, s->mi_end, s->word, s->status, s->mi);
            }
            text_line(&chunk, "ACCU64/1 SIVISCACHE %u %08" PRIx32 " %08" PRIx32 " %08" PRIx32 " %08" PRIx32
                      " %08" PRIx32 " %08" PRIx32 "\n", id, visibility->cached_before[0],
                      visibility->cached_before[1], visibility->cached_after[0], visibility->cached_after[1],
                      visibility->refilled[0], visibility->refilled[1]);
            text_line(&chunk, "ACCU64/1 SIVISWRITE %u %" PRIu32 " %08" PRIx32 " %08" PRIx32 "\n",
                      id, visibility->write_cursor, visibility->write_status, visibility->write_mi);
            text_line(&chunk, "ACCU64/1 SIVISIRQ %u %08" PRIx32 " %08" PRIx32 "\n",
                      id, visibility->irq_status, visibility->irq_mi);
        }
        volatile const struct rsp_cache_trace *cache = accu_rsp_cache_trace(id);
        if (cache) {
            for (unsigned after = 0; after < 2; ++after) {
                volatile const struct rsp_cache_sample *m = after ? &cache->after : &cache->before;
                text_line(&chunk, "ACCU64/1 SPCACHE %u %s %08" PRIx32 " %08" PRIx32 " %08" PRIx32 " %08" PRIx32 "\n",
                          id, after ? "after" : "before", m->cached, m->backing_before_cache,
                          m->dmem[0], m->backing_after_cache);
            }
            text_line(&chunk, "ACCU64/1 SPCACHE %u refill %08" PRIx32 "\n", id, cache->refilled);
            if (id == RSP_CACHE_WRITEBACK_TAG) {
                text_line(&chunk, "ACCU64/1 SPCACHE %u tag %08" PRIx32 " %08" PRIx32 "\n",
                          id, cache->tag_before, cache->tag_after);
                text_line(&chunk, "ACCU64/1 SPCACHE %u fresh-tag %08" PRIx32 "\n",
                          id, cache->tag_fresh);
            }
            if (id == RSP_CACHE_WRITEBACK_CONFLICT || id == RSP_CACHE_DIRTY_CONFLICT)
                text_line(&chunk, "ACCU64/1 SPCACHE %u conflict %08" PRIx32 " %08" PRIx32 " %08" PRIx32 " %08" PRIx32 "\n",
                          id, cache->conflict.external, cache->conflict.cached,
                          cache->conflict.replacement, cache->conflict.backing);
        }
        const struct rsp_active_trace *active = accu_rsp_active_trace(id);
        if (active) {
            const char *status = !active->qualifying ? "unobserved" :
                                 active->matching == active->qualifying ? "matched" : "mismatch";
            text_line(&chunk, "ACCU64/1 SPACT %u %s %06" PRIx32 " %" PRIu32 " %u %u %u\n",
                      id, status, active->source, active->length,
                      active->busy, active->qualifying, active->matching);
            text_line(&chunk, "ACCU64/1 SPACTDRAM %u %06" PRIx32 " %06" PRIx32
                      " %u %u %u %" PRIu32 "\n",
                      id, active->prior_dram, active->rsp_staged_dram, active->base_reads,
                      active->progress_reads, active->page_reads, active->readback_count);
            for (unsigned j = 0; j < RSP_ACTIVE_SAMPLES; ++j) {
                const struct rsp_active_sample *s = &active->samples[j];
                if (s->busy_before == 1 && s->busy_after == 1)
                    text_line(&chunk, "ACCU64/1 SPACTROW %u %u %06" PRIx32 " %04" PRIx32 " %06" PRIx32 "\n",
                              id, j, s->dram_before, s->mem, s->dram_after);
            }
        }
        volatile const struct dcache_index_trace *index = accu_dcache_index_trace(id);
        if (index) {
            text_line(&chunk, "ACCU64/1 DCIDX %u %" PRIu32 " %" PRIu32 " %" PRIu32 " %" PRIu32
                      " %+" PRId32 "\n", id, index->dirty, index->minimum, index->maximum,
                      index->median2, index->offset2);
            for (unsigned j = 0; j < DCACHE_INDEX_REPEATS; ++j) {
                volatile const struct dcache_index_sample *row = &index->samples[j];
                text_line(&chunk, "ACCU64/1 DCIDXROW %u %u %" PRIu32 " %" PRIu32 " %" PRIu32
                          " %" PRIu32 " %" PRIu32 "\n", id, j, row->count, row->cached_before,
                          row->backing_before, row->backing_after, row->stale_after);
                for (unsigned phase = 0; phase < 2; ++phase) {
                    volatile const struct dcache_index_devices *d = phase ? &row->after : &row->before;
                    text_line(&chunk, "ACCU64/1 DCIDXDEV %u %u %u %08" PRIx32 " %08" PRIx32
                              " %08" PRIx32 " %08" PRIx32 " %08" PRIx32 " %08" PRIx32
                              " %08" PRIx32 " %08" PRIx32 " %08" PRIx32 " %08" PRIx32
                              " %08" PRIx32 " %08" PRIx32 " %08" PRIx32 " %08" PRIx32 "\n",
                              id, j, phase, d->sp, d->dpc, d->start, d->end, d->current, d->clock,
                              d->buffer_busy, d->pipe_busy, d->ai, d->ai_length, d->mi,
                              d->pi, d->si, d->vi);
                }
            }
        }
        const struct cpu_rsp_trace *overlap = accu_cpu_rsp_trace(id);
        if (overlap) {
            for (unsigned arm = 0; arm < CPU_RSP_ARMS; ++arm) {
                text_line(&chunk, "ACCU64/1 CPUSP %u %u %+" PRId32 "\n",
                          id, arm, overlap->median_delta2[arm]);
                for (unsigned repeat = 0; repeat < CPU_RSP_REPEATS; ++repeat) {
                    const struct cpu_rsp_sample *s = &overlap->samples[repeat][arm];
                    int32_t delta = (int32_t)(s->count - overlap->samples[repeat][CPU_RSP_IDLE].count);
                    text_line(&chunk, "ACCU64/1 CPUSPROW %u %u %u %" PRIu32 " %+" PRId32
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
            text_line(&chunk, "ACCU64/1 CPUBEAM %u %u %06" PRIx32 "\n", id, beam->line, beam->source);
            for (unsigned j = 0; j < beam->count; ++j) {
                const struct cpu_rsp_beam_sample *s = &beam->samples[j];
                text_line(&chunk, "ACCU64/1 CPUBEAMROW %u %u %" PRIu32 " %" PRIu32
                          " %08" PRIx32 " %+" PRId32 " %04" PRIx32 " %06" PRIx32 " %03" PRIx32 "\n",
                          id, j, s->elapsed, s->loads, s->checksum, s->bytes,
                          s->final_mem, s->final_dram, s->failed);
                for (unsigned edge = 0; edge < 2; ++edge) {
                    const struct cpu_rsp_beam_edge *e = edge ? &s->after : &s->before;
                    text_line(&chunk, "ACCU64/1 CPUBEAMEDGE %u %u %u %" PRIu32 " %" PRIu32
                              " %08" PRIx32 " %04" PRIx32 " %06" PRIx32 "\n",
                              id, j, edge, e->count, e->vi, e->status, e->mem, e->dram);
                }
            }
        }
        accu_watch_emit(id, &chunk, text_line);
        accu_badvaddr_emit(id, &chunk, text_line);
        accu_eret_emit(id, &chunk, text_line);
        if (id == IFETCH_DEMAND_ID)
            accu_ifetch_demand_emit(&chunk, text_line);
        accu_cop1_convert_emit(id, &chunk, text_line);
        accu_cpu_copy64_emit(id, &chunk, text_line);
        accu_rdp_vi_emit(id, &chunk, text_line);
        accu_rdp_startup_emit(id, &chunk, text_line);
        if (id == VI_ROLLOVER_WITNESS)
            accu_vi_rollover_emit(&chunk, text_line);
        if (r->kind != ACCU_PENDING && id == AI_SETUP_ID)
            accu_ai_setup_diagnostic_emit(&chunk, text_line);
        if (r->kind != ACCU_PENDING && id == AI_BOOT_SETUP_ID)
            accu_ai_boot_setup_emit(&chunk, text_line);
        if (id == AI_CONTINUITY_ID)
            accu_ai_continuity_emit(&chunk, text_line);
        if (r->kind != ACCU_PENDING || (id != RDP_FETCH_DMA_ID && id != RDP_LATE_SP_ID &&
                                        id != RDP_TERMINAL_OWNER_ID))
            accu_rdp_wrap_emit(id, &chunk, text_line);
        accu_rdp_copy_emit(id, &chunk, text_line);
        if (r->kind != ACCU_PENDING || id != CPU_WALK_ID)
            accu_reuse_emit(id, &chunk, text_line);
        accu_cop1_pack_emit(id, &chunk, text_line);
        accu_cop1_edges_emit(id, &chunk, text_line);
        accu_overlap_emit(id, &chunk, text_line);
        if (id == RSP_DMEM_ROLLOVER_ID)
            accu_dmem_rollover_emit(&chunk, text_line);
        if (id == SP_IMEM_SHORT_WRITE_ID || id == SP_IMEM_REFRESH_ID)
            accu_imem_short_write_emit(id, &chunk, text_line);
        accu_rsp_detail_emit(id, &chunk, text_line);
        accu_sp_io_emit(id, &chunk, text_line);
        accu_dmem_bw_emit(id, &chunk, text_line);
        const struct rsp_irq_trace *irq = accu_rsp_irq_trace(id);
        if (irq) {
            text_line(&chunk, "ACCU64/1 SPIRQ %u %" PRIu32 " %" PRIu32 "\n",
                      id, irq->first_seen, irq->ack_delay);
            for (unsigned j = 0; j < RSP_IRQ_SAMPLES; ++j) {
                const struct rsp_irq_sample *s = &irq->samples[j];
                text_line(&chunk, "ACCU64/1 SPIRQROW %u %u %" PRIu32 " %" PRIu32 " %08" PRIx32 " %08" PRIx32 "\n",
                          id, j, s->count_before, s->count_after, s->mi, s->status);
            }
            if (id >= RSP_IRQ_NO_DP) {
                const struct rsp_irq_sample *s = &irq->staged;
                text_line(&chunk, "ACCU64/1 SPIRQSTAGE %u %" PRIu32 " %" PRIu32 " %08" PRIx32 " %08" PRIx32 " %u\n",
                          id, s->count_before, s->count_after, s->mi, s->status, irq->delivered);
                for (unsigned j = 0; j < irq->delivered && j < RSP_IRQ_DELIVERY_MAX; ++j) {
                    const struct rsp_irq_delivery *event = &irq->delivery[j];
                    s = &event->post_ack;
                    text_line(&chunk, "ACCU64/1 SPIRQDELIVERY %u %u %02" PRIx32 " %" PRIu32 " %" PRIu32
                              " %08" PRIx32 " %08" PRIx32 "\n",
                              id, j, event->source, s->count_before, s->count_after, s->mi, s->status);
                }
            }
        }
        const struct rsp_progress_trace *trace = accu_rsp_progress_trace(id);
        if (!trace)
            continue;
        for (unsigned j = 0; j < trace->count; ++j) {
            const struct rsp_progress_sample *s = &trace->samples[j];
            text_line(&chunk, "ACCU64/1 SPDMA %u %u %06" PRIx32 " %" PRIu32 " %" PRIu32
                      " %08" PRIx32 " %06" PRIx32 " %04" PRIx32 " %06" PRIx32 " %08" PRIx32 "\n",
                      id, j, trace->source, s->count_before, s->count_after,
                      s->status_before, s->dram_before, s->mem, s->dram_after, s->status_after);
        }
        if (trace->have_marker)
            text_line(&chunk, "ACCU64/1 SPDMARK %u %08" PRIx32 " %08" PRIx32 " %08" PRIx32 "\n",
                      id, trace->marker_status_before, trace->marker, trace->marker_status_after);
    }
    text_line(&chunk, "ACCU64/1 END %" PRIu32 "\n", generation);
    flush_text(&chunk);
    progress("REPORT END", generation);
}

static void draw_packet_at(surface_t *screen, const uint8_t *packet, int top)
{
    uint32_t black = graphics_make_color(0, 0, 0, 255);
    uint32_t white = graphics_make_color(255, 255, 255, 255);
    graphics_draw_box(screen, GRID_X - 2, top - 2,
                      ACCU_GRID_COLUMNS * GRID_PITCH + 4, ACCU_GRID_ROWS * GRID_PITCH + 4, white);
    graphics_draw_box(screen, GRID_X, top,
                      ACCU_GRID_COLUMNS * GRID_PITCH, ACCU_GRID_ROWS * GRID_PITCH, black);
    for (unsigned bit = 0; bit < ACCU_PACKET_MAX * 8; ++bit) {
        if (packet[bit / 8] & (0x80u >> (bit % 8))) {
            int x = GRID_X + (bit % ACCU_GRID_COLUMNS) * GRID_PITCH;
            int y = top + (bit / ACCU_GRID_COLUMNS) * GRID_PITCH;
            graphics_draw_box(screen, x, y, GRID_PITCH, GRID_PITCH, white);
        }
    }
}

static void draw_packet(surface_t *screen, const uint8_t *packet)
{
    draw_packet_at(screen, packet, GRID_Y);
}

static const char *version_kind(void)
{
    return ACCU64_GIT_HASH[0] ? "Git" : "CRC";
}

static const char *version_id(void)
{
    if (ACCU64_GIT_HASH[0])
        return ACCU64_GIT_HASH;
    static char crc[9];
    if (!crc[0])
        snprintf(crc, sizeof crc, "%08" PRIX32, io_read(0x10000010));
    return crc;
}

static void version_label(char text[ACCU_BUILD_LABEL_BYTES + 1])
{
    snprintf(text, ACCU_BUILD_LABEL_BYTES + 1, "%s %s", version_kind(), version_id());
}

static void draw_datamatrix_packet(surface_t *screen, const uint8_t *packet, size_t length)
{
    _Static_assert(18 + 15 * ACCU_PAGE_SIZE <= ACCU_DM_CAPACITY,
                   "Result page exceeds Data Matrix capacity");
    uint8_t modules[ACCU_DM_SIZE * ACCU_DM_SIZE];
    bool encoded = accu_datamatrix(modules, packet, length);
    assert(encoded);
    if (!encoded)
        return;
    /* 192px symbol + 8px quiet zone on every side, centered below header. */
    uint32_t white = graphics_make_color(255, 255, 255, 255);
    uint32_t black = graphics_make_color(0, 0, 0, 255);
    graphics_draw_box(screen, 56, 24, 208, 208, white);
    for (int y = 0; y < ACCU_DM_SIZE; ++y)
        for (int x = 0; x < ACCU_DM_SIZE; ++x)
            if (modules[y * ACCU_DM_SIZE + x])
                graphics_draw_box(screen, 64 + x * 4, 32 + y * 4, 4, 4, black);
}

struct screen_style {
    uint32_t background, label, value, button, warning, disabled;
};

static struct screen_style screen_style(void)
{
    return (struct screen_style){
        .background = graphics_make_color(9, 20, 32, 255),
        .label = graphics_make_color(169, 196, 224, 255),
        .value = graphics_make_color(246, 250, 255, 255),
        .button = graphics_make_color(255, 217, 122, 255),
        .warning = graphics_make_color(255, 140, 118, 255),
        .disabled = graphics_make_color(156, 156, 156, 255),
    };
}

static void draw_text(surface_t *screen, const struct screen_style *style,
                      int x, int y, uint32_t color, const char *text)
{
    graphics_set_color(color, style->background);
    graphics_draw_text(screen, x, y, text);
}

static void cart_label(char *out, const uint8_t *bytes, unsigned length)
{
    unsigned i = 0;
    while (i < length && bytes[i]) {
        out[i] = bytes[i] >= 0x20 && bytes[i] <= 0x7e ? bytes[i] : '?';
        ++i;
    }
    while (i && out[i - 1] == ' ')
        --i;
    out[i] = '\0';
}

static void draw_button(surface_t *screen, const struct screen_style *style,
                        int x, int y, const char *button, const char *action)
{
    draw_text(screen, style, x, y, style->button, button);
    draw_text(screen, style, x + 8 * (strlen(button) + 1), y, style->label, action);
}

static unsigned trace_screen_count(void)
{
    return (trace_view.chunks + TRACE_GRIDS - 1) / TRACE_GRIDS;
}

static void draw_trace(surface_t *screen, const struct screen_style *style)
{
    char title[37];
    snprintf(title, sizeof title, "Trace %u %s  %u/%u", trace_view.id,
             trace_view.label, trace_view.screen + 1, trace_screen_count());
    draw_text(screen, style, 10, 4, style->value, title);
    const unsigned first = trace_view.screen * TRACE_GRIDS;
    for (unsigned slot = 0; slot < TRACE_GRIDS && first + slot < trace_view.chunks; ++slot) {
        uint8_t packet[ACCU_PACKET_MAX];
        accu_trace_packet(packet, trace_view.id, trace_view.data, trace_view.bytes, first + slot, trace_view.crc);
        draw_packet_at(screen, packet, GRID_Y - (TRACE_GRIDS - 1 - slot) * (ACCU_GRID_ROWS * GRID_PITCH + 4));
    }
    draw_button(screen, style, 10, 230, "A", trace_view.playing ? "Pause" : "Play");
    draw_button(screen, style, 84, 230, "B", "Back");
    draw_button(screen, style, 146, 230, "D-pad", "Page");
    if (trace_view.id == ACCU_REFILL_STREAM)
        draw_button(screen, style, 242, 230, "R", "Edge");
}

static bool export_is_grid(enum export_view view)
{
    return view == EXPORT_HUE || view == EXPORT_BINARY;
}

static unsigned export_end(unsigned start, enum export_view view)
{
    return start + (export_is_grid(view)
        ? accu_grid_fit(accu_export.page + start, accu_export.pages - start, view == EXPORT_HUE)
        : 1);
}

static unsigned export_start(unsigned page, enum export_view view)
{
    if (!export_is_grid(view))
        return page;
    unsigned start = 0;
    for (unsigned end; (end = export_end(start, view)) <= page;)
        start = end;
    return start;
}

static unsigned step_export(unsigned page, enum export_view view, bool forward)
{
    const unsigned start = export_start(page, view);
    if (forward) {
        const unsigned end = export_end(start, view);
        return end == accu_export.pages ? 0 : end;
    }
    return export_start(start ? start - 1 : accu_export.pages - 1, view);
}

static void draw_export(surface_t *screen, const struct screen_style *style,
                        enum export_view view, unsigned page, bool summary, bool autoplay)
{
    const bool hue = view == EXPORT_HUE;
    const char *name = hue ? "Hue" : view == EXPORT_BINARY ? "Mono" : "DM";
    const char *next = hue ? "Mono" : view == EXPORT_BINARY ? "DM" : "Text";
    char label[32];
    unsigned first = 0, end = 1;
    uint8_t summary_packet[1][ACCU_PACKET_MAX];
    const uint8_t (*packets)[ACCU_PACKET_MAX] = summary_packet;
    if (summary) {
        const struct accu_summary counts = accu_summarize(rows, row_count);
        char build_label[ACCU_BUILD_LABEL_BYTES + 1];
        version_label(build_label);
        accu_summary_packet(summary_packet[0], &counts, generation, build_label);
        snprintf(label, sizeof label, "%s summary", name);
    } else {
        first = export_start(page, view);
        end = export_end(first, view);
        packets = accu_export.page + first;
        if (end == first + 1)
            snprintf(label, sizeof label, "%s %u/%" PRIu32, name, first + 1, accu_export.pages);
        else
            snprintf(label, sizeof label, "%s %u-%u/%" PRIu32, name, first + 1, end, accu_export.pages);
        if (autoplay)
            draw_button(screen, style, 138, 8, "B", "Text");
        else
            draw_button(screen, style, 138, 8, "D-L/R", "Page");
    }
    draw_text(screen, style, 10, 8, style->label, label);
    draw_button(screen, style, 220, 8, "C-right", next);
    if (export_is_grid(view)) {
        accu_draw_grid(screen, packets, end - first, hue);
    } else {
        draw_datamatrix_packet(screen, packets[0], accu_grid_packet_size(packets[0]));
    }
}

static void draw_splash(surface_t *screen, unsigned seconds)
{
    const struct screen_style style = screen_style();
    char text[40];
    graphics_fill_screen(screen, style.background);
    draw_text(screen, &style, 16, 34, style.value, "Accu64");
    version_label(text);
    draw_text(screen, &style, 16, 50, style.label, text);
    snprintf(text, sizeof text, "%s starts in %u second%s.",
             test_sets[TEST_SET_DEFAULT], seconds, seconds == 1 ? "" : "s");
    draw_text(screen, &style, 16, 89, style.value, text);
    draw_text(screen, &style, 16, 108, style.warning, "Video and audio output will be");
    draw_text(screen, &style, 16, 120, style.warning, "disabled during testing.");
    draw_button(screen, &style, 16, 160, "START", "Run now");
    draw_button(screen, &style, 16, 180, "B", "Skip to main menu");
    display_show(screen);
}

static void draw_field(surface_t *screen, const struct screen_style *style,
                       int y, const char *label, const char *value)
{
    draw_text(screen, style, 10, y, style->label, label);
    draw_text(screen, style, 146, y, style->value, value);
}

static __attribute__((noinline)) void draw_numeric_field(surface_t *screen, const struct screen_style *style,
                                                         int y, const char *label, const char *format, int64_t value)
{
    char text[32];
    snprintf(text, sizeof text, format, value);
    draw_field(screen, style, y, label, text);
}

static uint32_t result_color(const struct screen_style *style, const struct accu_result *result)
{
    bool differs = result->kind == ACCU_DIFFERENT || result->kind == ACCU_FAULT ||
                   (result->kind == ACCU_TIMING && accu_outside(result));
    return differs ? style->warning : style->value;
}

static void draw_list_name(surface_t *screen, const struct screen_style *style,
                           int y, const char *name)
{
    size_t length = strlen(name);
    if (length <= LIST_NAME_COLUMNS) {
        draw_text(screen, style, 50, y, style->label, name);
        return;
    }

    /* Test variants usually differ near the end, so give the suffix most of the row. */
    const int prefix_columns = 2;
    const int suffix_columns = LIST_NAME_COLUMNS - prefix_columns - 1;
    const char *suffix = name + length - suffix_columns;

    char text[LIST_NAME_COLUMNS + 1];
    snprintf(text, sizeof text, "%.*s~%s", prefix_columns, name, suffix);
    draw_text(screen, style, 50, y, style->label, text);
}

static void draw_detail(surface_t *screen, const struct screen_style *style)
{
    const struct accu_row *row = &rows[selected];
    const struct accu_result *r = &row->result;
    const bool disabled = batch_disabled(row->test->id);
    const char *name = row->test->name;
    size_t length = strlen(name);
    int name_y = 39;
    if (length > DETAIL_NAME_COLUMNS)
        name_y -= length > 2 * DETAIL_NAME_COLUMNS ? 20 : 10;

    char text[48];
    snprintf(text, sizeof text, "%03u", row->test->id);
    draw_text(screen, style, 10, name_y, disabled ? style->disabled : style->value, text);
    for (int y = name_y; y <= 39; y += 10) {
        int columns = DETAIL_NAME_COLUMNS;
        if (length > DETAIL_NAME_COLUMNS && y < 39) {
            /* Prefer a dot when the remainder still fits below this line. */
            size_t remaining_columns = (39 - y) / 10 * DETAIL_NAME_COLUMNS;
            for (int split = columns; split > 0 && length <= remaining_columns + split; --split) {
                if (name[split - 1] == '.') {
                    columns = split;
                    break;
                }
            }
        }
        snprintf(text, sizeof text, "%.*s", columns, name);
        draw_text(screen, style, 42, y, style->label, text);
        if (length <= (size_t)columns)
            break;
        name += columns;
        length -= columns;
    }
    if (disabled) {
        draw_text(screen, style, 10, 56, style->disabled, "DISABLED");
        draw_field(screen, style, 73, "Batch exclusion", "Press A to run");
        return;
    }
    draw_text(screen, style, 10, 56, result_color(style, r), accu_kind_name(r->kind));
    if (r->kind == ACCU_SKIPPED && r->value == ACCU_SKIP_ON_DEMAND) {
        draw_field(screen, style, 73, "On-demand test", "Press A to run");
        return;
    }
    if (r->kind == ACCU_SKIPPED &&
        (r->value == ACCU_SKIP_FAST_MODE || r->value == ACCU_SKIP_BATCH_CONFIG ||
         r->value == ACCU_SKIP_RUNTIME_CONFIG)) {
        draw_field(screen, style, 73,
                   r->value == ACCU_SKIP_FAST_MODE ? "Fast suite" : "Batch exclusion", "Press A to run");
        return;
    }
    if (r->kind == ACCU_SKIPPED && r->value == ACCU_SKIP_EXPANSION) {
        draw_field(screen, style, 73, "Requires", "Expansion Pak");
        return;
    }
    if (r->kind == ACCU_SKIPPED && r->value == ACCU_SKIP_OVERLAY) {
        draw_field(screen, style, 73, "Load error", "Test overlay");
        return;
    }
    if (r->kind == ACCU_SKIPPED && r->value == ACCU_SKIP_OVERLAY_ABORT) {
        draw_field(screen, style, 73, "Batch stopped", "Overlay load error");
        return;
    }
    if (r->kind == ACCU_SKIPPED && r->value == ACCU_SKIP_BOOT_FIXTURE) {
        draw_field(screen, style, 73, "Unavailable", "Boot fixture");
        return;
    }
    if (r->kind == ACCU_SKIPPED && r->value == ACCU_SKIP_NO_EEPROM) {
        draw_field(screen, style, 73, "Unavailable", "Cartridge EEPROM");
        return;
    }
    if (r->kind == ACCU_SKIPPED && r->value == ACCU_SKIP_CART_HEADER) {
        draw_field(screen, style, 73, "Read error", "Cartridge ROM header");
        return;
    }
    if (r->kind == ACCU_OBSERVED && row->test->id == EEPROM_IDENTITY_ID) {
        draw_numeric_field(screen, style, 73, "8-byte blocks", "%" PRId64, r->value);
        return;
    }
    if (r->kind == ACCU_OBSERVED && row->test->id >= EEPROM_READ_TIMING_ID &&
        row->test->id <= EEPROM_QUICK_WRITE_ID) {
        draw_numeric_field(screen, style, 73, "CP0 Count", "%" PRId64, r->value);
        return;
    }
    if (r->kind == ACCU_OBSERVED && row->test->id >= ACCU_CART_TITLE_FIRST &&
        row->test->id <= ACCU_CART_REGION_ID) {
        const uint8_t bytes[] = {r->value >> 24, r->value >> 16, r->value >> 8, r->value};
        const bool region = row->test->id == ACCU_CART_REGION_ID;
        char label[sizeof bytes + 1];
        cart_label(label, region ? bytes + 3 : bytes, region ? 1 : sizeof bytes);
        draw_numeric_field(screen, style, 73, "Value", "%08" PRIx64, r->value);
        draw_field(screen, style, 89, "Text", label[0] ? label : "(blank)");
        return;
    }
    if (r->kind == ACCU_OBSERVED && row->test->id == ACCU_CART_REVISION_ID) {
        draw_numeric_field(screen, style, 73, "Revision", "%" PRId64, r->value);
        return;
    }
    if (r->kind == ACCU_TIMING) {
        draw_numeric_field(screen, style, 73, "Measured", "%" PRId64, (int32_t)r->value);
        draw_numeric_field(screen, style, 87, "Range minimum", "%" PRId64, (int32_t)r->lower);
        draw_numeric_field(screen, style, 101, "Range maximum", "%" PRId64, (int32_t)r->upper);
        draw_numeric_field(screen, style, 115, "From center", "%+" PRId64, accu_offset(r));
        draw_numeric_field(screen, style, 129, "Outside range", "%+" PRId64, accu_outside(r));
    } else if (r->kind == ACCU_FAULT || r->kind == ACCU_EXPECTED_FAULT) {
        draw_numeric_field(screen, style, 73, "Cause", "%08" PRIx64, r->value);
        draw_numeric_field(screen, style, 89, "EPC", "%08" PRIx64, r->lower);
        draw_numeric_field(screen, style, 105, "BadVAddr", "%08" PRIx64, r->upper);
    } else if (r->kind == ACCU_OBSERVED && (r->lower || r->upper)) {
        draw_numeric_field(screen, style, 73, "Measured lower", "%" PRId64, r->lower);
        draw_numeric_field(screen, style, 89, "Measured upper", "%" PRId64, r->upper);
    } else {
        draw_numeric_field(screen, style, 73, "Value", "%08" PRIx64, r->value);
        if (r->kind == ACCU_EQUAL || r->kind == ACCU_DIFFERENT)
            draw_numeric_field(screen, style, 89, "Expected", "%08" PRIx64, r->lower);
    }
}

static void draw_count(surface_t *screen, const struct screen_style *style,
                       int x, int y, unsigned n, bool warning, const char *label)
{
    char text[12];
    snprintf(text, sizeof text, "%4u", n);
    draw_text(screen, style, x, y, warning && n ? style->warning : style->value, text);
    draw_text(screen, style, x + 40, y, style->label, label);
}

/* Keep the summary's temporary rows out of the stack frame used by tests. */
static __attribute__((noinline)) void draw_summary(surface_t *screen, const struct screen_style *style)
{
    struct accu_summary summary = accu_summarize(rows, row_count);
    const uint16_t *counts = summary.counts;
    bool overlay_failed = false;
    if (summary.skips[ACCU_SKIP_UNEXPECTED]) {
        for (unsigned i = 0; i < row_count; ++i) {
            const struct accu_result *result = &rows[i].result;
            if (result->kind == ACCU_SKIPPED &&
                (result->value == ACCU_SKIP_OVERLAY || result->value == ACCU_SKIP_OVERLAY_ABORT)) {
                overlay_failed = true;
                break;
            }
        }
    }
    if (overlay_failed)
        draw_text(screen, style, 10, 42, style->warning, "Overlay load error");
    const struct {
        const char *label;
        struct {
            unsigned count;
            const char *label;
            bool warning;
        } left, right;
    } summary_rows[] = {
        {"Total", {summary.passed, "passed", false}, {summary.failed, "failed", true}},
        {"Exact", {counts[SUMMARY_MATCH], "match", false}, {counts[SUMMARY_DIFFERENT], "differ", true}},
        {"Timing", {counts[SUMMARY_TIMING_IN], "in range", false}, {counts[SUMMARY_TIMING_OUT], "outside", true}},
        {"Observed", {counts[SUMMARY_OBSERVED], "recorded", false}, {summary.missing_observations, "missing", true}},
        {"Faults", {counts[SUMMARY_EXPECTED], "expected", false}, {counts[SUMMARY_FAULT], "other", true}},
        {"Skipped", {summary.skips[ACCU_SKIP_EXPECTED], "default", false},
                    {summary.skips[ACCU_SKIP_CONFIGURED], "conf", true}},
        {NULL, {counts[SUMMARY_PENDING], "pending", true}, {summary.skips[ACCU_SKIP_UNEXPECTED], "error", true}},
    };
    for (unsigned i = 0; i < sizeof summary_rows / sizeof *summary_rows; ++i) {
        unsigned y = overlay_failed && i ? 39 + 16 * i : 29 + 18 * i;
        if (summary_rows[i].label)
            draw_text(screen, style, 10, y, style->label, summary_rows[i].label);
        draw_count(screen, style, 96, y, summary_rows[i].left.count, summary_rows[i].left.warning,
                   summary_rows[i].left.label);
        draw_count(screen, style, 210, y, summary_rows[i].right.count, summary_rows[i].right.warning,
                   summary_rows[i].right.label);
    }
    draw_button(screen, style, 10, 150, "A", "View breakdown");
    draw_button(screen, style, 178, 150, "START", fast_mode ? "Run fast" : "Run all");
    draw_button(screen, style, 10, 161, "C-right", "Export");
    draw_button(screen, style, 170, 161, "C-left", "Test sets");
    uint8_t packet[ACCU_PACKET_MAX] = {0};
    char build_label[ACCU_BUILD_LABEL_BYTES + 1];
    version_label(build_label);
    accu_summary_packet(packet, &summary, generation, build_label);
    draw_packet(screen, packet);
}

static void render(surface_t *screen)
{
    unsigned page = selected / ACCU_PAGE_SIZE;
    const struct screen_style style = screen_style();
    graphics_fill_screen(screen, style.background);
    if (trace_view.data) {
        draw_trace(screen, &style);
        return;
    }
    if (choosing_set) {
        draw_text(screen, &style, 10, 10, style.label, "Accu64   TEST SETS");
        for (unsigned i = 0; i < TEST_SET_COUNT; ++i) {
            const int y = 40 + 20 * i;
            if (selected_set == i)
                draw_text(screen, &style, 10, y, style.value, ">");
            draw_text(screen, &style, 26, y, style.value, test_sets[i]);
        }
        draw_button(screen, &style, 10, 145, "A", "Run");
        draw_button(screen, &style, 74, 145, "B", "Back");
        draw_button(screen, &style, 10, 156, "D-pad", "Select");
        return;
    }
    if (results_view != EXPORT_TEXT) {
        draw_export(screen, &style, results_view, page, show_summary, rotating);
        return;
    }
    char text[48];
    draw_text(screen, &style, 210, 10, style.label, show_summary && fast_mode ? "Fast" : "Batch");
    snprintf(text, sizeof text, "%" PRIu32, generation);
    draw_text(screen, &style, 258, 10, style.value, text);
    if (show_summary) {
        draw_text(screen, &style, 10, 10, style.label, "Accu64");
        version_label(text);
        draw_text(screen, &style, 82, 10, style.value, text);
        draw_summary(screen, &style);
        return;
    }
    draw_text(screen, &style, 10, 10, style.label, "Accu64   RESULTS");
    snprintf(text, sizeof text, "%u/%u", page + 1, page_count());
    draw_text(screen, &style, 146, 10, style.value, text);
    if (detail) {
        draw_detail(screen, &style);
    } else {
        for (unsigned i = 0; i < page_rows(page); ++i) {
            unsigned index = page * ACCU_PAGE_SIZE + i;
            const struct accu_row *row = &rows[index];
            const struct accu_result *r = &row->result;
            int y = 25 + 12 * i;
            snprintf(text, sizeof text, "%c%03u", index == selected ? '>' : ' ', row->test->id);
            draw_list_name(screen, &style, y, row->test->name);
            if (batch_disabled(row->test->id)) {
                draw_text(screen, &style, 10, y, style.disabled, text);
                draw_text(screen, &style, 218, y, style.disabled, "  DISABLED");
                continue;
            }
            draw_text(screen, &style, 10, y, style.value, text);
            char status[16];
            if (r->kind == ACCU_TIMING)
                snprintf(status, sizeof status, "%+" PRId64, accu_offset(r));
            else
                snprintf(status, sizeof status, "%s", accu_kind_name(r->kind));
            snprintf(text, sizeof text, "%10.10s", status);
            draw_text(screen, &style, 218, y, result_color(&style, r), text);
        }
    }
    const unsigned id = rows[selected].test->id;
    draw_button(screen, &style, 10, 145, "A",
                has_calibration_trace(id) ? "Trace" : "Run");
    draw_button(screen, &style, 74, 145, "Z", "Details");
    draw_button(screen, &style, 148, 145, "START", fast_mode ? "Run fast" : "Run all");
    if (id == ACCU_REFILL_STREAM)
        draw_button(screen, &style, 264, 145, "R", "Edge");
    else if (has_refresh_cadence_trace(id))
        draw_button(screen, &style, 264, 145, "R", "A/B");
    else if (has_last_trace(&rows[selected]))
        draw_button(screen, &style, 264, 145, "R", "Last");
    draw_button(screen, &style, 10, 156, "D-pad", "Move");
    draw_button(screen, &style, 108, 156, "B", "Auto-page");
    draw_button(screen, &style, 202, 156, "C-down",
                batch_disabled(rows[selected].test->id) ? "Include" : "Exclude");
    draw_button(screen, &style, 10, 167, "C-right", "Export");
    draw_button(screen, &style, 170, 167, "C-left", "Test sets");
    draw_packet(screen, accu_export.page[page]);
}

static void rerun(unsigned index)
{
    dispatch_range(index, index + 1, false, NULL);
    generation++;
    publish();
}

static void open_trace(unsigned id, const void *data, size_t bytes, const char *label)
{
    trace_view.data = NULL;
    if (!data || bytes < 4 || bytes > UINT16_MAX)
        return;
    trace_view.data = data;
    trace_view.label = label;
    trace_view.id = id;
    trace_view.bytes = bytes;
    trace_view.chunks = (bytes + ACCU_TRACE_CHUNK - 1) / ACCU_TRACE_CHUNK;
    trace_view.crc = accu_report_crc32(data, bytes);
    trace_view.generation = generation;
    trace_view.screen = 0;
    trace_view.playing = false;
    trace_view.automatic = false;
}

static void show_calibration_trace(unsigned index, bool edge)
{
    const unsigned id = rows[index].test->id;
    trace_view.data = NULL;
    if (!has_calibration_trace(id))
        return;
    size_t bytes = 0;
    const void *data = accu_probe_data(id, &bytes);
    if (!data)
        data = capture_calibration_text(&rows[index], edge, &bytes);
    open_trace(id, data, bytes, edge ? "edge" : "");
}

static __attribute__((noinline)) void run_refresh_cadence_trace(unsigned index)
{
    static const unsigned totals[] = {
        REFRESH_NTSC_TOTAL, REFRESH_PAL_NTSC_PERIOD_TOTAL,
        REFRESH_PAL_NTSC_PERIOD_TOTAL, REFRESH_NTSC_TOTAL,
    };
    const unsigned visits = sizeof totals / sizeof totals[0];
    struct accu_row *const row = &rows[index];
    const struct accu_result saved = row->result;
    const unsigned id = row->test->id;
    const trace_emitter emit = calibration_text(id);
    struct optical_text_chunk trace = {.data = (char *)ACCU_SCRATCH(refresh_cadence_text)};
    struct text_chunk *const chunk = &trace.chunk;

    optical_text_line(chunk, "ACCU64/1 TRACE 1 %u %u OBSERVED %08x 00000000 00000000 0\n",
                      id, (unsigned)get_tv_type(), visits);
    for (unsigned visit = 0; visit < visits; ++visit) {
        accu_refresh_cadence_select(totals[visit]);
        dispatch_range(index, index + 1, false, NULL);
        const struct accu_result *const r = &row->result;
        accu_refresh_cadence_emit(id, visit, chunk, optical_text_line);
        optical_text_line(chunk, "ACCU64/1 CADENCERESULT %u %u %s %08" PRIx32 " %08" PRIx32 " %08" PRIx32 "\n",
                          id, visit, accu_kind_name(r->kind),
                          (uint32_t)r->value, (uint32_t)r->lower, (uint32_t)r->upper);
        if (r->kind != ACCU_SKIPPED && r->kind != ACCU_PENDING)
            emit(id, chunk, optical_text_line);
    }
    accu_refresh_cadence_select(0);
    row->result = saved;
    open_trace(id, trace.data, finish_optical_text(&trace), "A/B");
}

static void rerun_with_trace(unsigned index, bool edge)
{
    const unsigned id = rows[index].test->id;
    if (edge)
        accu_memory_map_select(id, ACCU_REFILL_REFRESH_SCOPE);
    rerun(index);
    if (edge)
        accu_memory_map_select(id, 0);
    show_calibration_trace(index, edge);
}

static unsigned find_test(uint32_t id)
{
    for (unsigned i = 0; i < row_count; ++i) {
        if (rows[i].test->id == id)
            return i;
    }
    return row_count;
}

static __attribute__((noinline)) void advance_suite_trace(void)
{
    static const unsigned ids[] = {
        RDP_VI_PRODUCER, RDP_FETCH_DMA_ID,
        REUSE_FIRST, REUSE_FIRST + 1, REUSE_FIRST + 2, REUSE_FIRST + 3,
        REUSE_FIRST + 4, REUSE_FIRST + 5, REUSE_FIRST + 6, REUSE_LAST,
        RSP_DMA_512_ID,
    };
    trace_view.data = NULL;
    while (suite_trace_next < sizeof ids / sizeof ids[0]) {
        const unsigned id = ids[suite_trace_next++];
        const unsigned index = find_test(id);
        if (index == row_count || rows[index].result.kind == ACCU_SKIPPED)
            continue;
        if (has_refresh_cadence_trace(id))
            run_refresh_cadence_trace(index);
        else if (has_last_trace(&rows[index]))
            show_calibration_trace(index, false);
        if (trace_view.data) {
            selected = index;
            trace_view.playing = true;
            trace_view.automatic = true;
            return;
        }
    }
    selected = 0;
    results_view = EXPORT_TEXT;
}

static bool configure_skips(const char *digits)
{
    uint16_t ids[USB_COMMAND_BYTES / 2];
    unsigned count = 0;
    while (*digits) {
        if (*digits == ' ') {
            ++digits;
            continue;
        }
        if (*digits < '0' || *digits > '9')
            return false;
        char *end;
        unsigned long id = strtoul(digits, &end, 10);
        if (id > UINT16_MAX || (*end && *end != ' ') || find_test(id) == row_count)
            return false;
        unsigned i = 0;
        while (i < count && ids[i] != id)
            ++i;
        if (i == count)
            ids[count++] = id;
        digits = end;
    }
    memcpy(batch_skip_ids, ids, count * sizeof *ids);
    batch_skip_count = count;
    build_skip_count = 0;
    return true;
}

static bool configure(char *setting)
{
    if (!*setting)
        return true;
    char *value = strchr(setting, ' ');
    if (value)
        *value++ = 0;
    if (!strcmp(setting, "SKIP"))
        return configure_skips(value ? value : "");
    if (!value || value[0] < '0' || value[0] > '2' || value[1])
        return false;

    const unsigned mode = value[0] - '0';
    const enum rdp_fetch_mode previous_fetch_mode = accu_rdp_fetch_mode;
    if (!strcmp(setting, "RDP_LATE_SP")) {
        if (accu_rdp_fetch_mode == (enum rdp_fetch_mode)mode)
            return true;
        accu_rdp_fetch_mode = mode;
    } else {
        if (mode > 1)
            return false;
        bool *enabled;
        if (!strcmp(setting, "AI_SETUP"))
            enabled = &ai_setup_diagnostic;
        else if (!strcmp(setting, "CPU_TRAVERSAL"))
            enabled = &cpu_traversal;
        else if (!strcmp(setting, "RDP_TERMINAL_OWNER"))
            enabled = &rdp_terminal_owner;
        else
            return false;
        if (*enabled == (bool)mode)
            return true;
        *enabled = mode;
    }

    const unsigned selected_id = rows[selected].test->id;
    register_tests();
    selected = find_test(selected_id);
    if (selected == row_count) {
        selected = 0;
        detail = false;
    }
    if (previous_fetch_mode != RDP_FETCH_DEFAULT && accu_rdp_fetch_mode != RDP_FETCH_DEFAULT &&
        previous_fetch_mode != accu_rdp_fetch_mode)
        rows[find_test(RDP_LATE_SP_ID)].result = (struct accu_result){0};
    ++generation;
    publish_pages();
    return true;
}

static void report_config(void)
{
    struct text_chunk chunk = {0};
    text_line(&chunk, "ACCU64/1 CONFIG AI_SETUP %u\n", (unsigned)ai_setup_diagnostic);
    text_line(&chunk, "ACCU64/1 CONFIG CPU_TRAVERSAL %u\n", (unsigned)cpu_traversal);
    text_line(&chunk, "ACCU64/1 CONFIG RDP_LATE_SP %u\n", (unsigned)accu_rdp_fetch_mode);
    text_line(&chunk, "ACCU64/1 CONFIG RDP_TERMINAL_OWNER %u\n", (unsigned)rdp_terminal_owner);
    text_line(&chunk, "ACCU64/1 CONFIG SKIP");
    for (unsigned i = 0; i < batch_skip_count; ++i)
        text_line(&chunk, " %u", (unsigned)batch_skip_ids[i]);
    text_line(&chunk, "\n");
    flush_text(&chunk);
}

static void shuffle_order(uint16_t *order, unsigned count, uint32_t *seed)
{
    for (unsigned remaining = count; remaining > 1; --remaining) {
        *seed = *seed * UINT32_C(1664525) + UINT32_C(1013904223);
        unsigned last = remaining - 1;
        unsigned other = (*seed >> 8) % remaining;
        uint16_t temp = order[last];
        order[last] = order[other];
        order[other] = temp;
    }
}

static void shuffle_tests(uint32_t seed, bool by_overlay)
{
    /* Group zero contains the resident tests. */
    uint16_t groups[ACCU_OVERLAY_GROUPS + 1];
    const unsigned group_count = by_overlay ? ACCU_OVERLAY_GROUPS + 1 : 1;
    for (unsigned i = 0; i < group_count; ++i)
        groups[i] = i;
    shuffle_order(groups, group_count, &seed);

    unsigned count = 0;
    for (unsigned i = 0; i < group_count; ++i) {
        const unsigned group = groups[i];
        const unsigned first = count;
        for (unsigned j = 0; j < row_count; ++j)
            if (!by_overlay || rows[j].test->overlay == group)
                shuffled_order[count++] = j;
        shuffle_order(shuffled_order + first, count - first, &seed);
    }
    assert(count == row_count);
}

static __attribute__((noinline)) void usb_screenshot(void)
{
    screenshot_pending = false;
    const surface_t *screen = presented_screen;
    if (!screen || surface_get_format(screen) != FMT_RGBA16 ||
            screen->stride != screen->width * sizeof(uint16_t)) {
        static const char error[] = "ACCU64/1 ERROR no packed RGBA16 framebuffer\n";
        usb_write(DATATYPE_TEXT, error, sizeof error - 1);
        return;
    }

    /* Standard USB screenshot metadata: datatype, bytes per pixel, width, height. */
    const uint32_t header[] = {DATATYPE_SCREENSHOT, sizeof(uint16_t), screen->width, screen->height};
    usb_write(DATATYPE_HEADER, header, sizeof header);
    if (!usb_timedout())
        usb_write(DATATYPE_SCREENSHOT, screen->buffer, screen->stride * screen->height);
}

static bool terminate_usb_command(char *command, unsigned length)
{
    command[length] = 0;
    while (length && strchr("\r\n \t", command[length - 1]))
        command[--length] = 0;
    return length && !memchr(command, 0, length);
}

static bool progress_command(const char *command)
{
    const bool enabled = !strcmp(command, "PROGRESS ON");
    if (!enabled && strcmp(command, "PROGRESS OFF"))
        return false;
    usb_progress = enabled;
    static const char on[] = "ACCU64/1 PROGRESS ON\n";
    static const char off[] = "ACCU64/1 PROGRESS OFF\n";
    usb_write(DATATYPE_TEXT, usb_progress ? on : off, usb_progress ? sizeof on - 1 : sizeof off - 1);
    return true;
}

static bool startup_progress_command(unsigned long header)
{
    char command[24];
    unsigned length = USBHEADER_GETSIZE(header);
    if (USBHEADER_GETTYPE(header) != DATATYPE_TEXT || length < sizeof "PROGRESS ON" - 1 ||
            length >= sizeof command)
        return false;
    usb_read(command, length);
    if (!terminate_usb_command(command, length) || !progress_command(command)) {
        /* Let the menu handle other commands after leaving the countdown. */
        usb_rewind(length);
        return false;
    }
    usb_purge();
    return true;
}

static bool usb_command(void)
{
    if (!usb_available || screenshot_pending)
        return false;
    unsigned long header = usb_poll();
    if (!header)
        return false;
    unsigned length = USBHEADER_GETSIZE(header);
    char short_command[48];
    /* Keep room for long exclusion lists without growing the stack frame
     * shared by the menu and the timing fixtures. */
    static char long_command[USB_COMMAND_BYTES];
    if (USBHEADER_GETTYPE(header) != DATATYPE_TEXT || !length || length >= sizeof long_command) {
        usb_purge();
        return false;
    }
    char *command = length < sizeof short_command ? short_command : long_command;
    usb_read(command, length);
    usb_purge();
    if (!terminate_usb_command(command, length) || progress_command(command))
        return false;

    if (!strcmp(command, "CONFIG") || !strncmp(command, "CONFIG ", 7)) {
        char *setting = command + (command[6] ? 7 : 6);
        if (!configure(setting)) {
            static const char error[] = "ACCU64/1 ERROR invalid CONFIG setting or test ID\n";
            usb_write(DATATYPE_TEXT, error, sizeof error - 1);
            return false;
        }
        report_config();
        return true;
    } else if (!strcmp(command, "LIST")) {
        struct text_chunk chunk = {0};
        for (unsigned i = 0; i < row_count; ++i) {
            text_line(&chunk, "ACCU64/1 TEST %u %.80s\n", rows[i].test->id, rows[i].test->name);
            if (rows[i].test->on_demand)
                text_line(&chunk, "ACCU64/1 ONDEMAND %u\n", rows[i].test->id);
        }
        flush_text(&chunk);
    } else if (!strcmp(command, "ALL") || !strcmp(command, "FAST")) {
        fast_mode = command[0] == 'F';
        run_all(NULL);
        generation++;
        publish();
        return true;
    } else if (!strncmp(command, "SHUFFLE ", 8)) {
        const char *digits = command + 8;
        static const char overlays[] = "OVERLAYS ";
        const bool by_overlay = !strncmp(digits, overlays, sizeof overlays - 1);
        if (by_overlay)
            digits += sizeof overlays - 1;
        uint32_t seed = 0;
        if (!*digits)
            return false;
        for (; *digits; ++digits) {
            unsigned digit = (unsigned)(*digits - '0');
            if (digit > 9 || seed > (UINT32_MAX - digit) / 10)
                return false;
            seed = seed * 10 + digit;
        }
        fast_mode = false;
        shuffle_tests(seed, by_overlay);
        run_all(shuffled_order);
        generation++;
        publish();
        return true;
    } else if (!strcmp(command, "REPORT")) {
        publish();
    } else if (!strcmp(command, "SCREENSHOT")) {
        screenshot_pending = true;
    } else if (!strncmp(command, "RAW ", 4)) {
        const char *digits = command + 4;
        if (*digits >= '0' && *digits <= '9') {
            char *end;
            const unsigned long id = strtoul(digits, &end, 10);
            if (!*end && id <= UINT16_MAX && accu_probe_write((unsigned)id))
                return false;
        }
        static const char error[] = "ACCU64/1 ERROR no raw capture for ID\n";
        usb_write(DATATYPE_TEXT, error, sizeof error - 1);
    } else if (!strncmp(command, "RUN ", 4) || !strncmp(command, "SHOW ", 5)) {
        bool run = command[0] == 'R';
        const char *digits = command + (run ? 4 : 5);
        unsigned id = 0;
        if (*digits < '0' || *digits > '9')
            return false;
        for (; *digits >= '0' && *digits <= '9' && id <= UINT16_MAX; ++digits)
            id = id * 10 + (unsigned)(*digits - '0');
        unsigned index = !*digits || (run && *digits == ' ') ? find_test(id) : row_count;
        if (index < row_count) {
            enum cache_short_profile cache_profile = CACHE_SHORT_DEFAULT;
            if (run && id == CACHE_VICTIM_SHORT) {
                if (!strcmp(digits, " regions"))
                    cache_profile = CACHE_SHORT_REGIONS;
                else if (!strcmp(digits, " retouch"))
                    cache_profile = CACHE_SHORT_RETOUCH;
            }
            const bool rdp_textured_z_modes = run && id == ACCU_RDP_SECOND_YIELD_TEXTURED && !strcmp(digits, " z-mode");
            const bool mapped_sp_parcels = run && id == ACCU_RDP_MAPPED_SP_PHASE && !strcmp(digits, " parcels");
            enum pending_wrap_profile wrap_profile = PENDING_WRAP_DEFAULT;
            if (run && id == ACCU_RDP_PENDING_WRAP) {
                if (!strcmp(digits, " conflict"))
                    wrap_profile = PENDING_WRAP_COLLIDE;
                else if (!strcmp(digits, " disjoint"))
                    wrap_profile = PENDING_WRAP_DISJOINT;
            }
            const bool frozen_latches = run && id == RDP_FROZEN_QUEUE_ID && !strcmp(digits, " latches");
            const bool index_paired = run && id == ACCU_DCACHE_INDEX_ORDER_WRITEBACK && !strcmp(digits, " paired");
            const bool index_rsp = run && id == ACCU_DCACHE_INDEX_ORDER_WRITEBACK && !strcmp(digits, " rsp");
            unsigned zero_profile = ACCU_ZERO_DEFAULT;
            if (run && id == ACCU_DCACHE_ZERO_FIRST_STORE) {
                if (!strcmp(digits, " scale"))
                    zero_profile = ACCU_ZERO_SCALE;
                else if (!strcmp(digits, " ring"))
                    zero_profile = ACCU_ZERO_RING;
            }
            enum pi_serial_profile pi_profile = PI_SERIAL_DEFAULT;
            if (run && id == ACCU_PI_SERIAL) {
                if (!strcmp(digits, " phase") || !strcmp(digits, " 000000c0") || !strcmp(digits, " 0x000000c0"))
                    pi_profile = PI_SERIAL_PHASE;
                else if (!strcmp(digits, " audio"))
                    pi_profile = PI_SERIAL_AUDIO;
                else if (!strcmp(digits, " cause"))
                    pi_profile = PI_SERIAL_CAUSE;
            }
            if (*digits && cache_profile == CACHE_SHORT_DEFAULT && !frozen_latches && !rdp_textured_z_modes &&
                    !index_paired && !index_rsp && !mapped_sp_parcels && zero_profile == ACCU_ZERO_DEFAULT &&
                    pi_profile == PI_SERIAL_DEFAULT && wrap_profile == PENDING_WRAP_DEFAULT) {
                const char *address = digits + 1;
                if (!strncmp(address, "0x", 2))
                    address += 2;
                uint32_t target = strspn(address, "0123456789abcdefABCDEF") == 8 && !address[8]
                    ? strtoul(address, NULL, 16) : 0;
                bool valid = target && (id == ACCU_RDP_LOAD_PIPE_STATUS
                    ? accu_load_pipe_select_plan(target) : accu_memory_map_select(id, target));
                if (!valid) {
                    static const char error[] = "ACCU64/1 ERROR invalid RUN parameter\n";
                    usb_write(DATATYPE_TEXT, error, sizeof error - 1);
                    return false;
                }
            }
            selected = index;
            choosing_set = false;
            detail = true;
            rotating = false;
            show_summary = false;
            results_view = EXPORT_TEXT;
            if (run) {
                accu_cache_short_profile = cache_profile;
                accu_frozen_queue_latches = frozen_latches;
                accu_index_writeback_paired = index_paired;
                accu_index_writeback_rsp = index_rsp;
                accu_dcache_zero_profile = zero_profile;
                accu_pi_serial_profile = pi_profile;
                accu_rdp_textured_z_modes = rdp_textured_z_modes;
                accu_mapped_sp_parcels = mapped_sp_parcels;
                accu_pending_wrap_profile = wrap_profile;
                rerun(index);
                accu_pending_wrap_profile = PENDING_WRAP_DEFAULT;
                accu_rdp_textured_z_modes = false;
                accu_mapped_sp_parcels = false;
                accu_pi_serial_profile = PI_SERIAL_DEFAULT;
                accu_dcache_zero_profile = ACCU_ZERO_DEFAULT;
                accu_index_writeback_paired = false;
                accu_index_writeback_rsp = false;
                accu_frozen_queue_latches = false;
                accu_cache_short_profile = CACHE_SHORT_DEFAULT;
                accu_memory_map_select(id, 0);
                if (id == ACCU_RDP_LOAD_PIPE_STATUS)
                    accu_load_pipe_select_plan(0);
            }
            return true;
        }
        static const char error[] = "ACCU64/1 ERROR unknown test\n";
        usb_write(DATATYPE_TEXT, error, sizeof error - 1);
    } else {
        static const char error[] = "ACCU64/1 ERROR expected CONFIG, PROGRESS ON or OFF, LIST, REPORT, SCREENSHOT, ALL, FAST, SHUFFLE [OVERLAYS] seed, SHOW id, RAW id or RUN id [hex parameter]\n";
        usb_write(DATATYPE_TEXT, error, sizeof error - 1);
    }
    return false;
}

static bool startup_countdown(void)
{
    unsigned drawn = 0;
    const uint32_t start = TICKS_READ();
    struct text_chunk chunk = {0};
    text_line(&chunk, "ACCU64/1 STARTUP Accu64 %s %s\n", version_kind(), version_id());
    flush_text(&chunk);

    for (;;) {
        unsigned long header = usb_available ? usb_poll() : 0;
        if (header && !startup_progress_command(header))
            return false;
        joypad_poll();
        joypad_buttons_t buttons = joypad_get_buttons_pressed(JOYPAD_PORT_1);
        if (buttons.b)
            return false;
        unsigned elapsed = (uint32_t)(TICKS_READ() - start) / TICKS_FROM_MS(1000);
        if (buttons.start || elapsed >= STARTUP_SECONDS)
            return true;
        unsigned seconds = STARTUP_SECONDS - elapsed;
        if (seconds != drawn) {
            surface_t *screen = display_try_get();
            if (screen) {
                draw_splash(screen, seconds);
                drawn = seconds;
            }
        }
        wait_ms(12);
    }
}

static __attribute__((noinline)) bool startup(void)
{
    enum { CONTROL = 0, CURRENT = 4, VI_REGS = 14 };
    volatile uint32_t *const vi = (void *)0xa4400000;
    volatile uint32_t *const mi_mask = (void *)0xa430000c;
    volatile const uint32_t *const pi_status = (void *)0xa4600010u;
    uint32_t inherited_vi[VI_REGS];
    for (unsigned i = 0; i < VI_REGS; ++i)
        inherited_vi[i] = vi[i];
    bool inherited_vi_mask = (*mi_mask & 8u) != 0;
    const bool inherited_pi_pending = (*pi_status & 8u) != 0;

    usb_available = usb_initialize();
    accu_boot_flashcart = (unsigned char)usb_getcart();
    isviewer_available = debug_init_emulog();
    init_display();
    joypad_init();
    pads_running = true;
    if (!startup_countdown())
        return false;

    progress("STARTUP PREPARE", generation + 1);
    /* Mask the SDK callback and finish the visible field before changing
     * the scanout window. Drain fetches before restoring the inherited VI. */
    joypad_close();
    pads_running = false;
    const uint32_t display_control = vi[CONTROL];
    *mi_mask = 0x40;
    accu_vi_stop_scanout();
    (void)accu_vi_start_scanout(display_control, 0, 0x03ff0000);
    display_close();
    accu_vi_stop_scanout();
    for (unsigned i = 1; i < VI_REGS; ++i)
        if (i != CURRENT)
            vi[i] = inherited_vi[i];
    vi[CONTROL] = inherited_vi[CONTROL];
    *mi_mask = inherited_vi_mask ? 0x80 : 0x40;
    dma_barrier();
    /* The startup message uses PI DMA. Leave the cold batch's raw MI.PI
     * in its inherited state when the transport has finished. */
    if (!inherited_pi_pending)
        clear_idle_pi_interrupt();
    return true;
}

#define COLD_SCOPE __attribute__((noipa, section(".accu64_cold_scope.text")))

struct scope_mailbox {
    uint32_t ready, version, status, id, parameter, bytes, crc, raw_magic;
    uint32_t kind, value, lower, upper, address, reserved[3];
};
_Static_assert(sizeof(struct scope_mailbox) == ACCU_SCOPE_MAILBOX_BYTES, "Cold scope mailbox layout");

static COLD_SCOPE _Noreturn void cold_scope(unsigned id, uint32_t parameter, uint32_t version)
{
    uint8_t *const payload = ACCU_SCRATCH(probe_packet);
    volatile struct scope_mailbox *const mailbox = UncachedAddr(payload - ACCU_SCOPE_MAILBOX_BYTES);
    mailbox->ready = 0;
    dma_barrier();

    if (version == ACCU_SCOPE_CONFIG_VERSION && id == AI_BOOT_SETUP_ID &&
        (parameter == ACCU_AI_IDLE_SCOPE || parameter == ACCU_AI_DIVIDER_SCOPE)) {
        ai_setup_diagnostic = true;
        register_tests();
    }
    const unsigned index = find_test(id);
    struct accu_result result = {0};
    size_t bytes = 0;
    unsigned status = 0;
    const bool pi_phase = id == ACCU_PI_SERIAL && parameter == 0xc0;
    if (version != ACCU_SCOPE_CONFIG_VERSION)
        status = 5;
    else if (index >= row_count)
        status = 1;
    else if (parameter && !pi_phase && !(id == ACCU_RDP_LOAD_PIPE_STATUS
                  ? accu_load_pipe_select_plan(parameter) : accu_memory_map_select(id, parameter)))
        status = 2;
    else {
        if (pi_phase)
            accu_pi_serial_profile = PI_SERIAL_PHASE;
        run_range(index, index + 1, false, NULL);
        result = rows[index].result;
        const void *const raw = accu_probe_data(id, &bytes);
        if (!raw || bytes < 4)
            status = 3;
        else if (bytes > ACCU_probe_packet_BYTES)
            status = 4;
        else if ((uintptr_t)raw >= 0xa0000000u && (uintptr_t)raw < 0xc0000000u) {
            /* Keep both aliases identical for memmove's overlap check. */
            data_cache_hit_invalidate(payload, (bytes + 15u) & ~15u);
            memmove(UncachedAddr(payload), raw, bytes);
        } else {
            memmove(payload, raw, bytes);
            data_cache_hit_writeback(payload, bytes);
        }
    }
    if (status)
        bytes = 0;
    const uint8_t *const backing = UncachedAddr(payload);
    const uint32_t magic = bytes ? ((uint32_t)backing[0] << 24) | ((uint32_t)backing[1] << 16) |
                                   ((uint32_t)backing[2] << 8) | backing[3] : 0;
    *mailbox = (struct scope_mailbox){
        .version = ACCU_SCOPE_MAILBOX_VERSION, .status = status, .id = id, .parameter = parameter,
        .bytes = bytes, .crc = accu_report_crc32(backing, bytes), .raw_magic = magic,
        .kind = result.kind, .value = result.value, .lower = result.lower, .upper = result.upper,
        .address = (uintptr_t)payload & 0x1fffffffu,
    };
    dma_barrier();
    mailbox->ready = ACCU_SCOPE_MAILBOX_MAGIC;
    dma_barrier();
    if (usb_available)
        usb_write(DATATYPE_RAWBINARY, (const void *)mailbox, sizeof *mailbox + bytes);
    for (;;)
        wait_ms(16);
}

static COLD_SCOPE void cold_startup_batch(const uint16_t *order)
{
    const uint32_t record = 0x10001000 + ACCU_ROM_PAYLOAD_BYTES - ACCU_SCOPE_CONFIG_BYTES;
    if (io_read(record) == ACCU_SCOPE_CONFIG_MAGIC) {
        const uint32_t id = io_read(record + 8);
        if (id)
            cold_scope(id, io_read(record + 12), io_read(record + 4));
    }
    run_all(order);
}

int main(void)
{
    __asm__ (".globl accu_test_capacity\n.set accu_test_capacity, %0" :: "i"(MAX_TESTS));
    accu_boot_capture_runtime();
    accu_boot_probe_capture();
    accu_guard_init();
    /* Main owns these rows until reset. Keep the table outside scratch
     * and the heap used to reserve physical DMA addresses. */
    struct accu_row result_rows[MAX_TESTS] = {0};
    rows = result_rows;
    /* Account for the appended rows in the existing stack reservation
     * to preserve the timing fixtures' cache indices when possible. Never
     * let the phase trace spill into the result rows. */
    const size_t appended_rows = PROBE_ROWS + BOOT_REGISTER_ROWS + ARENA_VARIANT_ROWS + SHADE_CARRYOVER_ROWS + GRAPHICS_RESUME_ROWS + CPU_INTEGER_ROWS + SI_IRQ_WAIT_ROWS + ACCU_SHORT_CONTENTION_ROWS + ACCU_SHORT_DAC_ROWS + RSP_STORE_ALIAS_INCLUDED + 1 + CONFIG_TESTS
                                 + EEPROM_ADDED_ROWS + ACCU_CART_HEADER_ROWS + RSP_DMA_512_COUNT_ROWS + DEFAULT_SCOPE_ROWS +
                                 (MAP_END - MAP_SP_IMEM_LD_STALL);
    const size_t old_row_bytes = (sizeof(result_rows) - appended_rows * sizeof(struct accu_row) + 7) & ~7u;
    const size_t row_bytes = (sizeof(result_rows) + 7) & ~7u;
    const size_t growth = row_bytes - old_row_bytes;
    const size_t adjustable = ACCU_IMEM_REFRESH_STACK_BYTES - ACCU_IMEM_REFRESH_TRACE_BYTES;
    const size_t trace_bytes = growth <= adjustable ? ACCU_IMEM_REFRESH_STACK_BYTES - growth :
                                                     ACCU_IMEM_REFRESH_TRACE_BYTES;
    accu_imem_refresh_set_storage(__builtin_alloca(trace_bytes));
    register_tests();
    init_batch_skips();
    accu_rdp_capture_boot_tmem();
    accu_boot_dpc_capture();
    if (startup()) {
        cold_startup_batch(NULL);
        generation++;
        publish();
        init_display();
        joypad_init();
        pads_running = true;
    } else {
        /* Populate the menu's optical pages even before any test has run. */
        publish_pages();
    }
    last_page_change = TICKS_READ();
    const uint32_t hue_page_ticks = TICKS_FROM_US(HUE_PAGE_FIELDS * 1000000 /
                                                  (get_tv_type() == TV_PAL ? 50 : 60));
    bool redraw = true;

    while (true) {
        joypad_poll();
        joypad_buttons_t buttons = joypad_get_buttons_pressed(JOYPAD_PORT_1);
        bool refresh = usb_command();
        unsigned page = selected / ACCU_PAGE_SIZE;
        if (trace_view.data &&
                (trace_view.generation != generation || rows[selected].test->id != trace_view.id))
            trace_view.data = NULL;
        if (trace_view.data) {
            if (buttons.b) {
                if (trace_view.automatic) {
                    rotating = false;
                    results_view = EXPORT_TEXT;
                }
                trace_view.data = NULL;
            } else if (buttons.r && trace_view.id == ACCU_REFILL_STREAM)
                rerun_with_trace(selected, true);
            else if (buttons.a)
                trace_view.playing = !trace_view.playing;
            else if (buttons.d_left || buttons.d_right) {
                const unsigned n = trace_screen_count();
                trace_view.screen = (trace_view.screen + (buttons.d_left ? n - 1 : 1)) % n;
                trace_view.playing = false;
            }
            refresh |= buttons.raw != 0;
        } else if (choosing_set) {
            if (buttons.d_up)
                selected_set = (selected_set + TEST_SET_COUNT - 1) % TEST_SET_COUNT;
            if (buttons.d_down)
                selected_set = (selected_set + 1) % TEST_SET_COUNT;
            if (buttons.b || buttons.c_left) {
                choosing_set = false;
            } else if (buttons.a || buttons.start) {
                fast_mode = selected_set == TEST_SET_FAST;
                run_all(NULL);
                generation++;
                publish();
            }
            refresh |= buttons.raw != 0;
        } else if (buttons.c_left) {
            choosing_set = true;
            selected_set = fast_mode ? TEST_SET_FAST : TEST_SET_DEFAULT;
            rotating = false;
            refresh = true;
        } else if (buttons.c_right) {
            results_view = (results_view + 1) % EXPORT_VIEW_COUNT;
            rotating = false;
            refresh = true;
        } else if (show_summary && buttons.raw && !buttons.start) {
            show_summary = false;
            if (buttons.b) {
                rotating = true;
                detail = false;
                results_view = EXPORT_HUE;
            } else {
                rotating = false;
                results_view = EXPORT_TEXT;
            }
            refresh = true;
        } else if (buttons.raw) {
            refresh = true;
            const bool was_rotating = rotating;
            rotating = false;
            if (buttons.a || buttons.z || buttons.d_up || buttons.d_down || buttons.c_down)
                results_view = EXPORT_TEXT;
            if (buttons.d_up)
                selected = selected ? selected - 1 : row_count - 1;
            if (buttons.d_down)
                selected = (selected + 1) % row_count;
            if (buttons.d_left || buttons.d_right)
                selected = step_export(page, results_view, buttons.d_right && !buttons.d_left)
                           * ACCU_PAGE_SIZE;
            if (buttons.b) {
                rotating = !was_rotating;
                detail = false;
                results_view = rotating ? EXPORT_HUE : EXPORT_TEXT;
                if (rotating)
                    selected = 0;
            }
            if (buttons.z)
                detail = !detail;
            if (buttons.c_down) {
                toggle_batch_skip(rows[selected].test->id);
            } else if (buttons.start) {
                run_all(NULL);
                generation++;
                publish();
            } else if (buttons.a) {
                rerun_with_trace(selected, false);
            } else if (buttons.r && rows[selected].test->id == ACCU_REFILL_STREAM) {
                rerun_with_trace(selected, true);
            } else if (buttons.r && has_refresh_cadence_trace(rows[selected].test->id)) {
                run_refresh_cadence_trace(selected);
            } else if (buttons.r && has_last_trace(&rows[selected])) {
                show_calibration_trace(selected, false);
            }
        }
        uint32_t now = TICKS_READ();
        const uint32_t page_ticks = show_summary ? TICKS_FROM_MS(SUMMARY_MS) :
                                    results_view == EXPORT_HUE ? hue_page_ticks : TICKS_FROM_MS(PAGE_MS);
        /* Brief VI stops between trace tests can make video capture lose lock. */
        const uint32_t trace_page_ticks = TICKS_FROM_MS(trace_view.screen ? TRACE_PAGE_MS : TRACE_FIRST_PAGE_MS);
        if (trace_view.data && trace_view.playing && !refresh && !redraw && !screenshot_pending &&
                (uint32_t)(now - last_page_change) >= trace_page_ticks) {
            const unsigned screens = trace_screen_count();
            if (trace_view.automatic && trace_view.screen + 1 == screens)
                advance_suite_trace();
            else
                trace_view.screen = (trace_view.screen + 1) % screens;
            refresh = true;
        } else if (rotating && !trace_view.data && !redraw && !screenshot_pending &&
                (uint32_t)(now - last_page_change) >= page_ticks) {
            if (show_summary) {
                show_summary = false;
                results_view = EXPORT_HUE;
            } else {
                selected = step_export(selected / ACCU_PAGE_SIZE, results_view, true) * ACCU_PAGE_SIZE;
                if (!selected && results_view == EXPORT_HUE && suite_trace_generation == generation &&
                        suite_trace_generation) {
                    suite_trace_generation = 0;
                    suite_trace_next = 0;
                    advance_suite_trace();
                } else if (!selected) {
                    results_view = EXPORT_TEXT;
                }
            }
            refresh = true;
        }
        redraw |= refresh;
        if (redraw) {
            surface_t *screen = display_try_get();
            if (screen) {
                redraw = false;
                render(screen);
                display_show(screen);
                presented_screen = screen;
                /* Preparing the next automatic trace can run a test before
                 * a framebuffer is available. Time the page from display. */
                last_page_change = TICKS_READ();
            }
        }
        /* Finish a pending redraw before sending its pixels, including after
         * a test that reopened the display or a USB SHOW command. */
        if (screenshot_pending && !redraw)
            usb_screenshot();
        /* Keep polling while the display has no free framebuffer. */
        wait_ms(12);
    }
}
