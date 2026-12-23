#include "rdp/rdp_vi.h"

/* VR4300 User's Manual §4.9 and CACHE on page 404. Keep the indexed
 * issue and ordered read at the IWP1 PCs. The beam observers are outside
 * both Count brackets, with memory refresh enabled throughout. */
enum {
    IVW_SCOPE = 6, IVW_MAGIC = 0x49565731, /* IVW1 */
    IVW_PATCH_COUNT = IVW_PATCHES, IVW_ARMS = 3, IVW_MODES = 2,
    IVW_CONTROL = 0x13016, IVW_EMPTY = 0x03ff0000, IVW_PASS = 0x002501ff,
    IVW_BAD_COVERAGE = 32, IVW_MI_VI = 1 << 3, IVW_CLEAR_MASK = 0x555, IVW_SET_VI = 0x80,
};

static const uint16_t ivw_ages[] = {
    2560, 2640, 2720, 2784, 2824, 2856, 2880, 2900, 2916,
    2932, 2948, 2964, 2980, 2996, 3020, 3080, 3280, 3584,
};
static const unsigned ivw_dirty[IVW_ARMS] = {0, 4, 10};
enum {
    IVW_CUTS = sizeof ivw_ages / sizeof *ivw_ages,
    IVW_CELLS = IVW_CUTS * IWP_PHASES * IVW_ARMS,
    IVW_ROWS = IWP_VISITS * IVW_MODES * IVW_CELLS,
};

struct ivw_live {
    uint32_t age, fault, edge[2], next[2], vi_first, vi_after, vi_next, ri_first[3], ri_after[3];
};

struct ivw_row {
    uint32_t visit, mode, cut, phase, dirty, flags, issue, suffix;
    uint32_t stamp[9];
    struct ivw_live video;
    uint32_t pre, post, backing, primer, ordered;
};

struct ivw_packet {
    uint32_t magic, version, stride, count, expected, flags, elapsed, origin, reference;
    uint32_t worker, issue, read, prime, ordered, target, scan, line, cuts, ages[IVW_CUTS];
    struct ivw_row rows[IVW_ROWS];
};

#define IVW_PACKET (*(struct ivw_packet *)ACCU_SCRATCH(probe_packet))
#define IVW_LIVE ((volatile struct ivw_live *)IVW_WORK)
extern const struct iwp_code_patch ivw_patch[IVW_PATCH_COUNT];
extern const uint32_t ivw_gate[], ivw_end[];
static volatile uint32_t *const ivw_vi = (void *)0xa4400000u;
static volatile uint32_t *const ivw_mi_mask = (void *)0xa430000cu;
static volatile const uint32_t *const ivw_mi_intr = (void *)0xa4300008u;
static uint32_t ivw_saved_mask;

_Static_assert(sizeof(struct ivw_live) == 60 && offsetof(struct ivw_live, fault) == IVW_FAULT &&
               offsetof(struct ivw_live, edge) == IVW_EDGE && offsetof(struct ivw_live, next) == IVW_NEXT &&
               offsetof(struct ivw_live, vi_first) == IVW_VI_FIRST && offsetof(struct ivw_live, vi_after) == IVW_VI_AFTER &&
               offsetof(struct ivw_live, vi_next) == IVW_VI_NEXT &&
               offsetof(struct ivw_live, ri_first) == IVW_RI_FIRST && offsetof(struct ivw_live, ri_after) == IVW_RI_AFTER &&
               ACCU_SCRATCH_BASE + ACCU_dcache_index_burst_plan_OFFSET + 0x20000000u == IVW_WORK &&
               sizeof(struct ivw_live) <= ACCU_dcache_index_burst_plan_BYTES &&
               sizeof(struct ivw_row) == 148 && offsetof(struct ivw_packet, rows) == 144 &&
               sizeof(IVW_PACKET) <= ACCU_probe_packet_BYTES &&
               IWP_WARM_BYTES == ACCU_refresh_field_code_BYTES, "IVW1 work area and packet layouts");
ACCU_SCRATCH_BEFORE(dcache_index_burst_plan, timed_scanout);
ACCU_SCRATCH_BEFORE(timed_scanout, probe_packet);

