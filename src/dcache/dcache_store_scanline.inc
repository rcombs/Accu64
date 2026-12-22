#include "dcache_store_scanline_layout.h"

#define SAS_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.107.store_scanline")))
#define SAS_DATA __attribute__((section(".rodata.accu64.after_scopes.final.107.store_scanline")))

enum {
    SAS_MAGIC = 0x53415331, /* SAS1 */
    SAS_TAIL_WORD = 0x85e1ac34, SAS_XOR = 0x27a9,
    SAS_EMPTY = 0x03ff0000, SAS_PASS = 0x002501ff,
    SAS_BAD_REFRESH = 64, SAS_LIVE_DELTA = 0x31000,
};
static const uint16_t sas_delays[][7] SAS_DATA = {
    {512, 704, 800, 912, 1200, 1296, 1408},
    {288, 352, 448, 544, 672, 768, 864},
};
static const uint16_t sas_controls[] SAS_DATA = {512, 800, 1408};
enum {
    SAS_MAIN = sizeof sas_delays / sizeof **sas_delays * sizeof wvs_main_states,
    SAS_CONTROL = sizeof sas_controls / sizeof *sas_controls * sizeof wvs_main_states,
    SAS_VISIT = SAS_MAIN + SAS_CONTROL, SAS_ROWS = WVS_VISITS * SAS_VISIT,
};

struct sas_tap {
    uint32_t issue, cause;
};
struct sas_sample {
    uint32_t ri_window;
    uint32_t open_lo, open_beam, open_hi;
    uint32_t tail_start, tail_end, tail_value, tail_tag;
    struct sas_tap cut[SAS_TAPS];
};
struct sas_live {
    struct wvs_live wvs;
    struct sas_sample timing;
};
struct sas_row {
    struct wvs_row store;
    uint32_t vertical;
    struct sas_sample timing;
};
struct sas_report {
    uint32_t magic, version, complete, flags, stride, visit_rows, lines, edge_line;
    uint32_t scan, target, near, far, tail, live, code, first_pc;
    uint32_t vi[VI_REGS], scan_hash;
    struct sas_row rows[SAS_ROWS];
};

_Static_assert(offsetof(struct sas_live, timing) == SAS_RI_WINDOW &&
               offsetof(struct sas_live, timing.cut) == SAS_CUTS &&
               sizeof(struct sas_live) == SAS_LIVE_BYTES && sizeof(struct sas_row) == 236 &&
               offsetof(struct sas_report, rows) == 124 &&
               sizeof(struct sas_report) <= SAS_LIVE_DELTA &&
               SAS_LIVE_DELTA + sizeof(struct sas_live) <= ACCU_probe_packet_BYTES &&
               ((ACCU_probe_packet_OFFSET + SAS_LIVE_DELTA) & (CACHE_BYTES - 1)) ==
                   (ACCU_cache_triples_live_OFFSET & (CACHE_BYTES - 1)),
               "The live data observer shares the WVS1 data indices and misses both packet and demand");
_Static_assert(SAS_TAIL_OFFSET + LINE_BYTES < CACHE_BYTES, "Cold demand and guards fit below the alias");

extern const uint32_t sas_image[], sas_body[];
static volatile uint32_t *const sas_mi_mask = (void *)0xa430000cu;
static uint32_t sas_saved_mask;

static SAS_CODE void sas_restore(void)
{
    vi[4] = 0;
    /* MI mask writes use one clear/set command pair per readback bit. */
    uint32_t command = 0;
    for (unsigned source = 0; source < 6; ++source)
        command |= (sas_saved_mask & (1u << source) ? 2u : 1u) << (2 * source);
    *sas_mi_mask = command;
    fence();
    accu_overlap_ai_restore();
    accu_probe_restore_video();
}

