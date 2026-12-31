enum {
    MFD_MAGIC = 0x4d464431, /* MFD1 */
    MFD_FORWARD = 17, MFD_REVERSE, MFD_COMPACT,
    MFD_NORMAL = 0, MFD_SUCCESSOR, MFD_LOAD,
    MFD_ROWS = 1488,
    MFD_TARGETS = 2, MFD_TAG_VALID = 0x80, MFD_TAG_MASK = 0x0fffffc0,
    ACCU_mfd_phase_OFFSET = MFD_PHASE_CODE - ACCU_SCRATCH_BASE,
    ACCU_mfd_tail_OFFSET = MFD_TAIL - ACCU_SCRATCH_BASE,
    ACCU_mfd_phase_BYTES = MFD_PHASE_BYTES, ACCU_mfd_tail_BYTES = MFD_TAIL_BYTES,
};

struct mfd_row {
    struct mop_row visit;
    uint32_t site, cold, entry, line, before, after;
};
struct mfd_report {
    uint32_t magic, version, profile, flags, expected, visits, origin, ri;
    uint32_t targets[MFD_TARGETS], words[MFD_TARGETS];
    struct mfd_row rows[];
};

ACCU_SCRATCH_CHECK(mfd_phase, MFD_PHASE_BYTES, 32);
ACCU_SCRATCH_CHECK(mfd_tail, MFD_TAIL_BYTES, 32);
ACCU_SCRATCH_BEFORE(semantic_code, mfd_phase);
ACCU_SCRATCH_BEFORE(mfd_phase, mfd_tail);
ACCU_SCRATCH_BEFORE(mfd_tail, semantic_trap);
_Static_assert(MFD_TAIL + MFD_TAIL_BYTES <= ACCU_SCRATCH_BASE + 0x4000 &&
               MRG_CACHED_CODE + 16 + MOP_IMAGE_BYTES + 4 <= MFD_PHASE_CODE &&
               offsetof(struct mop_plan, probe_line) == MFD_LINE &&
               offsetof(struct mop_plan, probe_cold) == MFD_COLD &&
               offsetof(struct mop_plan, tag_before) == MFD_TAG_BEFORE &&
               offsetof(struct mop_plan, tag_after) == MFD_TAG_AFTER &&
               sizeof(struct mfd_report) == 48 && sizeof(struct mfd_row) == 160 &&
               sizeof(struct report) + sizeof(struct mfd_report) + MFD_ROWS * sizeof(struct mfd_row)
                   <= ACCU_probe_packet_BYTES,
               "MFD1 scratch I-cache indices, tag ledger and wire layout");

extern const uint32_t mfd_phase_launch[], mfd_tail[];

struct mfd_block {
    struct mop_block q;
    uint8_t site;
    bool cold;
};
enum {
    MFD_ISSUERS = MOP_PRIMARY | MOP_BIT(MOP_UNCACHED),
    MFD_CONSUMERS = MOP_BIT(MOP_USE_0) | MOP_BIT(MOP_UNUSED) | MOP_BIT(MOP_NO_LW),
    MFD_CACHED = MOP_BIT(MOP_CACHED), MFD_DMEM = MOP_BIT(MOP_DMEM),
    MFD_LOCAL = MOP_BIT(MOP_LOCAL), MFD_VERSION = MOP_BIT(MOP_VERSION),
    MFD_FIRST = MOP_BIT(MOP_CUT_FIRST),
};
#define MFD_LINE_BLOCK(setup, temperature, phase, observer, use) \
    {{MFD_CACHED, phase, MOP_BIT(1), MOP_MASK_CONTROL, observer, use, MFD_FIRST}, setup, temperature}
