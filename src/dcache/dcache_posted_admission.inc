#include "dcache_posted_admission_layout.h"

enum {
    DPA_ID = 2464, DPA_MAGIC = 0x44504131, /* DPA1 */
    DPA_PHASES = 6, DPA_VICTIMS = 2,
    DPA_SHAPES = DPA_STORES + 1 + 6, DPA_ROWS = VISITS * DPA_SHAPES * DPA_VICTIMS * DPA_PHASES,
    DPA_TRAIN_OFFSET = 0x3f0, DPA_BAD_RI = 64, DPA_BAD_PHASE = 128,
};
enum { DPA_PREDECESSOR, DPA_ADMISSION, DPA_SUCCESSOR, DPA_INTERVALS };

struct dpa_work {
    uint32_t phase, dirty, ri[6], beam[2], tags[4], stamp[10], saved_tag[2];
};
struct dpa_live {
    struct dpa_work sample;
    uint32_t sink;
    uint32_t prime, prime_trace[3];
    uint32_t post_entry, gap_entry, origin, offer[2];
};
enum { DPA_ALLOCATE, DPA_HIT, DPA_NO_PREDECESSOR };
struct dpa_preparation {
    unsigned predecessor;
    bool turnover;
    uint32_t trace[3];
    uint32_t post_entry, gap_entry, origin, offer[2];
};
struct dpa_row {
    uint32_t visit, words, lead, dirty, phase, flags, mi_before, mi_after;
    struct dpa_work work;
    uint32_t cycles[DPA_INTERVALS], victim[2], target[2], sink[DPA_STORES];
};
struct dpa_packet {
    uint32_t magic, version, stride, expected, complete, flags, full, elapsed;
    uint32_t code, predecessor, posted, successor, target, victim, sink, age;
    uint32_t video[VI_REGS];
    struct dpa_row rows[DPA_ROWS];
};

#define DPA_LIVE (*(struct dpa_live *)ACCU_SCRATCH(cop1_zero_live))
#define DPA_PACKET (*(struct dpa_packet *)ACCU_SCRATCH(probe_packet))

_Static_assert(offsetof(struct dpa_live, sink) == DPA_SINK_PTR && offsetof(struct dpa_work, stamp) == DPA_STAMP &&
               offsetof(struct dpa_live, prime) == DSO_PRIME_PTR && offsetof(struct dpa_live, prime_trace) == DSO_PRIME_TRACE &&
               offsetof(struct dpa_live, post_entry) == DPG_POST_ENTRY && offsetof(struct dpa_live, gap_entry) == DPG_GAP_ENTRY &&
               offsetof(struct dpa_live, origin) == DPG_ORIGIN && offsetof(struct dpa_live, offer) == DPG_OFFER &&
               offsetof(struct dpa_work, tags) == DPA_TAG && offsetof(struct dpa_work, ri) == DPA_RI &&
               offsetof(struct dpa_work, saved_tag) == DPA_SAVED_TAG && sizeof(struct dpa_row) == 192 &&
               offsetof(struct dpa_packet, rows) == 120 && sizeof DPA_PACKET <= ACCU_probe_packet_BYTES,
               "DPA1 register trace and packet layout");
_Static_assert(sizeof DPA_LIVE <= ACCU_cop1_zero_live_BYTES && DPA_IMAGE_BYTES <= ACCU_cache_probe_arena_BYTES &&
               (DPA_TRAIN_OFFSET + 32) <= (ACCU_cop1_zero_live_OFFSET & 0x1fff) &&
               (ACCU_cop1_zero_live_OFFSET & 0x1fff) + sizeof DPA_LIVE <= (DSV_SINK_PHYS & 0x1fff),
               "DPA1 disjoint worker, data and sink indices");

extern const uint32_t dpa_image[], dpa_predecessor[], dpa_slots[], dpa_successor[], dpa_stores[];

static void dpa_install(uint32_t *code, unsigned words, unsigned lead)
{
    uint32_t image[DPA_IMAGE_BYTES / 4];
    memcpy(image, dpa_image, sizeof image);
    memcpy(image + (dpa_slots - dpa_image) + lead, dpa_stores, 4 * words);
    accu_install_code(code, image, sizeof image);
}

