#include <rdk.h>
#include <stdint.h>
#include "../../src/probe_capture.h"
#include "../../src/rdp/rdp_test.h"
#include "../../src/rdram_fixtures.h"

enum {
    MAGIC = 0x46345332, WIDTH = 64, HEIGHT = 24, BODY = WIDTH * HEIGHT / 2,
    SKIRT = 16, SRAM_WORDS = BODY + 2 * SKIRT,
    POLL = 128, SHORT_LIMIT = 750000, FILL4_MI_DP = 0x20,
    PRIMER_COLOR = 0x17c1, TARGET_COLOR = 0x59a7, NEXT_COLOR = 0xe801,
};
enum { START, END, CURRENT, STATUS };
enum { INVERTED, QUARTER, EQUAL, ORDERED, RGBA16, UNSUPPORTED,
       COVERAGE_ORDERED, COVERAGE_X_EMPTY, COVERAGE_ONE_ROW,
       COVERAGE_TWO_ROWS, COVERAGE_TWO_ROWS_HALF };
enum { PRIMER, TARGET, SUCCESSOR, LISTS, WORDS = 16 };

static volatile uint32_t *const dp = (void *)0xa4100000u;
static volatile uint32_t *const fill4_mi_mode = (void *)0xa4300000u;
static volatile const uint32_t *const mi = (void *)0xa4300008u;
static volatile const uint32_t *const sp = (void *)0xa4040010u;
static volatile const uint32_t *const vi = (void *)0xa4400000u;
static volatile const uint32_t *const ai = (void *)0xa4500000u;
struct fill4_buffers {
    _Alignas(64) uint32_t commands[LISTS][WORDS];
    _Alignas(64) uint32_t surface[LISTS][SRAM_WORDS], depth[SRAM_WORDS];
};
_Static_assert(sizeof(struct fill4_buffers) <= ACCU_fill4_BYTES, "Fill4 scissor workspace");
#define buffers (*(struct fill4_buffers *)ACCU_SCRATCH(fill4))
#define commands (buffers.commands)
#define surface (buffers.surface)
#define depth_buffer (buffers.depth)

struct observation {
    uint32_t lo, hi, start, end, current, status, mi;
};
struct run {
    uint32_t issue_lo, issue_hi, fetch_lo, fetch_hi, irq_lo, irq_hi, ack, guards;
    struct observation opening, first_irq, settled;
};
struct image_hashes {
    uint32_t target, depth, successor, guards;
};
static _Alignas(16) struct {
    uint32_t magic, version, ready, variant, failed, hold;
    uint32_t ylo, yhi, image_size, other_mode, original_sp, original_dp;
    uint32_t vi_control, ai_status, color_changed, depth_changed;
    uint32_t target_color_errors, prime_color_errors, successor_color_errors, depth_guards;
    uint32_t offered[LISTS], framebuffer[LISTS], depth_address, reserved;
    struct run list[LISTS];
    uint32_t target_scissor[2];
    struct image_hashes after_hold, after_successor;
} report;
_Static_assert(sizeof(struct run) == 116, "Snapshot run");
_Static_assert(sizeof report == 500, "Coverage packet");

static void sync_bus(void)
{
    __asm__ volatile("sync" ::: "memory");
}

static uint32_t seed(unsigned surface_index, unsigned word)
{
    return (0x29653491u + (surface_index << 24)) ^ word * 0x0003ac19u;
}

static void initialize(unsigned index, uint32_t *image)
{
    volatile uint32_t *const dst = UncachedAddr(image);
    for (unsigned i = 0; i < SRAM_WORDS; ++i)
        dst[i] = seed(index, i);
}

static unsigned guards(unsigned index, const uint32_t *image)
{
    volatile const uint32_t *const src = UncachedAddr(image);
    unsigned errors = 0;
    for (unsigned i = 0; i < SKIRT; ++i) {
        errors += src[i] != seed(index, i);
        errors += src[SKIRT + BODY + i] != seed(index, SKIRT + BODY + i);
    }
    return errors;
}

