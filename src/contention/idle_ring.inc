#include "idle_ring_layout.h"
#include "probe_capture.h"
#include "refresh_hw.h"

enum {
    IDLE_RING_ID = 2518, IRR_MAGIC = 0x49524731, /* IRG1 */
    IRR_VISITS = 2, IRR_LINES = 2, IRR_PHASES = 3, IRR_LENGTHS = 4,
    IRR_BLOCKS = IRR_VISITS * IRR_LINES,
    IRR_ROWS = IRR_BLOCKS * IRR_PHASES * IRR_LENGTHS,
    IRR_CODE_OFFSET = 0x1000, IRR_CADENCE_OFFSET = IRR_CODE_OFFSET + IRR_IMAGE_BYTES,
    IRR_HORIZONTAL_SETTLE = 6000,
    IRR_BANK = 1 << 16, IRR_ENABLED = 1 << 17,
    IRR_EMPTY_V = 0x03ff0000, IRR_PARK_H = 1023, IRR_PARK_V = 511,
    IRR_BAD_DEVICE = 1, IRR_BAD_VIDEO = 2, IRR_BAD_PERIOD = 4,
    IRR_BAD_OPEN = 8, IRR_BAD_RING = 16, IRR_BAD_RESTORE = 32,
};

struct irr_edge { uint32_t lo, hi, ri; };
struct irr_row {
    uint32_t edge_lo, edge_hi, start, end, final, left;
    struct irr_edge close;
    uint32_t ran, loads, lead;
};
struct irr_video { uint32_t control, h_sync, h_start, v_start, v_sync, intr, leap; };
struct irr_block {
    uint32_t visit, line, busy_before, busy_after, si_before, si_after, edges, ri;
    struct irr_video live;
    struct irr_edge edge[IRR_EDGES];
};
struct irr_packet {
    uint32_t magic, version, id, unroll, stride, expected, attempted, flags;
    uint32_t ring, code, ri_entry, ri_exit, setup_count, elapsed;
    struct irr_video entry, restored;
    uint32_t park_line[3], park_before, park_after;
    struct irr_block block[IRR_BLOCKS];
    struct irr_row row[IRR_ROWS];
};

extern const uint32_t accu_idle_ring_16[IRR_IMAGE_BYTES / 4];
extern const uint32_t accu_idle_ring_32[IRR_IMAGE_BYTES / 4];
extern const uint32_t accu_idle_ring_cadence[IRR_CADENCE_BYTES / 4];
typedef void irr_run(struct irr_row *, uintptr_t, unsigned, void *);
typedef unsigned irr_run_cadence(struct irr_edge *, void *);
#define IRR_PACKET (*(struct irr_packet *)ACCU_SCRATCH(probe_packet))

_Static_assert(offsetof(struct irr_row, start) == IRR_START &&
               offsetof(struct irr_row, close) == IRR_CLOSE_LO &&
               offsetof(struct irr_row, ran) == IRR_RAN && sizeof(struct irr_row) == 48,
               "Idle ring assembly result layout");
_Static_assert(offsetof(struct irr_packet, row) == 756 &&
               sizeof(struct irr_packet) <= ACCU_probe_packet_BYTES, "Idle ring raw packet layout");
_Static_assert(sizeof(struct irr_edge) == IRR_EDGE_BYTES &&
               IRR_CODE_OFFSET >= 2048 && IRR_CODE_OFFSET % 32 == 0 && IRR_CADENCE_OFFSET % 32 == 0 &&
               IRR_CADENCE_OFFSET + IRR_CADENCE_BYTES <= POOL_BYTES,
               "Idle ring, worker and cadence sampler have disjoint scratch storage");

static const unsigned irr_lengths[IRR_LENGTHS] = {64, 512, 2048, 4096};
static const unsigned irr_leads[IRR_PHASES] = {192, 1088, 1312};
static const unsigned irr_h_sync[IRR_LINES] = {2047, REFRESH_NTSC_TOTAL};

static struct irr_video irr_read_video(void)
{
    return (struct irr_video){vi[0], vi[7], vi[9], vi[10], vi[6], vi[3], vi[8]};
}

static void irr_restore_video(const struct irr_video *v)
{
    vi[0] = 0;
    vi[3] = v->intr;
    vi[6] = v->v_sync;
    vi[7] = v->h_sync;
    vi[8] = v->leap;
    vi[9] = v->h_start;
    vi[10] = v->v_start;
    sync_cpu();
    vi[0] = v->control;
    sync_cpu();
}

static void irr_restore(void)
{
    irr_restore_video(&IRR_PACKET.entry);
}

