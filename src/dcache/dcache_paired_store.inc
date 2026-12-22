#include "dcache_paired_store_layout.h"

#define WPS_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.130.paired_store")))
#define WPS_DATA __attribute__((section(".rodata.accu64.after_scopes.final.130.paired_store")))

enum { WPS_WARM, WPS_NEAR_DIRTY, WPS_FAR_DIRTY, WPS_NEAR_CLEAN };
enum {
    WPS_MAGIC = 0x57505331, /* WPS1 */
    WPS_NEAR_OFFSET = DWS_VICTIM_OFFSET,
    WPS_AA3 = 3u << 8,
    WPS_TAG_ERROR = 32, WPS_WRITEBACK_ERROR = 64, WPS_PHASE_ERROR = 128,
};

struct wps_case { uint16_t lines; uint8_t state, aa3; };
static const struct wps_case wps_cells[] WPS_DATA = {
    {64, WPS_NEAR_DIRTY, 0}, {256, WPS_NEAR_DIRTY, 0},
    {512, WPS_NEAR_DIRTY, 0}, {1024, WPS_NEAR_DIRTY, 0},
    {64, WPS_FAR_DIRTY, 0}, {256, WPS_FAR_DIRTY, 0},
    {512, WPS_FAR_DIRTY, 0}, {1024, WPS_FAR_DIRTY, 0},
    {64, WPS_NEAR_CLEAN, 0}, {256, WPS_NEAR_CLEAN, 0}, {512, WPS_NEAR_CLEAN, 0},
    {64, WPS_WARM, 0}, {256, WPS_WARM, 0}, {512, WPS_WARM, 0},
    {64, WPS_NEAR_DIRTY, 1}, {256, WPS_NEAR_DIRTY, 1},
    {512, WPS_NEAR_DIRTY, 1}, {1024, WPS_NEAR_DIRTY, 1}, {512, WPS_WARM, 1},
};
static const uint8_t wps_default[] WPS_DATA = {0, 1, 3, 5, 9, 11};
enum { WPS_CELLS = sizeof wps_cells / sizeof *wps_cells, WPS_ROWS = 4 * WPS_CELLS };

struct wps_sample {
    uint32_t lines, age, anchor, pre_state, witness;
    uint32_t pre_errors, pre_first, pre_last, prime;
    uint32_t previous, beam, edge_lo, edge_hi, open, close, sync, ordered, word;
    uint32_t end_lo, end_beam, end_hi, post_errors, post_first, post_last, retain_lo, retain_hi;
};
struct wps_row {
    uint32_t visit, cell, state, aa3, forward, flags;
    uint32_t vi_control, h_start, ri_before, ri_after, mi_before, mi_after;
    uint32_t eviction_errors, data_errors, first_backing, final_victim;
    struct wps_sample sample;
};
struct wps_packet {
    uint32_t magic, version, full, complete, expected, flags, stride, elapsed;
    uint32_t target, near, far, code, loop_pc, stack_top, scan, scan_hash;
    uint32_t vi[VI_REGS];
    struct accu_result grade;
    struct wps_row rows[WPS_ROWS];
};
_Static_assert(sizeof(struct wps_sample) == WPS_SAMPLE_BYTES &&
               offsetof(struct wps_sample, open) == WPS_OPEN &&
               offsetof(struct wps_sample, retain_hi) == WPS_RETAIN_HI &&
               sizeof(struct wps_sample) <= ACCU_cache_triples_live_BYTES &&
               sizeof(struct wps_row) == 168 && offsetof(struct wps_packet, rows) == 136 &&
               ACCU_probe_packet_OFFSET + sizeof(struct wps_packet) <= ACCU_cache_triples_live_OFFSET,
               "Paired store assembly and packet layout");
