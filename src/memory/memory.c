#include "test_policy.h"
#include "accu64.h"
#include "memory.h"
#include "cpu/cpu_copy64.h"
#include "rdp/rdp_vi.h"
#include "refresh.h"
#include "rdram_fixtures.h"
#include "scratch_code.h"

#include <limits.h>
#include <rdk.h>

enum {
    NODES = 64, PHASES = 128, DMA_BYTES = 128 * 1024, PI_BYTES = 32 * 1024,
    POOL_BYTES = NODES * 4096, PIXELS = 320 * 240,
    PATTERN = 0x6d3a52c7, STREAM_WORD = 0x19730246,
    SP_ACTIVE = 1, OTHER_MASTER = 2,
};
enum probe {
    HIT_USE, CLEAN_FILL, DIRTY_EVICT, UNCACHED_LOAD, STREAM_READ,
    STORE_DRAIN, FETCH_FILL, RAM_STRIDE, SP_READ, SP_WRITE, VI_READ, REFRESH_LOAD,
    RDP_READ, AI_READ, PI_READ, SI_READ, PROBE_COUNT,
};

static bool batch_cohorts;
static struct {
    bool valid;
    struct accu_result metrics[9];
} cohorts[PROBE_COUNT];

void accu_memory_batch(bool enabled)
{
    batch_cohorts = enabled;
    for (unsigned i = 0; i < PROBE_COUNT; ++i)
        cohorts[i].valid = false;
}

static void remember_failure(enum probe probe, const struct accu_result *r)
{
    if (!batch_cohorts)
        return;
    for (unsigned i = 0; i < 9; ++i)
        cohorts[probe].metrics[i] = *r;
    cohorts[probe].valid = true;
}

#define pool ACCU_SCRATCH_ARRAY(memory_pool, uint32_t)
ACCU_SCRATCH_CHECK(memory_pool, (POOL_BYTES / 4) * sizeof(uint32_t), 8192);
enum { FETCH_POOL_OFFSET = 0x7c00 };
_Static_assert(16 * NODES <= FETCH_POOL_OFFSET &&
               FETCH_POOL_OFFSET + MEM_FETCH_IMAGE_BYTES <= POOL_BYTES &&
               FETCH_POOL_OFFSET % 32 == 0,
               "Instruction fill image outside the preparation ring");
#define fetch_code (ACCU_SCRATCH(memory_pool) + FETCH_POOL_OFFSET)
#define dma_area ACCU_SCRATCH_ARRAY(memory_dma, uint32_t)
ACCU_SCRATCH_CHECK(memory_dma, (DMA_BYTES / 4) * sizeof(uint32_t), 8192);
#define framebuffer ACCU_SCRATCH_ARRAY(memory_scanout, uint16_t)
ACCU_SCRATCH_CHECK(memory_scanout, (PIXELS) * sizeof(uint16_t), 64);
#define fillbuffer ACCU_SCRATCH_ARRAY(memory_fill, uint32_t)
ACCU_SCRATCH_CHECK(memory_fill, (512 * 128 / 2) * sizeof(uint32_t), 64);
#define fill_commands ACCU_SCRATCH_ARRAY(memory_commands, uint32_t)
ACCU_SCRATCH_CHECK(memory_commands, (12) * sizeof(uint32_t), 8);
/* Keep restoration storage after the aligned DMA and VI working sets. */
static uint32_t dmem_backup[1024]
    __attribute__((section(".gnu.linkonce.b.accu64_memory_dmem_backup")));
static volatile uint32_t *const sp = (void *)0xa4040000;
static volatile uint32_t *const dmem = (void *)0xa4000000;
static volatile uint32_t *const vi = (void *)0xa4400000;
static uint32_t saved_vi[14], saved_sr, saved_sp_mem, saved_sp_dram;
static bool owns_sp, owns_vi;
static enum probe active_probe;
static bool owns_contender, contender_inflight;
static uint32_t saved_cursor[2], saved_flags;
#define source_words ACCU_SCRATCH_ARRAY(memory_source, uint32_t)
ACCU_SCRATCH_CHECK(memory_source, (16) * sizeof(uint32_t), _Alignof(uint32_t));
static uint32_t saved_contender_mask, contender_mask_clear;
static volatile uint32_t *const ai = (void *)0xa4500000;
static volatile uint32_t *const pi = (void *)0xa4600000;
static volatile uint32_t *const si = (void *)0xa4800000;
static volatile uint32_t *const dp = (void *)0xa4100000;
static volatile uint32_t *const mi = (void *)0xa4300000;
enum { FILL_WORD = 0x39cf39cf, AI_BYTES = 128 };

static uintptr_t physical(const void *p) { return (uintptr_t)p & 0x1fffffffu; }
static void *uncached(const void *p) { return (void *)(physical(p) | 0xa0000000u); }
static void sync_cpu(void) { __asm__ volatile("sync" ::: "memory"); }
static void invalidate_word(void *p)
{
    __asm__ volatile("cache 0x15,0(%0)" :: "r"(p) : "memory");
}

static bool drain_sp(void)
{
    uint32_t start = TICKS_READ();
    for (unsigned i = 0; i < 1048576; ++i) {
        if (!(sp[5] || sp[6]))
            return true;
        if ((uint32_t)(TICKS_READ() - start) > TICKS_FROM_MS(50))
            break;
    }
    return false;
}

static bool drain_contender(enum probe probe)
{
    uint32_t start = TICKS_READ();
    for (unsigned i = 0; i < 1048576; ++i) {
        bool busy = probe == RDP_READ ? !(mi[2] & 0x20) :
                    probe == AI_READ ? (ai[3] & 0x40000000u) != 0 :
                    probe == PI_READ ? (pi[4] & 3) != 0 :
                    (si[6] & 3) != 0;
        if (!busy)
            return true;

        if ((uint32_t)(TICKS_READ() - start) > TICKS_FROM_MS(100))
            break;
    }
    return false;
}

static uint32_t dp_flags(uint32_t flags)
{
    uint32_t value = 0;
    for (unsigned i = 0; i < 3; ++i)
        value |= (flags & (1u << i) ? 2u : 1u) << (2 * i);
    return value;
}

static void acknowledge_contender(enum probe probe)
{
    if (probe == RDP_READ) mi[0] = 0x800;
    if (probe == AI_READ) ai[3] = 0;
    if (probe == PI_READ && !saved_flags) pi[4] = 2;
    if (probe == SI_READ) si[6] = 0;
}

