#include "memory_map.h"
#include "probe_capture.h"
#include "probe_devices.h"
#include "rdp_queued_refill_layout.h"
#include "rdp_test.h"
#include "rdp_vi.h"
#include "scratch_code.h"

#include <libdragon.h>
#include <stddef.h>
#include <string.h>

enum {
    TEST_ID = 1542, MAGIC = 0x51445231, /* QDR1 */
    LOG_LIMIT = 576, WIDTH = 320, HEIGHT = 80, TRI_WIDTH = 96, TRI_ROWS = 48,
    Y = 16, FIRST_X = 16, SECOND_X = 144,
    BG = 0x296b, Z = 0xfffc, GUARD = 0x38e7, IDLE_DPC = 0x772,
    START = 0x500000, PRIMER = 0x506000, COLOR = 0x508000, DEPTH = 0x730000,
    TEXTURE = 0x555000, SCAN = 0x560000, TARGET = 0x422800, ALIAS = 0x424800,
    PREDECESSOR = COLOR + 2 * ((Y + TRI_ROWS - 1) * WIDTH + FIRST_X + TRI_WIDTH - 8),
    SUCCESSOR = COLOR + 2 * (Y * WIDTH + SECOND_X + 4),
    WORDS = 82, END = START + 4 * WORDS,
    BAD_SETUP = 1, BAD_PHASE = 2, BAD_CPU = 4, BAD_DRAW = 8, BAD_DP = 16, BAD_PROBE = 32,
};

struct cut { uint32_t lo, value, hi; };
struct slot { uint32_t gate, lo, hi, data, tag_before, tag_after; };
struct clock {
    uint32_t start, end, demand, seed, age, count, port, mode, match;
    uint32_t prior_beam, beam, edge_lo, edge_hi, offer_lo, offer_hi;
    struct slot slots[QDR_SLOTS];
    struct cut prior, first;
    uint32_t done;
};
struct row {
    uint32_t visit, draw, refill, flags, ri_before, ri_after, vi_after, sp_before, sp_after;
    uint32_t command_hash, color_hash, z_hash, first_pixels, second_pixels, guards;
    uint32_t final_predecessor, final_successor, final_start, final_end, final_current;
    uint32_t final_status, final_mi, ack;
    struct clock clock;
};
struct packet {
    uint32_t magic, version, rows, completed, flags, stride, per_visit;
    uint32_t command, end, color, depth, predecessor, successor, texture, scan;
    uint32_t target, alias, code, bytes, offer_pc, lw_pc, live;
    uint32_t launch_line, launch_age, step, stop_age, poll_step, vi[8];
    struct row row[LOG_LIMIT];
};
struct plan { unsigned age, mode, count, draw, refill, marker; };

extern const uint32_t accu_qdr_code[], accu_qdr_end[], accu_qdr_offer[], accu_qdr_lw[];
#define LIVE (*(struct clock *)ACCU_SCRATCH(isolated_fill_live))
#define REPORT (*(struct packet *)ACCU_SCRATCH(probe_packet))
#define CODE ((void *)ACCU_SCRATCH(cache_pressure_code))
#define CODE_PC(sym) ((uintptr_t)CODE + 4 * ((sym) - accu_qdr_code))
#define PIXELS (WIDTH * HEIGHT)

_Static_assert(sizeof(struct clock) == QDR_CLOCK_BYTES && offsetof(struct clock, start) == QDR_START &&
    offsetof(struct clock, prior_beam) == QDR_EDGE && offsetof(struct clock, offer_lo) == QDR_OFFER &&
    offsetof(struct clock, slots) == QDR_SLOT && sizeof(struct slot) == QDR_SLOT_BYTES &&
    offsetof(struct clock, prior) == QDR_LAST && offsetof(struct clock, first) == QDR_FIRST &&
    offsetof(struct clock, done) == QDR_DONE && sizeof(struct row) == 276 &&
    sizeof REPORT + 64 <= ACCU_probe_packet_BYTES && sizeof LIVE <= ACCU_isolated_fill_live_BYTES,
    "QDR1 sampler and mailbox layout");
