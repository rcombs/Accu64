#ifndef ACCU64_COP1_ZERO_STORE_LAYOUT_H
#define ACCU64_COP1_ZERO_STORE_LAYOUT_H

#define ZSU_CODE         0x801a6000
#define ZSU_CODE_BYTES   0x500
#define ZSU_LIVE         0x801b1c00
#define ZSU_OPEN_OFF     0x1d0
#define ZSU_BODY_OFF     0x200
#define ZSU_CLOSE_OFF    0x28c
#define ZSU_FIRST_I_OFF  0x1c0
#define ZSU_I_LINES      9
#define ZSU_LANES        8
#define ZSU_REPEATS      64

#define ZSU_OUT          16
#define ZSU_EXPECTED     64
#define ZSU_STAMPS       68
#define ZSU_DRAIN        92
#define ZSU_FCSR         96
#define ZSU_RESULT       100
#define ZSU_SOURCE       132
#define ZSU_IPRE         140
#define ZSU_IPOST        176
#define ZSU_DPRE         212
#define ZSU_DPOST        220
#define ZSU_LIVE_BYTES   240

#define ZSU_POISON       0x3f012345
#define ZSU_STORE_SEED   0xc1234567

#endif