static unsigned changed(unsigned index, const uint32_t *image)
{
    volatile const uint32_t *const src = UncachedAddr(image);
    unsigned count = 0;
    for (unsigned i = SKIRT; i < SKIRT + BODY; ++i)
        count += src[i] != seed(index, i);
    return count;
}

static unsigned check_color(unsigned index, uint16_t color, unsigned xmin,
                            unsigned xmax, unsigned ymin, unsigned ymax)
{
    volatile const uint16_t *const src = UncachedAddr(surface[index] + SKIRT);
    unsigned errors = 0;
    for (unsigned y = 0; y < HEIGHT; ++y)
        for (unsigned x = 0; x < WIDTH; ++x) {
            const unsigned i = y * WIDTH + x;
            const uint32_t background = seed(index, SKIRT + i / 2);
            const uint16_t expected = x >= xmin && x <= xmax && y >= ymin && y <= ymax
                ? color : (uint16_t)(background >> ((i & 1) ? 0 : 16));
            errors += src[i] != expected;
        }
    return errors;
}

static uint32_t hash_words(uint32_t hash, const uint32_t *image, unsigned words)
{
    volatile const uint32_t *const src = UncachedAddr(image);
    for (unsigned i = 0; i < words; ++i) {
        const uint32_t word = src[i];
        for (int shift = 24; shift >= 0; shift -= 8)
            hash = (hash ^ ((word >> shift) & 0xff)) * 16777619u;
    }
    return hash;
}

/* Preserve a compact record of the surfaces around each submission. The scissor
 * can suppress writes even when the command processor consumes the entire list. */
static struct image_hashes hash_images(void)
{
    const uint32_t basis = 2166136261u;
    struct image_hashes hashes = {
        .target = hash_words(basis, surface[TARGET] + SKIRT, BODY),
        .depth = hash_words(basis, depth_buffer + SKIRT, BODY),
        .successor = hash_words(basis, surface[SUCCESSOR] + SKIRT, BODY),
        .guards = basis,
    };

    for (unsigned i = 0; i < LISTS; ++i) {
        hashes.guards = hash_words(hashes.guards, surface[i], SKIRT);
        hashes.guards = hash_words(hashes.guards, surface[i] + SKIRT + BODY, SKIRT);
    }
    hashes.guards = hash_words(hashes.guards, depth_buffer, SKIRT);
    hashes.guards = hash_words(hashes.guards, depth_buffer + SKIRT + BODY, SKIRT);
    return hashes;
}

static uint32_t xy(unsigned x, unsigned y)
{
    return (x << 12) | y;
}

static void build(unsigned list, unsigned size, unsigned ylo, unsigned yhi,
                  unsigned mode, unsigned x0, unsigned y0, unsigned x1, unsigned y1,
                  uint16_t color)
{
    const unsigned scissor_left = list == TARGET && report.variant == COVERAGE_X_EMPTY ? 28 : 4;
    const unsigned scissor_right = list == TARGET && report.variant == COVERAGE_TWO_ROWS_HALF ? 18 : 60;
    const uint32_t words[WORDS] = {
        0xe7000000, 0,                                              // PipeSync
        0xff000000 | (size << 19) | (WIDTH - 1), report.framebuffer[list],
        0xfe000000, report.depth_address,
        0xed000000 | xy(scissor_left * 4, ylo), xy(scissor_right * 4, yhi),
        0xef300000, mode,                                           // FILL cycle
        0xf7000000, (uint32_t)color << 16 | color,
        0xf6000000 | xy(4 * x1, 4 * y1), xy(4 * x0, 4 * y0),
        0xe9000000, 0,
    };

    memcpy(commands[list], words, sizeof words);
    data_cache_hit_writeback(commands[list], sizeof words);
}

static struct observation sample(uint32_t epoch)
{
    struct observation s;
    s.lo = TICKS_READ() - epoch;
    s.mi = *mi;
    s.start = dp[START];
    s.current = dp[CURRENT];
    s.status = dp[STATUS];
    s.end = dp[END];
    s.hi = TICKS_READ() - epoch;
    return s;
}

