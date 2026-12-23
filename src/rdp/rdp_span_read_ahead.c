#define QDR_STOP_AGE 16000
#include "probe_capture.h"
#include "probe_devices.h"
#include "rdp_queued_refill_sample.h"
#include "rdp_test.h"
#include "rdp_vi.h"
#include "scratch_code.h"
#include "test_policy.h"

#include <rdk.h>
#include <stddef.h>
#include <string.h>

enum {
    ID = 1598, FULL = 1, MAGIC = 0x53524131, /* SRA1 */
    WIDTH = 320, HEIGHT = 64, Y = 8, TRI_ROWS = 48,
    X = 16, MARK_X = X + 8, FIRST_ROW = 23, MARKERS = 3,
    BG = 0x296b, REPLACE = 0x03ff, Z = 0xfffc, GUARD = 0x38e7,
    START = 0x500000, PRIMER = 0x506000, COLOR = 0x508000,
    TEXTURE = 0x555000, SCAN = 0x560000, DEPTH = 0x730000,
    WORDS = 42, END = START + WORDS * 4, IDLE_DPC = 0x772,
    BLEND = 0x005045c8, EARLY = 96, LATE = 13600, EDGE_POLL_AGE = 32,
    BAD_SETUP = 1, BAD_DP = 2, BAD_WINDOW = 4, BAD_SURFACE = 8, BAD_CONTROL = 16,
};
#define PIXELS (WIDTH * HEIGHT)
#define WORD(pixel) ((pixel) * 0x10001u)
#define LEN(array) (sizeof(array) / sizeof(*(array)))
#define CODE ACCU_SCRATCH(cache_pressure_code)
#define LIVE (*(struct clock *)ACCU_SCRATCH(isolated_fill_live))
#define PACKET (*(struct packet *)ACCU_SCRATCH(probe_packet))
#define CODE_PC(image, symbol) ((uintptr_t)CODE + 4 * ((symbol) - (image)))

static const uint8_t widths[] = {48, 96};
/* Programming Manual §12.2.3 and US6239810B1 (memory interface 512)
 * describe destination prefetch and later writeback. Separate store and
 * load visits leave the relative timing of those events to the console. */
static const uint16_t stores[2][MARKERS][7] = {
    {{2200, 2260, 2300, 2350, 2390, 2440, 2500},
     {2350, 2390, 2440, 2500, 2532, 2564, 2600},
     {2500, 2528, 2560, 2600, 2632, 2664, 2700}},
    {{3600, 3680, 3760, 3840, 3900, 3960, 4100},
     {3900, 3980, 4030, 4100, 4148, 4192, 4256},
     {4100, 4148, 4200, 4256, 4288, 4320, 4352}},
};
static const uint16_t reads[2][MARKERS][4] = {
    {{2280, 2350, 2420, 2500}, {2420, 2500, 2560, 2650}, {2500, 2560, 2616, 2650}},
    {{3820, 3900, 3970, 4080}, {4080, 4128, 4192, 4288}, {4080, 4160, 4224, 4288}},
};
enum { DRY, PRESEED, LATE_STORE, CURRENT, IRQ, STORE, READ, STORE_READ };
enum { PER_MARK = 3, PER_WIDTH = 3,
       PER_VISIT = LEN(widths) * (MARKERS * (PER_MARK + LEN(stores[0][0]) + LEN(reads[0][0])) + PER_WIDTH),
       ROWS = 2 * PER_VISIT };
struct plan { uint16_t age; uint8_t shape, marker, kind; };
static const struct plan compact[] = {
    {4080, 1, 1, READ}, {EARLY, 1, 1, PRESEED}, {LATE, 1, 1, LATE_STORE},
    {3900, 1, 1, STORE}, {4100, 1, 1, STORE},
};

struct row {
    uint32_t visit, shape, marker, kind, gate, flags;
    uint32_t ri_pre, ri_post, vi_post, sp_pre, sp_post, pc_pre, pc_post;
    uint32_t beam_prior, beam, edge_lo, edge_hi, offer_lo, offer_hi;
    struct cut prior, observed, follow;
    uint32_t post_sync, done, start, end, current, status, pending, ack;
    uint32_t value, neighbor, command_hash, color_hash, stable_hash, depth_hash, painted;
};
struct packet {
    uint32_t magic, version, count, complete, flags, stride, per_visit;
    uint32_t command, end, color, depth, texture, scan, code, bytes, offer_pc, store_pc, live;
    uint32_t pitch, height, x, first_row, vi[8], width[2];
    struct row rows[];
};

