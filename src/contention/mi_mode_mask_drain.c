#include "rcp_mixed_posting_layout.h"

#include "probe_capture.h"
#include "probe_devices.h"
#include "rdp/rdp_vi.h"
#include "rdram_fixtures.h"
#include "scratch_code.h"
#include "test_policy.h"

#include <mi.h>
#include <rdk.h>

enum {
    ID = 2681, MAGIC = 0x4d4d4431, /* MMD1 */
    VERSION = 0, MASK, MODE, ISSUE, CAUSE,
    CLOSES = CAUSE, ORDERS = 2, PHASES = 6, COMPACT_PHASES = 3,
    FULL = 1, REVERSE,
    MODE_FIRST = 2, MASK_FIRST, ALT_MODE, ALT_MASK, ROUTES,
    BAD_SETUP = 1, BAD_STAMPS = 2, BAD_PHASE = 4, BAD_CACHE = 8,
    BAD_STATE = 16, BAD_OBSERVATION = 32, BAD_RESTORE = 64, BAD_MATCH = 128,
    IP2 = 0x400, RI_BANK = 0x10000, RI_ENABLE = 0x20000,
};

static const uint8_t lengths[] = {4, 5, 8, 16};
static const uint16_t patterns[][ROUTES] = {
    {0, 0x000f, 0x0003, 0x000c, 0x0005, 0x000a},
    {0, 0x001f, 0x0003, 0x0018, 0x0005, 0x000a},
    {0, 0x00ff, 0x000f, 0x00f0, 0x0055, 0x00aa},
    {0, 0xffff, 0x00ff, 0xff00, 0x5555, 0xaaaa},
};
static const uint8_t gaps[] = {1, 2, 3, 4, 5, 6, 7, 8};
static const uint8_t cause_delays[] = {0, 4, 8, 9, 10, 11, 12, 20};
static const uint8_t cause_modes[] = {0, 0, 0x0f, 0x78, 0x55};

enum {
    TRAINS = CLOSES, GAPS = TRAINS + sizeof lengths * ROUTES * CLOSES,
    CAUSES = GAPS + sizeof gaps * 2 * CLOSES,
    CELLS = CAUSES + sizeof cause_modes * sizeof cause_delays * 2,
    COMPACT_TRAINS = TRAINS + ROUTES * CLOSES,
    COMPACT_CELLS = COMPACT_TRAINS + sizeof cause_modes * 2 * 2,
    MAX_ROWS = ORDERS * PHASES * CELLS,
};

struct row {
    uint16_t cell, modes;
    uint8_t order, phase, close, words, gap, live, delay, flags;
    uint32_t ri[4], stamp[10], value, mode, mask, pending, cause;
};

struct packet {
    uint32_t magic, stride, profile, expected, count, errors, code, issue, read, origin;
    uint32_t mode, mask, pending, cause, version, final_mode, final_mask, final_pending, final_cause;
    uint32_t video_saved[14], video_restored[14];
    struct row rows[MAX_ROWS];
};

#define LIVE (*(struct mpt_work *)(void *)ACCU_SCRATCH(cop1_zero_live))
#define REPORT (*(struct packet *)(void *)ACCU_SCRATCH(probe_packet))

_Static_assert(sizeof(struct row) == 88 && sizeof REPORT <= ACCU_probe_packet_BYTES, "MMD1 RAW size");
_Static_assert(MPT_CODE == ACCU_SCRATCH_BASE + ACCU_cop1_zero_code_OFFSET &&
               sizeof LIVE == MPT_WORK_BYTES && sizeof LIVE <= ACCU_cop1_zero_live_BYTES &&
               offsetof(struct mpt_work, stamp) == MPT_STAMPS &&
               offsetof(struct mpt_work, tag) == MPT_TAGS, "Shared MPT scratch layout");

extern const uint32_t mpt_image[], mpt_body[], mpt_issue[], mpt_read[], mpt_end[], mpt_stores[];
extern const uint32_t mpt_cause_ops[], mpt_warm_limit[], mpt_cause_sample[], mpt_cause_end[];

