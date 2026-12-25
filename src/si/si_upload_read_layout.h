#ifndef ACCU64_SI_UPLOAD_READ_LAYOUT_H
#define ACCU64_SI_UPLOAD_READ_LAYOUT_H

#include "si_upload_store_layout.h"

#define PUR_SCOPE 0xe0
#define PUR_UPLOAD 0
#define PUR_STORE 1
#define PUR_REST 2
#define PUR_GATE_LEAD 48

#define PUR_REFERENCE 0
#define PUR_REFERENCE_VALUE 12
#define PUR_PRE_STATUS 16
#define PUR_PRE_MI 20
#define PUR_WRITE_OPEN 24
#define PUR_WRITE_CLOSE 36
#define PUR_EDGES 48
#define PUR_ACK 80
#define PUR_READ_OPEN 96
#define PUR_READ_CLOSE 108
#define PUR_READ_VALUE 120
#define PUR_POST_STATUS 124
#define PUR_POST_MI 128
#define PUR_GATE 132
#define PUR_GATE_HALF 136
#define PUR_TRACE_BYTES 144

#endif
