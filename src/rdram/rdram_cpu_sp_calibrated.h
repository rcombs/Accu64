#ifndef ACCU64_RDRAM_CPU_SP_CALIBRATED_H
#define ACCU64_RDRAM_CPU_SP_CALIBRATED_H

#define CSC_TARGET 0
#define CSC_AGE 4
#define CSC_OWNER 8
#define CSC_PRIME 12
#define CSC_ORIGIN 16
#define CSC_PHASE 20
#define CSC_PROBE 24
#define CSC_PROBE_AGE 28
#define CSC_POLL 32

#define CSC_RSP_SOURCE 0
#define CSC_RSP_OFFER_ENTRY 4
#define CSC_RSP_TAP_ENTRY 8
#define CSC_RSP_RECORD 0x100
#define CSC_RSP_TAIL 0x7fc
#define CSC_RSP_FOLLOW 0xd00
#define CSC_RSP_OWNER 0x400
#define CSC_OWNER_BYTES 1024
#define CSC_OFFER_WAIT 124
#define CSC_TAP_WAIT 76
#define CSC_CONSUME 0x5a5a
#define CSC_IP2 0x400
#define CSC_LATCH_LIMIT 440
#define CSC_SETTLE 550

/* Pairs of Count samples surround the RCP offers and the Cause reads. */
#define CSC_EPOCH 0
#define CSC_EPOCH_B 4
#define CSC_EPOCH_C 8
#define CSC_PRIMED 12
#define CSC_OWNER_LO 16
#define CSC_OWNER_HI 20
#define CSC_RELEASE_LO 24
#define CSC_RELEASE_HI 28
#define CSC_PRE_LO 32
#define CSC_PRE_CAUSE 36
#define CSC_ISSUE 40
#define CSC_RETURN 44
#define CSC_VALUE 48
#define CSC_POST_LO 52
#define CSC_POST_CAUSE 56
#define CSC_POST_HI 60
#define CSC_NEG_LO 64
#define CSC_NEG_HI 68
#define CSC_POS_LO 72
#define CSC_POS_HI 76
#define CSC_PROBE_LO 80
#define CSC_PROBE_HI 84
#define CSC_PROBE_VALUE 88
#define CSC_RI_LO 92
#define CSC_RI_HI 96
#define CSC_RI_VALUE 100
#define CSC_CLOCK_BYTES 104

#endif
