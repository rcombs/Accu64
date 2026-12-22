#define DWA_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.108.dense_word_ai")))
#define DWA_DATA __attribute__((section(".rodata.accu64.after_scopes.final.108.dense_word_ai")))

enum {
    DWA_MAGIC = 0x44574131, /* DWA1 */
    DWA_SWEEP = 1, DWA_SHORT = 16, DWA_LONG = 512, DWA_AUDIO_REGION = 2,
    DWA_PCM = 0x24000, DWA_SECOND = 0x24800, DWA_PCM_BYTES = 512,
    DWA_OPEN_AGE = 192, DWA_OFFER_LEAD = 32, DWA_MI_AI = 4,
    DWA_FIFO_ERROR = 256, DWA_APERTURE_ERROR = 512,
};
enum { DWA_EMPTY, DWA_SINGLE, DWA_FULL };
#define DWA_BUSY_BIT  UINT32_C(0x40000000)
#define DWA_FULL_BIT  UINT32_C(0x80000000)
#define DWA_GUARD     UINT32_C(0x5377d1a5)

static const struct dwa_cell {
    uint16_t delay, lines;
    uint8_t audio;
} dwa_cells[] DWA_DATA = {
    {64, DWA_SHORT, DWA_SINGLE}, {448, DWA_SHORT, DWA_SINGLE},
    {832, DWA_SHORT, DWA_SINGLE}, {1216, DWA_SHORT, DWA_SINGLE},
    {1600, DWA_SHORT, DWA_SINGLE}, {1984, DWA_SHORT, DWA_SINGLE},
    {2368, DWA_SHORT, DWA_SINGLE}, {2752, DWA_SHORT, DWA_SINGLE},
    {64, DWA_LONG, DWA_SINGLE}, {64, DWA_SHORT, DWA_FULL}, {1600, DWA_SHORT, DWA_FULL},
};
enum {
    DWA_CELLS = sizeof dwa_cells / sizeof *dwa_cells,
    DWA_SWEEP_ROWS = 8 * DWA_CELLS, DWA_EXTRA_PAIRS = 16,
    DWA_ROWS = DWA_SWEEP_ROWS + 4 * DWA_EXTRA_PAIRS,
};
/* The same offer phase opens at a different point in the AI cycle at
   the compact visible anchor. Use its later crossing control. */
static const uint8_t dwa_default[2][2] DWA_DATA = {{0, 4}, {0, 6}};
/* These offer offsets visit both sides of the observed LEN phase seam.
   Cell zero supplies the unchanged-LEN control. */
static const uint8_t dwa_crossing_cells[] DWA_DATA = {4, 6, 5, 3};

struct dwa_tap { uint32_t lo, len, status, hi; };
struct dwa_edge { uint32_t lo, hi, len; };
struct dwa_live {
    struct dws_sample sample;
    struct dwa_tap before, after;
    struct dwa_edge edge[2];
};
struct dwa_row {
    struct dws_row store;
    uint32_t cell, audio, offer_delay, offer_lo, offer_hi, offer_edge_lo, offer_edge_hi;
    struct dwa_tap before, after;
    struct dwa_edge history[2];
};
struct dwa_report {
    uint32_t magic, version, complete, expected, flags, stride, sweep;
    uint32_t target, victim, origin, pcm, second, code, first_pc, scan_hash;
    uint32_t vi[VI_REGS];
    struct dwa_row row[DWA_ROWS];
};
_Static_assert(sizeof(struct dwa_live) == DWA_WORK_BYTES &&
               offsetof(struct dwa_live, before) == DWA_BEFORE &&
               offsetof(struct dwa_live, after) == DWA_AFTER &&
               offsetof(struct dwa_live, edge) == DWA_HISTORY &&
               sizeof(struct dwa_live) <= ACCU_cache_triples_live_BYTES &&
               sizeof(struct dwa_row) == 232 && offsetof(struct dwa_report, row) == 116 &&
               ACCU_probe_packet_OFFSET + sizeof(struct dwa_report) <= ACCU_cache_triples_live_OFFSET,
               "DWA1 sampler fields and packet capacity");
