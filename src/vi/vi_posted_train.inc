#include "vi_posted_train_layout.h"

enum {
    VWT_ID = 2462, VWT_MAGIC = 0x56575431, /* VWT1 */
    VWT_FULL = 1, VWT_PHASES = 6, VWT_DEFAULT_PHASES = 2, VWT_MODES = 2,
    VWT_REGISTER = 0, VWT_HOT, VWT_CLEAN, VWT_DIRTY, VWT_STATES,
};
enum {
    VWT_ROWS = PASSES * VWT_PHASES * VWT_MODES * VWT_STATES,
    VWT_BAD_RI = 64, VWT_BAD_TAG = 128, VWT_GUARD = 0xb9c78331,
};
enum { VWT_FIRST, VWT_MIDDLE, VWT_LAST, VWT_CACHED, VWT_READ, VWT_ORDERED, VWT_WINDOWS };

struct vwt_work {
    uint32_t phase, state, ri[6], beam[2], tag[2], stamp[9], loaded, echo, saved_tag[2];
};
struct vwt_row {
    uint32_t visit, writes, state, phase, flags, before_mi, after_mi;
    struct vwt_work work;
    uint32_t control, origin, sink[4], victim[4], vertical;
};
struct vwt_packet {
    uint32_t magic, version, stride, expected, complete, flags, elapsed, full;
    uint32_t entry, body, feed, target, victim, sink, age;
    uint32_t vi[14];
    struct vwt_row rows[VWT_ROWS];
};

#define VWT_LIVE (*(struct vwt_work *)ACCU_SCRATCH(cop1_zero_live))
#define VWT_REPORT (*(struct vwt_packet *)ACCU_SCRATCH(probe_packet))

_Static_assert(sizeof(struct vwt_work) == VWT_WORK_BYTES && offsetof(struct vwt_work, ri) == VWT_RI &&
               offsetof(struct vwt_work, stamp) == VWT_STAMP && offsetof(struct vwt_work, beam) == VWT_BEAM &&
               offsetof(struct vwt_work, tag) == VWT_TAG && offsetof(struct vwt_work, loaded) == VWT_LOADED &&
               offsetof(struct vwt_work, saved_tag) == VWT_SAVED_TAG && sizeof(struct vwt_row) == 172 &&
               offsetof(struct vwt_packet, rows) == 116,
               "VWT1 runner and raw packet layout");
_Static_assert(sizeof VWT_LIVE <= ACCU_cop1_zero_live_BYTES && sizeof VWT_REPORT <= ACCU_probe_packet_BYTES &&
               VWT_CODE == ACCU_SCRATCH_BASE + ACCU_cop1_zero_code_OFFSET &&
               ((VWT_TARGET ^ VWT_VICTIM) & 0x1fff) == 0 && VWT_TARGET != VWT_VICTIM &&
               (VWT_TARGET & 0x1fff) + 16 <= (VWT_SINK & 0x1fff) &&
               (VWT_SINK & 0x1fff) + 16 <= (ACCU_cop1_zero_live_OFFSET & 0x1fff) &&
               VWT_CODE + ACCU_cop1_zero_code_BYTES < VWT_TARGET - 16 &&
               VWT_VICTIM + 32 < ACCU_SCRATCH_BASE + ACCU_probe_packet_OFFSET,
               "VWT1 disjoint worker, victim, sink and packet");

extern const uint32_t vwt_image[], vwt_body[], vwt_feed[], vwt_end[];

static const uint8_t vwt_slots[] = {0, 4, 8, 10, 12, 15, 17, 24, 32, 42, 46, 48, 50};
static const uint32_t vwt_video[] = {
    VWT_CONTROL, VWT_ORIGIN, 320, 1023, 0, 0x03e52239, NTSC_V, NTSC_H,
    0x0c150c15, 0, VWT_VERTICAL, 0x000e0204, 512, 1024,
};

static void vwt_install(bool writes, unsigned state)
{
    uint32_t image[ACCU_cop1_zero_code_BYTES / 4];
    const size_t bytes = 4 * (vwt_end - vwt_image);
    memcpy(image, vwt_image, bytes);
    if (!writes)
        for (unsigned i = 0; i < sizeof vwt_slots / sizeof *vwt_slots; ++i)
            image[vwt_body - vwt_image + vwt_slots[i]] = 0;
    if (state == VWT_REGISTER)
        image[vwt_feed - vwt_image] = 0;
    accu_install_code((void *)VWT_CODE, image, bytes);
}

static void vwt_seed(uintptr_t address, uint32_t first)
{
    data_cache_hit_writeback_invalidate((void *)(address - 16), 48);
    volatile uint32_t *const ram = UncachedAddr((void *)address);
    for (int i = -4; i < 8; ++i)
        ram[i] = i ? VWT_GUARD ^ (uint32_t)i : first;
}

