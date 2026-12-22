enum {
    RZB_ID = 2480, RZB_MAGIC = 0x525a4231, /* RZB1 */
    RZB_PHASES = 5, RZB_CUTS = 3, RZB_ENDPOINTS = 2,
    RZB_EDGE_ARMS = RZB_PHASES * RZB_ENDPOINTS * RZB_CUTS,
    RZB_EQUAL = RZB_EDGE_ARMS, RZB_SLOPE = RZB_EQUAL + RZB_PHASES,
    RZB_PITCH = RZB_SLOPE + 1, RZB_LENGTH = RZB_PITCH + 2, RZB_ARMS = RZB_LENGTH + 6,
};
static const uint8_t rzb_left[RZB_PHASES] = {48, 52, 60, 64, 76};
static const uint8_t rzb_compact[] = {RZB_EQUAL, RZB_EQUAL + 1, RZB_EQUAL + 3};
enum { RZB_COMPACT_ARMS = sizeof rzb_compact / sizeof *rzb_compact };
_Static_assert(RZB_ARMS * PLACEMENTS * OBSERVERS * VISITS <= MAX_ROWS, "RZB1 packet capacity");

static struct draw_pass rzb_pass(unsigned variant)
{
    struct draw_pass pass = {.footprint = {rzb_left[0], 12, 32, 32}, .pitch = WIDTH,
                             .draws = 8, .texture = 0, .straight = true};
    if (variant < RZB_EQUAL) {
        const unsigned phase = variant / (RZB_ENDPOINTS * RZB_CUTS);
        const unsigned boundary = variant / RZB_CUTS % RZB_ENDPOINTS;
        /* Row 0 addresses: 32 + 2x modulo 64 on both images.
           Right edges 96 and 112 reach a 32-only and a 64-byte
           boundary in the next 64-byte block. */
        const unsigned right = 95 + boundary * 16 + variant % RZB_CUTS;
        pass.footprint.x = rzb_left[phase];
        pass.footprint.width = right - pass.footprint.x;
    } else if (variant < RZB_SLOPE) {
        pass.footprint.x = rzb_left[variant - RZB_EQUAL];
    } else if (variant == RZB_SLOPE || variant >= RZB_LENGTH + 3) {
        pass.footprint = shapes[0];
        pass.straight = false;
    } else if (variant < RZB_LENGTH) {
        pass.footprint.x = rzb_left[variant == RZB_PITCH ? 0 : 3];
        pass.pitch = WIDE_PITCH;
    }

    if (variant >= RZB_LENGTH) {
        static const uint8_t lengths[] = {1, 2, 16};
        pass.draws = lengths[(variant - RZB_LENGTH) % 3];
    }
    return pass;
}

static void rzb_trials(struct packet *p)
{
    const bool full = p->profile == FULL;
    const unsigned arms = full ? RZB_ARMS * PLACEMENTS * OBSERVERS : RZB_COMPACT_ARMS;
    const unsigned visits = full ? VISITS : 1;
    const struct row *references[RZB_ARMS] = {0};
    p->expected = visits * arms;
    for (unsigned visit = 0; visit < visits; ++visit)
        for (unsigned i = 0; i < arms; ++i) {
            const unsigned index = visit ? arms - 1 - i : i;
            struct row *const r = &p->row[p->count++];
            *r = (struct row){.visit = visit};
            if (full) {
                r->treatment = index / (PLACEMENTS * OBSERVERS);
                r->place = index / OBSERVERS % PLACEMENTS;
                r->observer = index % OBSERVERS;
            } else {
                r->treatment = rzb_compact[index];
                r->observer = IRQ;
            }
            const struct draw_pass pass = rzb_pass(r->treatment);
            r->flags = measure(r, &pass, 0, 0);
            const struct row **const ref = &references[r->treatment];
            if (!*ref)
                *ref = r;
            if (r->command_hash != (*ref)->command_hash || r->color_hash != (*ref)->color_hash ||
                r->z_hash != (*ref)->z_hash || r->paint_count != (*ref)->paint_count || r->z_count != (*ref)->z_count)
                r->flags |= BAD_HASH;
            p->flags |= r->flags;
            if (r->flags & (BAD_SETUP | BAD_BEAM | BAD_OFFER | BAD_DP))
                return;
        }
}

/* Independent raw DP interrupt visits keep the two-scout calibration.
   Four console boots bound the CURRENT observations. Keep one extra
   64-Count poll per CURRENT endpoint for the observed phase variability. */
#include "rdp_retained_z_boundary_bands.inc"

/* Keep a reference at the span boundary. Crossing it can change which depth
 * values are available for reuse by the next span. */
static int rzb_control(unsigned variant)
{
    if (variant < RZB_EQUAL)
        return variant % RZB_CUTS ? (int)variant - 1 : -1;
    if (variant == RZB_EQUAL || variant == RZB_SLOPE)
        return RZB_LENGTH + (variant == RZB_EQUAL ? 1 : 4);
    if (variant < RZB_SLOPE)
        return variant == RZB_EQUAL + 3 ? RZB_EQUAL : RZB_EQUAL + 3;
    if (variant < RZB_LENGTH)
        return RZB_EQUAL + (variant == RZB_PITCH + 1 ? 3 : 0);

    const unsigned step = (variant - RZB_LENGTH) % 3;
    if (step == 1)
        return variant - 1;
    if (step == 2)
        return variant < RZB_LENGTH + 3 ? RZB_EQUAL : RZB_SLOPE;
    return -1;
}

static bool rzb_score(const struct packet *p)
{
    const struct row *cells[VISITS][RZB_ARMS][PLACEMENTS][OBSERVERS] = {0};
    for (unsigned i = 0; i < p->count; ++i) {
        const struct row *const r = &p->row[i];
        cells[r->visit][r->treatment][r->place][r->observer] = r;
    }
    bool matched = true;
    for (unsigned i = 0; i < p->count; ++i) {
        const struct row *const r = &p->row[i];

        const unsigned form = r->treatment, place = r->place, port = r->observer;
        const struct signed_window bounds = rzb_absolute[form][place][port];
        const struct signed_window observed = elapsed(&r->sample);
        accu_timing_overlaps(observed.lo, observed.hi, bounds.lo, bounds.hi);
        const int control = rzb_control(form);
        if (control >= 0 && (p->profile == FULL || form != RZB_EQUAL)) {
            const struct row *const prior = cells[r->visit][control][place][port];
            const struct signed_window d = rzb_delta[form][place][port];
            matched &= prior && score_delta(prior, r, d.lo, d.hi);
        }

        if (p->profile == FULL && port == IRQ) {
            const struct row *const prior = cells[r->visit][form][place][FETCH];
            const struct signed_window fetch = rzb_absolute[form][place][FETCH];
            matched &= prior && score_delta(prior, r, bounds.lo - fetch.hi, bounds.hi - fetch.lo);
        }
    }
    return matched;
}

static void rzb_test(struct accu_result *result)
{
    run_scope(result, RZB_ID, RZB_MAGIC, RZB_COMPACT_ARMS, rzb_trials, rzb_score);
}
