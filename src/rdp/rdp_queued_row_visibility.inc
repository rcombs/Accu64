#include "memory/memory_map.h"
#include "probe_capture.h"
#include "probe_devices.h"
#include "rdp_queued_refill_sample.h"
#include "rdp_test.h"
#include "rdp_vi.h"
#include "scratch_code.h"

#include <rdk.h>
#include <stddef.h>
#include <string.h>

enum {
#ifdef ACCU_QRV_HORIZONTAL
    TEST_ID = 1551, MAGIC = 0x51525632, MARKERS = 11, SYNCS = 1, /* QRV2 */
#else
    TEST_ID = 1547, MAGIC = 0x51525631, /* QRV1 */
    MARKERS = 6, SYNCS = 2,
#endif
    WIDTH = 320, HEIGHT = 80, TRI_WIDTH = 96, TRI_ROWS = 48,
    Y = 16, FIRST_X = 16, SECOND_X = 144, SAMPLE_X = 4,
    BG = 0x296b, Z = 0xfffc, GUARD = 0x38e7, IDLE_DPC = 0x772,
    START = 0x500000, PRIMER = 0x506000, COLOR = 0x508000, DEPTH = 0x730000,
    TEXTURE = 0x555000, SCAN = 0x560000, WORDS = 84, END = START + 4 * WORDS,
    BAD_SETUP = 1, BAD_PHASE = 2, BAD_DRAW = 4, BAD_DP = 8, BAD_PROBE = 16,
    TERMINAL = MARKERS, IRQ, OBSERVERS,
};
#define PIXELS (WIDTH * HEIGHT)
#define MARK(x, row, offset) (COLOR + 2 * ((Y + (row)) * WIDTH + (x) + (offset)))
#define LEN(a) (sizeof (a) / sizeof *(a))
#define GRID(a) {a, LEN(a)}

#ifdef ACCU_QRV_HORIZONTAL
#define PRE_COLUMNS(n) MARK(FIRST_X, n, SAMPLE_X), MARK(FIRST_X, n, 48), MARK(FIRST_X, n, 88)
static const uint32_t markers[MARKERS] = {
    PRE_COLUMNS(0), MARK(FIRST_X, 12, SAMPLE_X), PRE_COLUMNS(24),
    MARK(FIRST_X, 36, SAMPLE_X), PRE_COLUMNS(47),
};
#undef PRE_COLUMNS
static const uint32_t modes[] = {0x005041c8};
/* Each wide row uses one shared grid for all three columns. The outer
 * samples supply clear and settled controls and retain simulator misses. */