static volatile uint32_t *const vi = (void *)0xa4400000u;
static volatile uint32_t *const sp = (void *)0xa4040000u;
static volatile const uint32_t *const dp = (void *)0xa4100000u;
static volatile const uint32_t *const ai = (void *)0xa4500000u;
static volatile const uint32_t *const pi = (void *)0xa4600010u;
static volatile const uint32_t *const si = (void *)0xa4800018u;
static volatile const uint32_t *const refresh = (void *)0xa4700010u;

static void fence(void)
{
    __asm__ volatile("sync" ::: "memory");
}

static uint32_t cause_ip2(void)
{
    uint32_t value;
    __asm__ volatile("mfc0 %0,$13" : "=r"(value) :: "memory");
    return value & IP2;
}

static bool idle(void)
{
    /* A drained DPC can retain PIPE_BUSY, as in MPT1. */
    return (sp[4] & 0xd) == 1 && !sp[5] && !sp[6] &&
           dp[1] == dp[2] && !(dp[3] & 0x757) &&
           !ai[1] && !(ai[3] & 0xc0000000u) && !((*pi | *si) & 3) && (*refresh & RI_ENABLE);
}

static struct row plan(unsigned cell)
{
    struct row r = {.cell = cell};
    if (cell < TRAINS) {
        r.close = cell;
    } else if (cell < GAPS) {
        unsigned i = (cell - TRAINS) / CLOSES;
        unsigned length = i / ROUTES;
        r.close = cell % CLOSES;
        r.words = lengths[length];
        r.modes = patterns[length][i % ROUTES];
    } else if (cell < CAUSES) {
        unsigned i = (cell - GAPS) / CLOSES;
        r.close = cell % CLOSES;
        r.words = 8;
        r.modes = patterns[2][MODE_FIRST + (i & 1)];
        r.gap = gaps[i / 2];
    } else {
        unsigned i = (cell - CAUSES) / 2;
        unsigned pattern = i % sizeof cause_modes;
        r.close = CAUSE;
        r.words = pattern ? 8 : 1;
        r.modes = cause_modes[pattern];
        r.delay = cause_delays[i / sizeof cause_modes];
        r.live = (cell - CAUSES) & 1;
    }
    return r;
}

static unsigned compact_cell(unsigned i)
{
    if (i < TRAINS)
        return i;
    if (i < COMPACT_TRAINS)
        return TRAINS + 2 * ROUTES * CLOSES + (i - TRAINS);
    /* Sample both sides of each delivery edge, including the phase
     * where the borderline tap gives a different outcome. */
    const unsigned j = i - COMPACT_TRAINS;
    const unsigned prefix = j / 2 % sizeof cause_modes;
    const bool late = j >= 2 * sizeof cause_modes;
    const unsigned tap = prefix ? 4 + late : 1 + late;
    return CAUSES + tap * 2 * sizeof cause_modes + j % (2 * sizeof cause_modes);
}

static void install(const struct row *r)
{
    uint32_t image[ACCU_cop1_zero_code_BYTES / 4];
    const unsigned bytes = 4 * ((r->delay ? mpt_cause_end : mpt_end) - mpt_image);
    memcpy(image, mpt_image, bytes);

    /* Keep the issue close, read and last store at the original MPT PCs.
     * Gap arms put idle clocks between the two groups within that runway. */
    uint32_t *slots = image + (mpt_body - mpt_image) + MPT_SLOTS - r->words - r->gap;
    for (unsigned i = 0; i < r->words; ++i)
        slots[i + (i >= 4 ? r->gap : 0)] = mpt_stores[(r->modes >> i) & 1];
    if (r->live)
        slots[r->words - 1] = mpt_cause_ops[0];

    const unsigned read = mpt_read - mpt_image;
    if (r->close == ISSUE)
        image[read] = 0x00001025; /* or $v0,$zero,$zero */
    if (r->close == CAUSE) {
        image[read] = mpt_cause_ops[1];
        if (r->delay) {
            /* The warmed branch and delay slot occupy two clocks. The
             * rest of the selected delay lies in the MPT Cause runway. */
            const unsigned target = mpt_cause_sample - mpt_image - (r->delay - 2);
            const unsigned warm = mpt_warm_limit - mpt_image;
            image[read] = 0x10000000u | ((target - read - 1) & 0xffffu);
            image[read + 1] = 0;
            image[warm] = (image[warm] & 0xffff0000u) | bytes;
        }
    }
    accu_install_code((void *)MPT_CODE, image, bytes);
}

