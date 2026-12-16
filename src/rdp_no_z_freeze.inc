#include "rdp_no_z_freeze_layout.h"

#define NZF_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.115.no_z_freeze")))
#define NZF_DATA __attribute__((section(".rodata.accu64.after_scopes.final.115.no_z_freeze")))

enum {
    NZF_MAGIC = 0x4e5a4631, /* NZF1 */
    NZF_SET_FREEZE = 8, NZF_CLEAR_FREEZE = 4, NZF_FROZEN = 2,
    NZF_CUTS = 4, NZF_OBSERVERS = 4, NZF_MODES = 2, NZF_VIDEO = 2,
    NZF_ARMS = NZF_CUTS * NZF_OBSERVERS * NZF_MODES * NZF_VIDEO,
    NZF_ROWS = VISITS * NZF_ARMS,
};

static const struct nzf_cut {
    uint16_t age[NZF_VIDEO];
    uint8_t x, y;
} nzf_cuts[NZF_CUTS] NZF_DATA = {
    {{1088, 1344}, 20, 12},
    {{8064, 9024}, 68, 48},
    {{10816, 12096}, 22, 76},
    {{11008, 12288}, 22, 76},
};

struct nzf_span { uint32_t lo, hi; };
struct nzf_read { struct nzf_span span; uint32_t value; };
struct nzf_snapshot {
    struct nzf_span span;
    uint32_t words[NZF_STRIP_WORDS + 2];
};
struct nzf_live {
    struct raster_sample timing;
    uint32_t address, age, observer, set_word, clear_word, early_address, late_address;
    struct nzf_span set, clear;
    struct nzf_snapshot first, second;
    struct nzf_read before, last, next;
    uint32_t polls;
};
struct nzf_row {
    uint32_t sequence, visit, visible, cut, freeze, observer, flags;
    uint32_t strip, marker, initial;
    uint32_t ri_before, ri_after, vi_control, vi_origin, vi_h, vi_v, vi_width, vi_x, vi_y;
    uint32_t settled_count, settled_current, settled_status, settled_mi, ack, final_beam, tmem_ticks;
    uint32_t command_hash, color_hash, settled_marker, settled_words[NZF_STRIP_WORDS + 2];
    struct nzf_live live;
};
struct nzf_header {
    uint32_t magic, version, count, complete, flags, stride, per_visit;
    uint32_t start, end, color, scan, source, code, leading, mode;
    uint32_t line, age, height, pitch, early, late, first_age, second_age, pre_age, thaw_age, poll_step, poll_limit;
    uint32_t command_hash, primer_hash, scan_hash, source_hash, color_hash;
};
struct nzf_packet {
    struct nzf_header header;
    struct nzf_row rows[NZF_ROWS];
};
#define nzf_report (*(struct nzf_packet *)ACCU_SCRATCH(probe_packet))
#define nzf_scratch (*(struct nzf_live *)(ACCU_SCRATCH(probe_packet) + NARROW_LIVE_OFFSET))

extern const uint32_t accu_no_z_freeze_poll[];

_Static_assert(offsetof(struct nzf_live, address) == NZF_ADDRESS &&
               offsetof(struct nzf_live, age) == NZF_AGE && offsetof(struct nzf_live, observer) == NZF_OBSERVER &&
               offsetof(struct nzf_live, set_word) == NZF_SET_WORD && offsetof(struct nzf_live, clear_word) == NZF_CLEAR_WORD &&
               offsetof(struct nzf_live, early_address) == NZF_EARLY_ADDRESS &&
               offsetof(struct nzf_live, late_address) == NZF_LATE_ADDRESS &&
               offsetof(struct nzf_live, set) == NZF_SET && offsetof(struct nzf_live, clear) == NZF_CLEAR &&
               offsetof(struct nzf_live, first) == NZF_FIRST && offsetof(struct nzf_live, second) == NZF_SECOND &&
               offsetof(struct nzf_live, before) == NZF_BEFORE && offsetof(struct nzf_live, last) == NZF_LAST &&
               offsetof(struct nzf_live, next) == NZF_NEXT && offsetof(struct nzf_live, polls) == NZF_POLLS &&
               sizeof(struct nzf_live) == NZF_LIVE_BYTES && sizeof(struct nzf_row) == 380 &&
               offsetof(struct nzf_packet, rows) == 128 && sizeof nzf_report <= NARROW_LIVE_OFFSET &&
               NARROW_LIVE_OFFSET + sizeof nzf_scratch <= ACCU_probe_packet_BYTES &&
               BG * 0x10001u == NZF_BACKGROUND, "NZF1 fixed visitor and mailbox layouts");