static bool ivw_install(void)
{
    const size_t bytes = (iwp_end - iwp_image) * sizeof(uint32_t);
    const size_t gate_bytes = (ivw_end - ivw_gate) * sizeof(uint32_t);
    if (IWP_CODE + bytes > IVW_CODE || IVW_CODE + gate_bytes > IWP_CODE + IWP_WARM_BYTES)
        return false;
    uint32_t image[(IVW_CODE - IWP_CODE) / sizeof(uint32_t)];
    memcpy(image, iwp_image, bytes);
    for (unsigned i = 0; i < IVW_PATCH_COUNT; ++i)
        image[ivw_patch[i].word] = ivw_patch[i].instruction;
    accu_install_code((void *)IWP_CODE, image, bytes);
    accu_install_code((void *)IVW_CODE, ivw_gate, gate_bytes);
    return true;
}

static void ivw_restore(void)
{
    uint32_t command = 0;
    for (unsigned i = 0; i < 6; ++i)
        command |= (ivw_saved_mask & (1u << i)) ? 2u << (2 * i) : 1u << (2 * i);
    *ivw_mi_mask = command;
    iwp_restore();
}

static void ivw_capture(struct accu_result *result)
{
    (void)result;
    struct ivw_packet *const p = &IVW_PACKET;
    p->elapsed = TICKS_READ() - p->elapsed;
    accu_probe_capture(IWP_ID, p, offsetof(struct ivw_packet, rows) + p->count * sizeof(*p->rows));
}

static bool ivw_wait_zero(void)
{
    const uint32_t start = TICKS_READ();
    do {
        if ((ivw_vi[4] & 0x3ff) == 0)
            return true;
    } while (TICKS_READ() - start < TICKS_FROM_MS(23));
    return false;
}

static bool ivw_select_window(unsigned mode)
{
    return accu_vi_start_scanout(IVW_CONTROL, 0, mode ? IVW_PASS : IVW_EMPTY);
}

struct ivw_age { int lo, hi; };

static struct ivw_age ivw_launch_age(const struct ivw_row *r)
{
    const struct ivw_live *const m = &r->video;
    /* Successive compare lines are two half-lines apart. Interpolate
       the intervening line in the same field, retaining Count rounding.
       CACHE issues two CPU clocks after the final opening stamp. */
    const uint32_t lo = m->edge[0] + (m->next[0] - m->edge[0]) / 2 - 1;
    const uint32_t hi = m->edge[1] + (m->next[1] - m->edge[1] + 1) / 2 + 1;
    const uint32_t first = r->stamp[2] + 1;
    return (struct ivw_age){(int32_t)(first - hi), (int32_t)(first - lo)};
}

static unsigned ivw_verify(struct ivw_row *r, uint32_t origin)
{
    const struct ivw_live *const m = &r->video;
    const uint32_t *const s = r->stamp;
    const uint32_t whole[6] = {s[0], s[1], s[2], s[6], s[7], s[8]};
    uint32_t total;
    unsigned flags = 0;
    const uint32_t age = s[2] - m->edge[1];
    const uint32_t frame_line = m->next[1] - m->edge[1];
    const unsigned after = m->vi_after & 0x3ff;
    if (m->fault || m->edge[1] - m->edge[0] != 3 || m->next[1] - m->next[0] != 3 ||
        (m->vi_first & 0x3ff) != IVW_FIRST || (m->vi_next & 0x3ff) != IVW_FOLLOW ||
        (after != IVW_FIRST && after != IVW_TARGET) || frame_line < 5946 || frame_line > 5970 ||
        age + 8 < m->age || age > m->age + 12 ||
        !accu_count_phase_cycles(s, &r->issue) || !accu_count_phase_cycles(whole, &total) || total <= r->issue ||
        2 * ((s[2] - origin) % 3) + (s[1] - s[0] - 1) != r->phase) {
        flags |= IWP_CLOCK;
    } else {
        r->suffix = total - r->issue;
    }
    /* The post-only RI read can itself wait at the line edge. Check that
       its full bracket precedes the following compare in this field. */
    if (!(m->ri_first[1] & IWP_ON) || ((m->ri_first[1] ^ m->ri_after[1]) & ~IWP_BANK) ||
        m->ri_first[2] - m->ri_first[0] > 80 || m->next[0] - m->ri_after[2] > frame_line ||
        s[2] - m->ri_first[2] > 220 || m->ri_after[0] - s[8] > 160 ||
        accu_refresh_devices_busy() || ivw_vi[0] != IVW_CONTROL || ivw_vi[9] ||
        ivw_vi[10] != (r->mode ? IVW_PASS : IVW_EMPTY) || ivw_vi[2] != 320)
        flags |= IWP_DEVICE;
    if (r->pre || r->primer != IWP_PRIME_VALUE)
        flags |= IWP_PREPARE;
    if (r->post)
        flags |= IWP_INVALID;
    if (r->backing || r->ordered != IWP_ORDERED_VALUE)
        flags |= IWP_MEMORY;
    return flags;
}

