#include "dcache_word_store_layout.h"
#include "dcache_paired_store_layout.h"
#include "dcache_primed_store_layout.h"
#include "scratch_code.h"
#include "test_policy.h"

#define WVS_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.104.word_store")))
#define WVS_DATA __attribute__((section(".rodata.accu64.after_scopes.final.104.word_store")))

enum {
    WVS_MAGIC = 0x57565331, /* WVS1 */
    WVS_PROFILE = 1, WVS_VISITS = 2, WVS_MODES = 2,
    WVS_WORDS = WINDOW_BYTES / sizeof(uint32_t), WVS_WORDS_PER_LINE = LINE_BYTES / sizeof(uint32_t),
};
enum {
    WVS_WARM_STATE = 0, WVS_NEAR_CLEAN = 1, WVS_FAR_CLEAN = 2,
    WVS_NEAR_DIRTY = 3, WVS_FAR_DIRTY = 4,
    WVS_BAD_TAG = 32, WVS_REFRESH_ENABLED = 0x20000,
};

static const uint8_t wvs_gaps[] WVS_DATA = {0, 4, 8, 12, 16, 24, 32, 48};
static const uint8_t wvs_hit_gaps[] WVS_DATA = {4, 8, 16, 48};
static const uint8_t wvs_main_states[] WVS_DATA = {WVS_WARM_STATE, WVS_NEAR_DIRTY, WVS_FAR_DIRTY};
enum {
    WVS_MAIN_ROWS = sizeof wvs_gaps * sizeof wvs_main_states,
    WVS_CLEAN_ROWS = 4,
    WVS_HIT_ROWS = sizeof wvs_hit_gaps * sizeof wvs_main_states,
    WVS_MODE_ROWS = WVS_MAIN_ROWS + WVS_CLEAN_ROWS + WVS_HIT_ROWS,
    WVS_VISIT_ROWS = WVS_MODES * WVS_MODE_ROWS,
    WVS_ROWS = WVS_VISITS * WVS_VISIT_ROWS,
};

struct wvs_clock {
    uint32_t delay, edge_lo, edge_hi, previous, current, dirty;
    uint32_t opening, first, eighth, last_open, last, body_close, ordered, beam, beam_count;
};
struct wvs_live {
    struct wvs_clock time;
    uint32_t pre_tags[WVS_LINES], post_tags[WVS_LINES], prepared[2], prime;
};
struct wvs_row {
    uint32_t visit, visible, gap, hits, state, flags;
    uint32_t h_before, h_after, ri_before, ri_after, mi_before, mi_after;
    struct wvs_clock time;
    uint32_t tag_before[2], tag_after[2], prepared[2], evicted[2], prime, tag_errors, data_errors;
};
struct wvs_report {
    uint32_t magic, version, complete, flags, stride, visit_rows, lines, delay;
    uint32_t scan, target, near, far, code, first_pc;
    uint32_t vi[VI_REGS], scan_hash;
    struct wvs_row rows[WVS_ROWS];
};

_Static_assert(sizeof(struct wvs_clock) == WVS_PRE_TAGS &&
               offsetof(struct wvs_clock, opening) == WVS_OPEN &&
               offsetof(struct wvs_clock, ordered) == WVS_SYNC &&
               offsetof(struct wvs_live, prepared) == WVS_PRE_WORDS &&
               sizeof(struct wvs_live) == WVS_LIVE_BYTES &&
               WVS_LIVE_BYTES <= ACCU_cache_triples_live_BYTES, "Assembly sample layout");
_Static_assert(sizeof(struct wvs_row) == 152 && offsetof(struct wvs_report, rows) == 116 &&
               ACCU_probe_packet_OFFSET + sizeof(struct wvs_report) <= ACCU_cache_triples_live_OFFSET,
               "The retained packet ends before the live tag observer");
