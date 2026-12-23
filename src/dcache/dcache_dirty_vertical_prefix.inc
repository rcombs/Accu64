#include "cpu/count_phase.h"
#include "rdp/rdp_test.h"

enum {
    DVT_SUSTAINED_ANCHOR = DWS_ANCHOR_LINE - 2,
    DVT_SUSTAINED_EDGES = 16, DVT_HALVES = 2, DVT_TERMINAL_ARMS = 2,
    DVT_250_ORIGINAL = 4, DVT_250_BEFORE = 8, DVT_250_AFTER = 9,
};

/* Select the sustained arms of DVT1 at the second and third VI edges.
   The early 250 control opens from the previous scanline. */
static const struct {
    uint8_t prefix, age;
    uint16_t gate;
} dvt_sustained_cuts[] DSV_DATA = {
    {2, 0, 24}, {3, 0, 24}, {4, 0, 24}, {6, 0, 24}, {7, 0, 24}, {8, 0, 24},
    {19, 0, 24}, {19, 1, 2560}, {7, 0, 2768}, {7, 0, 96},
};
static const struct {
    uint16_t lines;
    uint8_t gate, terminal;
} dvt_third_cuts[] DSV_DATA = {
    {248, 24, 0}, {249, 24, 0}, {250, 24, 0}, {251, 24, 0},
    {250, 12, 0}, {250, 18, 0}, {250, 30, 0}, {250, 36, 0},
    {249, 24, 1}, {250, 24, 1}, {251, 24, 1},
    {250, 24, 0}, /* Passing V control. */
};
static const uint8_t dvt_gaps[] DSV_DATA = {0, 4, 8, 16, DVP_GAP_MAX_COUNT};
enum {
    DVT_SUSTAINED_CUTS = sizeof dvt_sustained_cuts / sizeof *dvt_sustained_cuts,
    DVT_SUSTAINED_CELLS = DVT_SUSTAINED_CUTS * DVT_HALVES * DVT_TERMINAL_ARMS,
    DVT_SUSTAINED_ROWS = DVT_PASSES * MODES * DVT_SUSTAINED_CELLS,
    DVT_THIRD_CUTS = sizeof dvt_third_cuts / sizeof *dvt_third_cuts,
    DVT_THIRD_PASSING = DVT_THIRD_CUTS - 1,
    DVT_THIRD_ROWS = DVT_PASSES * DVT_HALVES * DVT_THIRD_CUTS,
    DVT_THIRD_248 = 0, DVT_THIRD_249 = 1, DVT_THIRD_250 = 2, DVT_THIRD_251 = 3,
    DVT_THIRD_249_STAMP = 8, DVT_THIRD_250_STAMP = 9, DVT_THIRD_251_STAMP = 10,
    DVT_GAP_COUNT = sizeof dvt_gaps / sizeof *dvt_gaps,
    DVT_GAP_CUTS = 2 + 3 * DVT_GAP_COUNT,
    DVT_GAP_FAR = 0, DVT_GAP_FAR_LATE = 1,
    DVT_GAP_250 = 2 + DVT_GAP_COUNT, DVT_GAP_251 = 2 + 2 * DVT_GAP_COUNT,
    DVT_GAP_CELLS = DVT_GAP_CUTS * DVT_HALVES * DVT_TERMINAL_ARMS,
    DVT_GAP_ROWS = DVT_PASSES * DVT_GAP_CELLS,
    DVT_RI_BANK = 0x10000,
    DVT_NTSC_LINE_COUNT = 2979,
};

struct dvt_sustained_row {
    struct dvt_row visit;
    struct dsv_bank bank;
    uint32_t half;
};
struct dvt_sustained_report {
    uint32_t magic, version, stride, profile, complete, expected, flags, elapsed;
    uint32_t target, victim, origin, code, first_pc, scan_hash, initial_vi[VI_REGS];
    uint32_t clock_origin, clock_valid;
    struct dvt_edge survey[DVT_PASSES][MODES][DVT_SUSTAINED_EDGES];
    struct dvt_sustained_row row[DVT_SUSTAINED_ROWS];
};
_Static_assert(offsetof(struct dvt_sustained_report, row) == 888 &&
               sizeof(struct dvt_sustained_row) == 308 &&
               (unsigned)DVT_GAP_ROWS <= DVT_SUSTAINED_ROWS &&
               DVT_PACKET_OFFSET + sizeof(struct dvt_sustained_report) <= ACCU_probe_packet_BYTES &&
               ACCU_cache_triples_live_OFFSET + sizeof(struct dsv_prefix_live) <=
                   ACCU_probe_packet_OFFSET + DVT_PACKET_OFFSET,
               "DVT1 sustained capture and live work must be disjoint");

