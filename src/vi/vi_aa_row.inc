#include "vi_aa_row_layout.h"
#include "vi_aa_row_horizontal.inc"

enum {
    VRD_PROFILE = 4, VRD_HORIZONTAL = 5, VRD_MAGIC = 0x56524431, /* VRD1 */
    VRD_DEMAND_AA0 = 0x30, VRD_DEMAND_AA2 = 0x31,
    VRD_EMPTY = CLOSED_AA2 + 1, VRD_V_EMPTY = 0x00250025,
    VRD_MODES = 3, VRD_PRIMES = 2, VRD_AGES = 2, VRD_H_MODES = 4, VRD_WINDOWS = 8,
    VRD_H_AGES = 8, VRD_BANK_MASK = 0x10000u, VRD_MATCH = 64, VRD_TIMING = 128,
    VRD_OTHER_BANK = 0x780000, VRD_OTHER_DEVICE = 0x480000,
};
static const uint8_t vrd_modes[VRD_MODES] = {VRD_EMPTY, CLOSED_AA2, AA2};
static const uint8_t vrd_h_modes[VRD_H_MODES] = {CLOSED_AA2, AA0, AA1, AA2};
static const uint16_t vrd_ages[VRD_AGES] = {368, 388};
static const int8_t vrd_h_steps[VRD_H_AGES] = {VRD_H_LEFT, -6, -2, -1, 0, 2, 6, VRD_H_RIGHT};
static const uint32_t vrd_demand_places[] = {NEAR, VRD_OTHER_BANK, VRD_OTHER_DEVICE};
static const uint16_t vrd_demand_ages[] = {
    384, 388, 392, 394, 395, 396, 397, 398, 399, 400, 401, 402, 403, 404,
    406, 408, 410, 412, 415, 418, 422, 428, 438,
};
enum {
    VRD_CELLS = VRD_MODES * VRD_AGES * VRD_PRIMES * PLACES * VAW_BANKS,
    VRD_H_CELLS = VRD_H_MODES * VRD_WINDOWS * VRD_H_AGES * VAW_BANKS,
    VRD_DEMAND_PLACES = sizeof vrd_demand_places / sizeof *vrd_demand_places,
    VRD_DEMAND_AGES = sizeof vrd_demand_ages / sizeof *vrd_demand_ages,
    VRD_DEMAND_MODE_CELLS = VRD_DEMAND_AGES * VAW_BANKS,
    VRD_DEMAND_CELLS = 2 * VRD_DEMAND_PLACES * 2 * VRD_DEMAND_MODE_CELLS,
    VRD_ROWS = VISITS * VRD_DEMAND_CELLS,
};

struct vrd_trace {
    struct vaw_trace base;
    uint32_t late, prime_edge[2], prime_open[3], prime_ri[3];
};
struct vrd_row {
    uint32_t visit, mode, place;
    union { uint32_t late, cache_miss; };
    uint32_t age, repeat, flags;
    uint32_t control, h, v, tag_before, tag_after, clocks;
    struct vrd_trace trace;
};
struct vrd_packet {
    uint32_t magic, version, profile, stride, expected, count, flags, elapsed;
    uint32_t code, load, prime_load, near, far, victim, prime, frame, origin;
    uint32_t frame_expected, frame_before, frame_after, video[4];
    struct vrd_row rows[VRD_ROWS];
};

#define VRD_LIVE (*(struct vrd_trace *)ACCU_SCRATCH(cache_pressure_live))
#define VRD_PACKET (*(struct vrd_packet *)ACCU_SCRATCH(probe_packet))
_Static_assert(sizeof(struct vrd_trace) == VRD_WORK_BYTES && VRD_WORK_BYTES <= PRESS_LIVE_BYTES &&
               offsetof(struct vrd_trace, late) == VRD_LATE &&
               offsetof(struct vrd_trace, prime_edge) == VRD_PRIME_EDGE &&
               offsetof(struct vrd_trace, prime_open) == VRD_PRIME_OPEN &&
               offsetof(struct vrd_trace, prime_ri) == VRD_PRIME_RI &&
               sizeof(struct vrd_row) == 224 && offsetof(struct vrd_packet, rows) == 96 &&
               VRD_DEMAND_CELLS >= VRD_H_CELLS && sizeof VRD_PACKET <= ACCU_probe_packet_BYTES,
               "VRD1 fixed sampler and wire layout");
