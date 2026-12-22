#include "rdp_test.h"
#include "rdram_fixtures.h"

#include <rdk.h>

enum {
    SIZES = 3, REPEATS = 2, TAILS = 2, OPS = 3, PUBLICATION = 2, PASSES = 2,
    SOURCE_BYTES = 2048, TW = SOURCE_BYTES / 2, FB_WIDTH = 32, FB_HEIGHT = 4,
    COPY_X = 4, COPY_Y = 2, COPY_PIXELS = 8, COPY_OFFSET = COPY_Y * FB_WIDTH + COPY_X,
    GUARD = 0x1824, LOAD_TILE = 7,
};
enum { NOPS, LOAD_SYNC, LOAD_BLOCK };
enum { ACCEPTED, FETCHED, RAW_DP, EDGES };
enum { COUNTERS = 4 };
enum { COMPLETION = 1, DEVICE_STATE = 2, COLOR = 4, SOURCE = 8, PRIME = 16 };
enum { LOAD_MIN = 9600, LOAD_MAX = 12000 };

struct bracket { uint32_t lo, hi; };
struct load_trial {
    uint32_t valid, failed, base, end;
    struct bracket edge[EDGES];
    uint32_t start, end_seen, current, status, mi, ack, sp, h_video, beam_start, beam_end;
    uint32_t before[COUNTERS], after[COUNTERS];
    uint32_t first, last, left, right;
};

/* Keep the command and data placement fixed for every comparison. The
 * source starts on a 2 KiB page; its leading and trailing guards are outside it. */
#define LATE(name, alignment) __attribute__((aligned(alignment), section(".gnu.linkonce.b.accu64_" #name)))
static uint16_t texture[2 * TW + 32] LATE(texture_load_source, 64);
static uint16_t target[FB_WIDTH * FB_HEIGHT] LATE(texture_load_target, 64);
static uint32_t commands[112] LATE(texture_load_commands, 64);
static struct load_trial texture_load_runs[PASSES][SIZES][REPEATS][TAILS][OPS] LATE(texture_load_traces, 64);
static struct load_trial texture_publication[PUBLICATION] LATE(texture_load_publication, 64);
static volatile uint32_t *const vi = (void *)0xa4400000;
static volatile uint32_t *const ai = (void *)0xa4500000;
static const unsigned sizes[SIZES] = {128, 512, 2048};
static const unsigned repetitions[REPEATS] = {1, 16};

static uint32_t bus(const void *p)
{
    return (uintptr_t)p & 0x1fffffffu;
}

static uint16_t *load_source(void)
{
    return (uint16_t *)(((uintptr_t)(texture + 8) + SOURCE_BYTES - 1) &
                        ~(uintptr_t)(SOURCE_BYTES - 1));
}

static uint16_t texel(unsigned i, bool changed)
{
    return (uint16_t)(((i * 0x1ca7u + (changed ? 0x4f32 : 0xc637)) & 0xfffeu) | 1);
}

static void stage_source(bool changed)
{
    uint16_t *source = load_source();
    source[-1] = source[TW] = GUARD;
    for (unsigned i = 0; i < TW; ++i)
        source[i] = texel(i, changed);
    data_cache_hit_writeback_invalidate(source - 8, SOURCE_BYTES + 32);
}

static uint32_t stage_list(unsigned bytes, unsigned repeat, unsigned op, bool copy)
{
    const uint32_t setup[] = {
        0xe7000000, 0,                          /* PipeSync. */
        0xfd100000 | (TW - 1), bus(load_source()),
        0xf5100000, LOAD_TILE << 24,             /* RGBA16, TMEM 0, load tile. */
    };
    const uint32_t tail[] = {
        0xe6000000, 0,                          /* LoadSync for every arm. */
        0xe7000000, 0,
        0xff100000 | (FB_WIDTH - 1), bus(target),
        0xed000000, (FB_WIDTH * 4 << 12) | (FB_HEIGHT * 4),
        0xf5100400, 0x00080200,                 /* Render tile, line 1, TMEM 0. */
        0xf2000000, ((COPY_PIXELS - 1) * 4) << 12,
        0xef200000, 0,                          /* COPY, no alpha compare. */
        copy ? 0xe4000000 | ((COPY_X + COPY_PIXELS - 1) * 4 << 12) | (COPY_Y * 4) : 0,
        copy ? (COPY_X * 4 << 12) | (COPY_Y * 4) : 0,
        0, copy ? 0x10000400 : 0,
        0xe9000000, 0,                          /* FullSync for every arm. */
    };
    unsigned n = sizeof setup / sizeof *setup;
    memcpy(commands, setup, sizeof setup);
    _Static_assert(sizeof setup + 16 * 16 + sizeof tail <= sizeof commands, "texture list capacity");
    for (unsigned i = 0; i < repeat; ++i) {
        commands[n++] = op == NOPS ? 0 : 0xe6000000;
        commands[n++] = 0;
        commands[n++] = op == LOAD_BLOCK ? 0xf3000000 : 0;
        /* DXT=0: start at S=T=0 and keep the whole burst on one linear TMEM row. */
        commands[n++] = op == LOAD_BLOCK ? (LOAD_TILE << 24) | (((bytes / 2) - 1) << 12) : 0;
    }
    memcpy(commands + n, tail, sizeof tail);
    unsigned used = n * sizeof *commands + sizeof tail;
    data_cache_hit_writeback(commands, used);
    return bus(commands) + used;
}

