#include "rdp_terminal_burst_layout.h"

#define TERMINAL_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.86.terminal_burst")))
#define TERMINAL_CONST __attribute__((section(".rodata.accu64.after_scopes.final.86.terminal_burst")))

enum {
    TERMINAL_MAGIC = 0x54454231, /* TEB1 */
    TERMINAL_END_PAGE = PRESS_COMMAND + 0x1000, TERMINAL_BYTES = 0x1000,
    TERMINAL_DRAW_BYTES = 160, TERMINAL_TAIL_BYTES = 88, TERMINAL_DRAWS = 3,
    TERMINAL_DRAW_BACK = TERMINAL_DRAW_BYTES * TERMINAL_DRAWS + TERMINAL_TAIL_BYTES,
    TERMINAL_CURRENT = 0, TERMINAL_IRQ = 1, TERMINAL_OBSERVERS = 2,
    TERMINAL_TAIL_VARIANTS = 2, TERMINAL_VISITS = 2, TERMINAL_GUARD_WORDS = 4,
    TERMINAL_GUARD = 0x51a7b36c,
};
static const uint16_t terminal_offsets[] TERMINAL_CONST = {0x640, 0x648, 0x650, 0x6e0, 0x6e8, 0x6f0};
enum { TERMINAL_OFFSETS = sizeof terminal_offsets / sizeof *terminal_offsets,
       TERMINAL_ARMS = TERMINAL_OFFSETS * TERMINAL_TAIL_VARIANTS * TERMINAL_OBSERVERS,
       TERMINAL_RUNS = TERMINAL_VISITS * TERMINAL_ARMS };
struct terminal_shape { uint16_t x, y, w, h; };
static const struct terminal_shape terminal_shapes[TERMINAL_DRAWS] TERMINAL_CONST = {
    {16, 8, 96, 224}, {128, 8, 96, 224}, {240, 8, 64, 40},
};

struct terminal_event {
    uint32_t before_lo, before_hi, before, before_status;
    uint32_t lo, hi, value, status, status_hi, gate, before_status_hi;
    uint32_t before_status_any, before_status_all;
};
struct terminal_sample {
    uint32_t start, end, port, mask, target, previous, beam, edge_lo, edge_hi, offer_lo, offer_hi;
    uint32_t polls, used, beam_end_lo, beam_end, beam_end_hi, accepted_end, status, close, reserved;
    struct terminal_event events[TB_EVENTS];
};
struct terminal_row {
    uint32_t visit, phase, extra, observer, errors, bytes, command_hash, draw_hash;
    uint32_t color_hash, depth_hash, pixels, guards, ri_before, ri_after, sp_before, sp_after;
    uint32_t start, end, current, status, pending, ack, vi_control, vi_origin, vi_width, h_start, v_start;
    struct terminal_sample sample;
};
struct terminal_packet {
    uint32_t magic, version, completed, errors, count, stride, page, list_bytes;
    uint32_t sampler, live, color, depth, texture, scan, phase, age, step, limit, mode, draw_back;
    struct terminal_row rows[TERMINAL_RUNS];
};

#define terminal_report (*(struct terminal_packet *)ACCU_SCRATCH(probe_packet))
#define terminal_live (*(struct terminal_sample *)ACCU_SCRATCH(terminal_burst_live))
_Static_assert(sizeof terminal_report + 64 <= ACCU_probe_packet_BYTES &&
               offsetof(struct terminal_packet, rows) == 80 &&
               offsetof(struct terminal_row, sample) == 108 &&
               sizeof(struct terminal_sample) == TB_TRACE_BYTES &&
               sizeof(struct terminal_event) == TB_EVENT_BYTES &&
               offsetof(struct terminal_sample, target) == TB_TARGET &&
               offsetof(struct terminal_sample, edge_lo) == TB_EDGE_LO &&
               offsetof(struct terminal_sample, offer_lo) == TB_OFFER_LO &&
               offsetof(struct terminal_sample, used) == TB_USED &&
               offsetof(struct terminal_sample, beam_end_lo) == TB_BEAM_END &&
               offsetof(struct terminal_sample, accepted_end) == TB_FINAL &&
               offsetof(struct terminal_sample, events) == TB_TRACE,
               "TEB1 packet and assembly layout");
