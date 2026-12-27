#include "cpu/count_phase.h"
#include "fault.h"
#include "probe_capture.h"
#include "probe_devices.h"
#include "rdram_fixtures.h"
#include "scratch_code.h"
#include "sequential_issue_stall_layout.h"
#include "test_policy.h"

#include <rdk.h>
#include <stddef.h>
#include <string.h>

enum { ID = 2850, MAGIC = 0x53495331, PHASES = 6, GEOMETRIES = 2, SLOTS = 8, CACHE_STATES = 2, LINES = 5 };
enum { NOP_ARM, MTC0_ARM, MUL_ARM };
enum { ARMS = 1 + 2 * SLOTS, ROWS = ARMS * GEOMETRIES * PHASES * CACHE_STATES };
enum { RI_ENABLE = 1 << 17, RI_BANK = 1 << 16, CU1 = 1 << 29 };
enum { BAD_SETUP = 1, BAD_REFRESH = 2, BAD_TAG = 4, BAD_STAMP = 8, BAD_RESULT = 16, BAD_RESTORE = 32 };

struct live {
    uint32_t origin, edge[2], ri, prime, ready, taglo, taghi;
    uint32_t before[LINES], after[LINES], stamp[6], product, fcsr, pagemask, marker;
};
struct row {
    uint32_t arm, op, slot, geometry, phase, cold, ri_before, flags, clocks;
    struct live sample;
};
struct packet {
    uint32_t magic, version, parameter, count, expected, flags, origin, elapsed;
    uint32_t runner, same, cross, close, live, pagemask, restored, vi;
    struct row row[ROWS];
};
struct state {
    uint64_t f8, f10, f12;
    uint32_t fcsr, pagemask, taglo, taghi;
};

#define LIVE (*(struct live *)SIS_LIVE)
#define REPORT (*(struct packet *)ACCU_SCRATCH(probe_packet))
static volatile const uint32_t *const vi = (void *)0xa4400000;
static volatile const uint32_t *const ri = (void *)0xa4700010;
static const uint32_t sites[GEOMETRIES] = {SIS_SAME, SIS_CROSS};
static struct state saved;
static bool owned;
extern const uint32_t accu_sis_runner[], accu_sis_body[], accu_sis_mtc0[], accu_sis_mul[];

_Static_assert(SIS_RUNNER == ACCU_SCRATCH_BASE + ACCU_cache_probe_arena_OFFSET &&
               SIS_RUNNER + SIS_RUNNER_BYTES < SIS_SAME - SIS_PRIME_OFFSET &&
               SIS_SAME + SIS_BODY_BYTES < SIS_CROSS - SIS_PRIME_OFFSET &&
               SIS_CROSS + SIS_BODY_BYTES < SIS_LIVE &&
               SIS_LIVE + SIS_LIVE_BYTES <= SIS_RUNNER + 0x4000 &&
               SIS_LIVE + SIS_LIVE_BYTES <= SIS_RUNNER + ACCU_cache_probe_arena_BYTES &&
               ((SIS_CROSS + SIS_NEXT_OFF) & 0xfff) == 0 && !(SIS_SAME & 31),
               "Worker, observer, prime and live indices are disjoint");
_Static_assert(sizeof(struct live) == SIS_LIVE_BYTES && offsetof(struct live, edge) == SIS_EDGE &&
               offsetof(struct live, before) == SIS_BEFORE && offsetof(struct live, stamp) == SIS_STAMP &&
               offsetof(struct live, marker) == SIS_MARKER && sizeof(struct row) == 148 &&
               offsetof(struct packet, row) == 64 && sizeof REPORT <= ACCU_probe_packet_BYTES,
               "SIS1 assembly and packet layout");

static struct state snapshot(void)
{
    struct state value;
    __asm__ volatile("dmfc1 %0,$f8; dmfc1 %1,$f10; dmfc1 %2,$f12; cfc1 %3,$31;"
                     "mfc0 %4,$5; mfc0 %5,$28; mfc0 %6,$29"
                     : "=r"(value.f8), "=r"(value.f10), "=r"(value.f12), "=r"(value.fcsr),
                       "=r"(value.pagemask), "=r"(value.taglo), "=r"(value.taghi)
                     :: "memory");
    return value;
}

