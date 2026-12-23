#include "vi_unaligned_origin_layout.h"

/* Compare origins at the same beam geometry. RGBA16 replicate's short
 * H window puts an unaligned block crossing near the fetch deadline.
 * Decode the stopped banks without an assumed winner for that crossing. */
enum {
    VUO_ID = 2708, VUO_MAGIC = 0x56554f31, /* VUO1 */
    VUO_ORIGIN_PAD = 4096, VUO_START = 128, VUO_SHORT = 252, VUO_LONG = 320,
    VUO_VISITS = 4, VUO_ORIGINS = 5, VUO_GRID = 2 * VUO_ORIGINS, VUO_ROWS = VUO_VISITS * VUO_GRID,
};

struct vuo_clock {
    uint32_t first[2], last[2], armed, quiet_end, quiet_current;
};
struct vuo_row {
    uint32_t span, programmed, aligned, started, completed, ri_before, ri_after;
    uint32_t registers[TEST_ADDR];
    struct vuo_clock clock;
    uint32_t seed[SLOTS], line[SLOTS];
};
struct vuo_packet {
    uint32_t magic, version, id, parameter, count, expected, owned, complete;
    uint32_t frame, origin, code;
    struct semantic_log log;
    uint32_t saved[DATA], restored[DATA], original[SLOTS], restored_line[SLOTS];
    struct vuo_row row[VUO_ROWS];
};
#define VUO ((struct vuo_packet *)ACCU_SCRATCH(probe_packet))
extern const uint32_t vuo_clock_image[];
typedef int vuo_worker(void *, struct vuo_clock *);

_Static_assert(ACCU_vlr_wait_OFFSET % 32 == 0 &&
               ACCU_vlr_wait_OFFSET + VUO_CODE_BYTES <= ACCU_probe_packet_OFFSET &&
               (VUO_ORIGIN_PAD & 7) == 0 && FRAME_WORDS * 4 <= 0x8000 &&
               sizeof(struct vuo_clock) == 28 && offsetof(struct vuo_packet, row) == 1256 &&
               sizeof(struct vuo_row) == 1136 && sizeof(struct vuo_packet) <= ACCU_probe_packet_BYTES,
               "VUO1 sampler and capture placement");

/* High-bit tags identify every halfword of the padded frame. Low bits
 * set the two associated CPU-written hidden bits to three. */
static uint32_t vuo_source(unsigned word)
{
    const uint32_t first = 0x8001u + 4 * word;
    return (first << 16) | (first + 2);
}

static uint32_t vuo_seed(unsigned i)
{
    if (i % 4 == 2)
        return 0x40 + i / 4;
    if (i % 4 == 3)
        return 0;
    return 0x21004200u + 0x00020002u * i;
}

static bool vuo_halfword(unsigned value, unsigned seed)
{
    return value == seed ||
           ((value & 0x8001) == 0x8001 && value < 0x8000 + 4 * FRAME_WORDS);
}

static void vuo_restore(void)
{
    restore_video(&VUO->owned, VUO->saved, VUO->restored, VUO->original, VUO->restored_line, false);
}

static void vuo_grade_line(unsigned visit, const struct vuo_row *row)
{
    for (unsigned i = 0; i < SLOTS; ++i) {
        const unsigned lane = i % 4;
        const uint32_t actual = row->line[i];
        if (row->programmed == row->aligned) {
            /* Both aligned origins get block 1 in the lower bank.
             * The short window leaves block 0 in the upper bank, and
             * the long window admits block 2 in that bank. */
            const unsigned bank = i / 64, block = bank ? (row->span == VUO_LONG ? 2 : 0) : 1;
            const unsigned word = (row->aligned - VUO->frame) / 4 + block * 32 +
                                  (i % 64 / 4) * 2 + lane;
            const uint32_t expected = lane < 2 ? vuo_source(word) : lane == 2 ? 0xff : 0;
            semantic_check(&VUO->log, visit, i, actual, expected);
        } else {
            const uint32_t seed = row->seed[i];
            const bool valid = lane == 3 ? actual == 0 : lane == 2 ? actual <= 0xff :
                vuo_halfword(actual >> 16, seed >> 16) && vuo_halfword(actual & 0xffff, seed & 0xffff);
            semantic_check(&VUO->log, visit, i, valid, 1);
        }
    }
}

