#include "probe_capture.h"
#include "probe_devices.h"
#include "rdp/rdp_vi.h"
#include "rdp/rdp_test.h"
#include "rdram_fixtures.h"
#include "scratch_code.h"
#include "test_policy.h"
#include "vi_compare_sample_layout.h"

#include <rdk.h>

enum {
    ID = 1584, SHORT_ID = 1585, MAGIC = 0x56435331, /* VCS1 */
    NTSC_H = 3093, NTSC_V = 525, VI_CONTROL = 0x13016, EMPTY = 0x03ff0000,
    INTERRUPT_MASK = 0xff01, MI_VI = 8, IP2 = 0x400, MI_CLEAR_MASK = 0x555,
    POLL_AGE = 2880, SHOT_AGE = 2944, SHOT_STEP = 2, FIELD_BASE = 783526,
    POLL_FIELDS = 32, SHOT_FIELDS = 33, PASSES = 2,
};
enum { CAUSE, CURRENT, MI, SHOT, MODES };
enum { BAD_SETUP = 1, BAD_ANCHOR = 2, BAD_SAMPLE = 4, BAD_IRQ = 8, BAD_RESTORE = 16, BAD_FIT = 32 };
enum { FULL_ARMS = 3 * POLL_FIELDS + SHOT_FIELDS, ROWS = PASSES * FULL_ARMS, SHORT_ROWS = 8 };

struct read { uint32_t lo, value, hi; };
struct edge { struct read last, first; };
struct live {
    struct edge anchor;
    uint32_t gate;
    struct edge sample;
    uint32_t polls, positive, complete;
    uint32_t mask, expected, single;
};
struct row {
    uint32_t pass, arm, slot, age, flags, fields;
    uint32_t before_mi, before_cause, after_mi, after_cause, after_vi, ack, ack_cause;
    struct live time;
};
struct packet {
    uint32_t magic, version, stride, expected, completed, flags, elapsed;
    uint32_t code, pc, anchor, compare, horizontal, vertical, leap, control;
    uint32_t mask_saved, mask_live, mask_restored, status_live, initial_mi, final_mi;
    struct row rows[ROWS];
};

#define LIVE (*(struct live *)ACCU_SCRATCH(cache_pressure_live))
#define PACKET (*(struct packet *)ACCU_SCRATCH(probe_packet))

_Static_assert(sizeof LIVE <= ACCU_cache_pressure_live_BYTES && VCS_BYTES <= ACCU_cache_pressure_code_BYTES &&
               sizeof PACKET + 64 <= ACCU_probe_packet_BYTES &&
               offsetof(struct live, anchor) == VCS_ANCHOR_EDGE && offsetof(struct live, gate) == VCS_GATE &&
               offsetof(struct live, sample) == VCS_LAST && offsetof(struct live, sample.first) == VCS_FIRST &&
               offsetof(struct live, polls) == VCS_POLLS && offsetof(struct live, positive) == VCS_POSITIVE &&
               offsetof(struct live, complete) == VCS_COMPLETE && offsetof(struct live, mask) == VCS_MASK &&
               offsetof(struct live, expected) == VCS_EXPECT && offsetof(struct live, single) == VCS_SINGLE &&
               sizeof(struct row) == 128 && offsetof(struct packet, rows) == 84,
               "VCS1 sampler and raw packet layout");
ACCU_SCRATCH_BEFORE(cache_pressure_code, cache_pressure_live);

/* These assembly labels are in the overlay, outside the small-data area. */
extern const uint32_t accu_vi_compare_sample_image[], accu_vi_compare_sample_opcodes[];
static volatile uint32_t *const vi = (void *)0xa4400000u;
static volatile uint32_t *const mask = (void *)0xa430000cu;
static volatile const uint32_t *const pending = (void *)0xa4300008u;

static uint32_t cause(void)
{
    uint32_t value;
    __asm__ volatile("mfc0 %0,$13" : "=r"(value) :: "memory");
    return value;
}

static bool quiet(void)
{
    const volatile uint32_t *const sp = (void *)0xa4040010u;
    const volatile uint32_t *const dpc = (void *)0xa4100000u;
    const volatile uint32_t *const ai = (void *)0xa4500000u;
    const volatile uint32_t *const pi = (void *)0xa4600010u;
    const volatile uint32_t *const si = (void *)0xa4800018u;
    /* A drained DPC can retain the PIPE_BUSY bit. */
    return (*sp & 0xd) == 1 && dpc[1] == dpc[2] && !(dpc[3] & 0x757) &&
           !ai[1] && !(ai[3] & 0xc0000000u) && !((*pi | *si) & 3);
}

