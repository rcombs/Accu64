#include "sp_mode_operand_layout.h"

enum {
    MOP_MAGIC = 0x4d4f5031, /* MOP1 */
    MOP_FORWARD = 6, MOP_REVERSE = 7, MOP_ISSUERS = 4,
    MOP_USER_FORWARD = 8, MOP_USER_REVERSE = 9, MOP_USER_COMPACT = 10,
    MOP_RAM_CODE = 0xa0000020 | ((ACCU_SCRATCH_BASE + ACCU_semantic_phase_code_OFFSET) & 0x1fffffffu),
    MOP_SINK = 0xa0000040 | ((ACCU_SCRATCH_BASE + ACCU_semantic_data_OFFSET) & 0x1fffffffu),
    MOP_SINK_OLD = 0x1c5025ba, MOP_SINK_NEW = 0x3157ab68,
    MOP_MAX_ROWS = 1856,
};
enum { MOP_GATE, MOP_MODE, MOP_MASK, MOP_RAM, MOP_ALU, MOP_COMMANDS };
enum { MOP_LOCAL, MOP_VERSION, MOP_PI, MOP_TARGETS };
enum { MOP_DEPENDENT, MOP_INDEPENDENT, MOP_NO_LOAD, MOP_CONSUMERS };
enum {
    MOP_USE_0 = MOP_CONSUMERS, MOP_USE_1, MOP_USE_2, MOP_USE_3, MOP_UNUSED, MOP_NO_LW,
    MOP_ADDRESS_0, MOP_ADDRESS_1, MOP_ADDRESS_2, MOP_ADDRESS_3,
};
enum { MOP_CUT_FIRST, MOP_CUT_PAIR, MOP_CUT_RESTORE };
enum { MOP_DMEM, MOP_IMEM, MOP_CACHED, MOP_UNCACHED };

struct mop_stamp {
    uint32_t open[3], release[2], close[3], first, pair, ordered, values[2], mi;
};
struct mop_plan {
    uint32_t target, sham, store_value, clear;
    struct mop_stamp stamp;
    uint32_t lower_guard, local, upper_guard, store_address, done;
    uint32_t probe_line, probe_cold, tag_before, tag_after;
};
struct mop_case { uint32_t issuer, phase, gap, command, observer, consume, cut; };
struct mop_row {
    struct mop_case q;
    uint32_t flags;
    struct edge edge;
    struct mop_stamp stamp;
    uint32_t local, ram, mask_before, mask_after, mi_before, mi_after, clocks, outer;
};
struct mop_report {
    uint32_t magic, version, profile, flags, expected, visits, origin, ri;
    uint32_t entry[MOP_ISSUERS], targets[MOP_TARGETS], words[MOP_TARGETS];
    struct mop_row rows[];
};

static volatile struct mop_plan *const mop_plan = (void *)PLAN_ADDR;
static volatile uint32_t *const mop_sink = (void *)MOP_SINK;
extern const uint32_t mop_image[], mop_tail[], mop_phase_launch[], mop_ops[];
extern const uint32_t mop_store_first[], mop_store_second[], mop_load_first[], mop_load_second[];
extern const uint32_t mop_consume_first[], mop_consume_second[], mop_cut_first[], mop_cut_second[];
extern const uint32_t mop_user_image[], mop_user_store[], mop_user_load[], mop_user_slots[];
extern const uint32_t mop_user_cut[], mop_user_ops[], mop_user_tail[];

