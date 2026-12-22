#include "rdp_test.h"
#include "rdram_fixtures.h"

#include <rdk.h>

enum { CONTROL, ORDINARY, MAPPED, WIDTH_2049, WIDTH_2689, WIDTH_3329, CASES };
enum { NO_BLOCK, PASSING_BLOCK, STALL_BLOCK, FORWARD_BLOCK, SWAPPED_BLOCK, SPAN_2049, SPAN_2689 };
enum { BEFORE = 1, WRAP = 2, ALTERNATE_IMAGE = 4 };
enum {
    MAX_ARMS = 5, TILE_OFFSET = 0x178, BLOCK_OFFSET = 0x120,
    LOW_OFFSET = 0x40, LOW_BYTES = 0x200, SOURCE_BYTES = 0xa000,
    BAD_FETCH = 1, BAD_IRQ = 2, BAD_STATUS = 4, BAD_SP = 8,
    BAD_ACK = 16, BAD_SOURCE = 32, BAD_RESTORE = 64,
    IDLE = 0x80, LOAD_STALLED = 0xe0,
};

struct block_arm {
    uint8_t shape, flags;
    bool stalling;
};

/* Compare controls with one source and command address. The before marker is
 * the last range because the LoadBlock can affect a subsequent texture load
 * even when the marker itself has raised DP. */
static const struct block_arm control_arms[] = {
    {NO_BLOCK, 0, false},
    {PASSING_BLOCK, 0, false},
    {FORWARD_BLOCK, 0, false},
    {SWAPPED_BLOCK, 0, false},
    {STALL_BLOCK, BEFORE, false},
};
static const struct block_arm ordinary_arms[] = {{STALL_BLOCK, 0, true}};
static const struct block_arm mapped_arms[] = {
    {NO_BLOCK, WRAP | ALTERNATE_IMAGE, false},
    {STALL_BLOCK, WRAP | ALTERNATE_IMAGE, true},
};

/* Each width holdout runs alone. The blocked texture stage needs a cold restart. */
static const struct block_arm width_arms[] = {
    {SPAN_2049, 0, false},
    {SPAN_2689, 0, true},
    {STALL_BLOCK, 0, true},
};

struct block_words {
    uint16_t sl, tl, sh, dxt;
};
static const struct block_words geometry[] = {
    [PASSING_BLOCK] = {4043, 1012, 3083, 948},
    [STALL_BLOCK] = {2507, 900, 1739, 852},
    [FORWARD_BLOCK] = {151, 900, 3479, 852}, /* Same 12-bit span, increasing S. */
    [SWAPPED_BLOCK] = {1739, 900, 2507, 852},
    [SPAN_2049] = {2507, 900, 459, 852},
    [SPAN_2689] = {2507, 900, 1099, 852},
};

struct block_edge {
    uint32_t count_lo, count_hi, start, end, current, status, mi, sp, clock, tmem;
};
struct block_submission {
    uint32_t start, end, fetch_lo, fetch_hi, dp_lo, dp_hi, before_mi, ack, failed;
    struct block_edge settled;
};
struct block_trace {
    uint32_t source, shape, flags, bytes, failed;
    struct block_submission prime, range;
};
struct block_case {
    struct block_trace arm[MAX_ARMS];
    uint32_t restored;
};
struct block_work {
    _Alignas(4096) uint16_t texels[SOURCE_BYTES / 2];
    _Alignas(128) uint32_t command[0x200 / 4];
};

#define LATE(name) __attribute__((section(".gnu.linkonce.b.accu64_rdp_loadblock_" #name)))
static struct block_case *block_trace LATE(trace);
#define work ((struct block_work *)ACCU_SCRATCH(rdp_block_work))
ACCU_SCRATCH_CHECK(rdp_block_work, sizeof(struct block_work), 4096);

static uint32_t bus(const void *p)
{
    return (uintptr_t)p & 0x1fffffffu;
}

static uint16_t tag(unsigned i)
{
    return ((i * 1877u + (i >> 12) * 0x4218u + 0x35d6u) & 0xfffeu) | 1;
}

static uint32_t coords(unsigned s, unsigned t)
{
    return (s << 12) | t;
}

static unsigned set_prime(uint32_t source)
{
    const uint32_t commands[] = {
        0xe7000000, 0, 0xfd100000, source,
        0xf5100000, 0x07000000, 0xe6000000, 0,
        0xf3000000, 0x070ff200, 0xe7000000, 0, /* Independent upload into tile 7. */
        0xefb82c3f, 0x0f0a4000, 0xe9000000, 0, /* Leave the fill-mode setup live. */
    };
    memcpy(work->command, commands, sizeof commands);
    return sizeof commands;
}

