#include "rdp_test.h"

#include <libdragon.h>

static uint32_t address(const void *p)
{
    return (uintptr_t)p & 0x1fffffffu;
}

enum {
    RECT_WIDTH = RDP_COPY_WIDTH, RECT_HEIGHT = RDP_COPY_HEIGHT, RECT_PIXELS = 8, RECT_SAMPLE = 18,
    RECT_ARMS = 2, RECT_PHASES = 3,
};
enum { RECT_PREFILL = 0x18181818, RECT_PRIME = 0x82138213,
       RECT_TAIL = 0x384bd183, RECT_FRESH = 0x64976497 };

/* The two standalone cases borrow the private command, pixel and texture
 * buffers used by the triangle tests. Their observations are separate. */
enum { RECT_FRESH_WORD = 64 };

struct rect_edge {
    uint32_t tick, start, end, current, status, mi;
};
struct rect_run {
    uint32_t source, color, base, prime_end, end, fresh, fresh_end, x, failed;
    uint32_t irq_lo[RECT_PHASES], irq_hi[RECT_PHASES];
    struct rect_edge complete[RECT_PHASES], after_ack[RECT_PHASES], fresh_start;
    uint32_t markers[RECT_PHASES][4];
    uint32_t words[RECT_PHASES][RECT_SAMPLE];
};
static struct rect_run rect_runs[RECT_ARMS] __attribute__((aligned(64), section(".gnu.linkonce.b.accu64_rect_runs")));

static void rect_sample(struct rect_edge *e, uint32_t t)
{
    e->tick = TICKS_READ() - t;
    e->start = dpc[DPC_START];
    e->end = dpc[DPC_END];
    e->current = dpc[DPC_CURRENT];
    e->status = dpc[DPC_STATUS];
    e->mi = *mi_interrupt;
}

static void rect_stage(struct rect_run *r, unsigned arm)
{
    static const uint32_t textures[RECT_ARMS][8] = {
        {0xb5b5b5b5, 0xb5b5b5b5, 0xb5b5b5b5, 0xb5b5b5b5,
         0xb5b5b5b5, 0xb5b5b5b5, 0xb5b5b5b5, 0xb5b5b5b5},
        {0xf80107c1, 0x003fffff, 0x4211c631, 0xa5295ad7,
         0x7c1f83e1, 0x001f7fff, 0x294b94a5, 0xfad5adef},
    };
    memset(accu_copy_color, 0x18, sizeof accu_copy_color);
    memset(accu_copy_marks, 0x18, sizeof accu_copy_marks);
    memcpy(accu_copy_texture, textures[arm], sizeof accu_copy_texture);
    data_cache_hit_writeback_invalidate(accu_copy_color, sizeof accu_copy_color);
    data_cache_hit_writeback_invalidate(accu_copy_marks, sizeof accu_copy_marks);
    data_cache_hit_writeback(accu_copy_texture, sizeof accu_copy_texture);

    const unsigned x = r->x = arm * 2;
    r->source = address(accu_copy_texture);
    r->color = address(accu_copy_color);
    const uint32_t marks = address(accu_copy_marks);
    const uint32_t commands[] = {
        0xe7000000, 0, 0xff180003, marks,
        0xed000000, 0x00010004, 0xef300000, 0,
        0xf7000000, RECT_PRIME, 0xf6000000, 0,
        0xe7000000, 0,
        0xff180000 | (RECT_WIDTH - 1), r->color, /* RGBA32 target. */
        0xed000000, (512 * 4 << 12) | (RECT_HEIGHT * 4),
        0xfd100007, r->source, 0xf5100000, 0x07000000, /* RGBA16 source. */
        0xe6000000, 0, 0xf3000000, 0x0700f000,
        0xe7000000, 0, 0xf5100400, 0x00080200, 0xf2000000, 0x0001c004,
        0xfa000000, 0x67a5b7ff, 0xfcffffff, 0xfffdf6fb,
        0xef200000, 0,
        0xe9000000, 0, /* Primer FullSync, replaced with NOP for the copy. */
        0xe4000008 | ((x + RECT_PIXELS - 1) * 4 << 12), (x * 4 << 12) | 8,
        0, 0x10000400,
        0xe7000000, 0, 0xff180003, marks,
        0xed000000, 0x00010004, 0xef300000, 0,
        0xf7000000, RECT_TAIL, 0xf6004000, 0x00004000,
        0xe9000000, 0,
    };
    enum { PRIME_WORDS = 40 };
    const uint32_t fresh[] = {
        0xe7000000, 0, 0xff180003, marks,
        0xed000000, 0x00010004, 0xef300000, 0,
        0xf7000000, RECT_FRESH, 0xf6008000, 0x00008000,
        0xe9000000, 0,
    };
    _Static_assert(sizeof commands <= RECT_FRESH_WORD * 4, "disjoint COPY32 lists");
    memcpy(accu_copy_commands, commands, sizeof commands);
    memcpy(accu_copy_commands + RECT_FRESH_WORD, fresh, sizeof fresh);
    data_cache_hit_writeback(accu_copy_commands, sizeof commands);
    data_cache_hit_writeback(accu_copy_commands + RECT_FRESH_WORD, sizeof fresh);
    r->base = address(accu_copy_commands);
    r->prime_end = r->base + PRIME_WORDS * 4;
    r->end = r->base + sizeof commands;
    r->fresh = address(accu_copy_commands + RECT_FRESH_WORD);
    r->fresh_end = r->fresh + sizeof fresh;
}

