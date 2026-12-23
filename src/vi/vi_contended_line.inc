#include "vi_contended_line_layout.h"
#include "refresh.h"

enum {
    VLC_SCOPE = 1, VLC_ID = 2717, VLC_PITCH = 320, VLC_H_WIDTH = 640,
    VLC_CONTROL_WORD = 0x3003, VLC_ACTIVE_V = 0x00a100a3, VLC_EMPTY_V = 0x00a100a1,
    VLC_READS_LONG = 320, VLC_READS_SHORT = 16,
    VLC_ACTIVE = 0, VLC_OUTSIDE, VLC_EMPTY,
    VLC_START = 1, VLC_PHASE = 2, VLC_CPU = 4, VLC_REGS = 8,
    VLC_SEED = 16, VLC_SOURCE = 32, VLC_LINE = 64, VLC_RESTORE = 128,
};

/* With H at 108 the nominal trigger for block 16 is 3927 Count from
 * the CURRENT 160 edge. Moving H to 76 advances it by about 123 Count
 * at the same width. Offsets below precede the final CPU phase gate. */
struct vlc_case {
    unsigned dx, h_start, onset, iterations, kind;
};

static const struct vlc_case vlc_cases[] = {
    {512, 108,   64, VLC_READS_LONG,  VLC_ACTIVE},
    {896, 108,   64, VLC_READS_LONG,  VLC_ACTIVE},
    {896, 108, 3720, VLC_READS_SHORT, VLC_ACTIVE},
    {896, 108, 3840, VLC_READS_SHORT, VLC_ACTIVE},
    {896, 108, 3960, VLC_READS_SHORT, VLC_ACTIVE},
    {896,  76, 3720, VLC_READS_SHORT, VLC_ACTIVE},
    {896,  76, 3840, VLC_READS_SHORT, VLC_ACTIVE},
    {896,  76, 3960, VLC_READS_SHORT, VLC_ACTIVE},
    {896, 108,  128, VLC_READS_SHORT, VLC_OUTSIDE},
    {896, 108, 6400, VLC_READS_SHORT, VLC_OUTSIDE},
    {896, 108,   64, VLC_READS_LONG,  VLC_EMPTY},
};
enum { VLC_CASES = sizeof vlc_cases / sizeof *vlc_cases, VLC_VISITS = 4 * VLC_CASES };

struct vlc_clock {
    uint32_t onset, iterations, loaded;
    uint32_t edge158[2], edge160[2], open[3], finish, end, beam_end;
    uint32_t completed, bad_load, ri_before, ri_after, control;
};

struct vlc_row {
    uint32_t visit, scenario, loaded, phase, flags, differences, first_slot, actual, expected;
    uint32_t registers[TEST_ADDR];
    struct vlc_clock clock;
    uint32_t line[SLOTS];
};

struct vlc_packet {
    uint32_t magic, version, stride, count, expected, flags, origin, address, load_pc, width;
    uint32_t owned, saved[DATA], restored[DATA], original[SLOTS], restored_line[SLOTS];
    struct vlc_row rows[VLC_VISITS];
};

#define VLC (*(struct vlc_packet *)ACCU_SCRATCH(probe_packet))
#define VLC_ENTRY ((void *)(uintptr_t)VLC_CODE)
extern const uint32_t vlc_image[], vlc_image_end[], vlc_load_pc[];
typedef bool vlc_sampler(struct vlc_clock *, const volatile uint32_t *, uint32_t, unsigned);

_Static_assert(offsetof(struct vlc_clock, edge160) == VLC_EDGE160_LO &&
               offsetof(struct vlc_clock, open) == VLC_OPEN0 &&
               offsetof(struct vlc_clock, control) == VLC_CONTROL &&
               sizeof(struct vlc_clock) == 72 && offsetof(struct vlc_packet, rows) == 1188 &&
               sizeof(struct vlc_row) == 676 && sizeof VLC <= ACCU_probe_packet_BYTES,
               "Contended line capture layout");
/* This parameter and the default quiet scans run separately. The full
 * relocated sampler fits after the tagged frame and before the report. */
_Static_assert(VLC_CODE == ACCU_SCRATCH_BASE + ACCU_vlr_wait_OFFSET &&
               ACCU_vlr_wait_OFFSET + VLC_CODE_BYTES <= ACCU_probe_packet_OFFSET,
               "Contended line code placement");

static void vlc_restore(void)
{
    restore_video(&VLC.owned, VLC.saved, VLC.restored, VLC.original, VLC.restored_line);
}

static void vlc_capture(struct accu_result *r)
{
    (void)r;
    accu_probe_capture(VLC_ID, &VLC, offsetof(struct vlc_packet, rows) + VLC.count * sizeof VLC.rows[0]);
}

