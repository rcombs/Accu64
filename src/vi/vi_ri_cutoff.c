#include "probe_capture.h"
#include "probe_devices.h"
#include "rdram_fixtures.h"
#include "scratch_code.h"
#include "test_policy.h"
#include "vi_ri_cutoff_layout.h"

#include <rdk.h>

enum {
    ID = 2855, MAGIC = 0x42534331, /* BSC1 */
    CONTROL = 0x13016, V_TOTAL = 525, H_TOTAL = 3093, LEAP = 0x0c150c15,
    CONFIGURED = 0x002501ff, EMPTY = 0x03ff0000,
    LINE = 210, LINE_MASK = 0x3fe, BANK = 0x10000, REFRESH = 0x20000,
    MI_VI = 8, IP2 = 0x400, IRQ_MASK = 0xff01, MI_MASK_CLEAR = 0x555,
    FIELD_LIMIT = 1600000,
    WINDOWS = 2, PASSES = 2, HALF_SWEEP = 48, FLANK = 160, MIDDLE = 12,
    COMPACT_SHOTS = 3, COMPACT_LINE_STEP = 8, SHOTS = 2 * HALF_SWEEP + 3, FIELD_COUNT = 783527,
};
enum { CAUSE, CURRENT, REFRESH_BANK, ARMS };
enum { ROWS = WINDOWS * PASSES * SHOTS * ARMS, SHORT_ROWS = WINDOWS * ARMS * COMPACT_SHOTS };
enum { BAD_SETUP = 1, BAD_BEAM = 2, BAD_RESTORE = 4, BAD_ISSUE = 8, BAD_IRQ = 16, BAD_BANK = 32, BAD_FIT = 64 };
enum { CUT_CAUSE, CUT_CURRENT, CUT_RISE, CUT_FALL, CUTS, HELD = CUTS };
enum { OPEN, CLOSE, ENDPOINTS };
enum { GRID = 256, FIT_MARGIN = 2 };
_Static_assert((int)CAUSE == (int)CUT_CAUSE && (int)CURRENT == (int)CUT_CURRENT, "Cause and CURRENT cutoff indices");

static volatile uint32_t *const vi = (void *)0xa4400000u;
static volatile uint32_t *const mask = (void *)0xa430000cu;
static volatile const uint32_t *const pending = (void *)0xa4300008u;
static volatile const uint32_t *const ri = (void *)0xa4700010u;

static uint32_t cause(void)
{
    uint32_t word;
    __asm__ volatile("mfc0 %0,$13" : "=r"(word) :: "memory");
    return word;
}

static void sync_bus(void)
{
    __asm__ volatile("sync" ::: "memory");
}

static bool wait_line(unsigned line)
{
    const uint32_t start = TICKS_READ();
    do {
        if ((vi[4] & LINE_MASK) == line)
            return true;
    } while (TICKS_READ() - start < FIELD_LIMIT);
    return false;
}

static bool rephase(uint32_t window, uint32_t *resume)
{
    vi[10] = CONFIGURED;
    vi[6] = 0;
    sync_bus();
    if (!wait_line(0))
        return false;
    const uint32_t start = TICKS_READ();
    uint32_t previous = *ri;
    do {
        const uint32_t current = *ri;
        if (previous & ~current & BANK) {
            const uint32_t edge = TICKS_READ();
            while (TICKS_READ() - edge < 128) {}
            if ((vi[4] & LINE_MASK) || ((*ri ^ current) & BANK))
                return false;
            vi[6] = V_TOTAL;
            vi[10] = window;
            sync_bus();
            *resume = vi[4];
            return vi[6] == V_TOTAL && vi[10] == window;
        }
        previous = current;
    } while (TICKS_READ() - start < 12000);
    return false;
}

static void ack_vi(void)
{
    /* The RCP register description defines any CURRENT write as VI ACK. */
    vi[4] = 0;
    sync_bus();
}

