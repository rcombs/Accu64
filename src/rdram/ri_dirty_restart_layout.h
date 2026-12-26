#ifndef ACCU64_RI_DIRTY_RESTART_LAYOUT_H
#define ACCU64_RI_DIRTY_RESTART_LAYOUT_H

#define DSR_FORWARD     5
#define DSR_REVERSE     6
#define DSR_LADDER_FORWARD 7
#define DSR_LADDER_REVERSE 8
#define DSR_ADMIT_FORWARD 9
#define DSR_ADMIT_REVERSE 10
#define DSR_PAIR_FORWARD 11
#define DSR_PAIR_REVERSE 12
#define DSR_LATE_FORWARD 13
#define DSR_LATE_REVERSE 14
#define DSR_SPACE_FORWARD 15
#define DSR_SPACE_REVERSE 16
#define DSR_PEN_FORWARD 17
#define DSR_PEN_REVERSE 18
#define DSR_MIX_FORWARD 19
#define DSR_MIX_REVERSE 20
#define DSR_GRID_FORWARD 21
#define DSR_GRID_REVERSE 22
#define DSR_STREAM_FORWARD 23
#define DSR_STREAM_REVERSE 24
#define DSR_CLOCK_FORWARD 27
#define DSR_CLOCK_REVERSE 28
#define DSR_BANK_PERIOD 1972
#define DSR_ADMIT_PREFIX 15
#define DSR_ADMIT_WAIT   24
#define DSR_SPACE_TOTAL  48
#define DSR_SPACE_ROW    0x2000
#define DSR_SPACE_OFFER_BASE 16
#define DSR_SPACE_SW_CLOCK   2
/* Advance the gate by (48 runway + 18 setup) CPU clocks, in Count ticks. */
#define DSR_SPACE_GATE_SHIFT 33
#define DSR_CODE        0x801a6000
#define DSR_CODE_BYTES  0x800
#define DSR_RESTART_OFF 0x700
#define DSR_RESTART     (DSR_CODE + DSR_RESTART_OFF)
#define DSR_VICTIM      0x801b6000
#define DSR_TARGET      0x801b8400
#define DSR_CACHE       0x2000
#define DSR_STREAM_VICTIM (DSR_TARGET - DSR_CACHE)
#define DSR_STREAM_LINES 24
#define DSR_STREAM_CLEAN_PREFIX 8
#define DSR_STREAM_BYTES (16 * DSR_STREAM_LINES)
#define DSR_STREAM_QUIET 192
#define DSR_BIAS        0x400
#define DSR_TERMINAL_VICTIM (DSR_VICTIM + DSR_BIAS + 16 * DSR_ADMIT_PREFIX)
#define DSR_PEN_TARGET  (DSR_TARGET + 16 * (DSR_ADMIT_PREFIX - 1))
#define DSR_PEN_VICTIM  (DSR_PEN_TARGET - DSR_CACHE)
#define DSR_PEN_REMOTE  0x802384e0
#define DSR_PEN_ROUTE_CLOCKS 12
#define DSR_MIX_PREFIX   (DSR_ADMIT_PREFIX - 1)
#define DSR_MIX_DIRTY_PEN   1
#define DSR_MIX_DIRTY_FINAL 2
#define DSR_PREFIX      16
#define DSR_MARK        0x136a548b
#define DSR_DIRTY       0x426d3189
#define DSR_SEED        0x57a31c2d

#define DSR_LEAD        0
#define DSR_TAIL        4
#define DSR_VSTATE      8
#define DSR_PRE         12
#define DSR_OPEN        24
#define DSR_CUT         36
#define DSR_CLOSE       48
#define DSR_POST        60
#define DSR_NEXT        72
#define DSR_ITAGS       84
#define DSR_DTAGS       92
#define DSR_WORDS       100
#define DSR_DONE        112
#define DSR_SAVED       120
#define DSR_TRACE_BYTES 116
#define DSR_LIMIT       200
#define DSR_DWELL       204
#define DSR_SPACE_OFFER 208
#define DSR_SPACE_SHIFT 212
#define DSR_PEN_PRIME   216
#define DSR_PEN_TAG     220
#define DSR_WORK_BYTES  224

#define DSR_GRID_EPOCH DSR_SPACE_SHIFT
#define DSR_GRID_VALID DSR_PEN_PRIME

#ifndef __ASSEMBLER__
struct accu_result;
void accu_ri_dirty_restart(struct accu_result *, unsigned);
#endif

#endif