_Static_assert(offsetof(struct mop_plan, stamp.open) == MOP_OPEN &&
               offsetof(struct mop_plan, stamp.release) == MOP_RELEASE &&
               offsetof(struct mop_plan, stamp.close) == MOP_CLOSE &&
               offsetof(struct mop_plan, local) == 0x4c && offsetof(struct mop_plan, done) == MOP_DONE &&
               offsetof(struct mop_report, rows) == 72 && sizeof(struct mop_row) == 136 &&
               PLAN_ADDR + sizeof(struct mop_plan) < DMEM_CODE - 4 &&
               MOP_TAIL == ACCU_SCRATCH_BASE + ACCU_semantic_trap_OFFSET &&
               MOP_TAIL_BYTES <= ACCU_semantic_trap_BYTES && MOP_IMAGE_BYTES + 0x24 <= ACCU_semantic_phase_code_BYTES &&
               MOP_IMAGE_BYTES <= MRG_CODE_BYTES &&
               sizeof(struct report) + sizeof(struct mop_report) + MOP_MAX_ROWS * sizeof(struct mop_row) <= ACCU_probe_packet_BYTES,
               "MOP1 fixed store, tail, and wire layout");

struct mop_block { uint8_t issuer, phase, gap, command, observer; uint16_t consume; uint8_t cut; };
#define MOP_BIT(n) (1u << (n))
enum {
    MOP_PRIMARY = MOP_BIT(MOP_DMEM) | MOP_BIT(MOP_CACHED),
    MOP_PHASE_PAIR = MOP_BIT(0) | MOP_BIT(3),
    MOP_PHASE_ALL = (1u << MRG_PHASES) - 1,
    MOP_WRITERS = (1u << MOP_COMMANDS) - 1,
    MOP_GATE_CONTROL = MOP_BIT(MOP_GATE) | MOP_BIT(MOP_ALU),
    MOP_EVERY_CONSUMER = (1u << MOP_CONSUMERS) - 1,
};
static const struct mop_block mop_full[] = {
    {MOP_PRIMARY, MOP_PHASE_ALL, 7, MOP_WRITERS, 1, MOP_EVERY_CONSUMER, MOP_BIT(MOP_CUT_RESTORE)},
    {MOP_PRIMARY, MOP_PHASE_PAIR, 7, MOP_WRITERS, 1, MOP_EVERY_CONSUMER, 3},
    {MOP_BIT(MOP_IMEM), MOP_PHASE_PAIR, 3, MOP_WRITERS, 1, MOP_EVERY_CONSUMER, 7},
    /* An enabled RDRAM register gate can disturb the RAM code's own fetches. */
    {MOP_BIT(MOP_UNCACHED), MOP_PHASE_PAIR, 3, MOP_WRITERS & ~MOP_BIT(MOP_GATE), 1, MOP_EVERY_CONSUMER, 7},
    {MOP_PRIMARY, MOP_PHASE_PAIR, 5, MOP_WRITERS, 6, MOP_EVERY_CONSUMER, MOP_BIT(MOP_CUT_RESTORE)},
};
static const struct mop_block mop_compact[] = {
    {MOP_PRIMARY, 1, 1, MOP_WRITERS, 1, 1, MOP_BIT(MOP_CUT_RESTORE)},
    {MOP_PRIMARY, 1, 6, MOP_GATE_CONTROL, 1, 1, MOP_BIT(MOP_CUT_RESTORE)},
    {MOP_PRIMARY, 1, 1, MOP_GATE_CONTROL | MOP_BIT(MOP_MODE), 1, MOP_BIT(MOP_INDEPENDENT), MOP_BIT(MOP_CUT_RESTORE)},
    {MOP_PRIMARY, 1, 1, MOP_GATE_CONTROL, 1, MOP_BIT(MOP_NO_LOAD), MOP_BIT(MOP_CUT_RESTORE)},
};
enum {
    MOP_MASK_CONTROL = MOP_BIT(MOP_MASK) | MOP_BIT(MOP_ALU),
    MOP_USER_CUTS = MOP_BIT(MOP_CUT_FIRST) | MOP_BIT(MOP_CUT_RESTORE),
    MOP_EVERY_USE = MOP_BIT(MOP_ADDRESS_0) - MOP_BIT(MOP_USE_0),
    MOP_EVERY_ADDRESS = MOP_BIT(MOP_ADDRESS_3 + 1) - MOP_BIT(MOP_ADDRESS_0),
    MOP_FIXED_ISSUERS = MOP_PRIMARY | MOP_BIT(MOP_IMEM),
};
static const struct mop_block mop_user_full[] = {
    {MOP_FIXED_ISSUERS, MOP_PHASE_ALL, 3, MOP_MASK_CONTROL, 3, MOP_EVERY_USE, MOP_USER_CUTS},
    {MOP_PRIMARY, MOP_PHASE_PAIR, 3, MOP_MASK_CONTROL, 1, MOP_EVERY_ADDRESS, MOP_USER_CUTS},
};
static const struct mop_block mop_user_compact[] = {
    {MOP_FIXED_ISSUERS, 1, 1, MOP_MASK_CONTROL, 1, MOP_EVERY_USE, MOP_USER_CUTS},
    {MOP_BIT(MOP_CACHED), MOP_BIT(1), 1, MOP_MASK_CONTROL, 1, MOP_BIT(MOP_USE_0) | MOP_BIT(MOP_UNUSED), MOP_USER_CUTS},
    {MOP_PRIMARY, 1, 2, MOP_MASK_CONTROL, 1, MOP_BIT(MOP_USE_0) | MOP_BIT(MOP_UNUSED), MOP_BIT(MOP_CUT_RESTORE)},
    {MOP_PRIMARY, 1, 3, MOP_MASK_CONTROL, 2, MOP_BIT(MOP_USE_0) | MOP_BIT(MOP_UNUSED), MOP_BIT(MOP_CUT_RESTORE)},
    {MOP_BIT(MOP_CACHED), 1, 1, MOP_MASK_CONTROL, 1, MOP_BIT(MOP_ADDRESS_0) | MOP_BIT(MOP_ADDRESS_3), MOP_USER_CUTS},
};

