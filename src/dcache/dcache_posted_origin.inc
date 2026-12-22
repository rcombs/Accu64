enum {
    DSO_ID = 2479, DSO_MAGIC = 0x44534f31, /* DSO1 */
    DSO_FULL = 1, DSO_PREDECESSORS = 3, DSO_HISTORY = 2, DSO_BAD_PRIME = 256,
    DSO_COMPACT_PHASES = 2,
};
static const uint8_t dso_words[] = {0, 5, 6, 7};
enum {
    DSO_COUNTS = sizeof dso_words / sizeof *dso_words,
    DSO_CELLS = DSO_COUNTS * DSO_PREDECESSORS * DPP_SINKS * DSO_HISTORY,
    DSO_ROWS = VISITS * DSO_CELLS * DPA_PHASES,
};

struct dso_row {
    struct dpa_row sample;
    uint32_t predecessor, sink, turnover, total, prime[3];
};
struct dso_packet {
    uint32_t magic, version, stride, expected, complete, flags, full, elapsed;
    uint32_t code, predecessor, posted, successor, target, victim, next, age, prime_pc;
    uint32_t sink[DPP_SINKS], turnaround[DPP_SINKS], video[VI_REGS];
    struct dso_row rows[DSO_ROWS];
};

#define DSO_PACKET (*(struct dso_packet *)ACCU_SCRATCH(probe_packet))

_Static_assert(sizeof(struct dso_row) == 220 && offsetof(struct dso_packet, rows) == 140 &&
               sizeof DSO_PACKET <= ACCU_probe_packet_BYTES, "DSO1 packet layout");
_Static_assert(DPP_NEXT_LOCAL + 32 < DPP_SINK_LOCAL + 0x800 - 16 &&
               DPP_SINK_LOCAL + 0x800 + 48 < LOW_REGION + SCREEN_OFFSET &&
               DSV_SINK_PHYS + 0x800 + 48 < DPP_NEXT_REMOTE - 16,
               "DSO1 earlier-page turnarounds lie outside sink and successor buffers");

extern const uint32_t dso_prepare_alias[], dso_prepare_hit[], dso_before_gate[], dso_prime[];

static void dso_install(uint32_t *code, unsigned words, unsigned predecessor)
{
    uint32_t image[DPA_IMAGE_BYTES / 4];
    memcpy(image, dpa_image, sizeof image);
    /* Keep the last SW at the last slot in every nonempty burst.
       VR4300 UM §§4.9 and 12.5.3–4 describe when externally dependent
       stores can stall. They do not specify the measured sixth-word cost. */
    memcpy(image + (dpa_slots - dpa_image) + DPA_STORES - words, dpa_stores, sizeof *image * words);
    if (predecessor != DPA_ALLOCATE)
        image[dso_prepare_alias - dpa_image] = *dso_prepare_hit;
    if (predecessor == DPA_NO_PREDECESSOR)
        image[dpa_predecessor - dpa_image] = 0;
    image[dso_before_gate - dpa_image] = 0x10000000u | ((dso_prime - dso_before_gate - 1) & 0xffffu);
    image[dso_before_gate - dpa_image + 1] = 0;
    accu_install_code(code, image, sizeof image);
}

static void dso_capture(struct accu_result *result)
{
    (void)result;
    struct dso_packet *const p = &DSO_PACKET;
    p->elapsed = TICKS_READ() - p->elapsed;
    accu_probe_capture(DSO_ID, p, offsetof(struct dso_packet, rows) + p->complete * sizeof p->rows[0]);
}

static const struct dso_row *dso_at(const struct dso_packet *p, unsigned visit, unsigned length, unsigned predecessor,
                                   unsigned sink, unsigned history, unsigned phase, unsigned phases)
{
    const unsigned cell = ((length * DSO_PREDECESSORS + predecessor) * DPP_SINKS + sink) * DSO_HISTORY + history;
    const unsigned i = cell * phases + phase;
    return &p->rows[visit ? p->expected - 1 - i : i];
}

/* The first five stores establish the history for the sixth. Vary the VI source
 * address to test whether the last store encounters the same contention. */
