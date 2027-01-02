#include "cpu/cpu_rsp_timing.h"
#include "device_overlap.h"
#include "probe_capture.h"
#include "rsp/dmem_bandwidth.h"
#include "rdp/rdp_test.h"
#include "scratch_code.h"
#include "test_policy.h"
#include <stddef.h>
#include "rdp/rdp_vi.h"
#include "rdram_fixtures.h"

#include <inttypes.h>
#include <rdk.h>
#include <string.h>

enum { QUIET, VI_ONLY, RDP_ONLY, RDP_ORIGINAL_CPU, BW_CONTEXTS };
enum { PARKED_DMA, READ_DMA, READ_IDLE, ARMS, REPEATS = 4, PHASE = 192 };
static const uint32_t read_value = 0xb58327e1u;
#define read_words ACCU_SCRATCH_ARRAY(bandwidth_reads, uint32_t)
ACCU_SCRATCH_CHECK(bandwidth_reads, (1024) * sizeof(uint32_t), 64);
#define ORIGINAL_READ_WORDS (ACCU_EXPANSION_CPU_PAGE + 0x840u)
static volatile uint32_t *const bw_sp = (void *)0xa4040000;
static volatile uint32_t *const bw_vi = (void *)0xa4400000;
static volatile uint32_t *const bw_ai = (void *)0xa4500004;

struct bw_edge {
    uint32_t lo, hi, status, mem, dram_before, dram_after, vi, dpc, current, mi;
};

struct bw_sample {
    struct bw_edge before, after;
    uint32_t elapsed, loads, checksum, failed;
    int32_t bytes_lo, bytes_hi;
};

struct bw_trace {
    struct dmem_bw_geometry geometry;
    uint32_t count, vi_control, h_start, dp_end, cpu;
    struct bw_sample sample[REPEATS][ARMS];
};

static struct bw_trace bw_traces[BW_CONTEXTS];
static uint32_t saved_vi[14];
static bool dp_owned, sp_owned, vi_owned, dp_pending;

extern uint32_t accu_cpu_rsp_uncached(volatile const uint32_t *, uint32_t *, uint32_t *);
extern uint32_t accu_cpu_rsp_parked(void);

extern const uint32_t accu_cpu_rsp_vi[], accu_cpu_rsp_vi_end[];
typedef unsigned vi_window(struct bw_sample *, const void *, unsigned, void *);
ACCU_SCRATCH_BEFORE(paced_scanout, cache_pressure_code);
ACCU_SCRATCH_BEFORE(cache_pressure_code, rsp_progress_source);
_Static_assert(sizeof(struct bw_edge) == 40 && offsetof(struct bw_edge, vi) == 24 &&
               offsetof(struct bw_sample, elapsed) == 80 && offsetof(struct bw_sample, checksum) == 88 &&
               sizeof(struct bw_sample) == 104 && PHASE == 192 && READ_IDLE == 2 && PARKED_DMA == 0,
               "VI cursor sampler layout");

static void restore(void)
{
    if (vi_owned)
        accu_vi_stop_scanout();
    if (sp_owned)
        accu_overlap_sp_restore();
    if (dp_owned) {
        if (dp_pending && !accu_rdp_wait_dp())
            dpc[DPC_STATUS] = 0x20;
        accu_rdp_restore();
    }

    if (vi_owned) {
        for (unsigned i = 1; i < 14; ++i)
            if (i != 4)
                bw_vi[i] = saved_vi[i];
        bw_vi[0] = saved_vi[0];
        dma_barrier();
    }
}

static bool setup_vi(const struct dmem_bw_video *v, bool visible, bool match_ntsc_line_period)
{
    uint32_t mode[14] = {
        0x13016, v->scanout, 320, 1023, 0, 0x03e52239, 0x20d, 0xc15, 0x0c150c15,
        visible ? 0x006c02ec : 0, 0x002501ff, 0x000e0204, 0x200, 0x400,
    };
    if (match_ntsc_line_period && get_tv_type() == TV_PAL) {
        /* Keep the Count-based contention checkpoint on the same line.
         * Scale the horizontal period by the PAL/NTSC VI clock ratio. */
        mode[7] = 3155;
        mode[8] = 3155u << 16 | 3155;
    }
    for (unsigned i = 0; i < 14; ++i)
        saved_vi[i] = bw_vi[i];
    vi_owned = true;
    bw_vi[0] = 0;
    for (unsigned i = 1; i < 14; ++i)
        if (i != 4)
            bw_vi[i] = mode[i];

    if (visible)
        return accu_vi_start_scanout(mode[0], mode[9], mode[10]);
    bw_vi[0] = mode[0];
    dma_barrier();
    return true;
}

static bool wait_line(unsigned line)
{
    uint32_t start = TICKS_READ();
    do {
        if ((bw_vi[4] & 0x3feu) == line)
            return true;
    } while ((uint32_t)(TICKS_READ() - start) < TICKS_FROM_MS(40));
    return false;
}

static struct bw_edge edge(uint32_t origin)
{
    struct bw_edge e;
    e.lo = TICKS_READ() - origin;
    e.vi = bw_vi[4];
    e.status = bw_sp[4];
    e.dram_before = bw_sp[1];
    e.mem = bw_sp[0];
    e.dram_after = bw_sp[1];
    e.dpc = dpc[DPC_STATUS];
    e.current = dpc[DPC_CURRENT];
    e.mi = *mi_interrupt;
    e.hi = TICKS_READ() - origin;
    return e;
}

static int32_t position(const struct dmem_bw_geometry *g, uint32_t cursor)
{
    if (cursor < g->source || cursor >= g->source + g->span || (cursor & 7))
        return -1;
    uint32_t offset = cursor - g->source;
    unsigned slot = offset % g->stride;
    return slot <= g->width ? (int32_t)(offset / g->stride * g->width + slot) : -1;
}

static bool cursor(const struct dmem_bw_geometry *g, const struct bw_edge *e,
                   int32_t *first, int32_t *last)
{
    *first = position(g, e->dram_before);
    *last = position(g, e->dram_after);
    return (e->status & 0xcu) == 4 && *first >= 0 && *last >= *first &&
           e->mem < g->width && ((e->mem - (uint32_t)*first) & (g->width - 1)) <= (uint32_t)(*last - *first);
}

static bool sample(struct bw_sample *s, const struct dmem_bw_geometry *g,
                   const struct dmem_bw_video *v, unsigned context, unsigned arm,
                   const uint32_t *cpu)
{
    const bool renders = context >= RDP_ONLY;
    const bool running = arm != READ_IDLE;
    s->bytes_lo = s->bytes_hi = -1;
    accu_dmem_bw_reset();
    if (renders)
        accu_dmem_bw_dp_reset();

    if (context == VI_ONLY) {
        void *const entry = ACCU_SCRATCH(cache_pressure_code);
        const unsigned opening = ((vi_window *)entry)(s, UncachedAddr(cpu), arm, entry);
        if (!opening) {
            s->failed = 1;
            return false;
        }
        if (s->before.lo - 512 > 4 || opening - 768 > 4 || s->after.lo - 12900 > 4)
            s->failed |= 1u << 1;
    } else {
        if (!wait_line(PHASE - 2) || !wait_line(PHASE)) {
            s->failed = 1;
            return false;
        }

        if (renders) {
            dpc[DPC_START] = v->start;
            dma_barrier();
            dp_pending = true;
            dpc[DPC_END] = v->end;
            dma_barrier();
        }
        uint32_t origin = TICKS_READ();
        if (running)
            accu_dmem_bw_start();

        while ((uint32_t)(TICKS_READ() - origin) < 512) {}
        s->before = edge(origin);
        if (arm == PARKED_DMA)
            s->elapsed = accu_cpu_rsp_parked();
        else
            s->loads = accu_cpu_rsp_uncached(UncachedAddr(cpu), &s->elapsed, &s->checksum);
        s->after = edge(origin);

    }

    if ((s->before.vi & 0x3feu) != PHASE ||
        (s->after.vi & 0x3feu) < PHASE + 4 || (s->after.vi & 0x3feu) > PHASE + 12)
        s->failed |= 1u << 1;
    if (s->elapsed < CPU_RSP_BEAM_BUDGET || s->elapsed > CPU_RSP_BEAM_BUDGET + 256 ||
        (arm != PARKED_DMA && (!s->loads || s->checksum != (s->loads & 1 ? read_value : 0))))
        s->failed |= 1u << 2;
    if (running) {
        int32_t start_lo, start_hi, end_lo, end_hi;
        if (cursor(g, &s->before, &start_lo, &start_hi) &&
            cursor(g, &s->after, &end_lo, &end_hi) && end_lo > start_hi) {
            s->bytes_lo = end_lo - start_hi;
            s->bytes_hi = end_hi - start_lo;
        } else {
            s->failed |= 1u << 3;
        }
    } else if ((s->before.status & 0xf) != 1 || (s->after.status & 0xf) != 1 ||
               s->before.dram_before != s->after.dram_after || s->before.mem != s->after.mem) {
        s->failed |= 1u << 4;
    }

    if (renders) {
        if (((s->before.mi | s->after.mi) & MI_DP) ||
            !(s->before.dpc & (DPC_BUSY | 0x20)) || !(s->after.dpc & (DPC_BUSY | 0x20)))
            s->failed |= 1u << 5;
    } else if (((s->before.dpc | s->after.dpc) & DPC_BUSY) ||
               ((s->before.mi | s->after.mi) & MI_DP)) {
        s->failed |= 1u << 5;
    }
    bool sp_done = accu_dmem_bw_finish(g, running);

    if (!sp_done)
        s->failed |= 1u << 6;
    if (renders) {
        if (!accu_rdp_wait_dp()) {
            s->failed |= 1u << 7;
            return false;
        }
        *mi_mode = 0x800;
        dma_barrier();
        dp_pending = false;

        if (dpc[DPC_CURRENT] != v->end || !accu_dmem_bw_dp_payload() || (*mi_interrupt & MI_DP))
            s->failed |= 1u << 7;
    }
    return sp_done;
}

