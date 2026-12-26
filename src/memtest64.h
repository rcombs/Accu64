#ifndef ACCU64_MEMTEST64_H
#define ACCU64_MEMTEST64_H

#define MEMTEST64_LOW         0x801c0000
#define MEMTEST64_HIGH        0x80380000
#define MEMTEST64_WORK_BYTES  0x40000
#define MEMTEST64_IMAGE_BYTES 0x4000
#define MEMTEST64_ENTRY       32
#define MEMTEST64_MAGIC       0x4D543634  /* MT64 */

#ifndef __ASSEMBLER__
#include <stdint.h>

#define MEMTEST64_ROM_LOW  (0x10001000u + MEMTEST64_ROM_OFFSET)
#define MEMTEST64_ROM_HIGH (MEMTEST64_ROM_LOW + MEMTEST64_IMAGE_BYTES)

struct memtest64_state {
    uint32_t ram_bytes;
    uint32_t video_window, renderer_disabled;
    uint32_t passes, errors;
    uint32_t first_address, first_pass, first_pattern;
    uint64_t first_expected, first_actual;
    uint32_t animation_ticks, board_colors[8];
};

typedef void (*memtest64_entry_fn)(const struct memtest64_state *);
#endif

#endif