static void dso_score(struct dso_packet *p, struct accu_result *result, unsigned phases)
{
    /* Original-console bands in CPU clocks. The seven-slot window takes
       eight clocks before any wait. Turnover changes where later wait
       time appears, so qualify the admission and successor separately. */
    struct band { int16_t lo, hi; };
    static const struct band admission[2][DSO_COUNTS] = {
        {{8, 8}, {9, 10}, {25, 26}, {40, 41}},
        {{8, 8}, {9, 10}, {32, 33}, {48, 49}},
    };
    for (unsigned visit = 0; visit < VISITS; ++visit)
        for (unsigned phase = 0; phase < phases; ++phase) {
            const struct dpa_row *group[DSO_CELLS];
            unsigned count = 0;
            for (unsigned predecessor = 0; predecessor < DSO_PREDECESSORS; ++predecessor)
                for (unsigned sink = 0; sink < DPP_SINKS; ++sink)
                    for (unsigned history = 0; history < DSO_HISTORY; ++history) {
                        const bool allocate = predecessor == DPA_ALLOCATE;
                        const bool shifted = history || (allocate && sink);
                        const struct band before = allocate ? (struct band){46, 47} : (struct band){2, 2};
                        const struct band steady = sink ? (struct band){119, 120} : (struct band){109, 109};
                        const struct band five = shifted ?
                            (sink ? (struct band){127, 127} : (struct band){116, 117}) : steady;
                        const struct band next[DSO_COUNTS] = {
                            sink && !allocate ? (struct band){46, 47} : (struct band){39, 40},
                            five, steady, steady,
                        };
                        const struct dso_row *rows[DSO_COUNTS];
                        for (unsigned length = 0; length < DSO_COUNTS; ++length) {
                            const struct dso_row *const r = dso_at(p, visit, length, predecessor, sink, history, phase, phases);
                            rows[length] = r;
                            group[count++] = &r->sample;
                            const uint32_t *const c = r->sample.cycles;
                            const struct band issue = admission[shifted][length];
                            accu_timing_check(result, c[DPA_PREDECESSOR], before.lo, before.hi);
                            accu_timing_check(result, c[DPA_ADMISSION], issue.lo, issue.hi);
                            accu_timing_check(result, c[DPA_SUCCESSOR], next[length].lo, next[length].hi);
                            if (predecessor == DPA_HIT) {
                                const struct dso_row *const sham = dso_at(p, visit, length, DPA_NO_PREDECESSOR,
                                                                          sink, history, phase, phases);
                                accu_timing_check(result, dpa_contrast(&r->sample, &sham->sample, DPA_ADMISSION), 0, 0);
                                accu_timing_check(result, dpa_contrast(&r->sample, &sham->sample, DPA_SUCCESSOR), 0, 0);
                            }
                        }
                        const struct dpa_row *const fifth = &rows[1]->sample;
                        const struct dpa_row *const sixth = &rows[2]->sample;
                        accu_timing_check(result, dpa_contrast(sixth, fifth, DPA_ADMISSION),
                                          shifted ? 22 : 15, shifted ? 24 : 17);
                        accu_timing_check(result, dpa_contrast(sixth, fifth, DPA_SUCCESSOR),
                                          shifted ? -8 : sink ? -1 : 0, shifted ? -7 : 0);
                        accu_timing_check(result, (int32_t)rows[2]->total - (int32_t)rows[1]->total, 15, 17);
                        accu_timing_check(result, (int32_t)rows[3]->total - (int32_t)rows[2]->total, 15, 17);
                    }
            if (!dpa_shared(group, count))
                p->flags |= DPA_BAD_PHASE;
        }

    if (p->flags)
        accu_exact(result, p->flags, 0);
}

