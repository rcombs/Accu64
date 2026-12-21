#ifndef ACCU64_CACHE_VICTIM_H
#define ACCU64_CACHE_VICTIM_H

#include "accu64.h"
#include "probe_capture.h"
#include "rdram_fixtures.h"

bool accu_cache_probe_claim(struct accu_result *);
bool accu_cache_probe_claim_vi_irq(struct accu_result *);
bool accu_cache_probe_claim_vi_irq_sp(struct accu_result *);

void accu_cache_walk(struct accu_result *);
void accu_cache_dependency(struct accu_result *);
void accu_cache_window(struct accu_result *);
void accu_cache_phase(struct accu_result *);
void accu_cache_admission(struct accu_result *);
void accu_cache_history(struct accu_result *);
void accu_cache_short(struct accu_result *);

#endif