static unsigned dvt_sustained_phase(const struct dvt_sustained_report *p,
                                    const struct dvt_sustained_row *row)
{
    const struct dsv_row *const r = &row->visit.run;
    return accu_count_phase_relative(accu_count_phase_unwrap(dsv_phase(r), r->store.sample.open,
                                                              p->clock_origin), p->clock_origin);
}

static DSV_CODE void dvt_refresh_survey(struct dvt_edge *edges)
{
    /* Independently bracket BANK changes over the first four lines.
       This visitor has no dirty train. Its results are phase evidence
       for the controls, since these reads could shift competing traffic. */
    if (!dvt_survey(edges, DWS_ANCHOR_LINE, 1))
        return;
    const uint32_t start = edges[0].hi;
    uint32_t prior_lo = TICKS_READ(), prior = *wvs_ri;
    for (unsigned i = 1; i < DVT_SUSTAINED_EDGES;) {
        const uint32_t lo = TICKS_READ(), value = *wvs_ri, hi = TICKS_READ();
        if ((prior ^ value) & DVT_RI_BANK)
            edges[i++] = (struct dvt_edge){prior_lo, hi, value};
        if (hi - start >= 4 * DVT_NTSC_LINE_COUNT)
            break;
        prior_lo = lo;
        prior = value;
    }
}

