#ifndef ACCU64_SI_PIF_FETCH_LAYOUT_H
#define ACCU64_SI_PIF_FETCH_LAYOUT_H

#include "si_idle_read_layout.h"

#define PFR_FORWARD 0x164
#define PFR_REVERSE 0x168
#define PFR_CALLER SIL_RUNNER
#define PFR_WORKER_OFF 0x380
#define PFR_DMEM 0xa4000200
#define PFR_IMEM 0xa4001200
#define PFR_WORD 0xbfc007c8
#define PFR_IDLE_AGE 8256
#define PFR_BANK_SETTLE 128

#define PFR_REFERENCE 0
#define PFR_OPEN 12
#define PFR_CLOSE 24
#define PFR_ENTRY 36
#define PFR_VALUE 40
#define PFR_USE 44
#define PFR_TAG_BEFORE 48
#define PFR_TAG_AFTER 52
#define PFR_ORIGIN 56
#define PFR_REF_VALUE 60
#define PFR_EDGE 64
#define PFR_BANK 72
#define PFR_SAMPLE_BYTES 76

#endif
