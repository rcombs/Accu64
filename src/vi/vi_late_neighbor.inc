#include "vi_late_neighbor_layout.h"

enum {
    VLN_SCOPE = 2, VLN_MAGIC = 0x564c4e31, /* VLN1 */
    VLN_CONTROL_WORD = 0x3003, VLN_H_START = 108, VLN_DX = 672,
    VLN_PITCH = 320, VLN_PAD = 1024, VLN_V_START = 161,
    VLN_LOWER_OLD = 51 * 8, VLN_UPPER = 52 * 8, VLN_LOWER_NEW = 53 * 8,
    ACCU_vln_clock_OFFSET = ACCU_vlr_wait_OFFSET + VLC_CODE_BYTES,
    ACCU_vln_clock_BYTES = VLN_CLOCK_BYTES,
};
ACCU_SCRATCH_CHECK(vln_clock, VLN_CLOCK_BYTES, 16);
ACCU_SCRATCH_BEFORE(vln_clock, probe_packet);
_Static_assert(sizeof(struct vln_clock) == VLN_CLOCK_BYTES &&
               offsetof(struct vln_clock, ri) == VLN_RI_BEFORE &&
               offsetof(struct vln_clock, control) == VLN_CONTROL &&
               offsetof(struct vln_clock, stop) == VLN_STOP &&
               offsetof(struct vln_clock, resume) == VLN_RESUME,
               "Late-neighbor clock sample layout");

static const uint16_t vln_spans[] = {651, 639, 640, 641, 642, 643, 651};
enum { VLN_ARMS = sizeof vln_spans / sizeof *vln_spans, VLN_VISITS = 2 * VLN_ARMS };

struct vln_row {
    uint32_t arm, order, span, blank;
    struct vln_clock clock;
    uint32_t registers[TEST_ADDR], line[SLOTS];
};

struct vln_packet {
    uint32_t magic, version, count, expected, owned, complete;
    struct semantic_log log;
    uint32_t saved[DATA], restored[DATA], original[SLOTS], restored_line[SLOTS];
    struct vln_row row[VLN_VISITS];
};
#define VLN (*(struct vln_packet *)ACCU_SCRATCH(probe_packet))
_Static_assert(sizeof VLN <= ACCU_probe_packet_BYTES &&
               offsetof(struct vln_packet, row) == 1232 && sizeof(struct vln_row) == 664,
               "Late-neighbor report layout");
extern const uint32_t vln_image[], vln_image_end[];

static void vln_restore(void)
{
    restore_video(&VLN.owned, VLN.saved, VLN.restored, VLN.original, VLN.restored_line, false);
}

static void vln_capture(struct accu_result *r)
{
    (void)r;
    accu_probe_capture(AA_ROWS_ID, &VLN, sizeof VLN);
}

/* Match the archived RGBA32 tags, including the two halfword low bits
   that set the hidden coverage bits on a CPU store. */
static uint32_t vln_source(unsigned word)
{
    return 0x400100ffu | ((word & 0x7f00u) << 9) | ((word & 0xffu) << 8);
}

static unsigned vln_word(unsigned center, unsigned slot)
{
    const unsigned half = slot % 4;
    const unsigned group = slot / 4 % 4;
    return VLN_PAD + center + 2 * group + half;
}

static bool vln_from_run(uint32_t value, unsigned start, unsigned half)
{
    const unsigned word = ((value >> 9) & 0x7f00u) | ((value >> 8) & 0xffu);
    return (word - (VLN_PAD + start) < 8) && (word & 1) == half &&
           value == vln_source(word);
}

