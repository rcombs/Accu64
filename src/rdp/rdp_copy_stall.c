#include "rdp_test.h"
#include "rdram_fixtures.h"

#include <rdk.h>

enum {
    COPY_WIDTH = RDP_COPY_WIDTH, COPY_CLIP_WIDTH = 512, COPY_HEIGHT = RDP_COPY_HEIGHT,
    PIPE_BUSY = 0x20, STALLED_STATUS = 0x80 | COMMAND_BUSY | PIPE_BUSY,
};
enum {
    COPY_RECT, COPY_ONE_CYCLE, COPY_FLAT, COPY_COVERED, COPY_ARMS
};
ACCU_SCRATCH_CHECK(copy_commands, 128 * sizeof(uint32_t), 64);
ACCU_SCRATCH_CHECK(copy_color, COPY_WIDTH * COPY_HEIGHT * sizeof(uint32_t), 64);
#define copy_depth ACCU_SCRATCH_ARRAY(copy_depth, uint32_t)
ACCU_SCRATCH_CHECK(copy_depth, (COPY_WIDTH * COPY_HEIGHT / 2) * sizeof(uint32_t), 64);
ACCU_SCRATCH_CHECK(copy_texture, 8 * sizeof(uint32_t), 64);
ACCU_SCRATCH_CHECK(copy_marks, 4 * sizeof(uint32_t), 64);

enum {
    MARK_A = 0x82138213, MARK_B = 0x64976497,
    MARK_AFTER_DRAW = 0x384bd183, UNTOUCHED = 0x18181818,
};
struct copy_edge {
    uint32_t tick, current, status, mi, pipebusy, marker_a, marker_b, pixel, post_marker;
};
struct copy_run {
    uint32_t start, pre_end, end, before_mi, irq, failed;
    struct copy_edge pre, sample[2];
};
static _Alignas(64) struct copy_run copy_runs[COPY_ARMS]
    __attribute__((section(".gnu.linkonce.b.accu64_copy_runs")));

static uint32_t address(const void *p)
{
    return (uintptr_t)p & 0x1fffffffu;
}

static void sample(struct copy_edge *s, uint32_t start, unsigned arm)
{
    volatile const uint32_t *marks = UncachedAddr(accu_copy_marks);
    volatile const uint32_t *pixels = UncachedAddr(accu_copy_color);
    s->tick = TICKS_READ() - start;
    s->current = dpc[DPC_CURRENT];
    s->status = dpc[DPC_STATUS];
    s->mi = *mi_interrupt;
    s->pipebusy = dpc[6];
    s->marker_a = marks[0];
    s->marker_b = marks[2];
    s->pixel = pixels[arm == COPY_RECT ? COPY_WIDTH : 4];
    s->post_marker = marks[1];
}

static bool markers(const struct copy_edge *s)
{
    return s->marker_a == MARK_A && s->marker_b == MARK_B;
}

