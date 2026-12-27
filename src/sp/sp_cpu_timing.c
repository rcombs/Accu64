#include "probe_devices.h"
#include "probe_capture.h"
#include "probe_timing.h"
#include "rdram_fixtures.h"
#include "scratch_code.h"
#include "test_policy.h"
#include "fault.h"
#include "cpu/count_phase.h"
#include "sp_cpu_timing_layout.h"

#include <rdk.h>
#include <stdint.h>

enum {
    MAGIC = 0x53435431, VISITS = 8, KINDS = 3, SIZES = 2, LOCATIONS = 4, BANKS = 3,
    BANK_BYTES = 4096, LONG = 0x200, SHORT = 0x600, DATA = SCT_CHAIN_OFFSET,
    FIRST = LONG - 16, LAST = DATA + 0x190, SHORT_STEPS = 32, LONG_STEPS = 96, SEED = 0x5972,
    LOAD_IMAGE = 0x2000, ALU_IMAGE = 0x3000,
    FETCH = 0, LOAD = 1, ALU = 2,
    BAD_REGION = 1, BAD_DEVICE = 2, BAD_LAYOUT = 4, BAD_MEMORY = 8, BAD_EXECUTION = 16,
    BAD_TIMING = 32, BAD_PHASE = 64,
};
#define GUARD UINT32_C(0x719dbba8)
#define IMAGE_HASH UINT32_C(0xa555af55)
#define DMEM 0xa4000000u
#define IMEM 0xa4001000u
#define RI_BANK 0x10000u
#define RI_AUTO 0x20000u

static volatile const uint32_t *const sp = (void *)0xa4040000u, *const pc = (void *)0xa4080000u;
static volatile const uint32_t *const vi = (void *)0xa4400000u, *const ai = (void *)0xa4500000u;
static volatile const uint32_t *const dp = (void *)0xa4100000u, *const mi = (void *)0xa4300008u;
static volatile const uint32_t *const si = (void *)0xa4800018u, *const pi = (void *)0xa4600010u;
static volatile const uint32_t *const ri = (void *)0xa4700010u;

extern const uint32_t sp_cpu_clock[];
extern const uint32_t sp_cpu_fetch_short[], sp_cpu_fetch_short_end[];
extern const uint32_t sp_cpu_fetch_long[], sp_cpu_fetch_long_end[];
extern const uint32_t sp_cpu_load_short[], sp_cpu_load_short_end[], sp_cpu_load_long[], sp_cpu_load_long_end[];
extern const uint32_t sp_cpu_alu_short[], sp_cpu_alu_short_end[], sp_cpu_alu_long[], sp_cpu_alu_long_end[];

struct body { const uint32_t *start, *end; };
static const struct body bodies[KINDS][SIZES] = {
    {{sp_cpu_fetch_short, sp_cpu_fetch_short_end}, {sp_cpu_fetch_long, sp_cpu_fetch_long_end}},
    {{sp_cpu_load_short, sp_cpu_load_short_end}, {sp_cpu_load_long, sp_cpu_load_long_end}},
    {{sp_cpu_alu_short, sp_cpu_alu_short_end}, {sp_cpu_alu_long, sp_cpu_alu_long_end}},
};
static const unsigned offsets[SIZES] = {SHORT, LONG};

struct observation { uint32_t stamps[6], edge[2], value; };
struct plan {
    uint32_t target, data, seed, origin, phase, span;
    struct observation *sample;
};
typedef void (*clock_runner)(const struct plan *, unsigned unused, uintptr_t runner);

