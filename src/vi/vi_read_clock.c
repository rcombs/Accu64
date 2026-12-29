#include "fault.h"
#include "probe_capture.h"
#include "rdram_fixtures.h"
#include "test_policy.h"

#include <rdk.h>
#include <stddef.h>
#include <stdint.h>

enum {
    MAGIC = 0x56495231, SEED = 0x45a9, ACTIVE_CONTROL = 0x301e,
    MODES = 2, SOURCES = 3, SCHEDULES = 2, MASKS = 4, REPEATS = 32, VI_REGS = 14,
    BAD_DEVICE = 2, BAD_BEAM = 4, BAD_READBACK = 8, BAD_COUNT = 16,
};
enum { READ_CURRENT, READ_WIDTH, READ_MI_VERSION };
enum { SP, DPC, DPC_START, DPC_END, DPC_CURRENT, AI, AI_LEN, PI, SI, DEVICES };

static const uint32_t addresses[SOURCES] = {0xa4400010u, 0xa4400008u, 0xa4300004u};
static volatile uint32_t *const vi = (void *)0xa4400000u;

struct sample {
    uint32_t start, middle, end, first, second, sum;
};
_Static_assert(sizeof(struct sample) == 24 && offsetof(struct sample, sum) == 20, "Assembly result layout");

typedef void (*probe)(uint32_t address, uint32_t seed, struct sample *, unsigned phase);
#define DECLARE(name) extern void vi_read_##name(uint32_t, uint32_t, struct sample *, unsigned)
DECLARE(spaced_alu);
DECLARE(spaced_first);
DECLARE(spaced_second);
DECLARE(spaced_pair);
DECLARE(adjacent_alu);
DECLARE(adjacent_first);
DECLARE(adjacent_second);
DECLARE(adjacent_pair);
#undef DECLARE

static const probe probes[SCHEDULES][MASKS] = {
    {vi_read_spaced_alu, vi_read_spaced_first, vi_read_spaced_second, vi_read_spaced_pair},
    {vi_read_adjacent_alu, vi_read_adjacent_first, vi_read_adjacent_second, vi_read_adjacent_pair},
};

struct mode_trace {
    uint32_t vi[VI_REGS], before[DEVICES], after[DEVICES];
    uint32_t beam_initial, beam_ready, beam_wait, references[2][SOURCES];
    struct sample samples[REPEATS][SOURCES][SCHEDULES][MASKS];
};

struct vi_read_report {
    uint32_t magic, version, ready, failed, tv, completed, repeats, modes,
             sources, schedules, masks, seed, addresses[SOURCES], reserved;
    struct mode_trace mode[MODES];
};
#define report (*(struct vi_read_report *)ACCU_SCRATCH(probe_packet))
_Static_assert(sizeof report <= ACCU_probe_packet_BYTES, "VI read packet scratch capacity");
_Static_assert(sizeof report == 37256, "USB packet layout");

static uint32_t reg(uint32_t address)
{
    return *(volatile const uint32_t *)(uintptr_t)address;
}

static void snapshot(uint32_t state[DEVICES])
{
    static const uint32_t registers[DEVICES] = {
        0xa4040010u, 0xa410000cu, 0xa4100000u, 0xa4100004u, 0xa4100008u,
        0xa450000cu, 0xa4500004u, 0xa4600010u, 0xa4800018u,
    };
    for (unsigned i = 0; i < DEVICES; ++i)
        state[i] = reg(registers[i]);
}

static bool idle(const uint32_t state[DEVICES])
{
    return (state[SP] & 0xdu) == 1 && !(state[DPC] & 0x740) && !state[AI_LEN] &&
           !(state[AI] & 0x82000000u) && !(state[PI] & 3) && !(state[SI] & 3);
}

static bool stable(const uint32_t before[DEVICES], const uint32_t after[DEVICES])
{
    for (unsigned i = 0; i < DEVICES; ++i)
        if ((before[i] ^ after[i]) & (i == AI ? 0xc2000000u : UINT32_MAX))
            return false;
    return true;
}

