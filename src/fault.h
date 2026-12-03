#ifndef ACCU64_FAULT_H
#define ACCU64_FAULT_H

#include "report.h"

void accu_guard_init(void);
void accu_run_guarded(struct accu_row *);
extern volatile uint32_t accu_exception_seen;

#endif
