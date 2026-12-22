#include "probe_capture.h"
#include "probe_devices.h"
#include "probe_timing.h"
#include "rdram_fixtures.h"
#include "rdp/rdp_test.h"
#include "refresh.h"
#include "refresh_hw.h"
#include "scratch_code.h"
#include "sp_row_cursor_layout.h"
#include "test_policy.h"

#include <rdk.h>

enum {
    ID = 2535, MAGIC = 0x53435531, /* SCU1 */
    CURSOR_SWEEP = 1, END_SWEEP = 2, REFRESH_SWEEP = 3,
    SOURCE = 0x540000, PAGE = 0x800, PRIMER_SOURCE = SOURCE + SCU_PRIMER,
    BANK = 1 << 16, RI_ENABLE = 1 << 17, MI_SP = 1, IP2 = 0x400,
    DMEM = 0xa4000000u, SP = 0xa4040000u,
    AGE = 384, BEFORE_REFRESH = 2860, AT_REFRESH = 2892, AFTER_REFRESH = 2952,
    PHASES = 6, SHAPES = 4, GUARD = 4, LOCAL_WORDS = 8,
    DENSE_LAST = 88, DENSE_COUNT = DENSE_LAST / 2 + 1,
    MAX_TRIALS = PHASES * (SHAPES * (2 * DENSE_COUNT + 1) + 4),
    BAD_SETUP = 1, BAD_WINDOW = 2, BAD_TAP = 4, BAD_IRQ = 8,
    BAD_TERMINAL = 16, BAD_LOCAL = 32, BAD_TIMING = 64,
};

enum observer { NONE, CURSOR, LOCAL, BUSY };
enum { DRY = SHAPES };
static const unsigned compact[] = {0, 12, 24, 36, 56, 88};
static const uint16_t refresh_ages[] = {
    AGE, BEFORE_REFRESH, 2876, 2884, AT_REFRESH, 2900, 2908, 2916, 2924, 2932, AFTER_REFRESH,
};
static const uint8_t refresh_cuts[] = {0, 10, 12, 16, 24, 30, 32, 36, 44, 56, 72, 88, 104, 120, 136, SCU_GAP_MAX};
_Static_assert(sizeof refresh_ages / sizeof *refresh_ages * 2 *
               (1 + 2 * (1 + 3 * sizeof refresh_cuts)) <= MAX_TRIALS, "Refresh matrix fits packet");
static volatile uint32_t *const sp = (void *)SP;
static volatile uint32_t *const dmem = (void *)DMEM;
static volatile uint32_t *const imem = (void *)(DMEM + 0x1000);
static volatile uint32_t *const pc = (void *)0xa4080000u;
static volatile uint32_t *const mi = (void *)0xa4300008u;
static volatile uint32_t *const ri = (void *)0xa4700010u;
static volatile uint32_t *const vi = (void *)0xa4400000u;

struct stamp {
    uint32_t lo, value, hi;
};
struct trace {
    uint32_t edge[2], ri, release[2], opening[3];
    struct stamp tap, irq, post;
};
struct plan {
    uint32_t origin, phase, read, gap, prime, age;
};
struct trial {
    uint8_t shape, phase, gap, observer;
    struct trace clock;
    uint32_t failed, polls;
    uint16_t pc, age;
    uint32_t pending, ack, status, mem, dram, rd, wr, errors;
};
struct report {
    uint32_t magic, version, argument, count, failed, origin, hsync, initial_ri;
    struct trial trials[MAX_TRIALS];
};
struct geometry {
    unsigned width, stride;
};

#define REPORT (*(struct report *)ACCU_SCRATCH(probe_packet))
enum {
    ACCU_scu_live_OFFSET = ACCU_grant_release_code_OFFSET + SCU_CODE,
    ACCU_scu_live_BYTES = 80,
};
#define LIVE ((struct trace *)ACCU_SCRATCH(scu_live))
ACCU_SCRATCH_CHECK(scu_live, 80, 16);
_Static_assert(SCU_CODE + ACCU_scu_live_BYTES <= ACCU_grant_release_code_BYTES, "SCU code and live reservation");
_Static_assert(sizeof(struct trace) == SCU_BYTES && offsetof(struct trace, tap) == SCU_TAP &&
               offsetof(struct trace, irq) == SCU_IRQ && offsetof(struct trace, post) == SCU_POST &&
               offsetof(struct plan, age) == SCU_PLAN_AGE,
               "SCU sampler layout");
