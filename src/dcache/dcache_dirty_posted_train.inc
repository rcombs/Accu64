enum {
    DPT_ID = 2843, DPT_MAGIC = 0x44505431, /* DPT1 */
    DPT_LINES = 256, DPT_SPLIT = 128, DPT_SHIFT = 32,
    DPT_TARGET = LOW_REGION + DWS_TARGET_OFFSET, DPT_VICTIM = DPT_TARGET - DWS_CACHE_BYTES,
    DPT_POST = 1, DPT_DWELL = 2, DPT_OPEN_PHASE = 4, DPT_ROWS = 2 * 2 * 2 * 2 * 4,
};

struct dpt_row {
    uint32_t order, placement, arm;
    struct dsv_row run;
    struct dsv_bank bank;
};

struct dpt_packet {
    uint32_t magic, version, stride, full, complete, expected, flags, elapsed;
    uint32_t target, victim, sink, origin, code, loop, post_pc, wait_pc, successor;
    uint32_t initial_vi[VI_REGS];
    struct dvt_edge survey[2][6];
    struct dpt_row row[DPT_ROWS];
};

_Static_assert(sizeof(struct dpt_row) == 304 && offsetof(struct dpt_packet, row) == 268 &&
               sizeof(struct dpt_packet) <= ACCU_cache_triples_live_OFFSET - ACCU_probe_packet_OFFSET,
               "Posted train packet fits below the independent live scratch record");
_Static_assert(!(DPT_TARGET & 0x7ff) && !(DPT_VICTIM & 0x7ff) &&
               (DPT_SHIFT + DPT_LINES) * 16 < (DSV_SINK_PHYS & 0x1fff) &&
               DWS_IMAGE_BYTES * 2 <= ACCU_cache_probe_arena_BYTES,
               "Dirty train and sink use disjoint cache indices");

extern const uint32_t dpt_image[], dpt_loop[], dpt_post_slots[], dpt_wait_slot[], dpt_successor[], dpt_wait_branch[];

static DSV_CODE void dpt_install(uint32_t *code, unsigned arm)
{
    uint32_t *const image = code + DWS_IMAGE_BYTES / sizeof *code;
    memcpy(image, dpt_image, DWS_IMAGE_BYTES);
    if (arm & DPT_POST)
        memcpy(image + (dpt_post_slots - dpt_image), dsv_burst_words, 3 * sizeof *code);
    if (arm & DPT_DWELL)
        image[dpt_wait_slot - dpt_image] = dpt_wait_branch[0];
    accu_install_code(code, image, DWS_IMAGE_BYTES);
}

/* Use the DSV1 video and dirty-tag preparation, with the victim only
 * one D-cache alias away. Capture VI and RI before the measured train,
 * and publish its split and successor stamps after the terminal drain. */
