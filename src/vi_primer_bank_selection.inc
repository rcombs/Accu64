#include "test_policy.h"
#include "probe_timing.h"

enum {
    RPB_PROFILE = 1, RPB_MAGIC = 0x52504231, /* RPB1 */
    RPB_LINE = 192, RPB_PLACEMENTS = 3, RPB_CELLS = 32,
    RPB_PHASE_ROWS = RHT_REPEATS * RPB_CELLS / RHT_PHASES,
    RPB_OTHER = 0x800ded80, RPB_REMOTE = 0x803ced80,
    RPB_ROWS = RPB_PLACEMENTS * RHT_MODES * RHT_REPEATS * RPB_CELLS,
    ACCU_rpb_code_OFFSET = ACCU_load_store_code_OFFSET, ACCU_rpb_code_BYTES = RPB_CODE_BYTES,
};

static const uintptr_t rpb_origins[RPB_PLACEMENTS] = {RHT_FB, RPB_OTHER, RPB_REMOTE};

struct rpb_live {
    struct rht_live worker;
    uint32_t pre_address, pre[3], post_age;
};

struct rpb_row {
    struct rht_row worker;
    uint32_t placement, uncached, shift, pre[3];
};

struct rpb_packet {
    uint32_t magic, version, stride, count, complete, flags, elapsed;
    uint32_t worker, body, close, hit, primer, line, age, pre_age, shift, before, after;
    uint32_t video[RPB_PLACEMENTS][RHT_MODES][14];
    struct rpb_row rows[RPB_ROWS];
};

#define RPB_WORK (*(struct rpb_live *)ACCU_SCRATCH(load_store_live))
#define RPB_REPORT (*(struct rpb_packet *)ACCU_SCRATCH(probe_packet))

ACCU_SCRATCH_BEFORE(rpb_code, load_store_live);
_Static_assert(RPB_OTHER >= ACCU_ORIGINAL_OPAQUE_BASE &&
               RPB_OTHER + ACCU_timed_scanout_BYTES <= ACCU_ORIGINAL_OPAQUE_BASE + ACCU_ORIGINAL_OPAQUE_BYTES &&
               ((RHT_FB ^ RPB_OTHER) & 0xffffu) == 0 && ((RHT_FB ^ RPB_REMOTE) & 0x1fffffu) == 0 &&
               offsetof(struct rpb_live, pre_address) == RPB_PRE_ADDR &&
               offsetof(struct rpb_live, pre) == RPB_PRE_OPEN &&
               offsetof(struct rpb_live, post_age) == RPB_POST_AGE &&
               sizeof RPB_WORK <= ACCU_load_store_live_BYTES && sizeof(struct rpb_row) == 232 &&
               offsetof(struct rpb_packet, rows) == 576 && sizeof RPB_REPORT + 64 <= ACCU_probe_packet_BYTES,
               "RPB1 framebuffers, worker inputs and packet layout");

extern const uint32_t rpb_image[], rpb_end[];

static void rpb_capture(struct accu_result *result)
{
    (void)result;
    RPB_REPORT.elapsed = TICKS_READ() - RPB_REPORT.elapsed;
    accu_probe_capture(RHT_FULL_ID, &RPB_REPORT, offsetof(struct rpb_packet, rows) +
                       RPB_REPORT.complete * sizeof(struct rpb_row));
}

