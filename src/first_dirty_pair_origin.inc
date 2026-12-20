#include "first_dirty_pair_origin_layout.h"
#include "test_policy.h"

enum {
    FDO_ID = 2450, FDO_MAGIC = 0x46444f31, /* FDO1 */
    FDO_FULL = 1, FDO_ORIGINS = 4, FDO_DEFAULT_ORIGINS = 2, FDO_DEFAULT_REPEATS = 3,
};
enum { FDO_PASSING, FDO_EMPTY, FDO_B_PRIMER, FDO_PROFILES };
enum {
    FDO_CELLS = FDO_ORIGINS * FDO_PROFILES * FDH_CUT_COUNT * IPD_HALVES * 2,
    FDO_VISITS = PASSES * FDO_CELLS,
    FDO_SCREEN_BYTES = ACCU_timed_scanout_BYTES, FDO_SCREEN_WORDS = FDO_SCREEN_BYTES / 4,
    FDO_B_ORIGIN = (ACCU_SCRATCH_BASE & 0x1fffffff) + ACCU_timed_scanout_OFFSET,
    FDO_A_ORIGIN = 0x21ed80, FDO_B_OTHER_ORIGIN = 0x0d6d80, FDO_REMOTE_ORIGIN = 0x4ded80,
};

static const uint32_t fdo_origins[FDO_ORIGINS] = {
    FDO_B_ORIGIN, FDO_A_ORIGIN, FDO_B_OTHER_ORIGIN, FDO_REMOTE_ORIGIN,
};

struct fdo_work {
    struct fdh_work pair;
    uint32_t anchor, prep_edge[2];
};

struct fdo_row {
    uint32_t placement, origin_before, origin_after;
    struct fdh_row pair;
    uint32_t prep_edge[2];
};

struct fdo_report {
    uint32_t magic, version, stride, count, done, flags, elapsed, full, code, body, close, store, load;
    uint32_t a, b, resident_b, walk[2], spill, hit, origin, origins[FDO_ORIGINS], screen_hash[FDO_ORIGINS];
    uint32_t video[FDO_PROFILES][FDO_ORIGINS][VIDEO_WORDS];
    struct fdo_row rows[FDO_VISITS];
};

#define FDO_REPORT (*(struct fdo_report *)ACCU_SCRATCH(probe_packet))
#define FDO_WORK (*(struct fdo_work *)IPD_LIVE)
#define FDO_PC(label) (IPD_CODE + 4 * ((label) - fdo_image))

extern const uint32_t fdo_image[], fdo_body[], fdo_close[], fdo_finish[], fdo_end[];

_Static_assert(offsetof(struct fdo_work, anchor) == FDO_ANCHOR &&
    offsetof(struct fdo_work, prep_edge) == FDO_PREP_EDGE && sizeof(struct fdo_work) == FDO_BYTES &&
    sizeof(struct fdo_row) == 392 && offsetof(struct fdo_report, rows) == 788 &&
    sizeof FDO_REPORT + 64 <= ACCU_probe_packet_BYTES, "FDO1 live and wire layout");
