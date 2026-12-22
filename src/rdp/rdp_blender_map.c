#include "probe_devices.h"
#include "probe_capture.h"
#include "rdram_fixtures.h"

#include <rdk.h>
#include <stdint.h>

enum {
    MAGIC = 0x424d5031, WIDTH = 128, HEIGHT = 104, FRAME = WIDTH * HEIGHT,
    GUARDS = 32, VISITS = 2, PREFIXES = 4, MODES = 32,
    ROWS = 6, SAMPLES = 4, DRAW_WIDTH = 96, DRAW_X = 8, SECOND_X = 16,
    DRAW_Y = 66, SECOND_Y = 80,
    SEED_X = 32, CONDITION_X = 8, SEED_Y = 92, SEED_W = 16, SEED_H = 4, SEED_BAND = 88,
    BLUE = 1, NEW_DEST = 2, IMAGE_READ = 4, SAME_TARGET = 8, FULLSYNC = 16,
    ERR_SETUP = 1, ERR_MID = 2, ERR_FINAL = 4, ERR_PREDECESSOR = 8, ERR_GUARD = 16, ERR_RGB = 32,
    LIMIT = 3000000, MI_DP = 0x20, DPC_BUSY = 0x742,
    GUARD = 0xe6bb, CONDITION_FILL = 0xa9a9,
};
enum { AI_LEN = 1, AI_CONTROL, AI_STATUS, AI_RATE };
enum { START, END, CURRENT, STATUS };

static volatile uint32_t *const dp = (void *)0xa4100000u;
static volatile uint32_t *const ai = (void *)0xa4500000u;
static volatile uint32_t *const vi = (void *)0xa4400000u;
static volatile uint32_t *const mi_mode = (void *)0xa4300000u;
static volatile const uint32_t *const mi = (void *)0xa4300008u;
static const unsigned prefix_rows[PREFIXES] = {0, 2, 16, 64};
static const uint16_t seeds[2] = {0xf801, 0x003f};
static const uint16_t backgrounds[2] = {0x4211, 0xa52b};

/* Preserve the original layout within the next 2 MiB device. */
#define commands (*(uint32_t (*)[512])0x8023ee80u)
#define anchor (*(uint16_t (*)[FRAME + 2 * GUARDS])0x80238600u)
#define scratch (*(uint16_t (*)[FRAME + 2 * GUARDS])0x80231d80u)
#define frame (*(uint16_t (*)[FRAME + 2 * GUARDS])0x8022b500u)

struct trial {
    uint32_t failed, middle, end, mid_current, mid_status, mid_mi, mid_ack,
             final_current, final_status, final_mi, final_ack, guard_errors;
    uint32_t rgb_hash[2], first_change[2], coverage_high_clear[2];
    uint16_t conditioner[2], predecessor[2], first[2], change[2];
    uint16_t pixels[2][ROWS][SAMPLES];
};
_Static_assert(sizeof(struct trial) == 184, "Trial packet layout");

struct rdp_blender_map_report {
    uint32_t magic, version, ready, failed, completed, tv, width, height, from,
             scratch_addr, frame_addr, prefixes[PREFIXES], other_modes, anchor_addr, seed_band;
    struct trial runs[VISITS][PREFIXES][MODES];
};
#define report (*(struct rdp_blender_map_report *)ACCU_SCRATCH(probe_packet))
_Static_assert(sizeof report <= ACCU_probe_packet_BYTES, "Probe packet scratch capacity");
_Static_assert(sizeof report == 47176, "USB packet layout");

static void sync_bus(void)
{
    __asm__ volatile("sync" ::: "memory");
}

static uint32_t read_register(uint32_t address)
{
    return *(volatile const uint32_t *)(uintptr_t)address;
}

static bool quiet(void)
{
    return (read_register(0xa4040010u) & 0xd) == 1 &&
           !(read_register(0xa4600010u) & 3) && !(read_register(0xa4800018u) & 3) &&
           !(dp[STATUS] & DPC_BUSY) && !(ai[AI_STATUS] & 0xc0000000u) && !ai[AI_LEN];
}