static void watch(struct load_trial *r, unsigned edge, bool seen, uint32_t before, uint32_t start)
{
    if (r->valid & (1u << edge))
        return;
    if (seen) {
        r->edge[edge].hi = TICKS_READ() - start;
        r->valid |= 1u << edge;
    } else {
        r->edge[edge].lo = before;
    }
}

static void submit(struct load_trial *r, uint32_t end)
{
    const uint32_t all = (1u << EDGES) - 1;
    r->base = bus(commands);
    r->end = end;
    dpc[DPC_START] = r->base;
    dma_barrier();
    r->h_video = vi[9];
    r->beam_start = vi[4];

    for (unsigned i = 0; i < COUNTERS; ++i)
        r->before[i] = dpc[4 + i];
    const uint32_t t = TICKS_READ();
    dpc[DPC_END] = end;
    do {
        uint32_t before = TICKS_READ() - t;
        watch(r, RAW_DP, (*mi_interrupt & MI_DP) != 0, before, t);
        before = TICKS_READ() - t;
        watch(r, FETCHED, dpc[DPC_CURRENT] == end, before, t);
        before = TICKS_READ() - t;
        watch(r, ACCEPTED, !(dpc[DPC_STATUS] & (START_VALID | END_VALID)) &&
              dpc[DPC_END] == end, before, t);
    } while (r->valid != all && TICKS_READ() - t < TICKS_FROM_MS(10));
    r->mi = *mi_interrupt;
    r->start = dpc[DPC_START];
    r->end_seen = dpc[DPC_END];
    r->current = dpc[DPC_CURRENT];
    r->status = dpc[DPC_STATUS];

    for (unsigned i = 0; i < COUNTERS; ++i)
        r->after[i] = dpc[4 + i];
    r->sp = *sp_status;
    r->beam_end = vi[4];
    *mi_mode = 0x800;
    dma_barrier();
    r->ack = *mi_interrupt;
    if (r->valid != all || !(r->mi & MI_DP) || r->start != r->base ||
        r->end_seen != end || r->current != end || (r->status & DPC_BUSY) || (r->ack & MI_DP))
        r->failed |= COMPLETION;

    if ((r->sp & 0xf) != 1 || r->h_video)
        r->failed |= DEVICE_STATE;
}

static bool load_trial(struct load_trial *r, unsigned bytes, unsigned repeat, unsigned op,
                       bool copy, bool changed)
{
    struct load_trial prime = {0};
    stage_source(false);
    submit(&prime, stage_list(SOURCE_BYTES, 1, LOAD_BLOCK, false));
    if (prime.failed) {
        *r = prime;
        r->failed |= PRIME;
        return false;
    }

    if (changed)
        stage_source(true);
    for (unsigned i = 0; i < sizeof target / sizeof *target; ++i)
        target[i] = GUARD;
    data_cache_hit_writeback_invalidate(target, sizeof target);
    submit(r, stage_list(bytes, repeat, op, copy));
    const volatile uint16_t *const pixels = UncachedAddr(target);
    const volatile uint16_t *const source = UncachedAddr(load_source());
    r->first = pixels[COPY_OFFSET];
    r->last = pixels[COPY_OFFSET + COPY_PIXELS - 1];
    r->left = pixels[COPY_OFFSET - 1];
    r->right = pixels[COPY_OFFSET + COPY_PIXELS];

    for (unsigned i = 0; i < sizeof target / sizeof *target; ++i) {
        const bool covered = copy && i >= COPY_OFFSET && i < COPY_OFFSET + COPY_PIXELS;
        if (pixels[i] != (covered ? texel(i - COPY_OFFSET, changed && op == LOAD_BLOCK) : GUARD))
            r->failed |= COLOR;
    }
    if (source[-1] != GUARD || source[TW] != GUARD)
        r->failed |= SOURCE;
    for (unsigned i = 0; i < TW; ++i)
        if (source[i] != texel(i, changed))
            r->failed |= SOURCE;
    return !(r->failed & COMPLETION);
}

