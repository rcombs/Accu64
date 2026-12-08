#include "probe_devices.h"
#include "probe_capture.h"
#include "rdram_fixtures.h"

#include <libdragon.h>
#include <stddef.h>
#include <stdint.h>

enum {
    MAGIC = 0x49464531, TARGET = 0x80240020, SLOT = 4, ORIGIN = 0x200000,
    PCM = 0x480000, PCM_BYTES = 64, DAC_RATE = 0x05f0, VI_REGS = 14,
    CONTROL = 0x13016, LINE_COUNT = 2978, FIRST_PHASE = -168, STEP = 12,
    PHASES = 29, LINES = 3, SWEEPS = 2, ARMS = 2, MODES = 2,
    LIMIT = 0x200000, LINE_BYTES = 32, ICACHE_BYTES = 16384,
    BAD_REGION = 1, BAD_LAYOUT = 2, BAD_AI = 4, BAD_DEVICE = 8, BAD_SAMPLE = 16,
};
enum { AI_ADDR, AI_LEN, AI_CONTROL, AI_STATUS, AI_DACRATE, AI_BITRATE };
enum { STATE_SP, STATE_DP, STATE_DP_START, STATE_DP_END, STATE_DP_CURRENT, STATE_PI, STATE_SI, STATE_MI, STATE_AI_STAT, STATE_AI_LENGTH, STATE_VI_CTL, STATE_HSTART, DEVICES };
static const uint32_t edges[LINES] = {116, 120, 168};
static volatile uint32_t *const vi = (void *)0xa4400000u, *const ai = (void *)0xa4500000u;
static volatile uint32_t *const pcm = (void *)(0xa0000000u | PCM);

struct sample {
    uint32_t begin, end, tag, line, delay, edge_lo, edge_hi, beam_before, beam_after,
             beam_after_lo, beam_after_hi, length_or;
};
_Static_assert(sizeof(struct sample) == 48 && offsetof(struct sample, delay) == 16 &&
               offsetof(struct sample, length_or) == 44, "Assembly result layout");
struct trace {
    uint32_t before[DEVICES], after[DEVICES];
    struct sample rows[SWEEPS][LINES][PHASES][ARMS];
};
struct ifetch_empty_report {
    uint32_t magic, version, ready, failed, tv, completed, target, caller, line_count,
             lines, phases, sweeps, entry_ai, prime_len, prime_begin, prime_end;
    uint32_t vi[VI_REGS];
    struct trace traces[MODES];
};
#define report (*(struct ifetch_empty_report *)ACCU_SCRATCH(probe_packet))
_Static_assert(sizeof report <= ACCU_probe_packet_BYTES, "Probe packet scratch capacity");
_Static_assert(sizeof report == 33720, "USB packet layout");

extern void accu_ifetch_empty_measure(uint32_t *, uint32_t *, unsigned, struct sample *);
extern const char accu_ifetch_empty_end[], accu_ifetch_count_start[], accu_ifetch_measure_end[];

static bool independent_indices(uintptr_t begin, uintptr_t end)
{
    for (uintptr_t pc = begin; pc < end; pc += LINE_BYTES)
        for (unsigned i = 0; i < 3; ++i)
            if (!((pc ^ (TARGET - LINE_BYTES + i * LINE_BYTES)) & (ICACHE_BYTES - LINE_BYTES)))
                return false;
    return true;
}

static void snapshot(uint32_t *s)
{
    static volatile const uint32_t *const registers[DEVICES] = {
        (void *)0xa4040010, (void *)0xa410000c, (void *)0xa4100000, (void *)0xa4100004,
        (void *)0xa4100008, (void *)0xa4600010, (void *)0xa4800018, (void *)0xa4300008,
        (void *)0xa450000c, (void *)0xa4500004, (void *)0xa4400000, (void *)0xa4400024,
    };
    for (unsigned i = 0; i < DEVICES; ++i)
        s[i] = *registers[i];
}

static bool quiet(const uint32_t *s)
{
    return (s[STATE_SP] & 0xdu) == 1 && !(s[STATE_DP] & 0x740u) && !(s[STATE_PI] & 3) && !(s[STATE_SI] & 3) &&
           !(s[STATE_MI] & ~8u) && !(s[STATE_AI_STAT] & 0xc0000000u) && !s[STATE_AI_LENGTH] &&
           s[STATE_VI_CTL] == CONTROL && !s[STATE_HSTART];
}

static bool wait_empty(void)
{
    const uint32_t start = TICKS_READ();
    while (ai[AI_LEN] || (ai[AI_STATUS] & 0xc0000000u))
        if (TICKS_READ() - start >= LIMIT)
            return false;
    return true;
}

static void configure_vi(void)
{
    const uint32_t mode[VI_REGS] = {
        CONTROL, ORIGIN, 320, 2, 0, 0x03e52239, 525, 3093, 0x0c150c15,
        0, 0x002501ff, 0x000e0204, 512, 1024,
    };
    vi[0] = 0;
    vi[4] = 0;
    for (unsigned i = 1; i < VI_REGS; ++i)
        if (i != 4)
            vi[i] = mode[i];
    vi[0] = mode[0];
    for (unsigned i = 0; i < VI_REGS; ++i)
        report.vi[i] = vi[i];
}

