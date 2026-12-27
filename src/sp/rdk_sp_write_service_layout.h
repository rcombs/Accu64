#ifndef ACCU64_RDK_SP_WRITE_SERVICE_LAYOUT_H
#define ACCU64_RDK_SP_WRITE_SERVICE_LAYOUT_H

#define RSW_CODE        0x801a6000
#define RSW_CODE_BYTES  0x800
#define RSW_WORK        0x801b1c00
#define RSW_BANK_AGE    160
#define RSW_BUDGET      0x20000

#define RSW_DEST        0
#define RSW_COMMAND     4
#define RSW_BYTES       8
#define RSW_DWELL       12
#define RSW_DELAY       16
#define RSW_DESCRIPTORS 20
#define RSW_PHASE       24
#define RSW_PRIMER_WORD 28
#define RSW_BANK        32
#define RSW_OPEN        40
#define RSW_PRIMER      48
#define RSW_OFFER       56
#define RSW_FIRST_POLL  80
#define RSW_FULL_LAST   88
#define RSW_FULL_FREE   104
#define RSW_BUSY_LAST   120
#define RSW_BUSY_FREE   128
#define RSW_POLLS       136
#define RSW_DONE        148
#define RSW_PHASE_STAMP 152
#define RSW_WORK_BYTES  156

#define RSW_LAUNCH_SHORT_CYCLES 96
#define RSW_LAUNCH_IDLE_CYCLES  0x20000

#endif
