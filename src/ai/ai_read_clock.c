#include "contention/device_overlap.h"
#include "probe_capture.h"
#include "rdram_fixtures.h"

#include <rdk.h>
#include <stddef.h>
#include <stdint.h>

enum {
    MAGIC = 0x41495231, SEED = 0x54d3, REPEATS = 32, VISITS = 2,
    MODES = 3, ARMS = 3, PCM_BYTES = 1536, DACRATE = 0x3ffe,
    FIFO_POLL_COUNTS = 256, FIFO_OPEN_COUNTS = 28000,
    BAD_DEVICE = 1, BAD_AUDIO = 2, BAD_READBACK = 4, BAD_COUNT = 8,
};
enum { AI_ADDR, AI_LEN, AI_CONTROL, AI_STATUS, AI_RATE, AI_BITRATE };
enum { DISABLED, EMPTY, ACTIVE };
enum { ALU, LEN, STATUS };
enum { SP, DPC, PI, SI, VI, MI, LENGTH, AUDIO, STATE_WORDS };
#define BUSY UINT32_C(0x40000000)
#define FULL UINT32_C(0x80000000)
#define MI_AI UINT32_C(4)
#define GUARD UINT32_C(0x4f95e82b)

static volatile uint32_t *const ai = (void *)0xa4500000u;
static volatile uint32_t *const vi = (void *)0xa4400000u;
static const uint32_t addresses[ARMS] = {0, 0xa4500004u, 0xa450000cu};

/* Eight KiB alignment avoids the address carry quirk. Guards are outside
 * the descriptor and checked through the uncached alias after drain. */
#define pcm (*(uint32_t (*)[PCM_BYTES / 4 + 16])ACCU_SCRATCH(ai_pcm))
_Static_assert((ACCU_SCRATCH_BASE + ACCU_ai_pcm_OFFSET) % 8192 == 0, "PCM alignment");
_Static_assert(sizeof pcm <= ACCU_ai_pcm_BYTES, "PCM capacity");

struct sample {
    uint32_t start, after_read, after_use, word, consumed;
};
_Static_assert(sizeof(struct sample) == 20 && offsetof(struct sample, consumed) == 16,
               "Assembly output layout");
extern void ai_read_alu(uint32_t, uint32_t, struct sample *, unsigned);
extern void ai_read_lw(uint32_t, uint32_t, struct sample *, unsigned);

struct sweep {
    uint32_t before[STATE_WORDS], after[STATE_WORDS];
    struct sample samples[REPEATS][ARMS];
};

struct ai_read_report {
    uint32_t magic, version, ready, failed, tv, completed, seed, rate,
             initial_len, initial_status, final_len, final_status, final_mi,
             pcm_errors, pcm_address, reserved;
    struct sweep sweeps[VISITS][MODES];
};
#define report (*(struct ai_read_report *)ACCU_SCRATCH(probe_packet))
_Static_assert(sizeof report <= ACCU_probe_packet_BYTES, "Probe packet scratch capacity");
_Static_assert(sizeof report == 11968, "USB packet layout");

static uint32_t reg(uint32_t address)
{
    return *(volatile const uint32_t *)(uintptr_t)address;
}

static void sync_bus(void)
{
    __asm__ volatile("sync" ::: "memory");
}

static void snapshot(uint32_t state[STATE_WORDS])
{
    static const uint32_t registers[STATE_WORDS] = {
        0xa4040010u, 0xa410000cu, 0xa4600010u, 0xa4800018u,
        0xa4400000u, 0xa4300008u, 0xa4500004u, 0xa450000cu,
    };
    for (unsigned i = 0; i < STATE_WORDS; ++i)
        state[i] = reg(registers[i]);
}

/* Charge the Count reads and dependent use to the ALU control. Each LEN and
 * STATUS read must add 10 or 11 Count ticks over its own one-tick control,
 * including during playback. */
