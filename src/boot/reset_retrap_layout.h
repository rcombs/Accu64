#ifndef ACCU64_RESET_RETRAP_LAYOUT_H
#define ACCU64_RESET_RETRAP_LAYOUT_H

#define RRT_FIRST 0xd0
#define RRT_LAST 0xd7
#define RRT_REVERSE 1
#define RRT_CACHED 2
#define RRT_BUSY 4
#define RRT_STEPS 7
#define RRT_RELEASE 8
#define RRT_TERMINAL 9
#define RRT_HITS 10
#define RRT_SP_WATCH 0x04040012
#define RRT_RETURN_PERIOD 3
#define RRT_CACHED_RETURN_MIN 358
#define RRT_CACHED_RETURN_MAX 361

/* Borrow only this profile's portion of the optional warm refresh ledger.
   The existing BANK/grid visitors qualify its survival through IPL3. */
#define RRT_TRACE RIT_BANK_TRAIN_ADDRESS
#define RRT_SAVE RIT_RESET_SAVE
#define RRT_CLOSE_CACHED 0x801a0a80
#define RRT_CLOSE_UNCACHED 0xa01a0a80
#define RRT_SENTINEL 0x7ac52196

#define RRT_COUNT 0
#define RRT_ERROR 4
#define RRT_OPTIONS 8
#define RRT_TERMINAL_EPC 12
#define RRT_TERMINAL_WATCH 16
#define RRT_CLOSE_ALIAS 20
#define RRT_RECORDS 32

#define RRT_ENTRY 0
#define RRT_CAUSE 4
#define RRT_EPC 8
#define RRT_STATUS 12
#define RRT_ERROR_EPC 16
#define RRT_LIVE 20
#define RRT_COMMITTED 24
#define RRT_REARM 28
#define RRT_LEAVE 32
#define RRT_BACKING 36
#define RRT_PAD 40
#define RRT_PHASE 44
#define RRT_CLOSE_PC 56
#define RRT_RECORD_BYTES 64

#endif
