#ifndef ACCU64_SYSAD_INGRESS_PRESSURE_LAYOUT_H
#define ACCU64_SYSAD_INGRESS_PRESSURE_LAYOUT_H

#define SIP_CODE       0x80216000
#define SIP_LEAD       224
#define SIP_GAP        24
#define SIP_SLOTS      (4 * SIP_GAP + 1)
#define SIP_RI_AGE     384

#define SIP_ORIGIN     0
#define SIP_PHASE      4
#define SIP_RUNWAY     8
#define SIP_LENGTH     12
#define SIP_BANK       16
#define SIP_OFFER      32
#define SIP_STAMP      40
#define SIP_VALUE      64
#define SIP_DRAIN      68
#define SIP_TAGS       72
#define SPP_PEER_ADDR  76
#define SPP_PEER_DATA  80
#define SIG_PRIME_LO   84
#define SIG_PRIME_HI   88
#define SIG_PRIME_WORD 92
#define AOW_LAUNCH     96
#define AOW_RELEASE_LO 100
#define AOW_RELEASE_HI 104
#define AOW_REPORT     0x0200
#define AOW_TOKEN      0x3749
#define AOW_BITS       32
#define AOW_STRIDE     4
#define SIG_PRIME      0xa01b0a10
#define GRR_TAG_BEFORE 96
#define GRR_TAG_AFTER  100
#define GRR_CACHED     104
#define GRR_DIRTY_HI   0x5a51
#define SRE_SOURCE_PRIME_HI 0xa024
#define SRE_SOURCE_PRIME_LO 0x6400
#define SRE_SOURCE_PRIME_WORD 108

#define SIP_DMEM       0xa4000a00
#define SIP_RAM        0xa01b0a00
#define SIP_WORD       0x2468acf1
#define SIP_MI_VERSION 0xa4300004

#define SDP_FIRST_WORD  0x1357
#define SDP_LAST_WORD   0xace2
#define SDP_RAM_WORD    SIP_WORD

#endif
