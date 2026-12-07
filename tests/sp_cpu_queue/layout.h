#ifndef ACCU64_SP_CPU_QUEUE_LAYOUT_H
#define ACCU64_SP_CPU_QUEUE_LAYOUT_H
#define ENTRY 0x900
#define DMEM_TARGET 0x360
#define MAILBOX 0x800
#define IN_SOURCE (MAILBOX + 0)
#define OUT_BEFORE (MAILBOX + 4)
#define OUT_AFTER (OUT_BEFORE + 28)
#define OUT_DONE (OUT_AFTER + 28)
#define DONE_TAG 0x561f
#define NEXT_LEN 0x0100101f /* Two 32-byte rows with a 16-byte gap. */
#endif
