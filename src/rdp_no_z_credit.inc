#include "rdp_no_z_credit_layout.h"

#define NCC_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.108.no_z_credit")))
#define NCC_DATA __attribute__((section(".rodata.accu64.after_scopes.final.108.no_z_credit")))

enum {
    NCC_MAGIC = 0x4e434331, /* NCC1 */
    NCC_LIST_BYTES = 8192, NCC_LIST_GUARD = 0xa03691e7, NCC_CURSOR = 0xa4100008u,
    NCC_VISIBILITY = 2, NCC_PADDING = 2, NCC_LEADING = 7,
    NCC_DRAW_X = 16, NCC_DRAW_Y = 8, NCC_DRAW_ROWS = 80,
    NCC_NEXT_X = 192, NCC_NEXT_ROWS = 40, NCC_SLOPE = 2,
    NCC_CLEAR = BG * 0x10001u, NCC_SEED_AGE = 576, NCC_CREDIT_AGE = 768,
};
enum {
    NCC_CURRENT, NCC_EARLY, NCC_MID_LEFT, NCC_MID_RIGHT, NCC_LATE, NCC_TAPS,
    NCC_TERMINAL = NCC_TAPS, NCC_IRQ, NCC_CREDIT_1, NCC_CREDIT_2, NCC_CREDIT_3,
};

/* Refined around the independently captured coarse frontier and row windows.
   Every color aperture has a cursor-only visit at the same programmed age. */
static const struct ncc_cut {
    uint16_t age;
    uint8_t observer;
} ncc_cuts[] NCC_DATA = {
    {96, NCC_CURRENT}, {96, NCC_EARLY}, {96, NCC_MID_LEFT},
    {96, NCC_MID_RIGHT}, {96, NCC_LATE},
    {160, NCC_CURRENT},
    {224, NCC_CURRENT},
    {320, NCC_CURRENT},
    {1024, NCC_CURRENT}, {1024, NCC_EARLY},
    {1152, NCC_CURRENT}, {1152, NCC_EARLY},
    {1280, NCC_CURRENT}, {1280, NCC_EARLY},
    {1408, NCC_CURRENT}, {1408, NCC_EARLY},
    {1536, NCC_CURRENT}, {1536, NCC_EARLY},
    {3072, NCC_CURRENT},
    {6144, NCC_CURRENT},
    {7168, NCC_CURRENT}, {7168, NCC_MID_LEFT}, {7168, NCC_MID_RIGHT},
    {7680, NCC_CURRENT}, {7680, NCC_MID_LEFT}, {7680, NCC_MID_RIGHT},
    {7936, NCC_CURRENT}, {7936, NCC_MID_LEFT}, {7936, NCC_MID_RIGHT},
    {8192, NCC_CURRENT}, {8192, NCC_MID_LEFT}, {8192, NCC_MID_RIGHT},
    {8448, NCC_CURRENT}, {8448, NCC_MID_LEFT}, {8448, NCC_MID_RIGHT},
    {8704, NCC_CURRENT}, {8704, NCC_MID_LEFT}, {8704, NCC_MID_RIGHT},
    {8960, NCC_CURRENT}, {8960, NCC_MID_LEFT}, {8960, NCC_MID_RIGHT},
    {9216, NCC_CURRENT}, {9216, NCC_MID_LEFT}, {9216, NCC_MID_RIGHT},
    {9216, NCC_LATE},
    {9472, NCC_CURRENT}, {9472, NCC_MID_LEFT}, {9472, NCC_MID_RIGHT},
    {9728, NCC_CURRENT}, {9728, NCC_MID_LEFT}, {9728, NCC_MID_RIGHT},
    {9728, NCC_LATE},
    {10240, NCC_CURRENT}, {10240, NCC_MID_LEFT}, {10240, NCC_MID_RIGHT},
    {10240, NCC_LATE},
    {10752, NCC_CURRENT}, {10752, NCC_LATE},
    {11008, NCC_CURRENT}, {11008, NCC_LATE},
    {11264, NCC_CURRENT}, {11264, NCC_LATE},
    {11520, NCC_CURRENT}, {11520, NCC_LATE},
    {11776, NCC_CURRENT}, {11776, NCC_LATE},
    {12032, NCC_CURRENT}, {12032, NCC_LATE},
    {12288, NCC_CURRENT}, {12288, NCC_LATE},
    {12544, NCC_CURRENT}, {12544, NCC_LATE},
    {12800, NCC_CURRENT}, {12800, NCC_LATE},
    {13312, NCC_CURRENT}, {13312, NCC_LATE},
    {14336, NCC_CURRENT},
    {16384, NCC_CURRENT},
    {20480, NCC_CURRENT},
    {24576, NCC_CURRENT}, {24576, NCC_EARLY}, {24576, NCC_MID_LEFT},
    {24576, NCC_MID_RIGHT}, {24576, NCC_LATE},
    {NCC_CREDIT_AGE, NCC_CREDIT_1}, {NCC_CREDIT_AGE, NCC_CREDIT_2}, {NCC_CREDIT_AGE, NCC_CREDIT_3},
    {128, NCC_TERMINAL}, {128, NCC_IRQ},
};
static const uint8_t ncc_xy[][2] NCC_DATA = {{24, 12}, {24, 48}, {80, 48}, {24, 76}};
enum {
    NCC_CUTS = sizeof ncc_cuts / sizeof *ncc_cuts, NCC_COHORT = 1 + NCC_CUTS,
    NCC_ARMS = NCC_COHORT * NCC_VISIBILITY * NCC_PADDING, NCC_ROWS = NCC_ARMS * VISITS,
};

