#ifndef ACCU64_COP1_MIXED_RESULT_LAYOUT_H
#define ACCU64_COP1_MIXED_RESULT_LAYOUT_H

#define CMR_CODE        0x801a6000
#define CMR_LIVE        0x801b1c00
#define CMR_CODE_BYTES  0x400
#define CMR_BODY_OFF    0x200
#define CMR_OPEN_OFF    (CMR_BODY_OFF - 40)
#define CMR_SLOTS       8
#define CMR_CLOSE_OFF   (CMR_BODY_OFF + CMR_SLOTS * 4)
#define CMR_FIRST_LINE  0x1c0
#define CMR_I_LINES     5
#define CMR_REPEATS     512

#define CMR_STORE       8
#define CMR_INPUTS      32
#define CMR_OUTPUTS     64
#define CMR_STAMPS      112
#define CMR_DRAIN       136
#define CMR_FCSR        140
#define CMR_GPR         144
#define CMR_DELAY       148
#define CMR_FALL        152
#define CMR_IPRE        156
#define CMR_IPOST       176
#define CMR_DPRE        196
#define CMR_DPOST       200
#define CMR_COUNT       204
#define CMR_INITIAL     208
#define CMR_LIVE_BYTES  216

#define CMR_POISON_HI   0x401d0000
#define CMR_POISON_LO   0x3f012345

#endif
