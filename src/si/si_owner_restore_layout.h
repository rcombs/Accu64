#ifndef ACCU64_SI_OWNER_RESTORE_LAYOUT_H
#define ACCU64_SI_OWNER_RESTORE_LAYOUT_H

#include "si_read_recovery_layout.h"
#include "si_pif_write_crossover_layout.h"

#define SOW_RECENT_DELAY (3 * SIR_PERIOD_COUNT)
#define SOW_SETTLED_DELAY (175 * SIR_PERIOD_COUNT)
#define SOW_GUARD_MIN_AGE 128
#define SOW_RECENT_MAX_AGE 896
#define SOW_SETTLED_MAX_AGE 1024
#define SOW_GUARD_TOTAL 4095
/* 4096 VI clocks are 3943.978 Count on NTSC. Use sixths of Count. */
#define SOW_GUARD_BANK_PERIOD 23664
#define SOW_GUARD_MARGIN 24
#define SOW_PREFIX 0x200
#define SOW_FIRST_GUARD_LIMIT 32768
#define SOW_WORDS       0
#define SOW_REFERENCE   8
#define SOW_BEFORE     12
#define SOW_ISSUE      20
#define SOW_FIRST      28
#define SOW_IDLE       44
#define SOW_IRQ        52
#define SOW_ACK        60
#define SOW_BYTES      76
#define SOW_CODE_BYTES 0x400
#define SOW_ADJ_OPEN   0
#define SOW_ADJ_CLOSE  4
#define SOW_ADJ_DATA   8
#define SOW_ADJ_FIRST  20
#define SOW_ADJ_ACK    36
#define SOW_ADJ_BYTES  52
#define SOW_ADJ_ACK_AGE (2 * SIR_PERIOD_COUNT)

#endif
