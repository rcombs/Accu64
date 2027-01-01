#include "rdp_word_fixture.h"

/* SGI RDP Command Summary, Tri_NoShade and Tri_Shade. What drives
 * SHADE on a nonshaded primitive? Seed a separate top band with an
 * explicit flat shade. Change that seed, the starting X and the edge
 * slope while leaving the following command words identical. A shaded
 * second draw supplies a positive control (Snapper64 RDPUndefShade1C). */
static void shade_triangle(unsigned *n, unsigned top, unsigned x, int slope, bool shaded,
                           uint32_t rgb)
{
    unsigned bottom = top + 2;
    rdpf_command(n, (shaded ? 0x0c800000 : 0x08800000) | bottom * 4, (bottom * 4 << 16) | top * 4);
    rdpf_command(n, 0, 0);
    rdpf_command(n, x << 16, 0);
    rdpf_command(n, 13 << 16, (uint32_t)slope * 65536u);
    if (shaded) {
        rdpf_command(n, (rgb & 0xff000000) >> 8 | (rgb >> 16 & 255), (rgb & 0xff00) << 8 | 255);
        for (unsigned i = 0; i < 7; i++)
            rdpf_command(n, 0, 0);
    }
}
static void missing(struct accu_result *r)
{
    struct word_report *p = word_begin(2911);
    if (!rdpf_begin(r, &p->log))
        return;
    for (unsigned a = 0; a < 16; a++) {
        const uint32_t seed = a & 1 ? 0xe2824100 : 0x2345ab00;
        unsigned n = rw_begin(a, RW_BASE | SOM_COVERAGE_DEST_ZAP, 4, 4);
        shade_triangle(&n, 0, 1, 0, true, seed);
        rdpf_command(&n, 0xe7000000, 0);
        unsigned left = a & 2 ? 6 : 2;
        int slope = a & 4 ? -2 : 0;
        bool control = a & 8;
        shade_triangle(&n, 3, left, slope, control, 0x6090c000);
        if (!rw_draw(p, a, n))
            break;
        for (unsigned i = 0; i < 96; i++) {
            int x = i % 16, y = i / 16;
            bool first = y < 2 && x >= 1 && x < 13;
            bool last = y >= 3 && y < 5 && x >= (int)left && x < 13 + slope * (y - 3);
            unsigned expected = first ? seed | 0xe0 : last ? 0x6090c0e0 : 0x102030e0;
            /* With no coefficients the observed ramp starts relative
             * to the left edge. It advances one step on the second
             * line even if the right edge slopes. */
            if (last && !control) {
                unsigned step = x - left + y - 2;
                const uint8_t red[] = {0, 128, 255, 0};
                expected = (uint32_t)red[step & 3] << 24 | step * 20 * 0x10100u | 0xe0;
            }
            word_expect(p, a, 32 + i, rdpf_frame()[16 + i], expected);
        }
    }
    rdpf_cleanup();
    word_finish(r, p);
}
ACCU_TEST_TABLE(accu_missing_shade_tests) = {{2911, "rdp.triangle.missing-shade", missing,
                                              .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI,
                                              .emit = word_emit},
                                             {0}};