static DSV_CODE void dpt_measure(struct dpt_row *r, uint32_t *code, uint32_t scan,
                                 uint32_t vertical, uint32_t clock_origin)
{
    const unsigned shift = r->placement ? DPT_SHIFT * 16 : 0;
    uint32_t *const target = (void *)(uintptr_t)(0x80000000u | (DPT_TARGET + shift));
    uint32_t *const victim = (void *)(uintptr_t)(0x80000000u | (DPT_VICTIM + shift));
    uint32_t *const sink = (void *)(uintptr_t)(0x80000000u | DSV_SINK_PHYS);
    volatile struct dsv_prefix_live *const live = UncachedAddr(ACCU_SCRATCH(cache_triples_live));
    struct dws_row *const s = &r->run.store;
    const unsigned words = DPT_LINES * 4;
    dpt_install(code, r->arm);
    dws_seed(target, words, 0);
    dws_seed(victim, words, 1);
    dsv_seed_sink(sink);
    live->stream.sample.lines = DPT_LINES;
    live->stream.sample.age = dws_ages[s->phase];
    live->stream.sample.anchor = DWS_ANCHOR_LINE;
    live->stream.sample.witness = (uintptr_t)UncachedAddr(victim + words - 1);
    live->stream.tail.prefix = DPT_SPLIT;
    live->stream.tail.sink = (uintptr_t)UncachedAddr(sink);
    live->stream.tail.phase = 0;
    live->stream.tail.first_close = 0;
    live->bank.terminal = 0;
    live->bank.sync_open = clock_origin;
    for (unsigned i = 0; i < 4; ++i)
        live->stream.tail.sink_data[i] = 0;

    struct devices before, after;
    sample_devices(&before);
    s->ri_before = *wvs_ri;
    s->mi_before = before.mi;
    s->h_start = vi[9];
    if (!(s->ri_before & WVS_REFRESH_ENABLED) || !quiet(&before) || ai[2]) {
        s->flags = BAD_DEVICE;
        return;
    }
    if (((dws_run)code)(target, victim, &live->stream.sample)) {
        s->flags = BAD_EDGE;
        return;
    }
    s->sample = live->stream.sample;
    r->run.tail = live->stream.tail;
    r->bank = live->bank;
    sample_devices(&after);
    s->ri_after = *wvs_ri;
    s->mi_after = after.mi;
    if (!quiet(&after) || ai[2] || before.start != after.start || before.end != after.end ||
        before.current != after.current || ((s->ri_before ^ s->ri_after) & ~0x10000u))
        s->flags |= BAD_DEVICE;
    r->run.vertical = vi[10];
    if (s->h_start || vi[9] || vi[1] != scan || vi[2] != 320 || vi[0] != VI_CONTROL ||
        r->run.vertical != vertical)
        s->flags |= BAD_VIDEO;
    const struct dws_sample *const c = &s->sample;
    const struct dsv_tail *const t = &r->run.tail;
    const uint32_t half = t->pre_stamp[1] - t->pre_stamp[0];
    /* The DSV1 pad falls straight into the triplet, two CPU clocks
       ahead of the shared gate's branch-and-delay-slot convention. */
    const uint32_t phase = (2 * ((c->open - clock_origin) % 3) + half - 1) % 6;
    const uint32_t settle = t->last_open - t->post_close;
    const uint32_t dwell = (r->arm & DPT_DWELL) ? DPT_DWELL_COUNT : 0;
    if (c->beam != DWS_ANCHOR_LINE || c->previous + 2 != c->beam ||
        c->edge_hi - c->edge_lo > 128 || c->open - c->edge_hi < c->age ||
        c->open - c->edge_hi > c->age + 128 || half < 1 || half > 2 ||
        c->open - t->pre_stamp[0] != 4 ||
        c->end_hi - c->end_lo > 128 || c->end_beam < c->beam || c->end_beam > 230 ||
        c->close - c->open >= 100000 || t->next_close - c->open >= c->close - c->open ||
        t->post_close - t->next_close > 128 || settle < dwell || settle - dwell > 32 ||
        t->last_close - t->last_open > 192 || c->close - t->last_close >= c->close - c->open ||
        r->bank.next_beam[2] != c->end_beam + 2 ||
        r->bank.next_beam[1] - r->bank.next_beam[0] > 256)
        s->flags |= BAD_EDGE;
    if (phase != DPT_OPEN_PHASE)
        s->flags |= DWS_PHASE_ERROR;
    if (c->pre_errors || c->post_errors)
        s->flags |= DWS_TAG_ERROR;
    dws_check_payload(s, target, victim, words, words);

    const volatile uint32_t *const ram = UncachedAddr(sink);
    for (int i = -4; i < 8; ++i) {
        const uint32_t expected = i >= 0 && i < 3 && (r->arm & DPT_POST)
            ? DWS_TARGET_VALUE : wvs_seed(2, i);
        if (ram[i] != expected || (i >= 0 && i < 4 && t->sink_data[i] != expected))
            s->flags |= BAD_DATA;
        if (i >= 0 && i < 4) {
            r->run.sink_before[i] = t->sink_data[i];
            r->run.sink_after[i] = ram[i];
        }
    }
}

static DSV_CODE void dpt_collect(struct dpt_packet *p, uint32_t *code, uint32_t clock_origin)
{
    const unsigned orders = p->full ? 2 : 1, ages = p->full ? 2 : 1, arms = p->full ? 4 : 2;
    for (unsigned order = 0; order < orders; ++order)
        for (unsigned mode = 0; mode < 2; ++mode) {
            const unsigned passing = mode ^ order;
            const uint32_t vertical = passing ? DSV_PASS : DSV_EMPTY;
            if (!p->full && !mode) {
                /* As in DSV1, configure_vi_at already crossed a blank
                   field and returned at line zero with H closed. */
                if ((vi[4] & 0x3fe) != 0 || vi[9]) {
                    p->flags |= BAD_VIDEO;
                    return;
                }
                vi[10] = DSV_EMPTY;
                fence();
            } else if (!dsv_vertical_window(vertical)) {
                p->flags |= BAD_VIDEO;
                return;
            }
            if (p->full && !order && !dvt_survey(p->survey[passing], DWS_ANCHOR_LINE, 6)) {
                p->flags |= BAD_VIDEO;
                return;
            }
            for (unsigned n = 0; n < 2 * ages * arms; ++n) {
                const unsigned cell = order ? 2 * ages * arms - 1 - n : n;
                struct dpt_row *const r = &p->row[p->complete++];
                *r = (struct dpt_row){
                    .order = order, .placement = cell / (ages * arms), .arm = cell % arms,
                    .run.store = {.visible = passing, .dense = 1, .phase = cell / arms % ages},
                };
                dpt_measure(r, code, p->origin, vertical, clock_origin);
                p->flags |= r->run.store.flags;
                if (r->run.store.flags & (BAD_DEVICE | BAD_VIDEO | BAD_EDGE))
                    return;
            }
        }
}