static bool video(void)
{
    static const uint32_t setup[] = {
        0, 0, 320, LINE, 0, 0x03e52239, V_TOTAL, H_TOTAL, LEAP, 0, EMPTY, 0x000e0204, 512, 1024,
    };
    if (!accu_probe_quiet_ntsc_video())
        return false;
    for (unsigned i = 1; i < sizeof setup / sizeof *setup; ++i)
        if (i != 4)
            vi[i] = setup[i];
    vi[0] = CONTROL;
    sync_bus();
    return vi[0] == CONTROL && vi[3] == LINE && vi[6] == V_TOTAL &&
           vi[7] == H_TOTAL && vi[8] == LEAP && vi[9] == 0 && vi[10] == EMPTY;
}

struct read { uint32_t lo, word, hi; };
struct event { struct read old, new; };
struct trace {
    struct event anchor, follow;
    uint32_t ri_before, vi_before, ri_after, vi_after;
    uint32_t phase[3], value, close, gate, complete;
};
struct row {
    uint32_t pass, window, field, arm, line;
    int32_t offset;
    uint32_t flags, mi_before, cause_before, mi_after, cause_after, ack, ack_cause;
    struct trace trace;
};
struct packet {
    uint32_t magic, version, count, flags, stride, expected, parameter, elapsed;
    uint32_t code, pc, status_live, mask_saved, mask_restored, ri_initial, ri_final;
    uint32_t resume[PASSES][WINDOWS];
    struct row rows[ROWS];
};

#define PACKET (*(struct packet *)ACCU_SCRATCH(probe_packet))
#define LIVE (*(struct trace *)ACCU_SCRATCH(cache_pressure_live))

_Static_assert(sizeof(struct trace) == BSC_TRACE_BYTES && offsetof(struct trace, follow) == BSC_FOLLOW &&
               offsetof(struct trace, ri_before) == BSC_RI_BEFORE && offsetof(struct trace, phase) == BSC_PHASE &&
               offsetof(struct trace, gate) == BSC_GATE && offsetof(struct trace, complete) == BSC_COMPLETE &&
               sizeof(struct trace) <= BSC_STACK_TOP - 80 && BSC_STACK_TOP <= ACCU_cache_pressure_live_BYTES &&
               sizeof(struct row) == 144 && offsetof(struct packet, rows) == 76 &&
               sizeof(PACKET) <= ACCU_probe_packet_BYTES, "BSC1 sampler and packet layout");
ACCU_SCRATCH_BEFORE(cache_pressure_code, cache_pressure_live);

extern const uint32_t accu_vi_ri_cutoff_image[], accu_vi_ri_cutoff_end[];
extern const uint32_t accu_vi_ri_cutoff_read[], accu_vi_ri_cutoff_ops[];
typedef void sampler(struct trace *, int32_t, uintptr_t, unsigned);

static bool quiet(void)
{
    const volatile uint32_t *const sp = (void *)0xa4040010u;
    const volatile uint32_t *const dpc = (void *)0xa4100000u;
    const volatile uint32_t *const ai = (void *)0xa4500000u;
    const volatile uint32_t *const pi = (void *)0xa4600010u;
    const volatile uint32_t *const si = (void *)0xa4800018u;
    return (*sp & 0xd) == 1 && dpc[1] == dpc[2] && !(dpc[3] & 0x757) &&
           !ai[1] && !(ai[3] & 0xc0000000u) && !((*pi | *si) & 3);
}

static void restore(void)
{
    *mask = MI_MASK_CLEAR;
    ack_vi();
    accu_probe_restore_video();
    uint32_t command = 0;
    for (unsigned i = 0; i < 6; ++i)
        command |= (PACKET.mask_saved & (1u << i) ? 2u : 1u) << (2 * i);
    *mask = command;
    sync_bus();
    PACKET.mask_restored = *mask;
    PACKET.ri_final = *ri;
}

struct band { int32_t lo, hi; };
struct cutoff { struct band stamps[ENDPOINTS]; };

static unsigned mode(const struct row *r)
{
    if (r->arm != REFRESH_BANK)
        return r->arm;
    if (!((r->trace.ri_before ^ r->trace.ri_after) & BANK))
        return HELD;
    return r->trace.ri_after & BANK ? CUT_RISE : CUT_FALL;
}

