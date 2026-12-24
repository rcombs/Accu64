#include "scratch_code.h"

enum {
    RUC_FORWARD = 2, RUC_REVERSE = 3, RUC_MAGIC = 0x52554331, /* RUC1 */
    RUC_SECOND = 4, RUC_FINAL = 8, RUC_COPY_ONE, RUC_COPY_TWO, RUC_NATIVE_ONE, RUC_NATIVE_TWO, RUC_POINTS,
    RUC_FIRST_BRANCH = 9, RUC_REPEAT_BRANCH, RUC_CLOSE,
};
static const struct reuse_arm ruc_arms[] = {{LOCAL, 0}, {FAR, 0}, {LOCAL, LINE}};
enum {
    RUC_GEOMETRIES = sizeof ruc_arms / sizeof *ruc_arms,
    RUC_VISITS = RUC_GEOMETRIES * 2 * DISTANCE_PHASES * RUC_POINTS,
    RUC_ROWS = DISTANCE_ORDERS * RUC_VISITS,
    RUC_BAD_STAMPS = 0x100, RUC_BAD_FIXTURE = 0x200, RUC_BAD_APERTURE = 0x400,
    ACCU_reuse_cut_code_OFFSET = REUSE_CUT_CODE_OFFSET, ACCU_reuse_cut_code_BYTES = REUSE_CUT_CODE_BYTES,
};

struct reuse_cut_sample {
    struct reuse_distance_sample base;
    uint32_t primary_b, tags[3];
};
struct reuse_cut_row {
    uint32_t order, phase, arm, dirty, point, flags, cycles, address[4];
    struct reuse_cut_sample sample;
};
struct reuse_cut_packet {
    uint32_t magic, version, profile, stride, expected, count, flags, origin, h_sync, leap, code, worker[2];
    struct reuse_cut_row rows[RUC_ROWS];
};
#define REUSE_CUT_PACKET (*(struct reuse_cut_packet *)ACCU_SCRATCH(probe_packet))
ACCU_SCRATCH_CHECK(reuse_cut_code, REUSE_CUT_CODE_BYTES, 32);
ACCU_SCRATCH_BEFORE(reuse_cut_code, reuse_ram);
ACCU_SCRATCH_BEFORE(reuse_ram, probe_packet);
_Static_assert(offsetof(struct reuse_cut_sample, primary_b) == REUSE_CUT_B &&
               offsetof(struct reuse_cut_sample, tags) == REUSE_CUT_TAGS &&
               sizeof(struct reuse_cut_row) == 148 && offsetof(struct reuse_cut_packet, rows) == 52 &&
               sizeof REUSE_CUT_PACKET <= ACCU_probe_packet_BYTES, "Reuse cut sampler and packet layout");
extern const uint32_t ruc_clean[], ruc_clean_end[], ruc_clean_sites[];
extern const uint32_t ruc_dirty[], ruc_dirty_end[], ruc_dirty_sites[];

static uint32_t ruc_branch(uint32_t opcode, unsigned from, unsigned to)
{
    return (opcode & 0xffff0000u) | (((to - from - 4) / 4) & 0xffffu);
}

static void ruc_install(bool dirty, unsigned point)
{
    uint32_t image[REUSE_CUT_CODE_BYTES / 4];
    const uint32_t *const body = dirty ? ruc_dirty : ruc_clean;
    const uint32_t *const end = dirty ? ruc_dirty_end : ruc_clean_end;
    const uint32_t *const sites = dirty ? ruc_dirty_sites : ruc_clean_sites;
    const size_t bytes = 4 * (end - body);
    memcpy(image, body, bytes);
    /* Redirect the first taken backedge to the warmed repeat copy. Both
       loop bodies retain their original load in the branch delay slot. */
    if ((point >= RUC_SECOND && point <= RUC_FINAL) || point == RUC_COPY_TWO) {
        const unsigned at = sites[RUC_FIRST_BRANCH];
        image[at / 4] = ruc_branch(image[at / 4], at, sites[RUC_SECOND]);
    }
    if (point == RUC_FINAL) {
        const unsigned at = sites[RUC_REPEAT_BRANCH];
        image[at / 4] = ruc_branch(image[at / 4], at, sites[RUC_FINAL]);
    } else if (point < RUC_FINAL) {
        const unsigned at = sites[point];
        image[at / 4] = ruc_branch(0x10000000u, at, sites[RUC_CLOSE]);
        image[at / 4 + 1] = 0;
    }
    accu_install_code(ACCU_SCRATCH(reuse_cut_code), image, bytes);
}

