#ifndef ACCU64_RI_VI_BLANK_SETUP_H
#define ACCU64_RI_VI_BLANK_SETUP_H

#include <stdint.h>

enum {
    RVB_V_EMPTY = 0x03ff0000, RVB_H_SYNC = 3093, RVB_V_SYNC = 525,
    RVB_LEAP = RVB_H_SYNC << 16 | RVB_H_SYNC,
};

static inline void rvb_configure_video(volatile uint32_t *vi)
{
    vi[0] = 0;
    vi[1] = 0;
    vi[2] = 320;
    vi[3] = 1023;
    vi[5] = 0x03e52239;
    vi[6] = RVB_V_SYNC;
    vi[7] = RVB_H_SYNC;
    vi[8] = RVB_LEAP;
    vi[11] = 0x000e0204;
    vi[12] = 512;
    vi[13] = 1024;
}

#endif