static void ack_vi(void)
{
    /* VI_CURRENT writes acknowledge the line interrupt (RCP register reference). */
    vi[4] = 0;
    __asm__ volatile("sync" ::: "memory");
}

static bool video(void)
{
    static const uint32_t setup[] = {
        0, 0, 320, 1023, 0, 0x03e52239, NTSC_V, NTSC_H,
        (NTSC_H << 16) | NTSC_H, 0, EMPTY, 0x000e0204, 512, 1024,
    };
    accu_vi_stop_scanout();
    for (unsigned i = 1; i < sizeof setup / sizeof *setup; ++i)
        if (i != 4)
            vi[i] = setup[i];

    if (!accu_vi_start_scanout(VI_CONTROL, 0, EMPTY))
        return false;
    vi[3] = VCS_COMPARE;
    ack_vi();
    return vi[0] == VI_CONTROL && vi[3] == VCS_COMPARE && vi[6] == NTSC_V &&
           vi[7] == NTSC_H && vi[8] == setup[8] && vi[9] == 0 && vi[10] == EMPTY;
}

static void restore(void)
{
    *mask = MI_CLEAR_MASK;
    ack_vi();
    accu_probe_restore_video();
    uint32_t command = 0;
    for (unsigned i = 0; i < 6; ++i)
        command |= (PACKET.mask_saved & (1u << i) ? 2u : 1u) << (2 * i);
    *mask = command;
    __asm__ volatile("sync" ::: "memory");
    PACKET.mask_restored = *mask;
    PACKET.final_mi = *pending;
}

static bool check_read(const struct read *r)
{
    return r->hi - r->lo < 64;
}

static bool check_edge(const struct edge *e)
{
    return (e->last.value & 0x3fe) == VCS_ANCHOR - 2 && (e->first.value & 0x3fe) == VCS_ANCHOR &&
           e->first.hi - e->last.lo < 128 && check_read(&e->last) && check_read(&e->first);
}

static unsigned inspect(const struct row *r)
{
    const struct live *const s = &r->time;
    unsigned flags = 0;
    if (!s->complete || !check_edge(&s->anchor) ||
        s->gate != s->anchor.last.lo + (s->anchor.first.hi - s->anchor.last.lo) / 2 + r->age)
        flags |= BAD_ANCHOR;
    if ((r->before_mi & MI_VI) || (r->before_cause & IP2) || !(r->after_mi & MI_VI) ||
        !(r->after_cause & IP2) || (r->ack & MI_VI) || (r->ack_cause & IP2) ||
        ((r->before_mi ^ r->after_mi) & ~MI_VI) ||
        ((r->after_vi & 0x3fe) != VCS_COMPARE && (r->after_vi & 0x3fe) != VCS_COMPARE + 2))
        flags |= BAD_IRQ;

    const bool positive = (s->sample.first.value & s->mask) == s->expected;
    if (!check_read(&s->sample.first) || s->positive != positive ||
        s->sample.first.lo - s->gate >= VCS_POLL_BUDGET)
        flags |= BAD_SAMPLE;
    if (r->arm == SHOT) {
        const unsigned line = s->sample.first.value & 0x3fe;
        if (s->polls != 1 || s->sample.first.lo - s->gate > 16 ||
            (line != VCS_COMPARE - 2 && line != VCS_COMPARE))
            flags |= BAD_SAMPLE;
    } else if (!positive || s->polls < 2 ||
               !check_read(&s->sample.last) || s->sample.last.lo - s->gate >= VCS_POLL_BUDGET ||
               s->sample.first.lo - s->sample.last.hi > 64 ||
               (r->arm == CURRENT && (s->sample.last.value & 0x3fe) != VCS_COMPARE - 2) ||
               (r->arm != CURRENT && (s->sample.last.value & s->mask))) {
        flags |= BAD_SAMPLE;
    }
    return flags;
}

static void visit(struct row *r, void (*sample)(struct live *, unsigned, uintptr_t))
{
    static const uint32_t addresses[] = {0, 0xa4400010u, 0xa4300008u, 0xa4400010u};
    static const uint32_t masks[] = {IP2, 0x3fe, MI_VI, 0x3fe};
    static const uint32_t expected[] = {IP2, VCS_COMPARE, MI_VI, VCS_COMPARE};
    ack_vi();
    r->before_mi = *pending;
    r->before_cause = cause();
    LIVE.complete = 0;
    LIVE.mask = masks[r->arm];
    LIVE.expected = expected[r->arm];
    LIVE.single = r->arm == SHOT;
    sample(&LIVE, r->age, addresses[r->arm]);
    r->time = LIVE;

    if (LIVE.complete)
        while ((int32_t)(TICKS_READ() - (LIVE.gate + VCS_POLL_BUDGET)) < 0) {}
    r->after_mi = *pending;
    r->after_cause = cause();
    r->after_vi = vi[4];
    ack_vi();
    r->ack = *pending;
    r->ack_cause = cause();
    r->flags = inspect(r);
}