static bool after_cut(const struct row *r)
{
    switch (r->arm) {
    case CAUSE:
        return r->trace.value & IP2;
    case CURRENT:
        return r->trace.value == r->line;
    default:
        return (r->trace.value ^ r->trace.ri_before) & BANK;
    }
}

static void tighten(struct band *b, int32_t lo, int32_t hi)
{
    if (lo > b->lo)
        b->lo = lo;
    if (hi < b->hi)
        b->hi = hi;
}

static void extend(struct band *b, int32_t lo, int32_t hi)
{
    if (lo < b->lo)
        b->lo = lo;
    if (hi > b->hi)
        b->hi = hi;
}

/* Fit the phase of one line from the preceding and following VI brackets.
   The period is in 1/256 Count, represented here relative to FIELD_COUNT.
   Each shot then constrains one side of its arm's cutoff on that clock. */
static bool fit_fraction(const struct row *rows, unsigned count, int32_t fraction, struct cutoff cut[CUTS],
                         int32_t *gap)
{
    const uint32_t origin = rows[0].trace.anchor.old.lo;
    struct band anchor = {INT32_MIN, INT32_MAX};
    for (unsigned k = 0; k < CUTS; ++k)
        for (unsigned j = 0; j < ENDPOINTS; ++j)
            cut[k].stamps[j] = (struct band){INT32_MIN, INT32_MAX};
    for (unsigned i = 0; i < count; ++i) {
        const struct row *const r = &rows[i];
        const struct trace *const t = &r->trace;
        const int32_t field = r->field;
        const uint32_t base = origin + field * FIELD_COUNT;
        const int32_t phase = (2 * field * fraction + GRID / 2) >> 8;
        const int32_t before_lo = 2 * (int32_t)(t->anchor.old.lo - base) - phase;
        const int32_t before_hi = 2 * (int32_t)(t->anchor.new.hi - base) - phase;
        const int32_t after_lo = 2 * (int32_t)(t->follow.old.lo - base) - phase - 4 * BSC_LINE_PERIOD;
        const int32_t after_hi = 2 * (int32_t)(t->follow.new.hi - base) - phase - 4 * BSC_LINE_PERIOD;
        tighten(&anchor, before_lo - FIT_MARGIN, before_hi + FIT_MARGIN);
        tighten(&anchor, after_lo - 2 * FIT_MARGIN, after_hi + 2 * FIT_MARGIN);
        if (anchor.lo > anchor.hi)
            return false;

        const unsigned k = mode(r);
        if (k == HELD)
            continue;
        const int32_t half = (int32_t)(t->phase[1] - t->phase[0]) - 1;
        const int32_t open = 2 * (int32_t)(t->phase[2] - base) + half - phase;
        const int32_t close = 2 * (int32_t)(t->close - base) - phase;
        const bool next = after_cut(r);
        tighten(&cut[k].stamps[OPEN], next ? INT32_MIN : open - FIT_MARGIN, next ? open + FIT_MARGIN : INT32_MAX);
        tighten(&cut[k].stamps[CLOSE], next ? INT32_MIN : close - FIT_MARGIN, next ? close + FIT_MARGIN : INT32_MAX);
    }
    *gap = 0;
    for (unsigned k = 0; k < CUTS; ++k)
        for (unsigned j = 0; j < ENDPOINTS; ++j) {
            const struct band b = cut[k].stamps[j];
            if (b.lo == INT32_MIN || b.hi == INT32_MAX)
                return false;
            if (b.lo - b.hi > *gap)
                *gap = b.lo - b.hi;
        }
    return true;
}