static uint32_t timing_failures(const struct bw_trace *t, unsigned context)
{
    /* N64 paired bands in CPU loads and DMA bytes per window. */
    static const struct {
        int32_t cpu_lo, cpu_hi, dma_lo, dma_hi;
    } bands[] = {
        {-230, -208, -28500, -22000},
        {-200, -160, -27500, -20500},
        {-130, -100, -29000, -21500},
        {-230, -205, -29000, -21500},
    };
    uint32_t failed = 0;

    for (unsigned r = 0; r < REPEATS; ++r) {
        const struct bw_sample *s = t->sample[r];
        const int32_t cpu = (int32_t)s[READ_DMA].loads - (int32_t)s[READ_IDLE].loads;
        if (!accu_timing_in_range(cpu, bands[context].cpu_lo, bands[context].cpu_hi))
            failed |= 1u << 25;
        /* Subtract the cursors within one reciprocal visit. VI can move
         * several parcels across a read, so retain both feasible endpoints.
         * The other arms use a doubled midpoint to keep half bytes. */
        const int32_t lo = s[READ_DMA].bytes_lo - s[PARKED_DMA].bytes_hi;
        const int32_t hi = s[READ_DMA].bytes_hi - s[PARKED_DMA].bytes_lo;
        const bool dma_ok = context == VI_ONLY ?
            accu_timing_overlaps(lo, hi, bands[context].dma_lo, bands[context].dma_hi) :
            accu_timing_in_range(lo + hi, 2 * bands[context].dma_lo, 2 * bands[context].dma_hi);
        if (!dma_ok)
            failed |= 1u << 26;
    }
    return failed;
}

enum {
    ADMIT_ACTIVE = 1u << 27,
    ADMIT_IDLE = 1u << 28,
    ADMIT_PROBE = 1u << 29,
};
static void reset_admission(void);
static uint32_t admission_start(void);
static uint32_t measure_admission(const struct bw_trace *, const struct dmem_bw_video *);
static void emit_admission(struct text_chunk *, dmem_bw_text_line);

/* The local DMA address wraps within DMEM. Compare the same transfer under each
 * traffic mix, checking the data path before interpreting the change in elapsed
 * time as contention. */
static void bandwidth_case(struct accu_result *result, unsigned context)
{
    accu_timing_relative();
    dp_owned = sp_owned = vi_owned = dp_pending = false;
    struct bw_trace *t = &bw_traces[context];
    *t = (struct bw_trace){0};
    if (context == RDP_ONLY)
        reset_admission();
    uint32_t *const cpu = context == RDP_ORIGINAL_CPU ?
        accu_expansion_workspace(ORIGINAL_READ_WORDS, sizeof read_words) : read_words;

    if (!cpu) {
        accu_skip(result, 2);
        return;
    }
    if (*bw_ai || (bw_ai[2] & 0xc0000000u)) {
        accu_skip(result, 1);
        return;
    }
    if (!accu_rdp_claim(result))
        return;
    dp_owned = true;
    accu_on_cleanup(restore);

    if (!accu_overlap_sp_claim(result))
        return;
    sp_owned = true;
    accu_on_cleanup(restore);
    uint32_t sr;
    __asm__ volatile("mfc0 %0,$12" : "=r"(sr));
    __asm__ volatile("mtc0 %0,$12; nop; nop; nop" :: "r"(sr & ~1u) : "memory");
    if (!accu_dmem_bw_prepare(&t->geometry)) {
        accu_exact(result, 1, 0);
        return;
    }

    if (context == VI_ONLY) {
        const size_t size = (accu_cpu_rsp_vi_end - accu_cpu_rsp_vi) * sizeof(uint32_t);
        if (size > ACCU_cache_pressure_code_BYTES) {
            accu_exact(result, 1, 0);
            return;
        }
        accu_install_code(ACCU_SCRATCH(cache_pressure_code), accu_cpu_rsp_vi, size);
    }
    struct dmem_bw_video v;
    accu_dmem_bw_video(&v, context == VI_ONLY, context >= RDP_ONLY);

    for (unsigned i = 0; i < sizeof read_words / sizeof *read_words; ++i)
        cpu[i] = read_value;
    data_cache_hit_writeback_invalidate(cpu, sizeof read_words);
    t->cpu = (uintptr_t)cpu & 0x1fffffffu;
    if (!setup_vi(&v, context == VI_ONLY, false) || !wait_line(2) || !wait_line(0) ||
        !wait_line(2) || !wait_line(0)) {
        accu_exact(result, 1, 0);
        return;
    }
    t->vi_control = bw_vi[0];
    t->h_start = bw_vi[9];
    t->dp_end = v.end;

    uint32_t failed = 0;
    for (unsigned r = 0; r < REPEATS; ++r) {
        for (unsigned i = 0; i < ARMS; ++i) {
            unsigned arm = (i + r) % ARMS;
            struct bw_sample *s = &t->sample[r][arm];
            bool drained = sample(s, &t->geometry, &v, context, arm, cpu);
            t->count = r + 1;
            failed |= s->failed << (arm * 8);
            if (!drained) {
                accu_exact_scored(result, failed, (1u << 25) | (1u << 26));
                return;
            }
        }
    }

    if (t->vi_control != 0x13016 || t->h_start != (context == VI_ONLY ? 0x006c02ec : 0))
        failed |= 1u << 24;
    if (!failed)
        failed = timing_failures(t, context);
    if (context == RDP_ONLY)
        failed |= measure_admission(t, &v);
    accu_exact_scored(result, failed, (1u << 25) | (1u << 26));
}

static void bw_quiet(struct accu_result *r) { bandwidth_case(r, QUIET); }
static void bw_vi_only(struct accu_result *r) { bandwidth_case(r, VI_ONLY); }
static void bw_rdp_only(struct accu_result *r) { bandwidth_case(r, RDP_ONLY); }
static void bw_rdp_original_cpu(struct accu_result *r) { bandwidth_case(r, RDP_ORIGINAL_CPU); }

/* Fixed Count milestones give every contender the same CPU observation
 * traffic. DP is offered at the launch beam or run to completion earlier. */
enum {
    MAX_CPU = 1, MAX_DP = 2, MAX_VI = 4, MAX_ARMS = 8, MAX_REPEATS = 2,
    MAX_PACED = 8, MAX_PARK_SP = 16, MAX_RATE_PROFILE = 1, MAX_RATE_ARMS = 6, MAX_SPACING_PROFILE = 2,
    MAX_PROGRESS_SAMPLES = 4, MAX_READ_WORDS = 64,
    MAX_CONTRAST_POINT = 3, MAX_CONTRAST_PHASE = 224,
    MAX_REFRESH_BANK = 0x10000, MAX_REFRESH_ENABLE = 0x20000,
    MAX_DMA_FLAGS = SP_STATUS_DMA_BUSY | SP_STATUS_DMA_FULL,
};
#define max_cpu_words ACCU_SCRATCH_ARRAY(max_cpu_words, uint32_t)
ACCU_SCRATCH_CHECK(max_cpu_words, MAX_READ_WORDS * sizeof(uint32_t), 64);
enum { MAX_FIRST_TARGET = 4096 };
static const uint32_t max_targets[] = {
    MAX_FIRST_TARGET, 12288, 24576, 49152, 81920, 110592, 139264, 196608, 270336,
};
enum { MAX_POINTS = sizeof max_targets / sizeof *max_targets };
enum {
    MAX_SETUP = 1, MAX_ACTIVITY = 2, MAX_PROGRESS = 4, MAX_CPU_DATA = 8,
    MAX_DP_DATA = 16, MAX_TERMINAL = 32, MAX_PAYLOAD = 64,
    MAX_CPU_CONTRAST = 128, MAX_VI_CONTRAST = 256, MAX_PHASE_CONTRAST = 512,
    MAX_CURSOR_BAND = 1024, MAX_LOAD_BAND = 2048, MAX_INTERACTION = 4096,
    MAX_REFRESH = 8192,
};

struct max_edge {
    uint32_t lo, hi, status, status_after, busy, full, mem, dram_before, dram_after, rd, wr;
    uint32_t vi, dpc, current, mi;
    int32_t first, last;
    uint32_t loads, checksum;
};

struct max_trial {
    struct max_edge before, points[MAX_POINTS], final;
    uint32_t h_start, end_lo, end_hi, origin, release_lo, release_hi, pc, first, last, wrong;
    uint32_t drained_lo, drained_hi, drained_mi;
    uint32_t ack, failed;
};

struct max_trace {
    struct dmem_bw_geometry g;
    uint32_t vi_control, dp_start, dp_end, ai_len, ai_status, trials;
    struct max_trial trial[MAX_REPEATS][MAX_ARMS];
    uint32_t profile, points, cpu, train;
    uint32_t ri[MAX_REPEATS][MAX_ARMS][2];
};
static struct max_trace *max_trace;

/* Keep the paced and continuous diagnostic loads at the same PC. */
#define MAX_TRAIN_CODE ACCU_SCRATCH(refresh_field_code)
enum { MAX_TRAIN_BYTES = 0x180 };
ACCU_SCRATCH_CHECK(refresh_field_code, ACCU_refresh_field_code_BYTES, 32);
ACCU_SCRATCH_BEFORE(refresh_field_code, paced_scanout);
extern const uint32_t accu_max_train[], accu_max_train_end[];
typedef void max_train(struct max_edge *, const uint32_t *, uint32_t, unsigned);
struct mds_clock { uint32_t loads, checksum, open, close; };
typedef void mds_train(struct mds_clock *, const uint32_t *, uint32_t, uint32_t);
enum { MDS_IMAGE_BYTES = 0x80 };
_Static_assert(sizeof(struct mds_clock) == 16 && offsetof(struct mds_clock, open) == 8 &&
               offsetof(struct mds_clock, close) == 12, "Spacing sampler clock layout");
_Static_assert((size_t)MAX_TRAIN_BYTES <= ACCU_refresh_field_code_BYTES &&
               offsetof(struct max_edge, loads) == 68 && offsetof(struct max_edge, checksum) == 72 &&
               sizeof(struct max_trial) == 896 && sizeof(struct max_trace) == 14528 &&
               sizeof(struct max_trace) + 8 <= ACCU_probe_packet_BYTES, "Count train and capture layout");

static unsigned max_arm(unsigned profile, unsigned slot)
{
    static const uint8_t rate_arms[MAX_RATE_ARMS] = {
        0, MAX_CPU, MAX_CPU | MAX_PACED, MAX_VI, MAX_VI | MAX_CPU, MAX_VI | MAX_CPU | MAX_PACED,
    };
    return profile ? rate_arms[slot] : slot;
}

static void max_restore(void)
{
    accu_wrapping_imem_restore();
    restore();
}

extern uint32_t wrp_rd_issue[], wrp_dram_after_issue[];

static __attribute__((noipa, section(".text.accu64.after_scopes.final.350.max_cursor")))
void swap_compact_cursor_reads(void)
{
    uint32_t length[2], cursor[2];
    memcpy(length, wrp_rd_issue, sizeof length);
    memcpy(cursor, wrp_dram_after_issue, sizeof cursor);
    accu_install_code(wrp_rd_issue, cursor, sizeof cursor);
    accu_install_code(wrp_dram_after_issue, length, sizeof length);
}