struct window { int32_t lo, hi; };
enum { OPEN, CLOSE, ENDPOINTS };
enum { FITS = MODES * ENDPOINTS + 1, ANCHOR_FIT = FITS - 1 };

static void intersect(struct window *w, int32_t lo, int32_t hi)
{
    if (lo > w->lo)
        w->lo = lo;
    if (hi < w->hi)
        w->hi = hi;
}

static void include(struct window *w, int32_t lo, int32_t hi)
{
    if (lo < w->lo)
        w->lo = lo;
    if (hi > w->hi)
        w->hi = hi;
}

/* CURRENT describes the beam when the register was sampled. Cause describes
 * interrupt visibility at a separate instant. Test whether one transition time
 * can account for both. */
static bool fit_at(const struct packet *p, unsigned period, unsigned fraction, struct window w[FITS])
{
    for (unsigned i = 0; i < FITS; ++i)
        w[i] = (struct window){INT32_MIN, INT32_MAX};
    const uint32_t origin = p->rows[0].time.anchor.last.lo;
    for (unsigned i = 0; i < p->completed; ++i) {
        const struct row *const r = &p->rows[i];
        const struct live *const s = &r->time;
        /* Each bracket is on the same measured field clock. One Count
           covers timestamp quantization and period grid rounding. */
        const uint32_t base = origin + i * period + (i * fraction + 128) / 256;
        intersect(&w[ANCHOR_FIT], (int32_t)(s->anchor.last.lo - base) - 1,
                  (int32_t)(s->anchor.first.hi - base) + 1);
        struct window *const dst = &w[r->arm * ENDPOINTS];
        if (r->arm == SHOT) {
            const int32_t open = s->sample.first.lo - base;
            const int32_t close = s->sample.first.hi - base;
            if (s->positive) {
                intersect(&dst[OPEN], INT32_MIN, open + 1);
                intersect(&dst[CLOSE], INT32_MIN, close + 1);
            } else {
                intersect(&dst[OPEN], open - 1, INT32_MAX);
                intersect(&dst[CLOSE], close - 1, INT32_MAX);
            }
        } else {
            intersect(&dst[OPEN], (int32_t)(s->sample.last.lo - base) - 1,
                      (int32_t)(s->sample.first.lo - base) + 1);
            intersect(&dst[CLOSE], (int32_t)(s->sample.last.hi - base) - 1,
                      (int32_t)(s->sample.first.hi - base) + 1);
        }
    }

    for (unsigned i = 0; i < FITS; ++i)
        if (w[i].lo == INT32_MIN || w[i].hi == INT32_MAX || w[i].lo > w[i].hi)
            return false;
    return true;
}

static void score(struct accu_result *result, const struct packet *p)
{
    static const struct window duration[MODES] = {{2, 2}, {12, 15}, {7, 7}, {12, 15}};
    for (unsigned i = 0; i < p->completed; ++i) {
        const struct row *const r = &p->rows[i];
        const struct read *const first = &r->time.sample.first;
        const struct window d = duration[r->arm];
        (void)accu_timing_in_range(first->hi - first->lo, d.lo, d.hi);
    }

    struct window offsets[MODES * ENDPOINTS];
    for (unsigned i = 0; i < MODES * ENDPOINTS; ++i)
        offsets[i] = (struct window){INT32_MAX, INT32_MIN};
    /* Use the early line anchors to bracket the period independently
       of the compare. Only observations within an arm constrain its
       cutoff. All arms use the same feasible period. */
    const unsigned fields = p->completed - 1;
    const struct edge *const first = &p->rows[0].time.anchor;
    const struct edge *const last = &p->rows[fields].time.anchor;
    const uint32_t early = last->last.lo - first->first.hi;
    const uint32_t late = last->first.hi - first->last.lo;
    const unsigned period = early / fields;
    const unsigned first_fraction = (early % fields) * 256 / fields;
    const unsigned last_fraction = ((late - period * fields) * 256 + fields - 1) / fields;
    unsigned compatible = 0;

    for (unsigned phase = first_fraction; phase <= last_fraction; ++phase) {
        struct window w[FITS];
        if (!fit_at(p, period, phase, w))
            continue;
        ++compatible;
        const struct window cause_open = w[CAUSE * ENDPOINTS + OPEN];
        for (unsigned i = 0; i < MODES * ENDPOINTS; ++i)
            include(&offsets[i], w[i].lo - cause_open.hi, w[i].hi - cause_open.lo);
    }

    if (!compatible) {
        accu_exact(result, BAD_FIT, 0);
        return;
    }
    const struct window current_open = offsets[CURRENT * ENDPOINTS + OPEN];
    const struct window current_close = offsets[CURRENT * ENDPOINTS + CLOSE];
    const struct window mi_open = offsets[MI * ENDPOINTS + OPEN];
    (void)accu_timing_overlaps(current_open.lo, current_open.hi, -10, -3);
    (void)accu_timing_overlaps(current_close.lo, current_close.hi, 3, 10);
    (void)accu_timing_overlaps(mi_open.lo, mi_open.hi, -8, -3);

    if (p->version == 1) {
        const struct window shot_open = offsets[SHOT * ENDPOINTS + OPEN];
        (void)accu_timing_overlaps(shot_open.lo, shot_open.hi, -8, -2);
    }
}