static DSV_CODE void dvt_collect_sustained(struct dvt_sustained_report *p, uint32_t *code)
{
    const bool spacing = p->profile >= DVT_GAP_FORWARD;
    const bool third = p->profile >= DVT_THIRD_FORWARD && !spacing;
    for (unsigned pass = 0; pass < DVT_PASSES; ++pass) {
        const unsigned reverse = pass ^ (p->profile & 1u);
        for (unsigned mode = 0; mode < (spacing ? 1u : MODES); ++mode) {
            const unsigned passing = spacing ? 0 : mode ^ reverse;
            const uint32_t vertical = ((uint32_t)dvt_starts[0][passing] << 16) | (DSV_PASS & 0x3ffu);
            if (!dsv_vertical_window(vertical) ||
                !dvt_survey(p->survey[pass][passing], DVT_SUSTAINED_ANCHOR, DVT_SUSTAINED_EDGES)) {
                p->flags |= BAD_VIDEO;
                return;
            }
            if (spacing)
                dvt_refresh_survey(p->survey[pass][1]);
            const unsigned cells = spacing ? DVT_GAP_CELLS
                : third ? (passing ? 1 : DVT_THIRD_PASSING) * DVT_HALVES : DVT_SUSTAINED_CELLS;
            for (unsigned i = 0; i < cells; ++i) {
                const unsigned cell = reverse ? cells - 1 - i : i;
                unsigned terminal, half, cut, gate, lines;
                unsigned age = 0, anchor = DWS_ANCHOR_LINE, gap_arm = 0;
                if (spacing) {
                    terminal = cell % DVT_TERMINAL_ARMS;
                    half = cell / DVT_TERMINAL_ARMS % DVT_HALVES;
                    cut = cell / (DVT_TERMINAL_ARMS * DVT_HALVES);
                    gate = 24;
                    lines = cut < 2 ? 248 : 249 + (cut - 2) / DVT_GAP_COUNT;
                    gap_arm = 1 + (cut < 2 ? cut * DVP_GAP_MAX_COUNT : dvt_gaps[(cut - 2) % DVT_GAP_COUNT]);
                } else if (third) {
                    cut = passing ? DVT_THIRD_PASSING : cell / DVT_HALVES;
                    half = cell % DVT_HALVES;
                    terminal = dvt_third_cuts[cut].terminal;
                    gate = dvt_third_cuts[cut].gate;
                    lines = dvt_third_cuts[cut].lines;
                } else {
                    terminal = cell % DVT_TERMINAL_ARMS;
                    half = cell / DVT_TERMINAL_ARMS % DVT_HALVES;
                    cut = cell / (DVT_TERMINAL_ARMS * DVT_HALVES);
                    gate = dvt_sustained_cuts[cut].gate;
                    anchor = cut == DVT_250_BEFORE ? DVT_SUSTAINED_ANCHOR : DWS_ANCHOR_LINE;
                    age = dvt_sustained_cuts[cut].age;
                    lines = dvt_prefixes[dvt_sustained_cuts[cut].prefix].lines[age];
                }
                struct dvt_sustained_row *const r = &p->row[p->complete++];
                *r = (struct dvt_sustained_row){.half = half, .visit = {
                    .mode = passing, .age = age, .slot = cut, .run = {
                        .type = DSV_LONG, .arm = gap_arm,
                        .store = {.visible = passing, .visit = pass, .dense = 1, .phase = age},
                    },
                }};
                /* Select the Count half relative to the guarded DPC status
                   phase. Keep Count from wrapping before the leaf opens. */
                uint32_t now;
                do {
                    now = TICKS_READ();
                } while (now > UINT32_MAX - 0x200000);
                const unsigned requested = (2 * (p->clock_origin % 3u) + half +
                                            4 * (now < p->clock_origin)) % 6;
                struct dsv_row *const run = &r->visit.run;
                dsv_measure_window(run, code, p->origin, lines,
                                   gate, anchor, vertical, requested, terminal, &r->bank);
                const struct dws_sample *const s = &run->store.sample;
                const struct dsv_bank *const bank = &r->bank;
                /* BANK can retain its parity across a line. Check the
                   observed edge's phase without inferring a grant count. */
                const uint32_t observed_bank_age = s->edge_hi - bank->edge[1];
                const uint32_t bank_lines = (observed_bank_age + DVT_NTSC_LINE_COUNT / 2) / DVT_NTSC_LINE_COUNT;
                const int32_t bank_phase = observed_bank_age - bank_lines * DVT_NTSC_LINE_COUNT;
                if (dvt_sustained_phase(p, r) != 4 + half ||
                    s->edge_hi - bank->end[1] < 2000 || s->edge_hi - bank->end[1] > 4000 ||
                    bank->end[1] - bank->end[0] > 64 || bank->edge[1] - bank->edge[0] > 128 ||
                    !bank->edge[2] || bank->end[1] - bank->edge[1] > 20000 ||
                    bank_phase < -128 || bank_phase > 128 ||
                    ((bank->edge[2] ^ bank->end[2]) & DVT_RI_BANK) ||
                    ((bank->end[2] ^ run->store.ri_before) & ~DVT_RI_BANK))
                    run->store.flags |= DWS_PHASE_ERROR;
                if (bank->next_beam[2] != s->end_beam + 2 ||
                    bank->next_beam[1] - bank->next_beam[0] > 256 ||
                    bank->sync_open - s->close > 128 || s->sync - bank->sync_open > 192 ||
                    (terminal && (run->tail.last_open - s->open >= s->close - s->open ||
                                  run->tail.last_close - run->tail.last_open > 192 ||
                                  s->close - run->tail.last_close > 128)))
                    run->store.flags |= BAD_EDGE;
                if (vi[6] != p->initial_vi[6] || vi[7] != p->initial_vi[7] || vi[8] != p->initial_vi[8] ||
                    vi[12] != p->initial_vi[12] || vi[13] != p->initial_vi[13])
                    run->store.flags |= BAD_VIDEO;
                p->flags |= run->store.flags;
                if (run->store.flags & (BAD_DEVICE | BAD_VIDEO | BAD_EDGE))
                    return;
            }
        }
    }
}

struct dvt_sustained_band { int16_t lo, hi; };
struct dvt_sustained_limits {
    struct dvt_sustained_band issue[MODES], excess;
};

/* Absolute CP0 Count limits for the ordinary arms. The displaced
   openings have their own limits because they cross 198 differently. */
