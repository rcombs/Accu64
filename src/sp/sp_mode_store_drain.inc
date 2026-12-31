enum {
    MWD_MAGIC = 0x4d574431, /* MWD1 */
    MWD_FORWARD = 14, MWD_REVERSE, MWD_COMPACT,
    MWD_EXTRA = 9, MWD_CODE = MRG_CACHED_CODE - 4 * MWD_EXTRA,
    MWD_RUNWAY = 8 + MWD_EXTRA,
};

struct mwd_arm { uint8_t writes, gap, command, split; };
struct mwd_row { struct mst_row sample; uint32_t split; };
struct mwd_report {
    uint32_t magic, version, profile, flags, expected, visits, origin, ri;
    uint32_t entry, load_pc, open_pc, tail, target[2], value[2];
    struct mwd_row rows[];
};

#define MWD_GAPS(n, cmd, hole) \
    {n, 3, cmd, hole}, {n, 4, cmd, hole}, {n, 5, cmd, hole}, {n, 6, cmd, hole}, \
    {n, 7, cmd, hole}, {n, 8, cmd, hole}, {n, 9, cmd, hole}, {n, 10, cmd, hole}
static const struct mwd_arm mwd_arms[] = {
    {0, 0, MOP_ALU, 0},
    {2, 1, MOP_MASK, 0}, {2, 2, MOP_MASK, 0}, {2, 3, MOP_MASK, 0},
    MWD_GAPS(3, MOP_MASK, 0), MWD_GAPS(4, MOP_MASK, 0), MWD_GAPS(5, MOP_MASK, 0),
    MWD_GAPS(4, MOP_MASK, 1),
    MWD_GAPS(3, MOP_MODE, 0), MWD_GAPS(4, MOP_MODE, 0), MWD_GAPS(5, MOP_MODE, 0),
};
#undef MWD_GAPS
enum {
    MWD_ARMS = sizeof mwd_arms / sizeof *mwd_arms,
    MWD_ROWS = MRG_PHASES * MST_CUTS * MWD_ARMS,
    MWD_COMPACT_ROWS = 2 * MST_CUTS * 9,
};
_Static_assert(MWD_CODE - 4 >= MRG_PHASE_CODE + MOP_PHASE_LIVE_BYTES &&
               MWD_RUNWAY >= 5 + 10 && MWD_RUNWAY >= 4 + 1 + 10 &&
               sizeof(struct mwd_report) == 64 && sizeof(struct mwd_row) == 148 &&
               sizeof(struct report) + sizeof(struct mwd_report) + MWD_ROWS * sizeof(struct mwd_row)
                   <= ACCU_probe_packet_BYTES, "MWD1 scratch runway and packet");

static size_t mwd_bytes(const struct mwd_report *p)
{
    return sizeof *p + p->visits * sizeof p->rows[0];
}

static void mwd_visit(const struct mop_report *launch, struct mwd_row *r, struct mwd_arm arm,
                      unsigned phase, unsigned cut, uint32_t active_mi)
{
    const struct mop_case q = {
        .issuer = MOP_CACHED, .phase = phase, .gap = arm.gap, .command = MOP_ALU,
        .observer = cut == MST_VERSION ? MOP_VERSION : MOP_LOCAL,
        .consume = cut < MST_NO_LOAD ? MOP_UNUSED : MOP_NO_LW, .cut = MOP_CUT_FIRST,
    };
    *r = (struct mwd_row){.sample = {.visit.q = q, .writes = arm.writes, .cut = cut}, .split = arm.split};
    r->sample.visit.q.command = arm.command;

    uint32_t image[MOP_IMAGE_BYTES / 4];
    mop_select_user(image, q, 0);
    const size_t insert = mop_user_open_last - mop_user_image;
    /* MLW1 moves the opening tap into the preceding NOP. Insert
       nine more ALU slots after it, consuming only image padding.
       Starting nine words earlier keeps the LW and exit PCs fixed
       and preserves the RCP residue through the extended runway. */
    image[insert - 1] = image[insert];
    image[insert] = *mop_user_store;
    memmove(image + insert + MWD_EXTRA, image + insert,
            sizeof image - (insert + MWD_EXTRA) * sizeof *image);
    for (unsigned i = 0; i < MWD_EXTRA; ++i)
        image[insert + i] = *mop_user_store;
    uint32_t *const load = image + (mop_user_load - mop_user_image) + MWD_EXTRA;
    uint32_t *const stores = load - arm.gap - arm.writes - arm.split;
    for (unsigned i = 0; i < arm.writes; ++i)
        stores[i + (i >= 2 ? arm.split : 0)] = mop_ops[0];
    if (cut == MST_PREFIX) {
        load[0] = *mop_user_first_stamp;
        load[1] = mop_ops[2];
        load[2] = *mop_user_load;
    }
    mop_visit_image(launch, &r->sample.visit, active_mi, image);
}

static bool mwd_compact_arm(unsigned phase, struct mwd_arm arm)
{
    if (phase > 1)
        return false;
    if (arm.command == MOP_MODE)
        return arm.writes == 5 && arm.gap == 10;
    if (arm.split)
        return arm.gap == 6;
    return !arm.writes || (arm.writes == 3 && (arm.gap == 4 || arm.gap == 5)) ||
           (arm.writes == 4 && (arm.gap == 6 || arm.gap == 7)) ||
           (arm.writes == 5 && (arm.gap == 8 || arm.gap == 10));
}

