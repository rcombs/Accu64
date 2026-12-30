#ifndef ACCU64_SYSAD_SP_RESIDENT_LAYOUT_H
#define ACCU64_SYSAD_SP_RESIDENT_LAYOUT_H

#define SPS_RUNNER       0x801a6000
#define SPS_BODY_OFFSET  0x500
#define SPS_BODY_BYTES   0xa0
#define SPS_DMEM         0xa4000500
#define SPS_IMEM         0xa4001500
#define SPS_BANK_AGE     128
#define SPS_PIF_DATA     0xbfc007c0
#define SPS_SERIAL_AGE   16
#define SPS_SERIAL_SLOT  76
#define SPS_SERIAL_CYCLE 96

#define SPS_ORIGIN       0
#define SPS_PHASE        4
#define SPS_BODY_PC      8
#define SPS_SINK         12
#define SPS_STORE_WORD   16
#define SPS_READ_ADDR    20
#define SPS_PRIME_ADDR   24
#define SPS_BANK         28
#define SPS_OPEN         44
#define SPS_CLOSE        56
#define SPS_PRIMED       68
#define SPS_VALUES       72
#define SPS_MARKER       80
#define SPS_TAGS         84
#define SPS_DONE         88
#define SPS_AGE          92
#define SPS_REFERENCE    96
#define SPS_FOLLOWUP     108
#define SPS_FOLLOW_WORD  120
#define SPS_PROBE_DELAY  124
#define SPS_PROBE_RESUME 128
#define SPS_PROBE_STAMP  132
#define SPS_PROBE_CODE   0x801a6800
#define SPS_PROBE_BYTES  0x200
#define SPS_ROUTE_TARGET 144
#define SPS_ROUTE_PREFIX 148
#define SPS_ROUTE_BRANCH 0x20
#define SPS_ROUTE_BODY   0x40
#define SPS_ROUTE_QUIET  2048
#define SPS_MARK         0x6f13

#endif
