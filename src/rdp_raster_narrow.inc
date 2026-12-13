#include "rdp_narrow_offer.h"

#define NARROW_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.4.raster_narrow")))
#define NARROW_CONST __attribute__((section(".rodata.accu64.after_scopes.final.4.raster_narrow")))

enum {
    NARROW_MAGIC = 0x544e5a31, /* TNZ1 */
    NARROW_BORDER = 16, NARROW_REVERSE = 32,
    NARROW_PHASE_BORDER = 8, NARROW_FIRST_POLL = 2, NARROW_LAST_POLL = 8,
    NARROW_GROUPS = 32, NARROW_SHAPES = 6, NARROW_SHAPE_SHIFT = 8,
    NARROW_BASE_ARMS = NARROW_SHAPES * 32, NARROW_ARMS = NARROW_BASE_ARMS + 2 * 16,
    NARROW_LIVE_OFFSET = 0x22000, NARROW_OFFERS = 16,
    OFFER_PIXEL = 4, OFFER_LATE = 8, OFFER_EARLY_AGE = 3072, OFFER_LATE_AGE = 12288,

};
static const struct footprint narrow_shapes[NARROW_SHAPES] NARROW_CONST = {
    {4, 32}, {8, 32}, {16, 32}, {32, 32}, {RASTER_NARROW_WIDTH, RASTER_NARROW_ROWS}, {16, 64},
};

struct narrow_boundary {
    struct footprint_result run;
    struct narrow_offer_sample offer;
    uint32_t final_pixel;
};

struct narrow_packet {
    uint32_t magic, version, completed, errors, count, stride, command, scan, texture, sampler;
    uint32_t phase, age, step, cut1, cut2;
    struct footprint_result runs[VISITS][NARROW_ARMS];
    struct narrow_boundary boundary[VISITS][NARROW_OFFERS];
};
#define narrow_report (*(struct narrow_packet *)ACCU_SCRATCH(probe_packet))
#define narrow_live (*(struct footprint_sample *)(ACCU_SCRATCH(probe_packet) + NARROW_LIVE_OFFSET))
#define offer_live (*(struct narrow_offer_sample *)(ACCU_SCRATCH(probe_packet) + NARROW_LIVE_OFFSET))
_Static_assert(sizeof(struct narrow_offer_sample) == NARROW_OFFER_SAMPLE_BYTES &&
               offsetof(struct narrow_offer_sample, cut) == NARROW_OFFER_CUT &&
               offsetof(struct narrow_offer_sample, pre) == NARROW_OFFER_PRE &&
               offsetof(struct narrow_offer_sample, extension_lo) == NARROW_OFFER_EXTENSION &&
               sizeof(struct narrow_boundary) == 416 &&
               NARROW_OFFER_CODE_BYTES == ACCU_narrow_offer_code_BYTES,
               "Narrow offer observer follows the exported sample layout");
ACCU_SCRATCH_CHECK(narrow_offer_code, NARROW_OFFER_CODE_BYTES, 32);
_Static_assert(ACCU_narrow_offer_code_OFFSET + NARROW_OFFER_CODE_BYTES <= PRIMER_OFFSET,
               "Narrow offer sampler is disjoint from the primer");
_Static_assert(offsetof(struct narrow_packet, runs) == offsetof(struct footprint_packet, runs) &&
               sizeof narrow_report <= NARROW_LIVE_OFFSET &&
               NARROW_LIVE_OFFSET + sizeof offer_live <= ACCU_probe_packet_BYTES &&
               (NARROW_LIVE_OFFSET & 0x1fff) == (FOOTPRINT_LIVE_OFFSET & 0x1fff),
               "Narrow capture uses the same sampler data cache indices as TZF1");

extern const uint32_t accu_footprint_previous_line[], accu_footprint_target_line[];
extern const uint32_t accu_footprint_first_cut[], accu_footprint_second_cut_branch[];
extern const uint32_t accu_footprint_last_cut_guard[];

