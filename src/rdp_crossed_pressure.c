#include "probe_capture.h"
#include "probe_devices.h"
#include "rdp_cache_pressure_layout.h"
#include "rdp_dense_fill_layout.h"
#include "rdp_test.h"
#include "rdp_vi.h"
#include "scratch_code.h"
#include "test_policy.h"

#include <libdragon.h>
#include <stddef.h>
#include <string.h>

#define PRESSURE_CODE __attribute__((noipa))

enum {
    ID = 1597, MAGIC = 0x43525032, /* CRP2 */
    BG = 0x296b, FAR_Z = 0xfffc, GUARD = 0x38e7, DPC_IDLE_MASK = 0x772,
    H_OPEN = 0x006c02ec, V_WINDOW = 0x002501ff, VI_CONTROL = 0x13016,
    DRAWS = 16, DRAW_WORDS = 40, LIST_WORDS = DRAWS * DRAW_WORDS + 2,
    VISITS = 2, PLACES = 4, MODES = 2, SHAPES = 2, COHORT = PLACES * MODES,
    ROWS = VISITS * SHAPES * COHORT, FULL = 1,
    SLOTS = 1024, CADENCE = 48, MID_AGE = 65536, TAIL_STEP = 128,
    BANK_BITS = 0xf000, RI_ENABLED = 0x20000, COMMAND_GUARD = 0x3af79168,
    BAD_SETUP = 1, BAD_PHASE = 2, BAD_WORK = 4, BAD_DP = 8, BAD_DATA = 16, BAD_PAIR = 32, BAD_TIMING = 64,
};

static volatile uint32_t *const vi = (void *)0xa4400000u;
static volatile const uint32_t *const ai = (void *)0xa4500000u, *const ri = (void *)0xa4700010u;
static volatile const uint32_t *const bank_status = (void *)0xa470001cu;
static volatile const uint32_t *const pi = (void *)0xa4600010u, *const si = (void *)0xa4800018u;

#define dp dpc
#define mi mi_interrupt
static inline void fence(void) { dma_barrier(); }

#include "rdp_cache_pressure_common.inc"
#include "rdp_cache_pressure_seed.inc"

enum {
    A0 = PRESS_CPU + PRESS_D_LINE, A1 = A0 + PRESS_D_ALIAS,
    B0 = A0 + PRESS_REGION, B1 = B0 + PRESS_D_ALIAS,
};

static const uint32_t addresses[] = {A0, A1, B0, B1};
static const uint8_t placements[PLACES][2] = {{0, 1}, {2, 3}, {0, 3}, {2, 1}};
static const uint8_t compact_arms[] = {0, 1, 5};
enum { COMPACT = sizeof compact_arms / sizeof *compact_arms };

struct stamps { uint32_t current_lo, current, current_hi, mi_lo, mi, mi_hi, beam, status; };
struct endpoint { uint32_t last_negative, first_positive_lo, first_positive_hi; };
struct bank { uint32_t address, before, after; };
struct row {
    uint32_t visit, shape, place, clean, flags;
    uint32_t command_hash, color_hash, depth_hash, colored, guards;
    uint32_t sp_before, sp_after, ri_before, ri_after, settled[4], pending, ack;
    uint32_t sample[DF_TRACE / 4];
    struct stamps mid;
    struct endpoint terminal, irq;
};
struct packet {
    uint32_t magic, version, count, complete, stride, flags, layout, elapsed;
    uint32_t code, load, live, sink, command, color, depth, texture, scan;
    uint32_t slots, cadence, mid_age, bytes;
    uint32_t vi[14];
    struct bank banks[PLACES];
    struct row rows[];
};

#define PACKET (*(struct packet *)ACCU_SCRATCH(probe_packet))
#define LIVE ACCU_SCRATCH_ARRAY(dense_fill_live, uint32_t)
#define SET(offset, value) (LIVE[(offset) / 4] = (value))
#define WORD(row, offset) ((row)->sample[(offset) / 4])