static void program_video(unsigned mode)
{
    /* Match the earlier NTSC beam geometry with H_START zero in both arms. */
    const uint32_t values[VI_REGS] = {
        0, 0x340000, 320, 1023, 0, 0x03e52239, 525, 3093, 0x0c150c15,
        0, 0x002501ff, 0x000e0204, 512, 1024,
    };
    vi[0] = 0;
    for (unsigned i = 1; i < VI_REGS; ++i)
        if (i != 4)
            vi[i] = values[i];
    vi[0] = mode ? ACTIVE_CONTROL : 0;
    __asm__ volatile("sync" ::: "memory");
}

static bool valid_word(unsigned source, uint32_t word, uint32_t expected)
{
    return source == READ_CURRENT ? word < 1024 : word == expected;
}

static uint32_t measure(unsigned mode)
{
    struct mode_trace *const trace = &report.mode[mode];
    program_video(mode);
    trace->beam_initial = vi[4];
    trace->beam_ready = trace->beam_initial;
    if (mode) {
        const uint32_t start = TICKS_READ();
        do {
            trace->beam_ready = vi[4];
            trace->beam_wait = TICKS_READ() - start;
        } while ((trace->beam_ready & 0x3fe) == (trace->beam_initial & 0x3fe) && trace->beam_wait < 2000000);
        if ((trace->beam_ready & 0x3fe) == (trace->beam_initial & 0x3fe))
            return BAD_BEAM;
    }
    snapshot(trace->before);
    if (!idle(trace->before))
        return BAD_DEVICE;
    for (unsigned i = 0; i < VI_REGS; ++i)
        trace->vi[i] = vi[i];
    for (unsigned i = 0; i < SOURCES; ++i)
        trace->references[0][i] = reg(addresses[i]);

    uint32_t failure = 0;
    const uint32_t origin = TICKS_READ();
    for (unsigned repeat = 0; repeat < REPEATS; ++repeat) {
        const bool reverse = repeat & 1;
        for (unsigned s = 0; s < SOURCES; ++s) {
            const unsigned source = reverse ? SOURCES - 1 - s : s;
            for (unsigned i = 0; i < SCHEDULES; ++i) {
                const unsigned schedule = i ^ reverse;
                for (unsigned m = 0; m < MASKS; ++m) {
                    const unsigned mask = reverse ? MASKS - 1 - m : m;
                    struct sample *const sample = &trace->samples[repeat][source][schedule][mask];
                    sample->start = origin;
                    probes[schedule][mask](addresses[source], SEED, sample, 2 * ((repeat / 2) % 3) + 1);
                    const struct sample *const first = &trace->samples[repeat][source][schedule][reverse ? MASKS - 1 : 0];
                    if ((sample->start - origin) % 3 != (first->start - origin) % 3)
                        failure |= BAD_COUNT;
                    const uint32_t expected = trace->references[0][source];
                    if ((mask & 1 ? !valid_word(source, sample->first, expected) : sample->first != SEED) ||
                        (mask & 2 ? !valid_word(source, sample->second, expected) : sample->second != SEED) ||
                        sample->sum != sample->first + sample->second)
                        failure |= BAD_READBACK;
                    const uint32_t middle = sample->middle - sample->start;
                    if (!middle || middle >= sample->end - sample->start || sample->end - sample->start >= 512)
                        failure |= BAD_COUNT;
                }
            }
        }
    }
    for (unsigned i = 0; i < SOURCES; ++i)
        trace->references[1][i] = reg(addresses[i]);
    if (trace->references[0][READ_WIDTH] != 320 || trace->references[1][READ_WIDTH] != 320 ||
        !trace->references[0][READ_MI_VERSION] || trace->references[0][READ_MI_VERSION] != trace->references[1][READ_MI_VERSION])
        failure |= BAD_READBACK;
    snapshot(trace->after);
    if (!idle(trace->after) || !stable(trace->before, trace->after))
        failure |= BAD_DEVICE;
    return failure;
}

