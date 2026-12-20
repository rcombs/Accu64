#include "first_dirty_pair_history_layout.h"

enum { FDH_ID = 2446, FDH_MAGIC = 0x46444831 }; /* FDH1 */
enum { FDH_STORE_CUT, FDH_PAIR_CUT, FDH_ONE_CUT, FDH_TWO_CUT, FDH_CUT_COUNT };
enum { FDH_PRIMERS = 5, FDH_PROFILES = 8, FDH_CELLS = FDH_PROFILES * FDH_CUT_COUNT * IPD_HALVES * 2,
       FDH_VISITS = PASSES * FDH_CELLS };

static const uint32_t fdh_primers[FDH_PRIMERS] = {
    IPD_PRIME, 0x80206c00, 0x80207400, 0x801bac00, 0x801bb400,
};
static const uint32_t fdh_windows[] = {0x002501ff, 0x03ff0000};

struct fdh_work {
    struct ipd_work pair;
    uint32_t primer_addr, fresh, prep[2], read[2];
};

struct fdh_row {
    uint32_t pass, cut, profile, phase, dirty, flags, clocks, ri[2], beam_after, final[6];
    struct fdh_work live;
};

struct fdh_packet {
    uint32_t magic, version, stride, count, done, flags, elapsed, code, body, close, store, load;
    uint32_t a, b, resident_b, walk[2], spill, hit, origin, primers[FDH_PRIMERS], h_after;
    uint32_t video[2][VIDEO_WORDS];
    struct fdh_row rows[FDH_VISITS];
};

#define FDH_REPORT (*(struct fdh_packet *)ACCU_SCRATCH(probe_packet))
#define FDH_WORK (*(struct fdh_work *)IPD_LIVE)
#define FDH_PC(label) (IPD_CODE + 4 * ((label) - fdh_image))

extern const uint32_t fdh_image[], fdh_body[], fdh_close[], fdh_finish[], fdh_end[];

