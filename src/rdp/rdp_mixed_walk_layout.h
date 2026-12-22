#ifndef ACCU64_RDP_MIXED_WALK_LAYOUT_H
#define ACCU64_RDP_MIXED_WALK_LAYOUT_H

#define MW_STEPS 64
#define MW_TRACE 4
#define MW_LINE 192
#define MW_END_AGE 576
#define MW_RELEASE_AGE 2464
#define MW_CPU_AGE 3008
#define MW_SHIFT 62
#define MW_GROUPS 32
#define MW_EDGE_LIMIT 2600000

#define MW_CMD_END 0
#define MW_OFFER_PORT 4
#define MW_RELEASE_WORD 8
#define MW_I 12
#define MW_D 16
#define MW_I_SEED 20
#define MW_D_SEED 24
#define MW_MIXED 28
#define MW_AGE 32
#define MW_EDGE 36
#define MW_END_BRACKET 52
#define MW_RELEASE_BRACKET 60
#define MW_OPEN 68
#define MW_CLOSE 72
#define MW_SUM 76
#define MW_COUNT 80
#define MW_BEFORE 84
#define MW_AFTER 132
#define MW_SNAP_SIZE 48
#define MW_OFFER_WORD 180
#define MW_PACKED 184
#define MW_TAG_LO 208
#define MW_TAG_HI 212
#define MW_TAGS 216
#define MW_TAG_SIZE 16

#define MW_CUT_LO 0
#define MW_CUT_CURRENT 4
#define MW_CUT_HI 8
#define MW_CUT_START 12
#define MW_CUT_END 16
#define MW_CUT_STATUS 20
#define MW_CUT_MI 24
#define MW_CUT_BEAM 28
#define MW_CUT_SP 32
#define MW_CUT_DRAM 36
#define MW_CUT_RD 40
#define MW_CUT_CLOSE 44

#endif