static void restore_irq(void)
{
    if (*MI_MASK != REPORT.mask) {
        uint32_t command = 0;
        for (unsigned source = 0; source < 6; ++source)
            command |= (REPORT.mask & (1u << source) ? 2u : 1u) << (2 * source);
        *MI_MASK = command;
    }
    if ((*MI_INTERRUPT ^ REPORT.pending) & MI_INTERRUPT_SP)
        sp[4] = REPORT.pending & MI_INTERRUPT_SP ? SP_WSTATUS_SET_INTR : SP_WSTATUS_CLEAR_INTR;
    fence();
}

static void restore(void)
{
    restore_irq();
    accu_vi_stop_scanout();
    for (unsigned i = 1; i < 14; ++i)
        if (i != 4 && vi[i] != REPORT.video_saved[i])
            vi[i] = REPORT.video_saved[i];
    vi[0] = REPORT.video_saved[0];
    fence();
}

static int issue_clocks(const struct row *r)
{
    const uint32_t *c = r->stamp;
    return (int32_t)(2 * (c[3] - c[2]) + (c[4] - c[3]) - (c[1] - c[0]));
}

static int read_clocks(const struct row *r)
{
    const uint32_t *c = r->stamp;
    return (int32_t)(2 * (c[6] - c[5]) + (c[7] - c[6]) - (c[4] - c[3]));
}

static unsigned check(const struct row *r, const struct mpt_work *w)
{
    const uint32_t *const c = r->stamp;
    const uint32_t half = c[1] - c[0] - 1;
    unsigned flags = 0;
    if (!w->complete || half > 1 || c[2] - c[0] != 4 || c[5] - c[3] != 3 ||
        c[8] - c[6] != 3 || c[4] - c[3] - 1 > 1 || c[7] - c[6] - 1 > 1 ||
        c[9] - c[2] > 2048 || issue_clocks(r) < 17 || read_clocks(r) <= 0)
        flags |= BAD_STAMPS;
    const uint32_t age = c[2] - r->ri[1];
    if ((2 * (c[2] % 3) + half) % 6 != w->phase ||
        (!r->ri[0] && !r->ri[1]) || (r->ri[2] & (RI_BANK | RI_ENABLE)) != (RI_BANK | RI_ENABLE) ||
        r->ri[1] - r->ri[0] > 128 || age < VWT_AGE || age > VWT_AGE + 96 ||
        r->ri[2] != r->ri[3])
        flags |= BAD_PHASE;
    const uint32_t code_tag = ((MPT_CODE & 0x1ffff000) >> 4) | 0x80;
    for (unsigned i = 0; i < 3; ++i)
        if ((w->tag[i] & 0x0fffff80) != code_tag)
            flags |= BAD_CACHE;

    const bool held = r->close == CAUSE;
    const uint32_t pending = REPORT.pending | (held ? MI_INTERRUPT_SP : 0);
    const uint32_t mask = held ? (r->live ? MI_MASK_SP : 0) : REPORT.mask;
    const uint32_t cause = held ? (r->live ? IP2 : 0) : REPORT.cause;
    if (r->pending != pending || r->mask != mask || r->cause != cause ||
        r->mode != REPORT.mode || vi[0] || vi[9] || vi[10] != 0x03ff0000 || !idle())
        flags |= BAD_STATE;

    const uint32_t observations[CLOSES] = {REPORT.version, REPORT.mask, REPORT.mode, 0};
    if ((held && !r->live && (r->value & IP2)) || (!held && r->value != observations[r->close]))
        flags |= BAD_OBSERVATION;
    return flags;
}