void accu_rdp_texture_load(struct accu_result *result)
{
    memset(texture_load_runs, 0, sizeof texture_load_runs);
    memset(texture_publication, 0, sizeof texture_publication);
    if ((*sp_status & 0xf) != 1) {
        accu_skip(result, 2);
        return;
    }
    /* A zero-length first descriptor has no bus payload. A full FIFO can
     * contain a second nonempty descriptor, even when AI_LEN reads zero. */
    if (ai[1] || (ai[3] & 0x80000000u)) {
        accu_skip(result, 4);
        return;
    }
    if (!accu_rdp_claim(result))
        return;
    uint32_t sr;
    __asm__ volatile("mfc0 %0,$12" : "=r"(sr));
    __asm__ volatile("mtc0 %0,$12; nop; nop; nop" :: "r"(sr & ~1u) : "memory");

    uint32_t h_video = vi[9];
    vi[9] = 0;
    dma_barrier();
    uint32_t failed = 0;
    for (unsigned pass = 0; pass < PASSES; ++pass)
        for (unsigned size = 0; size < SIZES; ++size)
            for (unsigned rep = 0; rep < REPEATS; ++rep)
                for (unsigned t = 0; t < TAILS; ++t)
                    for (unsigned o = 0; o < OPS; ++o) {
                        unsigned tail = (t + pass) % TAILS, op = (o + pass) % OPS;
                        struct load_trial *r = &texture_load_runs[pass][size][rep][tail][op];
                        bool complete = load_trial(r, sizes[size], repetitions[rep], op, tail, false);
                        failed |= r->failed;
                        if (!complete)
                            goto out;
                    }

    for (unsigned n = 0; n < PUBLICATION; ++n) {
        struct load_trial *r = &texture_publication[n];
        bool complete = load_trial(r, sizes[0], 1, n ? LOAD_BLOCK : NOPS, true, true);
        failed |= r->failed << 8;
        if (!complete)
            break;
    }
out:
    const uint32_t cannot_drain = COMPLETION | PRIME;

    if (failed & (cannot_drain | cannot_drain << 8))
        dpc[DPC_STATUS] = 0x20;  /* Flush any incomplete test-owned range. */
    vi[9] = h_video;
    data_cache_hit_writeback(texture_load_runs, sizeof texture_load_runs);
    data_cache_hit_writeback(texture_publication, sizeof texture_publication);
    accu_rdp_restore();
    __asm__ volatile("mtc0 %0,$12; nop; nop; nop" :: "r"(sr) : "memory");
    if (failed) {
        accu_exact(result, failed, 0);
        return;
    }
    /* Score one long no-draw contrast. Use both orderings and both edges
     * of each bracket. The remaining brackets and signed contrasts are
     * published independently, including the intermediate-size holdout. */
    for (unsigned pass = 0; pass < PASSES; ++pass) {
        const struct load_trial *r = texture_load_runs[pass][SIZES - 1][REPEATS - 1][0];
        const struct bracket load = r[LOAD_BLOCK].edge[RAW_DP], sync = r[LOAD_SYNC].edge[RAW_DP];
        const int32_t delta2 = (int32_t)(load.lo + load.hi) - (int32_t)(sync.lo + sync.hi);
        accu_timing_check(result, delta2, 2 * LOAD_MIN, 2 * LOAD_MAX);
    }
}

