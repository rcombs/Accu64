#ifndef ACCU64_SP_RETURN_STREAM_CROSS_LAYOUT_H
#define ACCU64_SP_RETURN_STREAM_CROSS_LAYOUT_H

#define SRC_RUN_BYTES    0x300
#define SRC_BODY_BYTES   0x80
#define SRC_TARGET      0x60
#define SRC_SOURCE      0xa4001f00
#define SRC_SINK        0xa4001f08
#define SRC_WORD        0x3962814d
#define SRC_STORE_WORD  0x7432876b
#define SRC_KEY         0x24c7e09d
#define SRC_MARK        0x4629
#define SRC_LEAD        192

#define SRC_DYNAMIC_SINK   -8
#define SRC_DYNAMIC_SOURCE -4
#define SWT_DYNAMIC_VALUE  -16
#define SWT_BODY_BYTES     0xa0

#define SRC_ORIGIN      0
#define SRC_OPEN        4
#define SRC_CLOSE       16
#define SRC_EDGE        28
#define SRC_RI          36
#define SRC_RI_STAMP    44
#define SRC_LOAD        48
#define SRC_RESULT      52
#define SRC_ALU         56
#define SRC_MARKER      60
#define SRC_DONE        64

#endif