static SAS_CODE uint32_t *sas_install(uint32_t *code, unsigned gap)
{
    /* Each pair holds the pre-store Count and post-store Cause in GPRs.
       The final store also has an immediate post-store Count. */
    static const uint8_t registers[SAS_TAPS][2] SAS_DATA = {
        {5, 6}, {7, 2}, {3, 11}, {12, 13}, {14, 15}, {24, 25},
    };
    uint32_t *const image = code + WVS_CODE_BYTES / sizeof *code;
    memcpy(image, sas_image, WVS_BODY_OFFSET);
    uint32_t *out = image + WVS_BODY_OFFSET / sizeof *image;
    *out++ = wvs_stamp(8); /* Opening in t0. */
    for (unsigned line = 0; line < WVS_LINES; ++line) {
        const unsigned offset = line * LINE_BYTES;
        const unsigned first_tap = WVS_LINES - SAS_TAPS;
        if (line >= first_tap)
            *out++ = wvs_stamp(registers[line - first_tap][0]);
        *out++ = 0xac800000u | offset; /* SW zero, offset(a0) */
        if (!line)
            *out++ = wvs_stamp(16); /* First return in s0. */
        if (line == WVS_LINES - 1)
            *out++ = wvs_stamp(19); /* Final return in s3. */
        if (line >= first_tap)
            *out++ = 0x40006800u | registers[line - first_tap][1] << 16; /* MFC0 Cause */
        if (line != WVS_LINES - 1)
            for (unsigned slot = 0; slot < gap; ++slot)
                *out++ = 0;
    }

    *out++ = wvs_stamp(20); /* Cold demand opening in s4. */
    *out++ = 0x8c950000u | SAS_TAIL_OFFSET; /* LW s5, offset(a0) */
    *out++ = 0x3ab50000u | SAS_XOR; /* XORI s5, s5, SAS_XOR */
    *out++ = wvs_stamp(22); /* Demand return in s6. */
    *out++ = 0x0000000f; /* SYNC */
    *out++ = wvs_stamp(31);
    *out++ = 0x8e490010u; /* LW t1, VI_CURRENT(s2) */
    *out++ = wvs_stamp(10);

    /* Save all observers only after the closing beam sample. s1 is the
       live record and s7 returns to the copied worker's recovery path. */
#define SAS_SAVE(reg, offset) (*out++ = 0xae200000u | (uint32_t)(reg) << 16 | (offset))
    SAS_SAVE(8, WVS_OPEN);
    SAS_SAVE(16, WVS_FIRST);
    SAS_SAVE(24, WVS_LAST_OPEN);
    SAS_SAVE(19, WVS_LAST);
    SAS_SAVE(31, WVS_SYNC);
    SAS_SAVE(9, WVS_END_BEAM);
    SAS_SAVE(10, WVS_END_COUNT);
    SAS_SAVE(20, SAS_TAIL_OPEN);
    SAS_SAVE(22, SAS_TAIL_CLOSE);
    SAS_SAVE(21, SAS_TAIL_VALUE);
    for (unsigned i = 0; i < SAS_TAPS; ++i) {
        SAS_SAVE(registers[i][0], SAS_CUTS + 8 * i);
        SAS_SAVE(registers[i][1], SAS_CUTS + 8 * i + 4);
    }
#undef SAS_SAVE
    *out++ = 0x02e00008; /* JR s7 */
    *out++ = 0x00808025; /* MOVE s0, a0 (restore target for post-run tags). */
    while ((uintptr_t)out & 31)
        *out++ = 0;
    const size_t words = out - image;
    accu_install_code(code, image, words * sizeof *code);
    return code + words;
}

static SAS_CODE void sas_configure(struct sas_row *row, unsigned visit, unsigned cell)
{
    struct wvs_row *const r = &row->store;
    r->visit = visit;
    r->state = wvs_main_states[cell % sizeof wvs_main_states];
    cell /= sizeof wvs_main_states;
    row->vertical = SAS_PASS;
    const unsigned phases = sizeof sas_delays[0] / sizeof *sas_delays[0];
    if (cell < 2 * phases) {
        r->gap = 32 * (cell / phases);
        r->time.delay = sas_delays[cell / phases][cell % phases];
    } else {
        cell -= 2 * phases;
        const unsigned controls = sizeof sas_controls / sizeof *sas_controls;
        row->vertical = SAS_EMPTY;
        r->time.delay = sas_controls[cell % controls];
    }
    r->time.dirty = r->state != WVS_WARM_STATE;
}

