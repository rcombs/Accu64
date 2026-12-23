/* Measure retained page timing with the isolated #2841 RGBA16 head.
 * The last distinguishable page is a timing observation. The stopped
 * map, reloaded source tags and exact observer plumbing are scored. */
#include "cpu/count_phase.h"

enum {
    VPF_MAGIC = 0x56504631, VPF_PAGE = 0x800,
    VPF_PRIME = 0x40, VPF_PROBE = 0x280,
    VPF_EARLY_PRIME = 2536, VPF_LATE_LEAD = 100,
    VPF_END_LINE = 164,
    VPF_ACTIVE_V = 0x00a100a3, VPF_EMPTY_V = 0x00a100a1,
    VPF_CONTROL_ARMS = 6, VPF_MODE_ARMS = 4, VPF_OFFSETS = 5, VPF_AGES = 3,
    VPF_BOUNDARY_ARMS = VPF_MODE_ARMS * VPF_OFFSETS,
    VPF_ARMS = VPF_CONTROL_ARMS + VPF_BOUNDARY_ARMS + VPF_MODE_ARMS,
    VPF_SHORT_CONTROLS = 3, VPF_SHORT_GROUP = VPF_SHORT_CONTROLS + VPF_OFFSETS,
    VPF_SHORT_ARMS = VPF_CONTROL_ARMS + 2 * VPF_SHORT_GROUP,
    VPF_ROWS = 2 * VPF_ARMS * 2 * VPF_AGES,
    /* Use the #1507 pages 0x1d0000 and 0x1d0800 with a guard page on each side. */
    ACCU_vpf_pages_OFFSET = 0x2f800, ACCU_vpf_pages_BYTES = 4 * VPF_PAGE,
};
static const uint16_t vpf_ages[VPF_AGES] = {3056, 3176, 3488};
static const int16_t vpf_offsets[VPF_OFFSETS] = {-144, -136, -128, -120, -112};
extern const uint32_t vpf_clock_image[];

struct vpf_clock {
    uint32_t primer, target, primer_age, probe_age;
    uint32_t edge[2], prime[2], prime_word, sample[6], word, ri, current, ri_stamp[2];
};
struct vpf_row {
    uint32_t reverse, arm, started, completed, cycles, ri_after, diagnostic;
    uint32_t registers[TEST_ADDR];
    struct vpf_clock clock;
    uint32_t line[SLOTS];
};
struct vpf_packet {
    uint32_t magic, version, id, parameter, count, expected, owned, complete;
    uint32_t allocation, boundary, code;
    struct semantic_log log;
    uint32_t saved[DATA], restored[DATA], original[SLOTS], restored_line[SLOTS];
    struct vpf_row row[VPF_ROWS];
};
#define VPF ((struct vpf_packet *)ACCU_SCRATCH(probe_packet))
ACCU_SCRATCH_CHECK(vpf_pages, 4 * VPF_PAGE, VPF_PAGE);
ACCU_SCRATCH_BEFORE(vlr_frame, vpf_pages);
ACCU_SCRATCH_BEFORE(vpf_pages, vkw_code);
_Static_assert(VPF_CLOCK_BYTES <= VKW_CLOCK_BYTES && VPF_CODE_BYTES <= VKW_CODE_BYTES &&
               offsetof(struct vpf_clock, edge) == 16 && offsetof(struct vpf_clock, sample) == 36 &&
               offsetof(struct vpf_clock, ri_stamp) == 72 && sizeof(struct vpf_clock) == VPF_CLOCK_BYTES &&
               offsetof(struct vpf_packet, row) == 1256 && sizeof(struct vpf_row) == 676 &&
               sizeof(struct vpf_packet) + 64 <= ACCU_probe_packet_BYTES,
               "VPF1 worker and packet layout");

static void vpf_restore(void)
{
    restore_video(&VPF->owned, VPF->saved, VPF->restored, VPF->original, VPF->restored_line, true);
}

/* Both halfwords have bit zero set, so an ordinary VI read exposes
 * 0xff in the auxiliary slot, as in the #2841 head control. */
static uint32_t vpf_tag(unsigned byte)
{
    return 0xc0014001u | (byte << 1);
}