struct ncc_live {
    struct raster_sample timing;
    uint32_t address, age, target, mask;
};

struct ncc_row {
    uint32_t sequence, visit, visible, padding, observer, age, flags;
    uint32_t ri_before, ri_after, initial, previous, line, edge_lo, edge_hi, offer_lo, offer_hi, beam;
    uint32_t previous_lo, previous_value, read_lo, read_hi, value, polls, settled_value;
    uint32_t settled_count, settled_mi, current, status, ack, final_beam, color_hash, command_hash, tmem_ticks;
    uint32_t target;
};
struct ncc_header {
    uint32_t magic, version, complete, flags, count, stride, list, end, scan, color, source, code;
    uint32_t draw_qwords, leading, phase, age, step, mode, v_window, h_open;
    uint32_t scan_hash, source_hash, primer_hash;
    uint32_t taps[4];
    uint32_t seed_age, sp, vi_control;
};
struct ncc_packet {
    struct ncc_header header;
    struct ncc_row rows[NCC_ROWS];
};
#define ncc_report (*(struct ncc_packet *)ACCU_SCRATCH(probe_packet))
#define ncc_sample (*(struct ncc_live *)(ACCU_SCRATCH(probe_packet) + NARROW_LIVE_OFFSET))

extern const uint32_t accu_no_z_credit_poll[];

_Static_assert(offsetof(struct ncc_live, address) == NCC_ADDRESS &&
               offsetof(struct ncc_live, age) == NCC_AGE &&
               offsetof(struct ncc_live, target) == NCC_TARGET &&
               offsetof(struct ncc_live, mask) == NCC_MASK &&
               RIGHT_EDGE_CODE_BYTES == ACCU_narrow_offer_code_BYTES &&
               sizeof(struct ncc_row) == 136 && offsetof(struct ncc_packet, rows) == 120 &&
               sizeof ncc_report <= NARROW_LIVE_OFFSET &&
               NARROW_LIVE_OFFSET + sizeof ncc_sample <= ACCU_probe_packet_BYTES &&
               COMMAND_OFFSET >= SCAN_OFFSET + SCAN_WORDS * 4 + 4 &&
               COMMAND_OFFSET % 2048 == 0 &&
               COMMAND_OFFSET + NCC_LIST_BYTES + 4 <= ACCU_PROBE_PACKET_OFFSET,
               "NCC1 live inputs, packet and guarded command arena");

static NCC_CODE void ncc_draw(uint32_t *out, unsigned x, unsigned y, unsigned rows, unsigned channel)
{
    const unsigned end = (y + rows) * 4, right = x + NCC_SLOPE * rows;
    out[0] = 0x0e800000 | end;
    out[1] = (end << 16) | (y * 4);
    out[2] = x << 16;
    out[4] = x << 16;
    out[6] = right << 16;
    out[7] = (uint32_t)(-NCC_SLOPE * 65536);
    out[8] = channel == 0 ? 0x00ff0000u : channel == 1 ? 0x000000ffu : 0;
    out[9] = channel == 2 ? 0x00ff00ffu : 0x000000ffu;
    out[25] = 0x40000000;
}