static bool vwt_check_line(uintptr_t address, const uint32_t values[4])
{
    const volatile uint32_t *const ram = UncachedAddr((void *)address);
    for (int i = -4; i < 8; ++i)
        if (ram[i] != (i >= 0 && i < 4 ? values[i] : VWT_GUARD ^ (uint32_t)i))
            return false;
    return true;
}

static bool vwt_tag(uint32_t tag, uintptr_t address)
{
    /* Index Load Tag returns the same valid bits for clean and dirty
       D-cache lines (§5.4.8). Check eviction through backing data. */
    return (tag & 0x0fffffc0u) == (((address & 0x1ffff000u) >> 4) | 0xc0);
}

static unsigned vwt_inspect(const struct vwt_row *r)
{
    const struct vwt_work *const w = &r->work;
    const uint32_t half = w->stamp[1] - w->stamp[0] - 1;
    unsigned bad = 0;
    if (half > 1 || w->stamp[2] - w->stamp[0] != 4 ||
        (2 * (w->stamp[2] % 3) + half) % 6 != r->phase)
        bad |= BAD_SAMPLE;
    const uint32_t age = w->stamp[2] - w->ri[1];

    if ((!w->ri[0] && !w->ri[1]) || (w->ri[2] & 0x30000) != 0x30000 ||
        w->ri[1] - w->ri[0] > 128 || age < VWT_AGE || age > VWT_AGE + 96 ||
        w->ri[2] != w->ri[5])
        bad |= VWT_BAD_RI;
    if (!vwt_tag(w->tag[0], r->state >= VWT_CLEAN ? VWT_VICTIM : VWT_TARGET) ||
        !vwt_tag(w->tag[1], VWT_TARGET))
        bad |= VWT_BAD_TAG;
    if (((r->before_mi | r->after_mi) & MI_VI) || r->before_mi != r->after_mi)
        bad |= BAD_IRQ;

    if (w->loaded != VWT_VERTICAL || w->echo != r->control)
        bad |= BAD_SAMPLE;
    for (unsigned i = 0; i < sizeof vwt_video / sizeof *vwt_video; ++i) {
        if (i == 4)
            continue; /* CURRENT advances independently. */
        const uint32_t expected = !r->writes && i < 2 ? (i ? 0 : VWT_PREPARED) : vwt_video[i];
        if (vi[i] != expected)
            bad |= BAD_SAMPLE;
    }
    return bad;
}

static void vwt_visit(struct vwt_row *r)
{
    const uint32_t target[] = {VWT_VERTICAL, VWT_GUARD ^ 1, VWT_GUARD ^ 2, VWT_GUARD ^ 3};
    const uint32_t victim[] = {r->state == VWT_DIRTY ? VWT_DIRT : VWT_GUARD,
                               VWT_GUARD ^ 1, VWT_GUARD ^ 2, VWT_GUARD ^ 3};
    const uint32_t sink[] = {VWT_MARK0, VWT_MARK1, VWT_GUARD ^ 2, VWT_GUARD ^ 3};
    vi[0] = VWT_PREPARED;
    vi[1] = 0;
    ack_vi();
    r->before_mi = *pending;
    vwt_seed(VWT_TARGET, VWT_VERTICAL);
    vwt_seed(VWT_VICTIM, VWT_GUARD);
    vwt_seed(VWT_SINK, VWT_GUARD);
    VWT_LIVE = (struct vwt_work){.phase = r->phase, .state = r->state};
    ((void (*)(struct vwt_work *))VWT_CODE)(&VWT_LIVE);
    r->work = VWT_LIVE;
    r->after_mi = *pending;
    r->control = vi[0];
    r->origin = vi[1];
    r->vertical = vi[10];
    r->flags = vwt_inspect(r);

    data_cache_hit_writeback_invalidate((void *)VWT_SINK, 16);
    const volatile uint32_t *const sink_ram = UncachedAddr((void *)VWT_SINK);
    const volatile uint32_t *const victim_ram = UncachedAddr((void *)VWT_VICTIM);
    for (unsigned i = 0; i < 4; ++i) {
        r->sink[i] = sink_ram[i];
        r->victim[i] = victim_ram[i];
    }
    if (!vwt_check_line(VWT_TARGET, target) || !vwt_check_line(VWT_VICTIM, victim) ||
        !vwt_check_line(VWT_SINK, sink))
        r->flags |= BAD_SAMPLE;
}

static int32_t vwt_interval(const struct vwt_row *r, unsigned window)
{
    const uint32_t *const count = r->work.stamp;
    return (int32_t)(count[3 + window] - count[2 + window]);
}

