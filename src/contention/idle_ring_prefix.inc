#include "cpu/count_phase.h"
#include "idle_ring_prefix_layout.h"
#include "rdp/rdp_test.h"

enum {
    IRP_FORWARD = 2, IRP_REVERSE = 3, IRP_LIVE_OFFSET = 0x2000, IRP_MAX_ROWS = 256,
};
enum { IRP_NARROW, IRP_WIDE, IRP_PADDED, IRP_VARIANTS };
enum { IRP_SHORT = 0, IRP_LONG = 1, IRP_NOMINAL_LEAD = 192 };
enum { IRP_STOCK = (1 << IRP_NARROW) | (1 << IRP_WIDE), IRP_ALL = IRP_STOCK | (1 << IRP_PADDED) };

struct irp_transition { struct irr_edge previous, next; };
struct irp_live {
    uint32_t open[3], close[3], final, left, stage, lead, trips, origin;
    struct irr_edge initial;
    uint32_t reserved;
    struct irp_transition pre[IRP_EDGES], post[IRP_EDGES];
};
struct irp_row {
    uint32_t line, variant, loads, clocks, flags;
    struct irp_live sample;
};
struct irp_packet {
    uint32_t magic, version, id, profile, stride, expected, attempted, flags;
    uint32_t ring, code, origin, ri_entry, ri_exit, elapsed;
    struct irr_video entry, restored;
    uint32_t park_line[3], park_before, park_after;
    struct irp_row row[IRP_MAX_ROWS];
};

#define IRP_PACKET (*(struct irp_packet *)ACCU_SCRATCH(probe_packet))

_Static_assert(offsetof(struct irp_live, close) == IRP_CLOSE &&
               offsetof(struct irp_live, stage) == IRP_STAGE &&
               offsetof(struct irp_live, origin) == IRP_ORIGIN &&
               offsetof(struct irp_live, initial) == IRP_INITIAL &&
               offsetof(struct irp_live, pre) == IRP_PRE &&
               offsetof(struct irp_live, post) == IRP_POST &&
               sizeof(struct irp_live) == IRP_LIVE_BYTES && sizeof(struct irp_transition) == IRP_EDGE_BYTES &&
               IRR_CODE_OFFSET + IRP_CODE_BYTES <= IRP_LIVE_OFFSET &&
               IRP_LIVE_OFFSET + IRP_LIVE_BYTES <= POOL_BYTES &&
               offsetof(struct irp_packet, row) == 132 && sizeof(struct irp_row) == 276 &&
               sizeof(struct irp_packet) <= ACCU_probe_packet_BYTES, "Idle ring prefix sampler and packet layout");

extern const uint32_t irp_ring16[], irp_ring16_loop[], irp_ring16_tail[], irp_ring16_return[];
extern const uint32_t irp_ring32[], irp_ring32_loop[], irp_ring32_tail[], irp_ring32_return[];
extern const uint32_t irp_ring_padded[], irp_ring_padded_loop[], irp_ring_padded_tail[], irp_ring_padded_return[];
extern const uint32_t irp_close_image[], irp_close_jump[], irp_close_end[];
typedef void irp_run(struct irp_live *, uintptr_t, void *);

struct irp_image {
    const uint32_t *start, *loop, *tail, *ret;
    unsigned unroll, pad;
};
static const struct irp_image irp_images[IRP_VARIANTS] = {
    {irp_ring16, irp_ring16_loop, irp_ring16_tail, irp_ring16_return, 16, 0},
    {irp_ring32, irp_ring32_loop, irp_ring32_tail, irp_ring32_return, 32, 0},
    {irp_ring_padded, irp_ring_padded_loop, irp_ring_padded_tail, irp_ring_padded_return, 32, 3},
};

struct irp_window { unsigned line, variants, lead, first, last; };
static const struct irp_window irp_windows[] = {
    {IRP_SHORT, IRP_ALL, IRP_NOMINAL_LEAD, 15, 17},
    {IRP_SHORT, IRP_ALL, IRP_NOMINAL_LEAD, 31, 33},
    {IRP_SHORT, IRP_ALL, IRP_NOMINAL_LEAD, 64, 64},
    {IRP_SHORT, IRP_ALL, IRP_NOMINAL_LEAD, 104, 112},
    {IRP_SHORT, IRP_ALL, IRP_NOMINAL_LEAD, 217, 230},
    {IRP_SHORT, IRP_STOCK, IRP_NOMINAL_LEAD, 335, 348},
    {IRP_SHORT, IRP_STOCK, IRP_NOMINAL_LEAD, 454, 466},
    {IRP_SHORT, IRP_STOCK, IRP_NOMINAL_LEAD, 569, 584},
    {IRP_SHORT, IRP_STOCK, 175, 222, 227},
    {IRP_SHORT, IRP_STOCK, 209, 222, 227},
    {IRP_SHORT, IRP_ALL, 109, 111, 115},
    {IRP_LONG, IRP_STOCK, IRP_NOMINAL_LEAD, 64, 64},
    {IRP_LONG, IRP_STOCK, IRP_NOMINAL_LEAD, 166, 172},
};

