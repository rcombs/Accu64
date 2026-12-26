#ifndef ACCU64_VI_CLOCK_RECORDER_H
#define ACCU64_VI_CLOCK_RECORDER_H

#include <stdint.h>

enum {
    VDR_ID = 4000,
    VDR_MAGIC = 0x56445231, /* VDR1 */
    VDR_COUNT_HZ = 46875000,
    VDR_STEP = VDR_COUNT_HZ / 2,
    VDR_MAX_SECONDS = 7200,
    VDR_CAPACITY = VDR_MAX_SECONDS * 2,
    VDR_FIELD_LINES = 263,
    VDR_LINE_CLOCKS = 3094,
    VDR_FIELDS = 7,
    VDR_DISJOINT = 1 << 16,
    VDR_NO_EDGE = 1 << 17,
    VDR_MISSED = 1 << 18,
    VDR_BAD_MODE = 1,
    VDR_BAD_EDGE = 2,
    VDR_BAD_SCHEDULE = 4,
    VDR_BAD_RESTORE = 8,
    VDR_INTERRUPTED = 16,
    VDR_FIT_SHORT = 1,
    VDR_FIT_FLAT = 2,
    VDR_FIT_LIMITED = 4,
};

struct vdr_sample {
    uint32_t opening; /* Elapsed Count before the first edge, modulo 2^32. */
    uint32_t lo, hi;  /* Count span over seven fields, with endpoint allowance. */
    uint32_t aperture; /* Opening bracket width in bits 0–15, flags above. */
};

struct vdr_fit {
    uint32_t bins, order, flags, duration_ms;
    int32_t initial_ppb, settled_ppb, a_ppb, b_ppb;
    uint32_t tau1_ms, tau2_ms, rms_ppb;
};

struct vdr_packet {
    uint32_t magic, version, id, flags, count, gaps, reason, limit_seconds;
    uint32_t tv, vi_hz, count_hz, lines, line_clocks, fields, step, serial;
    uint32_t start_hi, start_lo, elapsed_hi, elapsed_lo, rom_crc1, rom_crc2, reset, wraps;
    uint32_t programmed[14], final[14], restored[14];
    struct vdr_fit fit;
    struct vdr_sample samples[VDR_CAPACITY];
};

void vdr_fit_trace(struct vdr_packet *, void *work);

#endif