_Static_assert((NEAR ^ VRD_OTHER_BANK) == 0x100000 && (NEAR ^ VRD_OTHER_DEVICE) == 0x200000 &&
               VRD_OTHER_BANK + VICTIM + 16 < ACCU_EXPANSION_FIXTURE_END,
               "VRD1 demand placements retain cache index and page offset");

extern const uint32_t vaa_warm_entry[], vaw_alias[], vrd_start[], vrd_prime_load[], vrd_end[];

static bool vrd_demand_profile(unsigned profile)
{
    return profile == VRD_DEMAND_AA0 || profile == VRD_DEMAND_AA2;
}

static bool vrd_install(bool cache_miss)
{
    uint32_t image[PRESS_CODE_BYTES / 4];
    const uint32_t *const start = accu_vi_aa_admission_image;
    const size_t bytes = 4 * (vrd_end - start);
    if (bytes > PRESS_CODE_BYTES)
        return false;
    memcpy(image, start, bytes);
    image[vaa_warm_end - start] += 4 * (vrd_end - vaa_end);
    image[vaa_warm_entry - start] = 0x10000000u | ((vrd_start - vaa_warm_entry - 1) & 0xffffu);
    image[vaa_warm_entry - start + 1] = 0;
    /* Change the LUI's segment bits while keeping the prime, Count
       gate, LW, dependency and return at the original PCs. */
    if (cache_miss)
        image[vaw_alias - start] &= 0xffff0000u;
    accu_install_code(ACCU_SCRATCH(cache_pressure_code), image, bytes);
    return true;
}

static unsigned vrd_control(unsigned mode)
{
    return aa_control(mode == VRD_EMPTY ? AA2 : mode);
}

static unsigned vrd_vertical(unsigned mode)
{
    return mode == VRD_EMPTY ? VRD_V_EMPTY : VB;
}

static bool vrd_switch(unsigned previous, unsigned mode)
{
    if (previous != VRD_EMPTY && mode != VRD_EMPTY)
        return video_switch(mode);
    return accu_vi_start_scanout(vrd_control(mode), aa_horizontal(mode), vrd_vertical(mode));
}

static bool vrd_stamp_phase(const uint32_t stamp[3], uint32_t origin, unsigned phase)
{
    const uint32_t half = stamp[1] - stamp[0] - 1;
    return half <= 1 && stamp[2] - stamp[0] == 4 &&
           2 * ((stamp[2] - origin) % 3) + half == phase;
}

static bool vrd_in_gate(const uint32_t edge[2], const uint32_t stamp[3], unsigned age)
{
    return edge[1] - edge[0] == 3 && stamp[2] - edge[0] >= age && stamp[2] - edge[0] <= age + 2;
}