static const struct mfd_block mfd_full[] = {
    {{MFD_ISSUERS, MOP_PHASE_ALL, 7, MOP_MASK_CONTROL, 3, MFD_CONSUMERS, MOP_USER_CUTS}, MFD_NORMAL, false},
    MFD_LINE_BLOCK(MFD_SUCCESSOR, false, MOP_PHASE_ALL, 3, MOP_BIT(MOP_UNUSED) | MOP_BIT(MOP_NO_LW)),
    MFD_LINE_BLOCK(MFD_SUCCESSOR, true, MOP_PHASE_ALL, 3, MOP_BIT(MOP_UNUSED) | MOP_BIT(MOP_NO_LW)),
    MFD_LINE_BLOCK(MFD_LOAD, false, MOP_PHASE_ALL, 3, MOP_BIT(MOP_UNUSED) | MOP_BIT(MOP_NO_LW)),
    MFD_LINE_BLOCK(MFD_LOAD, true, MOP_PHASE_ALL, 3, MOP_BIT(MOP_UNUSED) | MOP_BIT(MOP_NO_LW)),
};
static const struct mfd_block mfd_compact[] = {
    /* MOP1 Compact already includes the SP scratch consumer controls.
       Match DMEM and uncached RDRAM with a first-cut MI_VERSION load. */
    {{MFD_DMEM | MOP_BIT(MOP_UNCACHED), 1, 1, MOP_MASK_CONTROL, MFD_VERSION, MOP_BIT(MOP_UNUSED), MFD_FIRST},
     MFD_NORMAL, false},
    MFD_LINE_BLOCK(MFD_SUCCESSOR, false, 1, MFD_VERSION, MOP_BIT(MOP_UNUSED)),
    MFD_LINE_BLOCK(MFD_SUCCESSOR, true, 1, MFD_VERSION, MOP_BIT(MOP_UNUSED)),
    MFD_LINE_BLOCK(MFD_LOAD, false, 1, MFD_VERSION, MOP_BIT(MOP_UNUSED)),
    MFD_LINE_BLOCK(MFD_LOAD, true, 1, MFD_VERSION, MOP_BIT(MOP_UNUSED)),
};
static const struct mfd_block mfd_refills[] = {
    MFD_LINE_BLOCK(MFD_SUCCESSOR, false, 7, MFD_VERSION, MOP_BIT(MOP_UNUSED)),
    MFD_LINE_BLOCK(MFD_SUCCESSOR, true, 7, MFD_VERSION, MOP_BIT(MOP_UNUSED)),
    MFD_LINE_BLOCK(MFD_LOAD, false, 7, MFD_VERSION, MOP_BIT(MOP_UNUSED)),
    MFD_LINE_BLOCK(MFD_LOAD, true, 7, MFD_VERSION, MOP_BIT(MOP_UNUSED)),
};
#undef MFD_LINE_BLOCK

static size_t mfd_bytes(const struct mfd_report *p)
{
    return sizeof *p + p->visits * sizeof p->rows[0];
}

static void mfd_visit(struct mop_report *launch, struct mfd_row *r, uint32_t active_mi)
{
    uint32_t image[MOP_IMAGE_BYTES / 4];
    const struct mop_case q = r->visit.q;
    uintptr_t cached = MRG_CACHED_CODE;
    if (r->site) {
        r->line = MRG_CACHED_CODE + 0x60;
        cached = r->line - 4 * (mop_user_load - mop_user_image) + (r->site == MFD_SUCCESSOR ? 4 : 0);
    }
    launch->entry[MOP_CACHED] = cached;
    r->entry = launch->entry[q.issuer];
    mop_select_user(image, q, q.gap);
    mop_plan->probe_line = r->line;
    mop_plan->probe_cold = r->cold;
    mop_plan->tag_before = 0;
    mop_plan->tag_after = 0;

    uint32_t saved_lo = 0, saved_hi = 0;
    if (r->line)
        __asm__ volatile("mfc0 %0,$28; mfc0 %1,$29; nop; nop" : "=r"(saved_lo), "=r"(saved_hi));
    /* Start the longer warmup earlier inside BANK. The phase gate
       still releases at the common MOP_BANK_RELEASE deadline. */
    mop_visit_on(launch, &r->visit, active_mi, image, MFD_PHASE_CODE, 128);
    if (r->line) {
        __asm__ volatile("mtc0 %0,$28; mtc0 %1,$29; nop; nop; nop"
                         :: "r"(saved_lo), "r"(saved_hi) : "memory");
        r->before = mop_plan->tag_before;
        r->after = mop_plan->tag_after;
        const uint32_t tag = ((r->line & 0x1fffffffu) >> 4 & 0x0fffff00u) | MFD_TAG_VALID;
        if ((r->cold ? (r->before & MFD_TAG_VALID) != 0 : (r->before & MFD_TAG_MASK) != tag) ||
            (r->after & MFD_TAG_MASK) != tag)
            r->visit.flags |= BAD_GUARD;
    }
}

