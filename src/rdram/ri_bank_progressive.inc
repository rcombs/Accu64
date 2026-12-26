/* Progressive counterpart of the stopped RBS1 edge control. The sampled
 * bank is on selector 0, while VI_ORIGIN is in a different device region.
 * NEC µPD488170L §§8.2.1–2 distinguishes the dirty-row replacement and
 * burst-refresh retry intervals. The public RI bits are a separate witness. */

enum {
    RBP_MAGIC = 0x52425031, /* RBP1 */
    RBP_CONTROL = 0x13016, RBP_EMPTY = 0x03ff0000, RBP_PASS = 0x002501ff,
    RBP_SINK = 0x601dc0,
    RBP_COMPACT = 16, RBP_DIFFERENT_COUNT = 48, RBP_SAME_COUNT = 16,
    RBP_ROWS = RBP_COMPACT + RBP_DIFFERENT_COUNT + RBP_SAME_COUNT,
    RBP_STATUS_ONLY = 0, RBP_READ_DIFFERENT, RBP_READ_SAME,
    RBP_EDGE_MIN = 2300, RBP_POLL_MAX = 192,
    ACCU_rbs_progressive_work_OFFSET = 0x6700,
    ACCU_rbs_progressive_work_BYTES = 200,
};

struct rbp_sample {
    struct bracket start, open_beam;
    uint32_t prime;
    struct bracket clean;
    uint32_t offer[2];
    struct bracket dirty, edge[2], after, close_beam, successor;
    uint32_t end_ri, poll_gap;
};

struct rbp_work {
    struct rbp_sample sample;
    uint64_t saved[9];
};

struct rbp_row {
    uint32_t passing, address, start_bank, cuts, stored, cost, complete, flags;
    struct rbp_sample sample;
    uint32_t backing, guard;
};

struct rbp_packet {
    uint32_t magic, stride, count, expected, flags, origin, control, h_sync, v_sync, leap, h_start;
    uint32_t windows[2];
    struct rbp_row rows[RBP_ROWS];
};

#define PROGRESSIVE_WORK (*(struct rbp_work *)ACCU_SCRATCH(rbs_progressive_work))

ACCU_SCRATCH_CHECK(rbs_progressive_work, sizeof(struct rbp_work), 16);
_Static_assert(RBS_CODE + RBS_CODE_BYTES <= ACCU_SCRATCH_BASE + ACCU_rbs_progressive_work_OFFSET &&
               RBP_SINK >= ACCU_EXPANSION_BASE && RBP_SINK + 32 < ACCU_EXPANSION_FIXTURE_END &&
               offsetof(struct rbp_sample, start) == RBP_START &&
               offsetof(struct rbp_sample, open_beam) == RBP_OPEN_BEAM &&
               offsetof(struct rbp_sample, clean) == RBP_CLEAN &&
               offsetof(struct rbp_sample, offer) == RBP_OFFER &&
               offsetof(struct rbp_sample, dirty) == RBP_DIRTY &&
               offsetof(struct rbp_sample, edge[0]) == RBP_EDGE1 &&
               offsetof(struct rbp_sample, edge[1]) == RBP_EDGE2 &&
               offsetof(struct rbp_sample, after) == RBP_AFTER &&
               offsetof(struct rbp_sample, close_beam) == RBP_CLOSE_BEAM &&
               offsetof(struct rbp_sample, successor) == RBP_SUCCESSOR &&
               offsetof(struct rbp_sample, end_ri) == RBP_END_RI &&
               offsetof(struct rbp_sample, poll_gap) == RBP_POLL_GAP &&
               offsetof(struct rbp_work, saved) == RBP_SAVED &&
               sizeof(struct rbp_row) == 168, "RBP1 worker and packet layout");

extern const uint32_t rbp_image[], rbp_offer[], rbp_end[];