extern const uint32_t accu_crossed_pressure_image[], accu_crossed_pressure_target[];
extern const uint32_t accu_crossed_pressure_store[];

_Static_assert(DF_CODE_BYTES <= ACCU_cache_pressure_code_BYTES && DF_LIVE_BYTES == sizeof LIVE &&
               (A0 & 0x1fff) == (A1 & 0x1fff) && (A0 & 0x1fff) == (B0 & 0x1fff) &&
               (B0 & 0x1fff) == (B1 & 0x1fff) && (A0 & 0x7ff) == (A1 & 0x7ff) &&
               (A0 >> 20) == (A1 >> 20) && (B0 >> 20) == (B1 >> 20) &&
               (A0 ^ B0) == 0x200000 && (A1 ^ B1) == 0x200000 &&
               A1 + 16 < PRESS_COMMAND - 16 && PRESS_SCAN + 2 * PRESS_PIXELS < B0 &&
               B1 + 16 < PRESS_DEPTH - 32 && PRESS_DEPTH + 2 * PRESS_PIXELS + 32 < ACCU_EXPANSION_FIXTURE_END &&
               (SLOTS & 1) == 0 && sizeof(PACKET) + ROWS * sizeof(struct row) + 64 <= ACCU_probe_packet_BYTES,
               "CRP2 cache aliases, address pool and packet fit their fixed slots");

static bool quiet(void)
{
    return (*sp_status & 0xd) == 1 && !ai[1] && !(ai[3] & 0xc0000000u) && !((*pi | *si) & 3);
}

static bool video_setup(void)
{
    static const uint32_t setup[] = {
        VI_CONTROL, PRESS_SCAN, PRESS_WIDTH, 1023, 0, 0x03e52239, 525, 3093,
        0x0c150c15, H_OPEN, V_WINDOW, 0x000e0204, 512, 1024,
    };
    accu_vi_stop_scanout();
    for (unsigned i = 1; i < sizeof setup / sizeof *setup; ++i)
        if (i != 4)
            vi[i] = setup[i];
    if (!accu_vi_start_scanout(setup[0], H_OPEN, V_WINDOW))
        return false;
    for (unsigned i = 0; i < sizeof setup / sizeof *setup; ++i)
        PACKET.vi[i] = vi[i];
    return true;
}

static uint32_t hash_words(const volatile uint32_t *data, unsigned count)
{
    uint32_t hash = 2166136261u;
    for (unsigned i = 0; i < count; ++i)
        hash = (hash ^ data[i]) * 16777619u;
    return hash;
}

static uint32_t install_list(bool wide)
{
    enum { X = 16, Y = 8, BOTTOM = (Y + 224) * 4, RIGHT = (X + 96) << 16 };
    /* Same resident-TMEM rectangular opcode 0E and final FullSync as CRP1. */
    static const uint32_t triangle[DRAW_WORDS] = {
        [0] = 0x0e800000 | BOTTOM, [1] = (BOTTOM << 16) | (Y * 4),
        [2] = RIGHT, [4] = X << 16, [6] = RIGHT,
        [8] = 0x00f00000, [9] = 0x000000ff, [25] = 0x00010000,
    };
    uint32_t *const guarded = pressure_ram(PRESS_COMMAND - 16);
    uint32_t *const list = guarded + 4;
    for (unsigned i = 0; i < 4; ++i) {
        guarded[i] = COMMAND_GUARD;
        list[LIST_WORDS + i] = ~COMMAND_GUARD;
    }
    if (wide)
        for (unsigned i = 0; i < DRAWS; ++i)
            memcpy(list + i * DRAW_WORDS, triangle, sizeof triangle);
    else
        memset(list, 0, DRAWS * sizeof triangle);
    list[LIST_WORDS - 2] = 0xe9000000;
    list[LIST_WORDS - 1] = 0;
    data_cache_hit_writeback(guarded, sizeof triangle * DRAWS + 40);
    fence();
    return hash_words(list, LIST_WORDS);
}

