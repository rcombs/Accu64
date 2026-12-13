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
    DIVIDER_CLOCK_SLACK = 4, DIVIDER_MAX_ODD_STEPS = 8, DIVIDER_PHASE_SLACK = 2,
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
    const unsigned first_low = first->status & 0xffff;
    unsigned previous = first_low, previous_bit = !!(first->status & IDLE_BIT19);
    uint32_t previous_lo = first->lo, previous_hi = first->middle;
    unsigned greatest = previous, odd_steps = 0, within = 0, between = 0;
    unsigned cut_lo[2] = {0, 0}, cut_hi[2] = {UINT16_MAX, UINT16_MAX};
    unsigned phases = 0;
    for (unsigned i = 0; i < AI_DIVIDER_SAMPLES; ++i) {
        const struct divider_pair *const p = &arm->pair[i];
        if (p->middle - p->lo > 96 || p->hi - p->middle > 96 ||
            (i && p->lo - arm->pair[i - 1].hi > 128))
            arm->flags |= DIVIDER_BAD_STAMPS;
        const uint32_t words[] = {p->status, p->confirmed};
        const uint32_t clocks[] = {p->lo, p->middle, p->hi};
        for (unsigned j = 0; j < 2; ++j) {
            const uint32_t word = words[j];
            if ((word & (AI_BUSY | AI_FULL | IDLE_FIXED | IDLE_ENABLE)) != IDLE_FIXED)
                arm->flags |= DIVIDER_BAD_FIFO;
            const unsigned low = word & 0xffff;
            const unsigned bit = !!(word & IDLE_BIT19);
            const bool wrapped = low > previous && low - previous > period / 2;
            const int32_t gap = clocks[j] - previous_hi;
            const int step = (int)previous - (int)low + (wrapped ? (int)period : 0);
            const bool coherent = step >= 0 && divider_clock_fits(step, gap > 1 ? gap - 1 : 0,
                                                                  clocks[j + 1] - previous_lo + 1);
            odd_steps += (i || j) && !coherent;
            arm->wraps += wrapped;
            if (arm->wraps && previous_bit != bit) {
                between += wrapped;
                within += !wrapped;
            }
            previous = low;
            previous_bit = bit;
            previous_lo = clocks[j];
            previous_hi = clocks[j + 1];
            if (low > greatest)
                greatest = low;

            if (coherent && arm->wraps) {
                const unsigned polarity = bit ^ (arm->wraps & 1);
                phases |= 1u << polarity;
                if (low < cut_hi[polarity])
                    cut_hi[polarity] = low;
                if (low >= cut_lo[polarity ^ 1])
                    cut_lo[polarity ^ 1] = low + 1;
            }
        }
    }
    /* The long-baseline clock check spans the sample aperture. Isolated
       readback steps are counted separately from the large upward wraps. */
    const unsigned total_ticks = arm->wraps * period + first_low - previous;
    const uint64_t target = (uint64_t)total_ticks * DIVIDER_COUNT_HZ;
    const uint64_t slack = (uint64_t)DIVIDER_CLOCK_SLACK * DIVIDER_COUNT_HZ;
    const uint32_t lower = target < slack ? 0 : (target - slack + DIVIDER_TICK_HZ - 1) / DIVIDER_TICK_HZ;
    const uint32_t upper = (target + slack) / DIVIDER_TICK_HZ;
    accu_timing_overlaps(previous_lo - first->middle - 1, previous_hi - first->lo + 1, lower, upper);
    if (arm->wraps < 4 || greatest >= period || greatest + 192 < arm->rate || odd_steps > DIVIDER_MAX_ODD_STEPS)
        arm->flags |= DIVIDER_BAD_STAMPS;
    if (arm->wraps < 4 || greatest >= period || greatest + 192 < arm->rate ||
        odd_steps > DIVIDER_MAX_ODD_STEPS ||
        !divider_clock_fits(total_ticks, previous_lo - first->middle - 1, previous_hi - first->lo + 1))
        arm->flags |= DIVIDER_BAD_CLOCK;

    if (arm->rate == 1008) {
        /* At this divider the cold bit-19 changes cluster at wraps.
           The entire trace is still available for in-period exceptions. */
        if (between < arm->wraps / 4 || within * 3 > between)
            arm->flags |= DIVIDER_BAD_PHASE;
        return;
    }

    const unsigned observed = arm->rate == 2000 ? 974 : arm->bitrate == 7 ? 1006 : 494;
    for (unsigned i = 0; i < 2; ++i) {
        if (phases != 3 || cut_lo[i] > cut_hi[i] + 2 * DIVIDER_PHASE_SLACK)
            continue;
        arm->cutoff_lo = cut_lo[i] > DIVIDER_PHASE_SLACK ? cut_lo[i] - DIVIDER_PHASE_SLACK : 0;
        arm->cutoff_hi = cut_hi[i] + DIVIDER_PHASE_SLACK;
    }
    if (arm->cutoff_hi < observed - 4 || arm->cutoff_lo > observed + 4)
        arm->flags |= DIVIDER_BAD_PHASE;
}

DIVIDER_CODE static void ai_divider_scope(struct accu_result *r)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(r, ACCU_SKIP_TARGETED);
        return;
    }
    volatile uint32_t *const write = (void *)0xa4500000;
    volatile const uint32_t *const vi = (void *)0xa4400000;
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
    trace->vi_control = vi[0];
    trace->h_start = vi[9];
    trace->v_start = vi[10];
    const struct accu_ai_sample *const entry = &trace->entry.regs;
    if (bytes > ACCU_ai_divider_code_BYTES || entry->length ||
        ((entry->status | entry->confirmed) & AI_FULL)) {
        trace->flags = DIVIDER_BAD_SETUP;
        goto done;
    }

    accu_on_cleanup(accu_ai_cleanup_setup_descriptor);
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
            arm->delay = 192 + v * 41;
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