static inline uint32_t nzf_pixel(unsigned x, unsigned y)
{
    return PTP_COLOR + 2 * (y * PTP_PITCH + x);
}

static inline uint32_t nzf_word(uint32_t address)
{
    return *(volatile const uint32_t *)(uintptr_t)(0xa0000000u | address);
}

static inline bool nzf_valid_color(uint32_t sample, uint32_t after)
{
    for (unsigned shift = 0; shift < 32; shift += 16) {
        const uint16_t pixel = sample >> shift;
        if (pixel != BG && pixel != (uint16_t)(after >> shift))
            return false;
    }
    return true;
}

static inline bool nzf_paced(struct nzf_span span, uint32_t anchor, uint32_t age, uint32_t width)
{
    return span.lo - anchor - age < 40 && span.hi - span.lo < width;
}

static inline bool nzf_cursor(const struct nzf_header *h, uint32_t cursor)
{
    return cursor >= h->start && cursor <= h->end && !(cursor & 7);
}

static NZF_CODE void nzf_windows(const struct nzf_header *h, struct nzf_row *r)
{
    const struct nzf_live *const s = &r->live;
    const struct raster_sample *const b = &s->timing;
    if ((b->previous & 0x3fe) != RASTER_PHASE - 2 || (b->line & 0x3fe) != RASTER_PHASE ||
        (b->beam & 0x3fe) != RASTER_PHASE || b->edge_hi - b->edge_lo >= 128 ||
        b->offer_lo - b->edge_hi - RASTER_AGE >= 64 || b->offer_hi - b->offer_lo >= 64 ||
        !nzf_paced(s->set, b->offer_hi, s->age, 64) || !nzf_paced(s->clear, s->set.hi, NZF_THAW_AGE, 64) ||
        !nzf_paced(s->before.span, s->set.hi, NZF_PRE_AGE, 96) ||
        (int32_t)(s->clear.lo - s->before.span.hi) < 0 ||
        (s->next.span.hi && ((int32_t)(s->next.span.lo - s->clear.hi) < 0 ||
                            s->next.span.hi - s->next.span.lo >= 128 ||
                            (int32_t)(s->next.span.lo - s->last.span.hi) < 0)))
        r->flags |= BAD_PHASE;
    if (r->observer <= NZF_STRIP &&
        (!nzf_paced(s->first.span, s->set.hi, NZF_FIRST_AGE, 384) ||
         !nzf_paced(s->second.span, s->set.hi, NZF_SECOND_AGE, 384) ||
         (int32_t)(s->before.span.lo - s->second.span.hi) < 0))
        r->flags |= BAD_PHASE;
    if (r->observer == NZF_CURSOR &&
        (!nzf_cursor(h, s->first.words[0]) || !nzf_cursor(h, s->second.words[0]) ||
         !nzf_cursor(h, s->before.value) || (s->next.span.hi && !nzf_cursor(h, s->next.value)) ||
         !!(s->first.words[1] & NZF_FROZEN) != (bool)r->freeze ||
         !!(s->second.words[1] & NZF_FROZEN) != (bool)r->freeze))
        r->flags |= BAD_DMA;
    if (r->observer == NZF_STRIP && !nzf_cursor(h, s->before.value))
        r->flags |= BAD_DMA;
}

static NZF_CODE void nzf_samples(const struct nzf_header *h, struct nzf_row *r)
{
    const struct nzf_live *const s = &r->live;
    if (r->observer >= NZF_COLOR) {
        r->settled_marker = nzf_word(r->marker);
        if (!nzf_valid_color(s->before.value, r->settled_marker) ||
            (s->next.span.hi && !nzf_valid_color(s->next.value, r->settled_marker)) ||
            r->settled_marker == NCC_CLEAR)
            r->flags |= BAD_RENDER;
    } else if (r->observer == NZF_STRIP) {
        for (unsigned i = 0; i < NZF_STRIP_WORDS + 2; ++i) {
            const unsigned address = i < NZF_STRIP_WORDS ? r->strip + 4 * i :
                                     i == NZF_STRIP_WORDS ? h->early : h->late;
            const uint32_t after = nzf_word(address);
            r->settled_words[i] = after;
            if (!nzf_valid_color(s->first.words[i], after) || !nzf_valid_color(s->second.words[i], after) ||
                after == NCC_CLEAR)
                r->flags |= BAD_RENDER;
        }
    }
}

