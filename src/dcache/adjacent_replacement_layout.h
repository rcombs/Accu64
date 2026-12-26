#ifndef ACCU64_ADJACENT_REPLACEMENT_LAYOUT_H
#define ACCU64_ADJACENT_REPLACEMENT_LAYOUT_H

#define ADR_CODE         0x801a6000
#define ADR_LIVE         0x801b1000
#define ADR_DEMAND       0x801bc000
#define ADR_VICTIM       0x801be000
#define ADR_PRIME        0xa01bc7f8
#define ADR_LINES        128
#define ADR_PAD          0x260
#define ADR_OPEN         0x280
#define ADR_LOOP         0x2a8
#define ADR_SPACER       0x440
#define ADR_GAP          64
#define ADR_LATE_PAD     (ADR_SPACER + 4 * ADR_GAP + 0x240)
#define ADR_BYTES        (ADR_LATE_PAD + 4 * ADR_GAP + 0x20)
#define ADR_EPOCH_BYTES  (ADR_BYTES + 0x500)
#define ADR_ADMISSION_BYTES (ADR_EPOCH_BYTES + 0x100)
#define ADR_FIRST_I      ((0x300 - ADR_PAD) / 32)
#define ADR_I_LINES      (ADR_FIRST_I + ADR_GAP / 8)
/* The short controls use RI BANK. VI-anchored walks use the line-2 compare. */
#define ADR_EDGE_AGE        242
#define ADR_LONG_EDGE_AGE   152
#define ADR_LONG_FIRST      184
#define ADR_LONG_LAST       195

#define ADR_LENGTH       0
#define ADR_STAMP        4
#define ADR_SYNC         28
#define ADR_EDGE         36
#define ADR_ANCHORED     44
#define ADR_VALUE        48
#define ADR_END          52
#define ADR_PRIMED       56
#define ADR_RI           60
#define ADR_BEAM         68
#define ADR_IPRE         76
#define ADR_IPOST        (ADR_IPRE + 4 * ADR_I_LINES)
#define ADR_TAG_SAVE     180
#define ADR_SAVE         192
#define ADR_LAUNCH_AGE    224
#define ADR_TAPS          228
#define ADR_VI_LAUNCH     236
#define ADR_RI_BEFORE     240
#define ADR_DPRE         0x100
#define ADR_DPOST        0x300
#define ADR_COMPARE      0x500
#define ADR_ARM_BEAM     0x504
#define ADR_ARM_COUNT    0x508
#define ADR_ARM_CAUSE    0x510
#define ADR_MARKER       0x518
#define ADR_MARKER_PRE   0x51c
#define ADR_ADMISSION_MODE 0x528
#define ADR_ADMISSION_MASK 0x52c
#define ADR_CONTROL_EDGE 0x530
#define ADR_MASK_BEFORE  0x538
#define ADR_MASK_AFTER   0x544

/* Relative to the first positive Cause observation, in Count ticks. */
#define ADR_EPOCH_LEAD   192

#endif
