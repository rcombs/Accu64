enum {
    MST_MAGIC = 0x4d4c5731, /* MLW1 */
    MST_FORWARD = 11, MST_REVERSE, MST_COMPACT,
    MST_GAPS = 5, MST_LENGTHS = 3,
    MST_WRITERS = 2, MST_ROUTES = 1 + MST_WRITERS * MST_LENGTHS * MST_GAPS,
};
enum { MST_LOCAL, MST_VERSION, MST_NO_LOAD, MST_PREFIX, MST_CUTS };
static const uint8_t mst_lengths[MST_LENGTHS] = {1, 2, 4};
enum { MST_ROWS = MRG_PHASES * MST_CUTS * MST_ROUTES, MST_COMPACT_ROWS = 2 * MST_CUTS * 8 };
struct mst_row { struct mop_row visit; uint32_t writes, cut; };
struct mst_report {
    uint32_t magic, version, profile, flags, expected, visits, origin, ri;
    uint32_t entry, load_pc, open_pc, tail, target[2], value[2];
    struct mst_row rows[];
};
_Static_assert(sizeof(struct mst_row) == 144 && sizeof(struct mst_report) == 64 &&
               sizeof(struct report) + sizeof(struct mst_report) + MST_ROWS * sizeof(struct mst_row)
                   <= ACCU_probe_packet_BYTES,
               "MLW1 scope capture");
extern const uint32_t mop_user_open_last[], mop_user_first_stamp[];

static size_t mst_bytes(const struct mst_report *p)
{
    return sizeof *p + p->visits * sizeof p->rows[0];
}

static void mst_visit(const struct mop_report *launch, struct mst_row *r, unsigned phase,
                      unsigned cut, unsigned route, uint32_t active_mi)
{
    const unsigned arm = route ? route - 1 : 0;
    const unsigned gap = route ? arm % MST_GAPS : 0;
    const unsigned writes = route ? mst_lengths[arm / MST_GAPS % MST_LENGTHS] : 0;
    const unsigned command = !route ? MOP_ALU : arm / (MST_GAPS * MST_LENGTHS) ? MOP_MODE : MOP_MASK;
    const bool read = cut == MST_LOCAL || cut == MST_VERSION;
    const struct mop_case q = {
        .issuer = MOP_CACHED, .phase = phase, .gap = gap, .command = command,
        .observer = cut == MST_VERSION ? MOP_VERSION : MOP_LOCAL,
        .consume = read ? MOP_UNUSED : MOP_NO_LW, .cut = MOP_CUT_FIRST,
    };
    *r = (struct mst_row){.visit.q = q, .writes = writes, .cut = cut};

    uint32_t image[MOP_IMAGE_BYTES / 4];
    mop_select_user(image, q, gap);
    uint32_t *const open = image + (mop_user_open_last - mop_user_image);
    uint32_t *const load = image + (mop_user_load - mop_user_image);
    /* Borrow the last NOP before the final opening stamp. Every MLW1
       arm uses this eight-slot runway. The launch, LW and closing PCs
       stay at MOP1's addresses. VR4300 UM §6.3.3 describes Count. */
    open[-1] = open[0];
    open[0] = *mop_user_store;
    for (unsigned i = 0; i < writes; ++i)
        load[-(int)(writes + gap - i)] = mop_ops[0];

    if (cut == MST_PREFIX) {
        /* A separate visit replaces the LW with a Count read. The
           delay slot supplies the export value after the prefix tap. */
        load[0] = *mop_user_first_stamp;
        load[1] = mop_ops[2];
        load[2] = *mop_user_load;
    }
    mop_visit_image(launch, &r->visit, active_mi, image);
}

static bool mst_compact_cell(unsigned phase, unsigned route)
{
    if (phase > 1)
        return false;
    if (!route)
        return true;
    const unsigned slot = route - 1;
    const unsigned gap = slot % MST_GAPS;
    const unsigned writes = mst_lengths[slot / MST_GAPS % MST_LENGTHS];
    if (slot >= MST_LENGTHS * MST_GAPS)
        return writes == 4 && gap == 4;
    return writes == 1 ? gap <= 1 : writes == 2 ? gap == 1 || gap == 2 : gap == 0 || gap == 4;
}