static bool vwt_match(const struct vwt_row *const arms[], unsigned count)
{
    uint32_t lo = 0, hi = UINT32_MAX;
    for (unsigned i = 0; i < count; ++i) {
        const struct vwt_work *const w = &arms[i]->work;
        if (w->phase != arms[0]->work.phase || w->ri[2] != arms[0]->work.ri[2])
            return false;
        const uint32_t a = w->stamp[2] - w->ri[1], b = w->stamp[2] - w->ri[0];
        if (a > lo)
            lo = a;

        if (b < hi)
            hi = b;
    }
    return lo <= hi;
}

/* Earlier writes can still be draining when a later write issues. Compare the
 * same position in the train across the paired launches. */
static void vwt_score_pair(struct accu_result *result, const struct vwt_row *const arms[], unsigned state)
{
    /* Signed VI-minus-NOP bands from the RI-matched console visits.
       The NOPs keep the LW at the original feed PC. */
    static const int8_t low[VWT_STATES][3] = {
        {6, 13, 18}, {6, 13, 18}, {24, 0, 13}, {24, 8, 18},
    };
    static const int8_t high[VWT_STATES][3] = {
        {7, 14, 19}, {7, 14, 19}, {25, 0, 14}, {25, 9, 19},
    };
    static const unsigned windows[] = {VWT_MIDDLE, VWT_LAST, VWT_READ};
    for (unsigned i = 0; i < sizeof windows / sizeof *windows; ++i) {
        const unsigned k = windows[i];

        accu_timing_check(result, vwt_interval(arms[1], k) - vwt_interval(arms[0], k),
                          low[state][i], high[state][i]);
    }
}

static void vwt_score_interaction(struct accu_result *result, const struct vwt_row *const arms[], unsigned state)
{
    /* Subtract the cold-minus-hot cost with NOPs from the same cost
       with real VI stores. Keep a signed band for each observation. */
    static const int8_t low[VWT_STATES][3] = {
        {0, 0, 0}, {0, 0, 0}, {17, -14, -6}, {17, -6, -1},
    };
    static const int8_t high[VWT_STATES][3] = {
        {0, 0, 0}, {0, 0, 0}, {19, -13, -4}, {19, -4, 1},
    };
    static const unsigned windows[] = {VWT_MIDDLE, VWT_LAST, VWT_READ};
    for (unsigned i = 0; i < sizeof windows / sizeof *windows; ++i) {
        const unsigned k = windows[i];

        const int32_t change = (vwt_interval(arms[3], k) - vwt_interval(arms[1], k)) -
                               (vwt_interval(arms[2], k) - vwt_interval(arms[0], k));
        accu_timing_check(result, change, low[state][i], high[state][i]);
    }
}

static void vwt_score(struct accu_result *result, struct vwt_packet *p)
{
    /* Fixed-length register-only windows follow the one-cycle issue
       cadence. VI drain and refill bands are measured on the console. */
    static const uint8_t near[VWT_MODES][VWT_STATES][3] = {
        {{6, 13, 12}, {6, 13, 12}, {26, 13, 12}, {26, 13, 12}},
        {{12, 26, 31}, {12, 26, 31}, {51, 13, 26}, {51, 21, 31}},
    };
    static const uint8_t far[VWT_MODES][VWT_STATES][3] = {
        {{6, 13, 13}, {6, 13, 13}, {27, 13, 13}, {27, 13, 13}},
        {{13, 27, 31}, {13, 27, 31}, {52, 13, 26}, {52, 22, 31}},
    };
    static const unsigned windows[] = {VWT_MIDDLE, VWT_LAST, VWT_READ};

    const struct vwt_row *cells[PASSES][VWT_PHASES][VWT_MODES][VWT_STATES] = {0};
    for (unsigned i = 0; i < p->complete; ++i) {
        const struct vwt_row *const r = &p->rows[i];
        cells[r->visit][r->phase][r->writes][r->state] = r;
        accu_timing_check(result, vwt_interval(r, VWT_FIRST), 7, 7);
        accu_timing_check(result, vwt_interval(r, VWT_CACHED), 2, 2);
        accu_timing_check(result, vwt_interval(r, VWT_ORDERED), 1, 1);
        for (unsigned j = 0; j < sizeof windows / sizeof *windows; ++j)
            accu_timing_check(result, vwt_interval(r, windows[j]),
                              near[r->writes][r->state][j], far[r->writes][r->state][j]);
    }

    const unsigned step = p->full ? 1 : VWT_PHASES / VWT_DEFAULT_PHASES;
    for (unsigned visit = 0; visit < PASSES; ++visit)
        for (unsigned phase = 0; phase < VWT_PHASES; phase += step)
            for (unsigned state = 0; state < VWT_STATES; ++state) {
                const struct vwt_row *const pair[] = {cells[visit][phase][0][state],
                                                     cells[visit][phase][1][state]};
                if (!vwt_match(pair, 2)) {
                    p->flags |= BAD_FIT;
                    continue;
                }
                vwt_score_pair(result, pair, state);
                if (state == VWT_HOT)
                    continue;
                const struct vwt_row *const quartet[] = {cells[visit][phase][0][VWT_HOT],
                    cells[visit][phase][1][VWT_HOT], pair[0], pair[1]};
                if (vwt_match(quartet, 4))
                    vwt_score_interaction(result, quartet, state);
                else
                    p->flags |= BAD_FIT;
            }

    if (p->flags)
        accu_exact(result, p->flags, 0);
}