static void irr_capture(struct accu_result *r)
{
    struct irr_packet *const p = &IRR_PACKET;
    p->elapsed = TICKS_READ() - p->elapsed;
    p->restored = irr_read_video();
    p->ri_exit = refresh_read(0xa4700010u);
    if (p->restored.control != p->entry.control || p->restored.h_sync != p->entry.h_sync ||
        p->restored.h_start != p->entry.h_start || p->restored.v_start != p->entry.v_start ||
        p->restored.v_sync != p->entry.v_sync || p->restored.intr != p->entry.intr ||
        p->restored.leap != p->entry.leap ||
        ((p->ri_entry ^ p->ri_exit) & ~IRR_BANK)) {
        p->flags |= IRR_BAD_RESTORE;

        if (r->kind != ACCU_FAULT)
            accu_exact(r, p->flags, 0);
    }
    const size_t bytes = offsetof(struct irr_packet, row) + p->attempted * sizeof p->row[0];
    data_cache_hit_writeback(p, bytes);
    accu_probe_capture(p->id, p, bytes);
}

static void irr_settle_horizontal(void)
{
    /* Allow two of the longer parked periods after changing VI timing.
       The measured BANK windows open after this fixed setup interval. */
    const uint32_t start = TICKS_READ();
    while (TICKS_READ() - start < IRR_HORIZONTAL_SETTLE)
        ;
}

static void irr_set_period(unsigned total)
{
    if (vi[7] != total) {
        refresh_write(0xa440001cu, total);
        irr_settle_horizontal();
    }
}

static bool irr_park(const struct irr_video *entry, uint32_t park_line[3],
                     uint32_t *park_before, uint32_t *park_after)
{
    vi[0] = 0;
    /* ROM-direct entry leaves V_SYNC and LEAP zero. Use the empty-field
       geometry shared by the quiet refresh setup, with refresh enabled. */
    vi[3] = 1023;
    vi[6] = IRR_PARK_V;
    vi[7] = IRR_PARK_H;
    vi[8] = (IRR_PARK_H << 16) | IRR_PARK_H;
    vi[9] = 0;
    vi[10] = IRR_EMPTY_V;
    sync_cpu();
    vi[0] = 2;
    sync_cpu();
    *park_before = vi[4];
    /* Cross a full empty field even when entry occurred just before wrap. */
    bool field = true;
    for (unsigned step = 0; step < 3; ++step) {
        if (!wait_vi_line(step == 1 ? 2 : 0)) {
            field = false;
            break;
        }
        park_line[step] = TICKS_READ();
    }
    vi[0] = 0;
    sync_cpu();
    *park_after = vi[4];
    vi[3] = entry->intr;
    vi[6] = entry->v_sync;
    vi[7] = entry->h_sync;
    vi[8] = entry->leap;
    sync_cpu();
    irr_settle_horizontal();
    return field;
}

static uint32_t irr_busy(void)
{
    uint32_t busy = accu_refresh_devices_busy();
    /* A zero-length AI descriptor can latch BUSY without RDRAM traffic. */
    if (!ai[1] && !(ai[3] & 0x80000000u))
        busy &= ~8u;
    return busy;
}

static bool irr_cadence_complete(const struct irr_block *block, uint32_t ri)
{
    if (block->edges != IRR_EDGES || ((block->ri ^ ri) & ~IRR_BANK))
        return false;
    for (unsigned i = 0; i < IRR_EDGES; ++i)
        if (block->edge[i].hi - block->edge[i].lo > 128 || ((block->edge[i].ri ^ ri) & ~IRR_BANK))
            return false;
    return true;
}

static void irr_run_row(struct irr_packet *p, void *code, unsigned line, unsigned index, unsigned lead)
{
    struct irr_row *const row = &p->row[p->attempted++];
    row->loads = irr_lengths[index];
    row->lead = lead;
    /* Patch only the immediate at the original trip-count PC. The image
       fills its entire I-cache footprint before observing the BANK rise. */
    volatile uint32_t *const trip = UncachedAddr((uint8_t *)code + IRR_TRIP_WORD);
    *trip = 0x340a0000u | (row->loads / p->unroll); /* ori t2,zero,trips */
    sync_cpu();
    inst_cache_hit_invalidate((uint8_t *)code + IRR_TRIP_WORD, sizeof *trip);
    ((irr_run *)code)(row, p->ring, lead, code);
    const uint32_t age = row->start - row->edge_hi;
    if (!row->ran || row->edge_hi - row->edge_lo > 128 || age < lead || age > lead + 12)
        p->flags |= IRR_BAD_OPEN;
    if (!row->ran || row->left || row->final != p->ring)
        p->flags |= IRR_BAD_RING;
    if (row->ran && (((row->close.ri ^ p->ri_entry) & ~IRR_BANK) ||
                    row->close.lo - row->end > 24 || row->close.hi - row->close.lo > 128))
        p->flags |= IRR_BAD_PERIOD;
    /* The 64-load windows can encounter at most one opportunity. At
       2047 the two later windows cross it. All 3093 windows close first. */
    const bool bank_high = line != 0 || lead == irr_leads[0];
    if (row->ran && index == 0 && !!(row->close.ri & IRR_BANK) != bank_high)
        p->flags |= IRR_BAD_OPEN;
}

