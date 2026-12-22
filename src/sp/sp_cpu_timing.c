#include "probe_devices.h"
#include "probe_capture.h"
#include "probe_timing.h"
#include "rdram_fixtures.h"

#include <rdk.h>
#include <stdint.h>

enum {
    MAGIC = 0x53435431, VISITS = 8, KINDS = 3, SIZES = 2, LOCATIONS = 4, BANKS = 3,
    BANK_BYTES = 4096, LONG = 0x200, SHORT = 0x600, DATA = 0xa00,
    FIRST = LONG - 16, LAST = DATA + 0x190, SHORT_STEPS = 32, LONG_STEPS = 96, SEED = 0x5972,
    FETCH = 0, LOAD = 1, ALU = 2,
    BAD_REGION = 1, BAD_DEVICE = 2, BAD_LAYOUT = 4, BAD_MEMORY = 8, BAD_EXECUTION = 16, BAD_TIMING = 32,
};
#define GUARD UINT32_C(0x719dbba8)
#define IMAGE_HASH UINT32_C(0xa555af55)

static volatile const uint32_t *const sp = (void *)0xa4040000u, *const pc = (void *)0xa4080000u;
static volatile const uint32_t *const vi = (void *)0xa4400000u, *const ai = (void *)0xa4500000u;
static volatile const uint32_t *const dp = (void *)0xa4100000u, *const mi = (void *)0xa4300008u;
static volatile const uint32_t *const si = (void *)0xa4800018u, *const pi = (void *)0xa4600010u;

extern const uint32_t sp_cpu_fetch_short[], sp_cpu_fetch_short_end[];
extern const uint32_t sp_cpu_fetch_long[], sp_cpu_fetch_long_end[];
extern const uint32_t sp_cpu_load_short[], sp_cpu_load_long[], sp_cpu_alu_short[], sp_cpu_alu_long[];

struct observation { uint32_t lo, hi, value; };
extern void sp_cpu_measure(uintptr_t target, uint32_t seed, uintptr_t data, struct observation *out);

struct rsp_state { uint32_t status, pc, full, busy, mi; };
struct devices { uint32_t vi_control, beam, ai_control, ai_len, ai_status, dpc, pi, si; };
struct trial {
    struct observation measure;
    struct rsp_state before, after;
};
#define image (*(uint32_t (*)[BANK_BYTES / sizeof(uint32_t)])accu_scratch)
struct sp_cpu_timing_report {
    uint32_t magic, version, ready, failed, tv, rdram, visits, complete;
    struct devices startup, terminal;
    uint32_t prepared[BANKS], final[BANKS];
    struct trial trials[VISITS][KINDS][SIZES][LOCATIONS];
};
#define report (*(struct sp_cpu_timing_report *)ACCU_SCRATCH(probe_packet))
_Static_assert(sizeof report <= ACCU_probe_packet_BYTES, "Probe packet scratch capacity");
_Static_assert(sizeof report == 10104, "SP CPU timing USB layout");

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

static void copy_words(volatile uint32_t *to, const uint32_t *from, unsigned n)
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

static bool prepare(volatile uint32_t *const banks[BANKS])
{
    const unsigned long_words = sp_cpu_fetch_long_end - sp_cpu_fetch_long;
    const unsigned short_words = sp_cpu_fetch_short_end - sp_cpu_fetch_short;
    if (long_words != 195 || short_words != 67)
        return false;
    data_cache_hit_writeback_invalidate(image, sizeof image);
    for (unsigned bank = 0; bank < BANKS; ++bank) {
        volatile uint32_t *const p = banks[bank];

        for (unsigned i = FIRST / 4; i < LAST / 4; ++i)
            p[i] = GUARD;
        copy_words(p + LONG / 4, sp_cpu_fetch_long, long_words);
        copy_words(p + SHORT / 4, sp_cpu_fetch_short, short_words);
        for (unsigned i = 0; i < LONG_STEPS; ++i)
            p[DATA / 4 + i] = (i + 1) * 4;
        sync_bus();
        report.prepared[bank] = checksum(p);
    }
    inst_cache_hit_invalidate(image, sizeof image);
    return true;
}

/* Keep CPU progress and transfer completion separate. Finishing the CPU sequence
 * does not imply that SP has drained. */
static void measure(const uintptr_t locations[LOCATIONS])
{
    const unsigned offsets[SIZES] = {SHORT, LONG};
    const uint32_t *const data_targets[2][SIZES] = {
        {sp_cpu_load_short, sp_cpu_load_long}, {sp_cpu_alu_short, sp_cpu_alu_long},
    };
    for (unsigned visit = 0; visit < VISITS; ++visit) {
        const unsigned arms = KINDS * SIZES * LOCATIONS;
        for (unsigned i = 0; i < arms; ++i) {
            const unsigned slot = visit & 1 ? arms - 1 - i : i;
            const unsigned kind = slot / (SIZES * LOCATIONS);
            const unsigned size = slot / LOCATIONS % SIZES;
            const unsigned loc = slot % LOCATIONS;
            const uint32_t seed = kind == FETCH ? SEED : 0;

            uintptr_t warm = locations[0] + offsets[size];
            uintptr_t target = locations[loc] + offsets[size];
            if (kind != FETCH)
                warm = target = (uintptr_t)data_targets[kind - LOAD][size];

            struct observation warmup;
            sp_cpu_measure(warm, seed, locations[0] + DATA, &warmup);
            struct trial *const trial = &report.trials[visit][kind][size][loc];
            trial->before = rsp_state();
            if (!rsp_idle(trial->before)) {
                report.failed |= BAD_DEVICE;
                return;
            }
            sp_cpu_measure(target, seed, locations[loc] + DATA, &trial->measure);
            trial->after = rsp_state();
            if (!rsp_idle(trial->after) || trial->before.pc != trial->after.pc) {
                report.failed |= BAD_DEVICE;
                return;
            }
            ++report.complete;
        }
    }
}

