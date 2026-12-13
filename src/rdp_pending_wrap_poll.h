#ifndef ACCU64_RDP_PENDING_WRAP_POLL_H
#define ACCU64_RDP_PENDING_WRAP_POLL_H

#define RPW_STEP        192
#define RPW_LAYOUT_STEP 256
#define RPW_RECORD_PAUSE (4 * RPW_STEP)
#define RPW_LIMIT       2400000
#define RPW_WARM_COUNTS 3072
#define RPW_NEXT_END    56
#define RPW_CUT         452
#define RPW_OPEN        488
#define RPW_SETTLED     524
#define RPW_EVENTS      560
#define RPW_ENTERED     632
#define RPW_FETCHED     704
#define RPW_IRQ         776
#define RPW_STATE_BYTES 36

#define RPW_THRESHOLD   64
#define RPW_LAG         68
#define RPW_POLLS       72
#define RPW_SNAPSHOT    76
#define RPW_SAVED_FP    80
#define RPW_SNAPSHOT_MI 88
#define RPW_STACK       92
#define RPW_PREVIOUS    96
#define RPW_TARGET_MI   132
#define RPW_CURRENT     144
#define RPW_POLL_BYTES  192
#define RPW_TARGET_BIT  0x20
#define RPW_TARGET_XOR  0x30

#define RPW_EDIT_DEADLINE 3584
#define RPW_EDIT_LO       0
#define RPW_EDIT_HI       4
#define RPW_EDIT_ORDERED  8

#define RPW_CODE_BYTES  0x800
#define RPW_ICACHE_LINE 32

#endif
