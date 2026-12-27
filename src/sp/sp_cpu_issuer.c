#include "test_policy.h"
#include "probe_devices.h"
#include "probe_capture.h"
#include "memory/memory_map.h"
#include "probe_timing.h"
#include "rdram_fixtures.h"
#include "sp_read_residue_layout.h"

#include <rdk.h>
#include <stdint.h>

enum {
    MAGIC = 0x53434931, VISITS = 4, OPS = 3, SIZES = 2, ISSUERS = 3, TARGETS = 2,
    BANK_BYTES = 4096, CODE = 0x200, DATA = 0xa00, MAX_STEPS = 96,
    SHAM = 0, LOAD = 1, STORE = 2,
    BAD_REGION = 1, BAD_DEVICE = 2, BAD_LAYOUT = 4,
    BAD_CODE = 16, BAD_DATA_GUARD = 32, BAD_EXECUTION = 64, BAD_TIMING = 128,
};
#define GUARD UINT32_C(0xb19c724d)
#define DATA_TAG UINT32_C(0x9d0130a7)
_Static_assert((ACCU_SCRATCH_BASE + CODE) % 0x800 == 0x200 &&
               CODE + (3 * MAX_STEPS + 3) * sizeof(uint32_t) <= 0x800,
               "SP issuer code must fit outside the cache indices of its Count wrapper");

static volatile const uint32_t *const sp = (void *)0xa4040000u, *const pc = (void *)0xa4080000u;
static volatile const uint32_t *const mi = (void *)0xa4300008u, *const dp = (void *)0xa4100000u;
static volatile const uint32_t *const vi = (void *)0xa4400000u, *const ai = (void *)0xa4500000u;
static volatile const uint32_t *const si = (void *)0xa4800018u, *const pi = (void *)0xa4600010u;
static volatile uint32_t *const local[TARGETS] = {(void *)0xa4000000u, (void *)0xa4001000u};

struct body { const uint32_t *start, *end; };
#define DECLARE_BODY(name) extern const uint32_t name[], name##_end[]
DECLARE_BODY(issuer_sham_short);
DECLARE_BODY(issuer_sham_long);
DECLARE_BODY(issuer_load_short);
DECLARE_BODY(issuer_load_long);
DECLARE_BODY(issuer_store_short);
DECLARE_BODY(issuer_store_long);
#define BODY(name) {name, name##_end}
static const struct body bodies[OPS][SIZES] = {
    {BODY(issuer_sham_short), BODY(issuer_sham_long)},
    {BODY(issuer_load_short), BODY(issuer_load_long)},
    {BODY(issuer_store_short), BODY(issuer_store_long)},
};
static const unsigned lengths[SIZES] = {32, MAX_STEPS};

struct observation { uint32_t start, returned, synced, value; };
extern void sp_cpu_measure_issuer_warm(uintptr_t target, unsigned bytes, uintptr_t data, struct observation *out);

struct bus_state { uint32_t status, pc, full, busy, mi, start, end, current, dpc; };
struct quiet_state { uint32_t vi_control, beam, ai_control, ai_len, ai_status, pi, si; };
struct trial {
    struct observation time;
    struct bus_state before, after;
    uint32_t data_before, data_after, code_errors, data_guards;
};
#define image (*(uint32_t (*)[BANK_BYTES / sizeof(uint32_t)])accu_scratch)
struct sp_cpu_issuer_report {
    uint32_t magic, version, ready, failed, tv, code_phys, visits, complete;
    struct quiet_state startup, terminal;
    struct bus_state startup_bus, terminal_bus;
    struct trial trials[VISITS][OPS][SIZES][ISSUERS][TARGETS];
};
#define report (*(struct sp_cpu_issuer_report *)ACCU_SCRATCH(probe_packet))
_Static_assert(sizeof report <= ACCU_probe_packet_BYTES, "Probe packet scratch capacity");
_Static_assert(sizeof report == 15136, "SP issuer USB layout");

static void sync_bus(void)
{
    __asm__ volatile("sync" ::: "memory");
}

static struct bus_state bus_state(void)
{
    return (struct bus_state){sp[4], *pc, sp[5], sp[6], mi[0], dp[0], dp[1], dp[2], dp[3]};
}

static bool bus_idle(struct bus_state s)
{
    return (s.status & 0xdu) == 1 && !s.full && !s.busy && !(s.mi & 0x21) && !(s.dpc & 0x742);
}

static struct quiet_state quiet_state(void)
{
    return (struct quiet_state){vi[0], vi[4], ai[2], ai[1], ai[3], *pi, *si};
}

static bool quiet(struct quiet_state s)
{
    return !(s.vi_control & 3) && !(s.ai_control & 1) && !s.ai_len &&
           !(s.ai_status & 0x80000000u) && !((s.pi | s.si) & 3);
}

static uint32_t checksum(volatile const uint32_t *p)
{
    uint32_t hash = UINT32_C(2166136261);
    for (unsigned i = 0; i < MAX_STEPS; ++i)
        hash = (hash ^ p[i]) * UINT32_C(16777619);
    return hash;
}

