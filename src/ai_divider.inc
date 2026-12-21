#include "ai_divider_layout.h"
#include "scratch_code.h"

#define DIVIDER_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.3.zz_ai_divider")))
#define DIVIDER_DATA __attribute__((section(".rodata.accu64.after_scopes.final.3.zz_ai_divider")))

enum {
    DIVIDER_MAGIC = 0x41495332, /* AIS2 */
    DIVIDER_VISITS = 2, DIVIDER_MODES = 4, DIVIDER_ARMS = DIVIDER_VISITS * DIVIDER_MODES,
    DIVIDER_BAD_SETUP = 1, DIVIDER_BAD_FIFO = 2, DIVIDER_BAD_IRQ = 4,
    DIVIDER_BAD_STAMPS = 8, DIVIDER_BAD_CLOCK = 16, DIVIDER_BAD_PHASE = 32,
    DIVIDER_COUNT_HZ = 46875000, DIVIDER_TICK_HZ = 2 * 48681812,
    DIVIDER_SETTLE_COUNT = 8192,
    DIVIDER_CLOCK_SLACK = 4, DIVIDER_PHASE_SLACK = 2,
};
static const uint32_t divider_rates[DIVIDER_MODES] DIVIDER_DATA = {1008, 1520, 2000, 1520};
static const uint32_t divider_bits[DIVIDER_MODES] DIVIDER_DATA = {15, 15, 15, 7};

struct divider_clock { uint32_t lo, hi; };
struct divider_pair { uint32_t lo, status, middle, confirmed, hi; };
struct divider_arm {
    uint32_t sequence, rate, bitrate, delay, flags, wraps, cutoff_lo, cutoff_hi;
    struct accu_ai_sample before, after;
    struct divider_clock dac, bit;
    struct divider_pair pair[AI_DIVIDER_SAMPLES];
};
struct divider_trace {
    uint32_t magic, count, completed, samples, stride, flags, code, cpu_status, mi_mask, vi_control, h_start, v_start;
    struct idle_sample entry;
    struct divider_arm arms[DIVIDER_ARMS];
};

_Static_assert(offsetof(struct divider_arm, dac) == AI_DIVIDER_DAC_CLOCK &&
               offsetof(struct divider_arm, bit) == AI_DIVIDER_BIT_CLOCK &&
               offsetof(struct divider_arm, pair) == AI_DIVIDER_TRACE &&
               sizeof(struct divider_pair) == AI_DIVIDER_PAIR_BYTES &&
               offsetof(struct divider_trace, arms) == 76 &&
               sizeof(struct divider_trace) <= ACCU_probe_packet_BYTES, "AIS2 packet layout");
ACCU_SCRATCH_CHECK(ai_divider_code, AI_DIVIDER_CODE_BYTES, 32);
ACCU_SCRATCH_BEFORE(ai_divider_code, probe_packet);

extern const uint32_t accu_ai_divider_program[], accu_ai_divider_program_end[];

static bool divider_empty(const struct accu_ai_sample *s)
{
    const uint32_t words = s->status | s->confirmed;
    return !s->length && !(words & (AI_BUSY | AI_FULL));
}

static bool divider_clock_fits(unsigned ticks, uint32_t earliest, uint32_t latest)
{
    const uint64_t target = (uint64_t)ticks * DIVIDER_COUNT_HZ;
    const unsigned uncertainty = DIVIDER_CLOCK_SLACK * DIVIDER_COUNT_HZ;
    return target + uncertainty >= (uint64_t)earliest * DIVIDER_TICK_HZ &&
           target <= (uint64_t)latest * DIVIDER_TICK_HZ + uncertainty;
}

struct divider_read {
    uint32_t word, lo, hi;
};

static inline struct divider_read divider_read(const struct divider_arm *arm, unsigned i)
{
    const struct divider_pair *const p = &arm->pair[i / 2];
    return i & 1 ? (struct divider_read){p->confirmed, p->middle, p->hi} :
                   (struct divider_read){p->status, p->lo, p->middle};
}

DIVIDER_CODE static bool divider_step(struct divider_read a, struct divider_read b,
                                     unsigned period, bool *wrapped)
{
    const unsigned before = a.word & 0xffff, after = b.word & 0xffff;
    if (before >= period || after >= period)
        return false;
    *wrapped = after > before && after - before > period / 2;
    const int step = (int)before - (int)after + (*wrapped ? (int)period : 0);
    const int32_t gap = b.lo - a.hi;
    return step >= 0 && divider_clock_fits(step, gap > 1 ? gap - 1 : 0, b.hi - a.lo + 1);
}