static void dso_test(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC || get_memory_size() < 0x700000) {
        accu_skip(result, get_tv_type() != TV_NTSC ? ACCU_SKIP_TV_REGION : ACCU_SKIP_EXPANSION);
        return;
    }
    const uint32_t start = TICKS_READ();
    if (!accu_probe_claim_ai_video(result))
        return;

    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    struct dso_packet *const p = &DSO_PACKET;
    uint32_t *const screen = &regions[0].words[SCREEN_OFFSET / 4];
    uint32_t *const code = (void *)ACCU_SCRATCH(cache_probe_arena);
    const bool full = accu_test_argument() == DSO_FULL;
    const unsigned phases = full ? DPA_PHASES : DSO_COMPACT_PHASES;
    *p = (struct dso_packet){
        .magic = DSO_MAGIC, .version = 1, .stride = sizeof p->rows[0], .elapsed = start,
        .expected = VISITS * DSO_CELLS * phases, .full = full, .age = DPA_AGE,
        .code = (uintptr_t)code, .predecessor = (uintptr_t)code + 4 * (dpa_predecessor - dpa_image),
        .posted = (uintptr_t)code + 4 * (dpa_slots - dpa_image),
        .successor = (uintptr_t)code + 4 * (dpa_successor - dpa_image),
        .target = DPP_TARGET, .victim = DPP_VICTIM, .next = DPP_NEXT,
        .prime_pc = (uintptr_t)code + 4 * (dso_prime - dpa_image + 3),
    };

    memcpy(p->sink, dpp_sink, sizeof p->sink);
    for (unsigned i = 0; i < DPP_SINKS; ++i)
        p->turnaround[i] = p->sink[i] + 0x800;
    accu_after_cleanup(dso_capture);

    const uint32_t hash = dws_fill_scanout(screen);
    if (!drain_empty_ai() || !configure_vi_at(p->video, PhysicalAddr(screen)) || (vi[4] & 0x3fe) || vi[9]) {
        p->flags |= BAD_VIDEO;
        goto finish;
    }
    vi[10] = DSV_EMPTY;
    fence();
    p->video[10] = vi[10];
    for (unsigned visit = 0; visit < VISITS; ++visit)
        for (unsigned i = 0; i < DSO_CELLS; ++i) {
            const unsigned cell = visit ? DSO_CELLS - 1 - i : i;
            const unsigned history = cell % DSO_HISTORY;
            const unsigned sink = cell / DSO_HISTORY % DPP_SINKS;
            const unsigned predecessor = cell / (DSO_HISTORY * DPP_SINKS) % DSO_PREDECESSORS;
            const unsigned words = dso_words[cell / (DSO_HISTORY * DPP_SINKS * DSO_PREDECESSORS)];
            if (i % (DSO_HISTORY * DPP_SINKS) == 0)
                dso_install(code, words, predecessor);
            for (unsigned j = 0; j < phases; ++j) {
                const unsigned phase = (visit ? phases - 1 - j : j) * (DPA_PHASES / phases);
                struct dso_row *const r = &p->rows[p->complete++];
                *r = (struct dso_row){
                    .sample = {.visit = visit, .words = words, .lead = DPA_STORES - words, .phase = phase},
                    .predecessor = predecessor, .sink = sink, .turnover = history,
                };
                struct dpa_preparation preparation = {.predecessor = predecessor, .turnover = history};
                const bool ran = dpa_visit_prepared(&r->sample, code, p->video[0], p->video[1],
                                                    p->next, p->sink[sink], &preparation);
                memcpy(r->prime, preparation.trace, sizeof r->prime);
                const uint32_t *const cycles = r->sample.cycles;
                r->total = cycles[DPA_PREDECESSOR] + cycles[DPA_ADMISSION] + cycles[DPA_SUCCESSOR];
                if (r->prime[2] != wvs_seed(history ? 4 : 2, 0) ||
                    ((r->sample.work.ri[0] || r->sample.work.ri[1]) && r->prime[0] - r->sample.work.ri[1] > 64) ||
                    r->prime[1] - r->prime[0] > 128 || r->sample.work.stamp[2] - r->prime[1] > DPA_AGE + 96)
                    r->sample.flags |= DSO_BAD_PRIME;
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
        dso_score(p, result, phases);
}

static const struct accu_parameter_range dso_ranges[] = {{DSO_FULL, DSO_FULL, 1, "All six CPU phases"}};
static const struct accu_parameters dso_parameters = {.ranges = dso_ranges, .range_count = 1};
const struct accu_test_meta accu_meta_2479 = {.parameters = &dso_parameters};
