#ifndef ACCU64_RDRAM_THREE_CROSSOVER_LAYOUT_H
#define ACCU64_RDRAM_THREE_CROSSOVER_LAYOUT_H

#define TC_ORIGIN 0
#define TC_PRIME 4
#define TC_PROBE 8
#define TC_OBSERVE 12
#define TC_PI_AGE 16
#define TC_SP_AGE 20
#define TC_DP_AGE 24
#define TC_TAP_AGE 28
#define TC_START 32
#define TC_END 36
#define TC_OWNER_END 40
#define TC_DP_HALF 44

#define TC_BANK 0
#define TC_OPEN 12
#define TC_PI 24
#define TC_SP 32
#define TC_DP 40
#define TC_CPU_TAP 48
#define TC_CPU_WORD 56
#define TC_MARKER 60
#define TC_RETIRE 68
#define TC_STATE 76
#define TC_ROW_TAP 92
#define TC_ROW_WORD 100
#define TC_RI_END 104
#define TC_PRIME_WORD 108
#define TC_HALVES 112
#define TC_TRACE_BYTES 128

#define TC_PROBE_AGE 1800
#define TC_RETIRE_AGE 1680
#define TC_BANK_AGE 256

#define JT_SHIFT (48+TC_TRACE_BYTES)
#define JT_BANK_DELAY (JT_SHIFT+4)
#define JT_PRIME_AGE 32
#define JT_OPEN_DELAY 96

#endif
