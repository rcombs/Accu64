#define FIXTURE_BUFFER(name) ACCU_PROBE_BUFFER(name)
#define FIXTURE_CLEAR(name) ACCU_PROBE_CLEAR_BUFFERS(name)

#include "probe_devices.h"
#include "probe_capture.h"
#include "rdram_fixtures.h"

#include <rdk.h>
#include <stdint.h>

enum {
    MAGIC = 0x4c543431, WIDTH = 128, HEIGHT = 64, BURST = 48, HISTORY = 48,
    PREFIX_COUNT = 512, HOLD_COUNT = 3750000, POLL_COUNT = 96, CLAIM_LIMIT = 0x200000,
};
enum { ST, ED, CUR, STATUS, CLOCK, BUFFER_BUSY, PIPE_BUSY, TMEM };
enum { BEGIN, MAIN, SUCCESSOR, WINDOWS };
enum { ACCEPTED_END, AFTER_LOAD, AFTER_BURST, TERMINAL, RAW_DP, EVENTS };

static volatile uint32_t *const dp = (void *)0xa4100000u;
static volatile uint32_t *const mi_mode = (void *)0xa4300000u;
static volatile const uint32_t *const mi = (void *)0xa4300008u;
static volatile uint32_t *const vi = (void *)0xa4400000u, *const ai = (void *)0xa4500000u;
static volatile const uint32_t *const sp = (void *)0xa4040010u;
static volatile const uint32_t *const pi = (void *)0xa4600010u, *const si = (void *)0xa4800018u;

static const uint32_t guard = 0xb4e83c61, sentinel = 0x18c718c7;
static const uint32_t red = 0xf801f801, green = 0x07c107c1, blue = 0x003f003f, yellow = 0xffc1ffc1;
static _Alignas(64) uint32_t color[WIDTH * HEIGHT / 2 + 32] FIXTURE_BUFFER(PROBE_WORKSPACE);
static _Alignas(64) uint32_t texture[144], commands[256], successor[16] FIXTURE_BUFFER(PROBE_WORKSPACE);
static unsigned used;

struct sample {
    uint32_t lo, hi, start, end, current, status, mi, clock, buffer_busy, pipe_busy, tmem;
};

struct event {
    uint32_t previous;
    struct sample sample;
};

struct window {
    uint32_t offer_lo, offer_hi, kept, changes;
    struct event event[EVENTS];
    struct sample first, last, history[HISTORY];
};

struct pixels {
    uint32_t prefix, burst, tail, successor, outside, guards;
};

struct rdp_loadtile_width_report {
    uint32_t magic, version, ready, failed, test_case, tv, completed, origin,
             list, prefix_end, load, burst_end, list_end, next, next_end, tex, framebuffer,
             entry_sp, entry_dp, entry_mi, entry_ai_status, entry_ai_len, entry_pi, entry_si,
             old_ack, next_ack, source_mismatches, width, burst_repeats, settling_count;
    struct sample before;
    struct pixels pixels[WINDOWS];
    struct window window[WINDOWS];
};
#define report (*(struct rdp_loadtile_width_report *)ACCU_SCRATCH(probe_packet))
_Static_assert(sizeof report <= ACCU_probe_packet_BYTES, "Probe packet scratch capacity");
_Static_assert(sizeof(struct sample) == 44 && sizeof(struct window) == 2456, "Sample layout");
_Static_assert(sizeof report == 7604, "Packet layout");

static uint32_t bus(const void *pointer)
{
    return PhysicalAddr(pointer);
}

static void sync_bus(void)
{
    __asm__ volatile("sync" ::: "memory");
}

static void packet(uint32_t hi, uint32_t lo)
{
    commands[used++] = hi;
    commands[used++] = lo;
}

static uint32_t xy(unsigned x, unsigned y)
{
    return (x * 4 << 12) | y * 4;
}

static void fill(unsigned x0, unsigned y0, unsigned x1, unsigned y1)
{
    packet(0xf6000000u | xy(x1, y1), xy(x0, y0));
}

static void set_fill(uint32_t c)
{
    packet(0xe7000000, 0); /* PipeSync */
    packet(0xef300000, 0); /* FILL cycle */
    packet(0xf7000000, c);
}

static uint32_t texture_word(unsigned i)
{
    return 0x40d391ab ^ (i * 0x0353ab21u);
}

static void load_tile(void)
{
    const bool four_bit = PROBE_CASE & 2;
    const uint32_t texel_size = four_bit ? 0 : 0x00100000;
    packet(0xe7000000, 0);
    packet(0xef000000, 0); /* Same one-cycle state before either load. */
    packet(0xfd000000u | texel_size | 63, bus(texture + 8));
    packet(0xf5000200u | texel_size, 0); /* Tile 0, one TMEM qword per row. */
    packet(0xe6000000, 0); /* LoadSync */
    report.load = bus(commands + used);
    packet(0xf4000000, xy(3, 3)); /* LoadTile, four columns and four rows. */
}

