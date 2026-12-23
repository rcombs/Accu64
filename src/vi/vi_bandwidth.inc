#include "vi_bandwidth_layout.h"

/* The same CPU cadence can leave an integral-AA source displacement,
 * mixed rows, or an exact map with unresolved read intervals. Only
 * the calibrated control maps constrain the stopped data. */
enum {
    VBC_SCOPE = 3, VBC_REVERSE = 4,
    VBC_ORIGIN_PAD = 4096, VBC_PARTIAL_OFFSET = 32768, VBC_WORDS = 32768,
    ACCU_vbc_frame_OFFSET = ACCU_vlr_frame_OFFSET, ACCU_vbc_frame_BYTES = 4 * VBC_WORDS,
    ACCU_vbc_code_OFFSET = VBC_CODE - ACCU_SCRATCH_BASE, ACCU_vbc_code_BYTES = VLC_CODE_BYTES,
    ACCU_vbc_trace_OFFSET = 0x34000, ACCU_vbc_trace_BYTES = VBC_TRACE_BYTES,
};

struct vbc_case {
    uint16_t dx, mode, y, onset;
    bool partial, empty;
};

static const struct vbc_case vbc_cases[] = {
    {768, 0, 0, 0, false, false}, {800, 0, 0, 0, false, false},
    {832, 0, 0, 0, false, false}, {864, 0, 0, 0, false, false},
    {896, 0, 0, 0, false, false},
    {672, 0, 512, 0, false, false}, {688, 0, 512, 0, false, false},
    {1696, 2, 512, 0, false, false}, {1760, 2, 512, 0, false, false},
    {2048, 3, 0, 0, false, false},
    {640, 1, 0, 0, false, false}, {640, 1, 0, 0, true, false},
    {640, 1, 0, 6, true, false},
    {512, 3, 0, 0, false, true},
};
enum { VBC_CASES = sizeof vbc_cases / sizeof *vbc_cases, VBC_VISITS = 4 * VBC_CASES };

struct vbc_trace {
    struct vlc_clock clock;
    uint32_t match160_open, pad[5], stamp[VBC_READS];
};
struct vbc_row {
    uint32_t scenario, phase, loaded, origin, flags;
    uint32_t registers[TEST_ADDR], line[SLOTS];
    struct vbc_trace trace;
};
struct vbc_packet {
    uint32_t magic, version, parameter, count, expected, stride, flags, owned;
    uint32_t count_origin, frame, load_pc, window, stamp_addr, width;
    uint32_t saved[DATA], restored[DATA], original[SLOTS], seed[SLOTS], restored_line[SLOTS];
    struct vbc_row rows[VBC_VISITS];
};

#define VBC (*(struct vbc_packet *)ACCU_SCRATCH(probe_packet))
extern const uint32_t vbc_image[], vbc_image_end[], vbc_load_pc[];

ACCU_SCRATCH_CHECK(vbc_frame, 4 * VBC_WORDS, 64);
ACCU_SCRATCH_CHECK(vbc_code, VLC_CODE_BYTES, 32);
ACCU_SCRATCH_CHECK(vbc_trace, VBC_TRACE_BYTES, 32);
ACCU_SCRATCH_BEFORE(vbc_frame, vbc_code);
ACCU_SCRATCH_BEFORE(vbc_code, vbc_trace);
ACCU_SCRATCH_BEFORE(vbc_trace, probe_packet);
_Static_assert(offsetof(struct vbc_trace, match160_open) == VBC_MATCH160_OPEN &&
               offsetof(struct vbc_trace, stamp) == VBC_STAMPS &&
               sizeof(struct vbc_trace) == VBC_TRACE_BYTES && VBC_TRACE_BYTES <= 0x1000 &&
               VBC_TRACE_BYTES % 16 == 0 && offsetof(struct vbc_packet, rows) == 1712 &&
               sizeof(struct vbc_row) == 1964 && sizeof VBC <= ACCU_probe_packet_BYTES,
               "VBC1 trace cache and packet layout");

/* The archived tags carry the word index, with full coverage in the
 * first 32 KiB and partial coverage in the next 32 KiB. */
static uint32_t vbc_word(unsigned word)
{
    const uint32_t low = (word & 8192) ? 0 : 255;
    return 0x40000000u | ((word & 0x7f00) << 9) | ((low & 1) << 16) | ((word & 0xff) << 8) | low;
}

static void vbc_restore(void)
{
    restore_video(&VBC.owned, VBC.saved, VBC.restored, VBC.original, VBC.restored_line, false);
}

