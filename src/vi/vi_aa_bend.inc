#include "vi_aa_bend_layout.h"

enum { VAB_FORWARD = 0x35, VAB_REVERSE = 0x36, VAB_MODES = 2, VAB_PROBES = 2, VAB_PORTS = 3 };
enum { VAB_SPACER, VAB_PAIR_SHARED, VAB_PAIR_CONFLICT, VAB_PAIR_OTHER,
       VAB_FIRST_SHARED, VAB_FIRST_CONFLICT, VAB_FIRST_OTHER, VAB_REFERENCE };
enum {
    VAB_PAGE = 2048, VAB_PITCH = WIDTH * 2,
    VAB_CENTER = FRAME + (VAA_BEAM - (VB >> 16)) / 2 * VAB_PITCH,
    VAB_SHARED_PORT = (VAB_CENTER & ~(VAB_PAGE - 1)) + 0x6c0,
    VAB_CONFLICT_PORT = NEAR + 0x6c0, VAB_OTHER_PORT = VRD_OTHER_BANK + 0x6c0,
    VAB_REF_PHASES = 6, VAB_REF_OFFSETS = 2, VAB_PROBE_SLOP = 3,
};
static const uint16_t vab_first_ages[] = {370, 384, 391, 392, 393, 394, 398};
enum {
    VAB_FIRST_AGES = sizeof vab_first_ages / sizeof *vab_first_ages,
    VAB_PRE_BEND_AGE = 391, VAB_BEND_AGE = 394,
    VAB_PROBE_AGES = 2, VAB_PROBE_FIRST = 410, VAB_PROBE_STEP = 6,
    VAB_GROUP = VAB_REFERENCE * VAB_FIRST_AGES + VAB_REF_PHASES * VAB_REF_OFFSETS,
    VAB_CELLS = VAB_MODES * VAB_PROBES * VAB_PROBE_AGES * VAB_GROUP, VAB_ROWS = VISITS * VAB_CELLS,
    ACCU_vi_aa_bend_code_OFFSET = ACCU_cache_pressure_code_OFFSET,
    ACCU_vi_aa_bend_code_BYTES = ACCU_cache_pressure_live_OFFSET - ACCU_vi_aa_bend_code_OFFSET,
};

struct vab_trace {
    struct vrd_trace base;
    uint32_t first_port, probe_age, pair, probe[6], probe_value;
};
struct vab_row {
    uint32_t visit, mode, placement, probe_age, arm, first_age, phase, flags, first_clocks, probe_clocks;
    struct vab_trace trace;
};
struct vab_packet {
    uint32_t magic, version, profile, stride, expected, count, flags, elapsed;
    uint32_t code, first_pc, probe_pc, origin, frame, control, h, v, width, scale_x, scale_y;
    uint32_t tap[3], port[VAB_PORTS], probe_port[VAB_PROBES], first_word, probe_word;
    uint32_t frame_expected, frame_actual;
    struct vab_row row[VAB_ROWS];
};
#define VAB_LIVE (*(struct vab_trace *)ACCU_SCRATCH(cache_pressure_live))
#define VAB_PACKET (*(struct vab_packet *)ACCU_SCRATCH(probe_packet))
ACCU_SCRATCH_CHECK(vi_aa_bend_code, ACCU_vi_aa_bend_code_BYTES, 32);
ACCU_SCRATCH_BEFORE(vi_aa_bend_code, cache_pressure_live);
_Static_assert(sizeof(struct vab_trace) == VAB_WORK_BYTES &&
               offsetof(struct vab_trace, first_port) == VAB_FIRST_PORT &&
               offsetof(struct vab_trace, probe) == VAB_PROBE_STAMPS &&
               offsetof(struct vab_trace, probe_value) == VAB_PROBE_VALUE &&
               sizeof(struct vab_row) == 252 && offsetof(struct vab_packet, row) == 124 &&
               sizeof VAB_PACKET <= ACCU_probe_packet_BYTES &&
               VAB_WORK_BYTES <= VAB_SAVE && VAB_SAVE + 64 <= PRESS_LIVE_BYTES,
               "VRD1 two-read scratch and wire layout");
