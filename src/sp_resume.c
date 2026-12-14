#include "accu64.h"
#include "device_overlap.h"
#include "probe_capture.h"
#include "probe_timing.h"
#include "rdp_vi.h"
#include "rdram_fixtures.h"
#include "sp_resume.h"

#include <libdragon.h>
#include <string.h>

enum {
    MAGIC = 0x53505257, LINE = 114, VI_REGS = 14,
    VISITS = 2, APERTURES = 2, SEEDS = 8, ARMS = VISITS * 4 * APERTURES * SEEDS,
    CONTROL = 0x13016, V_PASS = 0x002501ff,
    VI_CURRENT = 4, SP_SIG2 = 0x200, MI_SP = 1, AI_BUSY = 0x40000000,
    WAIT_BEAM = 2000000, WAIT_SP = 100000,
    BAD_SETUP = 1, BAD_PHASE = 2, BAD_SP = 4, BAD_IRQ = 8, BAD_WORK = 16, BAD_AI = 32,
    BAD_TIMING = 64,
};
#define INPUT (ACCU_SCRATCH(cache_probe_arena) + 0x1000)
#define SAMPLE (ACCU_SCRATCH(cache_probe_arena) + 0x0800)

struct stamp { uint32_t lo, value, hi; };
struct dispatch {
    uint32_t enable, entry, ack_lo, ack_mi, ack_hi, epc;
    volatile uint32_t delivered;
    uint32_t continued, begin, begin_phase, end, end_phase;
};
_Static_assert(offsetof(struct dispatch, enable) == SP_RESUME_ENABLE &&
               offsetof(struct dispatch, entry) == SP_RESUME_IRQ_ENTRY &&
               offsetof(struct dispatch, ack_lo) == SP_RESUME_ACK_LO &&
               offsetof(struct dispatch, ack_mi) == SP_RESUME_ACK_MI &&
               offsetof(struct dispatch, ack_hi) == SP_RESUME_ACK_HI &&
               offsetof(struct dispatch, epc) == SP_RESUME_EPC &&
               offsetof(struct dispatch, delivered) == SP_RESUME_DELIVERED &&
               offsetof(struct dispatch, continued) == SP_RESUME_CONTINUE &&
               offsetof(struct dispatch, begin) == SP_RESUME_BEGIN &&
               offsetof(struct dispatch, begin_phase) == SP_RESUME_BEGIN_PHASE &&
               offsetof(struct dispatch, end) == SP_RESUME_END &&
               offsetof(struct dispatch, end_phase) == SP_RESUME_END_PHASE,
               "Assembly dispatch slots");

struct sample {
    uint32_t visit, cold, audio, aperture, seed, deadline;
    struct stamp old_line, line, sp_clear, sp_set;
    uint32_t ai_submit_lo, ai_submit_hi, ai_status, ai_len, release_lo, release_hi, sp_status;
    struct dispatch irq;
    uint32_t returned, after_beam, after_ai_status, after_ai_len, after_mi, checksum, resident, failed;
};
struct resume_report {
    volatile uint32_t magic;
    uint32_t version, ready, completed, failed, address, checksum, pc_lo, pc_hi;
    uint32_t vi[VI_REGS], idle_before[4], idle_after[4];
    struct sample arms[ARMS];
};
#define trace (*(struct resume_report *)ACCU_SCRATCH(probe_packet))
_Static_assert(sizeof trace <= ACCU_probe_packet_BYTES, "SP continuation report fits the packet view");
ACCU_SCRATCH_BEFORE(cache_probe_arena, probe_packet);
_Static_assert(sizeof(struct sample) == 45 * sizeof(uint32_t), "Stable sample wire layout");
_Static_assert(0x0800 + sizeof(struct sample) <= 0x1000 &&
               0x1000 + SP_RESUME_LINES * 16 <= ACCU_cache_probe_arena_BYTES,
               "Timed record and cache input have separate indexes");

extern void accu_sp_resume_warm(void);
extern uint32_t accu_sp_resume_work(struct dispatch *, uint32_t sr_enable, uint32_t sr_disable, const void *);
extern void accu_sp_resume_ip2(void), inthandler(void);
extern const char accu_sp_resume_gate[], accu_sp_resume_continue[];
static volatile uint32_t *const vi = (void *)0xa4400000u;
static volatile uint32_t *const sp = (void *)0xa4040010u;
static volatile const uint32_t *const mi = (void *)0xa4300008u;
static volatile uint32_t *const mask = (void *)0xa430000cu;
static volatile const uint32_t *const ai = (void *)0xa4500000u;
static volatile const uint32_t *const dpc = (void *)0xa410000cu;
static volatile const uint32_t *const pi = (void *)0xa4600010u;
static volatile const uint32_t *const si = (void *)0xa4800018u;
static volatile uint32_t *const vector = (void *)0x80000180u;
static uint32_t saved_vi[VI_REGS], saved_mask, saved_vector;
static bool sp_owned, vector_owned;

