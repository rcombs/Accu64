#include "probe_capture.h"
#include "probe_devices.h"
#include "rdram_fixtures.h"
#include "refresh.h"
#include "refresh_hw.h"
#include "ri_refresh_gate_layout.h"
#include "scratch_code.h"
#include "test_policy.h"

enum {
    ID = 2532, MAGIC = 0x52464731, /* RFG1 */
    RI_REFRESH = 0xa4700010u, VI_CONTROL = 0xa4400000u,
    VI_H_SYNC = 0xa440001cu, VI_LEAP = 0xa4400020u,
    H_SYNC = 1023, LEAP = 0x03ff03ff,
    /* 1024 VI clocks at 48.681812 MHz and Count at 46.875 MHz. */
    PERIOD = 986, PHASE_SLOP = 32, SAMPLE_SLACK = 32, STORE_SLACK = 56,
    PRE_EDGES = 3, POST_EDGES = 4, TOTAL_EDGES = PRE_EDGES + POST_EDGES,
    BAD_SETUP = 1, BAD_TRACE = 2, BAD_STATE = 4, BAD_PARITY = 8, BAD_PHASE = 16,
};

struct sample { uint32_t lo, hi, word; };
struct gate { uint32_t lo, hi, before, after; };
struct residual { int32_t lo, hi; };
struct visit {
    uint32_t mode, bank, origin, first, open_at, close_at;
    struct gate open, close;
    uint32_t used_bytes, stage;
    struct sample trace[RFG_SAMPLES];
    uint32_t anchor_lo, nominal, seen, errors;
    struct residual phase[TOTAL_EDGES];
};
struct packet {
    uint32_t magic, version, profile, used, errors, elapsed;
    uint32_t initial, final, h_sync, leap, control, busy_start, busy_end;
    uint32_t saved_h_sync, saved_leap;
    struct visit visits[];
};

struct cuts { uint16_t open, close; bool crossing; };
static const struct cuts cuts[] = {
    {246, 492, false}, {246, 738, false}, {738, 1232, true},
};
enum { MODES = 3, CUTS = sizeof cuts / sizeof *cuts, CASES = 2 * MODES * CUTS };

#define CODE ACCU_SCRATCH(grant_release_code)
#define CAPTURE ((struct packet *)UncachedAddr(ACCU_SCRATCH(probe_packet)))
extern const uint32_t rfg_sampler[RFG_CODE_BYTES / 4];

_Static_assert(offsetof(struct visit, open) == RFG_OPEN_STAMP &&
               offsetof(struct visit, close) == RFG_CLOSE_STAMP &&
               offsetof(struct visit, used_bytes) == RFG_USED &&
               offsetof(struct visit, stage) == RFG_STAGE &&
               offsetof(struct visit, trace) == RFG_TRACE &&
               sizeof(struct sample) == RFG_SAMPLE_BYTES &&
               sizeof(struct visit) == 808 && offsetof(struct packet, visits) == 60,
               "RFG1 capture layout");
_Static_assert(RFG_CODE_BYTES <= ACCU_grant_release_code_BYTES &&
               sizeof(struct packet) + 2 * CASES * sizeof(struct visit) <= ACCU_probe_packet_BYTES,
               "RFG1 scratch capacity");

static bool safe_gate(const volatile struct gate *g, uint32_t target)
{
    return g->lo - target <= STORE_SLACK && g->hi - g->lo <= STORE_SLACK &&
           g->hi != g->lo;
}