static unsigned vrd_trial(struct vrd_row *row, uint32_t origin, bool demand)
{
    const uint32_t address = demand ? row->place : row->place ? FAR : NEAR;
    const bool cache_miss = demand && row->cache_miss;
    const bool late = !demand && row->late;
    uint32_t *const target = cached(address), *const victim = cached(address + VICTIM);
    volatile uint32_t *const memory = UncachedAddr(target), *const old = UncachedAddr(victim);
    data_cache_hit_writeback_invalidate(target, 16);
    data_cache_hit_writeback_invalidate(victim, 16);
    for (unsigned i = 0; i < 4; ++i) {
        memory[i] = SOURCE ^ i;
        old[i] = CLEAN_DATA ^ i;
    }
    memory[PRIME / 4] = FRAME_GUARD;
    fence();
    if (*(volatile uint32_t *)victim != CLEAN_DATA)
        return BAD_DATA;
    row->tag_before = cache_tag(target);

    const unsigned phase = row->visit ? 3 : 0;
    VRD_LIVE = (struct vrd_trace){.base = {.phase = phase, .origin = origin}, .late = late};
    struct devices before, after;
    snapshot(&before);
    row->control = vi[0];
    row->h = vi[9];
    row->v = vi[10];
    if (!quiet(&before) || row->control != vrd_control(row->mode) ||
        row->h != aa_horizontal(row->mode) || row->v != vrd_vertical(row->mode) || vi[1] != FRAME)
        return BAD_SETUP;

    int (*const measure)(struct vrd_trace *, uint32_t *, unsigned, unsigned) =
        (void *)ACCU_SCRATCH(cache_pressure_code);
    if (measure(&VRD_LIVE, target, row->age, true))
        return BAD_BEAM;
    row->tag_after = cache_tag(target);
    snapshot(&after);
    row->trace = VRD_LIVE;
    const struct vrd_trace *const trace = &row->trace;
    const struct vaw_trace *const timing = &trace->base;
    const struct sample *const sample = &timing->beam;
    const uint32_t beam[] = {sample->edge_lo, sample->edge_hi};
    unsigned flags = 0;

    if (!quiet(&after) || before.dp_current != after.dp_current ||
        !(timing->ri_before[1] & trace->prime_ri[1] & 0x20000u) ||
        timing->ri_before[1] != timing->ri_after[1] ||
        ((timing->ri_before[1] ^ trace->prime_ri[1]) & ~VRD_BANK_MASK) ||
        timing->stamp[2] - timing->ri_before[2] < 48 ||
        timing->stamp[2] - timing->ri_before[0] > 120)
        flags |= BAD_DEVICE;

    const uint32_t spacing = beam[0] - trace->prime_edge[0];
    if (!vrd_in_gate(beam, timing->stamp, row->age) ||
        !vrd_in_gate(trace->prime_edge, trace->prime_open, VRD_PRIME_AGE) ||
        !vrd_stamp_phase(trace->prime_open, origin, 0) ||
        (late ? spacing != 0 : spacing < 2970 || spacing > 2990) ||
        (sample->return_vi & 0x3ff) != VAA_BEAM ||
        sample->prime_hi - sample->prime_lo > 128 ||
        timing->stamp[2] - sample->prime_hi > 4400 ||
        timing->stamp[2] - sample->prime_hi < 128 ||
        !accu_count_phase_cycles(timing->stamp, &row->clocks) ||
        !vrd_stamp_phase(timing->stamp, origin, phase) || row->clocks > 256)
        flags |= BAD_BEAM;

    const uint32_t expected_after = cache_miss ? expected_tag(address, 0xc0) : row->tag_before;
    if ((row->tag_before & 0xffffffc0u) != expected_tag(address + VICTIM, 0xc0) ||
        (cache_miss ? (row->tag_after & 0xffffffc0u) != expected_after : row->tag_after != expected_after))
        flags |= BAD_TAG;
    if (sample->value[0] != SOURCE || sample->prime_word != FRAME_GUARD || memory[PRIME / 4] != FRAME_GUARD)
        flags |= BAD_DATA;
    for (unsigned i = 0; i < 4; ++i)
        if (memory[i] != (SOURCE ^ i) || old[i] != (CLEAN_DATA ^ i))
            flags |= BAD_DATA;
    return flags;
}

static void vrd_capture(struct accu_result *result)
{
    struct vrd_packet *const packet = UncachedAddr(&VRD_PACKET);
    (void)result;
    packet->elapsed = TICKS_READ() - packet->elapsed;
    accu_probe_capture(ID, packet, offsetof(struct vrd_packet, rows) + packet->count * sizeof packet->rows[0]);
}

static void vrd_select(struct vrd_row *row, unsigned cell, unsigned profile)
{
    row->repeat = cell % VAW_BANKS;
    cell /= VAW_BANKS;
    if (vrd_demand_profile(profile)) {
        row->age = vrd_demand_ages[cell % VRD_DEMAND_AGES];
        cell /= VRD_DEMAND_AGES;
        row->mode = profile == VRD_DEMAND_AA0 ? (cell % 2 ? AA0 : CLOSED) :
                    (cell % 2 ? AA2 : CLOSED_AA2);
        cell /= 2;
        row->place = vrd_demand_places[cell % VRD_DEMAND_PLACES];
        row->cache_miss = cell / VRD_DEMAND_PLACES;
    } else if (profile == VRD_HORIZONTAL) {
        const unsigned age = cell % (VRD_WINDOWS * VRD_H_AGES);
        row->mode = vrd_h_modes[cell / (VRD_WINDOWS * VRD_H_AGES)];
        row->age = VRD_H_CENTER + VRD_H_PERIOD * (int)(age / VRD_H_AGES) + vrd_h_steps[age % VRD_H_AGES];
    } else {
        row->place = cell % PLACES;
        cell /= PLACES;
        row->late = cell % VRD_PRIMES;
        cell /= VRD_PRIMES;
        row->age = vrd_ages[cell % VRD_AGES];
        row->mode = vrd_modes[cell / VRD_AGES];
    }
}

static bool vrd_overlap(const uint32_t a_edge[2], const uint32_t a_stamp[3],
                        const uint32_t b_edge[2], const uint32_t b_stamp[3])
{
    const int a_half = a_stamp[1] - a_stamp[0] - 1, b_half = b_stamp[1] - b_stamp[0] - 1;
    const int a_lo = 2 * (int)(a_stamp[2] - a_edge[1]) + a_half - 1;
    const int b_lo = 2 * (int)(b_stamp[2] - b_edge[1]) + b_half - 1;
    const int a_hi = 2 * (int)(a_stamp[2] - a_edge[0]) + a_half;
    const int b_hi = 2 * (int)(b_stamp[2] - b_edge[0]) + b_half;
    return a_lo <= b_hi && b_lo <= a_hi;
}

