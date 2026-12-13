#include "rdp_vi_transition_layout.h"
#include "rdp_vi.h"
#include "../tests/dcache_zero_phase/layout.h"

#define VDT_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.9.rdp_vi_transition")))

enum {
    VDT_MAGIC = 0x56445431, /* VDT1 */
    VDT_NOP = 0, VDT_DRAW, VDT_IDLE,
    VDT_H_REWRITE = 0, VDT_H_ZERO, VDT_TYPE_REWRITE, VDT_TYPE_ZERO, VDT_TREATMENTS,
    VDT_VISITS = 2, VDT_LIVE_ARMS = 2 * 3 * VDT_TREATMENTS, VDT_ARMS = VDT_LIVE_ARMS + VDT_TREATMENTS,
    VDT_ROWS = VDT_VISITS * VDT_ARMS, VDT_RING_GUARDS = 4, VDT_X_SCALE = 0x1c0,
    VDT_WORDS = R0E_LONG_GROUPS * R0E_GROUP_WORDS + 2,
    VDT_BAD_SETUP = 1, VDT_BAD_PHASE = 2, VDT_BAD_LIVE = 4, VDT_BAD_EVENT = 8,
    VDT_BAD_RENDER = 16, VDT_BAD_PAIR = 32, VDT_BAD_RING = 64, VDT_BAD_TIME = 128,
};

struct vdt_pre {
    uint32_t lo, current, end, status, raw_mi, beam, hi;
};
struct vdt_plan {
    uint32_t start, end, observer, reg, value, ring;
    uint32_t edge_lo, edge_hi, edge_previous, edge_line;
    struct bracket offer;
    struct vdt_pre pre;
    uint32_t write_lo, write_hi, ordered;
    struct r0e_word first, last, event;
    uint32_t loads[4], pointers[3];
};
struct vdt_row {
    uint32_t sequence, visit, workload, treatment, flags;
    uint32_t vi_control, h_start, v_start, origin, scale, ri_before, sp_before;
    struct vdt_plan plan;
    uint32_t after_lo, after_hi, control_echo, horizontal_echo, after_beam;
    struct state final;
    uint32_t ack, sp_after, ri_after, ai_len, ai_status, pi_si;
    uint32_t commands, texture, color, depth, pixel, background, guards;
};
struct vdt_packet {
    uint32_t magic, version, stride, total, completed, flags;
    uint32_t code, plan, list, scan, ring, color, depth, texture;
    uint32_t line, write_age, offer_age, ring_age, step, words;
    struct vdt_row rows[];
};

#define VDT_BYTES (sizeof(struct vdt_packet) + VDT_ROWS * sizeof(struct vdt_row))
#define vdt_report (*(struct vdt_packet *)(ACCU_SCRATCH(probe_packet) + R0E_PACKET_OFFSET))
#define vdt_live (*(struct vdt_plan *)ACCU_SCRATCH(rdp_vi_transition_plan))
#define vdt_ring ((uint32_t *)ACCU_SCRATCH(zero_bank_target) + VDT_RING_GUARDS)

ACCU_SCRATCH_CHECK(rdp_vi_transition_code, VDT_CODE_BYTES, 32);
ACCU_SCRATCH_CHECK(rdp_vi_transition_plan, 0x100, 16);
ACCU_SCRATCH_BEFORE(zero_bank_target, rdp_vi_transition_code);
ACCU_SCRATCH_BEFORE(rdp_vi_transition_code, rdp_vi_transition_plan);
_Static_assert(ACCU_rdp_vi_transition_plan_OFFSET + ACCU_rdp_vi_transition_plan_BYTES <=
                   offsetof(__typeof__(arena), lower) &&
               sizeof report <= R0E_PACKET_OFFSET &&
               R0E_PACKET_OFFSET + VDT_BYTES <= ACCU_probe_packet_BYTES && (VDT_WORDS + 2) * 4 <= sizeof arena.upper &&
               (ACCU_rdp_vi_transition_code_OFFSET & 0x3fff) + VDT_CODE_BYTES <= 0x4000,
               "Transition observer, active list, ring and packet are disjoint");
