#ifndef ACCU64_ERET_H
#define ACCU64_ERET_H

#include "accu64.h"

struct text_chunk;
extern const struct accu_test accu_eret_tests[];
void accu_eret_emit(unsigned id, struct text_chunk *, void (*emit)(struct text_chunk *, const char *, ...));

#endif
