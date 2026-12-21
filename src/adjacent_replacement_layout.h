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
#define ADR_BYTES        (ADR_SPACER + 4 * ADR_GAP)
#define ADR_FIRST_I      ((0x300 - ADR_PAD) / 32)
#define ADR_I_LINES      (ADR_FIRST_I + ADR_GAP / 8)
/* Keep the long walk off the early refresh aperture. */
#define ADR_EDGE_AGE     242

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
#define ADR_DPRE         0x100
#define ADR_DPOST        0x300

#endif
