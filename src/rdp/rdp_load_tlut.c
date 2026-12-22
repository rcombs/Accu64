#include "rdp_test.h"
#include "rdram_fixtures.h"

#include <rdk.h>

enum { PRIOR, SINGLE, SEED, TARGET, READBACK, STAGES };
enum { FORWARD, REVERSED, CASES };
enum { EARLY, SETTLED, SAMPLES };
enum {
    TEXELS = 2048, GUARD_TEXELS = 16, PREFILL = 0x1862, LOAD_TILE = 1,
    FIRST_S = 52, LAST_S = 84, FIRST_T = 58, LAST_T = 102,
    BAD_FETCH = 1, BAD_IRQ = 2, BAD_STATUS = 4, BAD_SP = 8,
    BAD_ACK = 16, BAD_DATA = 32, BAD_PRECONDITION = 64,
    DPC_IDLE = 0x80, DPC_TLUT_STALL = 0xf0,
};

struct tlut_sample {
    uint32_t lo, hi, current, status, mi, sp;
    uint32_t clock, buffer_busy, pipe_busy, tmem;
};

struct tlut_run {
    uint32_t base, end, fetched_lo, fetched_hi, dp_lo, dp_hi;
    uint32_t start_seen, end_seen, before_mi, ack, mismatch, guards, hash, failed;
    struct tlut_sample sample[SAMPLES];
};

struct tlut_work {
    _Alignas(64) uint32_t commands[32];
    _Alignas(64) uint16_t texels[TEXELS];
    _Alignas(64) uint16_t seed[TEXELS];
    _Alignas(64) uint16_t frame[TEXELS + 2 * GUARD_TEXELS];
};

#define LATE(name) __attribute__((section(".gnu.linkonce.b.accu64_tlut_" #name)))
#define work ((struct tlut_work *)ACCU_SCRATCH(rdp_tlut_work))
ACCU_SCRATCH_CHECK(rdp_tlut_work, sizeof(struct tlut_work), 64);
static struct tlut_run runs[CASES][STAGES] LATE(runs);

static uint32_t bus(const void *p)
{
    return (uintptr_t)p & 0x1fffffffu;
}

static uint16_t source_texel(unsigned i)
{
    return ((i * 1877u + 0x3856u) & 0x7ffeu) | 1;
}

static uint16_t seed_texel(unsigned i)
{
    return 0x8007u | (((853u * i + 41u) & 2047u) << 4);
}

static uint32_t coords(unsigned s, unsigned t)
{
    return (s * 4 << 12) | (t * 4);
}

static unsigned list_palette(unsigned stage, bool reversed)
{
    const unsigned s0 = reversed && stage == TARGET ? LAST_S : FIRST_S;
    const unsigned s1 = reversed && stage == TARGET ? FIRST_S : LAST_S;
    const unsigned t1 = stage == SINGLE ? FIRST_T : LAST_T;
    const uint32_t list[] = {
        0xe7000000, 0,                        /* PipeSync. */
        0xef000000, 0,
        0xfd100000, bus(work->texels),        /* RGBA16 source, width 1. */
        0xf5000000, LOAD_TILE << 24,         /* Tile 1, line and TMEM base zero. */
        stage == PRIOR ? 0 : 0xf0000000 | coords(s0, FIRST_T),
        stage == PRIOR ? 0 : (LOAD_TILE << 24) | coords(s1, t1),
        0xe9000000, 0,                        /* Immediately following FullSync. */
    };
    memcpy(work->commands, list, sizeof list);
    return sizeof list;
}