static void emit_trial(const struct load_trial *r, unsigned id, unsigned pass, unsigned bytes, unsigned rep,
                       unsigned tail, unsigned op, struct text_chunk *chunk, rdp_text_line emit)
{
    if (!r->base)
        return;
    emit(chunk, "ACCU64/1 RDPLOAD %u %u %u %u %u %u %x %x %u %u %u %u %u %u\n",
         id, pass, bytes, rep, tail, op, r->failed, r->valid,
         r->edge[ACCEPTED].lo, r->edge[ACCEPTED].hi, r->edge[FETCHED].lo, r->edge[FETCHED].hi,
         r->edge[RAW_DP].lo, r->edge[RAW_DP].hi);
    emit(chunk, "ACCU64/1 RDPLOADSTATE %u %u %u %u %u %u %06x %06x %06x %06x %06x %03x %02x %02x %03x %x %u %u %04x %04x %04x %04x\n",
         id, pass, bytes, rep, tail, op, r->base, r->end, r->start, r->end_seen,
         r->current, r->status, r->mi, r->ack, r->sp, r->h_video, r->beam_start, r->beam_end,
         r->first, r->last, r->left, r->right);
    emit(chunk, "ACCU64/1 RDPLOADCOUNTERS %u %u %u %u %u %u %x %x %x %x %x %x %x %x\n",
         id, pass, bytes, rep, tail, op,
         r->before[0], r->before[1], r->before[2], r->before[3],
         r->after[0], r->after[1], r->after[2], r->after[3]);
}

static void emit_delta(const struct load_trial *a, const struct load_trial *b, unsigned pass,
                       unsigned bytes, unsigned rep, unsigned tail, unsigned delta,
                       struct text_chunk *chunk, rdp_text_line emit)
{
    if (!(a->valid & b->valid & (1u << RAW_DP)))
        return;
    const struct bracket x = a->edge[RAW_DP], y = b->edge[RAW_DP];
    emit(chunk, "ACCU64/1 RDPLOADDELTA %u %u %u %u %u %u %d %d\n",
         RDP_TEXTURE_LOAD_ID, pass, bytes, rep, tail, delta,
         (int32_t)x.lo - (int32_t)y.hi, (int32_t)x.hi - (int32_t)y.lo);
}

static void emit_dxt(struct text_chunk *chunk, rdp_text_line emit);
static void emit_width(struct text_chunk *chunk, rdp_text_line emit);

void accu_rdp_texture_load_emit(unsigned id, struct text_chunk *chunk, rdp_text_line emit)
{
    if (id == RDP_TEXTURE_DXT_ID)
        emit_dxt(chunk, emit);
    if (id == RDP_TEXTURE_WIDTH_ID)
        emit_width(chunk, emit);
    if (id != RDP_TEXTURE_LOAD_ID)
        return;
    for (unsigned pass = 0; pass < PASSES; ++pass)
        for (unsigned size = 0; size < SIZES; ++size)
            for (unsigned rep = 0; rep < REPEATS; ++rep) {
                const unsigned bytes = sizes[size], n = repetitions[rep];
                for (unsigned tail = 0; tail < TAILS; ++tail) {
                    const struct load_trial *r = texture_load_runs[pass][size][rep][tail];
                    for (unsigned op = 0; op < OPS; ++op)
                        emit_trial(&r[op], RDP_TEXTURE_LOAD_ID, pass, bytes, n, tail, op, chunk, emit);
                    emit_delta(&r[LOAD_SYNC], &r[NOPS], pass, bytes, n, tail, 0, chunk, emit);
                    emit_delta(&r[LOAD_BLOCK], &r[LOAD_SYNC], pass, bytes, n, tail, 1, chunk, emit);
                }
                for (unsigned op = 0; op < OPS; ++op)
                    emit_delta(&texture_load_runs[pass][size][rep][1][op], &texture_load_runs[pass][size][rep][0][op],
                               pass, bytes, n, 1, op + 2, chunk, emit);
            }

    for (unsigned n = 0; n < PUBLICATION; ++n)
        emit_trial(&texture_publication[n], RDP_TEXTURE_LOAD_ID, PASSES, sizes[0], 1, 1, n ? LOAD_BLOCK : NOPS, chunk, emit);
}

enum { DXT_VALUES = 2, DXT_OPS = 2 };
/* The scored long DXT=512 no-draw pair is separated from the other
 * timing reports. See Nonzero-DXT texture-load timing in
 * docs/qualification/rdp-texture.md. */
enum { DXT_LOAD_MIN = 9900, DXT_LOAD_MAX = 11200 };
static const unsigned dx_steps[DXT_VALUES] = {256, 512};
struct dxt_trial {
    struct load_trial load;
    uint16_t even_first, even_last;
};
static struct dxt_trial (*dxt_runs)[DXT_VALUES][SIZES][REPEATS][TAILS][DXT_OPS];