struct surface {
    uint32_t color, pixel;
    uint32_t *reference;
    uint32_t *witnesses;
    bool save_reference;
};

extern const uint32_t accu_span_code[], accu_span_end[], accu_span_offer[], accu_span_store[];
extern const uint32_t accu_horizontal_code[], accu_horizontal_end[], accu_horizontal_offer[], accu_horizontal_store[];
ACCU_SCRATCH_CHECK(cache_pressure_code, PRESS_CODE_BYTES, 32);
ACCU_SCRATCH_CHECK(isolated_fill_live, IF_LIVE_BYTES, 16);
ACCU_SCRATCH_BEFORE(cache_pressure_code, isolated_fill_live);
ACCU_SCRATCH_BEFORE(isolated_fill_live, probe_packet);
_Static_assert(offsetof(struct clock, first) == QDR_FIRST && sizeof(struct clock) == QDR_CLOCK_BYTES &&
               sizeof LIVE <= ACCU_isolated_fill_live_BYTES &&
               sizeof(struct row) == 172 && offsetof(struct packet, rows) == 128 &&
               sizeof PACKET + ROWS * sizeof(struct row) + 64 <= ACCU_probe_packet_BYTES, "Span read-ahead packet layout");
_Static_assert(END + 32 < PRIMER && PRIMER + 112 < COLOR - 32 &&
               COLOR + PIXELS * 2 + 32 < TEXTURE && TEXTURE + 128 < SCAN &&
               SCAN + WIDTH * 480 < DEPTH - 32 && !(MARK_X & 1) &&
               FIRST_ROW + MARKERS <= TRI_ROWS && MARK_X + 3 < X + 48,
               "The probe and neighbor lie inside both fixed color footprints");

static volatile uint32_t *const vi = (void *)0xa4400000;
static volatile const uint32_t *const ri = (void *)0xa4700010;
static volatile const uint32_t *const ai = (void *)0xa4500000;
static volatile const uint32_t *const pi = (void *)0xa4600010;
static volatile const uint32_t *const si = (void *)0xa4800018;
static volatile const uint32_t *const sp_pc = (void *)0xa4080000;

#define QDR_VARIABLE_DRAW_MODE
#define QDR_CONTROLLED_GEOMETRY
#include "rdp_queued_draw_common.inc"

static unsigned pixel_index(unsigned marker)
{
    return (Y + FIRST_ROW + marker) * WIDTH + MARK_X;
}

static bool quiet(void)
{
    return (*sp_status & 0xd) == 1 && !ai[1] && !(ai[3] & 0xc0000000u) && !((*pi | *si) & 3);
}

static uint32_t generate(unsigned width)
{
    uint32_t *const list = cached(START);
    triangle(list, X, width, 0x00f00000, 0x80);
    list[40] = 0xe9000000;
    list[41] = 0;
    list[-1] = list[WORDS] = WORD(GUARD);
    data_cache_hit_writeback(list - 1, (WORDS + 2) * 4);
    return hash(uncached(START), WORDS);
}

static bool writing(unsigned kind)
{
    return kind == STORE || kind == LATE_STORE || kind == STORE_READ;
}