static bool drain_empty_ai(void)
{
    if (ai[AI_LEN] || (ai[AI_STATUS] & 0x80000000u))
        return false;
    ai[AI_RATE] = 0x05f0;
    ai[AI_CONTROL] = 1;
    const uint32_t start = TICKS_READ();
    uint32_t idle_since = start;
    bool done = false;
    do {
        const uint32_t status = ai[AI_STATUS], length = ai[AI_LEN], now = TICKS_READ();

        if ((status & 0xc0000000u) || length)
            idle_since = now;
        else if (now - idle_since >= TICKS_FROM_MS(1)) {
            done = true;
            break;
        }
    } while (TICKS_READ() - start < TICKS_FROM_MS(10));
    ai[AI_CONTROL] = 0;
    ai[AI_STATUS] = 0;
    sync_bus();
    return done;
}

static bool stop_video(void)
{
    if ((vi[0] & 3) && vi[9]) {
        const uint32_t start = TICKS_READ();
        while ((vi[4] & 0x3fe) != 2)
            if (TICKS_READ() - start > TICKS_FROM_MS(40))
                return false;
    }
    vi[0] = 0;
    sync_bus();
    return true;
}

static void command(uint32_t **p, uint32_t hi, uint32_t lo)
{
    *(*p)++ = hi;
    *(*p)++ = lo;
}

static void color_image(uint32_t **p, uint32_t address)
{
    command(p, 0xff100000 | (WIDTH - 1), address);
}

static void fill(uint32_t **p, uint16_t value, unsigned x, unsigned y, unsigned width, unsigned height)
{
    const unsigned right = (x + width - 1) * 4;
    const unsigned bottom = (y + height - 1) * 4;
    command(p, 0xf7000000, (uint32_t)value << 16 | value);
    command(p, 0xf6000000 | (right << 12) | bottom, (x * 4 << 12) | (y * 4));
    command(p, 0xe7000000, 0);
}

static void rectangle(uint32_t **p, unsigned x, unsigned y, unsigned width, unsigned height)
{
    const unsigned bottom = (y + height) * 4;
    const uint32_t words[24] = {
        [0] = 0x0c800000 | bottom,
        [1] = bottom << 16 | y * 4,
        [2] = x << 16, [4] = x << 16, [6] = (x + width) << 16,
        [8] = 0x000000df, [9] = 0x00000080,
    };

    memcpy(*p, words, sizeof words);
    *p += sizeof words / sizeof words[0];
}

static void shade_mode(uint32_t **p, bool image_read)
{
    const uint64_t combiner = RDPQ_COMBINER_SHADE;
    command(p, 0xfc000000 | ((combiner >> 32) & 0xffffff), (uint32_t)combiner);
    command(p, 0xef882cff, report.other_modes | (image_read ? 0x40 : 0));
}

static void build(struct trial *r, unsigned prefix, unsigned mode)
{
    const uint16_t seed = seeds[!!(mode & BLUE)], background = backgrounds[!!(mode & NEW_DEST)];
    const uint32_t seed_target = mode & SAME_TARGET ? report.frame_addr : report.scratch_addr;
    uint32_t *p = commands;
    command(&p, 0xe7000000, 0);
    command(&p, 0xef300000, 0);
    command(&p, 0xed000000, (WIDTH * 4 << 12) | HEIGHT * 4);
    color_image(&p, report.frame_addr);
    fill(&p, background, 0, 0, WIDTH, HEIGHT);
    color_image(&p, report.scratch_addr);
    fill(&p, seed, 0, 0, WIDTH, HEIGHT);
    color_image(&p, report.anchor_addr);
    fill(&p, CONDITION_FILL, 0, 0, WIDTH, HEIGHT);
    color_image(&p, seed_target);
    fill(&p, seed, 0, SEED_BAND, WIDTH, HEIGHT - SEED_BAND);

    /* A known read from a third image establishes the same history
     * before the predecessor in every arm. */
    color_image(&p, report.anchor_addr);
    shade_mode(&p, true);
    rectangle(&p, CONDITION_X, SEED_Y, SEED_W, SEED_H);
    command(&p, 0xe7000000, 0);
    color_image(&p, seed_target);
    shade_mode(&p, mode & IMAGE_READ);
    rectangle(&p, SEED_X, SEED_Y, SEED_W, SEED_H);
    command(&p, 0xe7000000, 0);
    command(&p, mode & FULLSYNC ? 0xe9000000 : 0, 0);
    r->middle = PhysicalAddr(p);

    color_image(&p, report.frame_addr);
    shade_mode(&p, false);
    rectangle(&p, DRAW_X, DRAW_Y - prefix, DRAW_WIDTH, ROWS + prefix);
    rectangle(&p, SECOND_X, SECOND_Y, DRAW_WIDTH, ROWS);
    command(&p, 0xe9000000, 0);
    r->end = PhysicalAddr(p);
    data_cache_hit_writeback(commands, (p - commands) * sizeof *p);
    sync_bus();
}