_Static_assert((ACCU_cache_probe_arena_OFFSET & 0x3fff) == 0 &&
               2 * WVS_CODE_BYTES <= ACCU_cache_probe_arena_BYTES &&
               WVS_BODY_OFFSET + 4 * (WVS_LINES * (WVS_MAX_GAP + 1) + 16) <= WVS_CODE_BYTES &&
               (ACCU_cache_triples_live_OFFSET & 0x1fff) >= WINDOW_BYTES,
               "Warmed code fits one I-cache and the observer uses separate data indices");

extern const uint32_t wvs_image[], wvs_body[];
static volatile const uint32_t *const wvs_ri = (void *)0xa4700010u;
#define wvs_observer (*(struct wvs_live *)ACCU_SCRATCH(cache_triples_live))

static inline uint32_t wvs_stamp(unsigned reg)
{
    return 0x40004800u | reg << 16; /* MFC0 reg, Count */
}

static WVS_CODE uint32_t *wvs_install(uint32_t *code, unsigned gap, bool hits)
{
    uint32_t *const image = code + WVS_CODE_BYTES / sizeof *code;
    memcpy(image, wvs_image, WVS_BODY_OFFSET);
    uint32_t *out = image + WVS_BODY_OFFSET / sizeof *image;
    *out++ = wvs_stamp(8);
    for (unsigned line = 0; line < WVS_LINES; ++line) {
        const unsigned offset = line * LINE_BYTES;
        if (line == WVS_LINES - 1)
            *out++ = wvs_stamp(11);
        *out++ = 0xac800000u | offset; /* SW zero, offset(a0) */
        if (!line)
            *out++ = wvs_stamp(9);
        if (line == PREFIX_LINES - 1)
            *out++ = wvs_stamp(10);
        if (line == WVS_LINES - 1)
            *out++ = wvs_stamp(12);
        for (unsigned slot = 0; slot < gap; ++slot)
            *out++ = hits && slot < 3 ? 0xac800000u | (offset + 4 * (slot + 1)) : 0;
    }
    *out++ = wvs_stamp(13);
    *out++ = 0x0000000f; /* SYNC */
    *out++ = wvs_stamp(14);
    *out++ = 0x02e00008; /* JR s7 */
    *out++ = 0;
    while ((uintptr_t)out & 31)
        *out++ = 0;
    const size_t words = out - image;
    accu_install_code(code, image, words * sizeof *code);
    return code + words;
}

static inline uint32_t wvs_seed(unsigned buffer, int word)
{
    return (0x3ca68b29u ^ (buffer * 0x719ab34du)) + (uint32_t)word * 0x10305u;
}

static WVS_CODE uint32_t wvs_image_hash(const uint16_t *screen)
{
    const volatile uint16_t *const pixels = UncachedAddr(screen);
    uint32_t hash = 2166136261u;
    for (unsigned i = 0; i < 320 * 240; ++i)
        hash = (hash ^ pixels[i]) * 16777619u;
    return hash;
}

static WVS_CODE void wvs_seed_lines(uint32_t *buffer, unsigned role)
{
    data_cache_hit_writeback_invalidate(buffer - GUARDS, (WVS_WORDS + 2 * GUARDS) * sizeof *buffer);
    volatile uint32_t *const ram = UncachedAddr(buffer);
    for (int i = -GUARDS; i < WVS_WORDS + GUARDS; ++i)
        ram[i] = wvs_seed(role, i);
}

static inline uint32_t wvs_valid_tag(uint32_t physical)
{
    return ((physical >> 4) & 0xffffff00u) | 0xc0;
}

/* Check the words around the stores as well as the zeros. A missing refill could
 * otherwise leave the written words correct and corrupt the rest of the line. */
