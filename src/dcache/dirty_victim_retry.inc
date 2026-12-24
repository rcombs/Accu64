#include "cpu/count_phase.h"
#include "dirty_victim_retry_layout.h"

enum { DVR_MAGIC = 0x44565231, DVR_DEST = 0xe00, DVR_SENTINEL = 0x17492e6b };
enum { DVR_MI, DVR_WARM, DVR_PREFIX, DVR_CURSOR, DVR_CURSOR_OPEN, DVR_ARMS, DVR_PHASES = 3 };
enum { DVR_FIRST = 12, DVR_DENSE = 52, DVR_LEADS = DVR_DENSE + 4, DVR_COMPACT = 3,
       DVR_ROWS = DVR_PHASES * DVR_LEADS * DVR_ARMS * 2,
       ACCU_dvr_code_OFFSET = HCM_CODE_OFFSET, ACCU_dvr_code_BYTES = DVR_CODE_BYTES,
       ACCU_dvr_source_OFFSET = 0x60ff0, ACCU_dvr_source_BYTES = DVR_DMA_BYTES + 32,
       DVR_SOURCE = (ACCU_SCRATCH_BASE + ACCU_dvr_source_OFFSET + 16) & 0x1fffffff };
ACCU_SCRATCH_CHECK(dvr_source, DVR_DMA_BYTES + 32, 16);
ACCU_SCRATCH_CHECK(dvr_code, DVR_CODE_BYTES, 32);
ACCU_SCRATCH_BEFORE(hcm_peer, dvr_source);
ACCU_SCRATCH_BEFORE(dvr_source, probe_packet);
_Static_assert((MWB_PRIMARY & 0x1fffffff) / 0x100000 != DVR_SOURCE / 0x100000 &&
               HCM_CODE_OFFSET + DVR_CODE_BYTES < HCM_DATA_OFFSET, "DVR1 placements");

struct dvr_plan { uint32_t dirty, target, origin, phase; };
struct dvr_trace {
    uint32_t edge_lo, edge_hi, ri, pre_tag, post_tag, offer[2], open[3], issue, read_open, close[3], demand_word, value;
};
struct dvr_row {
    uint32_t lead, requested, arm, dirty, flags;
    struct dvr_trace trace;
    uint32_t phase, clocks, start_dram, end_ri, end_dram, end_status, drain[2];
};
struct dvr_packet {
    uint32_t magic, version, stride, profile, count, expected, flags, elapsed;
    uint32_t origin, demand_pc, successor_pc, victim, demand, source, local, length;
    struct bus before, after;
    struct dvr_row row[DVR_ROWS];
};
_Static_assert(offsetof(struct dvr_trace, value) == DVR_VALUE && sizeof(struct dvr_trace) == 68 &&
               sizeof(struct dvr_row) == 120 && offsetof(struct dvr_packet, row) == 128 &&
               sizeof(struct dvr_packet) <= ACCU_probe_packet_BYTES, "DVR1 capture layout");
#define DVR_PACKET (*(volatile struct dvr_packet *)UncachedAddr(ACCU_SCRATCH(probe_packet)))
#define DVR_COMPACT_PACKET (*(volatile struct dvr_packet *)UncachedAddr(ACCU_SCRATCH(dvr_compact)))
enum { ACCU_dvr_compact_OFFSET = 0x82000,
       ACCU_dvr_compact_BYTES = offsetof(struct dvr_packet, row) + DVR_COMPACT * DVR_ARMS * 2 * sizeof(struct dvr_row) };
ACCU_SCRATCH_CHECK(dvr_compact, ACCU_dvr_compact_BYTES, 16);
ACCU_SCRATCH_BEFORE(dvr_source, dvr_compact);
ACCU_SCRATCH_BEFORE(dvr_compact, probe_packet);

extern const uint32_t dvr_image[], dvr_end[], dvr_gate_stamp[], dvr_issue[], dvr_publish[];
typedef void dvr_worker(volatile struct dvr_trace *, const struct dvr_plan *);
static volatile uint32_t *const dvr_sp = (void *)0xa4040000u;
static volatile uint32_t *const dvr_dmem = (void *)(0xa4000000u + DVR_DEST);