static __attribute__((noipa, section(".text.accu64.after_scopes.final.350.max_cursor")))
void max_restore_compact(void)
{
    max_restore();
    swap_compact_cursor_reads();
}

static __attribute__((noinline, noclone)) void max_edge(struct max_edge *e, uint32_t origin)
{
    /* Preserve the original load/store sequence and register allocation.
       An on-demand cut replaces only instructions at or after its label. */
    register struct max_edge *row asm("$4") = e;
    register uint32_t start asm("$5") = origin;
    asm volatile(
        ".set push\n.set noreorder\n"
        ".macro wrp_read name, reg, port, field\n"
        ".globl wrp_\\name\\()_issue, wrp_\\name\\()_return\n"
        "wrp_\\name\\()_issue:\n"
        "lw \\reg,\\port($2)\n"
        "wrp_\\name\\()_return:\n"
        "sw \\reg,\\field(%0)\n"
        ".endm\n"
        "mfc0 $2,$9\n"
        "subu $2,$2,%1\n"
        "sw $2,0(%0)\n"
        "lui $2,0xa440\n"
        "wrp_read vi,$2,16,44\n"
        "lui $2,0xa404\n"
        "wrp_read status,$3,16,8\n"
        "wrp_read dram_before,$3,4,28\n"
        "wrp_read mem,$3,0,24\n"
        "wrp_read rd,$3,8,36\n"
        "wrp_read wr,$3,12,40\n"
        "wrp_read full,$3,20,20\n"
        "wrp_read busy,$3,24,16\n"
        "wrp_read dram_after,$3,4,32\n"
        "wrp_read status_after,$2,16,12\n"
        "lui $2,0xa410\n"
        "wrp_read dpc,$3,12,48\n"
        "wrp_read current,$2,8,52\n"
        "lui $2,0xa430\n"
        "wrp_read mi,$2,8,56\n"
        ".globl wrp_unmodified_return\n"
        "wrp_unmodified_return:\n"
        "mfc0 $2,$9\n"
        "subu $2,$2,%1\n"
        "sw $2,4(%0)\n"
        ".purgem wrp_read\n"
        ".set pop\n" : : "r"(row), "r"(start) : "$2", "$3", "memory");
    e->first = e->last = -1;
}

static inline __attribute__((always_inline)) bool max_progress(struct max_edge *e,
                                                               const struct dmem_bw_geometry *g)
{
    if ((e->status & MAX_DMA_FLAGS) != SP_STATUS_DMA_BUSY ||
        (e->status_after & MAX_DMA_FLAGS) != SP_STATUS_DMA_BUSY || e->full || e->busy != 1)
        return false;
    const int32_t first = position(g, e->dram_before);
    const int32_t last = position(g, e->dram_after);
    if (first < 0 || last < first || e->mem >= g->width ||
        ((e->mem - (uint32_t)first) & (g->width - 1)) > (uint32_t)(last - first))
        return false;
    e->first = first;
    e->last = last;
    return true;
}

static void max_cpu_until(struct max_edge *e, uint32_t origin, uint32_t target,
                          volatile const uint32_t *read)
{
    for (;;) {
        if ((uint32_t)(TICKS_READ() - origin) >= target)
            return;
        e->checksum ^= read[e->loads & (MAX_READ_WORDS - 1)];
        ++e->loads;
    }
}

static inline bool max_parked(const struct max_edge *e, const struct max_edge *before)
{
    return (e->status & 0xfu) == SP_STATUS_HALTED && (e->status_after & 0xfu) == SP_STATUS_HALTED &&
           !e->busy && !e->full && !(e->mi & 1u) && e->mem == before->mem &&
           e->dram_before == before->dram_before && e->dram_after == before->dram_after &&
           e->rd == before->rd && e->wr == before->wr;
}

static bool max_submit(struct max_trial *t, const struct dmem_bw_video *v, uint32_t origin,
                       bool live)
{
    dpc[DPC_START] = v->start;
    dma_barrier();
    t->end_lo = TICKS_READ() - origin;
    dp_pending = true;
    dpc[DPC_END] = v->end;
    dma_barrier();
    t->end_hi = TICKS_READ() - origin;

    if (live)
        return true;
    do {
        const uint32_t before = TICKS_READ() - origin;
        t->drained_mi = *mi_interrupt;
        if (t->drained_mi & MI_DP) {
            t->drained_hi = TICKS_READ() - origin;
            *mi_mode = 0x800;
            dma_barrier();
            dp_pending = false;
            return true;
        }
        t->drained_lo = before;
    } while (TICKS_READ() - origin < TICKS_FROM_MS(10));
    return false;
}

/* Specialize the CPU workers at compile time. A runtime branch in
   this body changes register allocation in the legacy deadline loop. */
static inline __attribute__((always_inline)) bool max_trial_body(
    struct max_trial *t, const struct dmem_bw_video *v, const struct dmem_bw_geometry *g,
    const uint32_t *words, unsigned arm, unsigned points, const uint32_t *expected, bool train,
    struct mds_clock *clocks, bool warm_before)
{
    const bool live = arm & MAX_DP;
    const bool running = !clocks || !(arm & MAX_PARK_SP);
    const unsigned code_size = clocks ? MDS_IMAGE_BYTES : MAX_TRAIN_BYTES;
    const uint32_t horizontal = arm & MAX_VI ? 0x006c02ec : 0;
    volatile const uint32_t *read = arm & MAX_CPU ? UncachedAddr(words) : words;
    accu_dmem_bw_reset();
    accu_dmem_bw_dp_reset();
    const uint32_t parked_pc = clocks ? *(volatile uint32_t *)0xa4080000 : 0;

    if (train || clocks) {
        for (unsigned offset = 0; offset < code_size; offset += 32) {
            const void *line = (const char *)MAX_TRAIN_CODE + offset;
            asm volatile("cache 0x14,0(%0)" :: "r"(line) : "memory");
        }
    }
    for (unsigned i = 0; i < MAX_READ_WORDS; ++i)
        (void)((volatile const uint32_t *)words)[i];

    if (!wait_line(0))
        goto setup;
    bw_vi[9] = horizontal;
    dma_barrier();
    t->h_start = bw_vi[9];
    if (!wait_line(32))
        goto setup;
    const uint32_t epoch = TICKS_READ();
    if ((!live && !max_submit(t, v, epoch, false)) || !wait_line(PHASE - 2))
        goto setup;
    /* Reuse the live trace slot and sampler while the SP and DPC are
       idle. The scored sample still follows the next VI boundary. */
    if (warm_before)
        max_edge(&t->before, TICKS_READ());
    if (!wait_line(PHASE))
        goto setup;

    if (live && !max_submit(t, v, epoch, true))
        goto setup;

    const uint32_t origin = TICKS_READ();
    t->origin = origin - epoch;
    max_edge(&t->before, origin);
    t->release_lo = TICKS_READ() - origin;
    if (clocks) {
        bw_sp[4] = running; /* Clear HALT or issue a no-op store to the same register. */
        dma_barrier();
    } else {
        accu_dmem_bw_start();
    }
    t->release_hi = TICKS_READ() - origin;

    if (t->h_start != horizontal || (t->before.vi & 0x3feu) != PHASE ||
        (t->before.status & 0xfu) != SP_STATUS_HALTED || (t->before.mi & MI_DP) ||
        !!(t->before.dpc & DPC_BUSY) != live ||
        (!live && t->before.current != v->end))
        t->failed |= MAX_ACTIVITY;

    struct max_edge cpu = {0};
    int32_t previous = 0;
    for (unsigned i = 0; i < points; ++i) {
        struct max_edge *e = &t->points[i];
        uint32_t loads = cpu.loads;
        const uint32_t target = ((const volatile uint32_t *)max_targets)[i];
        if (clocks) {
            struct mds_clock *const c = &clocks[i];
            c->loads = cpu.loads;
            c->checksum = cpu.checksum;
            ((mds_train *)MAX_TRAIN_CODE)(c, (const uint32_t *)read, t->release_lo + target, origin);
            cpu.loads = c->loads;
            cpu.checksum = c->checksum;
        } else if (train)
            ((max_train *)MAX_TRAIN_CODE)(&cpu, (const uint32_t *)read, origin + t->release_lo + target,
                                         arm & MAX_PACED);
        else
            max_cpu_until(&cpu, origin, t->release_lo + target, read);
        max_edge(e, origin);
        if (clocks) {
            clocks[i].open -= origin;
            clocks[i].close -= origin;
        }
        e->loads = cpu.loads;
        e->checksum = cpu.checksum;

        if (e->loads == loads || e->checksum != (e->loads & 1 ? read_value : 0))
            t->failed |= MAX_CPU_DATA;
        if (!running) {
            if (!max_parked(e, &t->before))
                t->failed |= MAX_ACTIVITY;
        } else if (max_progress(e, g)) {
            if (e->first <= previous)
                t->failed |= MAX_PROGRESS;
            previous = e->last;
        } else if (i < MAX_PROGRESS_SAMPLES) {
            t->failed |= MAX_PROGRESS;
        }

        if ((!live && (e->mi & MI_DP)) || (e->mi & 1u) || e->full)
            t->failed |= MAX_ACTIVITY;
    }
    if (((t->points[0].vi ^ t->points[points - 1].vi) & 0x3feu) == 0)
        t->failed |= MAX_ACTIVITY;

    const uint32_t wait = TICKS_READ();
    while (((running && (*sp_status & 0xfu) != 3u) || (live && !(*mi_interrupt & MI_DP))) &&
           TICKS_READ() - wait < TICKS_FROM_MS(20)) {}
    max_edge(&t->final, origin);
    t->pc = *(volatile uint32_t *)0xa4080000;
    if (!running) {
        if (!max_parked(&t->final, &t->before) || t->pc != parked_pc)
            t->failed |= MAX_TERMINAL;
        t->wrong = !accu_dmem_bw_finish(g, false);
    } else if ((t->final.status & 0xfu) != 3u || t->final.busy || t->final.full || (t->final.mi & 1u)) {
        t->failed |= MAX_TERMINAL;
        return false;
    } else {
        if (t->pc != g->terminal_pc || t->final.mem ||
            t->final.dram_before != g->source + g->span || t->final.dram_after != t->final.dram_before ||
            t->final.rd != 0xff800ff8u || t->final.wr != t->final.rd)
            t->failed |= MAX_TERMINAL;
        t->wrong = accu_dmem_bw_payload(g->rows, expected, &t->first, &t->last);
    }
    if (t->wrong)
        t->failed |= MAX_PAYLOAD;
    if ((t->final.dpc & DPC_BUSY) || !!(t->final.mi & MI_DP) != live ||
        t->final.current != v->end || !accu_dmem_bw_dp_payload())
        t->failed |= MAX_DP_DATA;

