#include "screen.h"

#include <font.h>
#include <rdp.h>
#include <rdpq_macros.h>

enum {
    WIDTH = 320, HEIGHT = 176, GUARD_ROWS = 2,
    FRAME_BYTES = WIDTH * (HEIGHT + GUARD_ROWS) * 2,
    FRAME_OFFSET = MEMTEST64_IMAGE_BYTES,
    COMMAND_OFFSET = FRAME_OFFSET + 2 * FRAME_BYTES,
    COMMAND_BYTES = 8192,
    FRAME_TICKS = 1562500,
};
enum { VI_ORIGIN_INDEX = 1, VI_CURRENT = 4, VI_V_WINDOW = 10 };
enum { MI_DP = 0x20, MI_CLEAR_DP = 0x800 };
enum { BACKGROUND = 0x0b1120, PANEL = 0x131e31, GRID = 0x1e3048,
       WHITE = 0xeef6ff, MUTED = 0x9fb5ce, RED = 0xff7279 };

_Static_assert(COMMAND_OFFSET + COMMAND_BYTES + 4096 <= MEMTEST64_WORK_BYTES,
               "Memtest64 workspace must fit both surfaces, commands and stack");

static volatile uint32_t *const vi = (void *)0xa4400000;
static volatile uint32_t *const mi = (void *)0xa4300000;

static const char *const patterns[PATTERN_COUNT] = {
    "Address", "Solid bits", "Checkerboard", "Walking bit",
};
static const uint32_t palette[PATTERN_COUNT] = {0x54dcfa, 0x68efbe, 0xffbb66, 0xb1a0ff};
static const char *const operations[] = {"Write", "Check + flip", "Reverse flip", "Verify"};

static uint16_t rgba16(uint32_t color)
{
    return ((color >> 8) & 0xf800) | ((color >> 5) & 0x07c0) | ((color >> 2) & 0x003e) | 1;
}

static volatile uint16_t *pixels(uint32_t physical)
{
    return (void *)(0xa0000000u | physical);
}

static void text(volatile uint16_t *fb, unsigned x, unsigned y,
                 uint32_t color, const char *str, unsigned scale)
{
    uint16_t ink = rgba16(color);
    for (; *str; ++str, x += 8 * scale) {
        const unsigned char *glyph = __font_data + (unsigned char)*str * 8;
        for (unsigned row = 0; row < 8; ++row) {
            for (unsigned bit = 0; bit < 8; ++bit) {
                if (!(glyph[row] & (128u >> bit)))
                    continue;
                for (unsigned dy = 0; dy < scale; ++dy)
                    for (unsigned dx = 0; dx < scale; ++dx)
                        fb[(y + row * scale + dy) * WIDTH + x + bit * scale + dx] = ink;
            }
        }
    }
}

static void number(volatile uint16_t *fb, unsigned x, unsigned y, uint32_t color,
                   uint32_t value, unsigned scale)
{
    char digits[11];
    char *p = &digits[10];
    *p = 0;
    do {
        *--p = '0' + value % 10;
        value /= 10;
    } while (value);
    if (&digits[10] - p > 6)
        scale = 1;
    text(fb, x, y, color, p, scale);
}

static void hex(volatile uint16_t *fb, unsigned x, unsigned y, uint64_t value, unsigned width)
{
    char digits[17];
    digits[width] = 0;
    while (width) {
        digits[--width] = "0123456789ABCDEF"[value & 15];
        value >>= 4;
    }
    text(fb, x, y, WHITE, digits, 1);
}

static void cpu_clear(uint32_t target)
{
    volatile uint64_t *fb = (volatile uint64_t *)pixels(target);
    uint64_t fill = rgba16(BACKGROUND) * UINT64_C(0x0001000100010001);
    for (unsigned i = 0; i < FRAME_BYTES / sizeof *fb; ++i)
        fb[i] = fill;
}

static void command(volatile uint32_t **p, uint32_t hi, uint32_t lo)
{
    (*p)[0] = hi;
    (*p)[1] = lo;
    *p += 2;
}

