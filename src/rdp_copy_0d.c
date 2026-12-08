#include "rdp_test.h"
#include "probe_capture.h"
#include "rdram_fixtures.h"
#include "fault.h"

#include "device_overlap.h"

#include <libdragon.h>

enum { EMPTY, STRAIGHT, WIDE, STRAIGHT_Z, STEEP, STEEP_Z, ARMS };
enum { WIDTH = 352, HEIGHT = 4, ROW_WORDS = WIDTH / 2, GUARD_WORDS = 16 };
enum { PREFIX, EARLY, LATE, EDGES };
enum { PIPE_BUSY = 0x20, STALLED = 0x80 | COMMAND_BUSY | PIPE_BUSY };
enum { PREFILL = 0x18631863, FIRST_MARK = 0x4cb94cb9, LAST_MARK = 0xb1ad6287 };
enum { PRIMER = 1, FETCH = 2, INTERRUPT = 4, MARKERS = 8, PIXELS = 16, STATUS = 32, FIRST_ROW = 64 };
enum { TAG_PIXELS = 2048, TAG_GUARD = 8, TAG_SETUP = 0x100, TAG_READBACK = 0x200 };
enum { TMEM_READBACK_FILL = 0x25d7, COPY_RENDER_LINE = 2, COPY_HOLDOUT_LINE = 3 };
enum { TAG_SEED_A, TAG_SEED_B, TAG_LINE_HOLDOUT, TAG_CASES };
enum { COPY_0D_SETUP_SHIFT = 16 };

struct edge {
    uint32_t tick, current, status, mi, clock, pipe, first, last, guard;
    uint32_t row[2][4];
};
struct run {
    uint32_t failed, base, prefix_end, end;
    uint32_t fetched_lo, fetched_hi, dp_lo, dp_hi;
    struct edge sample[EDGES];
};
struct tmem_readback {
    uint32_t attempted, current, status, mi, guards, mismatches;
    uint32_t first_index, first_pixel;
};
struct seed_run {
    struct run copy;
    struct tmem_readback readback;
};

static uint32_t seed_tmem(struct tmem_readback *r, unsigned seed, bool readback_rect);

#define LATE_BSS(name) __attribute__((aligned(64), section(".gnu.linkonce.b.accu64_" #name)))
static uint32_t commands[96] LATE_BSS(copy_0d_commands);
static uint32_t frame[2 * GUARD_WORDS + HEIGHT * ROW_WORDS] LATE_BSS(copy_0d_frame);
static uint32_t depth[2 * GUARD_WORDS + HEIGHT * ROW_WORDS] LATE_BSS(copy_0d_depth);
static uint32_t texels[8] LATE_BSS(copy_0d_texels);
static uint32_t marks[4] LATE_BSS(copy_0d_marks);
static struct run copy_0d_runs[ARMS] LATE_BSS(copy_0d_runs);

static bool is_copy_0d_test(unsigned id)
{
    return id == RDP_COPY_0D_FIRST || id == RDP_COPY_0D_FIRST + 1 || id == RDP_COPY_0D_LAST;
}

/* Keep the cold-restart check out of the batch loop's timing-sensitive
 * binary layout. */
