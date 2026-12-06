#ifndef ACCU64_ERET_PROBE_H
#define ACCU64_ERET_PROBE_H

#define ERET_STATUS_IN    0
#define ERET_EPC_IN       4
#define ERET_ERROR_EPC_IN 8
#define ERET_STATUS_OUT   12
#define ERET_EPC_OUT      16
#define ERET_ERROR_EPC_OUT 20
#define ERET_TARGET       24
#define ERET_FALLTHROUGH  28
#define ERET_CONTROL_LL   32
#define ERET_CONTROL_SC   36
#define ERET_CONTROL_WORD 40
#define ERET_ACROSS_LL    44
#define ERET_ACROSS_SC    48
#define ERET_ACROSS_WORD  52
#define ERET_SAMPLE_SIZE  56

#define ERET_FROM_EPC 1
#define ERET_FROM_ERROR_EPC 2
#define ERET_SEQUENTIAL 3
#define ERET_ORIGINAL 0x158a
#define ERET_CONTROL 0x2d70
#define ERET_REPLACEMENT 0x4c18

#ifndef __ASSEMBLER__
#include "accu64.h"

enum { ERET_EXL_ID = 36, ERET_ERL_EXL_ID = 37, ERET_ERL_ID = 38, ERET_TESTS = 3 };
extern const struct accu_test accu_eret_tests[];

struct text_chunk;
void accu_eret_emit(unsigned id, struct text_chunk *, void (*)(struct text_chunk *, const char *, ...));
#endif
#endif