_Static_assert(DWA_PCM + DWA_PCM_BYTES + 16 < DWA_SECOND - 16 &&
               DWA_SECOND + DWA_PCM_BYTES + 16 < REGION_BYTES,
               "DWA1 PCM buffers and guards are disjoint");

extern const uint32_t dwa_image[], dwa_loop[];

static DWA_CODE bool dwa_pcm(uint32_t *buffer, bool seed)
{
    volatile uint32_t *const words = UncachedAddr(buffer);
    const int end = DWA_PCM_BYTES / 4;
    bool intact = true;
    if (seed)
        data_cache_hit_writeback_invalidate(buffer - GUARDS, DWA_PCM_BYTES + 2 * GUARDS * 4);
    for (int i = -GUARDS; i < end + GUARDS; ++i) {
        const uint32_t value = i >= 0 && i < end ? 0 : DWA_GUARD ^ (uint32_t)i;

        if (seed)
            words[i] = value;
        else
            intact &= words[i] == value;
    }
    return intact;
}

static DWA_CODE bool dwa_offer(struct dwa_row *r, const struct dwa_report *p)
{
    const unsigned line = r->store.sample.anchor - DWA_OFFER_LEAD;
    if (!wait_line(line - 2))
        return false;
    uint32_t previous = TICKS_READ();
    const uint32_t deadline = previous + TICKS_FROM_MS(2);
    while ((int32_t)(TICKS_READ() - deadline) < 0) {
        const uint32_t lo = TICKS_READ();

        if ((vi[4] & 0x3feu) == line) {
            const uint32_t hi = TICKS_READ();
            const uint32_t refresh = *wvs_ri;
            const uint32_t target = hi + r->offer_delay;
            while ((int32_t)(TICKS_READ() - target) < 0) {}
            ai[0] = p->pcm;
            const uint32_t offer_lo = TICKS_READ();
            if (r->audio != DWA_EMPTY)
                ai[1] = DWA_PCM_BYTES;
            fence();
            r->offer_hi = TICKS_READ();
            r->offer_lo = offer_lo;
            r->offer_edge_lo = previous;
            r->offer_edge_hi = hi;
            r->store.ri_before = refresh;
            if (r->audio == DWA_FULL) {
                ai[0] = p->second;
                ai[1] = DWA_PCM_BYTES;
                fence();
            }
            return true;
        }
        previous = lo;
    }
    return false;
}

static DWA_CODE unsigned dwa_measure(struct dwa_row *r, const struct dwa_report *p, unsigned lines)
{
    struct dws_row *const store = &r->store;
    uint32_t *const target = &regions[0].words[DWS_TARGET_OFFSET / 4];
    uint32_t *const victim = &regions[0].words[DWS_VICTIM_OFFSET / 4];
    volatile struct dwa_live *const live = UncachedAddr(ACCU_SCRATCH(cache_triples_live));
    const unsigned words = 4 * lines;
    const unsigned anchor = store->sample.anchor;
    struct devices before, after;

    dws_seed(target, words, 0);
    dws_seed(victim, words, 1);
    *live = (struct dwa_live){.sample = {
        .lines = lines, .age = DWA_OPEN_AGE, .anchor = anchor,
        .witness = (uintptr_t)UncachedAddr(victim + words - 1),
    }};
    sample_devices(&before);
    store->mi_before = before.mi;
    store->h_start = vi[9];

    if (!quiet(&before) || (before.mi & DWA_MI_AI) || !(*wvs_ri & WVS_REFRESH_ENABLED))
        return BAD_DEVICE;

    unsigned flags = 0;
    if (!dwa_offer(r, p) || ((dws_run)(uintptr_t)p->code)(target, victim, &live->sample)) {
        flags |= BAD_EDGE;
    } else {
        store->sample = live->sample;
        r->before = live->before;
        r->after = live->after;
        r->history[0] = live->edge[0];
        r->history[1] = live->edge[1];

        sample_devices(&after);
        store->ri_after = *wvs_ri;
        store->mi_after = after.mi;
        after.ai_len = after.ai_status = 0;
        if (!quiet(&after) || before.start != after.start || before.end != after.end ||
            before.current != after.current || ((store->ri_before ^ store->ri_after) & ~0x10000u))
            flags |= BAD_DEVICE;
        if (store->h_start != gate[store->visible] || vi[9] != store->h_start || vi[1] != p->origin ||
            vi[0] != VI_CONTROL || vi[2] != 320 || vi[10] != 0x002501ff || vi[12] != 512 || vi[13] != 1024)
            flags |= BAD_VIDEO;

        const struct dws_sample *const s = &store->sample;
        const uint32_t run = s->close - s->open;
        if (s->beam != anchor || s->beam != s->previous + 2 || s->edge_hi - s->edge_lo > 128 ||
            s->open - s->edge_hi < s->age || s->open - s->edge_hi > s->age + 16 ||
            !run || run >= 250000 || s->sync - s->close > 256 ||
            s->end_hi - s->end_lo > 128 || s->ordered - s->sync > 512 ||
            s->end_beam < s->beam || s->end_beam >= 511)
            flags |= BAD_EDGE;
        if (s->pre_errors || s->post_errors)
            flags |= DWS_TAG_ERROR;
        dws_check_payload(store, target, victim, words, words);
    }

    if (!accu_overlap_ai_drain())
        flags |= BAD_DEVICE;
    else
        ai[2] = 1; /* Leave the same enabled and empty channel for each next offer. */
    return flags | store->flags;
}

