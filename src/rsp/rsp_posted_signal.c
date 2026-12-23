#include "probe_capture.h"
#include "fault.h"
#include "probe_devices.h"
#include "rdp/rdp_test.h"
#include "rsp_mi_store_layout.h"
#include "rsp_posted_signal_layout.h"
#include "scratch_code.h"
#include "test_policy.h"

#include <rdk.h>
#include <string.h>

enum { ID = 2487, MAGIC = 0x50534f31 }; /* PSO1 */
enum { PHASES = 6, VISITS = 2, SLOTS = PSO_PREFIX, SAMPLES = PSO_SAMPLE_COUNT };
enum { NONE, VI, RAM };
enum { NORMAL, NO_SIGNAL, ALREADY_SET };
enum { NOP, DRY, PRESET, VI2, VI4, VI8, RAM2, RAM4, RAM8, VI_FIRST, RAM_FIRST };
enum {
    BAD_SETUP = 1, BAD_CLOCK = 2, BAD_COMPLETION = 4, BAD_SAMPLE = 8,
    BAD_DATA = 16, BAD_DEVICE = 32,
    ANCHOR_POLL_MAX = 128, ANCHOR_MAX_AGE = 160, REFRESH_WINDOW = 1400,
};
enum {
    DMA_BITS = SP_STATUS_DMA_BUSY | SP_STATUS_DMA_FULL,
    CONFIG_BITS = SP_STATUS_SSTEP | SP_STATUS_INTERRUPT_ON_BREAK,
    SIGNAL_BITS = 0xffu << 7,
    CHECK_BITS = SP_STATUS_HALTED | SP_STATUS_BROKE | DMA_BITS | CONFIG_BITS | SIGNAL_BITS,
    STOP = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_BROKE | SP_WSTATUS_CLEAR_SSTEP |
           SP_WSTATUS_CLEAR_INTR_BREAK | SP_WSTATUS_CLEAR_SIG0,
    SINK_OFFSET = 0x11000, SENTINEL = 0x97c3b64a,
};

struct route { uint8_t first, second, split, length, control; };
static const struct route routes[] = {
    [NOP] = {NONE, NONE, 0, 0, NORMAL}, [DRY] = {NONE, NONE, 0, 0, NO_SIGNAL},
    [PRESET] = {NONE, NONE, 0, 0, ALREADY_SET},
    [VI2] = {VI, VI, 2, 2, NORMAL}, [VI4] = {VI, VI, 4, 4, NORMAL}, [VI8] = {VI, VI, 8, 8, NORMAL},
    [RAM2] = {RAM, RAM, 2, 2, NORMAL}, [RAM4] = {RAM, RAM, 4, 4, NORMAL}, [RAM8] = {RAM, RAM, 8, 8, NORMAL},
    [VI_FIRST] = {VI, RAM, 4, 8, NORMAL}, [RAM_FIRST] = {RAM, VI, 4, 8, NORMAL},
};
enum { ROUTES = sizeof routes / sizeof *routes, PER_VISIT = ROUTES * PHASES, ROWS = PER_VISIT * VISITS };

struct clock { uint32_t phase, ram, stamp[11]; };
struct pso_live { struct clock clock; uint32_t refresh[3]; };
struct state { uint32_t ri, beam, mi, sp, ai_len, ai, dpc, pi, si, width, control, hstart; };
struct row {
    uint32_t visit, phase, route, flags, edge, begin, end, pc, first_bad, mask_or, mask_and;
    struct clock clock;
    struct state before, after;
    uint32_t samples[SAMPLES], guard[3], sink[2 * SLOTS];
    uint32_t refresh[3];
};
struct report {
    uint32_t magic, version, stride, count, expected, flags;
    uint32_t code, release, prefix, signal, imem, dmem, sink, samples;
    struct row row[ROWS];
};