static void restore_memory(void)
{
    if (owns_contender) {
        /* FullSync may be waiting on raster work after command fetch stops.
         * Track our submission, rather than inferring idle from CMD_BUSY. */
        if (!contender_inflight || drain_contender(active_probe)) {
            acknowledge_contender(active_probe);
            if (active_probe == RDP_READ) dp[3] = dp_flags(saved_flags);
            if (active_probe == AI_READ) ai[2] = 0;
            if (active_probe == PI_READ) {
                pi[0] = saved_cursor[0];
                pi[1] = saved_cursor[1];
            }
            if (active_probe == SI_READ) si[0] = saved_cursor[0];
            mi[3] = saved_contender_mask ? contender_mask_clear << 1 : contender_mask_clear;
        } else if (active_probe == AI_READ) {
            ai[2] = 0;
        }
    }

    if (owns_sp && drain_sp()) {
        for (unsigned i = 0; i < 1024; ++i)
            dmem[i] = dmem_backup[i];
        sp[0] = saved_sp_mem;
        sp[1] = saved_sp_dram;
    }
    if (owns_vi) {
        accu_vi_stop_scanout();
        for (unsigned i = 1; i < 14; ++i)
            if (i != 4) /* CURRENT is an IRQ acknowledgement, not saved state. */
                vi[i] = saved_vi[i];
        vi[0] = saved_vi[0];
    }
    sync_cpu();
    __asm__ volatile("mtc0 %0,$12; nop; nop; nop" :: "r"(saved_sr) : "memory");
}

static bool claim_memory(struct accu_result *r, enum probe probe)
{
    owns_sp = owns_vi = false;
    owns_contender = false;
    contender_inflight = false;
    active_probe = probe;
    if (!(sp[4] & 1) || sp[5] || sp[6]) {
        accu_skip(r, SP_ACTIVE);
        return false;
    }

    volatile const uint32_t *ai_status = (void *)0xa450000c;
    volatile const uint32_t *pi_status = (void *)0xa4600010;
    volatile const uint32_t *si_status = (void *)0xa4800018;
    volatile const uint32_t *dp_status = (void *)0xa410000c;
    if ((*ai_status & 0xc0000000u) || (*pi_status & 3) ||
        (*si_status & 3) || (*dp_status & 0x740)) {
        accu_skip(r, OTHER_MASTER);
        return false;
    }
    __asm__ volatile("mfc0 %0,$12" : "=r"(saved_sr));
    accu_on_cleanup(restore_memory);

    uint32_t masked = saved_sr & ~1u;
    __asm__ volatile("mtc0 %0,$12; nop; nop; nop" :: "r"(masked) : "memory");
    for (unsigned i = 0; i < 14; ++i)
        saved_vi[i] = vi[i];
    owns_vi = true;
    vi[0] = 0; /* Blank scanout for every ordinary control and treatment. */
    sync_cpu();

    /* Expel all old aliases before initializing through KSEG1. */
    data_cache_hit_writeback_invalidate(pool, sizeof pool);
    data_cache_hit_writeback_invalidate(dma_area, sizeof dma_area);
    if (probe == SP_READ || probe == SP_WRITE) {
        saved_sp_mem = sp[0];
        saved_sp_dram = sp[1];
        for (unsigned i = 0; i < 1024; ++i)
            dmem_backup[i] = dmem[i];
        owns_sp = true;
        volatile uint32_t *ram = uncached(dma_area);

        for (unsigned i = 0; i < DMA_BYTES / 4; ++i)
            ram[i] = PATTERN;
        for (unsigned i = 0; i < 1024; ++i)
            dmem[i] = PATTERN;
    }
    if (probe == VI_READ) {
        /* Fixed progressive NTSC 320x240 16-bit scanout, private framebuffer.
         * Both arms retain this geometry; only the pixel type is switched. */
        for (unsigned i = 0; i < PIXELS; ++i)
            framebuffer[i] = 1;
        data_cache_hit_writeback(framebuffer, sizeof framebuffer);
        vi[1] = physical(framebuffer);
        vi[2] = 320;
        vi[3] = 1023; /* No SDK VI handler while we own geometry. */
        vi[5] = 0x03e52239;
        vi[6] = 0x20d;
        vi[7] = 0xc15;
        vi[8] = 0x0c150c15;
        vi[9] = 0x006c02ec;
        vi[10] = 0x002501ff;
        vi[11] = 0x000e0204;
        vi[12] = 0x200;
        vi[13] = 0x400;
    }

    if (probe >= RDP_READ) {
        if ((probe == RDP_READ && (mi[2] & 0x20)) ||
            (probe == AI_READ && (mi[2] & 4)) ||
            (probe == PI_READ && (pi[4] & 4)) ||
            (probe == SI_READ && ((si[6] & 0x1000) || (mi[2] & 2)))) {
            accu_skip(r, OTHER_MASTER);
            return false;
        }
        saved_flags = probe == RDP_READ ? dp[3] & 7 :
                      probe == PI_READ ? (pi[4] & 8) || (mi[2] & 0x10) : 0;

        if (probe == PI_READ) {
            saved_cursor[0] = pi[0];
            saved_cursor[1] = pi[1];
            volatile const uint32_t *rom = (void *)0xb0000000;
            source_words[0] = rom[0];
            source_words[1] = rom[PI_BYTES / 4 - 1];
        }
        if (probe == SI_READ) {
            saved_cursor[0] = si[0];
            volatile const uint32_t *pif = (void *)0xbfc007c0;
            for (unsigned i = 0; i < 16; ++i) source_words[i] = pif[i];
        }
        owns_contender = true;

        unsigned irq_index = probe == RDP_READ ? 5 : probe == AI_READ ? 2 :
                             probe == PI_READ ? 4 : 1;
        saved_contender_mask = mi[3] & (1u << irq_index);
        contender_mask_clear = 1u << (2 * irq_index);
        mi[3] = contender_mask_clear;
        if (probe == AI_READ) {
            volatile uint32_t *ram = uncached(dma_area);
            for (unsigned i = 0; i < AI_BYTES / 4; ++i) ram[i] = 0;
            ai[4] = 1520;
            ai[5] = 22;
            ai[2] = 1;
        }

        if (probe == RDP_READ) {
            data_cache_hit_writeback_invalidate(fillbuffer, sizeof fillbuffer);
            fill_commands[0] = 0xe9000000;
            fill_commands[1] = 0;
            data_cache_hit_writeback(fill_commands, 8);
            dp[3] = dp_flags(0);
            dp[0] = physical(fill_commands);
            sync_cpu();
            contender_inflight = true;
            dp[1] = physical(fill_commands) + 8;
            if (!drain_contender(probe)) {
                accu_exact(r, 1u << 7, 0);
                return false;
            }
            acknowledge_contender(probe);
            contender_inflight = false;
            const uint32_t commands[] = {
                0xff1001ff, physical(fillbuffer), /* RGBA16, width 512 */
                0xed000000, 0x00800200,         /* Scissor 0,0 .. 512,128 */
                0xef300000, 0,                  /* Fill cycle */
                0xf7000000, FILL_WORD,
                0xf67fc1fc, 0,                  /* Fill 0,0 .. 511,127 */
                0xe9000000, 0,
            };
            for (unsigned i = 0; i < 12; ++i) fill_commands[i] = commands[i];
            data_cache_hit_writeback(fill_commands, sizeof fill_commands);
        }
    }
    return true;
}

