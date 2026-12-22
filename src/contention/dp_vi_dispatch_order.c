#include "dp_vi_dispatch_layout.h"
#include "probe_capture.h"
#include "probe_devices.h"
#include "rdp/rdp_test.h"
#include "rdp/rdp_vi.h"
#include "scratch_code.h"

#include <rdk.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

enum {
    TEST_ID = 1553, MAGIC = 0x44564f31, /* DVO1 */
    VISITS = 2, VI_REGS = 14, WIDTH = 64, HEIGHT = 16, WORDS = WIDTH * HEIGHT / 2,
    PAINT = 0x07c107c1, CLEAR = 0x00010001, GUARD = 0x518ecb6d,
};
enum { VI_ONLY, EARLY, EARLY_MASKED, HELD, NEAR_A, NEAR_B, NEAR_C, LATE, PROFILES };
enum { WARM, DISPLACED, RAW, MODES };
enum { BAD_SETUP = 1, BAD_EDGE = 2, BAD_IRQ = 4, BAD_TAG = 8, BAD_DATA = 16, BAD_RESTORE = 32 };

struct irq {
    uint32_t entry, saved, dispatch, epc, cause, status, mi, mi_lo, mi_hi, source;
    uint32_t ack_lo, ack_hi, ack_mi, eret, resume, beam;
};

struct edge {
    uint32_t last_clear_lo, positive_lo, positive_hi, mi;
};

struct live {
    uint32_t age, end, allowed, expected, raw, hold;
    uint32_t old_beam, beam, anchor_lo, anchor_hi, offer_lo, offer_hi;
    uint32_t enable, held_lo, held_hi, held_mi, serviced, entries;
    uint32_t post_open, post_close, post_sum, stop, raw_seen, i_tag, d_tag, post_pc;
    struct edge raw_dp, raw_vi;
    struct irq irq[2];
    uint32_t exit_pc;
};

struct arm {
    uint32_t visit, profile, mode, flags, ri_before, ri_after;
    uint32_t start, end, current, dpc_status, final_mi, after_ack, errors;
    struct live time;
};

struct packet {
    uint32_t magic, version, count, completed, flags, stride, profiles, modes;
    uint32_t vector, handler, dispatch, runner, offer, resume, post, post_end, frame, live;
    uint32_t i_alias, i_sham, d_alias, d_sham, post_data, anchor, line, list, pixels;
    uint32_t vector_before[2], vector_after[2], mask_before, mask_after, status_before, status_after;
    uint32_t vi[VI_REGS];
    struct arm row[VISITS * PROFILES * MODES];
};

static const uint32_t list[] = {
    0xe7000000, 0,
    0xff100000 | (WIDTH - 1), DVO_PIXELS,
    0xed000000, (WIDTH << 14) | (HEIGHT << 2),
    0xef300000, 0,
    0xf7000000, PAINT,
    0xf6000000 | ((WIDTH - 1) << 14) | ((HEIGHT - 1) << 2), 0,
    0xe9000000, 0,
};

static volatile uint32_t *const vi = (void *)0xa4400000u, *const mask = (void *)0xa430000cu;
static volatile uint32_t *const vector = (void *)0x80000180u;
static volatile const uint32_t *const ai = (void *)0xa4500000u, *const ri = (void *)0xa4700010u;
static volatile const uint32_t *const pi = (void *)0xa4600010u, *const si = (void *)0xa4800018u;

extern const uint32_t accu_dvo_handler[], accu_dvo_handler_end[], accu_dvo_dispatch[];
extern const uint32_t accu_dvo_runner[], accu_dvo_runner_end[], accu_dvo_offer[], accu_dvo_return[];
extern const uint32_t accu_dvo_post[], accu_dvo_post_end[];

#define PACKET (*(struct packet *)ACCU_SCRATCH(probe_packet))
#define LIVE (*(struct live *)VHC_LIVE)
#define RUNNER_PC(sym) (VHC_RUNNER + 4 * ((sym) - accu_dvo_runner))