static NCC_CODE uint32_t ncc_stage(unsigned padding)
{
    memset(COMMANDS, 0, NCC_LIST_BYTES);
    uint32_t *const first = COMMANDS + 2 * (NCC_LEADING + padding);
    ncc_draw(first, NCC_DRAW_X, NCC_DRAW_Y, NCC_DRAW_ROWS, 0);
    ncc_draw(first + PTP_TRIANGLE_WORDS, NCC_NEXT_X, NCC_DRAW_Y, NCC_NEXT_ROWS, 1);
    ncc_draw(first + 2 * PTP_TRIANGLE_WORDS, NCC_NEXT_X, NCC_DRAW_Y + NCC_NEXT_ROWS, NCC_NEXT_ROWS, 2);
    COMMANDS[NCC_LIST_BYTES / 4 - 2] = 0xe9000000;
    volatile uint32_t *const guarded = COMMANDS - 1;
    guarded[0] = guarded[NCC_LIST_BYTES / 4 + 1] = NCC_LIST_GUARD;
    data_cache_hit_writeback(COMMANDS - 1, NCC_LIST_BYTES + 8);
    return hash(UncachedAddr(COMMANDS), NCC_LIST_BYTES / 4);
}

static NCC_CODE uint32_t ncc_color(struct ncc_row *r)
{
    /* The primer invalidates these cache lines. Read the settled image
       through KSEG0 after the window to finish before the next field. */
    const volatile uint16_t *const backing = footprint_surface(PTP_COLOR);
    const volatile uint16_t *const c = backing + GUARDS;
    uint32_t changed = 0;
    bool guards = true;
    for (unsigned i = 0; i < GUARDS; ++i)
        guards &= backing[i] == GUARD && backing[PTP_PIXELS + GUARDS + i] == GUARD;

    for (unsigned y = 0; y < PTP_HEIGHT; ++y) {
        const bool band = y >= NCC_DRAW_Y && y < NCC_DRAW_Y + NCC_DRAW_ROWS;
        const unsigned first = band ? NCC_SLOPE * (NCC_DRAW_ROWS - (y - NCC_DRAW_Y)) : 0;
        const unsigned next = band ? NCC_SLOPE * (NCC_NEXT_ROWS - (y - NCC_DRAW_Y) % NCC_NEXT_ROWS) : 0;
        for (unsigned x = 0; x < PTP_PITCH; ++x) {
            const bool a = x >= NCC_DRAW_X && x < NCC_DRAW_X + first;
            const bool b = x >= NCC_NEXT_X && x < NCC_NEXT_X + next;
            const bool painted = c[y * PTP_PITCH + x] != BG;
            changed += painted;
            guards &= painted == (a || b);
        }
    }
    const uint16_t red = c[(NCC_DRAW_Y + 4) * PTP_PITCH + NCC_DRAW_X + 8];
    const uint16_t green = c[(NCC_DRAW_Y + 4) * PTP_PITCH + NCC_NEXT_X + 8];
    const uint16_t blue = c[(NCC_DRAW_Y + NCC_NEXT_ROWS + 4) * PTP_PITCH + NCC_NEXT_X + 8];
    if (!guards || changed != NCC_DRAW_ROWS * (NCC_DRAW_ROWS + 1) + 2 * NCC_NEXT_ROWS * (NCC_NEXT_ROWS + 1) ||
        (red & 0xf800u) < 0xc000u || (green & 0x07c0u) < 0x0600u || (blue & 0x003eu) < 0x0030u)
        r->flags |= BAD_RENDER;
    return hash((const volatile uint32_t *)backing, PTP_BYTES / 4);
}

static NCC_CODE bool ncc_prime(struct ncc_header *p, struct ncc_row *r, unsigned height)
{
    uint32_t hash = 0;
    if (!quiet() || !ptp_prime_height(&hash, height)) {
        r->flags |= BAD_SETUP;
        return false;
    }
    if (!p->primer_hash)
        p->primer_hash = hash;
    if (hash != p->primer_hash)
        r->flags |= BAD_PAIR;
    return true;
}