static unsigned set_range(const struct block_arm *a)
{
    memset(work->command, 0, sizeof work->command);
    uint32_t *const words = work->command;
    words[0] = 0xe8000000; /* TileSync. */
    words[4] = 0xf5000000; /* Tile 3, RGBA4, line and TMEM base zero. */
    words[5] = 0x03000000;
    words[6] = 0xf5080300; /* Tile 4, RGBA8, line 1, TMEM qword 256. */
    words[7] = 0x04290010;
    if (a->shape != NO_BLOCK) {
        const struct block_words *const g = &geometry[a->shape];
        words[BLOCK_OFFSET / 4] = 0xf3000000 | coords(g->sl, g->tl);
        words[BLOCK_OFFSET / 4 + 1] = 0x03000000 | coords(g->sh, g->dxt);
    }
    unsigned marker = TILE_OFFSET;
    if (!(a->flags & BEFORE)) {
        words[marker / 4] = 0xf4000000 | coords(4 * 787, 4 * 311);
        words[marker / 4 + 1] = 0x04000000 | coords(4 * 979, 4 * 326);
        marker += 8;
    }
    words[marker / 4] = 0xe9000000;
    return marker + 8;
}

static void stage_wrapped(unsigned bytes)
{
    volatile uint32_t *const low = (void *)0xa0000000;
    for (unsigned i = 0; i < LOW_BYTES / 4; ++i)
        low[i] = 0;
    for (unsigned i = 0; i < bytes / 4; ++i)
        low[LOW_OFFSET / 4 + i] = work->command[i];
    dma_barrier();
}

static bool submit(struct block_submission *r, unsigned bytes, bool wrapped, bool stalling)
{
    if (wrapped) {
        stage_wrapped(bytes);
        r->start = 0xfffff8;
        r->end = LOW_OFFSET + bytes;
    } else {
        data_cache_hit_writeback(work->command, bytes);
        r->start = bus(work->command);
        r->end = r->start + bytes;
    }
    r->before_mi = *mi_interrupt;
    dpc[DPC_START] = r->start;
    dma_barrier();

    const uint32_t epoch = TICKS_READ(), timeout = TICKS_FROM_MS(stalling ? 80 : 10);
    dpc[DPC_END] = r->end;
    dma_barrier();
    do {
        if (!r->fetch_hi) {
            uint32_t before = TICKS_READ() - epoch;
            if (dpc[DPC_CURRENT] == r->end)
                r->fetch_hi = TICKS_READ() - epoch;
            else
                r->fetch_lo = before;
        }

        if (!r->dp_hi) {
            uint32_t before = TICKS_READ() - epoch;
            if (*mi_interrupt & MI_DP)
                r->dp_hi = TICKS_READ() - epoch;
            else
                r->dp_lo = before;
        }
        if (!stalling && r->dp_hi && r->fetch_hi && !(dpc[DPC_STATUS] & DPC_BUSY))
            break;
    } while (TICKS_READ() - epoch < timeout);

    struct block_edge *const s = &r->settled;
    s->count_lo = TICKS_READ() - epoch;
    s->start = dpc[DPC_START];
    s->end = dpc[DPC_END];
    s->current = dpc[DPC_CURRENT];
    s->status = dpc[DPC_STATUS];
    s->mi = *mi_interrupt;
    s->sp = *sp_status;
    s->clock = dpc[4];
    s->tmem = dpc[7];
    s->count_hi = TICKS_READ() - epoch;

    if (!r->fetch_hi || s->start != r->start || s->end != r->end || s->current != r->end)
        r->failed |= BAD_FETCH;
    if ((r->before_mi & MI_DP) || ((s->mi & MI_DP) != 0) == stalling || (r->dp_hi != 0) == stalling)
        r->failed |= BAD_IRQ;
    if (s->status != (stalling ? LOAD_STALLED : IDLE))
        r->failed |= BAD_STATUS;
    if ((s->sp & 15) != 1 || (s->mi & 1))
        r->failed |= BAD_SP;
    *mi_mode = 0x800;
    dma_barrier();
    r->ack = *mi_interrupt;

    if (r->ack & MI_DP)
        r->failed |= BAD_ACK;
    return !r->failed;
}

static uint32_t run_arm(struct block_trace *r, const struct block_arm *arm)
{
    const unsigned offset = arm->flags & ALTERNATE_IMAGE ? 0x4f80 : 0x0f80;
    r->source = bus(work->texels + offset / 2);
    r->shape = arm->shape;
    r->flags = arm->flags;
    if (!submit(&r->prime, set_prime(r->source), false, false))
        return r->failed = r->prime.failed;
    r->bytes = set_range(arm);
    submit(&r->range, r->bytes, arm->flags & WRAP, arm->stalling);
    return r->failed = r->range.failed;
}

/* The same upload can start with different work already in the pipeline. The
 * control paths change that history before the measured command. */
