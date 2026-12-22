#include "ai_graphics_layout.h"
#include "../../tests/rdp_rsp_offers/producer.h"

#define AG_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.3.ai_graphics")))
#define AG_RODATA __attribute__((section(".rodata.accu64.after_scopes.final.3.ai_graphics")))

enum { AG_LEN, AG_FULL, AG_IRQ, AG_TAPS };
enum { AG_IDLE, AG_ACTIVE, AG_MODES };
enum {
    AG_VISITS = 2, AG_ROWS = AG_VISITS * AG_MODES * AG_TAPS,
    AG_MAGIC = 0x41494731, AG_RELEASE = 728000, AG_OPEN = 750000, AG_LATER = 832000,
    AG_OFFER_PREP = 2048, AG_CLOSE = AG_LATER - 1024, AG_EDGE_LIMIT = 960000, AG_FINISH_LIMIT = 2200000,
    AG_RSP_ROUNDS = 8192, AG_DRAWS = 32, AG_GROUP_WORDS = 54, AG_DRAWS_PER_OFFER = 8,
    AG_WIDTH = 256, AG_HEIGHT = 96, AG_BORDER = 16, AG_BG = 0x296b, AG_Z = 0xfffc, AG_GUARD = 0x38e7,
    AG_GRAPHICS_BUSY = 0x10000, AG_GRAPHICS_PAYLOAD = 0x20000, AG_OPENING = 0x40000,
    AG_MI_SP = 1, AG_CLEAR_DP = 0x800,
};
_Static_assert(AG_WIDTH * AG_HEIGHT * 2 + 2 * AG_BORDER * 2 <= ACCU_ai_graphics_color_BYTES &&
               ACCU_ai_graphics_color_BYTES == ACCU_ai_graphics_depth_BYTES &&
               (AG_DRAWS * AG_GROUP_WORDS + 2) * 4 <= ACCU_ai_graphics_list_BYTES &&
               sizeof(struct graphics_offer_gate) <= ACCU_ai_graphics_live_BYTES &&
               offsetof(struct graphics_offer_gate, lo) == AG_OFFER_ISSUE &&
               sizeof(struct graphics_poll) == AG_POLL_BYTES &&
               offsetof(struct graphics_poll, positive) == AG_POSITIVE, "Graphics and AI scratch layout");

static volatile uint32_t *const ag_mi_mask = (void *)0xa430000cu;
static volatile uint32_t *const ag_imem = (void *)0xa4001000u;
static volatile uint32_t *const ag_dmem = (void *)0xa4000000u;
static volatile uint32_t *const ag_sp_pc = (void *)0xa4080000u;
extern const uint32_t accu_ai_graphics_producer[], accu_ai_graphics_producer_end[];

static const struct graphics_poll ag_selectors[AG_TAPS] AG_RODATA = {
    [AG_LEN] = {.reg = 0xa4500004, .mask = 0x3fff8, .threshold = 2120},
    [AG_FULL] = {.reg = 0xa450000c, .mask = FULL, .threshold = FULL, .invert = 1},
    [AG_IRQ] = {.reg = 0xa4300008, .mask = MI_AI, .threshold = MI_AI},
};
struct ag_peer {
    struct bracket count;
    uint32_t sp, pc, start, end, current, status, mi, beam;
};
struct ag_trial {
    uint32_t sequence, failed, mode, tap, epoch, field;
    struct bracket anchor[2];
    struct offer offers[2];
    struct bracket admission_ack, release, promotion_ack;
    uint32_t admission_mi, admission_mi_after, promotion_mi_after;
    struct ag_peer before, after, later_peer, settled;
    struct graphics_poll edge, follow;
    struct reading later, drained;
    uint32_t log[OFFER_COUNT + 2];
    uint32_t color, depth, background, z_background, guard_errors, mi_after_graphics_ack;
};
struct ag_report {
    uint32_t magic, rows, completed, failed, rate, precision, count_code, color, depth, list;
    uint32_t end[OFFER_COUNT], list_hash, program_hash, sources[2], vi[VI_REGS];
    uint32_t release_age, open_age, close_age, later_age, rounds, guards, mi_mask, cpu_status;
    struct ag_trial trials[AG_VISITS][AG_TAPS][AG_MODES];
};

