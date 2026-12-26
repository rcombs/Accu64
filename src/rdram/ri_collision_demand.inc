/* The demand takes the place of the RCS1 shot. No RI or VI access sits
   between the late row prime and the dependent use of the demand word. */
enum { RCD_SAME_PAGE = 4, RCD_OTHER_PAGE, RCD_BRANCH_SAME_PAGE, RCD_BRANCH_OTHER_PAGE,
       RCD_MAGIC = 0x52434431 /* RCD1 */ };
enum { RCD_WORD, RCD_LINE, RCD_HIT, RCD_KINDS };
enum { RCD_BAD_TIMING = 32 };
enum { RCD_BRANCH_LOAD = 1, RCD_SLOT_LOAD = 2, RCD_BEQ = 4, RCD_BRANCH_CASES = 8,
       RCD_BRANCH_PHASES = 6, RCD_QUIET_OFFSET = -144, RCD_BRANCH_TEMPLATE_WORDS = 3,
       RCD_BRANCH_VISITS = 2 * RCD_BRANCH_PHASES * 2 * RCD_KINDS * RCD_BRANCH_CASES };
#define RCD_PRIME_WORD UINT32_C(0xeb130c6d)

static const int16_t demand_offsets[] = {
    -144, -52, -44, -36, -30, -26, -24, -22, -20, -18, -16, -14, -12, -10, -8, -6,
    -4, -2, 0, 2, 4, 6, 8, 10, 12, 14, 16, 18, 20, 22, 24, 26, 28, 30, 32, 36,
    40, 44, 52, 64, 144,
};

enum { RCD_VISITS = ARRAY_COUNT(demand_offsets) * RCD_KINDS * 2 * 2 };

struct demand_trace {
    struct read pre[RCS_PRE_COUNT], post[RCS_POST_COUNT], confirm[2];
    uint32_t stamp[6];
    struct read prime;
    uint32_t value, tag_before, tag_after, edge, stage, origin, phase, port, bank;
    int32_t offset;
    uint32_t kind, prime_port;
};

struct demand_visit {
    struct demand_trace trace;
    int32_t edge_lo, edge_hi;
    uint32_t clocks, errors;
};

struct branch_visit {
    struct demand_visit demand;
    uint32_t slot_value, variant;
};

struct demand_packet {
    uint32_t magic, version, profile, expected, count, errors, duration, ri, ri_after, select;
    uint32_t code, load_pc, origin, control, h_start, v_start, h_sync, v_sync, leap;
    union {
        struct demand_visit rows[RCD_VISITS];
        struct branch_visit branches[RCD_BRANCH_VISITS];
    };
};

extern const uint32_t rcd_sampler[], rcd_load[];
extern const uint32_t rdb_sampler[], rdb_load[], rdb_branch[], rdb_branches[], rdb_slots[];
_Static_assert(sizeof(struct demand_trace) == 192 && sizeof(struct demand_visit) == 208 &&
               sizeof(struct branch_visit) == 216 && offsetof(struct branch_visit, slot_value) == RCD_SLOT_VALUE &&
               offsetof(struct demand_trace, post) == RCD_POST &&
               offsetof(struct demand_trace, confirm) == RCD_CONFIRM &&
               offsetof(struct demand_trace, stamp) == RCD_STAMP &&
               offsetof(struct demand_trace, prime) == RCD_PRIME &&
               offsetof(struct demand_trace, tag_before) == RCD_TAG_BEFORE &&
               offsetof(struct demand_trace, edge) == RCD_EDGE &&
               offsetof(struct demand_trace, origin) == RCD_ORIGIN &&
               offsetof(struct demand_trace, kind) == RCD_KIND &&
               offsetof(struct demand_trace, prime_port) == RCD_PRIME_PORT &&
               offsetof(struct demand_packet, rows) == 76 &&
               sizeof(struct demand_packet) <= ACCU_probe_packet_BYTES, "RCD1 wire layout and capacity");