static void dvr_install(uint32_t *image, size_t bytes, unsigned lead, unsigned arm, bool hit)
{
    memcpy(image, dvr_image, bytes);
    /* The idle arm still stamps a same-slot sham. Vary the slot only
       in the NOP runway, before the fixed opening triplet. */
    const unsigned offer = DVR_DEMAND / 4 - (lead ? lead : 40);
    image[offer - 1] = 0x40084800; /* mfc0 t0, Count */
    image[offer] = lead ? 0xae950008 : 0; /* sw s5, SP_RD_LEN(s4) */
    image[offer + 1] = 0x40094800; /* mfc0 t1, Count */
    if (arm == DVR_CURSOR_OPEN) {
        image[DVR_DEMAND / 4] = 0x8e820004; /* lw v0, SP_DRAM_ADDR(s4) */
        image[DVR_SUCCESSOR / 4] = 0x00001025; /* move v0, zero */
    } else if (hit) {
        /* The independent writeback keeps the slot and removes the
           demand refill. CACHE 0x19 is Hit Writeback D (VR4300 ch. 16). */
        image[DVR_DEMAND / 4] = 0xbe390000 | MWB_LAST;
        image[DVR_DEMAND / 4 + 1] = 0x00001025; /* move v0, zero */
    }
    if (arm == DVR_PREFIX) {
        uint32_t *const issue = image + (dvr_issue - dvr_image);
        issue[1] = 0;
        issue[2] = 0;
        issue[3] = 0x40194800; /* mfc0 t9, Count */
        issue[4] = 0;
        issue[5] = 0;
        issue[6] = 0x40034800; /* mfc0 v1, Count */
        issue[7] = 0x0140c025; /* move t8, t2 */
        issue[8] = 0x10000000 | ((dvr_publish - dvr_issue - 9) & 0xffff);
        issue[9] = 0x02601025; /* move v0, s3 */
    }
    accu_install_code(ACCU_SCRATCH(dvr_code), image, bytes);
}

static bool dvr_drain(volatile uint32_t *end_status, volatile uint32_t drain[2])
{
    const uint32_t start = TICKS_READ();
    uint32_t lo = start, hi;
    do {
        const uint32_t status = dvr_sp[4];
        hi = TICKS_READ();
        if (!(status & 0xcu)) {
            *end_status = status;
            drain[0] = lo;
            drain[1] = hi;
            return true;
        }
        lo = hi;
    } while (hi - start < TICKS_FROM_MS(20));
    return false;
}