static bool dpa_valid_tag(uint32_t tag, uint32_t address)
{
    /* The indexed observation reports validity and tag. The distinct
       backing marker proves whether that valid line was dirty. */
    return (tag & 0x0fffffc0u) == (((address & 0x1ffff000u) >> 4) | 0xc0);
}

static bool dpa_cycles(struct dpa_row *r, uint32_t origin)
{
    const uint32_t *const c = r->work.stamp;
    const uint32_t entry_half = c[1] - c[0] - 1;
    const uint32_t admission_half = c[4] - c[3], close_half = c[6] - c[5], successor_half = c[8] - c[7];
    if (entry_half > 1 || c[2] - c[0] != 4 || admission_half > 1 ||
        close_half > 1 || successor_half > 1 || 2 * ((c[2] - origin) % 3) + entry_half != r->phase ||
        c[9] - c[2] > 512)
        return false;
    r->cycles[DPA_PREDECESSOR] = 2 * (c[3] - c[2]) + admission_half - entry_half;
    r->cycles[DPA_ADMISSION] = 2 * (c[5] - c[4]) + close_half + admission_half - 1;
    r->cycles[DPA_SUCCESSOR] = 2 * (c[7] - c[6]) + successor_half + close_half - 1;
    return true;
}

static void dpa_check_target(struct dpa_row *r, uint32_t *target, int words, unsigned role, bool first_written)
{
    data_cache_hit_writeback_invalidate(target, words * sizeof *target);
    const volatile uint32_t *const t = UncachedAddr(target);
    for (int i = -GUARDS; i < words + GUARDS; ++i) {
        const uint32_t expected = (i == 0 && first_written) || (i == 4 && words == 8) ?
                                  DWS_TARGET_VALUE : wvs_seed(role, i);
        if (t[i] != expected)
            r->flags |= BAD_DATA;
    }
}

static void dpa_check_backing(struct dpa_row *r, uint32_t *target, uint32_t *next, uint32_t *victim, uint32_t *sink,
                              bool predecessor)
{
    const volatile uint32_t *const v = UncachedAddr(victim);
    const volatile uint32_t *const u = UncachedAddr(sink);
    r->victim[0] = v[3];
    r->victim[1] = v[7];
    for (int i = -GUARDS; i < 8 + GUARDS; ++i) {
        const uint32_t expected = (i == 3 && r->dirty) || i == 7 ? DWS_VICTIM_VALUE : wvs_seed(1, i);

        if (v[i] != expected)
            r->flags |= DWS_EVICTION_ERROR;
    }
    const bool contiguous = next == target + 4;
    dpa_check_target(r, target, contiguous ? 8 : 4, 0, predecessor);
    if (!contiguous)
        dpa_check_target(r, next, 4, 3, true);
    r->target[0] = *(volatile uint32_t *)UncachedAddr(target);
    r->target[1] = *(volatile uint32_t *)UncachedAddr(next);

    for (int i = -GUARDS; i < 8 + GUARDS; ++i) {
        const bool stored = i >= 0 && i < (int)r->words;
        const uint32_t posted = u[i];
        if (posted != (stored ? DWS_TARGET_VALUE : wvs_seed(2, i)))
            r->flags |= BAD_DATA;
        if (i >= 0 && i < DPA_STORES)
            r->sink[i] = posted;
    }
}