_Static_assert(WPS_CACHE_BYTES == CACHE_BYTES &&
               (TARGET_OFFSET - WPS_NEAR_OFFSET) % CACHE_BYTES == 0 &&
               WPS_NEAR_OFFSET + CACHE_BYTES + 2 * GUARDS * 4 < TARGET_OFFSET &&
               TARGET_OFFSET + 2 * CACHE_BYTES + GUARDS * 4 < SCREEN_OFFSET,
               "Alias, recycled target and display memory are disjoint");
_Static_assert(WPS_IMAGE_BYTES + 80 <= WPS_STACK_TOP &&
               WPS_STACK_TOP <= ACCU_cache_probe_arena_BYTES,
               "The uncached sampler stack is disjoint from installed code");

extern const uint32_t wps_image[], wps_loop[], wps_forward[];

static WPS_CODE void wps_install(uint32_t *code, bool forward)
{
    accu_install_code(code, wps_image, WPS_IMAGE_BYTES);
    if (forward) {
        uint32_t *const loop = code + ((uintptr_t)wps_loop - (uintptr_t)wps_image) / 4;
        accu_install_code(loop + 4, &wps_forward[0], 4);
        accu_install_code(loop + 6, &wps_forward[1], 4);
    }
}

static WPS_CODE unsigned wps_words(const volatile uint32_t *ram, int first, int last,
                                   unsigned role, int written)
{
    unsigned errors = 0;
    for (int i = first; i < last; ++i) {
        uint32_t want = wvs_seed(role, i);
        if (i >= 0 && i < written) {
            if (role == 0)
                want = WPS_WRITE_WORD;
            else if ((i & 3) == 3)
                want = WPS_VICTIM_WORD;
        }
        errors += ram[i] != want;
    }
    return errors;
}

static WPS_CODE void wps_payload(struct wps_row *r, uint32_t *const buffers[3],
                                int words, int resident, unsigned original_role, unsigned witness_role)
{
    const bool dirty = r->state == WPS_NEAR_DIRTY || r->state == WPS_FAR_DIRTY;
    const int spilled = words - resident;
    const volatile uint32_t *const ram = UncachedAddr(buffers[0]);
    r->first_backing = ram[0];
    r->final_victim = ((const volatile uint32_t *)UncachedAddr(buffers[witness_role]))[resident - 1];
    const uint32_t witness_value = spilled ? WPS_WRITE_WORD :
        dirty ? WPS_VICTIM_WORD : wvs_seed(witness_role, resident - 1);
    r->eviction_errors = wps_words(ram, -GUARDS, spilled, 0, spilled) +
                        (r->sample.word != witness_value) +
                        ((spilled || witness_role) && r->final_victim != witness_value);

    for (unsigned role = 1; role <= 2; ++role)
        r->eviction_errors += wps_words(UncachedAddr(buffers[role]), -GUARDS, resident + GUARDS,
                                        role, dirty && role == original_role ? resident : 0);
    r->data_errors = (r->sample.prime != wvs_seed(0, 1)) +
                     (r->sample.retain_lo != wvs_seed(0, spilled)) +
                     (r->sample.retain_hi != wvs_seed(0, words - 1));
    data_cache_hit_writeback_invalidate(buffers[0] + spilled, resident * sizeof(uint32_t));
    r->data_errors += wps_words(ram, spilled, words + GUARDS, 0, words);
    if (r->data_errors)
        r->flags |= BAD_DATA;

    if (r->eviction_errors)
        r->flags |= WPS_WRITEBACK_ERROR;
}

