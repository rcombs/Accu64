#include "cpu/count_phase.h"
#include "report.h"
#include "vi_aa_word_layout.h"

#define VAW_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.148.vi_aa_word")))

enum {
    VAW_MAGIC = 0x56415731, /* VAW1 */
    VAW_MODES = 4, VAW_BANKS = 2, VAW_BANK = 0x10000u, VAW_MATCH = 64, VAW_TIMING = 128,
    VAW_BASELINE = 44, VAW_QUIET = 1, VAW_BOUNDARY = 0x8000,
};
/* Release ages are CPU clocks after the compare. A boundary bin can
   admit the quiet response because its aperture crosses an edge. If
   it observes a stall, grade that completion against the busy release. */
static const struct vaw_plan {
    uint16_t age, release[3];
} vaw_plans[] = {
    {368, {VAW_QUIET, VAW_QUIET, VAW_QUIET}},
    {388, {VAW_QUIET, VAW_QUIET, VAW_QUIET}},
    {390, {0}}, {392, {0}}, {394, {0}},
    {396, {0}}, {397, {0}},
    {398, {0}},
    {400, {VAW_BOUNDARY | 871, VAW_BOUNDARY | 853, 0}},
    {402, {871, 0, 855}}, {404, {0}},
    {406, {0}},
    {408, {871, 0, VAW_BOUNDARY | 855}}, {410, {0}},
    {412, {0, VAW_QUIET, VAW_QUIET}}, {414, {0}}, {416, {0}}, {418, {0}},
    {420, {VAW_QUIET, VAW_QUIET, VAW_QUIET}},
    {460, {VAW_QUIET, VAW_QUIET, VAW_QUIET}},
    {506, {0}}, {508, {0}}, {510, {0}}, {512, {0}}, {514, {0}}, {516, {0}},
    {518, {0}}, {520, {0}}, {522, {0}},
    {524, {VAW_BOUNDARY | 1119, VAW_BOUNDARY | 1099, VAW_QUIET}},
    {526, {1119, 1101, VAW_QUIET}},
    {528, {1119, 0, VAW_QUIET}},
    {530, {0}}, {532, {1119, VAW_QUIET, VAW_QUIET}}, {534, {0}}, {536, {0}}, {538, {0}},
    {580, {VAW_QUIET, VAW_QUIET, VAW_QUIET}},
    {876, {0}}, {878, {0}}, {880, {0}}, {882, {0}}, {884, {0}}, {886, {0}}, {888, {0}},
    {890, {0}}, {892, {0}},
    {894, {1859, 0, VAW_BOUNDARY | 1842}},
    {896, {1859, 0, 1842}},
    {898, {0}}, {900, {0}}, {902, {0}}, {904, {0}}, {906, {0}}, {908, {0}},
    {948, {VAW_QUIET, VAW_QUIET, VAW_QUIET}},
};
enum {
    VAW_AGES = sizeof vaw_plans / sizeof *vaw_plans,
    VAW_CELLS = VAW_MODES * VAW_AGES * VAW_BANKS, VAW_ROWS = VISITS * VAW_CELLS,
};
static const uint8_t vaw_modes[VAW_MODES] = {CLOSED_AA2, AA0, AA1, AA2};

struct vaw_trace {
    struct sample beam;
    uint32_t stamp[6], phase, origin, ri_before[3], ri_after[3];
};
struct vaw_row {
    uint32_t visit, mode, age, flags, control, h, tag_before, tag_after, clocks, repeat;
    struct vaw_trace trace;
};
struct vaw_packet {
    uint32_t magic, version, stride, expected, complete, flags, elapsed, code, load, target, victim;
    uint32_t frame, frame_expected, frame_before, frame_after, origin, video[5];
    struct vaw_row rows[VAW_ROWS];
};

