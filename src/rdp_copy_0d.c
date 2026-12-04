#include "rdp_test.h"

#include <libdragon.h>

enum { EMPTY, STRAIGHT, WIDE, STRAIGHT_Z, STEEP, STEEP_Z, ARMS };
enum { WIDTH = 352, HEIGHT = 4, ROW_WORDS = WIDTH / 2, GUARD_WORDS = 16 };
enum { PREFIX, EARLY, LATE, EDGES };
enum { PIPE_BUSY = 0x20, STALLED = 0x80 | COMMAND_BUSY | PIPE_BUSY };
enum { PREFILL = 0x18631863, FIRST_MARK = 0x4cb94cb9, LAST_MARK = 0xb1ad6287 };
enum { PRIMER = 1, FETCH = 2, INTERRUPT = 4, MARKERS = 8, PIXELS = 16, STATUS = 32 };

struct edge {
    uint32_t tick, current, status, mi, clock, pipe, first, last, guard;
    uint32_t row[2][4];
};
struct run {
    uint32_t failed, base, prefix_end, end;
    uint32_t fetched_lo, fetched_hi, dp_lo, dp_hi;
    struct edge sample[EDGES];
};

#define LATE_BSS(name) __attribute__((aligned(64), section(".gnu.linkonce.b.accu64_" #name)))
static uint32_t commands[96] LATE_BSS(copy_0d_commands);
static uint32_t frame[2 * GUARD_WORDS + HEIGHT * ROW_WORDS] LATE_BSS(copy_0d_frame);
static uint32_t depth[2 * GUARD_WORDS + HEIGHT * ROW_WORDS] LATE_BSS(copy_0d_depth);
static uint32_t texels[8] LATE_BSS(copy_0d_texels);
static uint32_t marks[4] LATE_BSS(copy_0d_marks);
static struct run copy_0d_runs[ARMS] LATE_BSS(copy_0d_runs);

/* Keep the cold-restart check out of the batch loop's timing-sensitive
 * binary layout. */
bool accu_rdp_manual_case(unsigned id)
{
    return (id >= RDP_COPY_STALL_ID && id <= RDP_COPY_RECT_LAST) ||
           (id >= RDP_COPY_0D_FIRST && id <= RDP_COPY_0D_LAST) || id == RSP_IMEM_HALT_BLOCKED_ID;
}

static uint32_t bus(const void *p)
{
    return (uintptr_t)p & 0x1fffffffu;
}

static uint32_t *color(void)
{
    return frame + GUARD_WORDS;
}

static void sample(struct edge *s, uint32_t start)
{
    volatile const uint32_t *const visible = UncachedAddr(color());
    volatile const uint32_t *const marker = UncachedAddr(marks);
    s->tick = TICKS_READ() - start;
    s->current = dpc[DPC_CURRENT];
    s->status = dpc[DPC_STATUS];
    s->mi = *mi_interrupt;
    s->clock = dpc[4];
    s->pipe = dpc[6];
    s->first = marker[0];
    s->last = marker[2];
    s->guard = visible[-1];
    for (unsigned y = 0; y < 2; ++y)
        for (unsigned x = 0; x < 4; ++x)
            s->row[y][x] = visible[y * ROW_WORDS + x];
}