static struct ag_report ag_layout ACCU_TRACE_LAYOUT;
static struct ag_report *ag_trace;
#define ag_report (*ag_trace)
/* Keep the working records past the audio donor at the same cache index. */
enum { ACCU_ag_trace_OFFSET = 0xb0000, ACCU_ag_trace_BYTES = 0x4000 };
ACCU_SCRATCH_CHECK(ag_trace, 0x4000, 0x2000);
ACCU_SCRATCH_BEFORE(ai_pcm, ag_trace);
_Static_assert(sizeof ag_layout + 0x1fff <= ACCU_ag_trace_BYTES, "AI graphics trace and phase must fit");
static uint32_t ag_saved_mask;

AG_CODE static void ag_restore(void)
{
    *sp_status = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_INTR;
    if (dpc[DPC_STATUS] & (DPC_BUSY | 0x20))
        dpc[DPC_STATUS] = 0x20;
    sync_bus();
    accu_overlap_ai_restore();
    accu_rdp_restore();
    accu_probe_restore_sp_video();
    uint32_t restore = 0;
    for (unsigned bit = 0; bit < 6; ++bit)
        restore |= (ag_saved_mask & (1u << bit) ? 2u : 1u) << (2 * bit);
    *ag_mi_mask = restore;
    sync_bus();
}

AG_CODE static void ag_delay(uint32_t due)
{
    while ((int32_t)(TICKS_READ() - due) < 0) {}
}

AG_CODE static struct ag_peer ag_peer_sample(uint32_t epoch)
{
    struct ag_peer p;
    p.count.lo = TICKS_READ() - epoch;
    p.sp = *sp_status;
    p.pc = *ag_sp_pc;
    p.start = dpc[DPC_START];
    p.end = dpc[DPC_END];
    p.current = dpc[DPC_CURRENT];
    p.status = dpc[DPC_STATUS];
    p.mi = *mi;
    p.beam = vi[VI_CURRENT];
    p.count.hi = TICKS_READ() - epoch;
    return p;
}

AG_CODE static uint32_t ag_hash(const volatile uint32_t *data, unsigned words)
{
    uint32_t hash = 2166136261u;
    for (unsigned i = 0; i < words; ++i)
        hash = (hash ^ data[i]) * 16777619u;
    return hash;
}

AG_CODE static void ag_build_list(void)
{
    uint32_t *const list = (void *)ACCU_SCRATCH(ai_graphics_list);
    for (unsigned i = 0; i < AG_DRAWS; ++i) {
        /* The padded shaded 0D groups from the four-offer producer. */
        const unsigned x = 16, y = 9, right = (x + 96) << 16, bottom = (y + 32) * 4;
        const uint32_t group[AG_GROUP_WORDS] = {
            [0] = 0xe7000000,
            [2] = 0x0d800000 | bottom, [3] = (bottom << 16) | (y * 4),
            [4] = right, [6] = x << 16, [8] = right,
            [10] = 0x00f00000, [11] = 0x000000ff,
            [26] = (0x5900 - i * 0x100) << 16,
        };
        memcpy(list + i * AG_GROUP_WORDS, group, sizeof group);
    }
    list[AG_DRAWS * AG_GROUP_WORDS] = 0xe9000000;
    list[AG_DRAWS * AG_GROUP_WORDS + 1] = 0;
    const unsigned words = AG_DRAWS * AG_GROUP_WORDS + 2;
    data_cache_hit_writeback(list, words * sizeof *list);
    ag_report.list_hash = ag_hash(UncachedAddr(list), words);
    for (unsigned i = 0; i < OFFER_COUNT; ++i)
        ag_report.end[i] = ag_report.list + (1 + i) * AG_DRAWS_PER_OFFER * AG_GROUP_WORDS * 4;
    ag_report.end[OFFER_COUNT - 1] += 8;
}

