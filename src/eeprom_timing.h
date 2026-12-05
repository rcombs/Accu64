#ifndef ACCU64_EEPROM_TIMING_H
#define ACCU64_EEPROM_TIMING_H

#include "rdp_test.h"

enum { EEPROM_TIMING_ID = 585 };

volatile uint8_t *accu_si_claim_eeprom(struct accu_result *);
void accu_eeprom_timing_emit(struct text_chunk *, rdp_text_line);
extern const struct accu_test accu_eeprom_timing_tests[];

#endif