struct rsp_state { uint32_t status, pc, full, busy, mi; };
struct devices { uint32_t vi_control, beam, ai_control, ai_len, ai_status, dpc, pi, si; };
struct trial {
    struct observation measure;
    struct rsp_state before, after;
};
struct sp_cpu_timing_report {
    uint32_t magic, version, ready, failed, tv, rdram, visits, complete;
    uint32_t origin, runner, ri_before, ri_after, profile;
    struct devices startup, terminal;
    uint32_t prepared[2][BANKS], final[2][BANKS];
    struct trial trials[VISITS][KINDS][SIZES][LOCATIONS];
};
#define image (*(uint32_t (*)[BANK_BYTES / sizeof(uint32_t)])accu_scratch)
#define report (*(struct sp_cpu_timing_report *)ACCU_SCRATCH(probe_packet))
_Static_assert(sizeof report <= ACCU_probe_packet_BYTES, "Probe packet scratch capacity");
_Static_assert(offsetof(struct sp_cpu_timing_report, trials) == 164 && sizeof(struct trial) == 76,
               "SCT1 v2 packet layout");
_Static_assert(offsetof(struct plan, span) == SCT_SPAN && offsetof(struct plan, sample) == SCT_SAMPLE &&
               offsetof(struct observation, edge) == SCT_EDGE && offsetof(struct observation, value) == SCT_VALUE,
               "SCT1 phase sampler layout");
_Static_assert(SCT_CODE_OFFSET + SCT_RUNNER_BYTES <= LOAD_IMAGE &&
               LOAD_IMAGE + BANK_BYTES <= ALU_IMAGE && ALU_IMAGE + BANK_BYTES <= ACCU_PROBE_PACKET_OFFSET &&
               SCT_CHAIN_OFFSET + LONG_STEPS * 4 <= LAST && LONG + 195 * 4 <= SHORT &&
               SHORT + 67 * 4 <= DATA,
               "Disjoint sampler, body, data and packet ranges");

static void sync_bus(void)
{
    __asm__ volatile("sync" ::: "memory");
}

static struct rsp_state rsp_state(void)
{
    return (struct rsp_state){sp[4], *pc, sp[5], sp[6], *mi};
}

static bool rsp_idle(struct rsp_state s)
{
    return (s.status & 0xdu) == 1 && !s.full && !s.busy && !(s.mi & 1);
}

static struct devices devices(void)
{
    return (struct devices){vi[0], vi[4], ai[2], ai[1], ai[3], dp[3], *pi, *si};
}

static bool idle(struct devices d)
{
    return !(d.vi_control & 3) && !(d.ai_control & 1) && !d.ai_len &&
           !(d.ai_status & 0x80000000u) && !(d.dpc & 0x742) && !((d.pi | d.si) & 3);
}

static void copy_words(volatile uint32_t *to, const volatile uint32_t *from, unsigned n)
{
    for (unsigned i = 0; i < n; ++i)
        to[i] = from[i];
}

static uint32_t checksum(volatile const uint32_t *bank)
{
    uint32_t hash = UINT32_C(2166136261);
    for (unsigned i = FIRST / 4; i < LAST / 4; ++i)
        hash = (hash ^ bank[i]) * UINT32_C(16777619);
    return hash;
}

static bool prepare(volatile uint32_t *const banks[BANKS], unsigned kind, unsigned set)
{
    const struct body *const body = bodies[kind];
    if (body[0].end - body[0].start != 67 || body[1].end - body[1].start != 195)
        return false;
    data_cache_hit_writeback_invalidate(image, sizeof image);
    volatile uint32_t *const ram = banks[0];
    for (unsigned i = FIRST / 4; i < LAST / 4; ++i)
        ram[i] = GUARD;
    for (unsigned size = 0; size < SIZES; ++size)
        copy_words(ram + offsets[size] / 4, body[size].start, body[size].end - body[size].start);
    for (unsigned i = 0; i < LONG_STEPS; ++i)
        ram[DATA / 4 + i] = (i + 1) * 4;
    sync_bus();

    for (unsigned bank = 1; bank < BANKS; ++bank)
        copy_words(banks[bank] + FIRST / 4, ram + FIRST / 4, (LAST - FIRST) / 4);
    sync_bus();
    for (unsigned bank = 0; bank < BANKS; ++bank) {
        report.prepared[set][bank] = checksum(banks[bank]);
        if (report.prepared[set][bank] != report.prepared[set][0])
            return false;
    }
    return kind != FETCH || report.prepared[set][0] == IMAGE_HASH;
}