static unsigned mop_pick(unsigned mask, unsigned *index)
{
    const unsigned count = __builtin_popcount(mask);
    unsigned slot = *index % count;
    *index /= count;
    for (; slot; --slot)
        mask &= mask - 1;
    return __builtin_ctz(mask);
}

static struct mop_case mop_case(const struct mop_block *b, unsigned index)
{
    struct mop_case q;
    q.command = mop_pick(b->command, &index);
    q.consume = mop_pick(b->consume, &index);
    q.observer = mop_pick(b->observer, &index);
    q.cut = mop_pick(b->cut, &index);
    q.gap = mop_pick(b->gap, &index);
    q.phase = mop_pick(b->phase, &index);
    q.issuer = mop_pick(b->issuer, &index);
    return q;
}

static unsigned mop_count(const struct mop_block *b)
{
    return __builtin_popcount((unsigned)b->issuer) * __builtin_popcount((unsigned)b->phase) *
           __builtin_popcount((unsigned)b->gap) * __builtin_popcount((unsigned)b->command) *
           __builtin_popcount((unsigned)b->observer) * __builtin_popcount((unsigned)b->consume) *
           __builtin_popcount((unsigned)b->cut);
}

static void mop_select_pair(uint32_t *image, struct mop_case q, unsigned gap)
{
    memcpy(image, mop_image, MOP_IMAGE_BYTES);
    if (q.command != MOP_ALU) {
        image[mop_store_first - mop_image + 6 - gap] = mop_ops[0];
        image[mop_store_second - mop_image + 6 - gap] = mop_ops[0];
    }
    if (q.consume != MOP_NO_LOAD) {
        image[mop_load_first - mop_image] = mop_ops[1];
        image[mop_load_second - mop_image] = mop_ops[1];
    }
    if (q.consume == MOP_INDEPENDENT) {
        image[mop_consume_first - mop_image + 1] = *mop_consume_first;
        image[mop_consume_first - mop_image] = 0;
        image[mop_consume_second - mop_image + 1] = *mop_consume_second;
        image[mop_consume_second - mop_image] = 0;
    }
    if (q.cut == MOP_CUT_FIRST)
        image[mop_cut_first - mop_image] = mop_ops[2];
    if (q.cut == MOP_CUT_PAIR)
        image[mop_cut_second - mop_image] = mop_ops[2];
}