/* Silent PCM still causes AI reads. Check playback state around the probe to
 * establish whether the intended competitor was present. */
static DWA_CODE unsigned dwa_audio_guards(const struct dwa_row *r)
{
    const uint32_t mask = DWA_BUSY_BIT | DWA_FULL_BIT;
    const uint32_t status = r->audio == DWA_EMPTY ? 0
        : DWA_BUSY_BIT | (r->audio == DWA_FULL ? DWA_FULL_BIT : 0);
    if ((r->before.status & mask) != status || (r->after.status & mask) != status ||
        (r->store.mi_after & DWA_MI_AI) != (r->audio == DWA_EMPTY ? 0 : DWA_MI_AI))
        return DWA_FIFO_ERROR;
    if (r->audio == DWA_EMPTY)
        return (r->before.len | r->after.len | r->history[0].len | r->history[1].len) ? DWA_FIFO_ERROR : 0;

    const unsigned consumed = r->before.len - r->after.len;
    if (r->before.len >= DWA_PCM_BYTES || !r->after.len || r->after.len > r->before.len ||
        ((r->before.len | r->after.len) & 7) || r->history[0].len > DWA_PCM_BYTES ||
        r->history[0].len - r->history[1].len != 8 || r->history[1].len < r->before.len ||
        (r->store.sample.lines == DWA_SHORT && consumed > 8))
        return DWA_FIFO_ERROR;
    return 0;
}

struct dwa_band {
    uint16_t absolute_lo, absolute_hi;
    int16_t delta_lo, delta_hi;
};
/* Calibrate the absolute issue times and signed empty-to-active pairs
   independently for each horizontal window. Match apertures before
   scoring the signed contrast. The long-arm contrast also needs both
   recorded RI endpoints to agree. */
static const struct dwa_band dwa_bands[2][2] DWA_DATA = {
    {{548, 565, -5, 12}, {18300, 18430, -18, 18}},
    {{604, 645, -22, 22}, {20410, 20600, -65, 65}},
};
static const struct dwa_band dwa_compact_visible DWA_DATA = {575, 620, -22, 22};

