#include "probe_devices.h"
#include "probe_capture.h"
#include "rdram_fixtures.h"

#include <libdragon.h>

#ifdef OPAQUE_WORD_ALIGNMENT
enum { EXTRA_WORDS = 7, ALIGNMENT_ARMS = 4, ALIGNMENT_VISITS = 8 };
#else
enum { EXTRA_WORDS = 0 };
#endif

enum {
    /* A shared base-RAM arena keeps all four buffers on the same RDRAM
     * device with their original spacing and page offsets. */
    RESULT = 0x1a0000, COMMANDS = 0x200000, TEXTURE = 0x230000,
    COLOR = 0x240000, DEPTH = 0x260000,
    STRIDE = 256, HEIGHT = 112, X = 8, Y_A = 16, Y_B = 80,
    GEOMETRIES = 3, CASES_PER_CADENCE = GEOMETRIES * 8,
    CASES = 2 * CASES_PER_CADENCE,
#ifdef OPAQUE_WORD_ALIGNMENT
    TRIALS = ALIGNMENT_ARMS * ALIGNMENT_VISITS,
    MAGIC = 0x4f574132,
#else
    TRIALS = 2 * CASES,
    MAGIC = 0x4f574331,
#endif
    GROUPS = 12, DRAWS = 4, CUTS = 4, FAST_GAP = 8192, CUT_DELAY = 512,
    ROW_WORDS = 4 + 2 * GROUPS + 5 * CUTS + 16 + EXTRA_WORDS,
    PRIME_COUNT = 65536, LIMIT = 2000000,
    MI_DP = 0x20, CLEAR_DP = 0x800,
};

static volatile uint32_t *const dpc = (void *)0xa4100000u;
static volatile uint32_t *const mi = (void *)0xa4300000u;
static volatile uint32_t *const sp = (void *)0xa4040010u;
static volatile uint32_t *const vi = (void *)0xa4400000u;

static volatile uint32_t *ram(uint32_t address)
{
    return (void *)(0xa0000000u | address);
}

static uint32_t count(void)
{
    uint32_t ticks;
    __asm__ volatile("mfc0 %0,$9" : "=r"(ticks));
    return ticks;
}

static void barrier(void)
{
    __asm__ volatile("sync" ::: "memory");
}

static void wait_until(uint32_t then)
{
    while ((int32_t)(count() - then) < 0)
        ;
}

static void command(volatile uint32_t **p, uint32_t hi, uint32_t lo)
{
    *(*p)++ = hi;
    *(*p)++ = lo;
}

static uint32_t cursor_address(volatile uint32_t *p)
{
    return (uintptr_t)p & 0x00ffffffu;
}

static uint32_t build(uint32_t ends[GROUPS], unsigned width, unsigned height,
                      unsigned remove, bool near, unsigned x)
{
    volatile uint32_t *p = ram(COMMANDS);
    const uint64_t combiner = RDPQ_COMBINER_TEX_SHADE;
    uint32_t clear = ((STRIDE - 1) * 4 << 12) | ((HEIGHT - 1) * 4);
    /* Clear both surfaces and load the same constant texture in every arm.
     * Switching near/far changes one FillColor word. A common PipeSync
     * separates this setup from the measured stream without raising MI.DP. */
    command(&p, 0xe7000000, 0);
    command(&p, 0xed000000, (STRIDE * 4 << 12) | (HEIGHT * 4));
    command(&p, 0xef300000, 0);
    command(&p, 0xfe000000, DEPTH);
    command(&p, 0xff100000 | (STRIDE - 1), DEPTH);
    command(&p, 0xf7000000, near ? 0 : 0xfffcfffc);
    command(&p, 0xf6000000 | clear, 0);
    command(&p, 0xe7000000, 0);
    command(&p, 0xff100000 | (STRIDE - 1), COLOR);
    command(&p, 0xf7000000, 0x22232223);
    command(&p, 0xf6000000 | clear, 0);
    command(&p, 0xe7000000, 0);
    command(&p, 0xfd100007, TEXTURE);
    command(&p, 0xf5100000, 0x07000000);
    command(&p, 0xe6000000, 0);
    command(&p, 0xf3000000, 0x07007000);
    command(&p, 0xe7000000, 0);
    command(&p, 0xf5100400, 0x00080200);
    command(&p, 0xf2000000, 0x0001c000);
    command(&p, 0xfc000000 | ((combiner >> 32) & 0xffffff), (uint32_t)combiner);
    command(&p, 0xef882c3f, 0x00552078u & ~remove);
    command(&p, 0xe7000000, 0);
    const uint32_t primed = cursor_address(p);

    for (unsigned group = 0; group < GROUPS; ++group) {
        command(&p, 0xe7000000, 0);
        for (unsigned i = 0; i < DRAWS; ++i) {
            const unsigned y = group % 2 ? Y_B : Y_A;
            const unsigned step = (group / 2) * DRAWS + i;
            const unsigned bottom = (y + height) * 4;
            /* 0F with constant left/right edges and Ymid=Ybottom gives a
             * rectangular run of width samples on every populated row.
             * Descending Z passes every draw after the far clear and rejects
             * every draw after the near clear, with the same instruction bytes. */
            const uint32_t triangle[44] = {
                [0] = 0x0f800000 | bottom,
                [1] = (bottom << 16) | (y * 4),
                [2] = x << 16,
                [4] = x << 16,
                [6] = (x + width) << 16,
                [8] = 0x00ff00ff, [9] = 0x00ff00ff,
                [25] = 0x40000000,
                [40] = (0x20000u - step * 0x800u) << 13,
            };
            for (unsigned word = 0; word < 44; ++word)
                *p++ = triangle[word];
        }
        if (group + 1 == GROUPS)
            command(&p, 0xe9000000, 0);
        ends[group] = cursor_address(p);
    }
    return primed;
}