static uint32_t stage_dxt_list(unsigned bytes, unsigned repeat, unsigned dxt, bool load, bool copy,
                               unsigned image_width)
{
    const unsigned line = 2048 / dxt;
    const unsigned width = image_width ? image_width : line * 4;
    const uint32_t head[] = {
        0xe7000000, 0,
        0xfd100000 | (width - 1), bus(load_source()),
        0xf5100000, LOAD_TILE << 24,
    };

    const uint32_t tail[] = {
        0xe6000000, 0,                         /* LoadSync. */
        0xe7000000, 0,                         /* PipeSync. */
        0xff100000 | (FB_WIDTH - 1), bus(target),
        0xed000000, (FB_WIDTH * 4 << 12) | (FB_HEIGHT * 4),
        0xf5100000 | (line << 9), 0x00080200,  /* Render tile with the loaded row pitch. */
        0xf2000000, (((COPY_PIXELS - 1) * 4) << 12) | 4,
        0xef200000, 0,
    };
    unsigned n = sizeof head / sizeof *head;
    memcpy(commands, head, sizeof head);
    _Static_assert(sizeof head + 16 * 16 + sizeof tail + 5 * 8 <= sizeof commands,
                   "DXT command list capacity");
    for (unsigned i = 0; i < repeat; ++i) {
        commands[n++] = 0xe6000000;
        commands[n++] = 0;
        commands[n++] = load ? 0xf3000000 : 0;
        commands[n++] = load ? (LOAD_TILE << 24) | ((bytes / 2 - 1) << 12) | dxt : 0;
    }

    memcpy(commands + n, tail, sizeof tail);
    n += sizeof tail / sizeof *tail;
    for (unsigned row = 0; row < 2; ++row) {
        const unsigned y = (COPY_Y - 1 + row) * 4;
        commands[n++] = copy ? 0xe4000000 | ((COPY_X + COPY_PIXELS - 1) * 4 << 12) | y : 0;
        commands[n++] = copy ? (COPY_X * 4 << 12) | y : 0;
        commands[n++] = copy ? row * 32 : 0; /* Initial T, in s10.5. */
        commands[n++] = copy ? 0x10000400 : 0;
    }
    commands[n++] = 0xe9000000;
    commands[n++] = 0;
    data_cache_hit_writeback(commands, n * sizeof *commands);
    return bus(commands) + n * sizeof *commands;
}

static bool dxt_trial(struct dxt_trial *r, unsigned bytes, unsigned repeat, unsigned dxt,
                      bool load, bool copy, unsigned image_width)
{
    struct load_trial prime = {0};
    stage_source(false);
    submit(&prime, stage_dxt_list(SOURCE_BYTES, 1, dxt, true, false, 0));
    if (prime.failed) {
        r->load = prime;
        r->load.failed |= PRIME;
        return false;
    }

    /* Each measured list has the same backing texture. The draw sees the
       older TMEM seed until one of the measured loads publishes the new one. */
    stage_source(true);
    for (unsigned i = 0; i < sizeof target / sizeof *target; ++i)
        target[i] = GUARD;
    data_cache_hit_writeback_invalidate(target, sizeof target);
    submit(&r->load, stage_dxt_list(bytes, repeat, dxt, load, copy, image_width));

    const volatile uint16_t *const pixels = UncachedAddr(target);
    const volatile uint16_t *const source = UncachedAddr(load_source());
    const unsigned even = COPY_OFFSET - FB_WIDTH;
    const unsigned width = (2048 / dxt) * 4;
    r->even_first = pixels[even];
    r->even_last = pixels[even + COPY_PIXELS - 1];
    r->load.first = pixels[COPY_OFFSET];
    r->load.last = pixels[COPY_OFFSET + COPY_PIXELS - 1];
    r->load.left = pixels[COPY_OFFSET - 1];
    r->load.right = pixels[COPY_OFFSET + COPY_PIXELS];

    for (unsigned i = 0; i < sizeof target / sizeof *target; ++i) {
        unsigned tex_x = (i % FB_WIDTH) - COPY_X;
        unsigned tex_y = (i / FB_WIDTH) - (COPY_Y - 1);
        const bool covered = copy && tex_x < COPY_PIXELS && tex_y < 2;
        if (pixels[i] != (covered ? texel(tex_y * width + tex_x, load) : GUARD))
            r->load.failed |= COLOR;
    }
    if (source[-1] != GUARD || source[TW] != GUARD)
        r->load.failed |= SOURCE;

    for (unsigned i = 0; i < TW; ++i)
        if (source[i] != texel(i, true))
            r->load.failed |= SOURCE;
    return !(r->load.failed & COMPLETION);
}

struct dxt_state { uint32_t sr, h_video; };