    if (t->final.mi & MI_DP) {
        *mi_mode = 0x800;
        dma_barrier();
        dp_pending = false;
    }
    t->ack = *mi_interrupt;
    if (t->ack & MI_DP)
        t->failed |= MAX_DP_DATA;
    return !dp_pending;

setup:
    t->failed = MAX_SETUP;
    return false;
}

static bool max_trial(struct max_trial *t, const struct dmem_bw_video *v,
                      const struct dmem_bw_geometry *g, const uint32_t *words, unsigned arm,
                      unsigned points, const uint32_t *expected)
{
    return max_trial_body(t, v, g, words, arm, points, expected, false, NULL, false);
}

static bool max_rate_trial(struct max_trial *t, const struct dmem_bw_video *v,
                           const struct dmem_bw_geometry *g, unsigned arm)
{
    return max_trial_body(t, v, g, max_cpu_words, arm, MAX_PROGRESS_SAMPLES, NULL, true, NULL, false);
}

enum { PAIR_ACTIVE = 1, PAIR_PHASE = 2 };

struct max_delta {
    int32_t first, last, loads, control_lo, control_hi, active_lo, active_hi;
    unsigned flags;
};

static bool max_phase(const struct max_trial *t, const struct max_edge *e, uint32_t target)
{
    return (t->before.vi & 0x3feu) == PHASE &&
           e->lo >= t->release_hi + target - 256 && e->hi <= t->release_lo + target + 640;
}

static struct max_delta max_delta(const struct max_trial *control, const struct max_trial *active, unsigned point)
{
    const struct max_edge *const a = &active->points[point];
    const struct max_edge *const c = &control->points[point];
    struct max_delta d = {
        .first = INT32_MIN, .last = INT32_MIN,
        .loads = (int32_t)a->loads - (int32_t)c->loads,
        .control_lo = (int32_t)(c->lo - control->release_hi),
        .control_hi = (int32_t)(c->hi - control->release_lo),
        .active_lo = (int32_t)(a->lo - active->release_hi),
        .active_hi = (int32_t)(a->hi - active->release_lo),
    };

    if (a->hi && c->hi && a->first >= 0 && c->first >= 0) {
        d.flags |= PAIR_ACTIVE;
        d.first = a->first - c->last;
        d.last = a->last - c->first;
    }
    if ((a->vi & 0x3feu) == (c->vi & 0x3feu) &&
        max_phase(control, c, max_targets[point]) && max_phase(active, a, max_targets[point]))
        d.flags |= PAIR_PHASE;
    return d;
}

static uint32_t max_timing_failures(const struct max_trace *t)
{
    /* The earlier cold sources 3AC000–3BA000 share this calibration.
     * The targeted source 401000 has a separate observed CPU band.
     * Other allocations use the full observed envelope with margin. */
    const uint32_t source = t->g.source;
    const int32_t cpu_lo = source >= 0x400000 ? -112000 : -215000;
    const int32_t cpu_hi = source >= 0x3a0000 && source <= 0x3c0000 ? -155000 : -83000;
    uint32_t failed = 0;
    for (unsigned r = 0; r < MAX_REPEATS; ++r) {
        for (unsigned arm = 0; arm < MAX_ARMS; ++arm) {
            for (unsigned bit = MAX_CPU; bit <= MAX_VI; bit <<= 1) {
                if (bit == MAX_DP || (arm & bit))
                    continue;
                const struct max_trial *const control = &t->trial[r][arm];
                const struct max_trial *const active = &t->trial[r][arm | bit];
                const struct max_delta d = max_delta(control, active, MAX_CONTRAST_POINT);
                if (!(d.flags & PAIR_ACTIVE))
                    continue; /* The individual progress checks diagnose missing cursors. */
                if (!(d.flags & PAIR_PHASE) ||
                    (active->points[MAX_CONTRAST_POINT].vi & 0x3feu) != MAX_CONTRAST_PHASE) {
                    failed |= MAX_PHASE_CONTRAST;
                    continue;
                }
                if ((bit == MAX_CPU &&
                     (!accu_timing_at_least(d.first, cpu_lo) || !accu_timing_at_most(d.last, cpu_hi))))
                    failed |= MAX_CPU_CONTRAST;
                if ((bit == MAX_VI && (!accu_timing_at_least(d.first, -71000) || !accu_timing_at_most(d.last, -48500))))
                    failed |= MAX_VI_CONTRAST;
            }
        }
    }
    return failed;
}

struct max_service_band {
    int32_t bytes_lo, bytes_hi, loads_lo, loads_hi;
};

static uint32_t max_service_failures(struct max_trace *trace)
{
    /* Only the fixed 0x400000 NTSC transfer was calibrated here. The
       AI-idle and DP-drain conditions come from the existing fixture.
       Allow the whole cursor bracket within each Count and beam cut. */
    static const struct max_service_band bands[2][MAX_RATE_ARMS] = {
        {
            {32400, 36600, 480, 710}, {25400, 29200, 90, 118}, {29500, 33800, 48, 65},
            {27400, 31500, 590, 715}, {20000, 23900, 85, 112}, {23800, 27500, 47, 63},
        },
        {
            {407000, 421000, 7540, 8060}, {311000, 323000, 1220, 1325}, {354000, 368000, 670, 735},
            {346000, 359500, 7600, 8080}, {257000, 267500, 1135, 1230}, {295000, 309000, 640, 710},
        },
    };
    static const unsigned points[] = {0, MAX_CONTRAST_POINT};
    static const unsigned halflines[] = {194, MAX_CONTRAST_PHASE};
    const unsigned arms = trace->profile ? MAX_RATE_ARMS : MAX_ARMS;
    const unsigned visible = trace->profile ? 3 : MAX_VI;
    uint32_t failed = 0;
    for (unsigned repeat = 0; repeat < MAX_REPEATS; ++repeat) {
        struct max_trial *const trials = trace->trial[repeat];
        for (unsigned slot = 0; slot < arms; ++slot) {
            const unsigned arm = max_arm(trace->profile, slot);
            if (arm & MAX_DP)
                continue;
            const unsigned rate = arm & MAX_PACED ? 2 : !!(arm & MAX_CPU);
            const unsigned column = (arm & MAX_VI ? 3 : 0) + rate;
            struct max_trial *const t = &trials[slot];
            for (unsigned i = 0; i < sizeof points / sizeof *points; ++i) {
                const unsigned point = points[i];
                const struct max_edge *const e = &t->points[point];
                const struct max_service_band *const b = &bands[i][column];
                if (!e->hi || e->first < 0 || (e->vi & 0x3feu) != halflines[i] ||
                        !max_phase(t, e, max_targets[point])) {
                    t->failed |= MAX_PHASE_CONTRAST;
                    continue;
                }
                const bool low = accu_timing_at_least(e->first, b->bytes_lo);
                const bool high = accu_timing_at_most(e->last, b->bytes_hi);
                if (!low || !high)
                    t->failed |= MAX_CURSOR_BAND;
                if (!accu_timing_in_range(e->loads, b->loads_lo, b->loads_hi))
                    t->failed |= MAX_LOAD_BAND;
            }
            failed |= t->failed;
        }
        const struct max_delta blank = max_delta(&trials[0], &trials[1], MAX_CONTRAST_POINT);
        const struct max_delta scan = max_delta(&trials[visible], &trials[visible + 1], MAX_CONTRAST_POINT);
        const unsigned pair = PAIR_ACTIVE | PAIR_PHASE;
        if (blank.flags != pair || scan.flags != pair ||
                ((trials[0].points[MAX_CONTRAST_POINT].vi ^ trials[visible].points[MAX_CONTRAST_POINT].vi) & 0x3feu)) {
            failed |= MAX_PHASE_CONTRAST;
            continue;
        }
        const bool interaction_lo = accu_timing_in_range(scan.first - blank.last, 0, 14000);
        const bool interaction_hi = accu_timing_in_range(scan.last - blank.first, 0, 14000);
        if (!interaction_lo || !interaction_hi)
            failed |= MAX_INTERACTION;

        if (trace->profile) {
            for (unsigned first = 0; first <= visible; first += visible) {
                const struct max_delta paced = max_delta(&trials[first + 1], &trials[first + 2], MAX_CONTRAST_POINT);
                if (paced.flags != pair) {
                    failed |= MAX_PHASE_CONTRAST;
                    continue;
                }
                const bool lo = accu_timing_at_least(paced.first, 32000);
                const bool hi = accu_timing_at_most(paced.last, 53000);
                if (!lo || !hi)
                    failed |= MAX_INTERACTION;
            }
        }
    }
    return failed;
}

static bool max_claim(struct accu_result *result)
{
    dp_owned = sp_owned = vi_owned = dp_pending = false;
    if (!accu_rdp_claim(result))
        return false;
    dp_owned = true;
    accu_on_cleanup(restore);
    if (!accu_overlap_sp_claim(result))
        return false;
    accu_on_cleanup(max_restore);

    uint32_t sr;
    __asm__ volatile("mfc0 %0,$12" : "=r"(sr));
    __asm__ volatile("mtc0 %0,$12; nop; nop; nop" :: "r"(sr & ~1u) : "memory");
    return true;
}

static void max_capture(struct accu_result *result)
{
    (void)result;
    uint32_t *const packet = ACCU_SCRATCH_ARRAY(probe_packet, uint32_t);
    packet[0] = 0x4d445631; /* MDV1 */
    packet[1] = 1;
    memcpy(packet + 2, max_trace, sizeof *max_trace);
    accu_probe_capture(DMEM_BW_MAX_ID, packet, sizeof *max_trace + 8);
}

#include "max_cpu_spacing.inc"