static void ruc_witness(volatile struct reuse_cut_row *r, uint32_t *const nodes[4], unsigned loads, unsigned trips)
{
    volatile struct reuse_sample *const s = &r->sample.base.base.ring;
    unsigned resident[3] = {4, 4, 4};
    uint32_t stamps[2] = {initial[0], initial[1]};
    uint32_t published[2] = {initial[0], initial[1]};
    for (unsigned load = 0; load < loads; ++load) {
        const unsigned node = load % 4;
        /* The store after A or B runs only if the cut reached the next
           load. Replacing either primary makes its previous stamp public. */
        if (r->dirty && (node & 1))
            stamps[node / 2] = (trips - load / 4) | (node == 3 ? 0x8000 : 0);
        const unsigned index = ((uintptr_t)nodes[node] & 63) / LINE;
        const unsigned old = resident[index];
        if (old < 4 && !(old & 1) && old != node)
            published[old / 2] = stamps[old / 2];
        resident[index] = node;
    }
    for (unsigned i = 0; i < 3; ++i) {
        const unsigned node = resident[i];
        const uint32_t tag = r->sample.tags[i] & 0xffffffc0u;
        if (node == 4 ? (tag & 0xc0u) != 0 : tag != (((uintptr_t)nodes[node] & 0x1ffff000u) >> 4 | 0xc0u))
            r->flags |= RUC_BAD_FIXTURE;
    }
    if (s->backing[0] != published[0] || s->backing[1] != published[1] ||
        s->after_flush[0] != stamps[0] || s->after_flush[1] != stamps[1])
        r->flags |= RUC_BAD_FIXTURE;
    for (unsigned i = 0; i < 4; ++i) {
        if ((loads >= i && s->observed[i] != (uintptr_t)nodes[i]) ||
            read_word(nodes[i]) != (uintptr_t)nodes[(i + 1) % 4])
            r->flags |= RUC_BAD_FIXTURE;
    }
}

static void ruc_measure(volatile struct reuse_cut_row *r, uint32_t origin)
{
    const unsigned point = r->point;
    struct reuse_arm arm = ruc_arms[r->arm];
    volatile struct reuse_distance_sample *const s = &r->sample.base;
    if (point >= RUC_NATIVE_ONE) {
        const unsigned length = point - RUC_NATIVE_ONE + 1;
        r->flags = sample(arm, r->dirty, &s->base.ring, r->address, length, r->phase,
                          r->dirty ? accu_reuse_dirty_distance : accu_reuse_clean_distance);
    } else {
        const unsigned trips = point >= RUC_COPY_ONE ? point - RUC_COPY_ONE + 1 : 3;
        const unsigned loads = point >= RUC_COPY_ONE ? trips * 4 : point;
        uint32_t *nodes[4];
        ruc_install(r->dirty, point);
        reuse_ring(arm, nodes, r->address);
        r->sample.primary_b = (uintptr_t)nodes[2];
        __asm__ volatile("sync" ::: "memory");
        ((reuse_phased_worker *)ACCU_SCRATCH(reuse_cut_code))(nodes[0], &s->base.ring, trips, r->phase);
        flush_lines(nodes);
        s->base.ring.after_flush[0] = read_word(nodes[0] + 2);
        s->base.ring.after_flush[1] = read_word(nodes[2] + 2);
        ruc_witness(r, nodes, loads, trips);
    }
    const volatile uint32_t *const stamps = s->base.counts;
    const uint32_t young = stamps[2] - s->base.ring.edge_hi;
    const uint32_t old = stamps[2] - s->base.ring.edge_lo;
    uint32_t cycles;
    if (!accu_count_phase_cycles(stamps, &cycles) ||
        2 * ((stamps[2] - origin) % 3) + (stamps[1] - stamps[0] - 1) != r->phase ||
        !s->base.ring.edge_hi || s->base.ring.edge_hi - s->base.ring.edge_lo > 128 ||
        young < 192 || old > DISTANCE_MAX_AGE || stamps[5] - s->base.ring.edge_lo >= 1000 ||
        s->ri_end - stamps[5] > 128 ||
        (s->ri_before & (DISTANCE_BANK | DISTANCE_REFRESH)) != (DISTANCE_BANK | DISTANCE_REFRESH) ||
        s->ri_before != s->base.ri)
        r->flags |= RUC_BAD_STAMPS;
    else
        r->cycles = cycles;
}