_Static_assert(sizeof(struct irq) == DVO_RECORD_BYTES && offsetof(struct irq, ack_lo) == DVO_R_ACK_LO &&
               offsetof(struct irq, beam) == DVO_R_BEAM && sizeof(struct live) == DVO_LIVE_BYTES &&
               offsetof(struct live, i_tag) == DVO_I_TAG && offsetof(struct live, raw_vi) == DVO_RAW_VI &&
               offsetof(struct live, irq) == DVO_ENTRIES_BASE && offsetof(struct live, exit_pc) == DVO_EXIT_PC &&
               sizeof(struct arm) == 320 && offsetof(struct packet, row) == 196 &&
               sizeof PACKET + 64 <= ACCU_probe_packet_BYTES, "DVO assembly and packet layout");
_Static_assert(DVO_POST_DATA >= VHC_FRAME + 16 * VHC_REGS + 16 &&
               DVO_POST_DATA + 16 * DVO_POST_LINES < VHC_D_SHAM &&
               DVO_START >= ((VHC_D_ALIAS + 16 * VHC_REGS + 16) & 0x1fffffff) &&
               DVO_START + sizeof list <= DVO_PIXELS - 16 &&
               (DVO_PIXELS | 0x80000000) + WORDS * 4 + 16 < ACCU_SCRATCH_BASE + ACCU_PROBE_PACKET_OFFSET,
               "DVO fixed scratch ranges are disjoint");

#include "vi/vi_irq_vector.inc"

static bool quiet(void)
{
    return (*sp_status & 0xd) == 1 && !(dpc[DPC_STATUS] & (DPC_BUSY | 2)) &&
        !ai[1] && !(ai[3] & 0xc0000000u) && !((*pi | *si) & 3);
}

static bool configure_video(struct packet *p)
{
    static const uint32_t setup[VI_REGS] = {
        0x13016, 0, 320, 1023, 0, 0x03e52239, 525, 3093,
        0x0c150c15, 0, 0x03ff0000, 0x000e0204, 512, 1024,
    };
    if ((vi[0] & 3) && vi[9] && !accu_vi_start_scanout(vi[0], 0, setup[10]))
        return false;
    vi[0] = 0;

    for (unsigned i = 1; i < VI_REGS; ++i)
        if (i != 4)
            vi[i] = setup[i];
    if (!accu_vi_start_scanout(setup[0], 0, setup[10]))
        return false;
    vi[3] = DVO_LINE;
    vi[4] = 0;
    dma_barrier();
    for (unsigned i = 0; i < VI_REGS; ++i)
        p->vi[i] = vi[i];
    return true;
}

static void ack(void)
{
    mi_mode[0] = 0x800;
    vi[4] = 0;
    dma_barrier();
}

static void seed_words(uint32_t base, unsigned words, uint32_t fill)
{
    volatile uint32_t *const ram = UncachedAddr((void *)(uintptr_t)base);
    data_cache_hit_writeback_invalidate((void *)(uintptr_t)(base - 16), words * 4 + 32);
    for (unsigned i = 0; i < words; ++i)
        ram[i] = fill;
    for (int i = 1; i <= 4; ++i) {
        ram[-i] = GUARD;
        ram[words + i - 1] = GUARD;
    }
}

static uint32_t cache_tag(uint32_t address, unsigned state)
{
    return ((address & 0x1ffff000) >> 4) | state;
}

static bool follows(uint32_t later, uint32_t earlier)
{
    return later - earlier <= DVO_LIMIT;
}

static bool check_edge(const struct edge *s, uint32_t anchor, uint32_t bit)
{
    return (s->mi & bit) && follows(s->last_clear_lo, anchor) &&
        follows(s->positive_lo, s->last_clear_lo) && follows(s->positive_hi, s->positive_lo);
}

