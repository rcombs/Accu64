#include "cpu/count_phase.h"

#define DWT_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.108.dense_word_phase")))

enum {
    DWT_MAGIC = 0x44575431, /* DWT1 */
    DWT_FORWARD = 2, DWT_REVERSE = 3,
    DWT_AGES = 21, DWT_PREFIXES = 3, DWT_GATE = 2553,
    DWT_PACKET_OFFSET = 0xa000,
    DWT_ROWS = 2 * 2 * 2 * DWT_AGES * DWT_PREFIXES,
};
static const unsigned dwt_prefixes[DWT_PREFIXES] = {1, 2, 10};
static const uint16_t dwt_closed_clocks[DWT_PREFIXES][2] = {{48, 51}, {119, 122}, {685, 690}};
static const int16_t dwt_visible_excess[DWT_PREFIXES][2] = {{-2, 42}, {-2, 44}, {24, 86}};

struct dwt_live {
    struct dws_sample sample;
    uint32_t pad, bytes, open[2], close[2], untouched;
};
struct dwt_row {
    struct dws_row store;
    uint32_t padding, clocks, open[2], close[2], untouched;
};
struct dwt_report {
    uint32_t magic, version, complete, expected, flags, stride, parameter;
    uint32_t target, victim, origin, code, first_pc;
    uint32_t vi[VI_REGS], scan_hash;
    struct dwt_row row[DWT_ROWS];
};

extern const uint32_t dwt_image[], dwt_loop[], dwt_pad_end[], dwt_close_one[], dwt_close_two[];
_Static_assert(sizeof(struct dwt_live) == DWT_WORK_BYTES &&
               offsetof(struct dwt_live, pad) == DWT_PAD &&
               offsetof(struct dwt_live, open) == DWT_OPEN_1 &&
               offsetof(struct dwt_live, untouched) == DWT_UNTOUCHED &&
               offsetof(struct dwt_report, row) == 108 && sizeof(struct dwt_row) == 176 &&
               DWT_PACKET_OFFSET + sizeof(struct dwt_report) <= ACCU_probe_packet_BYTES &&
               DWT_WORK_BYTES <= ACCU_cache_triples_live_BYTES &&
               ACCU_cache_triples_live_OFFSET + DWT_WORK_BYTES <= ACCU_probe_packet_OFFSET + DWT_PACKET_OFFSET,
               "Late DWS sweep shares the original scratch PCs and uses an independent record");

static DWT_CODE void dwt_install(uint32_t *code, bool dense, unsigned lines)
{
    uint32_t *const image = code + DWS_IMAGE_BYTES / sizeof *code;
    memcpy(image, dwt_image, DWS_IMAGE_BYTES);
    uint32_t *const slots = image + (dwt_loop - dwt_image);
    if (!dense)
        dws_sparse_slots(slots);
    if (lines < 3)
        memcpy(slots + 4 * lines, lines == 1 ? dwt_close_one : dwt_close_two, 12);
    accu_install_code(code, image, DWS_IMAGE_BYTES);
}

static DWT_CODE void dwt_check(struct dwt_row *r, uint32_t *target, uint32_t *victim)
{
    struct dws_row *const store = &r->store;
    const struct dws_sample *const s = &store->sample;
    const uint32_t stamps[] = {r->open[0], r->open[1], s->open, s->close, r->close[0], r->close[1]};
    const unsigned earliest = s->age + r->padding / 2;
    const uint32_t age = s->open - s->edge_hi;
    if (s->previous + 2 != DWS_ANCHOR_LINE || s->beam != DWS_ANCHOR_LINE ||
        s->edge_hi - s->edge_lo > 128 || age < earliest || age > earliest + 32 ||
        !accu_count_phase_cycles(stamps, &r->clocks) || r->clocks > 2048 ||
        s->sync - s->close > 256 || s->end_hi - s->end_lo > 128 ||
        s->ordered - s->sync > 512 || s->end_beam < s->beam || s->end_beam >= 511)
        store->flags |= BAD_EDGE;
    if (s->pre_errors || s->post_errors)
        store->flags |= DWS_TAG_ERROR;

    const unsigned words = 4 * s->lines, prepared = 4 * DWT_PREP_LINES;
    const volatile uint32_t *const target_ram = UncachedAddr(target);
    const volatile uint32_t *const victim_ram = UncachedAddr(victim);
    store->evicted_first = victim_ram[3];
    store->evicted_last = s->word;
    store->eviction_errors = dws_words(victim_ram, -GUARDS, words, words, 1, false) +
                             (s->word != DWS_VICTIM_VALUE) +
                             (r->untouched != wvs_seed(1, words + 3));
    data_cache_hit_writeback_invalidate(victim + words, (prepared - words) * sizeof *victim);
    store->eviction_errors += dws_words(victim_ram, words, prepared + GUARDS, prepared, 1, false);
    data_cache_hit_writeback_invalidate(target, words * sizeof *target);
    store->data_errors = dws_words(target_ram, -GUARDS, prepared + GUARDS, words, 0, store->dense) +
                         (s->prime != wvs_seed(0, 1));
    if (store->eviction_errors)
        store->flags |= DWS_EVICTION_ERROR;
    if (store->data_errors)
        store->flags |= BAD_DATA;
}

