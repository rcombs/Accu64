#include "cpu/count_phase.h"

enum { BBR_ID = 2869, BBR_REVERSE = 8, BBR_PREFIXES = 36 };
static const int8_t bbr_shift[] = {-16, 16, 32, 48};
enum { BBR_MODES = 2, BBR_DEFAULT_PER_MODE = 3, BBR_DEFAULT_ROWS = BBR_MODES * BBR_DEFAULT_PER_MODE,
       BBR_GAP = 1, BBR_SHIFT_PREFIXES = 3,
       BBR_CASES = BBR_PREFIXES + sizeof bbr_shift * BBR_SHIFT_PREFIXES,
       BBR_MAX_ROWS = BBS_VISITS * BBS_PHASES * BBR_MODES * BBV_PLACES * BBR_CASES };
enum { BBR_CLOSE_PHASE = 512 };
static size_t bvp_compact(void *packet, uint32_t origin, uint32_t *image, size_t bytes, uint32_t *flags);

struct bbr_live { struct bbs_live sample; uint32_t close[3]; };
struct bbr_row {
    struct bbs_row sample;
    uint32_t prefix, mode, close[3], cycles, pre_age;
};
struct bbr_packet {
    uint32_t magic, version, stride, profile, count, expected, flags, elapsed;
    uint32_t origin, line, load_pc, scanout, control, vertical, horizontal, gap, ring[BBV_PLACES];
    struct bbr_row row[BBR_MAX_ROWS];
};
#define BBR_LIVE (*(struct bbr_live *)ACCU_SCRATCH(cache_pressure_live))
#define BBR_PACKET (*(struct bbr_packet *)ACCU_SCRATCH(probe_packet))

_Static_assert(offsetof(struct bbr_live, close) == BBR_CLOSE && sizeof BBR_LIVE <= ACCU_cache_pressure_live_BYTES &&
               sizeof(struct bbr_row) == 188 && offsetof(struct bbr_packet, row) == 72 &&
               sizeof BBR_PACKET <= ACCU_probe_packet_BYTES, "Parked ring prefix packet");
extern const uint32_t accu_bbs_warm_end[], accu_bbs_pre_age[], accu_bbs_exit[], accu_bbr_close[], accu_bbr_end[];
extern const uint32_t accu_bbr_register_step[];
extern const uint32_t accu_bbr_edge_hook[], accu_bbr_precise_edge[], accu_bbr_precise_end[];
extern const uint32_t accu_bbr_high_edge[], accu_bbr_high_end[];
enum bbr_edge_kind { BBR_EDGE_CURRENT, BBR_EDGE_CAUSE, BBR_EDGE_HIGH };

static void bbr_install(uint32_t *image, size_t bytes, unsigned prefix, unsigned pre_age,
                        unsigned line, unsigned spacing, bool dma, bool register_delay, enum bbr_edge_kind edge)
{
    const unsigned exit = accu_bbs_exit - accu_bbs_worker;
    const unsigned warm = accu_bbs_warm_end - accu_bbs_worker;
    const unsigned age = accu_bbs_pre_age - accu_bbs_worker;
    bbs_image(image, bytes, spacing, dma, prefix, line);
    image[warm] = (image[warm] & 0xffff0000) | bytes;
    image[age] = (image[age] & 0xffff0000) | pre_age;
    /* BEQ zero,zero to the post-loop phase reads. Its delay slot is
       the same cached record store used by the unmodified worker. */
    image[exit] = 0x10000000 | (accu_bbr_close - accu_bbs_exit - 1);
    if (register_delay)
        image[accu_bbs_load - accu_bbs_worker] = *accu_bbr_register_step;
    if (edge != BBR_EDGE_CURRENT) {
        const unsigned hook = accu_bbr_edge_hook - accu_bbs_worker;
        const uint32_t *const entry = edge == BBR_EDGE_HIGH ? accu_bbr_high_edge : accu_bbr_precise_edge;
        image[hook] = 0x10000000 | (entry - accu_bbr_edge_hook - 1);
        image[hook + 1] = 0;
    }
    accu_install_code(bbs_worker, image, bytes);
}

