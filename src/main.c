#include "accu64.h"
#include "ai_setup.h"
#include "badvaddr.h"
#include "cop1_pack.h"
#include "cop1_convert.h"
#include "contention.h"
#include "refill_page.h"
#include "ram.h"
#include "memory_map.h"
#include "refresh.h"
#include "refresh_contention.h"
#include "cpu_rsp_timing.h"
#include "cpu_copy64.h"
#include "dcache_index.h"
#include "device_overlap.h"
#include "dmem_bandwidth.h"
#include "eeprom_timing.h"
#include "eret_probe.h"
#include "fault.h"
#include "imem_short_write.h"
#include "ifetch_demand.h"
#include "report.h"
#include "rdp_vi.h"
#include "rdp_test.h"
#include "rdp_startup.h"
#include "datamatrix.h"
#include "rsp_active_mem.h"
#include "rsp_cache.h"
#include "rsp_irq.h"
#include "rsp_progress.h"
#include "rsp_store_alias.h"
#include "si_visibility.h"
#include "vr4300_reuse.h"
#include "watch_probe.h"
#include "sp_io_full.h"

#include <assert.h>
#include <inttypes.h>
#include <libdragon.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <usb.h>
#include "mode_config.inc"
#include "build_id.inc"

enum { BOOT_REGISTER_ROWS = 17, ARENA_VARIANT_ROWS = 3, SHADE_CARRYOVER_ROWS = 1, GRAPHICS_RESUME_ROWS = 1 };
#define MAX_TESTS (764 + ERET_TESTS + BOOT_REGISTER_ROWS + ARENA_VARIANT_ROWS + SHADE_CARRYOVER_ROWS + GRAPHICS_RESUME_ROWS + RSP_STORE_ALIAS_INCLUDED + IFETCH_DEMAND_INCLUDED + MAP_END - MAP_FIRST + 2 * ACCU64_AI_SETUP_DIAGNOSTIC + ACCU64_CPU_TRAVERSAL + ACCU64_RDP_FROZEN_QUEUE)
#define MAX_PAGES ((MAX_TESTS + ACCU_PAGE_SIZE - 1) / ACCU_PAGE_SIZE)
#define GRID_X 10
#define GRID_Y 178
#define GRID_PITCH 3
#define SUMMARY_MS 4000
#define PAGE_MS 3000
#define TEXT_CHUNK_BYTES 2048
#define COMPLETE_MAGIC 0x41433634
#define SKIP_BATCH_CONFIG 0x10000u
#define LIST_NAME_COLUMNS 20
#define DETAIL_NAME_COLUMNS 31
#define SKIP_FAST_MODE 0x20000u
#define SKIP_COLD_RESTART 0x40000u

static const unsigned batch_skip_ids[] = {
    0,
#include "batch_config.inc"
};

static struct accu_row *rows;
static uint16_t shuffled_order[MAX_TESTS] __attribute__((section(".gnu.linkonce.b.accu64_order")));
static unsigned row_count;
static uint32_t generation;
static unsigned selected;
static bool rotating = true;
static bool detail;
static bool show_summary;
static bool photo_mode;
static uint32_t last_page_change;
static bool usb_available, isviewer_available;
static uint32_t boot_flashcart = UINT32_MAX;
static bool pads_running;
static bool fast_mode = ACCU64_START_FAST;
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

void accu_boot_capture_runtime(void);

enum { BOOT_FLASHCART_ID = 182 };

static void observe_boot_flashcart(struct accu_result *result)
{
    accu_observe(result, boot_flashcart);
}

static const struct accu_test boot_flashcart_tests[] = {
    ACCU_OBSERVATION(BOOT_FLASHCART_ID, "boot.flashcart", observe_boot_flashcart),
    {0},
};

