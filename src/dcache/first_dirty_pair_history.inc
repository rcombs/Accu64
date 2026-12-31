#include "first_dirty_pair_history_layout.h"
#include "fault.h"
#include "test_policy.h"

enum { FDH_ID = 2446, FDH_MAGIC = 0x46444831 }; /* FDH1 */
enum { FDH_STORE_CUT, FDH_PAIR_CUT, FDH_ONE_CUT, FDH_TWO_CUT, FDH_CUT_COUNT };
enum { FDH_PRIMARY = 1, FDH_OTHER, FDH_PRIMERS = 5, FDH_PHASES = 6, FDH_PROFILES = 4,
       FDH_PHASE_CELLS = FDH_PHASES * 2, FDH_COMPACT_CUTS = FDH_CUT_COUNT + FDH_PROFILES - 1,
       FDH_FULL_CUTS = FDH_PROFILES * FDH_CUT_COUNT,
       FDH_VISITS = PASSES * FDH_FULL_CUTS * FDH_PHASE_CELLS,
       FDH_BANK_PERIOD = 17875, FDH_COUNT_SCALE = 6 };

static const uint32_t fdh_primers[FDH_PRIMERS] = {
    IPD_PRIME, 0x80206c00, 0x80207400, 0x801bac00, 0x801bb400,
};
static const uint32_t fdh_windows[] = {0x002501ff, 0x03ff0000};
static const uint8_t fdh_profiles[][FDH_PROFILES] = {{0, 1, 4, 3}, {2, 5, 6, 7}};
static const struct accu_parameter_range fdh_ranges[] = {
    {FDH_PRIMARY, FDH_PRIMARY, 1, "All cuts and launch phases for the original, A/B and same-B primers"},
    {FDH_OTHER, FDH_OTHER, 1, "All cuts and launch phases for the additional preparation and video controls"},
};
static const struct accu_parameters fdh_parameters = {
    .ranges = fdh_ranges, .range_count = sizeof fdh_ranges / sizeof *fdh_ranges,
};
const struct accu_test_meta accu_meta_2446 = {.parameters = &fdh_parameters};

struct fdh_work {
    struct ipd_work pair;
    uint32_t primer_addr, fresh, prep[2], read[2];
};

struct fdh_phase {
    uint32_t incoming, prep_stamps[3], bank[2], ri_close;
};

struct fdh_live {
    struct fdh_work history;
    struct fdh_phase phase;
    uint32_t anchor;
};

struct fdh_row {
    uint32_t pass, cut, profile, phase, dirty, flags, clocks, ri[2], beam_after, final[6];
    struct fdh_work live;
};

struct fdh_sample {
    struct fdh_row row;
    struct fdh_phase phase;
};

struct fdh_packet {
    uint32_t magic, version, stride, count, done, flags, elapsed, code, body, close, store, load;
    uint32_t a, b, resident_b, walk[2], spill, hit, origin, primers[FDH_PRIMERS], h_after;
    uint32_t video[2][VIDEO_WORDS];
    uint32_t selector;
    struct fdh_sample rows[FDH_VISITS];
};

#define FDH_REPORT (*(struct fdh_packet *)ACCU_SCRATCH(probe_packet))
#define FDH_WORK (*(struct fdh_live *)IPD_LIVE)
#define FDH_PC(label) (IPD_CODE + 4 * ((label) - fdh_image))

extern const uint32_t fdh_image[], fdh_body[], fdh_close[], fdh_finish[], fdh_end[];

_Static_assert(offsetof(struct fdh_work, primer_addr) == FDH_PRIMER_ADDR &&
    offsetof(struct fdh_work, fresh) == FDH_FRESH && offsetof(struct fdh_work, prep) == FDH_PREP &&
    offsetof(struct fdh_work, read) == FDH_READ && sizeof(struct fdh_work) == FDH_BYTES &&
    offsetof(struct fdh_live, phase.incoming) == FDH_IN_PHASE &&
    offsetof(struct fdh_live, phase.prep_stamps) == FDH_IN_STAMPS &&
    offsetof(struct fdh_live, phase.bank) == FDH_BANK &&
    offsetof(struct fdh_live, phase.ri_close) == FDH_RI_CLOSE &&
    offsetof(struct fdh_live, anchor) == FDH_ANCHOR &&
    sizeof(struct fdh_live) == FDH_LIVE_BYTES &&
    sizeof(struct fdh_row) == 372 && sizeof(struct fdh_sample) == 400 &&
    offsetof(struct fdh_packet, rows) == 220 &&
    sizeof FDH_REPORT + 64 <= ACCU_probe_packet_BYTES,
    "FDH1 live image and packet layout");