static bool dpa_visit_prepared(struct dpa_row *r, void *code, uint32_t video_control, uint32_t video_origin,
                               uint32_t next_phys, uint32_t sink_phys, struct dpa_preparation *preparation)
{
    uint32_t *const target = &regions[0].words[(DWS_TARGET_OFFSET + DPA_TRAIN_OFFSET) / 4];
    uint32_t *const victim = &regions[0].words[(DWS_VICTIM_OFFSET + DPA_TRAIN_OFFSET) / 4];
    uint32_t *const next = (void *)(uintptr_t)(0x80000000u | next_phys);
    uint32_t *const sink = (void *)(uintptr_t)(0x80000000u | sink_phys);
    const bool contiguous = next == target + 4;
    dws_seed(target, contiguous ? 8 : 4, 0);

    if (!contiguous)
        dws_seed(next, 4, 3);
    dws_seed(victim, 8, 1);
    dws_seed(sink, 8, 2);
    uint32_t *const away = sink + 0x800 / sizeof *sink;
    if (preparation)
        dws_seed(away, 4, 4);
    struct devices before, after;
    sample_devices(&before);
    r->mi_before = before.mi;

    if (!quiet(&before) || ai[2]) {
        r->flags |= BAD_DEVICE;
        return false;
    }
    DPA_LIVE = (struct dpa_live){
        .sample = {.phase = r->phase, .dirty = r->dirty}, .sink = (uintptr_t)UncachedAddr(sink),
        .prime = preparation ? (uintptr_t)UncachedAddr(preparation->turnover ? away : sink) : 0,
        .post_entry = preparation ? preparation->post_entry : 0,
        .gap_entry = preparation ? preparation->gap_entry : 0,
        .origin = preparation ? preparation->origin : 0,
    };
    ((void (*)(uint32_t *, uint32_t *, struct dpa_live *, uint32_t *))code)(target, victim, &DPA_LIVE, next);
    r->work = DPA_LIVE.sample;

    if (preparation) {
        memcpy(preparation->trace, DPA_LIVE.prime_trace, sizeof preparation->trace);
        memcpy(preparation->offer, DPA_LIVE.offer, sizeof preparation->offer);
    }
    sample_devices(&after);
    r->mi_after = after.mi;
    if (!quiet(&after) || ai[2] || before.start != after.start || before.end != after.end ||
        before.current != after.current || r->mi_before != r->mi_after)
        r->flags |= BAD_DEVICE;
    if (vi[0] != video_control || vi[1] != video_origin || vi[2] != 320 || vi[9] || vi[10] != DSV_EMPTY)
        r->flags |= BAD_VIDEO;

    const struct dpa_work *const w = &r->work;
    const uint32_t age = w->stamp[2] - w->ri[1];
    if ((!w->ri[0] && !w->ri[1]) || w->ri[1] - w->ri[0] > 128 ||
        (w->ri[2] & 0x30000) != 0x30000 || w->ri[2] != w->ri[5] ||
        age < DPA_AGE || age > DPA_AGE + 96)
        r->flags |= DPA_BAD_RI;
    if (!dpa_cycles(r, preparation ? preparation->origin : 0))
        r->flags |= DPA_BAD_PHASE;
    const unsigned predecessor = preparation ? preparation->predecessor : DPA_ALLOCATE;

    if (!dpa_valid_tag(w->tags[0], PhysicalAddr(predecessor == DPA_ALLOCATE ? victim : target)) ||
        !dpa_valid_tag(w->tags[1], PhysicalAddr(victim + 4)) ||
        !dpa_valid_tag(w->tags[2], PhysicalAddr(target)) || !dpa_valid_tag(w->tags[3], next_phys))
        r->flags |= DWS_TAG_ERROR;
    dpa_check_backing(r, target, next, victim, sink, predecessor != DPA_NO_PREDECESSOR);
    if (preparation) {
        const volatile uint32_t *const marker = UncachedAddr(away);
        for (int i = -GUARDS; i < 4 + GUARDS; ++i)
            if (marker[i] != wvs_seed(4, i))
                r->flags |= BAD_DATA;
    }
    return !(r->flags & (BAD_DEVICE | BAD_VIDEO));
}

static bool dpa_visit(struct dpa_row *r, void *code, uint32_t video_control, uint32_t video_origin,
                      uint32_t next_phys, uint32_t sink_phys)
{
    return dpa_visit_prepared(r, code, video_control, video_origin, next_phys, sink_phys, NULL);
}

