#ifndef ACCU64_RDRAM_DRAINED_HISTORY_LAYOUT_H
#define ACCU64_RDRAM_DRAINED_HISTORY_LAYOUT_H

/* Offsets from the existing RTX1 trace base. */
#define DC_REGISTER     128
#define DC_FIRST_AGE    132
#define DC_SECOND_AGE   136
#define DC_PI_HALF      140
#define DC_FIRST_TRACE  144
#define DC_SECOND_TRACE 172
#define DC_DRAIN        200
#define DC_LIVE_END     208

#define DC_OPEN         0
#define DC_CLOSE        12
#define DC_VALUE        24

#define DC_DRAIN_DELAY  58

#endif
