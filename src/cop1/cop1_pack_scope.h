#ifndef ACCU64_COP1_PACK_SCOPE_H
#define ACCU64_COP1_PACK_SCOPE_H

#define CPD_ROWS        0
#define CPD_ORIGIN      4
#define CPD_LEAD        8
#define CPD_DONE        12
#define CPD_RI_LO       16
#define CPD_RI_HI       20
#define CPD_RI_BEFORE   24
#define CPD_RI_AFTER    28
#define CPD_PRIME       32
#define CPD_FCSR        36
#define CPD_STAMPS      40
#define CPD_TAG_BEFORE  64
#define CPD_TAG_AFTER   80
#define CPD_LIVE_BYTES  96
#define CPD_CONVERTED   CPD_LIVE_BYTES

#define CPD_INPUT_DIRTY  4
#define CPD_OUTPUT_DIRTY 5
#define CPD_PACKED_DONE  1
#define CPD_PRESTORE_DONE 2
#define CPN_BEFORE_DONE  3
#define CPN_LOAD_DONE    4
#define CPN_MAX_PAD      27
#define CPN_CODE_BYTES   0x800

#define CPD_CODE_BYTES  0x600
#define CPD_OPEN        0x280
#define CPD_PLANE_BYTES 1024
#define CPD_DONOR_PRIME 0x27fc

#endif
