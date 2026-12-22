#include "cpu/count_phase.h"
#include "vi_control_pair_layout.h"

enum {
    VCP_ID = 2454, VCP_MAGIC = 0x56435031, /* VCP1 */
    VCP_FULL = 1, VCP_PHASES = 6, VCP_MODES = 2,
    VCP_ORIGIN_OFFSET = 0x2000, VCP_FRONT_BYTES = 320 * 240 * 2,
    VCP_HORIZONTAL = 0x006c02ec, VCP_VERTICAL = 0x002501ff,
    VCP_GUARD = 0x287a46b5,
};
enum { VCP_NOP, VCP_CURRENT, VCP_CONTROL, VCP_WIDTH };
enum {
    VCP_BASE, VCP_A_CURRENT, VCP_A_CONTROL, VCP_A_WIDTH, VCP_B_CURRENT, VCP_B_CONTROL, VCP_B_WIDTH,
    VCP_CURRENT_CONTROL, VCP_CONTROL_CURRENT, VCP_CURRENT_CURRENT, VCP_CONTROL_CONTROL, VCP_SHAPES,
};
enum { VCP_ALIGNED, VCP_SHIFTED, VCP_CROSSING, VCP_BURST, VCP_FORMS };
enum { VCP_CELLS = 3 * VCP_SHAPES + 2 * (VCP_FORMS - 1), VCP_ROWS = PASSES * VCP_MODES * VCP_PHASES * VCP_CELLS };

static const uint8_t vcp_registers[VCP_SHAPES][2] = {
    {VCP_NOP, VCP_NOP}, {VCP_CURRENT, VCP_NOP}, {VCP_CONTROL, VCP_NOP}, {VCP_WIDTH, VCP_NOP},
    {VCP_NOP, VCP_CURRENT}, {VCP_NOP, VCP_CONTROL}, {VCP_NOP, VCP_WIDTH},
    {VCP_CURRENT, VCP_CONTROL}, {VCP_CONTROL, VCP_CURRENT}, {VCP_CURRENT, VCP_CURRENT}, {VCP_CONTROL, VCP_CONTROL},
};
static const unsigned vcp_gaps[] = {0, 1, 4};
static const unsigned vcp_compact_phases[] = {0, 3};

struct vcp_live {
    uint32_t close_address, cold, sink, phase;
    uint32_t pre_burst, stamp[6], values[2], edge[2], beam[2], tags[2], saved_tags[2];
};

struct vcp_row {
    uint32_t visit, mode, gap, shape, form, phase, cycles, flags;
    uint32_t ri_before, ri_after, store_errors, stored[4];
    struct vcp_live sample;
};

struct vcp_header {
    uint32_t magic, version, stride, complete, expected, flags, elapsed, full;
    uint32_t code, body, sink, origin, width, control, horizontal, vertical;
    uint32_t video[VCP_MODES][14];
};

struct vcp_packet {
    struct vcp_header head;
    struct vcp_row rows[VCP_ROWS];
};

#define VCP_LIVE (*(struct vcp_live *)ACCU_SCRATCH(cache_pressure_live))
#define VCP_PACKET (*(struct vcp_packet *)ACCU_SCRATCH(probe_packet))
#define VCP_CODE ACCU_SCRATCH(cache_pressure_code)
#define VCP_STORE (ACCU_SCRATCH_BASE + PRESS_SINK_OFFSET + 16)

_Static_assert(sizeof(struct vcp_live) == VCP_LIVE_BYTES && offsetof(struct vcp_live, stamp) == VCP_OPEN &&
               offsetof(struct vcp_live, beam) == VCP_BEAM && offsetof(struct vcp_live, tags) == VCP_TAGS &&
               offsetof(struct vcp_live, saved_tags) == VCP_SAVED_TAGS &&
               sizeof(struct vcp_row) == 144 && offsetof(struct vcp_packet, rows) == 176 &&
               sizeof(struct vcp_packet) <= ACCU_probe_packet_BYTES,
               "VCP1 worker and wire layout");
_Static_assert(VCP_RUN_BYTES <= VCP_BODY_SLOT &&
               VCP_BODY_SLOT + 32 + VCP_BODY_BYTES <= ACCU_cache_pressure_code_BYTES &&
               VCP_ORIGIN_OFFSET + VCP_FRONT_BYTES <= ACCU_cache_pressure_code_OFFSET &&
               VCP_STACK_TOP <= ACCU_cache_pressure_live_BYTES && VCP_STACK_TOP - 80 >= VCP_LIVE_BYTES &&
               PRESS_SINK_OFFSET >= PRESS_LIVE_OFFSET + ACCU_cache_pressure_live_BYTES &&
               !(VCP_STORE & 15) && PRESS_SINK_OFFSET + 48 <= ACCU_probe_packet_OFFSET,
               "VCP1 disjoint instruction image, frame, stack and store guards");