_Static_assert((VAB_CENTER - VAB_PITCH) / VAB_PAGE == VAB_SHARED_PORT / VAB_PAGE &&
               (VAB_CENTER + 2 * VAB_PITCH - 1) / VAB_PAGE == VAB_SHARED_PORT / VAB_PAGE &&
               VAB_SHARED_PORT > VAB_CENTER + VAB_PITCH + 32 &&
               (VAB_OTHER_PORT ^ VAB_CONFLICT_PORT) == 0x100000 &&
               (VAB_OTHER_PORT & (VAB_PAGE - 1)) + PRIME + 8 < VAB_PAGE,
               "AA0 taps and both independently seeded word ports");

extern const uint32_t vaw_close_redirect[], vrd_early_exit[], vab_start[], vab_gate[], vab_record[], vab_first_only[];
extern const uint32_t vab_probe[], vab_spacer[], vab_end[];

static uint32_t vab_branch(const uint32_t *site, const uint32_t *target)
{
    return 0x10000000u | ((target - site - 1) & 0xffffu);
}

static void vab_redirect(uint32_t *image, const uint32_t *site, const uint32_t *target)
{
    const ptrdiff_t offset = site - accu_vi_aa_admission_image;
    image[offset] = vab_branch(site, target);
    image[offset + 1] = 0;
}

static bool vab_install(void)
{
    uint32_t image[ACCU_vi_aa_bend_code_BYTES / 4];
    const uint32_t *const start = accu_vi_aa_admission_image;
    const size_t bytes = 4 * (vab_end - start);
    if (bytes > sizeof image)
        return false;
    memcpy(image, start, bytes);
    image[vaa_warm_end - start] += 4 * (vab_end - vaa_end);
    vab_redirect(image, vaa_warm_entry, vab_start);
    vab_redirect(image, vrd_early_exit, vab_gate);
    vab_redirect(image, vaw_close_redirect, vab_record);
    accu_install_code(ACCU_SCRATCH(vi_aa_bend_code), image, bytes);
    return true;
}

static void vab_select(struct vab_row *r, unsigned cell)
{
    const unsigned inner = cell % VAB_GROUP;
    cell /= VAB_GROUP;
    r->probe_age = VAB_PROBE_FIRST + VAB_PROBE_STEP * (cell % VAB_PROBE_AGES);
    r->placement = cell / VAB_PROBE_AGES % VAB_PROBES;
    r->mode = cell / (VAB_PROBE_AGES * VAB_PROBES);
    if (inner < VAB_REFERENCE * VAB_FIRST_AGES) {
        r->arm = inner % VAB_REFERENCE;
        r->first_age = vab_first_ages[inner / VAB_REFERENCE];
        r->phase = r->visit ? 3 : 0;
    } else {
        const unsigned control = inner - VAB_REFERENCE * VAB_FIRST_AGES;
        r->arm = VAB_REFERENCE;
        /* The second register-only control takes the same immediate
           probe path as a pair that has used its launch slack. */
        r->first_age = r->probe_age - (control < VAB_REF_PHASES ? 64 : 4);
        r->phase = control % VAB_REF_PHASES;
    }
}

static bool vab_pair(unsigned arm)
{
    return arm < VAB_FIRST_SHARED || arm == VAB_REFERENCE;
}

static bool vab_spaced(unsigned arm)
{
    return arm == VAB_SPACER || arm == VAB_REFERENCE;
}

static bool vab_endpoint(const struct vab_row *r)
{
    return r->probe_age == VAB_PROBE_FIRST + VAB_PROBE_STEP &&
           ((r->first_age == VAB_PRE_BEND_AGE && r->arm >= VAB_PAIR_SHARED && r->arm <= VAB_PAIR_OTHER) ||
            (r->first_age == VAB_BEND_AGE && (r->arm == VAB_PAIR_SHARED || r->arm == VAB_PAIR_OTHER)));
}

static bool vab_probe_clocks(const struct vab_trace *trace, uint32_t *clocks)
{
    uint32_t stamps[6];
    memcpy(stamps, trace->probe, sizeof stamps);
    if (stamps[2] - stamps[0] == 3) {
        /* On the direct handoff path the probe borrows the first
           close's 3/3-clock triplet. Normalize it to 3/5 clocks. */
        --stamps[0];
        --stamps[1];
    }
    return accu_count_phase_cycles(stamps, clocks);
}

