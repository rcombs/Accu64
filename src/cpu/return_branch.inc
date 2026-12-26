#include "cpu/count_phase.h"
#include "return_branch_layout.h"

enum {
    RBB_FORWARD = 3, RBB_REVERSE = 4, RBB_OTHER_FORWARD = 5, RBB_OTHER_REVERSE = 6,
};
enum { RBB_RI_PORT, RBB_MI, RBB_VI, RBB_DRAM, RBB_PI, RBB_SI, RBB_SP, RBB_DPC, RBB_PORTS };
enum { RBB_SRL, RBB_INDEPENDENT_SRL, RBB_NOP_SRL, RBB_SYNC_SRL, RBB_BRANCH };
enum {
    RBB_TAKEN = 1, RBB_BNE = 2, RBB_RIGHT = 4, RBB_NEXT = 8,
    RBB_SPACER = 16, RBB_INDEPENDENT = 32, RBB_DISCARD = 48, RBB_MODE = 48,
    RBB_FORMS = RBB_BRANCH + 64, RBB_CORE_PORTS = 4,
    RBB_FULL_ROWS = RBB_FORMS * RBB_CORE_PORTS * PHASES,
};
enum { RBB_LW_OP, RBB_DISCARD_OP, RBB_SRL_OP, RBB_INDEPENDENT_OP, RBB_SYNC_OP };
static const uintptr_t rbb_ports[RBB_PORTS] = {
    [RBB_RI_PORT] = 0xa4700010u, [RBB_MI] = 0xa4300004u, [RBB_VI] = 0xa4400000u,
    [RBB_DRAM] = RBI_DRAM, [RBB_PI] = 0xa4600010u, [RBB_SI] = 0xa4800018u,
    [RBB_SP] = 0xa4040010u, [RBB_DPC] = 0xa410000cu,
};
static const uint8_t rbb_compact[] = {
    RBB_SRL,
    RBB_BRANCH + (RBB_BNE | RBB_TAKEN),
    RBB_BRANCH + (RBB_BNE | RBB_TAKEN | RBB_INDEPENDENT),
    RBB_BRANCH + (RBB_BNE | RBB_TAKEN | RBB_DISCARD),
};
static const uint8_t rbb_compact_ri[] = {
    RBB_INDEPENDENT_SRL, RBB_NOP_SRL, RBB_SYNC_SRL,
    RBB_BRANCH + (RBB_BNE | RBB_TAKEN | RBB_SPACER),
    RBB_BRANCH + (RBB_RIGHT | RBB_NEXT),
};
enum {
    RBB_COMPACT_CORE = sizeof rbb_compact * RBB_CORE_PORTS,
    RBB_COMPACT_ROWS = (RBB_COMPACT_CORE + sizeof rbb_compact_ri) * PHASES,
};

struct rbb_live {
    uint32_t port, origin, expected, compare, stale, open[3], close[3], value, consumed, prime, path, tags[4];
};
struct rbb_row {
    uint32_t port, arm, phase, flags, clocks, ri_before, ri_after, after, edge_lo, edge_hi, window, target;
    struct rbb_live live;
};

extern const uint32_t rbb_image[], rbb_load[], rbb_return[], rbb_wrong[], rbb_ops[], rbb_taps[];
typedef void rbb_worker(struct rbb_live *, void *, uintptr_t, unsigned);

_Static_assert(RBB_CODE_BYTES <= RBI_CODE_BYTES && RBB_LOAD_OFF % 32 == 0 &&
               sizeof(struct rbb_live) == RBB_LIVE_BYTES && sizeof(struct rbb_row) == 124 &&
               offsetof(struct rbb_live, open) == RBB_OPEN && offsetof(struct rbb_live, close) == RBB_CLOSE &&
               offsetof(struct rbb_live, value) == RBB_VALUE && offsetof(struct rbb_live, tags) == RBB_TAGS &&
               RBB_FULL_ROWS * sizeof(struct rbb_row) <= sizeof(PACKET->row) &&
               COMPACT_ROWS * sizeof(struct row) + RBB_COMPACT_ROWS * sizeof(struct rbb_row) <= sizeof(PACKET->row),
               "Register branch sampler and combined packet layout");

static struct rbb_row *rbb_rows(struct packet *p)
{
    return (void *)(p->row + p->count);
}

static bool rbb_equal(unsigned bits)
{
    return ((bits & RBB_BNE) == 0) == ((bits & RBB_TAKEN) != 0);
}