static void grade(volatile struct visit *v, uint32_t initial, bool crossing)
{
    if (v->stage != 2 || v->used_bytes != sizeof(v->trace)) {
        v->errors = BAD_TRACE;
        return;
    }
    const bool gated = v->mode == RFG_GATE;
    const bool missing = gated && crossing;
    const uint32_t fields = initial & ~(uint32_t)(RFG_ENABLE | RFG_BANK);
    const uint32_t on = fields | RFG_ENABLE | v->bank;
    const uint32_t at_close = on ^ (crossing && !gated ? RFG_BANK : 0);
    if (!safe_gate(&v->open, v->open_at) || !safe_gate(&v->close, v->close_at) ||
        v->close.hi - v->open.lo > RFG_MAX_HOLD)
        v->errors |= BAD_TRACE;

    const uint32_t expected[] = {on, gated ? on ^ RFG_ENABLE : on,
                                gated ? on ^ RFG_ENABLE : at_close, at_close};
    const uint32_t words[] = {v->open.before, v->open.after, v->close.before, v->close.after};
    for (unsigned i = 0; i < sizeof words / sizeof *words; ++i) {
        if ((words[i] ^ expected[i]) & ~(uint32_t)RFG_BANK)
            v->errors |= BAD_STATE;
        if ((words[i] ^ expected[i]) & RFG_BANK)
            v->errors |= BAD_PARITY;
    }

    const uint32_t start = v->nominal - (PRE_EDGES - 1) * PERIOD;
    unsigned seen = 0;
    struct sample previous = {0};
    for (unsigned i = 0; i < RFG_SAMPLES; ++i) {
        const struct sample s = v->trace[i];
        const bool held = gated && s.lo >= v->open.hi && s.hi <= v->close.lo;
        if (s.lo - (v->first + i * RFG_SAMPLE_STEP) > SAMPLE_SLACK ||
            !s.hi || s.hi - s.lo > SAMPLE_SLACK || (i && s.lo < previous.hi))
            v->errors |= BAD_TRACE;
        if ((s.word & ~(uint32_t)RFG_BANK) != (fields | (held ? 0 : RFG_ENABLE)))
            v->errors |= BAD_STATE;
        if (held && (s.word & RFG_BANK) != v->bank)
            v->errors |= BAD_PARITY;
        if (i && ((s.word ^ previous.word) & RFG_BANK)) {
            /* Use the two enclosing reads and associate the bracket with
             * the closest projected line. Keep its signed residual. */
            const uint32_t midpoint = previous.lo + (s.hi - previous.lo) / 2;
            const unsigned line = (midpoint + PERIOD / 2 - start) / PERIOD;
            if (line >= TOTAL_EDGES || (seen & (1u << line))) {
                v->errors |= BAD_PHASE;
            } else {
                const uint32_t projected = start + line * PERIOD;
                v->phase[line].lo = (int32_t)(previous.lo - projected);
                v->phase[line].hi = (int32_t)(s.hi - projected);
                seen |= 1u << line;
            }
        }
        previous = s;
    }
    v->seen = seen;
    const unsigned required = ((1u << TOTAL_EDGES) - 1) ^ (missing ? 1u << PRE_EDGES : 0);
    if (seen != required) {
        v->errors |= BAD_PHASE;
        return;
    }

    /* All enabled observations must fit the same phase, allowing drift
     * between the VI clock and Count and the RI readback aperture. This
     * uses relative intervals, with no absolute Count phase requirement. */
    int32_t lo = INT32_MIN, hi = INT32_MAX;
    for (unsigned line = 0; line < TOTAL_EDGES; ++line) {
        if (!(seen & (1u << line)))
            continue;
        const struct residual p = v->phase[line];
        if (p.lo > lo)
            lo = p.lo;
        if (p.hi < hi)
            hi = p.hi;
    }
    if (lo > (int64_t)hi + PHASE_SLOP)
        v->errors |= BAD_PHASE;
}

static bool measure(volatile struct packet *p, unsigned index, bool reverse,
                    struct accu_result *result)
{
    const unsigned polarity = index / (CUTS * MODES);
    const struct cuts cut = cuts[index / MODES % CUTS];
    volatile struct visit *const v = &p->visits[p->used++];
    v->mode = index % MODES;
    v->bank = polarity ? RFG_BANK : 0;
    /* The guard witnessed a rising edge. An even number of lines keeps
     * that polarity, and an odd number selects the falling control. */
    v->nominal = (polarity ? 4 : 5) * PERIOD;
    v->first = v->nominal - (PRE_EDGES - 1) * PERIOD - 61 + (reverse ? 16 : 0);
    v->open_at = v->nominal + cut.open;
    v->close_at = v->nominal + cut.close;