static void inspect(struct row *r, const struct surface *s)
{
    const volatile uint32_t *const list = uncached(START);
    uint32_t *const color_base = cached(s->color - 32);
    uint32_t *const depth_base = cached(DEPTH - 32);
    /* Only settled visits reach this verifier. Read whole cache lines to
       finish before the next launch edge, after discarding any old tags. */
    const unsigned shift = s->color - COLOR;
    data_cache_hit_invalidate(cached(COLOR - 32), PIXELS * 2 + 64 + (shift ? 16 : 0));
    data_cache_hit_invalidate(depth_base, PIXELS * 2 + 64);
    const volatile uint32_t *const color = color_base + 8, *const depth = depth_base + 8;
    const unsigned marker = s->pixel / 2, width = widths[r->shape];
    uint32_t hc = 2166136261u, hz = hc, hs = hc;
    bool valid = list[-1] == WORD(GUARD) && list[WORDS] == WORD(GUARD) && hash(list, WORDS) == r->command_hash;
    for (unsigned i = 0; i < 8; ++i)
        valid &= color_base[i] == WORD(GUARD) && color[PIXELS / 2 + i] == WORD(GUARD) &&
                 depth_base[i] == WORD(GUARD) && depth[PIXELS / 2 + i] == WORD(GUARD);

    for (unsigned y = 0; y < HEIGHT; ++y)
        for (unsigned x = 0; x < WIDTH; x += 2) {
            const unsigned i = (y * WIDTH + x) / 2;
            const uint32_t word = color[i];
            const uint32_t z = depth[i];
            const bool covered = y >= Y && y < Y + TRI_ROWS && x >= X && x < X + width;
            const unsigned painted = ((word >> 16) != BG) + ((word & 0xffffu) != BG);
            r->painted += painted;
            valid &= painted == 2u * covered && z == WORD(Z);
            hc = (hc ^ word) * 16777619u;
            if (i != marker)
                hs = (hs ^ word) * 16777619u;
            hz = (hz ^ z) * 16777619u;
            if (covered && s->reference) {
                const unsigned j = ((y - Y) * width + (x - X)) / 2;
                if (s->save_reference)
                    s->reference[j] = word;
                else if (i != marker || (!writing(r->kind) && r->kind != PRESEED))
                    valid &= word == s->reference[j];
            }
        }
    r->value = color[marker];
    r->neighbor = color[marker + 1];
    r->color_hash = hc;
    r->stable_hash = hs;
    r->depth_hash = hz;
    if (s->witnesses) {
        s->witnesses[0] = color[marker - 1];
        s->witnesses[1] = color_base[0];
        s->witnesses[2] = color[PIXELS / 2];
        s->witnesses[3] = depth_base[0];
        s->witnesses[4] = depth[PIXELS / 2];
    }

    if (!valid || r->painted != widths[r->shape] * TRI_ROWS)
        r->flags |= BAD_SURFACE;
}