static const struct dvt_sustained_limits dvt_sustained_limits[DVT_SUSTAINED_CUTS] DSV_DATA = {
    {{{5795, 5820}, {5808, 5843}}, {0, 36}},
    {{{5965, 5989}, {6008, 6043}}, {28, 67}},
    {{{6248, 6272}, {6291, 6325}}, {28, 67}},
    {{{8643, 8671}, {8686, 8722}}, {28, 67}},
    {{{8854, 8883}, {8949, 8987}}, {75, 126}},
    {{{9175, 9203}, {9233, 9268}}, {40, 81}},
    {{{18223, 18253}, {18347, 18385}}, {104, 149}},
    {{{18224, 18259}, {18400, 18442}}, {153, 204}},
    {{{8881, 8922}, {8956, 8993}}, {48, 97}},
    {{{8893, 8924}, {8950, 8988}}, {39, 82}},
};
static const struct {
    uint8_t first, next;
    struct dvt_sustained_limits limit;
} dvt_sustained_steps[] DSV_DATA = {
    {0, 1, {{{151, 187}, {180, 224}}, {15, 53}}},
    {1, 2, {{{267, 299}, {262, 304}}, {-19, 20}}},
    {3, 4, {{{192, 231}, {241, 284}}, {28, 72}}},
    {4, 5, {{{300, 340}, {257, 306}}, {-66, -14}}},
};
static const uint8_t dvt_sustained_closing_line[DVT_SUSTAINED_CUTS] DSV_DATA = {
    194, 196, 196, 196, 198, 198, 204, 206, 196, 198,
};

static const struct dvt_sustained_row *dvt_sustained_arm(const struct dvt_sustained_report *p,
                                                        unsigned pass, unsigned mode, unsigned cut,
                                                        unsigned half, unsigned terminal)
{
    const unsigned reverse = pass ^ (p->profile == DVT_SUSTAINED_REVERSE);
    const unsigned cell = (cut * DVT_HALVES + half) * DVT_TERMINAL_ARMS + terminal;
    const unsigned offset = reverse ? DVT_SUSTAINED_CELLS - 1 - cell : cell;
    return &p->row[(pass * MODES + (mode ^ reverse)) * DVT_SUSTAINED_CELLS + offset];
}

static bool dvt_sustained_match(const struct dvt_sustained_report *p,
                                const struct dvt_sustained_row *const *arms, unsigned count)
{
    uint32_t lo = 0, hi = UINT32_MAX;
    const unsigned phase = dvt_sustained_phase(p, arms[0]);
    for (unsigned i = 0; i < count; ++i) {
        const struct dws_sample *const s = &arms[i]->visit.run.store.sample;
        if (dvt_sustained_phase(p, arms[i]) != phase || s->beam != arms[0]->visit.run.store.sample.beam)
            return false;
        const uint32_t youngest = s->open - s->edge_hi, oldest = s->open - s->edge_lo;
        lo = youngest > lo ? youngest : lo;
        hi = oldest < hi ? oldest : hi;
    }
    return lo <= hi;
}

static void dvt_sustained_window(const struct dvt_sustained_row *r, const struct dvt_edge *lines,
                                 uint32_t bound[2])
{
    const struct dvt_edge *const first = &lines[0], *const last = &lines[DVT_SUSTAINED_EDGES - 1];
    const unsigned periods = DVT_SUSTAINED_EDGES - 1;
    const unsigned steps = (r->bank.next_beam[2] - 198) / 2;
    bound[0] = r->bank.next_beam[0] - ((last->hi - first->lo) * steps + periods - 1) / periods;
    bound[1] = r->bank.next_beam[1] - (last->lo - first->hi) * steps / periods;
}

static bool dvt_sustained_crossing(const struct dvt_sustained_row *r, const struct dvt_edge *lines, bool before)
{
    const struct dsv_row *const run = &r->visit.run;
    const struct dws_sample *const s = &run->store.sample;
    uint32_t edge[2];
    if (r->bank.next_beam[2] < 198)
        return before;
    dvt_sustained_window(r, lines, edge);
    if (before)
        return (int32_t)(edge[0] - s->close) > 0 && (int32_t)(edge[0] - s->sync) > 0 &&
               (!r->bank.terminal || (int32_t)(edge[0] - run->tail.last_close) > 0);
    return (int32_t)(s->close - edge[1]) > 0 && (int32_t)(r->bank.sync_open - edge[1]) > 0 &&
           (!r->bank.terminal || (int32_t)(run->tail.last_open - edge[1]) > 0);
}

