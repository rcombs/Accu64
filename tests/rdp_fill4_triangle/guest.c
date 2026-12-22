#include <rdk.h>
#include <stdint.h>
#include "../../src/probe_capture.h"
#include "../../src/rdp/rdp_test.h"
#include "../../src/rdram_fixtures.h"

enum {
    MAGIC = 0x46345431, HOLD = 3750000, NOP_TAIL = 2048, SAMPLES = 5,
    WORDS = 320 * 240, GUARD_WORDS = 16, MARKER_WORDS = 8 * 8 / 2,
    PREFIX_WORDS = 64, FILL4_MI_DP = 0x20,
    ORIGINAL = 0x296b, PRIMER_COLOR = 0x17c1, NEXT_COLOR = 0x07c1,
};
enum { START, END, CURRENT, STATUS, CLOCK, BUF_BUSY, PIPE_BUSY, TMEM };
enum {
    NOP_LONG, RGBA16_LONG, RGBA4_SHORT, RGBA4_LONG, RGBA4_WRITE,
    MOVING_SHORT, MOVING_LONG, STEP_LONG,
};

static volatile uint32_t *const dp = (void *)0xa4100000u;
static volatile uint32_t *const fill4_mi_mode = (void *)0xa4300000u;
static volatile const uint32_t *const mi = (void *)0xa4300008u;
static volatile const uint32_t *const sp = (void *)0xa4040010u;
static volatile uint32_t *const vi = (void *)0xa4400000u;
static volatile const uint32_t *const ai = (void *)0xa4500000u;
static volatile const uint32_t *const pi = (void *)0xa4600010u;
static volatile const uint32_t *const si = (void *)0xa4800018u;
struct fill4_buffers {
    _Alignas(64) uint32_t target[WORDS + 2 * GUARD_WORDS], depth[WORDS + 2 * GUARD_WORDS];
    _Alignas(64) uint32_t scratch_marker[2][MARKER_WORDS + 2 * GUARD_WORDS];
    _Alignas(64) uint32_t marker_list[2][14];
    _Alignas(64) uint32_t main_list[2 * (NOP_TAIL + 24)];
};
_Static_assert(sizeof(struct fill4_buffers) <= ACCU_fill4_BYTES, "Fill4 triangle workspace");
#define buffers (*(struct fill4_buffers *)ACCU_SCRATCH(fill4))
#define target_surface (buffers.target)
#define depth_surface (buffers.depth)
#define scratch_marker (buffers.scratch_marker)
#define main_list (buffers.main_list)
#define marker_list (buffers.marker_list)

struct bracket { uint32_t lo, hi; };
struct state {
    struct bracket time;
    uint32_t start, end, current, status, mi, clock, buf, pipe, tmem;
};
struct observation {
    struct state dpc;
    struct bracket memory;
    uint32_t changed, hash, first, last, marker;
};
struct stage {
    struct bracket offer;
    uint32_t f_lo, f_hi, dp_lo, dp_hi, ack;
    struct observation samples[SAMPLES];
};
struct image {
    uint32_t changed, hash, first, last;
};
static _Alignas(16) struct {
    uint32_t magic, version, ready, failed, variant, hold, tv, sp, vi, ai, mode;
    uint32_t target, depth, primer, successor, first, last, next, next_end;
    uint32_t primer_irq, primer_ack, primer_errors;
    uint32_t edge[2][8];
    struct stage draw, following;
    struct image before_successor, after_successor, depth_image;
    uint32_t marker_errors, guards;
    uint32_t first_words[PREFIX_WORDS];
} report;
_Static_assert(sizeof report == 1240, "Fill4 triangle packet size");

static void fence(void) { __asm__ volatile("sync" ::: "memory"); }

static uint32_t seed(unsigned i)
{
    return (0xa74b32d5u + 0x63a78bu * i) ^ (i << 9);
}

