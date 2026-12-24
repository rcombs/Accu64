/* Cross write-enable inhibition with a live or empty vertical window.
 * The stopped map and uncached CPU read apertures are independent witnesses.
 * RCP Documentation rev. 6, Video Interface registers, and N64brew VI_CTRL
 * identify the diagnostic bit. See docs/vi-fetch-timing.md for the VI phase. */
enum {
    VKW_ID = 2841, VKW_MAGIC = 0x564b5731,
    VKW_KILL_WE = 1 << 11, VKW_PIXEL_MODE = 0x3303, VKW_ACTIVE = 1, VKW_KILLED = 2,
    VKW_TEST_MODE = 1 << 7, VKW_TEST = 4, VKW_RGBA16 = 8,
    VKW_ARMS = 4, VKW_CLASSES = 4, VKW_VISITS = 2, VKW_LEGACY_ROWS = VKW_ARMS * VKW_CLASSES * VKW_VISITS,
    VKW_MODE_PROFILE = 2, VKW_MODE_REVERSE = 3,
    VKW_SWEEP_H140 = 4, VKW_SWEEP_H108 = 5, VKW_SWEEP_RGBA16 = 6, VKW_SWEEP_THRESHOLD = 7,
    VKW_PAGE_CALIBRATION = 0x30, VKW_PAGE_BOUNDARY = 0x31, VKW_PAGE_REVERSE = 0x32,
    VKW_PAGE_SHORT = 0x33, VKW_PAGE_SHORT_REVERSE = 0x34,
    VKW_FIRST_AGE = 3300, VKW_H_SHIFT = 32,
    VKW_COMPARE_LINE = 160, VKW_MI_VI = 8,
    VKW_MI_CLEAR = 0x555, VKW_MI_CLEAR_VI = 0x040, VKW_MI_SET_VI = 0x080,
    VKW_HEAD_32 = 2780, VKW_HEAD_16 = 2957,
    VKW_DIAGNOSTIC_ADDR = 24, VKW_BANK = 1 << 16, VKW_REFRESH = 1 << 17,
    ACCU_vkw_code_OFFSET = 0x32000, ACCU_vkw_code_BYTES = VKW_CODE_BYTES,
    ACCU_vkw_clock_OFFSET = 0x34000, ACCU_vkw_clock_BYTES = VKW_CLOCK_BYTES,
};
static const uint16_t vkw_32_ages[] = {0, VKW_HEAD_32, VKW_FIRST_AGE};
static const uint16_t vkw_16_ages[] = {0, 2850, VKW_HEAD_16, 3330, 3570, 3810};
static const uint16_t vkw_32_sweep[] = {VKW_HEAD_32, 3121, 3446, 3776, 4115, 4454, 4793, 5132, 5471};
/* Head, H start, and 256 dots farther into the same line. Stagger the
 * two later trains in thirds of the original 28-Count cadence. */
static const uint16_t vkw_threshold_ages[] = {
    0, 2949, VKW_HEAD_16, 3366, 3375, 3384, 4352, 4361, 4370,
};
enum {
    VKW_32_ARMS = 2 * VKW_ARMS, VKW_THRESHOLD_ARMS = 2 * VKW_ARMS,
    VKW_32_ROWS = 2 * VKW_32_ARMS * (sizeof vkw_32_ages / sizeof *vkw_32_ages),
    VKW_16_ROWS = VKW_ARMS * (sizeof vkw_16_ages / sizeof *vkw_16_ages),
    VKW_MODE_ROWS = VKW_VISITS * (VKW_32_ROWS + VKW_16_ROWS),
    VKW_16_SWEEP_START = 2780, VKW_16_SWEEP_STEP = 177,
};
extern const uint32_t vkw_clock_image[];

