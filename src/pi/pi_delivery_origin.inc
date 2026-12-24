enum {
    PDV_ID = 2451, PDV_MAGIC = 0x50445631, /* PDV1 */
    PDV_FULL = 1, PDV_ORIGINS = 2, PDV_WINDOWS = 2, PDV_VISITS = 2,
    PDV_DELIVERY_MODES = 2, PDV_TRAINS = PDV_VISITS * PDV_ORIGINS * PDV_WINDOWS * PDV_DELIVERY_MODES,
    PDV_NEAR = 0x1a4400, PDV_FAR = 0x4a4400, PDV_SCREEN_BYTES = WIDTH * HEIGHT * 2,
    PDV_NEUTRAL_LINE = 520, PDV_COMPACT_NEUTRAL_LINE = 512,
    PDV_SETUP_LINE = 522, PDV_DWELL_TOLERANCE = 32,
};

static const uint32_t pdv_origins[PDV_ORIGINS] PDT_DATA = {PDV_NEAR, PDV_FAR};
static const uint32_t pdv_windows[PDV_WINDOWS] PDT_DATA = {0x002501ff, 0x03ff0000};

struct pdv_setting { struct bracket write, edge; uint32_t beam; };
struct pdv_row {
    uint32_t placement, window;
    struct pdv_setting neutral, setup;
    uint32_t origin_before, vertical_before, origin_after, vertical_after;
    struct pdt_arm train;
};

struct pdv_packet {
    uint32_t magic, version, full, expected, complete, flags, stride, elapsed;
    struct pdt_fixture fixture;
    struct accu_result grade;
    uint32_t origins[PDV_ORIGINS], screen_hash[PDV_ORIGINS];
    struct pdv_row rows[PDV_TRAINS];
};

_Static_assert(sizeof(struct pdv_setting) == 20 && offsetof(struct pdv_setting, edge) == 8 &&
               offsetof(struct pdv_setting, beam) == 16 &&
               sizeof(struct pdv_row) == 744 && offsetof(struct pdv_packet, rows) == 180 &&
               sizeof(struct pdv_packet) + 64 <= ACCU_probe_packet_BYTES, "PDV1 wire layout");
_Static_assert(PDV_NEAR >= (ACCU_SCRATCH_BASE & 0x1fffffffu) &&
               PDV_NEAR + PDV_SCREEN_BYTES <= (PDT_HANDLER & 0x1fffffffu) &&
               PDV_FAR >= ACCU_EXPANSION_FIXTURE_BASE &&
               PDV_FAR + PDV_SCREEN_BYTES <= ACCU_EXPANSION_FIXTURE_END &&
               PDV_NEAR % 64 == 0 && (PDV_NEAR & 0xfffff) == (PDV_FAR & 0xfffff) &&
               (PDV_NEAR >> 20) == (PDT_DEST >> 20) &&
               PDV_GATE >= PDT_RUNNER + PDT_RUN_BYTES &&
               PDV_GATE + PDV_GATE_BYTES <= PDT_I_ALIAS,
               "PDV1 disjoint framebuffer and warmed setup placements");

extern const uint32_t pdv_gate[], pdv_gate_end[];

static inline uint32_t pdv_pixel_word(unsigned row)
{
    return row & 16 ? 0x21512151u : 0x39ad39adu;
}

static PDT_CODE void pdv_seed_screen(uint32_t origin)
{
    uint32_t *const screen = (void *)(uintptr_t)(0x80000000u | origin);
    for (unsigned y = 0; y < HEIGHT; ++y) {
        const uint32_t word = pdv_pixel_word(y);
        for (unsigned x = 0; x < WIDTH / 2; ++x)
            screen[y * (WIDTH / 2) + x] = word;
    }
    data_cache_hit_writeback_invalidate(screen, PDV_SCREEN_BYTES);
}

static PDT_CODE bool pdv_check_screen(uint32_t origin, uint32_t *out)
{
    uint32_t *const screen = (void *)(uintptr_t)(0x80000000u | origin);
    data_cache_hit_invalidate(screen, PDV_SCREEN_BYTES);
    const volatile uint32_t *const words = screen;
    uint32_t hash = 2166136261u;
    bool intact = true;
    for (unsigned y = 0; y < HEIGHT; ++y) {
        const uint32_t expected = pdv_pixel_word(y);

        for (unsigned x = 0; x < WIDTH / 2; ++x) {
            const uint32_t word = words[y * (WIDTH / 2) + x];
            intact &= word == expected;
            hash = (hash ^ word) * 16777619u;
        }
    }
    *out = hash;
    return intact;
}