static void prepare(uint32_t *surface, unsigned words, bool marker)
{
    volatile uint32_t *const p = UncachedAddr(surface);
    for (unsigned i = 0; i < words + 2 * GUARD_WORDS; ++i)
        p[i] = marker && i >= GUARD_WORDS && i < GUARD_WORDS + words ? 0x296b296bu : seed(i);
}

static unsigned guards(const uint32_t *surface, unsigned words)
{
    volatile const uint32_t *const p = UncachedAddr(surface);
    unsigned errors = 0;
    for (unsigned i = 0; i < GUARD_WORDS; ++i)
        errors += (p[i] != seed(i)) + (p[words + GUARD_WORDS + i] != seed(words + GUARD_WORDS + i));
    return errors;
}

static struct image inspect(const uint32_t *surface, unsigned words)
{
    volatile const uint32_t *const p = UncachedAddr(surface + GUARD_WORDS);
    struct image s = {.hash = 2166136261u, .first = UINT32_MAX, .last = UINT32_MAX};
    for (unsigned i = 0; i < words; ++i) {
        const uint32_t word = p[i];
        s.hash = (s.hash ^ word) * 16777619u;
        if (word != seed(GUARD_WORDS + i)) {
            if (!s.changed++)
                s.first = i;
            s.last = i;
        }
    }
    return s;
}

static unsigned marker_errors(unsigned index, uint16_t color)
{
    volatile const uint32_t *const p = UncachedAddr(scratch_marker[index] + GUARD_WORDS);
    unsigned errors = 0;
    for (unsigned i = 0; i < MARKER_WORDS; ++i) {
        const uint32_t expected = i == 5 ? (uint32_t)color << 16 | color : 0x296b296b;
        errors += p[i] != expected;
    }
    return errors;
}

static uint32_t xy(unsigned x, unsigned y) { return x << 12 | y; }

static void emit(uint32_t **out, uint32_t hi, uint32_t lo)
{
    *(*out)++ = hi;
    *(*out)++ = lo;
}

static void build_marker(unsigned i, unsigned color, uint32_t address)
{
    uint32_t *p = marker_list[i];
    emit(&p, 0xe7000000, 0);
    emit(&p, 0xff100007, address);
    emit(&p, 0xed000000, xy(32, 32));
    emit(&p, 0xef300000, 0);
    emit(&p, 0xf7000000, color << 16 | color);
    emit(&p, 0xf6000000 | xy(12, 4), xy(8, 4));
    emit(&p, 0xe9000000, 0);

    data_cache_hit_writeback(marker_list[i], sizeof marker_list[i]);
}

static uint32_t y(int quarter)
{
    return (uint32_t)quarter & 0x3fffu;
}

static void emit_triangle(uint32_t **p, unsigned index, const uint32_t edges[8], bool nop)
{
    for (unsigned i = 0; i < 8; ++i)
        report.edge[index][i] = nop ? 0 : edges[i];
    for (unsigned i = 0; i < 8; i += 2)
        emit(p, report.edge[index][i], report.edge[index][i + 1]);
}