#define REPORT (*(struct report *)ACCU_SCRATCH(probe_packet))
#define LIVE (*(struct pso_live *)ACCU_SCRATCH(cop1_zero_live))
#define SINK ((uint32_t *)(uintptr_t)(ACCU_SCRATCH_BASE + SINK_OFFSET))
_Static_assert(sizeof(struct row) == 792 && offsetof(struct report, row) == 56 &&
               sizeof(struct report) <= ACCU_probe_packet_BYTES &&
               PSO_CODE == ACCU_SCRATCH_BASE + ACCU_refresh_field_code_OFFSET &&
               PSO_CODE_BYTES == ACCU_refresh_field_code_BYTES &&
               sizeof(struct pso_live) <= ACCU_cop1_zero_live_BYTES &&
               SINK_OFFSET + 32 * SLOTS <= ACCU_cop1_zero_live_OFFSET &&
               (SINK_OFFSET & 0x1fff) + 32 * SLOTS <= (ACCU_cop1_zero_live_OFFSET & 0x1fff) &&
               offsetof(struct clock, stamp) == PSO_STAMPS &&
               offsetof(struct pso_live, refresh) == PSO_RI_EDGE &&
               PSO_SAVE + 4 <= PSO_BEGIN && PSO_END < PSO_SAMPLES - 4 &&
               PSO_SAMPLES + SAMPLES * 4 + 4 <= 0x1000, "PSO1 scratch layout");

extern const uint32_t pso_cpu[], pso_release[], pso_prefix[], pso_signal[], pso_cpu_end[], pso_vi_store[], pso_ram_store[];
extern const uint32_t pso_rsp[], pso_rsp_end[];
extern const uint32_t pso_warm_end[], pso_hot_branch[], pso_hot[], pso_anchor[], pso_anchor_jump[], pso_anchor_end[];
static volatile uint32_t *const sp = (void *)0xa4040000, *const pc = (void *)0xa4080000;
static volatile uint32_t *const imem = (void *)0xa4001000, *const dmem = (void *)0xa4000000;
static volatile uint32_t *const vi = (void *)0xa4400000;
static volatile const uint32_t *const ri = (void *)0xa4700010, *const ai = (void *)0xa4500000;
static volatile const uint32_t *const pi = (void *)0xa4600010, *const si = (void *)0xa4800018;

static void sync_bus(void)
{
    __asm__ volatile("sync" ::: "memory");
}

static struct state state(void)
{
    return (struct state){*ri, vi[4], *mi_interrupt, *sp_status, ai[1], ai[3], dpc[DPC_STATUS],
                          *pi, *si, vi[2], vi[0], vi[9]};
}

static bool quiet(const struct state *s)
{
    return (s->ri & 0x20000) && !s->ai_len && !(s->ai & 0xc0000000u) &&
           !(s->dpc & (DPC_BUSY | START_VALID | END_VALID)) && !((s->pi | s->si) & 3) &&
           s->width == PSO_WIDTH && !s->control && !s->hstart && !(s->mi & 1);
}

static void install(const struct route *route, size_t bytes)
{
    uint32_t image[PSO_CODE_BYTES / 4];
    const unsigned body_words = pso_cpu_end - pso_cpu;
    const unsigned enter = pso_hot_branch - pso_cpu;
    const unsigned leave = body_words + (pso_anchor_jump - pso_anchor);
    memcpy(image, pso_cpu, body_words * sizeof *image);
    memcpy(image + body_words, pso_anchor, bytes - body_words * sizeof *image);
    image[pso_warm_end - pso_cpu] = (*pso_warm_end & 0xffff0000u) | bytes;
    image[enter] = 0x10000000u | ((body_words - enter - 1) & 0xffffu);
    image[leave] = 0x10000000u | (((pso_hot - pso_cpu) - leave - 1) & 0xffffu);
    uint32_t *const slots = image + (pso_prefix - pso_cpu);
    for (unsigned i = 0; i < route->length; ++i) {
        const unsigned slot = SLOTS - route->length + i;
        slots[slot] = (i < route->split ? route->first : route->second) == VI ?
                      *pso_vi_store : *pso_ram_store | (slot * 16);
    }

    if (route->control == NO_SIGNAL)
        image[pso_signal - pso_cpu] = 0;
    accu_install_code((void *)(uintptr_t)PSO_CODE, image, bytes);
}