static void vln_grade_line(unsigned visit, const struct vln_row *row)
{
    /* Candidate 53 is absent at 639. The centers are block 51 or
       53 in the lower bank, and block 52 in the upper bank. Each
       center has the preceding, following and second following rows. */
    static const int16_t delta[] = {0, -VLN_PITCH, VLN_PITCH, 2 * VLN_PITCH};
    const unsigned lower = row->span == 639 ? VLN_LOWER_OLD : VLN_LOWER_NEW;
    const bool edge = row->span >= 640 && row->span <= 643;
    for (unsigned slot = 0; slot < SLOTS; ++slot) {
        const unsigned bank = slot / 64;
        const unsigned lane = slot / 16 % 4;
        const unsigned half = slot % 4;
        const unsigned base = (bank ? VLN_UPPER : lower) + delta[lane];
        const uint32_t value = row->line[slot];
        uint32_t expected = row->blank ? tag(slot) :
                            half == 2 ? 0xff : half == 3 ? 0 : vln_source(vln_word(base, slot));
        const unsigned late = VLN_LOWER_NEW - VLN_PITCH;
        /* A late beat can alias group 0. The other three groups
           still witness the lower center request's admission. */
        if (edge && slot < 2 && vln_from_run(value, late, half))
            expected = value;
        if (edge && lane == 1) {
            /* The last preceding-row request may be absent, move
               between banks or land out of group order. Validate
               the source and alignment of each half independently. */
            const unsigned old = (bank ? VLN_UPPER : VLN_LOWER_OLD) - VLN_PITCH;
            if (half < 2 && (value == tag(slot) || vln_from_run(value, old, half) ||
                             vln_from_run(value, late, half)))
                expected = value;
            if (half == 2) {
                uint32_t allowed = 0;
                for (unsigned bit = 0; bit < 8; bit += 2) {
                    const unsigned pair = (value >> bit) & 3;
                    allowed |= (pair == ((tag(slot) >> bit) & 3) ? pair : 3) << bit;
                }
                expected = allowed;
            }
        }
        semantic_check(&VLN.log, visit, slot, value, expected);
    }
}

static void vln_grade_clock(unsigned visit, const struct vln_clock *clock)
{
    static const unsigned lines[] = {8, 42, 79, 80, 172, 250};
    /* HSYNC + 1 = 3094 video clocks. At 48.681818 MHz VI and
       46.875 MHz Count, the nominal interval is 2979.1667 Count
       per line. Allow 500 ppm and retain endpoint uncertainty. */
    enum { MIN_MILLI_COUNT = 2977677, MAX_MILLI_COUNT = 2980657 };
    for (unsigned i = 0; i < 6; ++i) {
        const uint32_t width = clock->edge[i][1] - clock->edge[i][0];
        semantic_check(&VLN.log, visit, 0x140 + i, width > 0 && width <= 128, 1);
        for (unsigned j = 0; j < i; ++j) {
            const uint32_t distance = lines[i] - lines[j];
            const uint64_t lo = UINT64_C(1000) * (clock->edge[i][0] - clock->edge[j][1]);
            const uint64_t hi = UINT64_C(1000) * (clock->edge[i][1] - clock->edge[j][0]);
            const uint32_t min = distance * MIN_MILLI_COUNT, max = distance * MAX_MILLI_COUNT;
            const bool possible = lo <= max && hi >= min;
            const bool within = (i != 5 || j != 0) || (lo >= min && hi <= max);
            semantic_check(&VLN.log, visit, 0x150 + i * 6 + j, possible && within, 1);
        }
    }
    semantic_check(&VLN.log, visit, 0x180,
                   clock->resume - clock->edge[3][1] - VLN_QUIET_COUNT <= 16, 1);
    semantic_check(&VLN.log, visit, 0x181, clock->stop - clock->edge[5][1] <= 128, 1);
    semantic_check(&VLN.log, visit, 0x182,
                   (clock->ri[0] & clock->ri[1] & 0x20000u) &&
                   !((clock->ri[0] ^ clock->ri[1]) & ~0x10000u), 1);
}