static uint32_t saved[VI_REGS];

/* Mask zero supplies the baseline for the same video mode, source,
 * schedule and repeat. Subtract it at both stamps so a delayed read cannot
 * pass by catching up before the end. A pair of reads has its own Count
 * band, and MI_VERSION is faster than the other sources. */
static bool timing_matches(void)
{
    for (unsigned mode = 0; mode < MODES; ++mode)
        for (unsigned source = 0; source < SOURCES; ++source)
            for (unsigned schedule = 0; schedule < SCHEDULES; ++schedule)
                for (unsigned arm = 1; arm < MASKS; ++arm) {
                    const bool mi_version = source == READ_MI_VERSION;
                    const bool pair = arm == MASKS - 1;
                    const int32_t lo = pair ? (mi_version ? 11 : 21) : (mi_version ? 5 : 10);
                    const int32_t hi = pair ? (mi_version ? 12 : 22) : (mi_version ? 6 : 12);
                    for (unsigned i = 0; i < REPEATS; ++i) {
                        const struct sample *s = report.mode[mode].samples[i][source][schedule];
                        const int32_t middle = (s[arm].middle - s[arm].start) - (s[0].middle - s[0].start);
                        const int32_t end = (s[arm].end - s[arm].start) - (s[0].end - s[0].start);
                        if (!accu_timing_in_range(middle, lo, hi) || !accu_timing_in_range(end, lo, hi))
                            return false;
                    }
                }
    return true;
}

static void restore_video(void)
{
    vi[0] = 0;
    for (unsigned i = 1; i < VI_REGS; ++i)
        if (i != 4)
            vi[i] = saved[i];
    vi[0] = saved[0];
    __asm__ volatile("sync" ::: "memory");
}

static void read_clock(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    memset(&report, 0, sizeof report);
    report.magic = MAGIC;
    report.version = 1;
    report.tv = get_tv_type();
    report.modes = MODES;
    report.sources = SOURCES;
    report.schedules = SCHEDULES;
    report.masks = MASKS;
    report.repeats = REPEATS;
    report.seed = SEED;
    for (unsigned i = 0; i < SOURCES; ++i)
        report.addresses[i] = addresses[i];

    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    for (unsigned i = 0; i < VI_REGS; ++i)
        saved[i] = vi[i];
    accu_on_cleanup(restore_video);
    for (unsigned mode = 0; mode < MODES; ++mode) {
        report.failed = measure(mode);
        if (report.failed)
            break;
        ++report.completed;
    }
    if (!report.failed && !timing_matches())
        report.failed |= BAD_COUNT;
    report.ready = 1;
    data_cache_hit_writeback(&report, sizeof report);
    accu_probe_capture(ACCU_VI_READ_CLOCK, &report, sizeof report);
    accu_exact_scored(result, report.failed, BAD_COUNT);
}

#include "vi_leap_period.inc"
#include "vi_clock_ratio.inc"
#include "vi_clock_recorder.inc"

ACCU_TEST_TABLE(accu_vi_read_clock_tests) = {
    ACCU_OBSERVATION(CLOCK_EARLY, "vi.cpu-vi-ratio.early (ppb)", clock_early,
                     .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_vi_clock),
    ACCU_OBSERVATION(CLOCK_LATE, "vi.cpu-vi-ratio.late (ppb)", clock_late,
                     .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI | ACCU_TEST_SUITE_TERMINAL,
                     .meta = &accu_meta_vi_clock),
    {VDR_ID, "vi.clock-drift (B to stop)", vdr_record, .observation = true, .on_demand = true,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_RETAINED_TRACE | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_vdr},
    {LEAP_SHORT_ID, "vi.progressive-field-leap (Count)", progressive_leap_short,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI},
    {ACCU_VI_READ_CLOCK, "vi.mmio-read-clock", vi_read_clock_select, .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_1400},
    {0},
};