static void irr_score_cadence(struct accu_result *r, const struct irr_block *block)
{
    /* The latch can keep its value across an opportunity. Divide the
       observed gap by the nearest whole number of line periods and use
       the brackets as uncertainty, without interpreting the bit as a count. */
    static const unsigned nominal[IRR_LINES] = {1972, 2979};
    const unsigned period = nominal[block->line];
    for (unsigned i = 1; i < IRR_EDGES; ++i) {
        const struct irr_edge *const a = &block->edge[i - 1], *const b = &block->edge[i];
        const unsigned lo = b->lo - a->hi, hi = b->hi - a->lo;
        const unsigned lines = ((lo + hi) / 2 + period / 2) / period;
        if (!lines || hi > IRR_CADENCE_TIMEOUT || hi < lo) {
            accu_timing_check(r, hi, period - 8, period + 8);
            continue;
        }

        const unsigned lower = (lo + lines - 1) / lines, upper = hi / lines;
        const unsigned nearest = period < lower ? lower : period > upper ? upper : period;
        accu_timing_check(r, nearest, period - 8, period + 8);
    }
}

static int32_t irr_duration(const struct irr_packet *p, unsigned visit, unsigned line,
                            unsigned phase, unsigned size)
{
    const unsigned block = visit * IRR_LINES + (line ^ visit);
    const unsigned arm = phase * IRR_LENGTHS + size;
    const unsigned arms = IRR_PHASES * IRR_LENGTHS;
    const struct irr_row *const row = &p->row[block * arms + (visit ? arms - 1 - arm : arm)];
    return row->end - row->start;
}

/* Follow the ring through an entire refresh period. Compare the positions of slow
 * accesses with the phase of the ring, preserving the order of the samples so a
 * delay displaced by one access stays visible. */
static void irr_score(struct accu_result *r, const struct irr_packet *p)
{
    static const struct band { int32_t lo, hi; } absolute[2][IRR_LINES][IRR_PHASES][IRR_LENGTHS] = {
        { /* 16-load unroll, short then long, by launch age and trip count */
            {
                {{1064, 1076}, {8624, 8650}, {34560, 34600}, {69150, 69235}},
                {{1093, 1112}, {8624, 8650}, {34592, 34634}, {69150, 69235}},
                {{1095, 1116}, {8663, 8690}, {34592, 34634}, {69150, 69235}},
            },
            {
                {{1063, 1076}, {8563, 8588}, {34345, 34400}, {68720, 68805}},
                {{1063, 1076}, {8595, 8622}, {34345, 34400}, {68720, 68805}},
                {{1063, 1076}, {8595, 8622}, {34345, 34400}, {68720, 68805}},
            },
        },
        { /* 32-load unroll */
            {
                {{1060, 1074}, {8604, 8636}, {34475, 34534}, {69008, 69082}},
                {{1090, 1116}, {8604, 8636}, {34523, 34565}, {69008, 69082}},
                {{1095, 1118}, {8644, 8672}, {34523, 34565}, {69008, 69082}},
            },
            {
                {{1060, 1075}, {8533, 8559}, {34244, 34292}, {68524, 68594}},
                {{1060, 1075}, {8566, 8597}, {34244, 34292}, {68524, 68594}},
                {{1060, 1075}, {8566, 8597}, {34244, 34292}, {68524, 68594}},
            },
        },
    };

    const bool wider = p->unroll == 32;
    for (unsigned i = 0; i < IRR_BLOCKS; ++i)
        irr_score_cadence(r, &p->block[i]);
    for (unsigned visit = 0; visit < IRR_VISITS; ++visit) {
        for (unsigned phase = 0; phase < IRR_PHASES; ++phase) {
            for (unsigned line = 0; line < IRR_LINES; ++line)
                for (unsigned size = 0; size < IRR_LENGTHS; ++size) {
                    const struct band bound = absolute[wider][line][phase][size];
                    accu_timing_check(r, irr_duration(p, visit, line, phase, size), bound.lo, bound.hi);
                }
            const int32_t excess = irr_duration(p, visit, 0, phase, 3) - irr_duration(p, visit, 1, phase, 3);
            accu_timing_check(r, excess, wider ? 445 : 380, wider ? 520 : 460);
        }

        const int32_t middle = irr_duration(p, visit, 0, 1, 1);
        const int32_t late = irr_duration(p, visit, 0, 2, 1);
        accu_timing_check(r, late - middle, 24, 48);
    }
}

