enum { MRP_FORWARD = 4, MRP_REVERSE, MRP_MAGIC = 0x4d525031 };
enum { MRP_SHAM, MRP_MODE_FIRST, MRP_MODE_SECOND, MRP_MODE_BOTH,
       MRP_LOCAL_FIRST, MRP_LOCAL_SECOND, MRP_LOCAL_BOTH, MRP_SHAM_FREE, MRP_LOCAL_FREE,
       MRP_TYPE_WORD, MRP_TYPE_UWORD, MRP_LOCAL_UWORD,
       MRP_TYPE_WORD_FREE, MRP_TYPE_UWORD_FREE, MRP_LOCAL_UWORD_FREE,
       MRP_TYPE_BYTE_HIGH, MRP_TYPE_BYTE_LOW, MRP_TYPE_HALF_HIGH, MRP_TYPE_HALF_LOW,
       MRP_LOCAL_BYTE_HIGH, MRP_LOCAL_BYTE_LOW, MRP_LOCAL_HALF_HIGH, MRP_LOCAL_HALF_LOW, MRP_ARMS };
enum { MRP_SPACINGS = 2, MRP_COMPACT_ARMS = MRP_LOCAL_FREE + 1, MRP_LOCAL_WORD = 0xd67389ab };

static const struct {
    unsigned target, reads, width, lane;
    bool ungated;
} mrp_arms[MRP_ARMS] = {
    [MRP_SHAM]            = {MRG_LOCAL, 0, MRG_WORD, 0},
    [MRP_MODE_FIRST]      = {MRG_MODE, 1, MRG_WORD, 0},
    [MRP_MODE_SECOND]     = {MRG_MODE, 2, MRG_WORD, 0},
    [MRP_MODE_BOTH]       = {MRG_MODE, 3, MRG_WORD, 0},
    [MRP_LOCAL_FIRST]     = {MRG_LOCAL, 1, MRG_WORD, 0},
    [MRP_LOCAL_SECOND]    = {MRG_LOCAL, 2, MRG_WORD, 0},
    [MRP_LOCAL_BOTH]      = {MRG_LOCAL, 3, MRG_WORD, 0},
    [MRP_SHAM_FREE]       = {MRG_LOCAL, 0, MRG_WORD, 0, true},
    [MRP_LOCAL_FREE]      = {MRG_LOCAL, 3, MRG_WORD, 0, true},
    [MRP_TYPE_WORD]       = {MRG_TYPE, 3, MRG_WORD, 0},
    [MRP_TYPE_UWORD]      = {MRG_TYPE, 3, MRG_UWORD, 0},
    [MRP_LOCAL_UWORD]     = {MRG_LOCAL, 3, MRG_UWORD, 0},
    [MRP_TYPE_WORD_FREE]  = {MRG_TYPE, 3, MRG_WORD, 0, true},
    [MRP_TYPE_UWORD_FREE] = {MRG_TYPE, 3, MRG_UWORD, 0, true},
    [MRP_LOCAL_UWORD_FREE] = {MRG_LOCAL, 3, MRG_UWORD, 0, true},
    [MRP_TYPE_BYTE_HIGH]  = {MRG_TYPE, 3, MRG_BYTE, 0},
    [MRP_TYPE_BYTE_LOW]   = {MRG_TYPE, 3, MRG_BYTE, 3},
    [MRP_TYPE_HALF_HIGH]  = {MRG_TYPE, 3, MRG_HALF, 0},
    [MRP_TYPE_HALF_LOW]   = {MRG_TYPE, 3, MRG_HALF, 2},
    [MRP_LOCAL_BYTE_HIGH] = {MRG_LOCAL, 3, MRG_BYTE, 0},
    [MRP_LOCAL_BYTE_LOW]  = {MRG_LOCAL, 3, MRG_BYTE, 3},
    [MRP_LOCAL_HALF_HIGH] = {MRG_LOCAL, 3, MRG_HALF, 0},
    [MRP_LOCAL_HALF_LOW]  = {MRG_LOCAL, 3, MRG_HALF, 2},
};

_Static_assert(sizeof(struct mrg_report) + MRG_ISSUERS * MRG_PHASES * MRP_SPACINGS * MRP_ARMS *
               sizeof(struct mrg_row) <= ACCU_probe_packet_BYTES, "MRP1 full sweep fits the packet");
_Static_assert(sizeof(struct report) + 2 * sizeof(struct mrg_report) +
               (ISSUERS * 2 * MRG_ARMS + MRG_ISSUERS * (MRP_ARMS + MRP_COMPACT_ARMS)) *
               sizeof(struct mrg_row) <= ACCU_probe_packet_BYTES, "MRP1 compact and legacy fit the packet");

