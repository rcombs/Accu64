#ifndef ACCU64_PI_PBUS_COLLISION_LAYOUT_H
#define ACCU64_PI_PBUS_COLLISION_LAYOUT_H

#define PBC_CODE 0x801a8000
#define PBC_LEAD 576
#define PBC_BYTES 136
#define PBC_ORIGIN 0
#define PBC_PHASE 4
#define PBC_AGE 8
#define PBC_TARGET 12
#define PBC_OP 16
#define PBC_ACTIVE 20
#define PBC_CART 24
#define PBC_EDGE_LO 28
#define PBC_EDGE_HI 32
#define PBC_BANK 36
#define PBC_SETUP_LO 40
#define PBC_SETUP_HI 44
#define PBC_OFFER 48
#define PBC_OFFER_CLOSE 60
#define PBC_OPEN 64
#define PBC_CLOSE 76
#define PBC_VALUE 88
#define PBC_STATUS_LO 92
#define PBC_STATUS_HI 96
#define PBC_STATUS_VALUE 100
#define PBC_IRQ_LAST_LO 104
#define PBC_IRQ_LAST_HI 108
#define PBC_IRQ_LO 112
#define PBC_IRQ_HI 116
#define PBC_MI 120
#define PBC_DONE 124
#define PBC_CLOCK_BYTES 128

#define PBC_NONE 0
#define PBC_SHAM 1
#define PBC_LW 2
#define PBC_LW_STATUS 3

#endif
