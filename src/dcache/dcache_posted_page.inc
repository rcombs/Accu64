enum {
    DPP_ID = 2472, DPP_MAGIC = 0x44505031, /* DPP1 */
    DPP_SINKS = 2, DPP_PLACEMENTS = 3, DPP_COUNTS = 4,
    DPP_CELLS = DPP_COUNTS * DPP_SINKS * DPP_PLACEMENTS * DPA_VICTIMS,
    DPP_ROWS = VISITS * DPP_CELLS * DPA_PHASES,
    DPP_TARGET = LOW_REGION + DWS_TARGET_OFFSET + DPA_TRAIN_OFFSET,
    DPP_VICTIM = LOW_REGION + DWS_VICTIM_OFFSET + DPA_TRAIN_OFFSET,
    DPP_NEXT = DPP_TARGET + 16, DPP_NEXT_LOCAL = DPP_NEXT + 0x2000,
    DPP_NEXT_REMOTE = DPP_NEXT + 2 * REGION_BYTES,
    DPP_SINK_LOCAL = 0x407dc0,
};

static const uint32_t dpp_next[DPP_PLACEMENTS] = {DPP_NEXT, DPP_NEXT_LOCAL, DPP_NEXT_REMOTE};
static const uint32_t dpp_sink[DPP_SINKS] = {DSV_SINK_PHYS, DPP_SINK_LOCAL};
static const uint8_t dpp_words[DPP_COUNTS] = {0, 1, 3, 5};

struct dpp_row {
    struct dpa_row sample;
    uint32_t placement, sink, total;
};
struct dpp_packet {
    uint32_t magic, version, stride, expected, complete, flags, full, elapsed;
    uint32_t code, predecessor, posted, successor, target, victim, age;
    uint32_t next[DPP_PLACEMENTS], sink[DPP_SINKS], video[VI_REGS];
    struct dpp_row rows[DPP_ROWS];
};

#define DPP_PACKET (*(struct dpp_packet *)ACCU_SCRATCH(probe_packet))

_Static_assert(sizeof(struct dpp_row) == 204 && offsetof(struct dpp_packet, rows) == 136 &&
               sizeof DPP_PACKET <= ACCU_probe_packet_BYTES, "DPP1 wire and packet layout");
_Static_assert((DPP_NEXT_LOCAL & 0x1fff) == (DPP_NEXT & 0x1fff) &&
               (DPP_NEXT_REMOTE & 0x1fff) == (DPP_NEXT & 0x1fff) &&
               (DPP_SINK_LOCAL & 0x1fff) == (DSV_SINK_PHYS & 0x1fff) &&
               DPP_TARGET - 16 > DPP_VICTIM + 32 && DPP_SINK_LOCAL + 48 < DPP_NEXT_LOCAL - 16 &&
               DPP_NEXT_LOCAL + 32 < LOW_REGION + SCREEN_OFFSET &&
               DSV_SINK_PHYS + 48 < DPP_NEXT_REMOTE - 16 &&
               DPP_NEXT_REMOTE + 32 < ACCU_EXPANSION_FIXTURE_END, "DPP1 demand, victim and sink placement");

static void dpp_capture(struct accu_result *result)
{
    (void)result;
    struct dpp_packet *const p = &DPP_PACKET;
    p->elapsed = TICKS_READ() - p->elapsed;
    accu_probe_capture(DPP_ID, p, offsetof(struct dpp_packet, rows) + p->complete * sizeof p->rows[0]);
}

static const struct dpp_row *dpp_at(const struct dpp_packet *p, unsigned visit, unsigned words, unsigned placement,
                                   unsigned sink, unsigned dirty, unsigned phase)
{
    const unsigned cell = ((((words * DPP_PLACEMENTS + placement) * DPP_SINKS + sink) *
                            DPA_VICTIMS + dirty) * DPA_PHASES) + phase;
    return &p->rows[visit ? DPP_ROWS - 1 - cell : cell];
}

/* Compare the successor with its reference after the same posted word. This
 * isolates the cost of changing the page accessed next. */
static int32_t dpp_delta(const struct dpp_row *a, const struct dpp_row *b)
{
    return (int32_t)a->total - (int32_t)b->total;
}