    /* Use the shared window even though it leaves refresh enabled here.
     * It owns the 512-edge sweeps, the pause budget and the fault recovery.
     * Only the warmed image may make the two measured stores. */
    struct accu_refresh_edge anchor;
    if (!accu_refresh_rising_window(result, true, &anchor))
        return false;
    v->origin = anchor.upper;
    v->anchor_lo = anchor.lower;
    ((void (*)(volatile struct visit *, void *))CODE)(v, CODE);
    if (!accu_refresh_resume(result))
        return false;
    grade(v, p->initial, cut.crossing);
    p->errors |= v->errors;
    return true;
}

static void ri_refresh_gate(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }

    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    const uint32_t start = refresh_count();
    volatile struct packet *const p = CAPTURE;
    const unsigned profile = accu_test_argument();
    accu_probe_clear_buffers((void *)ACCU_SCRATCH(probe_packet),
                             sizeof(*p) + (profile ? 2 : 1) * CASES * sizeof(struct visit));
    p->magic = MAGIC;
    p->version = 1;
    p->profile = profile;
    p->initial = refresh_read(RI_REFRESH);
    p->busy_start = accu_refresh_devices_busy();
    p->control = refresh_read(VI_CONTROL);
    p->saved_h_sync = refresh_read(VI_H_SYNC);
    p->saved_leap = refresh_read(VI_LEAP);

    /* The runner has already stopped VI. Only the guard changes H_SYNC
     * and LEAP in setup and cleanup. Each visit holds the VI state fixed. */
    if (p->control || p->busy_start || !(p->initial & RFG_ENABLE) || !accu_refresh_begin(result)) {
        p->errors |= BAD_SETUP;
        goto done;
    }
    p->h_sync = refresh_read(VI_H_SYNC);
    p->leap = refresh_read(VI_LEAP);
    if (p->h_sync != H_SYNC || p->leap != LEAP) {
        p->errors |= BAD_SETUP;
        goto done;
    }
    accu_install_code(CODE, rfg_sampler, RFG_CODE_BYTES);
    for (unsigned order = 0; order <= profile; ++order) {
        for (unsigned i = 0; i < CASES; ++i) {
            if (!measure(p, order ? CASES - 1 - i : i, order, result)) {
                p->errors |= BAD_SETUP;
                goto done;
            }
        }
    }

done:
    accu_refresh_cleanup(result);
    p->final = refresh_read(RI_REFRESH);
    p->busy_end = accu_refresh_devices_busy();
    if ((p->final ^ p->initial) & ~(uint32_t)RFG_BANK || p->busy_end ||
        refresh_read(VI_CONTROL) != p->control || refresh_read(VI_H_SYNC) != p->saved_h_sync ||
        refresh_read(VI_LEAP) != p->saved_leap || result->kind == ACCU_DIFFERENT)
        p->errors |= BAD_SETUP;
    p->elapsed = refresh_count() - start;
    accu_probe_capture(ID, (const void *)p, sizeof(*p) + p->used * sizeof(struct visit));
    accu_exact(result, p->errors, 0);
}

static const struct accu_parameter_range ranges[] = {{1, 1, 1, "Reciprocal order and shifted RI read slots"}};
static const struct accu_parameters parameters = {.ranges = ranges, .range_count = 1};
const struct accu_test_meta accu_meta_2532 = {.parameters = &parameters};

ACCU_TEST_TABLE(accu_ri_refresh_gate_tests) = {
    {ID, "ri.bank-phase-across-refresh-enable", ri_refresh_gate,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_2532},
    {0},
};