static inline void pdv_seed(unsigned placement)
{
    pdv_seed_screen(pdv_origins[placement]);
}

static inline bool pdv_screen(unsigned placement, uint32_t *out)
{
    return pdv_check_screen(pdv_origins[placement], out);
}

static PDT_CODE bool pdv_setting(struct pdv_setting *s, uint32_t origin, uint32_t vertical, unsigned line)
{
    typedef unsigned (*setup_fn)(struct pdv_setting *, uint32_t, uint32_t, unsigned);
    return ((setup_fn)PDV_GATE)(s, origin, vertical, line) && (s->beam & 0x3fe) == line &&
           s->edge.hi - s->edge.lo <= 96 && s->write.lo - s->edge.hi >= PDV_GATE_DELAY &&
           s->write.hi - s->write.lo <= 160;
}

static PDT_CODE bool pdv_window_at(struct pdv_row *r, bool full, uint32_t origin)
{
    /* Settle for five lines in compact mode and for an empty field in
       the full scope. Both program treatment at 522. */
    const uint32_t vertical = pdv_windows[r->window];
    const unsigned neutral_line = full ? PDV_NEUTRAL_LINE : PDV_COMPACT_NEUTRAL_LINE;
    if (!pdv_setting(&r->neutral, origin, pdv_windows[1], neutral_line))
        return false;
    if (full && (!wait_line(PDV_SETUP_LINE) || !wait_line(0)))
        return false;
    if (!pdv_setting(&r->setup, origin, vertical, PDV_SETUP_LINE))
        return false;
    r->origin_before = vi[1];
    r->vertical_before = vi[10];
    return !vi[9] && vi[0] == VI_CONTROL && r->origin_before == origin && r->vertical_before == vertical;
}

static inline bool pdv_window(struct pdv_row *r, bool full)
{
    return pdv_window_at(r, full, pdv_origins[r->placement]);
}

static PDT_CODE void pdv_measure(const struct pdt_fixture *f, struct pdv_row *r, bool full)
{
    if (!pdv_window(r, full)) {
        r->train.flags |= BAD_SETUP;
        return;
    }
    vi[3] = PIG_LINE;
    vi[4] = 0;
    sync_bus();
    pdt_measure(f, &r->train);

    vi[3] = f->vi[3];
    vi[4] = 0;
    sync_bus();
    if (r->train.time.edge.hi - r->train.time.edge.lo > 16)
        r->train.flags |= BAD_BEAM;
    r->origin_after = vi[1];
    r->vertical_after = vi[10];

    if (r->origin_after != r->origin_before || r->vertical_after != r->vertical_before)
        r->train.flags |= BAD_SETUP;
}

static inline const struct pdv_row *pdv_at(const struct pdv_packet *p, unsigned visit, unsigned mode, unsigned cell)
{
    const unsigned modes = p->full ? PDV_DELIVERY_MODES : 1;
    const unsigned cells = modes * PDV_ORIGINS * PDV_WINDOWS;
    const unsigned index = cell * modes + mode;
    return &p->rows[visit * cells + (visit ? cells - 1 - index : index)];
}

static inline void pdv_intersect(struct pdt_band *common, struct pdt_band sample)
{
    if (sample.lo > common->lo)
        common->lo = sample.lo;
    if (sample.hi < common->hi)
        common->hi = sample.hi;
}

/* Changing VI origin changes where display traffic goes in RAM. Compare the
 * delivery times at matched launch phases to isolate the address effect. */
static inline struct pdt_band pdv_origin_delta(const struct pdv_packet *p, unsigned visit, unsigned mode,
                                               unsigned window, unsigned chunk)
{
    const struct pdt_arm *const same = &pdv_at(p, visit, mode, window)->train;
    const struct pdt_arm *const other = &pdv_at(p, visit, mode, PDV_WINDOWS + window)->train;
    const struct pdt_band a = pdt_arrival(&same->time.blocks[chunk], mode == PDT_HELD);
    const struct pdt_band b = pdt_arrival(&other->time.blocks[chunk], mode == PDT_HELD);
    return (struct pdt_band){a.lo - b.hi, a.hi - b.lo};
}