static bool rbp_phase(const struct rbp_row *r)
{
    const struct rbp_sample *const s = &r->sample;
    const unsigned open = s->open_beam.word & 0x3ff;
    const unsigned close = s->close_beam.word & 0x3ff;
    const unsigned age = s->offer[0] - s->start.hi;
    if (!(s->start.word & ENABLE) || !!(s->start.word & BANK) != r->start_bank ||
        open < RBP_FIRST_LINE || open > RBP_LAST_OPEN + 4 || close > RBP_LAST_OPEN + 38 ||
        close - open > 36 || (r->cuts == 2 && close - open < 2) || ((open | close) & 1) ||
        s->open_beam.hi - s->open_beam.lo > 128 || s->close_beam.hi - s->close_beam.lo > 128 ||
        s->start.hi - s->start.lo > 128 || age < RBP_START_AGE || age > RBP_START_AGE + 40 ||
        s->clean.hi - s->clean.lo > 128 || s->offer[1] - s->offer[0] > 160 ||
        s->dirty.hi - s->dirty.lo > 128 || s->dirty.hi - s->start.hi > 768 ||
        s->poll_gap > RBP_POLL_MAX || (r->cuts && !s->poll_gap))
        return false;

    const struct bracket *last = &s->start;
    for (unsigned i = 0; i < r->cuts; ++i) {
        const struct bracket *const edge = &s->edge[i];
        if ((last->word ^ edge->word) != BANK || edge->hi - edge->lo > RBP_POLL_MAX ||
            edge->lo - last->hi < RBP_EDGE_MIN || edge->hi - last->lo > RBP_EDGE_WAIT + 128)
            return false;
        last = edge;
    }
    const unsigned after = r->cuts ? last->hi : s->dirty.hi;
    if (s->after.lo - after > 64 || s->after.hi - s->after.lo > 128 ||
        s->close_beam.lo - s->after.hi > 64 || s->end_ri != last->word)
        return false;
    if (r->cost) {
        const unsigned read_age = s->successor.lo - after;
        if (read_age < RBP_READ_AGE || read_age > RBP_READ_AGE + 32 ||
            s->successor.hi - s->successor.lo > 192)
            return false;
    }
    return true;
}

static void rbp_sample_visit(struct rbp_packet *p, unsigned mode, unsigned index, unsigned cost)
{
    const bool paired = cost == RBP_READ_DIFFERENT;
    const unsigned cuts = paired ? index / 8 : index / 4 + 1;
    const bool stored = !paired || (index & 1);
    const unsigned cell = paired ? index / 2 : index;
    const unsigned start_bank = cell / 2 & 1;
    const unsigned address = PHYS(cell & 1 ? RBS_OTHER : RBS_ANCHOR);
    struct rbp_row *const r = &p->rows[p->count++];
    *r = (struct rbp_row){.passing = mode, .address = address, .start_bank = start_bank,
                          .cuts = cuts, .stored = stored, .cost = cost};

    install(RBS_CODE + (uintptr_t)rbp_offer - (uintptr_t)rbp_image, stored ? 0xac870000u : 0);
    memset(&PROGRESSIVE_WORK.sample, 0, sizeof PROGRESSIVE_WORK.sample);
    const unsigned config = cuts | (start_bank ? RBP_SELECT_BANK : 0) | (cost ? RBP_COST : 0) |
                            (cost == RBP_READ_SAME ? RBP_SAME_ROW : 0);
    const unsigned target = address | 0xa0000000u;
    r->complete = ((unsigned (*)(unsigned, struct rbp_work *, unsigned, uint32_t))RBS_CODE)
        (target, &PROGRESSIVE_WORK, config, word(0));
    r->sample = PROGRESSIVE_WORK.sample;
    if (!r->complete) {
        r->flags = BAD_CLOCK;
    } else {
        const struct rbp_sample *const s = &r->sample;
        r->backing = refresh_read(target);
        r->guard = refresh_read(target + 12);
        if (s->prime != word(0) || r->backing != word(0) || r->guard != word(12) ||
            (cost && s->successor.word != word(0)))
            r->flags |= BAD_DATA;
        if (!rbp_phase(r))
            r->flags |= BAD_CLOCK;
        if (TRACE.topology) {
            const unsigned bit = dirty_bit(r->address);
            const unsigned address_bank = (r->address >> 20) & 1;
            const bool retained = stored && (!r->cuts || (r->cuts == 1 && start_bank != address_bank));
            if ((s->clean.word & bit) || !!(s->dirty.word & bit) != stored ||
                !!(s->after.word & bit) != retained)
                r->flags |= BAD_STATUS;
        }
    }
    p->flags |= r->flags;
}