static const uint16_t pre_first[] = {
    80, 96, 112, 128, 136, 144, 152, 160, 168, 176, 184, 192, 200, 208,
    216, 224, 232, 240, 248, 256, 272, 288, 320, 352, 416, 512, 704,
};
static const uint16_t pre_quarter[] = {
    2048, 2176, 2240, 2288, 2320, 2352, 2384, 2416, 2448, 2480, 2512,
    2544, 2576, 2688, 2816, 3072,
};
static const uint16_t pre_middle[] = {
    4096, 4352, 4416, 4448, 4464, 4480, 4496, 4512, 4528, 4544, 4560, 4576,
    4592, 4608, 4624, 4640, 4656, 4672, 4688, 4704, 4720, 4736, 4752, 4768,
    4784, 4800, 4816, 4832, 4848, 4864, 4992, 5248, 5504, 5888,
};
static const uint16_t pre_three_quarter[] = {
    6400, 6656, 6784, 6816, 6848, 6880, 6912, 6944, 6976, 7008, 7040, 7072,
    7104, 7136, 7168, 7232, 7360, 7680,
};
static const uint16_t pre_last[] = {
    8448, 8704, 8864, 8960, 8992, 9008, 9024, 9040, 9056, 9072, 9088, 9104,
    9120, 9136, 9152, 9168, 9184, 9200, 9216, 9232, 9248, 9264, 9280, 9296,
    9312, 9328, 9344, 9376, 9408, 9536, 9728,
};
static const uint16_t device[] = {32};
static const struct grid { const uint16_t *ages; unsigned size; } grids[OBSERVERS] = {
    GRID(pre_first), GRID(pre_first), GRID(pre_first), GRID(pre_quarter),
    GRID(pre_middle), GRID(pre_middle), GRID(pre_middle), GRID(pre_three_quarter),
    GRID(pre_last), GRID(pre_last), GRID(pre_last), GRID(device), GRID(device),
};
enum {
    CUTS = 3 * (LEN(pre_first) + LEN(pre_middle) + LEN(pre_last)) +
        LEN(pre_quarter) + LEN(pre_three_quarter) + 2 * LEN(device),
};
#else
static const uint32_t markers[MARKERS] = {
    MARK(FIRST_X, 0, SAMPLE_X), MARK(FIRST_X, TRI_ROWS / 2, SAMPLE_X), MARK(FIRST_X, TRI_ROWS - 1, SAMPLE_X),
    MARK(SECOND_X, 0, SAMPLE_X), MARK(SECOND_X, TRI_ROWS / 2, SAMPLE_X), MARK(SECOND_X, TRI_ROWS - 1, SAMPLE_X),
};
static const uint32_t modes[] = {0x005041c8, 0x00552048};
static const uint16_t pre_first[] = {96, 144, 160, 176, 192, 208, 224, 240, 256, 304};
static const uint16_t pre_middle[] = {4096, 4352, 4480, 4608, 4736, 4864, 4992, 5248};
static const uint16_t pre_last[] = {8864, 8960, 9008, 9040, 9072, 9104, 9136, 9168, 9200, 9232, 9280, 9408};
static const uint16_t succ_first[] = {
    8960, 9120, 9200, 9232, 9264, 9296, 9328, 9360, 9392, 9424, 9456, 9488, 9536, 9664, 9856,
};
static const uint16_t succ_middle[] = {12928, 13312, 13568, 13696, 13824, 13952, 14080, 14336, 14656};
static const uint16_t succ_last[] = {17792, 18048, 18240, 18368, 18432, 18496, 18560, 18624, 18752, 18944, 19456};
static const uint16_t device[] = {32};
static const struct grid { const uint16_t *ages; unsigned size; } grids[OBSERVERS] = {
    GRID(pre_first), GRID(pre_middle), GRID(pre_last), GRID(succ_first),
    GRID(succ_middle), GRID(succ_last), GRID(device), GRID(device),
};
enum {
    CUTS = LEN(pre_first) + LEN(pre_middle) + LEN(pre_last) + LEN(succ_first) + LEN(succ_middle) +
        LEN(succ_last) + 2 * LEN(device),
};
#endif
#undef GRID
enum { PER_VISIT = LEN(modes) * SYNCS * CUTS, ROWS = 2 * PER_VISIT };

struct plan { uint16_t age; uint8_t mode, sync, observer; };
struct row {
    uint32_t visit, mode, sync, observer, age, flags;
    uint32_t ri_before, ri_after, vi_after, sp_before, sp_after, pc_before, pc_after;
    uint32_t command_hash, color_hash, depth_hash, first_pixels, second_pixels, guards;
    uint32_t settled[MARKERS];
    uint32_t start, end, current, status, pending, ack;
    uint32_t before_beam, beam, edge_lo, edge_hi, offer_lo, offer_hi;
    struct cut prior, first;
    uint32_t done;
};
struct packet {
    uint32_t magic, version, count, completed, flags, stride, per_visit;
    uint32_t command, end, color, depth, texture, scan, code, bytes, offer_pc, marker_pc, live;
    uint32_t pitch, x_offset, top, width, height, phase, end_age, stop_age, poll_step;
    uint32_t markers[MARKERS], vi[8];
    struct row rows[ROWS];
};

extern const uint32_t accu_qrv_code[], accu_qrv_end[], accu_qrv_offer[], accu_qrv_marker[];
#define LIVE (*(struct clock *)ACCU_SCRATCH(isolated_fill_live))
#define PACKET (*(struct packet *)ACCU_SCRATCH(probe_packet))
#define CODE ((void *)ACCU_SCRATCH(cache_pressure_code))
#define CODE_PC(sym) ((uintptr_t)CODE + 4 * ((sym) - accu_qrv_code))

_Static_assert(sizeof(struct clock) == QDR_CLOCK_BYTES &&
    offsetof(struct clock, prior_beam) == QDR_EDGE && offsetof(struct clock, first) == QDR_FIRST &&
    offsetof(struct clock, done) == QDR_DONE && sizeof LIVE <= ACCU_isolated_fill_live_BYTES &&
    sizeof(struct row) == 152 + 4 * MARKERS && offsetof(struct packet, rows) == 140 + 4 * MARKERS &&
    sizeof PACKET + 64 <= ACCU_probe_packet_BYTES, "QRV sampler and packet layout");