AG_CODE static bool ag_stage_graphics(void)
{
    const unsigned extent = ((AG_WIDTH - 1) * 4 << 12) | ((AG_HEIGHT - 1) * 4);
    const uint64_t shade = RDPQ_COMBINER_SHADE;
    const uint32_t body[] = {
        0xe7000000, 0, 0xed000000, (AG_WIDTH * 4 << 12) | (AG_HEIGHT * 4),
        0xef300000, 0, 0xff100000 | (AG_WIDTH - 1), ag_report.depth,
        0xf7000000, (AG_Z << 16) | AG_Z, 0xf6000000 | extent, 0,
        0xe7000000, 0, 0xff100000 | (AG_WIDTH - 1), ag_report.color,
        0xf7000000, (AG_BG << 16) | AG_BG, 0xf6000000 | extent, 0,
        0xe7000000, 0, 0xfe000000, ag_report.depth, 0xef882c3f, 0x00552078,
        0xfc000000 | ((shade >> 32) & 0xffffff), (uint32_t)shade, 0xe9000000, 0,
    };
    volatile uint16_t *const c = UncachedAddr(ACCU_SCRATCH(ai_graphics_color));
    volatile uint16_t *const z = UncachedAddr(ACCU_SCRATCH(ai_graphics_depth));
    for (unsigned i = 0; i < AG_BORDER; ++i) {
        const unsigned tail = AG_BORDER + AG_WIDTH * AG_HEIGHT + i;
        c[i] = c[tail] = z[i] = z[tail] = AG_GUARD;
    }
    uint32_t *const primer = (void *)ACCU_SCRATCH(ai_graphics_prime);
    memcpy(primer, body, sizeof body);
    data_cache_hit_writeback(primer, sizeof body);
    const uint32_t start = PhysicalAddr(primer);
    dpc[DPC_START] = start;
    dpc[DPC_END] = start + sizeof body;
    sync_bus();
    if (!accu_rdp_wait_dp() || dpc[DPC_CURRENT] != start + sizeof body || (dpc[DPC_STATUS] & DPC_BUSY))
        return false;
    *mi_mode = AG_CLEAR_DP;

    const unsigned words = accu_ai_graphics_producer_end - accu_ai_graphics_producer;
    unsigned patches = 0;
    for (unsigned i = 0; i < words; ++i) {
        uint32_t op = accu_ai_graphics_producer[i];
        if (op == (0x340a0000 | DELAY_ROUNDS)) {
            op = 0x340a0000 | AG_RSP_ROUNDS;
            ++patches;
        }
        ag_imem[i] = op;
    }
    ag_report.program_hash = ag_hash(ag_imem, words);
    ag_dmem[START_ADDRESS / 4] = ag_report.list;
    ag_dmem[WRAP_ADDRESS / 4] = 0;
    for (unsigned i = 0; i < OFFER_COUNT; ++i)
        ag_dmem[END_ADDRESSES / 4 + i] = ag_report.end[i];
    for (unsigned i = 0; i < OFFER_COUNT + 2; ++i)
        ag_dmem[OFFER_LOG / 4 + i] = 0;
    *ag_sp_pc = 0;
    *sp_status = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_BROKE | SP_WSTATUS_CLEAR_INTR |
                 SP_WSTATUS_CLEAR_SSTEP | SP_WSTATUS_SET_INTR_BREAK;
    sync_bus();
    return patches == OFFER_COUNT && !(*mi & (MI_DP | AG_MI_SP));
}

AG_CODE static const struct graphics_poll *ag_poll(unsigned tap, uint32_t deadline)
{
    struct graphics_poll *const live = (void *)ACCU_SCRATCH(ai_graphics_live);
    *live = ag_selectors[tap];
    live->deadline = deadline;
    ((void (*)(struct graphics_poll *))ACCU_SCRATCH(ai_graphics_code))(live);
    return live;
}

AG_CODE static bool ag_offer(struct ag_trial *r, unsigned slot)
{
    struct offer *const o = &r->offers[slot];
    o->due = PHASE_GAP + slot * SECOND_GAP;
    o->address = ag_report.sources[slot];
    o->length = lengths[slot];
    // Leave room for the cold pre-offer MMIO, cache fills and DRAM address write.
    ag_delay(r->epoch + o->due - AG_OFFER_PREP);
    o->before = sample(r->epoch);
    if (!fifo_matches(&o->before, slot ? BUSY : 0) || o->before.mi & MI_AI)
        return false;

    struct graphics_offer_gate *const live = (void *)ACCU_SCRATCH(ai_graphics_live);
    *live = (struct graphics_offer_gate){.address = o->address, .length = o->length,
                                       .deadline = r->epoch + o->due};
    const unsigned code = (accu_ai_graphics_offer - accu_ai_graphics_poll) * sizeof(uint32_t);
    void *const entry = ACCU_SCRATCH(ai_graphics_code) + code;
    for (unsigned offset = 0; offset < AI_GRAPHICS_CODE_BYTES - AG_OFFER_OFFSET; offset += 32)
        __asm__ volatile("cache 0x14,0(%0)" :: "r"((uint8_t *)entry + offset) : "memory");
    sync_bus();
    ((void (*)(struct graphics_offer_gate *))entry)(live);
    o->count = (struct bracket){live->lo - r->epoch, live->hi - r->epoch};
    o->after = sample(r->epoch);
    return o->count.lo >= o->due && o->count.hi <= o->due + 96;
}