static bool restore_registers(struct state original)
{
    __asm__ volatile("dmtc1 %0,$f8; dmtc1 %1,$f10; dmtc1 %2,$f12; ctc1 %3,$31;"
                     "mtc0 %4,$5; mtc0 %5,$28; mtc0 %6,$29; nop; nop; nop"
                     :: "r"(original.f8), "r"(original.f10), "r"(original.f12), "r"(original.fcsr),
                        "r"(original.pagemask), "r"(original.taglo), "r"(original.taghi) : "memory");
    const struct state actual = snapshot();
    return actual.f8 == original.f8 && actual.f10 == original.f10 && actual.f12 == original.f12 &&
           actual.fcsr == original.fcsr && actual.pagemask == original.pagemask &&
           actual.taglo == original.taglo && actual.taghi == original.taghi;
}

static void restore(void)
{
    if (!owned)
        return;
    owned = false;
    accu_probe_restore_video();
    REPORT.restored = restore_registers(saved);
    if (!REPORT.restored)
        REPORT.flags |= BAD_RESTORE;
}

static void install(const struct row *r)
{
    uint32_t image[SIS_BODY_BYTES / 4];
    memcpy(image, accu_sis_body, sizeof image);
    if (r->op != NOP_ARM)
        image[SIS_STALL_OFF / 4 + r->slot] = (r->op == MTC0_ARM ? accu_sis_mtc0 : accu_sis_mul)[0];
    const uint32_t address = sites[r->geometry];
    void *const prime = (void *)(address - SIS_PRIME_OFFSET);
    data_cache_hit_writeback_invalidate(prime, sizeof(uint32_t));
    *(volatile uint32_t *)UncachedAddr(prime) = SIS_PRIME;
    accu_install_code((void *)address, image, sizeof image);
}

static bool resident(uint32_t tag, uint32_t pc)
{
    return (tag & 0xffffffc0u) == (((pc & 0x1ffff000u) >> 4) | 0x80u);
}

static unsigned grade(struct row *r)
{
    const struct live *s = &r->sample;
    const uint32_t age = s->stamp[2] - s->edge[1];
    unsigned flags = 0;
    if (!s->ready || s->prime != SIS_PRIME || s->edge[1] - s->edge[0] > 96 ||
            age < SIS_AGE || age > SIS_AGE + 128 ||
            (s->ri & (RI_ENABLE | RI_BANK)) != (RI_ENABLE | RI_BANK) ||
            ((s->ri ^ r->ri_before) & ~(uint32_t)RI_BANK))
        flags |= BAD_REFRESH;
    if (!accu_count_phase_cycles(s->stamp, &r->clocks) ||
            2 * ((s->stamp[2] - s->origin) % 3) + s->stamp[1] - s->stamp[0] - 1 != r->phase)
        flags |= BAD_STAMP;

    for (unsigned i = 0; i < LINES; ++i) {
        const uint32_t pc = i == LINES - 1 ? SIS_RUNNER + SIS_CLOSE_OFF : sites[r->geometry] + i * 32;
        const bool warm = i != SIS_NEXT_OFF / 32 || !r->cold;
        if (resident(s->before[i], pc) != warm || !resident(s->after[i], pc))
            flags |= BAD_TAG;
    }

    if (s->pagemask != saved.pagemask || s->fcsr || s->marker != 0x5a11 ||
            s->product != (r->op == MUL_ARM ? SRU_PRODUCT : SRU_POISON))
        flags |= BAD_RESULT;
    return flags;
}

static void score(struct accu_result *result, const struct row *warm, const struct row *cold)
{
    static const int nop_refill[GEOMETRIES][3] = {{44, 43, 43}, {51, 50, 51}};
    const int overhead = warm->op == MUL_ARM ? 4 : warm->op == MTC0_ARM;
    const int resident_clocks = 33 + overhead;
    unsigned phase = cold->phase;
    int hidden = 0;

    /* Original-console calibration. PageMask writes through word 5
       and multiplies through word 6 move the request's response
       phase by their full resident cost. With MUL.S in word 7 the
       cold duration equals the cold NOP at the original phase. */
    if ((cold->op == MTC0_ARM && cold->slot < 6) || (cold->op == MUL_ARM && cold->slot < 7))
        phase += overhead;
    else if (cold->op == MUL_ARM)
        hidden = overhead;
    const int refill = nop_refill[cold->geometry][phase % 3] - hidden;
    const int cold_clocks = resident_clocks + refill;
    accu_timing_check(result, warm->clocks, resident_clocks, resident_clocks);
    accu_timing_check(result, cold->clocks, cold_clocks, cold_clocks);
    accu_timing_check(result, (int)cold->clocks - (int)warm->clocks, refill, refill);
}