static bool score_cutoffs(struct accu_result *result, const struct row *rows, unsigned count)
{
    const struct trace *const first = &rows[0].trace, *const last = &rows[count - 1].trace;
    const unsigned fields = count - 1;
    const uint32_t nominal = fields * FIELD_COUNT;
    const int32_t lo = (int32_t)(last->anchor.old.lo - first->anchor.new.hi - nominal) - 2;
    const int32_t hi = (int32_t)(last->anchor.new.hi - first->anchor.old.lo - nominal) + 2;
    const int32_t start = lo * GRID / (int32_t)fields - 1;
    const int32_t end = hi * GRID / (int32_t)fields + 1;
    struct cutoff separation[CUTS];
    for (unsigned k = 0; k < CUTS; ++k)
        for (unsigned j = 0; j < ENDPOINTS; ++j)
            separation[k].stamps[j] = (struct band){INT32_MAX, INT32_MIN};
    int32_t mismatch = INT32_MAX;
    for (int32_t fraction = start; fraction <= end; ++fraction) {
        struct cutoff cut[CUTS];
        int32_t gap;
        if (!fit_fraction(rows, count, fraction, cut, &gap))
            continue;
        if (gap < mismatch)
            mismatch = gap;
        if (gap)
            continue;
        const struct band cause_open = cut[CUT_CAUSE].stamps[OPEN];
        for (unsigned k = CUT_CURRENT; k < CUTS; ++k)
            for (unsigned j = 0; j < ENDPOINTS; ++j)
                extend(&separation[k].stamps[j], cut[k].stamps[j].lo - cause_open.hi,
                       cut[k].stamps[j].hi - cause_open.lo);
    }
    if (mismatch) {
        if (mismatch == INT32_MAX)
            return false;
        accu_timing_check(result, mismatch, 0, 0);
        return true;
    }

    /* Original-console cutoffs in CPU clocks relative to the Cause open.
       The signed aperture keeps the configured and empty BANK regimes distinct. */
    const struct cutoff current = separation[CUT_CURRENT];
    (void)accu_timing_overlaps(current.stamps[OPEN].lo, current.stamps[OPEN].hi, -24, -3);
    (void)accu_timing_overlaps(current.stamps[CLOSE].lo, current.stamps[CLOSE].hi, 1, 25);
    for (unsigned k = CUT_RISE; k <= CUT_FALL; ++k) {
        const struct cutoff bank = separation[k];
        if (rows[0].window) {
            (void)accu_timing_overlaps(bank.stamps[OPEN].lo, bank.stamps[OPEN].hi, -24, 8);
            accu_timing_check(result, bank.stamps[OPEN].hi, -24, 16);
            (void)accu_timing_overlaps(bank.stamps[CLOSE].lo, bank.stamps[CLOSE].hi, 0, 34);
        } else {
            (void)accu_timing_overlaps(bank.stamps[OPEN].lo, bank.stamps[OPEN].hi, 17, 60);
            accu_timing_check(result, bank.stamps[OPEN].lo, 8, 60);
            (void)accu_timing_overlaps(bank.stamps[CLOSE].lo, bank.stamps[CLOSE].hi, 40, 90);
        }
    }
    return true;
}

static void score(struct accu_result *result, struct packet *p)
{
    for (unsigned i = 0; i < p->count; ++i) {
        const struct row *const r = &p->rows[i];
        const struct trace *const t = &r->trace;
        const int32_t duration = 2 * (t->close - t->phase[2]);
        accu_timing_check(result, duration, r->arm == CAUSE ? 4 : 24, r->arm == CAUSE ? 4 : 30);

        if (mode(r) == HELD)
            continue;
        /* A last-clear bounds the cutoff below and a first-set bounds it
           above. The flanks cover both sides. The compact middle opens
           after Cause but before the configured-window BANK cutoff. */
        const bool next = after_cut(r);
        if (r->offset == -FLANK || r->offset == FLANK)
            accu_timing_check(result, r->offset, next ? -64 : -FLANK, next ? FLANK : 64);
        if (!p->parameter && r->offset == MIDDLE) {
            const bool late_bank = r->arm == REFRESH_BANK && !r->window;
            accu_timing_check(result, r->offset, next ? (late_bank ? 16 : -64) : -64,
                              next ? 64 : (late_bank ? 64 : 8));
        }
    }
    if (p->parameter) {
        for (unsigned i = 0; i < p->count; i += SHOTS * ARMS) {
            if (!score_cutoffs(result, &p->rows[i], SHOTS * ARMS))
                p->flags |= BAD_FIT;
        }
        if (p->flags)
            accu_exact(result, p->flags, 0);
    }
}