static SAS_CODE void sas_measure(struct sas_row *row, uint32_t *const buffers[3], uint32_t *code,
                                 struct sas_live *live, uint32_t scan)
{
    struct wvs_row *const r = &row->store;
    uint32_t *const code_end = sas_install(code, r->gap);
    memset(live, 0, sizeof *live);
    live->wvs.time.delay = r->time.delay;
    live->wvs.time.dirty = r->time.dirty;
    for (unsigned role = 0; role < 3; ++role)
        wvs_seed_lines(buffers[role], role);
    uint32_t *const tail = buffers[0] + SAS_TAIL_OFFSET / sizeof *tail;
    data_cache_hit_writeback_invalidate(tail, LINE_BYTES);
    *(volatile uint32_t *)UncachedAddr(tail) = SAS_TAIL_WORD;
    fence();

    struct devices before, after;
    sample_devices(&before);
    r->mi_before = before.mi;
    r->h_before = vi[9];
    r->ri_before = *wvs_ri;
    if (!quiet(&before) || (before.mi & 8) || !(r->ri_before & WVS_REFRESH_ENABLED)) {
        r->flags = BAD_DEVICE;
        return;
    }
    const unsigned resident = r->state == WVS_WARM_STATE ? 0 : 1 + (r->state == WVS_FAR_DIRTY);
    typedef unsigned (*worker)(uint32_t *, uint32_t *, struct sas_live *, uint32_t *);
    if (((worker)code)(buffers[0], buffers[resident], live, code_end)) {
        r->flags = BAD_EDGE;
        return;
    }
    r->time = live->wvs.time;
    row->timing = live->timing;
    const struct sas_sample *const t = &row->timing;
    r->ri_after = *wvs_ri;
    sample_devices(&after);
    r->mi_after = after.mi;
    r->h_after = vi[9];
    if (!quiet(&after) || before.start != after.start || before.end != after.end ||
        before.current != after.current || ((before.mi ^ after.mi) & ~8u))
        r->flags |= BAD_DEVICE;
    if (r->h_before || r->h_after || vi[0] != VI_CONTROL || vi[1] != scan || vi[2] != 320 ||
        vi[3] != SAS_EDGE_LINE || vi[10] != row->vertical || vi[12] != 512 || vi[13] != 1024)
        r->flags |= BAD_VIDEO;

    if (((r->ri_before ^ r->ri_after) & ~0x10000u) ||
        ((r->ri_before ^ t->ri_window) & ~0x10000u))
        r->flags |= SAS_BAD_REFRESH;
    const struct wvs_clock *const c = &r->time;
    const uint32_t close = c->beam & 0x3fe;
    if ((c->previous & 0x3fe) != HALF_LINE - 2 || (c->current & 0x3fe) != HALF_LINE ||
        (t->open_beam & 0x3fe) != HALF_LINE || t->open_hi - t->open_lo > 256 ||
        c->opening - c->edge_hi < c->delay || c->opening - c->edge_lo > c->delay + 128 ||
        c->last - c->opening > 5000 || c->first - c->opening >= t->cut[0].issue - c->opening ||
        c->last - c->last_open > 256 || t->tail_start - c->last > 32 ||
        t->tail_end - t->tail_start > 256 || c->ordered - t->tail_end > 256 ||
        close < HALF_LINE || close > HALF_LINE + 4 || c->beam_count - c->ordered > 256 ||
        (r->state == WVS_WARM_STATE && close != HALF_LINE))
        r->flags |= BAD_EDGE;
    for (unsigned i = 1; i < SAS_TAPS; ++i)
        if (t->cut[i].issue - t->cut[i - 1].issue > 256 ||
            ((t->cut[i - 1].cause & ~t->cut[i].cause) & 0x400))
            r->flags |= BAD_EDGE;

    if ((t->tail_tag & 0xffffffc0u) != wvs_valid_tag(PhysicalAddr(tail)))
        r->flags |= WVS_BAD_TAG;
    if ((t->tail_value ^ SAS_XOR) != SAS_TAIL_WORD ||
        *(const volatile uint32_t *)UncachedAddr(tail) != SAS_TAIL_WORD)
        r->flags |= BAD_DATA;
    wvs_payload(r, buffers, resident, &live->wvs);
}

