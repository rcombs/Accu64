#ifndef ACCU64_MMIO_SP_TRAIN_LAYOUT_H
#define ACCU64_MMIO_SP_TRAIN_LAYOUT_H

/* The edge and release fields use the PSP sampler's offsets. */
#define MST_PERIOD       68
#define MST_FIRST_OPEN   72
#define MST_FIRST_CLOSE  76
#define MST_LAST_OPEN    80
#define MST_LAST_CLOSE   84
#define MST_SUM          88
#define MST_SLIP         92
#define MST_SAMPLES      12
#define MST_START_AGE    48
#define MST_BYTES        2048
#define MST_RESULT       0x100
#define MST_SAVE         0x140
#define MST_LOCAL        0x200
#define MST_RUNWAY       48

#define MST_PRIME_FIRST  96
#define MST_PRIME_OTHER  100
#define MST_PRIME_OPEN   104
#define MST_PRIME_CLOSE  108
#define MST_FIRST_WORD   112
#define MST_OTHER_WORD   116

#endif