static bool vln_visit(unsigned visit, struct vln_row *row, const volatile uint32_t *frame)
{
    const uint32_t mode[] = {
        VLN_CONTROL_WORD, PhysicalAddr(ACCU_SCRATCH(vlr_frame)) + 4 * VLN_PAD,
        VLN_PITCH, 1023, 0, 0x03e52239, 525, 3093, 0x0c150c15,
        VLN_H_START << 16 | (VLN_H_START + row->span),
        VLN_V_START << 16 | (VLN_V_START + (row->blank ? 0 : 2)),
        0x000e0204, VLN_DX, 512 << 16,
    };

    uint32_t seed[SLOTS];
    vi[CTRL] = DIAGNOSTIC;
    for (unsigned i = 0; i < SLOTS; ++i) seed[i] = tag(i);
    write_line(seed);
    read_line(seed);
    for (unsigned i = 0; i < SLOTS; ++i)
        semantic_check(&VLN.log, visit, 0x200 + i, seed[i], tag(i));

    vi[CTRL] = 0;
    for (unsigned i = 1; i < TEST_ADDR; ++i)
        if (i != CURRENT && i != H_VIDEO && i != V_VIDEO) vi[i] = mode[i];
    typedef bool sampler(struct vln_clock *, const void *);
    struct vln_clock *const clock = (void *)ACCU_SCRATCH(vln_clock);
    void *const code = ACCU_SCRATCH(vlr_wait);
    const bool launched = accu_vi_start_scanout(mode[CTRL], mode[H_VIDEO], mode[V_VIDEO]);
    const bool stopped = launched && ((sampler *)code)(clock, code);
    if (launched)
        row->clock = *clock;
    semantic_check(&VLN.log, visit, 0x100, launched, 1);
    semantic_check(&VLN.log, visit, 0x101, stopped, 1);
    if (!stopped)
        return false;

    semantic_check(&VLN.log, visit, 0x102, vi[CTRL], 0);
    for (unsigned i = 0; i < TEST_ADDR; ++i) {
        row->registers[i] = i == CTRL ? row->clock.control : vi[i];
        if (i != CURRENT)
            semantic_check(&VLN.log, visit, 0x110 + i, row->registers[i], mode[i]);
    }
    vi[CTRL] = DIAGNOSTIC;
    read_line(row->line);
    for (unsigned i = 0; i < FRAME_WORDS; ++i) {
        const uint32_t actual = frame[i], expected = vln_source(i);
        if (actual != expected) {
            semantic_check(&VLN.log, visit, 0x400 + i, actual, expected);
            break;
        }
    }
    vln_grade_clock(visit, &row->clock);
    vln_grade_line(visit, row);
    return true;
}

/* Move H end around the latest AA request while the CPU stays off
   the bus. Read both stopped banks in forward and reverse order. */
static void vln_test(struct accu_result *r)
{
    if (get_tv_type() != TV_NTSC || get_memory_size() != 0x800000) {
        accu_skip(r, get_tv_type() != TV_NTSC ? ACCU_SKIP_TV_REGION : ACCU_SKIP_RUNTIME_CONFIG);
        return;
    }
    memset(&VLN, 0, sizeof VLN);
    VLN.magic = VLN_MAGIC;
    VLN.version = 1;
    VLN.expected = VLN_VISITS;
    semantic_reset(&VLN.log, AA_ROWS_ID);
    accu_after_cleanup(vln_capture);
    const size_t bytes = (uintptr_t)vln_image_end - (uintptr_t)vln_image;
    if (bytes > VLC_CODE_BYTES || accu_refresh_devices_busy()) {
        semantic_check(&VLN.log, VLN_VISITS, 0, 0, 1);
        semantic_finish(r, &VLN.log);
        return;
    }

    for (unsigned i = 0; i < DATA; ++i) VLN.saved[i] = vi[i];
    VLN.owned = REGISTERS;
    accu_on_cleanup(vln_restore);
    accu_vi_stop_scanout();
    vi[CTRL] = DIAGNOSTIC;
    read_line(VLN.original);
    VLN.owned = BUFFER;

    data_cache_hit_writeback_invalidate(ACCU_SCRATCH(vlr_frame), ACCU_vlr_frame_BYTES);
    volatile uint32_t *const frame = UncachedAddr(ACCU_SCRATCH(vlr_frame));
    for (unsigned i = 0; i < FRAME_WORDS; ++i) frame[i] = vln_source(i);
    accu_install_code(ACCU_SCRATCH(vlr_wait), vln_image, bytes);

    for (unsigned i = 0; i < VLN_VISITS; ++i) {
        struct vln_row *const row = &VLN.row[i];
        row->order = i / VLN_ARMS;
        row->arm = row->order ? VLN_VISITS - 1 - i : i;
        row->span = vln_spans[row->arm];
        row->blank = row->arm == 0;
        if (!vln_visit(i, row, frame))
            break;
        ++VLN.count;
    }
    vln_restore();
    for (unsigned i = 0; i < DATA; ++i)
        if (i != CURRENT)
            semantic_check(&VLN.log, VLN_VISITS, 0x110 + i, VLN.restored[i], VLN.saved[i]);
    for (unsigned i = 0; i < SLOTS; ++i)
        semantic_check(&VLN.log, VLN_VISITS, i, VLN.restored_line[i], VLN.original[i]);
    semantic_check(&VLN.log, VLN_VISITS, 0x100, VLN.count, VLN.expected);
    VLN.complete = VLN.count == VLN.expected;
    semantic_finish(r, &VLN.log);
}