static DWA_CODE bool dwa_score(struct accu_result *result, const struct dwa_report *p)
{
    unsigned spans[2] = {0};
    bool unmatched = false;
    for (unsigned i = 0; i < p->complete; i += 2) {
        const struct dwa_row *const first = &p->row[i], *const next = &p->row[i + 1];
        const struct dwa_row *const empty = first->audio == DWA_EMPTY ? first : next;
        const struct dwa_row *const active = first->audio == DWA_EMPTY ? next : first;
        const struct dws_sample *const a = &active->store.sample, *const e = &empty->store.sample;

        const unsigned visible = empty->store.visible;
        const bool long_train = e->lines == DWA_LONG;
        const struct dwa_band *const band = !p->sweep && visible ? &dwa_compact_visible
                                                                : &dwa_bands[visible][long_train];
        const int32_t empty_issue = e->close - e->open, active_issue = a->close - a->open;
        accu_timing_check(result, empty_issue, band->absolute_lo, band->absolute_hi);
        accu_timing_check(result, active_issue, band->absolute_lo, band->absolute_hi);
        const int32_t lower = (a->open - a->edge_lo) - (e->open - e->edge_hi);
        const int32_t upper = (e->open - e->edge_lo) - (a->open - a->edge_hi);

        if (a->beam != e->beam || lower < 0 || upper < 0) {
            unmatched = true;
            continue;
        }
        const bool same_ri = active->store.ri_before == empty->store.ri_before &&
                             active->store.ri_after == empty->store.ri_after;
        const bool one_decrement = !long_train && active->before.len - active->after.len == 8;
        if (one_decrement || (long_train && same_ri)) {
            /* A shared opening interval leaves the actual edge time
               uncertain. Compare the possible completion ages rather
               than treating the two beam edges as exact timestamps. */
            const int32_t finish_lo = (int32_t)(a->close - a->edge_hi) - (int32_t)(e->close - e->edge_lo);
            const int32_t finish_hi = (int32_t)(a->close - a->edge_lo) - (int32_t)(e->close - e->edge_hi);
            (void)accu_timing_overlaps(finish_lo, finish_hi, band->delta_lo, band->delta_hi);
        } else if (!long_train) {
            accu_timing_check(result, active_issue - empty_issue, band->delta_lo, band->delta_hi);
        }
        if (!long_train && active->audio == DWA_SINGLE)
            spans[visible] |= active->before.len == active->after.len ? 1 : 2;
    }
    return !unmatched && (!p->sweep || (spans[0] == 3 && spans[1] == 3));
}

static DWA_CODE bool dwa_collect_pair(struct dwa_report *p, unsigned visit,
                                     unsigned visible, unsigned cell, unsigned anchor,
                                     unsigned *phases)
{
    const struct dwa_cell *const plan = &dwa_cells[cell];
    for (unsigned arm = 0; arm < 2; ++arm) {
        /* Separate the full-sweep partners by one field and retain both
           RI endpoint snapshots for the signed comparison. */
        if (p->sweep && arm && (!wait_line(0) || !wait_line(522) || !wait_line(0))) {
            p->flags |= BAD_VIDEO;
            return false;
        }
        struct dwa_row *const r = &p->row[p->complete++];
        r->cell = cell;
        r->audio = (arm ^ (visit & 1)) ? plan->audio : DWA_EMPTY;
        r->offer_delay = plan->delay;
        r->store.visit = visit;
        r->store.visible = visible;
        r->store.dense = 1;
        r->store.sample.anchor = anchor;
        r->store.flags = dwa_measure(r, p, plan->lines);
        p->flags |= r->store.flags;

        if (r->store.flags & (BAD_DEVICE | BAD_VIDEO | BAD_EDGE))
            return false;
        if (!r->store.flags && plan->lines == DWA_SHORT && r->audio == DWA_SINGLE)
            *phases |= r->before.len == r->after.len ? 1 : 2;
    }
    return true;
}