static void finish(struct accu_result *result)
{
    struct packet *const p = &PACKET;
    if (p->mask_saved != p->mask_restored || ((p->ri_initial ^ p->ri_final) & ~BANK))
        p->flags |= BAD_RESTORE;
    if (result->kind != ACCU_FAULT) {
        if (p->count != p->expected)
            p->flags |= BAD_SETUP;
        accu_exact(result, p->flags, 0);
        if (!p->flags)
            score(result, p);
    }
    accu_probe_capture(ID, p, offsetof(struct packet, rows) + p->count * sizeof(struct row));
}

static bool edge_ok(const struct event *e, unsigned line)
{
    return e->old.word == line - 2 && e->new.word == line &&
           e->new.hi - e->old.lo < 80;
}

static uint32_t inspect(const struct row *r)
{
    const struct trace *const t = &r->trace;
    if (!t->complete || !edge_ok(&t->anchor, r->line - 2) || !edge_ok(&t->follow, r->line + 2) ||
        t->vi_before != r->line - 2 || t->vi_after != r->line)
        return BAD_BEAM;
    const uint32_t center = t->anchor.old.lo + (t->anchor.new.hi - t->anchor.old.lo) / 2 + BSC_LINE_PERIOD;
    const uint32_t half = t->phase[1] - t->phase[0] - 1;
    uint32_t flags = 0;
    if (t->phase[2] - t->phase[0] != 4 || t->phase[2] != t->gate || half > 1 ||
        2u * (t->gate - center) + half != (uint32_t)r->offset || t->close - t->gate > 64)
        flags |= BAD_ISSUE;
    if (r->mi_before || (r->cause_before & IP2) || r->mi_after != MI_VI ||
        !(r->cause_after & IP2) || r->ack || (r->ack_cause & IP2))
        flags |= BAD_IRQ;

    const uint32_t fixed_ri = PACKET.ri_initial & ~BANK;
    if ((t->ri_before & ~BANK) != fixed_ri || (t->ri_after & ~BANK) != fixed_ri ||
        (r->arm == REFRESH_BANK && t->value != t->ri_before && t->value != t->ri_after))
        flags |= BAD_BANK;
    if (r->arm == CURRENT && t->value != t->vi_before && t->value != t->vi_after)
        flags |= BAD_BEAM;
    return flags;
}

static void visit(struct row *r, sampler *sample)
{
    vi[3] = r->line;
    ack_vi();
    r->mi_before = *pending;
    r->cause_before = cause();
    static const uintptr_t ports[] = {0, 0xa4400010u, 0xa4700010u};

    LIVE.complete = 0;
    sample(&LIVE, r->offset, ports[r->arm], r->line);
    r->trace = LIVE;

    r->mi_after = *pending;
    r->cause_after = cause();
    ack_vi();
    r->ack = *pending;
    r->ack_cause = cause();
    r->flags = inspect(r);
}

static unsigned select_arm(unsigned slot, bool reverse)
{
    unsigned arm = slot % ARMS;
    return reverse ? ARMS - 1 - arm : arm;
}

static int32_t sweep_offset(unsigned slot, bool reverse)
{
    const unsigned step = reverse ? SHOTS - 1 - slot / ARMS : slot / ARMS;
    if (!step)
        return -FLANK;
    if (step == SHOTS - 1)
        return FLANK;
    return (int32_t)step - 1 - HALF_SWEEP;
}

static int32_t compact_offset(unsigned slot, bool empty)
{
    static const int32_t offsets[] = {MIDDLE, -FLANK, FLANK};
    return offsets[slot && empty ? COMPACT_SHOTS - slot : slot];
}

