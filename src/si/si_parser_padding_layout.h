#ifndef ACCU64_SI_PARSER_PADDING_LAYOUT_H
#define ACCU64_SI_PARSER_PADDING_LAYOUT_H

#include "si_idle_read_layout.h"

#define PPC_START 96
#define PPC_EARLY 128
#define PPC_SETTLED 24576
#define PPC_REF 0
#define PPC_WR 12
#define PPC_BUSY 24
#define PPC_IRQ 32
#define PPC_READY 40
#define PPC_OPEN 52
#define PPC_CLOSE 64
#define PPC_GUARD_VALUE 76
#define PPC_READ_VALUE 80
#define PPC_WR_STATUS 84
#define PPC_WR_MI 88
#define PPC_TRACE_BYTES 92

#endif
