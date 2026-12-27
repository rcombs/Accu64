#ifndef ACCU64_RDP_CLOCK_EPOCH_H
#define ACCU64_RDP_CLOCK_EPOCH_H

#define DCE_CODE          0x801db000
#define DCE_BODY          0x3c0
#define DCE_IMAGE_BYTES   0x400
#define DCE_BODY_BYTES    0x24
#define DCE_DMEM          0xa4000a00
#define DCE_STORE         0xa4000a40
#define DCE_BANK_SETTLE   128
#define DCE_MARK          0x438c

#define DCE_REF_BEFORE    0
#define DCE_REF_AFTER     28
#define DCE_OPEN          56
#define DCE_CLOSE         68
#define DCE_COUNTS        80
#define DCE_VALUES        96
#define DCE_EDGE          104
#define DCE_RI            112
#define DCE_TAG           120
#define DCE_DONE          124
#define DCE_SAMPLE_BYTES  128

#ifndef __ASSEMBLER__
#include <stdint.h>

struct dce_ref {
    uint32_t open[3], close[3], value;
};

struct dce_sample {
    struct dce_ref ref[2];
    uint32_t open[3], close[3], count[4], value[2], edge[2], ri[2], marker, done;
};

struct accu_result;
void accu_dpc_clock_epoch(struct accu_result *, unsigned id, unsigned argument);
#endif

#endif