static void submit(unsigned list, bool hold)
{
    struct run *const run = &report.list[list];
    const uint32_t end = report.offered[list] + WORDS * 4;
    dp[START] = report.offered[list];
    sync_bus();
    const uint32_t epoch = TICKS_READ();
    run->issue_lo = TICKS_READ() - epoch;
    dp[END] = end;
    sync_bus();
    run->issue_hi = TICKS_READ() - epoch;

    struct observation s = sample(epoch);
    run->opening = s;

    const uint32_t until = run->issue_hi + (hold ? report.hold : SHORT_LIMIT);
    for (;;) {
        if (!run->fetch_hi) {
            if (s.current == end)
                run->fetch_hi = s.hi;
            else
                run->fetch_lo = s.lo;
        }
        if (!run->irq_hi) {
            if (s.mi & FILL4_MI_DP) {
                run->irq_hi = s.hi;
                run->first_irq = s;
            } else {
                run->irq_lo = s.lo;
            }
        }

        if ((!hold && run->irq_hi) || s.lo >= until)
            break;
        const uint32_t next = s.hi + POLL;
        while (TICKS_READ() - epoch < next) {}
        s = sample(epoch);
    }
    run->settled = s;
    if (run->irq_hi) {
        *fill4_mi_mode = 0x800;
        sync_bus();
        run->ack = *mi;
    }
}

static void run(unsigned variant)
{
    for (unsigned i = 0; i < LISTS; ++i) {
        report.offered[i] = PhysicalAddr(commands[i]);
        report.framebuffer[i] = PhysicalAddr(surface[i] + SKIRT);
        initialize(i, surface[i]);
    }
    report.depth_address = PhysicalAddr(depth_buffer + SKIRT);
    initialize(LISTS, depth_buffer);
    sync_bus();

    build(PRIMER, 2, 0, 4 * HEIGHT, 0, 8, 1, 11, 1, PRIMER_COLOR);
    build(SUCCESSOR, 2, 0, 4 * HEIGHT, 0, 12, 2, 15, 2, NEXT_COLOR);
    report.ylo = 20;
    report.yhi = variant == INVERTED ? 8 : variant == QUARTER ? 19 : variant == EQUAL ? 20 : 36;
    report.image_size = variant == RGBA16 ? 2 : 0;
    report.other_mode = variant == RGBA16 ? 0 : variant == UNSUPPORTED ? 0x40 : 0x50;
    if (variant >= COVERAGE_ORDERED)
        report.other_mode = 0x40;
    if (variant == COVERAGE_ONE_ROW)
        report.yhi = 24;
    else if (variant == COVERAGE_TWO_ROWS || variant == COVERAGE_TWO_ROWS_HALF)
        report.yhi = 28;
    build(TARGET, report.image_size, report.ylo, report.yhi, report.other_mode,
          8, 3, 27, 11, TARGET_COLOR);

    report.target_scissor[0] = commands[TARGET][6];
    report.target_scissor[1] = commands[TARGET][7];

    submit(PRIMER, false);
    report.prime_color_errors = check_color(PRIMER, PRIMER_COLOR, 8, 11, 1, 1);
    if (!report.list[PRIMER].irq_hi || report.list[PRIMER].ack & FILL4_MI_DP ||
        report.prime_color_errors) {
        report.failed = 2;
        return;
    }
    submit(TARGET, true);
    report.color_changed = changed(TARGET, surface[TARGET]);
    report.depth_changed = changed(LISTS, depth_buffer);

    if (variant == RGBA16)
        report.target_color_errors = check_color(TARGET, TARGET_COLOR, 8, 27, 5, 8);
    report.after_hold = hash_images();
    if (report.list[TARGET].irq_hi && !(report.list[TARGET].ack & FILL4_MI_DP))
        submit(SUCCESSOR, false);
    report.successor_color_errors = report.list[SUCCESSOR].issue_hi
        ? check_color(SUCCESSOR, NEXT_COLOR, 12, 15, 2, 2)
        : changed(SUCCESSOR, surface[SUCCESSOR]);

    for (unsigned i = 0; i < LISTS; ++i)
        report.list[i].guards = guards(i, surface[i]);
    report.depth_guards = guards(LISTS, depth_buffer);
    report.after_successor = hash_images();
}