static void fill_color(volatile uint32_t **p, uint32_t rgb)
{
    command(p, 0xe7000000, 0); /* PipeSync before changing fill color. */
    command(p, 0xf7000000, rgba16(rgb) * 0x10001u);
}

static void fill_rect(volatile uint32_t **p, unsigned x0, unsigned y0, unsigned x1, unsigned y1)
{
    command(p, 0xf6000000 | ((x1 - 1) << 14) | ((y1 - 1) << 2), (x0 << 14) | (y0 << 2));
}

struct point { int x, y; };

static void order_by_y(struct point *a, struct point *b)
{
    if (a->y > b->y) {
        struct point swap = *a;
        *a = *b;
        *b = swap;
    }
}

static int32_t slope(struct point a, struct point b)
{
    return a.y == b.y ? 0 : ((b.x - a.x) * 65536) / (b.y - a.y);
}

static void triangle(volatile uint32_t **p, struct point top, struct point mid, struct point bot)
{
    order_by_y(&top, &mid);
    order_by_y(&mid, &bot);
    order_by_y(&top, &mid);
    int cross = (bot.x - top.x) * (mid.y - top.y) - (bot.y - top.y) * (mid.x - top.x);
    if (!cross)
        return;
    /* Y is quarter-pixel. Each X edge starts at its integer Y vertex. */
    command(p, 0x08000000 | (cross < 0 ? 1u << 23 : 0) | (bot.y * 4),
            (mid.y * 4 << 16) | (top.y * 4));
    command(p, mid.x * 65536, slope(mid, bot));
    command(p, top.x * 65536, slope(top, bot));
    command(p, top.x * 65536, slope(top, mid));
}

static void quad(volatile uint32_t **p, uint32_t color, const struct point q[4])
{
    command(p, 0xfa000000, (color << 8) | 0xff);
    triangle(p, q[0], q[1], q[2]);
    triangle(p, q[0], q[2], q[3]);
}

static int sine(unsigned angle)
{
    static const int16_t quarter[] = {
        0, 25, 50, 74, 98, 121, 142, 162, 181, 198, 213, 226, 237, 245, 251, 255, 256,
    };
    unsigned pos = angle & 63;
    if (angle & 64)
        pos = 64 - pos;
    unsigned i = pos >> 2;
    int value = quarter[i];
    if (pos & 3)
        value += (quarter[i + 1] - value) * (pos & 3) / 4;
    return (angle & 128) ? -value : value;
}

static uint32_t shade(uint32_t rgb, unsigned light)
{
    return ((((rgb >> 16) * light) >> 8) << 16) |
           (((((rgb >> 8) & 255) * light) >> 8) << 8) |
           (((rgb & 255) * light) >> 8);
}

static uint32_t blend(uint32_t from, uint32_t to, unsigned weight)
{
    unsigned rest = 256 - weight;
    uint32_t rb = ((from & 0xff00ff) * rest + (to & 0xff00ff) * weight) >> 8;
    uint32_t g = ((from & 0x00ff00) * rest + (to & 0x00ff00) * weight) >> 8;
    return (rb & 0xff00ff) | (g & 0x00ff00);
}

static void animate_stack(struct memtest64_state *state, uint32_t elapsed, uint32_t addr,
                          uint32_t accent, bool reverse, bool workspace)
{
    /* Resume one normal frame past the previous pose if rendering or a
       workspace handoff took longer. The model never snaps to the clock. */
    state->animation_ticks += elapsed > 2 * FRAME_TICKS ? FRAME_TICKS : elapsed;
    unsigned mib = state->ram_bytes >> 20;
    unsigned active = addr >> 20;
    int position = addr >> 12; /* 256 positions per MiB. */
    if (position < 128)
        position = 128;
    if (position > (int)mib * 256 - 128)
        position = mib * 256 - 128;
    uint32_t pulse = shade(accent, 223 + sine(state->animation_ticks >> 18) / 9);
    for (unsigned i = 0; i < mib; ++i) {
        int distance = position - ((int)i * 256 + 128);
        if (distance < 0)
            distance = -distance;
        unsigned intensity = distance < 256 ? 256 - distance : 0;
        bool swept = !workspace && (reverse ? i > active : i < active);
        uint32_t base = swept ? shade(accent, 109) : 0x47678e;
        uint32_t target = blend(base, pulse, intensity);
        /* Fade the old colors out when a sweep wraps or changes pattern.
           The memory strip below still tracks the real address immediately. */
        uint32_t previous = state->board_colors[i];
        state->board_colors[i] = previous ? blend(previous, target, 56) : target;
    }
}

