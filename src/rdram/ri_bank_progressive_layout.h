#ifndef ACCU64_RI_BANK_PROGRESSIVE_LAYOUT_H
#define ACCU64_RI_BANK_PROGRESSIVE_LAYOUT_H

#include "ri_bank_status_layout.h"

#define RBP_START        0
#define RBP_OPEN_BEAM    12
#define RBP_PRIME        24
#define RBP_CLEAN        28
#define RBP_OFFER        40
#define RBP_DIRTY        48
#define RBP_EDGE1        60
#define RBP_EDGE2        72
#define RBP_AFTER        84
#define RBP_CLOSE_BEAM   96
#define RBP_SUCCESSOR    108
#define RBP_END_RI       120
#define RBP_POLL_GAP     124
#define RBP_SAVED        128
#define RBP_SELECT_BANK  4
#define RBP_COST         8
#define RBP_SAME_ROW     16
#define RBP_FIRST_LINE   128
#define RBP_LAST_GATE    400
#define RBP_LAST_OPEN    432
#define RBP_START_AGE    384
#define RBP_READ_AGE     512
#define RBP_ANCHOR_WAIT  30000
#define RBP_EDGE_WAIT    24000

#endif