#define VAW_LIVE (*(struct vaw_trace *)ACCU_SCRATCH(cache_pressure_live))
#define VAW_PACKET (*(struct vaw_packet *)ACCU_SCRATCH(probe_packet))
_Static_assert(sizeof(struct vaw_trace) == VAW_WORK_BYTES && sizeof VAW_LIVE <= PRESS_LIVE_BYTES &&
               offsetof(struct vaw_trace, stamp) == VAW_OPEN && VAW_CLOSE == VAW_OPEN + 3 * sizeof(uint32_t) &&
               offsetof(struct vaw_trace, ri_before) == VAW_RI_BEFORE &&
               offsetof(struct vaw_trace, ri_after) == VAW_RI_AFTER &&
               sizeof(struct vaw_row) == 176 && offsetof(struct vaw_packet, rows) == 84 &&
               sizeof VAW_PACKET <= ACCU_probe_packet_BYTES,
               "VAW1 fits the shared code and live scratch slots");
extern const uint32_t vaw_poll[], vaw_load[];

VAW_CODE static bool vaw_install(void)
{
    uint32_t image[PRESS_CODE_BYTES / 4];
    const size_t bytes = copy_precise(image, vaw_poll);
    if (!bytes)
        return false;
    accu_install_code(ACCU_SCRATCH(cache_pressure_code), image, bytes);
    return true;
}

VAW_CODE static unsigned vaw_trial(struct vaw_row *r, unsigned origin)
{
    uint32_t *const target = cached(NEAR), *const victim = cached(NEAR + VICTIM);
    volatile uint32_t *const memory = UncachedAddr(target), *const old = UncachedAddr(victim);
    data_cache_hit_writeback_invalidate(target, 16);
    data_cache_hit_writeback_invalidate(victim, 16);
    for (unsigned i = 0; i < 4; ++i) {
        memory[i] = SOURCE ^ i;
        old[i] = CLEAN_DATA ^ i;
    }
    memory[PRIME / 4] = FRAME_GUARD;
    fence();
    if (*(volatile uint32_t *)victim != CLEAN_DATA)
        return BAD_DATA;
    r->tag_before = cache_tag(target);

    const unsigned phase = r->visit ? 3 : 0;
    VAW_LIVE = (struct vaw_trace){.phase = phase, .origin = origin};
    struct devices before, after;
    snapshot(&before);
    r->control = vi[0];
    r->h = vi[9];
    if (!quiet(&before) || r->control != aa_control(vaw_modes[r->mode]) ||
        r->h != aa_horizontal(vaw_modes[r->mode]) || vi[1] != FRAME)
        return BAD_SETUP;
    int (*const measure)(struct vaw_trace *, uint32_t *, unsigned, unsigned) =
        (void *)ACCU_SCRATCH(cache_pressure_code);
    if (measure(&VAW_LIVE, target, r->age, true))
        return BAD_BEAM;
    snapshot(&after);
    r->trace = VAW_LIVE;
    const struct vaw_trace *const t = &r->trace;
    const struct sample *const s = &t->beam;
    unsigned flags = 0;
    if (!quiet(&after) || before.dp_current != after.dp_current ||
        !(t->ri_before[1] & 0x20000) || t->ri_before[1] != t->ri_after[1] ||
        t->stamp[2] - t->ri_before[2] < 48 || t->stamp[2] - t->ri_before[0] > 120)
        flags |= BAD_DEVICE;

    const uint32_t edge_width = s->edge_hi - s->edge_lo;
    if (edge_width != 3 ||
        t->stamp[2] - s->edge_lo < r->age ||
        t->stamp[2] - s->edge_lo > r->age + 2 ||
        (s->return_vi & 0x3ff) != VAA_BEAM ||
        s->prime_word != FRAME_GUARD || s->prime_hi - s->prime_lo > 128 ||
        s->edge_lo - s->prime_hi < 2700 || s->edge_lo - s->prime_hi > 3100)
        flags |= BAD_BEAM;

    const uint32_t half = t->stamp[1] - t->stamp[0] - 1;
    if (!accu_count_phase_cycles(t->stamp, &r->clocks)) {
        /* Close follows the direct load and its dependent ALU issue. */
        flags |= BAD_BEAM;
    } else if (2 * ((t->stamp[2] - origin) % 3) + half != phase ||
               r->clocks > 256) {
        flags |= BAD_BEAM;
    }
    r->tag_after = cache_tag(target);
    if ((r->tag_before & 0xffffffc0u) != expected_tag(NEAR + VICTIM, 0xc0) ||
        r->tag_before != r->tag_after)
        flags |= BAD_TAG;
    if (s->value[0] != SOURCE)
        flags |= BAD_DATA;
    for (unsigned i = 0; i < 4; ++i)
        if (memory[i] != (SOURCE ^ i) || old[i] != (CLEAN_DATA ^ i))
            flags |= BAD_DATA;
    return flags;
}