static void map_banks(void)
{
    for (unsigned i = 0; i < PLACES; ++i) {
        const uint32_t address = addresses[i];
        volatile uint32_t *const p = UncachedAddr(pressure_ram(address));
        volatile const uint32_t *const displaced = UncachedAddr(pressure_ram(address + 0x800));
        struct bank *const b = &PACKET.banks[i];
        b->address = address;
        /* RBS1's same-value store witness. Each region is observed
         * independently and the timed train contains no RI accesses. */
        (void)*displaced;
        const uint32_t word = *p;
        fence();
        b->before = *bank_status;
        *p = word;
        fence();
        b->after = *bank_status;
        if ((~b->before & b->after & BANK_BITS) == (0x100u << (address >> 20)))
            PACKET.layout |= 1u << i;
    }
}

static void inspect_backing(struct row *r, uint32_t last)
{
    const uint32_t tag = ((last >> 4) & 0xffffff00u) | 0xc0;
    const uint32_t itag = ((PRESS_CPU >> 4) & 0xffffff00u) | 0x80;
    if ((WORD(r, DF_TAG_PRE + 4) & 0xffffffc0u) != tag ||
        (WORD(r, DF_TAG_POST + 4) & 0xffffffc0u) != tag ||
        (WORD(r, DF_TAG_PRE) & 0xffffffc0u) != itag || (WORD(r, DF_TAG_POST) & 0xffffffc0u) != itag ||
        WORD(r, DF_LAST_D) != (uintptr_t)pressure_ram(last) ||
        WORD(r, DF_LAST_I) != (uintptr_t)pressure_ram(PRESS_CPU))
        r->flags |= BAD_DATA;
    for (unsigned i = 0; i < PLACES; ++i) {
        const volatile uint32_t *const w = UncachedAddr(pressure_ram(addresses[i]));
        if (w[0] != PRESS_DATA || w[1] != PRESS_BACKING ||
            w[2] != PRESS_D_GUARD_0 || w[3] != PRESS_D_GUARD_1)
            r->flags |= BAD_DATA;
    }
}

static void inspect_surfaces(struct row *r, bool full)
{
    const volatile uint32_t *const guarded = UncachedAddr(pressure_ram(PRESS_COMMAND - 16));
    const volatile uint32_t *const list = guarded + 4;
    for (unsigned i = 0; i < 4; ++i)
        r->guards += guarded[i] != COMMAND_GUARD || list[LIST_WORDS + i] != ~COMMAND_GUARD;
    if (hash_words(list, LIST_WORDS) != r->command_hash)
        r->flags |= BAD_DATA;
    uint32_t depth_touched = 0;
    if (full) {
        const volatile uint16_t *const color = UncachedAddr(pressure_ram(PRESS_COLOR - 32));
        const volatile uint16_t *const depth = UncachedAddr(pressure_ram(PRESS_DEPTH - 32));
        for (unsigned i = 0; i < 16; ++i) {
            r->guards += color[i] != GUARD || depth[i] != GUARD;
            r->guards += color[16 + PRESS_PIXELS + i] != GUARD || depth[16 + PRESS_PIXELS + i] != GUARD;
        }
        for (unsigned i = 0; i < PRESS_PIXELS; ++i) {
            r->colored += color[16 + i] != BG;
            depth_touched += depth[16 + i] != FAR_Z;
        }
        r->color_hash = hash_words(UncachedAddr(pressure_ram(PRESS_COLOR)), PRESS_PIXELS / 2);
        r->depth_hash = hash_words(UncachedAddr(pressure_ram(PRESS_DEPTH)), PRESS_PIXELS / 2);
    } else {
        r->color_hash = pressure_sample_surface(PRESS_COLOR, BG, true, &r->colored, &r->guards);
        r->depth_hash = pressure_sample_surface(PRESS_DEPTH, FAR_Z, false, &depth_touched, &r->guards);
    }
    const unsigned expected = !r->shape ? 0 : full ? 96 * 224 : PRESS_SAMPLED_DRAW;
    if (r->guards || depth_touched || r->colored != expected)
        r->flags |= BAD_DATA;
}