_Static_assert(sizeof(struct vdt_plan) == VDT_PLAN_BYTES && sizeof(struct vdt_row) == 304 &&
               offsetof(struct vdt_packet, rows) == 80 &&
               offsetof(struct vdt_plan, offer) == VDT_OFFER && offsetof(struct vdt_plan, pre) == VDT_PRE &&
               offsetof(struct vdt_plan, write_lo) == VDT_WRITE && offsetof(struct vdt_plan, first) == VDT_FIRST &&
               offsetof(struct vdt_plan, event) == VDT_EVENT && offsetof(struct vdt_plan, loads) == VDT_LOADS,
               "Transition sampler and raw layout");

extern const uint32_t accu_rdp_vi_transition_code[], accu_rdp_vi_transition_end[];
static volatile const uint32_t *const vdt_ri = (void *)0xa4700010u;

VDT_CODE static uint32_t vdt_ring_word(unsigned word)
{
    const uint32_t ring = (uintptr_t)UncachedAddr(vdt_ring);
    return word % (LINE_BYTES / 4) ? OLD_FILL : ring + (word * 4 + LINE_BYTES) % WINDOW_BYTES;
}

VDT_CODE static void vdt_seed(void)
{
    for (unsigned i = 0; i < SCAN_WIDTH * SCAN_HEIGHT; ++i)
        arena.scan[i] = (i / SCAN_WIDTH & 16) ? 0x5295 : 0x318d;
    for (unsigned i = 0; i < TILE_TEXELS; ++i)
        arena.texture[0][i] = i & 1 ? texel[0] ^ 0x0840 : texel[0];
    data_cache_hit_writeback(arena.scan, sizeof arena.scan);
    data_cache_hit_writeback(arena.texture, sizeof arena.texture);
    data_cache_hit_writeback_invalidate(vdt_ring - VDT_RING_GUARDS, ACCU_zero_bank_target_BYTES);
    volatile uint32_t *const ring = UncachedAddr(vdt_ring);
    for (unsigned i = 0; i < WINDOW_BYTES / 4; ++i)
        ring[i] = vdt_ring_word(i);
    for (unsigned i = 0; i < VDT_RING_GUARDS; ++i) {
        ring[(int)i - VDT_RING_GUARDS] = 0x523d6ac0u + i;
        ring[WINDOW_BYTES / 4 + i] = 0x4105f8b0u + i;
    }
    sync_bus();
}

VDT_CODE static unsigned vdt_stage(unsigned workload, unsigned words)
{
    if (workload == VDT_DRAW) {
        const struct r0e_trial resident = {0};
        const struct r0e_geometry aligned = {.width = R0E_WIDE, .height = R0E_SHORT_ROWS};
        if (r0e_build(&resident, &aligned, (words - 2) / R0E_GROUP_WORDS, 0) != words)
            return 0;
    } else {
        memset(arena.upper, 0, words * 4);
        arena.upper[words - 2] = 0xe9000000;
    }
    arena.upper[words] = 0x73af0215;
    arena.upper[words + 1] = 0x8c50fdea;
    data_cache_hit_writeback(arena.upper, (words + 2) * 4);
    sync_bus();
    return hash(UncachedAddr(arena.upper), words * 2);
}

VDT_CODE static bool vdt_video(void)
{
    const uint32_t mode[VI_REGS] = {
        VI_CONTROL, report.scan, SCAN_WIDTH, 1023, 0, 0x03e52239,
        525, 3093, 0x0c150c15, H_VISIBLE, R0E_VISIBLE_V, 0x000e0204, VDT_X_SCALE, 1024,
    };
    vi[0] = 0;
    sync_bus();
    for (unsigned i = 1; i < VI_REGS; ++i)
        if (i != 4)
            vi[i] = mode[i];
    return accu_vi_start_scanout(VI_CONTROL, H_VISIBLE, R0E_VISIBLE_V);
}

VDT_CODE static bool vdt_ring_ok(const struct vdt_plan *p)
{
    const volatile uint32_t *const ring = UncachedAddr(vdt_ring);
    if (p->pointers[0] != p->ring + LINE_BYTES ||
        p->pointers[1] != p->ring + PREFIX_LINES * LINE_BYTES || p->pointers[2] != p->ring)
        return false;
    for (unsigned i = 0; i < WINDOW_BYTES / 4; ++i)
        if (ring[i] != vdt_ring_word(i))
            return false;
    for (unsigned i = 0; i < VDT_RING_GUARDS; ++i)
        if (ring[(int)i - VDT_RING_GUARDS] != 0x523d6ac0u + i ||
            ring[WINDOW_BYTES / 4 + i] != 0x4105f8b0u + i)
            return false;
    return true;
}