static bool sample_clock_valid(const struct clock *clock, unsigned phase)
{
    const uint32_t *const c = clock->stamp;
    const uint32_t half = c[1] - c[0] - 1;
    return half < 2 && c[2] - c[0] == 4 && (2 * (c[2] % 3) + half) % PHASES == phase &&
           c[3] - c[2] <= 64 && c[5] - c[4] - 1 < 2 && c[6] - c[4] == 4 && c[8] - c[7] - 1 < 2 &&
           c[9] - c[7] == 4 && c[4] - c[3] < 128 && c[7] - c[6] < 128 &&
           c[10] - c[2] >= PSO_WAIT && c[10] - c[2] <= PSO_WAIT + 16;
}

/* Time the CPU issuing the signal separately from evidence that the RSP saw it. A
 * posted write can separate these events. */
static int issue_clocks(const struct row *r)
{
    const uint32_t *const c = r->clock.stamp;
    return (int)(2 * (c[7] - c[6])) + (int)(c[8] - c[7]) - (int)(c[5] - c[4]);
}

static void score(const struct report *p)
{
    static const struct band { uint8_t issue_lo, issue_hi, sample_lo, sample_hi; } bands[] = {
        [VI2] = {0, 0, 3, 4},
        [VI4] = {1, 2, 6, 8},
        [VI8] = {39, 40, 12, 14},
        [RAM2] = {0, 0, 5, SAMPLES},
        [RAM4] = {1, UINT8_MAX, 8, SAMPLES},
        [RAM8] = {65, UINT8_MAX, 16, SAMPLES},
        [VI_FIRST] = {35, UINT8_MAX, 13, SAMPLES},
        [RAM_FIRST] = {65, UINT8_MAX, 13, SAMPLES},
    };
    /* Score every matched visit. Scale CPU clocks and RSP sample indices
       to signed ppm of their respective bounds for the shared result row.
       Allow a sample of endpoint uncertainty around the VI4/VI8 edges.
       RAM service can lengthen a visit, so the longer routes use floors. */
    accu_timing_relative();
    for (unsigned start = 0; start < p->count; start += ROUTES) {
        const struct row *const group = &p->row[start];
        const struct row *const base = &group[group->visit ? ROUTES - 1 - NOP : NOP];
        const int base_issue = issue_clocks(base);
        accu_timing_in_range(base->edge, 25, 27);
        for (unsigned i = 0; i < ROUTES; ++i) {
            const struct row *const r = &group[i];
            const uint32_t *const c = r->clock.stamp;
            const int launch = (int)(2 * (c[6] - c[2])) + (int)(c[5] - c[4]) - (int)(c[1] - c[0]);
            accu_timing_in_range(launch, 155, 155);
            const int issued = issue_clocks(r);
            if (r->route < VI2) {
                accu_timing_in_range(issued, 10, 10);
                continue;
            }
            const struct band b = bands[r->route];
            if (b.issue_hi == UINT8_MAX)
                accu_timing_at_least(issued - base_issue, b.issue_lo);
            else
                accu_timing_in_range(issued - base_issue, b.issue_lo, b.issue_hi);
            const int samples = (int)r->edge - (int)base->edge;
            if (b.sample_hi == SAMPLES)
                accu_timing_at_least(samples, b.sample_lo);
            else
                accu_timing_in_range(samples, b.sample_lo, b.sample_hi);
        }
    }
}