static unsigned fdh_build_cut(uint32_t body[IPD_PATCH_SLOTS], unsigned cut,
                              const uint32_t *close, ptrdiff_t finish_slot)
{
    const unsigned store = ipd_build_body(body, 3, 0);
    if (cut < FDH_ONE_CUT) {
        const unsigned end = store + (cut == FDH_STORE_CUT ? 1 : 6);
        memcpy(&body[end], close, 7 * sizeof *body);
        /* Branch to the shared register-only publication path. */
        body[end + 7] = 0x10000000u | ((finish_slot - end - 8) & 0xffff);
        body[end + 8] = 0;
    }
    return store;
}

static void fdh_install(unsigned cut)
{
    uint32_t body[IPD_PATCH_SLOTS] = {0};
    const unsigned store = fdh_build_cut(body, cut, fdh_close, fdh_finish - fdh_body);
    FDH_REPORT.store = FDH_PC(fdh_body + store);
    FDH_REPORT.load = FDH_PC(fdh_body + store + 5);
    accu_install_code((void *)FDH_PC(fdh_body), body, sizeof body);
}

static bool fdh_empty(unsigned profile)
{
    return profile >= 6;
}

static unsigned fdh_phase_at(const uint32_t stamp[3], uint32_t origin)
{
    return 2 * ((stamp[2] - origin) % 3) + stamp[1] - stamp[0] - 1;
}

static void fdh_validate(struct fdh_row *r)
{
    const struct ipd_work *const w = &r->live.pair;
    const bool fresh = r->live.fresh;
    const bool store_only = r->cut == FDH_STORE_CUT;
    if (!ipd_tags(w, r->dirty, store_only))
        r->flags |= BAD_TAG;
    if (!ipd_backing(w, r->final, r->dirty, store_only, r->cut < FDH_ONE_CUT))
        r->flags |= BAD_DATA;

    if (!accu_count_phase_cycles(w->stamp, &r->clocks) ||
        fdh_phase_at(w->stamp, w->origin) != w->phase ||
        w->ordered - w->stamp[5] > 128)
        r->flags |= BAD_STAMP;
    const uint32_t age = w->stamp[2] - w->edge[1];
    if (w->beam[1] != w->beam[0] + 2 || w->edge[1] - w->edge[0] > 150 ||
        age < IPD_EDGE_AGE || age > IPD_EDGE_AGE + 180 ||
        r->live.read[0] - w->edge[1] < IPD_EDGE_AGE ||
        r->live.read[0] - r->live.prep[1] > XDS_EDGE_LIMIT ||
        r->live.prep[1] - r->live.prep[0] > XDS_EDGE_LIMIT ||
        w->stamp[2] - r->live.read[1] > 80 ||
        (fresh ? r->live.prep[0] - w->edge[1] > IPD_EDGE_AGE :
                 w->edge[1] - r->live.prep[1] > XDS_EDGE_LIMIT))
        r->flags |= BAD_BEAM;

    if (!(r->ri[0] & r->ri[1] & 0x20000) || ((r->ri[0] ^ r->ri[1]) & ~0x10000u))
        r->flags |= BAD_DEVICE;
}

