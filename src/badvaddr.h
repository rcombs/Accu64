#ifndef ACCU64_BADVADDR_H
#define ACCU64_BADVADDR_H

#define ACCU_BADVADDR_SEED 0xa0123457

#ifndef __ASSEMBLER__
#include "accu64.h"

enum { BADVADDR_RETENTION_ID = 15 };
extern const struct accu_test accu_badvaddr_tests[];

struct text_chunk;
void accu_badvaddr_emit(unsigned id, struct text_chunk *, void (*)(struct text_chunk *, const char *, ...));
#endif
#endif
