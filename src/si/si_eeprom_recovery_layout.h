#ifndef ACCU64_SI_EEPROM_RECOVERY_LAYOUT_H
#define ACCU64_SI_EEPROM_RECOVERY_LAYOUT_H

#define EPR_CODE_BYTES  0x600
#define EPR_ORIGIN      0
#define EPR_PHASE       4
#define EPR_BANK_LO     8
#define EPR_BANK_HI    12
#define EPR_RI_END     16
#define EPR_COMPLETED  20
#define EPR_SI_ERROR   24
#define EPR_ACTIONS    32

#define EPR_ADDRESS     0
#define EPR_DIRECTION   4
#define EPR_GAP         8
#define EPR_ACK_WAIT   12
#define EPR_ISSUE      16
#define EPR_ISSUE_HI   28
#define EPR_IRQ_LO     32
#define EPR_IRQ_HI     36
#define EPR_IRQ_MI     40
#define EPR_STATUS     44
#define EPR_CURSOR     48
#define EPR_ACK_LO     52
#define EPR_ACK_HI     56
#define EPR_CLEARED    60
#define EPR_ACK_MI     64
#define EPR_ACTION_BYTES 68
#define EPR_TRANSFERS   4

#endif
