#include "vi_fetch_train_layout.h"

/* Trace the ordered service interruptions after the head for one
 * active VI line. See docs/vi-fetch-timing.md for the beam origin and
 * the archive's independent stopped-bank and CPU timing witnesses. */
enum {
    VFT_FORWARD = 5, VFT_REVERSE = 6, VFT_MAGIC = 0x56465431,
    VFT_PITCH = 320, VFT_SPAN = 560, VFT_ORIGIN_WORD = 1024,
    VFT_FRAME_WORDS = 32768, VFT_LOADED = 2, VFT_ACTIVE = 1, VFT_ARMS = 4,
    VFT_LINES = 3, VFT_EDGES = 6, VFT_RI_BANK = 1 << 16, VFT_RI_REFRESH = 1 << 17,
    VFT_RATE_SCALE = 8, VFT_RATE_MIN = 23818, VFT_RATE_MAX = 23849,
    VFT_LINE_CLOCKS = 3094, VFT_DETECT_FIRST = 3150, VFT_DETECT_LAST = 5900, VFT_DELAY = 25,
    ACCU_vft_frame_OFFSET = ACCU_vlr_frame_OFFSET, ACCU_vft_frame_BYTES = VFT_FRAME_WORDS * 4,
    ACCU_vft_code_OFFSET = 0x32000, ACCU_vft_code_BYTES = VFT_CODE_BYTES,
    ACCU_vft_clock_OFFSET = 0x34000, ACCU_vft_clock_BYTES = VFT_CLOCK_BYTES,
};
static const struct vft_geometry {
    uint8_t mode, pixel_bytes;
    uint16_t dx, y_offset;
} vft_geometries[] = {
    {3, 4, 512, 0}, {3, 4, 1024, 0}, {3, 4, 2064, 0}, {3, 4, 2560, 0},
    {2, 4, 512, 512}, {0, 4, 256, 512}, {3, 2, 512, 0}, {3, 2, 513, 0},
    {1, 4, 256, 512},
};
enum {
    VFT_CASES = sizeof vft_geometries / sizeof *vft_geometries,
    VFT_ROWS = VFT_LINES * VFT_CASES * VFT_ARMS,
};
struct vft_edge { uint32_t last_miss, first_match, after_match; };
struct vft_clock {
    struct vft_edge edge[VFT_EDGES];
    uint32_t open[2], fold, beam, last_value, reserved;
    uint32_t stamps[VFT_SAMPLES];
};
struct vft_row {
    uint32_t geometry, h, arm, started, completed, ri[2];
    uint32_t registers[TEST_ADDR];
    uint32_t rate[2], slow;
    struct vft_clock clock;
    uint32_t line[SLOTS];
};
struct vft_packet {
    uint32_t magic, version, id, parameter, count, expected, owned, complete;
    uint32_t origin, probe, code;
    struct semantic_log log;
    uint32_t saved[DATA], restored[DATA], original[SLOTS], restored_line[SLOTS];
    struct vft_row row[VFT_ROWS];
};
#define VFT ((struct vft_packet *)ACCU_SCRATCH(probe_packet))
extern const uint32_t vft_image[];
ACCU_SCRATCH_CHECK(vft_frame, VFT_FRAME_WORDS * 4, 64);
ACCU_SCRATCH_CHECK(vft_code, VFT_CODE_BYTES, 32);
ACCU_SCRATCH_CHECK(vft_clock, VFT_CLOCK_BYTES, 32);
ACCU_SCRATCH_BEFORE(vft_frame, vft_code);
ACCU_SCRATCH_BEFORE(vft_code, vft_clock);
ACCU_SCRATCH_BEFORE(vft_clock, probe_packet);
_Static_assert(offsetof(struct vft_clock, open) == VFT_OPEN && offsetof(struct vft_clock, stamps) == VFT_STAMPS &&
               offsetof(struct vft_clock, last_value) == VFT_LAST_VALUE && sizeof(struct vft_clock) <= VFT_CLOCK_BYTES,
               "VFT1 worker layout");
_Static_assert(offsetof(struct vft_packet, row) == 1256 && sizeof(struct vft_row) == 1984 &&
               sizeof(struct vft_packet) + 64 <= ACCU_probe_packet_BYTES, "VFT1 wire layout and packet capacity");