VDT_CODE static void vdt_verify_cuts(struct vdt_row *r, unsigned setup, unsigned delay)
{
    const struct vdt_plan *const p = &r->plan;
    const bool idle = r->workload == VDT_IDLE;
    const unsigned beam = p->pre.beam & 0x3fe;
    const unsigned latest_beam = delay ? VDT_LINE + 20 : VDT_LINE;
    const unsigned pre_age = VDT_PRE_AGE + delay;
    const unsigned write_age = VDT_WRITE_AGE + delay;
    const unsigned poll_age = VDT_POLL_AGE + delay;
    if ((p->edge_previous & 0x3fe) != VDT_LINE - 2 || (p->edge_line & 0x3fe) != VDT_LINE ||
        p->edge_hi - p->edge_lo > 128 || beam < VDT_LINE || beam > latest_beam ||
        p->pre.lo - p->edge_hi < pre_age || p->pre.lo - p->edge_hi > pre_age + 32 ||
        p->pre.hi - p->pre.lo > 128 || p->write_lo - p->pre.hi > VDT_WRITE_AGE - VDT_PRE_AGE ||
        p->write_lo - p->edge_hi < write_age || p->write_lo - p->edge_hi > write_age + 32 ||
        p->write_hi - p->write_lo > 128 || p->ordered - p->write_hi > 128 ||
        (!idle && (p->offer.lo - p->edge_hi < VDT_OFFER_AGE ||
                   p->offer.lo - p->edge_hi > VDT_OFFER_AGE + 96 ||
                   p->offer.hi - p->offer.lo > 128 || p->pre.lo - p->offer.hi > pre_age - VDT_OFFER_AGE)))
        r->flags |= VDT_BAD_PHASE;
    if (p->pre.raw_mi & MI_DP || (idle ? p->pre.status & (BUSY | FREEZE) :
        p->pre.end != p->end || p->pre.current < p->start || p->pre.current >= p->end ||
        (p->pre.current & 7) || !(p->pre.status & BUSY) || (p->pre.status & FREEZE)))
        r->flags |= VDT_BAD_LIVE;

    if (p->observer == VDT_LOAD) {
        if (p->loads[0] - p->edge_hi < VDT_RING_AGE || p->loads[0] - p->edge_hi > VDT_RING_AGE + 32 ||
            p->loads[1] - p->loads[0] > 128 || p->loads[2] - p->loads[1] > 1000 ||
            p->loads[3] - p->loads[2] > 4000 || !vdt_ring_ok(p) || setup)
            r->flags |= VDT_BAD_RING;
    } else {
        const bool cursor = p->observer == VDT_CURRENT;
        if (setup || p->first.lo - p->edge_hi < poll_age || p->first.lo - p->edge_hi > poll_age + 32 ||
            p->first.hi - p->first.lo > 96 || p->event.hi - p->event.lo > 96 ||
            p->event.lo - p->first.lo >= VDT_LIMIT ||
            (p->last.hi && (p->event.hi - p->last.lo > 2 * VDT_STEP ||
                (cursor ? p->last.value >= p->end : (p->last.value & MI_DP) != 0))) ||
            (cursor ? p->event.value != p->end || p->first.value < p->start ||
                      p->first.value > p->end || (p->first.value & 7) : !(p->event.value & MI_DP)))
            r->flags |= VDT_BAD_EVENT;
    }
}