struct model_view { int cos, sin, y, x; };

static struct point project(const struct model_view *v, int x, int z)
{
    int across = (x * v->cos - z * v->sin) / 256;
    int depth = (x * v->sin + z * v->cos) / 256;
    return (struct point){v->x + across, v->y + depth * 3 / 10};
}

static void tile(volatile uint32_t **p, const struct model_view *v, uint32_t color,
                 int left, int z0, int right, int z1)
{
    const struct point face[] = {
        project(v, left, z0), project(v, right, z0),
        project(v, right, z1), project(v, left, z1),
    };
    quad(p, color, face);
}

static void board(volatile uint32_t **p, const struct model_view *v, uint32_t color)
{
    const struct point top[] = {
        project(v, -48, -36), project(v, 48, -36),
        project(v, 48, 36), project(v, -48, 36),
    };
    for (unsigned i = 0; i < 4; ++i) {
        struct point a = top[i], b = top[(i + 1) % 4];
        if (a.x <= b.x)
            continue;
        const struct point side[] = {a, b, {b.x, b.y + 4}, {a.x, a.y + 4}};
        quad(p, shade(color, (i & 1) ? 120 : 177), side);
    }
    quad(p, color, top);
    tile(p, v, shade(color, 185), -43, -31, 43, 31);
    tile(p, v, 0x172136, -31, -20, -5, 20);
    tile(p, v, 0x172136, 5, -20, 31, 20);
    tile(p, v, shade(color, 220), -25, -15, -11, 15);
    tile(p, v, shade(color, 220), 11, -15, 25, 15);
}

static bool dp_can_submit(void)
{
    const unsigned busy = DP_STATUS_BUSY | DP_STATUS_DMA_BUSY |
                          DP_STATUS_START_VALID | DP_STATUS_END_VALID;
    return !(*DP_STATUS & busy) && *DP_CURRENT == *DP_END;
}

static bool dp_idle(void)
{
    return dp_can_submit() && !(*DP_STATUS & (DP_STATUS_PIPE_BUSY | DP_STATUS_TMEM_BUSY));
}

static bool draw_scene(uint32_t target, uint32_t commands, const struct memtest64_state *state)
{
    if (!dp_can_submit())
        return false;
    volatile uint32_t *p = (void *)(0xa0000000u | commands);
    /* The boot DPC probe can leave PIPE_BUSY set with CURRENT at END.
       Drain the pipeline before changing the framebuffer and render mode. */
    command(&p, 0xe7000000, 0);
    command(&p, 0xed000000, (WIDTH << 14) | ((HEIGHT + GUARD_ROWS) << 2));
    command(&p, 0xff100000 | (WIDTH - 1), target);
    command(&p, 0xef300000, 0); /* Fill cycle for the backdrop. */
    fill_color(&p, BACKGROUND);
    fill_rect(&p, 0, 0, WIDTH, HEIGHT + GUARD_ROWS);
    fill_color(&p, PANEL);
    fill_rect(&p, 12, 30, 192, 130);
    fill_rect(&p, 198, 30, 308, 130);
    fill_color(&p, GRID);
    for (unsigned y = 41; y < 129; y += 11)
        fill_rect(&p, 16, y, 188, y + 1);
    for (unsigned x = 32; x < 188; x += 20)
        fill_rect(&p, x, 34, x + 1, 126);

    const uint64_t mode = SOM_CYCLE_1 | SOM_RGBDITHER_NONE | SOM_ALPHADITHER_NONE |
                          SOM_COVERAGE_DEST_ZAP | SOM_TF0_RGB | SOM_TF1_RGB;
    const uint64_t combiner = RDPQ_COMBINER_FLAT;
    command(&p, 0xe7000000, 0);
    command(&p, 0xef000000 | (uint32_t)(mode >> 32), (uint32_t)mode);
    command(&p, 0xfc000000 | (uint32_t)(combiner >> 32), (uint32_t)combiner);
    unsigned mib = state->ram_bytes >> 20;
    unsigned angle = state->animation_ticks >> 20;
    struct model_view view = {sine(angle + 64), sine(angle), 0, 102};
    int spacing = mib == 8 ? 8 : 13;
    for (unsigned i = 0; i < mib; ++i) {
        view.y = 82 + ((int)mib - 1 - 2 * (int)i) * spacing / 2;
        board(&p, &view, state->board_colors[i]);
    }
    command(&p, 0xe9000000, 0); /* FullSync before any CPU writes to the surface. */
    /* Each board emits at most ten quads, each at most nine 64-bit words. */
    _Static_assert(8 * 10 * 9 * 8 + 64 * 8 <= COMMAND_BYTES, "Memtest64 command list fits");

    mi[0] = MI_CLEAR_DP;
    *DP_STATUS = DP_WSTATUS_RESET_XBUS_DMEM_DMA | DP_WSTATUS_RESET_FREEZE | DP_WSTATUS_RESET_FLUSH;
    memtest64_sync();
    *DP_START = commands;
    *DP_END = (uintptr_t)p & 0x1fffffffu;
    memtest64_sync();
    const uint32_t start = memtest64_count();
    do {
        if ((mi[2] & MI_DP) && dp_idle()) {
            mi[0] = MI_CLEAR_DP;
            memtest64_sync();
            return true;
        }
    } while (memtest64_count() - start < 2000000u);
    return false;
}