static NZF_CODE bool nzf_visit(struct nzf_header *h, struct nzf_row *r)
{
    struct ncc_header primer = {.primer_hash = h->primer_hash};
    struct ncc_row color = {0};
    if (!ncc_prime(&primer, &color, PTP_HEIGHT)) {
        r->flags |= BAD_SETUP;
        return false;
    }
    h->primer_hash = primer.primer_hash;
    r->flags |= color.flags;

    const struct nzf_cut *const cut = &nzf_cuts[r->cut];
    r->strip = nzf_pixel(cut->x, cut->y);
    r->marker = nzf_pixel(cut->x + 4, cut->y + (r->observer == NZF_FOLLOWING ? 3 : 0));
    const uint32_t address = r->observer == NZF_CURSOR ? NCC_CURSOR :
                             0xa0000000u | (r->observer == NZF_STRIP ? r->strip : r->marker);
    if (r->observer >= NZF_COLOR && nzf_word(r->marker) != NCC_CLEAR)
        r->flags |= BAD_RENDER;
    nzf_scratch = (struct nzf_live){
        .timing = {.start = h->start, .end = h->end},
        .address = address, .age = cut->age[r->visible], .observer = r->observer,
        .set_word = r->freeze ? NZF_SET_FREEZE : 0, .clear_word = r->freeze ? NZF_CLEAR_FREEZE : 0,
        .early_address = 0xa0000000u | h->early, .late_address = 0xa0000000u | h->late,
    };

    r->initial = dp[2];
    const uint32_t tmem = dp[MTC_TMEM_COUNTER];
    r->ri_before = *(const volatile uint32_t *)FOOTPRINT_RI;
    ((void (*)(struct nzf_live *))(uintptr_t)RASTER_CODE)(&nzf_scratch);
    r->live = nzf_scratch;
    if (!r->live.timing.offer_hi) {
        r->flags |= BAD_PHASE;
        return false;
    }
    if (!r->live.clear.hi) {
        dp[3] = NZF_CLEAR_FREEZE;
        fence();
        r->flags |= BAD_PHASE;
    }
    nzf_windows(h, r);

    while (TICKS_READ() - r->live.timing.offer_hi < NCC_LIMIT) {}
    r->settled_count = TICKS_READ();
    r->settled_mi = *mi;
    r->settled_current = dp[2];
    r->settled_status = dp[3];
    r->tmem_ticks = dp[MTC_TMEM_COUNTER] - tmem;
    r->final_beam = vi[4];
    r->ri_after = *(const volatile uint32_t *)FOOTPRINT_RI;
    if (dp[0] != h->start || dp[1] != h->end || r->settled_current != h->end ||
        r->settled_status & DPC_IDLE_MASK || r->tmem_ticks)
        r->flags |= BAD_DMA;
    *mi_mode = 0x800;
    fence();
    r->ack = *mi;
    if (!(r->settled_mi & MI_DP) || r->ack & MI_DP)
        r->flags |= BAD_IRQ;

    r->vi_control = vi[0];
    r->vi_origin = vi[1];
    r->vi_width = vi[2];
    r->vi_h = vi[9];
    r->vi_v = vi[10];
    r->vi_x = vi[12];
    r->vi_y = vi[13];
    if (!quiet() || r->vi_control != VI_CONTROL || r->vi_origin != h->scan ||
        r->vi_width != PTP_PITCH || r->vi_h != (r->visible ? H_OPEN : 0) ||
        r->vi_v != V_WINDOW || r->vi_x != 512 || r->vi_y != 1024 ||
        !(r->ri_before & r->ri_after & 0x20000))
        r->flags |= BAD_PHASE;

    const volatile uint32_t *const list = UncachedAddr(COMMANDS);
    const volatile uint32_t *const source = UncachedAddr(pressure_ram(PTP_SOURCE));
    const unsigned words = LB_LONG_BYTES / 4;
    r->command_hash = hash(list, NCC_LIST_BYTES / 4);
    if (r->command_hash != h->command_hash || list[-1] != NCC_LIST_GUARD || list[NCC_LIST_BYTES / 4] != NCC_LIST_GUARD ||
        hash(source, words) != h->source_hash || source[-2] != LB_SOURCE_GUARD ||
        source[-1] != LB_SOURCE_GUARD || source[words] != LB_SOURCE_GUARD || source[words + 1] != LB_SOURCE_GUARD)
        r->flags |= BAD_RENDER;
    nzf_samples(h, r);
    r->color_hash = ncc_color(&color);
    r->flags |= color.flags;
    if (r->sequence == 1)
        h->color_hash = r->color_hash;
    if (r->color_hash != h->color_hash)
        r->flags |= BAD_PAIR;
    return !(r->flags & (BAD_SETUP | BAD_IRQ)) && r->settled_current == h->end &&
           !(r->settled_status & DPC_IDLE_MASK);
}