/* Populate a verified 64-node ring. All nodes are written through KSEG1;
 * cached aliases are expelled first even when switching layouts/segments. */
static uint32_t prepare_ring(unsigned stride, bool kseg1)
{
    uintptr_t base = (uintptr_t)pool;
    uintptr_t address = kseg1 ? (uintptr_t)uncached(pool) : base;
    for (unsigned i = 0; i < NODES; ++i) {
        uint32_t *p = (void *)(base + i * stride);
        invalidate_word(p);
    }
    sync_cpu();

    for (unsigned i = 0; i < NODES; ++i) {
        volatile uint32_t *p = (void *)((uintptr_t)uncached(pool) + i * stride);
        *p = address + ((i + 1) % NODES) * stride;
    }
    sync_cpu();
    return address;
}

static bool wait_vi_line(unsigned line)
{
    uint32_t start = TICKS_READ();
    for (unsigned i = 0; i < 1048576; ++i) {
        if ((vi[4] & 0x3fe) == line)
            return true;
        if ((uint32_t)(TICKS_READ() - start) > TICKS_FROM_MS(40))
            break;
    }
    return false;
}

/* Return a setup/witness bitmap; elapsed is usable only with no failures. */
static unsigned sample_arm(struct accu_result *r, enum probe probe, unsigned arm, unsigned delay,
                           unsigned line, uint32_t *elapsed)
{
    bool kseg1 = probe >= UNCACHED_LOAD && probe != FETCH_FILL;
    if (probe == UNCACHED_LOAD || probe == STREAM_READ || probe == STORE_DRAIN)
        kseg1 = arm != 0;
    unsigned stride = probe == RAM_STRIDE && arm ? 4096 : 16;
    struct memory_sample s = {
        .data = prepare_ring(stride, kseg1),
        .victim = (uintptr_t)pool + 8192,
        .delay = 0,
        .prep = kseg1 ? MEM_UNCACHED : MEM_HIT,
        .lock = probe == REFRESH_LOAD && arm,
        .busy_address = 0xa4040018,
        .busy_mask = 1,
    };
    void (*run)(struct memory_sample *) = accu_memory_load;

    if (probe == HIT_USE && !arm)
        run = accu_memory_alu;
    if (probe == CLEAN_FILL)
        s.prep = arm ? MEM_MISS : MEM_HIT;
    if (probe == DIRTY_EVICT)
        s.prep = arm ? MEM_DIRTY : MEM_CLEAN;
    if (probe == STREAM_READ || probe == STORE_DRAIN) {
        volatile uint32_t *ram = uncached(pool);
        data_cache_hit_writeback_invalidate(pool, 1024);

        for (unsigned i = 0; i < 256; ++i)
            ram[i] = STREAM_WORD;
        sync_cpu();
        run = probe == STREAM_READ ? accu_memory_read : accu_memory_store;
    }
    if (probe == FETCH_FILL) {
        s.prep = arm;
        s.data = (uintptr_t)fetch_code;
        run = (void (*)(struct memory_sample *))fetch_code;
    }

    if (probe == RDP_READ) { s.busy_address = 0xa410000c; s.busy_mask = 0x160; }
    if (probe == AI_READ) { s.busy_address = 0xa450000c; s.busy_mask = 0x40000000u; }
    if (probe == PI_READ) { s.busy_address = 0xa4600010; s.busy_mask = 1; }
    if (probe == SI_READ) { s.busy_address = 0xa4800018; s.busy_mask = 3; }
    if (probe == SI_READ) run = accu_memory_load_long;
    /* Warm the other runners without launching DMA. The instruction-fill
     * runner warms its full image internally after pausing refresh. */
    if (probe != FETCH_FILL) {
        run(&s);
        if (s.edge_fail)
            return 1u << 6;
    }
    s.delay = delay;
    if (probe == SP_READ || probe == SP_WRITE) {
        if (arm && probe == SP_READ) {
            dmem[0] = ~PATTERN;
            dmem[1023] = ~PATTERN;
        } else if (arm) {
            volatile uint32_t *ram = uncached(dma_area);
            ram[0] = ~PATTERN;
            ram[DMA_BYTES / 4 - 1] = ~PATTERN;
        }
        sp[0] = 0;
        sp[1] = physical(dma_area);
        sync_cpu();
        s.dma = arm ? (probe == SP_READ ? 1 : 2) : 0;
    }

    if (probe >= RDP_READ && arm) {
        volatile uint32_t *ram = uncached(dma_area);
        if (probe == RDP_READ) {
            volatile uint32_t *pixels = uncached(fillbuffer);
            pixels[0] = ~FILL_WORD;
            pixels[512 * 128 / 2 - 1] = ~FILL_WORD;
            dp[0] = physical(fill_commands);
            s.trigger = 0xa4100004;
            s.trigger_value = physical(fill_commands) + sizeof fill_commands;
        } else if (probe == AI_READ) {
            ai[0] = physical(dma_area);
            s.trigger = 0xa4500004;
            s.trigger_value = AI_BYTES;
        } else if (probe == PI_READ) {
            ram[0] = ~source_words[0];
            ram[PI_BYTES / 4 - 1] = ~source_words[1];
            pi[0] = physical(dma_area);
            pi[1] = 0x10000000;
            s.trigger = 0xa460000c;
            s.trigger_value = PI_BYTES - 1;
        } else {
            for (unsigned i = 0; i < 16; ++i) ram[i] = ~source_words[i];
            si[0] = physical(dma_area);
            s.trigger = 0xa4800004;
            s.trigger_value = 0x1fc007c0;
        }
        sync_cpu();
        contender_inflight = true;
    }

    if (probe == VI_READ) {
        /* Suppress the horizontal visible window in the control. Keep the
         * VI enabled so CURRENT continues advancing for scanline matching. */
        if (!vi[0]) {
            vi[9] = 0;
            vi[0] = 0x320e;
            sync_cpu();
        }
        /* H_VIDEO changes during active scanout can wedge VI fetching.
         * Select each arm during vertical blank, before waiting for its
         * matching visible scanline in the next field. */
        if (!wait_vi_line(522))
            return 1u << 0;
        vi[9] = arm ? 0x006c02ec : 0;
        sync_cpu();
        /* Start in the visible area at a matching scanline, after at least
         * one complete line in the selected mode. Line selection sweeps the
         * visible field; the assembly delay sweeps within that line. */
        if (!wait_vi_line(line - 2) || !wait_vi_line(line))
            return 1u << 0;
    }
    if (probe < SP_READ && !accu_refresh_pause(r))
        return 1u << 8;
    run(&s);
    if (probe < SP_READ && !accu_refresh_resume(r))
        return 1u << 8;
    if (s.edge_fail)
        return 1u << 6;
    elapsed[0] = s.elapsed;
    elapsed[1] = s.edge_hi - s.edge_lo;
    elapsed[2] = s.start - s.edge_hi;
    elapsed[3] = s.start - s.edge_lo;

    unsigned failed = 0;
    if (!s.elapsed || s.elapsed > TICKS_FROM_MS(10))
        failed |= 1u << 5;
    bool busy_pre = (s.busy_pre & s.busy_mask) != 0;
    bool busy_post = (s.busy_post & s.busy_mask) != 0;
    bool active = s.dma || s.trigger;
    bool overlap = probe == SI_READ ? busy_pre && !busy_post : busy_pre && busy_post;
    if (active ? !overlap : (busy_pre || busy_post))
        failed |= 1u << 1;

    if (!drain_sp())
        return failed | (1u << 2);
    if (probe == SP_READ && arm && (dmem[0] != PATTERN || dmem[1023] != PATTERN))
        failed |= 1u << 3;
    if (probe == SP_WRITE && arm) {
        volatile const uint32_t *ram = uncached(dma_area);
        if (ram[0] != PATTERN || ram[DMA_BYTES / 4 - 1] != PATTERN)
            failed |= 1u << 3;
    }

    if (probe >= RDP_READ && arm) {
        if (!drain_contender(probe)) return failed | (1u << 7);
        acknowledge_contender(probe);
        contender_inflight = false;
        volatile const uint32_t *ram = uncached(dma_area);
        if (probe == RDP_READ) {
            volatile const uint32_t *pixels = uncached(fillbuffer);
            if (pixels[0] != FILL_WORD || pixels[512 * 128 / 2 - 1] != FILL_WORD)
                failed |= 1u << 3;
        } else if (probe == PI_READ) {
            if (ram[0] != source_words[0] || ram[PI_BYTES / 4 - 1] != source_words[1])
                failed |= 1u << 3;
        } else if (probe == SI_READ) {
            for (unsigned i = 0; i < 16; ++i)
                if (ram[i] != source_words[i]) failed |= 1u << 3;
        }
    }

    if (probe == STREAM_READ) {
        if (s.final != STREAM_WORD)
            failed |= 1u << 4;
    } else if (probe == STORE_DRAIN) {
        if (!kseg1)
            data_cache_hit_writeback_invalidate(pool, 256);
        volatile const uint32_t *ram = uncached(pool);
        for (unsigned i = 0; i < 64; ++i)
            if (ram[i] != MEM_STORE)
                failed |= 1u << 4;
    } else if (probe != FETCH_FILL && s.final != s.data) {
        failed |= 1u << 4;
    }
    return failed;
}