static unsigned vab_trial(struct vab_row *r, const struct vab_packet *p)
{
    const uint32_t probe = p->probe_port[r->placement];
    const bool spacer = vab_spaced(r->arm);
    const bool pair = vab_pair(r->arm);
    const uintptr_t first = (uintptr_t)cached(spacer ? probe : p->port[(r->arm - VAB_PAIR_SHARED) % VAB_PORTS]);
    VAB_LIVE = (struct vab_trace){
        .base = {.base = {.phase = r->phase, .origin = p->origin}},
        .first_port = first, .probe_age = r->probe_age, .pair = pair,
    };
    struct devices before, after;
    snapshot(&before);
    if (!quiet(&before) || vi[0] != AA0_MODE || vi[1] != FRAME || vi[9] != (r->mode ? HB : 0) ||
        vi[10] != VB || vi[2] != WIDTH || vi[12] != p->scale_x || vi[13] != p->scale_y)
        return BAD_SETUP;

    int (*const measure)(struct vab_trace *, uint32_t *, unsigned, unsigned) =
        (void *)ACCU_SCRATCH(vi_aa_bend_code);
    if (measure(&VAB_LIVE, cached(probe), r->first_age, true))
        return BAD_BEAM;
    snapshot(&after);
    r->trace = VAB_LIVE;
    const struct vab_trace *const t = &r->trace;
    const struct vaw_trace *const timing = &t->base.base;
    const struct sample *const beam = &timing->beam;
    const uint32_t edge[] = {beam->edge_lo, beam->edge_hi};
    const uint32_t spacing = beam->edge_lo - t->base.prime_edge[0];
    unsigned flags = 0;
    if (!quiet(&after) || before.dp_current != after.dp_current ||
        !(timing->ri_before[1] & t->base.prime_ri[1] & 0x20000u) ||
        ((timing->ri_before[1] ^ timing->ri_after[1]) & ~VRD_BANK_MASK) ||
        ((timing->ri_before[1] ^ t->base.prime_ri[1]) & ~VRD_BANK_MASK) ||
        timing->stamp[2] - timing->ri_before[2] < 48 || timing->stamp[2] - timing->ri_before[0] > 120)
        flags |= BAD_DEVICE;
    if (spacing < 2970 || spacing > 2990 || (beam->return_vi & 0x3ff) != VAA_BEAM ||
        !vrd_in_gate(edge, timing->stamp, r->first_age) ||
        !vrd_stamp_phase(timing->stamp, p->origin, r->phase) ||
        !vrd_in_gate(t->base.prime_edge, t->base.prime_open, VRD_PRIME_AGE) ||
        !vrd_stamp_phase(t->base.prime_open, p->origin, 0) ||
        beam->prime_hi - beam->prime_lo > 128 || timing->stamp[2] - beam->prime_hi > 4400 ||
        timing->stamp[2] - beam->prime_hi < 128 ||
        !accu_count_phase_cycles(timing->stamp, &r->first_clocks) || r->first_clocks > 256)
        flags |= BAD_BEAM;
    if (pair && (!vab_probe_clocks(t, &r->probe_clocks) || r->probe_clocks > 256 ||
                 t->probe[2] - beam->edge_lo < r->probe_age - 1 ||
                 t->probe[2] - beam->edge_lo > r->probe_age + 128 ||
                 ((spacer || vab_endpoint(r)) && t->probe[2] - beam->edge_lo > r->probe_age + VAB_PROBE_SLOP)))
        flags |= BAD_BEAM;
    if (beam->value[0] != (spacer ? 0 : p->first_word) || beam->prime_word != FRAME_GUARD ||
        (pair && t->probe_value != p->probe_word))
        flags |= BAD_DATA;
    return flags;
}

static unsigned vab_probe_phase(const struct vab_row *r, uint32_t origin)
{
    const uint32_t *const stamp = r->trace.probe;
    const unsigned half = stamp[1] - stamp[0] - 1;
    return (2 * ((stamp[2] - origin) % 3) + half) % 6;
}

static struct vaw_aperture vab_probe_opening(const struct vab_row *r)
{
    const uint32_t *const stamp = r->trace.probe;
    const struct sample *const beam = &r->trace.base.base.beam;
    const int half = stamp[1] - stamp[0] - 1;
    return (struct vaw_aperture){
        .lo = 2 * (int)(stamp[2] - beam->edge_hi) + half - 1,
        .hi = 2 * (int)(stamp[2] - beam->edge_lo) + half,
    };
}