static uint32_t vpf_address_tag(uint32_t address)
{
    return vpf_tag((address & 0x1fffffffu) - VPF->allocation);
}

static void vpf_grade_row(unsigned visit, const struct vpf_row *r, const uint32_t mode[TEST_ADDR])
{
    const struct vpf_clock *const c = &r->clock;
    const uint32_t edge_width = c->edge[1] - c->edge[0];
    semantic_check(&VPF->log, visit, 0x300, r->started, 1);
    semantic_check(&VPF->log, visit, 0x301, r->completed, 1);
    if (!r->completed)
        return;
    semantic_check(&VPF->log, visit, 0x302, edge_width >= 1 && edge_width <= 128, 1);
    semantic_check(&VPF->log, visit, 0x303, c->current & 0x3fe, VPF_END_LINE);
    semantic_check(&VPF->log, visit, 0x304, c->prime_word, vpf_address_tag(c->primer));
    semantic_check(&VPF->log, visit, 0x305, c->word, vpf_address_tag(c->target));
    semantic_check(&VPF->log, visit, 0x306, r->cycles != 0, 1);
    semantic_check(&VPF->log, visit, 0x307, c->prime[0] - c->edge[1] - c->primer_age < 32, 1);
    semantic_check(&VPF->log, visit, 0x308, c->sample[2] - c->edge[1] - c->probe_age < 32, 1);
    semantic_check(&VPF->log, visit, 0x309, (int32_t)(c->prime[0] - c->ri_stamp[1]) > 0 &&
                                          (int32_t)(c->sample[2] - c->prime[1]) > 0, 1);
    semantic_check(&VPF->log, visit, 0x30a, c->ri & r->ri_after & VKW_REFRESH, VKW_REFRESH);
    semantic_check(&VPF->log, visit, 0x30b, (c->ri ^ r->ri_after) & ~VKW_BANK, 0);
    semantic_check(&VPF->log, visit, 0x30c, r->diagnostic, VKW_DIAGNOSTIC_ADDR);
    for (unsigned i = 0; i < TEST_ADDR; ++i)
        if (i != CURRENT)
            semantic_check(&VPF->log, visit, 0x310 + i, r->registers[i], mode[i]);

    const bool replaced = mode[V_VIDEO] == VPF_ACTIVE_V &&
                          !(mode[CTRL] & (VKW_KILL_WE | VKW_TEST_MODE));
    const unsigned aa = (mode[CTRL] >> 8) & 3;
    for (unsigned i = 0; i < SLOTS; ++i) {
        uint32_t expected = vkw_seed(visit, i);
        if (replaced && i >= SLOTS / 2) {
            const unsigned lane = i % 4;
            const unsigned group = (i - SLOTS / 2) / 4;
            if (aa == 3 || (aa == 2 && group < 8) || (aa == 1 && (group < 5 || group == 15))) {
                /* Integral Y and full coverage. The mode-1 map includes
                 * the preceding eight-byte halo and one extra group. */
                const int byte = aa == 1 && group == 15 ? -8 : (int)group * 8;
                expected = lane < 2 ? vpf_address_tag(mode[ORIGIN] + byte + lane * 4) :
                           lane == 2 ? 0xff : 0;
            }
        }
        semantic_check(&VPF->log, visit, i, r->line[i], expected);
    }
}

struct vpf_geometry {
    uint32_t control, horizontal;
    int offset;
    bool live;
    unsigned prime_page;
};

