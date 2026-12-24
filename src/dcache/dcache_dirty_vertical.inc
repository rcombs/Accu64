#include "cpu/count_phase.h"

#define DSV_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.108.dirty_vertical")))
#define DSV_DATA __attribute__((section(".rodata.accu64.after_scopes.final.108.dirty_vertical")))

enum {
    DSV_ID = 2455, DSP_ID = 2456, DSM_ID = 2457, DSV_MAGIC = 0x44535631, /* DSV1 */
    DSV_FULL = 1, DSV_LONG_CELLS = 6, DSV_EDGE_CELLS = 18, DSV_POST_CELLS = 3,
    DSV_CELLS = DSV_LONG_CELLS + DSV_EDGE_CELLS + DSV_POST_CELLS,
    DSM_CELLS = 16, DSV_ROWS = VISITS * (MODES * DSV_CELLS + DSM_CELLS),
};
enum { DSV_LONG, DSV_EDGE, DSV_POST, DSV_MERGE_NEAR, DSV_MERGE_FAR };
enum { DSV_NOP, DSV_UNCACHED, DSV_HIT };
enum { DSV_EMPTY = 0x03ff0000, DSV_PASS = 0x002501ff, DSV_SINK_PHYS = 0x601dc0 };
static const uint8_t dsm_gaps[] DSV_DATA = {0, 1, 2, 4};

struct dsv_tail {
    uint32_t prefix, sink, phase, pre_stamp[2], post_close, first_close, next_close;
    uint32_t last_open, last_close;
    uint32_t sink_data[4];
};
struct dsv_live {
    struct dws_sample sample;
    struct dsv_tail tail;
};
struct dsv_bank {
    uint32_t edge[3], end[3];
    uint32_t sync_open, terminal;
    uint32_t next_beam[3];
};
struct dsv_prefix_live {
    struct dsv_live stream;
    struct dsv_bank bank;
    uint32_t gap_entry;
};
struct dsv_row {
    uint32_t type, arm, vertical, sink_before[4], sink_after[4];
    struct dws_row store;
    struct dsv_tail tail;
};
struct dsv_report {
    uint32_t magic, version, complete, expected, flags, stride, profile, elapsed;
    uint32_t target, victim, origin, sink, code, first_pc, posted_pc, successor_pc;
    uint32_t initial_vi[VI_REGS], scan_hash;
    struct dsv_row row[DSV_ROWS];
};

_Static_assert(offsetof(struct dsv_live, tail) == DSV_PREFIX && sizeof(struct dsv_live) == DSV_WORK_BYTES &&
               offsetof(struct dsv_live, tail.pre_stamp) == DSV_PRE_STAMP &&
               offsetof(struct dsv_live, tail.next_close) == DSV_NEXT_CLOSE &&
               offsetof(struct dsv_live, tail.last_close) == DSV_LAST_CLOSE &&
               offsetof(struct dsv_live, tail.sink_data) == DSV_SINK_DATA &&
               sizeof(struct dsv_row) == 248 && offsetof(struct dsv_report, row) == 124 &&
               ACCU_probe_packet_OFFSET + sizeof(struct dsv_report) <= ACCU_cache_triples_live_OFFSET,
               "Dirty vertical stream wire layout");
_Static_assert((DSV_SINK_PHYS & 0x1fff) > 16 * 66 &&
               DSV_SINK_PHYS >= LOW_REGION + 2 * REGION_BYTES && DSV_SINK_PHYS + 32 < ACCU_EXPANSION_FIXTURE_END &&
               DWS_IMAGE_BYTES * 2 <= ACCU_cache_probe_arena_BYTES,
               "Uncached sink is in the separate expansion interval and misses short train indices");

extern const uint32_t dsv_image[], dsv_loop[], dsv_post_slots[], dsv_next_slots[];
extern const uint32_t dsv_burst_words[], dsv_successor_words[];
extern const uint32_t dsm_image[], dsm_loop[], dsm_first_slots[], dsm_second_slots[], dsm_hit_words[];
extern const uint32_t dse_image[], dse_loop[], dse_next_slots[];