static unsigned rpb_measure(struct rpb_row *row)
{
    struct rht_row *const r = &row->worker;
    RHT_WORK.line = r->line;
    RHT_WORK.seed = r->demand + (r->cold ? LRS_ALIAS : 0);
    const uintptr_t primer = LRS_DEMAND + LRS_PRIME;
    RPB_WORK.pre_address = row->uncached ? (uintptr_t)UncachedAddr((void *)primer) : primer;
    RPB_WORK.post_age = RHT_EDGE_AGE - RHT_PRIME_LEAD + row->shift;

    /* Each comparison uses the same physical half-line in a fresh field.
       The copied worker owns the subsequent adjacent-edge observation. */
    if (!rht_wait_line(RPB_LINE - 6))
        return BAD_EDGE;
    r->ri[0] = *rht_ri;
    const unsigned complete =
        ((unsigned (*)(const void *, struct rht_live *, const void *, unsigned))LRS_CODE)
        ((const void *)r->demand, &RHT_WORK, (const void *)RHT_HIT, r->phase);
    r->ri[1] = *rht_ri;
    if (!complete) {
        r->s.edge[1] = RHT_WORK.s.edge[1];
        r->s.beam[2] = RHT_WORK.s.beam[2];
        return BAD_EDGE;
    }
    r->s = RHT_WORK.s;
    memcpy(row->pre, RPB_WORK.pre, sizeof row->pre);
    unsigned flags = rht_inspect(r, 0);
    if (row->pre[2] != LRS_PRIME_WORD)
        flags |= BAD_DATA;
    if (row->pre[1] - row->pre[0] > 100 || (int32_t)(r->s.edge[0] - row->pre[1]) < 0 ||
        r->s.prime[0] - (r->s.edge[1] + RPB_WORK.post_age) > 32)
        flags |= BAD_EDGE;
    return flags;
}

static void rpb_score(struct accu_result *result)
{
    for (unsigned i = 0; i < RPB_REPORT.complete; ++i) {
        const struct rht_row *const r = &RPB_REPORT.rows[i].worker;
        accu_timing_check(result, (int32_t)r->clocks - (int32_t)r->first_clocks, 13, 13);
        if (!r->cold)
            accu_timing_check(result, r->first_clocks, 3, 3);
    }

    /* The exact measurements can occasionally select the other service
       interval. Grade each phase's median and retain every observation. */
    for (unsigned placement = 0; placement < RPB_PLACEMENTS; ++placement)
        for (unsigned mode = 0; mode < RHT_MODES; ++mode)
            for (unsigned phase = 0; phase < RHT_PHASES; ++phase) {
                struct signed_window primer[RPB_PHASE_ROWS];
                struct signed_window cold[2][RPB_PHASE_ROWS / 4];
                unsigned primes = 0, demands[2] = {0};
                for (unsigned i = 0; i < RPB_REPORT.complete; ++i) {
                    const struct rpb_row *const row = &RPB_REPORT.rows[i];
                    const struct rht_row *const r = &row->worker;
                    if (row->placement != placement || r->mode != mode || r->phase != phase)
                        continue;
                    /* The owning result row uses CPU clocks. */
                    const int32_t post = 2 * (r->s.prime[1] - r->s.prime[0]);
                    primer[primes++] = (struct signed_window){post, post};
                    if (r->cold) {
                        const unsigned alternate = r->demand == RHT_ALT;
                        const int32_t first = r->first_clocks;
                        cold[alternate][demands[alternate]++] = (struct signed_window){first, first};
                    }
                }
                const bool original = placement == 0;
                const struct signed_window post = original && mode != RHT_EMPTY ?
                    (struct signed_window){40, 42} : (struct signed_window){32, 34};
                const struct signed_window primary = original && mode == RHT_VISIBLE ?
                    (struct signed_window){43, 44} : (struct signed_window){36, 37};
                accu_score_median_overlaps(primer, primes, post);
                accu_score_median_overlaps(cold[0], demands[0], primary);
                accu_score_median_overlaps(cold[1], demands[1], (struct signed_window){43, 44});
            }
}