_Static_assert(sizeof(struct trial) == 116 && sizeof(struct report) <= ACCU_probe_packet_BYTES,
               "SCU mailbox capacity");

extern const uint32_t scu_cpu[], scu_rsp[], scu_offer[], scu_break[], scu_end[];
static uint32_t saved_mask;

static uint32_t seed(unsigned phys)
{
    return 0x54c3e89fu + phys * 0x6094a1fu;
}

static uint32_t canary(unsigned word)
{
    return 0x6795293fu ^ (word * 0x00010413u);
}

static struct geometry geometry(unsigned shape)
{
    if (shape == DRY)
        return (struct geometry){0, 0};
    const unsigned width = 8u << (shape / 2);
    return (struct geometry){width, (shape & 1) ? PAGE : width};
}

static uint32_t descriptor(struct geometry g)
{
    /* RSP Programmer's Guide pp. 83–85. Two rows, 8-byte granularity,
       skip in bytes after the first row. */
    return g.width ? ((g.stride - g.width) << 20) | 0x1000 | (g.width - 1) : 0;
}

static bool drain(void)
{
    const uint32_t begin = TICKS_READ();
    while (sp[4] & (SP_STATUS_DMA_BUSY | SP_STATUS_DMA_FULL))
        if (TICKS_READ() - begin >= 100000)
            return false;
    return true;
}

static void restore(void)
{
    accu_probe_restore_sp_video();
    uint32_t write = 0;
    for (unsigned bit = 0; bit < 6; ++bit)
        write |= ((saved_mask & (1u << bit)) ? 2u : 1u) << (2 * bit);
    mi[1] = write;
    dma_barrier();
}

static bool stage(struct geometry g)
{
    sp[4] = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_BROKE | SP_WSTATUS_CLEAR_INTR |
            SP_WSTATUS_CLEAR_SSTEP | SP_WSTATUS_SET_INTR_BREAK;
    imem[SCU_RSP_ENTRY / 4 + (scu_offer - scu_rsp)] = g.width ? *scu_offer : 0;
    for (unsigned i = SCU_LOCAL / 4 - GUARD; i < SCU_LOCAL / 4 + LOCAL_WORDS + GUARD; ++i)
        dmem[i] = canary(i);
    for (unsigned i = SCU_PRIMER / 4 - 1; i < SCU_PRIMER / 4 + 3; ++i)
        dmem[i] = canary(i);
    dmem[SCU_IN_DRAM / 4] = SOURCE;
    dmem[SCU_IN_MEM / 4] = SCU_LOCAL;
    dmem[SCU_IN_LEN / 4] = descriptor(g);
    dmem[SCU_OUT_POLLS / 4] = 0;
    *pc = SCU_RSP_ENTRY;
    sp[0] = SCU_PRIMER;
    sp[1] = PRIMER_SOURCE;
    sp[2] = 7;
    dma_barrier();
    return drain();
}

static unsigned verify(struct geometry g)
{
    const unsigned dst = SCU_LOCAL / 4;
    unsigned errors = 0;
    for (unsigned i = dst - GUARD; i < dst + LOCAL_WORDS + GUARD; ++i) {
        uint32_t expected = canary(i);
        if (i >= dst && i - dst < 2 * g.width / 4) {
            const unsigned offset = (i - dst) * 4;
            expected = seed(SOURCE + offset / g.width * g.stride + offset % g.width);
        }
        errors += dmem[i] != expected;
    }
    for (unsigned i = SCU_PRIMER / 4 - 1; i < SCU_PRIMER / 4 + 3; ++i) {
        const uint32_t expected = (i == SCU_PRIMER / 4 || i == SCU_PRIMER / 4 + 1) ?
                                  seed(SOURCE + i * 4) : canary(i);
        errors += dmem[i] != expected;
    }
    for (unsigned i = 0; i < scu_end - scu_rsp; ++i)
        errors += imem[SCU_RSP_ENTRY / 4 + i] != (!g.width && scu_rsp + i == scu_offer ? 0 : scu_rsp[i]);
    errors += dmem[SCU_IN_DRAM / 4] != SOURCE;
    errors += dmem[SCU_IN_MEM / 4] != SCU_LOCAL;
    errors += dmem[SCU_IN_LEN / 4] != descriptor(g);
    return errors;
}