static void capture(struct row *r, const struct surface *s)
{
    if (!quiet()) {
        r->flags |= BAD_SETUP;
        return;
    }
    fill_surface(s->color, BG);
    fill_surface(DEPTH, Z);
    if (r->kind == PRESEED) {
        volatile uint32_t *const word = uncached(s->color + 2 * s->pixel);
        *word = WORD(REPLACE);
        dma_barrier();
    }

    if (!prime_color(BLEND, s->color)) {
        r->flags |= BAD_SETUP;
        return;
    }
    r->command_hash = generate(widths[r->shape]);
    const bool device = r->kind == CURRENT || r->kind == IRQ;
    LIVE = (struct clock){
        .start = START, .end = END, .demand = WORD(REPLACE), .age = r->gate,
        .port = r->kind == CURRENT ? (uintptr_t)&dpc[DPC_CURRENT] :
                r->kind == IRQ ? (uintptr_t)mi_interrupt : (uintptr_t)uncached(s->color + 2 * s->pixel),
        .mode = r->kind == CURRENT ? QDR_TERMINAL : r->kind == IRQ ? QDR_IRQ :
                r->kind == STORE_READ ? QDR_STORE_READ : writing(r->kind) ? QDR_STORE :
                r->kind == READ ? QDR_FETCH : QDR_DRY,
        .match = r->kind == IRQ ? MI_DP : END,
    };
    r->pc_pre = *sp_pc;
    r->sp_pre = *sp_status;
    r->ri_pre = *ri;
    dma_barrier();
    ((void (*)(struct clock *, void *))CODE)(&LIVE, CODE);
    r->beam_prior = LIVE.prior_beam;
    r->beam = LIVE.beam;
    r->edge_lo = LIVE.edge_lo;
    r->edge_hi = LIVE.edge_hi;
    r->offer_lo = LIVE.offer_lo;
    r->offer_hi = LIVE.offer_hi;
    r->prior = LIVE.prior;
    if (s->reference)
        r->prior = (struct cut){LIVE.slots[2].gate, LIVE.slots[2].lo, LIVE.slots[2].hi};
    r->observed = LIVE.first;
    r->post_sync = LIVE.slots[0].gate;

    if (r->kind == STORE_READ)
        r->follow = (struct cut){LIVE.slots[1].gate, LIVE.slots[1].lo, LIVE.slots[1].hi};
    r->done = LIVE.done;
    r->vi_post = vi[4];
    const bool drained = accu_rdp_wait_dp();
    r->start = dpc[DPC_START];
    r->end = dpc[DPC_END];
    r->current = dpc[DPC_CURRENT];
    r->status = dpc[DPC_STATUS];
    r->pending = *mi_interrupt;
    r->pc_post = *sp_pc;
    r->sp_post = *sp_status;

    if (drained && !(r->status & IDLE_DPC))
        r->ri_post = *ri;
    *mi_mode = 0x800;
    dma_barrier();
    r->ack = *mi_interrupt;
    if (!drained || r->start != START || r->end != END || r->current != END || (r->status & IDLE_DPC) ||
        !(r->pending & MI_DP) || (r->ack & MI_DP))
        r->flags |= BAD_DP;
    if (!r->done || (r->beam_prior & 0x3fe) != QDR_LINE - 2 || (r->beam & 0x3fe) != QDR_LINE ||
        r->edge_hi - r->edge_lo > 96 || r->offer_lo - r->edge_hi < QDR_END_AGE ||
        r->offer_hi - r->edge_hi > QDR_END_AGE + 64 || r->offer_hi - r->offer_lo > 64 ||
        !(r->ri_pre & r->ri_post & 0x20000) || r->pc_pre != r->pc_post || r->sp_pre != r->sp_post ||
        (r->sp_pre & 0xd) != 1 || !r->observed.hi || r->observed.lo - r->offer_hi < r->gate ||
        r->observed.hi - r->observed.lo > 128 || (!device && r->observed.lo - r->offer_hi > r->gate + 24) ||
        (writing(r->kind) && (!r->post_sync || r->post_sync - r->observed.hi > 128)) ||
        (r->kind == STORE_READ && (!r->follow.hi || r->follow.lo - r->post_sync > 32 ||
                                  r->follow.hi - r->follow.lo > 128)) ||
        (r->kind == IRQ && !(r->observed.value & MI_DP)) ||
        (r->kind == CURRENT && r->observed.value != END))
        r->flags |= BAD_WINDOW;

    if (!r->flags)
        inspect(r, s);
}

static void make_plan(struct plan out[PER_VISIT])
{
    for (unsigned shape = 0; shape < LEN(widths); ++shape) {
        *out++ = (struct plan){EDGE_POLL_AGE, shape, 1, CURRENT};
        *out++ = (struct plan){EDGE_POLL_AGE, shape, 1, IRQ};
        *out++ = (struct plan){shape ? 4100 : 2500, shape, 1, STORE_READ};
        for (unsigned m = 0; m < MARKERS; ++m) {
            *out++ = (struct plan){EARLY, shape, m, DRY};
            *out++ = (struct plan){EARLY, shape, m, PRESEED};
            *out++ = (struct plan){LATE, shape, m, LATE_STORE};
            for (unsigned i = 0; i < LEN(stores[shape][m]); ++i)
                *out++ = (struct plan){stores[shape][m][i], shape, m, STORE};
            for (unsigned i = 0; i < LEN(reads[shape][m]); ++i)
                *out++ = (struct plan){reads[shape][m][i], shape, m, READ};
        }
    }
}

/* A destination read can precede the visible write to a span. Use the controls to
 * distinguish the value already fetched by the RDP from a later change in memory. */