static void dvr_measure(volatile struct dvr_packet *p, unsigned lead, unsigned phase, unsigned arm, bool dirty,
                        bool hit, uint32_t *image, size_t bytes)
{
    const uint32_t target = arm == DVR_MI ? 0xa4300004u : arm == DVR_CURSOR ? 0xa4040004u :
                            hit ? p->victim : p->demand;
    const unsigned gate_to_open = DVR_DEMAND / 4 - 1 - (dvr_gate_stamp - dvr_image);
    const struct dvr_plan plan = {dirty, target, p->origin, (phase + 5 - gate_to_open % 6) % 6};
    volatile struct dvr_row *const r = &p->row[p->count++];
    *r = (struct dvr_row){.lead = lead, .requested = phase, .arm = arm, .dirty = dirty};
    uint32_t *const primary = (void *)(uintptr_t)MWB_PRIMARY;
    uint32_t *const peer = (void *)(uintptr_t)MWB_PEER;
    fill(primary);
    fill(peer);
    for (unsigned i = 0; i < DVR_DMA_BYTES / 4; ++i)
        dvr_dmem[i] = DVR_SENTINEL ^ i;
    dvr_sp[0] = DVR_DEST;
    dvr_sp[1] = DVR_SOURCE;
    r->start_dram = dvr_sp[1];
    dvr_install(image, bytes, lead, arm, hit);
    ((dvr_worker *)ACCU_SCRATCH(dvr_code))(&r->trace, &plan);

    const volatile struct dvr_trace *const t = &r->trace;
    const uint32_t stamps[6] = {t->open[0], t->open[1], t->open[2], t->close[0], t->close[1], t->close[2]};
    uint32_t clocks;
    const uint32_t half = t->open[1] - t->open[0];
    if (!accu_count_phase_cycles(stamps, &clocks) || clocks <= 1 ||
        t->edge_hi - t->edge_lo > 80 || !(t->ri & BANK) || ((t->ri ^ p->before.ri) & ~BANK) ||
        t->open[2] - t->edge_hi < 384 || t->open[2] - t->edge_hi > 620 ||
        t->offer[1] - t->offer[0] > 8 || t->open[2] - t->offer[1] > 100)
        r->flags |= BAD_PHASE;
    else {
        r->clocks = clocks - 1;
        r->phase = (2 * ((t->open[2] - p->origin) % 3) + half) % 6;
        if (r->phase != phase)
            r->flags |= BAD_PHASE;
    }
    if ((t->pre_tag & TAG_MASK) != tag(p->victim, D_VALID) ||
        (t->post_tag & TAG_MASK) != tag(hit || arm == DVR_CURSOR_OPEN ? p->victim : p->demand, D_VALID))
        r->flags |= BAD_TAG;

    if (!dvr_drain(&r->end_status, r->drain)) {
        r->flags |= BAD_SETUP;
        p->flags |= r->flags;
        return;
    }
    r->end_dram = dvr_sp[1];
    r->end_ri = *ri;
    const bool witness = arm == DVR_CURSOR || arm == DVR_CURSOR_OPEN;
    const uint32_t cursor = arm == DVR_CURSOR_OPEN ? t->demand_word : t->value;
    const uint32_t end = lead ? DVR_SOURCE + DVR_DMA_BYTES : r->start_dram;
    const uint32_t word = hit ? 0 : seed(p->demand);
    const uint32_t expected = arm == DVR_MI ? 0x02020102u : arm == DVR_PREFIX ? word :
                              hit ? dirty ? HCM_DIRTY_WORD : seed(p->victim) : word;
    if (r->end_dram != end || !(r->end_status & 1u) || r->end_ri != t->ri ||
        (arm != DVR_CURSOR_OPEN && t->demand_word != word) ||
        (!witness && t->value != expected) ||
        (witness && (lead ? cursor < DVR_SOURCE || cursor > end || (cursor & 7u) : cursor != end)) ||
        backing_errors(primary, dirty && arm != DVR_CURSOR_OPEN ? MWB_VICTIM : 0) || backing_errors(peer, 0))
        r->flags |= BAD_BACKING;
    for (unsigned i = 0; i < DVR_DMA_BYTES / 4; ++i) {
        const uint32_t got = dvr_dmem[i];
        if (got != (lead ? seed(DVR_SOURCE + 4 * i) : DVR_SENTINEL ^ i))
            r->flags |= BAD_BACKING;
    }
    p->flags |= r->flags;
}

static bool dvr_pairs_match(const volatile struct dvr_packet *p)
{
    for (unsigned i = 0; i < p->count; i += 2) {
        const volatile struct dvr_trace *const a = &p->row[i].trace, *const b = &p->row[i + 1].trace;
        if (a->ri != b->ri || a->open[2] - a->edge_hi > b->open[2] - b->edge_lo ||
            b->open[2] - b->edge_hi > a->open[2] - a->edge_lo ||
            a->open[2] - a->offer[1] > b->open[2] - b->offer[0] ||
            b->open[2] - b->offer[1] > a->open[2] - a->offer[0])
            return false;
    }
    return true;
}

static void dvr_score_clocks(struct accu_result *result, int32_t observed, int32_t expected)
{
    /* #2680 reports Count. Round a nonzero CPU-clock error away from
       zero so the shared result still catches a half-Count mismatch. */
    const int32_t delta = observed - expected;
    accu_timing_check(result, (delta + (delta > 0) - (delta < 0)) / 2, 0, 0);
}

