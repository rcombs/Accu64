#include "cpu/count_phase.h"
#include "icache_index_refresh_layout.h"
#include "rdp/rdp_test.h"
#include "scratch_code.h"
#include "test_policy.h"

enum {
    IRE_MAGIC = 0x49524531, /* IRE1 */
    IRE_FORWARD = ACCU_RECIPROCAL_FORWARD, IRE_REVERSE = ACCU_RECIPROCAL_REVERSE,
    IRE_COMPACT = ACCU_RECIPROCAL_COMPACT,
    IRE_HOT = 0, IRE_UNCACHED, IRE_ROUTES,
    IRE_SHAM = 0, IRE_DISJOINT, IRE_SELF, IRE_OPS,
    IRE_PHASES = 2, IRE_BANKS = 2,
};
static const int16_t ire_offsets[IRE_ROUTES][13] = {
    [IRE_HOT] = {-192, -64, -40, -28, -20, -16, -12, -8, 0, 8, 20, 48, 144},
    [IRE_UNCACHED] = {-224, -160, -128, -112, -104, -96, -88, -80, -72, -60, -40, 0, 144},
};
static const int16_t ire_compact[IRE_ROUTES][3] = {
    [IRE_HOT] = {-192, 8, 144},
    [IRE_UNCACHED] = {-224, -88, 144},
};
enum {
    IRE_OFFSETS = sizeof ire_offsets[0] / sizeof ire_offsets[0][0],
    IRE_PER_AGE = IRE_PHASES * IRE_BANKS * IRE_OPS,
    IRE_CELLS = IRE_ROUTES * IRE_OFFSETS * IRE_PER_AGE,
};
struct ire_read {
    uint32_t lo, value, hi;
};
struct ire_sample {
    uint32_t origin;
    int32_t offset;
    uint32_t phase, entry, operand, bank;
    struct ire_read pre[2], confirm, follow;
    uint32_t projected, stamp[6], tail, body[2], cursor, before[2], after[2], done;
};
struct ire_live {
    struct ire_sample sample;
    uint64_t saved[9];
};
struct ire_row {
    uint32_t visit, route, op, flags, clocks;
    struct ire_sample s;
};
struct ire_packet {
    uint32_t magic, version, profile, expected, complete, flags, stride;
    uint32_t runner, launch, tail, close, body, elapsed;
    struct device_state before, after;
    struct ire_row row[VISITS * IRE_CELLS];
};
enum {
    ACCU_ire_run_OFFSET = IRE_RUN - ACCU_SCRATCH_BASE,
    ACCU_ire_run_BYTES = IRE_BYTES,
    ACCU_ire_work_OFFSET = IRE_WORK - ACCU_SCRATCH_BASE,
    ACCU_ire_work_BYTES = IRE_WORK_BYTES,
};
#define IRE_LIVE (*(struct ire_live *)ACCU_SCRATCH(ire_work))
#define IRE_PACKET (*(struct ire_packet *)ACCU_SCRATCH(probe_packet))
ACCU_SCRATCH_CHECK(ire_run, IRE_BYTES, 32);
ACCU_SCRATCH_CHECK(ire_work, IRE_WORK_BYTES, 8);
ACCU_SCRATCH_BEFORE(ire_run, ic_index_target);
ACCU_SCRATCH_BEFORE(ic_index_target, ire_work);
ACCU_SCRATCH_BEFORE(ire_work, probe_packet);
_Static_assert(IRE_RUN > IC_INDEX_CODE + IC_INDEX_LINE &&
               (IRE_RUN & 0x3fff) + IRE_BYTES <= 0x4000 &&
               !(IC_INDEX_CODE & 0x3fff) && !(IC_INDEX_TARGET & 0x3fff),
               "IRE1 body and disjoint operand leave the cached runner resident");
_Static_assert(offsetof(struct ire_sample, pre) == IRE_PRE &&
               offsetof(struct ire_sample, confirm) == IRE_CONFIRM &&
               offsetof(struct ire_sample, stamp) == IRE_STAMP &&
               offsetof(struct ire_sample, done) == IRE_DONE &&
               offsetof(struct ire_live, saved) == IRE_SAVED &&
               sizeof IRE_LIVE == IRE_WORK_BYTES && sizeof(struct ire_row) == 156 &&
               offsetof(struct ire_packet, row) == 180 && sizeof IRE_PACKET <= ACCU_probe_packet_BYTES,
               "IRE1 trace and fixed assembly layout");

extern const uint32_t ire_image[], ire_launch[], ire_tail[], ire_close[];