static uint32_t vft_word(unsigned word)
{
    /* Use the archive's address tags and full coverage in the fetched
     * region. The upper padding also carries independent guard words. */
    const unsigned low = word & 8192 ? 0 : 255;
    return 0x40000000u | ((word & 0x7f00) << 9) | ((low & 1) << 16) | ((word & 255) << 8) | low;
}

static void vft_put(int *groups, unsigned bank, int lane, int word, unsigned count)
{
    for (unsigned i = 0; i < count; ++i)
        groups[bank + ((lane + (int)i) & 15)] = word + 2 * i;
}

static unsigned vft_block(const struct vft_geometry *g)
{
    static const uint8_t bytes[] = {32, 32, 64, 128};
    return bytes[g->mode];
}

/* Calculate the last complete group contents for these aligned, single
 * line cases. Skipped crossings advance bank parity without consuming
 * the next source block. The CPU-written conditional AA source is covered. */
static unsigned vft_model(const struct vft_row *r, int *map, uint16_t *dots)
{
    const struct vft_geometry *const g = &vft_geometries[r->geometry];
    const unsigned bytes = vft_block(g), pixels = bytes / g->pixel_bytes;
    const unsigned lead = pixels * (g->dx <= 512 ? 2 : 1);
    unsigned events = 0, word = VFT_ORIGIN_WORD;
    for (unsigned i = 0; i < SLOTS / 4; ++i)
        map[i] = -1;
    if (!(r->arm & VFT_ACTIVE))
        return 0;
    const unsigned period = pixels * 1024;
    const unsigned limit = r->h < lead ? 0 : 1 + (VFT_SPAN + 2 - lead) * g->dx / period;
    for (unsigned bank_step = 0; bank_step <= limit; ++bank_step) {
        const unsigned target = bank_step ? (bank_step - 1) * period : 0;
        const unsigned dot = (target + g->dx - 1) / g->dx;
        if (dot * g->dx - target >= 8192 / g->pixel_bytes)
            continue;
        if (bank_step)
            dots[events++] = r->h + dot;

        const unsigned bank = bank_step & 1 ? 0 : 16;
        if (g->mode >= 2) {
            vft_put(map, bank, 0, word, bytes / 8);
            if (g->mode == 2 && g->y_offset)
                vft_put(map, bank, 8, word + VFT_PITCH, bytes / 8);
        } else if (g->mode == 1) {
            vft_put(map, bank, -1, word - 2, 6);
            vft_put(map, bank, 7, word + VFT_PITCH - 2, 6);
        } else {
            vft_put(map, bank, 0, word, 4);
            vft_put(map, bank, 4, word - VFT_PITCH, 4);
            vft_put(map, bank, 8, word + VFT_PITCH, 4);
            vft_put(map, bank, 12, word + 2 * VFT_PITCH, 4);
        }
        word += bytes / 4;
    }
    return events;
}

enum { VFT_MAX_EVENTS = 1 + (VFT_SPAN + 2) * 2560 / (32 * 1024) };

static bool vft_delay(const struct vft_clock *clock, unsigned index, uint32_t age)
{
    return age > VFT_DETECT_FIRST && age < VFT_DETECT_LAST &&
           clock->stamps[index] - clock->stamps[index - 1] >= VFT_DELAY;
}

static void vft_event_window(const struct vft_row *r, unsigned dot, uint32_t bounds[2])
{
    /* The measured line rate describes the bus offer. In the archived
     * worker the CPU load closes after that offer. Always AA admits
     * a longer board response. Round both bounds outward. */
    const bool always_aa = vft_geometries[r->geometry].mode == 0;
    const unsigned divisor = VFT_LINE_CLOCKS * VFT_RATE_SCALE;
    const unsigned clocks = VFT_LINE_CLOCKS + 4 * dot;
    bounds[0] = r->rate[0] * clocks / divisor + (always_aa ? 24 : 10);
    bounds[1] = (r->rate[1] * clocks + divisor - 1) / divisor + (always_aa ? 62 : 49);
}