static void vwt_capture(struct accu_result *result)
{
    struct vwt_packet *const p = &VWT_REPORT;
    p->elapsed = TICKS_READ() - p->elapsed;
    if (result->kind != ACCU_FAULT) {
        accu_exact(result, p->complete, p->expected);
        if (p->complete == p->expected)
            accu_exact(result, p->flags, 0);
        if (!p->flags && p->complete == p->expected)
            vwt_score(result, p);
    }

    accu_probe_capture(VWT_ID, p, offsetof(struct vwt_packet, rows) + p->complete * sizeof(struct vwt_row));
}

static void vsd_run(struct accu_result *result, unsigned id);

static bool vwt_start_video(uint32_t *video)
{
    C0_WRITE_STATUS(C0_STATUS() & ~INTERRUPT_MASK);
    accu_probe_save_video();
    accu_on_cleanup(accu_probe_restore_video);
    accu_vi_stop_scanout();
    for (unsigned i = 1; i < sizeof vwt_video / sizeof *vwt_video; ++i)
        if (i != 4)
            vi[i] = vwt_video[i];

    if (!accu_vi_start_scanout(VWT_PREPARED, 0, VWT_VERTICAL))
        return false;
    for (unsigned i = 0; i < sizeof vwt_video / sizeof *vwt_video; ++i)
        video[i] = vi[i];
    return true;
}

static void vwt_test(struct accu_result *result)
{
    if (accu_test_argument() == 2) {
        vsd_run(result, VWT_ID);
        return;
    }
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }

    struct vwt_packet *const p = &VWT_REPORT;
    const bool full = accu_test_argument() == VWT_FULL;
    const unsigned phases = full ? VWT_PHASES : VWT_DEFAULT_PHASES;
    memset(p, 0, offsetof(struct vwt_packet, rows));
    p->magic = VWT_MAGIC;
    p->version = 1;
    p->stride = sizeof(struct vwt_row);
    p->expected = PASSES * VWT_MODES * VWT_STATES * phases;
    p->full = full;
    p->elapsed = TICKS_READ();
    p->entry = VWT_CODE;
    p->body = VWT_CODE + 4 * (vwt_body - vwt_image);
    p->feed = VWT_CODE + 4 * (vwt_feed - vwt_image);
    p->target = VWT_TARGET;
    p->victim = VWT_VICTIM;
    p->sink = VWT_SINK;
    p->age = VWT_AGE;
    accu_after_cleanup(vwt_capture);

    if (!quiet() || vwt_end - vwt_image > ACCU_cop1_zero_code_BYTES / 4 ||
        !(*vrc_refresh & VRC_REFRESH_ENABLE)) {
        p->flags = BAD_SETUP;
        return;
    }
    if (!vwt_start_video(p->vi)) {
        p->flags = BAD_SETUP;
        return;
    }

    for (unsigned visit = 0; visit < PASSES; ++visit)
        for (unsigned i = 0; i < VWT_MODES * VWT_STATES; ++i) {
            const unsigned cell = visit ? VWT_MODES * VWT_STATES - 1 - i : i;
            const unsigned writes = cell / VWT_STATES;
            const unsigned state = cell % VWT_STATES;
            vwt_install(writes, state);
            for (unsigned j = 0; j < phases; ++j) {
                const unsigned phase = (visit ? phases - 1 - j : j) * (VWT_PHASES / phases);
                struct vwt_row *const r = &p->rows[p->complete++];
                *r = (struct vwt_row){.visit = visit, .writes = writes, .state = state, .phase = phase};
                vwt_visit(r);
                p->flags |= r->flags;
            }
        }

    if (!quiet())
        p->flags |= BAD_SETUP;
}

static const struct accu_parameter_range vwt_ranges[] = {
    {VWT_FULL, VWT_FULL, 1, "All six CPU issue phases"},
    {2, 2, 1, "Sparse issue cuts and ordered read drain"},
};
static const struct accu_parameters vwt_parameters = {
    .ranges = vwt_ranges, .range_count = sizeof vwt_ranges / sizeof *vwt_ranges,
};
const struct accu_test_meta accu_meta_2462 = {.parameters = &vwt_parameters};