struct vkw_read { uint32_t lo, hi, value; };
struct vkw_clock {
    uint32_t edge[2], current, end;
    struct vkw_read read[VKW_SAMPLES];
};
struct vkw_row {
    uint32_t arm, h, age, started, completed, ri_before, ri_after;
    uint32_t registers[TEST_ADDR];
    struct vkw_clock clock;
    uint32_t seed[SLOTS], line[SLOTS], repeat[SLOTS];
};
struct vkw_packet {
    uint32_t magic, version, id, parameter, count, expected, owned, complete;
    uint32_t origin, probe, code;
    struct semantic_log log;
    uint32_t saved[DATA], restored[DATA];
    uint32_t original[SLOTS], restored_line[SLOTS];
    struct vkw_row row[VKW_MODE_ROWS];
};
#define VKW ((struct vkw_packet *)ACCU_SCRATCH(probe_packet))
ACCU_SCRATCH_CHECK(vkw_code, VKW_CODE_BYTES, 32);
ACCU_SCRATCH_CHECK(vkw_clock, VKW_CLOCK_BYTES, 16);
ACCU_SCRATCH_BEFORE(vlr_frame, vkw_code);
ACCU_SCRATCH_BEFORE(vkw_code, vkw_clock);
ACCU_SCRATCH_BEFORE(vkw_clock, probe_packet);
_Static_assert(offsetof(struct vkw_clock, read) == VKW_READS && sizeof(struct vkw_clock) == VKW_CLOCK_BYTES &&
               sizeof(struct vkw_read) == VKW_SAMPLE_BYTES && offsetof(struct vkw_packet, row) == 1256 &&
               sizeof(struct vkw_row) == 1780 && sizeof(struct vkw_packet) + 64 <= ACCU_probe_packet_BYTES,
               "VKW1 wire and worker layout");
_Static_assert(VKW_32_ARMS * (sizeof vkw_32_sweep / sizeof *vkw_32_sweep) == VKW_MODE_ROWS / VKW_VISITS,
               "VKW1 sweep and reciprocal profile share packet capacity");
_Static_assert(VKW_THRESHOLD_ARMS * (sizeof vkw_threshold_ages / sizeof *vkw_threshold_ages) ==
               VKW_MODE_ROWS / VKW_VISITS, "RGBA16 threshold profile fits the existing VKW1 packet");

static void vkw_restore(void)
{
    restore_video(&VKW->owned, VKW->saved, VKW->restored, VKW->original, VKW->restored_line,
                  VKW->parameter >= VKW_MODE_PROFILE);
}

static uint32_t vkw_seed(unsigned visit, unsigned slot)
{
    switch (slot % 4) {
    case 2: return 0x20 + ((visit * 7 + slot / 4) & 0x7f);
    case 3: return 0;
    default: return 0x88000000u | ((visit + 1) << 16) | ((slot + 1) * 0x101);
    }
}

static uint32_t vkw_source(unsigned visit, unsigned word)
{
    if (VKW->parameter >= VKW_MODE_PROFILE)
        return 0x80010001u | (visit << 20) | (word << 1);
    return 0x50010001u | (visit << 22) | (word << 1);
}

static void vkw_grade_map(unsigned visit, const struct vkw_row *r)
{
    const bool fetched = (r->arm & (VKW_ACTIVE | VKW_KILLED | VKW_TEST)) == VKW_ACTIVE;
    const bool rgba16 = r->arm & VKW_RGBA16;
    const bool threshold = rgba16 && r->h == 128;
    for (unsigned i = 0; i < SLOTS; ++i) {
        /* The translated window advances the source and exchanges the
         * lower and upper runs in the captured original-console map. */
        const unsigned group = i / 4;
        const unsigned bank_start = threshold ? 32 + group / 16 * 32 : 0;
        const unsigned word = PAD + (rgba16 ? bank_start + (group % 16) * 2 :
                                     r->h == 108 ? 288 + group * 2 : 846 + (group ^ 16) * 2);
        uint32_t expected = vkw_seed(visit, i);
        /* #2708 leaves the lower bank seeded at H=127 and puts word
           32 in the lower bank and word 64 in the upper at H=128. */
        if (fetched && (!rgba16 || threshold || group >= 16)) {
            if (i % 4 < 2)
                expected = vkw_source(visit, word + i % 4);
            else
                expected = i % 4 == 2 ? 0xff : 0;
        }
        semantic_check(&VKW->log, visit, 0x180 + i, r->repeat[i], r->line[i]);
        semantic_check(&VKW->log, visit, i, r->line[i], expected);
    }
}