static void register_tests(const struct accu_test *tests)
{
    for (; tests->id; ++tests) {
        assert(tests->name && tests->run && row_count < MAX_TESTS);
        for (unsigned i = 0; i < row_count; ++i)
            assert(rows[i].test->id != tests->id);
        rows[row_count++].test = tests;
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

static bool batch_disabled(unsigned id)
{
    for (unsigned i = 1; i < sizeof(batch_skip_ids) / sizeof(*batch_skip_ids); ++i)
        if (batch_skip_ids[i] == id)
            return true;
    return false;
}

static bool relock_x7(void)
{
    if (boot_flashcart != CART_EVERDRIVE || io_read(0x1f800014u) != 0xed640013u)
        return false;
    io_write(0x1f808004u, 0);
    return true;
}

static void run_range(unsigned first, unsigned last, bool batch, const uint16_t *order)
{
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
    const bool expansion = get_memory_size() > ACCU_BASE_RAM_BYTES;
    bool si_prepared = false;
    bool available = true;
    for (unsigned position = first; position < last; ++position) {
        unsigned i = order ? order[position] : position;
        unsigned id = rows[i].test->id;
        accu_memory_map_begin(id);
        const bool manual_rdp = accu_rdp_manual_case(id);
        if (batch && id == VI_ROLLOVER_WITNESS) {
            accu_skip(&rows[i].result, VI_ROLLOVER_TARGETED);
            continue;
        }
        if (batch && (manual_rdp || accu_memory_map_manual(id))) {
            accu_skip(&rows[i].result, SKIP_COLD_RESTART);
            continue;
        }
        if (batch && batch_disabled(id)) {
            accu_skip(&rows[i].result, SKIP_BATCH_CONFIG);
            continue;
        }
        if (batch && rows[i].test->on_demand) {
            accu_skip(&rows[i].result, ACCU_SKIP_ON_DEMAND);
            continue;
        }
        if (batch && fast_mode && ((id >= 412 && id <= 415) || accu_contention_extended(id))) {
            accu_skip(&rows[i].result, SKIP_FAST_MODE);
            continue;
        }
        if (rows[i].test->expansion && !expansion) {
            accu_skip(&rows[i].result, ACCU_SKIP_EXPANSION);
            continue;
        }
        if (!accu_refresh_contention_workspace_available() || !accu_contention_workspace_available()) {
            accu_skip(&rows[i].result, 1); /* A transfer still owns shared RDRAM. */
            continue;
        }
        bool quiet_bus = (IFETCH_DEMAND_INCLUDED && id == IFETCH_DEMAND_ID) || id == CPU_COPY64_ID || id == RDP_DRAINED_FREEZE_ID || id == RDP_STARTUP_ID || id == RDP_SHADE_BLEND_ID || id == RDP_SHADE_NARROW_ID || id == RDP_END_ISSUE_ID || id == RDP_SHORT_SP_ID || id == RDP_SHORT_ROWS_ID || id == RDP_FETCH_DMA_ID || id == RDP_RING_RESTART_ID || id == RSP_DMA_512_ID || id == RSP_DMA_512_VIS_ID || id == RSP_DMEM_READ_ID || id == RSP_DMEM_ROLLOVER_ID || (id >= MAP_FIRST && id < MAP_END) ||
                         (id >= DCACHE_INDEX_FIRST && id < DCACHE_INDEX_FIRST + DCACHE_INDEX_ARMS) ||
                         (id >= 500 && id < 600) || (id >= COP1_FR_ID && id <= REFILL_PAGE_QUIET_ID) ||
                         (id >= 1200 && id <= VI_ROLLOVER_WITNESS) || (id >= 800 && id < 1000) || (id >= REUSE_FIRST && id <= REUSE_LAST) ||
#if ACCU64_CPU_TRAVERSAL
                         id == CPU_WALK_ID ||
#endif
                         (id >= RDP_VI_RETRACE && id <= RDP_VI_CENSUS) || id == SI_SP_DP_ID || id == SP_IMEM_DPC_ID || id == RDP_FILL_COST || id == RDP_VI_YIELD_WRAP || id == RDP_VI_RENDERER_TAIL ||
                         id == RDP_VI_VISIBLE_RESUME ||
                         id == AI_CONTINUITY_ID || id == SI_SP_AI_ID || id == RSP_SCALAR_BRANCH_ID || id == RSP_FC0_ID || id == RSP_DMA_PREFIX_ID || id == RSP_DMA_ROW_ID || id == RSP_DMA_SEAM_ID || id == RSP_RELEASE_PHASE_ID || id == RSP_RELEASE_LENGTH_ID || id == SP_IMEM_COMPACT_ID || id == SP_IMEM_QUEUE_ID || id == SP_IMEM_OFFER_ID || id == SP_IMEM_CURSOR_ID || id == SI_AI_DP_ID || id == PRIOR_DP_SP_ID || id == SI_DP_VI_ID || id == SI_SP_PUBLICATION_ID || id == SI_SP_HALTED_ID || id == SP_IO_FULL_ID ||
                         id == SP_IMEM_SLOT_ID || id == SP_IMEM_RETIRE_ID || id == SP_IMEM_BRANCH_ID || id == RDP_WRAP_ID || id == RDP_WRAP_QUEUE_ID || id == RDP_TEXTURE_LOAD_ID || id == RDP_TEXTURE_DXT_ID || id == RDP_TEXTURE_WIDTH_ID || id == RDP_OPAQUE_TRIANGLE_ID || id == RDP_OPAQUE_MODE_ID || id == RDP_OPAQUE_PLACEMENT_ID || id == RDP_OPAQUE_DEVICE_PLACEMENT_ID || id == RDP_END_EXTENSIONS_ID || id == RDP_TEXTURE_USE_ID || id == RDP_FIRST_EXTENSION_ID || id == RDP_TRIANGLE_VISIBILITY_ID || id == RDP_DISJOINT_TRIANGLE_ID || id == RDP_BLEND_FIFO_ID || id == RDP_OPAQUE_OPCODE_ID || id == RDP_DP_IP2_ID || id == RDP_NOP_LOOKAHEAD_ID || id == RSP_GRAPHICS_BREAK_ID || id == RSP_IMEM_HALT_ID || id == SP_IMEM_MIXED_ID || id == SP_IMEM_MIRROR_ID || id == SP_IMEM_SHORT_WRITE_ID || id == SP_IMEM_REFRESH_ID || manual_rdp ||
                         id == DMEM_BW_MAX_ID || id == DMEM_BW_BANK_ID || id == DMEM_BW_MATCH_ID ||
                         id == DMEM_BW_ORIGINAL_CPU_ID || id == RDP_OPAQUE_CROSS_PLACEMENT_ID || id == RDP_SHADE_CARRYOVER_ID ||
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
            bool relocked = !batch && id == MAP_CART_ROM_WRITE &&
                            usb_available && relock_x7();
            if (relocked)
                usb_available = false;
            accu_run_guarded(&rows[i]);
            /* Reopen the X7 before publishing, including after a guarded fault. */
            if (relocked && !(usb_available = usb_initialize()))
                accu_exact(&rows[i].result, 8, 0);
        } else
            accu_skip(&rows[i].result, 0x100); /* SDK Joybus queue failed to drain. */
    }
    accu_memory_batch(false);
    accu_contention_batch(false);
    accu_refresh_contention_batch(false);
    if (!(saved_control & 3u) || !accu_vi_start_scanout(saved_control, saved_h_video, saved_v_video)) {
        vi[9] = saved_h_video;
        vi[10] = saved_v_video;
        vi[0] = saved_control;
        dma_barrier();
    }
    *mi_mask = saved_vi_mask ? 0x80 : 0x40;
    if (si_prepared && pads_running)
        joypad_init();
}

static void run_all(const uint16_t *order)
{
    run_range(0, row_count, true, order);
    selected = 0;
    detail = false;
    rotating = true;
    show_summary = true;
    last_page_change = TICKS_READ();
}

struct text_chunk {
    char bytes[TEXT_CHUNK_BYTES];
    size_t used;
};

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
    if (!usb_available && !isviewer_available)
        return;
    struct text_chunk chunk = {0};
    text_line(&chunk, "ACCU64/1 MEMMAPTRY %u %08" PRIx32 "\n", id, address);
    flush_text(&chunk);
}