extern const uint32_t vcp_image[], vcp_adjacent[], vcp_gap_one[], vcp_gap_four[];
extern const uint32_t vcp_load_words[2][4], vcp_store_words[4];
static const uint32_t *const vcp_templates[] = {vcp_adjacent, vcp_gap_one, vcp_gap_four};

static void vcp_capture(struct accu_result *result)
{
    (void)result;
    struct vcp_packet *p = &VCP_PACKET;
    p->head.elapsed = TICKS_READ() - p->head.elapsed;
    accu_probe_capture(VCP_ID, p, offsetof(struct vcp_packet, rows) + p->head.complete * sizeof(struct vcp_row));
}

static bool vcp_video(struct vcp_header *head, unsigned mode)
{
    const uint32_t horizontal = mode ? head->horizontal : 0;
    const uint32_t vertical = mode ? head->vertical : EMPTY;
    if (!accu_vi_start_scanout(head->control, horizontal, vertical))
        return false;
    vi[3] = 1023;
    ack_vi();
    for (unsigned i = 0; i < 14; ++i)
        head->video[mode][i] = vi[i];
    return vi[0] == head->control && vi[1] == head->origin && vi[2] == head->width &&
           vi[7] == NTSC_H && vi[6] == NTSC_V && vi[9] == horizontal && vi[10] == vertical;
}

static uint32_t vcp_install(const struct vcp_row *row, unsigned gap_index)
{
    uint32_t image[VCP_BODY_BYTES / 4];
    memcpy(image, vcp_templates[gap_index], sizeof image);
    image[VCP_LW_SLOT / 4] = vcp_load_words[0][vcp_registers[row->shape][0]];
    image[VCP_LW_SLOT / 4 + row->gap + 1] = vcp_load_words[1][vcp_registers[row->shape][1]];
    if (row->form == VCP_BURST)
        memcpy(&image[VCP_STORE_SLOT / 4], vcp_store_words, sizeof vcp_store_words);
    const uintptr_t entry = (uintptr_t)VCP_CODE + VCP_BODY_SLOT +
                            (row->form == VCP_SHIFTED || row->form == VCP_CROSSING ? 16 : 0);
    accu_install_code((void *)entry, image, sizeof image);
    return entry;
}

static unsigned vcp_check(struct vcp_row *r)
{
    const struct vcp_live *s = &r->sample;
    unsigned bad = 0;
    if (!accu_count_phase_cycles(s->stamp, &r->cycles))
        bad |= BAD_SAMPLE;
    if (s->beam[0] < VCP_FIRST_LINE || s->beam[0] > VCP_LAST_LINE || s->beam[0] != s->beam[1] ||
        s->edge[1] - s->edge[0] > 128 || s->stamp[2] - s->edge[1] < VCP_AGE ||
        s->stamp[2] - s->edge[0] > VCP_AGE + 192)
        bad |= BAD_ANCHOR;

    const uint32_t expected[] = {VCP_MARKER, s->beam[0], VI_CONTROL, 320};
    for (unsigned i = 0; i < 2; ++i)
        if (s->values[i] != expected[vcp_registers[r->shape][i]])
            bad |= BAD_SAMPLE;
    const uint32_t target = ((s->close_address & 0x1ffff000u) >> 4) | 0x80;
    if ((s->tags[1] & 0xffffffc0u) != target ||
        (r->form == VCP_CROSSING ? (s->tags[0] & 0xc0) != 0 : (s->tags[0] & 0xffffffc0u) != target))
        bad |= BAD_SETUP;
    if (r->store_errors)
        bad |= BAD_SAMPLE;

    if (!(r->ri_before & VRC_REFRESH_ENABLE) || ((r->ri_before ^ r->ri_after) & ~0x10000u))
        bad |= BAD_SETUP;
    return bad;
}