_Static_assert((FDO_B_ORIGIN >> 20) == ((IPD_B & 0x1fffffff) >> 20) &&
    (FDO_A_ORIGIN >> 20) == ((IPD_A & 0x1fffffff) >> 20) &&
    (FDO_B_ORIGIN & 0x7fff) == (FDO_A_ORIGIN & 0x7fff) &&
    (FDO_B_ORIGIN & 0x7fff) == (FDO_B_OTHER_ORIGIN & 0x7fff) &&
    (FDO_B_ORIGIN & 0x7fff) == (FDO_REMOTE_ORIGIN & 0x7fff) &&
    FDO_B_ORIGIN > (IPD_SPILL & 0x1fffffff) + 0x1000 &&
    FDO_B_ORIGIN + FDO_SCREEN_BYTES < (IPD_A & 0x1fffffff) - 0x1000 &&
    FDO_A_ORIGIN > (IPD_A & 0x1fffffff) + 0x1000 &&
    FDO_A_ORIGIN + FDO_SCREEN_BYTES <= ((ACCU_SCRATCH_BASE & 0x1fffffff) + ACCU_PROBE_PACKET_OFFSET) &&
    FDO_B_OTHER_ORIGIN >= (ACCU_ORIGINAL_OPAQUE_BASE & 0x1fffffff) &&
    FDO_B_OTHER_ORIGIN + FDO_SCREEN_BYTES <=
        (ACCU_ORIGINAL_OPAQUE_BASE & 0x1fffffff) + ACCU_ORIGINAL_OPAQUE_BYTES &&
    FDO_REMOTE_ORIGIN >= ACCU_EXPANSION_FIXTURE_BASE &&
    FDO_REMOTE_ORIGIN + FDO_SCREEN_BYTES <= ACCU_EXPANSION_FIXTURE_END,
    "FDO1 framebuffers share low address bits and stay outside the live fixtures");

static unsigned fdo_placement(unsigned slot)
{
    return FDO_REPORT.full || !slot ? slot : FDO_ORIGINS - 1;
}

static uint32_t fdo_pixel_word(unsigned word)
{
    return 0x21092109u ^ ((word & 0xf0) * 0x00010001u);
}

static void fdo_seed_origin(unsigned placement)
{
    uint32_t *const screen = (void *)(uintptr_t)(0x80000000u | fdo_origins[placement]);
    for (unsigned i = 0; i < FDO_SCREEN_WORDS; ++i)
        screen[i] = fdo_pixel_word(i);
    data_cache_hit_writeback_invalidate(screen, FDO_SCREEN_BYTES);
}

static void fdo_check_origin(unsigned placement)
{
    const volatile uint32_t *const screen = (void *)(uintptr_t)(0x80000000u | fdo_origins[placement]);
    data_cache_hit_invalidate((void *)screen, FDO_SCREEN_BYTES);
    uint32_t hash = 2166136261u;
    for (unsigned i = 0; i < FDO_SCREEN_WORDS; ++i) {
        const uint32_t word = screen[i];
        hash = (hash ^ word) * 16777619u;
        if (word != fdo_pixel_word(i))
            FDO_REPORT.flags |= BAD_DATA;
    }
    FDO_REPORT.screen_hash[placement] = hash;
}

static void fdo_install(unsigned cut)
{
    uint32_t body[IPD_PATCH_SLOTS] = {0};
    const unsigned store = fdh_build_cut(body, cut, fdo_close, fdo_finish - fdo_body);
    FDO_REPORT.store = FDO_PC(fdo_body + store);
    FDO_REPORT.load = FDO_PC(fdo_body + store + 5);
    accu_install_code((void *)FDO_PC(fdo_body), body, sizeof body);
}

static void fdo_measure(struct fdo_row *r)
{
    struct fdh_row *const s = &r->pair;
    const unsigned beam_slot = s->phase + (FDO_REPORT.full ? 0 : s->pass * IPD_HALVES);
    const unsigned anchor = 192 + 24 * beam_slot;
    const bool same_b = s->profile == FDO_B_PRIMER;
    const uint32_t b = ipd_prepare_memory(s->dirty);
    FDO_WORK = (struct fdo_work){
        .pair = {.pair = {.b = b, .iterations = s->cut == FDH_TWO_CUT ? 2 : 1,
                         .origin = FDO_REPORT.origin, .phase = s->phase},
                 .primer_addr = (same_b ? fdh_primers[3] : IPD_PRIME) | 0x20000000u},
        .anchor = anchor,
    };
    dma_barrier();
    r->origin_before = vi[1];
    s->ri[0] = *ri;
    const unsigned bad = ((unsigned (*)(struct fdo_work *))IPD_CODE)(&FDO_WORK);
    s->ri[1] = *ri;
    s->beam_after = vi[4];
    r->origin_after = vi[1];
    s->live = FDO_WORK.pair;
    memcpy(r->prep_edge, FDO_WORK.prep_edge, sizeof r->prep_edge);
    if (r->origin_before != fdo_origins[r->placement] || r->origin_after != r->origin_before ||
        vi[9] || vi[10] != fdh_windows[s->profile == FDO_EMPTY])
        s->flags |= BAD_DEVICE;
    if (bad) {
        s->flags |= BAD_BEAM;
        return;
    }
    fdh_validate(s);
    const struct ipd_work *w = &s->live.pair;
    if (w->beam[1] != anchor || (s->beam_after & 0x3fe) != anchor ||
        r->prep_edge[1] - r->prep_edge[0] > 150 || s->live.prep[0] - r->prep_edge[1] > 64 ||
        w->edge[0] - r->prep_edge[1] < 2800 || w->edge[1] - r->prep_edge[0] > 3150)
        s->flags |= BAD_BEAM;
}