static void publish(void)
{
    accu_export.ready = 0;
    data_cache_hit_writeback(&accu_export, 16);
    accu_export.version = 1;
    accu_export.generation = generation;
    accu_export.pages = page_count();
    for (unsigned page = 0; page < page_count(); ++page) {
        memset(accu_export.page[page], 0, ACCU_PACKET_MAX);
        accu_packet(accu_export.page[page], rows + page * ACCU_PAGE_SIZE, page_rows(page),
                    page, page_count(), generation);
    }
    data_cache_hit_writeback(&accu_export, sizeof accu_export);
    accu_export.ready = COMPLETE_MAGIC;
    data_cache_hit_writeback(&accu_export, 16);

    if (!usb_available && !isviewer_available)
        return;
    struct text_chunk chunk = {0};
    text_line(&chunk, "ACCU64/1 BEGIN %" PRIu32 " %u\n", generation, row_count);
    for (unsigned i = 0; i < row_count; ++i) {
        const struct accu_test *test = rows[i].test;
        unsigned id = test->id;
        const struct accu_result *r = &rows[i].result;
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
        if (IFETCH_DEMAND_INCLUDED && id == IFETCH_DEMAND_ID)
            accu_ifetch_demand_emit(&chunk, text_line);
        accu_cop1_convert_emit(id, &chunk, text_line);
        accu_cpu_copy64_emit(id, &chunk, text_line);
        accu_rdp_vi_emit(id, &chunk, text_line);
        accu_rdp_startup_emit(id, &chunk, text_line);
        if (id == VI_ROLLOVER_WITNESS)
            accu_vi_rollover_emit(&chunk, text_line);
#if ACCU64_AI_SETUP_DIAGNOSTIC
        if (id == AI_SETUP_ID)
            accu_ai_setup_diagnostic_emit(&chunk, text_line);
        if (id == AI_BOOT_SETUP_ID)
            accu_ai_boot_setup_emit(&chunk, text_line);
#endif
        if (id == AI_CONTINUITY_ID)
            accu_ai_continuity_emit(&chunk, text_line);
        accu_rdp_wrap_emit(id, &chunk, text_line);
        accu_rdp_copy_emit(id, &chunk, text_line);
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
}

static void draw_packet(surface_t *screen, const uint8_t *packet)
{
    uint32_t black = graphics_make_color(0, 0, 0, 255);
    uint32_t white = graphics_make_color(255, 255, 255, 255);
    graphics_draw_box(screen, GRID_X - 2, GRID_Y - 2,
                      ACCU_GRID_COLUMNS * GRID_PITCH + 4, ACCU_GRID_ROWS * GRID_PITCH + 4, white);
    graphics_draw_box(screen, GRID_X, GRID_Y,
                      ACCU_GRID_COLUMNS * GRID_PITCH, ACCU_GRID_ROWS * GRID_PITCH, black);
    for (unsigned bit = 0; bit < ACCU_PACKET_MAX * 8; ++bit) {
        if (packet[bit / 8] & (0x80u >> (bit % 8))) {
            int x = GRID_X + (bit % ACCU_GRID_COLUMNS) * GRID_PITCH;
            int y = GRID_Y + (bit / ACCU_GRID_COLUMNS) * GRID_PITCH;
            graphics_draw_box(screen, x, y, GRID_PITCH, GRID_PITCH, white);
        }
    }
}

static void draw_photo_packet(surface_t *screen, unsigned page)
{
    _Static_assert(18 + 15 * ACCU_PAGE_SIZE <= ACCU_DM_CAPACITY,
                   "Result page exceeds Data Matrix capacity");
    uint8_t packet[ACCU_PACKET_MAX], modules[ACCU_DM_SIZE * ACCU_DM_SIZE];
    size_t length;
    if (show_summary) {
        struct accu_summary summary = accu_summarize(rows, row_count);
        length = accu_summary_packet(packet, &summary, generation);
    } else {
        length = accu_packet(packet, rows + page * ACCU_PAGE_SIZE,
                             page_rows(page), page, page_count(), generation);
    }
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
    uint32_t background, label, value, button, warning;
};

static void draw_text(surface_t *screen, const struct screen_style *style,
                      int x, int y, uint32_t color, const char *text)
{
    graphics_set_color(color, style->background);
    graphics_draw_text(screen, x, y, text);
}

static void draw_button(surface_t *screen, const struct screen_style *style,
                        int x, int y, const char *button, const char *action)
{
    draw_text(screen, style, x, y, style->button, button);
    draw_text(screen, style, x + 8 * (strlen(button) + 1), y, style->label, action);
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
    const char *name = row->test->name;
    size_t length = strlen(name);
    int name_y = 39;
    if (length > DETAIL_NAME_COLUMNS)
        name_y -= length > 2 * DETAIL_NAME_COLUMNS ? 20 : 10;

    char text[48];
    snprintf(text, sizeof text, "%03u", row->test->id);
    draw_text(screen, style, 10, name_y, style->value, text);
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
    draw_text(screen, style, 10, 56, result_color(style, r), accu_kind_name(r->kind));
    if (r->kind == ACCU_SKIPPED && r->value == ACCU_SKIP_ON_DEMAND) {
        draw_field(screen, style, 73, "On-demand test", "Press A to run");
        return;
    }
    if (r->kind == ACCU_SKIPPED && r->value == ACCU_SKIP_EXPANSION) {
        draw_field(screen, style, 73, "Requires", "Expansion Pak");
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
    } else {
        draw_numeric_field(screen, style, 73, "Value", "%08" PRIx64, r->value);
        if (r->kind == ACCU_EQUAL || r->kind == ACCU_DIFFERENT)
            draw_numeric_field(screen, style, 89, "Expected", "%08" PRIx64, r->lower);
    }
}

static void draw_count(surface_t *screen, const struct screen_style *style,
                       int x, int y, unsigned n, bool warning)
{
    char text[12];
    snprintf(text, sizeof text, "%3u", n);
    draw_text(screen, style, x, y, warning && n ? style->warning : style->value, text);
}

static void draw_summary(surface_t *screen, const struct screen_style *style)
{
    struct accu_summary summary = accu_summarize(rows, row_count);
    const uint16_t *counts = summary.counts;
    unsigned missing = 0, unexpected_skips = 0;
    for (unsigned i = 0; i < row_count; ++i) {
        bool on_demand_skip = rows[i].test->on_demand &&
            rows[i].result.kind == ACCU_SKIPPED && rows[i].result.value == ACCU_SKIP_ON_DEMAND;
        missing += rows[i].test->observation && rows[i].result.kind != ACCU_OBSERVED &&
                   !(rows[i].result.kind == ACCU_SKIPPED &&
                     rows[i].result.value == SKIP_FAST_MODE) && !on_demand_skip;
        bool expansion_skip = rows[i].test->expansion && rows[i].result.value == ACCU_SKIP_EXPANSION;
        unexpected_skips += rows[i].result.kind == ACCU_SKIPPED && !on_demand_skip && !expansion_skip;
    }
    draw_text(screen, style, 10, 29, style->label, "Total tests");
    draw_count(screen, style, 114, 29, summary.total, false);
    if (ACCU64_GIT_HASH[0]) {
        draw_text(screen, style, 146, 29, style->label, "Git");
        draw_text(screen, style, 232, 29, style->value, ACCU64_GIT_HASH);
    } else {
        static char crc[9];
        if (!crc[0])
            snprintf(crc, sizeof crc, "%08" PRIX32, io_read(0x10000010));
        draw_text(screen, style, 146, 29, style->label, "CRC");
        draw_text(screen, style, 232, 29, style->value, crc);
    }
    static const struct {
        const char *label, *left, *right;
        uint8_t left_count, right_count;
    } summary_rows[] = {
        {"Exact", "match", "differ", SUMMARY_MATCH, SUMMARY_DIFFERENT},
        {"Timing", "in range", "outside", SUMMARY_TIMING_IN, SUMMARY_TIMING_OUT},
        {"Observed", "recorded", "missing", SUMMARY_OBSERVED, SUMMARY_OBSERVED},
        {"Faults", "expected", "other", SUMMARY_EXPECTED, SUMMARY_FAULT},
        {"Skipped", NULL, "pending", SUMMARY_SKIPPED, SUMMARY_PENDING},
    };
    for (unsigned i = 0; i < sizeof summary_rows / sizeof *summary_rows; ++i) {
        unsigned y = 47 + 18 * i;
        unsigned left = summary_rows[i].left_count, right = summary_rows[i].right_count;
        draw_text(screen, style, 10, y, style->label, summary_rows[i].label);
        draw_count(screen, style, 114, y, counts[left], left == SUMMARY_SKIPPED && unexpected_skips != 0);
        if (summary_rows[i].left)
            draw_text(screen, style, 146, y, style->label, summary_rows[i].left);
        draw_count(screen, style, 216, y, right == SUMMARY_OBSERVED ? missing : counts[right], true);
        draw_text(screen, style, 248, y, style->label, summary_rows[i].right);
    }
    draw_button(screen, style, 10, 150, "A", "View breakdown");
    draw_button(screen, style, 178, 150, "START", fast_mode ? "Run fast" : "Run all");
    draw_button(screen, style, 10, 161, "C-right", "Photo mode");
    uint8_t packet[ACCU_PACKET_MAX] = {0};
    accu_summary_packet(packet, &summary, generation);
    draw_packet(screen, packet);
}

static void render(surface_t *screen)
{
    unsigned page = selected / ACCU_PAGE_SIZE;
    const struct screen_style style = {
        .background = graphics_make_color(9, 20, 32, 255),
        .label = graphics_make_color(169, 196, 224, 255),
        .value = graphics_make_color(246, 250, 255, 255),
        .button = graphics_make_color(255, 217, 122, 255),
        .warning = graphics_make_color(255, 140, 118, 255),
    };
    graphics_fill_screen(screen, style.background);
    char text[48];
    draw_text(screen, &style, 210, 10, style.label, "Batch");
    snprintf(text, sizeof text, "%" PRIu32, generation);
    draw_text(screen, &style, 258, 10, style.value, text);
    if (show_summary) {
        draw_text(screen, &style, 10, 10, style.label, fast_mode ? "Accu64   FAST" : "Accu64   SUMMARY");
        if (photo_mode)
            draw_photo_packet(screen, page);
        else
            draw_summary(screen, &style);
        display_show(screen);
        return;
    }
    draw_text(screen, &style, 10, 10, style.label, "Accu64   RESULTS");
    snprintf(text, sizeof text, "%u/%u", page + 1, page_count());
    draw_text(screen, &style, 146, 10, style.value, text);
    if (photo_mode) {
        draw_photo_packet(screen, page);
        display_show(screen);
        return;
    }
    if (detail) {
        draw_detail(screen, &style);
    } else {
        for (unsigned i = 0; i < page_rows(page); ++i) {
            unsigned index = page * ACCU_PAGE_SIZE + i;
            const struct accu_row *row = &rows[index];
            const struct accu_result *r = &row->result;
            int y = 25 + 12 * i;
            snprintf(text, sizeof text, "%c%03u", index == selected ? '>' : ' ', row->test->id);
            draw_text(screen, &style, 10, y, style.value, text);
            draw_list_name(screen, &style, y, row->test->name);
            char status[16];
            if (r->kind == ACCU_TIMING)
                snprintf(status, sizeof status, "%+" PRId64, accu_offset(r));
            else
                snprintf(status, sizeof status, "%s", accu_kind_name(r->kind));
            snprintf(text, sizeof text, "%10.10s", status);
            draw_text(screen, &style, 218, y, result_color(&style, r), text);
        }
    }
    draw_button(screen, &style, 10, 145, "A", "Run");
    draw_button(screen, &style, 74, 145, "Z", "Details");
    draw_button(screen, &style, 170, 145, "START", fast_mode ? "Run fast" : "Run all");
    draw_button(screen, &style, 10, 156, "D-pad", "Navigate");
    draw_button(screen, &style, 170, 156, "B", "Auto-page");
    draw_button(screen, &style, 10, 167, "C-right", "Photo mode");
    draw_packet(screen, accu_export.page[page]);
    display_show(screen);
}

static void rerun(unsigned index)
{
    run_range(index, index + 1, false, NULL);
    generation++;
    publish();
}

static unsigned find_test(uint32_t id)
{
    for (unsigned i = 0; i < row_count; ++i) {
        if (rows[i].test->id == id)
            return i;
    }
    return row_count;
}

static void shuffle_tests(uint32_t seed)
{
    /* Keep the runner's BREAK and cleanup witness adjacent. */
    shuffled_order[0] = find_test(1);
    shuffled_order[1] = find_test(2);
    unsigned count = 2;
    for (unsigned i = 0; i < row_count; ++i)
        if (i != shuffled_order[0] && i != shuffled_order[1])
            shuffled_order[count++] = i;
    for (unsigned remaining = count - 2; remaining > 1; --remaining) {
        seed = seed * UINT32_C(1664525) + UINT32_C(1013904223);
        unsigned last = remaining + 1;
        unsigned other = 2 + (seed >> 8) % remaining;
        uint16_t temp = shuffled_order[last];
        shuffled_order[last] = shuffled_order[other];
        shuffled_order[other] = temp;
    }
}

static bool usb_command(void)
{
    if (!usb_available)
        return false;
    unsigned long header = usb_poll();
    if (!header)
        return false;
    unsigned length = USBHEADER_GETSIZE(header);
    char command[48];
    if (USBHEADER_GETTYPE(header) != DATATYPE_TEXT || !length || length >= sizeof command) {
        usb_purge();
        return false;
    }
    usb_read(command, length);
    usb_purge();
    command[length] = 0;
    while (length && strchr("\r\n \t", command[length - 1]))
        command[--length] = 0;
    if (!length || memchr(command, 0, length))
        return false;

    if (!strcmp(command, "LIST")) {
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
        shuffle_tests(seed);
        run_all(shuffled_order);
        generation++;
        publish();
        return true;
    } else if (!strcmp(command, "REPORT")) {
        publish();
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
            if (*digits) {
                const char *address = digits + 1;
                if (!strncmp(address, "0x", 2))
                    address += 2;
                uint32_t target = strspn(address, "0123456789abcdefABCDEF") == 8 && !address[8]
                    ? strtoul(address, NULL, 16) : 0;
                if (!target || !accu_memory_map_select(id, target)) {
                    static const char error[] = "ACCU64/1 ERROR invalid memory probe address\n";
                    usb_write(DATATYPE_TEXT, error, sizeof error - 1);
                    return false;
                }
            }
            selected = index;
            detail = true;
            rotating = false;
            show_summary = false;
            if (run) {
                rerun(index);
                accu_memory_map_select(id, 0);
            }
            return true;
        }
        static const char error[] = "ACCU64/1 ERROR unknown test\n";
        usb_write(DATATYPE_TEXT, error, sizeof error - 1);
    } else {
        static const char error[] = "ACCU64/1 ERROR expected LIST, REPORT, ALL, FAST, SHUFFLE seed, SHOW id or RUN id [address]\n";
        usb_write(DATATYPE_TEXT, error, sizeof error - 1);
    }
    return false;
}