static NARROW_CODE bool narrow_install(unsigned phase)
{
    uint32_t image[FOOTPRINT_CODE_BYTES / 4];
    const struct { const uint32_t *word; unsigned old, value; } patches[] = {
        {accu_footprint_previous_line, RASTER_PHASE - 2, phase - 2},
        {accu_footprint_target_line, RASTER_PHASE, phase},
        {accu_footprint_first_cut, FOOTPRINT_CUT_1_POLL, NARROW_FIRST_POLL},
        {accu_footprint_second_cut_branch + 1, FOOTPRINT_CUT_2_POLL, NARROW_LAST_POLL},
        {accu_footprint_last_cut_guard, FOOTPRINT_CUT_2_POLL, NARROW_LAST_POLL},
    };
    memcpy(image, accu_raster_footprint_poll, sizeof image);
    for (unsigned i = 0; i < sizeof patches / sizeof *patches; ++i) {
        const unsigned word = patches[i].word - accu_raster_footprint_poll;
        if (word >= sizeof image / sizeof *image || (image[word] & 0xffff) != patches[i].old)
            return false;
        image[word] = (image[word] & 0xffff0000) | patches[i].value;
    }
    accu_install_code(ACCU_SCRATCH(raster_footprint_code), image, sizeof image);
    return true;
}

static NARROW_CODE void narrow_group(uint32_t *dst, unsigned width, unsigned top, unsigned bottom, unsigned round)
{
    const uint32_t right = (X + width) << 16;
    const uint32_t end_y = bottom * 4;
    const uint32_t group[GROUP_WORDS] = {
        [0] = 0xe7000000,
        [2] = 0x0f800000 | end_y, [3] = (end_y << 16) | (top * 4),
        [4] = right, [6] = X << 16, [8] = right,
        [10] = 0x00f00000, [11] = 0x000000ff,
        [27] = 0x40000000, [42] = (0x5900 - round * 0x40) << 16,
    };
    memcpy(dst, group, sizeof group);
}

static NARROW_CODE void narrow_stage(struct footprint_result *r, bool bands)
{
    for (unsigned i = 0; i < r->groups; ++i) {
        const unsigned height = bands ? r->rows / 2 : r->rows;
        const unsigned band = bands ? (i & 1) ^ !!(r->arm & NARROW_REVERSE) : 0;
        const unsigned top = Y + band * height;
        narrow_group(COMMANDS + i * GROUP_WORDS, r->width, top, top + height, bands ? i / 2 : i);
    }
    const unsigned draw_words = r->groups * GROUP_WORDS;
    COMMANDS[draw_words] = 0xe9000000;
    COMMANDS[draw_words + 1] = 0;
    data_cache_hit_writeback(COMMANDS, (draw_words + 2) * 4);
    r->sample.endpoints.start = PhysicalAddr(COMMANDS);
    r->sample.endpoints.end = r->sample.endpoints.start + (draw_words + 2) * 4;
    r->command_hash = hash(UncachedAddr(COMMANDS), draw_words + 2);
    r->prefix_hash = hash(UncachedAddr(COMMANDS), draw_words);
    fence();
}

static NARROW_CODE bool narrow_begin(struct footprint_result *r)
{
    if (!quiet() || !video(r->h_start) || !footprint_prime(r)) {
        r->errors |= BAD_SETUP;
        return false;
    }
    return true;
}