static void ack_dp(void)
{
    *mi_mode = 0x800;
    sync_bus();
}

static bool await_end(uint32_t end, bool interrupt)
{
    const uint32_t start = TICKS_READ();
    do {
        if (dp[CURRENT] == end && (!interrupt || (*mi & MI_DP)))
            return true;
    } while (TICKS_READ() - start < LIMIT);
    return false;
}

static bool inside(unsigned x, unsigned y, unsigned x0, unsigned y0, unsigned width, unsigned height)
{
    return x >= x0 && x < x0 + width && y >= y0 && y < y0 + height;
}

static void witnesses(struct trial *r, unsigned prefix, unsigned mode)
{
    const volatile uint16_t *const output = UncachedAddr(frame + GUARDS);
    const volatile uint16_t *const primer = UncachedAddr(scratch + GUARDS);
    const volatile uint16_t *const conditioner = UncachedAddr(anchor + GUARDS);
    const volatile uint16_t *const source = mode & SAME_TARGET ? output : primer;
    const uint16_t seed = seeds[!!(mode & BLUE)], background = backgrounds[!!(mode & NEW_DEST)];
    const unsigned predecessor_row = (SEED_Y + 1) * WIDTH;
    for (unsigned i = 0; i < 2; ++i) {
        r->conditioner[i] = conditioner[predecessor_row + CONDITION_X + 4 + i];
        r->predecessor[i] = source[predecessor_row + SEED_X + 4 + i];
        r->first[i] = output[(DRAW_Y - prefix) * WIDTH + DRAW_X + i];
    }

    if ((r->conditioner[0] & 0xfffe) == (CONDITION_FILL & 0xfffe) ||
        (r->predecessor[0] & 0xfffe) == (seed & 0xfffe))
        r->failed |= ERR_PREDECESSOR;

    for (unsigned draw = 0; draw < 2; ++draw) {
        const unsigned x = draw ? SECOND_X : DRAW_X, y = draw ? SECOND_Y : DRAW_Y;
        const unsigned start_y = draw ? y : y - prefix;
        uint32_t hash = 2166136261u;
        r->first_change[draw] = UINT32_MAX;
        for (unsigned row = start_y; row < y + ROWS; ++row) {
            for (unsigned col = 0; col < DRAW_WIDTH; ++col) {
                const uint16_t pixel = output[row * WIDTH + x + col];
                const uint16_t rgb = pixel & 0xfffe;
                hash = (hash ^ rgb) * 16777619u;
                r->coverage_high_clear[draw] += !(pixel & 1);
                if (r->first_change[draw] == UINT32_MAX && rgb != (r->first[col & 1] & 0xfffe)) {
                    r->first_change[draw] = (row - start_y) * DRAW_WIDTH + col;
                    r->change[draw] = pixel;
                }
            }
            if (row >= y) {
                uint16_t *const edges = r->pixels[draw][row - y];
                edges[0] = output[row * WIDTH + x];
                edges[1] = output[row * WIDTH + x + 1];
                edges[2] = output[row * WIDTH + x + DRAW_WIDTH - 2];
                edges[3] = output[row * WIDTH + x + DRAW_WIDTH - 1];
            }
        }
        r->rgb_hash[draw] = hash;
    }

    for (unsigned y = 0; y < HEIGHT; ++y) {
        for (unsigned x = 0; x < WIDTH; ++x) {
            const bool seed_region = inside(x, y, SEED_X, SEED_Y, SEED_W, SEED_H);
            const bool condition_region = inside(x, y, CONDITION_X, SEED_Y, SEED_W, SEED_H);
            if (!condition_region)
                r->guard_errors += conditioner[y * WIDTH + x] != CONDITION_FILL;
            if (!seed_region || (mode & SAME_TARGET))
                r->guard_errors += primer[y * WIDTH + x] != seed;
            const uint16_t old = (mode & SAME_TARGET) && y >= SEED_BAND ? seed : background;
            if ((!seed_region || !(mode & SAME_TARGET)) &&
                !inside(x, y, DRAW_X, DRAW_Y - prefix, DRAW_WIDTH, ROWS + prefix) &&
                !inside(x, y, SECOND_X, SECOND_Y, DRAW_WIDTH, ROWS))
                r->guard_errors += output[y * WIDTH + x] != old;
        }
    }

    const volatile uint16_t *const starts[] = {UncachedAddr(frame), UncachedAddr(scratch), UncachedAddr(anchor)};
    for (unsigned target = 0; target < sizeof starts / sizeof starts[0]; ++target)
        for (unsigned i = 0; i < GUARDS; ++i) {
            r->guard_errors += starts[target][i] != GUARD;
            r->guard_errors += starts[target][GUARDS + FRAME + i] != GUARD;
        }
    if (r->guard_errors)
        r->failed |= ERR_GUARD;
}