static void write_code(volatile uint32_t *code, struct body body, unsigned words)
{
    code[-1] = GUARD;
    for (unsigned i = 0; i < words; ++i)
        code[i] = body.start[i];
    code[words] = GUARD;
}

/* The CPU issues work from a prepared instruction sequence. Check that image
 * independently of the data moved by SP. */
static bool intact_code(volatile const uint32_t *code, struct body body, unsigned words)
{
    if (code[-1] != GUARD || code[words] != GUARD)
        return false;
    for (unsigned i = 0; i < words; ++i)
        if (code[i] != body.start[i])
            return false;
    return true;
}

static void measure(void)
{
    volatile uint32_t *const rdram = UncachedAddr(image);
    const uintptr_t entries[ISSUERS] = {
        (uintptr_t)image + CODE, (uintptr_t)local[0] + CODE, (uintptr_t)local[1] + CODE,
    };
    for (unsigned visit = 0; visit < VISITS; ++visit) {
        const unsigned arms = OPS * SIZES * ISSUERS * TARGETS;
        for (unsigned i = 0; i < arms; ++i) {
            const unsigned slot = visit & 1 ? arms - 1 - i : i;
            const unsigned op = slot / (SIZES * ISSUERS * TARGETS);
            const unsigned size = slot / (ISSUERS * TARGETS) % SIZES;
            const unsigned issuer = slot / TARGETS % ISSUERS, target = slot % TARGETS;
            const unsigned steps = lengths[size];
            const struct body body = bodies[op][size];
            const unsigned words = body.end - body.start;
            if (words != 3 * steps + 3 || CODE + 4 * words >= DATA - 4) {
                report.failed |= BAD_LAYOUT;
                return;
            }
            write_code(rdram + CODE / 4, body, words);
            for (unsigned bank = 0; bank < TARGETS; ++bank)
                write_code(local[bank] + CODE / 4, body, words);
            sync_bus();
            volatile uint32_t *const data = local[target] + DATA / 4;
            data[-1] = GUARD;
            data[MAX_STEPS] = GUARD;
            for (unsigned j = 0; j < MAX_STEPS; ++j)
                data[j] = op == STORE ? (DATA_TAG ^ j) : (j + 1) * 4;
            sync_bus();

            struct trial *const t = &report.trials[visit][op][size][issuer][target];
            t->data_before = checksum(data);
            t->before = bus_state();
            if (!bus_idle(t->before)) {
                report.failed |= BAD_DEVICE;
                return;
            }
            sp_cpu_measure_issuer_warm(entries[issuer], issuer ? 0 : words * 4, (uintptr_t)data, &t->time);
            t->after = bus_state();
            if (!bus_idle(t->after) || t->before.pc != t->after.pc) {
                report.failed |= BAD_DEVICE;
                return;
            }

            t->data_after = checksum(data);
            t->data_guards = (data[-1] != GUARD) | ((data[MAX_STEPS] != GUARD) << 1);
            t->code_errors = !intact_code(rdram + CODE / 4, body, words);
            for (unsigned bank = 0; bank < TARGETS; ++bank)
                t->code_errors |= !intact_code(local[bank] + CODE / 4, body, words) << (bank + 1);
            if (t->code_errors)
                report.failed |= BAD_CODE;
            if (t->data_guards)
                report.failed |= BAD_DATA_GUARD;
            ++report.complete;
        }
    }
}

static uint32_t expected_data_hash(unsigned op, unsigned written)
{
    uint32_t hash = UINT32_C(2166136261);
    for (unsigned i = 0; i < MAX_STEPS; ++i) {
        const uint32_t word = op == STORE && i >= written ? DATA_TAG ^ i : (i + 1) * 4;
        hash = (hash ^ word) * UINT32_C(16777619);
    }
    return hash;
}

__attribute__((cold, noinline)) static bool execution_matches(void)
{
    for (unsigned op = 0; op < OPS; ++op)
        for (unsigned size = 0; size < SIZES; ++size) {
            const unsigned steps = lengths[size];
            const uint32_t before = expected_data_hash(op, 0), after = expected_data_hash(op, steps);
            for (unsigned visit = 0; visit < VISITS; ++visit)
                for (unsigned issuer = 0; issuer < ISSUERS; ++issuer)
                    for (unsigned target = 0; target < TARGETS; ++target) {
                        const struct trial *const t = &report.trials[visit][op][size][issuer][target];
                        const uint32_t elapsed = t->time.returned - t->time.start;
                        const uint32_t sync_tail = t->time.synced - t->time.returned;
                        if (t->time.value != ((steps * 4) ^ 0x3c59) || t->data_before != before ||
                            t->data_after != after || !elapsed || elapsed >= 100000 || !sync_tail ||
                            sync_tail >= 100000 || t->before.start != t->after.start ||
                            t->before.end != t->after.end || t->before.current != t->after.current)
                            return false;
                    }
        }
    return true;
}