static void rbp_check_page_pair(struct rbp_packet *p, struct rbp_row *same, const struct rbp_row *different)
{
    /* Both visits use the same load PC and open 512 Count after the
       last new BANK read. Require overlapping opening apertures and
       retain room for Count rounding at the two endpoint reads. */
    const struct bracket *const same_edge = &same->sample.edge[same->cuts - 1];
    const struct bracket *const diff_edge = &different->sample.edge[different->cuts - 1];
    const struct bracket *const same_read = &same->sample.successor;
    const struct bracket *const diff_read = &different->sample.successor;
    const unsigned same_count = same_read->hi - same_read->lo;
    const unsigned diff_count = diff_read->hi - diff_read->lo;
    if (same->flags || different->flags ||
        same_read->lo - same_edge->hi > diff_read->lo - diff_edge->lo ||
        diff_read->lo - diff_edge->hi > same_read->lo - same_edge->lo ||
        same_count < 16 || same_count > 21 || diff_count < 21 || diff_count > 27 ||
        diff_count - same_count < 1 || diff_count - same_count > 9) {
        same->flags |= BAD_CLOCK;
        p->flags |= BAD_CLOCK;
    }
}

static void observe_progressive(struct rbp_packet *p, bool costs)
{
    memset(p, 0, offsetof(struct rbp_packet, rows));
    p->magic = RBP_MAGIC;
    p->stride = sizeof(struct rbp_row);
    p->expected = costs ? RBP_ROWS : RBP_COMPACT;
    if (4 * (rbp_end - rbp_image) != RBS_CODE_BYTES) {
        p->flags = BAD_SETUP;
        return;
    }

    volatile uint32_t *const video = (void *)vi;
    video[1] = RBP_SINK;
    video[2] = 320;
    video[3] = 0x3ff;
    video[4] = 0;
    video[12] = 512;
    video[13] = 1024;
    seed_line(RBS_ANCHOR + RBS_ROW);
    seed_line(RBS_OTHER + RBS_ROW);
    accu_install_code((void *)RBS_CODE, rbp_image, RBS_CODE_BYTES);

    for (unsigned mode = 0; mode < 2; ++mode) {
        const unsigned vertical = mode ? RBP_PASS : RBP_EMPTY;
        const bool running = accu_vi_start_scanout(RBP_CONTROL, 0, vertical);
        p->origin = vi[1];
        p->control = vi[0];
        p->h_sync = vi[7];
        p->v_sync = vi[6];
        p->leap = vi[8];
        p->h_start = vi[9];
        p->windows[mode] = vi[10];
        if (!running || p->origin != RBP_SINK || p->control != RBP_CONTROL ||
            p->h_sync != REFRESH_NTSC_TOTAL || p->v_sync != 525 || p->leap != 0x0c150c15 ||
            p->h_start || p->windows[mode] != vertical || vi[2] != 320) {
            p->flags |= BAD_SETUP;
            break;
        }

        for (unsigned i = 0; i < RBP_COMPACT / 2; ++i)
            rbp_sample_visit(p, mode, mode ? RBP_COMPACT / 2 - 1 - i : i, RBP_STATUS_ONLY);
        if (costs) {
            for (unsigned i = 0; i < RBP_DIFFERENT_COUNT / 2; ++i)
                rbp_sample_visit(p, mode, mode ? RBP_DIFFERENT_COUNT / 2 - 1 - i : i, RBP_READ_DIFFERENT);
            for (unsigned i = 0; i < RBP_SAME_COUNT / 2; ++i) {
                const unsigned index = mode ? RBP_SAME_COUNT / 2 - 1 - i : i;
                struct rbp_row *const same = &p->rows[p->count];
                rbp_sample_visit(p, mode, index, RBP_READ_SAME);
                if (TRACE.topology) {
                    /* Skip the four zero-cut pairs. The odd slots are
                       stores in the different-page schedule. */
                    const unsigned pair = 2 * (index + 4) + 1;
                    const unsigned ordinal = mode ? RBP_DIFFERENT_COUNT / 2 - 1 - pair : pair;
                    const struct rbp_row *const other = &p->rows[mode * (RBP_ROWS / 2) + RBP_COMPACT / 2 + ordinal];
                    rbp_check_page_pair(p, same, other);
                }
            }
        }
    }
}