static void finish(struct accu_result *result)
{
    struct packet *const p = &PACKET;
    if (p->mask_restored != p->mask_saved)
        p->flags |= BAD_RESTORE;
    if (result->kind != ACCU_FAULT) {
        accu_exact(result, p->completed, p->expected);
        accu_exact(result, p->flags, 0);
        if (!p->flags && p->completed == p->expected)
            score(result, p);
    }

    accu_probe_capture(p->version == 2 ? SHORT_ID : ID, p,
                       offsetof(struct packet, rows) + p->completed * sizeof(struct row));
}

static void run_scope(struct accu_result *result, bool compact)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    struct packet *const p = &PACKET;
    void *const code = ACCU_SCRATCH(cache_pressure_code);
    memset(p, 0, offsetof(struct packet, rows));
    p->magic = MAGIC;
    p->version = compact ? 2 : 1;
    p->stride = sizeof(struct row);
    p->expected = compact ? SHORT_ROWS : ROWS;
    p->code = (uintptr_t)code;
    p->pc = p->code + VCS_BODY;
    p->anchor = VCS_ANCHOR;
    p->compare = VCS_COMPARE;
    p->horizontal = NTSC_H;
    p->vertical = NTSC_V;
    p->leap = (NTSC_H << 16) | NTSC_H;
    p->control = VI_CONTROL;

    const uint32_t start = TICKS_READ();
    if (!quiet()) {
        accu_exact(result, BAD_SETUP, 0);
        return;
    }
    p->mask_saved = *mask;
    p->initial_mi = *pending;
    /* VR4300 manual §6.4.18: mask delivery while retaining Cause.IP. */
    C0_WRITE_STATUS(C0_STATUS() & ~INTERRUPT_MASK);
    p->status_live = C0_STATUS();
    accu_probe_save_video();
    accu_on_cleanup(restore);
    accu_after_cleanup(finish);
    *mask = MI_CLEAR_MASK;
    if (!video()) {
        p->flags |= BAD_SETUP;
        return;
    }
    *mask = 0x80;
    ack_vi();
    p->mask_live = *mask;

    if (p->mask_live != MI_VI || (p->status_live & INTERRUPT_MASK)) {
        p->flags |= BAD_SETUP;
        return;
    }
    accu_install_code(code, accu_vi_compare_sample_image, VCS_BYTES);
    void (*const sample)(struct live *, unsigned, uintptr_t) = code;
    unsigned old_arm = MODES;
    const unsigned fields = compact ? SHORT_ROWS / MODES : POLL_FIELDS;
    const unsigned passes = compact ? 1 : PASSES;

    const unsigned shots = compact ? fields : SHOT_FIELDS;
    uint32_t last_anchor = 0;
    for (unsigned pass = 0; pass < passes; ++pass)
        for (unsigned group = 0; group < MODES; ++group) {
            const unsigned arm = pass ? MODES - 1 - group : group;
            const unsigned visits = arm == SHOT ? shots : fields;
            if (arm != old_arm) {
                *(volatile uint32_t *)UncachedAddr((void *)(uintptr_t)p->pc) =
                    accu_vi_compare_sample_opcodes[arm != CAUSE];
                __asm__ volatile("sync" ::: "memory");
                inst_cache_hit_invalidate((void *)(uintptr_t)p->pc, 4);
                old_arm = arm;
            }
            for (unsigned i = 0; i < visits; ++i) {
                const unsigned slot = pass ? visits - 1 - i : i;
                struct row *const r = &p->rows[p->completed];
                *r = (struct row){.pass = pass, .arm = arm, .slot = slot,
                    .age = arm == SHOT ? SHOT_AGE + (compact ? slot * (SHOT_FIELDS - 1) : slot) * SHOT_STEP :
                           POLL_AGE + (slot * 5 % POLL_FIELDS)};
                visit(r, sample);
                if (p->completed) {
                    /* Progressive VLP1 field length with regular 525/3093. */
                    const uint32_t delta = r->time.anchor.first.hi - last_anchor;
                    r->fields = (delta + FIELD_BASE / 2) / FIELD_BASE;
                    if (r->fields != 1)
                        r->flags |= BAD_ANCHOR;
                }
                last_anchor = r->time.anchor.first.hi;
                ++p->completed;
                p->flags |= r->flags;
                if (!r->time.complete)
                    goto done;
            }
        }
