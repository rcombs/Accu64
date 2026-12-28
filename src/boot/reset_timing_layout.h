#ifndef ACCU64_RESET_TIMING_LAYOUT_H
#define ACCU64_RESET_TIMING_LAYOUT_H

/* The 64-byte application NMI buffer below the IPL3 clear at +0x400. */
#define RIT_RETAIN 0xa000031c
#define RIT_BEGIN 20
#define RIT_NONCE 4
#define RIT_NEGATIVE 24
#define RIT_POSITIVE 28
#define RIT_CAUSE 32
#define RIT_SAMPLE_A 36
#define RIT_SAMPLE_B 44
#define RIT_STATE 52
#define RIT_PRENMI 2
#define RIT_PRENMI_SDK 3
#define RIT_IP4 0x1000
#define RIT_PERIOD 128

#define RIT_WAIT_CODE 0x801a0000
#define RIT_WATCH_LOAD 0x801a0400
#define RIT_WATCH_HANDLER 0x801a0480
#define RIT_WATCH_SAMPLE 0xa01a0500
#define RIT_VECTOR 0x80000180

/* SC64-only handoff within the low page preserved by the warm clear.
   Keep away from the boot flags, NMI buffer and iQue debug pointers. */
#define RIT_EARLY_RECORD 0xa00003a0
#define RIT_EARLY_ARM 16
#define RIT_EARLY_CONFIG 20
#define RIT_EARLY_DISARMED 24
#define RIT_EARLY_RECEIPT 28
#define RIT_CALL_GUARD_LOW 32
#define RIT_CALL_PRODUCT_HIGH 36
#define RIT_CALL_PRODUCT_LOW 40
#define RIT_CALL_GUARD_HIGH 44
#define RIT_CALL_INPUT_A 48
#define RIT_CALL_INPUT_B 52
#define RIT_CALL_OPEN 56
#define RIT_CALL_CLOSE 60
#define RIT_CALL_TARGET 64
#define RIT_CALL_RETURN 68
#define RIT_PROGRESS_WATCHLO 72
#define RIT_PROGRESS_LEAVE 76
#define RIT_ENTRY_RECORD 32
#define RIT_ENTRY_LIVE 32
#define RIT_ENTRY_COMMITTED 36
#define RIT_ENTRY_ERROR_EPC 40
#define RIT_ENTRY_LEAVE 44
#define RIT_ENTRY_NEXT_WATCH 48
#define RIT_ENTRY_HITS 52
#define RIT_ENTRY_NEXT 56
#define RIT_ENTRY_NEXT_LEAVE 72
#define RIT_ENTRY_TAP 76
#define RIT_ENTRY_TAIL_WATCH 80
#define RIT_SI_TAIL_TRAP 32
#define RIT_SI_TAIL_LEAVE 48
#define RIT_SI_ARMED_WATCHLO 52
#define RIT_SI_HITS 56
#define RIT_SI_ACTIVE_PROFILE 16
#define RIT_SI_STATUS_WATCH 0x0480001a
#define RIT_SI_STATUS_EPC 0xa400158c
#define RIT_PROGRESS_TAIL_EPC 0xa40011f8

#define RIT_REPLY_FIRST 32
#define RIT_REPLY_SECOND 52
#define RIT_REPLY_HITS 80
#define RIT_REPLY_WAIT_OPEN 84
#define RIT_REPLY_WAIT_CLOSE 88
#define RIT_REPLY_FINAL_WATCHLO 92
#define RIT_REPLY_CURSOR RIT_RESET_SAVE
#define RIT_REPLY_STEP_BYTES 12
#define RIT_REPLY_ROUTE (RIT_REPLY_CURSOR + 52)
#define RIT_REPLY_LAST_ROUTE (RIT_REPLY_CURSOR + 56)
#define RIT_REPLY_HOT_WAIT (RIT_REPLY_CURSOR + 60)
/* Preserved below the IPL3 clear, above vectors and below boot flags. */
#define RIT_REPLY_RELAY_HIT 0xa00002c0
#define RIT_REPLY_DISPATCH 0xa01a0b00
#define RIT_REPLY_HOT 0x801a0c00
#define RIT_REPLY_HOT_BYTES 0x100
#define RIT_REPLY_RELAY 0xa01a0d00
#define RIT_REPLY_RELAY_BYTES 0x200
#define RIT_REPLY_RELAY_EPC 0xa400161c

/* Phase visitors own this low-page record until the warm application
   consumes it. The ordinary vector and boot flags flank the record. */
#define RIT_PHASE_RECORD 0xa0000290
#define RIT_PHASE_PLAN RIT_RESET_SAVE
#define RIT_PHASE_SLOT (RIT_PHASE_PLAN + 4)
#define RIT_PHASE_STEP_BYTES 12
#define RIT_PHASE_HIT_BYTES 20
#define RIT_PHASE_HOT 0x801a1000
#define RIT_PHASE_HOT_BYTES 0x200
#define RIT_PHASE_EXIT_OPS 4

#define RIT_RESET_RUNNER 0xa01a0600
#define RIT_RESET_SAVE 0xa01a0a00
#define RIT_EMPTY_PROFILE 5
#define RIT_MULT_PROFILE 6
#define RIT_SP_WATCH_EPC 0xbfc00018
#define RIT_DPC_WATCH_EPC 0xa40010c0
/* The NTSC IPL2 copy starts at 0xa4001000. Measure the public
   arithmetic leaf and its own return-only tail in that same image. */
#define RIT_MULT_TARGET 0xa4001550
#define RIT_EMPTY_TARGET 0xa4001564
#define RIT_INPUT_A 0x12345678
#define RIT_INPUT_B 0x9abcdef0
#define RIT_PRODUCT_SENTINEL 0x2ad569be
#define RIT_PRODUCT_GUARD_LOW 0x416c12ab
#define RIT_PRODUCT_GUARD_HIGH 0xdfc32750
#define RIT_CALL_RETURNED 0x2413

#endif