static void fdh_measure(struct fdh_sample *sample)
{
    struct fdh_row *const r = &sample->row;
    const unsigned primer = r->profile < FDH_PRIMERS ? r->profile : 0;
    const uint32_t b = ipd_prepare_memory(r->dirty);
    const unsigned anchor = (vi[4] & 0x3fe) + 4;
    /* The reverse pass crosses RCP classes at preparation while keeping
       the measured phase fixed. The expanded scopes cross the other way. */
    const unsigned incoming_step = FDH_REPORT.selector ? 5 : 1;
    FDH_WORK = (struct fdh_live){
        .history = {
            .pair = {.b = b, .iterations = r->cut == FDH_TWO_CUT ? 2 : 1,
                     .origin = FDH_REPORT.origin, .phase = r->phase},
            .primer_addr = fdh_primers[primer] | 0x20000000,
            .fresh = r->profile == 5 || r->profile == 7,
        },
        .phase = {.incoming = (r->phase + incoming_step * r->pass) % FDH_PHASES},
        .anchor = anchor,
    };
    vi[3] = anchor;
    vi[4] = 0;
    dma_barrier();
    r->ri[0] = *ri;

    const unsigned bad = ((unsigned (*)(struct fdh_live *))IPD_CODE)(&FDH_WORK);
    r->ri[1] = FDH_WORK.phase.ri_close;
    r->beam_after = vi[4];
    r->live = FDH_WORK.history;
    sample->phase = FDH_WORK.phase;
    if (bad || r->live.pair.beam[1] != anchor) {
        r->flags |= bad == 2 ? BAD_DEVICE : BAD_BEAM;
        return;
    }
    fdh_validate(r);
    const struct ipd_work *const w = &r->live.pair;
    const uint32_t edge_width = w->edge[1] - w->edge[0];
    const uint32_t age = w->stamp[2] - w->edge[1];
    if (edge_width < 2 || edge_width > 8 || age < FDH_OPEN_AGE || age > FDH_OPEN_AGE + 2)
        r->flags |= BAD_BEAM;
    const uint32_t *const prep = sample->phase.prep_stamps;
    if (prep[1] - prep[0] - 1 > 1 || prep[2] - prep[0] != 4 ||
        fdh_phase_at(prep, r->live.pair.origin) != sample->phase.incoming ||
        r->live.prep[0] - prep[2] > 80)
        r->flags |= BAD_STAMP;
    if (sample->phase.bank[1] - sample->phase.bank[0] > 128 ||
        sample->phase.bank[1] - r->live.pair.stamp[2] > 3 * 2980)
        r->flags |= BAD_DEVICE;
}

static void fdh_sweep(void)
{
    const bool full = FDH_REPORT.selector != 0;
    const unsigned cells = (full ? FDH_FULL_CUTS : FDH_COMPACT_CUTS) * FDH_PHASE_CELLS;
    const uint8_t *const profiles = fdh_profiles[FDH_REPORT.selector == FDH_OTHER];
    int active_window = -1, active_cut = -1;
    for (unsigned pass = 0; pass < PASSES; ++pass)
        for (unsigned i = 0; i < cells; ++i) {
            unsigned cell = pass ? cells - 1 - i : i;
            const unsigned dirty = cell % 2;
            cell /= 2;
            const unsigned launch = cell % FDH_PHASES;
            cell /= FDH_PHASES;
            const unsigned group = full ? cell / FDH_CUT_COUNT :
                                   cell >= FDH_CUT_COUNT ? cell - FDH_CUT_COUNT + 1 : 0;
            const unsigned cut = full || !group ? cell % FDH_CUT_COUNT : FDH_ONE_CUT;
            const unsigned profile = profiles[group];
            const int window = fdh_empty(profile);
            if (active_window != window) {
                if (!configure_video_window(FDH_REPORT.video[window], fdh_windows[window])) {
                    FDH_REPORT.flags |= BAD_SETUP;
                    return;
                }
                active_window = window;
            }
            if (active_cut != (int)cut) {
                fdh_install(cut);
                active_cut = cut;
            }
            struct fdh_sample *const sample = &FDH_REPORT.rows[FDH_REPORT.done++];
            struct fdh_row *const r = &sample->row;
            *sample = (struct fdh_sample){
                .row = {.pass = pass, .cut = cut, .profile = profile, .phase = launch, .dirty = dirty},
            };
            const unsigned beam = vi[4] & 0x3fe;
            if ((beam < 64 || beam > 400) && !wait_line(64)) {
                FDH_REPORT.flags |= BAD_BEAM;
                return;
            }
            fdh_measure(sample);
            if (r->live.pair.beam[1] < 64 || r->live.pair.beam[1] >= 510)
                r->flags |= BAD_BEAM;
            FDH_REPORT.flags |= r->flags;
            if (r->flags & (BAD_BEAM | BAD_DEVICE))
                return;
        }
}

static const struct fdh_sample *fdh_at(unsigned pass, unsigned group, unsigned cut,
                                       unsigned phase, unsigned dirty)
{
    const bool full = FDH_REPORT.selector != 0;
    const unsigned cells = (full ? FDH_FULL_CUTS : FDH_COMPACT_CUTS) * FDH_PHASE_CELLS;
    const unsigned cut_cell = full ? group * FDH_CUT_COUNT + cut :
                              group ? FDH_CUT_COUNT + group - 1 : cut;
    const unsigned cell = (cut_cell * FDH_PHASES + phase) * 2 + dirty;
    return &FDH_REPORT.rows[pass * cells + (pass ? cells - 1 - cell : cell)];
}