static DSV_CODE void dsv_install(uint32_t *code, unsigned type, unsigned arm, unsigned gap)
{
    uint32_t *const image = code + DWS_IMAGE_BYTES / sizeof *code;
    if (type >= DSV_MERGE_NEAR) {
        const uint32_t *const words = dsm_hit_words + 6 * arm;
        memcpy(image, dsm_image, DWS_IMAGE_BYTES);
        /* Slide three stores through a fixed 27-slot group after each
           allocating SW. The 24 NOPs and branch PC are invariant. */
        memcpy(image + (dsm_first_slots - dsm_image) + gap, words, 3 * sizeof *image);
        memcpy(image + (dsm_second_slots - dsm_image) + gap, words + 3, 3 * sizeof *image);
        accu_install_code(code, image, DWS_IMAGE_BYTES);
        return;
    }
    memcpy(image, type == DSV_EDGE ? dse_image : dsv_image, DWS_IMAGE_BYTES);
    if (arm != DSV_NOP)
        memcpy(image + (dsv_post_slots - dsv_image), dsv_burst_words, 3 * sizeof *image);
    if (type != DSV_LONG) {
        uint32_t *const successor = image + (type == DSV_EDGE ? dse_next_slots - dse_image :
                                                               dsv_next_slots - dsv_image);
        successor[0] = dsv_successor_words[0];

        memcpy(successor + 2, dsv_successor_words + 1, 7 * sizeof *image);
    }
    accu_install_code(code, image, DWS_IMAGE_BYTES);
}

static DSV_CODE bool dsv_vertical_window(uint32_t vertical)
{
    if (!wait_line(514))
        return false;
    /* Reset the held fetch aperture in vertical blank. As in DWO1,
       Count supplies the dwell while the pixel type is disabled. */
    vi[0] = VI_CONTROL & ~3u;
    vi[9] = 0;
    vi[10] = vertical;
    fence();
    const uint32_t disabled = TICKS_READ();
    while (TICKS_READ() - disabled < 10000) {}
    vi[0] = VI_CONTROL;
    fence();
    return wait_line(0);
}

static DSV_CODE void dsv_seed_sink(uint32_t *sink)
{
    for (int i = -4; i < 8; ++i)
        sink[i] = wvs_seed(2, i);
    data_cache_hit_writeback_invalidate(sink - 4, 48);
}

static DSV_CODE void dsv_check_sink(struct dsv_row *r, uint32_t *sink)
{
    const volatile uint32_t *const ram = UncachedAddr(sink);
    data_cache_hit_writeback_invalidate(sink, 16);
    for (int i = -4; i < 8; ++i) {
        const bool merge = r->type >= DSV_MERGE_NEAR;
        const bool payload = merge ? i >= 1 && i < 4 : i >= 0 && i < 3;
        const uint32_t original = wvs_seed(2, i);
        const uint32_t settled = payload && r->arm != DSV_NOP ? DWS_TARGET_VALUE : original;

        if (ram[i] != settled)
            r->store.flags |= BAD_DATA;
        if (i >= 0 && i < 4) {
            r->sink_before[i] = r->tail.sink_data[i];
            r->sink_after[i] = ram[i];
            if (r->sink_before[i] != (!merge && r->arm == DSV_UNCACHED ? settled : original))
                r->store.flags |= BAD_DATA;
        }
    }
}