AG_CODE static bool ag_wait_irq(uint32_t epoch, uint32_t limit)
{
    do {
        if (*mi & MI_AI)
            return true;
    } while (TICKS_READ() - epoch < limit);
    return false;
}

AG_CODE static void ag_read_surfaces(struct ag_trial *r)
{
    const volatile uint16_t *const c = UncachedAddr(ACCU_SCRATCH(ai_graphics_color));
    const volatile uint16_t *const z = UncachedAddr(ACCU_SCRATCH(ai_graphics_depth));
    const unsigned center = AG_BORDER + 20 * AG_WIDTH + 32;
    r->color = c[center];
    r->depth = z[center];
    r->background = c[AG_BORDER];
    r->z_background = z[AG_BORDER];
    for (unsigned i = 0; i < AG_BORDER; ++i) {
        const unsigned tail = AG_BORDER + AG_WIDTH * AG_HEIGHT + i;
        r->guard_errors += (c[i] != AG_GUARD) + (z[i] != AG_GUARD) +
                           (c[tail] != AG_GUARD) + (z[tail] != AG_GUARD);
    }
    if (r->guard_errors || r->background != AG_BG || r->z_background != AG_Z ||
        (r->mode ? r->color == AG_BG || r->depth == AG_Z : r->color != AG_BG || r->depth != AG_Z))
        r->failed |= BAD_GUARD;
}

AG_CODE static void ag_finish_graphics(struct ag_trial *r, uint32_t offer)
{
    if (r->mode) {
        while ((*mi & (MI_DP | AG_MI_SP)) != (MI_DP | AG_MI_SP) &&
               TICKS_READ() - offer < AG_FINISH_LIMIT) {}
    }
    r->settled = ag_peer_sample(r->epoch);
    for (unsigned i = 0; i < OFFER_COUNT + 2; ++i)
        r->log[i] = ag_dmem[OFFER_LOG / 4 + i];

    if (r->mode) {
        if (r->settled.start != ag_report.list || r->settled.end != ag_report.end[OFFER_COUNT - 1] ||
            r->settled.current != r->settled.end || (r->settled.status & DPC_BUSY) ||
            (r->settled.mi & (MI_DP | AG_MI_SP)) != (MI_DP | AG_MI_SP) || (r->settled.sp & 0xf) != 3 ||
            memcmp(r->log, ag_report.end, sizeof ag_report.end) ||
            r->log[OFFER_COUNT] != OFFER_COUNT * AG_RSP_ROUNDS * (AG_RSP_ROUNDS - 1) / 2 ||
            r->log[OFFER_COUNT + 1] != FINISH_TAG)
            r->failed |= AG_GRAPHICS_PAYLOAD;
    } else {
        for (unsigned i = 0; i < OFFER_COUNT + 2; ++i)
            if (r->log[i])
                r->failed |= AG_GRAPHICS_PAYLOAD;
        if ((r->settled.mi & (MI_DP | AG_MI_SP)) || (r->settled.sp & 0xf) != 1)
            r->failed |= AG_GRAPHICS_PAYLOAD;
    }
    *sp_status = SP_WSTATUS_CLEAR_INTR;
    *mi_mode = AG_CLEAR_DP;
    sync_bus();
    r->mi_after_graphics_ack = *mi;
    if (r->mi_after_graphics_ack & (MI_AI | MI_DP | AG_MI_SP))
        r->failed |= BAD_IRQ;
    ag_read_surfaces(r);
}

AG_CODE static bool ag_peer_live(const struct ag_peer *p)
{
    return !(p->sp & 3u) && p->start == ag_report.list &&
           p->end > ag_report.list && p->end <= ag_report.end[OFFER_COUNT - 1] &&
           p->current >= ag_report.list && p->current <= p->end &&
           (p->current < p->end || (p->status & (DMA_BUSY | COMMAND_BUSY))) &&
           !(p->mi & (MI_DP | AG_MI_SP));
}