static void build_target(unsigned variant)
{
    uint32_t *p = main_list;
    if (variant >= MOVING_SHORT) {
        /* The moving major edge retains the clipped top and reversed Y split.
         * The accepted contrast uses a one-column scissor and a stepped minor edge. */
        const bool stepped = variant == STEP_LONG;
        const uint32_t moving_edges[8] = {
            0x08800000 | y(68), y(496) << 16 | y(-768),
            38u << 16, 0, 3u << 16, 1536, 41u << 16, (uint32_t)-512,
        };
        const uint32_t step_edges[8] = {
            0x08800000 | y(440), y(128) << 16 | y(12),
            40u << 16, 0, 42u << 16, 0, 47u << 16, 0,
        };
        emit(&p, 0xe7000000, 0);
        emit(&p, 0xff000000, report.target);
        emit(&p, 0xfe000000, report.depth);
        emit(&p, 0xed000000 | (stepped ? xy(43 * 4, 0) : 0),
             xy((stepped ? 44u : 320u) * 4, 240 * 4));
        emit(&p, 0xef382c3f, report.mode);
        emit(&p, 0xf7000000, 0x51c6e3a7);
        emit_triangle(&p, 0, stepped ? step_edges : moving_edges, false);
    } else {

        /* A one-column right-major triangle whose major edge meets
         * the scissor. The width-one surface exposes both end masks. */
        const uint32_t write_edges[8] = {
            0x08000000 | y(256), y(256) << 16 | y(12),
            38u << 16, 0, 43u << 16, 0, 38u << 16, 0,
        };
        /* A left-major triangle with a clipped top and reversed Y split. */
        const uint32_t stall_edges[8] = {
            0x08800000 | y(68), y(496) << 16 | y(-768),
            38u << 16, 0, 3u << 16, 0, 41u << 16, (uint32_t)-512,
        };
        emit(&p, 0xe7000000, 0);
        emit(&p, 0xff000000 | (variant == RGBA16_LONG ? 0x100000 : 0), report.target);
        emit(&p, 0xfe000000, report.depth);
        emit(&p, 0xef382c3f, report.mode);
        emit(&p, 0xed000000 | xy(43 * 4, 0), xy(44 * 4, 240 * 4));
        emit(&p, 0xf7000000, 0x51c6e3a7);
        emit_triangle(&p, 0, write_edges, variant == NOP_LONG);
        emit(&p, 0xe7000000, 0);
        emit(&p, 0xed000000, xy(320 * 4, 240 * 4));
        emit(&p, 0xf7000000, 0xbace7f21);
        emit_triangle(&p, 1, stall_edges, variant == NOP_LONG || variant == RGBA4_WRITE);

    }
    const bool short_list = variant == RGBA4_SHORT || variant == MOVING_SHORT;
    if (!short_list) {
        emit(&p, 0xe7000000, 0);
        for (unsigned i = 0; i < NOP_TAIL; ++i)
            emit(&p, 0, 0);
        emit(&p, 0xe9000000, 0);
    }
    report.last = PhysicalAddr(p);

    data_cache_hit_writeback(main_list, (size_t)(p - main_list) * sizeof *p);
}

static struct state snapshot(uint32_t epoch)
{
    struct state s;
    s.time.lo = TICKS_READ() - epoch;
    s.mi = *mi;
    s.start = dp[START];
    s.end = dp[END];
    s.current = dp[CURRENT];
    s.status = dp[STATUS];
    s.clock = dp[CLOCK];
    s.buf = dp[BUF_BUSY];
    s.pipe = dp[PIPE_BUSY];
    s.tmem = dp[TMEM];
    s.time.hi = TICKS_READ() - epoch;
    return s;
}

static void wait_count(uint32_t epoch, uint32_t target_count)
{
    while (TICKS_READ() - epoch < target_count) {}
}

static void submit(struct stage *stage, uint32_t start, uint32_t end)
{
    static const uint32_t checkpoints[SAMPLES] = {0, 2048, 16384, 262144, HOLD};
    const uint32_t epoch = TICKS_READ();
    dp[START] = start;
    fence();
    stage->offer.lo = TICKS_READ() - epoch;
    dp[END] = end;
    fence();
    stage->offer.hi = TICKS_READ() - epoch;

    for (unsigned i = 0; i < SAMPLES; ++i) {
        wait_count(epoch, stage->offer.hi + checkpoints[i]);
        struct observation *const o = &stage->samples[i];
        o->dpc = snapshot(epoch);
        if (!stage->f_hi) {
            if (o->dpc.current == end)
                stage->f_hi = o->dpc.time.hi;
            else
                stage->f_lo = o->dpc.time.lo;
        }

        if (!stage->dp_hi) {
            if (o->dpc.mi & FILL4_MI_DP)
                stage->dp_hi = o->dpc.time.hi;
            else
                stage->dp_lo = o->dpc.time.lo;
        }
        o->memory.lo = TICKS_READ() - epoch;
        const struct image prefix = inspect(target_surface, PREFIX_WORDS);
        o->marker = ((volatile const uint32_t *)UncachedAddr(scratch_marker[1]))[GUARD_WORDS + 5];
        o->memory.hi = TICKS_READ() - epoch;
        o->changed = prefix.changed;
        o->hash = prefix.hash;
        o->first = prefix.first;
        o->last = prefix.last;
    }

    if (stage->dp_hi) {
        *fill4_mi_mode = 0x800;
        fence();
    }
    stage->ack = *mi;
}