static PDT_CODE void pdv_grade(struct accu_result *result, struct pdv_packet *p)
{
    for (unsigned visit = 0; !p->flags && visit < (p->full ? PDV_VISITS : 1); ++visit)
        for (unsigned mode = 0; mode < (p->full ? PDV_DELIVERY_MODES : 1); ++mode) {
            struct pdt_band opening = {0, INT32_MAX}, dwell = opening, neutral = opening;
            for (unsigned cell = 0; cell < PDV_ORIGINS * PDV_WINDOWS; ++cell) {
                const struct pdv_row *const r = pdv_at(p, visit, mode, cell);
                const struct pdt_arm *const a = &r->train;
                const struct bracket issue = a->time.blocks[0].issue;
                pdv_intersect(&opening, pdt_subtract(issue, a->time.edge));
                pdv_intersect(&dwell, pdt_subtract(issue, r->setup.write));
                pdv_intersect(&neutral, pdt_subtract(r->setup.write, r->neutral.write));
            }
            /* Count polling at the independently observed beam edges
               quantizes the register-to-offer dwell by up to one VI read. */
            if (opening.lo > opening.hi || dwell.lo - dwell.hi > PDV_DWELL_TOLERANCE ||
                neutral.lo - neutral.hi > PDV_DWELL_TOLERANCE)
                p->flags |= PDT_FAIL_MATCH;
        }
    accu_exact(result, p->flags, 0);
    if (p->flags)
        return;
    /* VR4300 User's Manual §6.4.18 describes Cause.IP2. The first
       vector stamp includes CPU delivery, unlike the held Cause poll.
       Domain-1 timing fields are covered by N64 Programming Manual §27.1. */
    static const struct pdt_band arrival[PDT_CHUNKS] PDT_DATA = {
        {36505, 36608}, {36500, 36588}, {36495, 36638}, {10495, 10582},
    };
    for (unsigned i = 0; i < p->complete; ++i) {
        const struct pdv_row *const r = &p->rows[i];
        const struct pdt_arm *const a = &r->train;
        const bool held = a->mode == PDT_HELD;
        ACCU_TIMING_WINDOW(pdt_subtract(a->time.blocks[0].issue, a->time.edge), (struct pdt_band){553, 595});
        ACCU_TIMING_WINDOW(pdt_subtract(a->time.blocks[0].issue, r->setup.write),
                           (struct pdt_band){315900, 316500});
        ACCU_TIMING_WINDOW(pdt_subtract(r->setup.write, r->neutral.write),
                           p->full ? (struct pdt_band){786350, 786650} : (struct pdt_band){14750, 15000});

        for (unsigned j = 0; j < PDT_CHUNKS; ++j) {
            const struct pdt_block *const b = &a->time.blocks[j];
            const struct bracket resume = {b->resume, b->resume};
            ACCU_TIMING_WINDOW(pdt_arrival(b, held), arrival[j]);
            ACCU_TIMING_WINDOW(pdt_subtract(b->ack, b->recognition), (struct pdt_band){14, 28});
            ACCU_TIMING_WINDOW(pdt_subtract(resume, b->ack), held ? (struct pdt_band){12, 16} :
                               (struct pdt_band){24, 29});
            accu_timing_in_range(b->recognition.hi - b->recognition.lo, 5, 8);
            if (!held) {
                accu_timing_in_range(b->context - b->entry, 17, 19);
                accu_timing_in_range(b->resume - b->eret, 2, 3);
            }
        }
    }

    for (unsigned visit = 0; visit < (p->full ? PDV_VISITS : 1); ++visit)
        for (unsigned mode = 0; mode < (p->full ? PDV_DELIVERY_MODES : 1); ++mode) {
            const struct pdt_band passing = pdv_origin_delta(p, visit, mode, 0, 0);
            const struct pdt_band empty = pdv_origin_delta(p, visit, mode, 1, 0);
            accu_timing_in_range((passing.lo + passing.hi) / 2, 6, 50);
            accu_timing_overlaps(empty.lo, empty.hi, -14, 14);
            accu_timing_overlaps(passing.lo - empty.hi, passing.hi - empty.lo, 6, 58);
            /* This is a train contrast. Keep the later WR_LEN apertures
               because the preceding chunk can move this offer. */
            ACCU_TIMING_WINDOW(pdv_origin_delta(p, visit, mode, 0, 2), (struct pdt_band){52, 114});
        }
    accu_timing_finish(result);
}

static PDT_CODE bool pdv_compare_image(void)
{
    /* Install the VI compare reference at the original PI offer and poll PCs. */
    const size_t bytes = (uintptr_t)pdt_compare_end - (uintptr_t)pdt_runner;
    if (bytes > PDT_RUN_BYTES)
        return false;
    accu_install_code((void *)PDT_RUNNER, pdt_runner, bytes);
    accu_install_code((void *)pdt_pc(pdt_runner_prefill), pdt_compare_prefill, sizeof(uint32_t));
    accu_install_code((void *)pdt_pc(pdt_beam_poll), pdt_compare_branch, sizeof(uint32_t));
    accu_install_code((void *)pdt_pc(pdt_open_wait), pdt_compare_open, sizeof(uint32_t));
    return true;
}