static void stage(struct copy_run *r, unsigned arm)
{
    const bool rect = arm == COPY_RECT;
    memset(accu_copy_color, 0x18, sizeof accu_copy_color);
    memset(copy_depth, 0xff, sizeof copy_depth);
    memset(accu_copy_texture, 0xb5, sizeof accu_copy_texture);
    memset(accu_copy_marks, 0x18, sizeof accu_copy_marks);
    data_cache_hit_writeback_invalidate(accu_copy_color, sizeof accu_copy_color);
    data_cache_hit_writeback_invalidate(accu_copy_marks, sizeof accu_copy_marks);

    data_cache_hit_writeback(accu_copy_texture, sizeof accu_copy_texture);
    data_cache_hit_writeback(copy_depth, sizeof copy_depth);

    static const uint32_t prefix[] = {
        0xe7000000, 0, 0xff180003, 0, /* Private RGBA32 markers. */
        0xed000000, 0x00010004, 0xef300000, 0,
        0xf7000000, MARK_A, 0xf6000000, 0,
        0xe7000000, 0, 0xf7000000, MARK_B, 0xf6008000, 0x00008000,
        0xe7000000, 0,
        0xff100000 | (COPY_WIDTH - 1), 0,
        0xfe000000, 0,
        0xed000000, (COPY_CLIP_WIDTH * 4 << 12) | (COPY_HEIGHT * 4),
        0xfd100007, 0, 0xf5100000, 0x07000000,
        0xe6000000, 0, 0xf3000000, 0x0700f000,
        0xe7000000, 0, 0xf5100400, 0x00080200, 0xf2000000, 0x0001c004,
        0xfa000000, 0x67a5b7ff, 0xfcffffff, 0xfffdf6fb,
        0xef200000, 0, /* Bare COPY cycle. */
        0xe9000000, 0,
    };
    enum { MARK_IMAGE = 1 * 2, COLOR_IMAGE = 10 * 2, DEPTH_IMAGE = 11 * 2,
           TEXTURE_IMAGE = 13 * 2, MODES = 22 * 2 };
    memcpy(accu_copy_commands, prefix, sizeof prefix);
    accu_copy_commands[MARK_IMAGE + 1] = address(accu_copy_marks);
    accu_copy_commands[COLOR_IMAGE + 1] = address(accu_copy_color);
    accu_copy_commands[DEPTH_IMAGE + 1] = address(copy_depth);
    accu_copy_commands[TEXTURE_IMAGE + 1] = address(accu_copy_texture);

    if (!rect)
        accu_copy_commands[MODES + 1] = 0x10; /* Depth compare. */
    if (arm == COPY_ONE_CYCLE)
        accu_copy_commands[MODES] = 0xef000000;
    unsigned words = sizeof prefix / sizeof *prefix;
    r->start = address(accu_copy_commands);
    r->pre_end = r->start + words * 4;

    if (rect) {
        /* Eight COPY16 pixels on row 2, using the same loaded texture. */
        const uint32_t rectangle[] = {0xe401c008, 8, 0, 0x10000400};
        memcpy(accu_copy_commands + words, rectangle, sizeof rectangle);
        words += sizeof rectangle / sizeof *rectangle;
    } else {
        /* Right-major, covering x=8 to x=15 across both rows. */
        static const uint32_t triangle[44] = {
            0x0f000008, 4u << 16,
            8u << 16, 0, 15u << 16, 0, 8u << 16, 0,
            [8] = 0x00a00040, [9] = 0x00d000ff,
            [25] = 0x00010000, /* W=1. */
            [40] = 0x00100000, /* Constant Z. */
        };
        memcpy(accu_copy_commands + words, triangle, sizeof triangle);
        if (arm == COPY_FLAT) {
            accu_copy_commands[words] = 0x0f000000;
            accu_copy_commands[words + 1] = 0;
        }
        words += sizeof triangle / sizeof *triangle;
    }
    /* A marker after the primitive checks whether later raster work can retire. */
    static const uint32_t tail[] = {
        0xe7000000, 0, 0xff180003, 0, 0xed000000, 0x00010004,
        0xef300000, 0, 0xf7000000, MARK_AFTER_DRAW, 0xf6004000, 0x00004000,
    };
    memcpy(accu_copy_commands + words, tail, sizeof tail);
    accu_copy_commands[words + 3] = address(accu_copy_marks);
    words += sizeof tail / sizeof *tail;
    accu_copy_commands[words++] = 0xe9000000;
    accu_copy_commands[words++] = 0;
    r->end = r->start + words * 4;

    data_cache_hit_writeback(accu_copy_commands, words * 4);
}

/* A stalled triangle may have been fetched without completing. Record the state
 * reached before recovery so cleanup cannot erase that distinction. */