static bool vab_immediate(const struct vab_row *r)
{
    return memcmp(r->trace.probe, &r->trace.base.base.stamp[3], 3 * sizeof(uint32_t)) == 0;
}

static bool vab_grade_conflict(struct accu_result *result, const struct vab_row *r,
                               const struct vab_row *group, uint32_t origin)
{
    if (!vab_immediate(r))
        return false;
    const unsigned phase = vab_probe_phase(r, origin);
    const struct vaw_aperture opening = vab_probe_opening(r);
    const uint32_t ri = r->trace.base.base.ri_before[1] & ~VRD_BANK_MASK;
    bool matched = false;
    /* Each group shares the visit, H mode, probe port and deadline.
       The validated RI witnesses agree on configuration within each row. */
    for (unsigned j = 0; j < VAB_GROUP; ++j) {
        const struct vab_row *const ref = &group[j];
        if (ref->arm != VAB_REFERENCE || ref->first_age != r->probe_age - 4 ||
            !vab_immediate(ref) || vab_probe_phase(ref, origin) != phase ||
            (ref->trace.base.base.ri_before[1] & ~VRD_BANK_MASK) != ri)
            continue;
        const struct vaw_aperture control = vab_probe_opening(ref);
        if (opening.lo <= control.hi && control.lo <= opening.hi) {
            /* Both words here use the visible immediate path. The closed
               row-history costs are checked separately. */
            accu_timing_check(result, (int)r->probe_clocks - (int)ref->probe_clocks, 14, 16);
            matched = true;
        }
    }
    return matched;
}

static void vab_grade(struct accu_result *result, struct vab_packet *p)
{
    for (unsigned i = 0; i < p->count; ++i) {
        const struct vab_row *const r = &p->row[i];
        const bool spacer = vab_spaced(r->arm);
        const bool endpoint = vab_endpoint(r);
        const unsigned first_idle = spacer ? 3 :
                                    r->arm == VAB_PAIR_CONFLICT || r->arm == VAB_FIRST_CONFLICT ? 44 : 36;
        const bool first_quiet = spacer || !r->mode || endpoint || r->first_age <= 384;
        accu_timing_check(result, r->first_clocks, first_idle, first_quiet ? first_idle : INT32_MAX);
        if (!vab_pair(r->arm))
            continue;

        /* With H closed the conflict-page prime has been displaced
           unless the first word reopens it. Grade each observed
           Count phase against its own closed-window return. */
        const unsigned phase = vab_probe_phase(r, p->origin) % 3;
        const bool displaced = r->placement && r->arm != VAB_PAIR_CONFLICT;
        const unsigned idle = displaced ? 43 + (phase == 0) : 35 + (phase != 1);
        if (!r->mode) {
            accu_timing_check(result, r->probe_clocks, idle, idle);
        } else if (spacer && r->probe_age == VAB_PROBE_FIRST) {
            /* Bound the oldest possible completion using the measured
               opening. The later cap is for the same-bank probe page. */
            const int close_limit = r->placement ? 880 : 873;
            accu_timing_check(result, r->probe_clocks, idle + 1, close_limit - vab_probe_opening(r).hi);
        } else if (endpoint && r->arm == VAB_PAIR_CONFLICT) {
            if (!vab_grade_conflict(result, r, &p->row[i - i % VAB_GROUP], p->origin))
                p->flags |= VRD_MATCH;
        } else if (endpoint) {
            const int excess = (int)r->probe_clocks - (int)idle;
            if (r->first_age == VAB_PRE_BEND_AGE) {
                accu_timing_check(result, excess, 0, 2);
            } else {
                const int center = r->placement ? 7 : 8;
                accu_timing_check(result, excess, center - 1, center + 1);
            }
        }
    }
}

static void vab_capture(struct accu_result *result)
{
    struct vab_packet *const p = UncachedAddr(&VAB_PACKET);
    (void)result;
    p->elapsed = TICKS_READ() - p->elapsed;
    accu_probe_capture(ID, p, offsetof(struct vab_packet, row) + p->count * sizeof p->row[0]);
}

