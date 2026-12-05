#ifndef ACCU64_WATCH_PROBE_H
#define ACCU64_WATCH_PROBE_H

/* Byte offsets shared with watch_program.S. */
#define WATCH_PHASE 0
#define WATCH_READ_VALUE 4
#define WATCH_EXL_CAUSE 8
#define WATCH_EXL_STATUS 12
#define WATCH_EXL_DEVICE 16

#ifndef __ASSEMBLER__
#include "accu64.h"

extern const struct accu_test accu_watch_tests[];

struct text_chunk;
void accu_watch_emit(unsigned id, struct text_chunk *, void (*)(struct text_chunk *, const char *, ...));
#endif
#endif