_Static_assert(END < PRIMER && PRIMER + 128 < COLOR - 32 &&
    COLOR + PIXELS * 2 + 32 < TEXTURE && TEXTURE + 128 < SCAN &&
    SCAN + WIDTH * 240 * 2 < DEPTH - 32, "QRV1 disjoint command and surface memory");

static volatile uint32_t *const vi = (void *)0xa4400000;
static volatile const uint32_t *const ri = (void *)0xa4700010;
static volatile const uint32_t *const ai = (void *)0xa4500000;
static volatile const uint32_t *const pi = (void *)0xa4600010;
static volatile const uint32_t *const si = (void *)0xa4800018;
static volatile const uint32_t *const sp_pc = (void *)0xa4080000;

#define QDR_VARIABLE_DRAW_MODE
#include "rdp_queued_draw_common.inc"

static void generate(bool sync)
{
    uint32_t *const list = cached(START);
    triangle(list, FIRST_X, 0x00f00000);
    list[40] = sync ? 0xe7000000 : 0;
    list[41] = 0;
    triangle(list + 42, SECOND_X, 0x000000f0);
    list[82] = 0xe9000000;
    list[83] = 0;

    data_cache_hit_writeback(list, WORDS * 4);
}

static void inspect_surface(struct row *r)
{
    const volatile uint16_t *const c = uncached(COLOR);
    const volatile uint16_t *const z = uncached(DEPTH);
    const volatile uint16_t *const c_guard = uncached(COLOR - 32);
    const volatile uint16_t *const z_guard = uncached(DEPTH - 32);
    uint32_t hc = 2166136261u, hz = hc;
    for (unsigned i = 0; i < 16; ++i)
        if (c_guard[i] != GUARD || z_guard[i] != GUARD ||
                c[PIXELS + i] != GUARD || z[PIXELS + i] != GUARD)
            r->guards |= 1;

    for (unsigned y = 0; y < HEIGHT; ++y)
        for (unsigned x = 0; x < WIDTH; ++x) {
            const uint16_t pixel = c[y * WIDTH + x], depth = z[y * WIDTH + x];
            hc = (hc ^ pixel) * 16777619u;
            hz = (hz ^ depth) * 16777619u;
            if (depth != Z)
                r->guards |= 2;
            if (pixel == BG)
                continue;
            if (y >= Y && y < Y + TRI_ROWS && x >= FIRST_X && x < FIRST_X + TRI_WIDTH)
                ++r->first_pixels;
            else if (y >= Y && y < Y + TRI_ROWS && x >= SECOND_X && x < SECOND_X + TRI_WIDTH)
                ++r->second_pixels;
            else
                r->guards |= 4;
        }
    r->color_hash = hc;
    r->depth_hash = hz;

    for (unsigned i = 0; i < MARKERS; ++i) {
        r->settled[i] = c[(markers[i] - COLOR) / 2];
        if (r->settled[i] == BG)
            r->guards |= 8;
    }
    if (r->guards || r->first_pixels != TRI_WIDTH * TRI_ROWS || r->second_pixels != TRI_WIDTH * TRI_ROWS)
        r->flags |= BAD_DRAW;
}

static bool quiet(void)
{
    return (*sp_status & 0xd) == 1 && !ai[1] && !(ai[3] & 0xc0000000u) && !((*pi | *si) & 3);
}