static bool bbr_sample_with_edge(struct bbr_row *row, uint32_t origin, uint32_t *image, size_t size,
                                 const uint32_t *ring, unsigned words, uint32_t trailing,
                                 unsigned line, uint32_t vertical, uint32_t horizontal, bool register_delay,
                                 struct bbr_cause *cause, enum bbr_edge_kind edge)
{
    struct bbs_row *const r = &row->sample;
    if ((vi_control[9] != horizontal || vi_control[10] != vertical) &&
        !accu_vi_start_scanout(BBS_VI_CONTROL, horizontal, vertical)) {
        r->flags |= BBS_SETUP;
        return false;
    }
    memset(BBR_LIVE.close, 0, sizeof BBR_LIVE.close);
    bbr_install(image, size, row->prefix, row->pre_age, line, r->spacing, r->arm % BBS_ARMS != BBS_IDLE,
                register_delay, edge);
    volatile const uint32_t *const load = UncachedAddr(ring);
    const bool complete = bbs_visit_anchored(r, origin, load, &bbs_transfer[BBS_CLIPPED], false,
                                            row->prefix, line, row->pre_age, cause);
    memcpy(row->close, BBR_LIVE.close, sizeof row->close);
    const struct bbs_live *const s = &r->sample;
    const uint32_t stamp[6] = {s->open[0], s->open[1], s->open[2], row->close[0], row->close[1], row->close[2]};
    uint32_t cycles;
    if (accu_count_phase_cycles(stamp, &cycles) && cycles > BBR_TAP_CLOCKS &&
        row->close[0] - (s->open[2] + s->elapsed) == BBR_TAP_CLOCKS / 2) {
        row->cycles = cycles - BBR_TAP_CLOCKS;
    } else {
        r->flags |= BBR_CLOSE_PHASE;
    }
    if (vi_control[0] != BBS_VI_CONTROL || vi_control[9] != horizontal || vi_control[10] != vertical)
        r->flags |= BBS_DEVICE;
    if (load[-1] != bbs_ring_guard || load[words] != trailing)
        r->flags |= BBS_RING;
    return complete;
}

static bool bbr_sample_anchored(struct bbr_row *row, uint32_t origin, uint32_t *image, size_t size,
                                const uint32_t *ring, unsigned words, uint32_t trailing,
                                unsigned line, uint32_t vertical, uint32_t horizontal, bool register_delay,
                                struct bbr_cause *cause)
{
    return bbr_sample_with_edge(row, origin, image, size, ring, words, trailing, line, vertical, horizontal,
                                register_delay, cause, cause ? BBR_EDGE_CAUSE : BBR_EDGE_CURRENT);
}

static bool bbr_sample_window(struct bbr_row *row, uint32_t origin, uint32_t *image, size_t size,
                              const uint32_t *ring, unsigned words, uint32_t trailing,
                              unsigned line, uint32_t vertical, uint32_t horizontal, bool register_delay)
{
    return bbr_sample_anchored(row, origin, image, size, ring, words, trailing,
                               line, vertical, horizontal, register_delay, NULL);
}

static bool bbr_sample_at(struct bbr_row *row, uint32_t origin, uint32_t *image, size_t size,
                          const uint32_t *ring, unsigned words, uint32_t trailing,
                          unsigned line, uint32_t vertical)
{
    const uint32_t horizontal = row->mode == BBV_VISIBLE ? BBS_VI_H : 0;
    return bbr_sample_window(row, origin, image, size, ring, words, trailing, line, vertical, horizontal, false);
}

static bool bbr_sample(struct bbr_row *row, uint32_t origin, uint32_t *image, size_t size,
                       const uint32_t *ring, unsigned words, uint32_t trailing)
{
    return bbr_sample_at(row, origin, image, size, ring, words, trailing, BEAM_VISIBLE, BBS_VI_V);
}