static bool ivw_visit(struct ivw_packet *p, unsigned visit, unsigned mode, unsigned cell)
{
    const unsigned phase = cell / IVW_ARMS % IWP_PHASES, cut = cell / (IVW_ARMS * IWP_PHASES);
    struct ivw_row *const r = &p->rows[p->count++];
    *r = (struct ivw_row){.visit = visit, .mode = mode, .cut = cut, .phase = phase, .dirty = ivw_dirty[cell % IVW_ARMS]};
    uint32_t *const target = (void *)(0x80000000u | p->target);
    iwp_seed(target, IVW_LINES);
    if (!ivw_wait_zero()) {
        r->flags = IWP_CLOCK;
        p->flags |= r->flags;
        return false;
    }

    /* Ack the previous visit and arm the predecessor compare in blank. */
    ivw_vi[3] = IVW_FIRST;
    ivw_vi[4] = 0;
    __asm__ volatile("sync" ::: "memory");
    if (*ivw_mi_intr & IVW_MI_VI) {
        r->flags = IWP_DEVICE;
        p->flags |= r->flags;
        return false;
    }
    IWP_LIVE->origin = p->origin;
    IWP_LIVE->phase = phase;
    IWP_LIVE->ordered = 0xa0000000u | p->ordered;
    *IVW_LIVE = (struct ivw_live){.age = ivw_ages[cut]};
    ((iwp_worker *)IWP_CODE)(target, (const volatile uint32_t *)(0xa0000000u | p->prime), r->dirty, IWP_LIVE);
    r->video = *IVW_LIVE;
    for (unsigned i = 0; i < sizeof r->stamp / sizeof *r->stamp; ++i)
        r->stamp[i] = IWP_LIVE->stamp[i];
    r->pre = IWP_LIVE->pre;
    r->post = IWP_LIVE->post;
    r->primer = IWP_LIVE->prime;
    r->ordered = IWP_LIVE->value;
    r->backing = iwp_verify(target, IVW_LINES, 0, r->dirty);
    r->flags = ivw_verify(r, p->origin);
    p->flags |= r->flags;
    return !r->video.fault;
}

struct ivw_band { int16_t lo, hi; };
struct ivw_baseline { int issue[3], suffix[3]; };
static const struct ivw_baseline ivw_baseline[IVW_ARMS] = {
    {{102, 102, 102}, {50, 50, 51}}, {{118, 118, 118}, {53, 54, 53}}, {{173, 172, 172}, {87, 87, 87}},
};

/* Additional issue plus ordered-suffix CPU clocks at matched Count
 * openings. Include the first/last half of the launch bracket when the
 * grant can cross a Count stamp. The far cuts are exact quiet controls. */
static const struct ivw_band ivw_service[10][IVW_MODES][IVW_ARMS] = {
    {{{0, 0}, {0, 0}, {66, 88}},   {{0, 0},   {0, 0},     {127, 151}}}, /* 2880 */
    {{{0, 0}, {0, 0}, {63, 92}},   {{0, 0},   {0, 0},     {130, 153}}},
    {{{63, 87}, {48, 72}, {63, 92}}, {{116, 143}, {99, 124}, {127, 145}}},
    {{{30, 57}, {26, 54}, {63, 92}}, {{80, 107},  {91, 113}, {128, 149}}},
    {{{0, 26}, {24, 47}, {62, 82}},  {{51, 77},   {89, 115}, {127, 153}}},
    {{{0, 0}, {24, 77}, {63, 89}},   {{17, 44},   {113, 135}, {124, 148}}},
    {{{0, 0}, {23, 45}, {32, 56}},   {{0, 12},    {77, 104}, {89, 118}}},
    {{{0, 0}, {0, 12}, {0, 27}},    {{0, 0},     {50, 74},  {59, 83}}},
    {{{0, 0}, {0, 0}, {0, 0}},      {{0, 0},     {2, 26},   {13, 35}}},
    {{{0, 0}, {0, 0}, {0, 0}},      {{0, 0},     {0, 0},    {2, 14}}}, /* 3080 */
};