static WVS_CODE void wvs_payload(struct wvs_row *r, uint32_t *const buffers[3], unsigned resident,
                                 const struct wvs_live *live)
{
    const uint32_t pre_phys = PhysicalAddr(buffers[resident]), post_phys = PhysicalAddr(buffers[0]);
    for (unsigned i = 0; i < WVS_LINES; ++i) {
        r->tag_errors += (live->pre_tags[i] & 0xffffffc0u) != wvs_valid_tag(pre_phys + i * LINE_BYTES);
        r->tag_errors += (live->post_tags[i] & 0xffffffc0u) != wvs_valid_tag(post_phys + i * LINE_BYTES);
    }

    const unsigned far = r->state == WVS_FAR_CLEAN || r->state == WVS_FAR_DIRTY;
    const volatile uint32_t *const evicted = UncachedAddr(buffers[1 + far]);
    const unsigned tap[] = {WVS_WORDS_PER_LINE - 1, WVS_WORDS - 1};
    for (unsigned i = 0; i < 2; ++i) {
        const unsigned line = i ? WVS_LINES - 1 : 0;
        r->tag_before[i] = live->pre_tags[line];
        r->tag_after[i] = live->post_tags[line];
        r->prepared[i] = live->prepared[i];
        r->evicted[i] = evicted[tap[i]];
        r->data_errors += r->prepared[i] != wvs_seed(resident, tap[i]);
    }
    r->prime = live->prime;
    r->data_errors += r->prime != wvs_seed(0, 1);

    for (unsigned role = 1; role <= 2; ++role) {
        const volatile uint32_t *const ram = UncachedAddr(buffers[role]);
        for (int i = -GUARDS; i < WVS_WORDS + GUARDS; ++i) {
            const bool published = r->time.dirty && role == resident && i >= 0 && i < WVS_WORDS &&
                                   i % WVS_WORDS_PER_LINE == WVS_WORDS_PER_LINE - 1;
            r->data_errors += ram[i] != (published ? VICTIM_TAG : wvs_seed(role, i));
        }
    }
    data_cache_hit_writeback_invalidate(buffers[0], WINDOW_BYTES);

    const volatile uint32_t *const target = UncachedAddr(buffers[0]);
    for (int i = -GUARDS; i < WVS_WORDS + GUARDS; ++i) {
        const bool replaced = i >= 0 && i < WVS_WORDS && (r->hits || i % WVS_WORDS_PER_LINE == 0);
        r->data_errors += target[i] != (replaced ? 0 : wvs_seed(0, i));
    }
    if (r->tag_errors)
        r->flags |= WVS_BAD_TAG;
    if (r->data_errors)
        r->flags |= BAD_DATA;
}

static WVS_CODE void wvs_measure(struct wvs_row *r, uint32_t *const buffers[3], uint32_t *code, uint32_t scan)
{
    uint32_t *const code_end = wvs_install(code, r->gap, r->hits);
    memset(&wvs_observer, 0, sizeof wvs_observer);
    for (unsigned role = 0; role < 3; ++role)
        wvs_seed_lines(buffers[role], role);
    fence();
    const bool far = r->state == WVS_FAR_CLEAN || r->state == WVS_FAR_DIRTY;
    const unsigned resident = r->state == WVS_WARM_STATE ? 0 : 1 + far;
    wvs_observer.time.delay = WVS_DELAY;
    wvs_observer.time.dirty = r->state >= WVS_NEAR_DIRTY;

    struct devices before, after;
    sample_devices(&before);
    r->mi_before = before.mi;
    r->ri_before = *wvs_ri;
    r->h_before = vi[9];
    if (!quiet(&before) || !(r->ri_before & WVS_REFRESH_ENABLED)) {
        r->flags = BAD_DEVICE;
        return;
    }
    typedef unsigned (*worker)(uint32_t *, uint32_t *, struct wvs_live *, uint32_t *);

    if (((worker)code)(buffers[0], buffers[resident], &wvs_observer, code_end)) {
        r->flags = BAD_EDGE;
        return;
    }
    r->time = wvs_observer.time;
    sample_devices(&after);
    r->mi_after = after.mi;
    r->ri_after = *wvs_ri;
    r->h_after = vi[9];

    if (!quiet(&after) || before.start != after.start || before.end != after.end ||
        before.current != after.current || ((r->ri_before ^ r->ri_after) & ~0x10000u))
        r->flags |= BAD_DEVICE;
    if (r->h_before != gate[r->visible] || r->h_before != r->h_after || vi[1] != scan ||
        vi[0] != VI_CONTROL || vi[2] != 320 || vi[10] != 0x002501ff || vi[12] != 512 || vi[13] != 1024)
        r->flags |= BAD_VIDEO;

    const struct wvs_clock *const c = &r->time;
    const uint32_t beam = c->beam & 0x3fe, first = c->first - c->opening, eighth = c->eighth - c->opening;
    if ((c->previous & 0x3fe) != HALF_LINE - 2 || (c->current & 0x3fe) != HALF_LINE ||
        c->opening - c->edge_hi < WVS_DELAY || c->opening - c->edge_lo > WVS_DELAY + 128 ||
        !first || first >= eighth || eighth >= c->last_open - c->opening ||
        c->last - c->last_open > 256 || c->last - c->opening > 10000 ||
        c->body_close - c->last > 256 || c->ordered - c->body_close > 256 ||
        beam < HALF_LINE || beam > HALF_LINE + 16 || c->beam_count - c->ordered > 256)
        r->flags |= BAD_EDGE;
    wvs_payload(r, buffers, resident, &wvs_observer);
}