static void check_banks(volatile uint32_t *const banks[BANKS], unsigned set)
{
    for (unsigned bank = 0; bank < BANKS; ++bank) {
        report.final[set][bank] = checksum(banks[bank]);
        if (report.final[set][bank] != report.prepared[set][bank])
            report.failed |= BAD_MEMORY;
    }
}

static bool prepare_cached_bodies(void)
{
    for (unsigned kind = LOAD; kind <= ALU; ++kind) {
        const unsigned base = kind == LOAD ? LOAD_IMAGE : ALU_IMAGE;
        for (unsigned size = 0; size < SIZES; ++size) {
            const struct body body = bodies[kind][size];
            const unsigned words = size ? 195 : 67;
            if (body.end - body.start != words)
                return false;
            accu_install_code(accu_scratch + base + offsets[size], body.start, words * 4);
        }
    }
    return true;
}

static unsigned start_phase(unsigned visit)
{
    /* Sweep all CPU/RCP phases; revisit opposite halves in reverse order. */
    return visit < 6 ? visit : (7 - visit) * 3;
}

static bool measure_arm(unsigned visit, unsigned kind, unsigned size, unsigned loc,
                        const uintptr_t locations[LOCATIONS])
{
    struct trial *const trial = &report.trials[visit][kind][size][loc];
    uintptr_t target = locations[loc] + offsets[size];
    uintptr_t data = locations[loc] + DATA;
    if (report.profile) {
        const uintptr_t code_bank = loc < 2 ? DMEM : IMEM;
        const uintptr_t data_bank = (loc & 1) ? (code_bank ^ BANK_BYTES) : code_bank;
        target = code_bank + offsets[size];
        data = data_bank + DATA;
    } else if (kind != FETCH) {
        const unsigned base = kind == LOAD ? LOAD_IMAGE : ALU_IMAGE;
        target = locations[0] + base + offsets[size];
    }
    const struct plan plan = {
        .target = target, .data = data, .seed = kind == FETCH ? SEED : 0,
        .origin = report.origin, .phase = start_phase(visit),
        .span = target < 0xa0000000u ? (size ? 800 : 288) : 0,
        .sample = &trial->measure,
    };

    trial->before = rsp_state();
    if (!rsp_idle(trial->before))
        return false;
    ((clock_runner)(uintptr_t)report.runner)(&plan, 0, report.runner);
    trial->after = rsp_state();
    if (!rsp_idle(trial->after) || trial->before.pc != trial->after.pc ||
        trial->before.status != trial->after.status)
        return false;
    ++report.complete;
    return true;
}

static void measure(unsigned first_kind, unsigned kinds, const uintptr_t locations[LOCATIONS])
{
    const unsigned arms = kinds * SIZES * LOCATIONS;
    for (unsigned visit = 0; visit < VISITS; ++visit) {
        const bool reverse = (visit & 1) ^ (report.profile == ACCU_RECIPROCAL_REVERSE);
        for (unsigned i = 0; i < arms; ++i) {
            const unsigned slot = reverse ? arms - 1 - i : i;
            if (!measure_arm(visit, first_kind + slot / (SIZES * LOCATIONS),
                             slot / LOCATIONS % SIZES, slot % LOCATIONS, locations)) {
                report.failed |= BAD_DEVICE;
                return;
            }
        }
    }
}