ACCU_SCRATCH_CHECK(terminal_burst_live, TB_TRACE_BYTES, 16);
ACCU_SCRATCH_BEFORE(cache_pressure_code, terminal_burst_live);
ACCU_SCRATCH_BEFORE(terminal_burst_live, probe_packet);
_Static_assert(((ACCU_SCRATCH_BASE + TB_TRACE_OFFSET) & 0x1fff) + TB_TRACE_BYTES < 0x1000 &&
               TB_CODE_BYTES <= ACCU_cache_pressure_code_BYTES &&
               TERMINAL_END_PAGE + 0x6f0 + 8 + TERMINAL_GUARD_WORDS * 4 < PRESS_PRIMER &&
               TERMINAL_END_PAGE + 0x640 - TERMINAL_BYTES > PRESS_COMMAND + TERMINAL_GUARD_WORDS * 4 &&
               TERMINAL_END_PAGE + 0x640 - TERMINAL_DRAW_BACK >= TERMINAL_END_PAGE,
               "TEB1 cached trace and command placements");
extern const uint32_t accu_terminal_burst_image[];

static TERMINAL_CODE void terminal_list(struct terminal_row *r, uint32_t start)
{
    uint32_t *const words = pressure_ram(start);
    r->bytes = TERMINAL_BYTES + r->extra * 8;
    memset(words, 0, r->bytes);
    uint32_t *const draws = words + (TERMINAL_BYTES - TERMINAL_DRAW_BACK) / 4;
    for (unsigned i = 0; i < TERMINAL_DRAWS; ++i) {
        const struct terminal_shape *const shape = &terminal_shapes[i];
        uint32_t *const tri = draws + i * TERMINAL_DRAW_BYTES / 4;
        const unsigned bottom = (shape->y + shape->h) * 4;
        tri[0] = 0x0e800000 | bottom;
        tri[1] = (bottom << 16) | (shape->y * 4);
        tri[2] = tri[6] = (shape->x + shape->w) << 16;
        tri[4] = shape->x << 16;
        tri[8] = 0x00f00000;
        tri[9] = 0x000000ff;
        tri[25] = 0x00010000;
    }
    words[r->bytes / 4 - 2] = 0xe9000000;
    for (unsigned i = 0; i < TERMINAL_GUARD_WORDS; ++i) {
        words[-1 - (int)i] = TERMINAL_GUARD + i;
        words[r->bytes / 4 + i] = TERMINAL_GUARD - i;
    }
    r->command_hash = hash(words, r->bytes / 4);
    r->draw_hash = hash(draws, TERMINAL_DRAWS * TERMINAL_DRAW_BYTES / 4);
    data_cache_hit_writeback(words - TERMINAL_GUARD_WORDS, r->bytes + TERMINAL_GUARD_WORDS * 8);
    fence();
}

static TERMINAL_CODE void terminal_surface(struct terminal_row *r, uint32_t start)
{
    const volatile uint16_t *const color = UncachedAddr(pressure_ram(PRESS_COLOR - 32));
    const volatile uint16_t *const depth = UncachedAddr(pressure_ram(PRESS_DEPTH - 32));
    for (unsigned i = 0; i < 16; ++i) {
        r->guards += color[i] != GUARD || depth[i] != GUARD;
        r->guards += color[PRESS_PIXELS + 16 + i] != GUARD || depth[PRESS_PIXELS + 16 + i] != GUARD;
    }
    for (unsigned y = 0; y < PRESS_HEIGHT; ++y) {
        const bool long_row = y - terminal_shapes[0].y < terminal_shapes[0].h;
        const bool short_row = y - terminal_shapes[2].y < terminal_shapes[2].h;
        for (unsigned x = 0; x < PRESS_WIDTH; ++x) {
            const unsigned i = 16 + y * PRESS_WIDTH + x;
            const bool inside = (long_row && (x - terminal_shapes[0].x < terminal_shapes[0].w ||
                                              x - terminal_shapes[1].x < terminal_shapes[1].w)) ||
                                (short_row && x - terminal_shapes[2].x < terminal_shapes[2].w);
            const bool painted = color[i] != BG;
            if (painted != inside || depth[i] != FAR_Z)
                r->errors |= BAD_RENDER;
            r->pixels += painted;
        }
    }
    r->color_hash = hash(UncachedAddr(pressure_ram(PRESS_COLOR)), PRESS_PIXELS / 2);
    r->depth_hash = hash(UncachedAddr(pressure_ram(PRESS_DEPTH)), PRESS_PIXELS / 2);
    const volatile uint32_t *const commands = UncachedAddr(pressure_ram(start));
    for (unsigned i = 0; i < TERMINAL_GUARD_WORDS; ++i) {
        r->guards += commands[-1 - (int)i] != TERMINAL_GUARD + i;
        r->guards += commands[r->bytes / 4 + i] != TERMINAL_GUARD - i;
    }
    if (r->guards || hash(commands, r->bytes / 4) != r->command_hash)
        r->errors |= BAD_RENDER;
}

