/* Cross write-enable inhibition with a live or empty vertical window.
 * The stopped map and uncached CPU read apertures are independent witnesses.
 * RCP Documentation rev. 6, Video Interface registers, and N64brew VI_CTRL
 * identify the diagnostic bit. See docs/vi-fetch-timing.md for the VI phase. */
enum {
    VKW_ID = 2841, VKW_MAGIC = 0x564b5731,
    VKW_KILL_WE = 1 << 11, VKW_PIXEL_MODE = 0x3303, VKW_ACTIVE = 1, VKW_KILLED = 2,
    VKW_ARMS = 4, VKW_CLASSES = 4, VKW_VISITS = 2, VKW_ROWS = VKW_ARMS * VKW_CLASSES * VKW_VISITS,
    VKW_FIRST_AGE = 3300, VKW_H_SHIFT = 32, VKW_AGE_SHIFT = 123,
    ACCU_vkw_code_OFFSET = 0x32000, ACCU_vkw_code_BYTES = VKW_CODE_BYTES,
    ACCU_vkw_clock_OFFSET = 0x34000, ACCU_vkw_clock_BYTES = VKW_CLOCK_BYTES,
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
    struct vkw_row row[VKW_ROWS];
};
#define VKW ((struct vkw_packet *)ACCU_SCRATCH(probe_packet))
ACCU_SCRATCH_CHECK(vkw_code, VKW_CODE_BYTES, 32);
ACCU_SCRATCH_CHECK(vkw_clock, VKW_CLOCK_BYTES, 16);
ACCU_SCRATCH_BEFORE(vlr_frame, vkw_code);
ACCU_SCRATCH_BEFORE(vkw_code, vkw_clock);
ACCU_SCRATCH_BEFORE(vkw_clock, probe_packet);
_Static_assert(offsetof(struct vkw_clock, read) == VKW_READS && sizeof(struct vkw_clock) == VKW_CLOCK_BYTES &&
               sizeof(struct vkw_read) == VKW_SAMPLE_BYTES && offsetof(struct vkw_packet, row) == 1256 &&
               sizeof(struct vkw_row) == 1780 && sizeof(struct vkw_packet) <= ACCU_probe_packet_BYTES,
               "VKW1 wire and worker layout");

static void vkw_restore(void)
{
    restore_video(&VKW->owned, VKW->saved, VKW->restored, VKW->original, VKW->restored_line);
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
    return 0x50010001u | (visit << 22) | (word << 1);
}