static bool color_matches(const struct trial *r, unsigned mode)
{
    const bool read = mode & IMAGE_READ, blue = mode & BLUE;
    const uint16_t first = read ? (blue ? 0x035e : 0x7b40) : 0x5414;
    const uint16_t later = read ? (blue ? 0x050e : 0x3d00) : 0x2d4a;
    for (unsigned i = 0; i < 2; ++i)
        if ((r->first[i] & 0xfffe) != first || (r->conditioner[i] & 0xfffe) != 0x5414 ||
            (read && (r->predecessor[i] & 0xfffe) != first))
            return false;

    for (unsigned draw = 0; draw < 2; ++draw) {
        const bool change = r->first_change[draw] != UINT32_MAX;
        if (!r->rgb_hash[draw] || r->coverage_high_clear[draw] ||
            (change && (r->first_change[draw] != 4 || (r->change[draw] & 0xfffe) != later)))
            return false;
        for (unsigned row = 0; row < ROWS; ++row)
            for (unsigned i = 0; i < SAMPLES; ++i)
                if ((r->pixels[draw][row][i] & 0xfffe) != (change && i >= 2 ? later : first))
                    return false;
    }
    return true;
}

/* Locate where the red component changes rather than just counting matching
 * colors. A shifted boundary can leave both endpoint colors correct. */
static bool red_transition_observed(unsigned prefix, unsigned draw)
{
    for (unsigned visit = 0; visit < VISITS; ++visit)
        if (report.runs[visit][prefix][IMAGE_READ].first_change[draw] != UINT32_MAX)
            return true;
    return false;
}

static bool run_trial(struct trial *r, unsigned prefix, unsigned mode)
{
    const bool middle_irq = mode & FULLSYNC;
    build(r, prefix, mode);
    dp[START] = report.from;
    sync_bus();
    dp[END] = r->middle;
    sync_bus();
    if (!await_end(r->middle, middle_irq)) {
        r->failed |= ERR_MID;
        return false;
    }
    r->mid_current = dp[CURRENT];
    r->mid_status = dp[STATUS];
    r->mid_mi = *mi;

    if (middle_irq)
        ack_dp();
    r->mid_ack = *mi;
    if (!!(r->mid_mi & MI_DP) != middle_irq || (r->mid_status & 2) || (r->mid_ack & MI_DP))
        r->failed |= ERR_MID;

    dp[END] = r->end;
    sync_bus();
    const bool completed = await_end(r->end, true);
    r->final_current = dp[CURRENT];
    r->final_status = dp[STATUS];
    r->final_mi = *mi;
    if (r->final_mi & MI_DP)
        ack_dp();
    r->final_ack = *mi;

    if (!completed || r->final_current != r->end || (r->final_status & DPC_BUSY) ||
        !(r->final_mi & MI_DP) || (r->final_ack & MI_DP)) {
        r->failed |= ERR_FINAL;
        return false;
    }
    witnesses(r, prefix, mode);
    return true;
}