static void dpp_score(struct dpp_packet *p, struct accu_result *result)
{
    /* The seven slots plus the closing Count read take eight clocks
       without a stall. VR4300 UM §§4.9, 11.3.2 and 12.6.3 distinguish
       admission to the outgoing buffer, replacement and bus transfer. */
    struct band { int8_t lo, hi; };
    struct absolute { uint8_t lo, hi; };
    static const struct band admission[DPP_COUNTS][DPA_VICTIMS] = {
        {{8, 8}, {8, 8}}, {{8, 8}, {8, 8}}, {{8, 8}, {8, 9}}, {{9, 10}, {33, 34}},
    };
    static const struct absolute successor[DPP_PLACEMENTS][DPP_SINKS][DPP_COUNTS][DPA_VICTIMS] = {
        {
            {{{39, 40}, {60, 61}}, {{42, 43}, {77, 77}}, {{75, 76}, {109, 110}}, {{107, 107}, {117, 118}}},
            {{{39, 40}, {60, 61}}, {{60, 61}, {87, 88}}, {{93, 94}, {120, 120}}, {{125, 125}, {128, 128}}},
        },
        {
            {{{47, 47}, {60, 61}}, {{50, 50}, {77, 77}}, {{83, 83}, {109, 110}}, {{114, 115}, {117, 118}}},
            {{{47, 47}, {60, 61}}, {{60, 61}, {87, 88}}, {{93, 94}, {120, 120}}, {{125, 125}, {128, 128}}},
        },
        {
            {{{47, 47}, {57, 58}}, {{53, 53}, {77, 77}}, {{86, 86}, {109, 110}}, {{117, 118}, {117, 118}}},
            {{{39, 40}, {50, 50}}, {{50, 50}, {77, 77}}, {{83, 83}, {109, 110}}, {{114, 115}, {117, 118}}},
        },
    };
    /* Other page minus original page at matching openings. The first
       and second entries in each pair are the no-store and posted arms. */
    static const struct band page[DPP_PLACEMENTS - 1][DPP_SINKS][DPA_VICTIMS][2] = {
        {{{{7, 8}, {7, 8}}, {{0, 0}, {0, 0}}}, {{{7, 8}, {0, 0}}, {{0, 0}, {0, 0}}}},
        {{{{7, 8}, {10, 11}}, {{-3, -3}, {0, 0}}}, {{{0, 0}, {-11, -10}}, {{-11, -10}, {-11, -10}}}},
    };
    static const struct band sink_interaction[DPP_PLACEMENTS][DPA_VICTIMS] = {
        {{18, 18}, {10, 11}}, {{10, 11}, {10, 11}}, {{4, 5}, {7, 8}},
    };
    static const struct band dirty_total[DPP_PLACEMENTS][DPP_SINKS] = {
        {{13, 14}, {6, 6}}, {{13, 14}, {13, 14}}, {{13, 14}, {16, 17}},
    };
    static const struct band dirty_admission[DPP_COUNTS - 1] = {{0, 0}, {0, 1}, {24, 24}};

    for (unsigned visit = 0; visit < VISITS; ++visit)
        for (unsigned j = 0; j < DPA_PHASES; ++j) {
            const struct dpp_row *row[DPP_COUNTS][DPP_PLACEMENTS][DPP_SINKS][DPA_VICTIMS];
            const struct dpa_row *group[DPP_CELLS];
            unsigned n = 0;
            for (unsigned words = 0; words < DPP_COUNTS; ++words)
                for (unsigned place = 0; place < DPP_PLACEMENTS; ++place)
                    for (unsigned sink = 0; sink < DPP_SINKS; ++sink)
                        for (unsigned dirty = 0; dirty < DPA_VICTIMS; ++dirty) {
                            const struct dpp_row *const r = dpp_at(p, visit, words, place, sink, dirty, j);
                            row[words][place][sink][dirty] = r;
                            group[n++] = &r->sample;
                            const struct band admit = admission[words][dirty];
                            const struct absolute next = successor[place][sink][words][dirty];
                            accu_timing_check(result, r->sample.cycles[DPA_PREDECESSOR], 46, 47);
                            accu_timing_check(result, r->sample.cycles[DPA_ADMISSION], admit.lo, admit.hi);
                            accu_timing_check(result, r->sample.cycles[DPA_SUCCESSOR], next.lo, next.hi);
                        }
            if (!dpa_shared(group, n)) {
                p->flags |= DPA_BAD_PHASE;
                continue;
            }
            for (unsigned words = 0; words < DPP_COUNTS; ++words)
                for (unsigned place = 0; place < DPP_PLACEMENTS; ++place)
                    for (unsigned sink = 0; sink < DPP_SINKS; ++sink)
                        for (unsigned dirty = 0; dirty < DPA_VICTIMS; ++dirty) {
                            const struct dpp_row *const r = row[words][place][sink][dirty];
                            const struct dpp_row *const zero = row[0][place][sink][dirty];
                            if (place) {
                                const struct dpp_row *const base = row[words][0][sink][dirty];
                                const struct band b = page[place - 1][sink][dirty][words != 0];
                                accu_timing_check(result, dpp_delta(r, base), b.lo, b.hi);
                                accu_timing_check(result, dpa_contrast(&r->sample, &base->sample, DPA_ADMISSION), 0, 0);
                            }
                            if (words && sink) {
                                const struct dpp_row *const base = row[words][place][0][dirty];
                                const struct dpp_row *const base_zero = row[0][place][0][dirty];
                                const struct band b = sink_interaction[place][dirty];
                                accu_timing_check(result, dpp_delta(r, zero) - dpp_delta(base, base_zero), b.lo, b.hi);
                            }
                            if (words && dirty) {
                                const struct dpp_row *const clean = row[words][place][sink][0];
                                const struct dpp_row *const clean_zero = row[0][place][sink][0];
                                const struct band b = dirty_total[place][sink];
                                const struct band a = dirty_admission[words - 1];
                                accu_timing_check(result, dpp_delta(r, zero) - dpp_delta(clean, clean_zero), b.lo, b.hi);
                                accu_timing_check(result, dpa_contrast(&r->sample, &zero->sample, DPA_ADMISSION) -
                                                  dpa_contrast(&clean->sample, &clean_zero->sample, DPA_ADMISSION), a.lo, a.hi);
                            }
                        }
        }
}