extern const uint32_t dvp_image[], dvp_loop[], dvp_odd_image[], dvp_odd_stamp_image[];
extern const uint32_t dvp_gap_image[], dvp_gap_loop[], dvp_gap_stamp_image[];
extern const uint32_t dvp_gap_image_gap_end[], dvp_gap_stamp_image_gap_end[];
_Static_assert(offsetof(struct dsv_prefix_live, bank) == DVP_BANK_EDGE &&
               offsetof(struct dsv_prefix_live, bank.end) == DVP_BANK_END &&
               offsetof(struct dsv_prefix_live, bank.sync_open) == DVP_SYNC_OPEN &&
               offsetof(struct dsv_prefix_live, bank.terminal) == DVP_TERMINAL &&
               offsetof(struct dsv_prefix_live, bank.next_beam) == DVP_NEXT_BEAM &&
               offsetof(struct dsv_prefix_live, gap_entry) == DVP_GAP_ENTRY &&
               sizeof(struct dsv_bank) == DVP_BANK_BYTES &&
               sizeof(struct dsv_prefix_live) <= ACCU_cache_triples_live_BYTES &&
               DVP_GAP_IMAGE_BYTES <= ACCU_cache_probe_arena_BYTES && !(DWS_TARGET_OFFSET & 31),
               "Wide prefix BANK witnesses follow the shared DSV1 live record");

static DSV_CODE void dsv_measure_window(struct dsv_row *r, uint32_t *code, uint32_t scan,
                                        unsigned prefix, unsigned age, unsigned anchor, uint32_t vertical,
                                        unsigned clock_phase, bool terminal, struct dsv_bank *bank)
{
    const bool merge = r->type >= DSV_MERGE_NEAR;
    const bool successor = r->type == DSV_EDGE || r->type == DSV_POST;
    const bool has_sink = successor || merge;
    const unsigned words = (prefix + 2 * successor) * 4;
    const unsigned original = words > DWS_CACHE_BYTES / 4 ? DWS_CACHE_BYTES / 4 : words;
    uint32_t *const target = &regions[0].words[DWS_TARGET_OFFSET / 4];

    uint32_t *const victim = &regions[r->type == DSV_MERGE_FAR ? 2 : 0].words[DWS_VICTIM_OFFSET / 4];
    uint32_t *const sink = (void *)(uintptr_t)(0x80000000u | DSV_SINK_PHYS);
    const uint32_t *const witness = words > original ? target + original - 4 : victim + original - 1;
    volatile struct dsv_prefix_live *const state = UncachedAddr(ACCU_SCRATCH(cache_triples_live));
    volatile struct dsv_live *const live = &state->stream;
    struct dws_row *const s = &r->store;
    if (bank) {
        state->bank.terminal = terminal;
        if (r->arm) {
            /* The spacing profiles store Count + 1 in the otherwise
               unused long-arm selector, including the zero-NOP visit. */
            const uint32_t *const image = terminal ? dvp_gap_stamp_image : dvp_gap_image;
            const uint32_t *const end = terminal ? dvp_gap_stamp_image_gap_end : dvp_gap_image_gap_end;
            state->gap_entry = (uintptr_t)(code + (end - image) - 2 * (r->arm - 1));
            accu_install_code(code, image, DVP_GAP_IMAGE_BYTES);
        } else {
            const uint32_t *const image = prefix & 1 ? (terminal ? dvp_odd_stamp_image : dvp_odd_image) : dvp_image;
            accu_install_code(code, image, DWS_IMAGE_BYTES);
        }
    } else {
        dsv_install(code, r->type, r->arm, s->phase);
    }
    dws_seed(target, words, 0);
    dws_seed(victim, original, 1);
    if (has_sink)
        dsv_seed_sink(sink);
    live->sample.lines = words / 4;
    live->sample.age = age;
    live->sample.anchor = anchor;
    live->sample.witness = (uintptr_t)UncachedAddr(witness);
    live->tail.prefix = prefix;
    live->tail.sink = has_sink ? (uintptr_t)(!merge && r->arm == DSV_UNCACHED ? UncachedAddr(sink) : sink) : 0;
    live->tail.phase = clock_phase;
    live->tail.last_open = 0;
    live->tail.last_close = 0;
    for (unsigned i = 0; i < 4; ++i)
        live->tail.sink_data[i] = 0;

    struct devices before, after;
    sample_devices(&before);
    s->ri_before = *wvs_ri;
    s->mi_before = before.mi;
    s->h_start = vi[9];
    if (!(s->ri_before & WVS_REFRESH_ENABLED) || !quiet(&before) || ai[2]) {
        s->flags = BAD_DEVICE;
        return;
    }

    if (((dws_run)code)(target, victim, &live->sample)) {
        s->flags = BAD_EDGE;
        return;
    }
    s->sample = live->sample;
    r->tail = live->tail;
    if (bank)
        *bank = state->bank;
    sample_devices(&after);
    s->ri_after = *wvs_ri;
    s->mi_after = after.mi;

    if (!quiet(&after) || ai[2] || before.start != after.start || before.end != after.end ||
        before.current != after.current || ((s->ri_before ^ s->ri_after) & ~0x10000u))
        s->flags |= BAD_DEVICE;
    r->vertical = vi[10];
    if (s->h_start || vi[9] || vi[1] != scan || vi[2] != 320 || vi[0] != VI_CONTROL ||
        r->vertical != vertical)
        s->flags |= BAD_VIDEO;
    const struct dws_sample *const c = &s->sample;
    const uint32_t *const pre = r->tail.pre_stamp;

    const uint32_t half = pre[1] - pre[0];
    if (c->beam != anchor || c->previous + 2 != c->beam ||
        c->edge_hi - c->edge_lo > 128 || c->open - c->edge_hi < c->age ||
        c->open - c->edge_hi > c->age + 128 || !dws_issue(s) || c->close - c->open > 100000 ||
        half < 1 || half > 2 || c->open - pre[0] != 4 || c->end_hi - c->end_lo > 128 ||
        c->end_beam < c->beam || c->end_beam > 230 ||
        r->tail.post_close - c->close > 128 || r->tail.first_close - r->tail.post_close > 256 ||
        r->tail.next_close - r->tail.first_close > 384 || c->sync - r->tail.next_close > 128)
        s->flags |= BAD_EDGE;

    if (c->pre_errors || c->post_errors)
        s->flags |= DWS_TAG_ERROR;
    if (r->type == DSV_EDGE && (r->tail.last_open - c->open >= c->close - c->open ||
        r->tail.last_close - r->tail.last_open > 192 || c->close - r->tail.last_close > 32))
        s->flags |= BAD_EDGE;
    dws_check_payload(s, target, victim, words, original);
    if (has_sink)
        dsv_check_sink(r, sink);
}