static unsigned access(enum observer observer, struct geometry g)
{
    switch (observer) {
        case CURSOR: return SP + 4;
        case LOCAL: return DMEM + SCU_LOCAL + (g.width ? 2 * g.width - 4 : 4);
        case BUSY: return SP + 16;
        default: return 0;
    }
}

static bool tap_value(const struct trial *r, struct geometry g)
{
    const uint32_t value = r->clock.tap.value;
    switch (r->observer) {
        case CURSOR:
            if (value == PRIMER_SOURCE + 8)
                return true;
            return g.width && !(value & 7) &&
                   ((value >= SOURCE && value <= SOURCE + g.width) ||
                    (value >= SOURCE + g.stride && value <= SOURCE + g.stride + g.width));
        case LOCAL:
            return value == canary((access(LOCAL, g) - DMEM) / 4) ||
                   (g.width && value == seed(SOURCE + g.stride + g.width - 4));
        case BUSY:
            return !(value & SP_STATUS_DMA_FULL) ? g.width || !(value & SP_STATUS_DMA_BUSY) :
                   g.width && (value & SP_STATUS_DMA_BUSY);
        default:
            return value == 0;
    }
}

static unsigned tap_ticks(const struct trial *r)
{
    return r->clock.tap.hi - r->clock.tap.lo;
}

/* Grade plateaus in terms of the actual sled cut. The CPU access takes
 * multiple Count ticks, so a cut describes a repeatable read operation
 * rather than an internal SP or RDRAM clock edge. */
static bool plateau(const struct trial *r, struct geometry g)
{
    if (!g.width || r->observer == NONE)
        return true;
    const unsigned gap = r->gap;
    const uint32_t value = r->clock.tap.value;
    switch (r->observer) {
        case CURSOR: {
            const unsigned next = SOURCE + g.stride;
            const unsigned end = next + g.width;
            if (gap <= 10)
                return value == PRIMER_SOURCE + 8;
            if (gap <= 14)
                return value == SOURCE || (gap == 14 && value == next);
            if (gap <= 32)
                return value == next || (gap == 32 && value == end);
            return value == end;
        }
        case LOCAL:
            if (gap <= 12)
                return value == canary((access(LOCAL, g) - DMEM) / 4);
            return value == seed(SOURCE + g.stride + g.width - 4);
        case BUSY: {
            const unsigned last_busy = g.stride == PAGE ? 58 : 50;
            if (gap <= 8)
                return !(value & (SP_STATUS_DMA_BUSY | SP_STATUS_DMA_FULL));
            if (gap == 10)
                return true; /* Both idle and BUSY+FULL occur here across launch phases. */
            if (gap <= last_busy)
                return (value & (SP_STATUS_DMA_BUSY | SP_STATUS_DMA_FULL)) == SP_STATUS_DMA_BUSY;
            if (gap == last_busy + 2 && g.stride != PAGE)
                return !(value & SP_STATUS_DMA_FULL);
            if (gap >= 80)
                return (value & 15) == (SP_STATUS_HALTED | SP_STATUS_BROKE);
            return !(value & (SP_STATUS_DMA_BUSY | SP_STATUS_DMA_FULL));
        }
        default:
            return false;
    }
}

static bool timing(const struct trial *r, struct geometry g)
{
    if (r->observer == NONE) {
        const struct trace *const t = &r->clock;
        const int32_t lo = t->irq.lo - t->release[1], hi = t->irq.hi - t->release[0];
        const unsigned polls = !g.width ? 1 : g.stride == PAGE ? 5 : 4;
        const unsigned low = !g.width ? 20 : g.stride == PAGE ? 47 : 42;
        const unsigned high = !g.width ? 30 : g.stride == PAGE ? 56 : 52;
        return accu_timing_overlaps(lo, hi, low, high) && hi - lo <= 16 && r->polls == polls;
    }
    if (r->observer != LOCAL)
        return accu_timing_in_range(tap_ticks(r), 11, 17);
    int floor = 15;
    if (g.width && r->gap > 12) {
        /* A local read waits for the port to become available. The
         * duration falls as the tap moves later, then reaches the
         * ordinary load/consume latency measured in the dry case. */
        const int waiting = (g.stride == PAGE ? 45 : 41) - (int)r->gap / 2;
        if (waiting > floor)
            floor = waiting;
    }
    return accu_timing_in_range(tap_ticks(r), floor - 1, floor + 3);
}