static bool timing_matches(void)
{
    for (unsigned visit = 0; visit < VISITS; ++visit)
        for (unsigned mode = 0; mode < MODES; ++mode) {
            for (unsigned i = 0; i < REPEATS; ++i) {
                const struct sample *s = report.sweeps[visit][mode].samples[i];
                const int32_t alu = s[ALU].after_read - s[ALU].start;
                const int32_t len = (int32_t)(s[LEN].after_read - s[LEN].start) - alu;
                const int32_t status = (int32_t)(s[STATUS].after_read - s[STATUS].start) - alu;
                if (!accu_timing_in_range(alu, 1, 1) || !accu_timing_in_range(len, 10, 11) ||
                    !accu_timing_in_range(status, 10, 11))
                    return false;
            }
        }
    return true;
}

static bool quiet(const uint32_t state[STATE_WORDS])
{
    return (state[SP] & 0xdu) == 1 && !(state[DPC] & 0x740) &&
           !(state[PI] & 3) && !(state[SI] & 3) && !state[VI];
}

static bool drain_audio(void)
{
    const uint32_t start = TICKS_READ();
    uint32_t idle_since = start;
    do {
        const uint32_t status = ai[AI_STATUS];
        const uint32_t len = ai[AI_LEN];
        const uint32_t now = TICKS_READ();
        if ((status & (BUSY | FULL)) || len)
            idle_since = now;
        else if (now - idle_since >= TICKS_FROM_MS(1))
            return true;
    } while (TICKS_READ() - start < TICKS_FROM_MS(100));
    return false;
}

static bool valid_state(const uint32_t state[STATE_WORDS], bool active)
{
    return (state[AUDIO] & (BUSY | FULL)) == (active ? BUSY : 0) &&
           (active ? state[LENGTH] && state[LENGTH] <= PCM_BYTES && !(state[LENGTH] & 7)
                   : state[LENGTH] == 0);
}

static unsigned validate(const struct sweep *s, bool active)
{
    if (!quiet(s->before) || !quiet(s->after))
        return BAD_DEVICE;
    if (!valid_state(s->before, active) || !valid_state(s->after, active) ||
        (active && s->before[LENGTH] <= s->after[LENGTH]))
        return BAD_AUDIO;

    for (unsigned i = 0; i < REPEATS; ++i) {
        const struct sample *row = s->samples[i];
        if (row[ALU].word != SEED || row[LEN].word & 7 ||
            row[LEN].word > s->before[LENGTH] || row[LEN].word < s->after[LENGTH] ||
            (row[STATUS].word & (BUSY | FULL)) != (active ? BUSY : 0))
            return BAD_READBACK;
        for (unsigned arm = 0; arm < ARMS; ++arm)
            if (row[arm].consumed != row[arm].word + SEED)
                return BAD_READBACK;
            else if (!(row[arm].after_read - row[arm].start) ||
                     !(row[arm].after_use - row[arm].after_read) ||
                     row[arm].after_use - row[arm].start >= 512)
                return BAD_COUNT;
    }
    return 0;
}

static bool observe_fifo_step(uint32_t *length, uint32_t *stamp)
{
    const uint32_t end = TICKS_READ() + TICKS_FROM_MS(4);
    const uint32_t initial = ai[AI_LEN];
    do {
        const uint32_t poll = TICKS_READ() + FIFO_POLL_COUNTS;
        while ((int32_t)(TICKS_READ() - poll) < 0) {}
        *length = ai[AI_LEN];
        *stamp = TICKS_READ();

        if (*length && *length < initial)
            return true;
    } while ((int32_t)(*stamp - end) < 0);
    return false;
}