/* Paired Count extrema on the qualified NTSC Expansion Pak fixture. */
static void report_metric(struct accu_result *r, enum probe probe, unsigned metric, uint32_t value)
{
    static const int16_t bounds[PROBE_COUNT][2] = {
        [HIT_USE] = {30, 34}, [CLEAN_FILL] = {1120, 1152}, [DIRTY_EVICT] = {1015, 1064},
        [UNCACHED_LOAD] = {975, 1010}, [STREAM_READ] = {975, 1010}, [STORE_DRAIN] = {416, 444},
        [FETCH_FILL] = {682, 712}, [RAM_STRIDE] = {265, 305},
        [SP_READ] = {815, 1050}, [SP_WRITE] = {875, 1080}, [VI_READ] = {-25, 45},
        [RDP_READ] = {525, 735}, [AI_READ] = {-90, 95}, [PI_READ] = {-90, 110}, [SI_READ] = {-40, 220},
    };

    if ((metric == 4 || metric == 5) && probe != REFRESH_LOAD &&
        get_tv_type() == TV_NTSC && get_memory_size() == 0x800000) {
        accu_exact(r, 0, 0);
        accu_timing_check(r, (int32_t)value, bounds[probe][0], bounds[probe][1]);
    } else {
        accu_observe(r, value);
    }
}

/* Each probe supplies six rows from one sweep in batch mode. The first
 * four report the control and test extrema. Form test minus control within
 * each phase and order before taking the two delta extrema. Subtracting the
 * separate extrema could pair measurements from different phases. See
 * report_metric for which deltas have qualified bounds. */