static NARROW_CODE void narrow_settled_state(struct footprint_result *r)
{
    const struct raster_sample *const s = &r->sample.endpoints;
    r->ri_after = *(const volatile uint32_t *)FOOTPRINT_RI;
    r->final_start = dp[0];
    r->final_end = dp[1];
    r->final_current = dp[2];
    r->status = dp[3];
    *mi_mode = 0x800;
    fence();
    r->mi_after_ack = *mi;
    r->sp = *sp;
    r->ai_len = ai[1];
    r->ai_status = ai[3];
    r->pi = *pi;
    r->si = *si;
    r->final_beam = vi[4];
    r->vi_control = vi[0];
    r->vi_origin = vi[1];
    r->final_h_start = vi[9];
    r->final_v_start = vi[10];
    r->texture_hash = hash((const uint32_t *)(0xa0000000u | FOOTPRINT_TEXELS), 4);
    if (r->vi_control != VI_CONTROL || r->vi_origin != PhysicalAddr(SCAN) ||
        r->final_h_start != r->h_start || r->final_v_start != V_WINDOW ||
        !(r->ri_before & r->ri_after & 0x20000))
        r->errors |= BAD_PHASE;
    if (!s->cursor_hi || s->cursor_hi - s->offer_hi >= FOOTPRINT_LIMIT || s->current != s->end ||
        r->final_start != s->start || r->final_end != s->end || r->final_current != s->end ||
        (r->status & DPC_IDLE_MASK) || !quiet())
        r->errors |= BAD_DMA;
    if (!s->irq_hi || !(s->mi & MI_DP) || r->mi_after_ack & MI_DP ||
        s->irq_hi - s->offer_hi >= FOOTPRINT_LIMIT)
        r->errors |= BAD_IRQ;
}

static NARROW_CODE void narrow_settled(struct footprint_result *r)
{
    narrow_settled_state(r);
    if (!(r->errors & (BAD_DMA | BAD_IRQ)))
        footprint_render(r);
}

static NARROW_CODE void narrow_observe(struct footprint_result *r, unsigned phase)
{
    r->ri_before = *(const volatile uint32_t *)FOOTPRINT_RI;
    narrow_live = r->sample;
    ((void (*)(struct footprint_sample *))(uintptr_t)RASTER_CODE)(&narrow_live);
    r->sample = narrow_live;
    struct raster_sample *const s = &r->sample.endpoints;
    if (s->cursor_hi && !s->cursor_lo)
        s->cursor_lo = s->offer_lo;
    if (s->irq_hi && !s->irq_lo)
        s->irq_lo = s->offer_lo;
    if ((s->previous & 0x3fe) != phase - 2 || (s->line & 0x3fe) != phase ||
        (s->beam & 0x3fe) != phase || s->edge_hi - s->edge_lo >= 128 ||
        s->offer_lo - s->edge_hi < RASTER_AGE || s->offer_lo - s->edge_hi >= RASTER_AGE + 64 ||
        s->offer_hi - s->offer_lo >= 64 || s->polls < NARROW_LAST_POLL)
        r->errors |= BAD_PHASE;
    for (unsigned i = 0; i < 2; ++i) {
        const struct footprint_cut *const c = &r->sample.cuts[i];
        const unsigned age = (i ? NARROW_LAST_POLL : NARROW_FIRST_POLL) * RASTER_STEP;
        if (c->lo - s->offer_hi < age || c->lo - s->offer_hi >= age + 64 ||
            c->hi - c->lo >= RASTER_STEP || c->mi_hi - c->hi >= RASTER_STEP)
            r->errors |= BAD_PHASE;
        if (c->current < s->start || c->current > s->end || c->current & 7 ||
            (i && c->current < r->sample.cuts[i - 1].current))
            r->errors |= BAD_DMA;
    }
}

static NARROW_CODE void narrow_run(struct footprint_result *r, unsigned phase)
{
    if (!narrow_begin(r))
        return;
    narrow_stage(r, true);
    narrow_observe(r, phase);
    narrow_settled(r);
}

static NARROW_CODE unsigned narrow_arm(unsigned i)
{
    if (i >= NARROW_BASE_ARMS) {
        const unsigned n = i - NARROW_BASE_ARMS;
        return (n / 16 * 3 << NARROW_SHAPE_SHIFT) | SPLIT |
               (n & VISIBLE) | ((n & 6) << 1) | ((n & 8) << 2);
    }
    const unsigned n = i % 32;
    return (i / 32 << NARROW_SHAPE_SHIFT) | (n & VISIBLE) | ((n & 30) << 1);
}