static bool ire_period(const struct ire_read *a, const struct ire_read *b, unsigned periods)
{
    const int32_t lo = (int32_t)(b->lo - a->hi);
    const int32_t hi = (int32_t)(b->hi - a->lo);
    const int32_t expected = periods * RCS_PERIOD;
    return lo <= expected + 2 && hi >= expected - 2;
}

static unsigned ire_check(struct ire_row *r, uint32_t refresh)
{
    const struct ire_sample *const s = &r->s;
    if (!s->done)
        return BAD_APERTURE;
    unsigned bad = 0;
    const struct ire_read *const reads[] = {&s->pre[0], &s->pre[1], &s->confirm, &s->follow};
    for (unsigned i = 0; i < sizeof reads / sizeof *reads; ++i) {
        const struct ire_read *const read = reads[i];
        if (read->hi - read->lo - 1 > 127 ||
            ((read->value ^ refresh) & ~0x10000u) ||
            (read->value & 0x10000u) != (s->bank ^ ((i & 1) * 0x10000u)))
            bad |= BAD_APERTURE;
    }
    /* A visible BANK change can be one cadence slot later. The
       quiet confirmation still witnesses the new bit in the timed
       opportunity. Use exact cadence alternatives for its neighbors. */
    const bool preceding = ire_period(&s->pre[0], &s->pre[1], 1) ||
                           ire_period(&s->pre[0], &s->pre[1], 2);
    const bool following = ire_period(&s->pre[1], &s->follow, 2) ||
                           ire_period(&s->pre[1], &s->follow, 3);
    const int32_t opening = (int32_t)(s->stamp[2] - s->projected);
    if (!preceding || !following ||
        opening - s->offset < -16 || opening - s->offset > 16 ||
        s->confirm.lo - s->projected - IRE_CONFIRM_AGE > 32)
        bad |= BAD_APERTURE;
    if (!accu_count_phase_cycles(s->stamp, &r->clocks) ||
        (2 * ((s->stamp[2] - s->origin) % 3) + s->stamp[1] - s->stamp[0] - 1) % 6 != s->phase ||
        s->tail - s->stamp[2] > 160 || s->body[0] - s->tail > 160 ||
        s->body[1] - s->body[0] - 1 > 159 || s->stamp[3] - s->body[1] > 160 ||
        s->cursor != s->operand + IC_INDEX_LINE)
        bad |= BAD_APERTURE;
    if (!expected_tag(s->before[0], IC_INDEX_CODE, true) ||
        !expected_tag(s->after[0], IC_INDEX_CODE, true) ||
        !expected_tag(s->before[1], IC_INDEX_TARGET + IC_INDEX_LINE, true) ||
        !expected_tag(s->after[1], IC_INDEX_TARGET + IC_INDEX_LINE, r->op != IRE_DISJOINT))
        bad |= BAD_TAG;
    return bad;
}

static void ire_grade(struct accu_result *result, const struct ire_packet *p)
{
    static const uint16_t quiet_clocks[IRE_ROUTES][IRE_OPS] = {{17, 22, 65}, {210, 216, 258}};
    for (unsigned i = 0; i < p->complete; ++i) {
        const struct ire_row *const r = &p->row[i];
        const struct ire_sample *const s = &r->s;
        const bool cached = r->route == IRE_HOT;
        const bool quiet = cached ? s->offset <= -40 || s->offset >= 48 :
                                    s->offset <= -160 || s->offset >= 144;
        const unsigned half = s->stamp[1] - s->stamp[0] - 1;
        if (cached || quiet) {
            /* The warmed entry remains ahead of CACHE even when
               refresh delays the restart. Separate its stamps from
               the body and return. Count is half-rate (VR4300 §6.3.3). */
            const unsigned entry = (cached ? 3 : 67) + half;
            const unsigned launch = cached ? 2 : 18;
            accu_timing_check(result, s->body[0] - s->stamp[2], entry, entry);
            accu_timing_check(result, s->body[0] - s->tail, launch, launch);
        }
        if (quiet || (cached && r->op != IRE_SELF)) {
            const unsigned clocks = quiet_clocks[r->route][r->op];
            const unsigned body = r->op == IRE_SHAM ? 3 - half : r->op == IRE_DISJOINT ? 5 :
                                  cached ? 27 - half : 27;
            accu_timing_check(result, s->body[1] - s->body[0], body, body);
            accu_timing_check(result, r->clocks, clocks, clocks);
        } else if (cached && s->offset == 8) {
            /* At this interior cut, both BANK directions delay the
               self refill. The early onset and last release cuts
               can straddle the aperture and remain diagnostic. */
            accu_timing_check(result, r->clocks, 85, 127);
        }
    }
}

