#ifndef ACCU64_SP_REGISTER_REPLY_LAYOUT_H
#define ACCU64_SP_REGISTER_REPLY_LAYOUT_H

#define SRR_CODE_BYTES  0x400
#define SRR_AGE         384
#define SRR_MAX_TAPS    13
#define SRR_LIMIT       2048

#define SRR_P_ORIGIN      0
#define SRR_P_PHASE       4
#define SRR_P_OFFER       8
#define SRR_P_LENGTH     12
#define SRR_P_PRIME      16
#define SRR_P_OBSERVER   20
#define SRR_P_FIRST      24
#define SRR_P_PERIOD     28
#define SRR_P_COUNT      32
#define SRR_P_TAIL       36

#define SRR_EDGE        0
#define SRR_RI          8
#define SRR_OPEN       12
#define SRR_RELEASE    24
#define SRR_BUSY       32
#define SRR_IDLE       44
#define SRR_POST       56
#define SRR_TAPS       68
#define SRR_FIRST     224
#define SRR_TRACE     236

#endif
