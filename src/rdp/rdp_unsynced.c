#include "rdp_word_fixture.h"

/* Which pending pixels see later color writes? SGI RDP Command Summary
 * SetEnvColor, SetFillColor, FillRectangle and SyncPipe. Snapper64
 * RDPRectNoSync1C/2C/Fill motivated the separate cycle selectors.
 * Keep the rectangle and RGB writes in the same aligned command block.
 * PipeSync drains setup and provides the matched protected control. */
/* Measured prefix lengths in raster order. After white, red and
 * green runs, every remaining covered pixel uses the final blue.
 * A protected rectangle stays white throughout. */
struct runs {
    unsigned char white, red, green;
};
static const struct runs cuts[4][12] = {
    {[5] = {2}, [6] = {4}, [7] = {6, 1, 1}, [8] = {10, 1, 1}, [9] = {33, 1, 1}, [11] = {11, 0, 1}},
    {[4] = {3, 1},
     [5] = {2},
     [6] = {3, 1},
     [7] = {8},
     [8] = {23, 0, 1},
     [9] = {45, 1},
     [10] = {3, 0, 1},
     [11] = {22, 1}},
    {[4] = {3, 0, 1},
     [5] = {2},
     [6] = {3, 0, 1},
     [7] = {8},
     [8] = {22, 1},
     [9] = {45, 0, 1},
     [10] = {2, 1},
     [11] = {22, 0, 1}},
    {[7] = {0, 0, 4}, [8] = {8}, [9] = {14}}};
static void rectangles(struct accu_result *r, unsigned mode)
{
    struct word_report *p = word_begin(2907 + mode);
    if (!rdpf_begin(r, &p->log))
        return;
    static const uint8_t sizes[][2] = {{1, 1}, {2, 1}, {4, 1}, {8, 1},  {14, 1}, {1, 4},
                                       {2, 4}, {4, 4}, {8, 4}, {14, 4}, {6, 2},  {11, 3}};
    bool fill = mode == 3;
    for (unsigned a = 0; a < 2 * sizeof sizes / sizeof *sizes; a++) {
        unsigned w = sizes[a / 2][0], h = sizes[a / 2][1];
        uint64_t som =
            fill ? SOM_CYCLE_FILL : RW_BASE | SOM_COVERAGE_DEST_ZAP | (mode ? SOM_CYCLE_2 : 0);
        unsigned n = rw_begin(a, som, mode == 2 ? 7 : 5, mode == 1 ? 0 : 5);
        unsigned color = fill ? 0xf7000000 : 0xfb000000;
        while (n < 14)
            rdpf_command(&n, 0xe7000000, 0);
        rdpf_command(&n, color, UINT32_MAX);
        unsigned x2 = 1 + w - fill, y2 = 1 + h - fill;
        rdpf_command(&n, 0xf6000000 | (x2 << 14) | (y2 << 2), 0x4004);
        if (a & 1)
            rdpf_command(&n, 0xe7000000, 0);
        rdpf_command(&n, color, 0xff0000ff);
        rdpf_command(&n, color, 0x00ff00ff);
        rdpf_command(&n, color, 0x0000ffff);
        if (!rw_draw(p, a, n))
            break;
        for (unsigned i = 0; i < 96; i++) {
            unsigned x = i % 16 - 1, y = i / 16 - 1;
            bool hit = x < w && y < h;
            struct runs cut = cuts[mode][a / 2];
            unsigned j = y * w + x;
            uint32_t rgb = (a & 1) || j < cut.white                        ? 0xffffff00
                           : j < cut.white + (unsigned)cut.red             ? 0xff000000
                           : j < cut.white + cut.red + (unsigned)cut.green ? 0x00ff0000
                                                                           : 0x0000ff00;
            word_expect(p, a, 32 + i, rdpf_frame()[16 + i],
                        hit ? (rgb | (fill ? 255 : 224)) : 0x102030e0);
        }
    }
    rdpf_cleanup();
    word_finish(r, p);
}
static void one(struct accu_result *r)
{
    rectangles(r, 0);
}
static void first(struct accu_result *r)
{
    rectangles(r, 1);
}
static void second(struct accu_result *r)
{
    rectangles(r, 2);
}
static void fill_color(struct accu_result *r)
{
    rectangles(r, 3);
}
ACCU_TEST_TABLE(accu_rect_hazard_tests) = {
    {2907, "rdp.rect.env-one", one, .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI,
     .emit = word_emit},
    {2908, "rdp.rect.env-first", first, .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI,
     .emit = word_emit},
    {2909, "rdp.rect.env-second", second, .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI,
     .emit = word_emit},
    {2910, "rdp.rect.fill-color", fill_color, .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI,
     .emit = word_emit},
    {0}};