static void vkw_grade_aperture(unsigned visit, const struct vkw_row *p)
{
    const struct vkw_clock *c = &p->clock;
    const uint32_t edge_width = c->edge[1] - c->edge[0];
    semantic_check(&VKW->log, visit, 0x300, p->started, 1);
    semantic_check(&VKW->log, visit, 0x301, p->completed, 1);
    const bool legacy = VKW->parameter < VKW_MODE_PROFILE;
    const bool compare = p->age == VKW_COMPARE_AGE;
    const unsigned min_width = legacy || compare ? 1 : 25;
    const unsigned max_width = compare ? 15 : legacy ? 128 : 36;
    semantic_check(&VKW->log, visit, 0x302, edge_width >= min_width && edge_width <= max_width, 1);
    semantic_check(&VKW->log, visit, 0x303, c->current & 0x3fe, 164);
    semantic_check(&VKW->log, visit, 0x304, c->end - c->edge[1] >= 8192 && c->end - c->edge[1] < 8288, 1);
    if (!legacy && !p->age) {
        for (unsigned i = 0; i < VKW_SAMPLES; ++i)
            semantic_check(&VKW->log, visit, 0x360 + i, c->read[i].lo | c->read[i].hi | c->read[i].value, 0);
    }
    unsigned peak = 0;
    for (unsigned i = 0; p->age && i < VKW_SAMPLES; ++i) {
        const struct vkw_read *read = &c->read[i];
        const uint32_t age = read->lo - c->edge[1], gate = p->age + i * VKW_CADENCE;
        const uint32_t duration = read->hi - read->lo;
        semantic_check(&VKW->log, visit, 0x340 + i, read->value, vkw_source(visit, 0));
        semantic_check(&VKW->log, visit, 0x360 + i, age >= gate && age < gate + 100, 1);

        /* Use wholly quiet interior apertures between the two bursts.
         * The translated first burst is a positive witness even with
         * KILL_WE set. The weaker H=108 signal remains in the raw clock
         * apertures, with the same quiet flanks and empty-V controls. */
        const bool flank = age >= p->age + 140 && read->hi - c->edge[0] < p->age + 244;
        const bool quiet = !(p->arm & VKW_ACTIVE) || flank;
        if (legacy) {
            semantic_check(&VKW->log, visit, 0x380 + i, duration >= 15 && duration <= (quiet ? 24 : 49), 1);
        } else {
            const uint32_t close = read->hi - c->edge[0];
            const bool away_from_line = close < 2940 || (age > 3090 && close < 5900) || age > 6080;
            const bool translated_flank = compare && flank;
            const bool quiet_open = (!(p->arm & VKW_ACTIVE) && away_from_line) || translated_flank;
            semantic_check(&VKW->log, visit, 0x380 + i, duration >= 15 && duration <= (quiet_open ? 24 : 100), 1);
        }
        if (age >= p->age + 16 && age <= p->age + 78 && duration > peak)
            peak = duration;
    }
    if (legacy && p->age && p->h == 140 && (p->arm & VKW_ACTIVE))
        semantic_check(&VKW->log, visit, 0x390, peak >= 26 && peak <= 45, 1);
}

static bool vkw_common_open(const struct vkw_row *a, const struct vkw_row *b, unsigned sample)
{
    const uint32_t a_lo = a->clock.read[sample].lo - a->clock.edge[1];
    const uint32_t a_hi = a->clock.read[sample].lo - a->clock.edge[0];
    const uint32_t b_lo = b->clock.read[sample].lo - b->clock.edge[1];
    const uint32_t b_hi = b->clock.read[sample].lo - b->clock.edge[0];
    return a_lo <= b_hi && b_lo <= a_hi;
}