VDT_CODE static bool vdt_run(struct vdt_row *r, uint32_t depth_hash, uint32_t texture_hash,
                            unsigned words, unsigned delay)
{
    const unsigned observer = r->plan.observer;
    const bool idle = r->workload == VDT_IDLE;
    const uint32_t initial = vdt_stage(r->workload, words);
    if (!initial || !vdt_video() || !r0e_prime(R0E_MODE_IMAGE_READ, 0) || !quiet()) {
        r->flags = VDT_BAD_SETUP;
        return false;
    }
    r->vi_control = vi[0];
    r->h_start = vi[9];
    r->v_start = vi[10];
    r->origin = vi[1];
    r->scale = vi[12];
    r->ri_before = *vdt_ri;
    r->sp_before = *sp;
    if (r->vi_control != VI_CONTROL || r->h_start != H_VISIBLE || r->v_start != R0E_VISIBLE_V ||
        r->origin != report.scan || r->scale != VDT_X_SCALE || !(r->ri_before & 0x20000)) {
        r->flags = VDT_BAD_SETUP;
        return false;
    }

    const uint32_t control_echo = r->treatment == VDT_TYPE_ZERO ? VI_CONTROL & ~3u : VI_CONTROL;
    const uint32_t horizontal_echo = r->treatment == VDT_H_ZERO ? 0 : H_VISIBLE;
    const bool horizontal = r->treatment < VDT_TYPE_REWRITE;
    vdt_live = (struct vdt_plan){
        .start = idle ? 0 : report.upper, .end = idle ? 0 : report.upper + words * 4,
        .observer = observer, .reg = horizontal ? 0xa4400024 : 0xa4400000,
        .value = horizontal ? horizontal_echo : control_echo, .ring = (uintptr_t)UncachedAddr(vdt_ring),
    };
    unsigned (*const measure)(struct vdt_plan *) = (void *)ACCU_SCRATCH(rdp_vi_transition_code);
    const unsigned status = measure(&vdt_live);
    r->plan = vdt_live;
    r->after_lo = TICKS_READ();
    r->control_echo = vi[0];
    r->horizontal_echo = vi[9];
    r->after_beam = vi[4];
    r->after_hi = TICKS_READ();
    if (r->control_echo != control_echo || r->horizontal_echo != horizontal_echo)
        r->flags |= VDT_BAD_EVENT;
    vdt_verify_cuts(r, status, delay);

    if (!idle) {
        const uint32_t begin = TICKS_READ();
        while (!(*mi & MI_DP) && TICKS_READ() - begin < VDT_LIMIT) {}
    }
    r->final = sample(r->plan.edge_hi);
    if (idle) {
        if (r->final.current != r->plan.pre.current || r->final.end != r->plan.pre.end || r->final.raw_mi & MI_DP)
            r->flags |= VDT_BAD_EVENT;
    } else {
        if (r->final.start != r->plan.start || r->final.end != r->plan.end ||
            r->final.current != r->plan.end || !(r->final.raw_mi & MI_DP))
            r->flags |= VDT_BAD_EVENT;
        ack_dp();
    }
    r->ack = *mi;
    r->ri_after = *vdt_ri;
    r->sp_after = *sp;
    r->ai_len = ai[1];
    r->ai_status = ai[3];
    r->pi_si = (*pi & 3) | ((*si & 3) << 16);
    if (!quiet() || (r->sp_before & 0xd) != 1 || (r->sp_after & 0xd) != 1 ||
        ((r->ri_before ^ r->ri_after) & ~0x10000u))
        r->flags |= VDT_BAD_SETUP;

    struct trial output = {0};
    surfaces(&output);
    r->commands = hash(UncachedAddr(arena.upper), words * 2);
    r->texture = hash(UncachedAddr(arena.texture), 2 * TILE_TEXELS);
    r->color = output.color_hash;
    r->depth = output.depth_hash;
    r->pixel = output.old_color;
    r->background = output.background;
    r->guards = output.guards;
    const volatile uint32_t *const list = UncachedAddr(arena.upper);
    if (r->commands != initial || r->texture != texture_hash || list[words] != 0x73af0215 ||
        list[words + 1] != 0x8c50fdea || r->depth != depth_hash || r->guards ||
        r->background != BG || output.next_color != BG || (r->pixel != BG) != (r->workload == VDT_DRAW))
        r->flags |= VDT_BAD_RENDER;
    if (r->workload == VDT_DRAW) {
        struct r0e_geometry geometry = {.width = R0E_WIDE, .height = R0E_SHORT_ROWS};
        r0e_check_geometry(&geometry);
        if (geometry.trial.flags)
            r->flags |= VDT_BAD_RENDER;
    }
    return quiet();
}

