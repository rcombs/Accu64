enum {
    DVT_ID = 2527, DVT_MAGIC = 0x44565431, /* DVT1 */
    DVT_FORWARD = 2, DVT_REVERSE = 3,
    DVT_PASSES = 2, DVT_MODES = 5, DVT_AGES = 2, DVT_EDGES = 6,
    DVT_PACKET_OFFSET = 0xa000,
};
enum { DVT_EMPTY, DVT_PASS, DVT_EARLY, DVT_CENTER, DVT_LATE };

/* VI_V_START uses screen half-lines. Keep V_END at the DSV1 passing
   endpoint and move only the start, two half-lines per scanline. */
static const uint16_t dvt_start[DVT_MODES] DSV_DATA = {1023, 37, 196, 198, 200};
static const uint8_t dvt_compact_modes[] DSV_DATA = {DVT_EMPTY, DVT_PASS, DVT_CENTER};
static const uint16_t dvt_compact_prefixes[] DSV_DATA = {300, 352};
static const struct {
    uint16_t lines[DVT_AGES];
    uint8_t on_start, on_next;
} dvt_prefixes[] DSV_DATA = {
    {.lines = {128, 64}}, {.lines = {156, 84}}, {.lines = {164, 92}},
    {.lines = {168, 96}}, {.lines = {176, 108}}, {.lines = {232, 156}, .on_start = DVT_EARLY},
    {.lines = {244, 168}}, {.lines = {250, 176}}, {.lines = {258, 184}},
    {.lines = {300, 224}, .on_start = DVT_CENTER, .on_next = DVT_EARLY},
    {.lines = {324, 252}}, {.lines = {332, 260}}, {.lines = {340, 268}},
    {.lines = {352, 284}, .on_next = DVT_CENTER}, {.lines = {384, 312}, .on_start = DVT_LATE},
    {.lines = {408, 336}}, {.lines = {416, 344}}, {.lines = {424, 352}},
    {.lines = {440, 368}, .on_next = DVT_LATE},
    {.lines = {512, 512}}, {.lines = {1024, 1024}},
};
enum {
    DVT_PREFIXES = sizeof dvt_prefixes / sizeof *dvt_prefixes,
    DVT_ROWS = DVT_PASSES * DVT_MODES * DVT_AGES * DVT_PREFIXES,
};

struct dvt_edge { uint32_t lo, hi, line; };
struct dvt_row {
    uint32_t mode, age, slot;
    struct dsv_row run;
};
struct dvt_report {
    uint32_t magic, version, stride, profile, complete, expected, flags, elapsed;
    uint32_t target, victim, origin, code, first_pc, scan_hash;
    uint32_t initial_vi[VI_REGS];
    struct dvt_edge survey[DVT_PASSES][DVT_MODES][DVT_EDGES];
    struct dvt_row row[DVT_ROWS];
};
_Static_assert(sizeof(struct dvt_row) == 260 && offsetof(struct dvt_report, row) == 832 &&
               DVT_PACKET_OFFSET + sizeof(struct dvt_report) <= ACCU_probe_packet_BYTES &&
               ACCU_cache_triples_live_OFFSET + DSV_WORK_BYTES <= ACCU_probe_packet_OFFSET + DVT_PACKET_OFFSET,
               "DVT1 packet and the warmed DSV1 live record are disjoint");

static inline struct dvt_edge dvt_read_beam(void)
{
    struct dvt_edge sample;
    __asm__ volatile(".set push; .set noreorder\n"
                     "mfc0 %0,$9; lw %2,0(%3); mfc0 %1,$9\n"
                     ".set pop"
                     : "=&r"(sample.lo), "=&r"(sample.hi), "=&r"(sample.line)
                     : "r"(vi + 4) : "memory");
    return sample;
}

static DSV_CODE bool dvt_survey(struct dvt_edge *edges)
{
    /* Separate scanline measurements let the captured closes be compared
       with the programmed start without an extra access in the train. */
    struct dvt_edge prior = dvt_read_beam(), next;
    const uint32_t start = prior.lo;
    unsigned line = DWS_ANCHOR_LINE;
    do {
        next = dvt_read_beam();
        if (prior.line + 2 == line && next.line == line) {
            *edges++ = (struct dvt_edge){prior.lo, next.hi, line};
            line += 2;
            if (line == DWS_ANCHOR_LINE + 2 * DVT_EDGES)
                return true;
        }
        prior = next;
    } while (next.hi - start < 1100000u);
    return false;
}