/* Keep the signed comparisons within a coordinate and visitation order.
 * The dwell and immediate resumes can cross different VI edges, so each
 * has its own control and bounds. Runtime and payload checks precede
 * timing comparisons. Individual post-successor slopes are diagnostic. */
static DSV_CODE void dpt_score(struct dpt_packet *p)
{
    for (unsigned i = 0; i < p->complete; i += 2) {
        const struct dpt_row *const first = &p->row[i];
        const struct dpt_row *const second = first + 1;
        const bool posted_first = first->arm & DPT_POST;
        const bool dwell = first->arm & DPT_DWELL;
        const bool passing = first->run.store.visible;
        const struct dsv_row *const rows[] = {
            &(posted_first ? second : first)->run,
            &(posted_first ? first : second)->run,
        };
        const struct dws_sample *const a = &rows[0]->store.sample, *const b = &rows[1]->store.sample;
        if (a->open - a->edge_hi > b->open - b->edge_lo ||
            b->open - b->edge_hi > a->open - a->edge_lo) {
            p->flags |= DWS_PHASE_ERROR;
            continue;
        }
        int32_t post[2], successor[2], latter[2];
        for (unsigned arm = 0; arm < 2; ++arm) {
            const struct dws_sample *const c = &rows[arm]->store.sample;
            const struct dsv_tail *const t = &rows[arm]->tail;
            post[arm] = t->post_close - t->next_close;
            successor[arm] = t->last_close - t->last_open;
            latter[arm] = c->close - t->last_open;
            accu_timing_in_range(c->close - c->open, (passing ? 9140 : 9020) + (dwell ? 380 : 0),
                                 (passing ? 9270 : 9180) + (dwell ? 390 : 0));
            accu_timing_in_range(t->next_close - c->open, 4490, 4680);
            accu_timing_in_range(latter[arm], 4490, 4710);
            accu_timing_in_range(post[arm], 2, 5);
            accu_timing_in_range(successor[arm], dwell ? 22 : arm ? 48 : 24, dwell ? 29 : arm ? 56 : 30);
        }
        accu_timing_in_range(post[1] - post[0], -2, 2);
        accu_timing_in_range(successor[1] - successor[0], dwell ? -2 : 21, dwell ? 2 : 28);
        accu_timing_in_range(latter[1] - latter[0], dwell ? -4 : passing ? 23 : 10,
                             dwell ? 7 : passing ? 44 : 24);
    }
}

static DSV_CODE void dpt_test(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC || get_memory_size() < 0x700000) {
        accu_skip(result, get_tv_type() != TV_NTSC ? ACCU_SKIP_TV_REGION : ACCU_SKIP_EXPANSION);
        return;
    }
    const uint32_t start = TICKS_READ();
    if (!accu_probe_claim_ai_video(result))
        return;
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    struct dpt_packet *const p = (void *)ACCU_SCRATCH(probe_packet);
    uint32_t *const code = (void *)ACCU_SCRATCH(cache_probe_arena);
    uint32_t *const screen = &regions[0].words[SCREEN_OFFSET / 4];
    const bool full = accu_test_argument() != 0;
    memset(p, 0, offsetof(struct dpt_packet, row));
    p->magic = DPT_MAGIC;
    p->version = 1;
    p->stride = sizeof(struct dpt_row);
    p->full = full;
    p->expected = full ? DPT_ROWS : 8;
    p->target = DPT_TARGET;
    p->victim = DPT_VICTIM;
    p->sink = DSV_SINK_PHYS;
    p->origin = PhysicalAddr(screen);
    p->code = (uintptr_t)code;
    p->loop = p->code + 4 * (dpt_loop - dpt_image);
    p->post_pc = p->code + 4 * (dpt_post_slots - dpt_image);
    p->wait_pc = p->code + 4 * (dpt_wait_slot - dpt_image);
    p->successor = p->code + 4 * (dpt_successor - dpt_image);
    const uint32_t scan_hash = dws_fill_scanout(screen);
    if (drain_empty_ai() && configure_vi_at(p->initial_vi, p->origin))
        dpt_collect(p, code, start);
    else
        p->flags |= BAD_DEVICE;
    if (p->complete != p->expected)
        p->flags |= BAD_EDGE;
    if (dws_scanout_hash(screen) != scan_hash)
        p->flags |= BAD_DATA;
    if (!p->flags)
        dpt_score(p);
    p->elapsed = TICKS_READ() - start;
    const size_t bytes = offsetof(struct dpt_packet, row) + p->complete * sizeof(struct dpt_row);
    data_cache_hit_writeback(p, bytes);
    accu_probe_capture(DPT_ID, p, bytes);
    accu_exact(result, p->flags, 0);
}

static const struct accu_parameter_range dpt_ranges[] = {{1, 1, 1, "Reciprocal posted-train and dwell crossover"}};
static const struct accu_parameters dpt_parameters = {.ranges = dpt_ranges, .range_count = 1};
const struct accu_test_meta accu_meta_2843 = {.parameters = &dpt_parameters};