static void dvt_sustained_bounds(const struct dvt_sustained_limits *limit, int32_t empty, int32_t passing)
{
    accu_timing_in_range(empty, limit->issue[0].lo, limit->issue[0].hi);
    accu_timing_in_range(passing, limit->issue[1].lo, limit->issue[1].hi);
    accu_timing_in_range(passing - empty, limit->excess.lo, limit->excess.hi);
}

static DSV_CODE void dvt_score_sustained(struct dvt_sustained_report *p)
{
    for (unsigned pass = 0; pass < DVT_PASSES; ++pass)
        for (unsigned half = 0; half < DVT_HALVES; ++half) {
            const struct dvt_sustained_row *plain[DVT_SUSTAINED_CUTS][MODES];
            int32_t issue[DVT_SUSTAINED_CUTS][MODES];
            for (unsigned cut = 0; cut < DVT_SUSTAINED_CUTS; ++cut) {
                const struct dvt_sustained_row *arms[MODES * DVT_TERMINAL_ARMS];
                for (unsigned mode = 0; mode < MODES; ++mode)
                    for (unsigned terminal = 0; terminal < DVT_TERMINAL_ARMS; ++terminal)
                        arms[mode * DVT_TERMINAL_ARMS + terminal] =
                            dvt_sustained_arm(p, pass, mode, cut, half, terminal);
                if (!dvt_sustained_match(p, arms, MODES * DVT_TERMINAL_ARMS)) {
                    p->flags |= DWS_PHASE_ERROR;
                    return;
                }
                for (unsigned mode = 0; mode < MODES; ++mode) {
                    const struct dvt_sustained_row *const first = arms[mode * DVT_TERMINAL_ARMS];
                    plain[cut][mode] = first;
                    issue[cut][mode] = dws_issue(&first->visit.run.store);
                    for (unsigned terminal = 0; terminal < DVT_TERMINAL_ARMS; ++terminal) {
                        const struct dvt_sustained_row *const r = arms[mode * DVT_TERMINAL_ARMS + terminal];
                        const struct dws_sample *const s = &r->visit.run.store.sample;
                        const unsigned line = dvt_sustained_closing_line[cut];
                        const bool adjacent = !mode && (cut == DVT_250_ORIGINAL || cut == 7);
                        if (s->end_beam != line && !(adjacent && s->end_beam == line - 2))
                            p->flags |= BAD_EDGE;
                        accu_timing_in_range(s->sync - r->bank.sync_open, 0, 8);
                        if (terminal)
                            accu_timing_in_range(dws_issue(&r->visit.run.store) - issue[cut][mode], -21, 21);
                        if (cut >= DVT_250_BEFORE &&
                            !dvt_sustained_crossing(r, p->survey[pass][mode], cut == DVT_250_BEFORE))
                            p->flags |= BAD_EDGE;
                    }
                }
                dvt_sustained_bounds(&dvt_sustained_limits[cut], issue[cut][0], issue[cut][1]);
            }
            for (unsigned i = 0; i < sizeof dvt_sustained_steps / sizeof *dvt_sustained_steps; ++i) {
                const unsigned a = dvt_sustained_steps[i].first, b = dvt_sustained_steps[i].next;
                const struct dvt_sustained_row *const arms[] = {plain[a][0], plain[a][1], plain[b][0], plain[b][1]};
                if (!dvt_sustained_match(p, arms, 4)) {
                    p->flags |= DWS_PHASE_ERROR;
                    return;
                }
                dvt_sustained_bounds(&dvt_sustained_steps[i].limit,
                                     issue[b][0] - issue[a][0], issue[b][1] - issue[a][1]);
            }
            /* Move the same 250 allocations past the edge. Grade the
               closing cost of each arm independently of the contrast. */
            accu_timing_in_range(issue[DVT_250_AFTER][0] - issue[DVT_250_ORIGINAL][0], 21, 61);
            accu_timing_in_range(issue[DVT_250_AFTER][1] - issue[DVT_250_ORIGINAL][1], -25, 25);
        }
}