static NARROW_CODE void narrow_check_pairs(void)
{
    for (unsigned v = 0; v < VISITS; ++v)
        for (unsigned i = 0; i < NARROW_ARMS; ++i) {
            struct footprint_result *const r = &narrow_report.runs[v][i];
            const unsigned shape = r->arm >> NARROW_SHAPE_SHIFT;
            const unsigned reverse = !!(r->arm & NARROW_REVERSE) * 16;
            const unsigned mode_clear = (r->arm & (INTERPENETRATING | REJECT)) >> 1;
            const struct footprint_result *const geometry = &narrow_report.runs[0][shape * 32 + reverse];
            const struct footprint_result *const final = &narrow_report.runs[0][shape * 32 + mode_clear];
            const struct footprint_result *const partner = &narrow_report.runs[v][i ^ 1];
            const struct raster_sample *const s = &r->sample.endpoints, *const p = &partner->sample.endpoints;
            const struct count_window a = {s->offer_lo - s->edge_hi, s->offer_hi - s->edge_lo};
            const struct count_window b = {p->offer_lo - p->edge_hi, p->offer_hi - p->edge_lo};
            if (r->command_hash != geometry->command_hash || r->prefix_hash != geometry->prefix_hash ||
                r->color_hash != final->color_hash || r->depth_hash != final->depth_hash ||
                r->texture_hash != final->texture_hash || !overlaps(a, b))
                r->errors |= BAD_PAIR;
            narrow_report.errors |= r->errors;
        }
}

static NARROW_CODE void narrow_seed(void)
{
    const uint32_t tile[] = {0xc63f2953, 0xf0595617, 0x0c7f7ba9, 0xe1b1855d};
    uint32_t *const texture = (void *)(0x80000000u | FOOTPRINT_TEXELS);
    memcpy(texture, tile, sizeof tile);
    data_cache_hit_writeback(texture, sizeof tile);
    data_cache_hit_writeback_invalidate(SCAN, SCAN_WORDS * 4);
    volatile uint32_t *const scan = UncachedAddr(SCAN);
    for (unsigned i = 0; i < SCAN_WORDS; ++i)
        scan[i] = (i / 160 & 16) ? 0x6329294bu : 0x20d93defu;
}

static NARROW_CODE bool narrow_offer_install(bool split)
{
    uint32_t image[NARROW_OFFER_CODE_BYTES / 4];
    const unsigned offer = accu_narrow_offer_store - accu_narrow_offer_poll;
    if (offer >= sizeof image / sizeof *image || accu_narrow_offer_poll[offer] != 0xae710004u)
        return false;
    memcpy(image, accu_narrow_offer_poll, sizeof image);
    if (!split)
        image[offer] = 0x00000025u; /* or zero,zero,zero */
    accu_install_code(ACCU_SCRATCH(narrow_offer_code), image, sizeof image);
    return true;
}

static NARROW_CODE void narrow_offer_close(struct raster_sample *s, const struct narrow_offer_sample *o)
{
    /* The two sparse pre-extension samples also bound an early terminal
       cursor or MI.DP in the single-offer arm. Keep the post-offer polls raw. */
    const struct narrow_offer_cut *const cuts[] = {&o->cut, &o->pre};
    s->cursor_lo = s->irq_lo = s->offer_lo;
    for (unsigned i = 0; i < 2; ++i) {
        const struct narrow_offer_cut *const c = cuts[i];
        if (c->current != s->end)
            s->cursor_lo = c->lo;
        else if (i == 0 || cuts[0]->current != s->end)
            s->cursor_hi = c->hi;
        if (!(c->mi & MI_DP))
            s->irq_lo = c->lo;
        else if (i == 0 || !(cuts[0]->mi & MI_DP))
            s->irq_hi = c->hi;
    }
    if (o->endpoints.cursor_lo)
        s->cursor_lo = o->endpoints.cursor_lo;
    if (o->endpoints.irq_lo)
        s->irq_lo = o->endpoints.irq_lo;
}