static void vbc_capture(struct accu_result *result)
{
    (void)result;
    accu_probe_capture(AA_ROWS_ID, &VBC, offsetof(struct vbc_packet, rows) + VBC.count * sizeof VBC.rows[0]);
}

static void vbc_grade_line(struct vbc_row *row, const struct vbc_case *trial)
{
    const bool quiet_reference = trial->mode == 0 && !trial->y && trial->dx == 768 && !row->loaded;
    const bool replicate_reference = trial->mode == 3 && trial->dx == 2048;
    for (unsigned i = 0; i < SLOTS; ++i) {
        const unsigned bank = i / 64, group = i % 64 / 4, lane = i % 4;
        const uint32_t actual = row->line[i];
        if ((lane == 2 && actual > 0xff) || (lane == 3 && actual))
            row->flags |= VLC_LINE;
        if (trial->empty || quiet_reference || replicate_reference) {
            uint32_t expected = VBC.seed[i];
            if (replicate_reference || (quiet_reference && group < 12)) {
                /* Completed controls from the quiet VI fetch geometry.
                 * Always AA writes the center, previous and next rows.
                 * Replicate writes one contiguous 128-byte block. */
                static const int16_t y[] = {0, -320, 320};
                const unsigned word = VBC_ORIGIN_PAD / 4 + (replicate_reference
                    ? 1248 - 32 * bank + group * 2 + lane
                    : 472 + 8 * bank + y[group / 4] + (group % 4) * 2 + lane);
                expected = lane < 2 ? vbc_word(word) : lane == 2 ? 0xff : 0;
            }
            if (actual != expected)
                row->flags |= VLC_LINE;
        }
    }
}

static void vbc_grade_clock(struct vbc_row *row, const struct vbc_case *trial)
{
    const struct vbc_trace *const trace = &row->trace;
    const struct vlc_clock *const c = &trace->clock;
    const struct vlc_case clock_case = {.onset = trial->onset, .iterations = VBC_READS, .kind = VLC_ACTIVE};
    row->flags |= vlc_clock_flags(&clock_case, c, row->loaded, row->phase, VBC.count_origin);

    if (trace->match160_open - c->edge160[0] > c->edge160[1] - c->edge160[0])
        row->flags |= VLC_PHASE;
    if (row->loaded) {
        uint32_t previous = c->open[2];
        for (unsigned i = 0; i < VBC_READS; ++i) {
            const uint32_t span = trace->stamp[i] - previous;
            if (!span || span > VLC_WINDOW)
                row->flags |= VLC_CPU;
            previous = trace->stamp[i];
        }
        if (c->finish - previous > VLC_WINDOW)
            row->flags |= VLC_CPU;
    }
}

static bool vbc_visit(struct vbc_row *row, volatile uint32_t *frame)
{
    const struct vbc_case *const trial = &vbc_cases[row->scenario];
    row->origin = PhysicalAddr(frame) + VBC_ORIGIN_PAD + (trial->partial ? VBC_PARTIAL_OFFSET : 0);
    const uint32_t mode[] = {
        0x3003u | (trial->mode << 8), row->origin, 320, 1023, 0, 0x03e52239, 525, 3093, 0x0c150c15,
        108u << 16 | 748u, trial->empty ? VLC_EMPTY_V : VLC_ACTIVE_V, 0x000e0204, trial->dx, (uint32_t)trial->y << 16,
    };

    vi[CTRL] = DIAGNOSTIC;
    write_line(VBC.seed);
    read_line(row->line);
    for (unsigned i = 0; i < SLOTS; ++i)
        if (row->line[i] != VBC.seed[i])
            row->flags |= VLC_SEED;

    struct vbc_trace *const trace = (void *)ACCU_SCRATCH(vbc_trace);
    memset(trace, 0, sizeof *trace);
    trace->clock.onset = trial->onset;
    trace->clock.iterations = VBC_READS;
    trace->clock.loaded = row->loaded;
    vi[CTRL] = 0;
    for (unsigned i = 1; i < TEST_ADDR; ++i)
        if (i != CURRENT && i != H_VIDEO && i != V_VIDEO)
            vi[i] = mode[i];

    const bool started = accu_vi_start_scanout(mode[CTRL], mode[H_VIDEO], mode[V_VIDEO]);
    const bool completed = started && ((vlc_sampler *)ACCU_SCRATCH(vbc_code))(
        &trace->clock, frame, VBC.count_origin, row->phase);
    row->trace = *trace;
    if (!completed) {
        row->flags |= VLC_START;
        accu_vi_stop_scanout();
        return false;
    }
    for (unsigned i = 0; i < TEST_ADDR; ++i) {
        row->registers[i] = i == CTRL ? trace->clock.control : vi[i];
        if (i != CURRENT && row->registers[i] != mode[i])
            row->flags |= VLC_REGS;
    }

    vi[CTRL] = DIAGNOSTIC;
    read_line(row->line);
    for (unsigned i = 0; i < VBC_WORDS; ++i)
        if (frame[i] != vbc_word(i))
            row->flags |= VLC_SOURCE;
    vbc_grade_clock(row, trial);
    vbc_grade_line(row, trial);
    return true;
}