static unsigned check_timing(const struct arm *r, const struct packet *p)
{
    const struct live *const t = &r->time;
    if (t->stop || (t->old_beam & 0x3fe) != DVO_ANCHOR - 2 || (t->beam & 0x3fe) != DVO_ANCHOR ||
        !follows(t->offer_lo, t->anchor_hi + t->age) ||
        !follows(t->offer_hi, t->offer_lo) || t->anchor_hi - t->anchor_lo > 128)
        return BAD_EDGE;
    const uint32_t i_addr = r->mode == DISPLACED ? VHC_I_ALIAS : VHC_HANDLER;
    const uint32_t d_addr = r->mode == DISPLACED ? VHC_D_ALIAS : VHC_FRAME;

    unsigned flags = 0;
    if ((t->i_tag & 0x0fffffc0) != cache_tag(i_addr, 0x80) ||
        (t->d_tag & 0x0fffffc0) != cache_tag(d_addr, 0xc0))
        flags |= BAD_TAG;
    if (r->mode == RAW) {
        if (t->raw_seen != t->expected || t->entries || t->serviced ||
            !check_edge(&t->raw_vi, t->anchor_lo, DVO_MI_VI) ||
            ((t->expected & DVO_MI_DP) && !check_edge(&t->raw_dp, t->anchor_lo, DVO_MI_DP)))
            flags |= BAD_IRQ;
        return flags;
    }

    if (t->serviced != t->expected || t->entries != (t->expected == DVO_MI_BOTH ? 2u : 1u) ||
        t->post_sum != DVO_POST_ROUNDS * (DVO_POST_LINES * 0x315u + 28u) ||
        !follows(t->post_close, t->post_open) || !follows(t->post_open, t->anchor_hi))
        flags |= BAD_IRQ;
    for (unsigned i = 0; i < t->entries && i < 2; ++i) {
        const struct irq *const x = &t->irq[i];
        if (!(x->source & t->allowed) || !(x->mi & x->source) || (x->ack_mi & x->source) ||
            (x->status & 0xff07) != 0x403 || (x->cause & 0x47c) != 0x400 ||
            x->epc < p->runner || x->epc >= p->post_end ||
            !follows(x->entry, t->enable) || !follows(x->saved, x->entry) ||
            !follows(x->dispatch, x->saved) || !follows(x->mi_lo, x->dispatch) ||
            !follows(x->mi_hi, x->mi_lo) || !follows(x->ack_lo, x->mi_hi) ||
            !follows(x->ack_hi, x->ack_lo) || !follows(x->eret, x->ack_hi) ||
            !follows(x->resume, x->eret))
            flags |= BAD_IRQ;
    }
    return flags;
}

/* Bring the DP completion and VI compare close together. Record pending state at
 * dispatch so the order of service can be interpreted against the interrupts
 * already visible to the CPU. */
