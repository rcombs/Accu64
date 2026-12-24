#ifndef ACCU64_VR4300_REUSE_H
#define ACCU64_VR4300_REUSE_H

#define REUSE_ITERATIONS 4096
#define CPU_WALK_NODES 128
#define CPU_WALK_STEPS 4096
#define REUSE_SHORT_ORIGIN 48
#define REUSE_SHORT_COUNTS 52
#define REUSE_SHORT_RI 76
#define REUSE_DISTANCE_RI_BEFORE 80
#define REUSE_DISTANCE_RI_END 84
#define REUSE_CUT_B 88
#define REUSE_CUT_TAGS 92
#define REUSE_CUT_CODE_OFFSET 0x06000
#define REUSE_CUT_CODE_BYTES 0x600

#ifndef __ASSEMBLER__
#include "accu64.h"

enum { REUSE_FIRST = 1010, REUSE_LAST = 1017, CPU_WALK_ID = 1018 };

struct text_chunk;
typedef void (*reuse_text_line)(struct text_chunk *, const char *, ...);
void accu_reuse_emit(unsigned id, struct text_chunk *, reuse_text_line);
extern const struct accu_test accu_reuse_tests[];
#endif

#endif