static void vft_grade_scan(unsigned visit, struct vft_row *r)
{
    int map[SLOTS / 4];
    uint16_t dots[VFT_MAX_EVENTS];
    const unsigned expected_events = vft_model(r, map, dots);
    for (unsigned i = 0; i < SLOTS; ++i) {
        uint32_t expected = tag(i);
        const int word = map[i / 4];
        if (word >= 0)
            expected = i % 4 < 2 ? vft_word(word + i % 4) : i % 4 == 2 ? 0xff : 0;
        semantic_check(&VFT->log, visit, i, r->line[i], expected);
    }
    if (!r->completed || !(r->arm & VFT_LOADED) || r->rate[0] > r->rate[1])
        return;

    uint32_t anchor = r->clock.edge[3].first_match, previous_end = 0;
    for (unsigned i = 1; i < VFT_SAMPLES; ++i) {
        const uint32_t age = r->clock.stamps[i] - anchor;
        if (!vft_delay(&r->clock, i, age))
            continue;
        const unsigned event = r->slow++;
        if (event >= expected_events)
            continue;
        uint32_t bounds[2];
        vft_event_window(r, dots[event], bounds);
        semantic_check(&VFT->log, visit, 0x400 + event,
                       bounds[0] > previous_end && age >= bounds[0] && age <= bounds[1], 1);
        previous_end = bounds[1];
    }
    /* Empty windows and the disabled H=96 RGBA16 train have zero
     * post-head offers. For the other arms this rejects missed and
     * extra delays, including crossings that should have been skipped. */
    semantic_check(&VFT->log, visit, 0x440, r->slow, expected_events);
}

static void vft_grade_clock(unsigned visit, struct vft_row *r)
{
    static const uint16_t lines[] = {8, 42, 77, 80, 172, 250};
    const struct vft_clock *const clock = &r->clock;
    uint32_t lower = VFT_RATE_MIN, upper = VFT_RATE_MAX;
    for (unsigned j = 0; j < VFT_EDGES; ++j) {
        const struct vft_edge *const edge = &clock->edge[j];
        const uint32_t bracket = edge->after_match - edge->last_miss;
        semantic_check(&VFT->log, visit, 0x300 + j, bracket >= 18 && bracket <= 96 &&
                       edge->first_match - edge->last_miss < bracket, 1);
        for (unsigned i = 0; i < j; ++i) {
            const uint32_t span = lines[j] - lines[i];
            const uint32_t lo = (edge->last_miss - clock->edge[i].after_match - 1) * VFT_RATE_SCALE / span;
            const uint32_t hi = ((edge->after_match - clock->edge[i].last_miss + 1) * VFT_RATE_SCALE + span - 1) / span;
            if (lo > lower)
                lower = lo;
            if (hi < upper)
                upper = hi;
        }
    }
    r->rate[0] = lower;
    r->rate[1] = upper;
    semantic_check(&VFT->log, visit, 0x306, lower <= upper, 1);

    if (!(r->arm & VFT_LOADED)) {
        uint32_t observed = clock->open[0] | clock->open[1] | clock->fold | clock->beam | clock->last_value;
        for (unsigned i = 0; i < VFT_SAMPLES; ++i)
            observed |= clock->stamps[i];
        semantic_check(&VFT->log, visit, 0x307, observed, 0);
        return;
    }
    const uint32_t anchor = clock->edge[3].first_match;
    const uint32_t launch = clock->open[0] - anchor;
    const uint32_t half = clock->open[1] - clock->open[0];
    semantic_check(&VFT->log, visit, 0x308, launch >= 16 && launch <= 32 && half >= 1 && half <= 2, 1);
    semantic_check(&VFT->log, visit, 0x309, clock->fold, 0);
    semantic_check(&VFT->log, visit, 0x30a, clock->last_value, vft_word(0));
    semantic_check(&VFT->log, visit, 0x30b, clock->beam & 0x3fe, 164);
    uint32_t previous = clock->open[1];
    for (unsigned i = 0; i < VFT_SAMPLES; ++i) {
        const uint32_t sample = clock->stamps[i], interval = sample - previous, age = sample - anchor;
        semantic_check(&VFT->log, visit, 0x600 + i, interval >= 12 && interval <= 128 && age < 8900, 1);
        previous = sample;
    }
}

static uint32_t vft_first_delay(const struct vft_row *r)
{
    const struct vft_clock *const clock = &r->clock;
    for (unsigned i = 1; i < VFT_SAMPLES; ++i) {
        const uint32_t age = clock->stamps[i] - clock->edge[3].first_match;
        if (vft_delay(clock, i, age))
            return age;
    }
    return 0;
}