static void capture(struct row *r)
{
    if (!quiet()) {
        r->flags |= BAD_SETUP;
        return;
    }
    fill_surface(COLOR, BG);
    fill_surface(DEPTH, Z);
    if (!prime(modes[r->mode])) {
        r->flags |= BAD_SETUP;
        return;
    }
    generate(r->sync);
    r->command_hash = hash(uncached(START), WORDS);

    const bool pixel = r->observer < MARKERS;
    const bool irq = r->observer == IRQ;
    LIVE = (struct clock){
        .start = START, .end = END, .age = r->age,
        .port = pixel ? (uintptr_t)uncached(markers[r->observer]) :
            irq ? (uintptr_t)mi_interrupt : (uintptr_t)&dpc[DPC_CURRENT],
        .mode = pixel ? QDR_MARKER : irq ? QDR_IRQ : QDR_TERMINAL,
        .match = irq ? MI_DP : END,
    };
    r->pc_before = *sp_pc;
    r->sp_before = *sp_status;
    r->ri_before = *ri;
    dma_barrier();
    ((void (*)(struct clock *, void *))CODE)(&LIVE, CODE);

    const struct clock *const c = &LIVE;
    r->before_beam = c->prior_beam;
    r->beam = c->beam;
    r->edge_lo = c->edge_lo;
    r->edge_hi = c->edge_hi;
    r->offer_lo = c->offer_lo;
    r->offer_hi = c->offer_hi;
    r->prior = c->prior;
    r->first = c->first;
    r->done = c->done;
    r->vi_after = vi[4];

    const bool drained = accu_rdp_wait_dp();
    r->start = dpc[DPC_START];
    r->end = dpc[DPC_END];
    r->current = dpc[DPC_CURRENT];
    r->status = dpc[DPC_STATUS];
    r->pending = *mi_interrupt;
    r->pc_after = *sp_pc;
    r->sp_after = *sp_status;
    if (drained && !(r->status & IDLE_DPC))
        r->ri_after = *ri;
    *mi_mode = 0x800;
    dma_barrier();
    r->ack = *mi_interrupt;

    if (!drained || r->start != START || r->end != END || r->current != END ||
            (r->status & IDLE_DPC) || !(r->pending & MI_DP) || (r->ack & MI_DP))
        r->flags |= BAD_DP;
    if (!r->done || (r->before_beam & 0x3fe) != QDR_LINE - 2 ||
            (r->beam & 0x3fe) != QDR_LINE || r->edge_hi - r->edge_lo > 96 ||
            r->offer_lo - r->edge_hi < QDR_END_AGE || r->offer_hi - r->edge_hi > QDR_END_AGE + 64 ||
            r->offer_hi - r->offer_lo > 64 || (r->sp_before & 0xd) != 1 ||
            r->sp_before != r->sp_after || r->pc_before != r->pc_after ||
            !(r->ri_before & r->ri_after & 0x20000))
        r->flags |= BAD_PHASE;

    if (r->flags)
        return;
    inspect_surface(r);
    if (!r->first.hi || r->first.lo - r->offer_hi < r->age ||
            r->first.hi - r->first.lo > 128 ||
            (pixel ? r->first.value != BG && r->first.value != r->settled[r->observer] :
             irq ? !(r->first.value & MI_DP) : r->first.value != END))
        r->flags |= BAD_PROBE;
}

static void make_plan(struct plan *out)
{
    for (unsigned mode = 0; mode < LEN(modes); ++mode)
        for (unsigned sync = 0; sync < SYNCS; ++sync)
            for (unsigned obs = 0; obs < OBSERVERS; ++obs)
                for (unsigned i = 0; i < grids[obs].size; ++i)
                    *out++ = (struct plan){grids[obs].ages[i], mode, sync, obs};
}

/* A later observation gives the draw more time to reach the sampled row. Match
 * the observation windows before comparing visible data. */
static bool matched_openings(const struct packet *p)
{
    for (unsigned visit = 0; visit < 2; ++visit) {
        uint32_t lo = 0, hi = UINT32_MAX;
        for (unsigned i = 0; i < p->per_visit; ++i) {
            const struct row *const r = &p->rows[visit * p->per_visit + i];
            if (r->offer_lo - r->edge_hi > lo)
                lo = r->offer_lo - r->edge_hi;
            if (r->offer_hi - r->edge_lo < hi)
                hi = r->offer_hi - r->edge_lo;
        }

        if (lo > hi)
            return false;
    }
    return true;
}