static void vuo_grade_clock(unsigned visit, const struct vuo_row *row)
{
    const struct vuo_clock *const c = &row->clock;
    const uint32_t first_width = c->first[1] - c->first[0], last_width = c->last[1] - c->last[0];
    const uint32_t shortest = c->last[0] - c->first[1], longest = c->last[1] - c->first[0];
    const uint32_t quiet = c->quiet_end - c->first[1], beam = c->quiet_current & 0x3fe;
    semantic_check(&VUO->log, visit, 0x110, row->started && row->completed, 1);
    semantic_check(&VUO->log, visit, 0x111, first_width > 0 && first_width <= 128, 1);
    semantic_check(&VUO->log, visit, 0x112, last_width > 0 && last_width <= 128, 1);
    /* Nine lines at 2979.17 Count, with clock-drift and poll uncertainty. */
    semantic_check(&VUO->log, visit, 0x113, shortest <= 26840 && longest >= 26785, 1);
    semantic_check(&VUO->log, visit, 0x114,
                   quiet >= VUO_QUIET_COUNT && quiet <= VUO_QUIET_COUNT + 96 && beam >= 42 && beam <= 46, 1);
    semantic_check(&VUO->log, visit, 0x115, ((row->ri_before ^ row->ri_after) & ~0x10000u) == 0, 1);
    semantic_check(&VUO->log, visit, 0x116, (row->ri_before & 0x20000u) != 0, 1);
    const unsigned end = row->registers[CURRENT] & 0x3fe;
    semantic_check(&VUO->log, visit, 0x117, end >= VUO_LAST && end <= VUO_LAST + 6, 1);
}

static void vuo_scan(unsigned visit, struct vuo_row *row, const volatile uint32_t *frame)
{
    for (unsigned i = 0; i < SLOTS; ++i)
        row->seed[i] = vuo_seed(i);
    vi[CTRL] = DIAGNOSTIC;
    write_line(row->seed);
    read_line(row->seed);
    for (unsigned i = 0; i < SLOTS; ++i)
        semantic_check(&VUO->log, visit, 0x200 + i, row->seed[i], vuo_seed(i));

    const uint32_t mode[] = {
        0x3302, row->programmed, 320, 1023, 0, 0x03e52239, 525, 3093, 0x0c150c15,
        VUO_START << 16 | (VUO_START + row->span), 0x00250027, 0x000e0204, 512, 0,
    };
    vi[CTRL] = 0;
    for (unsigned i = 1; i < TEST_ADDR; ++i)
        if (i != CURRENT && i != H_VIDEO && i != V_VIDEO)
            vi[i] = mode[i];

    /* Launch with a real empty field. The fixed worker warms its own
     * I-cache and reads only Count between the two beam apertures. */
    void *const code = ACCU_SCRATCH(vlr_wait);
    volatile const uint32_t *const ri = (void *)0xa4700010u;
    row->ri_before = *ri;
    row->started = accu_vi_start_scanout(mode[CTRL], mode[H_VIDEO], mode[V_VIDEO]);
    if (row->started)
        row->completed = ((vuo_worker *)code)(code, &row->clock);
    for (unsigned i = 0; i < TEST_ADDR; ++i)
        row->registers[i] = vi[i];
    if (row->completed) {
        /* The clock worker finishes in blank before the next field. */
        vi[CTRL] = 0;
        __asm__ volatile("sync" ::: "memory");
    } else {
        accu_vi_stop_scanout();
    }
    row->ri_after = *ri;
    vi[CTRL] = DIAGNOSTIC;
    read_line(row->line);

    vuo_grade_clock(visit, row);
    for (unsigned i = 0; i < TEST_ADDR; ++i)
        if (i != CURRENT)
            semantic_check(&VUO->log, visit, 0x120 + i, row->registers[i], mode[i]);
    for (unsigned i = 0; i < FRAME_WORDS; ++i)
        semantic_check(&VUO->log, visit, 0x400 + i, frame[i], vuo_source(i));
    vuo_grade_line(visit, row);
}