static NCC_CODE bool ncc_measure(const struct ncc_header *p, struct ncc_row *r, uint32_t probe_word,
                                 uint32_t expected)
{
    const unsigned horizontal = r->visible ? H_OPEN : 0;
    r->initial = dp[2];
    r->ri_before = *(const volatile uint32_t *)FOOTPRINT_RI;
    const uint32_t tmem = dp[MTC_TMEM_COUNTER];
    const bool word = probe_word != 0;
    const uint32_t address = word ? 0xa0000000u | probe_word :
                             r->observer == NCC_IRQ ? (uintptr_t)mi : NCC_CURSOR;
    if (word && *(volatile const uint32_t *)(uintptr_t)address != NCC_CLEAR)
        r->flags |= BAD_RENDER;
    ncc_sample = (struct ncc_live){
        .timing = {.start = p->list, .end = p->end},
        .address = address, .age = r->age,
        .mask = r->observer == NCC_IRQ ? MI_DP : r->target ? UINT32_MAX : 0,
        .target = r->target,
    };
    ((void (*)(struct ncc_live *))(uintptr_t)RASTER_CODE)(&ncc_sample);
    const struct raster_sample *const s = &ncc_sample.timing;
    r->previous = s->previous;
    r->line = s->line;
    r->edge_lo = s->edge_lo;
    r->edge_hi = s->edge_hi;
    r->offer_lo = s->offer_lo;
    r->offer_hi = s->offer_hi;
    r->beam = s->beam;
    r->previous_lo = s->irq_lo;
    r->previous_value = s->last_active;
    r->read_lo = s->cursor_lo;
    r->read_hi = s->cursor_hi;
    r->value = s->current;
    r->polls = s->polls;
    if ((s->previous & 0x3fe) != RASTER_PHASE - 2 || (s->line & 0x3fe) != RASTER_PHASE ||
        (s->beam & 0x3fe) != RASTER_PHASE || s->edge_hi - s->edge_lo >= 128 ||
        s->offer_lo - s->edge_hi < RASTER_AGE || s->offer_lo - s->edge_hi >= RASTER_AGE + 64 ||
        s->offer_hi - s->offer_lo >= 64 || !s->polls ||
        s->cursor_lo - s->offer_hi < r->age || s->cursor_hi - s->cursor_lo >= 256)
        r->flags |= BAD_PHASE;
    if (!r->target && (s->polls != 1 || s->cursor_lo - s->offer_hi - r->age >= 48))
        r->flags |= BAD_PHASE;
    if (r->observer == NCC_IRQ && !(s->current & MI_DP))
        r->flags |= BAD_IRQ;
    if (!word && r->observer != NCC_IRQ &&
        (s->current < p->list || s->current > p->end || (s->current & 7) ||
         (r->target && s->current < r->target)))
        r->flags |= BAD_DMA;

    const uint32_t start = s->offer_hi ? s->offer_hi : TICKS_READ();
    while (TICKS_READ() - start < NCC_LIMIT) {}
    r->settled_count = TICKS_READ();
    r->settled_mi = *mi;
    r->current = dp[2];
    r->status = dp[3];
    r->final_beam = vi[4];
    r->tmem_ticks = dp[MTC_TMEM_COUNTER] - tmem;
    r->ri_after = *(const volatile uint32_t *)FOOTPRINT_RI;
    if (dp[0] != p->list || dp[1] != p->end || r->current != p->end ||
        r->status & DPC_IDLE_MASK || r->tmem_ticks)
        r->flags |= BAD_DMA;
    *mi_mode = 0x800;
    fence();
    r->ack = *mi;
    if (!(r->settled_mi & MI_DP) || (r->ack & MI_DP))
        r->flags |= BAD_IRQ;
    if (!quiet() || vi[0] != VI_CONTROL || vi[1] != p->scan || vi[2] != PTP_PITCH ||
        vi[9] != horizontal || vi[10] != V_WINDOW || vi[12] != 512 || vi[13] != 1024 ||
        !(r->ri_before & r->ri_after & 0x20000))
        r->flags |= BAD_PHASE;
    if (word) {
        r->settled_value = *(volatile const uint32_t *)(uintptr_t)address;
        for (unsigned shift = 0; shift < 32; shift += 16) {
            const uint16_t seen = r->value >> shift, settled = r->settled_value >> shift;
            if (settled == BG || (seen != BG && seen != settled))
                r->flags |= BAD_RENDER;
        }
    }
    const volatile uint32_t *const list = UncachedAddr(COMMANDS);
    const volatile uint32_t *const source = UncachedAddr(pressure_ram(PTP_SOURCE));
    const unsigned words = LB_LONG_BYTES / 4;
    r->command_hash = hash(list, NCC_LIST_BYTES / 4);
    if (r->command_hash != expected || list[-1] != NCC_LIST_GUARD || list[NCC_LIST_BYTES / 4] != NCC_LIST_GUARD ||
        hash(source, words) != p->source_hash || source[-2] != LB_SOURCE_GUARD || source[-1] != LB_SOURCE_GUARD ||
        source[words] != LB_SOURCE_GUARD || source[words + 1] != LB_SOURCE_GUARD)
        r->flags |= BAD_RENDER;
    return !(r->flags & (BAD_SETUP | BAD_DMA | BAD_IRQ));
}