static bool vcp_visit(struct vcp_row *r, uint32_t entry)
{
    uint32_t *const sink = (void *)(uintptr_t)(VCP_STORE - 16);
    for (unsigned i = 0; i < 12; ++i)
        sink[i] = VCP_GUARD;
    data_cache_hit_writeback_invalidate(sink, 48);
    VCP_LIVE = (struct vcp_live){
        .close_address = entry + VCP_LW_SLOT + (r->gap + 2) * 4,
        .cold = r->form == VCP_CROSSING, .sink = VCP_STORE | 0x20000000u, .phase = r->phase,
    };
    r->ri_before = *vrc_refresh;
    typedef unsigned (*worker)(struct vcp_live *, void *, uint32_t);

    if (((worker)VCP_CODE)(&VCP_LIVE, VCP_CODE, entry)) {
        r->flags = BAD_ANCHOR;
        return false;
    }
    r->sample = VCP_LIVE;
    r->ri_after = *vrc_refresh;
    const uint32_t *const backing = UncachedAddr(sink);
    for (unsigned i = 0; i < 12; ++i) {
        const uint32_t word = backing[i];

        const bool payload = i >= 4 && i < 8;
        r->store_errors += word != (payload && r->form == VCP_BURST ? VCP_STORE_DATA : VCP_GUARD);
        if (payload)
            r->stored[i - 4] = word;
    }
    r->flags = vcp_check(r);
    return true;
}

static bool vcp_cells(struct vcp_packet *p, unsigned visit, unsigned mode, unsigned phases)
{
    for (unsigned i = 0; i < VCP_CELLS; ++i) {
        const unsigned cell = visit ? VCP_CELLS - 1 - i : i;
        const bool ordinary = cell < 3 * VCP_SHAPES;
        const unsigned extra = ordinary ? 0 : cell - 3 * VCP_SHAPES;
        const unsigned gap_index = ordinary ? cell / VCP_SHAPES : 0;
        const struct vcp_row initial = {
            .visit = visit, .mode = mode, .gap = vcp_gaps[gap_index],
            .shape = ordinary ? cell % VCP_SHAPES : extra % 2 ? VCP_CURRENT_CONTROL : VCP_BASE,
            .form = ordinary ? VCP_ALIGNED : VCP_SHIFTED + extra / 2,
        };

        const uint32_t entry = vcp_install(&initial, gap_index);
        for (unsigned j = 0; j < phases; ++j) {
            const unsigned phase = visit ? phases - 1 - j : j;
            struct vcp_row *r = &p->rows[p->head.complete++];
            *r = initial;
            r->phase = p->head.full ? phase : vcp_compact_phases[phase];
            const bool ran = vcp_visit(r, entry);
            p->head.flags |= r->flags;
            if (!ran)
                return false;
        }
    }
    return true;
}

static void vcp_score_window(struct accu_result *result, const struct vcp_row *r)
{
    const bool pair = r->shape >= VCP_CURRENT_CONTROL;
    const int gap = r->gap;
    int low = 4 + gap;
    int high = low;
    if (pair) {
        low = 46 + gap;
        high = 47 + gap + (gap != 0);
    } else if (r->shape != VCP_BASE) {
        low = 25 + gap;
        high = 26 + gap;
    }

    if (r->form == VCP_CROSSING) {
        low += (r->mode ? 50 : 43) + pair;
        high += r->mode ? 51 : 44;
    } else if (r->form == VCP_BURST && pair) {
        low = 101;
        high = 102;
    }
    accu_timing_check(result, r->cycles, low, high);
}

static unsigned vcp_open_phase(const struct vcp_live *sample)
{
    const uint32_t *s = sample->stamp;
    return (2 * (s[2] % 3) + s[1] - s[0] - 1) % VCP_PHASES;
}

/* Compare the change in return time within each pair. The remaining difference
 * measures how the first access affects the second. */
static bool vcp_score_interaction(struct accu_result *result, const struct vcp_row *const arms[], unsigned both)
{
    static const uint8_t singles[][2] = {
        {VCP_A_CURRENT, VCP_B_CONTROL}, {VCP_A_CONTROL, VCP_B_CURRENT},
        {VCP_A_CURRENT, VCP_B_CURRENT}, {VCP_A_CONTROL, VCP_B_CONTROL},
    };
    const uint8_t *slots = singles[both - VCP_CURRENT_CONTROL];
    const struct vcp_row *const quartet[] = {arms[VCP_BASE], arms[slots[0]], arms[slots[1]], arms[both]};
    uint32_t lo = 0, hi = UINT32_MAX;

    for (unsigned i = 0; i < 4; ++i) {
        if (!quartet[i])
            return false;
        const struct vcp_live *s = &quartet[i]->sample;
        const uint32_t left = s->stamp[2] - s->edge[1], right = s->stamp[2] - s->edge[0];
        if (left > lo)
            lo = left;
        if (right < hi)
            hi = right;
    }

    if (lo > hi)
        return false;
    const int32_t interaction = (int32_t)quartet[3]->cycles - (int32_t)quartet[1]->cycles -
                                (int32_t)quartet[2]->cycles + (int32_t)quartet[0]->cycles;
    accu_timing_check(result, interaction, 0, quartet[3]->gap != 0);
    return true;
}