done:
    if (!quiet())
        p->flags |= BAD_SETUP;
    p->elapsed = TICKS_READ() - start;
}

#include "vi_register_cadence.inc"
#include "vi_control_pair.inc"
#include "contention/mi_mask_context.inc"
#include "contention/mi_mask_ip2.inc"
#include "vi_posted_train.inc"
#include "vi_sparse_drain.inc"
#include "vi_drain_release.inc"
#include "contention/rcp_mixed_posting.inc"
#include "vi_posted_ifetch.inc"
#include "icache/posted_store_widths.inc"
#include "pi/cart_issuer_posting.inc"
#include "pi/cart_fetch_turnaround.inc"
#include "pi/cart_fetch_cursor.inc"
#include "vi_stopped_interrupt.inc"

static void run(struct accu_result *result)
{
    unsigned profile = accu_test_argument();
    if (profile)
        vrc_run(result, ID, profile == VRC_TRAIN, false);
    else
        run_scope(result, false);
}

static void compact(struct accu_result *result) { run_scope(result, true); }

ACCU_TEST_TABLE(accu_vi_compare_sample_tests) = {
    ACCU_ON_DEMAND(ID, "vi.current-sample-vs-cause", run, .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI,
                   .meta = &accu_meta_1584),
    {SHORT_ID, "vi.compare-sample-edge (Count)", compact, .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI},
    {VRC_EDGE_ID, "vi.register-load-use (Count)", vrc_edge_compact, .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI},
    ACCU_EXPANSION_TEST(VRC_TRAIN_ID, "vi.register-poll-stalls (Count)", vrc_train_compact,
                        .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI),
    {VCP_ID, "vi.control-pair-return (CPU clocks)", vcp_test,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_2454},
    {MIM_ID, "mi.mask-context-read (CPU clocks)", mim_test,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_2458},
    {MID_ID, "mi.mask-to-ip2-dma-phase (CPU clocks)", mid_test,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_2676},
    {VWT_ID, "vi.posted-write-train (Count)", vwt_test,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_2462},
    {VSD_ID, "vi.sparse-admission-drain (CPU clocks)", vsd_test,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_2521},
    {MPT_ID, "rcp.mixed-register-posting (CPU clocks)", mixed_posting,
     .flags = ACCU_TEST_QUIET, .meta = &accu_meta_2468},
    {VIF_ID, "vi.posted-before-icache-refill (CPU clocks)", vi_posted_ifetch,
     .flags = ACCU_TEST_QUIET, .meta = &accu_meta_2469},
    {PSW_ID, "cpu.posted-store-widths (CPU clocks)", posted_store_widths,
     .flags = ACCU_TEST_QUIET, .meta = &accu_meta_2470},
    {VIR_ID, "vi.posted-before-redirected-refill (CPU clocks)", vi_posted_redirect,
     .flags = ACCU_TEST_QUIET},
    {VSI_ID, "vi.stopped-interrupt", vsi_test,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_2845},
    {0},
};

ACCU_TEST_TABLE(accu_cart_issuer_tests) = {
    {CPW_ID, "cpu.cart-issuer-posted-words (Count)", cart_issuer_posting,
     .flags = ACCU_TEST_QUIET, .meta = &accu_meta_2471},
    {FST_ID, "cpu.cart-fetch-store-turnaround (Count)", fst_test,
     .flags = ACCU_TEST_QUIET, .meta = &accu_meta_2511},
    {FSP_ID, "cpu.cart-ram-store-position (Count)", fsp_test,
     .flags = ACCU_TEST_QUIET, .meta = &accu_meta_2514},
    {PFC_ID, "pi.cart-opcode-fetch-cursor (bytes)", pfc_test,
     .flags = ACCU_TEST_QUIET, .meta = &accu_meta_2515},
    {0},
};