_Static_assert(RCD_BYTES <= ACCU_grant_release_code_BYTES && RCD_HIT == 2 &&
               (RCS_DATA & 0x1ffff800) == (RCD_SAME_PRIME & 0x1ffff800) &&
               (RCS_DATA & 0x1ffff800) + 0x800 == (RCD_OTHER_PRIME & 0x1ffff800),
               "RCD1 copied sampler and 2 KiB prime placements");

/* Intersect each BANK bracket transported to the demand opportunity.
   An absent update can leave a later slot empty, so assign the ordinal
   with Count rather than assuming that every transition was visible. */
static bool demand_edge(volatile struct demand_visit *v, uint32_t ri, int period, int first_post)
{
    const volatile struct demand_trace *const s = &v->trace;
    int lo = -128, hi = 128, previous = -16;
    const volatile struct read *earlier = NULL;
    for (unsigned i = 0; i < RCS_PRE_COUNT + RCS_POST_COUNT; ++i) {
        const volatile struct read *const e = i < RCS_PRE_COUNT ? &s->pre[i] : &s->post[i - RCS_PRE_COUNT];
        const int after = (int32_t)(e->hi - s->edge);
        const int slot = after < 0 ? (after - period / 2) / period : (after + period / 2) / period;
        const bool target = !slot && i >= RCS_PRE_COUNT && !first_post;
        if (!ri_metadata(e->value, ri) || e->hi - e->lo == 0 || (!target && e->hi - e->lo >= 160) ||
                slot <= previous || (i < RCS_PRE_COUNT ? slot >= 0 : slot < first_post) ||
                (earlier && i != RCS_PRE_COUNT && !((earlier->value ^ e->value) & BANK)))
            return false;
        /* A late toggle in the test opportunity is itself an outcome.
           It supplies no independent constraint on that opportunity. */
        if (!target) {
            const int margin = 2 * (slot < 0 ? -slot : slot);
            const int lower = (int32_t)(e->lo - s->edge) - slot * period - margin;
            const int upper = after - slot * period + margin;
            if (lower > lo)
                lo = lower;
            if (upper < hi)
                hi = upper;
        }
        earlier = e;
        previous = slot;
    }
    v->edge_lo = lo;
    v->edge_hi = hi;
    return lo <= hi;
}

static unsigned grade_demand(volatile struct demand_visit *v, uint32_t ri, uintptr_t data)
{
    const volatile struct demand_trace *const s = &v->trace;
    if (!s->stage)
        return BAD_TRACE;
    unsigned errors = 0;
    const uint32_t valid_tag = ((data & 0x1ffff000) >> 4) | 0xc0;
    const uint32_t tag_mask = 0x0fffffc0;
    if ((s->kind == RCD_HIT ? (s->tag_before & tag_mask) != valid_tag : (s->tag_before & 0xc0) != 0) ||
            (s->kind == RCD_WORD ? s->tag_after != s->tag_before : (s->tag_after & tag_mask) != valid_tag))
        errors |= BAD_TAG;
    if ((s->port == RI_REFRESH ? !ri_metadata(s->value, ri) : s->value != DATA_WORD) ||
            s->prime.value != RCD_PRIME_WORD)
        errors |= BAD_VALUE;

    if ((s->pre[0].value & BANK) != s->bank || !demand_edge(v, ri, RCS_PERIOD, 2) ||
            s->prime.lo - (s->edge - RCD_PRIME_LEAD) > 12 || s->prime.hi - s->prime.lo > 32 ||
            s->stamp[2] - s->prime.hi > 512 || s->stamp[2] - s->prime.hi < 96)
        errors |= BAD_TRACE;
    for (unsigned i = 0; i < 2; ++i) {
        const volatile struct read *const e = &s->confirm[i];
        if (!ri_metadata(e->value, ri) || e->lo - (s->edge + RCS_CONFIRM_AGE + i * RCS_PERIOD) > 16 ||
                e->hi - e->lo == 0 || e->hi - e->lo > 32)
            errors |= BAD_TRACE;
    }
    uint32_t clocks;
    if (!accu_count_phase_cycles(s->stamp, &clocks) || clocks > 192 ||
            s->stamp[2] - (s->edge + s->offset) > 5 ||
            (2 * ((s->stamp[2] - s->origin) % 3) + s->stamp[1] - s->stamp[0] - 1) != s->phase)
        errors |= BAD_PHASE;
    else
        v->clocks = clocks;
    return errors;
}