static void fdo_sweep(unsigned visits, unsigned placements, unsigned profiles, unsigned cuts, unsigned repeats)
{
    const unsigned shots = repeats * IPD_HALVES, cut_cells = 2 * shots;
    const unsigned cells = placements * profiles * cuts * cut_cells;
    for (unsigned pass = 0; pass < visits; ++pass)
        for (unsigned i = 0; i < cells; ++i) {
            const unsigned index = pass ? cells - 1 - i : i;
            const unsigned phase = index % IPD_HALVES, dirty = (index / shots) % 2;
            const unsigned replicate = FDO_REPORT.full ? pass : index % shots / IPD_HALVES;
            const unsigned group = index / cut_cells;
            const unsigned cut = FDO_REPORT.full ? group % cuts : FDH_ONE_CUT;
            const unsigned placement = fdo_placement(group / cuts % placements);
            const unsigned profile = group / (cuts * placements);
            if (i % (cuts * cut_cells) == 0 &&
                !configure_video_origin(FDO_REPORT.video[profile][placement],
                                        fdh_windows[profile == FDO_EMPTY], fdo_origins[placement])) {
                FDO_REPORT.flags |= BAD_SETUP;
                return;
            }
            if (i % cut_cells == 0)
                fdo_install(cut);
            struct fdo_row *const r = &FDO_REPORT.rows[FDO_REPORT.done++];
            *r = (struct fdo_row){.placement = placement,
                .pair = {.pass = replicate, .cut = cut, .profile = profile, .phase = phase, .dirty = dirty}};
            fdo_measure(r);
            FDO_REPORT.flags |= r->pair.flags;
            if (r->pair.flags & (BAD_BEAM | BAD_DEVICE))
                return;
        }
}

struct fdo_probe { unsigned profile, placement, cut; };

static const struct fdo_row *fdo_at(struct fdo_probe probe, unsigned pass, unsigned dirty, unsigned phase)
{
    if (!FDO_REPORT.full) {
        const unsigned placement = probe.placement ? 1 : 0;
        return &FDO_REPORT.rows[((placement * 2 + dirty) * FDO_DEFAULT_REPEATS + pass) * IPD_HALVES + phase];
    }
    const unsigned group = (probe.profile * FDO_ORIGINS + probe.placement) * FDH_CUT_COUNT + probe.cut;
    const unsigned cell = (group * 2 + dirty) * IPD_HALVES + phase;
    return &FDO_REPORT.rows[pass * FDO_CELLS + (pass ? FDO_CELLS - 1 - cell : cell)];
}

static bool fdo_shared(const struct fdo_row *const rows[], unsigned count)
{
    struct band prep = {0, INT32_MAX};
    const struct fdh_row *measure[4];
    for (unsigned i = 0; i < count; ++i) {
        const struct fdo_row *r = rows[i];
        const uint32_t stamp = r->pair.live.prep[0];
        const int32_t lo = stamp - r->prep_edge[1], hi = stamp - r->prep_edge[0];
        if (lo > prep.lo)
            prep.lo = lo;
        if (hi < prep.hi)
            prep.hi = hi;
        measure[i] = &r->pair;
    }
    return prep.lo <= prep.hi && fdh_shared(measure, count);
}

