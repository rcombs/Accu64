#define DTX_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.108.dense_word_translation")))

enum {
    DTX_ID = 2522, DTX_PROFILE = 4, DTX_MAGIC = 0x44545831, /* DTX1 */
    DTX_SHIFT = 123, DTX_DOTS = 32, DTX_PHASES = 7, DTX_COMPACT_PHASE = 3,
    DTX_ROWS = 2 * 2 * 2 * DTX_PHASES * 2 * DWT_PREFIXES,
};
static const struct {
    unsigned padding, min, max;
    bool second;
} dtx_phases[DTX_PHASES] = {
    {0, 0, 0, false},
    {20, 0, 0, false},
    {28, 0, 0, false},
    {32, 46, 88, true},
    {36, 46, 88, true},
    {76, 26, 52, false},
    {80, 26, 52, false},
};

struct dtx_mark { uint32_t lo, hi, line, ri; };
struct dtx_edges { struct dtx_mark first, next, bank; };
struct dtx_row { struct dwt_row run; uint32_t shifted; };
struct dtx_report {
    uint32_t magic, version, id, complete, expected, flags, stride, compact, shift, elapsed;
    uint32_t target, victim, origin, code, first_pc, vi[VI_REGS], scan_hash;
    struct dtx_edges cadence[2][2]; /* translated, visible */
    struct dtx_row row[DTX_ROWS];
};

_Static_assert(sizeof(struct dtx_row) == 180 && offsetof(struct dtx_report, row) == 312 &&
               DWT_PACKET_OFFSET + sizeof(struct dtx_report) <= ACCU_probe_packet_BYTES,
               "DTX1 packet layout");

static inline struct dtx_mark dtx_read_mark(void)
{
    struct dtx_mark m;
    __asm__ volatile(
        ".set push; .set noreorder\n"
        "mfc0 %0,$9; lw %2,0(%4); lw %3,0(%5); mfc0 %1,$9\n"
        ".set pop"
        : "=&r"(m.lo), "=&r"(m.hi), "=&r"(m.line), "=&r"(m.ri)
        : "r"(vi + 4), "r"(wvs_ri) : "memory");
    return m;
}

static DTX_CODE bool dtx_line_period(struct dtx_edges *edges)
{
    /* This survey runs in a separate scanline before the train's beam gate.
       BANK is parity and does not identify the train's refresh grants. */
    struct dtx_mark prior = dtx_read_mark(), next;
    const uint32_t start = prior.lo;
    bool first = false, bank = false;
    do {
        next = dtx_read_mark();
        if (!first && prior.line == DWS_ANCHOR_LINE - 2 && next.line == DWS_ANCHOR_LINE) {
            edges->first = (struct dtx_mark){prior.lo, next.hi, next.line, next.ri};
            first = true;
        } else if (first) {
            if (!bank && ((prior.ri ^ next.ri) & 0x10000u)) {
                edges->bank = (struct dtx_mark){prior.lo, next.hi, next.line, next.ri};
                bank = true;
            }
            if (prior.line == DWS_ANCHOR_LINE && next.line == DWS_ANCHOR_LINE + 2) {
                edges->next = (struct dtx_mark){prior.lo, next.hi, next.line, next.ri};
                return true;
            }
        }
        prior = next;
    } while (next.hi - start < 1100000);
    return false;
}

static const struct dwt_row *dtx_arm(const struct dtx_report *p, unsigned pass, unsigned shifted,
                                     unsigned visible, unsigned phase, unsigned dense, unsigned prefix)
{
    /* Reverse every dimension within the second pass. */
    const unsigned block = (2 * pass + (shifted ^ pass)) * 2 + (visible ^ pass);
    if (p->compact)
        return &p->row[block].run;
    const unsigned age = pass ? DTX_PHASES - 1 - phase : phase;
    const unsigned end = pass ? DWT_PREFIXES - 1 - prefix : prefix;
    return &p->row[((block * DTX_PHASES + age) * 2 + (dense ^ pass)) * DWT_PREFIXES + end].run;
}

/* Convert the scanline observations into bounds on the opening of the horizontal
 * window. The two endpoints preserve the uncertainty from sampling the
 * transition. */
static inline void dtx_open_bounds(const struct dwt_row *arm, unsigned translated,
                                   uint32_t *lo, uint32_t *hi)
{
    const struct dws_sample *s = &arm->store.sample;
    const uint32_t youngest = s->open - s->edge_hi + translated * DTX_SHIFT;
    const uint32_t oldest = s->open - s->edge_lo + translated * DTX_SHIFT;
    *lo = youngest > *lo ? youngest : *lo;
    *hi = oldest < *hi ? oldest : *hi;
}