static bool vrd_match_banks(const struct vrd_row *first, const struct vrd_row *second)
{
    const struct vrd_trace *const a = &first[0].trace, *const b = &first[1].trace;
    const struct vrd_trace *const c = &second[0].trace, *const d = &second[1].trace;
    if (!((a->base.ri_before[1] ^ b->base.ri_before[1]) & VRD_BANK_MASK) ||
        !((c->base.ri_before[1] ^ d->base.ri_before[1]) & VRD_BANK_MASK))
        return false;
    for (unsigned i = 0; i < 2; ++i) {
        const struct vrd_trace *const x = &first[i].trace;
        const struct vrd_trace *const y = x->base.ri_before[1] == c->base.ri_before[1] ? c : d;
        const uint32_t x_edge[] = {x->base.beam.edge_lo, x->base.beam.edge_hi};
        const uint32_t y_edge[] = {y->base.beam.edge_lo, y->base.beam.edge_hi};
        if (x->base.ri_before[1] != y->base.ri_before[1] || x->prime_ri[1] != y->prime_ri[1] ||
            x->base.phase != y->base.phase || !vrd_overlap(x_edge, x->base.stamp, y_edge, y->base.stamp) ||
            !vrd_overlap(x->prime_edge, x->prime_open, y->prime_edge, y->prime_open))
            return false;
    }
    return true;
}

static void vrd_score_demand(struct accu_result *result, struct vrd_packet *packet)
{
    const unsigned block = 2 * VRD_DEMAND_MODE_CELLS;
    for (unsigned i = 0; i < packet->count; i += block)
        for (unsigned j = 0; j < VRD_DEMAND_MODE_CELLS; j += VAW_BANKS)
            if (!vrd_match_banks(&packet->rows[i + j], &packet->rows[i + j + VRD_DEMAND_MODE_CELLS])) {
                packet->flags |= VRD_MATCH;
                accu_exact(result, packet->flags, 0);
                return;
            }

    for (unsigned i = 0; i < packet->count; ++i) {
        const struct vrd_row *const row = &packet->rows[i];
        const unsigned idle = row->place == NEAR ? 44 + row->cache_miss : 36 + 2 * row->cache_miss;
        if (row->mode == CLOSED || row->mode == CLOSED_AA2 || row->age <= 392 || row->age >= 422)
            accu_timing_check(result, row->clocks, idle, idle);
        else if (row->mode == AA0 && row->age == 404)
            /* Both six-clock phase grids observed the occupied window
               here. Leave the admission and final blocked cuts raw. */
            accu_timing_check(result, row->clocks, idle + 14, idle + 28);
    }
    if (accu_outside(result))
        packet->flags |= VRD_TIMING;
}

static void vrd_score(struct accu_result *result, struct vrd_packet *packet)
{
    if (vrd_demand_profile(packet->profile)) {
        vrd_score_demand(result, packet);
        return;
    }
    const bool horizontal = packet->profile == VRD_HORIZONTAL;
    if (!horizontal)
        for (unsigned i = 0; i < packet->count; i += 4) {
            if (!vrd_match_banks(&packet->rows[i], &packet->rows[i + 2])) {
                packet->flags |= VRD_MATCH;
                accu_exact(result, packet->flags, 0);
                return;
            }
        }
    for (unsigned i = 0; i < packet->count; ++i) {
        const struct vrd_row *const row = &packet->rows[i];
        if (horizontal) {
            const struct vaw_trace *const trace = &row->trace.base;
            const int half = trace->stamp[1] - trace->stamp[0] - 1;
            const int open_hi = 2 * (int)(trace->stamp[2] - trace->beam.edge_lo) + half;
            packet->flags |= vrd_grade_cut(result, row->mode, row->age, trace->phase, open_hi, row->clocks);
        } else {
            /* The preceding prime of the near page is displaced by
               the V window before the first horizontal fetch. */
            const unsigned idle = !row->place && !row->late && row->mode != VRD_EMPTY ? 44 : 36;
            accu_timing_check(result, row->clocks, idle, idle);
        }
    }
    if (accu_outside(result))
        packet->flags |= VRD_TIMING;
}