static void observe(struct row *r)
{
    struct stamps *const s = &r->mid;
    const uint32_t offer = WORD(r, DF_OFFER + 4);
    const uint32_t end = PRESS_COMMAND + 4 * LIST_WORDS;
    const uint32_t start = offer + MID_AGE;
    while ((int32_t)(TICKS_READ() - start) < 0)
        ;
    s->current_lo = TICKS_READ();
    s->current = dp[2];
    s->current_hi = TICKS_READ();
    s->mi_lo = TICKS_READ();
    s->mi = *mi;
    s->mi_hi = TICKS_READ();
    s->beam = vi[4];
    s->status = dp[3];
    /* The NOP list can retire during the train. Its first positive
     * snapshot gives an upper bound with the offer as the lower bound. */
    uint32_t cur_negative = WORD(r, DF_OFFER), irq_negative = cur_negative;
    uint32_t cur_lo = 0, cur_hi = 0, irq_lo = 0, irq_hi = 0;
    if (s->current == end) {
        cur_lo = s->current_lo;
        cur_hi = s->current_hi;
    } else {
        cur_negative = s->current_lo;
    }
    if (s->mi & MI_DP) {
        irq_lo = s->mi_lo;
        irq_hi = s->mi_hi;
    } else {
        irq_negative = s->mi_lo;
    }
    for (uint32_t age = MID_AGE + TAIL_STEP; age < PRESS_LIMIT && (!cur_hi || !irq_hi); age += TAIL_STEP) {
        while ((int32_t)(TICKS_READ() - (offer + age)) < 0)
            ;
        const uint32_t a = TICKS_READ();
        const uint32_t current = dp[2];
        const uint32_t b = TICKS_READ();
        const uint32_t c = TICKS_READ();
        const uint32_t pending = *mi;
        const uint32_t d = TICKS_READ();
        if (!cur_hi) {
            if (current == end) {
                cur_lo = a;
                cur_hi = b;
            } else {
                cur_negative = a;
            }
        }
        if (!irq_hi) {
            if (pending & MI_DP) {
                irq_lo = c;
                irq_hi = d;
            } else {
                irq_negative = c;
            }
        }
    }
    r->terminal = (struct endpoint){cur_negative, cur_lo, cur_hi};
    r->irq = (struct endpoint){irq_negative, irq_lo, irq_hi};
}