static void stage(struct run *r, unsigned arm)
{
    const bool steep = arm == STEEP || arm == STEEP_Z;
    const bool compare = arm == STRAIGHT_Z || arm == STEEP_Z;
    const unsigned right = arm == WIDE ? 320 : 7;
    const unsigned yl = arm == EMPTY ? 1 : 8;
    const uint32_t slope = steep ? 4096u << 16 : 0;
    for (unsigned i = 0; i < sizeof frame / sizeof *frame; ++i)
        frame[i] = PREFILL;
    memset(depth, 0xff, sizeof depth);
    for (unsigned i = 0; i < sizeof texels / sizeof *texels; ++i)
        texels[i] = 0xa5294ab5u ^ (i * 0x100010u);
    for (unsigned i = 0; i < sizeof marks / sizeof *marks; ++i)
        marks[i] = PREFILL;
    data_cache_hit_writeback_invalidate(frame, sizeof frame);
    data_cache_hit_writeback(depth, sizeof depth);
    data_cache_hit_writeback(texels, sizeof texels);
    data_cache_hit_writeback_invalidate(marks, sizeof marks);

    const uint32_t prefix[] = {
        0xe7000000, 0, 0xff180003, bus(marks),
        0xed000000, 0x00010004, 0xef300000, 0,
        0xf7000000, FIRST_MARK, 0xf6000000, 0,
        0xe7000000, 0, 0xff100000 | (WIDTH - 1), bus(color()),
        0xfe000000, bus(depth + GUARD_WORDS),
        0xed000000, ((right * 4) << 12) | (HEIGHT * 4),
        0xfd100007, bus(texels), 0xf5100000, 0x07000000,
        0xe6000000, 0, 0xf3000000, 0x0700f000,
        0xe7000000, 0, 0xf5100400, 0x00080200,
        0xf2000000, 0x0001c004,
        0xef200000, compare ? 0x10 : 0,
        0xe9000000, 0,
    };
    /* Opcode 0D is shaded + Z. All payload terms are authored constants.
     * Right-major edges use Q16 X and delta X per scanline. In the steep
     * arm the right edge and the minor edge take the same large steps.
     * Both short geometries use the same clip and quarter-line bounds. */
    const uint32_t triangle[28] = {
        0x0d000000 | yl, (4u << 16) | 1,
        0, slope, (steep ? 0 : right) << 16, slope, 0, slope,
        [8] = 0x004b00a7, [9] = 0x005900ff,
        [24] = 0x00100000,
    };
    const uint32_t tail[] = {
        0xe7000000, 0, 0xff180003, bus(marks), 0xed000000, 0x00010004,
        0xef300000, 0, 0xf7000000, LAST_MARK, 0xf6008000, 0x00008000,
        0xe9000000, 0,
    };
    _Static_assert(sizeof prefix + sizeof triangle + sizeof tail <= sizeof commands, "opcode 0D list capacity");
    memcpy(commands, prefix, sizeof prefix);
    memcpy((char *)commands + sizeof prefix, triangle, sizeof triangle);
    memcpy((char *)commands + sizeof prefix + sizeof triangle, tail, sizeof tail);
    r->base = bus(commands);
    r->prefix_end = r->base + sizeof prefix;
    r->end = r->prefix_end + sizeof triangle + sizeof tail;
    data_cache_hit_writeback(commands, r->end - r->base);
}

static bool unchanged(const uint32_t row[4])
{
    return row[0] == PREFILL && row[1] == PREFILL && row[2] == PREFILL && row[3] == PREFILL;
}

static bool run_arm(struct run *r, unsigned arm)
{
    const bool stall = arm == STRAIGHT_Z || arm == STEEP || arm == STEEP_Z;
    stage(r, arm);
    const uint32_t prime_start = TICKS_READ();
    dpc[DPC_START] = r->base;
    dpc[DPC_END] = r->prefix_end;
    const bool irq = accu_rdp_wait_dp();
    sample(&r->sample[PREFIX], prime_start);
    const struct edge *pre = &r->sample[PREFIX];
    if (!irq || pre->current != r->prefix_end || pre->first != FIRST_MARK ||
        pre->last != PREFILL || !unchanged(pre->row[0]) || !unchanged(pre->row[1])) {
        r->failed = PRIMER;
        return false;
    }
    *mi_mode = 0x800;
    /* Replay the setup with a NOP in place of the before-triangle FullSync. */
    uint32_t *before_sync = commands + (r->prefix_end - r->base) / 4 - 2;
    *before_sync = 0;
    data_cache_hit_writeback(before_sync, 8);
    ((volatile uint32_t *)UncachedAddr(marks))[0] = PREFILL;
    dma_barrier();
    if (*mi_interrupt & MI_DP) {
        r->failed = PRIMER;
        return false;
    }

    const uint32_t start = TICKS_READ();
    dpc[DPC_START] = r->base;
    dpc[DPC_END] = r->end;
    const unsigned wait_ms[] = {100, 1000};
    for (unsigned i = 0; i < sizeof wait_ms / sizeof *wait_ms; ++i) {
        uint32_t elapsed;
        do {
            const uint32_t before = TICKS_READ() - start;
            if (!r->dp_hi) {
                if (*mi_interrupt & MI_DP)
                    r->dp_hi = TICKS_READ() - start;
                else
                    r->dp_lo = before;
            }
            if (!r->fetched_hi) {
                if (dpc[DPC_CURRENT] == r->end)
                    r->fetched_hi = TICKS_READ() - start;
                else
                    r->fetched_lo = before;
            }
            elapsed = TICKS_READ() - start;
            if (!stall && r->dp_hi)
                break;
        } while (elapsed < TICKS_FROM_MS(wait_ms[i]));
        sample(&r->sample[EARLY + i], start);
        if (!stall)
            break;
    }
    const struct edge *s = &r->sample[stall ? LATE : EARLY], *early = &r->sample[EARLY];
    if (!r->fetched_hi || early->current != r->end || s->current != r->end)
        r->failed |= FETCH;
    if (stall ? early->status != STALLED || s->status != STALLED : s->status != 0x80)
        r->failed |= STATUS;
    if (stall ? r->dp_hi || ((early->mi | s->mi) & MI_DP) : !r->dp_hi || !(s->mi & MI_DP))
        r->failed |= INTERRUPT;
    const uint32_t mark = stall ? PREFILL : LAST_MARK;
    if (early->first != FIRST_MARK || s->first != FIRST_MARK || early->last != mark || s->last != mark)
        r->failed |= MARKERS;
    /* On the steep Z-enabled path the first row is an independent
     * observation. The N64 can stall before a write becomes visible. */
    if (pre->guard != PREFILL || early->guard != PREFILL || s->guard != PREFILL ||
        (arm == EMPTY && (!unchanged(s->row[0]) || !unchanged(s->row[1]))) ||
        (arm != EMPTY && arm != STEEP_Z && unchanged(s->row[0])) ||
        (stall && (!unchanged(s->row[1]) || memcmp(early->row, s->row, sizeof s->row))))
        r->failed |= PIXELS;
    *mi_mode = 0x800;
    dma_barrier();
    const bool acknowledged = !(*mi_interrupt & MI_DP);
    if (!acknowledged)
        r->failed |= INTERRUPT;
    return r->dp_hi && s->current == r->end && s->status == 0x80 && acknowledged;
}

