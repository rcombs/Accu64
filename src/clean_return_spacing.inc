#include "clean_return_spacing_layout.h"

enum {
    CRS_ID = 2424, CRS_MAGIC = 0x43525331, /* CRS1 */
    CRS_LINE_BASE = 60, CRS_LINE_STEP = 4, CRS_VISITS = 2,
    CRS_REFERENCE = 2, /* Quiet +120 Count, near conflicting line. */
};
enum { CRS_NEAR, CRS_DISJOINT, CRS_REMOTE };
struct crs_shape {
    uint16_t gap;
    uint8_t placement;
    bool dense, traffic;
};
static const struct crs_shape crs_shapes[] = {
    {80, CRS_NEAR, false, false},
    {104, CRS_NEAR, false, false},
    {120, CRS_NEAR, false, false},
    {136, CRS_NEAR, false, false},
    {232, CRS_NEAR, false, false},
    {80, CRS_NEAR, true, false},
    {120, CRS_NEAR, false, true},
    {232, CRS_NEAR, false, true},
    {80, CRS_DISJOINT, false, false},
    {120, CRS_DISJOINT, false, false},
    {232, CRS_DISJOINT, false, false},
    {80, CRS_REMOTE, false, false},
    {120, CRS_REMOTE, false, false},
    {232, CRS_REMOTE, false, false},
};
static const uint32_t crs_middles[] = {CRS_B, CRS_B + 16, CRS_OTHER};
enum {
    CRS_SHAPES = sizeof crs_shapes / sizeof *crs_shapes,
    CRS_GROUP = 4, CRS_CELLS = CRS_SHAPES * CRS_GROUP,
    CRS_ROWS = 2 * CRS_VISITS * CRS_CELLS,
    ACCU_crs_code_OFFSET = ACCU_load_store_code_OFFSET, ACCU_crs_code_BYTES = CRS_CODE_BYTES,
};
struct crs_sample {
    uint32_t edge[2], beam[3], prefix[4], gap[2], stamp[6], value[4];
    uint32_t d_pre[3], d_post[3], i_pre, i_post;
};
struct crs_live {
    uint32_t line, first_age, second_age, target;
    struct crs_sample sample;
    uint32_t saved_tag[2];
    uint64_t saved_regs[9];
};
struct crs_row {
    uint32_t mode, visit, form, warm, phase, line, middle, target, flags, clocks, ri[2];
    struct crs_sample s;
};
struct crs_packet {
    uint32_t magic, version, stride, count, complete, flags, elapsed;
    uint32_t code, first, second, gap, final, a, shadow, gap_address, origin, before, after;
    uint32_t video[2][14];
    struct crs_row rows[CRS_ROWS];
};

#define CRS_WORK (*(struct crs_live *)ACCU_SCRATCH(load_store_live))
#define CRS_REPORT (*(struct crs_packet *)ACCU_SCRATCH(probe_packet))
ACCU_SCRATCH_BEFORE(crs_code, load_store_live);
_Static_assert((CRS_A & D_INDEX) == (LRS_DEMAND & D_INDEX) &&
               (CRS_A & D_INDEX) + 48 < (LRS_LIVE & D_INDEX) &&
               (CRS_B & D_INDEX) == (CRS_OTHER & D_INDEX) &&
               CRS_A + 48 < CRS_B && CRS_B + 32 < CRS_SEED &&
               CRS_SEED + 32 < CRS_FB && CRS_FB + ACCU_timed_scanout_BYTES <= CRS_OTHER &&
               CRS_LINE_BASE + CRS_CELLS * CRS_LINE_STEP < 0x1ff &&
               offsetof(struct crs_live, sample.stamp) == CRS_STAMPS &&
               offsetof(struct crs_live, sample.d_post) == CRS_DPOST &&
               offsetof(struct crs_live, saved_regs) == CRS_SAVE_REGS &&
               sizeof CRS_WORK == CRS_LIVE_BYTES && sizeof CRS_WORK <= ACCU_load_store_live_BYTES &&
               sizeof(struct crs_row) == 164 && offsetof(struct crs_packet, rows) == 184 &&
               sizeof CRS_REPORT + 64 <= ACCU_probe_packet_BYTES,
               "CRS1 worker, matching cache indices and disjoint video and packet");