static DSV_CODE void dsv_measure(struct dsv_row *r, uint32_t *code, uint32_t scan,
                                 unsigned prefix, unsigned age, uint32_t vertical)
{
    dsv_measure_window(r, code, scan, prefix, age, DWS_ANCHOR_LINE, vertical, 0, false, NULL);
}

static DSV_CODE void dsv_collect(struct dsv_report *p, uint32_t *code)
{
    static const uint16_t lengths[] DSV_DATA = {128, 512, 1024};
    const bool full = p->profile == 1, posted = p->profile == 2, merge = p->profile == 3;
    const unsigned visits = full ? VISITS : 1, modes = posted || merge ? 1 : MODES;
    for (unsigned visit = 0; visit < visits; ++visit)
        for (unsigned mode = 0; mode < modes; ++mode) {
            const unsigned passing = mode ^ visit;
            const unsigned cells = full ? DSV_CELLS + (passing ? 0 : DSM_CELLS) :
                                   posted ? DSV_POST_CELLS : merge ? 8 : 3;
            if (!visit && !mode) {
                /* configure_vi_at has already crossed a field with both
                   windows empty. It returned at line zero with H_START
                   closed. Close V again before the passing window begins. */
                if ((vi[4] & 0x3fe) != 0 || vi[9]) {
                    p->flags |= BAD_VIDEO;
                    return;
                }
                vi[10] = DSV_EMPTY;
                fence();
            } else if (!dsv_vertical_window(passing ? DSV_PASS : DSV_EMPTY)) {
                p->flags |= BAD_VIDEO;
                return;
            }
            for (unsigned i = 0; i < cells; ++i) {
                const unsigned cell = merge ? DSV_CELLS + i : posted ? DSV_LONG_CELLS + DSV_EDGE_CELLS + i :
                                      visit ? cells - 1 - i : i;
                struct dsv_row *const r = &p->row[p->complete++];
                *r = (struct dsv_row){
                    .store = {.visit = visit, .visible = passing, .dense = 1},
                };
                unsigned prefix, age;
                if (cell < DSV_LONG_CELLS) {
                    r->type = DSV_LONG;
                    r->store.phase = full ? cell & 1 : 0;
                    prefix = lengths[full ? cell / 2 : cell];
                    age = dws_ages[r->store.phase];
                } else if (cell < DSV_LONG_CELLS + DSV_EDGE_CELLS) {
                    r->type = DSV_EDGE;
                    prefix = 2;
                    age = 2852 + 4 * (cell - DSV_LONG_CELLS);
                } else if (cell < DSV_CELLS) {
                    r->type = DSV_POST;
                    r->arm = cell - DSV_LONG_CELLS - DSV_EDGE_CELLS;
                    prefix = 64;
                    age = dws_ages[0];
                } else {
                    const unsigned hit = cell - DSV_CELLS;
                    r->type = DSV_MERGE_NEAR + hit / (full ? 8 : 4);
                    r->arm = hit & 1;
                    r->store.phase = dsm_gaps[hit / 2 % (full ? 4 : 2)];
                    r->store.dense = !r->arm;
                    prefix = 64;
                    age = dws_ages[0];
                }
                dsv_measure(r, code, p->origin, prefix, age, passing ? DSV_PASS : DSV_EMPTY);
                p->flags |= r->store.flags;
                if (r->store.flags & (BAD_DEVICE | BAD_VIDEO | BAD_EDGE))
                    return;
            }
        }
}

