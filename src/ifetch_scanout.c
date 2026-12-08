#include "probe_devices.h"
#include "probe_capture.h"
#include "rdram_fixtures.h"

#include <libdragon.h>
#include <stddef.h>
#include <stdint.h>

enum {
    MAGIC = 0x49465332, ORIGIN = 0x00200000, TARGET = 0x80240020,
    WIDTH = 320, HEIGHT = 240, LINE_BYTES = 32, ICACHE_BYTES = 16384,
    ACTIVE_CONTROL = 0x301e, ACTIVE_HSTART = 0x006c02ec,
    PHASES = 64, FIRST_PHASE = 64, PHASE_STEP = 42,
    LINES = 2, SLOTS = 2, ARMS = 2, MODES = 3, REGS = 14, DEVICES = 10,
    BAD_REGION = 1, BAD_LAYOUT = 2, BAD_DEVICE = 4, BAD_BEAM = 8, BAD_RETURN = 16,
};
enum { FORMAT_OFF, APERTURE_CLOSED, VISIBLE };
enum { WARM, COLD };
enum { SP, DPC, DPC_START, DPC_END, DPC_CURRENT, AI, AI_LEN, PI, SI, VI_CONTROL };
/* AI_STATUS lower fields can vary while the FIFO is empty. */
static const uint32_t ai_activity = 0xc2000000u;
static const uint32_t lines[LINES] = {100, 320}, slots[SLOTS] = {0, 7};
static volatile uint32_t *const vi = (void *)0xa4400000u;

struct sample {
    uint32_t begin, end, tag, line, delay, edge_lo, edge_hi, beam_edge, beam_after;
};
_Static_assert(sizeof(struct sample) == 36 && offsetof(struct sample, line) == 12 &&
               offsetof(struct sample, edge_lo) == 20, "Assembly result layout");
struct mode_trace {
    uint32_t before[DEVICES], after[DEVICES], vi[REGS];
    struct sample samples[LINES][SLOTS][PHASES][ARMS];
};
struct ifetch_scanout_report {
    uint32_t magic, version, ready, failed, target, caller, origin, tv,
             phases, first_phase, phase_step, lines[LINES], slots[SLOTS], completed;
    struct mode_trace modes[MODES];
};
#define report (*(struct ifetch_scanout_report *)ACCU_SCRATCH(probe_packet))
_Static_assert(sizeof report <= ACCU_probe_packet_BYTES, "Probe packet scratch capacity");
_Static_assert(sizeof report == 55768, "USB packet layout");

extern void accu_ifetch_scan_measure(uint32_t *, uint32_t *, unsigned, struct sample *);
extern const char accu_ifetch_scan_end[], accu_ifetch_count_start[], accu_ifetch_measure_end[];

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
    static volatile const uint32_t *const regs[DEVICES] = {
        (void *)0xa4040010, (void *)0xa410000c, (void *)0xa4100000,
        (void *)0xa4100004, (void *)0xa4100008, (void *)0xa450000c,
        (void *)0xa4500004, (void *)0xa4600010, (void *)0xa4800018, (void *)0xa4400000,
    };
    for (unsigned i = 0; i < DEVICES; ++i)
        s[i] = *regs[i];
}

static bool idle(const uint32_t *s)
{
    return (s[SP] & 0xdu) == 1 && !(s[DPC] & 0x740u) && !s[AI_LEN] &&
           !(s[AI] & 0x82000000u) && !(s[PI] & 3) && !(s[SI] & 3);
}

static bool stable(const uint32_t *before, const uint32_t *after)
{
    for (unsigned i = 0; i < DEVICES; ++i)
        if ((before[i] ^ after[i]) & (i == AI ? ai_activity : UINT32_MAX))
            return false;
    return true;
}

static void program_video(unsigned mode)
{
    const uint32_t settings[REGS] = {
        0, ORIGIN, WIDTH, 1023, 0, 0x03e52239, 525, 3093, 0x0c150c15,
        mode == VISIBLE ? ACTIVE_HSTART : 0, 0x002501ff, 0x000e0204, 512, 1024,
    };
    vi[0] = 0;
    for (unsigned i = 1; i < REGS; ++i)
        if (i != 4)
            vi[i] = settings[i];
    vi[0] = mode == FORMAT_OFF ? 0 : ACTIVE_CONTROL;
    __asm__ volatile("sync" ::: "memory");
}