static unsigned list_tmem(bool seed)
{
    const uint32_t upload[] = {
        0xe7000000, 0, 0xfd10001f, bus(work->seed),
        0xf5101000, 0x07000000, 0xe6000000, 0,
        0xf4000000, 0x0707c0fc,              /* RGBA16 32 × 64, covering all TMEM. */
    };
    const uint32_t readback[] = {
        0xe7000000, 0, 0xf5101000, 0, 0xf2000000, 0x0007c0fc,
        0xff10001f, bus(work->frame + GUARD_TEXELS), 0xed000000, 0x00080100,
        0xef200000, 0, 0xe407c0fc, 0, 0, 0x10000400, 0xe9000000, 0,
    };
    _Static_assert(sizeof upload + sizeof readback <= sizeof work->commands, "palette list capacity");
    unsigned bytes = 0;
    if (seed) {
        memcpy(work->commands, upload, sizeof upload);
        bytes = sizeof upload;
    }

    memcpy((char *)work->commands + bytes, readback, sizeof readback);
    for (unsigned i = 0; i < sizeof work->frame / sizeof work->frame[0]; ++i)
        work->frame[i] = PREFILL;
    data_cache_hit_writeback_invalidate(work->frame, sizeof work->frame);
    return bytes + sizeof readback;
}

static void sample(struct tlut_sample *s, uint32_t t)
{
    s->lo = TICKS_READ() - t;
    s->current = dpc[DPC_CURRENT];
    s->status = dpc[DPC_STATUS];
    s->mi = *mi_interrupt;
    s->sp = *sp_status;
    s->clock = dpc[4];
    s->buffer_busy = dpc[5];
    s->pipe_busy = dpc[6];
    s->tmem = dpc[7];
    s->hi = TICKS_READ() - t;
}

static void watch(struct tlut_run *r, uint32_t t, bool stalled)
{
    const uint32_t deadline = TICKS_FROM_MS(stalled ? 80 : 10);
    do {
        if (!r->fetched_hi) {
            const uint32_t before = TICKS_READ() - t;
            if (dpc[DPC_CURRENT] == r->end)
                r->fetched_hi = TICKS_READ() - t;
            else
                r->fetched_lo = before;
        }

        if (!r->dp_hi) {
            const uint32_t before = TICKS_READ() - t;
            if (*mi_interrupt & MI_DP)
                r->dp_hi = TICKS_READ() - t;
            else
                r->dp_lo = before;
        }
        if (!r->sample[EARLY].hi && TICKS_READ() - t >= TICKS_FROM_MS(1))
            sample(&r->sample[EARLY], t);

        if (!stalled && r->dp_hi && r->fetched_hi && !(dpc[DPC_STATUS] & DPC_BUSY))
            break;
    } while (TICKS_READ() - t < deadline);
    sample(&r->sample[SETTLED], t);
}

static void check_readback(struct tlut_run *r)
{
    volatile const uint16_t *const frame = UncachedAddr(work->frame);
    r->hash = 2166136261u;
    for (unsigned i = 0; i < TEXELS; ++i) {
        const uint16_t pixel = frame[GUARD_TEXELS + i];
        r->mismatch += pixel != seed_texel(i);
        r->hash = (r->hash ^ pixel) * 16777619u;
    }

    for (unsigned i = 0; i < GUARD_TEXELS; ++i) {
        r->guards += frame[i] != PREFILL;
        r->guards += frame[GUARD_TEXELS + TEXELS + i] != PREFILL;
    }
    if (r->mismatch || r->guards)
        r->failed |= BAD_DATA;
}

static bool submit(struct tlut_run *r, unsigned stage, bool reversed)
{
    const bool stalled = stage == TARGET && !reversed;
    const bool draws = stage == SEED || stage == READBACK;
    const unsigned bytes = draws ? list_tmem(stage == SEED) : list_palette(stage, reversed);
    data_cache_hit_writeback(work->commands, bytes);
    r->base = bus(work->commands);
    r->end = r->base + bytes;
    r->before_mi = *mi_interrupt;

    if (r->before_mi & MI_DP) {
        r->failed = BAD_PRECONDITION;
        return false;
    }
    dpc[DPC_START] = r->base;
    dma_barrier();
    const uint32_t t = TICKS_READ();
    dpc[DPC_END] = r->end;
    dma_barrier();
    watch(r, t, stalled);
    r->start_seen = dpc[DPC_START];
    r->end_seen = dpc[DPC_END];

    const struct tlut_sample *const settled = &r->sample[SETTLED];
    if (!r->fetched_hi || r->start_seen != r->base || r->end_seen != r->end ||
        settled->current != r->end)
        r->failed |= BAD_FETCH;
    if ((r->dp_hi != 0) == stalled || ((settled->mi & MI_DP) != 0) == stalled)
        r->failed |= BAD_IRQ;
    if (settled->status != (stalled ? DPC_TLUT_STALL : DPC_IDLE))
        r->failed |= BAD_STATUS;
    if ((settled->sp & 15) != 1 || (settled->mi & 1))
        r->failed |= BAD_SP;

    if (stalled) {
        const struct tlut_sample *const early = &r->sample[EARLY];
        if (early->current != settled->current)
            r->failed |= BAD_FETCH;
        if (early->status != settled->status)
            r->failed |= BAD_STATUS;
        if ((early->sp & 15) != 1 || (early->mi & 1))
            r->failed |= BAD_SP;
    }
    *mi_mode = 0x800;
    dma_barrier();
    r->ack = *mi_interrupt;

    if (r->ack & MI_DP)
        r->failed |= BAD_ACK;
    if (draws && r->dp_hi && settled->current == r->end)
        check_readback(r);
    return !r->failed;
}