_Static_assert((TARGET & 0x1fff) == (ALIAS & 0x1fff) &&
    ((ACCU_SCRATCH_BASE + ACCU_isolated_fill_live_OFFSET) & 0x1fff) + sizeof LIVE < (TARGET & 0x1fff) &&
    END < PRIMER && PRIMER + 128 < COLOR - 32 && COLOR + PIXELS * 2 + 32 < TEXTURE &&
    TEXTURE + 128 < SCAN && SCAN + WIDTH * 240 * 2 < DEPTH - 32,
    "QDR1 disjoint sampled lines and surfaces");

static volatile uint32_t *const vi = (void *)0xa4400000;
static volatile const uint32_t *const ri = (void *)0xa4700010;
static volatile const uint32_t *const ai = (void *)0xa4500000;
static volatile const uint32_t *const pi = (void *)0xa4600010;
static volatile const uint32_t *const si = (void *)0xa4800018;

static inline void *cached(uint32_t addr)
{
    return (void *)(uintptr_t)(addr | 0x80000000);
}

static inline void *uncached(uint32_t addr)
{
    return UncachedAddr(cached(addr));
}

static uint32_t hash(const volatile uint32_t *data, unsigned words)
{
    uint32_t h = 2166136261u;
    for (unsigned i = 0; i < words; ++i)
        h = (h ^ data[i]) * 16777619u;
    return h;
}

static bool configure_video(void)
{
    static const uint32_t mode[] = {
        0x13016, SCAN, WIDTH, 1023, 0, 0x03e52239, 525, 3093, 0x0c150c15,
        0x006c02ec, 0x002501ff, 0x000e0204, 512, 1024,
    };
    uint32_t *const scan = cached(SCAN);
    for (unsigned i = 0; i < WIDTH * 240 / 2; ++i)
        scan[i] = 0x39cf39cf ^ ((i & 15) << 17);
    data_cache_hit_writeback(scan, WIDTH * 240 * 2);
    vi[0] = 0;
    for (unsigned i = 1; i < sizeof mode / sizeof *mode; ++i)
        if (i != 4)
            vi[i] = mode[i];
    dma_barrier();
    return accu_vi_start_scanout(mode[0], mode[9], mode[10]);
}

static void fill_surface(uint32_t address, unsigned value)
{
    uint32_t *const base = cached(address - 32);
    for (unsigned i = 0; i < 8; ++i) {
        base[i] = GUARD * 0x10001u;
        base[8 + PIXELS / 2 + i] = GUARD * 0x10001u;
    }
    for (unsigned i = 0; i < PIXELS / 2; ++i)
        base[8 + i] = value * 0x10001u;
    data_cache_hit_writeback_invalidate(base, PIXELS * 2 + 64);
}

static bool prime(void)
{
    const uint64_t combiner = RDPQ_COMBINER_TEX_SHADE;
    const uint32_t list[] = {
        0xe7000000, 0, 0xed000000, (WIDTH * 4 << 12) | HEIGHT * 4,
        0xff100000 | (WIDTH - 1), COLOR, 0xfe000000, DEPTH, 0xef882c3f, 0x005041c8,
        0xfd100007, TEXTURE, 0xf5100000, 0x07000000,
        0xe6000000, 0, 0xf3000000, 0x07007000, 0xe7000000, 0,
        0xf5100400, 0x00080200, 0xf2000000, 0x0001c000,
        0xfc000000 | ((combiner >> 32) & 0xffffff), (uint32_t)combiner, 0xe9000000, 0,
    };
    memcpy(cached(PRIMER), list, sizeof list);
    data_cache_hit_writeback(cached(PRIMER), sizeof list);
    dma_barrier();
    dpc[DPC_START] = PRIMER;
    dpc[DPC_END] = PRIMER + sizeof list;
    dma_barrier();
    const bool done = accu_rdp_wait_dp();
    *mi_mode = 0x800;
    dma_barrier();
    return done && dpc[DPC_CURRENT] == PRIMER + sizeof list &&
        !(dpc[DPC_STATUS] & IDLE_DPC) && !(*mi_interrupt & MI_DP);
}