VDT_CODE static bool vdt_cover(struct bracket *shared, uint32_t lo, uint32_t hi, const struct vdt_plan *p)
{
    const uint32_t first = lo - p->edge_hi, last = hi - p->edge_lo;
    if (first > shared->lo)
        shared->lo = first;
    if (last < shared->hi)
        shared->hi = last;
    return shared->lo <= shared->hi;
}

VDT_CODE static void vdt_pairs(struct vdt_packet *p)
{
    for (unsigned v = 0; v < VDT_VISITS; ++v)
        for (unsigned base = 0; base < VDT_ARMS; base += VDT_TREATMENTS) {
            struct bracket write = {0, UINT32_MAX}, offer = {0, UINT32_MAX}, tap = {0, UINT32_MAX};
            const unsigned key = base < VDT_LIVE_ARMS ? base / (3 * VDT_TREATMENTS) * (3 * VDT_TREATMENTS) : VDT_LIVE_ARMS;
            const struct vdt_row *const ref = &p->rows[key];
            for (unsigned i = base; i < base + VDT_TREATMENTS; ++i) {
                struct vdt_row *const row = &p->rows[v * VDT_ARMS + i];
                const struct vdt_plan *const plan = &row->plan;
                const uint32_t low = plan->observer == VDT_LOAD ? plan->loads[0] : plan->first.lo;
                const uint32_t high = plan->observer == VDT_LOAD ? plan->loads[1] : plan->first.hi;
                if (!vdt_cover(&write, plan->write_lo, plan->write_hi, plan) ||
                    !vdt_cover(&tap, low, high, plan) ||
                    (row->workload != VDT_IDLE && !vdt_cover(&offer, plan->offer.lo, plan->offer.hi, plan)) ||
                    row->commands != ref->commands || row->texture != ref->texture || row->color != ref->color ||
                    row->depth != ref->depth || row->pixel != ref->pixel)
                    row->flags |= VDT_BAD_PAIR;
                p->flags |= row->flags;
            }
        }
}

/* The live draw has separable close and format-off contrasts. The
   broad NoOp limit catches a draw-sized effect in the fetch control.
   Keep the sub-poll NoOp measurements in the raw packet. */
VDT_CODE static bool vdt_event_contrast(const struct vdt_plan *a, const struct vdt_plan *b,
                                       int32_t low, int32_t high)
{
    const int32_t a_first = (a->last.hi ? a->last.lo : a->pre.lo) - a->write_hi;
    const int32_t b_first = (b->last.hi ? b->last.lo : b->pre.lo) - b->write_hi;
    const int32_t a_last = a->event.hi - a->write_lo;
    const int32_t b_last = b->event.hi - b->write_lo;
    return accu_timing_overlaps(b_first - a_last, b_last - a_first, low, high);
}

VDT_CODE static void vdt_score(struct vdt_packet *p)
{
    for (unsigned v = 0; v < VDT_VISITS; ++v) {
        struct vdt_row *const rows = &p->rows[v * VDT_ARMS];
        for (unsigned work = VDT_NOP; work <= VDT_DRAW; ++work)
            for (unsigned obs = VDT_CURRENT; obs <= VDT_IRQ; ++obs) {
                struct vdt_row *const group = &rows[(work * 3 + obs) * VDT_TREATMENTS];
                struct vdt_row *const h = &group[VDT_H_ZERO], *const t = &group[VDT_TYPE_ZERO];
                const struct vdt_plan *const h_ref = &group[VDT_H_REWRITE].plan;
                const struct vdt_plan *const t_ref = &group[VDT_TYPE_REWRITE].plan;
                const bool draw = work == VDT_DRAW;
                if (!vdt_event_contrast(h_ref, &h->plan, draw ? 3840 : -1280, draw ? 6400 : 1280))
                    h->flags |= VDT_BAD_TIME;
                if (!vdt_event_contrast(t_ref, &t->plan, draw ? -23040 : -1280, draw ? -19072 : 1280))
                    t->flags |= VDT_BAD_TIME;
                p->flags |= h->flags | t->flags;
            }
        const struct vdt_plan *const open = &rows[VDT_LIVE_ARMS + VDT_TYPE_REWRITE].plan;
        struct vdt_row *const disabled = &rows[VDT_LIVE_ARMS + VDT_TYPE_ZERO];
        const struct vdt_plan *const off = &disabled->plan;
        const int32_t ring_delta = (off->loads[3] - off->loads[0]) - (open->loads[3] - open->loads[0]);
        if (!accu_timing_in_range(ring_delta, -320, -64))
            disabled->flags |= VDT_BAD_TIME;
        p->flags |= disabled->flags;
    }
}