static void vft_grade_comparisons(struct vft_packet *p)
{
    uint32_t first[VFT_LINES] = {0};
    uint32_t window[VFT_LINES][2] = {{0}};
    const bool reverse = p->parameter == VFT_REVERSE;
    for (unsigned i = 0; i + VFT_ARMS <= p->count; i += VFT_ARMS) {
        const struct vft_row *const active = &p->row[i + (reverse ? 0 : 3)];
        const struct vft_row *const empty = &p->row[i + (reverse ? 1 : 2)];
        if (!active->completed || !empty->completed)
            continue;
        const struct vft_edge *const a = &active->clock.edge[3], *const e = &empty->clock.edge[3];
        const int32_t al = (int32_t)(active->clock.open[0] - a->after_match);
        const int32_t ah = (int32_t)(active->clock.open[0] - a->last_miss);
        const int32_t el = (int32_t)(empty->clock.open[0] - e->after_match);
        const int32_t eh = (int32_t)(empty->clock.open[0] - e->last_miss);
        semantic_check(&p->log, i, 0x500, al <= eh && el <= ah, 1);
        semantic_check(&p->log, i, 0x501, active->rate[0] <= empty->rate[1] && empty->rate[0] <= active->rate[1], 1);
        if (active->geometry == 0) {
            const unsigned h_index = (active->h - 96) / 32;
            first[h_index] = vft_first_delay(active);
            vft_event_window(active, active->h, window[h_index]);
        }
    }
    for (unsigned i = 1; i < VFT_LINES; ++i) {
        const int32_t shift = (int32_t)first[i] - (int32_t)first[i - 1];
        const int32_t minimum = (int32_t)window[i][0] - (int32_t)window[i - 1][1];
        const int32_t maximum = (int32_t)window[i][1] - (int32_t)window[i - 1][0];
        /* Propagate both event windows through the signed contrast. A
         * translated read may close at a different point in its window. */
        semantic_check(&p->log, VFT_ROWS + 3, i,
                       first[i - 1] && first[i] && minimum > 0 && shift >= minimum && shift <= maximum, 1);
    }
}

static void vft_restore(void)
{
    restore_video(&VFT->owned, VFT->saved, VFT->restored, VFT->original, VFT->restored_line, true);
}

static void vft_visit(unsigned visit, struct vft_row *r)
{
    const struct vft_geometry *const g = &vft_geometries[r->geometry];
    uint32_t seed[SLOTS];
    for (unsigned i = 0; i < SLOTS; ++i)
        seed[i] = tag(i);
    vi[CTRL] = DIAGNOSTIC;
    write_line(seed);
    read_line(r->line);
    for (unsigned i = 0; i < SLOTS; ++i)
        semantic_check(&VFT->log, visit, 0x200 + i, r->line[i], seed[i]);

    const uint32_t mode[] = {
        0x3000u | (g->mode << 8) | (g->pixel_bytes == 4 ? 3 : 2), VFT->origin, VFT_PITCH,
        1023, 0, 0x03e52239, 525, 3093, 0x0c150c15,
        (r->h << 16) | (r->h + VFT_SPAN), r->arm & VFT_ACTIVE ? 0x00a100a3 : 0x00a100a1,
        0x000e0204, g->dx, (uint32_t)g->y_offset << 16,
    };
    vi[CTRL] = 0;
    for (unsigned i = 1; i < TEST_ADDR; ++i)
        if (i != CURRENT && i != H_VIDEO && i != V_VIDEO)
            vi[i] = mode[i];
    void *const code = ACCU_SCRATCH(vft_code);
    struct vft_clock *const clock = (void *)ACCU_SCRATCH(vft_clock);
    volatile const uint32_t *const frame = UncachedAddr(ACCU_SCRATCH(vft_frame));
    volatile const uint32_t *const ri = (void *)0xa4700010;
    typedef unsigned vft_sampler(void *, struct vft_clock *, volatile const uint32_t *, unsigned);

    memset(clock, 0, sizeof *clock);
    r->ri[0] = *ri;
    r->started = accu_vi_start_scanout(mode[CTRL], mode[H_VIDEO], mode[V_VIDEO]);
    if (r->started)
        r->completed = ((vft_sampler *)code)(code, clock, frame, r->arm & VFT_LOADED ? VFT_SAMPLES : 0);
    r->ri[1] = *ri;
    r->clock = *clock;
    for (unsigned i = 0; i < TEST_ADDR; ++i)
        r->registers[i] = vi[i];
    accu_vi_stop_scanout();
    vi[CTRL] = DIAGNOSTIC;
    read_line(r->line);

    semantic_check(&VFT->log, visit, 0x100, r->started, 1);
    semantic_check(&VFT->log, visit, 0x101, r->completed, 1);
    for (unsigned i = 0; i < TEST_ADDR; ++i)
        if (i != CURRENT)
            semantic_check(&VFT->log, visit, 0x110 + i, r->registers[i], mode[i]);
    semantic_check(&VFT->log, visit, 0x130, r->ri[0] & r->ri[1] & VFT_RI_REFRESH, VFT_RI_REFRESH);
    semantic_check(&VFT->log, visit, 0x131, (r->ri[0] ^ r->ri[1]) & ~VFT_RI_BANK, 0);
    if (r->completed)
        vft_grade_clock(visit, r);
    vft_grade_scan(visit, r);
    unsigned corrupt = 0;
    for (unsigned i = 0; i < VFT_FRAME_WORDS; ++i)
        corrupt += frame[i] != vft_word(i);
    semantic_check(&VFT->log, visit, 0x132, corrupt, 0);
}