__attribute__((cold)) static void max_bandwidth(struct accu_result *result)
{
    const unsigned profile = accu_test_argument();
    const unsigned arms = profile ? MAX_RATE_ARMS : MAX_ARMS;
    accu_timing_relative();
    if (max_trace)
        max_trace->trials = 0;
    if (profile == MAX_SPACING_PROFILE) {
        max_spacing(result);
        return;
    }
    if (get_memory_size() < 8 * 1024 * 1024 || *bw_ai || (bw_ai[2] & 0x80000000u)) {
        accu_skip(result, 1);
        return;
    }
    static __typeof__(*max_trace) layout ACCU_TRACE_LAYOUT;
    max_trace = accu_trace_work(&layout, sizeof layout);
    *max_trace = (struct max_trace){0};
    max_trace->profile = profile;
    max_trace->points = profile ? MAX_PROGRESS_SAMPLES : MAX_POINTS;
    max_trace->cpu = PhysicalAddr(max_cpu_words);
    if (profile)
        accu_after_cleanup(max_capture);
    max_trace->ai_len = *bw_ai;
    max_trace->ai_status = bw_ai[2];

    if (!max_claim(result))
        return;
    if (!accu_dmem_bw_max_prepare(&max_trace->g)) {
        accu_exact(result, MAX_SETUP, 0);
        return;
    }

    if (!profile) {
        /* Close the compact DRAM cursor bracket immediately after the
         * DMEM cursor read. Keep the loop and diagnostic cut PCs fixed.
         * Swapping the two read/store pairs again restores their order. */
        accu_on_cleanup(max_restore_compact);
        swap_compact_cursor_reads();
    }
    if (profile) {
        if (get_tv_type() != TV_NTSC) {
            accu_skip(result, ACCU_SKIP_TV_REGION);
            return;
        }
        const size_t bytes = (accu_max_train_end - accu_max_train) * sizeof(uint32_t);
        if (bytes != MAX_TRAIN_BYTES || max_trace->g.source != ACCU_EXPANSION_BASE) {
            accu_exact(result, MAX_SETUP, 0);
            return;
        }
        accu_install_code(MAX_TRAIN_CODE, accu_max_train, bytes);
        max_trace->train = (uintptr_t)MAX_TRAIN_CODE;
    }
    struct dmem_bw_video v;
    accu_dmem_bw_video(&v, true, true);
    for (unsigned i = 0; i < MAX_READ_WORDS; ++i)
        max_cpu_words[i] = read_value;
    data_cache_hit_writeback(max_cpu_words, MAX_READ_WORDS * sizeof *max_cpu_words);
    if (!setup_vi(&v, true, true) || !wait_line(2) || !wait_line(0)) {
        accu_exact(result, MAX_SETUP, 0);
        return;
    }
    max_trace->vi_control = bw_vi[0];
    max_trace->dp_start = v.start;
    max_trace->dp_end = v.end;

    volatile const uint32_t *const ri = (void *)0xa4700010u;
    uint32_t failed = 0;
    for (unsigned repeat = 0; repeat < MAX_REPEATS; ++repeat) {
        for (unsigned i = 0; i < arms; ++i) {
            const unsigned slot = repeat ? arms - 1 - i : i;
            const unsigned arm = max_arm(profile, slot);
            struct max_trial *t = &max_trace->trial[repeat][slot];
            ++max_trace->trials;
            max_trace->ri[repeat][slot][0] = *ri;
            const bool drained = profile ? max_rate_trial(t, &v, &max_trace->g, arm) :
                                 max_trial(t, &v, &max_trace->g, max_cpu_words, arm, MAX_POINTS, NULL);
            if (drained) {
                max_trace->ri[repeat][slot][1] = *ri;
                const uint32_t before = max_trace->ri[repeat][slot][0];
                if (!(before & MAX_REFRESH_ENABLE) ||
                    ((before ^ max_trace->ri[repeat][slot][1]) & ~(uint32_t)MAX_REFRESH_BANK))
                    t->failed |= MAX_REFRESH;
            }
            failed |= t->failed;
            if (!drained)
                goto scored;
        }
    }
scored:
    if (max_trace->trials == MAX_REPEATS * arms) {
        if (!profile)
            failed |= max_timing_failures(max_trace);
        if (get_tv_type() == TV_NTSC && max_trace->g.source == ACCU_EXPANSION_BASE)
            failed |= max_service_failures(max_trace);
    }

    accu_exact_scored(result, failed, MAX_CPU_CONTRAST | MAX_VI_CONTRAST |
                      MAX_CURSOR_BAND | MAX_LOAD_BAND | MAX_INTERACTION);
}

__attribute__((cold)) static void emit_max_edge(struct text_chunk *chunk, dmem_bw_text_line emit, const char *kind,
                                               unsigned repeat, unsigned arm, unsigned point,
                                               const struct max_edge *e)
{
    if (!e->hi)
        return;
    emit(chunk, "ACCU64/1 %s %u %u %u %u %u %03x %03x %u %u %04x %06x %06x %08x %08x"
                " %u %03x %06x %02x %d %d %u %08x\n",
         kind, repeat, arm, point, e->lo, e->hi, e->status, e->status_after, e->busy, e->full, e->mem,
         e->dram_before, e->dram_after, e->rd, e->wr, e->vi, e->dpc, e->current, e->mi,
         e->first, e->last, e->loads, e->checksum);
}

__attribute__((cold)) static void emit_max_bandwidth(struct text_chunk *chunk, dmem_bw_text_line emit)
{
    const struct max_trace *t = max_trace;
    if (!t || !t->trials)
        return;
    emit(chunk, "ACCU64/1 MAXDMEM %u %06x %u %u %u %u %03x %08x %06x %06x %u %08x\n",
         DMEM_BW_MAX_ID, t->g.source, t->g.span, t->g.width, t->g.stride, t->g.rows,
         t->g.terminal_pc, t->vi_control, t->dp_start, t->dp_end, t->ai_len, t->ai_status);
    emit(chunk, "ACCU64/1 MAXDMEMCONFIG %u %06x %08x\n", t->profile, t->cpu, t->train);
    for (unsigned repeat = 0; repeat < MAX_REPEATS; ++repeat) {
        for (unsigned arm = 0; arm < MAX_ARMS; ++arm) {
            const struct max_trial *r = &t->trial[repeat][arm];
            if (!r->release_hi && !r->failed)
                continue;
            emit(chunk, "ACCU64/1 MAXDMEMRI %u %u %08x %08x\n",
                 repeat, arm, t->ri[repeat][arm][0], t->ri[repeat][arm][1]);
            emit(chunk, "ACCU64/1 MAXDMEMROW %u %u %02x %08x %d %d %u %u"
                        " %03x %08x %08x %u %02x %d %d %02x\n",
                 repeat, arm, r->failed, r->h_start,
                 (int32_t)(r->end_lo - r->origin), (int32_t)(r->end_hi - r->origin),
                 r->release_lo, r->release_hi, r->pc, r->first, r->last, r->wrong, r->ack,
                 r->drained_hi ? (int32_t)(r->drained_lo - r->origin) : 0,
                 r->drained_hi ? (int32_t)(r->drained_hi - r->origin) : 0, r->drained_mi);
            emit_max_edge(chunk, emit, "MAXDMEMEDGE", repeat, arm, 0, &r->before);
            for (unsigned i = 0; i < MAX_POINTS; ++i)
                emit_max_edge(chunk, emit, "MAXDMEMEDGE", repeat, arm, i + 1, &r->points[i]);
            emit_max_edge(chunk, emit, "MAXDMEMEDGE", repeat, arm, MAX_POINTS + 1, &r->final);
        }

        for (unsigned bit = MAX_CPU; bit <= MAX_VI; bit <<= 1) {
            for (unsigned arm = 0; arm < MAX_ARMS; ++arm) {
                if (arm & bit)
                    continue;
                const struct max_trial *const control = &t->trial[repeat][arm];
                const struct max_trial *const active = &t->trial[repeat][arm | bit];
                if (!control->points[MAX_CONTRAST_POINT].hi || !active->points[MAX_CONTRAST_POINT].hi)
                    continue;
                const struct max_delta d = max_delta(control, active, MAX_CONTRAST_POINT);
                emit(chunk, "ACCU64/1 MAXDMEMDELTA %u %u %u %u %u %02x %+d %+d %+d %d %d %d %d %u %u\n",
                     repeat, MAX_CONTRAST_POINT + 1, bit, arm, arm | bit, d.flags, d.first, d.last, d.loads,
                     d.control_lo, d.control_hi, d.active_lo, d.active_hi,
                     control->points[MAX_CONTRAST_POINT].vi, active->points[MAX_CONTRAST_POINT].vi);
            }
        }
    }
}

enum {
    BANK_BELOW, BANK_STRADDLE, BANK_ABOVE, BANK_LAYOUTS, BANK_CPUS = 2,
    BANK_LOW_SP = 0x3c0000, BANK_CROSS_SP = 0x3f0000, BANK_HIGH_SP = 0x404000,
    BANK_SPLIT = ACCU_EXPANSION_BASE, BANK_DEVICE_BYTES = 0x200000,
    BANK_LOW_CPU = 0x335840,
    BANK_GEOMETRY = 1 << 10,
};
static const uint32_t bank_sources[BANK_LAYOUTS] = {BANK_LOW_SP, BANK_CROSS_SP, BANK_HIGH_SP};

struct max_bank_trace {
    uint32_t cpu[2], trials;
    struct dmem_bw_geometry g[BANK_LAYOUTS];
    struct max_trial trial[MAX_REPEATS][BANK_LAYOUTS][BANK_CPUS];
};
static struct max_bank_trace *bank_trace;

static bool bank_window(const struct max_trial *t, unsigned layout)
{
    const struct max_edge *const first = &t->points[0];
    const struct max_edge *const second = &t->points[1];
    if (first->first < 0 || second->first < 0)
        return false;
    if (layout == BANK_BELOW)
        return second->dram_after < BANK_SPLIT;
    if (layout == BANK_ABOVE)
        return first->dram_before >= BANK_SPLIT;
    return first->dram_after < BANK_SPLIT && second->dram_before >= BANK_SPLIT;
}