static void run_row(struct row *r, bool full)
{
    if (!quiet() || !pressure_prime_surfaces(0x005041c8, PRESS_COLOR, PRESS_DEPTH, true)) {
        r->flags = BAD_SETUP;
        return;
    }
    r->command_hash = install_list(r->shape);
    for (unsigned i = 0; i < PLACES; ++i)
        pressure_seed_line(addresses[i]);
    const uint32_t first = addresses[placements[r->place][0]];
    const uint32_t last = r->clean ? addresses[placements[r->place][1]] : first;
    memset(LIVE, 0, sizeof LIVE);
    SET(DF_FROM, PRESS_COMMAND);
    SET(DF_END, PRESS_COMMAND + LIST_WORDS * 4);
    SET(DF_I0, (uintptr_t)pressure_ram(PRESS_CPU));
    SET(DF_I1, (uintptr_t)pressure_ram(PRESS_CPU));
    SET(DF_D0, (uintptr_t)pressure_ram(first));
    SET(DF_D1, (uintptr_t)pressure_ram(last));
    SET(DF_SINK, (uintptr_t)ACCU_SCRATCH(cache_pressure_sink));
    SET(DF_STEP, CADENCE);
    SET(DF_RESERVED, SLOTS);
    r->sp_before = *sp_status;
    r->ri_before = *ri;
    fence();
    ((void (*)(uint32_t *))ACCU_SCRATCH(cache_pressure_code))(LIVE);
    memcpy(r->sample, LIVE, sizeof r->sample);
    const uint32_t offer = WORD(r, DF_OFFER + 4), lo = WORD(r, DF_OFFER);
    if (!offer || (WORD(r, DF_EDGE) & 0x3fe) != PRESS_BEAM - 2 ||
        (WORD(r, DF_EDGE + 4) & 0x3fe) != PRESS_BEAM ||
        lo - WORD(r, DF_EDGE + 12) - PRESS_LAUNCH >= 32 ||
        offer - lo >= 64 || WORD(r, DF_FIRST_GATE) - offer != PRESS_PAD)
        r->flags |= BAD_PHASE;
    if (WORD(r, DF_WORK) != SLOTS || WORD(r, DF_DATA_OR) ||
        WORD(r, DF_FIRST_OPEN) - WORD(r, DF_FIRST_GATE) >= 32 ||
        WORD(r, DF_LAST_CLOSE) - offer >= MID_AGE || WORD(r, DF_GATE_MISSES) > SLOTS ||
        (int32_t)(WORD(r, DF_LAST_OPEN) - WORD(r, DF_FIRST_GATE)) < (SLOTS - 1) * CADENCE ||
        (!r->clean && WORD(r, DF_GATE_MISSES)))
        r->flags |= BAD_WORK;
    if (!offer)
        return;
    observe(r);
    r->pending = *mi;
    for (unsigned i = 0; i < 4; ++i)
        r->settled[i] = dp[i];
    r->sp_after = *sp_status;
    r->ri_after = *ri;
    *mi_mode = 0x800;
    fence();
    r->ack = *mi;
    const unsigned end = PRESS_COMMAND + 4 * LIST_WORDS;
    if (r->mid.current_lo - offer - MID_AGE >= 128 || r->mid.current_hi - r->mid.current_lo > 128 ||
        r->mid.mi_hi - r->mid.mi_lo > 128 || r->mid.current < PRESS_COMMAND ||
        r->mid.current > end || (r->mid.current & 7) ||
        (r->sp_before & 0xd) != 1 || (r->sp_after & 0xd) != 1 ||
        vi[0] != VI_CONTROL || vi[1] != PRESS_SCAN || vi[2] != PRESS_WIDTH ||
        vi[9] != H_OPEN || vi[10] != V_WINDOW || vi[12] != 512 || vi[13] != 1024 ||
        !(r->ri_before & r->ri_after & RI_ENABLED) ||
        ((r->ri_before ^ r->ri_after) & ~0x10000u))
        r->flags |= BAD_PHASE;
    if (!r->terminal.first_positive_hi || !r->irq.first_positive_hi ||
        r->settled[0] != PRESS_COMMAND || r->settled[1] != end || r->settled[2] != end ||
        (r->settled[3] & DPC_IDLE_MASK) || !(r->pending & MI_DP) || (r->ack & MI_DP) || !quiet()) {
        r->flags |= BAD_DP;
        return;
    }
    inspect_backing(r, last);
    inspect_surfaces(r, full);
}

struct band { int32_t lo, hi; };

static struct band age(const struct row *r, struct endpoint edge)
{
    return (struct band){edge.last_negative - WORD(r, DF_OFFER + 4),
                         edge.first_positive_hi - WORD(r, DF_OFFER)};
}

static struct band difference(struct band a, struct band b)
{
    return (struct band){a.lo - b.hi, a.hi - b.lo};
}

static bool overlaps(struct band interval, int32_t lo, int32_t hi)
{
    return interval.lo <= hi && interval.hi >= lo;
}

static bool common(struct band *a, struct band b)
{
    if (b.lo > a->lo)
        a->lo = b.lo;
    if (b.hi < a->hi)
        a->hi = b.hi;
    return a->lo <= a->hi;
}