static void triangle(uint32_t *dest, unsigned left, unsigned shade)
{
    const unsigned bottom = (Y + TRI_ROWS) * 4, right = (left + TRI_WIDTH) << 16;
    const uint32_t words[40] = {
        [0] = 0x0e800000 | bottom, [1] = bottom << 16 | Y * 4,
        [2] = right, [4] = left << 16, [6] = right,
        [8] = shade, [9] = 0xff, [25] = 0x00010000,
    };
    memcpy(dest, words, sizeof words);
}

static void generate(bool draw)
{
    uint32_t *const list = cached(START);
    triangle(list, FIRST_X, 0x00f00000);
    if (draw)
        triangle(list + 40, SECOND_X, 0x000000f0);
    else
        memset(list + 40, 0, 40 * 4);
    list[80] = 0xe9000000;
    list[81] = 0;
    data_cache_hit_writeback(list, WORDS * 4);
}

static void seed_cpu(void)
{
    for (unsigned k = 0; k < 2; ++k) {
        const uint32_t address = k ? ALIAS : TARGET;
        data_cache_hit_writeback_invalidate(cached(address), QDR_SLOTS * 16);
        volatile uint32_t *const p = uncached(address);
        for (unsigned i = 0; i < QDR_SLOTS; ++i) {
            p[i * 4] = (k ? ~QDR_DATA : QDR_DATA) + i;
            p[i * 4 + 1] = i;
            p[i * 4 + 2] = 0x57a44d23;
            p[i * 4 + 3] = 0xa65d27e9;
        }
    }
}

static void inspect_surface(struct row *r)
{
    const volatile uint16_t *const c = uncached(COLOR);
    const volatile uint16_t *const z = uncached(DEPTH);
    uint32_t hc = 2166136261u, hz = hc;
    const volatile uint16_t *const c_guard = uncached(COLOR - 32);
    const volatile uint16_t *const z_guard = uncached(DEPTH - 32);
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
            if (pixel != BG) {
                if (y >= Y && y < Y + TRI_ROWS && x >= FIRST_X && x < FIRST_X + TRI_WIDTH)
                    ++r->first_pixels;
                else if (y >= Y && y < Y + TRI_ROWS && x >= SECOND_X && x < SECOND_X + TRI_WIDTH)
                    ++r->second_pixels;
                else
                    r->guards |= 4;
            }
        }
    r->color_hash = hc;
    r->z_hash = hz;
    r->final_predecessor = c[(PREDECESSOR - COLOR) / 2];
    r->final_successor = c[(SUCCESSOR - COLOR) / 2];
    if (r->guards || r->first_pixels != TRI_WIDTH * TRI_ROWS ||
            r->second_pixels != (r->draw ? TRI_WIDTH * TRI_ROWS : 0) ||
            r->final_predecessor == BG || (r->final_successor == BG) == r->draw)
        r->flags |= BAD_DRAW;
}

static uint32_t tag(uint32_t address)
{
    return ((address >> 4) & 0xffffff00) | 0xc0;
}

