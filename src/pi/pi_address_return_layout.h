#ifndef ACCU_PI_ADDRESS_RETURN_LAYOUT_H
#define ACCU_PI_ADDRESS_RETURN_LAYOUT_H

#define PAR_CODE        0x801a6000
#define PAR_OPEN        0x280
#define PAR_CODE_MAX    0x400
#define PAR_LIVE        0x801b1c00
#define PAR_DMA         0x001b2800
#define PAR_BYTES       32
#define PAR_LIMIT       32768

#define PAR_SOURCE      0
#define PAR_AGE         4
#define PAR_TARGET      8
#define PAR_PHASE       12
#define PAR_STAMPS      16
#define PAR_OFFER       40
#define PAR_RAW         48
#define PAR_ACK         56
#define PAR_VALUE       64
#define PAR_USED        76
#define PAR_RAW_MI      80
#define PAR_RI_EDGE     84
#define PAR_RI_PHASE    88
#define PAR_LIVE_BYTES  92
#define PAR_RI_AGE      512
#define PAR_RI_LIMIT    12000
#define PAR_SEED        0x197a
#define PAR_XOR         0x6d4c

#endif