static TERMINAL_CODE void terminal_launch(struct terminal_row *r, uint32_t start)
{
    const bool irq = r->observer == TERMINAL_IRQ;
    const uint32_t end = start + r->bytes;
    /* The observed events are the only live output. The caller already
       cleared the retained row and copies only the events this visit used. */
    memset(&terminal_live, 0, offsetof(struct terminal_sample, events));
    terminal_live.start = start;
    terminal_live.end = end;
    terminal_live.port = irq ? 0xa4300008 : 0xa4100008;
    terminal_live.mask = irq ? MI_DP : 0xffffff;
    terminal_live.target = irq ? MI_DP : end;
    r->ri_before = *(const volatile uint32_t *)FOOTPRINT_RI;
    r->sp_before = *sp;
    ((void (*)(struct terminal_sample *))(uintptr_t)ACCU_SCRATCH(cache_pressure_code))(&terminal_live);
    const unsigned used = terminal_live.used;
    if (used > TB_EVENTS) {
        r->errors |= BAD_DMA;
        return;
    }
    memcpy(&r->sample, &terminal_live, offsetof(struct terminal_sample, events) +
           used * sizeof(struct terminal_event));
    const struct terminal_sample *const s = &r->sample;
    if (!s->offer_hi || (s->previous & 0x3fe) != PRESS_BEAM - 2 || (s->beam & 0x3fe) != PRESS_BEAM ||
        s->edge_hi - s->edge_lo >= 128 || s->offer_lo - s->edge_hi < PRESS_LAUNCH ||
        s->offer_lo - s->edge_hi >= PRESS_LAUNCH + 32 || s->offer_hi - s->offer_lo >= 64)
        r->errors |= BAD_PHASE;
    if (!used || !s->polls || s->accepted_end != end ||
        (s->events[used - 1].value & s->mask) != s->target) {
        r->errors |= irq ? BAD_IRQ : BAD_DMA;
        return;
    }
    for (unsigned i = 0; i < used; ++i) {
        const struct terminal_event *const e = &s->events[i];
        const uint32_t value = e->value & s->mask;
        if (e->lo - s->offer_hi >= TB_LIMIT || e->hi - e->lo >= TB_LIMIT ||
            e->status_hi - e->hi >= TB_LIMIT ||
            (i && (e->before_lo - s->events[i - 1].lo >= TB_LIMIT ||
                   e->before_hi - e->before_lo >= TB_LIMIT ||
                   e->before_status_hi - e->before_hi >= TB_LIMIT ||
                   e->lo - e->before_status_hi >= TB_LIMIT)) ||
            (i && (e->before & s->mask) != (s->events[i - 1].value & s->mask)) ||
            (i && ((e->before_status | s->events[i - 1].status) & ~e->before_status_any)) ||
            (i && (e->before_status_all & ~(e->before_status & s->events[i - 1].status))) ||
            (!irq && (value < start || value > end || (value & 7) ||
                      (i && value < (e->before & s->mask)))))
            r->errors |= BAD_DMA;
    }
}

static TERMINAL_CODE void terminal_trial(struct terminal_row *r)
{
    const uint32_t start = TERMINAL_END_PAGE + terminal_offsets[r->phase] - TERMINAL_BYTES;
    if (!quiet() || !pressure_prime(false)) {
        r->errors |= BAD_SETUP;
        return;
    }
    terminal_list(r, start);
    terminal_launch(r, start);
    if (!accu_rdp_wait_dp()) {
        r->errors |= BAD_IRQ;
        return;
    }
    r->start = dp[0];
    r->end = dp[1];
    r->current = dp[2];
    r->status = dp[3];
    r->pending = *mi;
    *mi_mode = 0x800;
    fence();
    r->ack = *mi;
    r->ri_after = *(const volatile uint32_t *)FOOTPRINT_RI;
    r->sp_after = *sp;
    r->vi_control = vi[0];
    r->vi_origin = vi[1];
    r->vi_width = vi[2];
    r->h_start = vi[9];
    r->v_start = vi[10];
    if (r->start != start || r->end != start + r->bytes || r->current != r->end ||
        r->status & DPC_IDLE_MASK || !(r->pending & MI_DP) || r->ack & MI_DP || !quiet() ||
        r->vi_control != VI_CONTROL || r->vi_origin != PRESS_SCAN ||
        r->vi_width != PRESS_WIDTH || r->h_start != H_OPEN || r->v_start != V_WINDOW)
        r->errors |= BAD_ORDER;
    terminal_surface(r, start);
}