static void ruc_score(struct accu_result *result, volatile struct reuse_cut_packet *p)
{
    /* Adjacent cuts include the original intervening slots. For each
       geometry and store mode, separate phase residue 2 from 0 and 1.
       The first A cut depends separately on residue 0. */
    static const uint8_t following[RUC_GEOMETRIES][2][2][RUC_FINAL - 1] = {
        { /* LOCAL conflict */
            {{37, 45, 38, 45, 37, 45, 38}, {38, 45, 37, 45, 38, 45, 37}},
            {{39, 45, 70, 45, 71, 45, 70}, {39, 45, 71, 45, 70, 45, 71}},
        },
        { /* FAR conflict */
            {{45, 45, 45, 45, 45, 45, 45}, {45, 45, 45, 45, 45, 45, 45}},
            {{46, 45, 71, 45, 70, 45, 71}, {47, 45, 70, 45, 71, 45, 70}},
        },
        { /* LOCAL shifted */
            {{37, 45, 38, 4, 42, 4, 44}, {38, 45, 37, 4, 43, 4, 45}},
            {{39, 45, 40, 4, 44, 4, 44}, {39, 45, 41, 4, 44, 4, 45}},
        },
    };
    accu_exact(result, p->flags, 0);
    if (p->flags)
        return;
    for (unsigned i = 0; i < p->count; i += RUC_POINTS) {
        const volatile struct reuse_cut_row *const group = &p->rows[i];
        const bool reverse = group->order;
        const struct reuse_arm arm = ruc_arms[group->arm];
        const unsigned residue = group->phase % 3;
        const uint8_t *const intervals = following[group->arm][group->dirty][residue == 2];
        uint32_t lo = 0, hi = UINT32_MAX;
        int32_t previous = 0;
        for (unsigned j = 0; j < RUC_POINTS; ++j) {
            const volatile struct reuse_cut_row *const r = &group[reverse ? RUC_POINTS - 1 - j : j];
            const volatile struct reuse_distance_sample *const s = &r->sample.base;
            const uint32_t young = s->base.ring.start - s->base.ring.edge_hi;
            const uint32_t old = s->base.ring.start - s->base.ring.edge_lo;
            if (young > lo)
                lo = young;
            if (old < hi)
                hi = old;
            const int32_t clocks = r->cycles;
            if (j <= RUC_FINAL) {
                const int32_t expected = j == 0 ? 6 : j == 1 ? 34 + (residue == 0) : intervals[j - 2];
                accu_timing_check(result, clocks - previous, expected, expected);
                previous = clocks;
            } else {
                const unsigned length = (j - RUC_COPY_ONE) % 2 + 1;
                const int32_t expected = reuse_distance_quiet(arm, r->dirty, length, r->phase);
                accu_timing_check(result, r->cycles, expected, expected);
            }
        }
        if (lo > hi)
            p->flags |= RUC_BAD_APERTURE;
    }
    if (p->flags)
        accu_exact(result, p->flags, 0);
}

static void ruc_capture(struct accu_result *result)
{
    (void)result;
    const struct reuse_cut_packet *const p = &REUSE_CUT_PACKET;
    accu_probe_capture(REUSE_LAST, p, offsetof(struct reuse_cut_packet, rows) + p->count * sizeof *p->rows);
}

static void reuse_cut_case(struct accu_result *result, unsigned profile)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    if (!claim_quiet_bus(result))
        return;
    accu_probe_save_video();
    accu_on_cleanup(restore_walk);
    struct reuse_cut_packet *const p = &REUSE_CUT_PACKET;
    data_cache_hit_writeback_invalidate(p, sizeof *p);
    volatile struct reuse_cut_packet *const out = UncachedAddr(p);
    out->magic = RUC_MAGIC;
    out->version = 1;
    out->profile = profile;
    out->stride = sizeof *out->rows;
    out->expected = RUC_ROWS;
    out->count = 0;
    out->flags = 0;
    out->origin = 0;
    out->h_sync = 0;
    out->leap = 0;
    out->code = ACCU_SCRATCH_BASE + REUSE_CUT_CODE_OFFSET;
    out->worker[0] = (uintptr_t)accu_reuse_clean_distance;
    out->worker[1] = (uintptr_t)accu_reuse_dirty_distance;
    accu_after_cleanup(ruc_capture);

    uint32_t origin;
    struct refresh_vi_horizontal horizontal;
    if (4 * (ruc_clean_end - ruc_clean) > REUSE_CUT_CODE_BYTES ||
        4 * (ruc_dirty_end - ruc_dirty) > REUSE_CUT_CODE_BYTES || !accu_probe_quiet_ntsc_video()) {
        accu_exact(result, 1, 0);
        return;
    }
    refresh_vi_match_ntsc(&horizontal, 0);
    out->h_sync = refresh_read(0xa440001c);
    out->leap = refresh_read(0xa4400020);
    if (out->h_sync != REFRESH_NTSC_TOTAL || out->leap != (REFRESH_NTSC_TOTAL << 16 | REFRESH_NTSC_TOTAL) ||
        !(refresh_read(0xa4700010) & DISTANCE_REFRESH) || !accu_rdp_entry_phase(&origin)) {
        accu_exact(result, 1, 0);
        return;
    }
    out->origin = origin;
    for (unsigned pass = 0; pass < DISTANCE_ORDERS; ++pass) {
        const unsigned order = pass ^ (profile == RUC_REVERSE);
        for (unsigned i = 0; i < RUC_VISITS; ++i) {
            const unsigned cell = order ? RUC_VISITS - 1 - i : i;
            const unsigned group = cell / RUC_POINTS;
            volatile struct reuse_cut_row *const r = &out->rows[out->count];
            *r = (struct reuse_cut_row){.order = order, .phase = group % DISTANCE_PHASES,
                .arm = group / DISTANCE_PHASES / 2, .dirty = group / DISTANCE_PHASES % 2,
                .point = cell % RUC_POINTS, .sample.base.base.origin = origin};
            ruc_measure(r, origin);
            out->flags |= r->flags;
            ++out->count;
        }
    }
    ruc_score(result, out);
}

#undef REUSE_CUT_PACKET
