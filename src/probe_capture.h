#ifndef ACCU64_PROBE_CAPTURE_H
#define ACCU64_PROBE_CAPTURE_H

#include <stddef.h>
#include <stdbool.h>

enum {
    FILL4_SCISSOR_FIRST = 1320, FILL4_SCISSOR_LAST = 1330,
    FILL4_TRIANGLE_FIRST = 1331, FILL4_TRIANGLE_LAST = 1338,
    CACHE_VICTIM_FIRST = 1340, CACHE_VICTIM_LAST = 1345,
    ACCU_VI_READ_CLOCK = 1400,
    ACCU_ROM_PROBE_FIRST = ACCU_VI_READ_CLOCK,
    ACCU_AI_READ_CLOCK = 1401,
    ACCU_AI_FIFO_PHASE = 1402,
    ACCU_RDP_TMEM_UPLOAD_ORDER = 1403,
    ACCU_RDP_TMEM_BANK_REDIRECT = 1404,
    ACCU_RDP_TMEM_APPEND = 1405,
    ACCU_RDP_LATE_FULLSYNC = 1406,
    ACCU_RDP_BLENDER_MAP = 1407,
    ACCU_RDP_LOADBLOCK_4K = 1408,
    ACCU_RDP_LOADBLOCK_SHORT = 1409,
    ACCU_RDP_LOADTILE_TMEM = 1410,
    ACCU_RDP_LOADTILE_REVERSED = 1411,
    ACCU_ROM_PROBE_END = ACCU_RDP_LOADTILE_REVERSED + 1,
};

void accu_probe_clear(void);
void accu_probe_capture_boot(unsigned id, const void *data, size_t bytes);
void accu_probe_capture(unsigned id, const void *data, size_t bytes);
bool accu_probe_write(unsigned id);

#endif