static bool claim_dxt(struct accu_result *result, struct dxt_state *state)
{
    if ((*sp_status & 0xf) != 1) {
        accu_skip(result, 2);
        return false;
    }
    if (ai[1] || (ai[3] & 0x80000000u)) {
        accu_skip(result, 4);
        return false;
    }

    if (!accu_rdp_claim(result))
        return false;
    __asm__ volatile("mfc0 %0,$12" : "=r"(state->sr));
    __asm__ volatile("mtc0 %0,$12; nop; nop; nop" :: "r"(state->sr & ~1u) : "memory");
    state->h_video = vi[9];
    vi[9] = 0;
    dma_barrier();
    return true;
}

static void release_dxt(const struct dxt_state *state, uint32_t failed)
{
    if (failed & (COMPLETION | PRIME))
        dpc[DPC_STATUS] = 0x20;
    vi[9] = state->h_video;
    dma_barrier();
    accu_rdp_restore();
    __asm__ volatile("mtc0 %0,$12; nop; nop; nop" :: "r"(state->sr) : "memory");
}

__attribute__((cold)) void accu_rdp_texture_dxt(struct accu_result *result)
{
    static __typeof__(*dxt_runs) layout[PASSES] ACCU_TRACE_LAYOUT;
    dxt_runs = accu_trace_work(&layout, sizeof layout);
    memset(dxt_runs, 0, PASSES * sizeof *dxt_runs);
    struct dxt_state state;
    if (!claim_dxt(result, &state))
        return;
    uint32_t failed = 0;

    for (unsigned pass = 0; pass < PASSES; ++pass)
        for (unsigned mode = 0; mode < DXT_VALUES; ++mode)
            for (unsigned size = 0; size < SIZES; ++size)
                for (unsigned rep = 0; rep < REPEATS; ++rep)
                    for (unsigned t = 0; t < TAILS; ++t)
                        for (unsigned o = 0; o < DXT_OPS; ++o) {
                            const unsigned d = (mode + pass) % DXT_VALUES;
                            const unsigned tail = (t + pass) % TAILS, op = (o + pass) % DXT_OPS;
                            struct dxt_trial *r = &dxt_runs[pass][d][size][rep][tail][op];
                            const bool complete = dxt_trial(r, sizes[size], repetitions[rep],
                                                            dx_steps[d], op, tail, 0);
                            failed |= r->load.failed;
                            if (!complete)
                                goto out;
                        }
out:
    data_cache_hit_writeback(dxt_runs, PASSES * sizeof *dxt_runs);

    data_cache_hit_writeback(&dxt_runs, sizeof dxt_runs);
    release_dxt(&state, failed);
    if (failed) {
        accu_exact(result, failed, 0);
        return;
    }

    /* Measure the long no-draw DXT=512 case. All other contrasts and the
       two edges of every bracket are emitted independently. */
    for (unsigned pass = 0; pass < PASSES; ++pass) {
        const struct dxt_trial *r = dxt_runs[pass][DXT_VALUES - 1][SIZES - 1][REPEATS - 1][0];
        const struct bracket sync = r[0].load.edge[RAW_DP], load = r[1].load.edge[RAW_DP];
        const int32_t delta2 = (int32_t)(load.lo + load.hi) - (int32_t)(sync.lo + sync.hi);
        accu_timing_check(result, delta2, 2 * DXT_LOAD_MIN, 2 * DXT_LOAD_MAX);
    }
}

static void emit_dxt(struct text_chunk *chunk, rdp_text_line emit)
{
    if (!dxt_runs)
        return;
    for (unsigned pass = 0; pass < PASSES; ++pass)
        for (unsigned d = 0; d < DXT_VALUES; ++d)
            for (unsigned size = 0; size < SIZES; ++size)
                for (unsigned rep = 0; rep < REPEATS; ++rep)
                    for (unsigned t = 0; t < TAILS; ++t) {
                        const unsigned key = pass * DXT_VALUES + d;
                        const unsigned bytes = sizes[size], n = repetitions[rep];
                        const struct dxt_trial *r = dxt_runs[pass][d][size][rep][t];
                        for (unsigned o = 0; o < DXT_OPS; ++o) {
                            if (!r[o].load.base)
                                continue;
                            emit_trial(&r[o].load, RDP_TEXTURE_DXT_ID, key, bytes, n, t,
                                       o ? LOAD_BLOCK : LOAD_SYNC, chunk, emit);
                            emit(chunk, "ACCU64/1 RDPDXTPIXEL %u %u %u %u %u %u %04x %04x\n",
                                 RDP_TEXTURE_DXT_ID, key, bytes, n, t, o ? LOAD_BLOCK : LOAD_SYNC,
                                 r[o].even_first, r[o].even_last);
                        }
                        for (unsigned e = 0; e < EDGES; ++e) {
                            if (!(r[0].load.valid & r[1].load.valid & (1u << e)))
                                continue;
                            const struct bracket sync = r[0].load.edge[e], load = r[1].load.edge[e];
                            emit(chunk, "ACCU64/1 RDPDXTDELTA %u %u %u %u %u %u %d %d\n",
                                 RDP_TEXTURE_DXT_ID, key, bytes, n, t, e,
                                 (int32_t)load.lo - (int32_t)sync.hi,
                                 (int32_t)load.hi - (int32_t)sync.lo);
                        }
                    }
}