static bool rect_submit(struct rect_run *r, unsigned phase, uint32_t base, uint32_t end)
{
    const volatile uint32_t *const marks = UncachedAddr(accu_copy_marks);
    const volatile uint32_t *const row = (const volatile uint32_t *)UncachedAddr(accu_copy_color) + 2 * RECT_WIDTH;
    uint32_t start = TICKS_READ();
    dpc[DPC_START] = base;
    if (phase == 2) {
        dma_barrier();
        rect_sample(&r->fresh_start, start);
    }
    dpc[DPC_END] = end;
    uint32_t last_clear = 0;
    for (;;) {
        uint32_t before = TICKS_READ() - start;
        if (*mi_interrupt & MI_DP) {
            r->irq_lo[phase] = last_clear;
            r->irq_hi[phase] = TICKS_READ() - start;
            break;
        }
        if (before >= TICKS_FROM_MS(10))
            break;
        last_clear = before;
    }
    struct rect_edge *e = &r->complete[phase];
    rect_sample(e, start);
    for (unsigned i = 0; i < 4; ++i)
        r->markers[phase][i] = marks[i];
    for (unsigned i = 0; i < RECT_SAMPLE - 2; ++i)
        r->words[phase][i] = row[i];
    r->words[phase][RECT_SAMPLE - 2] = row[-1];
    r->words[phase][RECT_SAMPLE - 1] = row[RECT_WIDTH];
    *mi_mode = 0x800;
    dma_barrier();
    rect_sample(&r->after_ack[phase], start);
    return r->irq_hi[phase] && (e->mi & MI_DP) && e->end == end && e->current == end &&
           !(r->after_ack[phase].mi & MI_DP);
}