static void prepare(void)
{
    used = 0;
    volatile uint32_t *const f = UncachedAddr(color);
    for (unsigned i = 0; i < sizeof color / sizeof *color; ++i)
        f[i] = (i < 16 || i >= 16 + WIDTH * HEIGHT / 2) ? guard : sentinel;
    for (unsigned i = 0; i < sizeof texture / sizeof *texture; ++i)
        texture[i] = texture_word(i);

    packet(0xff100000u | (WIDTH - 1), bus(color + 16));
    packet(0xed000000, xy(WIDTH, HEIGHT));
    set_fill(red);
    fill(2, 2, 7, 4);
    report.prefix_end = bus(commands + used);

    const bool load_after = PROBE_CASE & 1;
    if (!load_after)
        load_tile();
    set_fill(green);
    for (unsigned i = 0; i < BURST; ++i) {
        packet(0xe7000000, 0);
        fill(8, 12, 119, 49);
    }
    report.burst_end = bus(commands + used);

    if (load_after)
        load_tile();
    set_fill(blue);
    fill(16, 2, 21, 4);
    packet(0xe9000000, 0);
    report.list_end = bus(commands + used);

    const uint32_t next[] = {
        0xe7000000, 0,
        0xff100000u | (WIDTH - 1), bus(color + 16),
        0xed000000, xy(WIDTH, HEIGHT),
        0xef300000, 0,
        0xf7000000, yellow,
        0xf6000000u | xy(37, 4), xy(32, 2),
        0xe9000000, 0,
    };

    memcpy(successor, next, sizeof next);
    report.next_end = bus(successor) + sizeof next;

    data_cache_hit_writeback(texture, sizeof texture);
    data_cache_hit_writeback(commands, sizeof commands);
    data_cache_hit_writeback(successor, sizeof successor);
    sync_bus();
}

static void sample(struct sample *s)
{
    s->lo = TICKS_READ() - report.origin;
    s->start = dp[ST];
    s->end = dp[ED];
    s->current = dp[CUR];
    s->status = dp[STATUS];
    s->mi = *mi;
    s->clock = dp[CLOCK];
    s->buffer_busy = dp[BUFFER_BUSY];
    s->pipe_busy = dp[PIPE_BUSY];
    s->tmem = dp[TMEM];
    s->hi = TICKS_READ() - report.origin;
}

static void record(struct event *event, const struct sample *s, uint32_t previous)
{
    if (!event->sample.hi)
        *event = (struct event){previous, *s};
}

static bool changed(const struct sample *a, const struct sample *b)
{
    return a->start != b->start || a->end != b->end || a->current != b->current ||
           a->status != b->status || a->mi != b->mi;
}

static void observe(struct window *w, uint32_t lower, uint32_t end, uint32_t duration)
{
    uint32_t previous = w->offer_lo;
    struct sample s;
    do {
        sample(&s);
        if (!w->first.hi)
            w->first = s;
        if (changed(&s, &w->last) || !w->last.hi) {
            ++w->changes;
            if (w->kept < HISTORY)
                w->history[w->kept++] = s;
        }

        if (s.end == end)
            record(&w->event[ACCEPTED_END], &s, previous);
        if (lower <= s.current && s.current <= end) {
            if (lower == report.list && s.current >= report.load + 8)
                record(&w->event[AFTER_LOAD], &s, previous);
            if (lower == report.list && s.current >= report.burst_end)
                record(&w->event[AFTER_BURST], &s, previous);
            if (s.current == end)
                record(&w->event[TERMINAL], &s, previous);
        }

        if (s.mi & 0x20)
            record(&w->event[RAW_DP], &s, previous);
        w->last = s;
        previous = s.lo;
        while (TICKS_READ() - report.origin - s.hi < POLL_COUNT) {}
    } while (s.hi - w->offer_hi < duration);
}

static void submit(unsigned index, uint32_t start, uint32_t end, uint32_t duration)
{
    struct window *const w = &report.window[index];
    if (index != MAIN) {
        dp[ST] = start;
        sync_bus();
    }
    w->offer_lo = TICKS_READ() - report.origin;
    dp[ED] = end;
    sync_bus();
    w->offer_hi = TICKS_READ() - report.origin;
    observe(w, start, end, duration);
    ++report.completed;
}

static void pixels(unsigned index)
{
    volatile const uint32_t *const f = UncachedAddr(color);
    volatile const uint32_t *const image = f + 16;
    struct pixels *const p = &report.pixels[index];
    p->prefix = image[3 * WIDTH / 2 + 2];
    p->burst = image[24 * WIDTH / 2 + 13];
    p->tail = image[3 * WIDTH / 2 + 9];
    p->successor = image[3 * WIDTH / 2 + 17];
    p->outside = image[WIDTH * HEIGHT / 2 - 1];

    for (unsigned i = 0; i < 16; ++i) {
        p->guards += f[i] != guard;
        p->guards += f[16 + WIDTH * HEIGHT / 2 + i] != guard;
    }
}