static uint32_t read_pixels(uint32_t addr, unsigned x, unsigned y)
{
    return *ram(addr + (y * STRIDE + x) * sizeof(uint16_t));
}

static uint32_t image_hash(uint32_t address)
{
    const volatile uint32_t *p = ram(address);
    uint32_t h = 2166136261u;
    for (unsigned i = 0; i < STRIDE * HEIGHT / 2; ++i)
        h = (h ^ p[i]) * 16777619u;
    return h;
}

#ifdef OPAQUE_WORD_ALIGNMENT
static unsigned covered_pixels(unsigned y, unsigned height)
{
    unsigned pixels = 0;
    for (unsigned row = y; row < y + height; ++row) {
        for (unsigned x = 0; x < STRIDE; x += 2) {
            const uint32_t pair = read_pixels(COLOR, x, row);
            pixels += (pair >> 16 == 0x07c1) + ((pair & 0xffff) == 0x07c1);
        }
    }
    return pixels;
}
#endif

static bool trial(volatile uint32_t *row, unsigned arm)
{
#ifdef OPAQUE_WORD_ALIGNMENT
    const unsigned x = X + 2 * (arm >> 1);
    const unsigned width = 24, height = 16, gap = 2 * FAST_GAP;
    const bool near = false;
    const unsigned remove = 0x30 | ((arm & 1) ? 0 : 0x40);
#else
    const unsigned x = X;
    const unsigned short_width = 24, wide_width = 48;
    const unsigned geometry = (arm % CASES_PER_CADENCE) / 8;
    const unsigned width = geometry ? wide_width : short_width;
    const unsigned height = geometry == 1 ? 8 : 16;
    /* Leave more drain time as an independent service-saturation control.
     * Apart from the cadence, every command and sample phase is identical. */
    const unsigned gap = arm < CASES_PER_CADENCE ? FAST_GAP : 2 * FAST_GAP;
    const bool near = arm & 4;
    const unsigned masks[] = {0, 0x40, 0x30, 0x70};
    const unsigned remove = masks[arm & 3];
#endif
    uint32_t ends[GROUPS];
    const uint32_t primed = build(ends, width, height, remove, near, x);

    mi[0] = CLEAR_DP;
    *row++ = arm;
    *row++ = primed;
    dpc[0] = COMMANDS;
    dpc[1] = primed;
    barrier();
    wait_until(count() + PRIME_COUNT);
    *row++ = dpc[2];
    *row++ = mi[2];

    /* Coherent CPU-timed apertures. Cursor reads occur on a fixed schedule
     * independent of the value returned. The renderer therefore cannot
     * push back a later END by taking a different observation branch. */
    volatile uint32_t *cuts = row + 2 * GROUPS;
#ifdef OPAQUE_WORD_ALIGNMENT
    const uint32_t video_control = vi[0], beam = vi[4];
    const uint32_t origin = (count() + FAST_GAP + gap - 1) & ~(gap - 1);
#else
    const uint32_t origin = count() + FAST_GAP;
#endif
    for (unsigned group = 0; group < GROUPS; ++group) {
        const uint32_t offer = origin + group * gap;
        wait_until(offer);
        const uint32_t before = count() - origin;
        dpc[1] = ends[group];
        barrier();
        const uint32_t after = count() - origin;
        *row++ = before;
        *row++ = after;
        if (group % 3 == 0) {
            wait_until(offer + CUT_DELAY);
            const uint32_t lo = count() - origin;
            const uint32_t cursor = dpc[2], end = dpc[1], raw = mi[2];
            const uint32_t hi = count() - origin;
            *cuts++ = lo;
            *cuts++ = hi;
            *cuts++ = cursor;
            *cuts++ = end;
            *cuts++ = raw;
        }
    }

    const uint32_t terminal = ends[GROUPS - 1];
    uint32_t c_lo = 0, c_hi = 0, dp_lo, dp_hi, raw;
    do {
        if (!c_hi) {
            c_lo = count() - origin;
            if (dpc[2] == terminal)
                c_hi = count() - origin;
        }
        dp_lo = count() - origin;
        raw = mi[2];
        dp_hi = count() - origin;
    } while ((!c_hi || !(raw & MI_DP)) && dp_hi < LIMIT);
    const uint32_t valid = c_hi && (raw & MI_DP);
    const uint32_t observation[16] = {
        c_lo, c_hi, dp_lo, dp_hi, dpc[2], dpc[1], dpc[3], raw, *sp,
        image_hash(COLOR), image_hash(DEPTH),
        read_pixels(COLOR, x + width - 2, Y_A + height - 1),
        read_pixels(DEPTH, x + width - 2, Y_B + height - 1),
        read_pixels(COLOR, x + width, Y_A + height - 1),
        read_pixels(COLOR, x, Y_B + height),
        read_pixels(DEPTH, x, Y_B + height),
    };
    for (unsigned i = 0; i < sizeof(observation) / sizeof(*observation); ++i)
        *cuts++ = observation[i];
#ifdef OPAQUE_WORD_ALIGNMENT
    *cuts++ = origin;
    *cuts++ = video_control;
    *cuts++ = beam;
    *cuts++ = covered_pixels(Y_A, height);
    *cuts++ = covered_pixels(Y_B, height);
    *cuts++ = read_pixels(COLOR, x - 2, Y_A + height - 1);
    *cuts++ = read_pixels(COLOR, x - 2, Y_B);
#endif
    return valid;
}