static const struct ivw_row *ivw_cell(const struct ivw_packet *p, unsigned visit, unsigned mode,
                                      unsigned cut, unsigned phase, unsigned arm)
{
    const unsigned cell = (cut * IWP_PHASES + phase) * IVW_ARMS + arm;
    const unsigned order = visit ? IVW_CELLS - 1 - cell : cell;
    return &p->rows[(visit * IVW_MODES + (mode ^ visit)) * IVW_CELLS + order];
}

static void ivw_score_rows(struct accu_result *result, const struct ivw_packet *p)
{
    for (unsigned i = 0; i < p->count; ++i) {
        const struct ivw_row *const r = &p->rows[i];
        const unsigned arm = r->dirty == 10 ? 2 : r->dirty == 4;
        const unsigned phase = r->phase % 3;
        const int issue = ivw_baseline[arm].issue[phase], suffix = ivw_baseline[arm].suffix[phase];
        if (r->cut < 6 || r->cut >= 16) {
            accu_timing_check(result, r->issue, issue, issue);
            accu_timing_check(result, r->suffix, suffix, suffix);
            continue;
        }
        const struct ivw_band extra = ivw_service[r->cut - 6][r->mode][arm];
        const struct ivw_age launch = ivw_launch_age(r);
        /* At the first clean, blank-window suffix cut, the ordered LW
           can precede the line edge. Respect the two observed outcomes
           when the measured opening allows the early read. A partial
           extension between the quiet and blocked bands still fails. */
        const bool quiet_at_onset = r->cut == 8 && !r->mode && !arm && r->suffix == suffix &&
                                   launch.lo + (int)(r->stamp[5] - r->stamp[2]) <= 0;
        if (quiet_at_onset)
            accu_timing_check(result, r->suffix, suffix, suffix);
        else
            accu_timing_check(result, (int)(r->issue + r->suffix) - issue - suffix, extra.lo, extra.hi);
        if (!arm || (arm == 1 && r->cut < 11) || (arm == 2 && r->cut == 6))
            accu_timing_check(result, r->issue, issue, issue);
        if (arm == 2 && r->cut >= 8)
            accu_timing_check(result, r->suffix, suffix, suffix);
    }
}

static int ivw_total(const struct ivw_row *r)
{
    return (int)(r->issue + r->suffix);
}

static bool ivw_score_crossings(struct accu_result *result, const struct ivw_packet *p)
{
    /* At onset and the falling edge, score the vertical interaction of
       the full ten-line train. Only pair overlapping measured openings
       with the same observed leading BANK polarity. */
    static const struct { unsigned cut; struct ivw_band band; } cuts[] = {
        {6, {43, 79}}, {7, {44, 87}}, {12, {37, 74}}, {13, {42, 79}}, {14, {12, 37}}, {15, {1, 15}},
    };
    bool complete = true;
    for (unsigned i = 0; i < sizeof cuts / sizeof *cuts; ++i) {
        unsigned covered = 0;
        for (unsigned visit = 0; visit < IWP_VISITS; ++visit)
            for (unsigned phase = 0; phase < IWP_PHASES; ++phase) {
                const unsigned cut = cuts[i].cut;
                const struct ivw_row *const rows[] = {
                    ivw_cell(p, visit, 0, cut, phase, 0), ivw_cell(p, visit, 0, cut, phase, 2),
                    ivw_cell(p, visit, 1, cut, phase, 0), ivw_cell(p, visit, 1, cut, phase, 2),
                };
                int lo = INT32_MIN, hi = INT32_MAX;
                bool same_bank = true;
                for (unsigned k = 0; k < 4; ++k) {
                    const struct ivw_age age = ivw_launch_age(rows[k]);
                    if (age.lo > lo) lo = age.lo;
                    if (age.hi < hi) hi = age.hi;
                    same_bank &= !((rows[k]->video.ri_first[1] ^ rows[0]->video.ri_first[1]) & IWP_BANK);
                }
                if (lo <= hi && same_bank) {
                    covered |= 1u << (phase % 3);
                    const int v = ivw_total(rows[3]) - ivw_total(rows[2]) - ivw_total(rows[1]) + ivw_total(rows[0]);
                    accu_timing_check(result, v, cuts[i].band.lo, cuts[i].band.hi);
                }
            }
        complete &= covered == 7;
    }
    return complete;
}