static void record(struct row *r, const struct route *route, volatile const uint32_t *sink)
{
    r->after = state();
    r->pc = *pc;
    r->begin = dmem[PSO_BEGIN / 4];
    r->end = dmem[PSO_END / 4];
    r->guard[0] = dmem[PSO_BEGIN / 4 - 2];
    r->guard[1] = dmem[PSO_SAMPLES / 4 - 1];
    r->guard[2] = dmem[PSO_SAMPLES / 4 + SAMPLES];

    if (!sample_clock_valid(&r->clock, r->phase))
        r->flags |= BAD_CLOCK;
    const uint32_t age = r->clock.stamp[2] - r->refresh[1];
    if (r->refresh[1] - r->refresh[0] > ANCHOR_POLL_MAX || age < MIS_ANCHOR_SETTLE ||
        age > ANCHOR_MAX_AGE || r->clock.stamp[10] - r->refresh[1] > REFRESH_WINDOW ||
        ((r->before.ri ^ r->refresh[2]) & ~0x10000u) || r->after.ri != r->refresh[2])
        r->flags |= BAD_CLOCK;
    const uint32_t other = r->before.sp & (SIGNAL_BITS & ~SP_STATUS_SIG0);
    const bool signaled = route->control != NO_SIGNAL;
    const uint32_t terminated = other | SP_STATUS_HALTED | SP_STATUS_BROKE |
                                (signaled ? SP_STATUS_SIG0 : 0);
    if ((r->after.sp & CHECK_BITS) != terminated ||
        r->begin != PSO_BEGIN_WORD || r->end != PSO_END_WORD)
        r->flags |= BAD_COMPLETION;

    if (!quiet(&r->after) || r->before.mi != r->after.mi)
        r->flags |= BAD_DEVICE;

    r->edge = r->first_bad = SAMPLES;
    r->mask_and = UINT32_MAX;
    for (unsigned i = 0; i < SAMPLES; ++i) {
        const uint32_t value = r->samples[i] = dmem[PSO_SAMPLES / 4 + i];
        const bool seen = !!(value & SP_STATUS_SIG0);
        if (seen && r->edge == SAMPLES)
            r->edge = i;
        if ((value & CHECK_BITS & ~SP_STATUS_SIG0) != other ||
            (!seen && r->edge < i) || (seen && !signaled)) {
            if (r->first_bad == SAMPLES)
                r->first_bad = i;
            r->flags |= BAD_SAMPLE;
        }
        r->mask_or |= value;
        r->mask_and &= value;
    }

    if ((route->control == ALREADY_SET && r->edge != 0) ||
        (route->control == NORMAL && (!r->edge || r->edge == SAMPLES)))
        r->flags |= BAD_SAMPLE;
    if (r->guard[0] != SENTINEL || r->guard[1] != SENTINEL || r->guard[2] != ~SENTINEL)
        r->flags |= BAD_DATA;

    for (unsigned i = 0; i < SLOTS; ++i) {
        const unsigned n = i + route->length;
        const bool written = n >= SLOTS && (n - SLOTS < route->split ? route->first : route->second) == RAM;
        r->sink[2 * i] = sink[4 * i];
        r->sink[2 * i + 1] = sink[4 * i + 1];
        if (r->sink[2 * i] != (written ? PSO_STORE_WORD : SENTINEL) || r->sink[2 * i + 1] != ~SENTINEL)
            r->flags |= BAD_DATA;
    }
}