static void rpb_run(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    if (!accu_expansion_workspace(RPB_REMOTE & 0x1fffffffu, ACCU_timed_scanout_BYTES)) {
        accu_skip(result, ACCU_SKIP_EXPANSION);
        return;
    }
    const uint32_t start = TICKS_READ();
    memset(&RPB_REPORT, 0, offsetof(struct rpb_packet, rows));
    RPB_REPORT.magic = RPB_MAGIC;
    RPB_REPORT.version = 1;
    RPB_REPORT.stride = sizeof(struct rpb_row);
    RPB_REPORT.count = RPB_ROWS;
    RPB_REPORT.elapsed = start;
    RPB_REPORT.worker = LRS_CODE;
    RPB_REPORT.body = LRS_CODE + LRS_BODY_OFF;
    RPB_REPORT.close = LRS_CODE + RHT_CLOSE;
    RPB_REPORT.hit = RHT_HIT;
    RPB_REPORT.primer = LRS_DEMAND + LRS_PRIME;
    RPB_REPORT.line = RPB_LINE;
    RPB_REPORT.age = RHT_EDGE_AGE;
    RPB_REPORT.pre_age = RPB_PRE_AGE;
    RPB_REPORT.shift = RPB_POST_SHIFT;
    C0_WRITE_STATUS((C0_STATUS() | 0x24000000u) & ~1u);
    accu_probe_save_video();
    accu_on_cleanup(accu_probe_restore_video);
    accu_after_cleanup(rpb_capture);
    RPB_REPORT.before = accu_refresh_devices_busy();
    if (RPB_REPORT.before || 4 * (rpb_end - rpb_image) != RPB_CODE_BYTES) {
        RPB_REPORT.flags = BAD_SETUP;
        goto done;
    }
    accu_install_code(ACCU_SCRATCH(rpb_code), rpb_image, RPB_CODE_BYTES);
    rht_install_slots(&(const struct rht_row){.op = RHT_FIRST_ONLY});
    for (unsigned visit = 0; visit < RHT_REPEATS; ++visit) {
        for (unsigned p = 0; p < RPB_PLACEMENTS; ++p) {
            const unsigned placement = visit ? RPB_PLACEMENTS - 1 - p : p;
            const uintptr_t framebuffer = rpb_origins[placement];
            if (!rht_configure(framebuffer)) {
                RPB_REPORT.flags = BAD_SETUP;
                goto done;
            }
            rht_prepare(framebuffer);
            for (unsigned m = 0; m < RHT_MODES; ++m) {
                const unsigned mode = visit ? RHT_MODES - 1 - m : m;
                uint32_t *const video = RPB_REPORT.video[placement][mode];
                if (!rht_video(mode, video) || video[1] != (framebuffer & 0x1fffffffu) ||
                    !rht_wait_line(2) || !rht_wait_line(0)) {
                    RPB_REPORT.flags = BAD_SETUP;
                    goto done;
                }
                for (unsigned i = 0; i < RPB_CELLS; ++i) {
                    const unsigned cell = visit ? RPB_CELLS - i - 1 : i;
                    struct rpb_row *const row = &RPB_REPORT.rows[RPB_REPORT.complete++];
                    *row = (struct rpb_row){
                        .worker = {
                            .mode = mode, .visit = visit, .ordinal = cell, .line = RPB_LINE,
                            .demand = cell & 4 ? RHT_ALT : LRS_DEMAND, .op = RHT_FIRST_ONLY,
                            .cold = (cell >> 1) & 1, .phase = cell & 1,
                        },
                        .placement = placement, .uncached = !!(cell & 16),
                        .shift = cell & 8 ? RPB_POST_SHIFT : 0,
                    };
                    row->worker.flags = rpb_measure(row);
                    RPB_REPORT.flags |= row->worker.flags;
                    if (row->worker.flags)
                        goto done;
                }
            }
            const volatile uint32_t *const scan = UncachedAddr((void *)framebuffer);
            if (scan[0] != RHT_COLOR || scan[RHT_SCAN_WORDS - 1] != RHT_COLOR)
                RPB_REPORT.flags |= BAD_DATA;
        }
    }
done:
    RPB_REPORT.after = accu_refresh_devices_busy();
    if (RPB_REPORT.after)
        RPB_REPORT.flags |= BAD_DEVICE;
    accu_exact(result, RPB_REPORT.flags, 0);
    if (!RPB_REPORT.flags && RPB_REPORT.complete == RPB_ROWS)
        rpb_score(result);
}

static const struct accu_parameter_range rpb_ranges[] = {
    {RPB_PROFILE, RPB_PROFILE, 1, "VI primer and framebuffer placement"},
};
static const struct accu_parameters rpb_parameters = {
    .ranges = rpb_ranges, .range_count = sizeof rpb_ranges / sizeof *rpb_ranges,
};
const struct accu_test_meta accu_meta_1594 = {.parameters = &rpb_parameters};