static void set_vector(uint32_t value)
{
    *vector = value;
    data_cache_hit_writeback((void *)vector, 8);
    inst_cache_hit_invalidate((void *)vector, 8);
    __asm__ volatile("sync" ::: "memory");
}

static uint32_t jump_word(void (*entry)(void))
{
    return 0x08000000u | (((uintptr_t)entry >> 2) & 0x03ffffffu);
}

static uint32_t mask_write(uint32_t value)
{
    uint32_t command = 0;
    for (unsigned i = 0; i < 6; ++i)
        command |= (value & (1u << i) ? 2u : 1u) << (2 * i);
    return command;
}

static void restore(void)
{
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    *mask = 0x555;
    if (vector_owned)
        set_vector(saved_vector);
    if (sp_owned)
        accu_overlap_sp_restore();
    accu_overlap_ai_restore();
    vi[0] = 0;
    for (unsigned i = 1; i < VI_REGS; ++i)
        if (i != VI_CURRENT)
            vi[i] = saved_vi[i];
    vi[0] = saved_vi[0];
    *mask = mask_write(saved_mask);
}

static inline __attribute__((always_inline)) struct stamp read_register(volatile const uint32_t *reg)
{
    const uint32_t lo = TICKS_READ();
    const uint32_t value = *reg;
    return (struct stamp){lo, value, TICKS_READ()};
}

static bool anchor(struct sample *r)
{
    struct stamp last = read_register(vi + VI_CURRENT);
    const uint32_t start = last.lo;
    do {
        const struct stamp now = read_register(vi + VI_CURRENT);
        if ((last.value & 0x3fe) == LINE - 2 && (now.value & 0x3fe) == LINE) {
            r->old_line = last;
            r->line = now;
            return true;
        }
        last = now;
    } while (TICKS_READ() - start < WAIT_BEAM);
    return false;
}

static uint32_t input_word(unsigned i)
{
    return 0x33281769u ^ (i * 0x10217u);
}

static unsigned resident_lines(void)
{
    unsigned count = 0;
    for (unsigned i = 0; i < SP_RESUME_LINES; ++i) {
        const uint8_t *const address = INPUT + i * 16;
        uint32_t tag;
        __asm__ volatile("cache 0x05,0(%1); nop; nop; nop; mfc0 %0,$28; nop"
                         : "=r"(tag) : "r"(address) : "memory");
        count += (tag & 0xffffff80u) == (((PhysicalAddr(address) & 0x1ffff000u) >> 4) | 0x80u);
    }
    return count;
}

static bool idle_snapshot(uint32_t dest[4])
{
    dest[0] = *sp;
    dest[1] = *dpc;
    dest[2] = *pi;
    dest[3] = *si;
    return (dest[0] & 0xf) == 1 && !(dest[1] & 0x740) && !((dest[2] | dest[3]) & 3) && !(*mi & 0x21);
}