static void fill4_scissor(struct accu_result *result, unsigned variant)
{
    if ((*sp & 0xd) != 1 || (*mi & 0x21) || (vi[0] & 3) ||
        (ai[3] & 0xc0000000u)) {
        accu_skip(result, 1);
        return;
    }
    if (!accu_rdp_claim(result))
        return;

    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    memset(&report, 0, sizeof report);
    report.magic = MAGIC;
    report.version = variant >= COVERAGE_ORDERED ? 2 : 1;
    report.variant = variant;
    report.hold = TICKS_FROM_MS(80);
    report.original_sp = *sp;
    report.original_dp = dp[STATUS];
    report.vi_control = vi[0];
    report.ai_status = ai[3];
    run(variant);
    report.ready = 1;

    accu_probe_capture(FILL4_SCISSOR_FIRST + variant, &report,
                       report.version == 2 ? sizeof report : offsetof(__typeof__(report), target_scissor));

    static const uint8_t settled_status[] = {
        0x80, 0x80, 0x80, 0xe0, 0x80, 0xe0, 0xe0, 0x80, 0xa0, 0xa0, 0xa0,
    };
    const struct run *const target = &report.list[TARGET], *const next = &report.list[SUCCESSOR];
    const bool completes = settled_status[variant] == 0x80;
    unsigned failed = report.failed;
    if (target->settled.current != report.offered[TARGET] + WORDS * 4 ||
        target->settled.status != settled_status[variant] ||
        (target->irq_hi != 0) != completes || (next->irq_hi != 0) != completes ||
        (completes && (target->first_irq.status != 0x80 || (target->ack | next->ack) & FILL4_MI_DP)))
        failed |= 4;

    if (report.color_changed != (variant == RGBA16 ? 40 : 0) || report.depth_changed ||
        report.target_color_errors || report.successor_color_errors || report.depth_guards)
        failed |= 8;
    for (unsigned i = 0; i < LISTS; ++i)
        if (report.list[i].guards)
            failed |= 16;
    if (variant >= COVERAGE_ORDERED &&
        (report.after_hold.target != 1970580621u || report.after_hold.depth != 1025573013u ||
         report.after_hold.successor != 3265361777u || report.after_hold.guards != 510853605u ||
         report.after_successor.target != report.after_hold.target ||
         report.after_successor.depth != report.after_hold.depth ||
         report.after_successor.successor != (completes ? 3297028090u : 3265361777u) ||
         report.after_successor.guards != report.after_hold.guards))
        failed |= 32;

    accu_exact(result, failed, 0);
}

#define SCISSOR_CASE(variant, label) \
    static void fill4_##variant(struct accu_result *result) { fill4_scissor(result, variant); }

#define SCISSOR_CASES(X) \
    X(INVERTED, "inverted") \
    X(QUARTER, "quarter") \
    X(EQUAL, "equal") \
    X(ORDERED, "ordered") \
    X(RGBA16, "rgba16") \
    X(UNSUPPORTED, "unsupported") \
    X(COVERAGE_ORDERED, "ordered-coverage") \
    X(COVERAGE_X_EMPTY, "x-empty") \
    X(COVERAGE_ONE_ROW, "one-row") \
    X(COVERAGE_TWO_ROWS, "two-rows") \
    X(COVERAGE_TWO_ROWS_HALF, "two-rows-half")
SCISSOR_CASES(SCISSOR_CASE)
#define SCISSOR_ROW(variant, label) {FILL4_SCISSOR_FIRST + variant, "rdp.fill4-scissor-" label, fill4_##variant, .flags = ACCU_TEST_QUIET | ACCU_TEST_COLD},
ACCU_TEST_TABLE(accu_fill4_scissor_tests) = {SCISSOR_CASES(SCISSOR_ROW) {0}};