static void mop_select_user(uint32_t *image, struct mop_case q, unsigned gap)
{
    memcpy(image, mop_user_image, MOP_IMAGE_BYTES);
    if (q.command == MOP_MASK)
        image[mop_user_store - mop_user_image + 6 - gap] = mop_ops[0];
    if (q.consume != MOP_NO_LW)
        image[mop_user_load - mop_user_image] = mop_ops[1];
    if (q.consume <= MOP_USE_3)
        image[mop_user_slots - mop_user_image + q.consume - MOP_USE_0] = mop_user_ops[0];
    else if (q.consume >= MOP_ADDRESS_0)
        image[mop_user_slots - mop_user_image + q.consume - MOP_ADDRESS_0] = mop_user_ops[1];
    if (q.cut == MOP_CUT_FIRST)
        image[mop_user_cut - mop_user_image] = mop_ops[2];
}

static void mop_put_image(const uint32_t *image, unsigned issuer, uintptr_t entry)
{
    volatile uint32_t *const code = UncachedAddr((void *)entry);
    if (issuer == MOP_DMEM || issuer == MOP_IMEM)
        for (unsigned i = 0; i < MOP_IMAGE_BYTES / 4; ++i)
            code[i] = image[i];
    else
        accu_install_code(CachedAddr((void *)entry), image, MOP_IMAGE_BYTES);
    *(volatile uint32_t *)((entry - 4) | 0x20000000u) = WORD_GUARD;
    code[MOP_IMAGE_BYTES / 4] = WORD_GUARD;
}

static unsigned mop_check(const struct mop_report *p, struct mop_row *r, uint32_t active_mi)
{
    const struct mop_stamp *const s = &r->stamp;
    const unsigned release_half = s->release[1] - s->release[0] - 1;
    const unsigned close_half = s->close[1] - s->close[0] - 1;
    const uint32_t end_age = s->close[0] - s->release[0];
    const uint32_t open_age = s->open[2] - s->release[0];
    const uint32_t first_age = s->first - s->release[0];
    unsigned flags = 0;
    if (!(r->edge.bank & REFRESH_BANK) || ((r->edge.bank ^ p->ri) & ~REFRESH_BANK) ||
        r->edge.hi - r->edge.lo > 64 || s->release[0] - r->edge.hi - MOP_BANK_RELEASE > 64 ||
        release_half > 1 || (2 * ((s->release[0] - p->origin) % 3) + release_half) % 6 != r->q.phase ||
        close_half > 1 || s->close[2] - s->close[0] != 3 || !end_age || end_age > r->outer || r->outer > 32000)
        flags |= BAD_SETUP;
    if (!(s->open[0] - s->release[0] < s->open[1] - s->release[0] &&
          s->open[1] - s->release[0] < open_age && open_age < first_age && first_age < end_age))
        flags |= BAD_SETUP;
    const bool single = r->q.consume >= MOP_USE_0;
    if (single && r->q.cut == MOP_CUT_RESTORE) {
        const uint32_t ordered_age = s->ordered - s->release[0];
        if (!(first_age < ordered_age && ordered_age < end_age))
            flags |= BAD_SETUP;
    } else if (!single && r->q.cut != MOP_CUT_FIRST) {
        const uint32_t pair_age = s->pair - s->release[0];
        const uint32_t ordered_age = s->ordered - s->release[0];
        if (!(first_age < pair_age && pair_age < end_age) ||
            (r->q.cut == MOP_CUT_RESTORE && !(pair_age < ordered_age && ordered_age < end_age)))
            flags |= BAD_SETUP;
    }
    r->clocks = 2 * end_age + close_half - release_half;
    if (r->mask_before != r->mask_after || r->mi_before != active_mi || r->mi_after != active_mi ||
        (r->q.cut == MOP_CUT_RESTORE && s->mi != active_mi))
        flags |= BAD_GATE;
    const bool address = r->q.consume >= MOP_ADDRESS_0;
    const bool used = single ? r->q.consume <= MOP_USE_3 || address : r->q.cut != MOP_CUT_FIRST;
    const uint32_t local = address ? (uintptr_t)&mop_plan->upper_guard : LOCAL_WORD;
    const bool sham = r->q.consume == MOP_NO_LOAD || r->q.consume == MOP_NO_LW;
    const uint32_t expected = sham || address ? local : p->words[r->q.observer];
    if (r->local != local || r->ram != (r->q.command == MOP_RAM ? MOP_SINK_NEW : MOP_SINK_OLD) ||
        s->values[0] != expected || (used && s->values[1] != (address ? WORD_GUARD : expected)))
        flags |= BAD_DATA;
    return flags;
}

