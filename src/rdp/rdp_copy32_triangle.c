#include "rdp_test.h"

#include <rdk.h>

enum { HEALTHY, EMPTY, COVERED, ARMS };
enum { WIDTH = 32, HEIGHT = 4, GUARD = 16, ROWS = 2 };
enum { PREFILL = 0x1b294d70, FIRST_MARK = 0x649b53ff, LAST_MARK = 0xa57132ff };
enum { IDLE = 0x80, STALLED = IDLE | COMMAND_BUSY | 0x20 };
enum { BAD_PRIME = 1, BAD_FETCH = 2, BAD_IRQ = 4, BAD_STATUS = 8, BAD_MARKER = 16, BAD_COLOR = 32, BAD_ACK = 64 };

struct copy32_sample {
    uint32_t count, start, end, current, status, mi;
    uint32_t first, last, changed[ROWS], outside, guards, pixels[ROWS][8];
};

struct copy32_run {
    uint32_t base, list, end, scissor, mode, failed;
    uint32_t fetch_lo, fetch_hi, dp_lo, dp_hi, ack_mi;
    struct copy32_sample primer, sample[2];
};

#define LATE_BSS(name) __attribute__((aligned(64), section(".gnu.linkonce.b.accu64_copy32_" #name)))
static uint32_t words[112] LATE_BSS(words);
static uint32_t frame[2 * GUARD + WIDTH * HEIGHT] LATE_BSS(frame);
static uint32_t texture[8] LATE_BSS(texture);
static uint32_t marks[16] LATE_BSS(marks);
static struct copy32_run runs[ARMS] LATE_BSS(runs);

static uint32_t address(const void *p)
{
    return (uintptr_t)p & 0x1fffffffu;
}

static void sample(struct copy32_sample *s, uint32_t epoch)
{
    const volatile uint32_t *const color = UncachedAddr(frame + GUARD);
    const volatile uint32_t *const marker = UncachedAddr(marks);
    s->count = TICKS_READ() - epoch;
    s->start = dpc[DPC_START];
    s->end = dpc[DPC_END];
    s->current = dpc[DPC_CURRENT];
    s->status = dpc[DPC_STATUS];
    s->mi = *mi_interrupt;
    s->first = marker[0];
    s->last = marker[2];

    for (unsigned y = 0; y < HEIGHT; ++y) {
        for (unsigned x = 0; x < WIDTH; ++x) {
            const uint32_t pixel = color[y * WIDTH + x];
            if (y < ROWS) {
                s->changed[y] += pixel != PREFILL;
                if (x < 8)
                    s->pixels[y][x] = pixel;
            } else {
                s->outside += pixel != PREFILL;
            }
        }
    }

    for (unsigned i = 0; i < GUARD; ++i) {
        s->guards += color[(int)i - GUARD] != PREFILL;
        s->guards += color[WIDTH * HEIGHT + i] != PREFILL;
    }
}

static void stage(struct copy32_run *r, unsigned arm)
{
    for (unsigned i = 0; i < sizeof frame / sizeof *frame; ++i)
        frame[i] = PREFILL;
    for (unsigned i = 0; i < sizeof marks / sizeof *marks; ++i)
        marks[i] = PREFILL;
    for (unsigned i = 0; i < sizeof texture / sizeof *texture; ++i)
        texture[i] = 0x79a3cd1fu ^ (i * 0x02000600u);
    data_cache_hit_writeback_invalidate(frame, sizeof frame);

    data_cache_hit_writeback_invalidate(marks, sizeof marks);
    data_cache_hit_writeback(texture, sizeof texture);

    r->scissor = arm == EMPTY ? 8 : 0;
    r->mode = arm == HEALTHY ? 0xef000000 : 0xef200000;
    const uint32_t primer[] = {
        0xe7000000, 0, 0xff180003, address(marks),
        0xed000000, 0x00010004, 0xef300000, 0,
        0xf7000000, FIRST_MARK, 0xf6000000, 0,
        0xe9000000, 0,
    };
    const uint32_t setup[] = {
        0xe7000000, 0, 0xff180000 | (WIDTH - 1), address(frame + GUARD),
        0xed000000 | r->scissor, (WIDTH * 4 << 12) | (HEIGHT * 4),
        0xfd100007, address(texture), 0xf5100000, 0x07000000,
        0xe6000000, 0, 0xf3000000, 0x0700f000,
        0xe7000000, 0, 0xf5100400, 0x00080200, 0xf2000000, 0x0001c004,
        0xfa000000, 0xc7843dff, 0xfcffffff, 0xfffdf6fb,
        r->mode, 0,
    };
    /* The authored right-major opcode 0F triangle uses steep Q16
     * edges across two rows. COPY's integer spans can write pixels
     * even when the one-cycle coverage mask is empty. Only the
     * scissor top changes between the two COPY arms. */
    static const uint32_t triangle[44] = {
        0x0f000008, (4u << 16) | 1,
        0, 0x10000000, 0, 0x10000000, 0, 0x10000000,
        [8] = 0x006d0037, [9] = 0x009100ff,
        [25] = 0x00010000,
        [40] = 0x00100000,
    };
    const uint32_t tail[] = {
        0xe7000000, 0, 0xff180003, address(marks),
        0xed000000, 0x00010004, 0xef300000, 0,
        0xf7000000, LAST_MARK, 0xf6008000, 0x00008000,
        0xe9000000, 0,
    };
    enum { LIST = sizeof primer, DRAW = LIST + sizeof setup,
           TAIL = DRAW + sizeof triangle, END = TAIL + sizeof tail };
    _Static_assert(END <= sizeof words, "COPY32 command capacity");
    char *bytes = (char *)words;

    memcpy(bytes, primer, sizeof primer);
    memcpy(bytes + LIST, setup, sizeof setup);
    memcpy(bytes + DRAW, triangle, sizeof triangle);
    memcpy(bytes + TAIL, tail, sizeof tail);
    r->base = address(words);
    r->list = r->base + LIST;
    r->end = r->base + END;
    data_cache_hit_writeback(words, END);
}