static const struct dsv_row *dvt_arm(const struct dvt_report *p, unsigned pass, unsigned mode,
                                     unsigned age, unsigned slot)
{
    if (!p->profile)
        return &p->row[mode * 2 + slot].run;
    const unsigned order = pass ^ (p->profile == DVT_REVERSE);
    if (order) {
        mode = DVT_MODES - 1 - mode;
        age = DVT_AGES - 1 - age;
        slot = DVT_PREFIXES - 1 - slot;
    }
    return &p->row[((pass * DVT_MODES + mode) * DVT_AGES + age) * DVT_PREFIXES + slot].run;
}

static void dvt_score_edge(struct dvt_report *p, const struct dsv_row *empty,
                           const struct dsv_row *transition, unsigned mode, bool following)
{
    const unsigned line = dvt_start[mode] + 2 * following;
    if (empty->store.sample.end_beam != line || transition->store.sample.end_beam != line)
        p->flags |= DWS_PHASE_ERROR;
    const int32_t excess = dws_issue(&transition->store) - dws_issue(&empty->store);
    /* Use independent closes well inside each scanline. Refresh and
       ordering vary within the first charged interval. */
    if (following)
        accu_timing_in_range(excess, 14, 42);
    else
        accu_timing_in_range(excess, -12, 12);
}

static DSV_CODE void dvt_score(struct dvt_report *p)
{
    const unsigned prefixes = p->profile ? DVT_PREFIXES : 2;
    const unsigned modes = p->profile ? DVT_MODES : 3;
    for (unsigned pass = 0; pass < (p->profile ? DVT_PASSES : 1); ++pass)
        for (unsigned age = 0; age < (p->profile ? DVT_AGES : 1); ++age)
            for (unsigned slot = 0; slot < prefixes; ++slot) {
                const struct dsv_row *arms[DVT_MODES];
                for (unsigned mode = 0; mode < modes; ++mode)
                    arms[mode] = dvt_arm(p, pass, mode, age, slot);
                if (!dsv_shared(arms, modes)) {
                    p->flags |= DWS_PHASE_ERROR;
                    continue;
                }
                const unsigned lines = arms[DVT_EMPTY]->tail.prefix;
                if (lines == 128 || lines == 512 || lines == 1024) {
                    dsv_score_absolute(arms[DVT_EMPTY]);
                    dsv_score_absolute(arms[DVT_PASS]);
                }
                if (p->profile) {
                    const unsigned on_start = dvt_prefixes[slot].on_start;
                    const unsigned on_next = dvt_prefixes[slot].on_next;
                    if (on_start)
                        dvt_score_edge(p, arms[DVT_EMPTY], arms[on_start], on_start, false);
                    if (on_next)
                        dvt_score_edge(p, arms[DVT_EMPTY], arms[on_next], on_next, true);
                } else {
                    dvt_score_edge(p, arms[DVT_EMPTY], arms[2], DVT_CENTER, slot != 0);
                    const int32_t excess = dws_issue(&arms[DVT_PASS]->store) - dws_issue(&arms[DVT_EMPTY]->store);
                    accu_timing_in_range(excess, slot ? 65 : 45, slot ? 115 : 90);
                }
            }
}