static void capture(struct row *r, struct plan plan)
{
    const unsigned mode = plan.mode;
    r->draw = plan.draw;
    r->refill = plan.refill;
    fill_surface(COLOR, BG);
    fill_surface(DEPTH, Z);
    if (!prime()) {
        r->flags = BAD_SETUP;
        return;
    }
    generate(r->draw);
    r->command_hash = hash(uncached(START), WORDS);
    seed_cpu();
    const uint32_t port = mode == QDR_MARKER ? 0xa0000000 | plan.marker :
        mode == QDR_IRQ ? (uintptr_t)mi_interrupt : (uintptr_t)&dpc[DPC_CURRENT];
    LIVE = (struct clock){
        .start = START, .end = END, .demand = (uintptr_t)cached(TARGET),
        .seed = (uintptr_t)cached(r->refill ? ALIAS : TARGET), .age = plan.age,
        .count = plan.count, .port = port, .mode = mode, .match = mode == QDR_IRQ ? MI_DP : END,
    };
    r->sp_before = *sp_status;
    r->ri_before = *ri;
    dma_barrier();
    ((void (*)(struct clock *, void *))CODE)(&LIVE, CODE);
    r->clock = LIVE;
    r->vi_after = vi[4];
    const bool drained = accu_rdp_wait_dp();
    r->final_start = dpc[DPC_START];
    r->final_end = dpc[DPC_END];
    r->final_current = dpc[DPC_CURRENT];
    r->final_status = dpc[DPC_STATUS];
    r->final_mi = *mi_interrupt;
    r->sp_after = *sp_status;
    if (drained && !(r->final_status & DPC_BUSY))
        r->ri_after = *ri;
    *mi_mode = 0x800;
    dma_barrier();
    r->ack = *mi_interrupt;
    if (!drained || r->final_end != END || r->final_current != END ||
            r->final_status & IDLE_DPC || !(r->final_mi & MI_DP) || (r->ack & MI_DP))
        r->flags |= BAD_DP;
    const struct clock *const c = &r->clock;
    if (!c->done || (c->beam & 0x3fe) != QDR_LINE || c->offer_hi - c->edge_hi > QDR_END_AGE + 64 ||
            (r->sp_before & 0xd) != 1 || r->sp_before != r->sp_after)
        r->flags |= BAD_PHASE;
    for (unsigned i = 0; i < c->count; ++i) {
        const struct slot *const s = &c->slots[i];
        if (s->data != ((QDR_DATA + i) ^ 0xffffu) || s->lo - s->gate > 12 ||
                s->hi - s->lo > 128 ||
                s->tag_before != tag((r->refill ? ALIAS : TARGET) + i * 16) ||
                s->tag_after != tag(TARGET + i * 16))
            r->flags |= BAD_CPU;
    }
    inspect_surface(r);
    if ((mode && !c->first.hi) || (mode == QDR_MARKER && c->first.value != BG &&
            c->first.value != (plan.marker == PREDECESSOR ? r->final_predecessor : r->final_successor)))
        r->flags |= BAD_PROBE;
}

enum {
    MARKER_FIRST = 8880, MARKER_LAST = 9728, MARKER_STEP = 16,
    TAP_FIRST = 8960, TAP_LAST = 9728, TAP_STEP = 24,
};
static const unsigned fetch_ages[] = {32, 96, 256, 512, 9088, 9328, 9728};
static const unsigned train_ages[] = {512, 8672, 8816, 8960, 9104, 9248, 9504};
#define AGES(a) (sizeof(a) / sizeof(*(a)))
enum {
    ARMS = 2 * (1 + (MARKER_LAST - MARKER_FIRST) / MARKER_STEP) +
        2 * (1 + AGES(fetch_ages) + 2 * (1 + (TAP_LAST - TAP_FIRST) / TAP_STEP) +
             2 * AGES(train_ages)) + 2,
};
_Static_assert(2 * ARMS <= LOG_LIMIT, "QDR1 plan fits its packet");

static void make_plan(struct plan *p)
{
    unsigned n = 0;
    /* The pilot put both markers between +8700 and +9800 Count. */
    for (unsigned age = MARKER_FIRST; age <= MARKER_LAST; age += MARKER_STEP) {
        p[n++] = (struct plan){age, QDR_MARKER, 0, 1, 0, PREDECESSOR};
        p[n++] = (struct plan){age, QDR_MARKER, 0, 1, 0, SUCCESSOR};
    }
    for (unsigned draw = 0; draw < 2; ++draw) {
        p[n++] = (struct plan){32, QDR_TERMINAL, 0, draw, 0, 0};
        for (unsigned i = 0; i < AGES(fetch_ages); ++i)
            p[n++] = (struct plan){fetch_ages[i], QDR_FETCH, 0, draw, 0, 0};
        for (unsigned age = TAP_FIRST; age <= TAP_LAST; age += TAP_STEP)
            for (unsigned refill = 0; refill < 2; ++refill)
                p[n++] = (struct plan){age, QDR_QUIET, 1, draw, refill, 0};
        for (unsigned i = 0; i < AGES(train_ages); ++i)
            for (unsigned refill = 0; refill < 2; ++refill)
                p[n++] = (struct plan){train_ages[i], QDR_IRQ, QDR_SLOTS, draw, refill, 0};
    }
    p[n++] = (struct plan){8960, QDR_MARKER, 0, 0, 0, SUCCESSOR};
    p[n++] = (struct plan){9728, QDR_MARKER, 0, 0, 0, SUCCESSOR};
}