/* The tile coordinates determine which palette entries are requested. Compare the
 * command stream and completion for forward and reversed bounds. */
static void tlut_case(struct accu_result *result, bool reversed)
{
    struct tlut_run *const row = runs[reversed];
    memset(row, 0, sizeof runs[0]);
    if ((*sp_status & 15) != 1 || (*mi_interrupt & 1)) {
        accu_skip(result, 2);
        return;
    }
    if (!accu_rdp_claim(result))
        return;

    for (unsigned i = 0; i < TEXELS; ++i) {
        work->texels[i] = source_texel(i);
        work->seed[i] = seed_texel(i);
    }
    data_cache_hit_writeback_invalidate(work->texels, sizeof work->texels);
    data_cache_hit_writeback(work->seed, sizeof work->seed);

    for (unsigned stage = PRIOR; stage <= (reversed ? READBACK : TARGET); ++stage) {
        if (!reversed && stage == SEED)
            continue;
        if (!submit(&row[stage], stage, reversed))
            break;
    }
    uint32_t failed = 0;
    for (unsigned stage = 0; stage < STAGES; ++stage)
        failed |= row[stage].failed;

    volatile const uint16_t *const source = UncachedAddr(work->texels);
    for (unsigned i = 0; i < TEXELS; ++i)
        if (source[i] != source_texel(i))
            failed |= BAD_DATA;
    data_cache_hit_writeback(row, sizeof runs[0]);
    accu_exact(result, failed, 0);
}

void accu_rdp_tlut_forward(struct accu_result *result)
{
    tlut_case(result, false);
}

void accu_rdp_tlut_reversed(struct accu_result *result)
{
    tlut_case(result, true);
}

void accu_rdp_tlut_emit(unsigned id, struct text_chunk *chunk, rdp_text_line emit)
{
    if (id != RDP_TLUT_FORWARD_ID && id != RDP_TLUT_REVERSED_ID)
        return;
    const struct tlut_run *const row = runs[id == RDP_TLUT_REVERSED_ID];
    for (unsigned stage = 0; stage < STAGES; ++stage) {
        const struct tlut_run *const r = &row[stage];
        if (!r->base)
            continue;
        emit(chunk, "ACCU64/1 RDPCLUT %u %u %02x %06x %06x %06x %06x %02x %02x %u %u %u %u %u %u %08x\n",
             id, stage, r->failed, r->base, r->end, r->start_seen, r->end_seen, r->before_mi, r->ack,
             r->fetched_lo, r->fetched_hi, r->dp_lo, r->dp_hi, r->mismatch, r->guards, r->hash);

        for (unsigned phase = 0; phase < SAMPLES; ++phase) {
            const struct tlut_sample *const s = &r->sample[phase];
            if (!s->hi)
                continue;
            emit(chunk, "ACCU64/1 RDPCLUTEDGE %u %u %u %u %u %06x %03x %02x %03x %06x %06x %06x %06x\n",
                 id, stage, phase, s->lo, s->hi, s->current, s->status, s->mi, s->sp,
                 s->clock, s->buffer_busy, s->pipe_busy, s->tmem);
        }
    }
}