static void ivw_test(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    struct ivw_packet *const p = &IVW_PACKET;
    memset(p, 0, offsetof(struct ivw_packet, rows));
    p->magic = IVW_MAGIC;
    p->version = 1;
    p->stride = sizeof(*p->rows);
    p->expected = IVW_ROWS;
    p->elapsed = TICKS_READ();
    p->worker = IWP_CODE;
    p->issue = IWP_CODE + 4 * (iwp_issue - iwp_image);
    p->read = IWP_CODE + 4 * (iwp_read - iwp_image);
    p->target = PhysicalAddr(accu_dcache_scratch) + IWP_IN_PAGE;
    p->prime = PhysicalAddr(accu_dcache_scratch) + IWP_PRIME;
    p->ordered = PhysicalAddr(accu_dcache_scratch) + IWP_ORDERED;
    p->scan = PhysicalAddr(ACCU_SCRATCH(timed_scanout));
    p->line = IVW_TARGET;
    p->cuts = IVW_CUTS;
    for (unsigned i = 0; i < IVW_CUTS; ++i)
        p->ages[i] = ivw_ages[i];
    accu_after_cleanup(ivw_capture);

    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    saved_ai = (ai[3] & AI_ENABLED) != 0;
    ivw_saved_mask = *ivw_mi_mask;
    accu_probe_save_video();
    accu_on_cleanup(ivw_restore);
    ai[2] = 0;
    if (accu_refresh_devices_busy() || !(*iwp_ri & IWP_ON) || !accu_probe_quiet_ntsc_video() ||
        !ivw_install()) {
        p->flags = IWP_DEVICE;
        goto finish;
    }
    p->reference = accu_rdp_entry_phase(&p->origin);
    if (!p->reference) {
        p->flags = IWP_CLOCK;
        goto finish;
    }
    void *const plane = ACCU_SCRATCH(timed_scanout);
    data_cache_hit_writeback_invalidate(plane, ACCU_timed_scanout_BYTES);
    volatile uint32_t *const pixels = UncachedAddr(plane);
    for (unsigned i = 0; i < ACCU_timed_scanout_BYTES / sizeof *pixels; ++i)
        pixels[i] = 0x00010001;
    ivw_vi[1] = p->scan;
    ivw_vi[2] = 320;
    ivw_vi[3] = 1023;
    ivw_vi[11] = 0x000e0204;
    ivw_vi[12] = 0x0200;
    ivw_vi[13] = 0x0400;
    *ivw_mi_mask = IVW_CLEAR_MASK;
    *ivw_mi_mask = IVW_SET_VI;
    uint32_t *const prime = (void *)(0x80000000u | p->prime);
    uint32_t *const ordered = (void *)(0x80000000u | p->ordered);
    data_cache_hit_writeback_invalidate(prime, sizeof *prime);
    data_cache_hit_writeback_invalidate(ordered, sizeof *ordered);
    *(volatile uint32_t *)UncachedAddr(prime) = IWP_PRIME_VALUE;
    *(volatile uint32_t *)UncachedAddr(ordered) = IWP_ORDERED_VALUE;
    __asm__ volatile("sync" ::: "memory");
    for (unsigned visit = 0; visit < IWP_VISITS; ++visit)
        for (unsigned pass = 0; pass < IVW_MODES; ++pass) {
            const unsigned mode = pass ^ visit;
            if (!ivw_select_window(mode)) {
                p->flags |= IWP_DEVICE;
                goto finish;
            }
            for (unsigned i = 0; i < IVW_CELLS; ++i)
                if (!ivw_visit(p, visit, mode, visit ? IVW_CELLS - 1 - i : i))
                    goto finish;
        }
finish:
    if (p->count != IVW_ROWS)
        p->flags |= IVW_BAD_COVERAGE;
    accu_exact(result, p->flags, 0);
    if (!p->flags) {
        ivw_score_rows(result, p);
        if (!ivw_score_crossings(result, p)) {
            p->flags |= IVW_BAD_COVERAGE;
            accu_exact(result, p->flags, 0);
        }
    }
}