static void grade_refresh_block(struct trial *r, struct geometry g)
{
    /* At this age the selected row train overlaps the refresh interval.
       Score the cuts with clear separation from the before-edge control.
       The intermediate ages retain the transition without forcing an
       expected subcycle order on it. */
    if (r->observer == NONE) {
        const struct trace *const t = &r->clock;
        if (!accu_timing_overlaps(t->irq.lo - t->release[1], t->irq.hi - t->release[0], 76, 105) ||
            r->polls < 8 || r->polls > 13)
            r->failed |= BAD_TIMING;
    }
    if (r->observer == CURSOR && r->gap == 44 &&
        (r->clock.tap.value != SOURCE && r->clock.tap.value != SOURCE + g.stride))
        r->failed |= BAD_TAP;
    if (r->observer == LOCAL && r->gap == 24 &&
        (r->clock.tap.value != seed(SOURCE + g.stride + g.width - 4) ||
         !accu_timing_in_range(tap_ticks(r), 58, 86)))
        r->failed |= BAD_TIMING;
    if (r->observer == BUSY && r->gap == 56 && !(r->clock.tap.value & SP_STATUS_DMA_BUSY))
        r->failed |= BAD_TAP;
}

/* The fresh single-tap register/DMEM read is the only timed CPU bus
 * access. The idle-only control times BREAK without a tap. */
static void visit(unsigned shape, unsigned phase, unsigned gap, enum observer observer, unsigned target_age)
{
    const struct geometry g = geometry(shape);
    struct trial *const r = &REPORT.trials[REPORT.count++];
    *r = (struct trial){.shape = shape, .phase = phase, .gap = gap, .observer = observer, .age = target_age};
    if (!stage(g)) {
        r->failed = BAD_SETUP;
        REPORT.failed |= r->failed;
        return;
    }
    const struct plan plan = {REPORT.origin, phase, access(observer, g), 4 * gap,
                              0xa0000000u | PRIMER_SOURCE, target_age};
    void *const entry = ACCU_SCRATCH(grant_release_code);
    typedef void (*sample)(struct trace *, const struct plan *, const void *);
    memset(LIVE, 0, sizeof *LIVE);
    ((sample)entry)(LIVE, &plan, entry);
    r->clock = *LIVE;

    const struct trace *const t = &r->clock;
    if (!(t->irq.value & IP2))
        sp[4] = SP_WSTATUS_SET_HALT;
    if (!drain()) {
        r->failed = BAD_SETUP;
        REPORT.failed |= r->failed;
        return;
    }
    r->pending = mi[0];
    sp[4] = SP_WSTATUS_CLEAR_INTR;
    dma_barrier();
    r->ack = mi[0];
    r->status = sp[4];
    r->mem = sp[0];
    r->dram = sp[1];
    r->rd = sp[2];
    r->wr = sp[3];
    r->pc = *pc;
    r->polls = dmem[SCU_OUT_POLLS / 4];
    r->errors = verify(g);

    const unsigned age = t->release[0] - t->edge[1];
    const unsigned half = t->opening[1] - t->opening[0] - 1;
    const unsigned realized = 2 * ((t->opening[2] - REPORT.origin) % 3) + half;
    /* CP0 Count ticks at half PClock (VR4300 User's Manual §6.3.3).
       The two Count differences reconstruct the six-clock launch phase. */
    const bool near_refresh = target_age != AGE;
    const unsigned allow = near_refresh ? 104 : 69;
    if ((t->ri & (RI_ENABLE | BANK)) != (RI_ENABLE | BANK) ||
        ((t->ri ^ t->post.value) & (near_refresh ? ~BANK : UINT32_MAX)) ||
        t->edge[1] - t->edge[0] > 52 || age < target_age + 43 || age > target_age + allow ||
        t->opening[2] - t->opening[0] != 4 || half > 1 || realized != phase ||
        t->release[1] - t->release[0] > 4 ||
        t->post.lo - t->irq.hi > 24 || t->post.hi - t->post.lo > 32 ||
        t->post.hi - t->edge[0] >= (near_refresh ? 3400 : 2800))
        r->failed |= BAD_WINDOW;
    if (observer != NONE) {
        const unsigned lower = t->tap.lo - t->release[1];
        if (lower < gap / 2 || lower > gap / 2 + 8 ||
            (t->tap.hi == t->tap.lo || t->tap.hi - t->tap.lo > 120))
            r->failed |= BAD_WINDOW;
    }
    if (!tap_value(r, g))
        r->failed |= BAD_TAP;
    if (!(t->irq.value & IP2) || !(r->pending & MI_SP) || (r->ack & MI_SP))
        r->failed |= BAD_IRQ;

    const unsigned want_mem = g.width ? SCU_LOCAL + 2 * g.width : SCU_PRIMER + 8;
    const unsigned want_dram = g.width ? SOURCE + g.stride + g.width : PRIMER_SOURCE + 8;
    const uint32_t want_len = (descriptor(g) & 0xfff00000u) | 0xff8;
    const uint32_t stopped = SP_STATUS_HALTED | SP_STATUS_BROKE | SP_STATUS_INTERRUPT_ON_BREAK;
    if ((r->status & 0x7f) != stopped || r->pc != SCU_RSP_ENTRY + 4 * (scu_break - scu_rsp + 1) ||
        r->mem != want_mem || r->dram != want_dram || r->rd != want_len || r->wr != want_len ||
        (g.width ? r->polls <= 1 || r->polls >= 256 : r->polls != 1))
        r->failed |= BAD_TERMINAL;
    if (r->errors)
        r->failed |= BAD_LOCAL;
    REPORT.failed |= r->failed;
}