static void vab_test(struct accu_result *result, unsigned profile)
{
    saved_mask = *mi_mask;
    accu_on_cleanup(restore_compare);
    *mi_mask = CLEAR_MI_MASK;
    *mi_mask = SET_VI_MASK;
    fence();
    data_cache_hit_writeback_invalidate(&VAB_PACKET, sizeof VAB_PACKET);
    struct vab_packet *const p = UncachedAddr(&VAB_PACKET);
    const uint32_t *const start = accu_vi_aa_admission_image;
    const uintptr_t code = (uintptr_t)ACCU_SCRATCH(vi_aa_bend_code);
    *p = (struct vab_packet){
        .magic = VRD_MAGIC, .version = 4, .profile = profile, .stride = sizeof p->row[0],
        .expected = VAB_ROWS, .elapsed = TICKS_READ(), .code = code,
        .first_pc = code + 4 * (vaw_load - start), .probe_pc = code + 4 * (vab_probe - start),
        .frame = FRAME, .control = AA0_MODE, .h = HB, .v = VB, .width = WIDTH, .scale_x = 512, .scale_y = 1024,
        .tap = {VAB_CENTER - VAB_PITCH, VAB_CENTER, VAB_CENTER + VAB_PITCH},
        .port = {VAB_SHARED_PORT, VAB_CONFLICT_PORT, VAB_OTHER_PORT},
        .probe_port = {VAB_OTHER_PORT + 4, VAB_CONFLICT_PORT + 4}, .probe_word = CLEAN_DATA,
    };
    accu_after_cleanup(vab_capture);
    if (!accu_probe_quiet_ntsc_video() || !accu_rdp_entry_phase(&p->origin) || !vab_install()) {
        p->flags |= BAD_SETUP;
        goto done;
    }
    uint32_t *const frame = cached(FRAME);
    p->frame_expected = frame_bvi(frame);
    p->first_word = *cached(VAB_SHARED_PORT);
    data_cache_hit_writeback(frame, FRAME_WORDS * 4);
    for (unsigned i = 0; i < VAB_PROBES; ++i) {
        uint32_t *const word = cached(p->probe_port[i]);
        data_cache_hit_writeback_invalidate(word - 1, PRIME + 8);
        volatile uint32_t *const uncached = UncachedAddr(word);
        uncached[-1] = p->first_word;
        uncached[0] = p->probe_word;
        uncached[PRIME / 4] = FRAME_GUARD;
    }
    fence();
    if (!video_start(CLOSED, FRAME)) {
        p->flags |= BAD_SETUP;
        goto done;
    }
    unsigned mode = 0;
    bool spacer = false;
    bool pair = true;
    for (unsigned pass = 0; pass < VISITS; ++pass) {
        const unsigned visit = pass ^ (profile == VAB_REVERSE);
        for (unsigned i = 0; i < VAB_CELLS; ++i) {
            struct vab_row r = {.visit = visit};
            vab_select(&r, visit ? VAB_CELLS - 1 - i : i);
            if (mode != r.mode) {
                mode = r.mode;
                if (!video_switch(mode ? AA0 : CLOSED)) {
                    p->flags |= BAD_SETUP;
                    goto done;
                }
            }
            if (spacer != vab_spaced(r.arm)) {
                spacer = vab_spaced(r.arm);
                accu_install_code((void *)(uintptr_t)p->first_pc, spacer ? vab_spacer : vaw_load, 4);
            }
            if (pair != vab_pair(r.arm)) {
                pair = vab_pair(r.arm);
                const uint32_t branch = vab_branch(vaw_close_redirect, pair ? vab_record : vab_first_only);
                accu_install_code((void *)(code + 4 * (vaw_close_redirect - start)), &branch, 4);
            }
            r.flags = vab_trial(&r, p);
            p->row[p->count++] = r;
            p->flags |= r.flags;
        }
    }
    p->frame_actual = frame_hash(frame);
    if (p->frame_actual != p->frame_expected)
        p->flags |= BAD_FRAME;
done:
    accu_exact(result, p->flags, 0);
    if (!p->flags) {
        vab_grade(result, p);
        if (p->flags)
            accu_exact(result, p->flags, 0);
    }
}

#undef VAB_PACKET
#undef VAB_LIVE