static int32_t access_count(unsigned visit, unsigned op, unsigned size, unsigned issuer, unsigned target)
{
    const struct observation *const access = &report.trials[visit][op][size][issuer][target].time;
    const struct observation *const sham = &report.trials[visit][SHAM][size][issuer][target].time;
    return (int32_t)(access->returned - access->start) - (int32_t)(sham->returned - sham->start);
}

__attribute__((cold, noinline)) static bool timing_matches(void)
{
    /* The original cold console captures establish access minus sham for
     * each bank. Cache fills happen before Count for the integrated issuer. */
    struct reference { struct signed_window cached, sp, interaction; };
    static const struct reference bounds[OPS - 1][SIZES][TARGETS] = {
        { /* LW */
            {{{426, 440}, {415, 442}, {-17, 10}}, {{426, 440}, {422, 442}, {-10, 10}}},
            {{{1288, 1307}, {1286, 1306}, {-11, 10}}, {{1288, 1307}, {1285, 1306}, {-12, 10}}},
        },
        { /* SW */
            {{{90, 106}, {29, 55}, {-69, -43}}, {{90, 107}, {130, 150}, {32, 51}}},
            {{{330, 348}, {133, 153}, {-205, -185}}, {{330, 347}, {418, 438}, {79, 100}}},
        },
    };
    for (unsigned op = LOAD; op <= STORE; ++op)
        for (unsigned size = 0; size < SIZES; ++size)
            for (unsigned target = 0; target < TARGETS; ++target) {
                const struct reference *const band = &bounds[op - LOAD][size][target];
                for (unsigned issuer = 0; issuer < ISSUERS; ++issuer) {
                    struct signed_window access = {INT32_MAX, INT32_MIN};
                    struct signed_window interaction = access;
                    for (unsigned visit = 0; visit < VISITS; ++visit) {
                        const int32_t count = access_count(visit, op, size, issuer, target);
                        const int32_t delta = count - access_count(visit, op, size, 0, target);
                        access.lo = count < access.lo ? count : access.lo;
                        access.hi = count > access.hi ? count : access.hi;
                        interaction.lo = delta < interaction.lo ? delta : interaction.lo;
                        interaction.hi = delta > interaction.hi ? delta : interaction.hi;
                    }
                    const struct signed_window expected = issuer ? band->sp : band->cached;
                    if (!accu_timing_overlaps(access.lo, access.hi, expected.lo, expected.hi) |
                        (issuer && !accu_timing_overlaps(interaction.lo, interaction.hi, band->interaction.lo,
                                                         band->interaction.hi)))
                        return false;
                }
            }
    return true;
}

void accu_sp_read_phase(struct accu_result *);
void accu_sp_read_residue(struct accu_result *, unsigned);
void accu_sp_store_burst(struct accu_result *);

static void test(struct accu_result *result)
{
    if (accu_test_argument() == ACCU_SP_STORE_BURST_MODE) {
        accu_sp_store_burst(result);
        return;
    }
    if (accu_test_argument() == ACCU_SP_READ_PHASE_MODE) {
        accu_sp_read_phase(result);
        return;
    }
    if (accu_test_argument() == SPRR_FORWARD || accu_test_argument() == SPRR_REVERSE) {
        accu_sp_read_residue(result, accu_test_argument());
        return;
    }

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
    report.magic = MAGIC;
    report.version = 1;
    report.tv = get_tv_type();
    report.code_phys = PhysicalAddr(image) + CODE;
    report.visits = VISITS;
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    report.startup = quiet_state();
    report.startup_bus = bus_state();

    if (report.tv != TV_NTSC)
        report.failed = BAD_REGION;
    else if (!quiet(report.startup) || !bus_idle(report.startup_bus))
        report.failed = BAD_DEVICE;
    else {
        data_cache_hit_writeback_invalidate(image, sizeof image);
        measure();
    }
    report.terminal = quiet_state();
    report.terminal_bus = bus_state();

    if (!quiet(report.terminal) || !bus_idle(report.terminal_bus))
        report.failed |= BAD_DEVICE;
    if (!report.failed) {
        if (!execution_matches())
            report.failed |= BAD_EXECUTION;
        else if (!timing_matches())
            report.failed |= BAD_TIMING;
    }
    report.ready = 1;

    data_cache_hit_writeback(&report, sizeof report);
    accu_probe_capture(ACCU_SP_CPU_ISSUER, &report, sizeof report);
    accu_exact_scored(result, report.failed, BAD_TIMING);
}

static const struct accu_parameter_range ranges_1492[] = {
    {0x1, SPRR_REVERSE, 1, "SP issuer"},
};

static const struct accu_parameters parameters_1492 = {
    .ranges = ranges_1492,
    .range_count = 1
};

const struct accu_test_meta accu_meta_1492 = {
    .parameters = &parameters_1492
};

#include "sp_issuer_annulled_slot.inc"

ACCU_TEST_TABLE(accu_sp_cpu_issuer_tests) = {
    {ACCU_SP_CPU_ISSUER, "sp.cpu-issuer", test, .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_1492},
    {SAL_ID, "cpu.sp-issuer-annulled-slot (Count)", sal_test,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_2500},
    {0},
};