enum {
    WIDTH_PASSES = 4, WIDTH_ARMS = 2, WIDTH_32 = 0, WIDTH_1 = 1,
    WIDTH_DXT = 256, WIDTH_LOADS = 16, READ_COLS = 32, READ_ROWS = 32,
    READ_X = 4, READ_Y = 2, READ_WIDTH = 40, READ_HEIGHT = 36,
    BAD_READBACK = 32, BAD_COMMANDS = 64,
};
/* Width-one raw DP midpoint. See SetTextureImage width during LoadBlock
 * in docs/qualification/rdp-texture.md for the measured bounds.
 * The paired width skew remains visible separately. */
enum { WIDTH_DP_MIN = 10500, WIDTH_DP_MAX = 11400 };
static const unsigned image_widths[WIDTH_ARMS] = {32, 1};

struct width_trial {
    struct dxt_trial timed;
    uint32_t image, source, list_hash, pixels_hash, bad_pixels, bad_guards, readback_failed;
};

struct width_trace {
    struct width_trial runs[WIDTH_PASSES][WIDTH_ARMS];
    _Alignas(64) uint16_t pixels[READ_WIDTH * READ_HEIGHT];
};
static struct width_trace *width_trace;

/* Different texture loads can produce the same final colors. Check which commands
 * were submitted independently of the readback. */
static uint32_t command_signature(const struct load_trial *r)
{
    unsigned words = (r->end - r->base) / sizeof *commands;
    uint32_t h = 2166136261u;
    for (unsigned i = 0; i < words; ++i) {
        /* Word two is SetTextureImage. Its width is the sole variable. */
        uint32_t word = i == 2 ? commands[i] & ~0xfffu : commands[i];
        h = (h ^ word) * 16777619u;
    }
    return h;
}

static bool readback_source(struct width_trial *r)
{
    uint16_t *pixels = width_trace->pixels;
    for (unsigned i = 0; i < READ_WIDTH * READ_HEIGHT; ++i)
        pixels[i] = GUARD;
    data_cache_hit_writeback_invalidate(pixels, sizeof width_trace->pixels);

    /* Read all loaded rows after both timing brackets have closed. The
       render tile has the same pitch and samples the same TMEM in each arm. */
    const uint32_t list[] = {
        0xe7000000, 0,
        0xff100000 | (READ_WIDTH - 1), bus(pixels),
        0xed000000, (READ_WIDTH * 4 << 12) | (READ_HEIGHT * 4),
        0xf5100000 | ((2048 / WIDTH_DXT) << 9), 0x00080200,
        0xf2000000, ((READ_COLS - 1) * 4 << 12) | ((READ_ROWS - 1) * 4),
        0xef200000, 0,
        0xe4000000 | ((READ_X + READ_COLS - 1) * 4 << 12) | ((READ_Y + READ_ROWS - 1) * 4),
        (READ_X * 4 << 12) | (READ_Y * 4), 0, 0x10000400,
        0xe9000000, 0,
    };

    memcpy(commands, list, sizeof list);
    data_cache_hit_writeback(commands, sizeof list);
    struct load_trial readback = {0};
    submit(&readback, bus(commands) + sizeof list);
    r->readback_failed = readback.failed;

    const volatile uint16_t *const sample = UncachedAddr(pixels);
    uint32_t h = 2166136261u;
    for (unsigned i = 0; i < READ_WIDTH * READ_HEIGHT; ++i) {
        const unsigned x = i % READ_WIDTH - READ_X, y = i / READ_WIDTH - READ_Y;
        const uint16_t value = sample[i];
        if (x < READ_COLS && y < READ_ROWS) {
            h = (h ^ value) * 16777619u;
            r->bad_pixels += value != texel(y * READ_COLS + x, true);
        } else {
            r->bad_guards += value != GUARD;
        }
    }
    r->pixels_hash = h;
    return !(readback.failed & COMPLETION);
}