extern const uint32_t crs_image[], crs_gap_load[];
static const uint32_t crs_lines[] = {
    CRS_A, CRS_B, CRS_B + 16, CRS_OTHER, CRS_WARM, CRS_SEED, CRS_SEED + 16, CRS_GAP,
};

static uint32_t crs_value(unsigned address, unsigned word)
{
    const uint32_t tag = address == CRS_WARM ? CRS_A : address;
    return 0x5b03b7e1u ^ (tag * 0x378431u) ^ (word * 0x100a021u);
}

static void crs_prepare(void)
{
    for (unsigned i = 0; i < sizeof crs_lines / sizeof *crs_lines; ++i) {
        const uintptr_t address = crs_lines[i];
        data_cache_hit_writeback_invalidate((void *)address, 16);
        volatile uint32_t *const ram = UncachedAddr((void *)address);
        for (unsigned word = 0; word < 4; ++word)
            ram[word] = crs_value(address, word);
    }
    data_cache_hit_writeback_invalidate((void *)CRS_FB, ACCU_timed_scanout_BYTES);
    volatile uint32_t *const scan = UncachedAddr((void *)CRS_FB);
    for (unsigned i = 0; i < RHT_SCAN_WORDS; ++i)
        scan[i] = RHT_COLOR;
    __asm__ volatile("sync" ::: "memory");
}

static bool crs_backing(void)
{
    for (unsigned i = 0; i < sizeof crs_lines / sizeof *crs_lines; ++i) {
        const uintptr_t address = crs_lines[i];
        volatile const uint32_t *const ram = UncachedAddr((void *)address);
        for (unsigned word = 0; word < 4; ++word)
            if (ram[word] != crs_value(address, word))
                return false;
    }
    volatile const uint32_t *const scan = UncachedAddr((void *)CRS_FB);
    return scan[0] == RHT_COLOR && scan[RHT_SCAN_WORDS - 1] == RHT_COLOR;
}

static unsigned crs_inspect(struct crs_row *r, const struct crs_shape *shape)
{
    const struct crs_sample *const s = &r->s;
    const bool disjoint = shape->placement == CRS_DISJOINT;
    const unsigned final_tag = r->warm && !disjoint ? r->middle : CRS_A;
    unsigned flags = 0;
    if (!tag_is(s->d_pre[0], CRS_SEED, 0xc0) || !tag_is(s->d_pre[1], CRS_SEED + 16, 0xc0) ||
        !tag_is(s->d_pre[2], CRS_WARM, 0xc0) || !tag_is(s->d_post[0], final_tag, 0xc0) ||
        !tag_is(s->d_post[1], disjoint ? r->middle : CRS_SEED + 16, 0xc0) ||
        !tag_is(s->d_post[2], CRS_WARM, 0xc0) || s->i_pre || s->i_post)
        flags |= BAD_TAG;
    if (s->value[0] != crs_value(CRS_A, 0) || s->value[1] != crs_value(r->middle, 0) ||
        s->value[2] != (shape->traffic ? crs_value(CRS_GAP, 0) : CRS_GAP_SHAM) ||
        s->value[3] != crs_value(CRS_A, 0))
        flags |= BAD_DATA;
    if (!accu_count_phase_cycles(s->stamp, &r->clocks) ||
        (2 * (s->stamp[2] % 3) + s->stamp[1] - s->stamp[0] - 1) % 6 != r->phase ||
        s->prefix[1] - s->prefix[0] > 100 || s->prefix[3] - s->prefix[2] > 100 ||
        s->gap[1] - s->gap[0] > 100 || (int32_t)(s->prefix[2] - s->prefix[1]) < 0 ||
        (int32_t)(s->gap[0] - s->prefix[3]) < 0 || (int32_t)(s->stamp[2] - s->gap[1]) <= 0)
        flags |= BAD_CLOCK;
    if ((s->beam[0] & 0x3fe) != r->line - 2 || (s->beam[1] & 0x3fe) != r->line ||
        (s->beam[2] & 0x3fe) != r->line || s->edge[1] - s->edge[0] > 150 ||
        s->prefix[0] - (s->edge[1] + CRS_WORK.first_age) > 24 ||
        s->prefix[2] - (s->edge[1] + CRS_WORK.second_age) > 24 ||
        s->stamp[2] - (s->edge[1] + CRS_FINAL_GATE) > 70 ||
        (shape->traffic && s->gap[0] - (s->edge[1] + CRS_GAP_GATE) > 24))
        flags |= BAD_EDGE;
    if (!(r->ri[0] & 0x20000u) || ((r->ri[0] ^ r->ri[1]) & ~0x10000u))
        flags |= BAD_DEVICE;
    return flags;
}