static void group(unsigned phase, unsigned argument)
{
    for (unsigned i = 0; i < SHAPES && !(REPORT.failed & BAD_SETUP); ++i) {
        const unsigned shape = phase & 1 ? SHAPES - 1 - i : i;
        visit(shape, phase, 0, NONE, AGE);
        if (!argument) {
            for (unsigned s = 0; s < sizeof compact / sizeof *compact; ++s)
                for (unsigned arm = CURSOR; arm <= BUSY; ++arm)
                    visit(shape, phase, compact[s], arm, AGE);
        } else {
            const unsigned start = argument == END_SWEEP ? LOCAL : CURSOR;
            const unsigned end = argument == END_SWEEP ? BUSY : CURSOR;
            for (unsigned gap = 0; gap <= DENSE_LAST; gap += 2)
                for (unsigned arm = start; arm <= end; ++arm)
                    visit(shape, phase, gap, arm, AGE);
        }
    }
    for (unsigned observer = NONE; observer <= BUSY && !(REPORT.failed & BAD_SETUP); ++observer)
        visit(DRY, phase, 0, observer, AGE);
}

static void score_group(unsigned start)
{
    struct trial *local[SHAPES][DENSE_COUNT] = {{0}};
    for (unsigned i = start; i < REPORT.count; ++i) {
        struct trial *const r = &REPORT.trials[i];
        const struct geometry g = geometry(r->shape);
        if (r->failed)
            continue;
        if (!g.width || r->age == AGE || r->age == BEFORE_REFRESH || r->age == AFTER_REFRESH) {
            if (!plateau(r, g))
                r->failed |= BAD_TAP;
            if (!timing(r, g))
                r->failed |= BAD_TIMING;
        } else if (r->age == AT_REFRESH) {
            grade_refresh_block(r, g);
        }
        REPORT.failed |= r->failed;
        if (r->age == AGE && r->observer == LOCAL && g.width && r->gap >= 14 && r->gap <= 50)
            local[r->shape][r->gap / 2] = r;
    }
    for (unsigned shape = 0; shape < SHAPES; shape += 2)
        for (unsigned cut = 0; cut < DENSE_COUNT; ++cut) {
            struct trial *const packed = local[shape][cut];
            struct trial *const page = local[shape + 1][cut];
            if (packed && page &&
                !accu_timing_in_range((int)tap_ticks(page) - (int)tap_ticks(packed), 2, 6)) {
                page->failed |= BAD_TIMING;
                REPORT.failed |= BAD_TIMING;
            }
        }
}