static void prepare_demand(volatile struct demand_trace *s, uint32_t origin, unsigned kind,
                           unsigned bank, int offset, unsigned phase, uint32_t prime)
{
    s->kind = kind;
    s->port = kind == RCD_WORD ? RCS_DATA | 0x20000000 : RCS_DATA;
    s->prime_port = prime;
    s->origin = origin;
    s->phase = phase;
    s->bank = bank * BANK;
    s->offset = offset;
}

static void run_demand(volatile struct demand_packet *p, unsigned kind, unsigned bank, int offset,
                       unsigned phase, uint32_t prime)
{
    volatile struct demand_visit *const v = &p->rows[p->count++];
    prepare_demand(&v->trace, p->origin, kind, bank, offset, phase, prime);
    ((void (*)(volatile struct demand_trace *, void *))CODE)(&v->trace, CODE);
    v->errors = grade_demand(v, p->ri, RCS_DATA);
    p->errors |= v->errors;
}

static int demand_issue(const volatile struct demand_trace *s)
{
    const uint32_t half = s->stamp[1] - s->stamp[0] - 1;
    return 2 * (int32_t)(s->stamp[2] - s->edge) + (int)half + 1;
}

#include "ri_collision_branch.inc"

static void score_demand_timing(struct accu_result *result, volatile struct demand_packet *p)
{
    const bool displaced = p->profile == RCD_OTHER_PAGE;
    const int quiet[] = {displaced ? 45 : 37, displaced ? 46 : 39, 5};
    for (unsigned i = 0; i < p->count; i += RCD_KINDS) {
        volatile struct demand_visit *const first = &p->rows[i];
        const bool reverse = first->trace.kind == RCD_HIT;
        volatile struct demand_visit *const word = &first[reverse ? 2 : 0];
        volatile struct demand_visit *const line = &first[1];
        const volatile struct demand_visit *const hot = &first[reverse ? 0 : 2];
        const int offset = word->trace.offset;
        accu_timing_check(result, hot->clocks, quiet[RCD_HIT], quiet[RCD_HIT]);
        if (offset <= -44 || offset >= 44) {
            accu_timing_check(result, word->clocks, quiet[RCD_WORD], quiet[RCD_WORD]);
            accu_timing_check(result, line->clocks, quiet[RCD_LINE], quiet[RCD_LINE]);
        } else if (offset >= 20 && offset <= 28) {
            const int word_open = demand_issue(&word->trace);
            const int line_open = demand_issue(&line->trace);
            const int word_lo = word_open - 2 * word->edge_hi - 1, word_hi = word_open - 2 * word->edge_lo;
            const int line_lo = line_open - 2 * line->edge_hi - 1, line_hi = line_open - 2 * line->edge_lo;
            if (word_lo <= 0 || line_lo <= 0 || word_lo > line_hi || line_lo > word_hi) {
                p->errors |= BAD_PHASE;
                word->errors |= BAD_PHASE;
                line->errors |= BAD_PHASE;
                accu_exact(result, p->errors, 0);
                return;
            }
            /* Both apertures are past the edge and still in the delay
               ramp. A later issue spends correspondingly fewer clocks
               waiting. Add the realized issue age to the excess over
               each arm's quiet cost and compare the two release ages. */
            const int word_release = word_open + (int)word->clocks - quiet[RCD_WORD];
            const int line_release = line_open + (int)line->clocks - quiet[RCD_LINE];
            accu_timing_check(result, word_release, 73, 88);
            accu_timing_check(result, line_release, 73, 88);
            accu_timing_check(result, line_release - word_release, -7, 7);
        }
    }
    if (accu_outside(result))
        p->errors |= RCD_BAD_TIMING;
}

