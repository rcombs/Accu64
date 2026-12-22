#ifndef ACCU64_CART_ISSUER_POSTING_LAYOUT_H
#define ACCU64_CART_ISSUER_POSTING_LAYOUT_H

#include "vi/vi_posted_train_layout.h"

#define CPW_CODE         VWT_CODE
#define CPW_COPY_OFF     0x400
#define CPW_BODY_BYTES   64
#define CPW_ROM_STRIDE   0x400
#define CPW_WORDS        8
#define CPW_DMEM         0xa4000a00
#define CPW_IMEM         0xa4001a00
#define CPW_VALUE        0x5a37c498
#define CPW_COOKIE       0x3261

#define CPW_TARGET       0
#define CPW_ENTRY        4
#define CPW_PHASE        8
#define CPW_RI          12
#define CPW_BEAM        28
#define CPW_COUNT       36
#define CPW_LOADED      68
#define CPW_MARKER      72
#define CPW_WORK_BYTES  76

#endif
