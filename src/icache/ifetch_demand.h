#ifndef ACCU64_IFETCH_DEMAND_H
#define ACCU64_IFETCH_DEMAND_H

#include "accu64.h"

enum { IFETCH_DEMAND_ID = 39 };
extern const struct accu_test accu_ifetch_demand_tests[];
struct text_chunk;
void accu_ifetch_demand_emit(struct text_chunk *, void (*emit)(struct text_chunk *, const char *, ...));

#endif