static unsigned vkw_peak(const struct vkw_row *row, unsigned start, unsigned stop)
{
    unsigned peak = 0;
    const struct vkw_clock *clock = &row->clock;
    for (unsigned i = 0; i < VKW_SAMPLES; ++i) {
        const uint32_t open = clock->read[i].lo - clock->edge[1];
        const uint32_t duration = clock->read[i].hi - clock->read[i].lo;
        if (open >= start && open <= stop && duration > peak)
            peak = duration;
    }
    return peak;
}

static void vkw_grade_modes(struct vkw_packet *p)
{
    for (unsigned i = 0; i + 1 < p->count; i += 2) {
        const struct vkw_row *a = &p->row[i], *b = &p->row[i + 1];
        const bool active_first = a->arm & VKW_ACTIVE;
        const struct vkw_row *const active = active_first ? a : b;
        const struct vkw_row *const empty = active_first ? b : a;
        const unsigned age = active->age;
        if (!age || !active->completed || !empty->completed)
            continue;
        semantic_check(&p->log, i, 0x3a2, vkw_common_open(active, empty, 0), 1);
        if (p->parameter == VKW_SWEEP_THRESHOLD)
            continue;
        const bool rgba16 = active->arm & VKW_RGBA16;
        if (age == (rgba16 ? VKW_HEAD_16 : VKW_HEAD_32)) {
            /* The earlier RGBA32 train places the head read later,
             * around +2980 Count instead of +2977 on the beam bracket.
             * Compare peaks over the same aperture. The RGBA16 opening
             * places the active collision before the empty-side slot. */
            const unsigned on = vkw_peak(active, 2940, 3070);
            const unsigned off = vkw_peak(empty, 2940, 3070);
            semantic_check(&p->log, i, 0x3a3, off >= 34 && off <= 56, 1);
            if (!rgba16)
                semantic_check(&p->log, i, 0x3a4, vkw_common_open(active, empty, 7), 1);
            semantic_check(&p->log, i, 0x3a5, on >= off + 10 && on <= (rgba16 ? 84 : 78), 1);
        } else if (age == VKW_COMPARE_AGE) {
            const unsigned on = vkw_peak(active, age + 16, age + 78);
            const unsigned off = vkw_peak(empty, age + 16, age + 78);
            semantic_check(&p->log, i, 0x3a6, on >= 26 && on <= 45 && on >= off + 5, 1);
        }
    }
}

typedef int (*vkw_sample)(void *, struct vkw_clock *, volatile const uint32_t *, unsigned);

static bool vkw_sample_compare(unsigned visit, void *code, struct vkw_clock *clock,
                               volatile const uint32_t *probe, unsigned age)
{
    volatile uint32_t *const mi_mask = (void *)0xa430000cu;
    disable_interrupts();
    const uint32_t saved_mask = *mi_mask;
    vi[CURRENT] = 0;
    *mi_mask = (VKW_MI_CLEAR & ~VKW_MI_CLEAR_VI) | VKW_MI_SET_VI;
    __asm__ volatile("sync" ::: "memory");
    const uint32_t live_mask = *mi_mask;
    const bool complete = ((vkw_sample)code)(code, clock, probe, age);
    vi[CURRENT] = 0;
    uint32_t restore = VKW_MI_CLEAR;
    for (unsigned source = 0; source < 6; ++source)
        restore ^= (saved_mask & (1u << source) ? 3u : 0u) << (2 * source);
    *mi_mask = restore;
    __asm__ volatile("sync" ::: "memory");
    const uint32_t restored_mask = *mi_mask;
    enable_interrupts();
    semantic_check(&VKW->log, visit, 0x3a8, live_mask, VKW_MI_VI);
    semantic_check(&VKW->log, visit, 0x3a9, restored_mask, saved_mask);
    return complete;
}

