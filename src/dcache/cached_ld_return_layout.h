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

#define SSR_CACHED      (CLR_RUNNER + 0x480)
#define SSR_IMEM        0xa4001800
#define SSR_SINK        0xa01b0a00
#define SSR_RI          0xa4700010
#define SSR_BANK        0x10000
#define SSR_AGE         480
#define SSR_WAIT        24000
#define SSR_WORD        0x37b5a42e
#define SSR_PRIME       0x71c94be6
#define SSR_DELAY       0x31
#define SSR_ARRIVED     0x83
#define SSR_PAD         48

#define SSR_LO          0
#define SSR_HI          4
#define SSR_PRE         8
#define SSR_POST        12
#define SSR_STAMP       16
#define SSR_ENTRY       40
#define SSR_CAUSE       44
#define SSR_BEFORE_SR   48
#define SSR_AFTER_SR    52
#define SSR_AFTER_EPC   56
#define SSR_FIRST       60
#define SSR_CUT         64
#define SSR_VALUE       68
#define SSR_ROUTE       72
#define SSR_PRIMED      76
#define SSR_TAGS        80
#define SSR_ORIGIN      84
#define SSR_PHASE       88
#define SSR_TRAP_EPC    92
#define SSR_LIVE_BYTES  96

#endif