static unsigned dsv_phase(const struct dsv_row *r)
{
    const uint32_t *pre = r->tail.pre_stamp;
    return (2 * (r->store.sample.open % 3) + pre[1] - pre[0] - 1) % 6;
}

static bool dsv_shared_at(const struct dsv_row *const rows[], unsigned n, uint32_t origin)
{
    if (!rows[0])
        return false;
    const unsigned phase = accu_count_phase_unwrap(dsv_phase(rows[0]), rows[0]->store.sample.open, origin) % 6;
    uint32_t lo = 0, hi = UINT32_MAX;
    for (unsigned i = 0; i < n; ++i) {
        if (!rows[i])
            return false;
        const struct dws_sample *const s = &rows[i]->store.sample;
        if (accu_count_phase_unwrap(dsv_phase(rows[i]), s->open, origin) % 6 != phase)
            return false;
        const uint32_t left = s->open - s->edge_hi, right = s->open - s->edge_lo;
        if (left > lo)
            lo = left;

        if (right < hi)
            hi = right;
    }
    return lo <= hi;
}

static bool dsv_shared(const struct dsv_row *const rows[], unsigned n)
{
    return dsv_shared_at(rows, n, 0);
}

static int32_t dsv_post(const struct dsv_row *r)
{
    return (int32_t)(r->tail.post_close - r->store.sample.close);
}

static int32_t dsv_first(const struct dsv_row *r)
{
    return (int32_t)(r->tail.first_close - r->tail.post_close);
}

static int32_t dsv_last(const struct dsv_row *r)
{
    return (int32_t)(r->tail.last_close - r->tail.last_open);
}

struct dsv_band {
    uint16_t issue_min, issue_max;
};

static unsigned dsv_length_cell(const struct dsv_row *r)
{
    const unsigned lines = r->tail.prefix;
    const unsigned length = lines == 128 ? 0 : lines == 512 ? 1 : 2;
    return 2 * length + r->store.phase;
}

static bool dsv_score_post(const struct dsv_row *const post[3])
{
    if (!dsv_shared(post, DSV_POST_CELLS))
        return false;
    const int32_t base = dsv_post(post[DSV_NOP]), next = dsv_first(post[DSV_NOP]);
    accu_timing_in_range(dsv_post(post[DSV_UNCACHED]) - base, 0, 1);
    accu_timing_in_range(dsv_post(post[DSV_HIT]) - base, 0, 1);
    accu_timing_in_range(dsv_first(post[DSV_UNCACHED]) - next, 23, 27);
    accu_timing_in_range(dsv_first(post[DSV_HIT]) - next, -2, 0);
    return true;
}