DIVIDER_CODE static void divider_check(struct divider_arm *arm, uint32_t mask)
{
    if (!divider_empty(&arm->before) || !divider_empty(&arm->after))
        arm->flags |= DIVIDER_BAD_FIFO;
    if ((arm->before.mi | arm->after.mi) & MI_AI || arm->before.mask != mask || arm->after.mask != mask)
        arm->flags |= DIVIDER_BAD_IRQ;
    const struct divider_pair *const first = &arm->pair[0];
    if (arm->dac.hi - arm->dac.lo > 96 || arm->bit.hi - arm->bit.lo > 96 ||
        arm->bit.lo - arm->dac.hi > 16 || first->lo - arm->bit.hi - arm->delay > 48)
        arm->flags |= DIVIDER_BAD_STAMPS;

    const unsigned period = arm->rate + 2;
    const unsigned samples = 2 * AI_DIVIDER_SAMPLES;
    const struct divider_read opening = divider_read(arm, 0);
    const struct divider_read second = divider_read(arm, 1);
    bool wrapped;
    /* The first word can be an acquisition transient. Establish the
       beginning of the interval with an independently timed step. */
    const unsigned begin = !divider_step(opening, second, period, &wrapped) &&
                           divider_step(second, divider_read(arm, 2), period, &wrapped);
    const struct divider_read origin = begin ? second : opening;
    struct divider_read prior = origin;
    const unsigned first_low = origin.word & 0xffff;
    unsigned raw_previous = first->status & 0xffff;
    unsigned wraps = 0;
    unsigned cut_lo[2] = {0, 0}, cut_hi[2] = {UINT16_MAX, UINT16_MAX};
    unsigned phases = 0;
    for (unsigned i = 0; i < AI_DIVIDER_SAMPLES; ++i) {
        const struct divider_pair *const p = &arm->pair[i];
        if (p->middle - p->lo > 96 || p->hi - p->middle > 96 ||
            (i && p->lo - arm->pair[i - 1].hi > 128))
            arm->flags |= DIVIDER_BAD_STAMPS;
        for (unsigned j = 0; j < 2; ++j) {
            const unsigned index = 2 * i + j;
            const struct divider_read sample = divider_read(arm, index);
            if ((sample.word & (AI_BUSY | AI_FULL | IDLE_FIXED | IDLE_ENABLE)) != IDLE_FIXED)
                arm->flags |= DIVIDER_BAD_FIFO;
            const unsigned low = sample.word & 0xffff;
            arm->wraps += low > raw_previous && low - raw_previous > period / 2;
            raw_previous = low;
            /* Retain the last word as a closing witness. An incoherent
               word is observational only when its adjacent reads
               independently establish the same countdown step. */
            if (index <= begin || index + 1 == samples)
                continue;
            if (!divider_step(prior, sample, period, &wrapped)) {
                bool bridge_wrap;
                if (!divider_step(prior, divider_read(arm, index + 1), period, &bridge_wrap))
                    arm->flags |= DIVIDER_BAD_STAMPS | DIVIDER_BAD_CLOCK;
                continue;
            }
            wraps += wrapped;
            prior = sample;
            if (wraps) {
                const unsigned polarity = !!(sample.word & IDLE_BIT19) ^ (wraps & 1);
                /* The counter and bit can straddle a divider transition
                 * during a STATUS read. Bound their separation with this
                 * read's own Count aperture and the divider clock. */
                const uint64_t elapsed = (uint64_t)(sample.hi - sample.lo) + 1;
                const unsigned uncertainty = DIVIDER_PHASE_SLACK +
                    (elapsed * DIVIDER_TICK_HZ + DIVIDER_COUNT_HZ - 1) / DIVIDER_COUNT_HZ;
                const unsigned earliest = low + 1 > uncertainty ? low + 1 - uncertainty : 0;
                const unsigned latest = low + uncertainty;
                phases |= 1u << polarity;
                if (latest < cut_hi[polarity])
                    cut_hi[polarity] = latest;
                if (earliest > cut_lo[polarity ^ 1])
                    cut_lo[polarity ^ 1] = earliest;
            }
        }
    }
    const unsigned total_ticks = wraps * period + first_low - (prior.word & 0xffff);
    const uint64_t target = (uint64_t)total_ticks * DIVIDER_COUNT_HZ;
    const uint64_t slack = (uint64_t)DIVIDER_CLOCK_SLACK * DIVIDER_COUNT_HZ;
    const uint32_t lower = target < slack ? 0 : (target - slack + DIVIDER_TICK_HZ - 1) / DIVIDER_TICK_HZ;
    const uint32_t upper = (target + slack) / DIVIDER_TICK_HZ;
    accu_timing_overlaps(prior.lo - origin.hi - 1, prior.hi - origin.lo + 1, lower, upper);
    if (wraps < 4)
        arm->flags |= DIVIDER_BAD_STAMPS;
    if (wraps < 4 ||
        !divider_clock_fits(total_ticks, prior.lo - origin.hi - 1, prior.hi - origin.lo + 1))
        arm->flags |= DIVIDER_BAD_CLOCK;

    /* The short divider has no qualified per-step bit-19 model.
     * Retain its transitions after grading the independent countdown. */
    if (arm->rate == 1008)
        return;

    const unsigned observed = arm->rate == 2000 ? 974 : arm->bitrate == 7 ? 1006 : 494;
    for (unsigned i = 0; i < 2; ++i) {
        if (phases != 3 || cut_lo[i] > cut_hi[i])
            continue;
        arm->cutoff_lo = cut_lo[i];
        arm->cutoff_hi = cut_hi[i];
    }
    if (arm->cutoff_hi < observed - 4 || arm->cutoff_lo > observed + 4)
        arm->flags |= DIVIDER_BAD_PHASE;
}

