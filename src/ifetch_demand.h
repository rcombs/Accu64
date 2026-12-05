#ifndef ACCU64_IFETCH_DEMAND_H
#define ACCU64_IFETCH_DEMAND_H

#include "accu64.h"

/* These diagnostic combinations use the available fixed-layout space. */
#define IFETCH_DEMAND_INCLUDED (!ACCU64_RDP_FROZEN_QUEUE && !(ACCU64_AI_SETUP_DIAGNOSTIC && ACCU64_CPU_TRAVERSAL))

enum { IFETCH_DEMAND_ID = 39 };
extern const struct accu_test accu_ifetch_demand_tests[];
struct text_chunk;
void accu_ifetch_demand_emit(struct text_chunk *, void (*emit)(struct text_chunk *, const char *, ...));

#endif