static void ire_run(struct accu_result *result, unsigned profile)
{
    struct ire_packet *const p = &IRE_PACKET;
    const uint32_t start = TICKS_READ();
    const bool compact = profile == IRE_COMPACT;
    const unsigned ages = compact ? sizeof ire_compact[0] / sizeof ire_compact[0][0] : IRE_OFFSETS;
    const unsigned cells = IRE_ROUTES * ages * IRE_PER_AGE;
    *p = (struct ire_packet){
        .magic = IRE_MAGIC, .version = 1, .profile = profile, .expected = VISITS * cells,
        .stride = sizeof p->row[0], .runner = IRE_RUN, .body = IC_INDEX_CODE,
        .launch = IRE_RUN + 4 * (ire_launch - ire_image),
        .tail = IRE_RUN + 4 * (ire_tail - ire_image), .close = IRE_RUN + 4 * (ire_close - ire_image),
    };
    accu_probe_save_video();
    accu_on_cleanup(accu_probe_restore_video);
    const uint32_t status = C0_STATUS();
    C0_WRITE_STATUS(status & ~1u);
    uint32_t tags[2], origin;
    __asm__ volatile("mfc0 %0,$28; mfc0 %1,$29" : "=r"(tags[0]), "=r"(tags[1]));
    if (!setup_video(false)) {
        p->flags = BAD_DEVICE;
        goto done;
    }
    p->before = devices();
    if (!idle(&p->before, false) || !(p->before.refresh & ICACHE_BANK_ENABLED) ||
        !accu_rdp_entry_phase(&origin)) {
        p->flags = BAD_DEVICE;
        goto done;
    }

    accu_install_code((void *)IRE_RUN, ire_image, IRE_BYTES);
    volatile uint32_t *const body = UncachedAddr((void *)IC_INDEX_CODE);
    for (unsigned visit = 0; visit < VISITS; ++visit)
        for (unsigned i = 0; i < cells; ++i) {
            const unsigned k = ((visit != 0) != (profile == IRE_REVERSE)) ? cells - 1 - i : i;
            const unsigned op = k % IRE_OPS;
            const unsigned phase = k / IRE_OPS % IRE_PHASES * 3;
            const unsigned bank = k / (IRE_OPS * IRE_PHASES) % IRE_BANKS;
            const unsigned age = k / IRE_PER_AGE % ages;
            const unsigned route = k / (IRE_PER_AGE * ages);
            uint32_t image[IC_INDEX_LINE / 4];
            memcpy(image, icache_index_program, sizeof image);
            image[IC_INDEX_OPCODE / 4] = op == IRE_SHAM ? SHAM_WORD : CACHE_WORD;
            accu_install_code((void *)IC_INDEX_CODE, image, sizeof image);
            IRE_LIVE.sample = (struct ire_sample){
                .origin = origin, .offset = compact ? ire_compact[route][age] : ire_offsets[route][age],
                .phase = phase,
                .entry = p->tail | (route == IRE_UNCACHED ? 0x20000000u : 0),
                .operand = IC_INDEX_TARGET + (op == IRE_DISJOINT ? IC_INDEX_LINE : 0),
                .bank = bank * 0x10000u,
            };
            ((void (*)(struct ire_live *))IRE_RUN)(&IRE_LIVE);
            struct ire_row *const r = &p->row[p->complete++];
            *r = (struct ire_row){.visit = visit, .route = route, .op = op, .s = IRE_LIVE.sample};
            r->flags = ire_check(r, p->before.refresh);
            for (unsigned word = 0; word < IC_INDEX_LINE / 4; ++word)
                if (body[word] != image[word])
                    r->flags |= BAD_CODE;
            p->flags |= r->flags;
        }

    p->after = devices();
    if (!idle(&p->after, false) || p->before.dpc_status != p->after.dpc_status ||
        ((p->before.refresh ^ p->after.refresh) & ~0x10000u))
        p->flags |= BAD_DEVICE;
done:
    __asm__ volatile("mtc0 %0,$28; mtc0 %1,$29; nop; nop; nop" :: "r"(tags[0]), "r"(tags[1]) : "memory");
    C0_WRITE_STATUS(status);
    if (p->complete != p->expected)
        p->flags |= BAD_APERTURE;
    p->elapsed = TICKS_READ() - start;
    data_cache_hit_writeback(p, offsetof(struct ire_packet, row) + p->complete * p->stride);
    accu_probe_capture(IC_INDEX_ID, p, offsetof(struct ire_packet, row) + p->complete * p->stride);
    accu_exact(result, p->flags, 0);
    if (!p->flags)
        ire_grade(result, p);
}

