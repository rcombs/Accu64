#include "probe_devices.h"
#include "probe_capture.h"
#include "rdram_fixtures.h"

#include <libdragon.h>
#include <stdint.h>

enum {
    MAGIC = 0x53434931, VISITS = 4, OPS = 3, SIZES = 2, ISSUERS = 3, TARGETS = 2,
    BANK_BYTES = 4096, CODE = 0x200, DATA = 0xa00, MAX_STEPS = 96,
    SHAM = 0, LOAD = 1, STORE = 2,
    BAD_REGION = 1, BAD_DEVICE = 2, BAD_LAYOUT = 4,
    BAD_WARMUP = 8, BAD_CODE = 16, BAD_DATA_GUARD = 32,
};
#define GUARD UINT32_C(0xb19c724d)
#define DATA_TAG UINT32_C(0x9d0130a7)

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
extern void sp_cpu_measure_issuer(uintptr_t target, uint32_t seed, uintptr_t data, struct observation *out);

struct bus_state { uint32_t status, pc, full, busy, mi, start, end, current, dpc; };
struct quiet_state { uint32_t vi_control, beam, ai_control, ai_len, ai_status, pi, si; };
struct trial {
    struct observation time;
    struct bus_state before, after;
    uint32_t data_before, data_after, code_errors, data_guards;
};
#define image (*(uint32_t (*)[BANK_BYTES / sizeof(uint32_t)])accu_scratch)
#define warm_data (*(uint32_t (*)[MAX_STEPS])(accu_scratch + 0x10000))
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
            inst_cache_hit_invalidate(image + CODE / 4, words * 4);
            for (unsigned j = 0; j < MAX_STEPS; ++j)
                warm_data[j] = (j + 1) * 4;
            struct observation warm;
            sp_cpu_measure_issuer(entries[0], 0, (uintptr_t)warm_data, &warm);
            if (warm.value != ((steps * 4) ^ 0x3c59)) {
                report.failed |= BAD_WARMUP;
                return;
            }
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
            sp_cpu_measure_issuer(entries[issuer], 0, (uintptr_t)data, &t->time);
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

static void test(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_sp_video(result))
        return;
    if (!accu_probe_quiet_video()) {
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
    report.ready = 1;
    data_cache_hit_writeback(&report, sizeof report);
    accu_probe_capture(ACCU_SP_CPU_ISSUER, &report, sizeof report);
    accu_exact(result, report.failed, 0);
}

ACCU_TEST_TABLE(accu_sp_cpu_issuer_tests) = {
    ACCU_ON_DEMAND(ACCU_SP_CPU_ISSUER, "sp.cpu-issuer", test),
    {0},
};