static WPS_CODE void wps_measure(struct wps_row *r, struct wps_packet *p, uint32_t *const buffers[3],
                                unsigned lines)
{
    uint32_t *const code = (void *)p->code;
    const unsigned role = r->state == WPS_WARM ? 0 : r->state == WPS_FAR_DIRTY ? 2 : 1;
    const bool dirty = r->state == WPS_NEAR_DIRTY || r->state == WPS_FAR_DIRTY;
    const int words = lines * 4;
    const int capacity = CACHE_BYTES / sizeof(uint32_t);
    const int resident = words < capacity ? words : capacity;

    const unsigned witness_role = words > capacity ? 0 : role;
    volatile struct wps_sample *const live = UncachedAddr(ACCU_SCRATCH(cache_triples_live));
    wps_install(code, r->forward);
    for (unsigned i = 0; i < 3; ++i)
        dws_seed(buffers[i], i ? resident : words, i);
    live->lines = lines;
    live->age = WVS_DELAY;
    live->anchor = p->full ? HALF_LINE : 0;
    live->pre_state = dirty ? WPS_PREPARE_DIRTY : 0;
    live->witness = (uintptr_t)UncachedAddr(buffers[witness_role] + resident - 1);

    struct devices before, after;
    sample_devices(&before);
    r->mi_before = before.mi;
    r->ri_before = *wvs_ri;
    r->vi_control = vi[0];
    r->h_start = vi[9];
    if (!quiet(&before) || ai[2] || !(r->ri_before & WVS_REFRESH_ENABLED)) {
        r->flags |= BAD_DEVICE;
        return;
    }
    typedef unsigned (*worker)(uint32_t *, uint32_t *, volatile struct wps_sample *, uintptr_t);

    if (((worker)code)(buffers[0], buffers[role], live, p->stack_top)) {
        r->flags |= BAD_EDGE;
        return;
    }
    r->sample = *live;
    sample_devices(&after);
    r->mi_after = after.mi;
    r->ri_after = *wvs_ri;
    if (!quiet(&after) || ai[2] || before.start != after.start || before.end != after.end ||
        before.current != after.current || ((r->ri_before ^ r->ri_after) & ~0x10000u))
        r->flags |= BAD_DEVICE;

    if (r->h_start || vi[9] || r->vi_control != (VI_CONTROL | (r->aa3 ? WPS_AA3 : 0)) ||
        vi[0] != r->vi_control || vi[1] != p->scan || vi[2] != 320 ||
        vi[10] != 0x002501ff || vi[12] != 512 || vi[13] != 1024)
        r->flags |= BAD_VIDEO;

    const struct wps_sample *const c = &r->sample;
    if (c->beam != c->previous + 2 || c->beam < 128 || c->beam > 400 ||
        (p->full && c->beam != HALF_LINE) ||
        c->edge_hi - c->edge_lo > 128 || c->open - c->edge_hi < WVS_DELAY ||
        c->open - c->edge_hi > WVS_DELAY + 16 || c->close - c->open >= 250000 ||
        c->sync - c->close > 256 || c->ordered - c->sync > 512 ||
        c->end_hi - c->end_lo > 128 || c->end_beam < c->beam || c->end_beam >= 511)
        r->flags |= BAD_EDGE;
    if (c->pre_errors || c->post_errors)
        r->flags |= WPS_TAG_ERROR;
    wps_payload(r, buffers, words, resident, role, witness_role);
}

static WPS_CODE bool wps_video(unsigned aa3)
{
    const unsigned control = VI_CONTROL | (aa3 ? WPS_AA3 : 0);
    if (vi[0] == control)
        return true;
    if (!wait_line(522))
        return false;
    vi[0] = control;
    fence();
    return wait_line(0);
}

struct wps_band {
    uint16_t issue[2];
    uint16_t order;
    uint8_t suffix[2];
};

/* NTSC direct-SC64 calibration (docs/qualification/memory.md).
   Differences between either order can change sign within overlapping
   launch brackets. Bound their magnitude separately from absolute issue
   and the suffix. The warm loop has 14 instruction slots per line
   (VR4300 UM §§4.6.7 and 6.3.3). */
