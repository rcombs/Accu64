#ifndef ACCU_CACHED_LD_RETURN_LAYOUT_H
#define ACCU_CACHED_LD_RETURN_LAYOUT_H

#define CLR_HANDLER     0x801a4400
#define CLR_RUNNER      0x801a6000
#define CLR_FRAME       0x801b0800
#define CLR_WITNESS     0x801b1000
#define CLR_LIVE        0x801b1c00
#define CLR_REGS        16
#define CLR_FRAME_BYTES (16 * CLR_REGS)
#define CLR_ORIGINAL    0x5200
#define CLR_REPLACED    0x6300

#define CLR_ENTRY       24
#define CLR_SAVED       28
#define CLR_TAIL        32
#define CLR_ERET        36
#define CLR_RESUME      40
#define CLR_CAUSE       44
#define CLR_EPC         48
#define CLR_ENTRY_SR    52
#define CLR_EXIT_SR     56
#define CLR_RETURN_EPC  60
#define CLR_LIVE_BYTES  64

#define CRS_PRE_RETURN  64
#define CRS_ORIGIN      68
#define CRS_PHASE       72
#define CRS_LIVE_BYTES  80

#endif
