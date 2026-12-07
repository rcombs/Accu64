#ifndef ACCU64_SP_CPU_QUEUE_LAYOUT_H
#define ACCU64_SP_CPU_QUEUE_LAYOUT_H
#define ENTRY 0x900
#define DMEM_TARGET 0x360
#define MAILBOX 0x800
#define IN_SOURCE (MAILBOX + 0)
#ifdef ACCU64_INCOMING_FULL
#define IN_OTHER_SOURCE (MAILBOX + 4)
#define OUT_BEFORE (MAILBOX + 8)
#define OTHER_TARGET 0x580
#define NEXT_LEN 63 /* A single 64-byte incoming row. */
#else
#define OUT_BEFORE (MAILBOX + 4)
#define NEXT_LEN 0x0100101f /* Two 32-byte rows with a 16-byte gap. */
#endif

#define OUT_AFTER (OUT_BEFORE + 28)
#ifdef ACCU64_INCOMING_FULL
#define OUT_REWRITTEN (OUT_AFTER + 28)
#define OUT_DONE (OUT_REWRITTEN + 28)
#else
#define OUT_DONE (OUT_AFTER + 28)
#endif
#define DONE_TAG 0x561f
#endif
