#ifndef ACCU64_EEPROM_TIMING_H
#define ACCU64_EEPROM_TIMING_H

#include "rdp/rdp_test.h"

enum {
    EEPROM_TIMING_ID = 585,
    EEPROM_IDENTITY_ID = 588,
    EEPROM_READ_TIMING_ID,
    EEPROM_QUICK_WRITE_ID,
    EEPROM_FULL_READ_ID,
    EEPROM_WRITE_8_ID,
    EEPROM_WRITE_16_ID,
    EEPROM_WRITE_32_ID,
    EEPROM_WRITE_512_ID,
    EEPROM_BUSY_READ_ID,
    EEPROM_BUSY_WRITE_ID,
    EEPROM_ADDED_ROWS = EEPROM_WRITE_512_ID - EEPROM_IDENTITY_ID + 1,
    EEPROM_PROBE_ROWS = 2,
    EEPROM_SWAP_TRACE_PAGES = 64,
};

enum eeprom_capture_mode {
    EEPROM_CAPTURE_NORMAL,
    EEPROM_CAPTURE_IDENTICAL,
    EEPROM_CAPTURE_REVERSE,
};

void accu_eeprom_swap_config(bool backup, bool check_backup, bool detail, unsigned delay_ms, bool alternate,
                            enum eeprom_capture_mode mode);
volatile uint8_t *accu_si_claim_eeprom(struct accu_result *);
void accu_eeprom_timing_emit(unsigned test_id, struct text_chunk *, rdp_text_line);
uint32_t accu_eeprom_paced_count(void);
unsigned accu_eeprom_trace_pages(unsigned test_id);
unsigned accu_eeprom_trace_words(unsigned test_id, unsigned page, uint32_t *words);
extern const struct accu_test accu_eeprom_timing_tests[];

#endif
