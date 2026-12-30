#ifndef ACCU64_SYSAD_WIDTH_READ_LAYOUT_H
#define ACCU64_SYSAD_WIDTH_READ_LAYOUT_H

#define SWR_CODE       0x801a6000
#define SWR_OPEN_OFF   0x300
#define SWR_SLOTS      18
#define SWR_TAG_LINES  5
#define SWR_AGE        496
#define SWR_BANK_WAIT  48000
#define SWR_HIGH       0x13579be0
#define SWR_LOW        0x2468acf1

#define SRT_SLOTS      34
#define SRT_TAG_LINES  ((SRT_SLOTS + 15 + 7) / 8)
#define SRT_AGE        464
#define SRT_DIRTY      0x46e895a2

#define SWR_ORIGIN     0
#define SWR_PHASE      4
#define SWR_SINK       8
#define SWR_READ       12
#define SWR_PRIME      16
#define SWR_BANK       24
#define SWR_STAMP      40
#define SWR_VALUE      64
#define SWR_SEEDS      68
#define SWR_TAGS       76

#define SWR_PAIR_SLOTS 50
#define SWR_PAIR_TAGS  9
#define SWR_PAIR_SINK  (SWR_TAGS + 4 * SWR_PAIR_TAGS)

#define SWR_CAP_PRE    88
#define SWR_CAP_TAIL   6
#define SWR_CAP_TAGS   14
#define SWR_CAP_LATE   (SWR_TAGS + 4 * SWR_CAP_TAGS)
#define SWR_CAP_HIT    144

#define SRD_SLOTS      22
#define SRD_TAG_LINES  5
#define SRD_DATA       96
#define SRD_LATER      104

#define SWE_GAP_MAX    64
#define SWE_SLOTS      (2 + SWE_GAP_MAX + 2)
#define SWE_TAGS       ((7 + SWE_SLOTS + 7 + 7) / 8)
#define SWE_DEPENDENT  (SWR_TAGS + 4 * SWE_TAGS)
#define SWE_DATA       (SWE_DEPENDENT + 4)
#define SWE_NEXT_ADDR  (SWE_DATA + 4)
#define SWE_NEXT_DATA  (SWE_NEXT_ADDR + 4)

#endif
