/* Preserve the source coordinates in the qualified ROM symbol table. */
#line 1 "guest.c"
/* Independently authored libdragon ROM. Draws a synthetic tiled image while
 * varying only the render tile's TMEM address relative to a preceding upload. */
#include <libdragon.h>
#include <stdint.h>
#include <usb.h>

enum { MAGIC = 0x544d4431, PASSES = 4, ARMS = 4, GROUPS = 12,
       PIXELS = 16, WIDTH = 24, HEIGHT = 20, LIMIT = 200000, CUTS = 5 };
enum { START, END, CURRENT, STATUS };
enum { MI_SP = 1, MI_DP = 32, CLEAR_DP = 0x800 };
enum { BAD_ENTRY = 1, BAD_PRIME = 2, BAD_SERVICE = 4, BAD_PIXELS = 8 };

static volatile uint32_t *const dpc = (void *)0xa4100000u, *const mi_mode = (void *)0xa4300000u;
static volatile const uint32_t *const mi = (void *)0xa4300008u, *const sp = (void *)0xa4040010u;
static volatile const uint32_t *const pi = (void *)0xa4600010u, *const si = (void *)0xa4800018u;
static volatile uint32_t *const vi = (void *)0xa4400000u, *const ai = (void *)0xa4500000u;

static _Alignas(64) uint16_t source[2][PIXELS * PIXELS], frame[WIDTH * HEIGHT];
static _Alignas(64) uint32_t commands[2 * (11 + 5 * GROUPS)];
static unsigned words;
static const unsigned cuts[CUTS] = {128, 384, 768, 1536, 3072};
static const uint16_t before = 0x7c1f, after = 0x07c1, guard = 0x13ce;

struct interval {
    uint32_t lo, hi;
};

struct cursor {
    struct interval time;
    uint32_t bytes;
};

struct trial {
    uint32_t length, pixel, flags, remaining, pending, ack;
    struct interval offer, fetched, interrupt;
    struct cursor cuts[CUTS];
};

static void sync_bus(void)
{
    __asm__ volatile("sync" ::: "memory");
}

static uint32_t xy(unsigned x, unsigned y)
{
    return (x * 4 << 12) | y * 4;
}

static void emit(uint32_t high, uint32_t low)
{
    commands[words++] = high;
    commands[words++] = low;
}

static void texture_source(unsigned color, unsigned base)
{
    emit(0xfd100000, PhysicalAddr(source[color]));  /* RGBA16, source width one. */
    emit(0xf5100000 | base, 7u << 24);              /* Load tile used by LoadBlock. */
}

static void load_block(bool real)
{
    emit(0xe6000000, 0);
    /* 256 RGBA16 texels, 4 qwords per line. The NOP has the same length. */
    emit(real ? 0xf3000000 : 0, real ? 0x070ff200 : 0);
}

static void prime(void)
{
    words = 0;
    emit(0xe7000000, 0);
    emit(0xef000000, 0);
    texture_source(0, 0);
    load_block(true);
    texture_source(1, 256);
    load_block(true);
    emit(0xe9000000, 0);
}

static void timed_list(unsigned arm)
{
    const unsigned tile = arm & 1;
    const bool real = arm & 2;
    words = 0;
    emit(0xe7000000, 0);
    emit(0xff100000 | (WIDTH - 1), PhysicalAddr(frame));
    emit(0xed000000, xy(WIDTH, HEIGHT));
    emit(0xef200000, 0);                            /* COPY, RGBA16, Z disabled. */
    /* Configure both tiles. Only TextureRect's selection of tile 0 or 1
     * varies between the paired lists, keeping command setup unchanged. */
    emit(0xf5100800, 0);
    emit(0xf2000000, xy(15, 15));
    emit(0xf5100900, 1u << 24);
    emit(0xf2000000, (1u << 24) | xy(15, 15));
    texture_source(1, 0);                          /* Every real LoadBlock writes region zero. */
    for (unsigned group = 0; group < GROUPS; ++group) {
        emit(0xe7000000, 0);
        load_block(real);
        emit(0xe4000000 | xy(19, 17), (tile << 24) | xy(4, 2));
        emit(0, 0x10000400);                       /* RDP COPY advances four texels per step. */
    }
    emit(0xe9000000, 0);
}

static void watch(struct interval *edge, bool seen, uint32_t earlier, uint32_t origin)
{
    if (!edge->hi) {
        if (seen)
            edge->hi = TICKS_READ() - origin;
        else
            edge->lo = earlier;
    }
}

static bool submit(struct trial *r, bool timed)
{
    const unsigned base = PhysicalAddr(commands);
    const unsigned end = base + 4 * words;
    data_cache_hit_writeback(commands, 4 * words);
    sync_bus();
    dpc[START] = base;
    sync_bus();
    const uint32_t origin = TICKS_READ();
    r->offer.lo = TICKS_READ() - origin;
    dpc[END] = end;
    sync_bus();
    r->offer.hi = TICKS_READ() - origin;
    r->length = end - base;

    unsigned cut = timed ? 0 : CUTS;
    do {
        const uint32_t before_current = TICKS_READ() - origin;
        const unsigned current = dpc[CURRENT];
        const uint32_t after_current = TICKS_READ() - origin;
        if (cut < CUTS && before_current >= r->offer.hi + cuts[cut]) {
            r->cuts[cut].time = (struct interval){before_current, after_current};
            r->cuts[cut++].bytes = current - base;
        }
        watch(&r->fetched, current == end, before_current, origin);
        const uint32_t before_irq = TICKS_READ() - origin;
        watch(&r->interrupt, (*mi & MI_DP) != 0, before_irq, origin);
        if (cut == CUTS && r->fetched.hi && r->interrupt.hi)
            break;
    } while (TICKS_READ() - origin < LIMIT);

    r->flags = dpc[STATUS];
    r->remaining = end - dpc[CURRENT];
    r->pending = *mi;
    *mi_mode = CLEAR_DP;
    sync_bus();
    r->ack = *mi;
    return dpc[END] == end && r->fetched.hi && r->interrupt.hi && !r->remaining &&
           (r->pending & (MI_SP | MI_DP)) == MI_DP && !(r->ack & (MI_SP | MI_DP)) &&
           !(r->flags & 0x742) && (*sp & 0xd) == 1;
}