#include "idle_ring_prefix.inc"

static void idle_ring_case(struct accu_result *r)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(r, ACCU_SKIP_TV_REGION);
        return;
    }
    if (accu_test_argument() >= IRP_FORWARD) {
        irp_case(r, accu_test_argument());
        return;
    }
    struct irr_packet *const p = &IRR_PACKET;
    void *const code = (uint8_t *)pool + IRR_CODE_OFFSET;
    void *const cadence = (uint8_t *)pool + IRR_CADENCE_OFFSET;
    memset(p, 0, sizeof *p);
    p->elapsed = TICKS_READ();
    p->magic = IRR_MAGIC;
    p->version = 1;
    p->id = IDLE_RING_ID;
    p->unroll = accu_test_argument() ? 32 : 16;
    p->stride = sizeof p->row[0];
    p->expected = IRR_ROWS;
    p->code = (uintptr_t)code;
    p->entry = irr_read_video();
    p->ri_entry = refresh_read(0xa4700010u);

    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    accu_on_cleanup(irr_restore);
    accu_after_cleanup(irr_capture);
    if (!(p->ri_entry & IRR_ENABLED) || irr_busy())
        p->flags |= IRR_BAD_DEVICE;
    else if (!irr_park(&p->entry, p->park_line, &p->park_before, &p->park_after))
        p->flags |= IRR_BAD_VIDEO;
    p->setup_count = TICKS_READ() - p->elapsed;
    if (p->flags) {
        accu_exact(r, p->flags, 0);
        return;
    }

    p->ring = prepare_ring(16, true);
    accu_install_code(code, p->unroll == 16 ? accu_idle_ring_16 : accu_idle_ring_32, IRR_IMAGE_BYTES);
    accu_install_code(cadence, accu_idle_ring_cadence, IRR_CADENCE_BYTES);
    for (unsigned i = 0; i < IRR_BLOCKS; ++i) {
        struct irr_block *const b = &p->block[i];
        b->visit = i / IRR_LINES;
        b->line = (b->visit & 1u) ? IRR_LINES - 1 - (i % IRR_LINES) : i % IRR_LINES;
        /* A cold 2047 entry uses the restored inherited short period. The warm
           display normally enters at 3093, so program the matched short
           period for that entry state. Keep RI and VI_LEAP fixed. */
        irr_set_period(irr_h_sync[b->line]);
        b->live = irr_read_video();
        b->busy_before = irr_busy();
        b->si_before = si[6];
        b->ri = refresh_read(0xa4700010u);
        if (b->live.control || b->live.h_sync != irr_h_sync[b->line] ||
            b->live.h_start || b->live.v_start != IRR_EMPTY_V || b->live.v_sync != p->entry.v_sync ||
            b->live.intr != p->entry.intr || b->live.leap != p->entry.leap)
            p->flags |= IRR_BAD_VIDEO;

        if (b->busy_before)
            p->flags |= IRR_BAD_DEVICE;
        b->edges = ((irr_run_cadence *)cadence)(b->edge, cadence);
        if (!irr_cadence_complete(b, p->ri_entry))
            p->flags |= IRR_BAD_PERIOD;
        for (unsigned step = 0; step < IRR_PHASES * IRR_LENGTHS; ++step) {
            const unsigned arm = (b->visit & 1u) ? IRR_PHASES * IRR_LENGTHS - 1 - step : step;
            irr_run_row(p, code, b->line, arm % IRR_LENGTHS, irr_leads[arm / IRR_LENGTHS]);
        }
        b->busy_after = irr_busy();
        b->si_after = si[6];

        if (b->busy_after || ((b->si_before | b->si_after) & 3))
            p->flags |= IRR_BAD_DEVICE;
    }
    volatile const uint32_t *const ring = uncached(pool);
    for (unsigned i = 0; i < NODES; ++i)
        if (ring[4 * i] != p->ring + ((i + 1) % NODES) * 16)
            p->flags |= IRR_BAD_RING;
    accu_exact(r, p->flags, 0);
    if (!p->flags)
        irr_score(r, p);
}

static const struct accu_parameter_range idle_ring_range[] = {
    {1, 1, 1, "32 dependent loads per loop"},
    {IRP_FORWARD, IRP_REVERSE, 1, "Refresh-edge read prefixes"},
};
static const struct accu_parameters idle_ring_parameters = {
    .ranges = idle_ring_range, .range_count = sizeof idle_ring_range / sizeof *idle_ring_range,
};
const struct accu_test_meta idle_ring_meta = {.parameters = &idle_ring_parameters};