static bool matched(const struct row *const arms[4], bool wide)
{
    struct band launch = {0, INT32_MAX}, open = launch, midpoint = launch;
    for (unsigned i = 0; i < 4; ++i) {
        const struct row *const r = arms[i];
        const uint32_t edge_lo = WORD(r, DF_EDGE + 8), edge_hi = WORD(r, DF_EDGE + 12);
        const uint32_t first = WORD(r, DF_FIRST_OPEN);
        if (!common(&launch, (struct band){WORD(r, DF_OFFER) - edge_hi, WORD(r, DF_OFFER + 4) - edge_lo}) ||
            !common(&open, (struct band){first - edge_hi, first - edge_lo}))
            return false;
        if (wide && (!common(&midpoint, (struct band){r->mid.current_lo - WORD(r, DF_OFFER + 4),
                                                      r->mid.current_hi - WORD(r, DF_OFFER)}) ||
                     (r->mid.beam & 0x3fe) != (arms[0]->mid.beam & 0x3fe)))
            return false;
    }
    return true;
}

static bool check_placement(const struct row *const arms[4], bool wide)
{
    if (!matched(arms, wide))
        return false;
    /* NEC µPD488170L §8.2 and the AC table give device retry spacing,
       in channel clocks. Score the console's measured CPU and DP
       contrasts separately. Neither measures that retry interval. */
    const int32_t cpu = (int32_t)WORD(arms[2], DF_SUM) - (int32_t)WORD(arms[3], DF_SUM) -
                        ((int32_t)WORD(arms[0], DF_SUM) - (int32_t)WORD(arms[1], DF_SUM));
    if (cpu < -7200 || cpu > -2200)
        return false;
    if (!wide)
        return true;
    const struct band single_t = difference(age(arms[0], arms[0]->terminal), age(arms[1], arms[1]->terminal));
    const struct band crossed_t = difference(age(arms[2], arms[2]->terminal), age(arms[3], arms[3]->terminal));
    const struct band single_irq = difference(age(arms[0], arms[0]->irq), age(arms[1], arms[1]->irq));
    const struct band crossed_irq = difference(age(arms[2], arms[2]->irq), age(arms[3], arms[3]->irq));
    return overlaps(single_t, 7600, 12300) && overlaps(crossed_t, 4900, 8500) &&
           overlaps(single_irq, 7600, 12300) && overlaps(crossed_irq, 4900, 8500) &&
           overlaps(difference(crossed_t, single_t), -5700, -1300) &&
           overlaps(difference(crossed_irq, single_irq), -5700, -1300);
}

static void score(struct packet *p)
{
    const bool full = p->count == ROWS;
    const struct row *refs[VISITS][SHAPES][PLACES][MODES] = {0};
    for (unsigned i = 0; i < p->complete; ++i) {
        const struct row *const r = &p->rows[i];
        refs[r->visit][r->shape][r->place][r->clean] = r;
        const uint32_t expected = PRESS_COMMAND + (r->shape ? 0x230 : LIST_WORDS * 4);
        const bool midpoint = r->mid.current == expected && !!(r->mid.mi & MI_DP) != r->shape;
        if (!midpoint || (r->shape &&
            (!overlaps(age(r, r->terminal), r->clean ? 592500 : 586000, r->clean ? 602500 : 591500) ||
             !overlaps(age(r, r->irq), r->clean ? 678500 : 671000, r->clean ? 688000 : 677500))))
            p->flags |= BAD_TIMING;
    }
    for (unsigned v = 0; v < (full ? VISITS : 1u); ++v)
        for (unsigned s = full ? 0 : 1; s < SHAPES; ++s)
            for (unsigned i = 0; i < (full ? 2u : 1u); ++i) {
                const struct row *const arms[] = {
                    refs[v][s][i][1], refs[v][s][i][0], refs[v][s][i + 2][1],
                    refs[v][s][full ? i + 2 : i][0],
                };
                if (!check_placement(arms, s))
                    p->flags |= BAD_TIMING;
            }
}

