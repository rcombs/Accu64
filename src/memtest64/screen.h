#ifndef ACCU64_MEMTEST64_SCREEN_H
#define ACCU64_MEMTEST64_SCREEN_H

#include "../memtest64.h"

#include <stdbool.h>

enum memtest64_pattern { ADDRESS, SOLID, CHECKERBOARD, WALKING_BIT, PATTERN_COUNT };
enum memtest64_sweep { FILL, FORWARD_INVERT, REVERSE_INVERT, VERIFY };

struct memtest64_screen {
    uint32_t base, front, pending, last_frame;
};

void memtest64_screen_update(struct memtest64_screen *, struct memtest64_state *,
                            uint32_t addr, enum memtest64_pattern, enum memtest64_sweep,
                            bool first_frame);
_Noreturn void memtest64_screen_stop(struct memtest64_screen *, struct memtest64_state *,
                                    const char *error);

static inline uint32_t memtest64_count(void)
{
    uint32_t value;
    __asm__ volatile("mfc0 %0, $9" : "=r"(value));
    return value;
}

static inline void memtest64_sync(void)
{
    __asm__ volatile("sync" ::: "memory");
}

#endif
