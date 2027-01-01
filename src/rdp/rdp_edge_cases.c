#include "rdp_word_fixture.h"

/* Command Summary 12, N64 Programming Manual 15.2–15.5, Snapper64
 * RDPRectTri, RDPFillTriSweep and RDPTriShapeRot. Use raw edges so
 * host floating point and vertex sorting cannot change a boundary. */
struct edge {
    int left, right, dl, dr; /* quarter pixels at Y=0, then pixels per scanline */
};
static const struct edge edges[] = {{8, 56, 0, -1},  {8, 56, 1, 0},   {9, 55, 0, -2},
                                    {7, 53, 2, -1},  {-9, 72, 1, -1}, {-16, 81, 2, -3},
                                    {32, 34, -1, 1}, {4, 57, 1, -1},  {0, 63, 2, 0},
                                    {1, 64, 0, -2},  {24, 41, -2, 2}, {18, 43, -1, 1}};
static const uint32_t slopes[] = {0,          1,          0x333,      0x7fff,     0x8000,
                                  0xffff,     0x10000,    0xffff0000, 0xfffeffff, 0x7fffffff,
                                  0x80000000, 0xffffffff, 0x07ffffff, 0x08000000, 0x10000000,
                                  0xf8000000, 0x7fff0000, 0x80010000};
/* Original-console FILL masks, bit x corresponds to column x.
 * These are inclusive spans, unlike the one-cycle edge admission
 * below. The seventh mask describes writes into the trailing row. */
static const uint16_t fill_masks[][7] = {{0x7ffc, 0x3ffc, 0x1ffc, 0x0ffc, 0x07fc, 0x03fc},
                                         {0x7ffc, 0x7ff8, 0x7ff0, 0x7fe0, 0x7fc0, 0x7f80},
                                         {0x3ffc, 0x0ffc, 0x03fc, 0x00fc, 0x003c, 0x000c},
                                         {0x3ffe, 0x1ff8, 0x0fe0, 0x0780, 0, 0},
                                         {0xffff, 0xffff, 0xffff, 0xffff, 0x7ffe, 0x3ffc},
                                         {0xffff, 0xffff, 0x7fff, 0x0ffc, 0x01f0, 0},
                                         {0x0380, 0x07c0, 0x0fe0, 0x1ff0, 0x3ff8, 0x7ffc},
                                         {0x7ffe, 0x3ffc, 0x1ff8, 0x0ff0, 0x07e0, 0x03c0},
                                         {0xffff, 0xfffc, 0xfff0, 0xffc0, 0xff00, 0xfc00},
                                         {0xffff, 0x7fff, 0x1fff, 0x07ff, 0x01ff, 0x007f},
                                         {0x0ff0, 0x3ffc, 0xffff, 0xffff, 0xffff, 0xffff, 0x0003},
                                         {0x0ff8, 0x1ffc, 0x3ffe, 0x7fff, 0xffff, 0x0007, 0x0003}};
_Static_assert(sizeof edges / sizeof *edges == sizeof fill_masks / sizeof *fill_masks,
               "one mask per edge");
static unsigned coverage(const struct edge *e, unsigned x, unsigned y)
{
    /* For each quarter-row the two samples alternate between offsets
     * (0,2) and (1,3). The right boundary is exclusive. */
    unsigned count = 0;
    for (int q = 0; q < 4; q++) {
        int t = 4 * y + q;
        for (int s = 0; s < 2; s++) {
            int u = 4 * x + 2 * s + (q & 1);
            count += u >= e->left + t * e->dl && u < e->right + t * e->dr;
        }
    }
    return count;
}
enum edge_mode { LOWER_SLOPE, FILL_CLIP, AA_CLAMP, AA_WRAP };

static uint32_t pixel(enum edge_mode kind, unsigned a, unsigned x, unsigned y)
{
    if (kind == FILL_CLIP)
        return (fill_masks[a][y] >> x) & 1 ? 0xd1a57381 : 0x102030e0;
    if (kind == LOWER_SLOPE) {
        /* Low three slope bits drop out at quarter steps.
         * Test a signed 12.16 wrapped edge against the top-left
         * sample, including the +/-2048 wrap crossings. */
        uint32_t right = ((8u << 16) + y * (slopes[a] & ~7u)) & 0x0fffffff;
        return x >= 2 && right < 0x08000000 && (x << 16) < right ? 0xe0 : 0x102030e0;
    }
    unsigned samples = coverage(&edges[a], x, y);
    return samples ? (kind == AA_CLAMP ? 7 : samples - 1) << 5 : 0x102030e0;
}

static void run_edges(struct accu_result *r, enum edge_mode kind)
{
    struct word_report *p = word_begin(2912 + kind);
    if (!rdpf_begin(r, &p->log))
        return;
    unsigned count =
        kind == LOWER_SLOPE ? sizeof slopes / sizeof *slopes : sizeof edges / sizeof *edges;
    for (unsigned a = 0; a < count; a++) {
        bool lower = kind == LOWER_SLOPE, fill = kind == FILL_CLIP;
        const struct edge *e = lower ? &edges[0] : &edges[a];
        uint64_t mode = RW_BASE | SOM_COVERAGE_DEST_ZAP;
        if (fill)
            mode = SOM_CYCLE_FILL;
        else if (!lower)
            mode = RW_BASE | SOM_AA_ENABLE | SOM_READ_ENABLE | SOM_BLENDING |
                   (kind == AA_CLAMP ? SOM_COVERAGE_DEST_CLAMP : SOM_COVERAGE_DEST_WRAP);
        unsigned n = rw_begin(a, mode, 3, 3);
        rdpf_command(&n, fill ? 0xf7000000 : 0xfa000000, fill ? 0xd1a57381 : 0xff);
        /* Switch the minor edge at the top to exercise DxLDy. */
        rdpf_command(&n, 0x08800018, 0);
        rdpf_command(&n, lower ? 8 << 16 : (uint32_t)e->right << 14,
                     lower ? slopes[a] : (uint32_t)e->dr << 16);
        rdpf_command(&n, (uint32_t)e->left << 14, (uint32_t)e->dl << 16);
        rdpf_command(&n, 0, 0);
        if (!rw_draw_tail(p, a, n, fill ? fill_masks[a][RDPF_HEIGHT] : 0, 0xd1a57381))
            break;
        for (unsigned i = 0; i < RDPF_FRAME_WORDS; i++)
            word_expect(p, a, 32 + i, rdpf_frame()[16 + i],
                        pixel(kind, a, i % RDPF_WIDTH, i / RDPF_WIDTH));
    }
    rdpf_cleanup();
    word_finish(r, p);
}
static void lower(struct accu_result *r)
{
    run_edges(r, LOWER_SLOPE);
}
static void fill(struct accu_result *r)
{
    run_edges(r, FILL_CLIP);
}
static void clamp_edges(struct accu_result *r)
{
    run_edges(r, AA_CLAMP);
}
static void wrap_edges(struct accu_result *r)
{
    run_edges(r, AA_WRAP);
}
ACCU_TEST_TABLE(accu_edge_cases_tests) = {
    {2912, "rdp.edge.lower-slope", lower, .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI,
     .emit = word_emit},
    {2913, "rdp.edge.fill-clip", fill, .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI,
     .emit = word_emit},
    {2914, "rdp.edge.aa-clamp", clamp_edges, .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI,
     .emit = word_emit},
    {2915, "rdp.edge.aa-wrap", wrap_edges, .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI,
     .emit = word_emit},
    {0}};