static void fixture(struct accu_result *result)
{
    const bool full = accu_test_argument() == FULL;
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    if (!accu_probe_claim_rdp_video(result))
        return;
    struct packet *const p = &PACKET;
    *p = (struct packet){
        .magic = MAGIC, .version = 1, .count = full ? ROWS : COMPACT, .stride = sizeof(struct row),
        .code = (uintptr_t)ACCU_SCRATCH(cache_pressure_code), .live = (uintptr_t)LIVE,
        .sink = (uintptr_t)ACCU_SCRATCH(cache_pressure_sink), .command = PRESS_COMMAND,
        .color = PRESS_COLOR, .depth = PRESS_DEPTH, .texture = PRESS_TEXTURE, .scan = PRESS_SCAN,
        .slots = SLOTS, .cadence = CADENCE, .mid_age = MID_AGE, .bytes = LIST_WORDS * 4,
    };
    p->load = p->code + 4 * (accu_crossed_pressure_store - accu_crossed_pressure_image - 1);
    const uint32_t begin = TICKS_READ(), status = C0_STATUS();
    C0_WRITE_STATUS(status & ~1u);
    if (!quiet() || !video_setup()) {
        p->flags = BAD_SETUP;
        goto done;
    }
    uint32_t *const tex = pressure_ram(PRESS_TEXTURE), *const scan = pressure_ram(PRESS_SCAN);
    for (unsigned i = 0; i < 16; ++i)
        tex[i] = 0xd687d687;
    for (unsigned i = 0; i < PRESS_PIXELS / 2; ++i)
        scan[i] = 0x39cf39cf;
    data_cache_hit_writeback(tex, 64);
    data_cache_hit_writeback(scan, 2 * PRESS_PIXELS);
    pressure_prepare_surfaces(PRESS_COLOR, PRESS_DEPTH);
    accu_install_code(ACCU_SCRATCH(cache_pressure_code), accu_crossed_pressure_image, DF_CODE_BYTES);
    accu_install_code(pressure_ram(PRESS_CPU), accu_crossed_pressure_target, 32);
    map_banks();
    const unsigned per_visit = full ? SHAPES * COHORT : COMPACT;
    const struct row *witness[SHAPES] = {0};
    for (unsigned visit = 0; visit < (full ? VISITS : 1u); ++visit)
        for (unsigned j = 0; j < per_visit; ++j) {
            const unsigned i = !full ? compact_arms[j] : visit ? per_visit - j - 1 : j;
            struct row *const r = &p->rows[p->complete++];
            *r = (struct row){.visit = visit, .shape = !full || i >= COHORT,
                              .place = (i % COHORT) / MODES, .clean = i % MODES};
            run_row(r, full);
            if (!r->flags) {
                const struct row *const w = witness[r->shape];
                if (w && (w->command_hash != r->command_hash || w->color_hash != r->color_hash ||
                          w->depth_hash != r->depth_hash))
                    r->flags |= BAD_PAIR;
                witness[r->shape] = r;
            }
            p->flags |= r->flags;
            if (r->flags & (BAD_DP | BAD_SETUP))
                goto done;
        }
    if (!p->flags && p->complete == p->count)
        score(p);
done:
    p->elapsed = TICKS_READ() - begin;
    C0_WRITE_STATUS(status);
    accu_exact(result, p->flags, 0);
    if (!p->flags)
        accu_exact(result, p->complete, p->count);
    accu_probe_capture(ID, p, sizeof *p + p->complete * sizeof(struct row));
}

static const struct accu_parameter_range ranges[] = {{FULL, FULL, 1, "Reciprocal wide and NOP visits"}};
static const struct accu_parameters parameters = {
    .ranges = ranges, .range_count = 1,
};
const struct accu_test_meta accu_meta_1597 = {.parameters = &parameters};

ACCU_TEST_TABLE(accu_rdp_crossed_pressure_tests) = {
    ACCU_EXPANSION_TEST(ID, "rdp.crossed-row-cpu-pressure", fixture,
                        .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_1597),
    {0},
};