/* Establish the graphics state before offering the triangle. A long command can
 * advance the fetch cursor without changing the image. */
static bool prime(void)
{
    const uint32_t start = PhysicalAddr(marker_list[0]);
    dp[START] = start;
    fence();
    dp[END] = start + sizeof marker_list[0];
    fence();
    const uint32_t epoch = TICKS_READ();
    while (!(*mi & FILL4_MI_DP) && TICKS_READ() - epoch < TICKS_FROM_MS(10)) {}
    report.primer_irq = *mi;
    *fill4_mi_mode = 0x800;
    fence();
    report.primer_ack = *mi;
    report.primer_errors = marker_errors(0, PRIMER_COLOR);
    return (report.primer_irq & FILL4_MI_DP) && !(report.primer_ack & FILL4_MI_DP)
        && !report.primer_errors && dp[CURRENT] == start + sizeof marker_list[0];
}

static void run(void)
{
    report.target = PhysicalAddr(target_surface + GUARD_WORDS);
    report.depth = PhysicalAddr(depth_surface + GUARD_WORDS);
    report.primer = PhysicalAddr(scratch_marker[0] + GUARD_WORDS);
    report.successor = PhysicalAddr(scratch_marker[1] + GUARD_WORDS);
    report.first = PhysicalAddr(main_list);
    report.next = PhysicalAddr(marker_list[1]);
    report.next_end = report.next + sizeof marker_list[1];
    prepare(target_surface, WORDS, false);
    prepare(depth_surface, WORDS, false);

    for (unsigned i = 0; i < 2; ++i)
        prepare(scratch_marker[i], MARKER_WORDS, true);
    build_marker(0, PRIMER_COLOR, report.primer);
    build_marker(1, NEXT_COLOR, report.successor);
    build_target(report.variant);
    fence();
    if (!prime()) {
        report.failed = 2;
        return;
    }

    submit(&report.draw, report.first, report.last);
    report.before_successor = inspect(target_surface, WORDS);
    submit(&report.following, report.next, report.next_end);
    report.after_successor = inspect(target_surface, WORDS);
    report.depth_image = inspect(depth_surface, WORDS);
    const uint32_t foreground = report.following.samples[SAMPLES - 1].marker;
    report.marker_errors = marker_errors(1, foreground == 0x07c107c1u ? NEXT_COLOR : ORIGINAL);
    report.guards = guards(target_surface, WORDS) + guards(depth_surface, WORDS);
    for (unsigned i = 0; i < 2; ++i)
        report.guards += guards(scratch_marker[i], MARKER_WORDS);

    volatile const uint32_t *const p = UncachedAddr(target_surface + GUARD_WORDS);
    for (unsigned i = 0; i < PREFIX_WORDS; ++i)
        report.first_words[i] = p[i];
}

