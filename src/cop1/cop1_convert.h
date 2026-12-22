#ifndef ACCU64_COP1_CONVERT_H
#define ACCU64_COP1_CONVERT_H

#include "accu64.h"

extern const struct accu_test accu_cop1_convert_tests[];

struct text_chunk;
void accu_cop1_convert_emit(unsigned id, struct text_chunk *,
                           void (*)(struct text_chunk *, const char *, ...));

#endif