static DTX_CODE void dtx_score(struct accu_result *result, struct dtx_report *p)
{
    const unsigned phases = p->compact ? 1 : DTX_PHASES;
    const unsigned densities = p->compact ? 1 : 2;
    for (unsigned pass = 0; pass < (p->compact ? 1 : 2); ++pass)
        for (unsigned phase = 0; phase < phases; ++phase)
            for (unsigned dense = 0; dense < densities; ++dense)
                for (unsigned prefix = p->compact ? 2 : 0; prefix < DWT_PREFIXES; ++prefix) {
                    const unsigned slot = p->compact ? DTX_COMPACT_PHASE : phase;
                    uint32_t lo = 0, hi = UINT32_MAX;
                    /* Put all measured launch brackets on the original window's timebase. */
                    for (unsigned t = 0; t < 2; ++t) {
                        const struct dwt_row *c = dtx_arm(p, pass, t, 0, phase, dense, prefix);
                        const struct dwt_row *v = dtx_arm(p, pass, t, 1, phase, dense, prefix);
                        const int32_t excess = (int32_t)v->clocks - (int32_t)c->clocks;
                        dtx_open_bounds(c, t, &lo, &hi);
                        dtx_open_bounds(v, t, &lo, &hi);
                        accu_timing_check(result, c->clocks, dwt_closed_clocks[prefix][0] + 3 * dense,
                                          dwt_closed_clocks[prefix][1] + 3 * dense);
                        if (!t)
                            accu_timing_check(result, excess, dwt_visible_excess[prefix][0],
                                              dwt_visible_excess[prefix][1]);
                        if (prefix == 2 && (t || p->compact) && dtx_phases[slot].max)
                            accu_timing_check(result, excess, dtx_phases[slot].min, dtx_phases[slot].max);
                        if (t && (c->store.sample.end_beam != DWS_ANCHOR_LINE ||
                                  v->store.sample.end_beam != DWS_ANCHOR_LINE))
                            p->flags |= DWS_PHASE_ERROR;
                        if (prefix == 1 && dtx_phases[slot].second) {
                            /* Match the independent first and second closes before subtracting. */
                            const struct dwt_row *first_c = dtx_arm(p, pass, t, 0, phase, dense, 0);
                            const struct dwt_row *first_v = dtx_arm(p, pass, t, 1, phase, dense, 0);
                            const int32_t first = (int32_t)first_v->clocks - (int32_t)first_c->clocks;
                            dtx_open_bounds(first_c, t, &lo, &hi);
                            dtx_open_bounds(first_v, t, &lo, &hi);
                            accu_timing_check(result, first, -2, 2);
                            if (!t)
                                accu_timing_check(result, excess - first, 24, 44);
                        }
                    }
                    if (lo > hi)
                        p->flags |= DWS_PHASE_ERROR;
                }
}

static DTX_CODE void dtx_test(struct accu_result *result, unsigned id, bool compact)
{
    struct dtx_report *const p = UncachedAddr((uint8_t *)ACCU_SCRATCH(probe_packet) + DWT_PACKET_OFFSET);
    uint32_t *const code = (void *)ACCU_SCRATCH(cache_probe_arena);
    uint32_t *const screen = &regions[0].words[SCREEN_OFFSET / 4];
    memset(p, 0, offsetof(struct dtx_report, row));
    p->magic = DTX_MAGIC;
    p->version = 1;
    p->id = id;
    p->expected = compact ? 4 : DTX_ROWS;
    p->stride = sizeof(struct dtx_row);
    p->compact = compact;
    p->shift = DTX_SHIFT;
    p->elapsed = TICKS_READ();
    p->target = LOW_REGION + DWS_TARGET_OFFSET;
    p->victim = LOW_REGION + DWS_VICTIM_OFFSET;
    p->origin = PhysicalAddr(screen);
    p->code = (uintptr_t)code;
    p->first_pc = (uintptr_t)code + 4 * (dwt_loop - dwt_image);
    p->scan_hash = dws_fill_scanout(screen);

    uint32_t setup[VI_REGS];
    if (!drain_empty_ai() || !configure_vi_at(setup, p->origin)) {
        p->flags |= BAD_DEVICE;
        goto finish;
    }
    for (unsigned i = 0; i < VI_REGS; ++i)
        p->vi[i] = setup[i];

    const unsigned phases = compact ? 1 : DTX_PHASES;
    const unsigned densities = compact ? 1 : 2;
    for (unsigned pass = 0; pass < (compact ? 1 : 2); ++pass)
        for (unsigned shift = 0; shift < 2; ++shift) {
            const unsigned translated = shift ^ pass;
            const unsigned age = DWT_GATE - translated * DTX_SHIFT;
            for (unsigned mode = 0; mode < 2; ++mode) {
                const unsigned visible = mode ^ pass;
                const uint32_t h = visible ? gate[visible] - translated * (DTX_DOTS * 0x10001u) : 0;
                if (!dws_horizontal(h)) {
                    p->flags |= BAD_VIDEO;
                    goto finish;
                }
                if (!pass && (!compact || (!translated && !visible)) &&
                    !dtx_line_period(&p->cadence[translated][visible])) {
                    p->flags |= BAD_EDGE;
                    goto finish;
                }
                for (unsigned slot = 0; slot < phases; ++slot) {
                    const unsigned phase = pass ? phases - 1 - slot : slot;
                    const unsigned padding = dtx_phases[compact ? DTX_COMPACT_PHASE : phase].padding + pass;
                    for (unsigned density = 0; density < densities; ++density)
                        for (unsigned n = compact ? 2 : 0; n < DWT_PREFIXES; ++n) {
                            const unsigned index = pass ? DWT_PREFIXES - 1 - n : n;
                            struct dtx_row *const row = &p->row[p->complete++];
                            *row = (struct dtx_row){
                                .run = {.store = {.visit = pass, .visible = visible,
                                                  .dense = density ^ pass, .phase = phase},
                                        .padding = padding},
                                .shifted = translated,
                            };
                            dwt_measure(&row->run, code, p->origin, dwt_prefixes[index], age, h);
                            p->flags |= row->run.store.flags;
                            if (row->run.store.flags & (BAD_DEVICE | BAD_VIDEO | BAD_EDGE))
                                goto finish;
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
        dtx_score(result, p);
    if (p->flags)
        accu_exact(result, p->flags, 0);
    p->elapsed = TICKS_READ() - p->elapsed;

    accu_probe_capture(id, p, offsetof(struct dtx_report, row) + p->complete * sizeof(struct dtx_row));
}

static DTX_CODE void dtx_default(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    if (!accu_probe_claim_ai_video(result))
        return;
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    dtx_test(result, DTX_ID, true);
}

#undef DTX_CODE