static struct vpf_geometry vpf_geometry(unsigned arm, bool short_window)
{
    struct vpf_geometry g = {.control = 0x3302, .horizontal = 0x007f02df};
    if (arm < VPF_CONTROL_ARMS) {
        const unsigned source_page = arm & 1;
        g.live = arm >= 4;
        g.offset = source_page ? 128 : -256;
        g.prime_page = source_page ^ g.live;
        return g;
    }
    const unsigned scan = arm - VPF_CONTROL_ARMS;
    if (short_window) {
        const bool aa = scan >= VPF_SHORT_GROUP;
        const unsigned cell = scan % VPF_SHORT_GROUP;
        const int center = aa ? 32 : 64;
        g.control = aa ? 0x3102 : 0x3202;
        g.horizontal = (127u << 16) | (127 + (aa ? 24 : 48));
        g.live = cell != 2;
        if (cell < 2) {
            g.offset = cell ? 384 : -448;
            g.prime_page = !cell;
        } else {
            g.offset = (cell == 2 ? 0 : (int)(cell - VPF_SHORT_CONTROLS) * 8 - 16) - center;
        }
        return g;
    }
    const bool empty = scan >= VPF_BOUNDARY_ARMS;
    const unsigned mode_index = empty ? scan - VPF_BOUNDARY_ARMS : scan / VPF_OFFSETS;
    g.live = !empty;
    g.offset = empty ? -128 : vpf_offsets[scan % VPF_OFFSETS];
    g.control |= ((mode_index & 1) ? VKW_TEST_MODE : 0) | ((mode_index & 2) ? VKW_KILL_WE : 0);
    return g;
}

static void vpf_visit(unsigned visit, struct vpf_row *r, unsigned arm, unsigned probe, unsigned age,
                      bool short_window)
{
    const struct vpf_geometry g = vpf_geometry(arm, short_window);
    const uint32_t mode[TEST_ADDR] = {
        g.control, VPF->boundary + g.offset, 160, 1023, 0, 0x03e52239, 525, 3093, 0x0c150c15,
        g.horizontal, g.live ? VPF_ACTIVE_V : VPF_EMPTY_V, 0x000e0204, 256, 0,
    };
    uint32_t seed[SLOTS];
    for (unsigned i = 0; i < SLOTS; ++i)
        seed[i] = vkw_seed(visit, i);
    vi[CTRL] = DIAGNOSTIC;
    write_line(seed);
    vi[TEST_ADDR] = VKW_DIAGNOSTIC_ADDR;
    r->diagnostic = vi[TEST_ADDR];
    vi[CTRL] = 0;
    for (unsigned i = 1; i < TEST_ADDR; ++i)
        if (i != CURRENT && i != H_VIDEO && i != V_VIDEO)
            vi[i] = mode[i];

    const uint32_t left = VPF->boundary - VPF_PAGE;
    struct vpf_clock *const clock = (void *)ACCU_SCRATCH(vkw_clock);
    *clock = (struct vpf_clock){
        .primer = 0xa0000000u | (left + g.prime_page * VPF_PAGE + VPF_PRIME),
        .target = 0xa0000000u | (left + probe * VPF_PAGE + VPF_PROBE),
        .primer_age = arm < 2 ? age - VPF_LATE_LEAD : VPF_EARLY_PRIME,
        .probe_age = age,
    };
    r->arm = arm;
    void *const code = ACCU_SCRATCH(vkw_code);
    typedef int (*vpf_sampler)(void *, struct vpf_clock *);
    r->started = accu_vi_start_scanout(mode[CTRL], mode[H_VIDEO], mode[V_VIDEO]);
    if (r->started)
        r->completed = ((vpf_sampler)code)(code, clock);
    r->ri_after = *(volatile const uint32_t *)0xa4700010u;
    for (unsigned i = 0; i < TEST_ADDR; ++i)
        r->registers[i] = vi[i];
    if (r->completed && (clock->current & 0x3fe) == VPF_END_LINE) {
        vi[CTRL] = 0;
        __asm__ volatile("sync" ::: "memory");
    } else {
        accu_vi_stop_scanout();
    }
    r->clock = *clock;
    accu_count_phase_cycles(r->clock.sample, &r->cycles);
    vi[CTRL] = DIAGNOSTIC;
    read_line(r->line);
    vpf_grade_row(visit, r, mode);
}

static void vpf_grade_calibration(unsigned visit, const struct vpf_row *a, const struct vpf_row *b)
{
    const uint32_t early_a = a->clock.sample[2] - a->clock.edge[1];
    const uint32_t late_a = a->clock.sample[2] - a->clock.edge[0];
    const uint32_t early_b = b->clock.sample[2] - b->clock.edge[1];
    const uint32_t late_b = b->clock.sample[2] - b->clock.edge[0];
    if (a->clock.ri != b->clock.ri || a->ri_after != b->ri_after || early_a > late_b || early_b > late_a)
        return;
    const struct vpf_row *const left = a->reverse ? b : a;
    const struct vpf_row *const right = a->reverse ? a : b;
    const int left_count = left->clock.sample[3] - left->clock.sample[2];
    const int right_count = right->clock.sample[3] - right->clock.sample[2];
    const int margin = (a->arm & 1) ? left_count - right_count : right_count - left_count;
    /* #1507 found 3–4 Count for these competing pages. Keep the finer
     * phase measurement in the packet, including seven- and eight-cycle gaps. */
    semantic_check(&VPF->log, visit, 0x3ff, margin >= 3 && margin <= 4, 1);
}