__attribute__((cold, noinline)) static bool execution_matches(void)
{
    for (unsigned size = 0; size < SIZES; ++size) {
        const unsigned steps = size ? LONG_STEPS : SHORT_STEPS;
        uint32_t fetch = SEED;
        for (unsigned i = 0; i < steps; ++i)
            fetch = (fetch + 73) ^ 0x16ef;
        for (unsigned visit = 0; visit < VISITS; ++visit)
            for (unsigned kind = 0; kind < KINDS; ++kind) {
                const uint32_t expected = kind == FETCH ? fetch ^ 0xb985 : (steps * 4) ^ 0xd25c;
                for (unsigned loc = 0; loc < LOCATIONS; ++loc) {
                    const struct observation *const m = &report.trials[visit][kind][size][loc].measure;
                    const uint32_t elapsed = m->hi - m->lo;
                    if (m->value != expected || !elapsed || elapsed >= 100000)
                        return false;
                }
            }
    }
    return true;
}

__attribute__((cold, noinline)) static bool timing_matches(void)
{
    /* Added work in the 96-step body compared with the 32-step body.
     * The uncached RDRAM visits span more refresh and page phases. */
    static const struct signed_window fetch[LOCATIONS] = {
        {63, 65}, {2050, 2250}, {1900, 1940}, {1900, 1940},
    };
    static const struct signed_window load[LOCATIONS] = {
        {29, 35}, {1000, 1120}, {880, 915}, {880, 915},
    };
    for (unsigned loc = 0; loc < LOCATIONS; ++loc) {
        struct signed_window fetched = {INT32_MAX, INT32_MIN}, dependent = fetched;
        for (unsigned visit = 0; visit < VISITS; ++visit) {
            int32_t extra[KINDS];
            for (unsigned kind = 0; kind < KINDS; ++kind) {
                const struct observation *const short_run = &report.trials[visit][kind][0][loc].measure;
                const struct observation *const long_run = &report.trials[visit][kind][1][loc].measure;
                extra[kind] = (int32_t)(long_run->hi - long_run->lo) -
                              (int32_t)(short_run->hi - short_run->lo);
            }
            const int32_t lw = extra[LOAD] - extra[ALU];
            fetched.lo = extra[FETCH] < fetched.lo ? extra[FETCH] : fetched.lo;
            fetched.hi = extra[FETCH] > fetched.hi ? extra[FETCH] : fetched.hi;
            dependent.lo = lw < dependent.lo ? lw : dependent.lo;
            dependent.hi = lw > dependent.hi ? lw : dependent.hi;
        }

        if (!accu_timing_overlaps(fetched.lo, fetched.hi, fetch[loc].lo, fetch[loc].hi) |
            !accu_timing_overlaps(dependent.lo, dependent.hi, load[loc].lo, load[loc].hi))
            return false;
    }
    return true;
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
        accu_exact(result, 1, 0);
        return;
    }

    memset(&report, 0, sizeof report);
    const uintptr_t locations[LOCATIONS] = {
        (uintptr_t)image, (uintptr_t)UncachedAddr(image), 0xa4000000u, 0xa4001000u,
    };
    volatile uint32_t *const banks[BANKS] = {
        (void *)locations[1], (void *)locations[2], (void *)locations[3],
    };
    report.magic = MAGIC;
    report.version = 1;
    report.tv = get_tv_type();
    report.visits = VISITS;
    report.rdram = PhysicalAddr(image);

    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    report.startup = devices();
    if (report.tv != TV_NTSC)
        report.failed = BAD_REGION;
    else if (!idle(report.startup) || !rsp_idle(rsp_state()))
        report.failed = BAD_DEVICE;
    else if (!prepare(banks))
        report.failed = BAD_LAYOUT;
    else {
        measure(locations);

        for (unsigned bank = 0; bank < BANKS; ++bank) {
            report.final[bank] = checksum(banks[bank]);
            if (report.final[bank] != IMAGE_HASH || report.prepared[bank] != IMAGE_HASH)
                report.failed |= BAD_MEMORY;
        }
    }
    report.terminal = devices();
    if (!idle(report.terminal))
        report.failed |= BAD_DEVICE;

    if (!report.failed) {
        if (!execution_matches())
            report.failed |= BAD_EXECUTION;
        else if (!timing_matches())
            report.failed |= BAD_TIMING;
    }
    report.ready = 1;
    data_cache_hit_writeback(&report, sizeof report);
    accu_probe_capture(ACCU_SP_CPU_TIMING, &report, sizeof report);

    accu_exact_scored(result, report.failed, BAD_TIMING);
}

ACCU_TEST_TABLE(accu_sp_cpu_timing_tests) = {
    {ACCU_SP_CPU_TIMING, "sp.cpu-timing", test, .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI},
    {0},
};