static void score(const struct packet *p)
{
    /* One-sided visibility constraints from the cold coarse survey.
     * A sample covers the whole issue-to-return interval of its LHU. */
    static const struct { int32_t lo, hi; } bounds[OBSERVERS] = {
#ifdef ACCU_QRV_HORIZONTAL
        [0] = {100, 320}, [4] = {3950, 5350}, [8] = {8800, 9380},
        [TERMINAL] = {80, 240}, [IRQ] = {18200, 19000},
#else
        {100, 320}, {3950, 5350}, {8800, 9380}, {9090, 9540}, {13100, 14600},
        {17200, 19700}, {80, 240}, {18200, 19000},
#endif
    };

    for (unsigned i = 0; i < p->completed; ++i) {
        const struct row *const r = &p->rows[i];
        const unsigned obs = r->observer;
#ifdef ACCU_QRV_HORIZONTAL
        if (!bounds[obs].hi)
            continue;
#endif
        const int32_t hi = (int32_t)(r->first.hi - r->offer_lo);
        if (obs >= MARKERS) {
            const uint32_t before = r->prior.hi ? r->prior.lo : r->offer_lo;
            accu_timing_overlaps((int32_t)(before - r->offer_hi), hi, bounds[obs].lo, bounds[obs].hi);
        } else if (r->first.value == BG) {
            accu_timing_at_most((int32_t)(r->first.lo - r->offer_hi), bounds[obs].hi);
        } else {
            accu_timing_at_least(hi, bounds[obs].lo);
        }
    }
}

static void queued_row_visibility(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC || get_memory_size() != 0x800000) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_rdp_video(result))
        return;
    const uint32_t status = C0_STATUS();

    C0_WRITE_STATUS(status & ~1u);
    struct plan plan[PER_VISIT];
    make_plan(plan);
    struct packet *const p = &PACKET;
    *p = (struct packet){
        .magic = MAGIC, .version = 1, .count = ROWS, .per_visit = PER_VISIT, .stride = sizeof(struct row),
        .command = START, .end = END, .color = COLOR, .depth = DEPTH, .texture = TEXTURE, .scan = SCAN,
        .code = (uintptr_t)CODE, .bytes = 4 * (accu_qrv_end - accu_qrv_code),
        .offer_pc = CODE_PC(accu_qrv_offer), .marker_pc = CODE_PC(accu_qrv_marker), .live = (uintptr_t)&LIVE,
        .pitch = WIDTH, .x_offset = SAMPLE_X, .top = Y, .width = TRI_WIDTH, .height = TRI_ROWS,
        .phase = QDR_LINE, .end_age = QDR_END_AGE, .stop_age = QDR_STOP_AGE, .poll_step = QDR_POLL_STEP,
    };

    memcpy(p->markers, markers, sizeof markers);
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
    accu_install_code(CODE, accu_qrv_code, p->bytes);
    uint32_t color[LEN(modes)] = {0}, command[SYNCS] = {0}, depth = 0;
    for (unsigned i = 0; i < ROWS; ++i) {
        const struct plan *const a = &plan[i < PER_VISIT ? i : ROWS - 1 - i];
        struct row *const r = &p->rows[p->completed++];
        *r = (struct row){.visit = i / PER_VISIT, .mode = a->mode, .sync = a->sync,
                          .observer = a->observer, .age = a->age};
        capture(r);

        if (!r->flags) {
            if ((color[r->mode] && color[r->mode] != r->color_hash) ||
                    (command[r->sync] && command[r->sync] != r->command_hash) ||
                    (depth && depth != r->depth_hash))
                r->flags |= BAD_DRAW;
            color[r->mode] = r->color_hash;
            command[r->sync] = r->command_hash;
            depth = r->depth_hash;
        }
        p->flags |= r->flags;

        if (r->flags & (BAD_SETUP | BAD_DP | BAD_PHASE))
            break;
    }
    if (!p->flags && !matched_openings(p))
        p->flags |= BAD_PHASE;
done:
    C0_WRITE_STATUS(status);
    accu_probe_capture(TEST_ID, p, offsetof(struct packet, rows) + p->completed * sizeof(struct row));
    accu_exact(result, p->flags, 0);

    accu_exact(result, p->completed, p->count);
    if (!p->flags && p->completed == p->count)
        score(p);
}

#ifdef ACCU_QRV_HORIZONTAL
#include "rdp_qrv_sp_visibility.inc"
ACCU_TEST_TABLE(accu_rdp_color_row_granularity_tests) = {
    ACCU_ON_DEMAND(TEST_ID, "rdp.color-row-granularity", queued_row_visibility,
                   .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI),
    ACCU_EXPANSION_TEST(QSV_ID, "rdp.color-row-sp-visibility", qsv_run,
                        .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_2838),
    {0},
};
#else
ACCU_TEST_TABLE(accu_rdp_queued_row_visibility_tests) = {
    ACCU_ON_DEMAND(TEST_ID, "rdp.queued-draw-row-visibility", queued_row_visibility,
                   .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI),
    {0},
};
#endif