static inline void wvs_configure(struct wvs_row *r, unsigned visit, unsigned cell)
{
    r->visit = visit;
    r->visible = cell / WVS_MODE_ROWS;
    cell %= WVS_MODE_ROWS;
    if (cell < WVS_MAIN_ROWS) {
        r->gap = wvs_gaps[cell / sizeof wvs_main_states];
        r->state = wvs_main_states[cell % sizeof wvs_main_states];
    } else if (cell < WVS_MAIN_ROWS + WVS_CLEAN_ROWS) {
        const unsigned index = cell - WVS_MAIN_ROWS;
        r->gap = index < 2 ? 0 : WVS_MAX_GAP;
        r->state = WVS_NEAR_CLEAN + index % 2;
    } else {
        const unsigned index = cell - WVS_MAIN_ROWS - WVS_CLEAN_ROWS;
        r->hits = 3;
        r->gap = wvs_hit_gaps[index / sizeof wvs_main_states];
        r->state = wvs_main_states[index % sizeof wvs_main_states];
    }
}

static WVS_CODE void wvs_score(struct accu_result *result, const struct wvs_report *report)
{
    for (unsigned i = 0; i < report->complete; ++i) {
        const struct wvs_row *const r = &report->rows[i];
        if (r->visible || r->hits)
            continue;
        const int32_t issue = (int32_t)(r->time.last - r->time.opening);
        if (r->state == WVS_WARM_STATE) {
            const int32_t nominal = r->gap ? 34 + (WVS_LINES - 1) * r->gap / 2 : 64;
            accu_timing_check(result, issue, nominal, nominal);
        } else if (r->gap <= 12 && r->state >= WVS_NEAR_DIRTY) {
            /* Both cold scouts produced the same dense plateaus. Allow
               one Count for the unobserved CP0 half-cycle at each edge. */
            const int32_t plateau = r->state == WVS_NEAR_DIRTY ? 2244 : 1677;
            accu_timing_check(result, issue, plateau - 1, plateau + 1);
        }
    }
}