static void rect_run_case(struct accu_result *result, unsigned arm)
{
    struct rect_run *r = &rect_runs[arm];
    memset(r, 0, sizeof *r);
    if (!accu_rdp_claim(result))
        return;
    rect_stage(r, arm);
    if (!rect_submit(r, 0, r->base, r->prime_end) || r->markers[0][0] != RECT_PRIME ||
        (r->after_ack[0].status & DPC_BUSY)) {
        accu_exact(result, r->failed = 1, 0);
        return;
    }
    for (unsigned i = 0; i < RECT_SAMPLE; ++i)
        if (r->words[0][i] != RECT_PREFILL)
            r->failed |= 2;

    uint32_t *fence = accu_copy_commands + (r->prime_end - r->base) / 4 - 2;
    *fence = 0;
    data_cache_hit_writeback(fence, 8);
    bool complete = rect_submit(r, 1, r->base, r->end);
    /* The qualified COPY32 write masks cover only this subset of the span. */
    for (unsigned i = 0; i < RECT_SAMPLE; ++i) {
        uint32_t expected = RECT_PREFILL;
        if (arm ? i >= 2 && i <= 5 : i < 2)
            expected = i == 3 ? 0x42c6a55a : 0;
        if (r->words[1][i] != expected)
            r->failed |= 4;
    }
    if (!complete || (r->after_ack[1].status & DPC_BUSY))
        r->failed |= 8;
    if (r->markers[1][0] != RECT_PRIME || r->markers[1][1] != RECT_TAIL ||
        r->markers[1][2] != RECT_PREFILL || r->markers[1][3] != RECT_PREFILL)
        r->failed |= 16;

    if (complete) {
        /* Issue the following range even when the copied bytes were wrong. */
        bool fresh = rect_submit(r, 2, r->fresh, r->fresh_end);
        const struct rect_edge *s = &r->fresh_start;
        if (!(s->status & START_VALID) || s->start != r->fresh || s->current != r->end || (s->mi & MI_DP))
            r->failed |= 32;
        if (!fresh || (r->after_ack[2].status & DPC_BUSY))
            r->failed |= 64;
        if (r->markers[2][0] != RECT_PRIME || r->markers[2][1] != RECT_TAIL ||
            r->markers[2][2] != RECT_FRESH || r->markers[2][3] != RECT_PREFILL ||
            memcmp(r->words[1], r->words[2], sizeof r->words[1]))
            r->failed |= 128;
    }
    accu_exact(result, r->failed, 0);
}

void accu_rdp_copy_rect_aligned(struct accu_result *result)
{
    rect_run_case(result, 0);
}

void accu_rdp_copy_rect_offset(struct accu_result *result)
{
    rect_run_case(result, 1);
}

void accu_rdp_copy_rect_emit(unsigned id, struct text_chunk *chunk,
                             void (*emit)(struct text_chunk *, const char *, ...))
{
    if (id < RDP_COPY_RECT_FIRST || id > RDP_COPY_RECT_LAST)
        return;
    const struct rect_run *r = &rect_runs[id - RDP_COPY_RECT_FIRST];
    if (!r->base)
        return;
    emit(chunk, "ACCU64/1 COPYRECT %u %u %06x %06x %06x %06x %06x %06x %06x %02x\n",
         id, r->x, r->source, r->color, r->base, r->prime_end, r->end, r->fresh, r->fresh_end, r->failed);
    for (unsigned phase = 0; phase < RECT_PHASES; ++phase) {
        if (!r->complete[phase].tick)
            continue;
        const struct rect_edge *e = &r->complete[phase], *ack = &r->after_ack[phase];
        emit(chunk, "ACCU64/1 COPYRECTEDGE %u %u %u %u %u %06x %06x %06x %03x %02x %u %03x %02x\n",
             id, phase, r->irq_lo[phase], r->irq_hi[phase], e->tick, e->start, e->end, e->current,
             e->status, e->mi, ack->tick, ack->status, ack->mi);
        emit(chunk, "ACCU64/1 COPYRECTMARK %u %u %08x %08x %08x %08x\n", id, phase,
             r->markers[phase][0], r->markers[phase][1], r->markers[phase][2], r->markers[phase][3]);
        for (unsigned i = 0; i < RECT_SAMPLE; i += 6)
            emit(chunk, "ACCU64/1 COPYRECTDATA %u %u %u %08x %08x %08x %08x %08x %08x\n",
                 id, phase, i, r->words[phase][i], r->words[phase][i+1], r->words[phase][i+2],
                 r->words[phase][i+3], r->words[phase][i+4], r->words[phase][i+5]);
    }
    const struct rect_edge *s = &r->fresh_start;
    if (r->complete[2].tick)
        emit(chunk, "ACCU64/1 COPYRECTSTART %u %u %06x %06x %06x %03x %02x\n",
             id, s->tick, s->start, s->end, s->current, s->status, s->mi);
}
