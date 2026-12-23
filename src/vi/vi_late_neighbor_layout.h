#ifndef ACCU64_VI_LATE_NEIGHBOR_LAYOUT_H
#define ACCU64_VI_LATE_NEIGHBOR_LAYOUT_H

#define VLN_CLOCK_BYTES 80
#define VLN_RI_BEFORE 48
#define VLN_RI_AFTER 52
#define VLN_CONTROL 56
#define VLN_STOP 60
#define VLN_RESUME 64
#define VLN_QUIET_COUNT 10000

#ifndef __ASSEMBLER__
struct vln_clock {
    uint32_t edge[6][2], ri[2], control, stop, resume, pad[3];
};
#endif

#endif