static unsigned measure(unsigned visit, unsigned mode)
{
    struct sweep *const s = &report.sweeps[visit][mode];
    ai[AI_CONTROL] = mode != DISABLED;
    if (mode == ACTIVE) {
        ai[AI_ADDR] = report.pcm_address;
        ai[AI_LEN] = PCM_BYTES;
        const uint32_t start = TICKS_READ();
        do {
            if (ai[AI_LEN] && (ai[AI_STATUS] & BUSY))
                break;
        } while (TICKS_READ() - start < TICKS_FROM_MS(2));
    }
    sync_bus();
    snapshot(s->before);

    unsigned failed = 0;
    if (!quiet(s->before))
        failed = BAD_DEVICE;
    else if (!valid_state(s->before, mode == ACTIVE))
        failed = BAD_AUDIO;
    else {
        const uint32_t origin = TICKS_READ();
        for (unsigned i = 0; i < REPEATS && !(failed & BAD_AUDIO); ++i) {
            const bool reverse = (i + visit) & 1;
            const struct sample *const first = &s->samples[i][reverse ? ARMS - 1 : 0];
            for (unsigned j = 0; j < ARMS; ++j) {
                const unsigned arm = reverse ? ARMS - 1 - j : j;
                const unsigned phase = 2 * (i % 3);
                uint32_t active_len = 0, fifo_step = 0;
                if (mode == ACTIVE && !observe_fifo_step(&active_len, &fifo_step)) {
                    failed = BAD_AUDIO;
                    break;
                }
                s->samples[i][arm].start = origin;
                if (arm == ALU)
                    ai_read_alu(0, SEED, &s->samples[i][arm], phase);
                else
                    ai_read_lw(addresses[arm], SEED, &s->samples[i][arm], phase);
                if ((s->samples[i][arm].start - origin) % 3 != (first->start - origin) % 3)
                    failed |= BAD_COUNT;
                if (mode == ACTIVE &&
                    (ai[AI_LEN] != active_len || TICKS_READ() - fifo_step >= FIFO_OPEN_COUNTS)) {
                    failed |= BAD_AUDIO;
                    break;
                }
            }
        }
        snapshot(s->after);

        if (!(failed & BAD_AUDIO))
            failed |= validate(s, mode == ACTIVE);
    }
    if (mode == ACTIVE) {
        if (drain_audio())
            ai[AI_STATUS] = 0;
        else
            failed |= BAD_AUDIO;
    }
    return failed;
}

static void sweep_all(void)
{
    /* Allow a boot-time zero descriptor to retire with AI enabled.
     * An occupied nonzero descriptor is rejected before we own AI. */
    ai[AI_RATE] = DACRATE;
    ai[AI_BITRATE] = 15;
    ai[AI_CONTROL] = 1;
    if (!drain_audio()) {
        report.failed = BAD_AUDIO;
        return;
    }
    ai[AI_STATUS] = 0;

    for (unsigned i = PCM_BYTES / 4; i < sizeof pcm / sizeof *pcm; ++i)
        pcm[i] = GUARD;
    data_cache_hit_writeback(pcm, sizeof pcm);
    sync_bus();

    for (unsigned visit = 0; visit < VISITS && !report.failed; ++visit) {
        for (unsigned i = 0; i < MODES; ++i) {
            report.failed = measure(visit, visit ? MODES - 1 - i : i);
            if (report.failed)
                break;
            ++report.completed;
        }
    }
    volatile const uint32_t *const observed = UncachedAddr(pcm);

    for (unsigned i = 0; i < sizeof pcm / sizeof *pcm; ++i)
        report.pcm_errors += observed[i] != (i >= PCM_BYTES / 4 ? GUARD : 0);
    if (report.pcm_errors)
        report.failed |= BAD_READBACK;
}

static void read_clock(struct accu_result *result)
{
    memset(&report, 0, sizeof report);
    report.magic = MAGIC;
    report.version = 1;
    report.tv = get_tv_type();
    report.seed = SEED;
    report.rate = DACRATE;
    report.pcm_address = PhysicalAddr(pcm);
    report.initial_status = ai[AI_STATUS];
    report.initial_len = ai[AI_LEN];

    if (!accu_overlap_ai_claim(result))
        return;

    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    sweep_all();
    ai[AI_CONTROL] = 0;
    ai[AI_STATUS] = 0;
    sync_bus();
    report.final_status = ai[AI_STATUS];
    report.final_len = ai[AI_LEN];
    report.final_mi = reg(0xa4300008u);
    if (!report.failed && !timing_matches())
        report.failed |= BAD_COUNT;
    report.ready = 1;

    data_cache_hit_writeback(&report, sizeof report);
    accu_probe_capture(ACCU_AI_READ_CLOCK, &report, sizeof report);
    accu_exact_scored(result, report.failed, BAD_COUNT);
}

ACCU_TEST_TABLE(accu_ai_read_clock_tests) = {
    {ACCU_AI_READ_CLOCK, "ai.mmio-read-clock", read_clock, .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI},
    {0},
};