static unsigned dvr_hit_clocks(const volatile struct dvr_row *r)
{
    static const uint8_t clean_mi[] HCM_SCORE_DATA = {28, 27, 28};
    static const uint8_t dirty_mi[] HCM_SCORE_DATA = {47, 47, 48};
    static const uint8_t quiet_lead[] HCM_SCORE_DATA = {34, 35, 34};
    static const uint8_t remainder[][3] HCM_SCORE_DATA = {{0, 2, 3}, {0, 1, 1}, {0, 1, 1}};
    const unsigned phase = r->phase / 2;
    if (r->arm == DVR_PREFIX)
        return r->dirty ? 14 : 8;
    if (r->arm == DVR_WARM)
        return r->dirty ? 23 : 17;
    if (!r->dirty)
        return clean_mi[phase];
    /* The isolated writeback adds no SP-dependent time before the
       successor. The dirty MI return has its own earlier cutoff. */
    const unsigned left = r->lead && r->lead < quiet_lead[phase] ? quiet_lead[phase] - r->lead : 0;
    return dirty_mi[phase] + 3 * (left / 3) + remainder[phase][left % 3];
}

static void dvr_score(struct accu_result *result, const volatile struct dvr_packet *p)
{
    static const uint8_t idle[] HCM_SCORE_DATA = {46, 46, 45};
    static const uint8_t quiet_lead[] HCM_SCORE_DATA = {45, 45, 46};
    static const uint8_t remainder[][3] HCM_SCORE_DATA = {{0, 2, 2}, {0, 1, 3}, {0, 2, 2}};
    for (unsigned i = 0; i < p->count; ++i) {
        const volatile struct dvr_row *const r = &p->row[i];
        if (r->arm >= DVR_CURSOR) {
            const uint32_t cursor = r->arm == DVR_CURSOR_OPEN ? r->trace.demand_word : r->trace.value;
            accu_timing_check(result, (int32_t)cursor - (int32_t)r->end_dram, 0, 0);
            continue;
        }
        if (p->profile >= DVR_HIT_FORWARD) {
            dvr_score_clocks(result, r->clocks, dvr_hit_clocks(r));
            continue;
        }
        /* Measured on both visit orders: every three runway clocks
           translate the demand stall by three, until the idle floor.
           The remainder distinguishes the three physical openings. */
        const unsigned phase = r->phase / 2;
        const unsigned left = r->lead && r->lead < quiet_lead[phase] ? quiet_lead[phase] - r->lead : 0;
        const unsigned prefix = idle[phase] + 3 * (left / 3) + remainder[phase][left % 3];
        unsigned clocks = prefix;
        if (r->arm == DVR_WARM)
            clocks += 9;
        if (r->arm == DVR_MI) {
            const bool later = (r->phase + prefix) % 3 == 2;
            clocks += r->dirty ? 38 + later : 20 - later;
        }
        dvr_score_clocks(result, r->clocks, clocks);
    }
}

static void dvr_capture(struct accu_result *result)
{
    volatile struct dvr_packet *const p = &DVR_PACKET;
    p->elapsed = TICKS_READ() - p->elapsed;
    if (p->count != p->expected)
        p->flags |= BAD_SETUP;
    if (result->kind != ACCU_FAULT) {
        accu_exact(result, p->flags, 0);
        if (!p->flags) {
            dvr_score(result, p);
            if (accu_has_timing(result) && accu_outside(result))
                p->flags |= BAD_TIMING;
        }
    }
    accu_probe_capture(MWB_ID, ACCU_SCRATCH(probe_packet),
                       offsetof(struct dvr_packet, row) + p->count * sizeof(struct dvr_row));
}

