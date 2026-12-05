#ifndef ACCU64_RSP_PREFIX_H
#define ACCU64_RSP_PREFIX_H

#define RSP_PREFIX_COUNT 48
#define RSP_PREFIX_TABLE 0xd00
#define RSP_PREFIX_LENGTH 0xef8
#define RSP_PREFIX_RESULT 0xf00
#define RSP_PREFIX_RELEASE 0x12d

#ifndef __ASSEMBLER__
#include <stdint.h>

struct prefix_irq_window {
    uint32_t release, lo, hi, cause;
};

void accu_rsp_prefix_cause(struct prefix_irq_window *, uint32_t timeout);
#endif

#endif