static unsigned execution_checks(void)
{
    const unsigned first_kind = report.profile ? LOAD : FETCH;
    unsigned failed = 0;
    for (unsigned size = 0; size < SIZES; ++size) {
        const unsigned steps = size ? LONG_STEPS : SHORT_STEPS;
        uint32_t fetch = SEED;
        for (unsigned i = 0; i < steps; ++i)
            fetch = (fetch + 73) ^ 0x16ef;
        for (unsigned visit = 0; visit < VISITS; ++visit)
            for (unsigned kind = first_kind; kind < KINDS; ++kind) {
                const uint32_t expected = kind == FETCH ? fetch ^ 0xb985 : (steps * 4) ^ 0xd25c;
                for (unsigned loc = 0; loc < LOCATIONS; ++loc) {
                    const struct observation *const m = &report.trials[visit][kind][size][loc].measure;
                    uint32_t clocks;
                    const uint32_t age = m->stamps[2] - m->edge[1];
                    const unsigned phase = 2 * ((m->stamps[2] - report.origin) % 3u) +
                                           m->stamps[1] - m->stamps[0] - 1u;
                    if (m->value != expected)
                        failed |= BAD_EXECUTION;
                    if (!accu_count_phase_cycles(m->stamps, &clocks) || clocks >= 200000 ||
                        !m->edge[1] || m->edge[1] - m->edge[0] > 128 ||
                        age < SCT_RI_AGE || age > SCT_RI_AGE + 64 || phase != start_phase(visit))
                        failed |= BAD_PHASE;
                }
            }
    }
    return failed;
}

static int32_t extra_count(unsigned visit, unsigned kind, unsigned loc)
{
    const uint32_t *const short_run = report.trials[visit][kind][0][loc].measure.stamps;
    const uint32_t *const long_run = report.trials[visit][kind][1][loc].measure.stamps;
    return (int32_t)(long_run[3] - long_run[2]) - (int32_t)(short_run[3] - short_run[2]);
}

static int32_t clocks(unsigned visit, unsigned kind, unsigned size, unsigned loc)
{
    uint32_t elapsed = 0;
    accu_count_phase_cycles(report.trials[visit][kind][size][loc].measure.stamps, &elapsed);
    return elapsed;
}

static int32_t extra_clocks(unsigned visit, unsigned kind, unsigned loc)
{
    return clocks(visit, kind, 1, loc) - clocks(visit, kind, 0, loc);
}

static bool timing_matches(void)
{
    /* Use the original bands for individual launches at an observed phase.
       No extrema across visits can hide misses in either direction. */
    static const struct signed_window fetch[LOCATIONS] = {
        {63, 65}, {2050, 2250}, {1900, 1940}, {1900, 1940},
    };
    static const struct signed_window load[LOCATIONS] = {
        {29, 35}, {1000, 1120}, {880, 915}, {880, 915},
    };
    bool valid = true;
    for (unsigned loc = 0; loc < LOCATIONS; ++loc) {
        for (unsigned visit = 0; visit < VISITS; ++visit) {
            const int32_t fetched = extra_count(visit, FETCH, loc);
            const int32_t lw = extra_count(visit, LOAD, loc) - extra_count(visit, ALU, loc);
            valid &= accu_timing_overlaps(fetched, fetched, fetch[loc].lo, fetch[loc].hi);
            valid &= accu_timing_overlaps(lw, lw, load[loc].lo, load[loc].hi);
            if (loc >= 2) {
                const int32_t sp_fetch = extra_clocks(visit, FETCH, loc);
                const int32_t sp_load = extra_clocks(visit, LOAD, loc) - extra_clocks(visit, ALU, loc);
                valid &= accu_timing_overlaps(sp_fetch, sp_fetch, 3834, 3852);
                valid &= accu_timing_overlaps(sp_load, sp_load, 1786, 1804);
            }
        }
    }
    return valid;
}