static SAS_CODE void sas_score(struct accu_result *result, const struct sas_report *report)
{
    for (unsigned i = 0; i < report->complete; ++i) {
        const struct sas_row *const row = &report->rows[i];
        const struct wvs_row *const r = &row->store;
        const int32_t issue = (int32_t)(r->time.last - r->time.opening);
        if (r->state == WVS_WARM_STATE) {
            const int32_t lower = r->gap ? 1046 : 66;
            accu_timing_check(result, issue, lower, lower + 1);
        } else if (row->vertical == SAS_PASS && r->gap == 0 && r->time.delay == 512) {
            /* The early dense arms share the WVS1 no-crossing band. */
            const int32_t nominal = r->state == WVS_NEAR_DIRTY ? 2244 : 1677;
            accu_timing_check(result, issue, nominal - 1, nominal + 1);
        }
    }
}

SAS_CODE void accu_dcache_store_scanline(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC || get_memory_size() < LOW_REGION + 2 * REGION_BYTES) {
        accu_skip(result, get_tv_type() != TV_NTSC ? ACCU_SKIP_TV_REGION : ACCU_SKIP_EXPANSION);
        return;
    }
    if (!accu_probe_claim_ai_video(result))
        return;
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    sas_saved_mask = *sas_mi_mask;
    accu_on_cleanup(sas_restore);
    *sas_mi_mask = 0x555;
    *sas_mi_mask = 0x080; /* VI alone drives Cause.IP2. */
    fence();

    struct sas_report *const report = (void *)ACCU_SCRATCH(probe_packet);
    struct sas_live *const live = (void *)(ACCU_SCRATCH(probe_packet) + SAS_LIVE_DELTA);
    uint32_t *const code = (void *)ACCU_SCRATCH(cache_probe_arena);
    uint32_t *const buffers[] = {
        &regions[0].words[TARGET_OFFSET / 4], &regions[0].words[VICTIM_OFFSET / 4],
        &regions[1].words[VICTIM_OFFSET / 4],
    };
    uint16_t *const screen = video_buffer(0);
    memset(report, 0, sizeof *report);
    report->magic = SAS_MAGIC;
    report->version = 1;
    report->stride = sizeof(struct sas_row);
    report->visit_rows = SAS_VISIT;
    report->lines = WVS_LINES;
    report->edge_line = SAS_EDGE_LINE;
    report->scan = PhysicalAddr(screen);
    report->target = PhysicalAddr(buffers[0]);
    report->near = PhysicalAddr(buffers[1]);
    report->far = PhysicalAddr(buffers[2]);
    report->tail = report->target + SAS_TAIL_OFFSET;
    report->live = (uintptr_t)live;
    report->code = (uintptr_t)code;
    report->first_pc = (uintptr_t)code + WVS_BODY_OFFSET + 4;
    if ((sas_body - sas_image) * sizeof *code != WVS_BODY_OFFSET || !drain_empty_ai()) {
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
    vi[3] = SAS_EDGE_LINE;
    report->vi[3] = vi[3];

    for (unsigned visit = 0; visit < WVS_VISITS; ++visit)
        for (unsigned i = 0; i < SAS_VISIT; ++i) {
            struct sas_row *const r = &report->rows[report->complete++];
            sas_configure(r, visit, visit ? SAS_VISIT - 1 - i : i);
            if (!wait_line(522)) {
                r->store.flags = BAD_VIDEO;
            } else {
                vi[10] = r->vertical;
                vi[4] = 0;
                fence();
                if (wait_line(0))
                    sas_measure(r, buffers, code, live, report->scan);
                else
                    r->store.flags = BAD_VIDEO;
            }
            report->flags |= r->store.flags;
            if (r->store.flags & (BAD_DEVICE | BAD_VIDEO | BAD_EDGE | SAS_BAD_REFRESH))
                goto done;
        }
    if (wvs_image_hash(screen) != report->scan_hash)
        report->flags |= BAD_DATA;

done:
    const size_t bytes = offsetof(struct sas_report, rows) + report->complete * sizeof(struct sas_row);
    data_cache_hit_writeback(report, bytes);
    accu_probe_capture(ACCU_DCACHE_ZERO_CROSSING, report, bytes);
    accu_exact(result, report->flags, 0);
    if (!report->flags)
        sas_score(result, report);
}

#undef SAS_CODE
#undef SAS_DATA