__attribute__((cold)) void accu_rdp_texture_width(struct accu_result *result)
{
    static __typeof__(*width_trace) layout ACCU_TRACE_LAYOUT;
    width_trace = accu_trace_work(&layout, sizeof layout);
    memset(width_trace->runs, 0, sizeof width_trace->runs);
    struct dxt_state state;
    if (!claim_dxt(result, &state))
        return;

    uint32_t failed = 0;
    for (unsigned pass = 0; pass < WIDTH_PASSES; ++pass) {
        struct width_trial *r = width_trace->runs[pass];
        for (unsigned i = 0; i < WIDTH_ARMS; ++i) {
            const unsigned arm = (i + pass) % WIDTH_ARMS;
            const unsigned width = image_widths[arm];
            struct width_trial *trial = &r[arm];
            struct load_trial *timed = &trial->timed.load;
            const bool complete = dxt_trial(&trial->timed, SOURCE_BYTES, WIDTH_LOADS, WIDTH_DXT,
                                            true, false, width);
            failed |= timed->failed;
            if (!complete)
                goto out;
            trial->image = commands[2];
            trial->source = commands[3];
            trial->list_hash = command_signature(timed);
            if (trial->image != (0xfd100000 | (width - 1)) || trial->source != bus(load_source()))
                failed |= BAD_COMMANDS;

            const bool readback_complete = readback_source(trial);
            if (trial->bad_pixels || trial->bad_guards || trial->readback_failed)
                failed |= BAD_READBACK;
            if (!readback_complete) {
                failed |= COMPLETION;
                goto out;
            }
        }
        if (r[WIDTH_1].list_hash != r[WIDTH_32].list_hash ||
            r[WIDTH_1].timed.load.end != r[WIDTH_32].timed.load.end)
            failed |= BAD_COMMANDS;
    }
out:
    data_cache_hit_writeback(width_trace->runs, sizeof width_trace->runs);

    data_cache_hit_writeback(&width_trace, sizeof width_trace);
    release_dxt(&state, failed);
    if (failed)
        accu_exact(result, failed, 0);
    else {
        for (unsigned pass = 0; pass < WIDTH_PASSES; ++pass) {
            const struct bracket dpi = width_trace->runs[pass][WIDTH_1].timed.load.edge[RAW_DP];
            accu_timing_check(result, dpi.lo + dpi.hi, 2 * WIDTH_DP_MIN, 2 * WIDTH_DP_MAX);
        }
    }
}

static void emit_width(struct text_chunk *chunk, rdp_text_line emit)
{
    if (!width_trace)
        return;
    for (unsigned pass = 0; pass < WIDTH_PASSES; ++pass) {
        const struct width_trial *r = width_trace->runs[pass];
        for (unsigned arm = 0; arm < WIDTH_ARMS; ++arm) {
            const struct width_trial *trial = &r[arm];
            if (!trial->timed.load.base)
                continue;
            emit_trial(&trial->timed.load, RDP_TEXTURE_WIDTH_ID, pass, SOURCE_BYTES, WIDTH_LOADS,
                       0, image_widths[arm], chunk, emit);
            emit(chunk, "ACCU64/1 RDPWIDTH %u %u %u %08x %06x %08x %08x %u %u %x\n",
                 RDP_TEXTURE_WIDTH_ID, pass, image_widths[arm], trial->image, trial->source,
                 trial->list_hash, trial->pixels_hash, trial->bad_pixels, trial->bad_guards,
                 trial->readback_failed);
        }

        const struct load_trial *wide = &r[WIDTH_32].timed.load, *narrow = &r[WIDTH_1].timed.load;
        for (unsigned e = 0; e < EDGES; ++e) {
            if (!(wide->valid & narrow->valid & (1u << e)))
                continue;
            const struct bracket x = narrow->edge[e], y = wide->edge[e];
            emit(chunk, "ACCU64/1 RDPWIDTHDELTA %u %u %u %d %d\n", RDP_TEXTURE_WIDTH_ID, pass, e,
                 (int32_t)x.lo - (int32_t)y.hi, (int32_t)x.hi - (int32_t)y.lo);
        }
    }
}