static void dsv_score_absolute(const struct dsv_row *r)
{
    if (r->type == DSV_LONG) {
        /* Keep the two opening ages and vertical modes independent.
           The interval includes the physical scanline and refresh phases. */
        static const struct dsv_band bounds[2][DSV_LONG_CELLS] DSV_DATA = {
            {{4490, 4575}, {4520, 4605}, {18185, 18285}, {18195, 18305},
             {36435, 36535}, {36460, 36575}},
            {{4515, 4600}, {4575, 4655}, {18310, 18410}, {18370, 18470},
             {36680, 36785}, {36730, 36835}},
        };
        const struct dsv_band b = bounds[r->store.visible][dsv_length_cell(r)];
        accu_timing_in_range(dws_issue(&r->store), b.issue_min, b.issue_max);
    } else if (r->type == DSV_POST) {
        const bool uncached = r->arm == DSV_UNCACHED;

        const int center = r->arm == DSV_HIT ? 5 : 4;
        accu_timing_in_range(dsv_post(r), center - 1, center + 1);
        accu_timing_in_range(dsv_first(r), uncached ? 49 : 24, uncached ? 57 : 32);
    } else if (r->type == DSV_EDGE && r->store.sample.age <= 2860) {
        accu_timing_in_range(dsv_last(r), 30, 34);
    } else if (r->type >= DSV_MERGE_NEAR) {
        const int center = r->type == DSV_MERGE_NEAR ? 2540 - !!r->store.phase :
                           r->store.phase ? 2208 : 2256;
        accu_timing_in_range(dws_issue(&r->store), center - 3, center + 3);
    }
}

static bool dsv_score_hits(const struct dsv_row *const zero[], const struct dsv_row *const spaced[])
{
    const struct dsv_row *const quartet[] = {zero[0], zero[1], spaced[0], spaced[1]};
    if (!dsv_shared(quartet, 4))
        return false;
    const int32_t same = dws_issue(&spaced[0]->store) - dws_issue(&zero[0]->store);
    const int32_t separate = dws_issue(&spaced[1]->store) - dws_issue(&zero[1]->store);
    const int32_t center = zero[0]->type == DSV_MERGE_NEAR ? -1 : -48;
    accu_timing_in_range(same, center - 2, center + 2);

    accu_timing_in_range(separate, center - 2, center + 2);
    accu_timing_in_range(same - separate, -2, 2);
    return true;
}

/* Treat the line number as an input. A delay that follows the active vertical
 * window should move with the window when the display parameters change. */
static void dsv_score_vertical(const struct dsv_row *const empty[], const struct dsv_row *const passing[],
                               unsigned phase, unsigned *valid, unsigned *slopes)
{
    static const int16_t contrast[DSV_LONG_CELLS][2] DSV_DATA = {
        {0, 47}, {25, 82}, {85, 162}, {145, 208}, {206, 285}, {225, 312},
    };
    for (unsigned size = 0; size < 3; ++size) {
        const unsigned i = 2 * size + phase;
        const struct dsv_row *const pair[] = {empty[i], passing[i]};

        if (!dsv_shared(pair, 2))
            continue;
        ++*valid;
        accu_timing_in_range(dws_issue(&passing[i]->store) - dws_issue(&empty[i]->store),
                             contrast[i][0], contrast[i][1]);
    }
    const unsigned short_i = 2 + phase, long_i = 4 + phase;
    const struct dsv_row *const quartet[] = {empty[short_i], empty[long_i], passing[short_i], passing[long_i]};
    if (!dsv_shared(quartet, 4))
        return;
    ++*slopes;

    const int32_t empty_slope = dws_issue(&empty[long_i]->store) - dws_issue(&empty[short_i]->store);
    const int32_t passing_slope = dws_issue(&passing[long_i]->store) - dws_issue(&passing[short_i]->store);
    accu_timing_in_range(empty_slope, 18205, 18330);
    accu_timing_in_range(passing_slope, 18330, 18415);
    accu_timing_in_range(passing_slope - empty_slope, 40, 174);
}