static void vrd_test(struct accu_result *result, unsigned profile)
{
    saved_mask = *mi_mask;
    accu_on_cleanup(restore_compare);
    *mi_mask = CLEAR_MI_MASK;
    *mi_mask = SET_VI_MASK;
    fence();

    const bool demand = vrd_demand_profile(profile);
    const unsigned cells = demand ? VRD_DEMAND_CELLS : profile == VRD_HORIZONTAL ? VRD_H_CELLS : VRD_CELLS;
    data_cache_hit_writeback_invalidate(&VRD_PACKET, offsetof(struct vrd_packet, rows) +
                                        VISITS * cells * sizeof(struct vrd_row));
    struct vrd_packet *const packet = UncachedAddr(&VRD_PACKET);
    *packet = (struct vrd_packet){
        .magic = VRD_MAGIC, .version = demand ? 2 : 1, .profile = profile, .stride = sizeof packet->rows[0],
        .expected = VISITS * cells, .elapsed = TICKS_READ(), .code = PhysicalAddr(ACCU_SCRATCH(cache_pressure_code)),
        .load = PhysicalAddr(ACCU_SCRATCH(cache_pressure_code)) + 4 * (vaw_load - accu_vi_aa_admission_image),
        .prime_load = PhysicalAddr(ACCU_SCRATCH(cache_pressure_code)) + 4 * (vrd_prime_load - accu_vi_aa_admission_image),
        .near = NEAR, .far = demand ? VRD_OTHER_DEVICE : FAR, .victim = VICTIM, .prime = PRIME, .frame = FRAME,
    };
    accu_after_cleanup(vrd_capture);
    if (demand)
        for (unsigned i = 0; i < VRD_DEMAND_PLACES; ++i)
            if (!accu_expansion_workspace(vrd_demand_places[i], VICTIM + 16)) {
                packet->flags |= BAD_SETUP;
                goto finished;
            }
    if (!accu_probe_quiet_ntsc_video() || !accu_rdp_entry_phase(&packet->origin) || !vrd_install(false)) {
        packet->flags |= BAD_SETUP;
        goto finished;
    }

    uint32_t *const frame = cached(FRAME);
    volatile uint32_t *const backing = UncachedAddr(frame);
    data_cache_hit_writeback_invalidate(frame - 1, (FRAME_WORDS + 2) * 4);
    backing[-1] = backing[FRAME_WORDS] = FRAME_GUARD;
    packet->frame_expected = frame_bvi(frame);
    data_cache_hit_writeback(frame, FRAME_WORDS * 4);
    packet->frame_before = frame_hash(frame);

    unsigned current = profile == VRD_DEMAND_AA0 ? CLOSED : CLOSED_AA2;
    bool cache_miss = false;
    if (!video_start(current)) {
        packet->flags |= BAD_SETUP;
        goto finished;
    }
    for (unsigned visit = 0; visit < VISITS; ++visit)
        for (unsigned i = 0; i < cells; ++i) {
            struct vrd_row row = {.visit = visit};
            vrd_select(&row, visit ? cells - 1 - i : i, profile);
            if (demand && row.cache_miss != cache_miss) {
                cache_miss = row.cache_miss;
                if (!vrd_install(cache_miss)) {
                    packet->flags |= BAD_SETUP;
                    goto finished;
                }
            }
            if (row.mode != current) {
                if (!vrd_switch(current, row.mode)) {
                    packet->flags |= BAD_SETUP;
                    goto finished;
                }
                current = row.mode;
            }
            row.flags = vrd_trial(&row, packet->origin, demand);
            packet->rows[packet->count++] = row;
            packet->flags |= row.flags;
            if (row.flags & (BAD_SETUP | BAD_DEVICE))
                goto finished;
        }

    packet->frame_after = frame_hash(frame);
    if (packet->frame_before != packet->frame_expected || packet->frame_after != packet->frame_expected ||
        backing[-1] != FRAME_GUARD || backing[FRAME_WORDS] != FRAME_GUARD)
        packet->flags |= BAD_FRAME;
    packet->video[0] = vi[2];
    packet->video[1] = vi[7];
    packet->video[2] = vi[12];
    packet->video[3] = vi[13];
    if (packet->video[0] != WIDTH || packet->video[1] != 3093 || packet->video[2] != 512 || packet->video[3] != 1024)
        packet->flags |= BAD_SETUP;
finished:
    if (packet->count != packet->expected)
        packet->flags |= BAD_SETUP;
    accu_exact(result, packet->flags, 0);
    if (!packet->flags)
        vrd_score(result, packet);
}

#undef VRD_PACKET
#undef VRD_LIVE