__attribute__((cold)) static void max_bank_bandwidth(struct accu_result *result)
{
    if (bank_trace)
        bank_trace->trials = 0;
    if (get_memory_size() < 8 * 1024 * 1024 || *bw_ai || (bw_ai[2] & 0x80000000u)) {
        accu_skip(result, 1);
        return;
    }
    static __typeof__(*bank_trace) layout ACCU_TRACE_LAYOUT;
    bank_trace = accu_trace_work(&layout, sizeof layout);

    if (!max_claim(result))
        return;
    if (!accu_dmem_bw_max_reserve(BANK_LOW_SP, BANK_HIGH_SP)) {
        accu_skip(result, 3);
        return;
    }
    *bank_trace = (struct max_bank_trace){0};
    bank_trace->cpu[0] = BANK_LOW_CPU;
    bank_trace->cpu[1] = BANK_LOW_CPU + BANK_DEVICE_BYTES;

    uint32_t *const lower_words = accu_expansion_workspace(bank_trace->cpu[0], MAX_READ_WORDS * sizeof(uint32_t));
    uint32_t *const upper_words = accu_expansion_workspace(bank_trace->cpu[1], MAX_READ_WORDS * sizeof(uint32_t));
    if (!lower_words || !upper_words) {
        accu_skip(result, 3);
        return;
    }
    uint32_t *const cpu[] = {lower_words, upper_words};
    for (unsigned b = 0; b < BANK_CPUS; ++b) {
        for (unsigned i = 0; i < MAX_READ_WORDS; ++i)
            cpu[b][i] = read_value;

        data_cache_hit_writeback(cpu[b], MAX_READ_WORDS * sizeof *cpu[b]);
    }

    struct dmem_bw_video v;
    accu_dmem_bw_video(&v, true, true);
    if (!setup_vi(&v, true, false) || !wait_line(2) || !wait_line(0)) {
        accu_exact(result, MAX_SETUP, 0);
        return;
    }
    uint32_t failed = 0;
    for (unsigned r = 0; r < MAX_REPEATS; ++r) {
        for (unsigned i = 0; i < BANK_LAYOUTS; ++i) {
            const unsigned layout = r ? BANK_LAYOUTS - 1 - i : i;
            const uint32_t source = bank_sources[layout];
            struct dmem_bw_geometry *const g = &bank_trace->g[layout];
            if (!accu_dmem_bw_max_stage(g, (void *)(uintptr_t)(0x80000000u | source), !bank_trace->trials)) {
                accu_exact(result, failed | MAX_SETUP, 0);
                return;
            }
            /* The high CPU buffer borrows only a skip hole in each DMA source. */
            const uint32_t offset = (bank_trace->cpu[1] - source) % g->stride;
            if (bank_trace->cpu[1] < source || bank_trace->cpu[1] + MAX_READ_WORDS * sizeof *upper_words > source + g->span ||
                offset < g->width || offset + MAX_READ_WORDS * sizeof *upper_words > g->stride) {
                accu_exact(result, failed | MAX_SETUP, 0);
                return;
            }
            for (unsigned j = 0; j < BANK_CPUS; ++j) {
                const unsigned bank = r ? BANK_CPUS - 1 - j : j;
                struct max_trial *const t = &bank_trace->trial[r][layout][bank];
                ++bank_trace->trials;
                const bool drained = max_trial(t, &v, g, cpu[bank], MAX_CPU, MAX_POINTS, NULL);
                if (!bank_window(t, layout))
                    t->failed |= BANK_GEOMETRY;
                failed |= t->failed;
                if (!drained) {
                    accu_exact(result, failed, 0);
                    return;
                }
            }
        }
    }

    accu_exact(result, failed, 0);
}

__attribute__((cold)) static void emit_max_bank(struct text_chunk *chunk, dmem_bw_text_line emit)
{
    const struct max_bank_trace *const t = bank_trace;
    if (!t || !t->trials)
        return;
    emit(chunk, "ACCU64/1 MAXBANK %u %06x %06x %u\n", DMEM_BW_BANK_ID, t->cpu[0], t->cpu[1], t->trials);
    for (unsigned r = 0; r < MAX_REPEATS; ++r) {
        for (unsigned layout = 0; layout < BANK_LAYOUTS; ++layout) {
            for (unsigned bank = 0; bank < BANK_CPUS; ++bank) {
                const struct max_trial *const a = &t->trial[r][layout][bank];
                if (!a->release_hi && !a->failed)
                    continue;
                const unsigned arm = layout * BANK_CPUS + bank;
                emit(chunk, "ACCU64/1 MAXBANKROW %u %u %06x %03x %u %u %03x %08x %08x %u %02x\n",
                     r, arm, t->g[layout].source, a->failed, a->release_lo, a->release_hi,
                     a->pc, a->first, a->last, a->wrong, a->ack);
                emit_max_edge(chunk, emit, "MAXBANKEDGE", r, arm, 0, &a->before);
                for (unsigned i = 0; i < MAX_POINTS; ++i)
                    emit_max_edge(chunk, emit, "MAXBANKEDGE", r, arm, i + 1, &a->points[i]);
                emit_max_edge(chunk, emit, "MAXBANKEDGE", r, arm, MAX_POINTS + 1, &a->final);
            }
            const struct max_trial *const low = &t->trial[r][layout][0];
            const struct max_trial *const high = &t->trial[r][layout][1];
            for (unsigned i = 0; i < MAX_PROGRESS_SAMPLES; ++i) {
                if (!low->points[i].hi || !high->points[i].hi)
                    continue;
                const struct max_delta d = max_delta(low, high, i);
                emit(chunk, "ACCU64/1 MAXBANKDELTA %u %u %u %02x %+d %+d %+d %d %d %d %d %u %u\n",
                     r, layout, i + 1, d.flags, d.first, d.last, d.loads, d.control_lo,
                     d.control_hi, d.active_lo, d.active_hi, low->points[i].vi, high->points[i].vi);
            }
        }
    }
}

enum {
    MATCH_POINTS = 2, MATCH_SOURCES = 2, MATCH_LENGTHS = 2,
    MATCH_CPU_BANK = 1, MATCH_ROW_COUNT = 2, MATCH_SP_SOURCE = 4,
    MATCH_ARMS = MATCH_SOURCES * MATCH_LENGTHS * BANK_CPUS,
    MATCH_ROW_BYTES = 4096, MATCH_LOW_SOURCE = 0x24f0e8, MATCH_WINDOW = 1 << 10, MATCH_CPU_TIMING = 1 << 11,
    MATCH_SP_TIMING = 1 << 12, MATCH_SOURCE_DATA = 1 << 13,
};
static const uint32_t match_sources[] = {MATCH_LOW_SOURCE, BANK_LOW_SP};
static const unsigned match_rows[] = {64, 256};

struct match_trace {
    uint32_t cpu[BANK_CPUS], trials;
    struct dmem_bw_geometry g[MATCH_ARMS / BANK_CPUS];
    struct max_trial trial[MAX_REPEATS][MATCH_ARMS];
};
static struct match_trace *match_trace;

/* Only the matched matrix uses the warmed pre-release checkpoint.
   The legacy maximal-DMA and register-prefix schedules stay separate. */
static __attribute__((noinline, section(".text.accu64.after_scopes.final.351.match_trial")))
bool match_trial(struct max_trial *trial, const struct dmem_bw_video *video,
                 const struct dmem_bw_geometry *geometry, const uint32_t *words, const uint32_t *expected)
{
    return max_trial_body(trial, video, geometry, words, MAX_CPU, MATCH_POINTS, expected, false, NULL, true);
}

#include "wrapping_dma_prefix.inc"

static uint32_t match_contrasts(const struct match_trace *trace)
{
    /* The cold calibration resolves CPU placement at 3C0000 in
     * both lengths. The 24F0E8 placement and fixed-source lengths
     * stay near zero. Keep each signed term independently testable. */
    static const struct {
        int32_t min_bytes, max_bytes, min_loads, max_loads;
    } placement[MATCH_POINTS] = {
        {6500, 13000, -33, -14},
        {22500, 34000, -88, -44},
    };
    uint32_t failed = 0;
    for (unsigned r = 0; r < MAX_REPEATS; ++r) {
        for (unsigned axis = MATCH_CPU_BANK; axis <= MATCH_SP_SOURCE; axis <<= 1) {
            for (unsigned arm = 0; arm < MATCH_ARMS; ++arm) {
                if (arm & axis)
                    continue;
                const struct max_trial *const low = &trace->trial[r][arm];
                const struct max_trial *const high = &trace->trial[r][arm | axis];
                for (unsigned point = 0; point < MATCH_POINTS; ++point) {
                    const struct max_delta d = max_delta(low, high, point);
                    if (!(d.flags & PAIR_PHASE))
                        failed |= MAX_PHASE_CONTRAST;
                    if (axis == MATCH_SP_SOURCE || !(d.flags & PAIR_ACTIVE))
                        continue;
                    if (axis == MATCH_CPU_BANK && (arm & MATCH_SP_SOURCE)) {
                        if ((!accu_timing_at_least(d.first, placement[point].min_bytes) ||
                             !accu_timing_at_most(d.last, placement[point].max_bytes)))
                            failed |= MATCH_SP_TIMING;
                        if (!accu_timing_in_range(d.loads, placement[point].min_loads, placement[point].max_loads))
                            failed |= MATCH_CPU_TIMING;
                    } else {
                        if ((!accu_timing_at_least(d.first, -4000) || !accu_timing_at_most(d.last, 4000)))
                            failed |= MATCH_SP_TIMING;
                        if (!accu_timing_in_range(d.loads, -32, 32))
                            failed |= MATCH_CPU_TIMING;
                    }
                }
            }
        }
    }
    return failed;
}