static void prepare(void)
{
    volatile uint32_t *const code = (void *)((TARGET - LINE_BYTES) | 0x20000000u);
    for (unsigned i = 0; i < 24; ++i)
        code[i] = 0;
    code[8 + SLOT] = 0x01400008u; /* JR $t2. */
    code[8 + SLOT + 1] = 0x34026100u | SLOT;
    for (unsigned i = 0; i < PCM_BYTES / 4; ++i)
        pcm[i] = 0;
    __asm__ volatile("sync" ::: "memory");
}

static bool play_silence(void)
{
    ai[AI_ADDR] = PCM;
    report.prime_begin = TICKS_READ();
    ai[AI_LEN] = PCM_BYTES;
    report.prime_len = ai[AI_LEN];
    const bool drained = wait_empty();
    report.prime_end = TICKS_READ();
    ai[AI_STATUS] = 0;
    return drained && report.prime_len && report.prime_len <= PCM_BYTES && !(report.prime_len & 7u);
}

static uint32_t measure(unsigned history)
{
    struct trace *const trace = &report.traces[history];
    snapshot(trace->before);
    if (!quiet(trace->before))
        return BAD_DEVICE;

    uint32_t *const target = (void *)TARGET;
    for (unsigned sweep = 0; sweep < SWEEPS; ++sweep)
        for (unsigned i = 0; i < LINES; ++i) {
            const unsigned line = sweep ? LINES - 1 - i : i;
            for (unsigned j = 0; j < PHASES; ++j) {
                const unsigned phase = sweep ? PHASES - 1 - j : j;
                for (unsigned arm = 0; arm < ARMS; ++arm) {
                    const unsigned cold = arm ^ ((phase + line + sweep) & 1);
                    struct sample *const p = &trace->rows[sweep][line][phase][cold];
                    p->line = edges[line] - 2;
                    p->delay = LINE_COUNT + FIRST_PHASE + phase * STEP;
                    accu_ifetch_empty_measure(target, target + SLOT, cold, p);
                    if (p->tag != (0x6100 | SLOT) || p->end == p->begin || p->end - p->begin >= 512 ||
                        p->length_or || p->edge_hi - p->edge_lo >= 256)
                        return BAD_SAMPLE;
                }
            }
        }
    snapshot(trace->after);
    if (!quiet(trace->after))
        return BAD_DEVICE;
    for (unsigned i = STATE_SP; i <= STATE_SI; ++i)
        if (trace->before[i] != trace->after[i])
            return BAD_DEVICE;
    return 0;
}

static void test(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (get_memory_size() != 0x800000u) {
        accu_skip(result, ACCU_SKIP_EXPANSION);
        return;
    }
    if (!accu_probe_claim_ai_video(result))
        return;
    memset(&report, 0, sizeof report);
    report.magic = MAGIC;
    report.version = 1;
    report.tv = get_tv_type();
    report.target = TARGET;
    report.caller = (uintptr_t)accu_ifetch_count_start;
    report.line_count = LINE_COUNT;
    report.lines = LINES;
    report.phases = PHASES;
    report.sweeps = SWEEPS;

    if (report.tv != TV_NTSC || get_memory_size() < PCM + PCM_BYTES)
        report.failed = BAD_REGION;
    else if (!independent_indices(report.caller, (uintptr_t)accu_ifetch_measure_end) ||
             !independent_indices((uintptr_t)accu_ifetch_empty_measure, (uintptr_t)accu_ifetch_empty_end))
        report.failed = BAD_LAYOUT;
    else {
        C0_WRITE_STATUS(C0_STATUS() & ~1u);
        uint32_t saved_vi[VI_REGS];
        for (unsigned i = 0; i < VI_REGS; ++i)
            saved_vi[i] = vi[i];
        report.entry_ai = ai[AI_STATUS];
        report.failed = BAD_AI;
        if (!ai[AI_LEN] && !(report.entry_ai & 0x80000000u)) {
            ai[AI_DACRATE] = DAC_RATE;
            ai[AI_BITRATE] = 15;
            ai[AI_CONTROL] = 1;
            if (wait_empty()) {
                ai[AI_STATUS] = 0;
                configure_vi();
                prepare();
                report.failed = measure(0);
                if (!report.failed) {
                    ++report.completed;
                    report.failed = play_silence() ? measure(1) : BAD_AI;
                    if (!report.failed)
                        ++report.completed;
                }
            }
            ai[AI_CONTROL] = 0;
            ai[AI_STATUS] = 0;
        }
        vi[0] = 0;
        for (unsigned i = 1; i < VI_REGS; ++i)
            if (i != 4)
                vi[i] = saved_vi[i];
        vi[0] = saved_vi[0];
        __asm__ volatile("sync" ::: "memory");
    }
    data_cache_hit_writeback(&report, sizeof report);
    report.ready = 1;
    data_cache_hit_writeback(&report, 16);
    accu_probe_capture(ACCU_IFETCH_EMPTY, &report, sizeof report);
    accu_exact(result, report.failed, 0);
}

ACCU_TEST_TABLE(accu_ifetch_empty_tests) = {
    ACCU_ON_DEMAND(ACCU_IFETCH_EMPTY, "cpu.ifetch-empty", test),
    {0},
};