static bool fdo_grade(struct fdo_probe probe, const struct fdo_probe *reference, struct band band, unsigned visits)
{
    struct accu_result samples[FDO_DEFAULT_REPEATS * IPD_HALVES];
    unsigned n = 0;
    for (unsigned pass = 0; pass < visits; ++pass)
        for (unsigned phase = 0; phase < IPD_HALVES; ++phase) {
            const struct fdo_row *rows[4] = {fdo_at(probe, pass, 0, phase), fdo_at(probe, pass, 1, phase)};
            if (reference) {
                rows[2] = fdo_at(*reference, pass, 0, phase);
                rows[3] = fdo_at(*reference, pass, 1, phase);
            }
            if (!fdo_shared(rows, reference ? 4 : 2))
                continue;
            int32_t cost = (int32_t)rows[1]->pair.clocks - rows[0]->pair.clocks;
            if (reference)
                cost -= (int32_t)rows[3]->pair.clocks - rows[2]->pair.clocks;
            accu_timing(&samples[n++], cost, band.lo, band.hi);
        }
    /* A majority must include both Count halves. The compact path
       independently observes three line openings for each half. */
    const unsigned required = FDO_REPORT.full ? 3 : 4;
    if (n < required)
        return false;
    accu_timing_require(samples, n, required);
    return true;
}

static bool fdo_score(unsigned visits, unsigned placements, unsigned profiles)
{
    /* VR4300 User's Manual §§4.6.5–7, 4.9 and 11.3.2 describe cache
       interlocks and posted writes. Score the externally measured
       prefixes separately before deriving the second increment. */
    static const uint32_t resident[] = {36, 42, 66, 131};
    for (unsigned i = 0; i < FDO_REPORT.done; ++i) {
        const struct fdh_row *const r = &FDO_REPORT.rows[i].pair;
        if (!r->dirty)
            accu_timing_in_range(r->clocks, resident[r->cut], resident[r->cut]);
    }
    bool aligned = true;
    for (unsigned profile = 0; profile < profiles; ++profile) {
        const struct fdo_probe baseline = {profile, 0, FDH_ONE_CUT};
        for (unsigned slot = 0; slot < placements; ++slot) {
            const unsigned placement = fdo_placement(slot);
            const bool raised = (profile == FDO_PASSING && placement <= 1) ||
                                (profile == FDO_B_PRIMER && placement == 1);
            const bool other_half = placement == 2;
            const struct band normal = other_half ? (struct band){80, 96} : (struct band){80, 85};
            const struct fdo_probe one = {profile, placement, FDH_ONE_CUT};
            aligned &= fdo_grade(one, NULL, raised ? (struct band){88, 93} : normal, visits);
            if (placement == 3 || placement == 1) {
                const bool drop = profile == FDO_PASSING && placement == 3;
                const bool rise = profile == FDO_B_PRIMER && placement == 1;
                const struct band delta = drop ? (struct band){-11, -5} :
                                          rise ? (struct band){5, 11} : (struct band){-2, 2};
                aligned &= fdo_grade(one, &baseline, delta, visits);
            }
            if (!FDO_REPORT.full)
                continue;
            const struct fdo_probe sw = {profile, placement, FDH_STORE_CUT};
            const struct fdo_probe pair = {profile, placement, FDH_PAIR_CUT};
            const struct fdo_probe two = {profile, placement, FDH_TWO_CUT};
            const struct band sw_band = placement == 0 ? (struct band){36, 50} :
                                        raised ? (struct band){42, 47} : (struct band){36, 40};
            aligned &= fdo_grade(sw, NULL, sw_band, visits);
            aligned &= fdo_grade(pair, NULL, raised ? (struct band){85, 91} : (struct band){77, 83}, visits);
            aligned &= fdo_grade(two, &one, other_half ? (struct band){68, 98} : (struct band){80, 86}, visits);
        }
    }
    return aligned;
}