static DWA_CODE void dwa_test(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC || get_memory_size() < LOW_REGION + 3 * REGION_BYTES) {
        accu_skip(result, get_tv_type() != TV_NTSC ? ACCU_SKIP_TV_REGION : ACCU_SKIP_EXPANSION);
        return;
    }
    if (!accu_probe_claim_ai_video(result))
        return;
    C0_WRITE_STATUS(C0_STATUS() & ~1u);

    const bool sweep = accu_test_argument() == DWA_SWEEP;
    const unsigned visits = sweep ? 2 : 1, cells = sweep ? DWA_CELLS : sizeof dwa_default[0];
    struct dwa_report *const p = (void *)ACCU_SCRATCH(probe_packet);
    uint32_t *const code = (void *)ACCU_SCRATCH(cache_probe_arena);
    uint32_t *const screen = &regions[1].words[SCREEN_OFFSET / 4];
    uint32_t *const pcm = &regions[DWA_AUDIO_REGION].words[DWA_PCM / 4];
    uint32_t *const second = &regions[DWA_AUDIO_REGION].words[DWA_SECOND / 4];

    memset(p, 0, sizeof *p);
    p->magic = DWA_MAGIC;
    p->version = sweep ? 2 : 1;
    p->expected = visits * 4 * cells;
    p->stride = sizeof(struct dwa_row);
    p->sweep = sweep;
    p->target = LOW_REGION + DWS_TARGET_OFFSET;
    p->victim = LOW_REGION + DWS_VICTIM_OFFSET;
    p->origin = PhysicalAddr(screen);
    p->pcm = PhysicalAddr(pcm);
    p->second = PhysicalAddr(second);
    p->code = (uintptr_t)code;
    p->first_pc = p->code + (dwa_loop - dwa_image) * sizeof *code;
    p->scan_hash = dws_fill_scanout(screen);
    dwa_pcm(pcm, true);
    dwa_pcm(second, true);
    accu_install_code(code, dwa_image, DWS_IMAGE_BYTES);

    if (!drain_empty_ai() || !configure_vi_at(p->vi, p->origin)) {
        p->flags |= BAD_DEVICE;
        goto done;
    }
    ai[5] = 15;
    ai[2] = 1;
    fence();
    unsigned phases[2] = {0};
    for (unsigned visit = 0; visit < visits; ++visit) {
        for (unsigned mode = 0; mode < 2; ++mode) {
            const unsigned visible = mode ^ visit;
            if (!dws_window(visible)) {
                p->flags |= BAD_VIDEO;
                goto done;
            }
            for (unsigned slot = 0; slot < cells; ++slot) {
                const unsigned cell = sweep ? (visit ? cells - 1 - slot : slot) : dwa_default[visible][slot];
                const unsigned anchor = sweep ? DWS_ANCHOR_LINE : 112 + 128 * slot;
                if (!dwa_collect_pair(p, visit, visible, cell, anchor, &phases[visible]))
                    goto done;
            }
        }
    }

    for (unsigned visible = 0; sweep && visible < 2; ++visible) {
        if (phases[visible] == 3)
            continue;
        if (!dws_window(visible)) {
            p->flags |= BAD_VIDEO;
            goto done;
        }
        /* Acquire the missing class across successive fields and offer
           phases while holding the beam anchor and CPU body fixed.
           Keep each acquired pair in the signed timing checks. */
        for (unsigned i = 0; i < DWA_EXTRA_PAIRS && phases[visible] != 3; ++i) {
            const unsigned cell = phases[visible] & 2 ? 0
                : dwa_crossing_cells[i % (sizeof dwa_crossing_cells / sizeof *dwa_crossing_cells)];
            p->expected += 2;
            if (!dwa_collect_pair(p, visits + i, visible, cell, DWS_ANCHOR_LINE, &phases[visible]))
                goto done;
        }
    }
    for (unsigned i = 0; i < p->complete; ++i) {
        struct dwa_row *const r = &p->row[i];
        r->store.flags |= dwa_audio_guards(r);
        p->flags |= r->store.flags;
    }

    if (dws_scanout_hash(screen) != p->scan_hash || !dwa_pcm(pcm, false) || !dwa_pcm(second, false))
        p->flags |= BAD_DATA;
done:
    if (p->complete != p->expected)
        p->flags |= BAD_EDGE;
    accu_exact(result, p->flags, 0);
    if (!p->flags && !dwa_score(result, p)) {
        p->flags = DWA_APERTURE_ERROR;
        accu_exact(result, p->flags, 0);
    }

    const size_t bytes = offsetof(struct dwa_report, row) + p->complete * sizeof(struct dwa_row);
    data_cache_hit_writeback(p, bytes);
    accu_probe_capture(DWA_ID, p, bytes);
}

static const struct accu_parameter_range dwa_ranges[] = {
    {DWA_SWEEP, DWA_SWEEP, 1, "Reciprocal silent AI phase sweep"},
};
static const struct accu_parameters dwa_parameters = {
    .ranges = dwa_ranges, .range_count = sizeof dwa_ranges / sizeof *dwa_ranges,
};
const struct accu_test_meta accu_meta_2432 = {.parameters = &dwa_parameters};

#undef DWA_CODE
#undef DWA_DATA