_Static_assert(RESULT == (ACCU_SCRATCH_BASE & 0x1fffffffu), "Opaque scratch base");
_Static_assert(DEPTH + STRIDE * HEIGHT * 2 <= RESULT + ACCU_SCRATCH_BYTES, "Opaque scratch limit");

static void test(struct accu_result *result)
{
    if (!accu_probe_claim_rdp_sp_video(result))
        return;
    if (!accu_probe_quiet_video()) {
        accu_exact(result, 1, 0);
        return;
    }
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    volatile uint32_t *out = ram(RESULT);
    const size_t bytes = (4 + TRIALS * ROW_WORDS) * sizeof(*out);
    data_cache_hit_writeback_invalidate((void *)CachedAddr(out), bytes);
    out[0] = 0;
    out[1] = 1;
    out[2] = 0;
    out[3] = ROW_WORDS;
    *sp = 0xae;
    vi[0] = 0;
    vi[9] = 0;
    dpc[3] = 0x15;
    for (unsigned i = 0; i < 4; ++i)
        ram(TEXTURE)[i] = 0x07c107c1;
    bool complete = false;
    for (unsigned i = 0; i < TRIALS; ++i) {
#ifdef OPAQUE_WORD_ALIGNMENT
        const unsigned slot = i % ALIGNMENT_ARMS;
        const unsigned arm = i / ALIGNMENT_ARMS & 1 ? ALIGNMENT_ARMS - 1 - slot : slot;
#else
        const unsigned arm = i < CASES ? i : TRIALS - 1 - i;
#endif
        complete = trial(out + 4 + i * ROW_WORDS, arm);
        out[2] = i + 1;
        if (!complete)
            break;
    }
    barrier();
    out[0] = MAGIC;
    barrier();
    /* Keep cart activity downstream of the last timed arm. Native runners
     * also read the completed packet directly from uncached RDRAM. */
    accu_probe_capture(PROBE_ID, (const void *)CachedAddr(out), bytes);
    accu_exact(result, complete, 1);
}