VAW_CODE static void vaw_capture(struct accu_result *result)
{
    struct vaw_packet *const p = UncachedAddr(&VAW_PACKET);
    (void)result;
    p->elapsed = TICKS_READ() - p->elapsed;
    accu_probe_capture(ID, p, offsetof(struct vaw_packet, rows) + p->complete * sizeof p->rows[0]);
}

struct vaw_aperture { int lo, hi; };

static struct vaw_aperture vaw_opening(const struct vaw_row *r)
{
    const struct vaw_trace *const t = &r->trace;
    const int half = t->stamp[1] - t->stamp[0] - 1;
    const int lo = 2 * (int)(t->stamp[2] - t->beam.edge_hi) + half - 1;
    const int hi = 2 * (int)(t->stamp[2] - t->beam.edge_lo) + half;
    return (struct vaw_aperture){lo, hi};
}

static const struct vaw_row *vaw_read(const struct vaw_packet *p, unsigned visit, unsigned age,
                                     unsigned mode, bool bank)
{
    const unsigned cell = (mode * VAW_AGES + age) * VAW_BANKS;
    const unsigned i = visit ? VAW_ROWS - cell - VAW_BANKS : cell;
    const struct vaw_row *const r = &p->rows[i];
    const bool first = (r->trace.ri_before[1] & VAW_BANK) != 0;
    const bool second = (r[1].trace.ri_before[1] & VAW_BANK) != 0;
    if (first == second)
        return NULL;
    return first == bank ? r : r + 1;
}

VAW_CODE static void vaw_score(struct accu_result *result, struct vaw_packet *p)
{
    for (unsigned v = 0; v < VISITS; ++v)
        for (unsigned age = 0; age < VAW_AGES; ++age)
            for (unsigned bank = 0; bank < VAW_BANKS; ++bank) {
                const struct vaw_row *const base = vaw_read(p, v, age, 0, bank);
                if (!base)
                    goto mismatch;
                struct vaw_aperture overlap = vaw_opening(base);
                accu_timing_check(result, base->clocks, VAW_BASELINE, VAW_BASELINE);
                for (unsigned mode = 1; mode < VAW_MODES; ++mode) {
                    const struct vaw_row *const r = vaw_read(p, v, age, mode, bank);
                    if (!r || r->trace.phase != base->trace.phase ||
                        r->trace.ri_before[1] != base->trace.ri_before[1])
                        goto mismatch;
                    const struct vaw_aperture opening = vaw_opening(r);
                    if (opening.lo > overlap.lo)
                        overlap.lo = opening.lo;
                    if (opening.hi < overlap.hi)
                        overlap.hi = opening.hi;
                    const unsigned rule = vaw_plans[age].release[mode - 1];
                    const int release = rule & ~VAW_BOUNDARY;
                    if (release == VAW_QUIET) {
                        accu_timing_check(result, r->clocks, VAW_BASELINE, VAW_BASELINE);
                    } else if (release && (!(rule & VAW_BOUNDARY) || r->clocks != base->clocks)) {
                        accu_timing_check(result, r->clocks > base->clocks, 1, 1);
                        /* Date completion in the measured beam bracket.
                           The delay falls when the offer moves later
                           within the same busy window. */
                        const int lo = opening.lo + (int)r->clocks;
                        const int hi = opening.hi + (int)r->clocks;
                        const int outside = lo > release ? lo - release : hi < release ? hi - release : 0;
                        accu_timing_check(result, outside, -4, 4);
                    }
                }
                if (overlap.lo > overlap.hi)
                    goto mismatch;
            }
    if (accu_outside(result))
        p->flags |= VAW_TIMING;
    return;
mismatch:
    p->flags |= VAW_MATCH;
    accu_exact(result, p->flags, 0);
}