/* All measurement rows are retained before grading. The grader's frame
 * and timing helpers cannot influence the copied worker's cache state. */
static __attribute__((noinline)) void vcp_score(struct accu_result *result, struct vcp_packet *p, unsigned phases)
{
    if (!p->head.flags && p->head.complete != p->head.expected)
        p->head.flags = BAD_SETUP;
    if (p->head.flags) {
        accu_exact(result, p->head.flags, 0);
        return;
    }
    accu_exact(result, 0, 0);

    for (unsigned start = 0; start < p->head.complete; start += VCP_CELLS * phases) {
        const struct vcp_row *arms[3][VCP_PHASES][VCP_SHAPES] = {0};
        for (unsigned i = 0; i < VCP_CELLS * phases; ++i) {
            const struct vcp_row *r = &p->rows[start + i];
            vcp_score_window(result, r);
            if (r->form != VCP_ALIGNED)
                continue;
            const unsigned gap = r->gap == 4 ? 2 : r->gap;
            const unsigned phase = vcp_open_phase(&r->sample);
            if (arms[gap][phase][r->shape])
                p->head.flags |= BAD_FIT;
            arms[gap][phase][r->shape] = r;
        }

        for (unsigned gap = 0; gap < 3; ++gap) {
            unsigned matched = 0;
            for (unsigned phase = 0; phase < VCP_PHASES; ++phase)
                for (unsigned both = VCP_CURRENT_CONTROL; both < VCP_SHAPES; ++both)
                    matched += vcp_score_interaction(result, arms[gap][phase], both);
            if (matched != phases * (VCP_SHAPES - VCP_CURRENT_CONTROL))
                p->head.flags |= BAD_FIT;
        }
    }

    if (p->head.flags)
        accu_exact(result, p->head.flags, 0);
}

static void vcp_test(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    const bool full = accu_test_argument() == VCP_FULL;
    const unsigned phases = full ? VCP_PHASES : sizeof vcp_compact_phases / sizeof *vcp_compact_phases;
    struct vcp_packet *p = &VCP_PACKET;
    p->head = (struct vcp_header){
        .magic = VCP_MAGIC, .version = 1, .stride = sizeof(struct vcp_row),
        .expected = PASSES * VCP_MODES * phases * VCP_CELLS, .elapsed = TICKS_READ(), .full = full,
        .code = (uintptr_t)VCP_CODE, .body = (uintptr_t)VCP_CODE + VCP_BODY_SLOT + VCP_BODY_OPEN,
        .sink = VCP_STORE & 0x1fffffffu, .origin = (ACCU_SCRATCH_BASE + VCP_ORIGIN_OFFSET) & 0x1fffffffu,
        .width = 320, .control = VI_CONTROL, .horizontal = VCP_HORIZONTAL, .vertical = VCP_VERTICAL,
    };

    if (!quiet()) {
        p->head.flags = BAD_SETUP;
        goto finish;
    }
    C0_WRITE_STATUS(C0_STATUS() & ~INTERRUPT_MASK);
    accu_probe_save_video();
    accu_on_cleanup(accu_probe_restore_video);
    accu_after_cleanup(vcp_capture);
    if (!video()) {
        p->head.flags = BAD_SETUP;
        goto finish;
    }
    uint16_t *const frame = (void *)(uintptr_t)(p->head.origin | 0x80000000u);

    memset(frame, 0, VCP_FRONT_BYTES);
    data_cache_hit_writeback_invalidate(frame, VCP_FRONT_BYTES);
    vi[1] = p->head.origin;
    accu_install_code(VCP_CODE, vcp_image, VCP_RUN_BYTES);
    for (unsigned visit = 0; visit < PASSES; ++visit)
        for (unsigned m = 0; m < VCP_MODES; ++m) {
            const unsigned mode = visit ? VCP_MODES - 1 - m : m;
            if (!vcp_video(&p->head, mode)) {
                p->head.flags |= BAD_SETUP;
                goto finish;
            }
            if (!vcp_cells(p, visit, mode, phases))
                goto finish;
        }

    if (!quiet() || vi[3] != 1023)
        p->head.flags |= BAD_SETUP;
finish:
    vcp_score(result, p, phases);
}

static const struct accu_parameter_range vcp_ranges[] = {
    {VCP_FULL, VCP_FULL, 1, "All six CPU issue phases"},
};
static const struct accu_parameters vcp_parameters = {.ranges = vcp_ranges, .range_count = 1};
const struct accu_test_meta accu_meta_2454 = {.parameters = &vcp_parameters};