static uint32_t rbb_branch(unsigned op, unsigned rs, unsigned rt, int displacement)
{
    return op << 26 | rs << 21 | rt << 16 | (uint16_t)displacement;
}

static unsigned rbb_target(unsigned bits)
{
    return bits & RBB_NEXT ? 8 : 6;
}

static void rbb_install(unsigned arm, bool zero)
{
    uint32_t image[RBB_CODE_BYTES / 4];
    memcpy(image, rbb_image, sizeof image);
    uint32_t *const start = image + (rbb_load - rbb_image);
    const unsigned bits = arm < RBB_BRANCH ? 0 : arm - RBB_BRANCH;
    const unsigned mode = bits & RBB_MODE;
    unsigned close;
    start[0] = rbb_ops[mode == RBB_DISCARD ? RBB_DISCARD_OP : RBB_LW_OP];
    if (arm < RBB_BRANCH) {
        start[1] = rbb_ops[arm == RBB_INDEPENDENT_SRL ? RBB_INDEPENDENT_OP : RBB_SRL_OP];
        if (arm == RBB_SYNC_SRL)
            start[2] = rbb_ops[RBB_SYNC_OP];
        close = arm < RBB_NOP_SRL ? 2 : 3;
    } else {
        const unsigned branch = mode == RBB_SPACER ? 2 : 1;
        const unsigned target = rbb_target(bits);
        const unsigned source = mode == RBB_DISCARD ? 0 :
                                mode == RBB_INDEPENDENT ? RBB_INDEPENDENT_GPR : RBB_LOADED_GPR;
        const unsigned compare = zero ? 0 : RBB_COMPARE_GPR;
        const unsigned rs = bits & RBB_RIGHT ? compare : source;
        const unsigned rt = bits & RBB_RIGHT ? source : compare;
        start[branch] = rbb_branch(bits & RBB_BNE ? 5 : 4, rs, rt, target - branch - 1);
        /* A wrong fall-through cannot produce a valid close. For an
           untaken branch the alternate landing skips the first tap. */
        if (bits & RBB_TAKEN)
            start[branch + 2] = rbb_branch(4, 0, 0, rbb_wrong - rbb_load - branch - 3);
        close = bits & RBB_TAKEN ? target : branch + 2;
    }
    memcpy(start + close, rbb_taps, 7 * sizeof image[0]);
    start[close + 7] = rbb_branch(4, 0, 0, rbb_return - rbb_load - close - 8);
    accu_install_code(ENTRY, image, sizeof image);
}

static void rbb_check(struct packet *p, struct rbb_row *r, const struct rbb_live *w)
{
    const bool branch = r->arm >= RBB_BRANCH;
    const bool discard = branch && ((r->arm - RBB_BRANCH) & RBB_MODE) == RBB_DISCARD;
    const uint32_t loaded = discard ? w->stale : w->expected;
    const uint32_t consumed = branch ? 0 : w->expected >> 16;
    if (w->path != 1 || w->value != loaded || w->consumed != consumed ||
        w->prime != PRIMER || r->after != w->expected)
        r->flags |= BAD_VALUE;
    for (unsigned i = 0; i < 2; ++i) {
        const uintptr_t pc = (uintptr_t)ENTRY + RBB_LOAD_OFF + i * 32;
        if (!tag_is(w->tags[i], pc, 0x80) || w->tags[i] != w->tags[i + 2])
            r->flags |= BAD_TAG;
    }
    if (r->ri_before & ENABLE || r->ri_before != r->ri_after ||
        (r->ri_before ^ p->ri_initial) & ~(ENABLE | BANK) ||
        r->window > TICKS_FROM_US(100) || r->edge_hi - r->edge_lo >= 160)
        r->flags |= BAD_WINDOW;

    const uint32_t half = w->open[1] - w->open[0] - 1;
    const uint32_t stamp[] = {w->open[0], w->open[1], w->open[2], w->close[0], w->close[1], w->close[2]};
    const unsigned phase = 2 * ((w->open[2] - p->origin) % 3) + half;
    if (!accu_count_phase_cycles(stamp, &r->clocks) || phase != r->phase || r->clocks > 96)
        r->flags |= BAD_PHASE;
    p->flags |= r->flags;
}

