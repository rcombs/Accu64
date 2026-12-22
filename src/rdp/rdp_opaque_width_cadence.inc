#include "probe_devices.h"
#include "probe_capture.h"
#include "probe_timing.h"
#include "rdram_fixtures.h"

#include <rdk.h>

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

enum {
    BAD_SETUP = 1, BAD_DRAIN = 2, BAD_SCHEDULE = 4, BAD_IMAGE = 8, BAD_TIMING = 16,
    OFFER_WORD = 4, CUT_WORD = OFFER_WORD + 2 * GROUPS, TERMINAL_WORD = CUT_WORD + 5 * CUTS,
    GROUP_BYTES = 8 + DRAWS * 44 * 4,
};

static unsigned trial_arm(unsigned i)
{
#ifdef OPAQUE_WORD_ALIGNMENT
    const unsigned slot = i % ALIGNMENT_ARMS;
    return i / ALIGNMENT_ARMS & 1 ? ALIGNMENT_ARMS - 1 - slot : slot;
#else
    return i < CASES ? i : TRIALS - 1 - i;
#endif
}

/* Width changes the number of pixels in a span. Keep the per-trial cost so steps
 * at a width boundary remain visible. */
static unsigned score_trial(const volatile uint32_t *row, unsigned arm)
{
    static const uint32_t clear = 0x22232223, paint = 0x07c107c1, far = 0xfffcfffc;
#ifdef OPAQUE_WORD_ALIGNMENT
    const unsigned gap = 2 * FAST_GAP;
    const uint32_t color_hash = arm < 2 ? 0x0a7169c5 : 0x642115c5;
    const uint32_t depth_hash = 0x19349dc5, inside = paint, z = far, clear_z = far;
#else
    static const uint32_t color[] = {0x0a7169c5, 0x0991adc5, 0x01c6a5c5};
    static const uint32_t depth[] = {0xf4267bc5, 0xac7febc5, 0xfa44f9c5};

    const unsigned geometry = (arm % CASES_PER_CADENCE) / 8;
    const unsigned gap = arm < CASES_PER_CADENCE ? FAST_GAP : 2 * FAST_GAP;
    const bool near = arm & 4, update = !(arm & 2), rejected = near && update;
    const uint32_t color_hash = rejected ? 0xc786f5c5 : color[geometry];
    const uint32_t depth_hash = near ? 0x9b7ffdc5 : update ? depth[geometry] : 0x19349dc5;
    const uint32_t clear_z = near ? 0 : far, z = update && !near ? 0x14801480 : clear_z;
    const uint32_t inside = rejected ? clear : paint;
#endif
    const uint32_t primed = COMMANDS + 22 * 8;

    unsigned failed = 0;
    if (row[0] != arm || row[1] != primed || row[2] != primed || row[3] & MI_DP)
        failed |= BAD_SETUP;
    for (unsigned i = 0; i < GROUPS; ++i) {
        const volatile uint32_t *const offer = row + OFFER_WORD + 2 * i;
        if (offer[0] < i * gap || offer[1] < offer[0] || offer[1] > i * gap + 192)
            failed |= BAD_SCHEDULE;
    }
    for (unsigned i = 0; i < CUTS; ++i) {
        const unsigned group = 3 * i, deadline = group * gap + CUT_DELAY;

        const uint32_t end = primed + (group + 1) * GROUP_BYTES;
        const volatile uint32_t *const cut = row + CUT_WORD + 5 * i;
        if (cut[0] < deadline || cut[1] < cut[0] || cut[1] > deadline + 192 ||
            cut[3] != end || cut[2] < primed || cut[2] > end || (cut[2] & 7) || (cut[4] & MI_DP))
            failed |= BAD_SCHEDULE;
    }
    const uint32_t last_offer = row[CUT_WORD - 1], end = primed + GROUPS * GROUP_BYTES + 8;
    const volatile uint32_t *const terminal = row + TERMINAL_WORD;
    if (terminal[4] != end || terminal[5] != end || terminal[6] != 0x80 ||
        !(terminal[7] & MI_DP) || (terminal[8] & 15) != 1 ||
        terminal[0] < last_offer || terminal[1] < terminal[0] || terminal[1] > terminal[3] ||
        terminal[2] < last_offer || terminal[3] < terminal[2] || terminal[3] >= LIMIT)
        failed |= BAD_DRAIN;

    if (terminal[9] != color_hash || terminal[10] != depth_hash || terminal[11] != inside ||
        terminal[12] != z || terminal[13] != clear || terminal[14] != clear || terminal[15] != clear_z)
        failed |= BAD_IMAGE;
#ifdef OPAQUE_WORD_ALIGNMENT
    if ((terminal[16] & (gap - 1)) || terminal[17])
        failed |= BAD_SETUP;
    if (terminal[19] != 384 || terminal[20] != 384 || terminal[21] != clear || terminal[22] != clear)
        failed |= BAD_IMAGE;
#endif
    return failed;
}

