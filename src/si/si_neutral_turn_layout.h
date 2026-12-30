#ifndef ACCU64_SI_NEUTRAL_TURN_LAYOUT_H
#define ACCU64_SI_NEUTRAL_TURN_LAYOUT_H

#include "si_store_clock_layout.h"

#define SNW_WRITE         0
#define SNW_READ          4
#define SNW_AGE           8
#define SNW_GAP          12
#define SNW_POSTED       16
#define SNW_REFERENCE    20
#define SNW_OFFER        32
#define SNW_STORE_CLOSE  44
#define SNW_READ_OPEN    56
#define SNW_READ_CLOSE   68
#define SNW_REFERENCE_V  80
#define SNW_READ_VALUE   84
#define SNW_PRE_STATUS   88
#define SNW_PRE_MI       92
#define SNW_POST         96
#define SNW_FIRST       116
#define SNW_BUSY        128
#define SNW_IDLE        136
#define SNW_IRQ         148
#define SNW_IRQ_LOW     160
#define SNW_TRACE_BYTES 168

#ifndef __ASSEMBLER__
#include <stdint.h>

struct snw_trace {
    uint32_t write, read, age, gap, posted;
    uint32_t reference[3], offer[3], store_close[3], read_open[3], read_close[3];
    uint32_t reference_value, read_value, pre_status, pre_mi;
    uint32_t post[5], first[3], busy[2], idle[3], irq[3], irq_low[2];
};
#endif

#endif
