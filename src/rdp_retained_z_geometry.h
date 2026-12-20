#ifndef ACCU64_RDP_RETAINED_Z_GEOMETRY_H
#define ACCU64_RDP_RETAINED_Z_GEOMETRY_H

struct footprint { unsigned x, y, width, rows; };

#define RDP_RETAINED_FOOTPRINTS \
    {12, 12, 92, 32}, {136, 16, 96, 36}, {16, 70, 112, 40}, {140, 76, 88, 34}

/* RDP Command Summary, Triangle Commands. Constant texture coordinates,
 * shade, W, and interpolated Z. X slopes only on the right edge. */
#define RDP_RETAINED_TRIANGLE(f, bottom, z_word) { \
    [0] = 0x0f800000 | (bottom), [1] = ((bottom) << 16) | ((f)->y * 4), \
    [2] = (f)->x << 16, [4] = (f)->x << 16, [6] = ((f)->x + (f)->width) << 16, \
    [7] = 0u - ((f)->width << 16) / (f)->rows, \
    [8] = 0x00ff00ff, [9] = 0x00ff00ff, [25] = 0x40000000, [40] = (z_word), \
}

#define RDP_RETAINED_COLOR0 0xffc1ffc1u
#define RDP_RETAINED_COLOR1 0x07ff07ffu

#endif