static void dpa_capture(struct accu_result *result)
{
    (void)result;
    struct dpa_packet *const p = &DPA_PACKET;
    p->elapsed = TICKS_READ() - p->elapsed;
    accu_probe_capture(DPA_ID, p, offsetof(struct dpa_packet, rows) + p->complete * sizeof(struct dpa_row));
}

static unsigned dpa_shape(const struct dpa_row *r)
{
    return r->lead ? DPA_STORES + 1 + 2 * (r->words - 3) + r->lead - 1 : r->words;
}

static bool dpa_shared(const struct dpa_row *const group[], unsigned count)
{
    uint32_t youngest = 0, oldest = UINT32_MAX;
    for (unsigned i = 0; i < count; ++i) {
        if (!group[i] || group[i]->phase != group[0]->phase || group[i]->work.ri[2] != group[0]->work.ri[2])
            return false;
        const struct dpa_work *const w = &group[i]->work;
        const uint32_t lo = w->stamp[2] - w->ri[1], hi = w->stamp[2] - w->ri[0];
        if (lo > youngest)
            youngest = lo;

        if (hi < oldest)
            oldest = hi;
    }
    return youngest <= oldest;
}

/* A dirty victim adds outgoing traffic before the posted word. Comparing matched
 * launches exposes how much of that traffic blocks the CPU. */
static int32_t dpa_contrast(const struct dpa_row *a, const struct dpa_row *b, unsigned window)
{
    return (int32_t)a->cycles[window] - (int32_t)b->cycles[window];
}

static void dpa_score(struct dpa_packet *p, struct accu_result *result)
{
    /* Each pair contains the measured admission and successor bands.
       Eight clocks is the fixed seven-slot scaffold and closing Count
       read when no external request stalls it (VR4300 UM §§4.6, 6.3.3). */
    struct windows { uint8_t issue_lo, issue_hi, next_lo, next_hi; };
    static const struct windows absolute[DPA_SHAPES][DPA_VICTIMS] = {
        {{8, 8, 39, 40},   {8, 8, 60, 61}},
        {{8, 8, 42, 43},   {8, 8, 77, 77}},
        {{8, 8, 59, 59},   {8, 8, 93, 94}},
        {{8, 8, 75, 76},   {8, 9, 109, 110}},
        {{8, 8, 92, 92},   {10, 11, 124, 124}},
        {{9, 10, 107, 107},{33, 34, 117, 118}},
        {{25, 25, 108, 108},{49, 49, 118, 119}},
        {{40, 41, 109, 109},{64, 65, 119, 120}},
        {{8, 8, 77, 77},   {8, 8, 110, 110}},
        {{8, 8, 77, 78},   {8, 8, 110, 110}},
        {{8, 8, 93, 94},   {9, 10, 125, 125}},
        {{8, 8, 94, 95},   {8, 9, 126, 126}},
        {{10, 10, 108, 108},{32, 33, 118, 119}},
        {{9, 10, 109, 109}, {31, 32, 119, 120}},
    };

    struct contrast { int8_t issue_lo, issue_hi, next_lo, next_hi; };
    /* Dirty minus clean after subtracting each victim's matched zero
       control, so differences in draining an empty window cancel. */
    static const struct contrast interaction[DPA_SHAPES] = {
        {0, 0, 0, 0}, {0, 0, 13, 14}, {0, 0, 13, 14}, {0, 1, 12, 14},
        {2, 3, 11, 11}, {24, 24, -11, -10}, {24, 24, -11, -10}, {24, 24, -11, -10},
        {0, 0, 12, 12}, {0, 0, 11, 12}, {1, 2, 10, 11}, {0, 1, 10, 11},
        {22, 23, -11, -10}, {21, 23, -11, -10},
    };
    const struct dpa_row *arms[VISITS][DPA_PHASES][DPA_SHAPES][DPA_VICTIMS] = {0};
    for (unsigned i = 0; i < p->complete; ++i) {
        const struct dpa_row *const r = &p->rows[i];

        const unsigned shape = dpa_shape(r);
        const struct windows a = absolute[shape][r->dirty];
        arms[r->visit][r->phase][shape][r->dirty] = r;
        accu_timing_check(result, r->cycles[DPA_PREDECESSOR], 46, 47);
        accu_timing_check(result, r->cycles[DPA_ADMISSION], a.issue_lo, a.issue_hi);
        accu_timing_check(result, r->cycles[DPA_SUCCESSOR], a.next_lo, a.next_hi);
    }
    for (unsigned v = 0; v < VISITS; ++v)
        for (unsigned phase = 0; phase < DPA_PHASES; ++phase)
            for (unsigned i = 1; i < DPA_SHAPES; ++i) {
                const struct dpa_row *const quartet[] = {arms[v][phase][0][0], arms[v][phase][0][1],
                                                        arms[v][phase][i][0], arms[v][phase][i][1]};
                if (!dpa_shared(quartet, 4)) {
                    p->flags |= DPA_BAD_PHASE;
                    continue;
                }
                const struct contrast a = interaction[i];
                accu_timing_check(result, dpa_contrast(quartet[3], quartet[1], DPA_ADMISSION) -
                                          dpa_contrast(quartet[2], quartet[0], DPA_ADMISSION), a.issue_lo, a.issue_hi);
                accu_timing_check(result, dpa_contrast(quartet[3], quartet[1], DPA_SUCCESSOR) -
                                          dpa_contrast(quartet[2], quartet[0], DPA_SUCCESSOR), a.next_lo, a.next_hi);
            }

    if (p->flags)
        accu_exact(result, p->flags, 0);
}