static void mop_visit_on(const struct mop_report *p, struct mop_row *r, uint32_t active_mi,
                         const uint32_t *image, uintptr_t landing, unsigned lead)
{
    static const uintptr_t stores[] = {0xa4300000u, 0xa4300000u, 0xa430000cu, MOP_SINK, 0xa4300000u};
    const uintptr_t entry = p->entry[r->q.issuer];
    mop_put_image(image, r->q.issuer, entry);
    mop_sink[-1] = mop_sink[1] = WORD_GUARD;
    mop_sink[0] = MOP_SINK_OLD;
    mop_plan->target = p->targets[r->q.observer];
    mop_plan->sham = LOCAL_WORD;
    mop_plan->store_value = r->q.command == MOP_GATE ? active_mi | SET_UPPER :
                            r->q.command == MOP_MODE ? active_mi : r->q.command == MOP_RAM ? MOP_SINK_NEW : 0;
    mop_plan->clear = active_mi | CLR_UPPER;
    mop_plan->store_address = stores[r->q.command];
    mop_plan->local = r->q.consume >= MOP_ADDRESS_0 ? (uintptr_t)&mop_plan->upper_guard : LOCAL_WORD;
    mop_plan->lower_guard = mop_plan->upper_guard = WORD_GUARD;
    mop_plan->done = 0;
    *(volatile struct mrg_edge *)edge = (struct mrg_edge){.bank.lead = lead, .entry = entry,
                                                         .origin = p->origin, .phase = r->q.phase};
    r->mi_before = mi[0];
    r->mask_before = mi[3];
    typedef void (*mop_launch)(volatile struct mop_plan *, unsigned, uintptr_t, volatile struct edge *);
    const uint32_t start = TICKS_READ();
    ((mop_launch)MIX_GATE_LAUNCH)(mop_plan, 1, landing, edge);
    r->outer = TICKS_READ() - start;
    r->edge = *edge;
    r->mi_after = mi[0];
    r->mask_after = mi[3];
    r->local = mop_plan->local;
    r->ram = mop_sink[0];
    /* Keep the SP ledger on explicit word transfers. */
    volatile const uint32_t *const src = (const volatile void *)&mop_plan->stamp;
    volatile uint32_t *const dst = (volatile void *)&r->stamp;
    for (unsigned i = 0; i < sizeof r->stamp / 4; ++i)
        dst[i] = src[i];

    volatile const uint32_t *const code = UncachedAddr((void *)entry);
    if (mop_plan->done != MOP_DONE_VALUE || code[-1] != WORD_GUARD ||
        code[MOP_IMAGE_BYTES / 4] != WORD_GUARD || mop_plan->lower_guard != WORD_GUARD ||
        mop_plan->upper_guard != WORD_GUARD || mop_sink[-1] != WORD_GUARD || mop_sink[1] != WORD_GUARD)
        r->flags |= BAD_GUARD;
    for (unsigned i = 0; i < MOP_IMAGE_BYTES / 4; ++i)
        if (code[i] != image[i])
            r->flags |= BAD_GUARD;
    r->flags |= mop_check(p, r, active_mi);
}