static void memory_case(struct accu_result *r, enum probe probe, unsigned metric)
{
    if (batch_cohorts && cohorts[probe].valid) {
        *r = cohorts[probe].metrics[metric];
        return;
    }
    if (!claim_memory(r, probe)) {
        remember_failure(probe, r);
        return;
    }

    if (probe == FETCH_FILL)
        accu_install_code(fetch_code, accu_memory_fetch_image,
                          (accu_memory_fetch_image_end - accu_memory_fetch_image) * sizeof(uint32_t));
    if (probe < SP_READ && !accu_refresh_begin(r)) {
        remember_failure(probe, r);
        return;
    }
    int32_t lo[3] = {INT32_MAX, INT32_MAX, INT32_MAX};
    int32_t hi[3] = {INT32_MIN, INT32_MIN, INT32_MIN};

    uint32_t edge_width = 0, phase_lo = UINT32_MAX, phase_hi = 0;
    /* Each phase is measured in BOTH orders. Small delays step by an odd
     * number of CPU cycles (including the two halves of Count). The wider
     * coprime sweep avoids restricting samples to a small refresh window.
     * The batch sample retains both Count halves, tight delays and
     * spread-out anchors from the full CPU-only sweep. */
    static const uint8_t quiet_phases[] = {0, 1, 7, 31, 63, 64, 96, 127};
    const bool compact = batch_cohorts && probe < SP_READ;
    const unsigned phases = compact ? sizeof quiet_phases / sizeof *quiet_phases :
                            probe == VI_READ ? 16 : PHASES;
    for (unsigned n = 0; n < phases; ++n) {
        unsigned phase = compact ? quiet_phases[n] : n * (PHASES / phases);
        unsigned delay = phase < 64 ? phase : ((phase - 64) * 73 + 17) % 2048;
        if (probe == VI_READ)
            delay = n < 8 ? n : ((n - 8) * 293 + 17) % 2048;

        if (probe == REFRESH_LOAD)
            delay = n % 64; /* Stay close to the witnessed edge. */
        if (probe == SI_READ)
            delay = n % 8; /* Launch-to-Count delay stays below one microsecond. */
        unsigned line = 80 + 2 * phase;
        for (unsigned order = 0; order < 2; ++order) {
            uint32_t samples[2][4] = {{0}};
            for (unsigned a = 0; a < 2; ++a) {
                unsigned arm = a ^ order;
                unsigned failed = sample_arm(r, probe, arm, delay, line, samples[arm]);
                if (failed) {
                    accu_exact(r, failed | arm << 8 | n << 16 | order << 24, 0);
                    if (probe < SP_READ)
                        accu_refresh_cleanup(r);
                    remember_failure(probe, r);
                    return;
                }
            }
            if (probe == REFRESH_LOAD) {
                if (samples[1][1] > edge_width) edge_width = samples[1][1];
                if (samples[1][2] < phase_lo) phase_lo = samples[1][2];
                if (samples[1][3] > phase_hi) phase_hi = samples[1][3];
            }
            int32_t values[3] = {samples[0][0], samples[1][0],
                                (int32_t)samples[1][0] - (int32_t)samples[0][0]};
            for (unsigned i = 0; i < 3; ++i) {
                if (values[i] < lo[i]) lo[i] = values[i];
                if (values[i] > hi[i]) hi[i] = values[i];
            }
        }
    }
    /* A failed restoration invalidates the whole measured cohort too. */
    if (probe < SP_READ) {
        accu_refresh_cleanup(r);
        if (r->kind == ACCU_DIFFERENT) {
            remember_failure(probe, r);
            return;
        }
    }
    /* One cohort supplies all extrema and paired deltas in a full batch.
     * Explicit RUN requests reset reuse and measure a fresh cohort. */
    uint32_t values[] = {lo[0], hi[0], lo[1], hi[1], lo[2], hi[2],
                         edge_width, phase_lo, phase_hi};
    if (batch_cohorts) {
        for (unsigned i = 0; i < 9; ++i)
            report_metric(&cohorts[probe].metrics[i], probe, i, values[i]);
        cohorts[probe].valid = true;
    }
    report_metric(r, probe, metric, values[metric]);
}

#define MEMORY_PROBES(X) \
    X(900, HIT_USE, "dc-hit-use") \
    X(906, CLEAN_FILL, "dc-clean-fill") \
    X(912, DIRTY_EVICT, "dc-dirty-evict") \
    X(918, UNCACHED_LOAD, "uncached-load") \
    X(924, STREAM_READ, "stream-read") \
    X(930, STORE_DRAIN, "store-drain") \
    X(936, FETCH_FILL, "ic-fill") \
    X(942, RAM_STRIDE, "ram-stride") \
    X(948, SP_READ, "sp-read-load") \
    X(954, SP_WRITE, "sp-write-load") \
    X(960, VI_READ, "vi-load") \
    X(966, REFRESH_LOAD, "refresh-load") \
    X(975, RDP_READ, "rdp-load") \
    X(981, AI_READ, "ai-load") \
    X(987, PI_READ, "pi-load") \
    X(993, SI_READ, "si-load")

#define DEFINE_PROBE(id, probe, label) \
    static void mem_##id##_cmin(struct accu_result *r) { memory_case(r, probe, 0); } \
    static void mem_##id##_cmax(struct accu_result *r) { memory_case(r, probe, 1); } \
    static void mem_##id##_tmin(struct accu_result *r) { memory_case(r, probe, 2); } \
    static void mem_##id##_tmax(struct accu_result *r) { memory_case(r, probe, 3); } \
    static void mem_##id##_dmin(struct accu_result *r) { memory_case(r, probe, 4); } \
    static void mem_##id##_dmax(struct accu_result *r) { memory_case(r, probe, 5); }
MEMORY_PROBES(DEFINE_PROBE)
#undef DEFINE_PROBE

static void refresh_width(struct accu_result *r) { memory_case(r, REFRESH_LOAD, 6); }
static void refresh_phase_lo(struct accu_result *r) { memory_case(r, REFRESH_LOAD, 7); }
static void refresh_phase_hi(struct accu_result *r) { memory_case(r, REFRESH_LOAD, 8); }

#include "contention/idle_ring.inc"

