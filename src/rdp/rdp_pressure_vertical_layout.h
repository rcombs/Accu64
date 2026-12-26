#ifndef ACCU64_RDP_PRESSURE_VERTICAL_LAYOUT_H
#define ACCU64_RDP_PRESSURE_VERTICAL_LAYOUT_H

#include "rdp_cache_pressure_layout.h"

#define VP_CODE_BYTES       0x900
#define VP_LIVE_BYTES       (176 + VP_CUTS * 44)
#define VP_EARLY_BEAM       192
#define VP_LATE_BEAM        436
#define VP_GROUPS           512
#define VP_GROUP_PERIOD     192
#define VP_FIRST_AGE        20480
#define VP_CUTS             10
#define VP_ENDPOINT_STEP    256
#define VP_IRQ_MAX_WIDTH    (VP_ENDPOINT_STEP + 32)
#define VP_FINE_GROUPS       4
#define VP_FINE_LEAD        40
#define VP_TIMEOUT          960000
#define VP_V_END            0x1ff

#define VP_START            0
#define VP_END              4
#define VP_LINE             8
#define VP_I0               12
#define VP_I1               16
#define VP_D0               20
#define VP_D1               24
#define VP_SINK             28
#define VP_DIRTY            32
#define VP_SAVED_LO         36
#define VP_SAVED_HI         40
#define VP_PRE_TAGS         44
#define VP_POST_TAGS        60
#define VP_BACKING          76
#define VP_LAST_I           84
#define VP_LAST_D           88
#define VP_PREVIOUS         92
#define VP_BEAM             96
#define VP_BEAM_LO          100
#define VP_BEAM_HI          104
#define VP_OFFER_LO         108
#define VP_OFFER_HI         112
#define VP_FIRST_OPEN       116
#define VP_FIRST_CLOSE      120
#define VP_LAST_OPEN        124
#define VP_LAST_CLOSE       128
#define VP_COMPLETED        132
#define VP_DATA_ERRORS      136
#define VP_LATE_GROUPS      140
#define VP_CURSOR_EDGE      144
#define VP_MI_EDGE          160
#define VP_TAPS             176

/* In each edge: last-clear opening, first-positive opening and close, beam. */
#define VE_CLEAR            0
#define VE_OPEN             4
#define VE_CLOSE            8
#define VE_BEAM             12

#endif
