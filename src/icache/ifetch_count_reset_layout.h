#ifndef ACCU64_IFETCH_COUNT_RESET_LAYOUT_H
#define ACCU64_IFETCH_COUNT_RESET_LAYOUT_H

#define SCR_RUNNER      0x801ea000
#define SCR_BODY        0x801ea800
#define SCR_DMEM        0xa4000800
#define SCR_IMEM        0xa4001800
#define SCR_LEDGER      0xa4000c00
#define SCR_PRIME       (SCR_BODY + 0x100)
#define SCR_PRIME_WORD  0x9b6239d5
#define SCR_RUN_BYTES   0x400
#define SCR_ABSOLUTE_BYTES 0x700
#define SCR_BODY_BYTES  0x80
#define SCR_MAX_GAP     8
#define SCR_TAG         0x54bc
#define SCR_AGE         384
#define SCR_STROBE_STEPS 7
#define SCR_STROBE_STEP  3

#define SCR_OPEN        0
#define SCR_CLOSE       12
#define SCR_EDGE        24
#define SCR_RI          32
#define SCR_SEED        40
#define SCR_PRIMED      44
#define SCR_EARLY       48
#define SCR_LATE        52
#define SCR_GPR         56
#define SCR_MARKER      60
#define SCR_VI          64
#define SCR_DONE        68
#define SCR_SAVED       72
#define SCR_COPY        136
#define SCR_LIVE_BYTES  144

#define SCE_CODE        (SCR_RUNNER + SCR_RUN_BYTES)
#define SCE_RUN_BYTES   0x700
#define SCE_BEFORE      144
#define SCE_AFTER       172
#define SCE_REPEAT_LATE 200
#define SCE_LIVE_BYTES  208
#define SCE_PADS        6

#endif