static struct mrg_shape mrp_shape(unsigned arm, unsigned gap)
{
    return (struct mrg_shape){
        .pair_gap = gap, .reads = mrp_arms[arm].reads, .width = mrp_arms[arm].width,
        .local = MRP_LOCAL_WORD, .gated = !mrp_arms[arm].ungated,
    };
}

static uint32_t mrp_reference_value(const volatile struct mrg_report *p, unsigned arm)
{
    const unsigned subject = mrp_arms[arm].target;
    const unsigned lane = mrp_arms[arm].lane;
    const unsigned width = mrp_arms[arm].width;
    const uint32_t word = subject == MRG_LOCAL ? MRP_LOCAL_WORD :
                          subject == MRG_TYPE && mrp_arms[arm].ungated ? p->closed_type : p->reference[subject];
    if (width == MRG_BYTE)
        return (word >> (24 - 8 * lane)) & 0xffu;
    if (width == MRG_HALF)
        return (word >> (16 - 8 * lane)) & 0xffffu;
    return word;
}

/* The MIX launcher brackets BANK. MRG's landing warms the whole body
   and resolves its release against the DPC origin before any MI command.
   Moving the second block does not change either command-to-read distance
   or the dependent consume and Count slots. Both gates execute in the
   single-read and zero-read controls. */
__attribute__((section(".text.accu64.after_scopes.final.8.sp_dram_register_return")))
static void mrp_sweep(volatile struct mrg_report *p, unsigned profile, uint32_t active_mi,
                      uint32_t type, uint32_t mode)
{
    const bool reverse = profile == MRP_REVERSE;
    const bool compact = !profile;
    const unsigned phases = compact ? 1 : MRG_PHASES;
    const unsigned expected = MRG_ISSUERS * (compact ? MRP_ARMS + MRP_COMPACT_ARMS :
                                             phases * MRP_SPACINGS * MRP_ARMS);
    if (!mrg_prepare(p, MRP_MAGIC, profile, expected, active_mi, type, mode))
        return;
    /* The selector census uses this same closed-gate TYPE word. Capture
       its own reference before pairing the signed and unsigned loads. */
    struct visit closed;
    if (capture(&closed, DMEM_CODE, LOCAL_UNGATED, TYPE_ADDR, 384, active_mi)) {
        p->flags = BAD_SETUP;
        return;
    }
    p->closed_type = closed.t.value;

    const uint32_t targets[] = {MODE_ADDR, TYPE_ADDR, 0, (uintptr_t)&mrg_plan->local};
    for (unsigned i = 0; i < MRG_ISSUERS; ++i) {
        const unsigned issuer = reverse ? MRG_ISSUERS - 1 - i : i;
        for (unsigned j = 0; j < phases; ++j) {
            const unsigned phase = compact ? 3 * (issuer & 1) : reverse ? phases - 1 - j : j;
            for (unsigned k = 0; k < MRP_SPACINGS; ++k) {
                const unsigned gap = (reverse ? MRP_SPACINGS - 1 - k : k) * MRG_PAIR_SPACING;
                const unsigned arms = compact && gap ? MRP_COMPACT_ARMS : MRP_ARMS;
                for (unsigned n = 0; n < arms; ++n) {
                    const unsigned arm = (reverse ^ (phase & 1)) ? arms - 1 - n : n;
                    const unsigned lane = mrp_arms[arm].lane;
                    const unsigned subject = mrp_arms[arm].target;
                    /* A fresh gated LW supplies the installed TYPE word.
                       LBU and aligned LHU address only lanes in that word. */
                    volatile struct mrg_row *const r = &p->rows[p->visits++];
                    r->issuer = issuer;
                    r->phase = phase;
                    r->gap = gap;
                    r->arm = arm;
                    r->target = targets[subject] + lane;
                    r->flags = mrg_visit(r, mrg_entries[issuer], mrp_shape(arm, gap), p->origin,
                                         active_mi, mrp_reference_value(p, arm), p->before.refresh);
                    p->flags |= r->flags;
                    if (p->flags)
                        return;
                }
            }
        }
    }
    mrg_finish(p, active_mi);
    if (capture(&closed, DMEM_CODE, LOCAL_UNGATED, TYPE_ADDR, 384, active_mi) ||
        closed.t.value != p->closed_type)
        p->flags |= BAD_SETUP;
}

static int32_t mrg_pair_time(const volatile struct mrg_row *r)
{
    return r->stamp.second[0] - r->stamp.open[2];
}

static bool mrg_calibrated_chip(const volatile struct mrg_report *p)
{
    return p->reference[MRG_TYPE] == 0xb4190010 && p->reference[MRG_MANUFACTURER] == 0x00000500;
}