static void visit(struct row *r)
{
    static volatile const uint32_t *const read_ports[] = {MI_VERSION, MI_MASK, MI_MODE, NULL};
    const bool held = r->close == CAUSE;
    if (held) {
        *MI_MASK = 0x555;
        sp[4] = SP_WSTATUS_SET_INTR;
        fence();
        if (*MI_MASK || cause_ip2() || !(*MI_INTERRUPT & MI_INTERRUPT_SP))
            r->flags |= BAD_STATE;
    }

    /* The worker's RI wait is bounded by VWT_WAIT. Keep the rare Count
     * rollover outside that wait and the following timed aperture. */
    uint32_t before = TICKS_READ();
    while (before >= UINT32_MAX - 0x10000u)
        before = TICKS_READ();
    const unsigned lap = before < REPORT.origin;
    LIVE = (struct mpt_work){
        .phase = (r->phase + 6 - 2 * lap) % PHASES,
        .address = {0xa430000c, 0xa4300000, held ? 2 : (uintptr_t)read_ports[r->close]},
        .value = {0, REPORT.mode & MI_MODE_REPEAT_COUNT},
    };
    /* All addresses and the inert operands are in registers before the
     * MPT worker warms, acquires RI phase and enters the timed runway. */
    ((void (*)(struct mpt_work *))MPT_CODE)(&LIVE);
    const struct mpt_work w = LIVE;
    memcpy(r->ri, w.ri, sizeof r->ri);
    memcpy(r->stamp, w.stamp, sizeof r->stamp);
    r->value = w.readback;
    r->mode = *MI_MODE;
    r->mask = *MI_MASK;
    r->pending = *MI_INTERRUPT;
    r->cause = cause_ip2();
    r->flags |= check(r, &w);
    /* A Count lap advances the physical phase by two CPU clocks. */
    if ((w.stamp[2] < REPORT.origin) != lap)
        r->flags |= BAD_PHASE;
    if (held)
        restore_irq();
}

static bool match(const struct row *a, const struct row *b)
{
    if (!a || !b || a->phase != b->phase || a->ri[2] != b->ri[2])
        return false;
    const uint32_t a0 = a->stamp[2] - a->ri[1], a1 = a->stamp[2] - a->ri[0];
    const uint32_t b0 = b->stamp[2] - b->ri[1], b1 = b->stamp[2] - b->ri[0];
    return a0 <= b1 && b0 <= a1;
}

/* The original-console knee and the separated trains give exact results
 * in each CPU/RCP phase class. Keep the phase of the one-clock difference
 * instead of accepting either value in every visit. */
static int expected_issue(const struct row *r, unsigned phase)
{
    switch (r->words) {
    case 5: return 18 + (phase != 0);
    case 8: {
        const int issue = 24 - r->gap + (phase != r->gap % 3);
        return issue < 17 ? 17 : issue;
    }
    case 16: return 41 - (phase == 2);
    default: return 17;
    }
}

static int expected_drain(const struct row *r, unsigned phase, int issue)
{
    if (r->close == ISSUE)
        return 3;
    if (r->close == CAUSE)
        return 4 + r->delay;
    return 15 - ((phase + issue - 17) % 3 == 2);
}

static bool expected_ip2(const struct row *r, unsigned phase)
{
    if (r->words == 1)
        return r->delay >= 8 || (r->delay == 4 && phase != 1);
    return r->delay >= 11 || (r->delay == 10 && phase == 1);
}

/* Earlier Count writes can rotate the bus phase relative to the opening
 * label. Only the repeated, no-store MI_VERSION controls select the
 * origin. The live timing and Cause rows independently test that origin. */