static void vi_unaligned_origins(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    if (get_memory_size() != 0x800000) {
        accu_skip(result, ACCU_SKIP_EXPANSION);
        return;
    }

    struct vuo_packet *const packet = VUO;
    memset(packet, 0, sizeof *packet);
    packet->magic = VUO_MAGIC;
    packet->version = 1;
    packet->id = VUO_ID;
    packet->parameter = accu_test_argument();
    packet->expected = VUO_ROWS;
    packet->frame = PhysicalAddr(ACCU_SCRATCH(vlr_frame));
    packet->origin = packet->frame + VUO_ORIGIN_PAD;
    packet->code = (uintptr_t)ACCU_SCRATCH(vlr_wait);
    semantic_reset(&packet->log, VUO_ID);
    accu_probe_capture(VUO_ID, packet, sizeof *packet);

    for (unsigned i = 0; i < DATA; ++i)
        packet->saved[i] = vi[i];
    packet->owned = REGISTERS;
    accu_on_cleanup(vuo_restore);
    accu_vi_stop_scanout();
    vi[CTRL] = DIAGNOSTIC;
    read_line(packet->original);
    packet->owned = BUFFER;

    data_cache_hit_writeback_invalidate(ACCU_SCRATCH(vlr_frame), ACCU_vlr_frame_BYTES);
    volatile uint32_t *const frame = UncachedAddr(ACCU_SCRATCH(vlr_frame));
    for (unsigned i = 0; i < FRAME_WORDS; ++i)
        frame[i] = vuo_source(i);
    accu_install_code(ACCU_SCRATCH(vlr_wait), vuo_clock_image, VUO_CODE_BYTES);

    for (unsigned i = 0; i < VUO_ROWS; ++i) {
        const unsigned cell = packet->parameter == 2 ? VUO_ROWS - i - 1 : i;
        const unsigned round = cell / VUO_GRID;
        const unsigned index = (cell + 2 * round) % VUO_GRID;
        const unsigned case_index = round & 1 ? VUO_GRID - index - 1 : index;
        struct vuo_row *const row = &packet->row[packet->count++];
        row->span = (case_index & 1) ? VUO_LONG : VUO_SHORT;
        row->programmed = packet->origin + 2 * (case_index / 2);
        row->aligned = row->programmed & ~7u;
        vuo_scan(i, row, frame);
        if (!row->started || !row->completed)
            break;
    }

    vuo_restore();
    for (unsigned i = 0; i < DATA; ++i)
        if (i != CURRENT)
            semantic_check(&packet->log, VUO_ROWS, i, packet->restored[i], packet->saved[i]);
    for (unsigned i = 0; i < SLOTS; ++i)
        semantic_check(&packet->log, VUO_ROWS + 1, i, packet->restored_line[i], packet->original[i]);
    semantic_check(&packet->log, VUO_ROWS + 2, 0, packet->count, packet->expected);
    semantic_finish(result, &packet->log);
    packet->complete = 1;
    accu_probe_capture(VUO_ID, packet, sizeof *packet);
}

static const struct accu_parameter_range vuo_ranges[] = {
    {1, 2, 1, "RGBA16 origin alignment, forward or reverse"},
};
static const struct accu_parameters vuo_parameters = {.ranges = vuo_ranges, .range_count = 1};
const struct accu_test_meta accu_meta_2708 = {.parameters = &vuo_parameters};

#undef VUO