__attribute__((cold)) static void matched_bandwidth(struct accu_result *result)
{
    accu_timing_relative();
    const bool prefix = accu_test_argument() == WRP_PROFILE;
    if (match_trace)
        match_trace->trials = 0;
    if (prefix && get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    if (get_memory_size() < 8 * 1024 * 1024 || *bw_ai || (bw_ai[2] & 0x80000000u)) {
        accu_skip(result, 1);
        return;
    }
    static __typeof__(*match_trace) layout ACCU_TRACE_LAYOUT;
    match_trace = accu_trace_work(&layout, sizeof layout);

    if (!max_claim(result))
        return;
    *match_trace = (struct match_trace){0};
    match_trace->cpu[0] = BANK_LOW_CPU;
    match_trace->cpu[1] = BANK_LOW_CPU + BANK_DEVICE_BYTES;
    uint32_t *const cpu[] = {
        accu_expansion_workspace(match_trace->cpu[0], MAX_READ_WORDS * sizeof(uint32_t)),
        accu_expansion_workspace(match_trace->cpu[1], MAX_READ_WORDS * sizeof(uint32_t)),
    };

    if (!cpu[0] || !cpu[1]) {
        accu_skip(result, 3);
        return;
    }
    for (unsigned bank = 0; bank < BANK_CPUS; ++bank) {
        for (unsigned i = 0; i < MAX_READ_WORDS; ++i)
            cpu[bank][i] = read_value;
        data_cache_hit_writeback(cpu[bank], MAX_READ_WORDS * sizeof *cpu[bank]);
    }

    struct dmem_bw_video v;
    accu_dmem_bw_video(&v, true, true);
    if (!setup_vi(&v, false, false) || !wait_line(2) || !wait_line(0)) {
        accu_exact(result, MAX_SETUP, 0);
        return;
    }
    if (prefix) {
        wrp_scope(result, &v, cpu[0]);
        return;
    }

    /* Keep every SP range read-only. The long lower range spans live
     * suite memory. Snapshot each tail through its RDRAM alias. */
    uint32_t expected[MATCH_ROW_BYTES / sizeof(uint32_t)];
    uint32_t failed = 0;
    for (unsigned repeat = 0; repeat < MAX_REPEATS; ++repeat) {
        for (unsigned i = 0; i < MATCH_ARMS; ++i) {
            const unsigned arm = repeat ? MATCH_ARMS - 1 - i : i;
            struct dmem_bw_geometry *const g = &match_trace->g[arm / BANK_CPUS];
            if (!(i & MATCH_CPU_BANK) &&
                !accu_dmem_bw_match_stage(g, match_sources[!!(arm & MATCH_SP_SOURCE)],
                                            match_rows[!!(arm & MATCH_ROW_COUNT)], !match_trace->trials)) {
                accu_exact(result, failed | MAX_SETUP, 0);
                return;
            }
            const volatile uint32_t *const tail =
                (const void *)(uintptr_t)(0xa0000000u | (g->source + g->span - g->width));
            for (unsigned word = 0; word < sizeof expected / sizeof *expected; ++word)
                expected[word] = tail[word];
            struct max_trial *const t = &match_trace->trial[repeat][arm];
            ++match_trace->trials;
            const bool drained = match_trial(t, &v, g, cpu[!!(arm & MATCH_CPU_BANK)], expected);
            for (unsigned point = 0; point < MATCH_POINTS; ++point) {
                const struct max_edge *const e = &t->points[point];
                if (e->dram_after >= BANK_SPLIT)
                    t->failed |= MATCH_WINDOW;
                if ((e->dpc & DPC_BUSY) || e->current != t->before.current)
                    t->failed |= MAX_ACTIVITY;
            }
            for (unsigned word = 0; word < sizeof expected / sizeof *expected; ++word)
                if (tail[word] != expected[word])
                    t->failed |= MATCH_SOURCE_DATA;
            failed |= t->failed;
            if (!drained) {
                accu_exact_scored(result, failed, MATCH_CPU_TIMING | MATCH_SP_TIMING);
                return;
            }
        }
    }

    accu_exact_scored(result, failed | match_contrasts(match_trace), MATCH_CPU_TIMING | MATCH_SP_TIMING);
}

__attribute__((cold)) static void emit_matched_bandwidth(struct text_chunk *chunk, dmem_bw_text_line emit)
{
    const struct match_trace *const trace = match_trace;
    if (!trace || !trace->trials)
        return;
    emit(chunk, "ACCU64/1 MATCHDMEM %u %06x %06x %u %u %u\n",
         DMEM_BW_MATCH_ID, trace->cpu[0], trace->cpu[1], trace->trials, max_targets[0], max_targets[1]);
    for (unsigned r = 0; r < MAX_REPEATS; ++r) {
        for (unsigned arm = 0; arm < MATCH_ARMS; ++arm) {
            const struct max_trial *const t = &trace->trial[r][arm];
            if (!t->release_hi && !t->failed)
                continue;
            const struct dmem_bw_geometry *const g = &trace->g[arm / BANK_CPUS];
            emit(chunk, "ACCU64/1 MATCHDMEMROW %u %u %06x %u %06x %03x %08x %u %u "
                         "%03x %08x %08x %u %02x %d %d %02x\n",
                 r, arm, g->source, g->rows, g->source + g->span, t->failed, t->h_start,
                 t->release_lo, t->release_hi, t->pc, t->first, t->last, t->wrong, t->ack,
                 t->drained_hi ? (int32_t)(t->drained_lo - t->origin) : 0,
                 t->drained_hi ? (int32_t)(t->drained_hi - t->origin) : 0, t->drained_mi);
            emit_max_edge(chunk, emit, "MATCHDMEMEDGE", r, arm, 0, &t->before);
            for (unsigned i = 0; i < MATCH_POINTS; ++i)
                emit_max_edge(chunk, emit, "MATCHDMEMEDGE", r, arm, i + 1, &t->points[i]);
            emit_max_edge(chunk, emit, "MATCHDMEMEDGE", r, arm, MATCH_POINTS + 1, &t->final);
        }

        for (unsigned axis = MATCH_CPU_BANK; axis <= MATCH_SP_SOURCE; axis <<= 1) {
            for (unsigned arm = 0; arm < MATCH_ARMS; ++arm) {
                if (arm & axis)
                    continue;
                const struct max_trial *const low = &trace->trial[r][arm];
                const struct max_trial *const high = &trace->trial[r][arm | axis];
                for (unsigned point = 0; point < MATCH_POINTS; ++point) {
                    if (!low->points[point].hi || !high->points[point].hi)
                        continue;
                    const struct max_delta d = max_delta(low, high, point);
                    emit(chunk, "ACCU64/1 MATCHDMEMDELTA %u %u %u %u %u %02x %+d %+d %+d %d %d %d %d\n",
                         r, point + 1, axis, arm, arm | axis, d.flags, d.first, d.last, d.loads,
                         d.control_lo, d.control_hi, d.active_lo, d.active_hi);
                }
            }
        }
    }
}

void accu_dmem_bw_emit(unsigned id, struct text_chunk *chunk, dmem_bw_text_line emit)
{
    if (id == DMEM_BW_MAX_ID)
        emit_max_bandwidth(chunk, emit);
    if (id == DMEM_BW_BANK_ID)
        emit_max_bank(chunk, emit);
    if (id == DMEM_BW_MATCH_ID)
        emit_matched_bandwidth(chunk, emit);
    if (id != DMEM_BW_ORIGINAL_CPU_ID && (id < DMEM_BW_FIRST || id > DMEM_BW_LAST))
        return;

    const struct bw_trace *t = &bw_traces[id == DMEM_BW_ORIGINAL_CPU_ID ? RDP_ORIGINAL_CPU : id - DMEM_BW_FIRST];
    if (!t->count)
        return;
    const struct dmem_bw_geometry *g = &t->geometry;
    emit(chunk, "ACCU64/1 DMEMBWCPU %u %06" PRIx32 "\n", id, t->cpu);
    emit(chunk, "ACCU64/1 DMEMBW %u %06" PRIx32 " %" PRIu32 " %" PRIu32 " %" PRIu32
                " %" PRIu32 " %08" PRIx32 " %08" PRIx32 " %06" PRIx32 "\n",
         id, g->source, g->span, g->width, g->stride, g->rows, t->vi_control, t->h_start, t->dp_end);
    for (unsigned r = 0; r < t->count; ++r) {
        for (unsigned arm = 0; arm < ARMS; ++arm) {
            const struct bw_sample *s = &t->sample[r][arm];
            if (!s->elapsed && !s->failed)
                continue;
            emit(chunk, "ACCU64/1 DMEMBWROW %u %u %u %" PRIu32 " %" PRIu32 " %08" PRIx32
                        " %+" PRId32 " %+" PRId32 " %02" PRIx32 "\n",
                 id, r, arm, s->elapsed, s->loads, s->checksum, s->bytes_lo, s->bytes_hi, s->failed);
            for (unsigned i = 0; i < 2; ++i) {
                const struct bw_edge *e = i ? &s->after : &s->before;
                emit(chunk, "ACCU64/1 DMEMBWEDGE %u %u %u %u %" PRIu32 " %" PRIu32
                            " %03" PRIx32 " %04" PRIx32 " %06" PRIx32 " %06" PRIx32
                            " %" PRIu32 " %03" PRIx32 " %06" PRIx32 " %02" PRIx32 "\n",
                     id, r, arm, i, e->lo, e->hi, e->status, e->mem,
                     e->dram_before, e->dram_after, e->vi, e->dpc, e->current, e->mi);
            }
        }

        const struct bw_sample *s = t->sample[r];
        if (s[READ_DMA].elapsed && s[READ_IDLE].elapsed)
            emit(chunk, "ACCU64/1 DMEMBWDELTA %u %u %+" PRId32 " %+" PRId32 "\n",
                 id, r, (int32_t)s[READ_DMA].loads - (int32_t)s[READ_IDLE].loads,
                 s[PARKED_DMA].bytes_lo >= 0 && s[READ_DMA].bytes_lo >= 0 ?
                 s[READ_DMA].bytes_lo + s[READ_DMA].bytes_hi -
                 s[PARKED_DMA].bytes_lo - s[PARKED_DMA].bytes_hi : INT32_MIN);
        if (id == DMEM_BW_LAST && admission_start()) {
            const uint32_t start = admission_start();
            for (unsigned arm = 0; arm < ARMS; ++arm) {
                if (s[arm].before.hi && s[arm].after.hi)
                    emit(chunk, "ACCU64/1 DMEMBWCURSOR %u %u %+d %+d %+d\n", r, arm,
                         (int32_t)(s[arm].before.current - start), (int32_t)(s[arm].after.current - start),
                         (int32_t)(s[arm].after.current - s[arm].before.current));
            }
        }
    }

    if (id == DMEM_BW_LAST)
        emit_admission(chunk, emit);
}

void accu_wrapping_dma_bandwidth_report(unsigned, const struct accu_result *, struct text_chunk *, accu_text_line);

#include "sp_word_service.inc"

static const struct accu_parameter_range max_ranges[] = {
    {MAX_RATE_PROFILE, MAX_RATE_PROFILE, 1, "Drained DP and three CPU load rates"},
    {MAX_SPACING_PROFILE, MAX_SPACING_PROFILE, 1, "CPU read spacing and SP restart"},
};
static const struct accu_parameters max_parameters = {
    .ranges = max_ranges, .range_count = sizeof max_ranges / sizeof *max_ranges,
};
const struct accu_test_meta accu_meta_1035 = {.parameters = &max_parameters};

ACCU_TEST_TABLE(accu_dmem_bw_tests) = {
    {DMEM_BW_FIRST, "rsp.dmem-bandwidth.quiet [ppm]", bw_quiet, .emit = accu_wrapping_dma_bandwidth_report, .flags = ACCU_TEST_QUIET},
    {DMEM_BW_FIRST + 1, "rsp.dmem-bandwidth.vi [ppm]", bw_vi_only, .emit = accu_wrapping_dma_bandwidth_report, .flags = ACCU_TEST_QUIET},
    {DMEM_BW_LAST, "rsp.dmem-bandwidth.rdp [ppm]", bw_rdp_only, .emit = accu_wrapping_dma_bandwidth_report, .flags = ACCU_TEST_QUIET},
    ACCU_EXPANSION_TEST(DMEM_BW_ORIGINAL_CPU_ID, "rsp.dmem-bandwidth.rdp-original-cpu-page [ppm]", bw_rdp_original_cpu,
                        .emit = accu_wrapping_dma_bandwidth_report, .flags = ACCU_TEST_QUIET),
    ACCU_EXPANSION_TEST(DMEM_BW_MAX_ID, "rsp.dmem-bandwidth.max-contention [ppm]", max_bandwidth,
                        .emit = accu_wrapping_dma_bandwidth_report, .flags = ACCU_TEST_QUIET | ACCU_TEST_SLOW,
                        .meta = &accu_meta_1035),
    ACCU_EXPANSION_TEST(DMEM_BW_BANK_ID, "rsp.dmem-bandwidth.rdram-placement", max_bank_scope,
                        .emit = accu_wrapping_dma_bandwidth_report, .flags = ACCU_TEST_QUIET | ACCU_TEST_SLOW,
                        .meta = &accu_meta_1036),
    ACCU_EXPANSION_TEST(DMEM_BW_MATCH_ID, "rsp.dmem-bandwidth.matched-rows-and-source [ppm]", wrh_dispatch,
                        .emit = accu_wrapping_dma_bandwidth_report, .flags = ACCU_TEST_QUIET | ACCU_TEST_SLOW,
                        .meta = &accu_meta_1037),
    {0},
};

enum { ADMIT_RUNS = 4, ADMIT_LATE = 12000, ADMIT_INTERVAL = 160 };
enum { ADMIT_RISE, ADMIT_DRAIN, ADMIT_FETCH, ADMIT_END, ADMIT_DP, ADMIT_RESUME, ADMIT_EDGES };
enum { ADMIT_FIRST = ADMIT_EDGES, ADMIT_WINDOW, ADMIT_HELD, ADMIT_SAMPLES };
enum { ADMIT_PHASE_BAD = 1, ADMIT_SP_BAD = 2, ADMIT_DP_BAD = 4 };

struct admit_edge { uint32_t lo, hi; };
struct admit_sample {
    uint32_t lo, hi, sp, dpc, current, end, mi, sp_after;
};
struct admit_run {
    uint32_t running, phase, start, end, count, ack, failed;
    struct admit_edge offered, release, edges[ADMIT_EDGES];
    struct admit_sample sample[ADMIT_SAMPLES];
};
static struct admit_run admit_runs[ADMIT_RUNS];
static unsigned admit_count;

__attribute__((cold)) static uint32_t admission_start(void)
{
    return admit_count ? admit_runs[0].start : 0;
}

__attribute__((cold)) static void reset_admission(void)
{
    admit_count = 0;
}

static void admit_note(struct admit_run *r, unsigned edge, const struct admit_sample *s, bool observed)
{
    struct admit_edge *const e = &r->edges[edge];
    if (e->hi)
        return;
    if (observed) {
        e->hi = s->hi;
        r->sample[edge] = *s;
    } else {
        e->lo = s->lo;
    }
}

/* All timestamps enclose the corresponding MMIO read. The SP pair
 * permits a BUSY transition inside the joint DPC observation. */
static struct admit_sample admit_read(uint32_t origin)
{
    struct admit_sample s;
    s.lo = TICKS_READ() - origin;
    s.sp = bw_sp[4];
    s.dpc = dpc[DPC_STATUS];
    s.current = dpc[DPC_CURRENT];
    s.end = dpc[DPC_END];
    s.mi = *mi_interrupt;
    s.sp_after = bw_sp[4];
    s.hi = TICKS_READ() - origin;
    return s;
}

static void admit_observe(struct admit_run *r, const struct admit_sample *s)
{
    const bool valid = s->end == r->end && !(s->dpc & (START_VALID | END_VALID)) &&
                       s->current >= r->start && s->current <= r->end;
    if (r->running) {
        const bool busy_before = s->sp & SP_STATUS_DMA_BUSY;
        const bool busy_after = s->sp_after & SP_STATUS_DMA_BUSY;
        if (!busy_before && busy_after && !r->edges[ADMIT_RISE].hi)
            r->edges[ADMIT_RISE].lo = s->lo;
        admit_note(r, ADMIT_RISE, s, busy_before || busy_after);

        if (r->edges[ADMIT_RISE].hi) {
            if (busy_before && !busy_after && !r->edges[ADMIT_DRAIN].hi)
                r->edges[ADMIT_DRAIN].lo = s->lo;
            admit_note(r, ADMIT_DRAIN, s, !busy_after);
        }
        struct admit_sample *const held = &r->sample[ADMIT_HELD];
        if (busy_before && busy_after && valid && s->current < r->end && (s->dpc & DMA_BUSY)) {
            *held = *s;
            r->edges[ADMIT_RESUME].lo = s->lo;
        }

        if (r->edges[ADMIT_DRAIN].hi && held->hi && valid)
            admit_note(r, ADMIT_RESUME, s, s->current > held->current);
    }
    if (valid) {
        admit_note(r, ADMIT_FETCH, s, s->current > r->start);
        admit_note(r, ADMIT_END, s, s->current == r->end);
    }
    admit_note(r, ADMIT_DP, s, s->mi & MI_DP);
}

__attribute__((cold)) static bool admit_trial(struct admit_run *r, const struct dmem_bw_geometry *g,
                                              const struct dmem_bw_video *v, bool running)
{
    *r = (struct admit_run){.running = running, .start = v->start, .end = v->end};
    accu_dmem_bw_reset();
    accu_dmem_bw_dp_reset();
    if (!wait_line(PHASE - 2) || !wait_line(PHASE)) {
        r->failed = ADMIT_PHASE_BAD;
        return false;
    }

    const uint32_t origin = TICKS_READ();
    r->phase = bw_vi[4];
    dpc[DPC_START] = v->start;
    dma_barrier();
    r->offered.lo = TICKS_READ() - origin;
    dp_pending = true;
    dpc[DPC_END] = v->end;
    dma_barrier();
    r->offered.hi = TICKS_READ() - origin;
    r->release.lo = TICKS_READ() - origin;

    if (running)
        accu_dmem_bw_start();
    r->release.hi = TICKS_READ() - origin;

    if (running)
        r->edges[ADMIT_RISE].lo = r->release.lo;
    r->edges[ADMIT_FETCH].lo = r->edges[ADMIT_END].lo = r->edges[ADMIT_DP].lo = r->offered.lo;
    do {
        const struct admit_sample s = admit_read(origin);
        if (!r->count++)
            r->sample[ADMIT_FIRST] = s;
        if (!r->sample[ADMIT_WINDOW].hi && s.lo - r->release.hi >= ADMIT_LATE)
            r->sample[ADMIT_WINDOW] = s;
        admit_observe(r, &s);

        if (r->edges[ADMIT_END].hi && r->edges[ADMIT_DP].hi && r->sample[ADMIT_WINDOW].hi &&
            (!running || !(s.sp_after & SP_STATUS_DMA_BUSY)))
            break;
        while (TICKS_READ() - origin < s.lo + ADMIT_INTERVAL) {}
    } while (TICKS_READ() - origin < TICKS_FROM_MS(12));

    if ((r->phase & 0x3feu) != PHASE)
        r->failed |= ADMIT_PHASE_BAD;
    if (!accu_dmem_bw_finish(g, running))
        r->failed |= ADMIT_SP_BAD;
    if (!r->edges[ADMIT_DP].hi)
        r->failed |= ADMIT_DP_BAD;
    else {
        *mi_mode = 0x800;
        dma_barrier();
        dp_pending = false;
    }
    r->ack = *mi_interrupt;

    if (dpc[DPC_CURRENT] != v->end || !accu_dmem_bw_dp_payload() || (r->ack & MI_DP))
        r->failed |= ADMIT_DP_BAD;
    return !(r->failed & ADMIT_SP_BAD) && !dp_pending;
}

__attribute__((cold)) static uint32_t measure_admission(const struct bw_trace *t, const struct dmem_bw_video *v)
{
    uint32_t failed = 0;
    for (unsigned i = 0; i < REPEATS; ++i) {
        for (unsigned arm = 0; arm < ARMS; ++arm) {
            const struct bw_sample *const s = &t->sample[i][arm];
            const struct bw_edge *const e[] = {&s->before, &s->after};
            const bool running = arm != READ_IDLE;
            for (unsigned j = 0; j < 2; ++j) {
                const uint32_t current = e[j]->current;
                const uint32_t status = e[j]->dpc;
                const bool fetching = current >= v->start && current < v->end &&
                                      !(current & 7u) && (status & DMA_BUSY);
                const bool fetched = current == v->end && !(status & DMA_BUSY);
                /* Raster work can remain active after the last command is fetched. */
                const bool rendering = fetched && (status & (COMMAND_BUSY | 0x20)) &&
                                       !(status & (START_VALID | END_VALID));
                if (!(running ? fetching || rendering : fetched) || (e[j]->mi & MI_DP))
                    failed |= running ? ADMIT_ACTIVE : ADMIT_IDLE;
            }
        }
    }
    /* Separate observations preserve the original CPU and SP load window. */
    for (unsigned i = 0; i < ADMIT_RUNS; ++i) {
        struct admit_run *const r = &admit_runs[admit_count++];
        const bool complete = admit_trial(r, &t->geometry, v, i == 0 || i == ADMIT_RUNS - 1);
        if (r->failed)
            failed |= ADMIT_PROBE;
        if (!complete)
            break;
    }
    return failed;
}

__attribute__((cold)) static void emit_admission(struct text_chunk *chunk, dmem_bw_text_line emit)
{
    for (unsigned i = 0; i < admit_count; ++i) {
        const struct admit_run *const r = &admit_runs[i];
        emit(chunk, "ACCU64/1 DMEMADMIT %u %u %u %u %06x %06x %u %u %u %u %u %02x %02x\n",
             DMEM_BW_LAST, i, r->running, r->phase, r->start, r->end, r->offered.lo, r->offered.hi,
             r->release.lo, r->release.hi, r->count, r->ack, r->failed);
        for (unsigned j = 0; j < ADMIT_SAMPLES; ++j) {
            const struct admit_sample *const s = &r->sample[j];
            if (j < ADMIT_EDGES)
                emit(chunk, "ACCU64/1 DMEMADMITEDGE %u %u %u %u\n", i, j, r->edges[j].lo, r->edges[j].hi);
            if (s->hi)
                emit(chunk, "ACCU64/1 DMEMADMITSAMPLE %u %u %u %u %03x %03x %06x %06x %02x %03x\n",
                     i, j, s->lo, s->hi, s->sp, s->dpc, s->current, s->end, s->mi, s->sp_after);
        }

        for (unsigned j = ADMIT_RISE; j <= ADMIT_DRAIN; ++j) {
            const struct admit_edge *const fetch = &r->edges[j == ADMIT_RISE ? ADMIT_FETCH : ADMIT_RESUME];
            const struct admit_edge *const sp = &r->edges[j];
            if (fetch->hi && sp->hi)
                emit(chunk, "ACCU64/1 DMEMADMITDELTA %u %u %+d %+d\n", i, j,
                     (int32_t)(fetch->lo - sp->hi), (int32_t)(fetch->hi - sp->lo));
        }
    }
}

void accu_wrapping_dma_bandwidth_report(unsigned id, const struct accu_result *r, struct text_chunk *chunk, accu_text_line line)
{
    if (r->kind == ACCU_SKIPPED || r->kind == ACCU_PENDING)
        return;
    accu_dmem_bw_emit(id, chunk, line);
}

#include "sp_waiting_store_turn.inc"