static void progress_strip(volatile uint16_t *fb, unsigned mib, uint32_t addr,
                           uint32_t accent, bool reverse, bool workspace)
{
    unsigned blocks = mib * 4, active = addr >> 18;
    const unsigned workspace_block = (MEMTEST64_LOW & 0x1fffffffu) >> 18;
    for (unsigned i = 0; i < blocks; ++i) {
        bool selected = (i == workspace_block) == workspace;
        bool swept = reverse ? i > active : i < active;
        uint32_t color = !selected ? GRID : i == active ? accent :
                         swept ? shade(accent, 130) : 0x3e4d65;
        unsigned left = 12 + i * 296 / blocks, right = 12 + (i + 1) * 296 / blocks - 2;
        for (unsigned y = 135; y < 141; ++y)
            for (unsigned x = left; x < right; ++x)
                fb[y * WIDTH + x] = rgba16(color);
    }
}

static void labels(uint32_t target, const struct memtest64_state *state, const char *error,
                   enum memtest64_pattern pattern, enum memtest64_sweep sweep,
                   bool workspace, uint32_t addr)
{
    volatile uint16_t *const fb = pixels(target);
    uint32_t accent = palette[pattern];
    unsigned mib = state->ram_bytes >> 20;
    text(fb, 12, 7, WHITE, "Memtest64", 2);
    text(fb, 212, 12, MUTED, mib == 8 ? "8 MiB RDRAM" : "4 MiB RDRAM", 1);
    text(fb, 204, 35, MUTED, "Passes", 1);
    number(fb, 204, 45, WHITE, state->passes, 2);
    text(fb, 204, 65, MUTED, "Mismatches", 1);
    number(fb, 204, 75, state->errors ? RED : WHITE, state->errors, 2);
    if (error) {
        text(fb, 204, 98, RED, "Soak stopped", 1);
        text(fb, 24, 69, RED, error, 1);
    } else {
        text(fb, 204, 98, accent, patterns[pattern], 1);
        text(fb, 204, 111, WHITE, operations[sweep], 1);
        if (state->renderer_disabled)
            text(fb, 24, 69, MUTED, "3D display off", 1);
        progress_strip(fb, mib, addr, accent, sweep == REVERSE_INVERT, workspace);
    }
    if (state->errors) {
        text(fb, 12, 145, RED, "First mismatch", 1);
        hex(fb, 132, 145, state->first_address, 8);
        text(fb, 200, 145, MUTED, "Pass", 1);
        number(fb, 240, 145, WHITE, state->first_pass, 1);
        text(fb, 12, 155, MUTED, "Expected", 1);
        hex(fb, 84, 155, state->first_expected, 16);
        text(fb, 12, 165, MUTED, "Read", 1);
        hex(fb, 84, 165, state->first_actual, 16);
        text(fb, 220, 155, MUTED, patterns[state->first_pattern], 1);
        text(fb, 220, 165, MUTED, "Power cycle", 1);
    } else {
        if (!error) {
            text(fb, 12, 148, MUTED, workspace ? "Workspace" : "Main RAM", 1);
            hex(fb, 96, 148, addr, 8);
        }
        text(fb, 12, 165, MUTED, "Power cycle to exit", 1);
    }
    memtest64_sync();
}