static void measure(struct arm *r, const struct packet *p, uint32_t sr)
{
    static const uint32_t ages[PROFILES] = {4608, 4608, 4608, 19600, 20224, 20576, 21024, 27000};
    const bool raw = r->mode == RAW;
    const bool draw = r->profile != VI_ONLY;
    const uint32_t allowed = r->profile == EARLY_MASKED || !draw ? DVO_MI_VI : DVO_MI_BOTH;
    const uint32_t end = DVO_START + (draw ? sizeof list : 0);
    const uint32_t frame_words = 4 * VHC_REGS;
    const uint32_t display = DVO_PIXELS | 0x80000000;

    uint32_t *const commands = (void *)(DVO_START | 0x80000000);
    volatile const uint32_t *const surface = UncachedAddr((void *)(uintptr_t)display);

    set_mask(0);
    ack();
    if (!quiet() || (*mi_interrupt & DVO_MI_BOTH)) {
        r->flags = BAD_SETUP;
        return;
    }
    seed_words(VHC_FRAME, frame_words, GUARD);
    seed_words(VHC_D_ALIAS, frame_words, GUARD);
    seed_words(VHC_D_SHAM, frame_words, GUARD);
    seed_words(display, WORDS, CLEAR);
    seed_words(DVO_POST_DATA, 4 * DVO_POST_LINES, GUARD);

    volatile uint32_t *const post = UncachedAddr((void *)DVO_POST_DATA);
    for (unsigned i = 0; i < DVO_POST_LINES; ++i)
        post[i * 4] = 0x315u + i;
    memcpy(commands, list, sizeof list);
    data_cache_hit_writeback_invalidate(commands, sizeof list);
    LIVE = (struct live){
        .age = ages[r->profile], .end = end, .allowed = allowed,
        .expected = raw && draw ? DVO_MI_BOTH : allowed, .raw = raw, .hold = !raw && r->profile == HELD,
    };
    dpc[DPC_START] = DVO_START;
    set_mask(raw ? 0 : allowed);

    const uint32_t i_peer = r->mode == DISPLACED ? VHC_I_ALIAS : VHC_I_SHAM;
    const uint32_t d_peer = r->mode == DISPLACED ? VHC_D_ALIAS : VHC_D_SHAM;
    r->ri_before = *ri;
    ((void (*)(struct live *, uint32_t, uint32_t, uint32_t))VHC_RUNNER)(&LIVE, sr, i_peer, d_peer);
    r->ri_after = *ri;
    r->time = LIVE;
    r->start = dpc[DPC_START];
    r->end = dpc[DPC_END];
    r->current = dpc[DPC_CURRENT];
    r->dpc_status = dpc[DPC_STATUS];
    r->final_mi = *mi_interrupt;
    ack();
    r->after_ack = *mi_interrupt;
    r->flags = check_timing(r, p);

    const uint32_t pending = raw ? r->time.expected : r->profile == EARLY_MASKED ? DVO_MI_DP : 0;
    if (r->start != DVO_START || r->end != end || r->current != end ||
        (r->dpc_status & DPC_BUSY) || (r->final_mi & DVO_MI_BOTH) != pending || (r->after_ack & DVO_MI_BOTH))
        r->flags |= BAD_IRQ;
    if (!(r->ri_before & r->ri_after & 0x20000u))
        r->flags |= BAD_SETUP;
    for (unsigned i = 0; i < WORDS; ++i)
        r->errors += surface[i] != (draw ? PAINT : CLEAR);
    const volatile uint32_t *const surface_head = UncachedAddr((void *)(uintptr_t)(display - 16));

    for (unsigned i = 0; i < 4; ++i)
        r->errors += surface_head[i] != GUARD || surface[WORDS + i] != GUARD;
    r->errors += memcmp(UncachedAddr(commands), list, sizeof list) != 0;
    const volatile uint32_t *const frame = UncachedAddr((void *)VHC_FRAME);
    data_cache_hit_writeback((void *)VHC_FRAME, 16 * VHC_REGS);
    for (unsigned i = 0; i < frame_words; ++i)
        if (raw || (i & 3) >= 2)
            r->errors += frame[i] != GUARD;
    const volatile uint32_t *const frame_head = UncachedAddr((void *)(VHC_FRAME - 16));

    for (unsigned i = 0; i < 4; ++i)
        r->errors += frame_head[i] != GUARD || frame[frame_words + i] != GUARD;
    if (r->errors)
        r->flags |= BAD_DATA;
}