static unsigned crs_measure(struct crs_row *r)
{
    const struct crs_shape *const shape = &crs_shapes[r->form];
    CRS_WORK.line = r->line;
    CRS_WORK.target = r->target = r->warm ? CRS_WARM : CRS_A;
    CRS_WORK.second_age = CRS_FINAL_GATE + 32 - shape->gap;
    CRS_WORK.first_age = shape->dense ? CRS_WORK.second_age - 46 : 640;
    r->middle = crs_middles[shape->placement];

    void *const patch = (void *)(LRS_CODE + CRS_GAP_PC);
    const uint32_t instruction = shape->traffic ? *crs_gap_load : 0;
    accu_install_code(patch, &instruction, sizeof instruction);
    r->ri[0] = *rht_ri;
    unsigned (*const worker)(uintptr_t, struct crs_live *, uintptr_t, unsigned) = (void *)LRS_CODE;
    const bool complete = worker(CRS_A, &CRS_WORK, r->middle, r->phase);
    r->ri[1] = *rht_ri;
    r->s = CRS_WORK.sample;
    return complete ? crs_inspect(r, shape) : BAD_EDGE;
}

static const struct crs_row *crs_at(unsigned mode, unsigned visit, unsigned cell)
{
    return &CRS_REPORT.rows[(mode * CRS_VISITS + visit) * CRS_CELLS +
                            (visit ? CRS_CELLS - cell - 1 : cell)];
}

static bool crs_apertures_overlap(const struct crs_row *const group[4])
{
    uint32_t lo = 0, hi = UINT32_MAX;
    for (unsigned i = 0; i < 4; ++i) {
        const struct crs_sample *const s = &group[i]->s;
        const uint32_t earliest = s->stamp[2] - s->edge[1], latest = s->stamp[2] - s->edge[0];
        if (lo < earliest)
            lo = earliest;
        if (hi > latest)
            hi = latest;
    }
    return lo <= hi;
}

static void crs_score(struct accu_result *result)
{
    struct accu_result visible[2][CRS_VISITS * 2 * CRS_SHAPES];
    unsigned visible_count[2] = {0};
    for (unsigned mode = 0; mode < 2; ++mode)
        for (unsigned form = 0; form < CRS_SHAPES; ++form) {
            const unsigned placement = crs_shapes[form].placement;
            struct accu_result samples[CRS_VISITS * 2];
            unsigned count = 0;
            for (unsigned visit = 0; visit < CRS_VISITS; ++visit) {
                bool matched = false;
                for (unsigned phase = 0; phase < 2; ++phase) {
                    const struct crs_row *const target = crs_at(mode, visit, CRS_GROUP * form + phase);
                    const struct crs_row *const warm = crs_at(mode, visit, CRS_GROUP * form + 2 + phase);
                    const struct crs_row *const group[] = {
                        target, warm, crs_at(mode, visit, CRS_GROUP * CRS_REFERENCE + phase),
                        crs_at(mode, visit, CRS_GROUP * CRS_REFERENCE + 2 + phase),
                    };
                    accu_timing_check(result, warm->clocks, 3, 3);
                    if (!crs_apertures_overlap(group))
                        continue;
                    matched = true;
                    /* Full-suite console runs see both nominal clock
                       costs at the same CPU phase. The beam bracket and
                       Count phase match the visits for subtraction. */
                    const int32_t minimum = placement == CRS_DISJOINT ? 0 :
                                            !mode && placement == CRS_REMOTE ? 33 : 40;
                    const int32_t maximum = minimum + (placement != CRS_DISJOINT);
                    const int32_t extra = (int32_t)target->clocks - (int32_t)warm->clocks;
                    if (mode && placement != CRS_DISJOINT) {
                        const unsigned region = placement == CRS_REMOTE;
                        accu_timing_check(result, extra, minimum, INT32_MAX);
                        accu_timing(&samples[count++], extra, minimum, maximum);
                        visible[region][visible_count[region]++] = samples[count - 1];
                    } else {
                        accu_timing_check(result, extra, minimum, maximum);
                    }
                }
                if (!matched) {
                    accu_exact(result, BAD_EDGE, 0);
                    return;
                }
            }
            /* Keep a matched nominal witness for each treatment. The
               visible scout can select extended service twice in one
               treatment even when nominal service dominates the region. */
            if (count)
                accu_timing_require(samples, count, 1);
        }
    for (unsigned region = 0; region < 2; ++region)
        accu_timing_require(visible[region], visible_count[region], visible_count[region] / 2 + 1);
}