static bool in_blank(void)
{
    const unsigned line = vi[VI_CURRENT], window = vi[VI_V_WINDOW];
    return line < (window >> 16) || line >= (window & 0xffff);
}

static void present(struct memtest64_screen *screen, uint32_t window)
{
    vi[VI_ORIGIN_INDEX] = screen->pending;
    if (vi[VI_V_WINDOW] != window)
        vi[VI_V_WINDOW] = window;
    memtest64_sync();
    screen->front = screen->pending;
    screen->pending = 0;
}

static void present_first(struct memtest64_screen *screen, uint32_t window)
{
    const uint32_t start = memtest64_count();
    while (!in_blank() && memtest64_count() - start < 2000000u) {}
    present(screen, window);
}

_Noreturn void memtest64_screen_stop(struct memtest64_screen *screen,
                                    struct memtest64_state *state, const char *error)
{
    /* If the pending RDP target is unsafe, report on the other surface. */
    screen->pending = screen->front ? screen->front : screen->base + FRAME_OFFSET + FRAME_BYTES;
    cpu_clear(screen->pending);
    labels(screen->pending, state, error, ADDRESS, VERIFY, false, 0);
    present_first(screen, state->video_window);
    for (;;) {}
}

void memtest64_screen_update(struct memtest64_screen *screen, struct memtest64_state *state,
                            uint32_t addr, enum memtest64_pattern pattern, enum memtest64_sweep sweep,
                            bool first_frame)
{
    if (screen->pending && in_blank())
        present(screen, state->video_window);
    const uint32_t now = memtest64_count();
    const uint32_t elapsed = first_frame ? FRAME_TICKS : now - screen->last_frame;
    if (!first_frame && (screen->pending || elapsed < FRAME_TICKS))
        return;
    screen->last_frame = now;
    if (!state->video_window) {
        /* Center the shorter surfaces in the existing NTSC, PAL or MPAL
           aperture. Keep the SDK's scan timing and one row per scanline. */
        unsigned inherited = vi[VI_V_WINDOW];
        unsigned start = inherited >> 16, end = inherited & 0xffff;
        start += ((end - start - 2 * HEIGHT) / 2) & ~1u;
        state->video_window = (start << 16) | (start + 2 * HEIGHT);
    }
    uint32_t first = screen->base + FRAME_OFFSET;
    uint32_t target = screen->front == first ? first + FRAME_BYTES : first;
    bool workspace = screen->base == (MEMTEST64_HIGH & 0x1fffffffu);
    animate_stack(state, elapsed, addr, palette[pattern], sweep == REVERSE_INVERT, workspace);
    if (!state->renderer_disabled && !draw_scene(target, screen->base + COMMAND_OFFSET, state)) {
        /* Retire all possible writes before falling back or reusing the
           command space. Never hand off while an old surface is live. */
        *DP_STATUS = DP_WSTATUS_SET_FLUSH | DP_WSTATUS_RESET_FREEZE;
        memtest64_sync();
        const uint32_t start = memtest64_count();
        while (!dp_idle() && memtest64_count() - start < 2000000u) {}
        if (!dp_idle())
            memtest64_screen_stop(screen, state, "RDP stalled");
        state->renderer_disabled = true;
    }
    if (state->renderer_disabled)
        cpu_clear(target);
    labels(target, state, NULL, pattern, sweep, workspace, addr);
    screen->pending = target;
    if (first_frame)
        present_first(screen, state->video_window);
}
