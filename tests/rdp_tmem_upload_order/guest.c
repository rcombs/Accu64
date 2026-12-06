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

/* This diagnostic reuses the original submit and COPY geometry. The seed and
 * upload under test retire in separate submissions before the timed COPY. */
#include <string.h>

enum {
    COLD_DOUBLE, SENTINEL_ONLY, OVERWRITE_TILE, OVERWRITE_BLOCK,
    SEEDED_DOUBLE, PADDED_DOUBLE, SYNCED_DOUBLE, PROBES
};
enum { SEEDED = 1, UPLOADED = 2, DRAWN = 4 };
enum { PRIMING_MAGIC = 0x54504d31, STAMP_COUNT = 3 };

static _Alignas(64) uint16_t sentinel[PIXELS * PIXELS];

struct observation {
    uint32_t bytes, flags;
    struct interval fetched, interrupt;
};

struct probe {
    uint32_t stage, guard_errors, source_before[STAMP_COUNT], source_after[STAMP_COUNT];
    struct observation sentinel, upload, draw;
    uint16_t texels[PIXELS * PIXELS];
};

static _Alignas(16) struct {
    uint32_t magic, version, ready, failed, completed, physical[STAMP_COUNT];
    struct probe probes[PROBES];
} report;

_Static_assert(sizeof(struct probe) == 616, "Priming arm layout");
_Static_assert(sizeof report == 4344, "Priming USB packet layout");

static uint16_t sentinel_texel(unsigned index)
{
    /* Give every texel a distinct opaque value. This detects both unchanged
     * words and a source/stride permutation that would preserve a flat fill. */
    return 0x2001 | (index << 1);
}

static void load_tile(const void *buffer)
{
    emit(0xfd100000 | (PIXELS - 1), PhysicalAddr(buffer));
    emit(0xf5100800, 7u << 24);  /* Load tile 7, four qwords per row, TMEM zero. */
    emit(0xe6000000, 0);
    emit(0xf4000000, (7u << 24) | xy(15, 15));
}

static void single_upload(bool block, const uint16_t *buffer)
{
    words = 0;
    emit(0xe7000000, 0);
    emit(0xef000000, 0);
    if (block) {
        texture_source(0, 0);
        load_block(true);
    } else {
        load_tile(buffer);
    }
    emit(0xe9000000, 0);
}

static void guarded_double(bool synchronize)
{
    prime();
    /* Insert a slot after the first LoadBlock, before changing tile 7 or the
     * texture source. The NOP and PipeSync lists differ in this word only. */
    const unsigned middle = 12;
    memmove(commands + middle + 2, commands + middle, (words - middle) * sizeof *commands);
    commands[middle] = synchronize ? 0xe7000000 : 0;
    commands[middle + 1] = 0;
    words += 2;
}

static bool measure_submission(struct observation *sample, bool timed)
{
    struct trial r = {0};
    const bool done = submit(&r, timed);
    *sample = (struct observation){r.length, r.flags, r.fetched, r.interrupt};
    return done;
}

static void inspect_sources(uint32_t *mismatches)
{
    const volatile uint16_t *const seed = UncachedAddr(source[0]);
    const volatile uint16_t *const adjacent = UncachedAddr(source[1]);
    const volatile uint16_t *const tagged = UncachedAddr(sentinel);
    for (unsigned i = 0; i < PIXELS * PIXELS; ++i) {
        mismatches[0] += seed[i] != before;
        mismatches[1] += adjacent[i] != after;
        mismatches[2] += tagged[i] != sentinel_texel(i);
    }
}

static unsigned probe(unsigned arm, struct probe *r)
{
    inspect_sources(r->source_before);
    if (arm != COLD_DOUBLE) {
        single_upload(false, sentinel);
        if (!measure_submission(&r->sentinel, false))
            return BAD_PRIME;
        r->stage |= SEEDED;
    }

    switch (arm) {
    case COLD_DOUBLE:
    case SEEDED_DOUBLE:
        prime();
        break;
    case PADDED_DOUBLE:
    case SYNCED_DOUBLE:
        guarded_double(arm == SYNCED_DOUBLE);
        break;
    case OVERWRITE_TILE:
        single_upload(false, source[0]);
        break;
    case OVERWRITE_BLOCK:
        single_upload(true, source[0]);
        break;
    default:
        break;
    }
    if (arm != SENTINEL_ONLY) {
        if (!measure_submission(&r->upload, false))
            return BAD_PRIME;
        r->stage |= UPLOADED;
    }

    volatile uint16_t *const pixels = UncachedAddr(frame);
    for (unsigned i = 0; i < WIDTH * HEIGHT; ++i)
        pixels[i] = guard;
    timed_list(0);  /* Exact original COPY list; its LoadBlocks are NOPs. */
    if (!measure_submission(&r->draw, true))
        return BAD_SERVICE;
    r->stage |= DRAWN;
    for (unsigned i = 0; i < WIDTH * HEIGHT; ++i) {
        const unsigned x = i % WIDTH - 4, y = i / WIDTH - 2;
        const uint16_t actual = pixels[i];
        if (x < PIXELS && y < PIXELS)
            r->texels[y * PIXELS + x] = actual;
        else
            r->guard_errors += actual != guard;
    }
    inspect_sources(r->source_after);
    return 0;
}

int main(void)
{
    report.magic = PRIMING_MAGIC;
    report.version = 1;
    report.physical[0] = PhysicalAddr(source[0]);
    report.physical[1] = PhysicalAddr(source[1]);
    report.physical[2] = PhysicalAddr(sentinel);
    disable_interrupts();
    if (get_tv_type() != TV_NTSC || (*sp & 0xd) != 1 || (*mi & (MI_SP | MI_DP)) ||
        (dpc[STATUS] & 0x742) || (*pi & 3) || (*si & 3) || ai[1] || (ai[3] & 0x80000000u)) {
        report.failed = BAD_ENTRY;
    } else {
        const uint32_t hstart = vi[9];
        vi[9] = 0;
        ai[2] = 0;
        dpc[STATUS] = 0x15;
        for (unsigned i = 0; i < PIXELS * PIXELS; ++i) {
            source[0][i] = before;
            source[1][i] = after;
            sentinel[i] = sentinel_texel(i);
        }
        data_cache_hit_writeback(source, sizeof source);
        data_cache_hit_writeback(sentinel, sizeof sentinel);
        sync_bus();
        for (unsigned arm = 0; arm < PROBES && !report.failed; ++arm) {
            report.failed = probe(arm, &report.probes[arm]);
            if (!report.failed)
                report.completed++;
        }
        vi[9] = hstart;
        sync_bus();
    }
    data_cache_hit_writeback(&report, sizeof report);
    report.ready = 1;
    data_cache_hit_writeback(&report, 16);
    enable_interrupts();
    if (usb_initialize())
        usb_write(DATATYPE_RAWBINARY, &report, sizeof report);
    for (;;) {}
}