static DSV_CODE void dvt_score_third(struct dvt_sustained_report *p)
{
    const struct dvt_sustained_row *rows[DVT_PASSES][DVT_HALVES][DVT_THIRD_CUTS];
    for (unsigned i = 0; i < p->complete; ++i) {
        const struct dvt_sustained_row *const r = &p->row[i];
        const struct dws_sample *const s = &r->visit.run.store.sample;
        rows[r->visit.run.store.visit][r->half][r->visit.slot] = r;
        accu_timing_in_range(s->sync - r->bank.sync_open, 0, 8);
    }

    for (unsigned pass = 0; pass < DVT_PASSES; ++pass)
        for (unsigned half = 0; half < DVT_HALVES; ++half) {
            const struct dvt_sustained_row *const *r = rows[pass][half];
            const struct dvt_sustained_row *const same_gate[] = {
                r[DVT_THIRD_248], r[DVT_THIRD_249], r[DVT_THIRD_250], r[DVT_THIRD_251],
                r[DVT_THIRD_249_STAMP], r[DVT_THIRD_250_STAMP], r[DVT_THIRD_251_STAMP],
                r[DVT_THIRD_PASSING],
            };
            if (!dvt_sustained_match(p, same_gate, sizeof same_gate / sizeof *same_gate)) {
                p->flags |= DWS_PHASE_ERROR;
                return;
            }
            const struct dvt_edge *const empty = p->survey[pass][0];
            if (!dvt_sustained_crossing(r[DVT_THIRD_248], empty, true) ||
                !dvt_sustained_crossing(r[DVT_THIRD_251], empty, false))
                p->flags |= BAD_EDGE;

            const int32_t first = dws_issue(&r[DVT_THIRD_248]->visit.run.store);
            const int32_t last = dws_issue(&r[DVT_THIRD_251]->visit.run.store);
            accu_timing_in_range(first, 8784, 8812);
            accu_timing_in_range(last, 8926, 8961);
            accu_timing_in_range(last - dws_issue(&r[DVT_THIRD_250]->visit.run.store), 60, 88);
            const struct dvt_sustained_band passing = dvt_sustained_limits[DVT_250_ORIGINAL].issue[1];
            accu_timing_in_range(dws_issue(&r[DVT_THIRD_PASSING]->visit.run.store), passing.lo, passing.hi);

            /* The stamps bracket acceptance of the store. A bracket can
               straddle CURRENT 198 even when its length is repeatable. */
            for (unsigned stamp = DVT_THIRD_249_STAMP; stamp <= DVT_THIRD_251_STAMP; ++stamp) {
                const struct dsv_row *const witness = &r[stamp]->visit.run;
                const struct dsv_row *const ordinary = &r[DVT_THIRD_249 + stamp - DVT_THIRD_249_STAMP]->visit.run;
                const bool crossing = stamp == DVT_THIRD_251_STAMP;
                accu_timing_in_range(witness->tail.last_close - witness->tail.last_open,
                                     crossing ? 58 : 25, crossing ? 85 : 43);
                accu_timing_in_range(dws_issue(&witness->store) - dws_issue(&ordinary->store), -18, 18);
            }
        }
}

static DSV_CODE void dvt_score_spacing(struct dvt_sustained_report *p)
{
    const struct dvt_sustained_row *pair[DVT_PASSES][DVT_GAP_CUTS][DVT_HALVES][DVT_TERMINAL_ARMS];
    for (unsigned i = 0; i < p->complete; ++i) {
        const struct dvt_sustained_row *const r = &p->row[i];
        pair[r->visit.run.store.visit][r->visit.slot][r->half][r->bank.terminal] = r;
    }
    for (unsigned pass = 0; pass < DVT_PASSES; ++pass)
        for (unsigned cut = 0; cut < DVT_GAP_CUTS; ++cut)
            for (unsigned half = 0; half < DVT_HALVES; ++half) {
                const struct dvt_sustained_row *const *arms = pair[pass][cut][half];
                if (!dvt_sustained_match(p, arms, DVT_TERMINAL_ARMS)) {
                    p->flags |= DWS_PHASE_ERROR;
                    return;
                }
                for (unsigned terminal = 0; terminal < DVT_TERMINAL_ARMS; ++terminal)
                    accu_timing_in_range(arms[terminal]->visit.run.store.sample.sync - arms[terminal]->bank.sync_open,
                                         0, 8);
                const struct dsv_tail *const t = &arms[1]->visit.run.tail;
                const int32_t last = t->last_close - t->last_open;
                /* Retain the qualified zero-gap ordinal. At +32 Count
                   the 250th SW can finish on either side of the hold. */
                if (cut == DVT_GAP_FAR || cut == DVT_GAP_250)
                    accu_timing_in_range(last, 25, 43);
                else if (cut == DVT_GAP_FAR_LATE)
                    accu_timing_in_range(last, 19, 34);
                else if (cut == DVT_GAP_251)
                    accu_timing_in_range(last, 58, 85);
                else if (cut == DVT_GAP_251 + DVT_GAP_COUNT - 1) {
                    const struct dvt_sustained_row *const *base = pair[pass][DVT_GAP_251][half];
                    const struct dvt_sustained_row *const matched[] = {base[0], base[1], arms[0], arms[1]};
                    if (!dvt_sustained_match(p, matched, 4)) {
                        p->flags |= DWS_PHASE_ERROR;
                        return;
                    }
                    /* The long hold absorbs the NOP delay. Compare the
                       ordinary closes separately from the stamped SW. */
                    const struct dsv_tail *const original = &base[1]->visit.run.tail;
                    accu_timing_in_range(last - (int32_t)(original->last_close - original->last_open), -44, -21);
                    accu_timing_in_range((int32_t)dws_issue(&arms[0]->visit.run.store) -
                                         (int32_t)dws_issue(&base[0]->visit.run.store), -16, 16);
                }
            }
}