int main(void)
{
    accu_boot_capture_runtime();
    accu_guard_init();
    /* Main owns these rows until reset. Keep the table outside scratch
     * and the heap used to reserve physical DMA addresses. */
    struct accu_row result_rows[MAX_TESTS] = {0};
    rows = result_rows;
    /* Account for the appended rows in the existing stack reservation
     * to preserve the timing fixtures' cache indices. */
    const size_t appended_rows = BOOT_REGISTER_ROWS + ARENA_VARIANT_ROWS + SHADE_CARRYOVER_ROWS + GRAPHICS_RESUME_ROWS + RSP_STORE_ALIAS_INCLUDED + IFETCH_DEMAND_INCLUDED;
    const size_t old_row_bytes = (sizeof(result_rows) - appended_rows * sizeof(struct accu_row) + 7) & ~7u;
    const size_t row_bytes = (sizeof(result_rows) + 7) & ~7u;
    accu_imem_refresh_set_storage(__builtin_alloca(ACCU_IMEM_REFRESH_STACK_BYTES - (row_bytes - old_row_bytes)));
    register_tests(accu_boot_tests);
    register_tests(boot_flashcart_tests);
    register_tests(accu_cpu_tests);
    register_tests(accu_watch_tests);
    register_tests(accu_dcache_index_tests);
    register_tests(accu_cop1_tests);
    register_tests(accu_refill_tests);
    register_tests(accu_reuse_tests);
    register_tests(accu_rsp_tests);
    register_tests(accu_rdp_tests);
    register_tests(accu_rdp_vi_tests);
    register_tests(accu_rdp_startup_tests);
    register_tests(accu_ai_tests);
    register_tests(accu_si_tests);
    register_tests(accu_overlap_tests);
    register_tests(accu_imem_short_write_tests);
    register_tests(accu_dmem_bw_tests);
    register_tests(accu_pi_tests);
    register_tests(accu_memory_tests);
    register_tests(accu_contention_tests);
    register_tests(accu_refresh_contention_tests);
    register_tests(accu_refresh_bank_tests);
    register_tests(accu_ram_tests);
    register_tests(accu_cop1_convert_tests);
    register_tests(accu_memory_map_tests);
    /* Keep the intentional BadVAddr seed after the ordinary exception probes. */
    register_tests(accu_badvaddr_tests);
    register_tests(accu_rdp_end_issue_tests);
    register_tests(accu_cop1_fr_tests);
    /* Keep the large SP I/O history out of earlier timing allocations. */
    register_tests(accu_sp_io_tests);
    register_tests(accu_si_sp_halted_tests);
    register_tests(accu_dmem_rollover_tests);
    register_tests(accu_eeprom_timing_tests);
    register_tests(accu_eret_tests);
    if (IFETCH_DEMAND_INCLUDED)
        register_tests(accu_ifetch_demand_tests);
    for (unsigned i = 1; i < sizeof(batch_skip_ids) / sizeof(*batch_skip_ids); ++i)
        assertf(find_test(batch_skip_ids[i]) < row_count,
                "Unknown ACCU64_SKIP_TESTS ID %u", batch_skip_ids[i]);



    accu_rdp_capture_boot_tmem();
    generation = 1;
    run_all(NULL);
    /* Publish to RAM before probing optional I/O. An emulator test runner can
     * stop here even when its display or cartridge debug path is incomplete. */
    publish();
    usb_available = usb_initialize();
    boot_flashcart = (unsigned char)usb_getcart();
    if (!batch_disabled(BOOT_FLASHCART_ID))
        observe_boot_flashcart(&rows[find_test(BOOT_FLASHCART_ID)].result);
    isviewer_available = debug_init_emulog();
    publish();
    unsigned framebuffers = get_memory_size() <= ACCU_BASE_RAM_BYTES ? 1 : 2;
    display_init(RESOLUTION_320x240, DEPTH_16_BPP, framebuffers, GAMMA_NONE, FILTERS_RESAMPLE);
    joypad_init();
    pads_running = true;
    last_page_change = TICKS_READ();
    bool redraw = true;

    while (true) {
        joypad_poll();
        joypad_buttons_t buttons = joypad_get_buttons_pressed(JOYPAD_PORT_1);
        bool refresh = usb_command();
        unsigned page = selected / ACCU_PAGE_SIZE;
        if (buttons.c_right) {
            photo_mode = !photo_mode;
            rotating = false;
            refresh = true;
        } else if (show_summary && buttons.raw && !buttons.start) {
            show_summary = false;
            if (buttons.b) {
                rotating = true;
                detail = false;
            }
            refresh = true;
        } else if (buttons.raw) {
            refresh = true;
            rotating = false;
            if (buttons.d_up)
                selected = selected ? selected - 1 : row_count - 1;
            if (buttons.d_down)
                selected = (selected + 1) % row_count;
            if (buttons.d_left)
                selected = ((page + page_count() - 1) % page_count()) * ACCU_PAGE_SIZE;
            if (buttons.d_right)
                selected = ((page + 1) % page_count()) * ACCU_PAGE_SIZE;
            if (buttons.b) {
                rotating = true;
                detail = false;
            }
            if (buttons.z)
                detail = !detail;
            if (buttons.start) {
                run_all(NULL);
                generation++;
                publish();
            } else if (buttons.a) {
                rerun(selected);
            }
        }
        uint32_t now = TICKS_READ();
        uint32_t page_ms = show_summary ? SUMMARY_MS : PAGE_MS;
        if (rotating && !redraw && (uint32_t)(now - last_page_change) >= TICKS_FROM_MS(page_ms)) {
            if (show_summary)
                show_summary = false;
            else
                selected = ((page + 1) % page_count()) * ACCU_PAGE_SIZE;
            refresh = true;
        }
        redraw |= refresh;
        if (redraw) {
            surface_t *screen = display_try_get();
            if (screen) {
                last_page_change = now;
                redraw = false;
                render(screen);
            }
        }
        /* Keep polling while the display has no free framebuffer. */
        wait_ms(12);
    }
}