static bool dvr_measurements(volatile struct dvr_packet *p, unsigned profile)
{
    static const uint8_t far[] = {0, 80, 112, 160};
    static const uint8_t fast[] = {0, 40, 45};
    const bool sweep = profile != DVR_COMPACT_SCOPE;
    const bool hit = profile >= DVR_HIT_FORWARD;
    const bool reverse = profile == DVR_REVERSE || profile == DVR_HIT_REVERSE;
    const unsigned leads = sweep ? DVR_LEADS : DVR_COMPACT;
    const unsigned phases = sweep ? DVR_PHASES : 1;
    const unsigned cases = phases * leads * DVR_ARMS * 2;
    const size_t bytes = (dvr_end - dvr_image) * sizeof(uint32_t);
    memset((void *)p, 0, offsetof(struct dvr_packet, row));
    p->magic = DVR_MAGIC;
    p->version = 3;
    p->stride = sizeof(struct dvr_row);
    p->profile = profile;
    p->expected = cases;
    p->elapsed = TICKS_READ();
    p->demand_pc = HCM_CODE + DVR_DEMAND;
    p->successor_pc = HCM_CODE + DVR_SUCCESSOR;
    p->victim = MWB_PRIMARY + MWB_LAST;
    p->demand = MWB_PEER + MWB_LAST;
    p->source = DVR_SOURCE;
    p->local = DVR_DEST;
    p->length = DVR_DMA_BYTES;
    uint32_t origin;
    if (bytes > DVR_CODE_BYTES || !accu_guard_rcp_origin(&origin)) {
        p->flags = BAD_SETUP;
        return false;
    }
    p->origin = origin;
    p->before = snapshot();
    if (!quiet(&p->before)) {
        p->flags = BAD_SETUP;
        return false;
    }
    data_cache_hit_writeback_invalidate(ACCU_SCRATCH(hcm_data), ACCU_hcm_data_BYTES);
    data_cache_hit_writeback_invalidate(ACCU_SCRATCH(hcm_peer), ACCU_hcm_peer_BYTES);
    data_cache_hit_writeback_invalidate(ACCU_SCRATCH(dvr_source), ACCU_dvr_source_BYTES);
    volatile uint32_t *const src = UncachedAddr(ACCU_SCRATCH(dvr_source));
    for (unsigned i = 0; i < ACCU_dvr_source_BYTES / 4; ++i)
        src[i] = seed(DVR_SOURCE - 16 + 4 * i);

    uint32_t image[DVR_CODE_BYTES / sizeof(uint32_t)];
    for (unsigned i = 0; i < cases && !(p->flags & BAD_SETUP); ++i) {
        const unsigned slot = reverse ? cases - i - 1 : i;
        const unsigned ordinal = slot / (2 * DVR_ARMS) % leads;
        const unsigned lead = sweep ? ordinal < DVR_DENSE ? DVR_FIRST + ordinal : far[ordinal - DVR_DENSE] : fast[ordinal];
        dvr_measure(p, lead, 1 + 2 * (slot / (2 * DVR_ARMS * leads)), slot / 2 % DVR_ARMS, slot & 1, hit, image, bytes);
    }
    p->after = snapshot();
    if (!quiet(&p->after) || ((p->before.ri ^ p->after.ri) & ~BANK))
        p->flags |= BAD_SETUP;
    for (unsigned i = 0; i < ACCU_dvr_source_BYTES / 4; ++i)
        if (src[i] != seed(DVR_SOURCE - 16 + 4 * i))
            p->flags |= BAD_BACKING;
    if (!p->flags && !dvr_pairs_match(p))
        p->flags |= BAD_PHASE;
    return !p->flags && p->count == p->expected;
}

static void dvr_run(struct accu_result *result, unsigned profile)
{
    data_cache_hit_writeback_invalidate(ACCU_SCRATCH(probe_packet), sizeof DVR_PACKET);
    if (!accu_probe_claim_sp_video(result) || !accu_probe_quiet_ntsc_video()) {
        accu_exact(result, BAD_SETUP, 0);
        return;
    }
    accu_after_cleanup(dvr_capture);
    dvr_measurements(&DVR_PACKET, profile);
}

static bool dvr_default(struct accu_result *result)
{
    (void)result;
    data_cache_hit_writeback_invalidate(ACCU_SCRATCH(dvr_compact), ACCU_dvr_compact_BYTES);
    return dvr_measurements(&DVR_COMPACT_PACKET, DVR_COMPACT_SCOPE);
}

static void dvr_default_score(struct accu_result *result)
{
    dvr_score(result, &DVR_COMPACT_PACKET);
}

#undef DVR_PACKET
#undef DVR_COMPACT_PACKET

#include "dirty_victim_publication.inc"