static DWT_CODE void dwt_measure(struct dwt_row *r, uint32_t *code, uint32_t scan, unsigned lines,
                                 unsigned age, uint32_t horizontal)
{
    uint32_t *const target = &regions[0].words[DWS_TARGET_OFFSET / 4];
    uint32_t *const victim = &regions[0].words[DWS_VICTIM_OFFSET / 4];
    struct dws_row *const store = &r->store;
    volatile struct dwt_live *const live = UncachedAddr(ACCU_SCRATCH(cache_triples_live));
    dwt_install(code, store->dense, lines);
    dws_seed(target, 4 * DWT_PREP_LINES, 0);
    dws_seed(victim, 4 * DWT_PREP_LINES, 1);
    live->sample.lines = lines;
    live->sample.age = age;
    live->sample.anchor = DWS_ANCHOR_LINE;
    live->sample.witness = (uintptr_t)UncachedAddr(victim + 4 * lines - 1);
    live->bytes = 16 * lines;
    live->pad = (uintptr_t)code + 4 * ((dwt_pad_end - dwt_image) - r->padding);

    struct devices before, after;
    sample_devices(&before);
    store->ri_before = *wvs_ri;
    store->mi_before = before.mi;
    store->h_start = vi[9];
    if (!quiet(&before) || ai[2] || !(store->ri_before & WVS_REFRESH_ENABLED)) {
        store->flags = BAD_DEVICE;
        return;
    }
    if (((dws_run)code)(target, victim, &live->sample)) {
        store->flags = BAD_EDGE;
        return;
    }
    store->sample = live->sample;
    r->open[0] = live->open[0];
    r->open[1] = live->open[1];
    r->close[0] = live->close[0];
    r->close[1] = live->close[1];
    r->untouched = live->untouched;

    sample_devices(&after);
    store->ri_after = *wvs_ri;
    store->mi_after = after.mi;
    if (!quiet(&after) || ai[2] || before.start != after.start || before.end != after.end ||
        before.current != after.current || ((store->ri_before ^ store->ri_after) & ~0x10000u))
        store->flags |= BAD_DEVICE;
    if (store->h_start != horizontal || vi[9] != store->h_start || vi[1] != scan ||
        vi[0] != VI_CONTROL || vi[2] != 320 || vi[10] != 0x002501ff || vi[12] != 512 || vi[13] != 1024)
        store->flags |= BAD_VIDEO;
    dwt_check(r, target, victim);
}

static const struct dwt_row *dwt_arm(const struct dwt_report *p, unsigned pass, unsigned visible,
                                     unsigned age, unsigned dense, unsigned prefix)
{
    const unsigned visit = pass ^ (p->parameter == DWT_REVERSE);
    const unsigned block = pass * 2 + (visible ^ visit);
    const unsigned slot = visit ? DWT_AGES - 1 - age : age;
    const unsigned n = visit ? DWT_PREFIXES - 1 - prefix : prefix;
    return &p->row[((block * DWT_AGES + slot) * 2 + (dense ^ visit)) * DWT_PREFIXES + n];
}