VDT_CODE static void vi_transition_scope(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_rdp_claim(result) || !accu_probe_claim_ai_video(result))
        return;
    accu_on_cleanup(r0e_restore);
    FIXTURE_CLEAR(PROBE_WORKSPACE);
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    struct vdt_packet *const p = &vdt_report;
    memset(p, 0, VDT_BYTES);
    *p = (struct vdt_packet){
        .magic = VDT_MAGIC, .version = 1, .stride = sizeof(struct vdt_row), .total = VDT_ROWS,
        .code = (uintptr_t)ACCU_SCRATCH(rdp_vi_transition_code), .plan = (uintptr_t)&vdt_live,
        .list = PhysicalAddr(arena.upper), .scan = PhysicalAddr(arena.scan), .ring = PhysicalAddr(vdt_ring),
        .color = PhysicalAddr(arena.color + GUARDS), .depth = PhysicalAddr(arena.depth + GUARDS),
        .texture = PhysicalAddr(arena.texture), .line = VDT_LINE, .write_age = VDT_WRITE_AGE,
        .offer_age = VDT_OFFER_AGE, .ring_age = VDT_RING_AGE, .step = VDT_STEP, .words = VDT_WORDS,
    };
    report.upper = p->list;
    report.framebuffer = p->color;
    report.depth = p->depth;
    report.scan = p->scan;
    const size_t bytes = 4 * (accu_rdp_vi_transition_end - accu_rdp_vi_transition_code);
    if (bytes != VDT_CODE_BYTES || !prepare_ai() || !quiet()) {
        p->flags = VDT_BAD_SETUP;
        goto finished;
    }
    accu_install_code(ACCU_SCRATCH(rdp_vi_transition_code), accu_rdp_vi_transition_code, bytes);
    vdt_seed();
    const uint32_t texture_hash = hash(UncachedAddr(arena.texture), 2 * TILE_TEXELS);
    uint32_t depth_hash = 2166136261u;
    for (unsigned i = 0; i < WIDTH * HEIGHT; ++i)
        depth_hash = (depth_hash ^ FAR_Z) * 16777619u;
    for (unsigned v = 0; v < VDT_VISITS; ++v)
        for (unsigned i = 0; i < VDT_ARMS; ++i) {
            const unsigned key = v ? VDT_ARMS - 1 - i : i;
            struct vdt_row *const r = &p->rows[v * VDT_ARMS + key];
            r->sequence = v * VDT_ARMS + i + 1;
            r->visit = v;
            r->workload = key < VDT_LIVE_ARMS ? key / (3 * VDT_TREATMENTS) : VDT_IDLE;
            r->treatment = key % VDT_TREATMENTS;
            r->plan.observer = key < VDT_LIVE_ARMS ? key / VDT_TREATMENTS % 3 : VDT_LOAD;
            const bool complete = vdt_run(r, depth_hash, texture_hash, VDT_WORDS, 0);
            p->flags |= r->flags;
            p->completed++;
            if (!complete)
                goto finished;
        }
    vdt_pairs(p);
    if (!p->flags)
        vdt_score(p);
finished:
    data_cache_hit_writeback(p, VDT_BYTES);
    accu_probe_capture(ACCU_RDP_VI_WRAP, p, VDT_BYTES);
    accu_exact_scored(result, p->flags, VDT_BAD_TIME);
}

#include "rdp_vi_remaining.inc"

VDT_CODE static void vi_transition_profile(struct accu_result *result)
{
    if (accu_memory_map_argument() == ACCU_RDP_VI_TRANSITION)
        vi_transition_scope(result);
    else if (accu_memory_map_argument() == ACCU_RDP_VI_REMAINING)
        vi_remaining_scope(result);
    else
        fifo_bursts_profile(result);
}