static void refresh_sweep(void)
{
    struct trial *before[PHASES][2] = {{0}};
    for (unsigned i = 0; i < sizeof refresh_ages / sizeof *refresh_ages; ++i) {
        const unsigned age = refresh_ages[i];
        for (unsigned phase = 0; phase < PHASES && !(REPORT.failed & BAD_SETUP); phase += 3) {
            const unsigned first = REPORT.count;
            visit(DRY, phase, 0, NONE, age);
            for (unsigned shape = 0; shape < 2 && !(REPORT.failed & BAD_SETUP); ++shape) {
                visit(shape, phase, 0, NONE, age);
                for (unsigned j = 0; j < sizeof refresh_cuts; ++j)
                    for (unsigned observer = CURSOR; observer <= BUSY; ++observer) {
                        struct trial *const r = &REPORT.trials[REPORT.count];
                        visit(shape, phase, refresh_cuts[j], observer, age);
                        if (observer != LOCAL || r->gap != 24 || r->failed)
                            continue;
                        if (age == BEFORE_REFRESH)
                            before[phase][shape] = r;
                        if (age == AT_REFRESH &&
                            (!before[phase][shape] ||
                             !accu_timing_in_range((int)tap_ticks(r) - (int)tap_ticks(before[phase][shape]), 25, 55))) {
                            r->failed |= BAD_TIMING;
                            REPORT.failed |= BAD_TIMING;
                        }
                    }
            }
            score_group(first);
        }
    }
}

static void run(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    uint32_t *const source = accu_expansion_workspace(SOURCE, PAGE + 16);
    if (!source) {
        accu_exact(result, BAD_SETUP, 0);
        return;
    }
    if (!accu_probe_claim_sp_video(result))
        return;
    saved_mask = mi[1];
    accu_on_cleanup(restore);
    C0_WRITE_STATUS(C0_STATUS() & ~1u);

    memset(&REPORT, 0, offsetof(struct report, trials));
    REPORT.magic = MAGIC;
    REPORT.version = 2;
    REPORT.argument = accu_test_argument();
    if (!accu_probe_quiet_ntsc_video() || accu_refresh_devices_busy()) {
        REPORT.failed = BAD_SETUP;
        goto finish;
    }
    REPORT.hsync = vi[7];
    REPORT.initial_ri = *ri;
    if (vi[0] || vi[9] || REPORT.hsync != REFRESH_NTSC_TOTAL || !(REPORT.initial_ri & RI_ENABLE)) {
        REPORT.failed = BAD_SETUP;
        goto finish;
    }
    for (unsigned i = 0; i < (PAGE + 16) / 4; ++i)
        source[i] = seed(SOURCE + 4 * i);
    data_cache_hit_writeback(source, PAGE + 16);
    for (unsigned i = 0; i < scu_end - scu_rsp; ++i)
        imem[SCU_RSP_ENTRY / 4 + i] = scu_rsp[i];
    mi[1] = 0x556;
    dma_barrier();
    accu_install_code(ACCU_SCRATCH(grant_release_code), scu_cpu, SCU_CODE);
    REPORT.origin = TICKS_READ();
    if (REPORT.argument == REFRESH_SWEEP) {
        refresh_sweep();
    } else {
        const unsigned phases = REPORT.argument ? PHASES : 1;
        for (unsigned phase = 0; phase < phases && !(REPORT.failed & BAD_SETUP); ++phase) {
            const unsigned first = REPORT.count;
            group(phase, REPORT.argument);
            score_group(first);
        }
    }

finish:;
    const size_t bytes = offsetof(struct report, trials) + REPORT.count * sizeof(struct trial);
    data_cache_hit_writeback(&REPORT, bytes);
    accu_probe_capture(ID, &REPORT, bytes);
    accu_exact_scored(result, REPORT.failed, BAD_TIMING);
}

static const struct accu_parameter_range profiles[] = {
    {CURSOR_SWEEP, CURSOR_SWEEP, 1, "Dense DRAM cursor sweep"},
    {END_SWEEP, END_SWEEP, 1, "Dense final word and BUSY sweep"},
    {REFRESH_SWEEP, REFRESH_SWEEP, 1, "Read-only refresh collision sweep"},
};
static const struct accu_parameters parameters = {.ranges = profiles, .range_count = 3};
const struct accu_test_meta accu_meta_2535 = {.parameters = &parameters};

ACCU_TEST_TABLE(accu_sp_row_cursor_tests) = {
    ACCU_EXPANSION_TEST(ID, "sp.dma-row-cursor-publication", run,
                       .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_2535),
    {0},
};