static inline void ncc_target(struct ncc_row *r, const struct ncc_header *p, uint32_t seed)
{
    if (r->observer == NCC_TERMINAL)
        r->target = p->end;
    else if (r->observer == NCC_IRQ)
        r->target = MI_DP;
    else if (r->observer >= NCC_CREDIT_1 && seed != p->end) {
        const uint32_t offset = (r->observer - NCC_CREDIT_1) * PTP_TRIANGLE_WORDS * 4 + 8;
        if (p->end - seed >= offset)
            r->target = seed + offset;
    }
}

static NCC_CODE void raster_no_z_credit(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC || get_memory_size() != 0x800000) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_rdp_video(result))
        return;
    const uint32_t status = C0_STATUS();
    C0_WRITE_STATUS(status & ~1u);
    struct ncc_header *const p = &ncc_report.header;
    *p = (struct ncc_header){
        .magic = NCC_MAGIC, .version = 2, .count = NCC_ROWS, .stride = sizeof(struct ncc_row),
        .list = PhysicalAddr(COMMANDS), .end = PhysicalAddr(COMMANDS) + NCC_LIST_BYTES,
        .scan = PhysicalAddr(SCAN), .color = PTP_COLOR, .source = PTP_SOURCE, .code = RASTER_CODE,
        .draw_qwords = PTP_TRIANGLE_WORDS / 2, .leading = NCC_LEADING, .phase = RASTER_PHASE,
        .age = RASTER_AGE, .step = NCC_STEP, .mode = MTE_RENDER_MODE, .v_window = V_WINDOW, .h_open = H_OPEN,
        .seed_age = NCC_SEED_AGE, .sp = *sp, .vi_control = VI_CONTROL,
    };
    for (unsigned i = 0; i < sizeof ncc_xy / sizeof *ncc_xy; ++i)
        p->taps[i] = PTP_COLOR + (ncc_xy[i][1] * PTP_PITCH + ncc_xy[i][0]) * 2;
    narrow_seed();
    p->scan_hash = hash(UncachedAddr(SCAN), SCAN_WORDS);
    p->source_hash = ptp_source();
    accu_install_code(ACCU_SCRATCH(narrow_offer_code), accu_no_z_credit_poll, RIGHT_EDGE_CODE_BYTES);
    for (unsigned v = 0; v < VISITS; ++v)
        for (unsigned i = 0; i < NCC_VISIBILITY * NCC_PADDING; ++i) {
            const unsigned arm = v ? NCC_VISIBILITY * NCC_PADDING - i - 1 : i;
            const unsigned visible = arm / NCC_PADDING, padding = arm % NCC_PADDING;
            if (!texture_scanout_video(p->scan, visible ? H_OPEN : 0)) {
                p->flags |= BAD_SETUP;
                goto export;
            }
            uint32_t seed = 0;
            for (unsigned j = 0; j < NCC_COHORT; ++j) {
                const unsigned key = v ? NCC_CUTS - j : j - 1;
                const struct ncc_cut cut = j ? ncc_cuts[key] : (struct ncc_cut){NCC_SEED_AGE, NCC_CURRENT};
                struct ncc_row *const r = &ncc_report.rows[p->complete++];
                *r = (struct ncc_row){
                    .sequence = p->complete, .visit = v, .visible = visible, .padding = padding,
                    .observer = cut.observer, .age = cut.age,
                };
                ncc_target(r, p, seed);
                const bool word = r->observer > NCC_CURRENT && r->observer < NCC_TAPS;
                const uint32_t address = word ? p->taps[r->observer - 1] : 0;
                bool complete = ncc_prime(p, r, PTP_HEIGHT);
                if (complete) {
                    complete = ncc_measure(p, r, address, ncc_stage(r->padding));
                    r->color_hash = ncc_color(r);
                    if (r->sequence > 1 && (r->initial != ncc_report.rows[0].initial ||
                                            r->color_hash != ncc_report.rows[0].color_hash))
                        r->flags |= BAD_PAIR;
                }
                p->flags |= r->flags;
                if (!complete)
                    goto export;
                if (!j)
                    seed = r->value;
            }
        }
export:
    if (hash(UncachedAddr(SCAN), SCAN_WORDS) != p->scan_hash)
        p->flags |= BAD_RENDER;
    C0_WRITE_STATUS(status);
    const size_t bytes = offsetof(struct ncc_packet, rows) + p->complete * sizeof(struct ncc_row);
    data_cache_hit_writeback(p, bytes);
    accu_probe_capture(ACCU_RDP_SECOND_YIELD_PUBLICATION, &ncc_report, bytes);
    accu_exact(result, p->flags, 0);
}

#undef NCC_CODE
#undef NCC_DATA