static const struct wps_band wps_bands[WPS_CELLS] WPS_DATA = {
    {{2248, 2253}, 5, {21, 26}}, /* 0: 64 lines, state 1, AA0 */
    {{9172, 9188}, 11, {21, 26}}, /* 1: 256 lines, state 1, AA0 */
    {{18353, 18377}, 12, {21, 26}}, /* 2: 512 lines, state 1, AA0 */
    {{36714, 36754}, 12, {21, 26}}, /* 3: 1024 lines, state 1, AA0 */
    {{1681, 1686}, 5, {18, 22}}, /* 4: 64 lines, state 2, AA0 */
    {{6859, 6875}, 12, {18, 22}}, /* 5: 256 lines, state 2, AA0 */
    {{13703, 13727}, 12, {18, 22}}, /* 6: 512 lines, state 2, AA0 */
    {{32059, 32099}, 12, {21, 26}}, /* 7: 1024 lines, state 2, AA0 */
    {{1634, 1639}, 5, {20, 25}}, /* 8: 64 lines, state 3, AA0 */
    {{6639, 6655}, 10, {20, 25}}, /* 9: 256 lines, state 3, AA0 */
    {{13279, 13302}, 11, {20, 25}}, /* 10: 512 lines, state 3, AA0 */
    {{448, 449}, 5, {20, 25}}, /* 11: 64 lines, state 0, AA0 */
    {{1792, 1793}, 5, {20, 25}}, /* 12: 256 lines, state 0, AA0 */
    {{3584, 3585}, 5, {20, 25}}, /* 13: 512 lines, state 0, AA0 */
    {{2248, 2253}, 5, {21, 26}}, /* 14: 64 lines, state 1, AA3 */
    {{9159, 9179}, 15, {21, 26}}, /* 15: 256 lines, state 1, AA3 */
    {{18339, 18367}, 16, {21, 26}}, /* 16: 512 lines, state 1, AA3 */
    {{36699, 36743}, 16, {21, 26}}, /* 17: 1024 lines, state 1, AA3 */
    {{3584, 3585}, 5, {20, 25}}, /* 18: 512 lines, state 0, AA3 */
};

/* The first store can leave an allocation in progress when the second issues.
 * Interpret the two stores as one sequence at the selected spacing. */
static WPS_CODE void wps_grade(struct accu_result *result, struct wps_packet *p)
{
    if (!p->flags)
        for (unsigned i = 0; i < p->complete; i += 2) {
            struct wps_row *const a = &p->rows[i];
            struct wps_row *const b = &p->rows[i + 1];
            const struct wps_sample *const x = &a->sample, *const y = &b->sample;
            if (x->open - x->edge_hi > y->open - y->edge_lo ||
                y->open - y->edge_hi > x->open - x->edge_lo ||
                (p->full && x->beam != y->beam)) {
                a->flags |= WPS_PHASE_ERROR;
                p->flags |= WPS_PHASE_ERROR;
            }
        }

    accu_exact(result, p->flags, 0);
    if (p->flags)
        return;
    for (unsigned i = 0; i < p->complete; i += 2) {
        const struct wps_row *const a = &p->rows[i], *const b = &p->rows[i + 1];
        const struct wps_band *const band = &wps_bands[a->cell];
        const int32_t x = a->sample.close - a->sample.open;
        const int32_t y = b->sample.close - b->sample.open;
        const int32_t change = a->forward ? x - y : y - x;
        /* Default takes the next eligible halfline. Keep the fixed-age
           phasing but allow the refresh history across those lines. */
        const int32_t absolute = p->full || a->state == WPS_WARM ? 0 : 6 + a->sample.lines / 8;
        const int32_t order_slack = p->full || a->state == WPS_WARM ? 0 : 12 + a->sample.lines / 32;
        const int32_t order_limit = band->order + order_slack;
        accu_timing_check(result, x, band->issue[0] - absolute, band->issue[1] + absolute);
        accu_timing_check(result, y, band->issue[0] - absolute, band->issue[1] + absolute);
        accu_timing_check(result, change, -order_limit, order_limit);
        accu_timing_check(result, a->sample.ordered - a->sample.close, band->suffix[0], band->suffix[1]);
        accu_timing_check(result, b->sample.ordered - b->sample.close, band->suffix[0], band->suffix[1]);
    }
}