static void vbc_test(struct accu_result *result, unsigned parameter)
{
    if (get_tv_type() != TV_NTSC || get_memory_size() != 0x800000) {
        accu_skip(result, get_tv_type() != TV_NTSC ? ACCU_SKIP_TV_REGION : ACCU_SKIP_EXPANSION);
        return;
    }
    memset(&VBC, 0, sizeof VBC);
    VBC.magic = 0x56424331; /* VBC1 */
    VBC.version = 1;
    VBC.parameter = parameter;
    VBC.expected = VBC_VISITS;
    VBC.stride = sizeof VBC.rows[0];
    volatile uint32_t *const frame = UncachedAddr(ACCU_SCRATCH(vbc_frame));
    VBC.frame = PhysicalAddr(frame);
    VBC.load_pc = VBC_CODE + (uintptr_t)vbc_load_pc - (uintptr_t)vbc_image;
    VBC.window = VLC_WINDOW;
    VBC.stamp_addr = (uintptr_t)ACCU_SCRATCH(vbc_trace) + VBC_STAMPS;
    VBC.width = sizeof(uint32_t);

    const unsigned bytes = (uintptr_t)vbc_image_end - (uintptr_t)vbc_image;
    accu_after_cleanup(vbc_capture);
    for (unsigned i = 0; i < DATA; ++i)
        VBC.saved[i] = vi[i];
    VBC.owned = REGISTERS;
    accu_on_cleanup(vbc_restore);
    accu_vi_stop_scanout();
    if (bytes > VLC_CODE_BYTES || accu_refresh_devices_busy() || !accu_rdp_entry_phase(&VBC.count_origin)) {
        VBC.flags |= VLC_START;
        accu_exact(result, VBC.flags, 0);
        return;
    }
    vi[CTRL] = DIAGNOSTIC;
    read_line(VBC.original);
    VBC.owned = BUFFER;
    for (unsigned i = 0; i < SLOTS; ++i)
        VBC.seed[i] = tag(i);
    data_cache_hit_writeback_invalidate(ACCU_SCRATCH(vbc_frame), ACCU_vbc_frame_BYTES);
    for (unsigned i = 0; i < VBC_WORDS; ++i)
        frame[i] = vbc_word(i);
    accu_install_code(ACCU_SCRATCH(vbc_code), vbc_image, bytes);

    for (unsigned i = 0; i < VBC_VISITS; ++i) {
        const unsigned cell = parameter == VBC_REVERSE ? VBC_VISITS - 1 - i : i;
        const unsigned index = cell < VBC_VISITS / 2 ? cell : VBC_VISITS - 1 - cell;
        struct vbc_row *const row = &VBC.rows[VBC.count++];
        row->scenario = index / 2;
        row->loaded = index & 1;
        row->phase = cell < VBC_VISITS / 2 ? 2 : 5;
        const bool complete = vbc_visit(row, frame);
        VBC.flags |= row->flags;
        if (!complete)
            break;
        if (i & 1) {
            const struct vlc_clock *const a = &VBC.rows[i - 1].trace.clock, *const b = &row->trace.clock;
            if (a->open[0] - a->edge160[1] > b->open[0] - b->edge160[0] ||
                    b->open[0] - b->edge160[1] > a->open[0] - a->edge160[0]) {
                row->flags |= VLC_PHASE;
                VBC.flags |= VLC_PHASE;
            }
        }
    }

    vbc_restore();
    for (unsigned i = 0; i < DATA; ++i)
        if (i != CURRENT && VBC.restored[i] != VBC.saved[i])
            VBC.flags |= VLC_RESTORE;
    for (unsigned i = 0; i < SLOTS; ++i)
        if (VBC.restored_line[i] != VBC.original[i])
            VBC.flags |= VLC_RESTORE;
    if (VBC.count != VBC.expected)
        VBC.flags |= VLC_START;
    accu_exact(result, VBC.flags, 0);
}

#undef VBC