AG_CODE static bool ag_measure(struct ag_trial *r)
{
    uint32_t state[DEVICES];
    devices(state);
    const struct reading entry = sample(0);
    if (!idle(&entry) || (entry.mi & MI_AI) || !quiet(state) || !ag_stage_graphics()) {
        r->failed |= BAD_DEVICE;
        return false;
    }
    (void)ack(&vi[VI_CURRENT], 0);
    if (!wait_anchor(&r->anchor[0]) || !wait_anchor(&r->anchor[1])) {
        r->failed |= BAD_BEAM;
        return false;
    }
    r->epoch = r->anchor[1].hi;
    r->field = r->epoch - r->anchor[0].hi;
    if (r->field < 760000 || r->field > 805000) {
        r->failed |= BAD_BEAM;
        return false;
    }
    if (!ag_offer(r, 0)) {
        r->failed |= BAD_QUEUE;
        return false;
    }
    if (!ag_wait_irq(r->epoch, PHASE_GAP + 2048))
        r->failed |= BAD_IRQ;
    r->admission_mi = *mi;
    r->admission_ack = ack(&ai[AI_STATUS], r->epoch);
    r->admission_mi_after = *mi;
    if (!ag_offer(r, 1)) {
        r->failed |= BAD_QUEUE;
        return false;
    }
    const uint32_t base = r->epoch + r->offers[0].count.hi;
    const uint32_t release = r->mode ? SP_WSTATUS_CLEAR_HALT : SP_WSTATUS_SET_HALT;
    ag_delay(base + AG_RELEASE);
    r->release.lo = TICKS_READ() - r->epoch;
    *sp_status = release;
    sync_bus();
    r->release.hi = TICKS_READ() - r->epoch;
    ag_delay(base + AG_OPEN);
    r->before = ag_peer_sample(r->epoch);
    const struct graphics_poll *const edge = ag_poll(r->tap, base + AG_CLOSE);
    const struct ag_peer after = ag_peer_sample(r->epoch);
    r->edge = *edge;
    r->after = after;

    ag_delay(base + AG_LATER);
    r->later = sample(r->epoch);
    r->later_peer = ag_peer_sample(r->epoch);
    if (!r->edge.positive.hi)
        r->follow = *ag_poll(r->tap, base + AG_EDGE_LIMIT);
    if (!ag_wait_irq(base, AG_EDGE_LIMIT))
        r->failed |= BAD_IRQ;
    r->promotion_ack = ack(&ai[AI_STATUS], r->epoch);
    r->promotion_mi_after = *mi;

    if (!fifo_matches(&r->offers[0].after, BUSY) || !fifo_matches(&r->offers[1].after, BUSY | FULL))
        r->failed |= BAD_QUEUE;
    if (!(r->admission_mi & MI_AI) || (r->admission_mi_after & MI_AI) ||
        !(r->later.mi & MI_AI) || (r->promotion_mi_after & MI_AI))
        r->failed |= BAD_IRQ;
    if (!r->edge.negative.hi || !r->edge.positive.hi || !fifo_matches(&r->later, BUSY) ||
        r->later.length > lengths[1] ||
        r->later.count.lo - r->offers[0].count.hi < AG_LATER ||
        r->later.count.hi - r->offers[0].count.hi > AG_LATER + 512)
        r->failed |= BAD_PHASE;
    if (r->mode ? (!ag_peer_live(&r->before) || !ag_peer_live(&r->after)) :
        ((r->before.sp & 0xfu) != 1 || (r->after.sp & 0xfu) != 1 ||
         ((r->before.status | r->after.status) & DPC_BUSY) ||
         ((r->before.mi | r->after.mi) & (MI_DP | AG_MI_SP))))
        r->failed |= AG_GRAPHICS_BUSY;
    ag_finish_graphics(r, base);
    if (!drain_audio()) {
        r->failed |= BAD_TIMEOUT;
        return false;
    }
    r->drained = sample(r->epoch);
    if (!idle(&r->drained) || (r->drained.mi & MI_AI))
        r->failed |= BAD_AUDIO;
    return true;
}

