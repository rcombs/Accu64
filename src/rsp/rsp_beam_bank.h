#ifndef ACCU64_RSP_BEAM_BANK_H
#define ACCU64_RSP_BEAM_BANK_H

#define BBS_PRE 0
#define BBS_POST 32
#define BBS_BEAM_LO 64
#define BBS_BEAM_HI 68
#define BBS_OFFER 72
#define BBS_OPEN 76
#define BBS_ELAPSED 88
#define BBS_LOADS 92
#define BBS_XOR 96
#define BBS_ORIGIN 100
#define BBS_LENGTH 104
#define BBS_RELEASE 108
#define BBS_OFFER_HI 112
#define BBS_LIVE_BYTES 116
#define BBR_CLOSE 116
#define BBR_TAP_CLOCKS 8
#define BBS_LINE 522
#define BBS_PRE_AGE 256
#define BBS_SOURCE ((ACCU_SCRATCH_BASE & 0x1fffffffu) + ACCU_beam_counter_source_OFFSET + ACCU_EXPANSION_BASE)
#define BBS_HALF_FIRST 56
#define BBS_HALF_ANCHOR 64
#define BBS_HALF_LAST 72

#endif