static void mop_visit_image(const struct mop_report *p, struct mop_row *r, uint32_t active_mi,
                            const uint32_t *image)
{
    mop_visit_on(p, r, active_mi, image, MRG_PHASE_CODE, 384);
}

static void mop_visit(const struct mop_report *p, struct mop_row *r, uint32_t active_mi)
{
    static const unsigned spacing[] = {0, 1, 6};
    uint32_t image[MOP_IMAGE_BYTES / 4];
    const struct mop_case q = r->q;
    if (q.consume >= MOP_USE_0)
        mop_select_user(image, q, spacing[q.gap]);
    else
        mop_select_pair(image, q, spacing[q.gap]);
    mop_visit_image(p, r, active_mi, image);
}

static void mop_sweep_issuers(struct mop_report *p, unsigned profile, uint32_t active_mi, unsigned issuers)
{
    const bool reverse = profile == MOP_REVERSE || profile == MOP_USER_REVERSE;
    const bool single = profile >= MOP_USER_FORWARD;
    const bool full = profile && profile != MOP_USER_COMPACT;
    const struct mop_block *blocks;
    unsigned count;
    if (single) {
        blocks = full ? mop_user_full : mop_user_compact;
        count = full ? sizeof mop_user_full / sizeof *blocks : sizeof mop_user_compact / sizeof *blocks;
    } else {
        blocks = full ? mop_full : mop_compact;
        count = full ? sizeof mop_full / sizeof *blocks : sizeof mop_compact / sizeof *blocks;
    }
    *p = (struct mop_report){
        .magic = MOP_MAGIC, .version = single ? 2 : 1, .profile = profile, .ri = ri[4],
        .entry = {DMEM_CODE, IMEM_CODE, MRG_CACHED_CODE, MOP_RAM_CODE},
        .targets = {(uintptr_t)&mop_plan->local, 0xa4300004u, (uintptr_t)pi},
        .words = {LOCAL_WORD, mi[1], *pi},
    };
    for (unsigned i = 0; i < count; ++i) {
        struct mop_block b = blocks[i];
        b.issuer &= issuers;
        p->expected += mop_count(&b);
    }
    uint32_t origin;
    if (p->expected > MOP_MAX_ROWS || !accu_rdp_entry_phase(&origin)) {
        p->flags = BAD_SETUP;
        return;
    }
    p->origin = origin;
    accu_install_code((void *)MRG_PHASE_CODE, mop_phase_launch, MRG_PHASE_CODE_BYTES);
    accu_install_code((void *)MOP_TAIL, single ? mop_user_tail : mop_tail, MOP_TAIL_BYTES);
    for (unsigned i = 0; i < count; ++i) {
        struct mop_block b = blocks[reverse ? count - 1 - i : i];
        b.issuer &= issuers;
        const unsigned cells = mop_count(&b);
        for (unsigned j = 0; j < cells; ++j) {
            const struct mop_case q = mop_case(&b, reverse ? cells - 1 - j : j);
            struct mop_row *const r = &p->rows[p->visits++];
            *r = (struct mop_row){.q = q};
            mop_visit(p, r, active_mi);
            p->flags |= r->flags;
            if (r->flags)
                return;
        }
    }
    if (p->visits != p->expected)
        p->flags |= BAD_SETUP;
}

static void mop_sweep(struct mop_report *p, unsigned profile, uint32_t active_mi)
{
    mop_sweep_issuers(p, profile, active_mi, (1u << MOP_ISSUERS) - 1);
}

static bool mop_same_group(struct mop_case a, struct mop_case b)
{
    return a.issuer == b.issuer && a.phase == b.phase && a.gap == b.gap &&
           a.observer == b.observer && a.consume == b.consume && a.cut == b.cut;
}

