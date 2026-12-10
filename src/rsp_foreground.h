#ifndef ACCU64_RSP_FOREGROUND_H
#define ACCU64_RSP_FOREGROUND_H

#include "rdram_fixtures.h"

#define FG_CODE_OFFSET 0x08000
#define FG_CODE_BYTES 0x400
#define FG_RING_OFFSET 0x10000
#define FG_RING_BYTES 0x2010
#define FG_RING_ALIAS 0x2000
#define FG_ITERATIONS 8192
#define FG_TAP_MI 4
#define FG_RELEASE 0x32d

#define FG_EDGE_LO 0
#define FG_EDGE_HI 4
#define FG_STOP 8
#define FG_RELEASE_LO 12
#define FG_RELEASE_HI 16
#define FG_TAP_LO 20
#define FG_TAP_HI 24
#define FG_VALUE 28
#define FG_BLOCKS 32
#define FG_SUM 36
#define FG_POLLS 40
#define FG_POLL_BITS 44

#endif