static void mwd_sweep(struct mwd_report *p, unsigned profile, uint32_t active_mi)
{
    const bool reverse = profile == MWD_REVERSE;
    const bool compact = profile == MWD_COMPACT;
    *p = (struct mwd_report){
        .magic = MWD_MAGIC, .version = 1, .profile = profile, .ri = ri[4],
        .expected = compact ? MWD_COMPACT_ROWS : MWD_ROWS, .entry = MWD_CODE, .tail = MOP_TAIL,
        .target = {(uintptr_t)&mop_plan->local, 0xa4300004u}, .value = {LOCAL_WORD, mi[1]},
        .load_pc = MRG_CACHED_CODE + 4 * (mop_user_load - mop_user_image),
        .open_pc = MWD_CODE + 4 * (mop_user_open_last - mop_user_image - 1),
    };
    struct mop_report launch = {
        .ri = p->ri, .entry = {[MOP_CACHED] = p->entry},
        .targets = {p->target[0], p->target[1]}, .words = {p->value[0], p->value[1]},
    };
    if (!accu_rdp_entry_phase(&launch.origin)) {
        p->flags = BAD_SETUP;
        return;
    }
    p->origin = launch.origin;
    accu_install_code((void *)MRG_PHASE_CODE, mop_phase_launch, MRG_PHASE_CODE_BYTES);
    accu_install_code((void *)MOP_TAIL, mop_user_tail, MOP_TAIL_BYTES);
    for (unsigned i = 0; i < MWD_ROWS; ++i) {
        const unsigned cell = reverse ? MWD_ROWS - 1 - i : i;
        const unsigned phase = cell / (MWD_ARMS * MST_CUTS);
        const unsigned cut = cell / MWD_ARMS % MST_CUTS;
        const struct mwd_arm arm = mwd_arms[cell % MWD_ARMS];
        if (compact && !mwd_compact_arm(phase, arm))
            continue;
        struct mwd_row *const row = &p->rows[p->visits++];
        mwd_visit(&launch, row, arm, phase, cut, active_mi);
        p->flags |= row->sample.visit.flags;
    }
    if (p->visits != p->expected)
        p->flags |= BAD_SETUP;
}

static unsigned mwd_sham(unsigned cut, unsigned phase)
{
    static const uint8_t clocks[MST_CUTS][3] = {
        {208, 210, 209}, {191, 193, 192}, {181, 182, 181}, {176, 177, 176},
    };
    return clocks[cut][phase % 3];
}

static unsigned mwd_excess(const struct mwd_row *row)
{
    /* Joined 3-, 4-, and 5-store runs followed by the split 4-store
       run. The final dimension covers trailing gaps 3 through 10. */
    static const uint8_t sp_local[2][4][8] = {
        {{3, 1, 0, 0, 0, 0, 0, 0}, {4, 3, 3, 1, 0, 0, 0, 0},
         {6, 6, 4, 3, 3, 3, 1, 3}, {3, 3, 1, 0, 0, 0, 0, 0}},
        {{1, 0, 0, 0, 0, 0, 0, 0}, {3, 3, 1, 0, 0, 0, 0, 0},
         {6, 4, 3, 3, 1, 0, 1, 1}, {3, 1, 0, 0, 0, 0, 0, 0}},
    };
    static const uint8_t mi_version[2][4][8] = {
        {{3, 2, 0, 0, 0, 0, 0, 0}, {5, 3, 3, 2, 0, 0, 0, 0},
         {6, 6, 5, 3, 3, 3, 2, 3}, {3, 3, 2, 0, 0, 0, 0, 0}},
        {{2, 0, 0, 0, 0, 0, 0, 0}, {3, 3, 2, 0, 0, 0, 0, 0},
         {6, 5, 3, 3, 2, 0, 2, 2}, {3, 2, 0, 0, 0, 0, 0, 0}},
    };
    const struct mst_row *const r = &row->sample;
    const unsigned gap = r->visit.q.gap;
    const unsigned phase = r->visit.q.phase % 3 != 0;
    if (r->writes == 2)
        return mst_excess(r);
    if (r->cut >= MST_NO_LOAD)
        return r->writes == 5 ? 1 + (gap % 3 != (phase ? 2 : 0)) : 0;
    const unsigned arm = row->split ? 3 : r->writes - 3;
    return r->cut == MST_LOCAL ? sp_local[phase][arm][gap - 3] : mi_version[phase][arm][gap - 3];
}

static void mwd_score(struct mwd_report *p)
{
    const unsigned group_size = p->profile == MWD_COMPACT ? MWD_COMPACT_ROWS / (2 * MST_CUTS) : MWD_ARMS;
    for (unsigned first = 0; first < p->visits; first += group_size) {
        const unsigned stop = first + group_size;
        const struct mop_row *const alu = &p->rows[p->profile == MWD_REVERSE ? stop - 1 : first].sample.visit;
        for (unsigned i = first; i < stop; ++i) {
            struct mwd_row *const row = &p->rows[i];
            struct mop_row *const r = &row->sample.visit;
            if (!mop_matched_opening(r, alu))
                r->flags |= BAD_SETUP;
            else if (!row->sample.writes) {
                const unsigned expected = mwd_sham(row->sample.cut, r->q.phase);
                if (!accu_timing_in_range(r->clocks, expected, expected))
                    r->flags |= BAD_TIMING;
            } else {
                const unsigned expected = mwd_excess(row);
                if (!accu_timing_in_range((int32_t)r->clocks - (int32_t)alu->clocks, expected, expected))
                    r->flags |= BAD_TIMING;
            }
            p->flags |= r->flags;
        }
    }
}