bool accu_rdp_manual_case(unsigned id)
{
    return (id >= FILL4_SCISSOR_FIRST && id <= FILL4_TRIANGLE_LAST) ||
           id == RDP_FROZEN_QUEUE_ID || id == RDP_DEFERRED_SYNC_ID || id == RDP_TMEM_LINE_ID || id == RDP_PARTIAL_FREEZE_ID ||
           id == RDP_TLUT_FORWARD_ID || id == RDP_TLUT_REVERSED_ID ||
           (id >= RDP_LOADBLOCK_FIRST && id <= RDP_LOADBLOCK_LAST) ||
           (id >= RDP_LOADBLOCK_SPAN_FIRST && id <= RDP_LOADBLOCK_SPAN_LAST) ||
           (id >= RDP_TMEM_TAG_FIRST && id <= RDP_TMEM_TAG_LAST) ||
           id == RDP_COPY32_EMPTY_ID || id == RDP_COPY32_COVERED_ID ||
           (id >= RDP_COPY_LATCH_FIRST && id <= RDP_COPY_LATCH_LAST) ||
           (id >= RDP_COPY_STALL_ID && id <= RDP_COPY_RECT_LAST) ||
           is_copy_0d_test(id) || id == RSP_IMEM_HALT_BLOCKED_ID;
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

static uint32_t render_tile(unsigned line)
{
    return 0xf5100000u | (line << 9);
}

static void stage(struct run *r, unsigned arm, unsigned line)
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
        0xe7000000, 0, render_tile(line), 0x00080200,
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

enum { LATCH_LOAD_ONLY, LATCH_STW_A, LATCH_STW_B, LATCH_Z, LATCH_ARMS };
enum { HISTORY_GUARD = 4, HISTORY_WORDS = 8, BAD_HISTORY = 0x400 };
struct history {
    uint32_t row[HISTORY_WORDS];
    uint32_t guards;
};

struct latch_work {
    _Alignas(64) uint32_t list[160];
    _Alignas(64) uint32_t target[2 * HISTORY_GUARD + HISTORY_WORDS];
};

static uint32_t *stage_stw(struct run *r, struct latch_work *work, unsigned profile)
{
    const uint32_t *const copy_modes = commands + (r->prefix_end - r->base) / 4 - 4;
    const unsigned before_sync = (r->prefix_end - r->base) / 4 - 2;
    const unsigned remainder = (r->end - r->base) / 4 - before_sync;
    const uint64_t combine_texture = RDPQ_COMBINER_TEX;
    const uint64_t point_sample = SOM_TF0_RGB | SOM_TF1_RGB;
    const uint32_t draw[24] = {
        /* Textured only, with straight right-major edges and two rows. */
        0x0a000008, 4u << 16,
        0, 0, 4u << 16, 0, 0, 0,
        /* S/T are in 1/32-texel units. The pair reverses dS/dX
         * and selects a different texture row. W is supplied in both. */
        [8] = profile == LATCH_STW_A ? 0x00200000 : 0x00a00020,
        [9] = profile == LATCH_STW_A ? 0x00010000 : 0x00020000,
        [10] = profile == LATCH_STW_A ? 0x00200000 : 0xffe00000,
    };
    const uint32_t setup[] = {
        0xe7000000, 0, 0xff100007, bus(work->target + HISTORY_GUARD),
        0xed000000, 0x00020008,
        0xef000000 | (uint32_t)(point_sample >> 32), (uint32_t)point_sample,
        0xfc000000 | (uint32_t)(combine_texture >> 32), (uint32_t)combine_texture,
    };
    const uint32_t restore[] = {
        0xe7000000, 0, 0xff100000 | (WIDTH - 1), bus(color()),
        0xed000000, (28u << 12) | (HEIGHT * 4),
        copy_modes[0], copy_modes[1],
    };
    uint32_t *q = work->list;
    memcpy(q, commands, before_sync * 4);
    q += before_sync;
    memcpy(q, setup, sizeof setup);
    q += sizeof setup / 4;
    memcpy(q, draw, sizeof draw);
    q += sizeof draw / 4;
    memcpy(q, restore, sizeof restore);
    q += sizeof restore / 4;
    memcpy(q, commands + before_sync, remainder * 4);
    r->base = bus(work->list);
    r->prefix_end = bus(q) + 8;
    r->end = bus(q + remainder);
    data_cache_hit_writeback(work->list, r->end - r->base);
    return work->list;
}

static void clear_history(struct latch_work *work)
{
    volatile uint32_t *target = UncachedAddr(work->target);
    for (unsigned i = 0; i < 2 * HISTORY_GUARD + HISTORY_WORDS; ++i)
        target[i] = PREFILL;
    dma_barrier();
}

static void read_history(struct history *out, const struct latch_work *work)
{
    const volatile uint32_t *target = UncachedAddr(work->target);
    for (unsigned i = 0; i < HISTORY_WORDS; ++i)
        out->row[i] = target[HISTORY_GUARD + i];
    for (unsigned i = 0; i < HISTORY_GUARD; ++i) {
        out->guards += target[i] != PREFILL;
        out->guards += target[HISTORY_GUARD + HISTORY_WORDS + i] != PREFILL;
    }
}

static bool run_copy(struct run *r, unsigned arm, struct latch_work *work,
                     unsigned profile, struct history *history, unsigned line)
{
    const bool stall = arm == STRAIGHT_Z || arm == STEEP || arm == STEEP_Z;
    stage(r, arm, line);
    uint32_t *list = commands;
    if (work) {
        list = stage_stw(r, work, profile);
        clear_history(work);
    }
    if (profile == LATCH_Z) {
        /* The Z block is present in 0D. Both depth comparison and
         * updates remain disabled throughout the triangle. */
        static const uint32_t z[] = {0x00555aaa, 0x00d15eed, 0x00bbaa99, 0xf4a35100};
        uint32_t *words = list + (r->prefix_end - r->base) / 4 + 24;
        memcpy(words, z, sizeof z);
        data_cache_hit_writeback(words, sizeof z);
    }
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
    if (work) {
        read_history(&history[0], work);
        clear_history(work);
    }
    /* Replay the setup with a NOP in place of the before-triangle FullSync. */
    uint32_t *before_sync = list + (r->prefix_end - r->base) / 4 - 2;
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
    if (work) {
        read_history(&history[1], work);
        if ((unchanged(history[0].row) && unchanged(history[0].row + 4)) ||
            history[0].guards || history[1].guards ||
            memcmp(history[0].row, history[1].row, sizeof history[0].row))
            r->failed |= BAD_HISTORY;
    }
    *mi_mode = 0x800;
    dma_barrier();
    const bool acknowledged = !(*mi_interrupt & MI_DP);
    if (!acknowledged)
        r->failed |= INTERRUPT;
    return r->dp_hi && s->current == r->end && s->status == 0x80 && acknowledged;
}

static bool run_arm(struct run *r, unsigned arm)
{
    return run_copy(r, arm, NULL, LATCH_LOAD_ONLY, NULL, COPY_RENDER_LINE);
}

/* The caller owns DPC. Keep the qualified blocked range for the RSP/SI
 * observer after independently acknowledging the prefix FullSync. */
bool accu_copy_0d_block(uint32_t *prior_mi, uint32_t *prior_end)
{
    struct run r = {0};
    struct tmem_readback seed = {0};
    const bool seeded = seed_tmem(&seed, 0, true) == 0;
    if (seeded)
        run_arm(&r, STEEP);
    *prior_mi = r.sample[PREFIX].mi;
    *prior_end = r.prefix_end;
    return seeded && r.failed == 0;
}

static void copy_0d_case(struct accu_result *result, unsigned arm)
{
    memset(copy_0d_runs, 0, sizeof copy_0d_runs);
    if (!accu_rdp_claim(result))
        return;
    struct tmem_readback seed = {0};
    uint32_t failed = seed_tmem(&seed, 0, true);
    if (failed) {
        /* Keep setup bits above all three per-arm bytes of the controls. */
        accu_exact(result, failed << COPY_0D_SETUP_SHIFT, 0);
        return;
    }
    if (arm == EMPTY) {
        for (unsigned i = EMPTY; i <= WIDE; ++i) {
            const bool drained = run_arm(&copy_0d_runs[i], i);
            failed |= copy_0d_runs[i].failed << (8 * i);
            if (!drained)
                break;
        }
    } else {
        struct run *const run = &copy_0d_runs[arm];
        run_arm(run, arm);
        failed = run->failed;
    }
    data_cache_hit_writeback(copy_0d_runs, sizeof copy_0d_runs);
    accu_exact(result, failed, 0);
}

#define CASE(name, arm) void name(struct accu_result *r) { copy_0d_case(r, arm); }
CASE(accu_copy_0d_controls, EMPTY)
CASE(accu_copy_0d_straight_z, STRAIGHT_Z)
CASE(accu_copy_0d_steep_z, STEEP_Z)
#undef CASE

static struct seed_run *seed_runs;
static struct accu_row boot_tmem_row;
static struct tmem_readback boot_tmem_readback;
static uint16_t *boot_tmem;

struct latch_run {
    struct seed_run seeded;
    struct history draws[2];
};
static struct latch_run *latch_runs;
#define latch_work_buffer ((struct latch_work *)ACCU_SCRATCH(rdp_copy_latch))
ACCU_SCRATCH_CHECK(rdp_copy_latch, sizeof(struct latch_work), 64);
ACCU_SCRATCH_CHECK(rdp_tmem_seed, (2 * TAG_PIXELS + 2 * TAG_GUARD) * sizeof(uint16_t), 64);

static uint16_t seed_texel(unsigned seed, unsigned address)
{
    if (!seed)
        return 0x8005 | (address << 4);
    return 0x0009 | (((621 * (2047 - address)) & 2047) << 4);
}

static uint32_t read_tmem(struct tmem_readback *r, uint16_t *dest, const uint16_t *source, bool readback_rect)
{
    /* RGBA16 32 x 64, eight TMEM qwords per row. LoadTile and the
     * rectangle use the same odd-row packing. */
    const uint32_t upload[] = {
        0xe7000000, 0, 0xef000000, 0, /* Load in one-cycle mode. */
        0xfd10001f, bus(source),
        0xf5101000, 0x07000000, 0xe6000000, 0, 0xf4000000, 0x0707c0fc,
    };
    const uint32_t copy[] = {
        0xe7000000, 0, 0xf5101000, 0, 0xf2000000, 0x0007c0fc,
        0xff10001f, bus(dest), 0xed000000, 0x00080100, 0xef200000, 0,
        /* The load-only control substitutes two NOPs for TexRect. */
        readback_rect ? 0xe407c0fc : 0, 0, 0, readback_rect ? 0x10000400 : 0,
        0xe9000000, 0,
    };
    size_t offset = 0;
    if (source) {
        memcpy(commands, upload, sizeof upload);
        offset = sizeof upload;
    }
    memcpy((char *)commands + offset, copy, sizeof copy);
    data_cache_hit_writeback(commands, offset + sizeof copy);
    const uint32_t from = bus(commands), end = from + offset + sizeof copy;
    dpc[DPC_START] = from;
    dpc[DPC_END] = end;
    dma_barrier();
    const bool complete = accu_rdp_wait_dp();
    r->current = dpc[DPC_CURRENT];
    r->status = dpc[DPC_STATUS];
    r->mi = *mi_interrupt;
    r->attempted = 1;
    if (!complete || r->current != end || (r->status & DPC_BUSY))
        return TAG_SETUP;

    volatile const uint16_t *const readback = UncachedAddr(dest);
    for (unsigned i = 0; i < TAG_GUARD; ++i) {
        r->guards += readback[(int)i - TAG_GUARD] != TMEM_READBACK_FILL;
        r->guards += readback[TAG_PIXELS + i] != TMEM_READBACK_FILL;
    }
    *mi_mode = 0x800;
    dma_barrier();
    return r->guards || (*mi_interrupt & MI_DP) ? TAG_READBACK : 0;
}

static uint32_t seed_tmem(struct tmem_readback *r, unsigned seed, bool readback_rect)
{
    const size_t count = 2 * TAG_PIXELS + 2 * TAG_GUARD;
    uint16_t *const source = ACCU_SCRATCH_ARRAY(rdp_tmem_seed, uint16_t);
    uint16_t *const dest = source + TAG_PIXELS + TAG_GUARD;
    for (unsigned i = 0; i < TAG_PIXELS; ++i)
        source[i] = seed_texel(seed, i);
    for (unsigned i = TAG_PIXELS; i < count; ++i)
        source[i] = TMEM_READBACK_FILL;
    data_cache_hit_writeback_invalidate(source, count * sizeof *source);

    const uint32_t failed = read_tmem(r, dest, source, readback_rect);
    if (failed == TAG_SETUP)
        return failed;
    volatile const uint16_t *const readback = UncachedAddr(dest);
    for (unsigned i = 0; i < TAG_PIXELS; ++i) {
        const uint16_t pixel = readback[i];
        const uint16_t expected = readback_rect ? seed_texel(seed, i) : TMEM_READBACK_FILL;
        if (pixel != expected) {
            if (!r->mismatches) {
                r->first_index = i;
                r->first_pixel = pixel;
            }
            ++r->mismatches;
        }
    }
    return failed | (r->mismatches ? TAG_READBACK : 0);
}

static bool tagged_first_row(const uint32_t row[4], unsigned seed)
{
    /* Linear source indices in the 32 x 64 tagged tile. */
    static const uint16_t indices[] = {1730, 1731, 1728, 1621, 1832, 1833, 1834, 1727};
    for (unsigned x = 0; x < sizeof indices / sizeof *indices; ++x) {
        const uint16_t pixel = row[x / 2] >> (x % 2 ? 0 : 16);
        if (pixel != seed_texel(seed, indices[x]))
            return false;
    }
    return true;
}

static void capture_boot_tmem(struct accu_result *result)
{
    if (!accu_rdp_claim(result))
        return;
    static uint16_t storage[TAG_PIXELS + 2 * TAG_GUARD] ACCU_TRACE_STORAGE;
    const size_t count = sizeof storage / sizeof *storage;
    for (unsigned i = 0; i < count; ++i)
        storage[i] = TMEM_READBACK_FILL;
    data_cache_hit_writeback_invalidate(storage, count * sizeof *storage);

    uint16_t *const dest = storage + TAG_GUARD;
    const uint32_t failed = read_tmem(&boot_tmem_readback, dest, NULL, true);
    if (failed) {
        accu_exact(result, failed, 0);
        return;
    }
    boot_tmem = dest;
    uint32_t hash = 2166136261u;
    for (unsigned i = 0; i < TAG_PIXELS; ++i) {
        hash = (hash ^ (dest[i] >> 8)) * 16777619u;
        hash = (hash ^ (dest[i] & 0xff)) * 16777619u;
    }
    accu_observe(result, hash);
}

void accu_rdp_capture_boot_tmem(void)
{
    static const struct accu_test test = {.run = capture_boot_tmem};
    boot_tmem_row.test = &test;
    accu_run_guarded(&boot_tmem_row);
}

void accu_rdp_boot_tmem_result(struct accu_result *result)
{
    *result = boot_tmem_row.result;
}

static void copy_tmem_seed(struct accu_result *result, unsigned variant)
{
    if (!seed_runs) {
        static __typeof__(*seed_runs) storage[TAG_CASES] ACCU_TRACE_STORAGE;
        seed_runs = storage;
    }
    const unsigned seed = variant == TAG_SEED_B;
    const unsigned line = variant == TAG_LINE_HOLDOUT ? COPY_HOLDOUT_LINE : COPY_RENDER_LINE;
    struct seed_run *const r = &seed_runs[variant];
    memset(r, 0, sizeof *r);
    if (!accu_rdp_claim(result))
        return;
    uint32_t failed = seed_tmem(&r->readback, seed, true);
    if (!failed) {
        run_copy(&r->copy, STEEP, NULL, LATCH_LOAD_ONLY, NULL, line);
        if (variant != TAG_LINE_HOLDOUT && r->copy.sample[EARLY].tick &&
            (!tagged_first_row(r->copy.sample[EARLY].row[0], seed) ||
             !tagged_first_row(r->copy.sample[LATE].row[0], seed)))
            r->copy.failed |= FIRST_ROW;
        failed = r->copy.failed;
    }
    data_cache_hit_writeback(r, sizeof *r);
    accu_exact(result, failed, 0);
}

void accu_copy_tmem_tags_a(struct accu_result *r) { copy_tmem_seed(r, TAG_SEED_A); }
void accu_copy_tmem_tags_b(struct accu_result *r) { copy_tmem_seed(r, TAG_SEED_B); }
void accu_copy_tmem_line(struct accu_result *r) { copy_tmem_seed(r, TAG_LINE_HOLDOUT); }

static void latch_case(struct accu_result *result, unsigned profile)
{
    static struct latch_run storage[LATCH_ARMS] ACCU_TRACE_STORAGE;
    latch_runs = storage;
    struct latch_run *const r = &latch_runs[profile];
    memset(r, 0, sizeof *r);
    if (!accu_rdp_claim(result))
        return;
    struct latch_work *work = profile == LATCH_STW_A || profile == LATCH_STW_B ? latch_work_buffer : NULL;
    if (work)
        data_cache_hit_writeback_invalidate(work->target, sizeof work->target);
    uint32_t failed = seed_tmem(&r->seeded.readback, 0, profile != LATCH_LOAD_ONLY);
    if (!failed) {
        run_copy(&r->seeded.copy, STEEP, work, profile, r->draws, COPY_RENDER_LINE);
        failed = r->seeded.copy.failed;
    }
    data_cache_hit_writeback(r, sizeof *r);
    accu_exact(result, failed, 0);
}

void accu_copy_load_only(struct accu_result *r) { latch_case(r, LATCH_LOAD_ONLY); }
void accu_copy_stw_a(struct accu_result *r) { latch_case(r, LATCH_STW_A); }
void accu_copy_stw_b(struct accu_result *r) { latch_case(r, LATCH_STW_B); }
void accu_copy_z_words(struct accu_result *r) { latch_case(r, LATCH_Z); }

void accu_copy_0d_emit(unsigned id, struct text_chunk *chunk, rdp_text_line emit)
{
    if (id == RDP_BOOT_TMEM_ID) {
        const struct tmem_readback *const r = &boot_tmem_readback;
        if (r->attempted)
            emit(chunk, "ACCU64/1 BOOTTMEM %u %06x %03x %02x %u\n",
                 id, r->current, r->status, r->mi, r->guards);
        if (boot_tmem) {
            for (unsigned i = 0; i < TAG_PIXELS; i += 8) {
                const uint16_t *const p = boot_tmem + i;
                emit(chunk, "ACCU64/1 BOOTTMEMDATA %u %u %04x%04x%04x%04x%04x%04x%04x%04x\n",
                     id, i, p[0], p[1], p[2], p[3], p[4], p[5], p[6], p[7]);
            }
        }
        return;
    }
    const bool line_holdout = id == RDP_TMEM_LINE_ID;
    const bool tagged = line_holdout || (id >= RDP_TMEM_TAG_FIRST && id <= RDP_TMEM_TAG_LAST);
    const bool latched = id >= RDP_COPY_LATCH_FIRST && id <= RDP_COPY_LATCH_LAST;
    if (tagged ? !seed_runs : latched ? !latch_runs : !is_copy_0d_test(id))
        return;
    const struct latch_run *const trial = latched ? &latch_runs[id - RDP_COPY_LATCH_FIRST] : NULL;
    const unsigned variant = line_holdout ? TAG_LINE_HOLDOUT : id == RDP_TMEM_TAG_LAST ? TAG_SEED_B : TAG_SEED_A;
    const struct seed_run *const seed = tagged ? &seed_runs[variant] : trial ? &trial->seeded : NULL;
    const struct tmem_readback *const readback = seed ? &seed->readback : NULL;
    if (readback && readback->attempted) {
        emit(chunk, "ACCU64/1 COPYTMEM %u %u %u %u %06x %03x %02x\n",
             id, variant == TAG_SEED_B, readback->mismatches, readback->guards,
             readback->current, readback->status, readback->mi);
        if (readback->mismatches)
            emit(chunk, "ACCU64/1 COPYTMEMDIFF %u %u %04x\n",
                 id, readback->first_index, readback->first_pixel);
    }
    if ((id == RDP_TMEM_TAG_FIRST || line_holdout) && seed->copy.base) {
        const unsigned line = line_holdout ? COPY_HOLDOUT_LINE : COPY_RENDER_LINE;
        emit(chunk, "ACCU64/1 COPYLINE %u %u %08x\n", id, line, render_tile(line));
    }
    if (trial && readback->attempted) {
        const unsigned profile = id - RDP_COPY_LATCH_FIRST;
        emit(chunk, "ACCU64/1 COPYLATCH %u %u %u\n", id, profile, profile != LATCH_LOAD_ONLY);
        if (profile == LATCH_STW_A || profile == LATCH_STW_B) {
            for (unsigned i = 0; i < 2; ++i) {
                const struct history *const h = &trial->draws[i];
                const uint32_t *const p = h->row;
                emit(chunk, "ACCU64/1 COPYLATCHSTW %u %u %u %08x %08x %08x %08x %08x %08x %08x %08x\n",
                     id, i, h->guards, p[0], p[1], p[2], p[3], p[4], p[5], p[6], p[7]);
            }
        }
    }
    const unsigned first = seed ? STEEP : id == RDP_COPY_0D_FIRST ? EMPTY : (id - RDP_COPY_0D_FIRST) + WIDE;
    const unsigned last = id == RDP_COPY_0D_FIRST ? WIDE : first;
    for (unsigned arm = first; arm <= last; ++arm) {
        const struct run *r = seed ? &seed->copy : &copy_0d_runs[arm];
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

enum { QUEUE_OPEN, QUEUE_FROZEN, QUEUE_STALLED, QUEUE_ARMS };
enum {
    OLD_DP, OLD_ACK, ACTIVE, FREEZE_SET, START_OFFER, END_OFFER,
    RAW_SP, SP_ACK, HELD, FREEZE_CLEAR, RELEASED, DP_ACK, QUEUE_EDGES,
};
enum {
    FREEZE_SET_CMD = 8, FREEZE_CLEAR_CMD = 4, FREEZE_BIT = 2,
    QUEUE_MI_SP = 1, MI_SP_DP = QUEUE_MI_SP | MI_DP, PENDING = START_VALID | END_VALID,
    QUEUE_WORDS = 2048, HOLD_COUNT = 4096, QUEUE_MARK = 0x689b689b,
};
enum {
    BAD_PRIME = 1, BAD_OFFER = 2, BAD_SP = 4, BAD_HOLD = 8, BAD_RELEASE = 16, BAD_MARK = 32,
    BAD_CURRENT = 64, BAD_FROZEN_MARK = 128,
};
enum { HEALTHY_CURRENT = 0xf0, STALLED_CURRENT = 0x1e0 };

struct queue_sample {
    uint32_t tick, start, end, current, status, mi, sp, pc, before, after, next;
};
struct frozen_run {
    uint32_t valid, failed, base, end, next, next_end, irq_lo, irq_hi;
    struct queue_sample edge[QUEUE_EDGES];
};
static uint32_t frozen_primary[QUEUE_WORDS] LATE_BSS(frozen_primary);
static uint32_t frozen_successor[16] LATE_BSS(frozen_successor);
static struct frozen_run frozen_runs[QUEUE_ARMS] LATE_BSS(frozen_runs);
static volatile uint32_t *const queue_pc = (void *)0xa4080000;

static void read_queue_sample(struct queue_sample *s, uint32_t epoch)
{
    const volatile uint32_t *marker = UncachedAddr(marks);
    s->tick = TICKS_READ() - epoch;
    s->start = dpc[DPC_START];
    s->end = dpc[DPC_END];
    s->current = dpc[DPC_CURRENT];
    s->status = dpc[DPC_STATUS];
    s->mi = *mi_interrupt;
    s->sp = *sp_status;
    s->pc = *queue_pc;
    s->before = marker[0];
    s->after = marker[2];
    s->next = marker[3];
}

static void queue_sample(struct frozen_run *r, unsigned index, uint32_t epoch)
{
    read_queue_sample(&r->edge[index], epoch);
    r->valid |= 1u << index;
}

static void queue_wait(uint32_t count)
{
    const uint32_t start = TICKS_READ();
    while (TICKS_READ() - start < count) {}
}

static void queue_issue(uint32_t start, uint32_t end)
{
    dpc[DPC_START] = start;
    dpc[DPC_END] = end;
    dma_barrier();
}

static bool queue_prime(struct frozen_run *r, bool stalled, uint32_t epoch)
{
    struct run geometry = {0};
    stage(&geometry, stalled ? STEEP : STRAIGHT, COPY_RENDER_LINE);
    const size_t bytes = geometry.end - geometry.base;
    memset(frozen_primary, 0, sizeof frozen_primary);
    memcpy(frozen_primary, commands, bytes);
    /* Each authored marker stays. Only the primer and successor can post DP. */
    frozen_primary[(geometry.prefix_end - geometry.base) / 4 - 2] = 0;
    frozen_primary[bytes / 4 - 2] = 0;
    const uint32_t next[] = {
        0xe7000000, 0, 0xff180003, bus(marks), 0xed000000, 0x00010004,
        0xef300000, 0, 0xf7000000, QUEUE_MARK, 0xf600c000, 0x0000c000,
        0xe9000000, 0,
    };
    memcpy(frozen_successor, next, sizeof next);
    data_cache_hit_writeback(frozen_primary, sizeof frozen_primary);
    data_cache_hit_writeback(frozen_successor, sizeof frozen_successor);
    r->base = bus(frozen_primary);
    r->end = r->base + sizeof frozen_primary;
    r->next = bus(frozen_successor);
    r->next_end = r->next + sizeof next;
    queue_issue(geometry.base, geometry.prefix_end);
    const bool irq = accu_rdp_wait_dp();
    queue_sample(r, OLD_DP, epoch);
    *mi_mode = 0x800;
    ((volatile uint32_t *)UncachedAddr(marks))[0] = PREFILL;
    dma_barrier();
    queue_sample(r, OLD_ACK, epoch);
    return irq && r->edge[OLD_DP].current == geometry.prefix_end &&
           r->edge[OLD_DP].before == FIRST_MARK && !(r->edge[OLD_ACK].mi & MI_SP_DP);
}

static bool queue_partial(const struct frozen_run *r, const struct queue_sample *s)
{
    return s->current >= r->base && s->current < r->end;
}

static bool queue_held(const struct frozen_run *r, const struct queue_sample *s, bool frozen)
{
    return s->start == r->next && s->end == r->next_end &&
           s->current == r->edge[END_OFFER].current && queue_partial(r, s) &&
           (s->status & (PENDING | FREEZE_BIT)) == (PENDING | (frozen ? FREEZE_BIT : 0)) &&
           !(s->mi & MI_SP_DP) && s->next == PREFILL;
}

static void queue_sp(struct frozen_run *r, uint32_t epoch)
{
    *queue_pc = RSP_AUDIO_ENTRY;
    dma_barrier();
    *sp_status = SP_WSTATUS_CLEAR_HALT | SP_WSTATUS_CLEAR_BROKE | SP_WSTATUS_CLEAR_SSTEP |
                 SP_WSTATUS_CLEAR_INTR | SP_WSTATUS_SET_INTR_BREAK | SP_WSTATUS_SET_SIG2 |
                 SP_WSTATUS_CLEAR_SIG0 | SP_WSTATUS_CLEAR_SIG1;
    const uint32_t start = TICKS_READ();
    do {
        if ((*mi_interrupt & QUEUE_MI_SP) && (*sp_status & SP_STATUS_BROKE))
            break;
    } while (TICKS_READ() - start < TICKS_FROM_MS(5));
    queue_sample(r, RAW_SP, epoch);
    *sp_status = SP_WSTATUS_CLEAR_INTR;
    dma_barrier();
    queue_sample(r, SP_ACK, epoch);
    const uint32_t normal = SP_STATUS_SIG2 | SP_STATUS_HALTED | SP_STATUS_BROKE | SP_STATUS_INTERRUPT_ON_BREAK;
    const struct queue_sample *signal = &r->edge[RAW_SP], *ack = &r->edge[SP_ACK];
    if ((signal->mi & MI_SP_DP) != QUEUE_MI_SP || (signal->sp & 0x3ff) != normal ||
        signal->pc != RSP_AUDIO_HALT || (ack->sp & 0x3ff) != normal || (ack->mi & MI_SP_DP))
        r->failed |= BAD_SP;
}

static void queue_trial(struct frozen_run *r, unsigned arm)
{
    const bool held = arm != QUEUE_OPEN, stalled = arm == QUEUE_STALLED;
    const uint32_t epoch = TICKS_READ();
    if (!queue_prime(r, stalled, epoch)) {
        r->failed |= BAD_PRIME;
        return;
    }

    if (arm == QUEUE_FROZEN)
        dpc[DPC_STATUS] = FREEZE_SET_CMD;
    queue_issue(r->base, r->end);
    const uint32_t start = TICKS_READ();
    while (TICKS_READ() - start < TICKS_FROM_MS(5)) {
        if (held ? dpc[DPC_CURRENT] > r->base : dpc[DPC_CURRENT] == r->end)
            break;
    }
    queue_wait(HOLD_COUNT);
    queue_sample(r, ACTIVE, epoch);
    const struct queue_sample *active = &r->edge[ACTIVE];
    if (stalled)
        dpc[DPC_STATUS] = FREEZE_SET_CMD;
    dma_barrier();
    queue_sample(r, FREEZE_SET, epoch);
    if (held && (!queue_partial(r, active) || (active->status & PENDING) ||
                 (stalled && ((active->status & (COMMAND_BUSY | FREEZE_BIT)) != COMMAND_BUSY ||
                              active->before != FIRST_MARK || active->after != PREFILL)) ||
                 !(r->edge[FREEZE_SET].status & FREEZE_BIT)))
        r->failed |= BAD_PRIME;

    dpc[DPC_START] = r->next;
    dma_barrier();
    queue_sample(r, START_OFFER, epoch);
    const struct queue_sample *offer = &r->edge[START_OFFER];
    if (offer->start != r->next || !(offer->status & START_VALID) ||
        (held && (!queue_partial(r, offer) || offer->end != r->end)))
        r->failed |= BAD_OFFER;

    /* Run the SP with no DP completion pending in every arm. */
    if (!held)
        queue_sp(r, epoch);
    dpc[DPC_END] = r->next_end;
    dma_barrier();
    queue_sample(r, END_OFFER, epoch);
    if (held) {
        if (!queue_held(r, &r->edge[END_OFFER], true))
            r->failed |= BAD_OFFER;
        queue_sp(r, epoch);
        queue_wait(HOLD_COUNT);
        queue_sample(r, HELD, epoch);
        if (!queue_held(r, &r->edge[SP_ACK], true) || !queue_held(r, &r->edge[HELD], true))
            r->failed |= BAD_HOLD;
    }

    const uint32_t release = TICKS_READ();
    dpc[DPC_STATUS] = FREEZE_CLEAR_CMD;
    dma_barrier();
    queue_sample(r, FREEZE_CLEAR, epoch);
    const uint32_t limit = stalled ? HOLD_COUNT * 4 : TICKS_FROM_MS(10);
    do {
        const uint32_t before = TICKS_READ() - release;
        if (*mi_interrupt & MI_DP) {
            r->irq_hi = TICKS_READ() - release;
            break;
        }
        r->irq_lo = before;
    } while (TICKS_READ() - release < limit);
    queue_sample(r, RELEASED, epoch);
    const struct queue_sample *final = &r->edge[RELEASED];
    if (stalled) {
        if (!queue_held(r, final, false) || r->irq_hi)
            r->failed |= BAD_RELEASE;
    } else if (!r->irq_hi || final->current != r->next_end ||
               (final->status & (DPC_BUSY | FREEZE_BIT)) || (final->mi & MI_SP_DP) != MI_DP) {
        r->failed |= BAD_RELEASE;
    }
    if (final->before != FIRST_MARK || final->after != (stalled ? PREFILL : LAST_MARK) ||
        final->next != (stalled ? PREFILL : QUEUE_MARK))
        r->failed |= BAD_MARK;

    *mi_mode = 0x800;
    dma_barrier();
    queue_sample(r, DP_ACK, epoch);
    if (r->edge[DP_ACK].mi & MI_SP_DP)
        r->failed |= BAD_RELEASE;
}

static void score_frozen_current(struct frozen_run *r, bool stalled)
{
    const uint32_t current = r->base + (stalled ? STALLED_CURRENT : HEALTHY_CURRENT);
    const uint32_t before = stalled ? FIRST_MARK : PREFILL;
    for (unsigned i = ACTIVE; i <= HELD; ++i) {
        if (!(r->valid & (1u << i)))
            continue;
        const struct queue_sample *s = &r->edge[i];
        if (s->current != current)
            r->failed |= BAD_CURRENT;
        if (s->before != before || s->after != PREFILL || s->next != PREFILL)
            r->failed |= BAD_FROZEN_MARK;
    }
}

#include "rdp_frozen_latches.inc"

void accu_rdp_frozen_queue(struct accu_result *result)
{
    memset(frozen_runs, 0, sizeof frozen_runs);
    if (!accu_rdp_claim(result) || !accu_overlap_sp_claim(result))
        return;
    if (!accu_rsp_yield_prepare(0, 0)) {
        accu_exact(result, BAD_SP, 0);
        return;
    }
    if (accu_frozen_queue_latches) {
        run_frozen_latches(result);
        return;
    }

    for (unsigned arm = 0; arm < QUEUE_ARMS; ++arm) {
        struct frozen_run *r = &frozen_runs[arm];
        queue_trial(r, arm);
        if (r->failed & (BAD_PRIME | BAD_RELEASE))
            break;
    }
    score_frozen_current(&frozen_runs[QUEUE_FROZEN], false);
    score_frozen_current(&frozen_runs[QUEUE_STALLED], true);
    uint32_t failed = 0;
    for (unsigned arm = 0; arm < QUEUE_ARMS; ++arm)
        failed |= frozen_runs[arm].failed << (arm * 8);
    data_cache_hit_writeback(frozen_runs, sizeof frozen_runs);
    accu_exact(result, failed, 0);
}

void accu_rdp_frozen_queue_emit(unsigned id, struct text_chunk *chunk, rdp_text_line emit)
{
    if (id != RDP_FROZEN_QUEUE_ID)
        return;
    for (unsigned arm = 0; arm < QUEUE_ARMS; ++arm) {
        const struct frozen_run *r = &frozen_runs[arm];
        if (!r->valid)
            continue;
        emit(chunk, "ACCU64/1 RDPFREEZE %u %u %02x %06x %06x %06x %06x %u %u\n",
             id, arm, r->failed, r->base, r->end, r->next, r->next_end, r->irq_lo, r->irq_hi);
        for (unsigned i = 0; i < QUEUE_EDGES; ++i) {
            const struct queue_sample *s = &r->edge[i];
            if (!(r->valid & (1u << i)))
                continue;
            emit(chunk, "ACCU64/1 RDPFREEZEEDGE %u %u %u %u %06x %06x %06x %03x %02x %03x %03x %08x %08x %08x\n",
                 id, arm, i, s->tick, s->start, s->end, s->current, s->status, s->mi, s->sp, s->pc,
                 s->before, s->after, s->next);
        }
    }
}