static void mst_sweep(struct mst_report *p, unsigned profile, uint32_t active_mi)
{
    const bool reverse = profile == MST_REVERSE;
    const bool compact = profile == MST_COMPACT;
    const uint32_t local = (uintptr_t)&mop_plan->local, version = mi[1];
    *p = (struct mst_report){
        .magic = MST_MAGIC, .version = 1, .profile = profile, .ri = ri[4],
        .expected = compact ? MST_COMPACT_ROWS : MST_ROWS,
        .entry = MRG_CACHED_CODE, .tail = MOP_TAIL,
        .target = {local, 0xa4300004u}, .value = {LOCAL_WORD, version},
        .load_pc = MRG_CACHED_CODE + 4 * (mop_user_load - mop_user_image),
        .open_pc = MRG_CACHED_CODE + 4 * (mop_user_open_last - mop_user_image - 1),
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

    for (unsigned i = 0; i < MST_ROWS; ++i) {
        const unsigned cell = reverse ? MST_ROWS - 1 - i : i;
        const unsigned route = cell % MST_ROUTES, cut = cell / MST_ROUTES % MST_CUTS;
        const unsigned phase = cell / (MST_ROUTES * MST_CUTS);
        if (compact && !mst_compact_cell(phase, route))
            continue;
        struct mst_row *const r = &p->rows[p->visits++];
        mst_visit(&launch, r, phase, cut, route, active_mi);
        p->flags |= r->visit.flags;
    }
    if (p->visits != p->expected)
        p->flags |= BAD_SETUP;
}

static unsigned mst_excess(const struct mst_row *r)
{
    /* Phases separated by three CPU clocks have the same bus residue.
       Both no-action register destinations share these observations. */
    static const uint8_t local[2][MST_LENGTHS][MST_GAPS] = {
        {{1, 0, 0, 0, 0}, {3, 3, 1, 0, 0}, {7, 6, 6, 4, 3}},
        {{0, 0, 0, 0, 0}, {3, 1, 0, 0, 0}, {6, 6, 4, 3, 3}},
    };
    static const uint8_t version[2][MST_LENGTHS][MST_GAPS] = {
        {{2, 0, 0, 0, 0}, {3, 3, 2, 0, 0}, {8, 6, 6, 5, 3}},
        {{0, 0, 0, 0, 0}, {3, 2, 0, 0, 0}, {6, 6, 5, 3, 3}},
    };
    if (!r->writes || r->cut >= MST_NO_LOAD)
        return 0;
    const unsigned length = r->writes == 1 ? 0 : r->writes == 2 ? 1 : 2;
    const unsigned residue = r->visit.q.phase % 3 != 0;
    const unsigned gap = r->visit.q.gap;
    return r->cut == MST_LOCAL ? local[residue][length][gap] : version[residue][length][gap];
}

static void mst_score(struct mst_report *p)
{
    static const uint8_t alu[MST_CUTS][3] = {
        {199, 201, 200}, {182, 184, 183}, {172, 173, 172}, {167, 168, 167},
    };
    for (unsigned i = 0; i < p->visits;) {
        const unsigned phase = p->rows[i].visit.q.phase, cut = p->rows[i].cut;
        unsigned end = i;
        const struct mop_row *control = NULL;
        do {
            if (!p->rows[end].writes)
                control = &p->rows[end].visit;
            ++end;
        } while (end < p->visits && p->rows[end].visit.q.phase == phase && p->rows[end].cut == cut);
        for (; i < end; ++i) {
            struct mst_row *const row = &p->rows[i];
            struct mop_row *const r = &row->visit;
            if (!control || !mop_matched_opening(r, control))
                r->flags |= BAD_SETUP;
            else if (!row->writes) {
                const unsigned expected = alu[cut][phase % 3];
                if (!accu_timing_in_range(r->clocks, expected, expected))
                    r->flags |= BAD_TIMING;
            } else {
                const unsigned expected = mst_excess(row);
                if (!accu_timing_in_range((int32_t)r->clocks - (int32_t)control->clocks, expected, expected))
                    r->flags |= BAD_TIMING;
            }
            p->flags |= r->flags;
        }
    }
}