static uint32_t vlc_expected(const struct vlc_case *trial, unsigned slot)
{
    /* Control maps from the quiet overwrite model. Four groups per
     * row are center, previous, next and retained in each bank. Both
     * H positions admit the same last requests at dx 896. */
    static const int16_t centers[2][2] = {{312, 320}, {552, 560}};
    const unsigned lane = slot % 64 / 16;
    if (trial->kind == VLC_EMPTY || lane == 3)
        return tag(slot);
    if (slot % 4 == 2)
        return 0xff;
    if (slot % 4 == 3)
        return 0;
    static const int16_t offsets[] = {0, -VLC_PITCH, VLC_PITCH};
    const unsigned word = PAD + centers[trial->dx == 896][slot / 64] +
                          offsets[lane] + (slot % 16 / 4) * 2 + slot % 4;
    return source(&(const struct scanout){.control = VLC_CONTROL_WORD}, 0, word);
}

static bool vlc_valid_slot(const struct vlc_case *trial, unsigned slot, uint32_t word)
{
    if (word == tag(slot))
        return true;
    if (slot % 4 == 2) {
        /* Each auxiliary pair can retain the seed or acquire two set
         * hidden bits from a word fetched from the CPU-tagged source. */
        if (word > UINT8_MAX)
            return false;
        for (unsigned bit = 0; bit < 8; bit += 2)
            if ((word >> bit & 3) != (tag(slot) >> bit & 3) && (word >> bit & 3) != 3)
                return false;
        return true;
    }
    if (slot % 4 == 3)
        return word == 0;

    /* Each fresh data word is an aligned half of a source group in the
     * union of the three scheduled row footprints. A late transfer can
     * update a nominally retained group or a different bank or lane. */
    const unsigned index = (word & 0xffff) >> 1;
    const unsigned first = PAD - VLC_PITCH;
    const unsigned last = PAD + VLC_PITCH + (trial->dx == 896 ? 568 : 328);
    return (word & 0xffff0001u) == 0x40010001u && (index & 1) == (slot & 1) &&
           index >= first && index < last;
}

static void vlc_grade_line(const struct vlc_case *trial, struct vlc_row *row)
{
    const bool exact = !row->loaded || trial->kind != VLC_ACTIVE;
    for (unsigned slot = 0; slot < SLOTS; ++slot) {
        const uint32_t expected = vlc_expected(trial, slot);
        const uint32_t actual = row->line[slot];
        if (actual != expected) {
            if (!row->differences++) {
                row->first_slot = slot;
                row->actual = actual;
                row->expected = expected;
            }
            if (exact || !vlc_valid_slot(trial, slot, actual))
                row->flags |= VLC_LINE;
        }
    }
}

static void vlc_grade_clock(const struct vlc_case *trial, struct vlc_row *row)
{
    const struct vlc_clock *const w = &row->clock;
    const uint32_t opening = w->open[0] - w->edge160[1];
    const uint32_t lo = w->edge160[0] - w->edge158[1], hi = w->edge160[1] - w->edge158[0];
    const uint32_t phase = 2 * ((w->open[0] - VLC.origin) % 3) + (w->open[1] - w->open[0]);
    const uint32_t beam = w->beam_end & 0x3fe;
    if (w->edge158[1] - w->edge158[0] > 128 || w->edge160[1] - w->edge160[0] > 128 ||
        lo > 2986 || hi < 2972 || opening < trial->onset || opening > trial->onset + 96 ||
        w->open[1] - w->open[0] > 1 || w->open[2] - w->open[0] != 1 || phase != row->phase ||
        w->end - w->edge160[1] < VLC_WINDOW || w->end - w->edge160[1] > VLC_WINDOW + 32 ||
        beam != 166 || !(w->ri_before & w->ri_after & 0x20000u) ||
        ((w->ri_before ^ w->ri_after) & ~0x10000u))
        row->flags |= VLC_PHASE;
    const uint32_t finish = w->finish - w->edge160[1];
    if (w->bad_load || w->completed != (row->loaded ? trial->iterations : 0) ||
        finish < opening || finish > VLC_WINDOW ||
        (row->loaded && trial->kind == VLC_OUTSIDE &&
         (trial->onset < 2972 ? finish >= lo : opening <= 2 * hi)))
        row->flags |= VLC_CPU;
}