static void irp_restore(void)
{
    irr_restore_video(&IRP_PACKET.entry);
}

static void irp_capture(struct accu_result *r)
{
    struct irp_packet *const p = &IRP_PACKET;
    p->elapsed = TICKS_READ() - p->elapsed;
    p->restored = irr_read_video();
    p->ri_exit = refresh_read(0xa4700010u);
    if (memcmp(&p->restored, &p->entry, sizeof p->entry) || ((p->ri_entry ^ p->ri_exit) & ~IRR_BANK)) {
        p->flags |= IRR_BAD_RESTORE;
        if (r->kind != ACCU_FAULT)
            accu_exact(r, p->flags, 0);
    }
    const size_t bytes = offsetof(struct irp_packet, row) + p->attempted * sizeof p->row[0];
    data_cache_hit_writeback(p, bytes);
    accu_probe_capture(p->id, p, bytes);
}

static void irp_install(void *code, const struct irp_image *worker, unsigned loads, uint32_t *trips)
{
    uint32_t image[IRP_CODE_BYTES / 4];
    memcpy(image, worker->start, sizeof image);
    *trips = (loads - 1) / worker->unroll;
    const unsigned tail = loads - *trips * worker->unroll;
    const uint32_t *const start = *trips ? worker->tail : worker->loop;
    uint32_t *const close = image + (start - worker->start) + tail + (tail > 16 ? worker->pad : 0);
    /* Only the unused suffix is replaced. In particular, a cut exactly
       at the end of an unroll closes before that unroll's branch. */
    memcpy(close, irp_close_image, (irp_close_end - irp_close_image) * sizeof *close);
    const uintptr_t ret = (uintptr_t)code + (worker->ret - worker->start) * sizeof *close;
    close[irp_close_jump - irp_close_image] = 0x08000000u | ((ret >> 2) & 0x03ffffffu);
    accu_install_code(code, image, sizeof image);
}

static bool irp_chain(const struct irp_transition edge[IRP_EDGES], uint32_t ri)
{
    for (unsigned i = 0; i < IRP_EDGES; ++i) {
        const struct irr_edge *const previous = &edge[i].previous, *const next = &edge[i].next;
        if ((previous->ri ^ next->ri) != IRR_BANK || ((next->ri ^ ri) & ~IRR_BANK) ||
            next->hi - previous->lo > 128 || next->lo - previous->hi > 128 ||
            (i && (((next->ri ^ edge[i - 1].next.ri) != IRR_BANK) ||
                   previous->lo - edge[i - 1].next.lo > 24000)))
            return false;
    }
    return true;
}

static unsigned irp_check(struct irp_row *row, const struct irp_packet *p)
{
    const struct irp_live *const s = &row->sample;
    const uint32_t stamps[] = {s->open[0], s->open[1], s->open[2], s->close[0], s->close[1], s->close[2]};
    uint32_t clocks;
    if (s->stage != 2 || !accu_count_phase_cycles(stamps, &clocks))
        return IRR_BAD_OPEN;
    row->clocks = clocks; /* End at the first closing stamp. */
    const struct irp_transition *const anchor = &s->pre[IRP_EDGES - 1];
    const uint32_t midpoint = anchor->previous.lo + (anchor->next.hi - anchor->previous.lo) / 2;
    unsigned flags = 0;
    if (2 * ((s->open[2] - p->origin) % 3) + s->open[1] - s->open[0] - 1 != IRP_PHASE ||
        s->open[2] - midpoint - s->lead > 2 || !(anchor->next.ri & IRR_BANK))
        flags |= IRR_BAD_OPEN;
    if (s->left || s->final != p->ring + (row->loads % NODES) * 16)
        flags |= IRR_BAD_RING;
    if (!irp_chain(s->pre, p->ri_entry) || !irp_chain(s->post, p->ri_entry) ||
        ((s->initial.ri ^ p->ri_entry) & ~IRR_BANK) ||
        s->initial.lo - s->close[2] > 16 || s->initial.hi - s->initial.lo > 128)
        flags |= IRR_BAD_PERIOD;
    return flags;
}

