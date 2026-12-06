#ifndef ACCU64_SP_FIFO_ADDRESS_LAYOUT_H
#define ACCU64_SP_FIFO_ADDRESS_LAYOUT_H

#define ENTRY 0x800
#define PRIMARY_BYTES 2048
#define PRIMARY_LEN 0x000ff000 /* 256 contiguous rows of eight bytes. */
#define MAILBOX 0x800
#define IN_PRIMARY (MAILBOX + 0)
#define IN_OLD_MEM (MAILBOX + 4)
#define IN_OLD_DRAM (MAILBOX + 8)
#define IN_NEW_MEM (MAILBOX + 12)
#define IN_NEW_DRAM (MAILBOX + 16)
#define IN_REWRITE (MAILBOX + 20)
#define OUT_BEFORE (MAILBOX + 24)
#define OUT_QUEUED (MAILBOX + 44)
#define OUT_REWRITTEN (MAILBOX + 64)
#define OUT_DONE (MAILBOX + 84)
#define DONE_TAG 0x516e

#endif
