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

#define RCD_BYTES 0x600
#define RCD_SAME_PRIME 0xa01b2b00
#define RCD_OTHER_PRIME 0xa01b3300
#define RBH_DATA 0x801a6308
#define RBH_PRIME 0xa01a6200
#define RCD_PRIME_LEAD 300
#define RCD_PRE 0
#define RCD_POST 48
#define RCD_CONFIRM 84
#define RCD_STAMP 108
#define RCD_PRIME 132
#define RCD_VALUE 144
#define RCD_TAG_BEFORE 148
#define RCD_TAG_AFTER 152
#define RCD_EDGE 156
#define RCD_STAGE 160
#define RCD_ORIGIN 164
#define RCD_PHASE 168
#define RCD_PORT 172
#define RCD_BANK 176
#define RCD_OFFSET 180
#define RCD_KIND 184
#define RCD_PRIME_PORT 188
#define RCD_SLOT_VALUE 208

/* RMB1 appends this witness to the ROS-shaped demand row. */
#define RMB_CODE_BYTES 0x900
#define RMB_PERIOD RCD_SLOT_VALUE
#define RMB_MEM_ENTRY 212
#define RMB_MEM_STAMP 216
#define RMB_MEM_VALUE 228
#define RMB_PAD_MAX 96
#define RMB_RAM_PORT RBH_PRIME
#define RMB_GAP_FROM_CLOSE 3

#define ROS_RAM_SYNC 216

/* RPA1 extends the RRA1 row. The register markers use the original image. */
#define RPA_CODE_BYTES 0x800
#define RPA_VICTIM (RCS_DATA ^ 0x2000)
#define RPA_VICTIM_DIRTY_WORD 0x712fd039
#define RPA_ENTRY 236
#define RPA_SETUP 240
#define RPA_TAG2_BEFORE 244
#define RPA_TAG2_AFTER 248
#define RPA_COLD 1
#define RPA_DIRTY 2
#define RPA_DSR_SLOTS 18
#define RPA_MAX_DWELL 18

#define RRG_CODE_BYTES 0x900
#define RRG_CONFIG 236
#define RRG_PRE_STATUS 240
#define RRG_POST_STATUS 252
#define RRG_LIVE_ADDRESS 264
#define RRG_LEGACY 1
#define RRG_BLIND 2
#define RRG_STATUS 0xa470001c
#define RRG_TARGET_WORD 0xa01b2a08
#define RRG_EVEN_WORD 0xa04a6200
#define RRG_PEER_WORD 0xa05a6200
#define RRG_TARGET_BIT 0x0200
#define RRG_EVEN_BIT 0x1000
#define RRG_PEER_BIT 0x2000

#endif