static void bbr_grade_rows(const struct bbr_packet *p)
{
    /* Closed timing is 50 clocks through the first tap, then 45 per
       extra dependent iteration. Keep boundary rows with moving fetch
       edges observational, including the later 36-load cut where the
       other-bank return also varies at the same phase. The graded cuts
       distinguish the initial pulse, quiet return, and bank split. */
    static const uint16_t visible[BBR_PREFIXES + 1][BBV_PLACES][2] = {
        [1] = {{50, 50}, {50, 50}},
        [2] = {{114, 143}, {108, 138}},
        [24] = {{1236, 1272}, {1172, 1220}},
    };
    for (unsigned i = 0; i < p->count; ++i) {
        const struct bbr_row *const row = &p->row[i];
        const unsigned idle = 50 + 45 * (row->prefix - 1);
        const unsigned place = row->sample.arm / BBS_ARMS;
        if (row->mode == BBV_CLOSED || row->pre_age == BBS_PRE_AGE + 48) {
            accu_timing_in_range(row->cycles, idle, idle);
        } else if (row->pre_age == BBS_PRE_AGE) {
            const uint16_t *const limit = visible[row->prefix][place];
            if (limit[0])
                accu_timing_in_range(row->cycles, limit[0], limit[1]);
        }
    }
}

static bool bbr_same_opening(const struct bbr_row *const *rows, unsigned count)
{
    uint32_t lo = 0, hi = UINT32_MAX;
    const struct bbs_live *const first = &rows[0]->sample.sample;
    for (unsigned i = 0; i < count; ++i) {
        const struct bbs_live *const s = &rows[i]->sample.sample;
        const uint32_t entry_lo = s->open[2] - s->beam_hi, entry_hi = s->open[2] - s->beam_lo;
        if (entry_lo > lo)
            lo = entry_lo;
        if (entry_hi < hi)
            hi = entry_hi;
        /* RI BANK can flip with field age. Match the programmed bits. */
        if (((s->before.ri ^ first->before.ri) | (s->after.ri ^ first->after.ri)) & ~0x10000u)
            return false;
    }
    return lo <= hi;
}

static void bbr_grade_quartet(struct bbr_packet *p, const struct bbr_row *const quartet[4])
{
    if (!bbr_same_opening(quartet, 4)) {
        p->flags |= BBS_MATCH;
        return;
    }
    const unsigned n = quartet[0]->prefix;
    if ((n == 1 || n == 24) && quartet[0]->pre_age == BBS_PRE_AGE) {
        const int32_t open = (int32_t)quartet[0]->cycles - (int32_t)quartet[1]->cycles;
        const int32_t closed = (int32_t)quartet[2]->cycles - (int32_t)quartet[3]->cycles;
        accu_timing_in_range(open - closed, n == 1 ? 0 : 24, n == 1 ? 0 : 96);
    }
}

static void bbr_grade_pairs(struct bbr_packet *p, unsigned cohort, unsigned visits)
{
    for (unsigned pass = 0; pass < visits; ++pass) {
        const struct bbr_row *const rows = &p->row[pass * cohort];
        const bool reverse = rows->sample.visit;
        for (unsigned cut = 0; cut < cohort / (2 * BBV_PLACES); ++cut) {
            const unsigned visible = cut * BBV_PLACES;
            const unsigned closed = visible + cohort / 2;
            const struct bbr_row *quartet[4];
            for (unsigned place = 0; place < BBV_PLACES; ++place) {
                quartet[place] = &rows[reverse ? cohort - 1 - visible - place : visible + place];
                quartet[place + BBV_PLACES] = &rows[reverse ? cohort - 1 - closed - place : closed + place];
            }
            bbr_grade_quartet(p, quartet);
        }
    }
}