static void vkw_scan(unsigned visit, struct vkw_row *p)
{
    uint32_t seed[SLOTS];
    for (unsigned i = 0; i < SLOTS; ++i)
        seed[i] = vkw_seed(visit, i);
    vi[CTRL] = DIAGNOSTIC;
    write_line(seed);
    read_line(p->seed);
    for (unsigned i = 0; i < SLOTS; ++i)
        semantic_check(&VKW->log, visit, 0x200 + i, p->seed[i], seed[i]);
    if (VKW->parameter >= VKW_MODE_PROFILE) {
        vi[TEST_ADDR] = VKW_DIAGNOSTIC_ADDR;
        semantic_check(&VKW->log, visit, 0x2ff, vi[TEST_ADDR], VKW_DIAGNOSTIC_ADDR);
    }

    volatile uint32_t *frame = UncachedAddr(ACCU_SCRATCH(vlr_frame));
    for (unsigned i = 0; i < FRAME_WORDS; ++i)
        frame[i] = vkw_source(visit, i);

    const bool rgba16 = p->arm & VKW_RGBA16;
    const bool active = p->arm & VKW_ACTIVE;
    const bool compare = p->age == VKW_COMPARE_AGE;
    const unsigned start = rgba16 ? 37 : 161;
    const uint32_t mode[] = {
        (VKW_PIXEL_MODE - rgba16) | ((p->arm & VKW_KILLED) ? VKW_KILL_WE : 0) |
        ((p->arm & VKW_TEST) ? VKW_TEST_MODE : 0),
        VKW->origin, rgba16 ? 160 : 320, compare ? VKW_COMPARE_LINE : 1023, 0,
        0x03e52239, 525, 3093, 0x0c150c15,
        (p->h << 16) | (p->h + (rgba16 ? 608 : 640)), (start << 16) | (active ? 163 : start),
        0x000e0204, rgba16 ? 256 : 512, 0,
    };
    vi[CTRL] = 0;
    for (unsigned i = 1; i < TEST_ADDR; ++i)
        if (i != CURRENT && i != H_VIDEO && i != V_VIDEO)
            vi[i] = mode[i];
    void *const code = ACCU_SCRATCH(vkw_code);
    struct vkw_clock *const clock = (void *)ACCU_SCRATCH(vkw_clock);
    memset(clock, 0, sizeof *clock);
    volatile const uint32_t *const ri = (void *)0xa4700010u;
    p->ri_before = *ri;
    p->started = accu_vi_start_scanout(mode[CTRL], mode[H_VIDEO], mode[V_VIDEO]);
    if (p->started)
        p->completed = compare ? vkw_sample_compare(visit, code, clock, frame, p->age) :
                                  ((vkw_sample)code)(code, clock, frame, p->age);
    /* The worker stops observing in the blank part of this field.
     * Never change H_VIDEO during an active line. */
    for (unsigned i = 0; i < TEST_ADDR; ++i)
        p->registers[i] = vi[i];
    if (p->completed) {
        vi[CTRL] = 0;
        __asm__ volatile("sync" ::: "memory");
    } else
        accu_vi_stop_scanout();
    p->ri_after = *ri;
    p->clock = *clock;
    vi[CTRL] = DIAGNOSTIC;
    if (VKW->parameter == VKW_SWEEP_THRESHOLD)
        semantic_check(&VKW->log, visit, 0x305, vi[TEST_ADDR], VKW_DIAGNOSTIC_ADDR);
    read_line(p->line);
    read_line(p->repeat);

    vkw_grade_aperture(visit, p);
    if (VKW->parameter >= VKW_MODE_PROFILE) {
        semantic_check(&VKW->log, visit, 0x3a0, p->ri_before & p->ri_after & VKW_REFRESH, VKW_REFRESH);
        semantic_check(&VKW->log, visit, 0x3a1, (p->ri_before ^ p->ri_after) & ~VKW_BANK, 0);
    }
    for (unsigned i = 0; i < TEST_ADDR; ++i)
        if (i != CURRENT)
            semantic_check(&VKW->log, visit, 0x310 + i, p->registers[i], mode[i]);
    for (unsigned i = 0; i < FRAME_WORDS; ++i)
        semantic_check(&VKW->log, visit, 0x400 + i, frame[i], vkw_source(visit, i));
    vkw_grade_map(visit, p);
}