AG_CODE static void ag_check_pairs(void)
{
    for (unsigned v = 0; v < AG_VISITS; ++v)
        for (unsigned tap = 0; tap < AG_TAPS; ++tap) {
            const struct ag_trial *const a = &ag_report.trials[v][tap][AG_ACTIVE];
            const struct ag_trial *const b = &ag_report.trials[v][tap][AG_IDLE];
            for (unsigned i = 0; i < 2; ++i) {
                const struct offer *const x = &a->offers[i], *const y = &b->offers[i];
                if (x->address != y->address || x->length != y->length ||
                    (x->after.beam & 0x3fe) != (y->after.beam & 0x3fe) ||
                    x->count.lo > y->count.hi + (b->anchor[1].hi - b->anchor[1].lo) ||
                    y->count.lo > x->count.hi + (a->anchor[1].hi - a->anchor[1].lo))
                    ag_report.failed |= AG_OPENING;
            }
            if ((a->later.beam & 0x3fe) != (b->later.beam & 0x3fe))
                ag_report.failed |= AG_OPENING;
        }
}

AG_CODE static void graphics_promotion(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (ai[AI_LEN] || (ai[AI_STATUS] & FULL)) {
        accu_skip(result, 1);
        return;
    }
    ag_saved_mask = *ag_mi_mask;
    if (!accu_probe_claim_rdp_sp_video(result))
        return;
    const bool claimed = accu_overlap_ai_claim(result);
    accu_on_cleanup(ag_restore);
    if (!claimed)
        return;

    ag_trace = (void *)(ACCU_SCRATCH(ag_trace) + ((uintptr_t)&ag_layout & 0x1fffu));
    memset(&ag_report, 0, sizeof ag_report);
    ag_report.magic = AG_MAGIC;
    ag_report.rows = AG_ROWS;
    ag_report.rate = DACRATE;
    ag_report.precision = PRECISION;
    ag_report.count_code = (uintptr_t)ACCU_SCRATCH(ai_graphics_code);
    ag_report.color = PhysicalAddr(ACCU_SCRATCH(ai_graphics_color) + AG_BORDER * 2);
    ag_report.depth = PhysicalAddr(ACCU_SCRATCH(ai_graphics_depth) + AG_BORDER * 2);
    ag_report.list = PhysicalAddr(ACCU_SCRATCH(ai_graphics_list));
    ag_report.release_age = AG_RELEASE;
    ag_report.open_age = AG_OPEN;
    ag_report.close_age = AG_CLOSE;
    ag_report.later_age = AG_LATER;
    ag_report.rounds = AG_RSP_ROUNDS;
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    ag_report.cpu_status = C0_STATUS();
    ag_report.mi_mask = *ag_mi_mask;
    ai[AI_RATE] = DACRATE;
    ai[AI_BITRATE] = PRECISION;
    ai[AI_CONTROL] = 1;
    if (!drain_audio() || !configure_video(report.vi)) {
        ag_report.failed = BAD_AUDIO | BAD_BEAM;
        goto done;
    }
    (void)ack(&ai[AI_STATUS], 0);
    prepare_pcm();
    memcpy(ag_report.vi, report.vi, sizeof ag_report.vi);
    memcpy(ag_report.sources, report.sources, sizeof ag_report.sources);
    data_cache_hit_writeback_invalidate(ACCU_SCRATCH(ai_graphics_color), ACCU_ai_graphics_color_BYTES);
    data_cache_hit_writeback_invalidate(ACCU_SCRATCH(ai_graphics_depth), ACCU_ai_graphics_depth_BYTES);
    ag_build_list();
    accu_install_code(ACCU_SCRATCH(ai_graphics_code), accu_ai_graphics_poll, AI_GRAPHICS_CODE_BYTES);
    for (unsigned v = 0; v < AG_VISITS; ++v)
        for (unsigned i = 0; i < AG_TAPS * AG_MODES; ++i) {
            const unsigned index = v ? AG_TAPS * AG_MODES - 1 - i : i;
            struct ag_trial *const r = &ag_report.trials[v][index / AG_MODES][index % AG_MODES];
            r->sequence = v * AG_TAPS * AG_MODES + i + 1;
            r->mode = index % AG_MODES;
            r->tap = index / AG_MODES;
            const bool complete = ag_measure(r);
            ag_report.failed |= r->failed;
            if (!complete)
                goto done;
            ++ag_report.completed;
        }
    ag_check_pairs();
done:
    if (ag_report.completed) {
        ag_report.guards = pcm_errors();
        if (ag_report.guards)
            ag_report.failed |= BAD_GUARD;
    }
    data_cache_hit_writeback(&ag_report, sizeof ag_report);
    accu_probe_capture(ACCU_AI_FIFO_PHASE, &ag_report, sizeof ag_report);
    accu_exact(result, ag_report.failed, 0);
}