static void mfd_measure(struct mfd_report *p, unsigned profile, uint32_t active_mi,
                        const struct mfd_block *blocks, unsigned count)
{
    const bool reverse = profile == MFD_REVERSE;
    *p = (struct mfd_report){
        .magic = MFD_MAGIC, .version = 1, .profile = profile, .ri = ri[4],
        .targets = {(uintptr_t)&mop_plan->local, 0xa4300004u}, .words = {LOCAL_WORD, mi[1]},
    };
    for (unsigned i = 0; i < count; ++i)
        p->expected += mop_count(&blocks[i].q);
    struct mop_report launch = {
        .ri = p->ri, .entry = {DMEM_CODE, 0, MRG_CACHED_CODE, MOP_RAM_CODE},
        .targets = {p->targets[0], p->targets[1]}, .words = {p->words[0], p->words[1]},
    };
    if (p->expected > MFD_ROWS || !accu_rdp_entry_phase(&launch.origin)) {
        p->flags = BAD_SETUP;
        return;
    }
    p->origin = launch.origin;
    accu_install_code((void *)MFD_PHASE_CODE, mfd_phase_launch, MFD_PHASE_BYTES);
    accu_install_code((void *)MFD_TAIL, mfd_tail, MFD_TAIL_BYTES);
    for (unsigned i = 0; i < count; ++i) {
        const struct mfd_block *const b = &blocks[reverse ? count - 1 - i : i];
        const unsigned cells = mop_count(&b->q);
        for (unsigned j = 0; j < cells; ++j) {
            if (p->visits == p->expected) {
                p->flags |= BAD_SETUP;
                return;
            }
            struct mfd_row *const r = &p->rows[p->visits++];
            *r = (struct mfd_row){
                .visit.q = mop_case(&b->q, reverse ? cells - 1 - j : j),
                .site = b->site, .cold = b->cold,
            };
            mfd_visit(&launch, r, active_mi);
            if (r->visit.flags) {
                p->flags |= r->visit.flags;
                return;
            }
        }
    }
    if (p->visits != p->expected)
        p->flags |= BAD_SETUP;
}

static void mfd_sweep(struct mfd_report *p, unsigned profile, uint32_t active_mi)
{
    if (profile == MFD_COMPACT)
        mfd_measure(p, profile, active_mi, mfd_compact, sizeof mfd_compact / sizeof *mfd_compact);
    else
        mfd_measure(p, profile, active_mi, mfd_full, sizeof mfd_full / sizeof *mfd_full);
}

/* MASK and ALU have identical elapsed time in the cold-line cases.
   Resolve the refill and observation close against the launch residue. */
static int mfd_refill_clocks(const struct mfd_row *r)
{
    static const uint16_t clocks[2][3][3] = {
        /* No load, MI_VERSION load, SP scratch load. */
        {{215, 216, 215}, {226, 226, 225}, {242, 243, 242}},
        {{216, 216, 215}, {227, 226, 225}, {244, 243, 242}},
    };
    const struct mop_case q = r->visit.q;
    const unsigned operand = q.consume == MOP_NO_LW ? 0 : (q.observer == MOP_VERSION ? 1 : 2);
    return clocks[r->site == MFD_LOAD][operand][q.phase % 3];
}

static int mfd_alu_clocks(const struct mfd_row *r)
{
    const struct mop_case q = r->visit.q;
    const bool restore = q.cut == MOP_CUT_RESTORE;
    const bool load = q.consume != MOP_NO_LW;
    const bool immediate = q.consume == MOP_USE_0;
    const bool version = q.observer == MOP_VERSION;
    const unsigned phase = q.phase % 3;
    static const int8_t uncached_residue[] = {0, -1, 1};
    if (q.issuer == MOP_DMEM)
        return 1010 + uncached_residue[phase] + 222 * restore +
               (load ? (version ? 9 + 3 * immediate : 27) : 0);
    if (q.issuer == MOP_UNCACHED)
        return 1116 + uncached_residue[phase] + 243 * restore +
               (load ? (version ? 12 : 30) : 0);
    if (r->cold)
        return mfd_refill_clocks(r);
    if (!load) {
        static const uint8_t no_load[2][3] = {{172, 173, 172}, {191, 191, 190}};
        return no_load[restore][phase];
    }
    static const uint8_t cached_residue[] = {0, 2, 1};
    const int load_clock = version ? (restore ? 201 : 182 + immediate) :
                                    199 + immediate + 19 * restore;
    return load_clock + cached_residue[phase];
}

static void mfd_score(struct mfd_report *p)
{
    for (unsigned i = 0; i < p->visits; i += 2) {
        struct mfd_row *mask = &p->rows[i], *alu = &p->rows[i + 1];
        if (mask->visit.q.command == MOP_ALU) {
            alu = mask;
            mask = &p->rows[i + 1];
        }
        const struct mop_case q = mask->visit.q;
        if (q.command != MOP_MASK || alu->visit.q.command != MOP_ALU ||
            !mop_same_group(q, alu->visit.q) || mask->site != alu->site || mask->cold != alu->cold ||
            !mop_matched_opening(&mask->visit, &alu->visit)) {
            mask->visit.flags |= BAD_SETUP;
        } else {
            const int expected = mfd_alu_clocks(alu);
            const int excess = q.issuer == MOP_UNCACHED ? 0 : mop_user_excess(q);
            if (!accu_timing_in_range(alu->visit.clocks, expected, expected))
                alu->visit.flags |= BAD_TIMING;
            if (!accu_timing_in_range((int32_t)mask->visit.clocks - (int32_t)alu->visit.clocks, excess, excess))
                mask->visit.flags |= BAD_TIMING;
        }
        p->flags |= mask->visit.flags | alu->visit.flags;
    }
}