static struct band fdh_bank_opening(const struct fdh_sample *sample)
{
    const unsigned opening = sample->row.live.pair.stamp[2];
    const int lo = FDH_COUNT_SCALE * (int32_t)(sample->phase.bank[0] - opening);
    const int hi = FDH_COUNT_SCALE * (int32_t)(sample->phase.bank[1] - opening);
    const int line = (hi + FDH_BANK_PERIOD / 2) / FDH_BANK_PERIOD;
    /* Express the nearest rising BANK bracket in sixths of Count.
       Include the rounding error over the short extrapolation. */
    return (struct band){lo - line * FDH_BANK_PERIOD - FDH_COUNT_SCALE,
                         hi - line * FDH_BANK_PERIOD + FDH_COUNT_SCALE};
}

static bool fdh_shared(const struct fdh_row *const rows[], unsigned count)
{
    uint32_t lo = 0, hi = UINT32_MAX;
    for (unsigned i = 0; i < count; ++i) {
        const struct ipd_work *const w = &rows[i]->live.pair;
        const uint32_t first = w->stamp[2] - w->edge[1], last = w->stamp[2] - w->edge[0];
        if (first > lo)
            lo = first;
        if (last < hi)
            hi = last;
    }
    return lo <= hi;
}

static bool fdh_matched(const struct fdh_sample *const samples[], unsigned count)
{
    const struct fdh_row *rows[4];
    struct band bank = {INT32_MIN, INT32_MAX};
    for (unsigned i = 0; i < count; ++i) {
        rows[i] = &samples[i]->row;
        const struct band current = fdh_bank_opening(samples[i]);
        if (current.lo > bank.lo)
            bank.lo = current.lo;
        if (current.hi < bank.hi)
            bank.hi = current.hi;
    }
    return fdh_shared(rows, count) && bank.lo <= bank.hi;
}

/* The leading accesses set up the first pair of dirty replacements. Compare the
 * pair under each history before treating the rest of the walk as steady state. */
static bool fdh_score(void)
{
    /* Resident costs follow the fixed instruction sequence. The first
       dirty cost depends on the opening's RCP-relative class. Both
       Count halves of each class were checked independently.
       See VR4300 User's Manual §§4.6.5–7, 4.9 and 11.3.2. */
    static const uint32_t resident[] = {36, 42, 66, 131};
    static const uint8_t first[][3] = {
        {90, 90, 91}, {90, 90, 91}, {97, 98, 98}, {82, 83, 83},
        {90, 90, 91}, {82, 83, 83}, {82, 83, 83}, {82, 83, 83},
    };
    bool enough = true;
    const bool full = FDH_REPORT.selector != 0;
    const uint8_t *const profiles = fdh_profiles[FDH_REPORT.selector == FDH_OTHER];
    for (unsigned group = 0; group < FDH_PROFILES; ++group) {
        const unsigned profile = profiles[group];
        const bool all_cuts = full || !group;
        for (unsigned pass = 0; pass < PASSES; ++pass)
            for (unsigned phase = 0; phase < FDH_PHASES; ++phase) {
                for (unsigned cut = all_cuts ? 0 : FDH_ONE_CUT;
                     cut < (all_cuts ? FDH_CUT_COUNT : FDH_ONE_CUT + 1); ++cut) {
                    const struct fdh_sample *const arms[] = {
                        fdh_at(pass, group, cut, phase, 0),
                        fdh_at(pass, group, cut, phase, 1),
                    };
                    if (!fdh_matched(arms, 2))
                        enough = false;
                    const struct fdh_row *const warm = &arms[0]->row;
                    accu_timing_in_range(warm->clocks, resident[cut], resident[cut]);
                }
                const struct fdh_sample *const pair[] = {
                    fdh_at(pass, group, FDH_ONE_CUT, phase, 0),
                    fdh_at(pass, group, FDH_ONE_CUT, phase, 1),
                    profile ? NULL : fdh_at(pass, group, FDH_TWO_CUT, phase, 0),
                    profile ? NULL : fdh_at(pass, group, FDH_TWO_CUT, phase, 1),
                };
                const int32_t cost = (int32_t)pair[1]->row.clocks - pair[0]->row.clocks;
                const struct ipd_work *const dirty = &pair[1]->row.live.pair;
                const unsigned realized = fdh_phase_at(dirty->stamp, FDH_REPORT.origin);
                const unsigned expected = first[profile][realized % 3];
                accu_timing_in_range(cost, expected, expected);
                if (!profile) {
                    if (!fdh_matched(pair, 4))
                        enough = false;
                    const int32_t total = (int32_t)pair[3]->row.clocks - pair[2]->row.clocks;
                    accu_timing_in_range(2 * cost - total, 6, 9);
                }
            }
    }
    return enough;
}