static uint32_t measure(struct sample *r, uint32_t sr)
{
    accu_sp_resume_park();
    if (r->cold) {
        data_cache_hit_invalidate(INPUT, SP_RESUME_LINES * 16);
    } else {
        for (unsigned i = 0; i < SP_RESUME_LINES; ++i)
            (void)((volatile const uint32_t *)INPUT)[4 * i];
    }
    if (!anchor(r))
        return BAD_PHASE;
    r->deadline = r->line.hi + 192 + 512 * r->aperture + 24 * r->seed;
    while ((int32_t)(TICKS_READ() - r->deadline) < 0) {}
    r->ai_submit_lo = TICKS_READ();
    accu_overlap_ai_start(r->audio);
    r->ai_submit_hi = TICKS_READ();
    r->resident = resident_lines();
    if (r->resident != (r->cold ? 0 : SP_RESUME_LINES))
        return BAD_WORK;
    /* Everything from here to the IRQ runs in the same cache-sized overlay
     * or in the exception vector. Keep cache traffic outside the SP aperture. */
    accu_sp_resume_warm();
    r->sp_clear = read_register(mi);
    if (r->sp_clear.value & MI_SP)
        return BAD_SP;
    r->release_lo = TICKS_READ();
    *sp = 1;
    r->release_hi = TICKS_READ();
    do {
        r->sp_set = read_register(mi);
        if (r->sp_set.value & MI_SP)
            break;
        r->sp_clear = r->sp_set;
    } while (r->sp_set.hi - r->release_lo < WAIT_SP);
    r->sp_status = *sp;
    if (!(r->sp_set.value & MI_SP) || (r->sp_status & (SP_SIG2 | 0x4f)) != (SP_SIG2 | 1))
        return BAD_SP;

    r->ai_status = ai[3];
    r->ai_len = ai[1];
    *mask = 2;
    r->checksum = accu_sp_resume_work(&r->irq, (sr & ~0xff00u) | 0x401, sr, INPUT);
    r->returned = TICKS_READ();
    *mask = 1;
    r->after_beam = vi[VI_CURRENT];
    r->after_ai_status = ai[3];
    r->after_ai_len = ai[1];
    r->after_mi = *mi;
    uint32_t result = 0;
    if (r->irq.delivered != 1 || ((r->irq.ack_mi | r->after_mi) & MI_SP) ||
        r->irq.epc < trace.pc_lo || r->irq.epc >= trace.pc_hi)
        result |= BAD_IRQ;
    if (!r->irq.begin || r->checksum != trace.checksum || r->irq.end - r->irq.begin > WAIT_SP)
        result |= BAD_WORK;
    if (r->audio ? (!(r->ai_status & r->after_ai_status & AI_BUSY) || !r->ai_len ||
                    !r->after_ai_len || r->after_ai_len > r->ai_len)
                 : (r->ai_len || r->after_ai_len || ((r->ai_status | r->after_ai_status) & AI_BUSY)))
        result |= BAD_AI;
    if (!accu_overlap_ai_drain())
        result |= BAD_AI;
    return result;
}

static bool valid_timing(const struct sample *r)
{
    const uint32_t count = r->irq.end - r->irq.begin;
    const uint32_t opening = r->irq.begin_phase - r->irq.begin;
    const uint32_t closing = r->irq.end_phase - r->irq.end;
    const uint32_t ack_to_open_lo = r->irq.begin - r->irq.ack_hi;
    const uint32_t ack_to_open_hi = r->irq.begin - r->irq.ack_lo;
    const uint32_t start = r->old_line.lo;
    const uint32_t points[] = {
        r->old_line.hi, r->line.lo, r->line.hi, r->deadline, r->ai_submit_lo, r->ai_submit_hi,
        r->release_lo, r->release_hi, r->sp_set.lo, r->sp_set.hi, r->irq.enable, r->irq.entry,
        r->irq.ack_lo, r->irq.ack_hi, r->irq.continued, r->irq.begin, r->irq.begin_phase,
        r->irq.end, r->irq.end_phase, r->returned,
    };
    uint32_t previous = 0;
    for (unsigned i = 0; i < sizeof points / sizeof *points; ++i) {
        const uint32_t next = points[i] - start;
        if (!accu_timing_in_range(next, previous, (WAIT_SP)-1))
            return false;
        previous = next;
    }
    if ((!opening || !accu_timing_at_most(opening, 2) || !closing || !accu_timing_at_most(closing, 2) ||
         !accu_timing_at_most(r->sp_set.lo - r->sp_clear.hi, 1000) || !(r->irq.begin - r->line.hi) ||
         !accu_timing_at_most(2 * (r->irq.begin - start) + opening - 1, (5600) - 1) ||
         !accu_timing_at_most(ack_to_open_lo, 23) || !accu_timing_at_least(ack_to_open_hi, 9)))
        return false;
    /* The measured worker begins after ACK with all of its I-cache lines warm. */
    return (r->cold || (accu_timing_in_range(count, 1323, 1323) && accu_timing_in_range(opening, closing, closing)));
}

__attribute__((cold, noinline)) static bool score_timing(void)
{
    struct signed_window cold[VISITS][2][APERTURES][SEEDS] = {0};
    for (unsigned i = 0; i < trace.completed; ++i) {
        const struct sample *const r = &trace.arms[i];
        if (!valid_timing(r))
            return false;
        if (r->cold) {
            const uint32_t begin_half = r->irq.begin_phase - r->irq.begin;
            const uint32_t end_half = r->irq.end_phase - r->irq.end;
            const int32_t clocks = 2 * (r->irq.end - r->irq.begin) + end_half - begin_half;
            cold[r->visit][r->audio][r->aperture][r->seed] = (struct signed_window){clocks, clocks};
        }
    }
    /* Keep queued and idle AI, both openings and reciprocal visits separate.
     * The usual cold return is repeatable even when individual arms stall. */
    const struct signed_window usual_cold = {3733, 3734};
    for (unsigned visit = 0; visit < VISITS; ++visit)
        for (unsigned audio = 0; audio < 2; ++audio)
            for (unsigned aperture = 0; aperture < APERTURES; ++aperture)
                if (!accu_score_median_overlaps(cold[visit][audio][aperture], SEEDS, usual_cold))
                    return false;
    return true;
}