/* Keep each active/empty pair adjacent. Reverse the entire schedule on
 * the second visit, including aperture order and polarity within pairs. */
static void vkw_mode_arm(unsigned index, unsigned parameter, struct vkw_row *row)
{
    const unsigned cohort = VKW_MODE_ROWS / VKW_VISITS;
    const bool reverse = (index >= cohort) ^ (parameter == VKW_MODE_REVERSE);
    unsigned slot = index % cohort;
    if (reverse)
        slot = cohort - 1 - slot;
    if (parameter == VKW_SWEEP_THRESHOLD) {
        row->arm = VKW_RGBA16 | (slot & VKW_ACTIVE) | ((slot & 2) ? VKW_TEST : 0);
        row->h = 127 + (slot / VKW_ARMS % 2);
        row->age = vkw_threshold_ages[slot / VKW_THRESHOLD_ARMS];
        return;
    }
    if (parameter >= VKW_SWEEP_H140) {
        /* Stagger the first read while retaining the same hot loop, so
         * a short request between one train's reads can hit another. */
        if (parameter == VKW_SWEEP_RGBA16) {
            row->arm = VKW_RGBA16 | (slot % 2) | ((slot & 2) ? VKW_TEST : 0);
            row->h = 127;
            row->age = VKW_16_SWEEP_START + (slot / VKW_ARMS) * VKW_16_SWEEP_STEP;
        } else {
            row->arm = slot % VKW_32_ARMS;
            row->h = parameter == VKW_SWEEP_H140 ? 140 : 108;
            row->age = vkw_32_sweep[slot / VKW_32_ARMS];
        }
    } else if (slot < VKW_32_ROWS) {
        const unsigned geometry = slot / VKW_32_ARMS;
        const unsigned shifted = 1 - geometry % 2;
        row->arm = slot % VKW_32_ARMS;
        row->h = 108 + VKW_H_SHIFT * shifted;
        row->age = vkw_32_ages[geometry / 2];
        if (row->age == VKW_FIRST_AGE && shifted)
            row->age = VKW_COMPARE_AGE;
    } else {
        slot -= VKW_32_ROWS;
        row->arm = VKW_RGBA16 | (slot % 2) | ((slot & 2) ? VKW_TEST : 0);
        row->h = 127;
        row->age = vkw_16_ages[slot / VKW_ARMS];
    }
}

#include "vi_page_footprint.inc"