static void vft_test(struct accu_result *result, unsigned argument)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    struct vft_packet *const p = VFT;
    memset(p, 0, sizeof *p);
    p->magic = VFT_MAGIC;
    p->version = 1;
    p->id = AA_ROWS_ID;
    p->parameter = argument;
    p->expected = VFT_ROWS;
    p->probe = PhysicalAddr(ACCU_SCRATCH(vft_frame));
    p->origin = p->probe + VFT_ORIGIN_WORD * 4;
    p->code = (uintptr_t)ACCU_SCRATCH(vft_code);
    semantic_reset(&p->log, AA_ROWS_ID);
    accu_probe_capture(AA_ROWS_ID, p, sizeof *p);

    for (unsigned i = 0; i < DATA; ++i)
        p->saved[i] = vi[i];
    p->owned = REGISTERS;
    accu_on_cleanup(vft_restore);
    accu_vi_stop_scanout();
    vi[CTRL] = DIAGNOSTIC;
    p->saved[TEST_ADDR] = vi[TEST_ADDR];
    read_line(p->original);
    p->owned = BUFFER;

    data_cache_hit_writeback_invalidate(ACCU_SCRATCH(vft_frame), ACCU_vft_frame_BYTES);
    volatile uint32_t *frame = UncachedAddr(ACCU_SCRATCH(vft_frame));
    for (unsigned i = 0; i < VFT_FRAME_WORDS; ++i)
        frame[i] = vft_word(i);
    accu_install_code(ACCU_SCRATCH(vft_code), vft_image, VFT_CODE_BYTES);

    for (unsigned visit = 0; visit < VFT_ROWS; ++visit) {
        const unsigned slot = argument == VFT_REVERSE ? VFT_ROWS - 1 - visit : visit;
        struct vft_row *const row = &p->row[p->count++];
        row->arm = slot % VFT_ARMS;
        row->geometry = slot / VFT_ARMS % VFT_CASES;
        row->h = 96 + 32 * (slot / (VFT_ARMS * VFT_CASES));
        vft_visit(visit, row);
        if (!row->completed)
            break;
    }

    vft_restore();
    vft_grade_comparisons(p);
    for (unsigned i = 0; i < DATA; ++i)
        if (i != CURRENT)
            semantic_check(&p->log, VFT_ROWS, i, p->restored[i], p->saved[i]);
    for (unsigned i = 0; i < SLOTS; ++i)
        semantic_check(&p->log, VFT_ROWS + 1, i, p->restored_line[i], p->original[i]);
    semantic_check(&p->log, VFT_ROWS + 2, 0, p->count, p->expected);
    semantic_finish(result, &p->log);
    p->complete = 1;
    accu_probe_capture(AA_ROWS_ID, p, sizeof *p);
}