static void block_case(struct accu_result *result, unsigned profile,
                       const struct block_arm *arms, unsigned count)
{
    static __typeof__(*block_trace) layout[CASES] ACCU_TRACE_LAYOUT;
    block_trace = accu_trace_work(&layout, sizeof layout);
    struct block_case *const trace = &block_trace[profile];
    memset(trace, 0, sizeof *trace);
    if ((*sp_status & 15) != 1 || (*mi_interrupt & 1)) {
        accu_skip(result, 2);
        return;
    }

    const bool wrapped = profile == MAPPED;
    if (wrapped ? !accu_rdp_wrap_begin(result, LOW_BYTES) : !accu_rdp_claim(result))
        return;
    for (unsigned i = 0; i < SOURCE_BYTES / 2; ++i)
        work->texels[i] = tag(i);
    data_cache_hit_writeback_invalidate(work->texels, sizeof work->texels);
    uint32_t failed = 0;
    for (unsigned i = 0; i < count; ++i) {
        failed |= run_arm(&trace->arm[i], &arms[i]);

        if (failed)
            break;
    }
    const volatile uint16_t *const source = UncachedAddr(work->texels);
    for (unsigned i = 0; i < SOURCE_BYTES / 2; ++i)
        if (source[i] != tag(i))
            failed |= BAD_SOURCE;
    if (wrapped) {
        trace->restored = accu_rdp_wrap_finish();

        if (!trace->restored)
            failed |= BAD_RESTORE;
    }
    data_cache_hit_writeback(trace, sizeof *trace);
    data_cache_hit_writeback(&block_trace, sizeof block_trace);
    accu_exact(result, failed, 0);
}

void accu_rdp_loadblock_controls(struct accu_result *r)
{
    block_case(r, CONTROL, control_arms, sizeof control_arms / sizeof *control_arms);
}

void accu_rdp_loadblock_stall(struct accu_result *r)
{
    block_case(r, ORDINARY, ordinary_arms, sizeof ordinary_arms / sizeof *ordinary_arms);
}

void accu_rdp_loadblock_wrapped(struct accu_result *r)
{
    block_case(r, MAPPED, mapped_arms, sizeof mapped_arms / sizeof *mapped_arms);
}

void accu_rdp_loadblock_span_2049(struct accu_result *r)
{
    block_case(r, WIDTH_2049, &width_arms[0], 1);
}

void accu_rdp_loadblock_span_2689(struct accu_result *r)
{
    block_case(r, WIDTH_2689, &width_arms[1], 1);
}

void accu_rdp_loadblock_span_3329(struct accu_result *r)
{
    block_case(r, WIDTH_3329, &width_arms[2], 1);
}

static void emit_submission(unsigned id, unsigned arm, unsigned phase,
                            const struct block_submission *r, struct text_chunk *chunk, rdp_text_line emit)
{
    if (!r->settled.count_hi)
        return;
    const struct block_edge *const s = &r->settled;
    emit(chunk, "ACCU64/1 RDPBLOCKEDGE %u %u %u %02x %06x %06x %u %u %u %u %u %u %06x %06x %06x %03x %02x %02x %02x %03x %06x %06x\n",
         id, arm, phase, r->failed, r->start, r->end, r->fetch_lo, r->fetch_hi, r->dp_lo, r->dp_hi,
         s->count_lo, s->count_hi, s->start, s->end, s->current, s->status,
         r->before_mi, s->mi, r->ack, s->sp, s->clock, s->tmem);
}

void accu_rdp_loadblock_emit(unsigned id, struct text_chunk *chunk, rdp_text_line emit)
{
    if (!block_trace)
        return;
    const bool width = id >= RDP_LOADBLOCK_SPAN_FIRST && id <= RDP_LOADBLOCK_SPAN_LAST;
    if (!width && (id < RDP_LOADBLOCK_FIRST || id > RDP_LOADBLOCK_LAST))
        return;
    const unsigned profile = width ? WIDTH_2049 + id - RDP_LOADBLOCK_SPAN_FIRST : id - RDP_LOADBLOCK_FIRST;
    const struct block_case *const c = &block_trace[profile];

    for (unsigned arm = 0; arm < MAX_ARMS; ++arm) {
        const struct block_trace *const r = &c->arm[arm];
        if (!r->source)
            continue;
        emit(chunk, "ACCU64/1 RDPBLOCK %u %u %u %02x %06x %u %02x %u\n",
             id, arm, r->shape, r->flags, r->source, r->bytes, r->failed, c->restored);
        if (width) {
            const struct block_words *const g = &geometry[r->shape];
            const unsigned span = ((g->sh - (unsigned)g->sl) & 0xfffu) + 1;
            emit(chunk, "ACCU64/1 RDPBLOCKSPAN %u %u %u %u %u %u %u\n",
                 id, arm, g->sl, g->tl, g->sh, g->dxt, span);
        }
        emit_submission(id, arm, 0, &r->prime, chunk, emit);
        emit_submission(id, arm, 1, &r->range, chunk, emit);
    }
}