static NARROW_CODE void narrow_offer_run(struct narrow_boundary *b)
{
    struct footprint_result *const r = &b->run;
    if (!narrow_begin(r))
        return;
    narrow_stage(r, false);
    const bool split = r->arm & SPLIT;
    const unsigned tap_age = r->arm & OFFER_LATE ? OFFER_LATE_AGE : OFFER_EARLY_AGE;
    const uint32_t pixel = 0xa0000000u | (r->color + 2 * ((Y + r->rows - 1) * WIDTH + X + r->width / 2));
    struct raster_sample *const s = &r->sample.endpoints;
    r->ri_before = *(const volatile uint32_t *)FOOTPRINT_RI;
    offer_live = (struct narrow_offer_sample){
        .endpoints = *s, .first_end = s->end - (split ? 8 : 0), .tap_age = tap_age,
        .pixel_address = r->arm & OFFER_PIXEL ? pixel : 0,
    };
    ((void (*)(struct narrow_offer_sample *))(uintptr_t)RASTER_CODE)(&offer_live);
    b->offer = offer_live;
    const struct narrow_offer_sample *const o = &b->offer;
    *s = o->endpoints;
    narrow_offer_close(s, o);
    if ((s->previous & 0x3fe) != RASTER_PHASE - 2 || (s->line & 0x3fe) != RASTER_PHASE ||
        (s->beam & 0x3fe) != RASTER_PHASE || s->edge_hi - s->edge_lo >= 128 ||
        s->offer_lo - s->edge_hi < RASTER_AGE || s->offer_lo - s->edge_hi >= RASTER_AGE + 64 ||
        s->offer_hi - s->offer_lo >= 64 ||
        o->cut.lo - s->offer_hi < tap_age || o->cut.lo - s->offer_hi >= tap_age + 64 ||
        o->cut.hi - o->cut.lo >= RASTER_STEP || o->pre.lo - s->offer_hi < NARROW_HANDOFF_AGE ||
        o->pre.lo - s->offer_hi >= NARROW_HANDOFF_AGE + 64 ||
        (int32_t)(o->pixel_lo - o->cut.hi) < 0 || (int32_t)(o->pixel_hi - o->pixel_lo) < 0 ||
        (int32_t)(o->extension_lo - o->pre.hi) < 0 || o->extension_hi - o->extension_lo >= 64)
        r->errors |= BAD_PHASE;
    if (o->cut.current < s->start || o->pre.current < o->cut.current || o->pre.current > o->first_end ||
        (o->cut.current | o->pre.current) & 7 || o->cut.end != o->first_end || o->pre.end != o->first_end)
        r->errors |= BAD_DMA;
    if ((split && ((o->cut.mi | o->pre.mi) & MI_DP)) || ((o->cut.mi & MI_DP) && !(o->pre.mi & MI_DP)))
        r->errors |= BAD_IRQ;
    narrow_settled(r);
    b->final_pixel = *(const volatile uint16_t *)(uintptr_t)pixel;
    if (b->final_pixel == BG || (o->pixel_address ? o->pixel != BG && o->pixel != b->final_pixel : o->pixel != 0))
        r->errors |= BAD_RENDER;
}

static NARROW_CODE void narrow_offers(void)
{
    for (unsigned v = 0; v < VISITS; ++v)
        for (unsigned i = 0; i < NARROW_OFFERS; ++i) {
            const unsigned a = v ? NARROW_OFFERS - 1 - i : i;
            if (!narrow_offer_install(a & SPLIT)) {
                narrow_report.errors |= BAD_SETUP;
                return;
            }
            struct narrow_boundary *const b = &narrow_report.boundary[v][a];
            b->run = (struct footprint_result){
                .sequence = v * NARROW_OFFERS + i + 1, .visit = v, .arm = a,
                .color = FOOTPRINT_COLOR + 2 * GUARDS, .depth = FOOTPRINT_DEPTH + 2 * GUARDS,
                .mode = footprint_modes[0], .clear = FAR_Z,
                .width = RASTER_WIDE_WIDTH, .rows = RASTER_WIDE_ROWS, .groups = 1,
                .h_start = a & VISIBLE ? H_OPEN : 0,
            };
            narrow_offer_run(b);
            narrow_report.errors |= b->run.errors;
            if (b->run.errors & (BAD_SETUP | BAD_DMA | BAD_IRQ))
                return;
        }
    const struct footprint_result *const ref = &narrow_report.boundary[0][0].run;
    for (unsigned v = 0; v < VISITS; ++v)
        for (unsigned a = 0; a < NARROW_OFFERS; ++a) {
            struct narrow_boundary *const b = &narrow_report.boundary[v][a];
            struct footprint_result *const r = &b->run;
            if (r->command_hash != ref->command_hash || r->prefix_hash != ref->prefix_hash ||
                r->color_hash != ref->color_hash || r->depth_hash != ref->depth_hash ||
                r->texture_hash != ref->texture_hash ||
                b->final_pixel != narrow_report.boundary[0][0].final_pixel)
                r->errors |= BAD_PAIR;
            narrow_report.errors |= r->errors;
        }
}