static void prepare(unsigned slot)
{
    volatile uint32_t *const code = (void *)((TARGET - LINE_BYTES) | 0x20000000u);
    for (unsigned word = 0; word < 3 * 8; ++word)
        code[word] = 0;
    code[8 + slot] = 0x01400008u;     /* JR $t2. */
    code[8 + slot + 1] = 0x34026100u | slot;
    __asm__ volatile("sync" ::: "memory");
}

static uint32_t measure(unsigned mode)
{
    struct mode_trace *const trace = &report.modes[mode];
    program_video(mode);
    snapshot(trace->before);
    for (unsigned i = 0; i < REGS; ++i)
        trace->vi[i] = vi[i];
    if (!idle(trace->before))
        return BAD_DEVICE;

    uint32_t *const target = (void *)TARGET;
    uint32_t failed = 0;
    for (unsigned line = 0; line < LINES; ++line) {
        for (unsigned visit = 0; visit < PHASES; ++visit) {
            const unsigned phase = line & 1 ? PHASES - 1 - visit : visit;
            for (unsigned s = 0; s < SLOTS; ++s) {
                const unsigned slot = slots[s];
                prepare(slot);
                for (unsigned a = 0; a < ARMS; ++a) {
                    const unsigned arm = a ^ ((phase + line + s) & 1);
                    struct sample *sample = &trace->samples[line][s][phase][arm];
                    sample->line = mode == FORMAT_OFF ? 0 : lines[line];
                    sample->delay = FIRST_PHASE + phase * PHASE_STEP;
                    accu_ifetch_scan_measure(target, target + slot, arm == COLD, sample);
                    if (sample->line && ((sample->beam_edge & 0x3feu) != sample->line ||
                                         (sample->beam_after & 0x3feu) != sample->line))
                        failed |= BAD_BEAM;
                    const uint32_t elapsed = sample->end - sample->begin;
                    if (sample->tag != (0x6100u | slot) || !elapsed || elapsed >= 512)
                        failed |= BAD_RETURN;
                }
                if (failed)
                    return failed;
            }
        }
    }
    snapshot(trace->after);
    return idle(trace->after) && stable(trace->before, trace->after) ? 0 : BAD_DEVICE;
}

static void test(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_rdp_video(result))
        return;
    memset(&report, 0, sizeof report);
    report.magic = MAGIC;
    report.version = 1;
    report.target = TARGET;
    report.caller = (uintptr_t)accu_ifetch_count_start;
    report.origin = ORIGIN;
    report.tv = get_tv_type();
    report.phases = PHASES;
    report.first_phase = FIRST_PHASE;
    report.phase_step = PHASE_STEP;
    for (unsigned i = 0; i < LINES; ++i)
        report.lines[i] = lines[i];
    for (unsigned i = 0; i < SLOTS; ++i)
        report.slots[i] = slots[i];

    if (report.tv != TV_NTSC)
        report.failed = BAD_REGION;
    else if (!independent_indices(report.caller, (uintptr_t)accu_ifetch_measure_end) ||
             !independent_indices((uintptr_t)accu_ifetch_scan_measure, (uintptr_t)accu_ifetch_scan_end))
        report.failed = BAD_LAYOUT;
    else {
        C0_WRITE_STATUS(C0_STATUS() & ~1u);
        uint32_t saved[REGS];
        for (unsigned i = 0; i < REGS; ++i)
            saved[i] = vi[i];
        vi[0] = 0;
        volatile uint32_t *const pixels = (void *)(ORIGIN | 0xa0000000u);
        for (unsigned i = 0; i < WIDTH * HEIGHT / 2; ++i)
            pixels[i] = 0x39cf7bdfu; /* Two opaque RGBA5551 pixels. */
        for (unsigned mode = 0; mode < MODES; ++mode) {
            report.failed = measure(mode);
            if (report.failed)
                break;
            ++report.completed;
        }
        vi[0] = 0;
        for (unsigned i = 1; i < REGS; ++i)
            if (i != 4)
                vi[i] = saved[i];
        vi[0] = saved[0];
        __asm__ volatile("sync" ::: "memory");
    }
    data_cache_hit_writeback(&report, sizeof report);
    report.ready = 1;
    data_cache_hit_writeback(&report, 16);
    accu_probe_capture(ACCU_IFETCH_SCANOUT, &report, sizeof report);
    accu_exact(result, report.failed, 0);
}

ACCU_TEST_TABLE(accu_ifetch_scanout_tests) = {
    ACCU_ON_DEMAND(ACCU_IFETCH_SCANOUT, "cpu.ifetch-scanout", test),
    {0},
};