static void dpa_default(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC || get_memory_size() < 0x700000) {
        accu_skip(result, get_tv_type() != TV_NTSC ? ACCU_SKIP_TV_REGION : ACCU_SKIP_EXPANSION);
        return;
    }
    const uint32_t start = TICKS_READ();
    if (!accu_probe_claim_ai_video(result))
        return;

    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    struct dpa_packet *const p = &DPA_PACKET;
    uint32_t *const screen = &regions[0].words[SCREEN_OFFSET / 4];
    uint32_t *const code = (void *)ACCU_SCRATCH(cache_probe_arena);
    *p = (struct dpa_packet){
        .magic = DPA_MAGIC, .version = 1, .stride = sizeof(struct dpa_row), .elapsed = start,
        .expected = DPA_ROWS, .full = 1, .age = DPA_AGE,
        .code = (uintptr_t)code, .predecessor = (uintptr_t)code + 4 * (dpa_predecessor - dpa_image),
        .posted = (uintptr_t)code + 4 * (dpa_slots - dpa_image),
        .successor = (uintptr_t)code + 4 * (dpa_successor - dpa_image),
        .target = LOW_REGION + DWS_TARGET_OFFSET + DPA_TRAIN_OFFSET,
        .victim = LOW_REGION + DWS_VICTIM_OFFSET + DPA_TRAIN_OFFSET, .sink = DSV_SINK_PHYS,
    };
    accu_after_cleanup(dpa_capture);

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
        for (unsigned i = 0; i < DPA_SHAPES * DPA_VICTIMS; ++i) {
            const unsigned cell = visit ? DPA_SHAPES * DPA_VICTIMS - i - 1 : i;
            const unsigned shape = cell / DPA_VICTIMS, dirty = cell % DPA_VICTIMS;
            const unsigned extra = shape > DPA_STORES ? shape - DPA_STORES - 1 : 0;
            const unsigned words = shape <= DPA_STORES ? shape : 3 + extra / 2;
            const unsigned lead = shape <= DPA_STORES ? 0 : 1 + extra % 2;
            dpa_install(code, words, lead);
            for (unsigned j = 0; j < DPA_PHASES; ++j) {
                const unsigned phase = visit ? DPA_PHASES - 1 - j : j;
                struct dpa_row *const r = &p->rows[p->complete++];
                *r = (struct dpa_row){.visit = visit, .words = words, .lead = lead, .dirty = dirty, .phase = phase};
                const bool ran = dpa_visit(r, code, p->video[0], p->video[1], p->target + 16, p->sink);
                p->flags |= r->flags;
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
        dpa_score(p, result);
}