static NARROW_CODE void raster_narrow(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC || get_memory_size() != 0x800000) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_rdp_video(result))
        return;
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    memset(&narrow_report, 0, sizeof narrow_report);
    narrow_report.magic = NARROW_MAGIC;
    narrow_report.version = 1;
    narrow_report.count = NARROW_ARMS * VISITS;
    narrow_report.stride = sizeof(struct footprint_result);
    narrow_report.command = PhysicalAddr(COMMANDS);
    narrow_report.scan = PhysicalAddr(SCAN);
    narrow_report.texture = FOOTPRINT_TEXELS;
    narrow_report.sampler = RASTER_CODE;
    narrow_report.phase = RASTER_PHASE;
    narrow_report.age = RASTER_AGE;
    narrow_report.step = RASTER_STEP;
    narrow_report.cut1 = NARROW_FIRST_POLL * RASTER_STEP;
    narrow_report.cut2 = NARROW_LAST_POLL * RASTER_STEP;

    narrow_seed();
    unsigned installed_phase = 0;
    for (unsigned v = 0; v < VISITS; ++v)
        for (unsigned i = 0; i < NARROW_ARMS; ++i) {
            const unsigned index = v ? NARROW_ARMS - 1 - i : i;
            const unsigned arm = narrow_arm(index);
            const unsigned phase = arm & NARROW_BORDER ? NARROW_PHASE_BORDER : RASTER_PHASE;
            if (phase != installed_phase && !narrow_install(phase)) {
                narrow_report.errors |= BAD_SETUP;
                goto finished;
            }
            installed_phase = phase;
            const struct footprint *const shape = &narrow_shapes[arm >> NARROW_SHAPE_SHIFT];
            struct footprint_result *const r = &narrow_report.runs[v][index];
            *r = (struct footprint_result){
                .sequence = v * NARROW_ARMS + i + 1, .visit = v, .arm = arm,
                .color = FOOTPRINT_COLOR + 2 * GUARDS,
                .depth = FOOTPRINT_DEPTH + 2 * GUARDS + (arm & SPLIT ? FOOTPRINT_REGION : 0),
                .mode = footprint_modes[!!(arm & INTERPENETRATING)],
                .clear = arm & REJECT ? FOOTPRINT_DEPTH_CLEAR : FAR_Z,
                .width = shape->width, .rows = shape->rows, .groups = NARROW_GROUPS,
                .h_start = arm & VISIBLE ? H_OPEN : 0,
            };
            narrow_run(r, phase);
            narrow_report.errors |= r->errors;
            ++narrow_report.completed;
            if (r->errors & (BAD_SETUP | BAD_DMA | BAD_IRQ))
                goto finished;
        }
    narrow_check_pairs();
    if (!narrow_report.errors)
        narrow_offers();
finished:
    data_cache_hit_writeback(&narrow_report, sizeof narrow_report);
    accu_probe_capture(ACCU_RDP_SECOND_YIELD_PUBLICATION, &narrow_report, sizeof narrow_report);
    accu_exact(result, narrow_report.errors, 0);
}