#include "pi_third_origin_prefix.inc"
#include "pi_initial_origin_edge.inc"
#include "pi_second_admission.inc"
#include "pi_first_admission.inc"
#include "pi_first_late_prefix.inc"
#include "pi_buffer_ingress.inc"

static PDT_CODE void pdv_run(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    if (accu_test_argument() == PDP_SCOPE) {
        pdp_run(result);
        return;
    }
    const unsigned scope = accu_test_argument();
    if (scope == PDI_SCOPE || scope == PDE_SCOPE) {
        pdi_run(result, scope);
        return;
    }
    if (scope == PSA_SCOPE || scope == PSA_REVERSE) {
        psa_run(result, scope);
        return;
    }
    if (scope == PFA_SCOPE || scope == PFA_REVERSE) {
        pfa_run(result, scope);
        return;
    }
    if (scope == PFL_SCOPE || scope == PFL_REVERSE) {
        pfl_run(result, scope);
        return;
    }
    if (scope == PBI_SCOPE || scope == PBI_REVERSE) {
        pbi_run(result, scope);
        return;
    }
    const uint32_t begin = TICKS_READ();
    const bool full = accu_test_argument() == PDV_FULL;
    const unsigned visits = full ? PDV_VISITS : 1, modes = full ? PDV_DELIVERY_MODES : 1;

    const unsigned cells = modes * PDV_ORIGINS * PDV_WINDOWS;
    struct pdv_packet *const p = (void *)ACCU_SCRATCH(probe_packet);
    *p = (struct pdv_packet){.magic = PDV_MAGIC, .version = 5, .full = full,
        .expected = visits * cells, .stride = sizeof(struct pdv_row)};
    memcpy(p->origins, pdv_origins, sizeof pdv_origins);
    const size_t gate_bytes = (uintptr_t)pdv_gate_end - (uintptr_t)pdv_gate;
    if (!pdt_setup(&p->fixture) || gate_bytes > PDV_GATE_BYTES || !pdv_compare_image()) {
        p->flags = BAD_SETUP;
    } else {
        accu_install_code((void *)PDV_GATE, pdv_gate, gate_bytes);

        for (unsigned origin = 0; origin < PDV_ORIGINS; ++origin)
            pdv_seed(origin);
        for (unsigned visit = 0; !p->flags && visit < visits; ++visit)
            for (unsigned step = 0; !p->flags && step < cells; ++step) {
                const unsigned cell = visit ? cells - 1 - step : step;
                struct pdv_row *const r = &p->rows[p->complete++];
                r->placement = cell / modes / PDV_WINDOWS;
                r->window = cell / modes % PDV_WINDOWS;
                r->train.visit = visit;
                r->train.mode = cell % modes;
                pdv_measure(&p->fixture, r, full);
                p->flags |= r->train.flags;
            }

        for (unsigned origin = 0; origin < PDV_ORIGINS; ++origin)
            if (!pdv_screen(origin, &p->screen_hash[origin]))
                p->flags |= BAD_DATA;
    }
    p->flags |= pdt_finish();
    if (p->complete != p->expected)
        p->flags |= BAD_SETUP;
    pdv_grade(result, p);
    p->grade = *result;
    p->elapsed = TICKS_READ() - begin;

    const size_t bytes = offsetof(struct pdv_packet, rows) + p->complete * sizeof(struct pdv_row);
    data_cache_hit_writeback(p, bytes);
    accu_probe_capture(PDV_ID, p, bytes);
}

static PDT_CODE void pde_default(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    pdi_run(result, PDE_COMPACT);
}

/* The resident parameter descriptor reaches this table even when the
   PI overlay is unloaded. Keep the fixture's PDT_DATA in the overlay. */
static const struct accu_parameter_range pdv_ranges[] = {
    {PDV_FULL, PDV_FULL, 1, "PI delivery by VI origin"},
    {PDP_SCOPE, PDP_SCOPE, 1, "Third PI prefixes"},
    {PDI_SCOPE, PDI_SCOPE, 1, "First PI offer skew"},
    {PDE_SCOPE, PDE_SCOPE, 1, "Second PI buffer taps"},
    {PSA_SCOPE, PSA_REVERSE, 1, "Second PI offer spacing"},
    {PFA_SCOPE, PBI_REVERSE, 1, "First PI admission"},
};
static const struct accu_parameters pdv_parameters = {
    .ranges = pdv_ranges, .range_count = sizeof pdv_ranges / sizeof *pdv_ranges,
};
const struct accu_test_meta accu_meta_2451 = {.parameters = &pdv_parameters};