static void test(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_rdp_video(result))
        return;
    accu_probe_clear_buffers(frame, 0x23ee80 + sizeof commands - 0x22b500);

    memset(&report, 0, sizeof report);
    report.magic = MAGIC;
    report.version = 1;
    report.tv = get_tv_type();
    report.width = WIDTH;
    report.height = HEIGHT;
    report.from = PhysicalAddr(commands);
    report.scratch_addr = PhysicalAddr(scratch + GUARDS);
    report.anchor_addr = PhysicalAddr(anchor + GUARDS);
    report.seed_band = SEED_BAND;
    report.frame_addr = PhysicalAddr(frame + GUARDS);
    report.other_modes = 0x00504588;

    memcpy(report.prefixes, prefix_rows, sizeof prefix_rows);

    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    const uint32_t saved_vi = vi[0];
    if (!drain_empty_ai() || !quiet() || !stop_video()) {
        report.failed = ERR_SETUP;
    } else {
        for (unsigned i = 0; i < GUARDS; ++i) {
            const unsigned end = GUARDS + FRAME + i;
            frame[i] = scratch[i] = anchor[i] = frame[end] = scratch[end] = anchor[end] = GUARD;
        }

        data_cache_hit_writeback_invalidate(anchor, sizeof anchor);
        data_cache_hit_writeback_invalidate(frame, sizeof frame);
        data_cache_hit_writeback_invalidate(scratch, sizeof scratch);
        dp[STATUS] = 0x15;
        sync_bus();
        ack_dp();
        bool completed = true;
        for (unsigned visit = 0; visit < VISITS && completed; ++visit)
            for (unsigned i = 0; i < PREFIXES && completed; ++i)
                for (unsigned j = 0; j < MODES && completed; ++j) {
                    const unsigned prefix = visit ? PREFIXES - 1 - i : i;
                    const unsigned mode = j ^ ((visit ^ (i & 1)) ? MODES - 1 : 0);
                    struct trial *const r = &report.runs[visit][prefix][mode];
                    completed = run_trial(r, prefix_rows[prefix], mode);
                    report.failed |= r->failed;
                    report.completed += completed;
                }

        if (!quiet())
            report.failed |= ERR_SETUP;
        vi[0] = saved_vi;
        sync_bus();
    }
    if (!report.failed) {
        for (unsigned visit = 0; visit < VISITS; ++visit)
            for (unsigned prefix = 0; prefix < PREFIXES; ++prefix)
                for (unsigned mode = 0; mode < MODES; ++mode)
                    if (!color_matches(&report.runs[visit][prefix][mode], mode))
                        report.failed |= ERR_RGB;
        /* A red control can miss the transition on one draw in one visit.
           Each draw must exhibit it across the reciprocal visits. */
        for (unsigned prefix = 0; prefix < PREFIXES; ++prefix)
            for (unsigned draw = 0; draw < 2; ++draw)
                if (!red_transition_observed(prefix, draw))
                    report.failed |= ERR_RGB;
    }
    data_cache_hit_writeback(&report, sizeof report);
    report.ready = 1;
    data_cache_hit_writeback(&report, 16);
    accu_probe_capture(ACCU_RDP_BLENDER_MAP, &report, sizeof report);

    accu_exact(result, report.failed, 0);
}

ACCU_TEST_TABLE(accu_rdp_blender_map_tests) = {
    ACCU_ON_DEMAND(ACCU_RDP_BLENDER_MAP, "rdp.blender-map", test, .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI),
    {0},
};
