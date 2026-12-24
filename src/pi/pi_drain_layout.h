#ifndef ACCU64_PI_DRAIN_LAYOUT_H
#define ACCU64_PI_DRAIN_LAYOUT_H

#define PBD_CODE_BYTES     0x300
#define PBD_STACK_TOP      0x640
#define PBD_LENGTH         0
#define PBD_PRIME          4
#define PBD_TAP_AGE        8
#define PBD_TAP_ADDR       12
#define PBD_RI             16
#define PBD_PRIME_LO       20
#define PBD_PRIME_HI       24
#define PBD_PRIME_DATA     28
#define PBD_PHASE          32
#define PBD_ISSUE_HI       44
#define PBD_TAP            48
#define PBD_RAW            60
#define PBD_CAUSE          68
#define PBD_CLOCK_BYTES    72
#define PCS_CODE_BYTES     0x400
#define PCS_RI_AGE         72
#define PCS_RI_EDGE        76
#define PCS_RI_LIMIT       24000
#define PBV_CODE_BYTES     0x500
#define PBV_TARGET_LINE    84
#define PBV_BEAM_BEFORE    88
#define PBV_BEAM_LIMIT     2000000
#define PBP_CODE_BYTES     0x900
#define PBP_LAST_VALUE     84
#define PBP_CAUSE_OPEN     88
#define PBP_CAUSE_CLOSE    92
#define PBP_END_CAUSE      96
#define PBP_TIMEOUT_HI     0x30
#define PBR_CODE_BYTES     0x500
#define PBR_PREV_CAUSE     100
#define PEP_CODE_BYTES     0x540
#define PPR_CODE_BYTES     0x400
#define PPR_ORIGIN         72
#define PPR_TARGET         76
#define PDC_CODE_BASE      0x600
#define PDC_CODE_BYTES     0x800
#define PDC_STAMPS         104
#define PDC_CAUSE          120
#define PDC_TARGET         124
#define PDC_TAG_BEFORE     128
#define PDC_TAG_AFTER      132
#define PDC_RAM_CACHED     0x80640400
#define PDC_RAM_UNCACHED   0xa0640400

#endif