static void dpp_test(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC || get_memory_size() < 0x700000) {
        accu_skip(result, get_tv_type() != TV_NTSC ? ACCU_SKIP_TV_REGION : ACCU_SKIP_EXPANSION);
        return;
    }
    const uint32_t start = TICKS_READ();
    if (!accu_probe_claim_ai_video(result))
        return;

    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    struct dpp_packet *const p = &DPP_PACKET;
    uint32_t *const screen = &regions[0].words[SCREEN_OFFSET / 4];
    uint32_t *const code = (void *)ACCU_SCRATCH(cache_probe_arena);
    *p = (struct dpp_packet){
        .magic = DPP_MAGIC, .version = 1, .stride = sizeof p->rows[0], .elapsed = start,
        .expected = DPP_ROWS, .full = 1, .age = DPA_AGE,
        .code = (uintptr_t)code, .predecessor = (uintptr_t)code + 4 * (dpa_predecessor - dpa_image),
        .posted = (uintptr_t)code + 4 * (dpa_slots - dpa_image),
        .successor = (uintptr_t)code + 4 * (dpa_successor - dpa_image),
        .target = DPP_TARGET, .victim = DPP_VICTIM,
    };

    memcpy(p->next, dpp_next, sizeof p->next);
    memcpy(p->sink, dpp_sink, sizeof p->sink);
    accu_after_cleanup(dpp_capture);

    const uint32_t hash = dws_fill_scanout(screen);
    if (!drain_empty_ai() || !configure_vi_at(p->video, PhysicalAddr(screen)) ||
        (vi[4] & 0x3fe) || vi[9]) {
        p->flags |= BAD_VIDEO;
        goto finish;
    }
    vi[10] = DSV_EMPTY;
    fence();
    p->video[10] = vi[10];

    for (unsigned visit = 0; visit < VISITS; ++visit)
        for (unsigned i = 0; i < DPP_CELLS; ++i) {
            const unsigned cell = visit ? DPP_CELLS - 1 - i : i;
            const unsigned dirty = cell % DPA_VICTIMS;
            const unsigned sink = cell / DPA_VICTIMS % DPP_SINKS;
            const unsigned placement = cell / (DPA_VICTIMS * DPP_SINKS) % DPP_PLACEMENTS;
            const unsigned words = dpp_words[cell / (DPA_VICTIMS * DPP_SINKS * DPP_PLACEMENTS)];
            if (i % (DPP_CELLS / DPP_COUNTS) == 0)
                dpa_install(code, words, 0);
            for (unsigned j = 0; j < DPA_PHASES; ++j) {
                const unsigned phase = visit ? DPA_PHASES - 1 - j : j;
                struct dpp_row *const r = &p->rows[p->complete++];
                *r = (struct dpp_row){
                    .sample = {.visit = visit, .words = words, .dirty = dirty, .phase = phase},
                    .placement = placement, .sink = sink,
                };
                const bool ran = dpa_visit(&r->sample, code, p->video[0], p->video[1], p->next[placement], p->sink[sink]);
                const uint32_t *const cycles = r->sample.cycles;
                r->total = cycles[DPA_PREDECESSOR] + cycles[DPA_ADMISSION] + cycles[DPA_SUCCESSOR];
                p->flags |= r->sample.flags;
                if (!ran)
                    goto finish;
            }
        }

    if (dws_scanout_hash(screen) != hash)
        p->flags |= BAD_DATA;
finish:
    if (p->complete != p->expected)
        p->flags |= BAD_EDGE;
    accu_exact(result, p->flags, 0);
    if (!p->flags)
        dpp_score(p, result);
    if (p->flags)
        accu_exact(result, p->flags, 0);
}