static void crs_finish(struct accu_result *result)
{
    CRS_REPORT.elapsed = TICKS_READ() - CRS_REPORT.elapsed;
    if (result->kind != ACCU_FAULT) {
        accu_exact(result, CRS_REPORT.flags, 0);
        if (!CRS_REPORT.flags && CRS_REPORT.complete == CRS_ROWS)
            crs_score(result);
    }
    accu_probe_capture(CRS_ID, &CRS_REPORT, offsetof(struct crs_packet, rows) +
                       CRS_REPORT.complete * sizeof(struct crs_row));
}

static void crs_test(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    if (!accu_expansion_workspace(CRS_GAP & 0x1fffffffu, CRS_OTHER + 16 - CRS_GAP)) {
        accu_skip(result, ACCU_SKIP_EXPANSION);
        return;
    }
    struct crs_packet *const p = &CRS_REPORT;
    memset(p, 0, offsetof(struct crs_packet, rows));
    p->magic = CRS_MAGIC;
    p->version = 1;
    p->stride = sizeof(struct crs_row);
    p->count = CRS_ROWS;
    p->elapsed = TICKS_READ();
    p->code = LRS_CODE;
    p->first = LRS_CODE + CRS_FIRST_PC;
    p->second = LRS_CODE + CRS_SECOND_PC;
    p->gap = LRS_CODE + CRS_GAP_PC;
    p->final = LRS_CODE + CRS_FINAL_PC;
    p->a = CRS_A;
    p->shadow = CRS_WARM;
    p->gap_address = CRS_GAP;
    p->origin = CRS_FB;
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    accu_probe_save_video();
    accu_on_cleanup(accu_probe_restore_video);
    accu_after_cleanup(crs_finish);
    p->before = accu_refresh_devices_busy();
    if (p->before) {
        p->flags |= BAD_DEVICE;
        return;
    }
    crs_prepare();
    accu_install_code((void *)LRS_CODE, crs_image, CRS_CODE_BYTES);
    for (unsigned mode = 0; mode < 2; ++mode) {
        const uint32_t *const video = p->video[mode];
        if (!rht_configure(CRS_FB) || !rht_video(mode ? RHT_VISIBLE : RHT_CLOSED, p->video[mode]) ||
            video[1] != (CRS_FB & 0x1fffffffu) || video[12] != 512 || video[13] != 1024) {
            p->flags |= BAD_SETUP;
            return;
        }
        for (unsigned visit = 0; visit < CRS_VISITS; ++visit) {
            if (visit && !rht_wait_line(0)) {
                p->flags |= BAD_EDGE;
                return;
            }
            for (unsigned i = 0; i < CRS_CELLS; ++i) {
                const unsigned cell = visit ? CRS_CELLS - i - 1 : i;
                struct crs_row *const r = &p->rows[p->complete++];
                *r = (struct crs_row){
                    .mode = mode, .visit = visit, .form = cell / CRS_GROUP, .warm = cell / 2 % 2,
                    .phase = cell % 2, .line = CRS_LINE_BASE + CRS_LINE_STEP * i,
                };
                r->flags = crs_measure(r);
                p->flags |= r->flags;
            }
        }
    }
    p->after = accu_refresh_devices_busy();
    if (p->after)
        p->flags |= BAD_DEVICE;
    if (!crs_backing())
        p->flags |= BAD_DATA;
}