static void controls(struct packet *p, unsigned visit)
{
    struct row *const rows = &p->rows[visit * p->per_visit];
    const struct row *base[LEN(widths)][MARKERS][PER_MARK] = {0};
    uint32_t open_lo = 0, open_hi = UINT32_MAX;
    for (unsigned i = 0; i < p->per_visit; ++i) {
        const struct row *const r = &rows[i];
        if (r->kind <= LATE_STORE)
            base[r->shape][r->marker][r->kind] = r;
        /* The one-shot load visits no racing store and leaves the final
           surface available as the dry control in the compact schedule. */
        if (p->count == p->per_visit && r->kind == READ)
            base[r->shape][r->marker][DRY] = r;
        const uint32_t lo = r->offer_lo - r->edge_hi, hi = r->offer_hi - r->edge_lo;
        if (lo > open_lo)
            open_lo = lo;
        if (hi < open_hi)
            open_hi = hi;
    }
    if (open_lo > open_hi)
        p->flags |= BAD_WINDOW;

    for (unsigned i = 0; i < p->per_visit; ++i) {
        struct row *const r = &rows[i];
        const struct row *const *c = base[r->shape][r->marker];
        if (!c[0] || !c[1] || !c[2] || c[0]->value == c[1]->value || c[1]->value == WORD(REPLACE) ||
            c[0]->value == WORD(REPLACE) ||
            r->neighbor != c[0]->neighbor || r->stable_hash != c[0]->stable_hash ||
            r->depth_hash != c[0]->depth_hash || r->command_hash != c[0]->command_hash ||
            (!writing(r->kind) && r->kind != PRESEED && r->color_hash != c[0]->color_hash) ||
            (r->kind == READ && r->observed.value != WORD(BG) && r->observed.value != c[0]->value)) {
            r->flags |= BAD_CONTROL;
            p->flags |= r->flags;
        }
    }
}

static void score(const struct packet *p, unsigned visit)
{
    /* Conservative bounds on the CPU issue crossover from the console
     * survey. The SW issue/return brackets measure the issuing CPU. The
     * separate read samples bound CPU-visible color publication. */
    static const struct timing { int32_t fetch_lo, fetch_hi, publish_lo, publish_hi; } bands[2][MARKERS] = {
        {{2160, 2380, 2310, 2530}, {2320, 2530, 2460, 2640}, {2470, 2630, 2560, 2740}},
        {{3550, 3940, 3860, 4140}, {3860, 4140, 4060, 4300}, {4060, 4290, 4215, 4390}},
    };
    const struct row *const rows = &p->rows[visit * p->per_visit];
    uint32_t original[LEN(widths)][MARKERS] = {0}, replaced[LEN(widths)][MARKERS] = {0};
    for (unsigned i = 0; i < p->per_visit; ++i) {
        const struct row *const r = &rows[i];
        if (r->kind == DRY || r->kind == READ)
            original[r->shape][r->marker] = r->value;

        if (r->kind == PRESEED)
            replaced[r->shape][r->marker] = r->value;
    }
    for (unsigned i = 0; i < p->per_visit; ++i) {
        const struct row *const r = &rows[i];
        const struct timing *const b = &bands[r->shape][r->marker];
        const int32_t lo = r->observed.lo - r->offer_hi, hi = r->observed.hi - r->offer_lo;
        switch (r->kind) {
        case CURRENT:
        case IRQ: {
            const int32_t before = r->prior.hi ? r->prior.lo - r->offer_hi : 0;
            if (r->kind == CURRENT)
                accu_timing_overlaps(before, hi, 24, 155);
            else
                accu_timing_overlaps(before, hi, r->shape ? 8000 : 4800, r->shape ? 8290 : 5100);
            break;
        }
        case READ:
            if (r->observed.value == WORD(BG))
                accu_timing_at_most(lo, b->publish_hi);
            else
                accu_timing_at_least(hi, b->publish_lo);
            break;
        case LATE_STORE:
        case STORE:
            if (r->value == replaced[r->shape][r->marker]) {
                accu_timing_at_most(lo, b->fetch_hi);
            } else if (r->value == original[r->shape][r->marker]) {
                accu_timing_at_least(hi, b->fetch_lo);
                accu_timing_at_most(lo, b->publish_hi);
            } else if (r->value == WORD(REPLACE)) {
                accu_timing_at_least(hi, b->publish_lo);
            }
            break;
        default:
            break;
        }
    }
}

#include "rdp_span_horizontal.inc"