static void kill_write_enable(struct accu_result *result)
{
    const unsigned parameter = accu_test_argument();
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    if (parameter == VKW_SWEEP_THRESHOLD && get_memory_size() != 0x800000) {
        accu_skip(result, ACCU_SKIP_RUNTIME_CONFIG);
        return;
    }
    if (parameter >= VKW_PAGE_CALIBRATION && parameter <= VKW_PAGE_SHORT_REVERSE) {
        vpf_run(result, parameter);
        return;
    }
    struct vkw_packet *const p = VKW;
    const bool test_mode = parameter >= VKW_MODE_PROFILE;
    const unsigned expected = test_mode ? VKW_MODE_ROWS : parameter ? VKW_LEGACY_ROWS : VKW_ARMS;
    const size_t bytes = offsetof(struct vkw_packet, row) + expected * sizeof(struct vkw_row);
    memset(p, 0, bytes);
    p->magic = VKW_MAGIC;
    p->version = parameter <= VKW_MODE_REVERSE ? 3 : 2;
    p->id = VKW_ID;
    p->parameter = parameter;
    p->expected = expected;
    p->probe = PhysicalAddr(ACCU_SCRATCH(vlr_frame));
    p->origin = p->probe + PAD * 4;
    p->code = (uintptr_t)ACCU_SCRATCH(vkw_code);
    semantic_reset(&p->log, VKW_ID);
    accu_probe_capture(VKW_ID, p, bytes);

    for (unsigned i = 0; i < DATA; ++i)
        p->saved[i] = vi[i];
    p->owned = REGISTERS;
    accu_on_cleanup(vkw_restore);
    accu_vi_stop_scanout();
    vi[CTRL] = DIAGNOSTIC;
    /* In ordinary mode the read may hide the diagnostic latch. Save
     * the stopped diagnostic address before visiting any bank slot. */
    if (test_mode)
        p->saved[TEST_ADDR] = vi[TEST_ADDR];
    read_line(p->original);
    p->owned = BUFFER;
    data_cache_hit_writeback_invalidate(ACCU_SCRATCH(vlr_frame), ACCU_vlr_frame_BYTES);
    accu_install_code(ACCU_SCRATCH(vkw_code), vkw_clock_image, VKW_CODE_BYTES);

    const unsigned cohort = VKW_ARMS * VKW_CLASSES;
    for (unsigned i = 0; i < p->expected; ++i) {
        struct vkw_row *const row = &p->row[p->count++];
        if (test_mode) {
            vkw_mode_arm(i, parameter, row);
        } else {
            const unsigned slot = i < cohort ? i : VKW_LEGACY_ROWS - 1 - i;
            /* Default keeps both witnesses at the stronger H=140 aperture. */
            const unsigned geometry = parameter ? slot / VKW_ARMS : VKW_CLASSES - 1;
            row->arm = slot % VKW_ARMS;
            row->h = 108 + (geometry % 2) * VKW_H_SHIFT;
            row->age = geometry >= 2 ? (geometry % 2 ? VKW_COMPARE_AGE : VKW_FIRST_AGE) : 0;
        }
        vkw_scan(i, row);
        if (!row->started || !row->completed)
            break;
    }

    vkw_restore();
    if (test_mode)
        vkw_grade_modes(p);
    const unsigned finish = p->expected;
    for (unsigned i = 0; i < DATA; ++i)
        if (i != CURRENT)
            semantic_check(&p->log, finish, i, p->restored[i], p->saved[i]);
    for (unsigned i = 0; i < SLOTS; ++i)
        semantic_check(&p->log, finish + 1, i, p->restored_line[i], p->original[i]);
    semantic_check(&p->log, finish + 2, 0, p->count, p->expected);
    semantic_finish(result, &p->log);
    p->complete = 1;
    accu_probe_capture(VKW_ID, p, bytes);
}

static const struct accu_parameter_range vkw_ranges[] = {
    {1, 1, 1, "Reciprocal maps and translated VI timing probes"},
    {VKW_MODE_PROFILE, VKW_MODE_PROFILE, 1, "TEST_MODE scanout traffic"},
    {VKW_MODE_REVERSE, VKW_MODE_REVERSE, 1, "TEST_MODE scanout traffic, reverse first"},
    {VKW_SWEEP_H140, VKW_SWEEP_H140, 1, "RGBA32 TEST_MODE aperture sweep at H=140"},
    {VKW_SWEEP_H108, VKW_SWEEP_H108, 1, "RGBA32 TEST_MODE aperture sweep at H=108"},
    {VKW_SWEEP_RGBA16, VKW_SWEEP_RGBA16, 1, "RGBA16 TEST_MODE aperture sweep"},
    {VKW_SWEEP_THRESHOLD, VKW_SWEEP_THRESHOLD, 1, "RGBA16 TEST_MODE at H=127 and H=128"},
    {VKW_PAGE_CALIBRATION, VKW_PAGE_CALIBRATION, 1, "RGBA16 page witness calibration"},
    {VKW_PAGE_BOUNDARY, VKW_PAGE_REVERSE, 1, "RGBA16 page boundary witness and reverse order"},
    {VKW_PAGE_SHORT, VKW_PAGE_SHORT_REVERSE, 1, "RGBA16 resample and AA page witnesses in reciprocal orders"},
};
static const struct accu_parameters vkw_parameters = {
    .ranges = vkw_ranges, .range_count = sizeof vkw_ranges / sizeof *vkw_ranges,
};
const struct accu_test_meta accu_vkw_meta = {.parameters = &vkw_parameters};

#undef VKW
