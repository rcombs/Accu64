#include "scratch_code.h"
#include "vi_clock_ratio.h"

enum {
    CLOCK_EARLY = 19, CLOCK_LATE = UINT16_MAX,
    CLOCK_FIELDS = 7, CLOCK_PAIRS = 128, CLOCK_SPAN = 263 * CLOCK_FIELDS,
    CLOCK_EDGES = CLOCK_SPAN + CLOCK_PAIRS,
    ACCU_clock_poll_OFFSET = 0x10000, ACCU_clock_poll_BYTES = 128,
};
extern const uint32_t vi_clock_poll_image[];
ACCU_SCRATCH_CHECK(clock_poll, 128, 32);
ACCU_SCRATCH_BEFORE(clock_poll, probe_packet);

struct clock_edge { uint32_t lo, hi, before, after; };
struct clock_packet {
    uint32_t magic, version, id, flags, completed, fields, pairs, disjoint;
    uint32_t tv, vi_hz, lines, line_clocks;
    uint32_t initial[VI_REGS], final[VI_REGS];
    struct clock_edge edges[CLOCK_EDGES];
};
#define CLOCK_PACKET ((struct clock_packet *)ACCU_SCRATCH(probe_packet))
_Static_assert(sizeof(struct clock_edge) == 16 && offsetof(struct clock_packet, edges) == 160 &&
               sizeof(struct clock_packet) + 64 <= ACCU_probe_packet_BYTES,
               "Clock edge storage");

static void clock_finish(struct accu_result *out)
{
    struct clock_packet *p = CLOCK_PACKET;
    for (unsigned i = 0; i < VI_REGS; ++i)
        if (i != 4 && vi[i] != saved[i])
            p->flags |= LEAP_BAD_RESTORE;
    if (out->kind == ACCU_FAULT)
        return;
    if (p->completed != CLOCK_EDGES)
        p->flags |= LEAP_BAD_EDGE;
    for (unsigned i = 0; i < p->completed; ++i) {
        const struct clock_edge *e = &p->edges[i];
        if (e->before > 524 || e->after != (e->before == 524 ? 0 : e->before + 2) ||
            (i && e->before != p->edges[i - 1].after))
            p->flags |= LEAP_BAD_EDGE;
    }
    if (p->flags) {
        accu_exact(out, p->flags, 0);
    } else {
        /* Every pair spans the same seven whole fields. Intersect all
         * brackets for a constant rate. If the rate changed too much,
         * show the full envelope instead. Never score the rate. */
        uint32_t lo = 0, hi = UINT32_MAX, outer_lo = UINT32_MAX, outer_hi = 0;
        for (unsigned i = 0; i < CLOCK_PAIRS; ++i) {
            const struct clock_edge *a = &p->edges[i], *b = a + CLOCK_SPAN;
            const uint32_t low = b->lo - a->hi - 1;
            const uint32_t high = b->hi - a->lo + 1;
            if (low > lo) lo = low;
            if (high < hi) hi = high;
            if (low < outer_lo) outer_lo = low;
            if (high > outer_hi) outer_hi = high;
        }
        p->disjoint = lo > hi;
        clock_ratio(out, p->vi_hz, CLOCK_FIELDS, p->disjoint ? outer_lo : lo,
                    p->disjoint ? outer_hi : hi);
    }
    data_cache_hit_writeback(p, sizeof *p);
    accu_probe_capture(p->id, p, sizeof *p);
}

static void measure_clock(struct accu_result *out, unsigned id)
{
    const unsigned tv = get_tv_type();
    if (tv != TV_NTSC && tv != TV_PAL) {
        accu_skip(out, ACCU_SKIP_TV_REGION);
        return;
    }
    struct clock_packet *p = CLOCK_PACKET;
    memset(p, 0, sizeof *p);
    p->magic = 0x56435231; /* VCR1 */
    p->version = 2;
    p->id = id;
    p->fields = CLOCK_FIELDS;
    p->pairs = CLOCK_PAIRS;
    p->tv = tv;
    p->vi_hz = tv == TV_PAL ? CLOCK_PAL_HZ : CLOCK_NTSC_HZ;
    p->lines = (LEAP_V + 1) / 2;
    p->line_clocks = LEAP_H + 1;
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    leap_vi_snapshot(saved);
    accu_on_cleanup(restore_video);
    accu_after_cleanup(clock_finish);
    accu_install_code(ACCU_SCRATCH(clock_poll), vi_clock_poll_image, ACCU_clock_poll_BYTES);

    const uint32_t leap = (LEAP_H << 16) | LEAP_H;
    program_video(0);
    vi[0] = LEAP_CONTROL;
    asm volatile("sync" ::: "memory");
    leap_vi_snapshot(p->initial);
    if (!leap_mode_echo(p->initial, LEAP_H, leap)) {
        p->flags |= LEAP_BAD_ECHO;
        return;
    }
    /* Acquire a regular line after programming, independent of inherited phase. */
    struct leap_edge warmup;
    if (!leap_edge_at(&warmup, 16)) {
        p->flags |= LEAP_BAD_EDGE;
        return;
    }
    typedef unsigned (*clock_poll)(struct clock_edge *, unsigned);
    p->completed = ((clock_poll)ACCU_SCRATCH(clock_poll))(p->edges, CLOCK_EDGES);
    leap_vi_snapshot(p->final);
    if (!leap_mode_echo(p->final, LEAP_H, leap))
        p->flags |= LEAP_BAD_ECHO;
}

static void clock_early(struct accu_result *out) { measure_clock(out, CLOCK_EARLY); }
static void clock_late(struct accu_result *out) { measure_clock(out, CLOCK_LATE); }
const struct accu_test_meta accu_meta_vi_clock = {.detail = &clock_detail};
