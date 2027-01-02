#ifndef ACCU64_SP_SHORT_RETURN_LAYOUT_H
#define ACCU64_SP_SHORT_RETURN_LAYOUT_H

#include "memory/pif_zero_fetch_layout.h"

#define SSRT_LINK        108
#define SSRT_CPU_STATUS  112
#define SSRT_TRACE_BYTES 116
#define SSRT_PREFIX      8
#define SSRT_WORDS       (SSRT_PREFIX + 2)
#define SSRT_CACHED      0x300
#define SSRT_SI_ACTIVE   0x1003

#endif