static void visit(struct row *r, size_t bytes)
{
    const struct route *const route = &routes[r->route];
    *sp_status = STOP;
    if (route->control == ALREADY_SET)
        *sp_status = SP_WSTATUS_SET_SIG0;
    *pc = PSO_IMEM;
    dmem[PSO_BEGIN / 4] = dmem[PSO_END / 4] = SENTINEL;
    dmem[PSO_BEGIN / 4 - 2] = dmem[PSO_SAMPLES / 4 - 1] = SENTINEL;
    dmem[PSO_SAMPLES / 4 + SAMPLES] = ~SENTINEL;

    for (unsigned i = 0; i < SAMPLES; ++i)
        dmem[PSO_SAMPLES / 4 + i] = SENTINEL;

    uint32_t *const backing = SINK;
    for (unsigned i = 0; i < SLOTS; ++i) {
        backing[4 * i] = SENTINEL;
        backing[4 * i + 1] = ~SENTINEL;
    }
    data_cache_hit_writeback_invalidate(backing, 16 * SLOTS);
    install(route, bytes);
    volatile const uint32_t *const sink = UncachedAddr(backing);
    LIVE = (struct pso_live){.clock = {.phase = r->phase, .ram = (uintptr_t)sink}};
    sync_bus();
    r->before = state();

    const uint32_t staged = SP_STATUS_HALTED |
                            (route->control == ALREADY_SET ? SP_STATUS_SIG0 : 0);
    const uint32_t active = CHECK_BITS & (~SIGNAL_BITS | SP_STATUS_SIG0);
    if (!quiet(&r->before) || (r->before.sp & active) != staged || sp[5] || sp[6]) {
        r->flags = BAD_SETUP;
        return;
    }
    ((void (*)(struct pso_live *))(uintptr_t)PSO_CODE)(&LIVE);
    r->clock = LIVE.clock;
    memcpy(r->refresh, LIVE.refresh, sizeof r->refresh);
    record(r, route, sink);

    if (!(r->after.sp & SP_STATUS_HALTED)) {
        *sp_status = STOP;
        sync_bus();
    }
}

static void test(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    if (!accu_probe_claim_sp_video(result))
        return;
    C0_WRITE_STATUS(C0_STATUS() & ~1u);

    struct report *const p = &REPORT;
    memset(p, 0, offsetof(struct report, row));
    p->magic = MAGIC;
    p->version = 2;
    p->stride = sizeof(struct row);
    p->expected = ROWS;
    p->code = PSO_CODE;
    p->release = PSO_CODE + 4 * (pso_release - pso_cpu);
    p->prefix = PSO_CODE + 4 * (pso_prefix - pso_cpu);
    p->signal = PSO_CODE + 4 * (pso_signal - pso_cpu);
    p->imem = PSO_IMEM;
    p->dmem = PSO_SAMPLES;
    p->sink = PhysicalAddr(SINK);
    p->samples = SAMPLES;

    const size_t cpu_bytes = ((pso_cpu_end - pso_cpu) + (pso_anchor_end - pso_anchor)) * 4;
    const size_t rsp_words = pso_rsp_end - pso_rsp;
    if (!accu_probe_quiet_ntsc_video() || cpu_bytes > PSO_CODE_BYTES || PSO_IMEM + 4 * rsp_words > 4096) {
        p->flags = BAD_SETUP;
    } else {
        vi[2] = PSO_WIDTH;
        for (unsigned i = 0; i < rsp_words; ++i)
            imem[PSO_IMEM / 4 + i] = pso_rsp[i];
        sync_bus();
        for (unsigned i = 0; i < ROWS; ++i) {
            struct row *const r = &p->row[p->count++];
            const unsigned pass = i / PER_VISIT;
            const unsigned cell = pass ? ROWS - 1 - i : i;
            *r = (struct row){.visit = pass, .phase = cell / ROUTES, .route = cell % ROUTES};
            visit(r, cpu_bytes);
            p->flags |= r->flags;
        }
    }

    accu_exact(result, p->flags, 0);
    if (!p->flags)
        score(p);
    accu_probe_capture(ID, p, offsetof(struct report, row) + p->count * sizeof(struct row));
}

#include "rsp_mi_posted_store.inc"
#include "rsp_reciprocal_latches.inc"

ACCU_TEST_TABLE(accu_rsp_posted_signal_tests) = {
    {ID, "rsp.cpu-posted-signal [ppm]", test, .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI},
    {MIS_ID, "mi.read-across-sp-store [ppm]", mis_test, .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI,
     .meta = &accu_mis_meta},
    {RSL_ID, "rsp.reciprocal-latches (CPU clocks)", rsl_test,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI | ACCU_TEST_RCP_PHASE_ENTRY, .meta = &accu_rsl_meta},
    {0},
};