static DSV_CODE void dvt_collect(struct dvt_report *p, uint32_t *code)
{
    const bool full = p->profile != 0;
    const unsigned passes = full ? DVT_PASSES : 1, modes = full ? DVT_MODES : 3;
    const unsigned ages = full ? DVT_AGES : 1, prefixes = full ? DVT_PREFIXES : 2;
    for (unsigned pass = 0; pass < passes; ++pass) {
        const unsigned order = pass ^ (p->profile == DVT_REVERSE);
        for (unsigned m = 0; m < modes; ++m) {
            const unsigned mode = full ? (order ? modes - 1 - m : m) : dvt_compact_modes[m];
            const uint32_t vertical = ((uint32_t)dvt_start[mode] << 16) | (DSV_PASS & 0x3ffu);
            if (!pass && !m && mode == DVT_EMPTY && !(vi[4] & 0x3fe) && !vi[9]) {
                vi[10] = vertical;
                fence();
            } else if (!dsv_vertical_window(vertical)) {
                p->flags |= BAD_VIDEO;
                return;
            }
            if (full && !dvt_survey(p->survey[pass][mode])) {
                p->flags |= BAD_EDGE;
                return;
            }
            for (unsigned a = 0; a < ages; ++a) {
                const unsigned age = order ? ages - 1 - a : a;
                for (unsigned n = 0; n < prefixes; ++n) {
                    const unsigned slot = order ? prefixes - 1 - n : n;
                    const unsigned lines = full ? dvt_prefixes[slot].lines[age] : dvt_compact_prefixes[slot];
                    struct dvt_row *const row = &p->row[p->complete++];
                    *row = (struct dvt_row){
                        .mode = mode, .age = age, .slot = slot,
                        .run = {.type = DSV_LONG, .store = {.visit = order, .visible = mode == DVT_PASS,
                                                           .phase = age, .dense = 1}},
                    };
                    dsv_measure(&row->run, code, p->origin, lines, dws_ages[age], vertical);
                    if (vi[6] != p->initial_vi[6] || vi[7] != p->initial_vi[7] ||
                        vi[12] != p->initial_vi[12] || vi[13] != p->initial_vi[13])
                        row->run.store.flags |= BAD_VIDEO;
                    p->flags |= row->run.store.flags;
                    if (row->run.store.flags & (BAD_DEVICE | BAD_VIDEO | BAD_EDGE))
                        return;
                }
            }
        }
    }
}

static DSV_CODE void dvt_run(struct accu_result *result, unsigned profile)
{
    if (get_tv_type() != TV_NTSC || get_memory_size() < 0x700000) {
        accu_skip(result, get_tv_type() != TV_NTSC ? ACCU_SKIP_TV_REGION : ACCU_SKIP_EXPANSION);
        return;
    }
    if (!accu_probe_claim_ai_video(result))
        return;
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    struct dvt_report *const p = UncachedAddr((uint8_t *)ACCU_SCRATCH(probe_packet) + DVT_PACKET_OFFSET);
    uint32_t *const code = (void *)ACCU_SCRATCH(cache_probe_arena);
    uint32_t *const screen = &regions[0].words[SCREEN_OFFSET / 4];
    uint32_t setup[VI_REGS];
    memset(p, 0, offsetof(struct dvt_report, row));
    p->magic = DVT_MAGIC;
    p->version = 1;
    p->stride = sizeof(struct dvt_row);
    p->profile = profile;
    p->expected = profile ? DVT_ROWS : 6;
    p->elapsed = TICKS_READ();
    p->target = LOW_REGION + DWS_TARGET_OFFSET;
    p->victim = LOW_REGION + DWS_VICTIM_OFFSET;
    p->origin = PhysicalAddr(screen);
    p->code = (uintptr_t)code;
    p->first_pc = p->code + 4 * (dsv_loop - dsv_image);
    p->scan_hash = dws_fill_scanout(screen);
    if (drain_empty_ai() && configure_vi_at(setup, p->origin)) {
        for (unsigned i = 0; i < VI_REGS; ++i)
            p->initial_vi[i] = setup[i];
        dvt_collect(p, code);
    } else {
        p->flags |= BAD_DEVICE;
    }
    if (dws_scanout_hash(screen) != p->scan_hash)
        p->flags |= BAD_DATA;
    if (p->complete != p->expected)
        p->flags |= BAD_EDGE;
    if (!p->flags)
        dvt_score(p);
    p->elapsed = TICKS_READ() - p->elapsed;
    accu_probe_capture(profile ? DSV_ID : DVT_ID, p,
                       offsetof(struct dvt_report, row) + p->complete * sizeof(struct dvt_row));
    accu_exact(result, p->flags, 0);
}

static DSV_CODE void dvt_default(struct accu_result *result)
{
    dvt_run(result, 0);
}