static bool mixed_timing_matches(void)
{
    bool valid = true;
    for (unsigned visit = 0; visit < VISITS; ++visit) {
        /* On console the start phase selects three absolute offsets;
           the long captures can add one 3-clock wait.
           The individual bands allow a second such wait. */
        const int32_t phase = start_phase(visit) % 3;
        const int32_t alu = 2015 - phase;
        const int32_t load = 2879 - phase;
        for (unsigned loc = 0; loc < LOCATIONS; ++loc) {
            const int32_t alu_short = clocks(visit, ALU, 0, loc), alu_long = clocks(visit, ALU, 1, loc);
            const int32_t load_short = clocks(visit, LOAD, 0, loc), load_long = clocks(visit, LOAD, 1, loc);
            valid &= accu_timing_overlaps(alu_short, alu_short, alu, alu + 3);
            valid &= accu_timing_overlaps(load_short, load_short, load, load + 3);
            valid &= accu_timing_overlaps(alu_long, alu_long, alu + 3840, alu + 3846);
            valid &= accu_timing_overlaps(load_long, load_long, load + 5568, load + 5574);
            const int32_t net = (load_long - load_short) - (alu_long - alu_short);
            valid &= accu_timing_overlaps(net, net, 1722, 1734);
        }
    }
    return valid;
}

static void test(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_sp_video(result))
        return;
    if (!accu_probe_quiet_ntsc_video()) {
        accu_exact(result, BAD_DEVICE, 0);
        return;
    }

    memset(&report, 0, sizeof report);
    const uintptr_t locations[LOCATIONS] = {
        (uintptr_t)image, (uintptr_t)UncachedAddr(image), DMEM, IMEM,
    };
    volatile uint32_t *const banks[BANKS] = {
        (void *)locations[1], (void *)locations[2], (void *)locations[3],
    };
    report.magic = MAGIC;
    report.version = 2;
    report.tv = get_tv_type();
    report.visits = VISITS;
    report.rdram = PhysicalAddr(image);
    const unsigned profile = accu_test_argument();
    report.profile = profile == ACCU_RECIPROCAL_COMPACT ? 0 : profile;
    report.runner = (uintptr_t)(accu_scratch + SCT_CODE_OFFSET);

    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    report.startup = devices();
    report.ri_before = *ri;
    if (!idle(report.startup) || !rsp_idle(rsp_state()) || !(report.ri_before & RI_AUTO))
        report.failed = BAD_DEVICE;
    else if (!accu_guard_rcp_origin(&report.origin))
        report.failed = BAD_PHASE;
    else {
        accu_install_code((void *)(uintptr_t)report.runner, sp_cpu_clock, SCT_RUNNER_BYTES);
        if (!report.profile) {
            if (!prepare(banks, FETCH, 0) || !prepare_cached_bodies())
                report.failed |= BAD_LAYOUT;
            else {
                inst_cache_hit_invalidate(image, sizeof image);
                measure(FETCH, KINDS, locations);
                check_banks(banks, 0);
            }
        } else {
            for (unsigned arm = 0; arm < 2 && !report.failed; ++arm) {
                const unsigned set = arm ^ (report.profile == ACCU_RECIPROCAL_FORWARD);
                if (!prepare(banks, LOAD + set, set))
                    report.failed |= BAD_LAYOUT;
                else {
                    measure(LOAD + set, 1, locations);
                    check_banks(banks, set);
                }
            }
        }
    }
    report.terminal = devices();
    report.ri_after = *ri;
    if (!idle(report.terminal) || ((report.ri_before ^ report.ri_after) & ~RI_BANK))
        report.failed |= BAD_DEVICE;

    if (!report.failed) {
        report.failed |= execution_checks();
        if (!report.failed && !(report.profile ? mixed_timing_matches() : timing_matches()))
            report.failed |= BAD_TIMING;
    }
    report.ready = 1;
    data_cache_hit_writeback(&report, sizeof report);
    accu_probe_capture(ACCU_SP_CPU_TIMING, &report, sizeof report);
    accu_exact_scored(result, report.failed, BAD_TIMING);
}

ACCU_TEST_TABLE(accu_sp_cpu_timing_tests) = {
    {ACCU_SP_CPU_TIMING, "sp.cpu-timing", test, .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI |
                                                        ACCU_TEST_RCP_PHASE_ENTRY,
     .meta = &accu_meta_reciprocal_scope},
    {0},
};