static void score_timing(const struct packet *p)
{
    for (unsigned i = 0; i < p->completed; ++i) {
        const struct row *const r = &p->row[i];
        const struct clock *const c = &r->clock;
        if (c->mode == QDR_TERMINAL) {
            const uint32_t lo = c->prior.hi ? c->prior.lo : c->offer_lo;
            accu_timing_overlaps((int32_t)(lo - c->offer_hi),
                                 (int32_t)(c->first.hi - c->offer_lo), 80, 250);
        }
        if (c->mode == QDR_MARKER && r->draw && (c->port & 0x1fffffffu) == SUCCESSOR) {
            /* Each independent marker gives one side of the public transition. */
            if (c->first.value == BG)
                accu_timing_at_most((int32_t)(c->first.lo - c->offer_hi), 9550);
            else
                accu_timing_at_least((int32_t)(c->first.hi - c->offer_lo), 9200);
        }
    }
}

static void queued_refill(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC || get_memory_size() != 0x800000) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_rdp_video(result))
        return;
    const uint32_t status = C0_STATUS();
    C0_WRITE_STATUS(status & ~1u);
    struct plan plan[ARMS];
    struct packet *const p = &REPORT;
    make_plan(plan);
    *p = (struct packet){
        .magic = MAGIC, .version = 1, .rows = 2 * ARMS, .per_visit = ARMS, .stride = sizeof(struct row),
        .command = START, .end = END, .color = COLOR, .depth = DEPTH, .predecessor = PREDECESSOR,
        .successor = SUCCESSOR, .texture = TEXTURE, .scan = SCAN, .target = TARGET, .alias = ALIAS,
        .code = (uintptr_t)CODE, .bytes = 4 * (accu_qdr_end - accu_qdr_code),
        .offer_pc = CODE_PC(accu_qdr_offer), .lw_pc = CODE_PC(accu_qdr_lw), .live = (uintptr_t)&LIVE,
        .launch_line = QDR_LINE, .launch_age = QDR_END_AGE, .step = QDR_STEP, .stop_age = QDR_STOP_AGE,
        .poll_step = QDR_POLL_STEP,
    };
    if (p->bytes > ACCU_cache_pressure_code_BYTES || (*sp_status & 0xd) != 1 ||
            ai[1] || (ai[3] & 0xc0000000u) || ((*pi | *si) & 3) || !configure_video()) {
        p->flags = BAD_SETUP;
        goto done;
    }
    uint32_t *const texture = cached(TEXTURE);
    for (unsigned i = 0; i < 32; ++i)
        texture[i] = 0xd687d687;
    data_cache_hit_writeback(texture, 128);
    const unsigned regs[] = {0, 1, 2, 6, 9, 10, 12, 13};
    for (unsigned i = 0; i < sizeof regs / sizeof *regs; ++i)
        p->vi[i] = vi[regs[i]];
    accu_install_code(CODE, accu_qdr_code, p->bytes);
    uint32_t color[2] = {0}, depth = 0, command[2] = {0};
    for (unsigned i = 0; i < 2 * ARMS; ++i) {
        struct row *const r = &p->row[p->completed++];
        *r = (struct row){.visit = i / ARMS};
        capture(r, plan[i < ARMS ? i : 2 * ARMS - 1 - i]);
        if (!r->flags) {
            if ((color[r->draw] && color[r->draw] != r->color_hash) || (depth && depth != r->z_hash) ||
                    (command[r->draw] && command[r->draw] != r->command_hash))
                r->flags |= BAD_DRAW;
            color[r->draw] = r->color_hash;
            depth = r->z_hash;
            command[r->draw] = r->command_hash;
        }
        p->flags |= r->flags;
        if (r->flags & (BAD_SETUP | BAD_DP | BAD_PHASE))
            break;
    }
done:
    C0_WRITE_STATUS(status);
    accu_probe_capture(TEST_ID, p, offsetof(struct packet, row) + p->completed * sizeof(struct row));
    accu_exact(result, p->flags, 0);
    accu_exact(result, p->completed, p->rows);
    if (!p->flags && p->completed == p->rows)
        score_timing(p);
}

ACCU_TEST_TABLE(accu_rdp_queued_refill_tests) = {
    ACCU_ON_DEMAND(TEST_ID, "rdp.queued-draw-refill-crossover", queued_refill,
                   .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI),
    {0},
};
