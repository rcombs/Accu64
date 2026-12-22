#ifndef ACCU64_RI_COLLISION_LAYOUT_H
#define ACCU64_RI_COLLISION_LAYOUT_H

#define RCS_BYTES 0x600
#define RCS_PERIOD 2979
#define RCS_PRE_COUNT 4
#define RCS_POST_COUNT 3
#define RCS_CONFIRM_AGE 192
#define RCS_GATE_LEAD 34
/* The refill uses the same physical line as the RFH1 data witness. */
#define RCS_DATA 0x801b2a00
#define RCS_HOT 0x801b2a20
#define RCS_PRE 0
#define RCS_POST 48
#define RCS_SHOT 84
#define RCS_REFILL 96
#define RCS_CONFIRM 108
#define RCS_SHOT_FIRST 132
#define RCS_REFILL_FIRST 136
#define RCS_TAG_BEFORE 140
#define RCS_TAG_AFTER 144
#define RCS_STAGE 148
#define RCS_SHOT_GATE 152
#define RCS_REFILL_GATE 156
#define RCS_ORIGIN 160
#define RCS_PHASE 164
#define RCS_PORT 168
#define RCS_BANK 172
#define RCS_OFFSET 176
#define RCS_DELAY 180

#endif
