#ifndef ACCU64_ICACHE_BRANCH_FALLTHROUGH_LAYOUT_H
#define ACCU64_ICACHE_BRANCH_FALLTHROUGH_LAYOUT_H

#include "icache_victim_prime_layout.h"

#define BFT_CODE        IVP_CODE
#define BFT_CODE_BYTES  0x400
#define BFT_SOURCE      IVP_TARGET
#define BFT_FOLLOWER    0x801a0420
#define BFT_TARGET      0x801a0480
#define BFT_WITNESS     0x801a4420
#define BFT_LINK_SEED   0x1ca5
#define BFT_SAME_MARK   0x5a01
#define BFT_NEXT_MARK   0x5a02
#define BFT_FAR_MARK    0x5a03
#define BFT_ALIAS_MARK  0x5a04

#define BFT_STAMPS       0
#define BFT_TAGS        24
#define BFT_MARKER      48
#define BFT_SLOT        52
#define BFT_LINK        56
#define BFT_LATER       60
#define BFT_BEAM        72
#define BFT_EDGE        80
#define BFT_RI          88
#define BFT_ALIAS_BEFORE  96
#define BFT_ALIAS_NEXT   100
#define BLA_SUCCESSOR_NEXT 104
#define BFT_INPUT       108
#define BFT_SAVED_TAG   112
#define BFT_ORIGIN      120
#define BFT_SAVED_REGS  128
#define BLA_ENTRY       192

#endif