static void run(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    struct packet *const p = &PACKET;
    const unsigned parameter = accu_test_argument();
    const bool compact = parameter == 0;
    void *const code = ACCU_SCRATCH(cache_pressure_code);
    const size_t bytes = (uintptr_t)accu_vi_ri_cutoff_end - (uintptr_t)accu_vi_ri_cutoff_image;
    const uintptr_t pc = (uintptr_t)code + ((uintptr_t)accu_vi_ri_cutoff_read - (uintptr_t)accu_vi_ri_cutoff_image);
    memset(p, 0, offsetof(struct packet, rows));
    p->magic = MAGIC;
    p->version = 1;
    p->stride = sizeof(struct row);
    p->expected = compact ? SHORT_ROWS : ROWS;
    p->parameter = parameter;
    p->mask_saved = *mask;
    p->ri_initial = *ri;
    p->code = (uintptr_t)code;
    p->pc = pc;
    if (!quiet() || !(p->ri_initial & REFRESH) || bytes > ACCU_cache_pressure_code_BYTES) {
        accu_exact(result, BAD_SETUP, 0);
        return;
    }
    /* VR4300 manual §6.4.18: Cause.IP records pending requests even
       with Status.IE and the exception-delivery mask cleared. */
    C0_WRITE_STATUS(C0_STATUS() & ~IRQ_MASK);
    p->status_live = C0_STATUS();
    accu_probe_save_video();
    accu_on_cleanup(restore);
    accu_after_cleanup(finish);
    *mask = MI_MASK_CLEAR;
    const uint32_t start = TICKS_READ();
    if (!video() || (p->status_live & IRQ_MASK)) {
        p->flags |= BAD_SETUP;
        return;
    }
    *mask = 0x80;
    ack_vi();
    if (*mask != MI_VI || *pending) {
        p->flags |= BAD_SETUP;
        return;
    }
    accu_install_code(code, accu_vi_ri_cutoff_image, bytes);
    sampler *const sample = code;

    unsigned opcode = 1;
    for (unsigned pass = 0; pass < (compact ? 1 : PASSES); ++pass) {
        const bool reverse = (pass != 0) ^ (parameter == 2);
        for (unsigned group = 0; group < WINDOWS; ++group) {
            const unsigned window = group ^ reverse;
            if (!rephase(window ? EMPTY : CONFIGURED, &p->resume[pass][window]) || p->resume[pass][window]) {
                p->flags |= BAD_SETUP;
                goto done;
            }
            uint32_t last_origin = 0;
            const unsigned visits = compact ? SHORT_ROWS / WINDOWS : SHOTS * ARMS;
            for (unsigned i = 0; i < visits; ++i) {
                const unsigned arm = select_arm(compact ? i / COMPACT_SHOTS : i, reverse ^ (compact && window));
                const unsigned slot = compact ? i % COMPACT_SHOTS : 0;
                const unsigned line = LINE + slot * COMPACT_LINE_STEP;
                const int32_t offset = compact ? compact_offset(slot, window) : sweep_offset(i, reverse);
                struct row *const r = &p->rows[p->count++];
                *r = (struct row){.pass = pass, .window = window, .field = compact ? i / COMPACT_SHOTS : i,
                                  .arm = arm, .line = line, .offset = offset};

                if (opcode != (arm != CAUSE)) {
                    opcode = arm != CAUSE;
                    *(volatile uint32_t *)UncachedAddr((void *)pc) = accu_vi_ri_cutoff_ops[opcode];
                    sync_bus();
                    inst_cache_hit_invalidate((void *)pc, 4);
                }
                visit(r, sample);
                const uint32_t origin = r->trace.anchor.new.hi - (line - LINE) / 2 * BSC_LINE_PERIOD;
                if (i && (uint32_t)(origin - last_origin - (slot ? 0 : FIELD_COUNT) + 128) >= 256)
                    r->flags |= BAD_BEAM;
                last_origin = origin;
                p->flags |= r->flags;
                if (!r->trace.complete)
                    goto done;
            }
        }
    }
done:
    if (!quiet())
        p->flags |= BAD_SETUP;
    p->elapsed = TICKS_READ() - start;
}

static const struct accu_parameter_range ranges[] = {
    {1, 1, 1, "Full reciprocal sweep"},
    {2, 2, 1, "Full sweep in reverse order"},
};
static const struct accu_parameters parameters = {
    .ranges = ranges, .range_count = sizeof ranges / sizeof *ranges,
};
const struct accu_test_meta accu_meta_2855 = {.parameters = &parameters};
ACCU_TEST_TABLE(accu_vi_ri_cutoff_tests) = {
    {ID, "vi.ri-bank-sample-vs-cause (CPU clocks)", run, .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI,
     .meta = &accu_meta_2855},
    {0},
};