static bool run_arm(struct copy32_run *r, unsigned arm)
{
    stage(r, arm);
    uint32_t epoch = TICKS_READ();
    dpc[DPC_START] = r->base;
    dpc[DPC_END] = r->list;
    const bool primed = accu_rdp_wait_dp();
    sample(&r->primer, epoch);
    *mi_mode = 0x800;
    dma_barrier();
    r->ack_mi = *mi_interrupt;

    if (!primed || r->primer.current != r->list || r->primer.first != FIRST_MARK ||
        r->primer.last != PREFILL || (r->ack_mi & MI_DP)) {
        r->failed = BAD_PRIME;
        return false;
    }

    epoch = TICKS_READ();
    dpc[DPC_START] = r->list;
    dpc[DPC_END] = r->end;
    const unsigned hold_ms[] = {100, 1000};
    const unsigned samples = arm == COVERED ? 2 : 1;
    for (unsigned i = 0; i < samples; ++i) {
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
            if (arm != COVERED && r->dp_hi)
                break;
        } while (TICKS_READ() - epoch < TICKS_FROM_MS(hold_ms[i]));
        sample(&r->sample[i], epoch);
    }

    const bool stalls = arm == COVERED;
    for (unsigned i = 0; i < samples; ++i) {
        const struct copy32_sample *s = &r->sample[i];
        if (!r->fetch_hi || s->end != r->end || s->current != r->end)
            r->failed |= BAD_FETCH;
        if (s->status != (stalls ? STALLED : IDLE))
            r->failed |= BAD_STATUS;
        if (!!r->dp_hi == stalls || !!(s->mi & MI_DP) == stalls)
            r->failed |= BAD_IRQ;

        if (s->first != FIRST_MARK || s->last != (stalls ? PREFILL : LAST_MARK))
            r->failed |= BAD_MARKER;
        const unsigned changed = s->changed[0] + s->changed[1];
        if (s->guards || s->outside || (arm == EMPTY && changed) || (stalls && !changed))
            r->failed |= BAD_COLOR;
    }
    *mi_mode = 0x800;
    dma_barrier();
    if (*mi_interrupt & MI_DP)
        r->failed |= BAD_ACK;
    return r->dp_hi && r->sample[0].current == r->end && !(r->sample[0].status & DPC_BUSY);
}

/* A triangle with no coverage still has to be decoded. Compare it with a covered
 * triangle to isolate what changes when the copy reaches pixels. */
void accu_rdp_copy32_empty(struct accu_result *result)
{
    memset(runs, 0, (EMPTY + 1) * sizeof *runs);
    if (!accu_rdp_claim(result))
        return;
    if (run_arm(&runs[HEALTHY], HEALTHY))
        run_arm(&runs[EMPTY], EMPTY);
    accu_exact(result, runs[HEALTHY].failed | runs[EMPTY].failed << 8, 0);
}

void accu_rdp_copy32_covered(struct accu_result *result)
{
    memset(&runs[COVERED], 0, sizeof runs[COVERED]);
    if (!accu_rdp_claim(result))
        return;
    run_arm(&runs[COVERED], COVERED);
    accu_exact(result, runs[COVERED].failed, 0);
}

static void emit_sample(unsigned id, unsigned arm, unsigned phase, const struct copy32_sample *s,
                        struct text_chunk *chunk, rdp_text_line emit)
{
    if (!s->count)
        return;
    emit(chunk, "ACCU64/1 COPY32EDGE %u %u %u %u %06x %06x %06x %03x %02x %08x %08x %u %u %u %u\n",
         id, arm, phase, s->count, s->start, s->end, s->current, s->status, s->mi,
         s->first, s->last, s->changed[0], s->changed[1], s->outside, s->guards);
    for (unsigned y = 0; y < ROWS; ++y) {
        const uint32_t *p = s->pixels[y];
        emit(chunk, "ACCU64/1 COPY32ROW %u %u %u %u %08x %08x %08x %08x %08x %08x %08x %08x\n",
             id, arm, phase, y, p[0], p[1], p[2], p[3], p[4], p[5], p[6], p[7]);
    }
}

void accu_rdp_copy32_emit(unsigned id, struct text_chunk *chunk, rdp_text_line emit)
{
    if (id != RDP_COPY32_EMPTY_ID && id != RDP_COPY32_COVERED_ID)
        return;
    const unsigned first = id == RDP_COPY32_EMPTY_ID ? HEALTHY : COVERED;
    const unsigned last = id == RDP_COPY32_EMPTY_ID ? EMPTY : COVERED;
    for (unsigned arm = first; arm <= last; ++arm) {
        const struct copy32_run *r = &runs[arm];
        if (!r->base)
            continue;
        emit(chunk, "ACCU64/1 COPY32TRI %u %u %x %06x %06x %06x %03x %08x %02x %u %u %u %u\n",
             id, arm, r->failed, r->base, r->list, r->end, r->scissor, r->mode, r->ack_mi,
             r->fetch_lo, r->fetch_hi, r->dp_lo, r->dp_hi);
        emit_sample(id, arm, 0, &r->primer, chunk, emit);

        for (unsigned i = 0; i < 2; ++i)
            emit_sample(id, arm, i + 1, &r->sample[i], chunk, emit);
    }
}