static DSV_CODE void dvt_run_sustained(struct accu_result *result, unsigned profile)
{
    if (get_tv_type() != TV_NTSC || get_memory_size() < 0x700000) {
        accu_skip(result, get_tv_type() != TV_NTSC ? ACCU_SKIP_TV_REGION : ACCU_SKIP_EXPANSION);
        return;
    }
    if (!accu_probe_claim_ai_video(result))
        return;
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    struct dvt_sustained_report *const p = UncachedAddr((uint8_t *)ACCU_SCRATCH(probe_packet) + DVT_PACKET_OFFSET);
    uint32_t *const code = (void *)ACCU_SCRATCH(cache_probe_arena);
    uint32_t *const screen = &regions[0].words[SCREEN_OFFSET / 4];
    memset(p, 0, offsetof(struct dvt_sustained_report, row));
    p->magic = DVT_MAGIC;
    p->version = 2;
    p->stride = sizeof(struct dvt_sustained_row);
    p->profile = profile;
    const bool spacing = profile >= DVT_GAP_FORWARD;
    p->expected = spacing ? DVT_GAP_ROWS
        : profile >= DVT_THIRD_FORWARD ? DVT_THIRD_ROWS : DVT_SUSTAINED_ROWS;
    p->elapsed = TICKS_READ();
    p->target = LOW_REGION + DWS_TARGET_OFFSET;
    p->victim = LOW_REGION + DWS_VICTIM_OFFSET;
    p->origin = PhysicalAddr(screen);
    p->code = (uintptr_t)code;
    p->first_pc = p->code + 4 * (spacing ? dvp_gap_loop - dvp_gap_image : dvp_loop - dvp_image);
    p->scan_hash = dws_fill_scanout(screen);

    uint32_t origin = 0, setup[VI_REGS];
    if (drain_empty_ai() && accu_probe_quiet_ntsc_video()) {
        p->clock_valid = accu_rdp_entry_phase(&origin);
        p->clock_origin = p->clock_valid ? origin : 0;
        if (configure_vi_at(setup, p->origin)) {
            for (unsigned i = 0; i < VI_REGS; ++i)
                p->initial_vi[i] = setup[i];
            dvt_collect_sustained(p, code);
        } else {
            p->flags |= BAD_VIDEO;
        }
    } else {
        p->flags |= BAD_DEVICE;
    }

    if (!p->clock_valid)
        p->flags |= DWS_PHASE_ERROR;
    if (dws_scanout_hash(screen) != p->scan_hash)
        p->flags |= BAD_DATA;
    if (p->complete != p->expected)
        p->flags |= BAD_EDGE;
    if (!p->flags) {
        if (spacing)
            dvt_score_spacing(p);
        else if (profile >= DVT_THIRD_FORWARD)
            dvt_score_third(p);
        else
            dvt_score_sustained(p);
    }
    p->elapsed = TICKS_READ() - p->elapsed;
    accu_probe_capture(DSV_ID, p, offsetof(struct dvt_sustained_report, row) + p->complete * sizeof(struct dvt_sustained_row));
    accu_exact(result, p->flags, 0);
}