static DWT_CODE void dwt_score(struct accu_result *result, struct dwt_report *p)
{
    /* Preserve scanout-dependent spread in each phase cohort. The exact
       burst edge can move within the measured VI_CURRENT brackets. */
    for (unsigned pass = 0; pass < 2; ++pass)
        for (unsigned age = 0; age < DWT_AGES; ++age)
            for (unsigned prefix = 0; prefix < DWT_PREFIXES; ++prefix) {
                uint32_t lo = 0, hi = UINT32_MAX;
                for (unsigned scan = 0; scan < 2; ++scan)
                    for (unsigned dense = 0; dense < 2; ++dense) {
                        const struct dws_sample *s = &dwt_arm(p, pass, scan, age, dense, prefix)->store.sample;
                        const uint32_t youngest = s->open - s->edge_hi, oldest = s->open - s->edge_lo;
                        lo = youngest > lo ? youngest : lo;
                        hi = oldest < hi ? oldest : hi;
                    }
                if (lo > hi) {
                    p->flags |= DWS_PHASE_ERROR;
                    continue;
                }
                for (unsigned dense = 0; dense < 2; ++dense) {
                    const int c = dwt_arm(p, pass, 0, age, dense, prefix)->clocks;
                    const int v = dwt_arm(p, pass, 1, age, dense, prefix)->clocks;
                    accu_timing_check(result, c, dwt_closed_clocks[prefix][0] + 3 * dense,
                                      dwt_closed_clocks[prefix][1] + 3 * dense);
                    accu_timing_check(result, v - c, dwt_visible_excess[prefix][0],
                                      dwt_visible_excess[prefix][1]);
                    if (prefix == 1) {
                        const int first = dwt_arm(p, pass, 0, age, dense, 0)->clocks;
                        accu_timing_check(result, c - first, 69, 73);
                    }
                }
            }
}

static DWT_CODE void dwt_test(struct accu_result *result, unsigned argument)
{
    struct dwt_report *const p = UncachedAddr((uint8_t *)ACCU_SCRATCH(probe_packet) + DWT_PACKET_OFFSET);
    uint32_t *const code = (void *)ACCU_SCRATCH(cache_probe_arena);
    uint32_t *const screen = &regions[0].words[SCREEN_OFFSET / 4];
    *p = (struct dwt_report){
        .magic = DWT_MAGIC, .version = 1, .expected = DWT_ROWS, .stride = sizeof(struct dwt_row),
        .parameter = argument, .target = LOW_REGION + DWS_TARGET_OFFSET,
        .victim = LOW_REGION + DWS_VICTIM_OFFSET, .origin = PhysicalAddr(screen),
        .code = (uintptr_t)code, .first_pc = (uintptr_t)code + 4 * (dwt_loop - dwt_image),
    };
    p->scan_hash = dws_fill_scanout(screen);
    /* The video helper accepts a cached setup buffer. Retain its snapshot
       before warming or preparing any of the timed paths. */
    uint32_t setup[VI_REGS];
    if (!drain_empty_ai() || !configure_vi_at(setup, p->origin)) {
        p->flags |= BAD_DEVICE;
        goto finish;
    }
    for (unsigned i = 0; i < VI_REGS; ++i)
        p->vi[i] = setup[i];
    for (unsigned pass = 0; pass < 2; ++pass) {
        const unsigned visit = pass ^ (argument == DWT_REVERSE);
        for (unsigned mode = 0; mode < 2; ++mode) {
            const unsigned visible = mode ^ visit;
            if (!dws_window(visible)) {
                p->flags |= BAD_VIDEO;
                goto finish;
            }
            for (unsigned slot = 0; slot < DWT_AGES; ++slot) {
                const unsigned age = visit ? DWT_AGES - 1 - slot : slot;
                for (unsigned arm = 0; arm < 2; ++arm) {
                    for (unsigned n = 0; n < DWT_PREFIXES; ++n) {
                        const unsigned index = visit ? DWT_PREFIXES - 1 - n : n;
                        struct dwt_row *const r = &p->row[p->complete++];
                        *r = (struct dwt_row){
                            .store = {.visit = visit, .visible = visible,
                                      .dense = arm ^ visit, .phase = age},
                            .padding = 4 * age + visit,
                        };
                        dwt_measure(r, code, p->origin, dwt_prefixes[index], DWT_GATE, gate[visible]);
                        p->flags |= r->store.flags;
                        if (r->store.flags & (BAD_DEVICE | BAD_VIDEO | BAD_EDGE))
                            goto finish;
                    }
                }
            }
        }
    }
    if (dws_scanout_hash(screen) != p->scan_hash)
        p->flags |= BAD_DATA;
finish:
    if (p->complete != p->expected)
        p->flags |= BAD_EDGE;
    accu_exact(result, p->flags, 0);
    if (!p->flags)
        dwt_score(result, p);
    if (p->flags)
        accu_exact(result, p->flags, 0);
    accu_probe_capture(DWS_ID, p, offsetof(struct dwt_report, row) + p->complete * sizeof(struct dwt_row));
}

#undef DWT_CODE
