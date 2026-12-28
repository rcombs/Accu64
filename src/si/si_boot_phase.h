#ifndef ACCU64_SI_BOOT_PHASE_H
#define ACCU64_SI_BOOT_PHASE_H

#include "si_idle_read_layout.h"

#define SI_BOOT_PHASE_SCOPE 0x28
#define SBP_ENTRY_CONTROL_SCOPE 0x29
#define SBP_ENTRY_READ_SCOPE 0x2a
#define SBP_SI_ACTIVE 0x100b
#define SBP_MI_SI 2
#define SBP_CONTROL_CLOCKS 3
#define SBP_LOAD_OFF 0x88
#define SBP_BEFORE_SI 0
#define SBP_BEFORE_MI 4
#define SBP_OPEN 8
#define SBP_CLOSE 20
#define SBP_VALUE 32
#define SBP_AFTER_SI 36
#define SBP_AFTER_MI 40
#define SBP_DONE 44
#define SBP_TRACE_BYTES 48

#ifndef __ASSEMBLER__
struct accu_result;
extern const struct accu_test_service service_559;
void accu_si_boot_phase_result(struct accu_result *);
#ifdef ACCU64_BOOT_CACHE_DRAIN
#include <stddef.h>
#include <stdint.h>
size_t accu_si_boot_phase_copy(void *out, uint32_t handoff, unsigned *failed);
#endif
#endif

#endif