DIVIDER_CODE static void divider_restore(void)
{
    accu_ai_cleanup_setup_descriptor();
    accu_probe_restore_video();
}

DIVIDER_CODE static void ai_divider_scope(struct accu_result *r)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(r, ACCU_SKIP_TARGETED);
        return;
    }
    volatile uint32_t *const write = (void *)0xa4500000;
    volatile uint32_t *const vi = (void *)0xa4400000;
    struct divider_trace *const trace = (void *)ACCU_SCRATCH(probe_packet);
    const size_t bytes = (accu_ai_divider_program_end - accu_ai_divider_program) * sizeof(uint32_t);
    boot_trace = NULL;
    memset(trace, 0, sizeof *trace);
    trace->magic = DIVIDER_MAGIC;
    trace->count = DIVIDER_ARMS;
    trace->samples = AI_DIVIDER_SAMPLES;
    trace->stride = sizeof(struct divider_arm);
    trace->code = (uintptr_t)ACCU_SCRATCH(ai_divider_code);

    uint32_t sr;
    __asm__ volatile("mfc0 %0,$12" : "=r"(sr));
    __asm__ volatile("mtc0 %0,$12; nop; nop; nop" :: "r"(sr & ~1u) : "memory");
    __asm__ volatile("mfc0 %0,$12" : "=r"(trace->cpu_status));
    trace->entry.lo = TICKS_READ();
    trace->entry.regs = accu_ai_sample_status();
    trace->entry.hi = TICKS_READ();
    trace->mi_mask = trace->entry.regs.mask;
    const struct accu_ai_sample *const entry = &trace->entry.regs;
    if (bytes > ACCU_ai_divider_code_BYTES || entry->length ||
        ((entry->status | entry->confirmed) & AI_FULL)) {
        trace->flags = DIVIDER_BAD_SETUP;
        goto done;
    }

    accu_probe_save_video();
    accu_on_cleanup(divider_restore);
    if (!accu_probe_quiet_ntsc_video()) {
        trace->flags = DIVIDER_BAD_SETUP;
        goto done;
    }
    /* Match the cold scope's empty video window after draining any
     * inherited fetches from the menu. */
    vi[10] = 0;
    __asm__ volatile("sync" ::: "memory");
    trace->vi_control = vi[0];
    trace->h_start = vi[9];
    trace->v_start = vi[10];
    if (trace->vi_control || trace->h_start || trace->v_start) {
        trace->flags = DIVIDER_BAD_SETUP;
        goto done;
    }
    if (((entry->status | entry->confirmed) & AI_BUSY) && !accu_ai_finish_empty()) {
        trace->flags = DIVIDER_BAD_SETUP;
        goto done;
    }
    write[AI_CONTROL] = 0;
    write[AI_STATUS] = 0;
    __asm__ volatile("sync" ::: "memory");
    accu_install_code(ACCU_SCRATCH(ai_divider_code), accu_ai_divider_program, bytes);

    for (unsigned v = 0; v < DIVIDER_VISITS; ++v) {
        for (unsigned j = 0; j < DIVIDER_MODES; ++j) {
            const unsigned mode = v ? DIVIDER_MODES - j - 1 : j;
            struct divider_arm *const arm = &trace->arms[v * DIVIDER_MODES + mode];
            arm->sequence = trace->completed + 1;
            arm->rate = divider_rates[mode];
            arm->bitrate = divider_bits[mode];
            /* The preceding divider continues to its reload. Even a
             * 14-bit maximum period plus two DAC ticks fits in 8192 Count. */
            arm->delay = DIVIDER_SETTLE_COUNT + v * 41;
            arm->before = accu_ai_sample_status();
            ((void (*)(struct divider_arm *))ACCU_SCRATCH(ai_divider_code))(arm);
            arm->after = accu_ai_sample_status();
            divider_check(arm, trace->mi_mask);
            trace->flags |= arm->flags;
            ++trace->completed;
        }
    }
done:
    data_cache_hit_writeback(trace, sizeof *trace);
    accu_probe_capture(AI_BOOT_SETUP_ID, trace, sizeof *trace);
    accu_exact_scored(r, trace->flags, DIVIDER_BAD_CLOCK);
}