static void dp_vi_dispatch_order(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_rdp_sp_video(result))
        return;
    const unsigned handler_bytes = 4 * (accu_dvo_handler_end - accu_dvo_handler);

    const unsigned runner_bytes = 4 * (accu_dvo_runner_end - accu_dvo_runner);
    struct packet *const p = &PACKET;
    *p = (struct packet){
        .magic = MAGIC, .version = 1, .count = VISITS * PROFILES * MODES, .stride = sizeof(struct arm),
        .profiles = PROFILES, .modes = MODES, .vector = (uintptr_t)vector, .handler = VHC_HANDLER,
        .dispatch = VHC_HANDLER + 4 * (accu_dvo_dispatch - accu_dvo_handler),
        .runner = VHC_RUNNER, .offer = RUNNER_PC(accu_dvo_offer), .resume = RUNNER_PC(accu_dvo_return),
        .post = RUNNER_PC(accu_dvo_post), .post_end = RUNNER_PC(accu_dvo_post_end),
        .frame = VHC_FRAME, .live = VHC_LIVE, .i_alias = VHC_I_ALIAS, .i_sham = VHC_I_SHAM,
        .d_alias = VHC_D_ALIAS, .d_sham = VHC_D_SHAM, .post_data = DVO_POST_DATA,
        .anchor = DVO_ANCHOR, .line = DVO_LINE, .list = DVO_START, .pixels = DVO_PIXELS,
    };
    saved.status = status_read();

    if ((saved.status & 0x40001e) || runner_bytes > VHC_RUNNER_BYTES || handler_bytes > VHC_I_BYTES || !quiet()) {
        p->flags = BAD_SETUP;
        goto done;
    }
    const uint32_t sr = saved.status & ~0xff01u;
    status_write(sr);
    saved.vector[0] = vector[0];
    saved.vector[1] = vector[1];
    saved.mask = *mask & 0x3f;
    __asm__ volatile("mfc0 %0,$14; mfc0 %1,$28; mfc0 %2,$29"
                     : "=r"(saved.epc), "=r"(saved.taglo), "=r"(saved.taghi));
    saved.armed = true;
    accu_on_cleanup(restore_cpu);
    p->status_before = saved.status;
    p->mask_before = saved.mask;

    memcpy(p->vector_before, saved.vector, sizeof saved.vector);
    set_mask(0);
    if (!configure_video(p)) {
        p->flags = BAD_EDGE;
    } else {
        accu_install_code((void *)VHC_RUNNER, accu_dvo_runner, runner_bytes);
        accu_install_code((void *)VHC_HANDLER, accu_dvo_handler, handler_bytes);
        accu_install_code((void *)VHC_I_ALIAS, accu_dvo_handler, handler_bytes);
        accu_install_code((void *)VHC_I_SHAM, accu_dvo_handler, handler_bytes);
        set_vector(0x08000000 | ((VHC_HANDLER >> 2) & 0x03ffffff), 0x401b4800);

        for (unsigned visit = 0; visit < VISITS && !(p->flags & BAD_SETUP); ++visit) {
            for (unsigned i = 0; i < PROFILES * MODES && !(p->flags & BAD_SETUP); ++i) {
                const unsigned arm = visit ? PROFILES * MODES - 1 - i : i;
                struct arm *const r = &p->row[p->completed++];
                r->visit = visit;
                r->profile = arm / MODES;
                r->mode = arm % MODES;
                measure(r, p, sr);
                p->flags |= r->flags;
            }
        }
    }
    ack();
    restore_cpu();
    p->vector_after[0] = vector[0];
    p->vector_after[1] = vector[1];
    p->mask_after = *mask & 0x3f;
    p->status_after = status_read();

    if (memcmp(p->vector_before, p->vector_after, sizeof p->vector_before) ||
        p->mask_before != p->mask_after || p->status_before != p->status_after)
        p->flags |= BAD_RESTORE;
done:
    accu_probe_capture(TEST_ID, p, offsetof(struct packet, row) + p->completed * sizeof(struct arm));
    accu_exact(result, p->flags, 0);
    if (!p->flags)
        accu_exact(result, p->completed, p->count);
}

ACCU_TEST_TABLE(accu_dp_vi_dispatch_order_tests) = {
    ACCU_ON_DEMAND(TEST_ID, "cpu.dp-vi-dispatch-order", dp_vi_dispatch_order,
                   .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI),
    {0},
};