static bool rbb_measure(struct accu_result *result, struct packet *p, struct rbb_row *r, unsigned *installed)
{
    struct rbb_live *const w = &r->live;
    w->port = rbb_ports[r->port];
    w->origin = p->origin;
    const bool branch = r->arm >= RBB_BRANCH;
    const unsigned bits = branch ? r->arm - RBB_BRANCH : 0;
    const bool discard = branch && (bits & RBB_MODE) == RBB_DISCARD;
    const bool expected_zero = discard || !refresh_read(w->port);
    const bool zero = expected_zero == rbb_equal(bits);
    const unsigned image = 2 * r->arm + (branch && zero);
    if (*installed != image) {
        rbb_install(r->arm, zero);
        *installed = image;
    }
    r->target = branch ? (uintptr_t)ENTRY + RBB_LOAD_OFF + 4 * rbb_target(bits) : 0;

    struct accu_refresh_edge edge;
    if (!accu_refresh_window(result, false, &edge))
        return false;
    const uint32_t start = TICKS_READ();
    r->ri_before = refresh_read(rbb_ports[RBB_RI_PORT]);
    w->expected = refresh_read(w->port);
    const uint32_t tested = discard ? 0 : w->expected;
    const bool equal = rbb_equal(bits);
    w->compare = zero ? 0 : equal ? tested : tested ^ 1;
    w->stale = !branch || discard ? w->expected ^ 0xffff0000u : equal ? tested ^ 1 : w->compare;
    struct rbb_live *const live = (void *)LIVE;
    *live = *w;
    /* The gate and three-tap opening together select the phase of
       the last tap. The eight clocks across the taps preserve its half. */
    ((rbb_worker *)ENTRY)(live, ENTRY, RBI_PRIMER, r->phase);
    r->after = refresh_read(w->port);
    r->ri_after = refresh_read(rbb_ports[RBB_RI_PORT]);
    r->window = TICKS_READ() - start;
    if (!accu_refresh_resume(result))
        return false;
    r->edge_lo = edge.lower;
    r->edge_hi = edge.upper;
    *w = *live;
    if (branch && ((tested == w->compare) != equal))
        r->flags |= BAD_VALUE;
    rbb_check(p, r, w);
    return true;
}

static void rbb_run(struct accu_result *result, struct packet *p)
{
    const unsigned parameter = p->parameter;
    const bool reverse = parameter == RBB_REVERSE || parameter == RBB_OTHER_REVERSE;
    const bool compact = !parameter;
    const unsigned forms = compact ? sizeof rbb_compact : RBB_FORMS;
    const unsigned count = compact ? RBB_COMPACT_ROWS : RBB_FULL_ROWS;
    struct rbb_row *const rows = rbb_rows(p);
    unsigned installed = UINT32_MAX;
    for (unsigned i = 0; i < count && !p->flags; ++i) {
        unsigned cell = reverse ? count - 1 - i : i;
        struct rbb_row *const r = &rows[p->branch_count++];
        *r = (struct rbb_row){.phase = cell % PHASES};
        cell /= PHASES;
        if (compact && cell >= RBB_COMPACT_CORE) {
            r->port = RBB_RI_PORT;
            r->arm = rbb_compact_ri[cell - RBB_COMPACT_CORE];
        } else {
            r->port = cell / forms + (parameter >= RBB_OTHER_FORWARD ? RBB_CORE_PORTS : 0);
            r->arm = compact ? rbb_compact[cell % forms] : cell % forms;
        }
        if (!rbb_measure(result, p, r, &installed))
            p->flags |= BAD_SETUP;
    }
}

static void rbb_score(struct accu_result *result, const struct rbb_row *r)
{
    /* Indexed by the third Count tap, one clock before the LW. The
       six-clock gate repeats the three RCP residues across both halves. */
    static const uint8_t srl[][3] = {
        [RBB_RI_PORT] = {26, 25, 25}, [RBB_MI] = {15, 14, 15}, [RBB_VI] = {26, 25, 25},
        [RBB_DRAM] = {36, 35, 36}, [RBB_PI] = {26, 25, 25}, [RBB_SI] = {26, 25, 25},
        [RBB_SP] = {26, 25, 25}, [RBB_DPC] = {26, 25, 25},
    };
    static const int8_t srl_delta[] = {0, -1, 1, 1};
    const unsigned arm = r->arm;
    const int delta = arm < RBB_BRANCH ? srl_delta[arm] : ((arm - RBB_BRANCH) & RBB_MODE) < RBB_INDEPENDENT;
    const unsigned clocks = srl[r->port][r->phase % 3] + delta;
    accu_timing_check(result, r->clocks, clocks, clocks);
}