static void ri_collision_demand(struct accu_result *result, unsigned profile)
{
    accu_probe_save_video();
    accu_on_cleanup(accu_probe_restore_video);
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    const uint32_t start = TICKS_READ();
    const bool branches = profile >= RCD_BRANCH_SAME_PAGE;
    const uint32_t prime = profile == RCD_SAME_PAGE || profile == RCD_BRANCH_SAME_PAGE ?
                           RCD_SAME_PRIME : RCD_OTHER_PRIME;
    const size_t stride = branches ? sizeof(struct branch_visit) : sizeof(struct demand_visit);
    const unsigned visits = branches ? RCD_BRANCH_VISITS : RCD_VISITS;
    const uint32_t *const sampler = branches ? rdb_sampler : rcd_sampler;
    const uint32_t *const load = branches ? rdb_load : rcd_load;
    accu_probe_clear_buffers(PACKET, offsetof(struct demand_packet, rows) + visits * stride);
    volatile struct demand_packet *const p = UncachedAddr(PACKET);
    p->magic = RCD_MAGIC;
    p->version = branches ? 2 : 1;
    p->profile = profile;
    p->expected = visits;
    p->ri = refresh_read(RI_REFRESH);
    p->select = refresh_read(RI_SELECT);
    p->code = (uintptr_t)CODE;
    p->load_pc = p->code + 4 * (load - sampler);
    uint32_t origin;
    if (!(p->ri & ENABLE) || !accu_probe_quiet_ntsc_video() || !accu_rdp_entry_phase(&origin)) {
        p->errors |= BAD_SETUP;
        goto done;
    }
    p->origin = origin;
    volatile const uint32_t *const vi = (void *)0xa4400000;
    p->control = vi[0];
    p->h_start = vi[9];
    p->v_start = vi[10];
    p->h_sync = vi[7];
    p->v_sync = vi[6];
    p->leap = vi[8];
    if (p->control || p->h_start || p->v_start != 0x03ff0000 ||
            p->h_sync != 3093 || p->v_sync != 525 || p->leap != 0x0c150c15) {
        p->errors |= BAD_SETUP;
        goto done;
    }

    data_cache_hit_writeback_invalidate((void *)RCS_DATA, 16);
    data_cache_hit_writeback_invalidate(CachedAddr((void *)prime), 16);
    refresh_write(RCS_DATA | 0x20000000, DATA_WORD);
    refresh_write(prime, RCD_PRIME_WORD);
    accu_install_code(CODE, sampler, RCD_BYTES);
    if (branches)
        run_branch_matrix(p, prime);
    else
        for (unsigned pass = 0; pass < 2; ++pass)
            for (unsigned i = 0; i < ARRAY_COUNT(demand_offsets); ++i) {
                const unsigned slot = pass ? ARRAY_COUNT(demand_offsets) - 1 - i : i;
                for (unsigned polarity = 0; polarity < 2; ++polarity)
                    for (unsigned j = 0; j < RCD_KINDS; ++j) {
                        const unsigned kind = pass ^ (slot & 1) ? RCD_KINDS - 1 - j : j;
                        run_demand(p, kind, polarity ^ pass, demand_offsets[slot], 3 * pass, prime);
                    }
            }
    if (refresh_read(RCS_DATA | 0x20000000) != DATA_WORD || refresh_read(prime) != RCD_PRIME_WORD)
        p->errors |= BAD_VALUE;

done:
    p->ri_after = refresh_read(RI_REFRESH);
    p->duration = TICKS_READ() - start;
    if (p->count != p->expected || !ri_metadata(p->ri_after, p->ri) ||
            p->select != refresh_read(RI_SELECT) || accu_refresh_devices_busy())
        p->errors |= BAD_SETUP;
    accu_exact(result, p->errors, 0);
    if (!p->errors) {
        if (branches)
            score_branch_matrix(result, p);
        else
            score_demand_timing(result, p);
    }
    accu_probe_capture(ID, (const void *)p, offsetof(struct demand_packet, rows) + p->count * stride);
}