/* Hold the load address and RGBA16 plane fixed while moving one offer
   across the VI line and changing only the AA mode for active scanout. */
VAW_CODE static void vaw_test(struct accu_result *result)
{
    saved_mask = *mi_mask;
    accu_on_cleanup(restore_compare);
    *mi_mask = CLEAR_MI_MASK;
    *mi_mask = SET_VI_MASK;
    fence();

    data_cache_hit_writeback_invalidate(&VAW_PACKET, sizeof VAW_PACKET);
    struct vaw_packet *const p = UncachedAddr(&VAW_PACKET);
    *p = (struct vaw_packet){
        .magic = VAW_MAGIC, .version = 2, .stride = sizeof p->rows[0], .expected = VAW_ROWS,
        .elapsed = TICKS_READ(), .code = PhysicalAddr(ACCU_SCRATCH(cache_pressure_code)),
        .load = PhysicalAddr(ACCU_SCRATCH(cache_pressure_code)) + 4 * (vaw_load - accu_vi_aa_admission_image),
        .target = NEAR, .victim = NEAR + VICTIM, .frame = FRAME,
    };
    accu_after_cleanup(vaw_capture);

    if (!accu_probe_quiet_ntsc_video() || !accu_rdp_entry_phase(&p->origin) || !vaw_install()) {
        p->flags |= BAD_SETUP;
        goto finish;
    }
    data_cache_hit_writeback_invalidate(cached(FRAME) - 1, (FRAME_WORDS + 2) * 4);
    uint32_t *const frame = cached(FRAME);
    volatile uint32_t *const backing = UncachedAddr(frame);
    backing[-1] = backing[FRAME_WORDS] = FRAME_GUARD;
    p->frame_expected = frame_bvi(frame);
    data_cache_hit_writeback(frame, FRAME_WORDS * 4);
    p->frame_before = frame_hash(frame);

    if (!video_start(CLOSED_AA2, FRAME)) {
        p->flags |= BAD_SETUP;
        goto finish;
    }
    unsigned current = CLOSED_AA2;
    for (unsigned visit = 0; visit < VISITS; ++visit)
        for (unsigned n = 0; n < VAW_CELLS; ++n) {
            const unsigned cell = visit ? VAW_CELLS - 1 - n : n;
            const unsigned mode = cell / (VAW_AGES * VAW_BANKS);
            if (current != vaw_modes[mode]) {
                current = vaw_modes[mode];
                if (!video_switch(current)) {
                    p->flags |= BAD_SETUP;
                    goto finish;
                }
            }
            struct vaw_row row = {
                .visit = visit, .mode = mode, .age = vaw_plans[cell / VAW_BANKS % VAW_AGES].age, .repeat = cell % VAW_BANKS,
            };
            row.flags = vaw_trial(&row, p->origin);
            p->rows[p->complete++] = row;
            p->flags |= row.flags;
            if (row.flags & (BAD_SETUP | BAD_DEVICE))
                goto finish;
        }

    p->frame_after = frame_hash(frame);
    if (p->frame_before != p->frame_expected || p->frame_after != p->frame_expected ||
        backing[-1] != FRAME_GUARD || backing[FRAME_WORDS] != FRAME_GUARD)
        p->flags |= BAD_FRAME;
    p->video[0] = vi[2];
    p->video[1] = vi[7];
    p->video[2] = vi[10];
    p->video[3] = vi[12];
    p->video[4] = vi[13];
    if (p->video[0] != WIDTH || p->video[1] != 3093 || p->video[2] != VB ||
        p->video[3] != 512 || p->video[4] != 1024)
        p->flags |= BAD_SETUP;
finish:
    if (p->complete != p->expected)
        p->flags |= BAD_SETUP;
    accu_exact(result, p->flags, 0);
    if (!p->flags)
        vaw_score(result, p);
}

#undef VAW_CODE