static unsigned phase_reference(void)
{
    unsigned candidates = 7;
    for (unsigned i = 0; i < REPORT.count; ++i) {
        const struct row *const r = &REPORT.rows[i];
        if (r->words || r->close != VERSION)
            continue;
        const int clocks = read_clocks(r);
        unsigned supported = 0;
        for (unsigned origin = 0; origin < 3; ++origin) {
            const unsigned phase = (r->phase + origin) % 3;
            supported |= (unsigned)(clocks == expected_drain(r, phase, 17)) << origin;
        }
        candidates &= supported;
    }
    if (!candidates || (candidates & (candidates - 1)))
        return 3;
    return __builtin_ctz(candidates);
}

static void contrast(struct accu_result *result, const struct row *r, const struct row *control,
                     unsigned phase)
{
    if (!match(r, control)) {
        REPORT.errors |= BAD_MATCH;
        return;
    }
    const int i0 = expected_issue(r, phase), i1 = expected_issue(control, phase);
    const int d0 = expected_drain(r, phase, i0), d1 = expected_drain(control, phase, i1);
    const int issue = issue_clocks(r) - issue_clocks(control);
    const int drain = read_clocks(r) - read_clocks(control);
    accu_timing_check(result, issue, i0 - i1, i0 - i1);
    accu_timing_check(result, drain, d0 - d1, d0 - d1);
    accu_timing_check(result, issue + drain, i0 + d0 - i1 - d1, i0 + d0 - i1 - d1);
}

static void score(struct accu_result *result)
{
    accu_exact(result, REPORT.errors, 0);
    if (REPORT.errors)
        return;

    const unsigned origin = phase_reference();
    if (origin == 3) {
        REPORT.errors |= BAD_PHASE;
        accu_exact(result, REPORT.errors, 0);
        return;
    }

    const struct row *cells[ORDERS][PHASES][CELLS] = {0};
    for (unsigned i = 0; i < REPORT.count; ++i) {
        const struct row *r = &REPORT.rows[i];
        cells[r->order][r->phase][r->cell] = r;
    }
    for (unsigned i = 0; i < REPORT.count; ++i) {
        const struct row *r = &REPORT.rows[i];
        const struct row *const *const peers = cells[r->order][r->phase];
        const unsigned phase = (r->phase + origin) % 3;
        const int issue = expected_issue(r, phase), drain = expected_drain(r, phase, issue);
        accu_timing_check(result, issue_clocks(r), issue, issue);
        accu_timing_check(result, read_clocks(r), drain, drain);
        accu_timing_check(result, r->stamp[9] - r->stamp[8], 1, 1);
        if (r->close == CAUSE) {
            if (r->live) {
                contrast(result, r, peers[r->cell & ~1u], phase);
                if (!!(r->value & IP2) != expected_ip2(r, phase))
                    REPORT.errors |= BAD_OBSERVATION;
            }
        } else if (r->words) {
            contrast(result, r, peers[r->close], phase);
            /* Compare identical compositions in opposite orders. For
             * a gapped group, also measure the effect of the NOP gap
             * against the adjacent group at the same read endpoint. */
            if (r->gap) {
                const unsigned route = r->modes & 1 ? MODE_FIRST : MASK_FIRST;
                const unsigned adjacent = TRAINS + (2 * ROUTES + route) * CLOSES + r->close;
                contrast(result, r, peers[adjacent], phase);
                if (route == MODE_FIRST)
                    contrast(result, r, peers[r->cell + CLOSES], phase);
            } else {
                const unsigned route = ((r->cell - TRAINS) / CLOSES) % ROUTES;
                if (route == MODE_FIRST || route == ALT_MODE)
                    contrast(result, r, peers[r->cell + CLOSES], phase);
            }
        }
    }
    if (REPORT.errors)
        accu_exact(result, REPORT.errors, 0);
}