static DSV_CODE void dsv_score(struct dsv_report *p)
{
    const struct dsv_row *length[VISITS][MODES][DSV_LONG_CELLS] = {0};
    const struct dsv_row *posted[VISITS][MODES][DSV_POST_CELLS] = {0};
    const struct dsv_row *hits[VISITS][2][4][2] = {0};
    int32_t min_first[VISITS][MODES] = {{INT32_MAX, INT32_MAX}, {INT32_MAX, INT32_MAX}};
    int32_t max_first[VISITS][MODES] = {0};
    for (unsigned i = 0; i < p->complete; ++i) {
        const struct dsv_row *const r = &p->row[i];
        dsv_score_absolute(r);

        const unsigned visit = r->store.visit, mode = r->store.visible;
        if (r->type == DSV_LONG)
            length[visit][mode][dsv_length_cell(r)] = r;
        if (r->type == DSV_POST)
            posted[visit][mode][r->arm] = r;
        if (r->type == DSV_EDGE && r->store.sample.age <= 2888) {
            const int32_t first = dsv_first(r);
            if (first < min_first[visit][mode])
                min_first[visit][mode] = first;
            if (first > max_first[visit][mode])
                max_first[visit][mode] = first;
        }

        if (r->type >= DSV_MERGE_NEAR) {
            const unsigned gap = r->store.phase == 4 ? 3 : r->store.phase;
            hits[visit][r->type - DSV_MERGE_NEAR][gap][r->arm] = r;
        }
    }
    if (p->profile <= 1) {
        unsigned valid[2] = {0}, slopes[2] = {0};
        for (unsigned visit = 0; visit <= p->profile; ++visit)
            for (unsigned phase = 0; phase <= p->profile; ++phase)
                dsv_score_vertical(length[visit][0], length[visit][1], phase, &valid[phase], &slopes[phase]);

        for (unsigned phase = 0; phase <= p->profile; ++phase)
            if (valid[phase] < 2 || !slopes[phase])
                p->flags |= DWS_PHASE_ERROR;
    }
    if (p->profile == 2 && !dsv_score_post(posted[0][0]))
        p->flags |= DWS_PHASE_ERROR;
    if (p->profile == 1)
        for (unsigned mode = 0; mode < MODES; ++mode) {
            unsigned matched = 0;
            for (unsigned visit = 0; visit < VISITS; ++visit) {
                matched += dsv_score_post(posted[visit][mode]);
                accu_timing_in_range(min_first[visit][mode], 25, 34);
                accu_timing_in_range(max_first[visit][mode], mode ? 77 : 55, mode ? 97 : 78);
            }
            if (!matched)
                p->flags |= DWS_PHASE_ERROR;
        }

    if (p->profile == 1 || p->profile == 3) {
        const bool full = p->profile == 1;
        for (unsigned placement = 0; placement < 2; ++placement)
            for (unsigned gap = 1; gap < (full ? 4u : 2u); ++gap) {
                unsigned matched = 0;
                for (unsigned visit = 0; visit < (full ? VISITS : 1); ++visit)
                    matched += dsv_score_hits(hits[visit][placement][0], hits[visit][placement][gap]);
                if (!matched)
                    p->flags |= DWS_PHASE_ERROR;
            }
    }
}

