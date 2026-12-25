#ifndef ACCU64_SI_OWNER_RESTORE_LAYOUT_H
#define ACCU64_SI_OWNER_RESTORE_LAYOUT_H

#include "si_read_recovery_layout.h"

#define SOW_RECENT_DELAY (3 * SIR_PERIOD_COUNT)
#define SOW_WORDS       0
#define SOW_REFERENCE   8
#define SOW_BEFORE     12
#define SOW_ISSUE      20
#define SOW_FIRST      28
#define SOW_IDLE       44
#define SOW_IRQ        52
#define SOW_ACK        60
#define SOW_BYTES      76

#endif