#include "fetch_execution_overlap.inc"

static void sequential_issue_stall(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    const unsigned parameter = accu_test_argument();
    if (parameter == FXO_FORWARD || parameter == FXO_REVERSE) {
        fxo_run(result, parameter);
        return;
    }
    const uint32_t started = TICKS_READ();
    struct packet *p = &REPORT;
    memset(p, 0, sizeof *p);
    p->magic = MAGIC;
    p->version = 1;
    p->parameter = accu_test_argument();
    p->expected = ROWS;
    p->runner = SIS_RUNNER;
    p->same = SIS_SAME;
    p->cross = SIS_CROSS;
    p->close = SIS_RUNNER + SIS_CLOSE_OFF;
    p->live = SIS_LIVE;

    C0_WRITE_STATUS((C0_STATUS() | CU1) & ~1u);
    saved = snapshot();
    p->pagemask = saved.pagemask;
    accu_probe_save_video();
    owned = true;
    accu_on_cleanup(restore);
    if (!accu_guard_rcp_origin(&p->origin) || !accu_probe_quiet_ntsc_video()) {
        p->flags = BAD_SETUP;
        goto done;
    }
    p->vi = vi[0];
    if (p->vi) {
        p->flags = BAD_SETUP;
        goto done;
    }

    accu_install_code((void *)SIS_RUNNER, accu_sis_runner, SIS_RUNNER_BYTES);
    for (unsigned i = 0; i < ROWS; ++i) {
        const unsigned cell = p->parameter ? ROWS - 1 - i : i;
        struct row *r = &p->row[p->count++];
        r->cold = cell % CACHE_STATES;
        r->phase = cell / CACHE_STATES % PHASES;
        r->geometry = cell / (CACHE_STATES * PHASES) % GEOMETRIES;
        r->arm = cell / (CACHE_STATES * PHASES * GEOMETRIES);
        r->op = r->arm == 0 ? NOP_ARM : r->arm <= SLOTS ? MTC0_ARM : MUL_ARM;
        r->slot = r->arm ? (r->arm - 1) % SLOTS : 0;
        if (i % (PHASES * CACHE_STATES) == 0)
            install(r);

        r->ri_before = *ri;
        LIVE = (struct live){.origin = p->origin};
        ((void (*)(struct live *, uint32_t, uint32_t, uint32_t))SIS_RUNNER)(
            &LIVE, sites[r->geometry], r->cold, r->phase);
        r->sample = LIVE;
        r->flags = grade(r);
        p->flags |= r->flags;
    }

done:
    restore();
    p->elapsed = TICKS_READ() - started;
    accu_probe_capture(ID, p, offsetof(struct packet, row) + p->count * sizeof *p->row);
    accu_exact(result, p->flags, 0);
    if (!p->flags)
        for (unsigned i = 0; i < p->count; i += CACHE_STATES) {
            const struct row *pair = &p->row[i];
            const unsigned warm_index = pair[0].cold;
            score(result, &pair[warm_index], &pair[1 - warm_index]);
        }
}

static const struct accu_parameter_range ranges[] = {
    {1, 1, 1, "Reverse the complete sequential stall matrix"},
    {FXO_FORWARD, FXO_REVERSE, 1, "Instruction fetch and execution overlap in forward or reverse order"},
};
static const struct accu_parameters parameters = {.ranges = ranges, .range_count = sizeof ranges / sizeof *ranges};
const struct accu_test_meta accu_meta_2850 = {.parameters = &parameters};

ACCU_TEST_TABLE(accu_sequential_issue_stall_tests) = {
    {ID, "cpu.icache-sequential-stall-position (CPU clocks)", sequential_issue_stall,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_RCP_PHASE_ENTRY, .meta = &accu_meta_2850},
    {0},
};
