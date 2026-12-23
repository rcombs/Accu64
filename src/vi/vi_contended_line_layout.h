#ifndef ACCU64_VI_CONTENDED_LINE_LAYOUT_H
#define ACCU64_VI_CONTENDED_LINE_LAYOUT_H

/* Sequential scopes reuse the original short-scanout code slot. */
#define VLC_CODE 0x801b5000
#define VLC_CODE_BYTES 768
#define VLC_ONSET 0
#define VLC_ITERATIONS 4
#define VLC_LOADED 8
#define VLC_EDGE158_LO 12
#define VLC_EDGE158_HI 16
#define VLC_EDGE160_LO 20
#define VLC_EDGE160_HI 24
#define VLC_OPEN0 28
#define VLC_OPEN1 32
#define VLC_OPEN2 36
#define VLC_FINISH 40
#define VLC_END 44
#define VLC_BEAM_END 48
#define VLC_COMPLETED 52
#define VLC_BAD_LOAD 56
#define VLC_RI_BEFORE 60
#define VLC_RI_AFTER 64
#define VLC_CONTROL 68
#define VLC_WINDOW 10000

#ifndef __ASSEMBLER__
struct vlc_clock {
    uint32_t onset, iterations, loaded;
    uint32_t edge158[2], edge160[2], open[3], finish, end, beam_end;
    uint32_t completed, bad_load, ri_before, ri_after, control;
};
#endif

#endif
