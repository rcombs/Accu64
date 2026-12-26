#ifndef ACCU64_SI_PIF_WRITE_CROSSOVER_LAYOUT_H
#define ACCU64_SI_PIF_WRITE_CROSSOVER_LAYOUT_H

#include "si_store_clock_layout.h"

#define PXR_REFERENCE       0
#define PXR_OFFER          12
#define PXR_CLOSE          24
#define PXR_GUARD          36
#define PXR_FIRST_STATUS   40
#define PXR_FIRST_LO       44
#define PXR_IDLE           48
#define PXR_IRQ            56
#define PXR_DONE_STATUS    64
#define PXR_DONE_MI        68
#define PXR_BANK           72
#define PXR_TARGET         84
#define PXR_OTHER          88
#define PXR_START          92
#define PXR_STEPS          96
#define PXR_MASK          100
#define PXR_RECOVERY      104
#define PXR_TRACE_BYTES   172

#define PXR_PREFIX 0x200
#define PXR_IMAGE_BYTES 0x800
#define PXR_OFF_GRID 2
#define PXR_LIMIT  2048
#define PXS_LIMIT  12288
/* 3094 NTSC VI clocks per refresh opportunity. Use sixths of Count
   so a long guard acquisition does not accumulate truncation. */
#define PXR_BANK_PERIOD 17875
#define PXR_BANK_SCALE 6
#define PXR_BANK_MARGIN 192

/* Before a PXS1 offer, these recovery slots carry the alternate
   guard plan. The dependent recovery train overwrites them. */
#define PXS_ALT_TARGET (PXR_RECOVERY + 4)
#define PXS_ALT_OTHER  (PXR_RECOVERY + 8)
#define PXS_ALT_CLOCKS (PXR_RECOVERY + 12)
#define PXS_PRIMARY_TO_ALT (PXR_RECOVERY + 16)

#endif