static void mrg_score(volatile struct mrg_report *p)
{
    const bool calibrated_chip = mrg_calibrated_chip(p);
    for (unsigned n = 0; n < p->visits; ++n) {
        volatile struct mrg_row *const r = &p->rows[n];
        if (r->issuer >= ISSUERS)
            continue;
        unsigned expected = 0;
        if (r->arm == MRG_SHAM || r->arm == MRG_SHAM_FREE)
            expected = 360;
        if (r->arm == MRG_LOCAL || r->arm == MRG_LOCAL_FREE)
            expected = r->arm == MRG_LOCAL && !r->gap ? 390 : 387;
        if (calibrated_chip && r->arm <= MRG_MANUFACTURER)
            expected = 393;
        if (expected && !accu_timing_in_range(mrg_pair_time(r), expected, expected))
            r->flags |= BAD_TIMING;
        p->flags |= r->flags;
    }
}

struct mrp_timing { int32_t first, excess; };

/* Both SP issuers add 15 Count per intervening instruction. The three
   release phases with a rounded-up single return still give an exact
   33-Count paired register contrast. The cached body resolves the Count
   half with its opening triplet, so use its actual body phase instead. */
static struct mrp_timing mrp_expected(const volatile struct mrg_row *r, unsigned phase)
{
    const unsigned reads = mrp_arms[r->arm].reads;
    const bool gated = !mrp_arms[r->arm].ungated;
    const bool local = mrp_arms[r->arm].target == MRG_LOCAL;
    if (r->issuer < ISSUERS) {
        const bool round_up = phase >= 2 && phase <= 4;
        const int32_t single = local ? 15 : 16 + round_up;
        const int32_t first = local && !gated ? 163 + round_up : 150 + single;
        const int32_t both = local ? (gated ? 30 : 27) : 33;
        return (struct mrp_timing){reads & 1 ? first : 150, reads == 3 ? both : reads ? single : 0};
    }
    if (!reads)
        return (struct mrp_timing){5, 0};
    if (local && !gated)
        return (struct mrp_timing){19, 28};
    if (local)
        return (struct mrp_timing){
            reads & 1 ? 20 - (phase == 0) : 5,
            reads == 3 ? 29 + (phase & 1) : reads == 1 ? 15 - (phase == 0) : 14 + (phase & 1),
        };
    if (!gated)
        return (struct mrp_timing){21 + (phase == 1), 32 + (phase & 1)};
    return (struct mrp_timing){reads & 1 ? 22 : 5, reads == 3 ? 34 : 17 - (reads == 2 && phase == 0)};
}

static unsigned mrp_score_row(const volatile struct mrg_row *r, const volatile struct mrg_row *sham,
                              uint32_t origin, bool calibrated_chip)
{
    const uint32_t open = r->stamp.open[2], control_open = sham->stamp.open[2];
    const unsigned a = r->stamp.open[1] - r->stamp.open[0], b = open - r->stamp.open[1];
    const bool cached = r->issuer >= ISSUERS;
    const unsigned phase = cached ? (2 * ((open - origin) % 3) + a - 1) % 6 : r->phase;
    if (a != sham->stamp.open[1] - sham->stamp.open[0] || b != control_open - sham->stamp.open[1] ||
        open - r->edge.hi > control_open - sham->edge.lo || control_open - sham->edge.hi > open - r->edge.lo ||
        (cached ? (a < 1 || a > 2 || a + b != 4 || phase % 3 == 2 ||
                   (open - origin) % 3 != (control_open - origin) % 3) : a != 45 || b != 75))
        return BAD_SETUP;
    if (!calibrated_chip && mrp_arms[r->arm].target != MRG_LOCAL)
        return 0;
    const struct mrp_timing expected = mrp_expected(r, phase);
    const int32_t control = mrg_pair_time(sham);
    const int32_t sham_time = cached ? 12 + r->gap / 2 : 360 + 15 * r->gap;
    bool passed = accu_timing_in_range(r->stamp.first[0] - open, expected.first, expected.first);
    if (r == sham)
        passed &= accu_timing_in_range(control, sham_time, sham_time);
    else
        passed &= accu_timing_in_range(mrg_pair_time(r) - control, expected.excess, expected.excess);
    return passed ? 0 : BAD_TIMING;
}

static void mrp_score(volatile struct mrg_report *p)
{
    const bool calibrated_chip = mrg_calibrated_chip(p);
    for (unsigned n = 0; n < p->visits;) {
        volatile struct mrg_row *const rows = &p->rows[n];
        const unsigned arms = !p->profile && rows[0].gap ? MRP_COMPACT_ARMS : MRP_ARMS;
        const volatile struct mrg_row *const sham = &rows[rows[0].arm == MRP_SHAM ? 0 : arms - 1];
        for (unsigned s = 0; s < arms; ++s) {
            rows[s].flags |= mrp_score_row(&rows[s], sham, p->origin, calibrated_chip);
            p->flags |= rows[s].flags;
        }
        n += arms;
    }
}
