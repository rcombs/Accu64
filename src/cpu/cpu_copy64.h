#ifndef ACCU64_CPU_COPY64_H
#define ACCU64_CPU_COPY64_H

#include "accu64.h"

enum { CPU_COPY64_ID = 858 };

void accu_cpu_copy64_case(struct accu_result *);
struct accu_parameters;
extern const struct accu_parameters accu_cpu_copy64_parameters;
struct text_chunk;
void accu_cpu_copy64_emit(unsigned id, struct text_chunk *,
                          void (*)(struct text_chunk *, const char *, ...));

#endif