static bool vlc_visit(struct vlc_row *row, const struct vlc_case *trial, volatile uint32_t *frame)
{
    const struct scanout source_mode = {.control = VLC_CONTROL_WORD};
    const uint32_t mode[] = {
        VLC_CONTROL_WORD, PhysicalAddr(ACCU_SCRATCH(vlr_frame)) + 4 * PAD,
        VLC_PITCH, 1023, 0, 0x03e52239, 525, 3093, 0x0c150c15,
        trial->h_start << 16 | (trial->h_start + VLC_H_WIDTH),
        trial->kind == VLC_EMPTY ? VLC_EMPTY_V : VLC_ACTIVE_V, 0x000e0204, trial->dx, 0,
    };
    for (unsigned i = 0; i < FRAME_WORDS; ++i)
        frame[i] = source(&source_mode, 0, i);

    uint32_t seed[SLOTS];
    for (unsigned i = 0; i < SLOTS; ++i)
        seed[i] = tag(i);
    vi[CTRL] = DIAGNOSTIC;
    write_line(seed);
    read_line(seed);
    for (unsigned i = 0; i < SLOTS; ++i)
        if (seed[i] != tag(i))
            row->flags |= VLC_SEED;

    struct vlc_clock *const clock = &row->clock;
    *clock = (struct vlc_clock){.onset = trial->onset, .iterations = trial->iterations, .loaded = row->loaded};
    vi[CTRL] = 0;
    for (unsigned i = 1; i < TEST_ADDR; ++i)
        if (i != CURRENT && i != H_VIDEO && i != V_VIDEO)
            vi[i] = mode[i];
    if (!accu_vi_start_scanout(mode[CTRL], mode[H_VIDEO], mode[V_VIDEO]) ||
        !((vlc_sampler *)VLC_ENTRY)(clock, frame, VLC.origin, row->phase)) {
        row->flags |= VLC_START;
        accu_vi_stop_scanout();
        return false;
    }

    /* The worker stopped scanout after both scanout and the sham window. */
    for (unsigned i = 0; i < TEST_ADDR; ++i) {
        row->registers[i] = i == CTRL ? clock->control : vi[i];
        if (i != CURRENT && row->registers[i] != mode[i])
            row->flags |= VLC_REGS;
    }
    vi[CTRL] = DIAGNOSTIC;
    read_line(row->line);
    for (unsigned i = 0; i < FRAME_WORDS; ++i)
        if (frame[i] != source(&source_mode, 0, i))
            row->flags |= VLC_SOURCE;
    vlc_grade_clock(trial, row);
    vlc_grade_line(trial, row);
    return true;
}

static void vlc_test(struct accu_result *r)
{
    if (get_tv_type() != TV_NTSC || get_memory_size() != 0x800000) {
        accu_skip(r, get_tv_type() != TV_NTSC ? ACCU_SKIP_TV_REGION : ACCU_SKIP_RUNTIME_CONFIG);
        return;
    }
    memset(&VLC, 0, sizeof VLC);
    VLC.magic = 0x564c4331; /* VLC1 */
    VLC.version = 1;
    VLC.stride = sizeof VLC.rows[0];
    VLC.expected = VLC_VISITS;
    VLC.width = sizeof(uint32_t);
    volatile uint32_t *const frame = UncachedAddr(ACCU_SCRATCH(vlr_frame));
    VLC.address = (uintptr_t)frame;
    VLC.load_pc = VLC_CODE + (uintptr_t)vlc_load_pc - (uintptr_t)vlc_image;
    const unsigned bytes = (uintptr_t)vlc_image_end - (uintptr_t)vlc_image;
    accu_after_cleanup(vlc_capture);
    for (unsigned i = 0; i < DATA; ++i)
        VLC.saved[i] = vi[i];
    VLC.owned = REGISTERS;
    accu_on_cleanup(vlc_restore);
    accu_vi_stop_scanout();
    if (bytes > VLC_CODE_BYTES || accu_refresh_devices_busy() || !accu_rdp_entry_phase(&VLC.origin)) {
        VLC.flags |= VLC_START;
        accu_exact(r, VLC.flags, 0);
        return;
    }
    vi[CTRL] = DIAGNOSTIC;
    read_line(VLC.original);
    VLC.owned = BUFFER;
    data_cache_hit_writeback_invalidate(ACCU_SCRATCH(vlr_frame), ACCU_vlr_frame_BYTES);
    accu_install_code(VLC_ENTRY, vlc_image, bytes);

    for (unsigned i = 0; i < VLC_VISITS; ++i) {
        const unsigned visit = i / (2 * VLC_CASES);
        const unsigned index = visit ? VLC_VISITS - 1 - i : i;
        struct vlc_row *const row = &VLC.rows[VLC.count++];
        row->visit = visit;
        row->scenario = index / 2;
        row->loaded = index & 1;
        row->phase = visit ? 5 : 2;
        const bool completed = vlc_visit(row, &vlc_cases[row->scenario], frame);
        VLC.flags |= row->flags;
        if (!completed)
            break;
    }
    vlc_restore();
    for (unsigned i = 0; i < DATA; ++i)
        if (i != CURRENT && VLC.restored[i] != VLC.saved[i])
            VLC.flags |= VLC_RESTORE;
    for (unsigned i = 0; i < SLOTS; ++i)
        if (VLC.restored_line[i] != VLC.original[i])
            VLC.flags |= VLC_RESTORE;
    if (VLC.count != VLC.expected)
        VLC.flags |= VLC_START;
    accu_exact(r, VLC.flags, 0);
}

static const struct accu_parameter_range vlc_ranges[] = {
    {VLC_SCOPE, VLC_SCOPE, 1, "Observe VI line buffers under matched CPU pressure"},
};
static const struct accu_parameters vlc_parameters = {
    .ranges = vlc_ranges, .range_count = sizeof vlc_ranges / sizeof *vlc_ranges,
};
const struct accu_test_meta accu_meta_2717 = {.parameters = &vlc_parameters};