static void vpf_run(struct accu_result *result, unsigned parameter)
{
    if (get_memory_size() != 0x800000) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    struct vpf_packet *const p = VPF;
    const bool short_window = parameter >= VKW_PAGE_SHORT;
    const bool reverse_first = parameter == VKW_PAGE_REVERSE || parameter == VKW_PAGE_SHORT_REVERSE;
    const unsigned arms = parameter == VKW_PAGE_CALIBRATION ? VPF_CONTROL_ARMS :
                          short_window ? VPF_SHORT_ARMS : VPF_ARMS;
    const unsigned cohort = 2 * arms * VPF_AGES;
    const size_t bytes = offsetof(struct vpf_packet, row) + 2 * cohort * sizeof(struct vpf_row);
    memset(p, 0, bytes);
    p->magic = VPF_MAGIC;
    p->version = 1;
    p->id = VKW_ID;
    p->parameter = parameter;
    p->expected = 2 * cohort;
    p->allocation = PhysicalAddr(ACCU_SCRATCH(vpf_pages));
    p->boundary = p->allocation + 2 * VPF_PAGE;
    p->code = (uintptr_t)ACCU_SCRATCH(vkw_code);
    semantic_reset(&p->log, VKW_ID);
    accu_probe_capture(VKW_ID, p, bytes);
    for (unsigned i = 0; i < DATA; ++i)
        p->saved[i] = vi[i];
    p->owned = REGISTERS;
    accu_on_cleanup(vpf_restore);
    accu_vi_stop_scanout();
    vi[CTRL] = DIAGNOSTIC;
    p->saved[TEST_ADDR] = vi[TEST_ADDR];
    read_line(p->original);
    p->owned = BUFFER;

    data_cache_hit_writeback_invalidate(ACCU_SCRATCH(vpf_pages), ACCU_vpf_pages_BYTES);
    volatile uint32_t *const arena = UncachedAddr(ACCU_SCRATCH(vpf_pages));
    for (unsigned i = 0; i < ACCU_vpf_pages_BYTES / 4; ++i)
        arena[i] = vpf_tag(i * 4);
    accu_install_code(ACCU_SCRATCH(vkw_code), vpf_clock_image, VPF_CODE_BYTES);
    for (unsigned visit = 0; visit < p->expected; ++visit) {
        struct vpf_row *const r = &p->row[p->count++];
        r->reverse = (visit >= cohort) ^ reverse_first;
        const unsigned index = r->reverse ? cohort - 1 - visit % cohort : visit % cohort;
        vpf_visit(visit, r, index / (2 * VPF_AGES), index % 2, vpf_ages[index / 2 % VPF_AGES], short_window);
        if (!r->completed)
            break;
        if ((visit & 1) && r->arm < VPF_CONTROL_ARMS)
            vpf_grade_calibration(visit, r - 1, r);
    }
    vpf_restore();
    for (unsigned i = 0; i < DATA; ++i)
        if (i != CURRENT)
            semantic_check(&p->log, p->expected, i, p->restored[i], p->saved[i]);
    for (unsigned i = 0; i < SLOTS; ++i)
        semantic_check(&p->log, p->expected + 1, i, p->restored_line[i], p->original[i]);
    for (unsigned i = 0; i < ACCU_vpf_pages_BYTES / 4; ++i)
        semantic_check(&p->log, p->expected + 2, i, arena[i], vpf_tag(i * 4));
    semantic_check(&p->log, p->expected + 3, 0, p->count, p->expected);
    semantic_finish(result, &p->log);
    p->complete = 1;
    accu_probe_capture(VKW_ID, p, bytes);
}