static void fill4_triangle(struct accu_result *result, unsigned variant)
{
    const unsigned tv = get_tv_type();
    if (tv != TV_NTSC || (*sp & 0xd) != 1 || (*mi & 0x21) || (vi[0] & 3) ||
        (ai[2] & 1) || ai[1] || (ai[3] & 0xc0000000u) || ((*pi | *si) & 3)) {
        accu_skip(result, 1);
        return;
    }
    if (!accu_rdp_claim(result))
        return;

    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    memset(&report, 0, sizeof report);
    report.magic = MAGIC;
    report.version = 1;
    report.variant = variant;
    report.hold = HOLD;
    report.tv = tv;
    report.sp = *sp;
    report.vi = vi[0];
    report.ai = ai[3];
    report.mode = 0x0f0a4000;
    run();
    report.ready = 1;

    accu_probe_capture(FILL4_TRIANGLE_FIRST + variant, &report, sizeof report);

    /* Terminal state and color witnesses from the cold standalone controls. */
    static const struct {
        uint16_t cursor, status, next_status;
        bool completes;
        struct image color;
    } expected[] = {
        {16536, 0x080, 0x080, true,  { 0,  408935877u, UINT32_MAX, UINT32_MAX}},
        {16536, 0x080, 0x080, true,  {27, 2272685453u,  1, 27}},
        {  136, 0x0a0, 0x0e0, false, {16, 3970525537u, 11, 26}},
        {  320, 0x160, 0x760, false, {16, 3970525537u, 11, 26}},
        {16536, 0x080, 0x080, true,  {16, 3970525537u, 11, 26}},
        {   80, 0x0a0, 0x0e0, false, { 0,  408935877u, UINT32_MAX, UINT32_MAX}},
        {  320, 0x160, 0x760, false, { 0,  408935877u, UINT32_MAX, UINT32_MAX}},
        {16480, 0x080, 0x080, true,  {10, 3709812514u, 10, 19}},
    };

    const __typeof__(*expected) *const want = &expected[variant];
    const struct observation *const draw = &report.draw.samples[SAMPLES - 1];
    const struct observation *const next = &report.following.samples[SAMPLES - 1];
    const uint32_t next_cursor = want->next_status & 0x600 ? draw->dpc.current : report.next_end;
    unsigned failed = report.failed;
    if (draw->dpc.start != report.first || draw->dpc.end != report.last ||
        draw->dpc.current != report.first + want->cursor || draw->dpc.status != want->status ||
        next->dpc.start != report.next || next->dpc.end != report.next_end ||
        next->dpc.current != next_cursor || next->dpc.status != want->next_status)
        failed |= 4;

    if ((report.draw.dp_hi != 0) != want->completes ||
        (report.following.dp_hi != 0) != want->completes ||
        (report.draw.ack | report.following.ack) & FILL4_MI_DP ||
        next->marker != (want->completes ? 0x07c107c1u : 0x296b296bu))
        failed |= 8;
    if (memcmp(&report.before_successor, &want->color, sizeof want->color) ||
        memcmp(&report.after_successor, &want->color, sizeof want->color) ||
        report.depth_image.changed || report.marker_errors || report.guards)
        failed |= 16;

    accu_exact(result, failed, 0);
}

#define TRIANGLE_CASES(X) \
    X(NOP_LONG, "nop-long") \
    X(RGBA16_LONG, "rgba16-long") \
    X(RGBA4_SHORT, "short") \
    X(RGBA4_LONG, "long") \
    X(RGBA4_WRITE, "write") \
    X(MOVING_SHORT, "moving-short") \
    X(MOVING_LONG, "moving-long") \
    X(STEP_LONG, "step-long")
#define TRIANGLE_CASE(variant, label) \
    static void fill4_##variant(struct accu_result *result) { fill4_triangle(result, variant); }
TRIANGLE_CASES(TRIANGLE_CASE)
#define TRIANGLE_ROW(variant, label) {FILL4_TRIANGLE_FIRST + variant, "rdp.fill4-triangle-" label, fill4_##variant, .flags = ACCU_TEST_QUIET | ACCU_TEST_COLD},
ACCU_TEST_TABLE(accu_fill4_triangle_tests) = {TRIANGLE_CASES(TRIANGLE_ROW) {0}};