static struct signed_window elapsed(const volatile uint32_t *row, unsigned edge)
{
    return (struct signed_window){(int32_t)(row[TERMINAL_WORD + edge] - row[CUT_WORD - 1]),
                                  (int32_t)(row[TERMINAL_WORD + edge + 1] - row[CUT_WORD - 2])};
}

static struct signed_window difference(struct signed_window a, struct signed_window b)
{
    return (struct signed_window){a.lo - b.hi, a.hi - b.lo};
}

__attribute__((cold, noinline)) static unsigned score_trials(const volatile uint32_t *rows)
{
    unsigned failed = 0;
    for (unsigned i = 0; i < TRIALS; ++i)
        failed |= score_trial(rows + i * ROW_WORDS, trial_arm(i));
    if (failed)
        return failed;
#ifdef OPAQUE_WORD_ALIGNMENT
    for (unsigned visit = 0; visit < ALIGNMENT_VISITS; ++visit) {
        const volatile uint32_t *const base = rows + visit * ALIGNMENT_ARMS * ROW_WORDS;

        for (unsigned read = 0; read < 2; ++read)
            for (unsigned edge = 0; edge < 4; edge += 2) {
                const unsigned left = visit & 1 ? 3 - read : read;
                const unsigned right = left ^ 2;
                if (!accu_timing_at_least(
                        difference(elapsed(base + right * ROW_WORDS, edge), elapsed(base + left * ROW_WORDS, edge)).lo,
                        (0) + 1))
                    failed |= BAD_TIMING;
            }
    }
#else
    for (unsigned visit = 0; visit < 2; ++visit) {
        const volatile uint32_t *const base = rows + (visit ? TRIALS - 1 : 0) * ROW_WORDS;

        const int stride = visit ? -ROW_WORDS : ROW_WORDS;
        for (unsigned cadence = 0; cadence < 2; ++cadence) {
            const volatile uint32_t *const cuts = base + (int)(cadence * CASES_PER_CADENCE) * stride + CUT_WORD;
            uint32_t previous = 0;
            for (unsigned i = 0; i < CUTS; ++i) {
                const uint32_t unread = cuts[5 * i + 3] - cuts[5 * i + 2];
                if ((cadence || !i ? !accu_timing_in_range(unread, 312, 312)
                                   : !accu_timing_at_least(unread, (previous) + 1)))
                    failed |= BAD_TIMING;
                previous = unread;
            }
        }

        struct signed_window without_z[2];
        for (unsigned wide = 0; wide < 2; ++wide) {
            const volatile uint32_t *const slow =
                base + (int)(CASES_PER_CADENCE + 16 * wide) * stride;
            const struct signed_window with_z = difference(elapsed(slow, 2), elapsed(slow + stride, 2));
            without_z[wide] = difference(elapsed(slow + 2 * stride, 2), elapsed(slow + 3 * stride, 2));
            const struct signed_window interaction = difference(with_z, without_z[wide]);
            if ((wide ? !accu_timing_at_most(interaction.hi, (0) - 1) : !accu_timing_at_least(interaction.lo, (0) + 1)))
                failed |= BAD_TIMING;
        }

        if (!accu_timing_at_least(difference(without_z[1], without_z[0]).lo, (0) + 1))
            failed |= BAD_TIMING;
    }
#endif
    return failed;
}

static void test(struct accu_result *result)
{
    accu_timing_relative();
    if (!accu_probe_claim_rdp_sp_video(result))
        return;
    if (!accu_probe_quiet_video()) {
        accu_exact(result, BAD_SETUP, 0);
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
        complete = trial(out + 4 + i * ROW_WORDS, trial_arm(i));
        out[2] = i + 1;
        if (!complete)
            break;
    }
    barrier();

    const unsigned failed = complete ? score_trials(out + 4) : BAD_DRAIN;
    out[0] = MAGIC;
    barrier();
    /* Keep cart activity downstream of the last timed arm. Native runners
     * also read the completed packet directly from uncached RDRAM. */
    accu_probe_capture(PROBE_ID, (const void *)CachedAddr(out), bytes);
    accu_exact_scored(result, failed, BAD_TIMING);
}
