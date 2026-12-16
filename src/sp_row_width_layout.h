#ifndef ACCU64_SP_ROW_WIDTH_LAYOUT_H
#define ACCU64_SP_ROW_WIDTH_LAYOUT_H

#define RWS_SOURCE 0x460040
#define RWS_STRIDE 1024
#define RWS_ROWS 64
#define RWS_LOCAL 0x400
#define RWS_MAX_BYTES 544
#define RWS_PHASES 3

/* Resident RSP arguments and results in DMEM. */
#define RWS_ADDRESS 0x00
#define RWS_LENGTH 0x04
#define RWS_COUNT 0x08
#define RWS_PRE_PC 0x0c
#define RWS_POST_PC 0x10
#define RWS_DONE 0x14
#define RWS_SUM 0x18
#define RWS_POLLS 0x80

#endif