/* The caller owns DPC. Keep the qualified blocked range for the RSP/SI
 * observer after independently acknowledging the prefix FullSync. */
bool accu_copy_0d_block(uint32_t *prior_mi, uint32_t *prior_end)
{
    struct run r = {0};
    run_arm(&r, STEEP);
    *prior_mi = r.sample[PREFIX].mi;
    *prior_end = r.prefix_end;
    return r.failed == 0;
}

static void copy_0d_case(struct accu_result *result, unsigned arm)
{
    memset(copy_0d_runs, 0, sizeof copy_0d_runs);
    if (!accu_rdp_claim(result))
        return;
    uint32_t failed = 0;
    if (arm == EMPTY) {
        for (unsigned i = EMPTY; i <= WIDE; ++i) {
            const bool drained = run_arm(&copy_0d_runs[i], i);
            failed |= copy_0d_runs[i].failed << (8 * i);
            if (!drained)
                break;
        }
    } else {
        run_arm(&copy_0d_runs[arm], arm);
        failed = copy_0d_runs[arm].failed;
    }
    data_cache_hit_writeback(copy_0d_runs, sizeof copy_0d_runs);
    accu_exact(result, failed, 0);
}

#define CASE(name, arm) void name(struct accu_result *r) { copy_0d_case(r, arm); }
CASE(accu_copy_0d_controls, EMPTY)
CASE(accu_copy_0d_straight_z, STRAIGHT_Z)
CASE(accu_copy_0d_steep, STEEP)
CASE(accu_copy_0d_steep_z, STEEP_Z)
#undef CASE

void accu_copy_0d_emit(unsigned id, struct text_chunk *chunk, rdp_text_line emit)
{
    if (id < RDP_COPY_0D_FIRST || id > RDP_COPY_0D_LAST)
        return;
    const unsigned first = id == RDP_COPY_0D_FIRST ? EMPTY : (id - RDP_COPY_0D_FIRST) + WIDE;
    const unsigned last = id == RDP_COPY_0D_FIRST ? WIDE : first;
    for (unsigned arm = first; arm <= last; ++arm) {
        const struct run *r = &copy_0d_runs[arm];
        if (!r->base)
            continue;
        emit(chunk, "ACCU64/1 COPY0D %u %u %x %06x %06x %06x %u %u %u %u\n",
             id, arm, r->failed, r->base, r->prefix_end, r->end,
             r->fetched_lo, r->fetched_hi, r->dp_lo, r->dp_hi);
        for (unsigned k = 0; k < EDGES; ++k) {
            const struct edge *e = &r->sample[k];
            if (!e->tick)
                continue;
            emit(chunk, "ACCU64/1 COPY0DEDGE %u %u %u %u %06x %03x %02x %x %x %08x %08x %08x\n",
                 id, arm, k, e->tick, e->current, e->status, e->mi, e->clock, e->pipe, e->first, e->last, e->guard);
            emit(chunk, "ACCU64/1 COPY0DROWS %u %u %u %08x %08x %08x %08x %08x %08x %08x %08x\n",
                 id, arm, k, e->row[0][0], e->row[0][1], e->row[0][2], e->row[0][3],
                 e->row[1][0], e->row[1][1], e->row[1][2], e->row[1][3]);
        }
    }
}
