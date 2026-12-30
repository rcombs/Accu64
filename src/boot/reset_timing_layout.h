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
/* Split visitors reserve slot zero for the optional IPL1 watch.
   Every DPC hit starts in slot one and fills the same handler lines. */
#define RIT_SPLIT_DPC_SLOT 1
#define RIT_SPLIT_DPC_RECORD (RIT_PHASE_RECORD + RIT_SPLIT_DPC_SLOT * RIT_PHASE_HIT_BYTES)

/* The anchored split uses phase slots 1 and 2. Store its observations
   in the unused slot 0, the following low-page space and the unused
   early-record call union. All three survive the warm IPL3 clear. */
#define RIT_BANK_META RIT_PHASE_RECORD
#define RIT_BANK_LAUNCH (RIT_PHASE_RECORD + 3 * RIT_PHASE_HIT_BYTES)
#define RIT_BANK_TERMINAL (RIT_EARLY_RECORD + RIT_ENTRY_RECORD)
#define RIT_BANK_HOT 0x801a1400
#define RIT_BANK_HOT_BYTES 0x400
#define RIT_BANK_SAVE 0xa01a2400
#define RIT_BANK_RESUME (RIT_BANK_SAVE + 0x80)
#define RIT_BANK_AGE (RIT_BANK_SAVE + 0x84)
#define RIT_BANK_RA (RIT_BANK_SAVE + 0x88)
#define RIT_BANK_EDGES 129
#define RIT_BANK_TIMEOUT 8192
#define RIT_BANK_LIMIT 0x80000
#define RIT_BANK_DRAIN 0xa0000
#define RIT_BANK_NEAR 768
#define RIT_BANK_FAR 1513
#define RIT_BANK_NOMINAL 2979
#define RIT_BANK_LINE_MARGIN 96
#define RIT_BANK_EDGE_FIRST 16
#define RIT_BANK_EDGE_LAST 28
#define RIT_BANK_CUT_BYTES 40
#define RIT_BANK_META_BYTES 16
#define RIT_BANK_ORDINALS (RIT_BANK_META + RIT_BANK_META_BYTES)
/* The full-train visitors use the stock warm loader. Its optional
   refresh ledger is unused in this profile and survives the warm clear. */
#define RIT_BANK_TRAIN_ADDRESS 0xa03e6280
#define RIT_BANK_TRAIN_STRIDE 0x420
#define RIT_BANK_TRAIN_SAVE (RIT_BANK_SAVE + 0x90)
#define RIT_BANK_TRAIN_HEADER 12

/* Consecutive direct-read visitor. The warm IPL3 clear preserves the
   same 0x290–0x2ff record used by the phase visitors. */
#define RIT_CADENCE_RECORD RIT_PHASE_RECORD
#define RIT_CADENCE_HOT 0x801a1400
#define RIT_CADENCE_HOT_BYTES 0x1000
#define RIT_CADENCE_SAVE 0xa01a2400
#define RIT_CADENCE_ACTIVE (RIT_CADENCE_SAVE + 0x100)
#define RIT_CADENCE_DWELL (RIT_CADENCE_SAVE + 0x104)
#define RIT_CADENCE_TAIL_RA (RIT_CADENCE_SAVE + 0x108)
#define RIT_CADENCE_TAIL 32
#define RIT_CADENCE_ARMED 48
#define RIT_CADENCE_START 52
#define RIT_CADENCE_TAIL_LEAVE 56
#define RIT_CADENCE_STOCK_LEAVE 60
#define RIT_CADENCE_READS 8
#define RIT_CADENCE_MIDDLE 96
#define RIT_CADENCE_RELEASE 108
#define RIT_CADENCE_TRACE_BYTES 112
#define RIT_CADENCE_MATCHED_AGE 16384
#define RIT_CADENCE_PORT 0xbfc007c0
#define RIT_CADENCE_STOCK_EPC 0xa40015c8
#define RIT_CADENCE_STOCK_WATCH 0x1fc007fa
#define RIT_CADENCE_PERIOD 48
#define RIT_CADENCE_LONG_READS 96
#define RIT_CADENCE_LONG_BLOCK 32
#define RIT_CADENCE_LONG_RELEASE 72
#define RIT_CADENCE_LONG_BYTES 76
#define RIT_CADENCE_LONG_AGE 196608
#define RIT_CADENCE_LONG_HI (RIT_CADENCE_SAVE + 0xe0)
#define RIT_CADENCE_LONG_LO (RIT_CADENCE_SAVE + 0xe8)

/* Stage 1 clears the MODE word at DMEM +0x28, after the first IPL3
   stamp at +0x14 and before its old Count ledger. The preceding
   ten-instruction relocation copy ends at +0x24. */
#define RIT_GRID_EPOCH_WATCH 0x04000029
#define RIT_GRID_IPL3_FIRST 0xa4000014
#define RIT_GRID_LATE 0x801a2800
#define RIT_GRID_LATE_BYTES 0x200
#define RIT_GRID_SAVE 0xa01a2a00
#define RIT_GRID_RETAIN RIT_BANK_TRAIN_ADDRESS
#define RIT_GRID_HITS_BYTES (5 * RIT_PHASE_HIT_BYTES)
#define RIT_GRID_ENTRY (RIT_GRID_RETAIN + RIT_GRID_HITS_BYTES)
#define RIT_GRID_NONCE (RIT_GRID_ENTRY + 16)
#define RIT_GRID_LEAVE (RIT_GRID_NONCE + 4)
#define RIT_GRID_MODE_EPC 0xa40000f8
/* The long MODE-clear visitor shares this retained workspace with the BANK
   visitors, and leaves the grid prefix and nonce intact. */
#define RIT_TIMER_RECORD (RIT_GRID_RETAIN + 0x80)
#define RIT_TIMER_TRACE_BYTES 120
#define RIT_TIMER_START 88
#define RIT_TIMER_RELEASE 116
#define RIT_TIMER_SETTLED (RIT_CADENCE_SAVE + 0x110)
#define RIT_TIMER_TAPS 8
#define RIT_TIMER_MAX_OFFER 64
#define RIT_TIMER_ORIGIN_FAR_WORDS 17
#define RIT_TIMER_CARRY_WORDS 3330
#define RIT_TIMER_CARRY_STEP_WORDS 276
#define RIT_TIMER_CARRY_AGE 327680
#define RIT_TIMER_IDLE_LOOPS(words) (1 + 32 * (words))
/* The first offer is 13 issue slots after the existing sampler start,
   before any delay of the uncached trace store. Allow a short write stall. */
#define RIT_TIMER_ORIGIN_MIN_COUNT 6
#define RIT_TIMER_ORIGIN_MAX_COUNT 16
/* Bounded CPU-close excursions in settled SITR, measured from the
   surrounding serial grid. Warm MODE-clear visitors still require its
   exact grid. */
#define RIT_TIMER_SETTLED_SKEW 3
#define RIT_TIMER_SETTLED_MAX_OFFER (2 * RIT_CADENCE_PERIOD)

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