static bool run_arm(struct copy_run *r, unsigned arm)
{
    stage(r, arm);
    *mi_mode = 0x800;
    uint32_t started = TICKS_READ();
    dpc[DPC_START] = r->start;
    dpc[DPC_END] = r->pre_end;
    bool irq = accu_rdp_wait_dp();
    sample(&r->pre, started, arm);

    if (!irq || r->pre.current != r->pre_end || !markers(&r->pre) ||
        r->pre.post_marker != UNTOUCHED) {
        r->failed = 1;
        return false;
    }

    *mi_mode = 0x800;
    /* Replay the same setup with a NOP in place of the earlier fence. */
    uint32_t *pre_sync = accu_copy_commands + (r->pre_end - r->start) / 4 - 2;
    *pre_sync = 0;
    data_cache_hit_writeback(pre_sync, 8);
    volatile uint32_t *marks = UncachedAddr(accu_copy_marks);
    marks[0] = marks[2] = UNTOUCHED;
    dma_barrier();
    r->before_mi = *mi_interrupt;
    started = TICKS_READ();
    dpc[DPC_START] = r->start;
    dpc[DPC_END] = r->end;

    const unsigned hold[] = {100, 1000};
    const unsigned samples = arm == COPY_COVERED ? 2 : 1;
    for (unsigned i = 0; i < samples; ++i) {
        uint32_t elapsed;
        do {
            if (!r->irq && (*mi_interrupt & MI_DP))
                r->irq = TICKS_READ() - started;
            elapsed = TICKS_READ() - started;
            if (arm != COPY_COVERED && r->irq)
                break;
        } while (elapsed < TICKS_FROM_MS(hold[i]));
        sample(&r->sample[i], started, arm);
    }

    const struct copy_edge *s = &r->sample[samples - 1];
    if ((r->before_mi & MI_DP) || !markers(s))
        r->failed |= 2;
    if (arm == COPY_COVERED) {
        if (r->irq || (s->mi & MI_DP) || (r->sample[0].mi & MI_DP))
            r->failed |= 4;
        const struct copy_edge *early = &r->sample[0];
        if (s->current != r->end || early->current != r->end ||
            s->status != STALLED_STATUS || early->status != STALLED_STATUS)
            r->failed |= 8;

        if (!markers(early) || early->post_marker != UNTOUCHED || s->post_marker != UNTOUCHED ||
            early->pixel == UNTOUCHED || s->pixel != early->pixel)
            r->failed |= 16;
    } else {
        if (!r->irq || !(s->mi & MI_DP) || s->current != r->end)
            r->failed |= 4;
        if (s->post_marker != MARK_AFTER_DRAW || (arm == COPY_FLAT && s->pixel != UNTOUCHED))
            r->failed |= 16;
    }
    return r->failed == 0;
}

void accu_rdp_copy_stall(struct accu_result *result)
{
    memset(copy_runs, 0, sizeof copy_runs);
    if (!accu_rdp_claim(result))
        return;
    for (unsigned arm = 0; arm < COPY_ARMS; ++arm) {
        if (!run_arm(&copy_runs[arm], arm)) {
            accu_exact(result, (1u << (8 + arm)) | copy_runs[arm].failed, 0);
            return;
        }
    }

    accu_exact(result, 0, 0);
}

void accu_rdp_copy_emit(unsigned id, struct text_chunk *chunk,
                        void (*emit)(struct text_chunk *, const char *, ...))
{
    if (id != RDP_COPY_STALL_ID) {
        accu_rdp_copy_rect_emit(id, chunk, emit);
        return;
    }
    for (unsigned arm = 0; arm < COPY_ARMS; ++arm) {
        const struct copy_run *r = &copy_runs[arm];

        if (!r->start)
            break;
        emit(chunk, "ACCU64/1 RDPCOPY %u %u %06x %06x %06x %02x %u %x\n",
             id, arm, r->start, r->pre_end, r->end, r->before_mi, r->irq, r->failed);
        const struct copy_edge *edges[] = {&r->pre, &r->sample[0], &r->sample[1]};
        for (unsigned i = 0; i < 3; ++i) {
            const struct copy_edge *s = edges[i];
            if (!s->tick)
                continue;
            emit(chunk, "ACCU64/1 RDPCOPYEDGE %u %u %u %u %06x %03x %02x %08x %08x %08x %08x %08x\n",
                 id, arm, i, s->tick, s->current, s->status, s->mi, s->pipebusy,
                 s->marker_a, s->marker_b, s->pixel, s->post_marker);
        }
    }
}