static uint32_t ack(void)
{
    *mi_mode = 0x800;
    sync_bus();
    return *mi;
}

static bool quiet_ai(void)
{
    ai[2] = 1;
    const uint32_t begin = TICKS_READ();
    while (ai[1] || (ai[3] & 0xc0000000u))
        if (TICKS_READ() - begin >= CLAIM_LIMIT)
            return false;
    ai[3] = 0;
    ai[2] = 0;
    return true;
}

/* Verify the evidence for the requested width. A clipped or truncated load would
 * reduce the work as well as changing the texture contents. */
static bool valid_width_witnesses(void)
{
    const struct window *prefix = &report.window[BEGIN], *main = &report.window[MAIN];
    if (report.completed != WINDOWS || prefix->event[RAW_DP].sample.hi ||
        !prefix->event[TERMINAL].sample.hi || !main->event[AFTER_LOAD].sample.hi ||
        !main->event[AFTER_BURST].sample.hi)
        return false;
    for (unsigned i = MAIN; i < WINDOWS; ++i) {
        const struct window *w = &report.window[i];

        const uint32_t start = i == MAIN ? report.list : report.next;
        const uint32_t end = i == MAIN ? report.list_end : report.next_end;
        if (!w->event[ACCEPTED_END].sample.hi || !w->event[TERMINAL].sample.hi ||
            !w->event[RAW_DP].sample.hi || w->last.start != start || w->last.end != end ||
            w->last.current != end || (w->last.status & 0x742) || !(w->last.mi & 0x20))
            return false;
    }
    const struct pixels *p = &report.pixels[MAIN];
    return p->prefix == red && p->burst == green && p->tail == blue &&
           p->successor == sentinel && report.pixels[SUCCESSOR].successor == yellow;
}

static void test(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_rdp_video(result))
        return;
    FIXTURE_CLEAR(PROBE_WORKSPACE);

    memset(&report, 0, sizeof report);
    report.magic = MAGIC;
    report.version = 1;
    report.test_case = PROBE_CASE;
    report.tv = get_tv_type();
    report.list = bus(commands);
    report.next = bus(successor);
    report.tex = bus(texture + 8);
    report.framebuffer = bus(color + 16);
    report.width = 64;
    report.burst_repeats = BURST;
    report.settling_count = HOLD_COUNT;
    report.entry_sp = *sp;
    report.entry_dp = dp[STATUS];
    report.entry_mi = *mi;
    report.entry_ai_status = ai[3];
    report.entry_ai_len = ai[1];
    report.entry_pi = *pi;
    report.entry_si = *si;

    if (report.tv != TV_NTSC || (report.entry_sp & 0xd) != 1 || (report.entry_dp & 0x740) ||
        (report.entry_mi & 0x21) || report.entry_ai_len || (report.entry_ai_status & 0x80000000u) ||
        (report.entry_pi & 3) || (report.entry_si & 3)) {
        report.failed = 1;
    } else {
        C0_WRITE_STATUS(C0_STATUS() & ~1u);
        const uint32_t old_vi_control = vi[0];
        if (!quiet_ai()) {
            report.failed = 2;
        } else {
            vi[0] = 0;
            dp[STATUS] = 0x15;
            sync_bus();
            prepare();
            report.origin = TICKS_READ();
            sample(&report.before);
            submit(BEGIN, report.list, report.prefix_end, PREFIX_COUNT);
            pixels(BEGIN);
            submit(MAIN, report.list, report.list_end, HOLD_COUNT);
            pixels(MAIN);
            report.old_ack = ack();
            submit(SUCCESSOR, report.next, report.next_end, HOLD_COUNT);
            pixels(SUCCESSOR);
            report.next_ack = ack();
            volatile const uint32_t *const t = UncachedAddr(texture);
            for (unsigned i = 0; i < sizeof texture / sizeof *texture; ++i)
                report.source_mismatches += t[i] != texture_word(i);
            if (report.source_mismatches || (report.old_ack | report.next_ack) & 0x20)
                report.failed = 4;
            for (unsigned i = 0; i < WINDOWS; ++i)
                if (report.pixels[i].guards || report.pixels[i].outside != sentinel)
                    report.failed |= 8;
        }
        vi[0] = old_vi_control;
        sync_bus();
    }

    if (!report.failed && !valid_width_witnesses())
        report.failed = 16;
    data_cache_hit_writeback(&report, sizeof report);
    report.ready = 1;
    data_cache_hit_writeback(&report, 16);
    accu_probe_capture(PROBE_ID, &report, sizeof report);
    accu_exact(result, report.failed, 0);
}