static WPS_CODE void wps_run(struct accu_result *result, bool full)
{
    if (get_tv_type() != TV_NTSC || get_memory_size() < LOW_REGION + 2 * REGION_BYTES) {
        accu_skip(result, get_tv_type() != TV_NTSC ? ACCU_SKIP_TV_REGION : ACCU_SKIP_EXPANSION);
        return;
    }
    if (!accu_probe_claim_ai_video(result))
        return;
    C0_WRITE_STATUS(C0_STATUS() & ~1u);

    const uint32_t start = TICKS_READ();
    struct wps_packet *const p = (void *)ACCU_SCRATCH(probe_packet);
    uint32_t *const screen = &regions[0].words[SCREEN_OFFSET / 4];
    uint32_t *const buffers[] = {
        &regions[0].words[TARGET_OFFSET / 4], &regions[0].words[WPS_NEAR_OFFSET / 4],
        &regions[1].words[WPS_NEAR_OFFSET / 4],
    };
    const unsigned cells = full ? WPS_CELLS : sizeof wps_default / sizeof *wps_default;
    const unsigned visits = full ? 2 : 1;

    memset(p, 0, sizeof *p);
    p->magic = WPS_MAGIC;
    p->version = 1;
    p->full = full;
    p->expected = visits * cells * 2;
    p->stride = sizeof(struct wps_row);
    p->target = PhysicalAddr(buffers[0]);
    p->near = PhysicalAddr(buffers[1]);
    p->far = PhysicalAddr(buffers[2]);
    p->code = (uintptr_t)ACCU_SCRATCH(cache_probe_arena);
    p->loop_pc = p->code + ((uintptr_t)wps_loop - (uintptr_t)wps_image);
    p->stack_top = (uintptr_t)UncachedAddr((void *)(p->code + WPS_STACK_TOP));
    p->scan = PhysicalAddr(screen);
    p->scan_hash = dws_fill_scanout(screen);

    if (!drain_empty_ai() || !accu_probe_quiet_ntsc_video() || !configure_vi_at(p->vi, p->scan)) {
        p->flags |= BAD_DEVICE;
        goto finish;
    }
    for (unsigned visit = 0; visit < visits; ++visit)
        for (unsigned c = 0; c < cells; ++c) {
            const unsigned slot = visit ? cells - c - 1 : c;
            const unsigned cell = full ? slot : wps_default[slot];
            const struct wps_case setup = wps_cells[cell];
            if (!wps_video(setup.aa3)) {
                p->flags |= BAD_VIDEO;
                goto finish;
            }
            for (unsigned order = 0; order < 2; ++order) {
                struct wps_row *const r = &p->rows[p->complete++];
                r->visit = visit;
                r->cell = cell;
                r->state = setup.state;
                r->aa3 = setup.aa3;
                r->forward = order ^ visit;
                wps_measure(r, p, buffers, setup.lines);
                p->flags |= r->flags;
                if (r->flags & (BAD_EDGE | BAD_VIDEO | BAD_DEVICE))
                    goto finish;
            }
        }

    if (dws_scanout_hash(screen) != p->scan_hash)
        p->flags |= BAD_DATA;
finish:
    if (p->complete != p->expected)
        p->flags |= BAD_EDGE;
    wps_grade(result, p);
    p->grade = *result;
    p->elapsed = TICKS_READ() - start;
    const size_t bytes = offsetof(struct wps_packet, rows) + p->complete * sizeof(struct wps_row);

    data_cache_hit_writeback(p, bytes);
    accu_probe_capture(full ? PROBE_ID : WPS_ID, p, bytes);
}

static WPS_CODE void paired_store_full(struct accu_result *result)
{
    wps_run(result, true);
}

static WPS_CODE void paired_store_default(struct accu_result *result)
{
    wps_run(result, false);
}

#undef WPS_CODE
#undef WPS_DATA