static DSV_CODE void dsv_run(struct accu_result *result, unsigned profile)
{
    if (get_tv_type() != TV_NTSC || get_memory_size() < 0x700000) {
        accu_skip(result, get_tv_type() != TV_NTSC ? ACCU_SKIP_TV_REGION : ACCU_SKIP_EXPANSION);
        return;
    }
    const uint32_t start = TICKS_READ();
    if (!accu_probe_claim_ai_video(result))
        return;

    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    struct dsv_report *const p = (void *)ACCU_SCRATCH(probe_packet);
    uint32_t *const code = (void *)ACCU_SCRATCH(cache_probe_arena);
    uint32_t *const screen = &regions[0].words[SCREEN_OFFSET / 4];
    *p = (struct dsv_report){
        .magic = DSV_MAGIC, .version = 1, .stride = sizeof(struct dsv_row), .profile = profile,
        .expected = profile == 1 ? DSV_ROWS : profile == 2 ? 3 : profile == 3 ? 8 : 6,
        .target = LOW_REGION + DWS_TARGET_OFFSET, .victim = LOW_REGION + DWS_VICTIM_OFFSET,
        .origin = PhysicalAddr(screen), .sink = DSV_SINK_PHYS, .code = (uintptr_t)code,
        .first_pc = (uintptr_t)code + 4 * (dsv_loop - dsv_image),
        .posted_pc = (uintptr_t)code + 4 * (dsv_post_slots - dsv_image),
        .successor_pc = (uintptr_t)code + 4 * (dsv_next_slots - dsv_image),
    };
    p->scan_hash = dws_fill_scanout(screen);

    if (drain_empty_ai() && configure_vi_at(p->initial_vi, p->origin))
        dsv_collect(p, code);
    else
        p->flags |= BAD_DEVICE;
    if (dws_scanout_hash(screen) != p->scan_hash)
        p->flags |= BAD_DATA;
    if (p->complete != p->expected)
        p->flags |= BAD_EDGE;
    if (!p->flags)
        dsv_score(p);
    p->elapsed = TICKS_READ() - start;

    const size_t bytes = offsetof(struct dsv_report, row) + p->complete * sizeof(struct dsv_row);
    data_cache_hit_writeback(p, bytes);
    accu_probe_capture(profile == 2 ? DSP_ID : profile == 3 ? DSM_ID : DSV_ID, p, bytes);
    accu_exact(result, p->flags, 0);
}

#include "dcache_dirty_vertical_transition.inc"
#include "dcache_dirty_posted_train.inc"

static DSV_CODE void dsv_test(struct accu_result *result)
{
    const unsigned profile = accu_test_argument();
    if (profile >= DVT_FORWARD)
        dvt_run(result, profile);
    else
        dsv_run(result, profile == DSV_FULL);
}

static DSV_CODE void dsp_test(struct accu_result *result)
{
    dsv_run(result, 2);
}

static DSV_CODE void dsm_test(struct accu_result *result)
{
    dsv_run(result, 3);
}

static const struct accu_parameter_range dsv_ranges[] = {
    {DSV_FULL, DSV_FULL, 1, "Reciprocal length, edge and posted-store sweep"},
    {DVT_FORWARD, DVT_FORWARD, 1, "First passing vertical line and matched prefixes"},
    {DVT_REVERSE, DVT_REVERSE, 1, "First passing vertical line, reverse first"},
    {DVT_ODD_FORWARD, DVT_ODD_FORWARD, 1, "Odd vertical start crossover and matched prefixes"},
    {DVT_ODD_REVERSE, DVT_ODD_REVERSE, 1, "Odd vertical start crossover, reverse first"},
    {DVT_SUSTAINED_FORWARD, DVT_SUSTAINED_REVERSE, 1, "Guarded sustained windows and last allocation"},
    {DVT_THIRD_FORWARD, DVT_THIRD_REVERSE, 1, "Guarded 248-251 allocations at the third VI edge"},
    {DVT_GAP_FORWARD, DVT_GAP_REVERSE, 1, "Register-only gap before the last dirty allocation"},
};
static const struct accu_parameters dsv_parameters = {
    .ranges = dsv_ranges, .range_count = sizeof dsv_ranges / sizeof *dsv_ranges,
};
const struct accu_test_meta accu_meta_2455 = {.parameters = &dsv_parameters};

#undef DSV_CODE
#undef DSV_DATA