_Static_assert(offsetof(struct fdh_work, primer_addr) == FDH_PRIMER_ADDR &&
    offsetof(struct fdh_work, fresh) == FDH_FRESH && offsetof(struct fdh_work, prep) == FDH_PREP &&
    offsetof(struct fdh_work, read) == FDH_READ && sizeof(struct fdh_work) == FDH_BYTES &&
    sizeof(struct fdh_row) == 372 && offsetof(struct fdh_packet, rows) == 216 &&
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

static void fdh_validate(struct fdh_row *r)
{
    const struct ipd_work *const w = &r->live.pair;
    const bool fresh = r->live.fresh;
    const bool store_only = r->cut == FDH_STORE_CUT;
    if (!ipd_tags(w, r->dirty, store_only))
        r->flags |= BAD_TAG;
    if (!ipd_backing(w, r->final, r->dirty, store_only, r->cut < FDH_ONE_CUT))
        r->flags |= BAD_DATA;
    const uint32_t half = w->stamp[1] - w->stamp[0] - 1;
    if (!accu_count_phase_cycles(w->stamp, &r->clocks) ||
        2 * ((w->stamp[2] - w->origin) % 3) + half != w->phase ||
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

static void fdh_measure(struct fdh_row *r)
{
    const unsigned primer = r->profile < FDH_PRIMERS ? r->profile : 0;
    const uint32_t b = ipd_prepare_memory(r->dirty);
    FDH_WORK = (struct fdh_work){
        .pair = {.b = b, .iterations = r->cut == FDH_TWO_CUT ? 2 : 1,
                 .origin = FDH_REPORT.origin, .phase = r->phase},
        .primer_addr = fdh_primers[primer] | 0x20000000,
        .fresh = r->profile == 5 || r->profile == 7,
    };
    dma_barrier();
    r->ri[0] = *ri;
    const unsigned bad = ((unsigned (*)(struct fdh_work *))IPD_CODE)(&FDH_WORK);
    r->ri[1] = *ri;
    r->beam_after = vi[4];
    r->live = FDH_WORK;
    if (bad)
        r->flags |= BAD_BEAM;
    else
        fdh_validate(r);
}

static void fdh_sweep(void)
{
    int active_window = -1;
    for (unsigned pass = 0; pass < PASSES; ++pass)
        for (unsigned i = 0; i < FDH_CELLS; ++i) {
            unsigned cell = pass ? FDH_CELLS - 1 - i : i;
            const unsigned dirty = cell % 2;
            cell /= 2;
            const unsigned phase = cell % IPD_HALVES;
            cell /= IPD_HALVES;
            const unsigned cut = cell % FDH_CUT_COUNT, profile = cell / FDH_CUT_COUNT;
            const int window = fdh_empty(profile);
            if (active_window != window) {
                if (!configure_video_window(FDH_REPORT.video[window], fdh_windows[window])) {
                    FDH_REPORT.flags |= BAD_SETUP;
                    return;
                }
                active_window = window;
            }
            if (i % (2 * IPD_HALVES) == 0)
                fdh_install(cut);
            struct fdh_row *const r = &FDH_REPORT.rows[FDH_REPORT.done++];
            *r = (struct fdh_row){.pass = pass, .cut = cut, .profile = profile, .phase = phase, .dirty = dirty};
            fdh_measure(r);
            FDH_REPORT.flags |= r->flags;
            if (r->flags & (BAD_BEAM | BAD_DEVICE))
                return;
        }
}

static const struct fdh_row *fdh_at(unsigned pass, unsigned profile, unsigned cut,
                                    unsigned phase, unsigned dirty)
{
    const unsigned cell = ((profile * FDH_CUT_COUNT + cut) * IPD_HALVES + phase) * 2 + dirty;
    return &FDH_REPORT.rows[pass * FDH_CELLS + (pass ? FDH_CELLS - 1 - cell : cell)];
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

static bool fdh_score(void)
{
    /* Resident costs follow the fixed instruction sequence. Dirty
       bounds include external service measured on the original console.
       See VR4300 User's Manual §§4.6.5–7, 4.9 and 11.3.2. */
    static const uint32_t resident[] = {36, 42, 66, 131};
    static const struct band first[] = {
        {90, 91}, {90, 91}, {97, 98}, {82, 83}, {90, 91},
        {82, 83}, {82, 83}, {82, 83},
    };
    enum { SAMPLES = PASSES * IPD_HALVES };
    bool enough = true;
    for (unsigned profile = 0; profile < FDH_PROFILES; ++profile) {
        struct accu_result base[FDH_CUT_COUNT][SAMPLES], single[SAMPLES], extra[SAMPLES];
        unsigned singles = 0, extras = 0;
        for (unsigned pass = 0; pass < PASSES; ++pass)
            for (unsigned phase = 0; phase < IPD_HALVES; ++phase) {
                for (unsigned cut = 0; cut < FDH_CUT_COUNT; ++cut) {
                    const struct fdh_row *const warm = fdh_at(pass, profile, cut, phase, 0);
                    accu_timing(&base[cut][pass * IPD_HALVES + phase], warm->clocks, resident[cut], resident[cut]);
                }
                const struct fdh_row *const pair[] = {
                    fdh_at(pass, profile, FDH_ONE_CUT, phase, 0),
                    fdh_at(pass, profile, FDH_ONE_CUT, phase, 1),
                    fdh_at(pass, profile, FDH_TWO_CUT, phase, 0),
                    fdh_at(pass, profile, FDH_TWO_CUT, phase, 1),
                };
                const int32_t cost = (int32_t)pair[1]->clocks - pair[0]->clocks;
                if (fdh_shared(pair, 2))
                    accu_timing(&single[singles++], cost, first[profile].lo, first[profile].hi);
                if (!profile && fdh_shared(pair, 4)) {
                    const int32_t total = (int32_t)pair[3]->clocks - pair[2]->clocks;
                    accu_timing(&extra[extras++], 2 * cost - total, 6, 9);
                }
            }
        for (unsigned cut = 0; cut < FDH_CUT_COUNT; ++cut)
            accu_timing_require(base[cut], SAMPLES, SAMPLES);
        if (singles >= 3)
            accu_timing_require(single, singles, 3);
        else
            enough = false;
        if (!profile) {
            if (extras >= 3)
                accu_timing_require(extra, extras, 3);
            else
                enough = false;
        }
    }
    return enough;
}

static void fdh_capture(struct accu_result *result)
{
    (void)result;
    FDH_REPORT.elapsed = TICKS_READ() - FDH_REPORT.elapsed;
    accu_probe_capture(FDH_ID, &FDH_REPORT, offsetof(struct fdh_packet, rows) + FDH_REPORT.done * sizeof(struct fdh_row));
}

static void first_dirty_pair_history(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    const uint32_t start = TICKS_READ();
    C0_WRITE_STATUS((C0_STATUS() | 0x24000000u) & ~1u);
    if (!accu_probe_claim_ai_video(result))
        return;
    FDH_REPORT = (struct fdh_packet){
        .magic = FDH_MAGIC, .version = 1, .stride = sizeof(struct fdh_row), .count = FDH_VISITS, .elapsed = start,
        .code = IPD_CODE, .body = FDH_PC(fdh_body), .close = FDH_PC(fdh_close),
        .a = IPD_A, .b = IPD_B, .resident_b = IPD_B_HIT, .walk = {IPD_WALK0, IPD_WALK1},
        .spill = IPD_SPILL, .hit = IPD_HIT, .origin = TICKS_READ(),
    };
    memcpy(FDH_REPORT.primers, fdh_primers, sizeof fdh_primers);
    accu_after_cleanup(fdh_capture);
    if ((uintptr_t)ipd_overlay_limit + sizeof *ipd_overlay_limit > IPD_WALK1 ||
        fdh_end - fdh_image > IPD_MAX_CODE / 4 || accu_refresh_devices_busy()) {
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