#define PROBE_ROWS(id, probe, label) \
    ACCU_OBSERVATION(id, "mem." label ".control.min", mem_##id##_cmin, .emit = accu_memory_report), \
    ACCU_OBSERVATION(id+1, "mem." label ".control.max", mem_##id##_cmax, .emit = accu_memory_report), \
    ACCU_OBSERVATION(id+2, "mem." label ".test.min", mem_##id##_tmin, .emit = accu_memory_report), \
    ACCU_OBSERVATION(id+3, "mem." label ".test.max", mem_##id##_tmax, .emit = accu_memory_report), \
    ACCU_OBSERVATION(id+4, "mem." label ".delta.min", mem_##id##_dmin, .emit = accu_memory_report), \
    ACCU_OBSERVATION(id+5, "mem." label ".delta.max", mem_##id##_dmax, .emit = accu_memory_report),
void accu_memory_report(unsigned, const struct accu_result *, struct text_chunk *, accu_text_line);

const struct accu_test_service service_858 = {
    .order = 10, .batch = accu_memory_batch
};

const struct accu_test_meta accu_meta_858 = {
    .service = &service_858,
    .parameters = &accu_cpu_copy64_parameters,
};

ACCU_TEST_TABLE(accu_memory_tests) = {
    {900, "mem." "dc-hit-use" ".control.min", mem_900_cmin, 1, .emit = accu_memory_report, .flags = ACCU_TEST_QUIET | ACCU_TEST_SLOW},
    {900 +1, "mem." "dc-hit-use" ".control.max", mem_900_cmax, 1, .emit = accu_memory_report, .flags = ACCU_TEST_QUIET | ACCU_TEST_SLOW},
    {900 +2, "mem." "dc-hit-use" ".test.min", mem_900_tmin, 1, .emit = accu_memory_report, .flags = ACCU_TEST_QUIET | ACCU_TEST_SLOW},
    {900 +3, "mem." "dc-hit-use" ".test.max", mem_900_tmax, 1, .emit = accu_memory_report, .flags = ACCU_TEST_QUIET | ACCU_TEST_SLOW},
    {900 +4, "mem." "dc-hit-use" ".delta.min", mem_900_dmin, .emit = accu_memory_report, .flags = ACCU_TEST_QUIET | ACCU_TEST_SLOW},
    {900 +5, "mem." "dc-hit-use" ".delta.max", mem_900_dmax, .emit = accu_memory_report, .flags = ACCU_TEST_QUIET | ACCU_TEST_SLOW},
    {906, "mem." "dc-clean-fill" ".control.min", mem_906_cmin, 1, .emit = accu_memory_report, .flags = ACCU_TEST_QUIET | ACCU_TEST_SLOW},
    {906 +1, "mem." "dc-clean-fill" ".control.max", mem_906_cmax, 1, .emit = accu_memory_report, .flags = ACCU_TEST_QUIET | ACCU_TEST_SLOW},
    {906 +2, "mem." "dc-clean-fill" ".test.min", mem_906_tmin, 1, .emit = accu_memory_report, .flags = ACCU_TEST_QUIET | ACCU_TEST_SLOW},
    {906 +3, "mem." "dc-clean-fill" ".test.max", mem_906_tmax, 1, .emit = accu_memory_report, .flags = ACCU_TEST_QUIET | ACCU_TEST_SLOW},
    {906 +4, "mem." "dc-clean-fill" ".delta.min", mem_906_dmin, .emit = accu_memory_report, .flags = ACCU_TEST_QUIET | ACCU_TEST_SLOW},
    {906 +5, "mem." "dc-clean-fill" ".delta.max", mem_906_dmax, .emit = accu_memory_report, .flags = ACCU_TEST_QUIET | ACCU_TEST_SLOW},
    {912, "mem." "dc-dirty-evict" ".control.min", mem_912_cmin, 1, .emit = accu_memory_report, .flags = ACCU_TEST_QUIET | ACCU_TEST_SLOW},
    {912 +1, "mem." "dc-dirty-evict" ".control.max", mem_912_cmax, 1, .emit = accu_memory_report, .flags = ACCU_TEST_QUIET | ACCU_TEST_SLOW},
    {912 +2, "mem." "dc-dirty-evict" ".test.min", mem_912_tmin, 1, .emit = accu_memory_report, .flags = ACCU_TEST_QUIET | ACCU_TEST_SLOW},
    {912 +3, "mem." "dc-dirty-evict" ".test.max", mem_912_tmax, 1, .emit = accu_memory_report, .flags = ACCU_TEST_QUIET | ACCU_TEST_SLOW},
    {912 +4, "mem." "dc-dirty-evict" ".delta.min", mem_912_dmin, .emit = accu_memory_report, .flags = ACCU_TEST_QUIET | ACCU_TEST_SLOW},
    {912 +5, "mem." "dc-dirty-evict" ".delta.max", mem_912_dmax, .emit = accu_memory_report, .flags = ACCU_TEST_QUIET | ACCU_TEST_SLOW},
    {918, "mem." "uncached-load" ".control.min", mem_918_cmin, 1, .emit = accu_memory_report, .flags = ACCU_TEST_QUIET},
    {918 +1, "mem." "uncached-load" ".control.max", mem_918_cmax, 1, .emit = accu_memory_report, .flags = ACCU_TEST_QUIET},
    {918 +2, "mem." "uncached-load" ".test.min", mem_918_tmin, 1, .emit = accu_memory_report, .flags = ACCU_TEST_QUIET},
    {918 +3, "mem." "uncached-load" ".test.max", mem_918_tmax, 1, .emit = accu_memory_report, .flags = ACCU_TEST_QUIET},
    {918 +4, "mem." "uncached-load" ".delta.min", mem_918_dmin, .emit = accu_memory_report, .flags = ACCU_TEST_QUIET},
    {918 +5, "mem." "uncached-load" ".delta.max", mem_918_dmax, .emit = accu_memory_report, .flags = ACCU_TEST_QUIET},
    {924, "mem." "stream-read" ".control.min", mem_924_cmin, 1, .emit = accu_memory_report, .flags = ACCU_TEST_QUIET | ACCU_TEST_SLOW},
    {924 +1, "mem." "stream-read" ".control.max", mem_924_cmax, 1, .emit = accu_memory_report, .flags = ACCU_TEST_QUIET | ACCU_TEST_SLOW},
    {924 +2, "mem." "stream-read" ".test.min", mem_924_tmin, 1, .emit = accu_memory_report, .flags = ACCU_TEST_QUIET | ACCU_TEST_SLOW},
    {924 +3, "mem." "stream-read" ".test.max", mem_924_tmax, 1, .emit = accu_memory_report, .flags = ACCU_TEST_QUIET | ACCU_TEST_SLOW},
    {924 +4, "mem." "stream-read" ".delta.min", mem_924_dmin, .emit = accu_memory_report, .flags = ACCU_TEST_QUIET | ACCU_TEST_SLOW},
    {924 +5, "mem." "stream-read" ".delta.max", mem_924_dmax, .emit = accu_memory_report, .flags = ACCU_TEST_QUIET | ACCU_TEST_SLOW},
    {930, "mem." "store-drain" ".control.min", mem_930_cmin, 1, .emit = accu_memory_report, .flags = ACCU_TEST_QUIET | ACCU_TEST_SLOW},
    {930 +1, "mem." "store-drain" ".control.max", mem_930_cmax, 1, .emit = accu_memory_report, .flags = ACCU_TEST_QUIET | ACCU_TEST_SLOW},
    {930 +2, "mem." "store-drain" ".test.min", mem_930_tmin, 1, .emit = accu_memory_report, .flags = ACCU_TEST_QUIET | ACCU_TEST_SLOW},
    {930 +3, "mem." "store-drain" ".test.max", mem_930_tmax, 1, .emit = accu_memory_report, .flags = ACCU_TEST_QUIET | ACCU_TEST_SLOW},
    {930 +4, "mem." "store-drain" ".delta.min", mem_930_dmin, .emit = accu_memory_report, .flags = ACCU_TEST_QUIET | ACCU_TEST_SLOW},
    {930 +5, "mem." "store-drain" ".delta.max", mem_930_dmax, .emit = accu_memory_report, .flags = ACCU_TEST_QUIET | ACCU_TEST_SLOW},
    {936, "mem." "ic-fill" ".control.min", mem_936_cmin, 1, .emit = accu_memory_report, .flags = ACCU_TEST_QUIET},
    {936 +1, "mem." "ic-fill" ".control.max", mem_936_cmax, 1, .emit = accu_memory_report, .flags = ACCU_TEST_QUIET},
    {936 +2, "mem." "ic-fill" ".test.min", mem_936_tmin, 1, .emit = accu_memory_report, .flags = ACCU_TEST_QUIET},
    {936 +3, "mem." "ic-fill" ".test.max", mem_936_tmax, 1, .emit = accu_memory_report, .flags = ACCU_TEST_QUIET},
    {936 +4, "mem." "ic-fill" ".delta.min", mem_936_dmin, .emit = accu_memory_report, .flags = ACCU_TEST_QUIET},
    {936 +5, "mem." "ic-fill" ".delta.max", mem_936_dmax, .emit = accu_memory_report, .flags = ACCU_TEST_QUIET},
    {942, "mem." "ram-stride" ".control.min", mem_942_cmin, 1, .emit = accu_memory_report, .flags = ACCU_TEST_QUIET},
    {942 +1, "mem." "ram-stride" ".control.max", mem_942_cmax, 1, .emit = accu_memory_report, .flags = ACCU_TEST_QUIET},
    {942 +2, "mem." "ram-stride" ".test.min", mem_942_tmin, 1, .emit = accu_memory_report, .flags = ACCU_TEST_QUIET},
    {942 +3, "mem." "ram-stride" ".test.max", mem_942_tmax, 1, .emit = accu_memory_report, .flags = ACCU_TEST_QUIET},
    {942 +4, "mem." "ram-stride" ".delta.min", mem_942_dmin, .emit = accu_memory_report, .flags = ACCU_TEST_QUIET},
    {942 +5, "mem." "ram-stride" ".delta.max", mem_942_dmax, .emit = accu_memory_report, .flags = ACCU_TEST_QUIET},
    {948, "mem." "sp-read-load" ".control.min", mem_948_cmin, 1, .emit = accu_memory_report, .flags = ACCU_TEST_QUIET},
    {948 +1, "mem." "sp-read-load" ".control.max", mem_948_cmax, 1, .emit = accu_memory_report, .flags = ACCU_TEST_QUIET},
    {948 +2, "mem." "sp-read-load" ".test.min", mem_948_tmin, 1, .emit = accu_memory_report, .flags = ACCU_TEST_QUIET},
    {948 +3, "mem." "sp-read-load" ".test.max", mem_948_tmax, 1, .emit = accu_memory_report, .flags = ACCU_TEST_QUIET},
    {948 +4, "mem." "sp-read-load" ".delta.min", mem_948_dmin, .emit = accu_memory_report, .flags = ACCU_TEST_QUIET},
    {948 +5, "mem." "sp-read-load" ".delta.max", mem_948_dmax, .emit = accu_memory_report, .flags = ACCU_TEST_QUIET},
    {954, "mem." "sp-write-load" ".control.min", mem_954_cmin, 1, .emit = accu_memory_report, .flags = ACCU_TEST_QUIET},
    {954 +1, "mem." "sp-write-load" ".control.max", mem_954_cmax, 1, .emit = accu_memory_report, .flags = ACCU_TEST_QUIET},
    {954 +2, "mem." "sp-write-load" ".test.min", mem_954_tmin, 1, .emit = accu_memory_report, .flags = ACCU_TEST_QUIET},
    {954 +3, "mem." "sp-write-load" ".test.max", mem_954_tmax, 1, .emit = accu_memory_report, .flags = ACCU_TEST_QUIET},
    {954 +4, "mem." "sp-write-load" ".delta.min", mem_954_dmin, .emit = accu_memory_report, .flags = ACCU_TEST_QUIET},
    {954 +5, "mem." "sp-write-load" ".delta.max", mem_954_dmax, .emit = accu_memory_report, .flags = ACCU_TEST_QUIET},
    {960, "mem." "vi-load" ".control.min", mem_960_cmin, 1, .emit = accu_memory_report, .flags = ACCU_TEST_QUIET | ACCU_TEST_SLOW},
    {960 +1, "mem." "vi-load" ".control.max", mem_960_cmax, 1, .emit = accu_memory_report, .flags = ACCU_TEST_QUIET | ACCU_TEST_SLOW},
    {960 +2, "mem." "vi-load" ".test.min", mem_960_tmin, 1, .emit = accu_memory_report, .flags = ACCU_TEST_QUIET | ACCU_TEST_SLOW},
    {960 +3, "mem." "vi-load" ".test.max", mem_960_tmax, 1, .emit = accu_memory_report, .flags = ACCU_TEST_QUIET | ACCU_TEST_SLOW},
    {960 +4, "mem." "vi-load" ".delta.min", mem_960_dmin, .emit = accu_memory_report, .flags = ACCU_TEST_QUIET | ACCU_TEST_SLOW},
    {960 +5, "mem." "vi-load" ".delta.max", mem_960_dmax, .emit = accu_memory_report, .flags = ACCU_TEST_QUIET | ACCU_TEST_SLOW},
    {966, "mem." "refresh-load" ".control.min", mem_966_cmin, 1, .emit = accu_memory_report, .flags = ACCU_TEST_QUIET},
    {966 +1, "mem." "refresh-load" ".control.max", mem_966_cmax, 1, .emit = accu_memory_report, .flags = ACCU_TEST_QUIET},
    {966 +2, "mem." "refresh-load" ".test.min", mem_966_tmin, 1, .emit = accu_memory_report, .flags = ACCU_TEST_QUIET},
    {966 +3, "mem." "refresh-load" ".test.max", mem_966_tmax, 1, .emit = accu_memory_report, .flags = ACCU_TEST_QUIET},
    {966 +4, "mem." "refresh-load" ".delta.min", mem_966_dmin, 1, .emit = accu_memory_report, .flags = ACCU_TEST_QUIET},
    {966 +5, "mem." "refresh-load" ".delta.max", mem_966_dmax, 1, .emit = accu_memory_report, .flags = ACCU_TEST_QUIET},
    {975, "mem." "rdp-load" ".control.min", mem_975_cmin, 1, .emit = accu_memory_report, .flags = ACCU_TEST_QUIET},
    {975 +1, "mem." "rdp-load" ".control.max", mem_975_cmax, 1, .emit = accu_memory_report, .flags = ACCU_TEST_QUIET},
    {975 +2, "mem." "rdp-load" ".test.min", mem_975_tmin, 1, .emit = accu_memory_report, .flags = ACCU_TEST_QUIET},
    {975 +3, "mem." "rdp-load" ".test.max", mem_975_tmax, 1, .emit = accu_memory_report, .flags = ACCU_TEST_QUIET},
    {975 +4, "mem." "rdp-load" ".delta.min", mem_975_dmin, .emit = accu_memory_report, .flags = ACCU_TEST_QUIET},
    {975 +5, "mem." "rdp-load" ".delta.max", mem_975_dmax, .emit = accu_memory_report, .flags = ACCU_TEST_QUIET},
    {981, "mem." "ai-load" ".control.min", mem_981_cmin, 1, .emit = accu_memory_report, .flags = ACCU_TEST_QUIET},
    {981 +1, "mem." "ai-load" ".control.max", mem_981_cmax, 1, .emit = accu_memory_report, .flags = ACCU_TEST_QUIET},
    {981 +2, "mem." "ai-load" ".test.min", mem_981_tmin, 1, .emit = accu_memory_report, .flags = ACCU_TEST_QUIET},
    {981 +3, "mem." "ai-load" ".test.max", mem_981_tmax, 1, .emit = accu_memory_report, .flags = ACCU_TEST_QUIET},
    {981 +4, "mem." "ai-load" ".delta.min", mem_981_dmin, .emit = accu_memory_report, .flags = ACCU_TEST_QUIET},
    {981 +5, "mem." "ai-load" ".delta.max", mem_981_dmax, .emit = accu_memory_report, .flags = ACCU_TEST_QUIET},
    {987, "mem." "pi-load" ".control.min", mem_987_cmin, 1, .emit = accu_memory_report, .flags = ACCU_TEST_QUIET | ACCU_TEST_SLOW},
    {987 +1, "mem." "pi-load" ".control.max", mem_987_cmax, 1, .emit = accu_memory_report, .flags = ACCU_TEST_QUIET | ACCU_TEST_SLOW},
    {987 +2, "mem." "pi-load" ".test.min", mem_987_tmin, 1, .emit = accu_memory_report, .flags = ACCU_TEST_QUIET | ACCU_TEST_SLOW},
    {987 +3, "mem." "pi-load" ".test.max", mem_987_tmax, 1, .emit = accu_memory_report, .flags = ACCU_TEST_QUIET | ACCU_TEST_SLOW},
    {987 +4, "mem." "pi-load" ".delta.min", mem_987_dmin, .emit = accu_memory_report, .flags = ACCU_TEST_QUIET | ACCU_TEST_SLOW},
    {987 +5, "mem." "pi-load" ".delta.max", mem_987_dmax, .emit = accu_memory_report, .flags = ACCU_TEST_QUIET | ACCU_TEST_SLOW},
    {993, "mem." "si-load" ".control.min", mem_993_cmin, 1, .emit = accu_memory_report, .flags = ACCU_TEST_QUIET | ACCU_TEST_SLOW},
    {993 +1, "mem." "si-load" ".control.max", mem_993_cmax, 1, .emit = accu_memory_report, .flags = ACCU_TEST_QUIET | ACCU_TEST_SLOW},
    {993 +2, "mem." "si-load" ".test.min", mem_993_tmin, 1, .emit = accu_memory_report, .flags = ACCU_TEST_QUIET | ACCU_TEST_SLOW},
    {993 +3, "mem." "si-load" ".test.max", mem_993_tmax, 1, .emit = accu_memory_report, .flags = ACCU_TEST_QUIET | ACCU_TEST_SLOW},
    {993 +4, "mem." "si-load" ".delta.min", mem_993_dmin, .emit = accu_memory_report, .flags = ACCU_TEST_QUIET | ACCU_TEST_SLOW},
    {993 +5, "mem." "si-load" ".delta.max", mem_993_dmax, .emit = accu_memory_report, .flags = ACCU_TEST_QUIET | ACCU_TEST_SLOW},
    {972, "mem.refresh.edge-width.max", refresh_width, 1, .emit = accu_memory_report, .flags = ACCU_TEST_QUIET},
    {973, "mem.refresh.start-phase.min", refresh_phase_lo, 1, .emit = accu_memory_report, .flags = ACCU_TEST_QUIET},
    {974, "mem.refresh.start-phase.max", refresh_phase_hi, 1, .emit = accu_memory_report, .flags = ACCU_TEST_QUIET},
    {CPU_COPY64_ID, "mem.cached-ld-copy64", accu_cpu_copy64_case, .expansion = 1, .emit = accu_memory_report, .flags = ACCU_TEST_QUIET | ACCU_TEST_SLOW, .meta = &accu_meta_858},
    {IDLE_RING_ID, "mem.idle-ring-refresh-period (Count)", idle_ring_case,
     .flags = ACCU_TEST_QUIET, .meta = &idle_ring_meta},
    {0},
};
#undef PROBE_ROWS

void accu_memory_report(unsigned id, const struct accu_result *r, struct text_chunk *chunk, accu_text_line line)
{
    if (r->kind == ACCU_SKIPPED || r->kind == ACCU_PENDING)
        return;
    accu_cpu_copy64_emit(id, chunk, line);
}
