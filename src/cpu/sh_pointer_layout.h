#ifndef ACCU64_SH_POINTER_LAYOUT_H
#define ACCU64_SH_POINTER_LAYOUT_H

#define SHP_NODES 8
#define SHP_LINE_BYTES 16
#define SHP_BODY_OFFSET 0x200
#define SHP_CODE_BYTES 0x300
#define SHP_LOOP_SLOTS 13
#define SHP_PREP_PHYS 0x401000
#define SHP_TARGET_PHYS 0x400800
#define SHP_VICTIM_PHYS 0x402800
#define SHP_SCREEN_PHYS 0x418000
#define SHP_AGE 640
#define SHP_EDGE_TIMEOUT 1900000

/* The sample is uncached. Prep tags and the beam bracket are published before
 * the Count gate. Timing and payload observations are published after SYNC. */
#define SHP_LINE 0
#define SHP_EDGE_LO 4
#define SHP_EDGE_HI 8
#define SHP_PREVIOUS 12
#define SHP_CURRENT 16
#define SHP_STAMPS 20
#define SHP_ORDERED 44
#define SHP_BEAM 48
#define SHP_BEAM_END 52
#define SHP_POINTER 56
#define SHP_LOAD_XOR 60
#define SHP_PRE_TAGS 64
#define SHP_POST_TAGS (SHP_PRE_TAGS + 8 * SHP_NODES)
#define SHP_SAMPLE_BYTES (SHP_POST_TAGS + 8 * SHP_NODES)

#endif