static void irp_score(struct accu_result *r, const struct irp_packet *p)
{
    for (unsigned i = 0; i < p->attempted; ++i) {
        const struct irp_row *const row = &p->row[i];
        const unsigned n = row->loads;
        const bool short_period = row->line == IRP_SHORT;
        const unsigned interval = row->variant == IRP_WIDE ? 32 : 16;
        /* At the selected opening phase, quiet reads consume 33
           clocks. Each intervening branch or equal-length pad adds
           three. The opening/closing instructions add 13 clocks. */
        const unsigned quiet = 33 * n + 3 * ((n - 1) / interval) + 13;
        const int32_t excess = (int32_t)row->clocks - (int32_t)quiet;
        const unsigned lead = row->sample.lead;
        if (lead == IRP_NOMINAL_LEAD) {
            if (n <= (short_period ? 106 : 167))
                accu_timing_check(r, excess, 0, 0);
            else if (short_period && n >= 110 && n <= 112)
                accu_timing_check(r, excess, 56, 94);
            else if (!short_period && n >= 171)
                accu_timing_check(r, excess, 56, 94);
            else if (short_period && n == 223)
                accu_timing_check(r, excess, 56, 94);
            else if (short_period && n == 227)
                accu_timing_check(r, excess, 110, 169);
        } else if (n == 225) {
            /* The two launch shifts place this completion on opposite
               sides of the second stall. Check each launch separately. */
            if (lead == 175)
                accu_timing_check(r, excess, 56, 94);
            else
                accu_timing_check(r, excess, 118, 169);
        }
    }
}

static void irp_case(struct accu_result *r, unsigned profile)
{
    struct irp_packet *const p = &IRP_PACKET;
    const unsigned windows = sizeof irp_windows / sizeof *irp_windows;
    const bool reverse = profile == IRP_REVERSE;
    void *const code = (uint8_t *)pool + IRR_CODE_OFFSET;
    struct irp_live *const live = (void *)((uint8_t *)pool + IRP_LIVE_OFFSET);
    memset(p, 0, offsetof(struct irp_packet, row));
    p->elapsed = TICKS_READ();
    p->magic = IRR_MAGIC;
    p->version = 2;
    p->id = IDLE_RING_ID;
    p->profile = profile;
    p->stride = sizeof p->row[0];
    p->code = (uintptr_t)code;
    p->entry = irr_read_video();
    p->ri_entry = refresh_read(0xa4700010u);
    for (unsigned i = 0; i < windows; ++i)
        p->expected += (irp_windows[i].last - irp_windows[i].first + 1) * __builtin_popcount(irp_windows[i].variants);

    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    accu_on_cleanup(irp_restore);
    accu_after_cleanup(irp_capture);
    if (!(p->ri_entry & IRR_ENABLED) || irr_busy() || p->expected > IRP_MAX_ROWS)
        p->flags |= IRR_BAD_DEVICE;
    else if (!irr_park(&p->entry, p->park_line, &p->park_before, &p->park_after))
        p->flags |= IRR_BAD_VIDEO;
    if (p->flags)
        goto done;

    /* Acquire the shared DPC reference before seeding the tested row. */
    refresh_write(0xa440001cu, REFRESH_NTSC_TOTAL);
    if (!accu_rdp_entry_phase(&p->origin)) {
        p->flags |= IRR_BAD_OPEN;
        goto done;
    }
    p->ring = prepare_ring(16, true);
    for (unsigned i = 0; i < windows; ++i) {
        const struct irp_window *const w = &irp_windows[reverse ? windows - 1 - i : i];
        if (vi[7] != irr_h_sync[w->line])
            refresh_write(0xa440001cu, irr_h_sync[w->line]);
        if (vi[0] || vi[9] || vi[10] != IRR_EMPTY_V || irr_busy())
            p->flags |= IRR_BAD_DEVICE;
        for (unsigned v = 0; v < IRP_VARIANTS; ++v) {
            const unsigned variant = reverse ? IRP_VARIANTS - 1 - v : v;
            if (!(w->variants & (1u << variant)))
                continue;
            for (unsigned n = w->first; n <= w->last; ++n) {
                const unsigned loads = reverse ? w->last - (n - w->first) : n;
                struct irp_row *const row = &p->row[p->attempted++];
                *row = (struct irp_row){.line = w->line, .variant = variant, .loads = loads};
                *live = (struct irp_live){.origin = p->origin, .lead = w->lead};
                irp_install(code, &irp_images[variant], loads, &live->trips);
                ((irp_run *)code)(live, p->ring, code);
                row->sample = *live;
                row->flags = irp_check(row, p);
                p->flags |= row->flags;
                if (live->stage != 2)
                    goto done;
            }
        }
    }
    if (irr_busy() || (si[6] & 3))
        p->flags |= IRR_BAD_DEVICE;
    volatile const uint32_t *const ring = uncached(pool);
    for (unsigned i = 0; i < NODES; ++i)
        if (ring[4 * i] != p->ring + ((i + 1) % NODES) * 16)
            p->flags |= IRR_BAD_RING;
done:
    accu_exact(r, p->flags, 0);
    if (!p->flags)
        irp_score(r, p);
}

#undef IRP_PACKET
