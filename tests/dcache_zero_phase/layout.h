#ifndef DCACHE_ZERO_PHASE_LAYOUT_H
#define DCACHE_ZERO_PHASE_LAYOUT_H

#define HALF_LINE 384
#define CACHE_BYTES 8192
#define WINDOW_BYTES 1024
#define LINE_BYTES 16
#define PREFIX_LINES 8
#define OHC_CODE_OFFSET 0x66540
#define OHC_ORIGIN_LOW 0x800c8000
#define OHC_ORIGIN_VICTIM 0x4000
#define OHC_CODE_BYTES 0x800
#define OHC_TIGHT_BYTES 0xb00
#define OHC_RESET_BYTES 0x200
#define OHC_BUSY_AGE 1005
#define OHC_PRECISE_EDGE 0x80000000
/* NTSC H_SYNC=3093 gives roughly 2979 CP0 Count per full scanline. */
#define OHC_LINE_COUNT 2979
#define OHC_RESET_CLEAR 0
#define OHC_RESET_RESTORE 4
#define OHC_RESET_BEFORE 8
#define OHC_RESET_AFTER 12
#define OLD_FILL 0x71946a1d
#define OLD_VICTIM 0x28c6539b
#define VICTIM_TAG 0x93af4705

/* The first word is an input. The remainder is uncached output. */
#define DELAY 0
#define EDGE_LO 4
#define EDGE_HI 8
#define PREVIOUS 12
#define CURRENT 16
#define STORE_START 20
#define FIRST_EIGHT 24
#define STORE_END 28
#define END_BEAM 32
#define END_BEAM_COUNT 36
#define ALIAS_START 40
#define ALIAS_END 44
#define TARGET_START 48
#define TARGET_END 52
#ifdef ZERO_VICTIM
#define FIRST_LINE 56
#define SAMPLE_BYTES 60
#elif defined(ZERO_FIRST_STORE)
#define FIRST_STORE 56
#define SAMPLE_BYTES 60
#elif defined(ZERO_CROSSING)
#define PAUSE_REQUEST 56
#define BEAM_PROBE 60
#define REFRESH_BEFORE 64
#define REFRESH_DURING 68
#define PAUSE_START 76
#define PAUSE_STOP 80
#define OPEN_LO 84
#define OPEN_LINE 88
#define OPEN_HI 92
#define MID_LINE 96
#define MID_HI 100
#define SAMPLE_BYTES 108
/* The existing uncached crossing protocol allows at most 6000 Count.
 * Settle for at least two microseconds before the gate readback. */
#define REFRESH_BIT 0x20000
#define REFRESH_SETTLE 94
#define REFRESH_LEAD 256
#else
#define SAMPLE_BYTES 56
#endif

#endif
