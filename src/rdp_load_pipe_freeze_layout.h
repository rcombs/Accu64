#ifndef ACCU64_RDP_LOAD_PIPE_FREEZE_LAYOUT_H
#define ACCU64_RDP_LOAD_PIPE_FREEZE_LAYOUT_H

#define FREEZE_END          0
#define FREEZE_SET_AGE      4
#define FREEZE_CLEAR_AGE    8
#define FREEZE_READ_AGE    12
#define FREEZE_SET_WORD    16
#define FREEZE_CLEAR_WORD  20
#define FREEZE_CLOCK       24
#define FREEZE_OFFER       36
#define FREEZE_SET         44
#define FREEZE_CLEAR       52
#define FREEZE_SAMPLE      60
#define FREEZE_IRQ         72
#define FREEZE_EXTRA_AGE   96
#define FREEZE_EXTRA      100
#define FREEZE_PLAN_BYTES 112

#define FREEZE_PRE          0
#define FREEZE_HELD         1
#define FREEZE_POST         2
#define FREEZE_MI           3
#define FREEZE_STATUS_PAIR  4
#define FREEZE_TMEM_PAIR    5
#define FREEZE_POLL_LIMIT 1024

#endif