static NZF_CODE void raster_no_z_freeze(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC || get_memory_size() != 0x800000) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_rdp_video(result))
        return;

    const uint32_t status = C0_STATUS();
    C0_WRITE_STATUS(status & ~1u);
    struct nzf_header *const h = &nzf_report.header;
    *h = (struct nzf_header){
        .magic = NZF_MAGIC, .version = 1, .count = NZF_ROWS, .stride = sizeof(struct nzf_row), .per_visit = NZF_ARMS,
        .start = PhysicalAddr(COMMANDS), .end = PhysicalAddr(COMMANDS) + NCC_LIST_BYTES,
        .color = PTP_COLOR, .scan = PhysicalAddr(SCAN), .source = PTP_SOURCE, .code = RASTER_CODE,
        .leading = NCC_LEADING, .mode = MTE_RENDER_MODE, .line = RASTER_PHASE, .age = RASTER_AGE,
        .height = PTP_HEIGHT, .pitch = PTP_PITCH, .early = nzf_pixel(24, 12), .late = nzf_pixel(18, 84),
        .first_age = NZF_FIRST_AGE, .second_age = NZF_SECOND_AGE, .pre_age = NZF_PRE_AGE, .thaw_age = NZF_THAW_AGE,
        .poll_step = NZF_POLL_STEP, .poll_limit = NZF_POLL_LIMIT,
    };
    narrow_seed();
    h->scan_hash = hash(UncachedAddr(SCAN), SCAN_WORDS);
    h->source_hash = ptp_source();
    accu_install_code(ACCU_SCRATCH(narrow_offer_code), accu_no_z_freeze_poll, RIGHT_EDGE_CODE_BYTES);
    h->command_hash = ncc_stage(0);
    unsigned last_visible = NZF_VIDEO;
    for (unsigned v = 0; v < VISITS; ++v)
        for (unsigned i = 0; i < NZF_ARMS; ++i) {
            unsigned key = v ? NZF_ARMS - 1 - i : i;
            const unsigned observer = key % NZF_OBSERVERS;
            key /= NZF_OBSERVERS;
            const unsigned freeze = key % NZF_MODES;
            key /= NZF_MODES;
            const unsigned cut = key % NZF_CUTS, visible = key / NZF_CUTS;
            if (last_visible != visible && !texture_scanout_video(h->scan, visible ? H_OPEN : 0)) {
                h->flags |= BAD_SETUP;
                goto export;
            }
            last_visible = visible;
            struct nzf_row *const r = &nzf_report.rows[h->complete++];
            *r = (struct nzf_row){
                .sequence = h->complete, .visit = v, .visible = visible, .cut = cut, .freeze = freeze, .observer = observer,
            };
            const bool usable = nzf_visit(h, r);
            h->flags |= r->flags;
            if (!usable)
                goto export;
        }
export:
    if (hash(UncachedAddr(SCAN), SCAN_WORDS) != h->scan_hash)
        h->flags |= BAD_RENDER;
    C0_WRITE_STATUS(status);
    accu_probe_capture(ACCU_RDP_SECOND_YIELD_PUBLICATION, h, sizeof *h + h->complete * h->stride);
    accu_exact(result, h->flags, 0);
    if (!h->flags)
        accu_exact(result, h->complete, h->count);
}

#undef NZF_CODE
#undef NZF_DATA