static void fdh_capture(struct accu_result *result)
{
    (void)result;
    FDH_REPORT.elapsed = TICKS_READ() - FDH_REPORT.elapsed;
    accu_probe_capture(FDH_ID, &FDH_REPORT, offsetof(struct fdh_packet, rows) + FDH_REPORT.done * sizeof(struct fdh_sample));
}

static void first_dirty_pair_history(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    const uint32_t start = TICKS_READ();
    C0_WRITE_STATUS((C0_STATUS() | 0x24000000u) & ~1u);
    if (!accu_cache_probe_claim_vi_irq(result))
        return;

    const unsigned selector = accu_test_argument();
    memset(&FDH_REPORT, 0, offsetof(struct fdh_packet, rows));
    FDH_REPORT.magic = FDH_MAGIC;
    FDH_REPORT.version = 3;
    FDH_REPORT.stride = sizeof(struct fdh_sample);
    FDH_REPORT.count = PASSES * FDH_PHASE_CELLS * (selector ? FDH_FULL_CUTS : FDH_COMPACT_CUTS);
    FDH_REPORT.elapsed = start;
    FDH_REPORT.code = IPD_CODE;
    FDH_REPORT.body = FDH_PC(fdh_body);
    FDH_REPORT.close = FDH_PC(fdh_close);
    FDH_REPORT.a = IPD_A;
    FDH_REPORT.b = IPD_B;
    FDH_REPORT.resident_b = IPD_B_HIT;
    FDH_REPORT.walk[0] = IPD_WALK0;
    FDH_REPORT.walk[1] = IPD_WALK1;
    FDH_REPORT.spill = IPD_SPILL;
    FDH_REPORT.hit = IPD_HIT;
    FDH_REPORT.selector = selector;
    memcpy(FDH_REPORT.primers, fdh_primers, sizeof fdh_primers);
    accu_after_cleanup(fdh_capture);
    if ((uintptr_t)ipd_overlay_limit + sizeof *ipd_overlay_limit > IPD_WALK1 ||
        fdh_end - fdh_image > IPD_MAX_CODE / 4 || accu_refresh_devices_busy() ||
        !accu_guard_rcp_origin(&FDH_REPORT.origin)) {
        FDH_REPORT.flags |= BAD_SETUP;
    } else {
        ipd_seed_walks();
        for (unsigned i = 1; i < FDH_PRIMERS; ++i) {
            data_cache_hit_writeback_invalidate((void *)(uintptr_t)fdh_primers[i], 16);
            *ram(fdh_primers[i]) = IPD_PRIME_WORD;
        }
        dma_barrier();
        accu_install_code((void *)IPD_CODE, fdh_image, 4 * (fdh_end - fdh_image));
        fdh_sweep();

        if (!ipd_walks_intact())
            FDH_REPORT.flags |= BAD_DATA;
        for (unsigned i = 1; i < FDH_PRIMERS; ++i)
            if (*ram(fdh_primers[i]) != IPD_PRIME_WORD)
                FDH_REPORT.flags |= BAD_DATA;
    }
    FDH_REPORT.h_after = vi[9];
    if (FDH_REPORT.h_after || accu_refresh_devices_busy())
        FDH_REPORT.flags |= BAD_DEVICE;

    if (!FDH_REPORT.flags && FDH_REPORT.done == FDH_REPORT.count && !fdh_score())
        FDH_REPORT.flags |= BAD_BEAM;
    if (FDH_REPORT.flags)
        accu_exact(result, FDH_REPORT.flags, 0);
    else
        accu_exact(result, FDH_REPORT.done, FDH_REPORT.count);
}