static void run(struct accu_result *result)
{
    accu_timing_relative();
    vector_owned = sp_owned = false;
    /* Menu USB traffic can leave raw PI pending with PI DMA idle.
       The gate masks PI and SI and checks their DMA status separately. */
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if ((*mi & 0x21) || (*dpc & 0x740) || ((*pi | *si) & 3u)) {
        accu_exact(result, BAD_SETUP, 0);
        return;
    }
    saved_mask = *mask;
    for (unsigned i = 0; i < VI_REGS; ++i)
        saved_vi[i] = vi[i];
    if (!accu_overlap_ai_claim(result))
        return;
    sp_owned = accu_overlap_sp_claim(result);
    accu_on_cleanup(restore);
    if (!sp_owned)
        return;
    const uint32_t sr = C0_STATUS() & ~1u;
    C0_WRITE_STATUS(sr);
    *mask = 0x555;
    memset(&trace, 0, sizeof trace);
    trace.version = 1;
    trace.pc_lo = (uintptr_t)accu_sp_resume_gate;
    trace.pc_hi = (uintptr_t)accu_sp_resume_continue;
    trace.address = (uintptr_t)INPUT;
    trace.magic = MAGIC;
    accu_probe_capture(SP_RESUME_ID, &trace, sizeof trace);
    saved_vector = *vector;
    if (saved_vector != jump_word(inthandler) || vector[1] || (sr & 0x400006u) ||
        !accu_sp_resume_prepare() || !idle_snapshot(trace.idle_before)) {
        trace.failed = BAD_SETUP;
    } else {
        vector_owned = true;
        set_vector(jump_word(accu_sp_resume_ip2));
        uint32_t *const data = (void *)INPUT;
        for (unsigned i = 0; i < SP_RESUME_LINES * 4; ++i)
            data[i] = input_word(i);
        for (unsigned i = 0; i < SP_RESUME_LINES; ++i)
            trace.checksum += SP_RESUME_ROUNDS * input_word(4 * i);
        data_cache_hit_writeback_invalidate(data, SP_RESUME_LINES * 16);
        const uint32_t mode[VI_REGS] = {
            CONTROL, 0, 320, 1023, 0, 0x03e52239, 525, 3093, 0x0c150c15,
            0, V_PASS, 0x000e0204, 512, 1024,
        };
        vi[0] = 0;
        for (unsigned i = 1; i < VI_REGS; ++i)
            if (i != VI_CURRENT)
                vi[i] = mode[i];
        if (!accu_vi_start_scanout(CONTROL, 0, V_PASS))
            trace.failed = BAD_SETUP;
        for (unsigned i = 0; i < VI_REGS; ++i)
            trace.vi[i] = vi[i];

        for (unsigned visit = 0; visit < VISITS && !trace.failed; ++visit)
            for (unsigned i = 0; i < ARMS / VISITS && !trace.failed; ++i) {
                const unsigned n = visit ? ARMS / VISITS - i - 1 : i;
                struct sample *const r = (void *)SAMPLE;
                memset(r, 0, sizeof *r);
                r->visit = visit;
                r->cold = (n / (4 * SEEDS)) & 1;
                r->audio = (n / (2 * SEEDS)) & 1;
                r->aperture = (n / SEEDS) & 1;
                r->seed = n % SEEDS;
                r->failed = measure(r, sr);
                trace.arms[trace.completed++] = *r;
                trace.failed |= r->failed;
            }
        const volatile uint32_t *const backing = UncachedAddr(data);
        for (unsigned i = 0; i < SP_RESUME_LINES * 4; ++i)
            if (backing[i] != input_word(i))
                trace.failed |= BAD_WORK;
        if (!idle_snapshot(trace.idle_after))
            trace.failed |= BAD_SETUP;
        if ((!trace.failed && !score_timing()))
            trace.failed |= BAD_TIMING;
    }
    trace.ready = 1;
    data_cache_hit_writeback(&trace, sizeof trace);
    accu_exact_scored(result, trace.failed, BAD_TIMING);
}

ACCU_TEST_TABLE(accu_sp_resume_tests) = {
    ACCU_ON_DEMAND(SP_RESUME_ID, "cpu.sp-completion-resume [ppm]", run, .flags = ACCU_TEST_QUIET),
    {0},
};