static void vkw_grade_map(unsigned visit, const struct vkw_row *r)
{
    const bool fetched = r->arm == VKW_ACTIVE;
    for (unsigned i = 0; i < SLOTS; ++i) {
        /* The translated window advances the source and exchanges the
         * lower and upper runs in the captured original-console map. */
        const unsigned group = i / 4;
        const unsigned word = PAD + (r->h == 108 ? 288 + group * 2 : 846 + (group ^ 16) * 2);
        uint32_t expected = vkw_seed(visit, i);
        if (fetched) {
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
    semantic_check(&VKW->log, visit, 0x302, edge_width && edge_width <= 128, 1);
    semantic_check(&VKW->log, visit, 0x303, c->current & 0x3fe, 164);
    semantic_check(&VKW->log, visit, 0x304, c->end - c->edge[1] >= 8192 && c->end - c->edge[1] < 8288, 1);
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
        semantic_check(&VKW->log, visit, 0x380 + i, duration >= 15 && duration <= (quiet ? 24 : 49), 1);
        if (age >= p->age + 16 && age <= p->age + 78 && duration > peak)
            peak = duration;
    }
    if (p->age && p->h == 140 && (p->arm & VKW_ACTIVE))
        semantic_check(&VKW->log, visit, 0x390, peak >= 26 && peak <= 45, 1);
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

    volatile uint32_t *frame = UncachedAddr(ACCU_SCRATCH(vlr_frame));
    for (unsigned i = 0; i < FRAME_WORDS; ++i)
        frame[i] = vkw_source(visit, i);

    const uint32_t mode[] = {
        VKW_PIXEL_MODE | ((p->arm & VKW_KILLED) ? VKW_KILL_WE : 0),
        VKW->origin, 320, 1023, 0, 0x03e52239, 525, 3093, 0x0c150c15,
        (p->h << 16) | (p->h + 640), (p->arm & VKW_ACTIVE) ? 0x00a100a3 : 0x00a100a1,
        0x000e0204, 512, 0,
    };
    vi[CTRL] = 0;
    for (unsigned i = 1; i < TEST_ADDR; ++i)
        if (i != CURRENT && i != H_VIDEO && i != V_VIDEO)
            vi[i] = mode[i];
    typedef int (*vkw_sample)(void *, struct vkw_clock *, volatile const uint32_t *, unsigned);
    void *const code = ACCU_SCRATCH(vkw_code);
    struct vkw_clock *const clock = (void *)ACCU_SCRATCH(vkw_clock);
    memset(clock, 0, sizeof *clock);
    volatile const uint32_t *const ri = (void *)0xa4700010u;
    p->ri_before = *ri;
    p->started = accu_vi_start_scanout(mode[CTRL], mode[H_VIDEO], mode[V_VIDEO]);
    if (p->started)
        p->completed = ((vkw_sample)code)(code, clock, frame, p->age);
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
    read_line(p->line);
    read_line(p->repeat);

    vkw_grade_aperture(visit, p);
    for (unsigned i = 0; i < TEST_ADDR; ++i)
        if (i != CURRENT)
            semantic_check(&VKW->log, visit, 0x310 + i, p->registers[i], mode[i]);
    for (unsigned i = 0; i < FRAME_WORDS; ++i)
        semantic_check(&VKW->log, visit, 0x400 + i, frame[i], vkw_source(visit, i));
    vkw_grade_map(visit, p);
}

static void kill_write_enable(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    struct vkw_packet *const p = VKW;
    memset(p, 0, sizeof *p);
    p->magic = VKW_MAGIC;
    p->version = 1;
    p->id = VKW_ID;
    p->parameter = accu_test_argument();
    p->expected = p->parameter ? VKW_ROWS : VKW_ARMS;
    p->probe = PhysicalAddr(ACCU_SCRATCH(vlr_frame));
    p->origin = p->probe + PAD * 4;
    p->code = (uintptr_t)ACCU_SCRATCH(vkw_code);
    semantic_reset(&p->log, VKW_ID);
    const size_t bytes = offsetof(struct vkw_packet, row) + p->expected * sizeof(struct vkw_row);
    accu_probe_capture(VKW_ID, p, bytes);

    for (unsigned i = 0; i < DATA; ++i)
        p->saved[i] = vi[i];
    p->owned = REGISTERS;
    accu_on_cleanup(vkw_restore);
    accu_vi_stop_scanout();
    vi[CTRL] = DIAGNOSTIC;
    read_line(p->original);
    p->owned = BUFFER;
    data_cache_hit_writeback_invalidate(ACCU_SCRATCH(vlr_frame), ACCU_vlr_frame_BYTES);
    accu_install_code(ACCU_SCRATCH(vkw_code), vkw_clock_image, VKW_CODE_BYTES);

    const unsigned cohort = VKW_ARMS * VKW_CLASSES;
    for (unsigned i = 0; i < p->expected; ++i) {
        const unsigned slot = i < cohort ? i : VKW_ROWS - 1 - i;
        /* Default keeps both types of witness at the stronger H=140
         * aperture. The full profile still separates probe and map. */
        const unsigned geometry = p->parameter ? slot / VKW_ARMS : VKW_CLASSES - 1;
        struct vkw_row *const row = &p->row[p->count++];
        row->arm = slot % VKW_ARMS;
        row->h = 108 + (geometry % 2) * VKW_H_SHIFT;
        row->age = geometry >= 2 ? VKW_FIRST_AGE + (geometry % 2) * VKW_AGE_SHIFT : 0;
        vkw_scan(i, row);
        if (!row->started || !row->completed)
            break;
    }

    vkw_restore();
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

static const struct accu_parameter_range vkw_ranges[] = {{1, 1, 1, "Reciprocal maps and translated VI timing probes"}};
static const struct accu_parameters vkw_parameters = {.ranges = vkw_ranges, .range_count = 1};
const struct accu_test_meta accu_vkw_meta = {.parameters = &vkw_parameters};

#undef VKW