static void fixture(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    if (!accu_probe_claim_rdp_video(result))
        return;
    const unsigned profile = accu_test_argument();
    const bool full = profile == FULL, horizontal = profile >= H_FORWARD;
    const uint32_t *const image = horizontal ? accu_horizontal_code : accu_span_code;
    const uint32_t *const image_end = horizontal ? accu_horizontal_end : accu_span_end;

    const uint32_t status = C0_STATUS();
    C0_WRITE_STATUS(status & ~1u);
    struct packet *const p = &PACKET;
    *p = (struct packet){
        .magic = horizontal ? H_MAGIC : MAGIC, .version = 2,
        .count = full ? ROWS : LEN(compact), .stride = horizontal ? sizeof(struct horizontal_row) : sizeof(struct row),
        .per_visit = full ? PER_VISIT : LEN(compact), .command = START, .end = END, .color = COLOR,
        .depth = DEPTH, .texture = TEXTURE, .scan = SCAN, .code = (uintptr_t)CODE,
        .bytes = 4 * (image_end - image),
        .offer_pc = CODE_PC(image, horizontal ? accu_horizontal_offer : accu_span_offer),
        .store_pc = CODE_PC(image, horizontal ? accu_horizontal_store : accu_span_store), .live = (uintptr_t)&LIVE,
        .pitch = WIDTH, .height = TRI_ROWS, .x = MARK_X, .first_row = Y + FIRST_ROW, .width = {48, 96},
    };

    if (!quiet() || p->bytes > ACCU_cache_pressure_code_BYTES || !configure_video()) {
        p->flags = BAD_SETUP;
        goto done;
    }
    uint32_t *const tex = cached(TEXTURE);
    for (unsigned i = 0; i < 32; ++i)
        tex[i] = 0xd687d687;
    data_cache_hit_writeback(tex, 128);
    const unsigned regs[] = {0, 1, 2, 6, 9, 10, 12, 13};

    for (unsigned i = 0; i < LEN(regs); ++i)
        p->vi[i] = vi[regs[i]];
    accu_install_code(CODE, image, p->bytes);
    if (horizontal) {
        capture_horizontal(p, profile);
        goto done;
    }
    struct plan plan[PER_VISIT];
    if (full)
        make_plan(plan);
    const struct plan *const grid = full ? plan : compact;
    for (unsigned i = 0; i < p->count; ++i) {
        const struct plan *const a = &grid[i < p->per_visit ? i : p->count - 1 - i];

        struct row *const r = &p->rows[p->complete++];
        *r = (struct row){.visit = i / p->per_visit, .shape = a->shape, .marker = a->marker,
                          .kind = a->kind, .gate = a->age};
        const struct surface s = {.color = COLOR, .pixel = pixel_index(r->marker)};
        capture(r, &s);
        p->flags |= r->flags;
        if (r->flags & (BAD_SETUP | BAD_DP | BAD_WINDOW))
            goto done;
    }
    for (unsigned v = 0; v < (full ? 2u : 1u); ++v)
        controls(p, v);
done:
    C0_WRITE_STATUS(status);

    accu_exact(result, p->flags, 0);
    if (!p->flags) {
        accu_exact(result, p->complete, p->count);
        if (!horizontal)
            for (unsigned v = 0; v < (full ? 2u : 1u); ++v)
                score(p, v);
    }
    const size_t bytes = offsetof(struct packet, rows) + p->complete * p->stride;
    accu_probe_capture(ID, p, horizontal ? finish_horizontal(p, bytes) : bytes);
}

static const struct accu_parameter_range ranges[] = {
    {FULL, FULL, 1, "Reciprocal two-width row sweep"},
    {H_FORWARD, H_REVERSE, 1, "Horizontal row-32 read-ahead sweep, forward or reverse first"},
};
static const struct accu_parameters parameters = {.ranges = ranges, .range_count = LEN(ranges)};
const struct accu_test_meta accu_meta_1598 = {.parameters = &parameters};
ACCU_TEST_TABLE(accu_rdp_span_read_ahead_tests) = {
    ACCU_EXPANSION_TEST(ID, "rdp.span-destination-read-ahead (Count)", fixture,
                        .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_1598),
    {0},
};
