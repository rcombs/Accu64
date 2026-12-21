#include "screen.h"

enum { PI_DRAM = 0, PI_CART = 1, PI_WRITE = 3, PI_STATUS = 4 };
enum { PI_BUSY = 3, PI_ERROR = 4, PI_ACK = 2 };

extern const char memtest64_image[];
static volatile uint32_t *const pi = (void *)0xa4600000;

struct range {
    uint32_t begin, end;
};

static uint64_t pattern_at(enum memtest64_pattern pattern, uint32_t addr, uint32_t pass)
{
    switch (pattern) {
        case ADDRESS: {
            /* Odd multiplication gives each aligned address a distinct
               signature. Rotate the seed across passes. */
            uint32_t word = (addr >> 3) * 0x9e3779b9u ^ pass * 0x85ebca6bu;
            return (uint64_t)word << 32 | (uint32_t)~word;
        }
        case SOLID:
            return 0;
        case CHECKERBOARD:
            return addr & 8 ? UINT64_C(0x5555555555555555) : UINT64_C(0xaaaaaaaaaaaaaaaa);
        default:
            return UINT64_C(1) << (pass % 64);
    }
}

static void sweep_range(struct memtest64_screen *screen, struct memtest64_state *state,
                        struct range range, enum memtest64_pattern pattern, enum memtest64_sweep sweep)
{
    const bool reverse = sweep == REVERSE_INVERT;
    const bool invert = sweep == FORWARD_INVERT || reverse;
    const uint32_t pass = state->passes;
    uint32_t addr = reverse ? range.end - 8 : range.begin;
    uint32_t words = (range.end - range.begin) / 8;
    while (words) {
        /* Poll the screen between chunks. The RDP only owns memory in
           the active workspace and retires each list before we resume. */
        memtest64_screen_update(screen, state, addr, pattern, sweep, false);
        unsigned chunk = words > 512 ? 512 : words;
        words -= chunk;
        for (; chunk; --chunk) {
            volatile uint64_t *const cell = (void *)(0xa0000000u + addr);
            const uint64_t bits = pattern_at(pattern, addr, pass);
            if (sweep == FILL) {
                *cell = bits;
            } else {
                const uint64_t expected = reverse ? ~bits : bits;
                const uint64_t actual = *cell;
                if (actual != expected) {
                    if (!state->errors) {
                        state->first_address = addr;
                        state->first_pass = pass == UINT32_MAX ? pass : pass + 1;
                        state->first_pattern = pattern;
                        state->first_expected = expected;
                        state->first_actual = actual;
                    }
                    if (state->errors != UINT32_MAX)
                        ++state->errors;
                }
                if (invert)
                    *cell = ~expected;
            }
            addr += reverse ? -8 : 8;
        }
    }
}

static bool pi_idle(void)
{
    const uint32_t start = memtest64_count();
    do {
        if (!(pi[PI_STATUS] & PI_BUSY))
            return !(pi[PI_STATUS] & PI_ERROR);
    } while (memtest64_count() - start < 5000000u);
    return false;
}

static bool load_peer(uint32_t dest, uint32_t rom)
{
    if (!pi_idle())
        return false;
    pi[PI_DRAM] = dest & 0x1fffffffu;
    pi[PI_CART] = rom;
    pi[PI_WRITE] = MEMTEST64_IMAGE_BYTES - 1;
    memtest64_sync();
    if (!pi_idle())
        return false;
    pi[PI_STATUS] = PI_ACK;
    for (uint32_t p = dest; p < dest + MEMTEST64_IMAGE_BYTES; p += 32)
        __asm__ volatile("cache 0x10, 0(%0)" :: "r"(p) : "memory"); /* Hit Invalidate I */
    memtest64_sync();
    return *(volatile const uint32_t *)(dest | 0x20000000u) == MEMTEST64_MAGIC;
}

_Noreturn void memtest64_run(const struct memtest64_state *previous)
{
    struct memtest64_state state = *previous;
    const bool low = (uintptr_t)memtest64_image == MEMTEST64_LOW;
    const uint32_t low_begin = MEMTEST64_LOW & 0x1fffffffu;
    const uint32_t low_end = low_begin + MEMTEST64_WORK_BYTES;
    const struct range ranges[] = {
        low ? (struct range){0, low_begin} : (struct range){low_begin, low_end},
        {low_end, state.ram_bytes},
    };
    const unsigned range_count = low ? 2 : 1;
    struct memtest64_screen screen = {.base = (uintptr_t)memtest64_image & 0x1fffffffu};
    memtest64_screen_update(&screen, &state, ranges[0].begin, ADDRESS, FILL, true);
    for (enum memtest64_pattern pattern = 0; pattern < PATTERN_COUNT; ++pattern) {
        for (enum memtest64_sweep sweep = FILL; sweep <= VERIFY; ++sweep) {
            for (unsigned i = 0; i < range_count; ++i) {
                const unsigned r = sweep == REVERSE_INVERT ? range_count - i - 1 : i;
                sweep_range(&screen, &state, ranges[r], pattern, sweep);
            }
            memtest64_sync();
        }
    }
    if (!low && state.passes != UINT32_MAX)
        ++state.passes;
    const uint32_t next = low ? MEMTEST64_HIGH : MEMTEST64_LOW;
    if (load_peer(next, low ? MEMTEST64_ROM_HIGH : MEMTEST64_ROM_LOW)) {
        ((memtest64_entry_fn)(next + MEMTEST64_ENTRY))(&state);
        __builtin_unreachable();
    }
    memtest64_screen_stop(&screen, &state, "Overlay load failed");
}