static WVS_CODE void word_store_victim_spacing(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC || get_memory_size() < LOW_REGION + 2 * REGION_BYTES) {
        accu_skip(result, get_tv_type() != TV_NTSC ? ACCU_SKIP_TV_REGION : ACCU_SKIP_EXPANSION);
        return;
    }
    if (!accu_probe_claim_ai_video(result))
        return;
    C0_WRITE_STATUS(C0_STATUS() & ~1u);

    struct wvs_report *const report = (void *)ACCU_SCRATCH(probe_packet);
    uint32_t *const code = (void *)ACCU_SCRATCH(cache_probe_arena);
    uint32_t *const buffers[] = {
        &regions[0].words[TARGET_OFFSET / 4], &regions[0].words[VICTIM_OFFSET / 4],
        &regions[1].words[VICTIM_OFFSET / 4],
    };
    uint16_t *const screen = video_buffer(0);
    memset(report, 0, sizeof *report);
    report->magic = WVS_MAGIC;
    report->version = 1;
    report->stride = sizeof(struct wvs_row);
    report->visit_rows = WVS_VISIT_ROWS;
    report->lines = WVS_LINES;
    report->delay = WVS_DELAY;
    report->scan = PhysicalAddr(screen);
    report->target = PhysicalAddr(buffers[0]);
    report->near = PhysicalAddr(buffers[1]);
    report->far = PhysicalAddr(buffers[2]);
    report->code = (uintptr_t)code;
    report->first_pc = (uintptr_t)code + WVS_BODY_OFFSET + 4;

    if ((uintptr_t)(wvs_body - wvs_image) * sizeof *code != WVS_BODY_OFFSET || !drain_empty_ai()) {
        report->flags = BAD_DEVICE;
        goto done;
    }
    data_cache_hit_writeback_invalidate(screen, 320 * 240 * sizeof *screen);
    volatile uint16_t *const pixels = UncachedAddr(screen);
    for (unsigned i = 0; i < 320 * 240; ++i)
        pixels[i] = i / 320 & 16 ? 0x2151 : 0x39ad;
    fence();
    report->scan_hash = wvs_image_hash(screen);

    if (!accu_probe_quiet_ntsc_video() || !configure_vi_at(report->vi, report->scan)) {
        report->flags = BAD_VIDEO;
        goto done;
    }

    for (unsigned visit = 0; visit < WVS_VISITS; ++visit) {
        for (unsigned i = 0; i < WVS_VISIT_ROWS; ++i) {
            struct wvs_row *const r = &report->rows[report->complete];
            wvs_configure(r, visit, visit ? WVS_VISIT_ROWS - 1 - i : i);
            if (!wait_line(522)) {
                report->flags |= BAD_VIDEO;
                goto done;
            }
            vi[9] = gate[r->visible];
            fence();
            if (!wait_line(0)) {
                report->flags |= BAD_VIDEO;
                goto done;
            }
            wvs_measure(r, buffers, code, report->scan);
            report->flags |= r->flags;
            ++report->complete;
            if (r->flags & (BAD_DEVICE | BAD_VIDEO | BAD_EDGE))
                goto done;
        }
    }

    if (wvs_image_hash(screen) != report->scan_hash)
        report->flags |= BAD_DATA;

done:
    const size_t bytes = offsetof(struct wvs_report, rows) + report->complete * sizeof(struct wvs_row);
    data_cache_hit_writeback(report, bytes);
    accu_probe_capture(PROBE_ID, report, bytes);
    accu_exact(result, report->flags, 0);
    if (!report->flags && report->complete == WVS_ROWS)
        wvs_score(result, report);
}

static void paired_store_full(struct accu_result *result);
static void primed_store_full(struct accu_result *result);

static void victim_select(struct accu_result *result)
{
    if (accu_test_argument() == WVS_PROFILE)
        word_store_victim_spacing(result);
    else if (accu_test_argument() == WPS_PROFILE)
        paired_store_full(result);
    else if (accu_test_argument() == ISP_PROFILE)
        primed_store_full(result);
    else
        test(result);
}

static const struct accu_parameter_range wvs_ranges[] = {
    {WVS_PROFILE, WVS_PROFILE, 1, "Word-store victim spacing"},
    {WPS_PROFILE, WPS_PROFILE, 1, "Paired word-store orders and lengths"},
    {ISP_PROFILE, ISP_PROFILE, 1, "Isolated store after a target-page prime"},
};
static const struct accu_parameters wvs_parameters = {
    .ranges = wvs_ranges, .range_count = sizeof wvs_ranges / sizeof *wvs_ranges,
};
const struct accu_test_meta accu_meta_1472 = {.parameters = &wvs_parameters};

#undef wvs_observer
#undef WVS_DATA
#undef WVS_CODE