static void bbr_profile(struct accu_result *result, unsigned profile)
{
    const uint32_t start = TICKS_READ();
    const unsigned phases = profile ? BBS_PHASES : 1;
    const unsigned visits = profile ? BBS_VISITS : 1;
    const unsigned group_size = profile ? phases * BBR_CASES * BBV_PLACES : BBR_DEFAULT_PER_MODE;
    const unsigned cohort = BBR_MODES * group_size;
    const size_t bytes = (accu_bbr_end - accu_bbs_worker) * sizeof(uint32_t);
    struct bbr_packet *const p = &BBR_PACKET;
    *p = (struct bbr_packet){.magic = 0x42425231, /* BBR1 */
        .version = profile ? 2 : 5, .stride = sizeof(struct bbr_row), .profile = profile, .expected = cohort * visits,
        .line = BEAM_VISIBLE, .load_pc = (uintptr_t)bbs_worker + 4 * (accu_bbs_load - accu_bbs_worker),
        .scanout = BEAM_FULL_SCANOUT, .control = BBS_VI_CONTROL, .vertical = BBS_VI_V, .horizontal = BBS_VI_H,
        .gap = BBR_GAP, .ring = {BEAM_FULL_LOAD, BBS_OTHER_BANK},
    };
    size_t preload_bytes = 0;
    uint8_t *const full = accu_expansion_workspace(BEAM_FULL_LOAD, BEAM_FULL_SOURCE - BEAM_FULL_LOAD + PROGRESS_SPAN);
    uint32_t *ring[BBV_PLACES];
    if (!full || !accu_guard_rcp_origin(&p->origin) || bytes > ACCU_cache_pressure_code_BYTES) {
        p->flags = BBS_SETUP;
        goto done;
    }
    for (unsigned place = 0; place < BBV_PLACES; ++place) {
        uint32_t *const guard = accu_expansion_workspace(p->ring[place] - 4, sizeof beam_load_words + 8);
        if (!guard) {
            p->flags = BBS_SETUP;
            goto done;
        }
        ring[place] = guard + 1;
    }
    if (!bbs_prepare(result, full, ring, BBV_PLACES, false)) {
        p->flags = BBS_SETUP;
        goto done;
    }

    uint32_t image[ACCU_cache_pressure_code_BYTES / sizeof(uint32_t)];
    for (unsigned pass = 0; pass < visits; ++pass) {
        const unsigned visit = pass ^ (profile == BBR_REVERSE);
        for (unsigned i = 0; i < cohort; ++i) {
            const unsigned slot = visit ? cohort - i - 1 : i;
            const unsigned compact = slot % BBR_DEFAULT_PER_MODE;
            const unsigned place = profile ? slot % BBV_PLACES : compact == 2;
            const unsigned cut = slot / BBV_PLACES % BBR_CASES;
            const bool shifted = cut >= BBR_PREFIXES;
            const unsigned shift = cut - BBR_PREFIXES;
            struct bbr_row *const row = &p->row[p->count++];
            *row = (struct bbr_row){
                .sample = {.visit = visit, .phase = 3 * (slot / (BBV_PLACES * BBR_CASES) % phases),
                           .spacing = BBR_GAP, .arm = place * BBS_ARMS, .bytes_lo = -1, .bytes_hi = -1},
                .prefix = shifted ? 1 + shift % BBR_SHIFT_PREFIXES : profile ? cut + 1 : compact ? 24 : 1,
                .mode = BBV_VISIBLE + slot / group_size,
                .pre_age = BBS_PRE_AGE + (shifted ? bbr_shift[shift / BBR_SHIFT_PREFIXES] : 0),
            };
            const bool complete = bbr_sample(row, p->origin, image, bytes, ring[place], 1024,
                                             place ? bbs_ring_guard : 0);
            p->flags |= row->sample.flags;
            if (!complete)
                goto done;
        }
    }
    if (!profile && !p->flags)
        preload_bytes = bvp_compact(&p->row[cohort], p->origin, image, bytes, &p->flags);
done:
    p->elapsed = TICKS_READ() - start;
    if (p->count != p->expected)
        p->flags |= BBS_SETUP;
    if (!p->flags) {
        bbr_grade_rows(p);
        if (profile) {
            bbr_grade_pairs(p, cohort, visits);
        } else {
            const struct bbr_row *const first[] = {&p->row[0], &p->row[3]};
            const struct bbr_row *const tail[] = {&p->row[1], &p->row[2], &p->row[4], &p->row[5]};
            if (!bbr_same_opening(first, 2))
                p->flags |= BBS_MATCH;
            bbr_grade_quartet(p, tail);
        }
    }
    accu_exact(result, p->flags, 0);
    accu_probe_capture(profile ? BBS_ID : BBR_ID, p,
                       offsetof(struct bbr_packet, row) + p->count * sizeof p->row[0] + preload_bytes);
}

static void bbr_default(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    bbr_profile(result, 0);
}

#undef BBR_PACKET
#undef BBR_LIVE

#include "rsp_beam_row_reuse.inc"
#include "rsp_beam_cadence.inc"
#include "rsp_beam_preload.inc"
#include "rsp_beam_first_fetch.inc"
#include "rsp_beam_precision.inc"