static TERMINAL_CODE void raster_terminal_burst(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_rdp_video(result))
        return;
    struct terminal_packet *const p = &terminal_report;
    memset(p, 0, sizeof *p);
    p->magic = TERMINAL_MAGIC;
    p->version = 1;
    p->count = TERMINAL_RUNS;
    p->stride = sizeof(struct terminal_row);
    p->page = TERMINAL_END_PAGE;
    p->list_bytes = TERMINAL_BYTES;
    p->sampler = PhysicalAddr(ACCU_SCRATCH(cache_pressure_code));
    p->live = PhysicalAddr(ACCU_SCRATCH(terminal_burst_live));
    p->color = PRESS_COLOR;
    p->depth = PRESS_DEPTH;
    p->texture = PRESS_TEXTURE;
    p->scan = PRESS_SCAN;
    p->phase = PRESS_BEAM;
    p->age = PRESS_LAUNCH;
    p->step = TB_STEP;
    p->limit = TB_LIMIT;
    p->mode = 0x005041c8;
    p->draw_back = TERMINAL_DRAW_BACK;
    const uint32_t status = C0_STATUS();
    C0_WRITE_STATUS(status & ~1u);
    uint32_t *const tex = pressure_ram(PRESS_TEXTURE);
    uint32_t *const scan = pressure_ram(PRESS_SCAN);
    for (unsigned i = 0; i < 16; ++i)
        tex[i] = 0xd687d687;
    for (unsigned i = 0; i < PRESS_PIXELS / 2; ++i)
        scan[i] = 0x39cf39cf;
    data_cache_hit_writeback(tex, 64);
    data_cache_hit_writeback(scan, PRESS_PIXELS * 2);
    fence();
    if (!texture_scanout_video(PRESS_SCAN, H_OPEN)) {
        p->errors = BAD_SETUP;
        goto done;
    }
    accu_install_code(ACCU_SCRATCH(cache_pressure_code), accu_terminal_burst_image, TB_CODE_BYTES);
    const struct terminal_row *reference[TERMINAL_TAIL_VARIANTS] = {NULL};
    for (unsigned visit = 0; visit < TERMINAL_VISITS; ++visit) {
        for (unsigned i = 0; i < TERMINAL_ARMS; ++i) {
            const unsigned arm = visit ? TERMINAL_ARMS - 1 - i : i;
            struct terminal_row *const r = &p->rows[p->completed];
            r->visit = visit;
            r->phase = arm / (TERMINAL_TAIL_VARIANTS * TERMINAL_OBSERVERS);
            r->extra = arm / TERMINAL_OBSERVERS % TERMINAL_TAIL_VARIANTS;
            r->observer = arm % TERMINAL_OBSERVERS;
            terminal_trial(r);
            const struct terminal_row *const q = reference[r->extra];
            if (q && (r->command_hash != q->command_hash || r->draw_hash != q->draw_hash ||
                      r->color_hash != q->color_hash || r->depth_hash != q->depth_hash))
                r->errors |= BAD_PAIR;
            if (p->completed && r->draw_hash != p->rows[0].draw_hash)
                r->errors |= BAD_PAIR;
            if (!r->errors && !q)
                reference[r->extra] = r;
            p->errors |= r->errors;
            ++p->completed;
            if (r->errors & (BAD_SETUP | BAD_IRQ))
                goto done;
        }
    }
    if (reference[0] && reference[1] &&
        (reference[0]->color_hash != reference[1]->color_hash || reference[0]->depth_hash != reference[1]->depth_hash))
        p->errors |= BAD_PAIR;
done:
    C0_WRITE_STATUS(status);
    accu_probe_capture(ACCU_RDP_SECOND_YIELD_PUBLICATION, p,
                       offsetof(struct terminal_packet, rows) + p->completed * sizeof(struct terminal_row));
    accu_exact(result, p->errors, 0);
}

#undef TERMINAL_CODE
#undef TERMINAL_CONST