static void fdo_capture(struct accu_result *result)
{
    (void)result;
    FDO_REPORT.elapsed = TICKS_READ() - FDO_REPORT.elapsed;
    accu_probe_capture(FDO_ID, &FDO_REPORT, offsetof(struct fdo_report, rows) +
                       FDO_REPORT.done * sizeof(struct fdo_row));
}

static void first_dirty_pair_origin(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    const uint32_t start = TICKS_READ();
    C0_WRITE_STATUS((C0_STATUS() | 0x24000000u) & ~1u);
    if (!accu_probe_claim_ai_video(result))
        return;
    const bool full = accu_test_argument() == FDO_FULL;
    const unsigned visits = full ? PASSES : 1, placements = full ? FDO_ORIGINS : FDO_DEFAULT_ORIGINS;
    const unsigned profiles = full ? FDO_PROFILES : 1, cuts = full ? FDH_CUT_COUNT : 1;
    const unsigned repeats = full ? 1 : FDO_DEFAULT_REPEATS;
    FDO_REPORT = (struct fdo_report){
        .magic = FDO_MAGIC, .version = 1, .stride = sizeof(struct fdo_row), .elapsed = start,
        .count = visits * placements * profiles * cuts * repeats * 2 * IPD_HALVES, .full = full,
        .code = IPD_CODE, .body = FDO_PC(fdo_body), .close = FDO_PC(fdo_close),
        .a = IPD_A, .b = IPD_B, .resident_b = IPD_B_HIT, .walk = {IPD_WALK0, IPD_WALK1},
        .spill = IPD_SPILL, .hit = IPD_HIT, .origin = TICKS_READ(),
    };
    memcpy(FDO_REPORT.origins, fdo_origins, sizeof fdo_origins);
    accu_after_cleanup(fdo_capture);
    if ((uintptr_t)ipd_overlay_limit + sizeof *ipd_overlay_limit > IPD_WALK1 ||
        fdo_end - fdo_image > IPD_MAX_CODE / 4 || accu_refresh_devices_busy()) {
        FDO_REPORT.flags |= BAD_SETUP;
    } else {
        ipd_seed_walks();
        if (full) {
            data_cache_hit_writeback_invalidate((void *)(uintptr_t)fdh_primers[3], 16);
            *ram(fdh_primers[3]) = IPD_PRIME_WORD;
        }
        for (unsigned i = 0; i < placements; ++i)
            fdo_seed_origin(fdo_placement(i));
        dma_barrier();
        accu_install_code((void *)IPD_CODE, fdo_image, 4 * (fdo_end - fdo_image));
        fdo_sweep(visits, placements, profiles, cuts, repeats);
        if (vi[9] || accu_refresh_devices_busy())
            FDO_REPORT.flags |= BAD_DEVICE;
        accu_vi_stop_scanout();
        for (unsigned i = 0; i < placements; ++i)
            fdo_check_origin(fdo_placement(i));
        if (!ipd_walks_intact() || (full && *ram(fdh_primers[3]) != IPD_PRIME_WORD))
            FDO_REPORT.flags |= BAD_DATA;
    }
    if (!FDO_REPORT.flags && FDO_REPORT.done == FDO_REPORT.count &&
        !fdo_score(visits * repeats, placements, profiles))
        FDO_REPORT.flags |= BAD_BEAM;
    if (FDO_REPORT.flags)
        accu_exact(result, FDO_REPORT.flags, 0);
    else
        accu_exact(result, FDO_REPORT.done, FDO_REPORT.count);
}

static const struct accu_parameter_range fdo_ranges[] = {
    {FDO_FULL, FDO_FULL, 1, "Reciprocal VI origin, primer and window sweep"},
};
static const struct accu_parameters fdo_parameters = {
    .ranges = fdo_ranges, .range_count = sizeof fdo_ranges / sizeof *fdo_ranges,
};
const struct accu_test_meta accu_meta_2450 = {.parameters = &fdo_parameters};