static void finish(struct accu_result *result)
{
    REPORT.final_mode = *MI_MODE;
    REPORT.final_mask = *MI_MASK;
    REPORT.final_pending = *MI_INTERRUPT;
    REPORT.final_cause = cause_ip2();
    if (REPORT.final_mode != REPORT.mode || REPORT.final_mask != REPORT.mask ||
        REPORT.final_pending != REPORT.pending || REPORT.final_cause != REPORT.cause)
        REPORT.errors |= BAD_RESTORE;
    for (unsigned i = 0; i < 14; ++i) {
        REPORT.video_restored[i] = vi[i];
        if (i != 4 && REPORT.video_restored[i] != REPORT.video_saved[i])
            REPORT.errors |= BAD_RESTORE;
    }
    if (result->kind != ACCU_FAULT)
        score(result);
    accu_probe_capture(ID, &REPORT, offsetof(struct packet, rows) + REPORT.count * sizeof(struct row));
}

static void run(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    C0_WRITE_STATUS(C0_STATUS() & ~0xff01u);
    const unsigned profile = accu_test_argument();
    const unsigned cells = profile ? CELLS : COMPACT_CELLS;
    const unsigned phases = profile ? PHASES : COMPACT_PHASES;
    REPORT.magic = MAGIC;
    REPORT.stride = sizeof(struct row);
    REPORT.profile = profile;
    REPORT.count = REPORT.errors = 0;
    REPORT.expected = ORDERS * phases * cells;
    REPORT.code = MPT_CODE;
    REPORT.issue = MPT_CODE + 4 * (mpt_issue - mpt_image);
    REPORT.read = MPT_CODE + 4 * (mpt_read - mpt_image);
    REPORT.mode = *MI_MODE;
    REPORT.pending = *MI_INTERRUPT;
    REPORT.mask = *MI_MASK;
    REPORT.cause = cause_ip2();
    REPORT.version = *MI_VERSION;
    if (!idle() || (REPORT.mode & (MI_MODE_REPEAT | MI_MODE_EBUS)) ||
        4 * (mpt_cause_end - mpt_image) > ACCU_cop1_zero_code_BYTES) {
        accu_exact(result, BAD_SETUP, 0);
        return;
    }
    for (unsigned i = 0; i < 14; ++i)
        REPORT.video_saved[i] = vi[i];
    accu_on_cleanup(restore);
    accu_after_cleanup(finish);
    /* Keep the caller's pending VI latch. Inhibit new compare events,
     * cross a field with an empty vertical window and then stop fetch. */
    vi[3] = 1023;
    if (!accu_probe_quiet_ntsc_video() || *MI_INTERRUPT != REPORT.pending) {
        REPORT.errors |= BAD_SETUP;
        return;
    }

    REPORT.origin = TICKS_READ();
    for (unsigned order = 0; order < ORDERS; ++order) {
        const bool reverse = !!order != (profile == REVERSE);
        for (unsigned i = 0; i < cells; ++i) {
            unsigned cell = reverse ? cells - 1 - i : i;
            const struct row arm = plan(profile ? cell : compact_cell(cell));
            install(&arm);
            for (unsigned j = 0; j < phases; ++j) {
                struct row *r = &REPORT.rows[REPORT.count++];
                *r = arm;
                r->order = order;
                r->phase = reverse ? phases - 1 - j : j;
                visit(r);
                REPORT.errors |= r->flags;
            }
        }
    }
    if (REPORT.count != REPORT.expected)
        REPORT.errors |= BAD_SETUP;
}

static const struct accu_parameter_range ranges[] = {
    {FULL, REVERSE, 1, "Six-phase MODE/MASK sweep (reciprocal)"},
};
static const struct accu_parameters parameters = {.ranges = ranges, .range_count = 1};
const struct accu_test_meta accu_meta_2681 = {.parameters = &parameters};

ACCU_TEST_TABLE(accu_mi_mode_mask_drain_tests) = {
    {ID, "mi.mode-mask-internal-drain (CPU clocks)", run, .flags = ACCU_TEST_QUIET, .meta = &accu_meta_2681},
    {0},
};