static bool mop_matched_opening(const struct mop_row *r, const struct mop_row *control)
{
    const struct mop_stamp *const a = &r->stamp, *const b = &control->stamp;
    for (unsigned i = 0; i < 3; ++i)
        if (a->open[i] - a->release[0] != b->open[i] - b->release[0])
            return false;
    return a->release[0] - r->edge.hi <= b->release[0] - control->edge.lo &&
           b->release[0] - control->edge.hi <= a->release[0] - r->edge.lo;
}

/* All MI commands have the same excess over their ALU slot control.
   A gap before the LW drains it. A successor between LW and use can
   cover it for SP-local and PI operands. MI_VERSION has a distinct
   overlap with that successor. Cached close timing resolves the two
   remaining release residues of the adjacent local pair. */
static int mop_mi_excess(struct mop_case q)
{
    if (q.gap || q.consume == MOP_NO_LOAD || q.issuer == MOP_UNCACHED)
        return 0;
    const bool dependent = q.consume == MOP_DEPENDENT;
    if (q.issuer != MOP_CACHED) {
        if (q.observer == MOP_VERSION)
            return dependent ? 0 : 6;
        return dependent ? 3 * (q.cut == MOP_CUT_FIRST ? 1 : 2) : 0;
    }
    if (q.cut == MOP_CUT_FIRST)
        return 1;
    if (q.cut == MOP_CUT_PAIR)
        return dependent ? 3 : 1;
    if (q.observer == MOP_VERSION)
        return 3;
    return dependent ? 3 - (q.phase % 3 != 0) : 0;
}

static int mop_user_excess(struct mop_case q)
{
    /* These are signed MASK-minus-ALU observations at the fixed PCs.
       Each issuer and cut has its own reference with the same slots. */
    if (q.gap || q.consume == MOP_NO_LW)
        return 0;
    const bool immediate = q.consume == MOP_USE_0;
    if (q.issuer != MOP_CACHED) {
        if (q.observer == MOP_VERSION)
            return immediate ? 0 : 3;
        return immediate || q.consume == MOP_ADDRESS_0 ? 3 : 0;
    }
    if (q.phase % 3 != 0)
        return 0;
    const bool ordered = q.cut == MOP_CUT_RESTORE;
    if (q.observer == MOP_VERSION)
        return 2 + (ordered && immediate);
    if (q.consume >= MOP_ADDRESS_0) {
        static const uint8_t prefix[] = {0, 0, 1, 2};
        return prefix[q.consume - MOP_ADDRESS_0] - (ordered && q.consume == MOP_ADDRESS_3);
    }
    return !(ordered && immediate);
}

static void mop_score(struct mop_report *p)
{
    for (unsigned i = 0; i < p->visits;) {
        struct mop_row *arms[MOP_COMMANDS] = {0};
        const struct mop_case q = p->rows[i].q;
        do {
            struct mop_row *const r = &p->rows[i++];
            arms[r->q.command] = r;
        } while (i < p->visits && mop_same_group(q, p->rows[i].q));

        const struct mop_row *const control = arms[MOP_ALU];
        if (!control) {
            p->flags |= BAD_SETUP;
            return;
        }
        const int expected = p->version == 1 ? mop_mi_excess(q) : mop_user_excess(q);
        for (unsigned cmd = MOP_GATE; cmd <= MOP_MASK; ++cmd) {
            struct mop_row *const r = arms[cmd];
            if (!r)
                continue;
            if (!mop_matched_opening(r, control))
                r->flags |= BAD_SETUP;
            else if (!accu_timing_in_range((int32_t)r->clocks - (int32_t)control->clocks, expected, expected))
                r->flags |= BAD_TIMING;
            p->flags |= r->flags;
        }
    }
}

static size_t mop_bytes(const struct mop_report *p)
{
    return sizeof *p + p->visits * sizeof p->rows[0];
}
