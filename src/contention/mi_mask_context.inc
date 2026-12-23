#include "mi_mask_context_layout.h"
#include "rdp/rdp_test.h"

enum {
    MIM_ID = 2458, MIM_MAGIC = 0x4d494d31, /* MIM1 */
    MIM_FULL = 1, MIM_GUARDED = 2, MIM_COMPARE = 8, MIM_MODES = 2,
    MIM_OPEN_BIAS = 2,
    MIM_GUARD = 0x749d6b3e, MIM_SET_VI = 0x80, MIM_CLEAR_VI = 0x40,
};
enum { MIM_NONE, MIM_VERSION, MIM_INTR, MIM_MASK };
enum { MIM_INDEPENDENT, MIM_NEXT_USE, MIM_CONTEXT, MIM_CONTEXT_FREE, MIM_SECOND };
enum {
    MIM_BASE, MIM_VERSION_FREE, MIM_INTR_FREE, MIM_MASK_FREE,
    MIM_BASE_USE, MIM_VERSION_USE, MIM_INTR_USE, MIM_MASK_USE,
    MIM_CONTEXT_BASE, MIM_MASK_CONTEXT_FREE, MIM_MASK_CONTEXT,
    MIM_ZERO, MIM_ZERO_MASK, MIM_ZERO_MASK_USE, MIM_SECOND_MASK, MIM_PAIR_MASK, MIM_CELLS,
};
enum { MIM_ROWS = PASSES * MIM_MODES * MIM_CELLS * VCP_PHASES };
enum {
    MIM_OP_USE = 4, MIM_OP_ZERO, MIM_OP_BRANCH, MIM_OP_FALLTHROUGH = 8,
    MIM_OP_SW_LOADED, MIM_OP_SW_FREE, MIM_OP_SECOND,
};

struct mim_recipe { uint8_t first, kind; bool posted; };

static const struct mim_recipe mim_recipes[MIM_CELLS] = {
    [MIM_BASE] = {MIM_NONE, MIM_INDEPENDENT},
    [MIM_VERSION_FREE] = {MIM_VERSION, MIM_INDEPENDENT},
    [MIM_INTR_FREE] = {MIM_INTR, MIM_INDEPENDENT},
    [MIM_MASK_FREE] = {MIM_MASK, MIM_INDEPENDENT},
    [MIM_BASE_USE] = {MIM_NONE, MIM_NEXT_USE},
    [MIM_VERSION_USE] = {MIM_VERSION, MIM_NEXT_USE},
    [MIM_INTR_USE] = {MIM_INTR, MIM_NEXT_USE},
    [MIM_MASK_USE] = {MIM_MASK, MIM_NEXT_USE},
    [MIM_CONTEXT_BASE] = {MIM_NONE, MIM_CONTEXT},
    [MIM_MASK_CONTEXT_FREE] = {MIM_MASK, MIM_CONTEXT_FREE},
    [MIM_MASK_CONTEXT] = {MIM_MASK, MIM_CONTEXT},
    [MIM_ZERO] = {MIM_NONE, MIM_INDEPENDENT, true},
    [MIM_ZERO_MASK] = {MIM_MASK, MIM_INDEPENDENT, true},
    [MIM_ZERO_MASK_USE] = {MIM_MASK, MIM_NEXT_USE, true},
    [MIM_SECOND_MASK] = {MIM_NONE, MIM_SECOND},
    [MIM_PAIR_MASK] = {MIM_MASK, MIM_SECOND},
};

struct mim_live {
    struct vcp_live clock;
    uint32_t data_tags[2], context_word, backing_word;
};

struct mim_state {
    uint32_t mi, mask, cause, ri;
};

struct mim_row {
    uint32_t visit, mode, cell, phase, cycles, flags;
    struct mim_state before, after;
    uint32_t backing_before, backing_after, guards;
    struct mim_live sample;
};

struct mim_gate {
    uint32_t lo, hi, mi, cause, beam;
};

struct mim_header {
    uint32_t magic, version, stride, complete, expected, flags, elapsed, profile;
    uint32_t code, open, load, branch, sink;
    uint32_t revision, mask_saved, mask_live, mask_restored;
    uint32_t control, width, horizontal, vertical, status, compare;
    struct mim_gate gate[PASSES][MIM_MODES];
};

struct mim_packet {
    struct mim_header head;
    struct mim_row rows[MIM_ROWS];
    uint32_t phase_origin;
};

#define MIM_LIVE (*(struct mim_live *)ACCU_SCRATCH(cache_pressure_live))
#define MIM_PACKET (*(struct mim_packet *)ACCU_SCRATCH(probe_packet))
#define MIM_ENTRY ((uintptr_t)VCP_CODE + VCP_BODY_SLOT)
#define MIM_SINK ((uint32_t *)(uintptr_t)VCP_STORE)

_Static_assert(offsetof(struct mim_live, data_tags) == MIM_DATA_TAGS &&
               offsetof(struct mim_live, context_word) == MIM_CONTEXT_WORD &&
               offsetof(struct mim_live, backing_word) == MIM_BACKING_WORD &&
               sizeof(struct mim_live) <= VCP_STACK_TOP - 80 &&
               sizeof(struct mim_row) == 168 && sizeof(struct mim_header) == 172 &&
               sizeof(struct mim_packet) <= ACCU_probe_packet_BYTES,
               "MIM1 shares the VCP1 sampler and owns its wire layout");
_Static_assert((PRESS_LIVE_OFFSET & 0x1fff) + VCP_STACK_TOP <= (PRESS_SINK_OFFSET & 0x1fff),
               "The MIM1 stack and context use disjoint D-cache indices");

extern const uint32_t mim_image[], mim_body[], mim_opcodes[];
static volatile const uint32_t *const mim_version = (void *)0xa4300004u;

static void mim_install(unsigned cell)
{
    uint32_t image[VCP_BODY_BYTES / 4];
    memcpy(image, mim_body, sizeof image);
    const struct mim_recipe *const r = &mim_recipes[cell];
    uint32_t *const slots = image + VCP_BODY_OPEN / 4;
    if (r->posted)
        slots[1] = mim_opcodes[MIM_OP_ZERO];
    slots[2] = mim_opcodes[r->first];

    if (r->kind == MIM_CONTEXT || r->kind == MIM_CONTEXT_FREE) {
        slots[3] = mim_opcodes[MIM_OP_BRANCH];
        slots[4] = mim_opcodes[r->kind == MIM_CONTEXT ? MIM_OP_SW_LOADED : MIM_OP_SW_FREE];
        slots[5] = mim_opcodes[MIM_OP_FALLTHROUGH];
    } else if (r->kind == MIM_NEXT_USE) {
        slots[3] = mim_opcodes[MIM_OP_USE];
    } else if (r->kind == MIM_SECOND) {
        slots[3] = mim_opcodes[MIM_OP_SECOND];
    }
    accu_install_code((void *)MIM_ENTRY, image, sizeof image);
}

static bool mim_irq_mode(struct mim_gate *g, unsigned mode)
{
    vi[3] = mode ? MIM_COMPARE : 1023;
    ack_vi();
    const uint32_t start = TICKS_READ();
    do {
        g->lo = TICKS_READ();
        g->mi = *pending;
        g->hi = TICKS_READ();

        if (!!(g->mi & MI_VI) == !!mode) {
            g->cause = cause();
            g->beam = vi[4];
            return true;
        }
    } while (TICKS_READ() - start < TICKS_FROM_MS(40));
    return false;
}

static struct mim_state mim_snapshot(void)
{
    const uint32_t raw = *pending;
    const uint32_t enabled = *mask;
    const uint32_t cp0 = cause();
    return (struct mim_state){raw, enabled, cp0, *vrc_refresh};
}

static unsigned mim_inspect(struct mim_row *r, const struct mim_header *h)
{
    const struct mim_recipe *const recipe = &mim_recipes[r->cell];
    const struct vcp_live *const s = &r->sample.clock;
    unsigned flags = 0;
    if (!accu_count_phase_cycles(s->stamp, &r->cycles))
        flags |= BAD_SAMPLE;
    const uint32_t age = s->stamp[2] - s->edge[1];
    if (s->beam[0] < MIM_FIRST_LINE || s->beam[0] > MIM_LAST_LINE ||
        s->beam[0] != s->beam[1] || s->edge[1] - s->edge[0] > 128 ||
        age < VCP_AGE || age > VCP_AGE + 128)
        flags |= BAD_ANCHOR;

    if (r->before.mask != h->mask_live || r->after.mask != h->mask_live ||
        r->before.mi != r->after.mi || !!(r->after.mi & MI_VI) != !!r->mode ||
        !!(r->before.cause & IP2) != !!(r->before.mi & r->before.mask) ||
        !!(r->after.cause & IP2) != !!(r->after.mi & r->after.mask))
        flags |= BAD_IRQ;
    if (!(r->before.ri & VRC_REFRESH_ENABLE) || ((r->before.ri ^ r->after.ri) & ~0x10000u))
        flags |= BAD_SETUP;

    const uint32_t first[] = {VCP_MARKER, h->revision, r->after.mi, h->mask_live};
    const uint32_t word = first[recipe->first];
    const bool context = recipe->kind == MIM_CONTEXT || recipe->kind == MIM_CONTEXT_FREE;
    const uint32_t used = context ? VCP_MARKER : recipe->kind == MIM_SECOND ? h->mask_live :
                          recipe->kind == MIM_NEXT_USE ? word : VCP_STORE_DATA;
    const uint32_t stored = !context ? MIM_GUARD : recipe->kind == MIM_CONTEXT ? word : VCP_STORE_DATA;
    if (s->values[0] != word || s->values[1] != used || r->sample.context_word != stored ||
        r->sample.backing_word != MIM_GUARD || r->backing_after != stored || r->guards)
        flags |= BAD_SAMPLE;

    const uint32_t i_tag = ((s->close_address & 0x1ffff000u) >> 4) | 0x80;
    /* The index-load tag has the same valid encoding on either side
       of this SW. The cached and pre-writeback backing words witness
       the dirty store separately. See the indexed maintenance scope. */
    const uint32_t d_tag = ((h->sink & 0x1ffff000u) >> 4) | 0xc0;
    const uint32_t tag_bits = 0xffffffc0u;
    if ((s->tags[0] & tag_bits) != i_tag || (s->tags[1] & tag_bits) != i_tag ||
        (r->sample.data_tags[0] & tag_bits) != d_tag || (r->sample.data_tags[1] & tag_bits) != d_tag)
        flags |= BAD_SETUP;
    return flags;
}

static unsigned mim_open_phase(const struct mim_packet *p, const struct mim_row *r)
{
    const struct vcp_live *const s = &r->sample.clock;
    const unsigned raw = vcp_open_phase(s);
    if (p->head.profile != MIM_GUARDED)
        return raw;
    return accu_count_phase_relative(accu_count_phase_unwrap(raw, s->stamp[2], p->phase_origin),
                                      p->phase_origin);
}

static bool mim_visit(struct mim_row *r, const struct mim_packet *p)
{
    uint32_t *const sink = MIM_SINK;
    for (int i = -4; i < 8; ++i)
        sink[i] = MIM_GUARD;
    data_cache_hit_writeback_invalidate(sink - 4, 48);
    unsigned requested = r->phase;
    if (p->head.profile == MIM_GUARDED) {
        /* The shared gate's Count calculation precedes MIM's warm body
           by two clocks modulo six. Convert before the leaf warms its
           resident state, with room for its bounded VI poll before wrap. */
        uint32_t now;
        do {
            now = TICKS_READ();
        } while (now > UINT32_MAX - 0x200000u);
        requested = (requested + VCP_PHASES - MIM_OPEN_BIAS + 2 * (p->phase_origin % 3) +
                     4 * (now < p->phase_origin)) % VCP_PHASES;
    }
    MIM_LIVE = (struct mim_live){.clock = {
        .close_address = MIM_ENTRY + VCP_BODY_OPEN + 24, .sink = (uintptr_t)sink, .phase = requested,
    }};
    r->before = mim_snapshot();
    typedef unsigned (*worker)(struct mim_live *, void *, uintptr_t);

    if (((worker)VCP_CODE)(&MIM_LIVE, VCP_CODE, MIM_ENTRY)) {
        r->flags = BAD_ANCHOR;
        return false;
    }
    r->sample = MIM_LIVE;
    r->after = mim_snapshot();
    const volatile uint32_t *const backing = UncachedAddr(sink);
    r->backing_before = backing[0];
    data_cache_hit_writeback_invalidate(sink, 16);
    r->backing_after = backing[0];

    for (int i = -4; i < 8; ++i)
        r->guards += i != 0 && backing[i] != MIM_GUARD;
    r->flags = mim_inspect(r, &p->head);
    if (p->head.profile == MIM_GUARDED && mim_open_phase(p, r) != r->phase)
        r->flags |= BAD_ANCHOR;
    return true;
}

static bool mim_collect(struct mim_packet *p, unsigned phases)
{
    for (unsigned visit = 0; visit < PASSES; ++visit)
        for (unsigned m = 0; m < MIM_MODES; ++m) {
            const unsigned mode = visit ? MIM_MODES - 1 - m : m;
            if (!mim_irq_mode(&p->head.gate[visit][mode], mode)) {
                p->head.flags |= BAD_IRQ;
                return false;
            }
            for (unsigned i = 0; i < MIM_CELLS; ++i) {
                const unsigned cell = visit ? MIM_CELLS - 1 - i : i;
                mim_install(cell);
                for (unsigned j = 0; j < phases; ++j) {
                    const unsigned phase = visit ? phases - 1 - j : j;
                    struct mim_row *const r = &p->rows[p->head.complete++];
                    *r = (struct mim_row){.visit = visit, .mode = mode, .cell = cell,
                        .phase = p->head.profile ? phase : vcp_compact_phases[phase]};
                    const bool ran = mim_visit(r, p);
                    p->head.flags |= r->flags;
                    if (!ran)
                        return false;
                }
            }
        }
    return true;
}

static void mim_cleanup(void)
{
    vi[3] = 1023;
    ack_vi();
    *mask = MIM_PACKET.head.mask_saved & MI_VI ? MIM_SET_VI : MIM_CLEAR_VI;
    __asm__ volatile("sync" ::: "memory");
    MIM_PACKET.head.mask_restored = *mask;
    accu_probe_restore_video();
}

static void mim_export(struct accu_result *result)
{
    struct mim_packet *p = &MIM_PACKET;
    if (p->head.mask_restored != p->head.mask_saved) {
        p->head.flags |= BAD_RESTORE;
        accu_exact(result, p->head.flags, 0);
    }
    p->head.elapsed = TICKS_READ() - p->head.elapsed;
    size_t bytes = offsetof(struct mim_packet, rows) + p->head.complete * sizeof(struct mim_row);
    if (p->head.profile == MIM_GUARDED) {
        /* The v2 origin follows the last captured row, including on failure. */
        const uint32_t origin = p->phase_origin;
        memcpy((uint8_t *)p + bytes, &origin, sizeof origin);
        bytes += sizeof origin;
    }
    accu_probe_capture(MIM_ID, p, bytes);
}

struct mim_contrast {
    uint8_t cell[4];
    int8_t low, high;
    bool quartet;
};

/* Hardware ranges are in CPU clocks. The no-load and register-only
   scaffolds account for the different taken branch position. */
static const uint8_t mim_bands[MIM_CELLS][2] = {
    {6, 6}, {16, 17}, {16, 17}, {16, 17},
    {6, 6}, {17, 18}, {17, 18}, {17, 18},
    {5, 5}, {15, 16}, {15, 16}, {6, 6},
    {17, 18}, {18, 19}, {16, 17}, {27, 28},
};

/* The DPC reference resolves the three CPU clocks in two RCP clocks.
   Both halves of the six-phase wheel have these calibrated timings. */
static const uint8_t mim_guarded_cycles[MIM_CELLS][3] = {
    [MIM_MASK_FREE] = {16, 17, 17},
    [MIM_SECOND_MASK] = {17, 17, 16},
    [MIM_PAIR_MASK] = {27, 28, 28},
};

static const struct mim_contrast mim_contrasts[] = {
    {{MIM_VERSION_FREE, MIM_BASE}, 10, 11},
    {{MIM_INTR_FREE, MIM_BASE}, 10, 11},
    {{MIM_MASK_FREE, MIM_BASE}, 10, 11},
    {{MIM_MASK_FREE, MIM_VERSION_FREE}, 0, 0},
    {{MIM_MASK_FREE, MIM_INTR_FREE}, 0, 0},
    {{MIM_VERSION_USE, MIM_VERSION_FREE, MIM_BASE_USE, MIM_BASE}, 1, 1, true},
    {{MIM_INTR_USE, MIM_INTR_FREE, MIM_BASE_USE, MIM_BASE}, 1, 1, true},
    {{MIM_MASK_USE, MIM_MASK_FREE, MIM_BASE_USE, MIM_BASE}, 1, 1, true},
    {{MIM_MASK_CONTEXT, MIM_CONTEXT_BASE}, 10, 11},
    {{MIM_MASK_CONTEXT, MIM_MASK_CONTEXT_FREE}, 0, 0},
    {{MIM_ZERO, MIM_BASE}, 0, 0},
    {{MIM_ZERO_MASK, MIM_MASK_FREE}, 0, 2},
    {{MIM_ZERO_MASK_USE, MIM_MASK_USE}, 0, 2},
    {{MIM_ZERO_MASK, MIM_ZERO, MIM_MASK_FREE, MIM_BASE}, 0, 2, true},
    {{MIM_PAIR_MASK, MIM_SECOND_MASK, MIM_MASK_FREE, MIM_BASE}, 0, 1, true},
};

/* Compare the same MI mask read in two instruction contexts. Subtract the paired
 * control at the same phase so a shift in the surrounding instructions does not
 * look like a change in register latency. */
static bool mim_score_contrast(struct accu_result *result, const struct mim_row *const slots[],
                                const struct mim_contrast *c)
{

    /* Two cells give A minus B. Four cells subtract the same difference in a
     * second context, cancelling any cost common to both contexts. */
    static const int8_t signs[] = {1, -1, -1, 1};
    uint32_t lo = 0, hi = UINT32_MAX;
    int32_t delta = 0;
    for (unsigned i = 0; i < (c->quartet ? 4u : 2u); ++i) {
        const struct mim_row *const r = slots[c->cell[i]];
        if (!r)
            return false;
        const struct vcp_live *const s = &r->sample.clock;

        /* Each edge lies between two reads. Intersect the resulting launch-age
         * ranges across all cells so every term in the difference can refer to
         * the same phase. */
        const uint32_t left = s->stamp[2] - s->edge[1], right = s->stamp[2] - s->edge[0];
        if (left > lo)
            lo = left;
        if (right < hi)
            hi = right;
        delta += signs[i] * (int32_t)r->cycles;
    }
    if (lo > hi)
        return false;

    accu_timing_check(result, delta, c->low, c->high);
    return true;
}

static __attribute__((noinline)) void mim_score(struct accu_result *result, struct mim_packet *p, unsigned phases)
{
    const unsigned group = MIM_MODES * MIM_CELLS * phases;
    static const struct mim_contrast pending = {{1, 0}, 0, 0};
    if (p->head.flags) {
        accu_exact(result, p->head.flags, 0);
        return;
    }
    accu_exact(result, 0, 0);

    for (unsigned start = 0; start < p->head.complete; start += group) {
        const struct mim_row *slots[MIM_MODES][VCP_PHASES][MIM_CELLS] = {0};
        for (unsigned i = 0; i < group; ++i) {
            const struct mim_row *const r = &p->rows[start + i];
            const unsigned phase = mim_open_phase(p, r);
            if (slots[r->mode][phase][r->cell])
                p->head.flags |= BAD_FIT;
            slots[r->mode][phase][r->cell] = r;
            const unsigned exact = p->head.profile == MIM_GUARDED ?
                                   mim_guarded_cycles[r->cell][phase % 3] : 0;
            accu_timing_check(result, r->cycles, exact ? exact : mim_bands[r->cell][0],
                                                exact ? exact : mim_bands[r->cell][1]);
        }

        for (unsigned mode = 0; mode < MIM_MODES; ++mode)
            for (unsigned i = 0; i < sizeof mim_contrasts / sizeof *mim_contrasts; ++i) {
                unsigned matches = 0;
                for (unsigned phase = 0; phase < VCP_PHASES; ++phase)
                    matches += mim_score_contrast(result, slots[mode][phase], &mim_contrasts[i]);
                if (matches != phases)
                    p->head.flags |= BAD_FIT;
            }
        for (unsigned cell = 0; cell < MIM_CELLS; ++cell) {
            unsigned matches = 0;
            for (unsigned phase = 0; phase < VCP_PHASES; ++phase) {
                const struct mim_row *const pair[] = {slots[0][phase][cell], slots[1][phase][cell]};
                matches += mim_score_contrast(result, pair, &pending);
            }
            if (matches != phases)
                p->head.flags |= BAD_FIT;
        }
    }

    if (p->head.flags)
        accu_exact(result, p->head.flags, 0);
}

static void mim_test(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    const unsigned profile = accu_test_argument();
    const bool guarded = profile == MIM_GUARDED;
    const unsigned phases = profile ? VCP_PHASES : sizeof vcp_compact_phases / sizeof *vcp_compact_phases;
    struct mim_packet *p = &MIM_PACKET;
    p->head = (struct mim_header){
        .magic = MIM_MAGIC, .version = guarded ? 2 : 1, .stride = sizeof(struct mim_row),
        .expected = PASSES * MIM_MODES * phases * MIM_CELLS, .elapsed = TICKS_READ(), .profile = profile,
        .code = (uintptr_t)VCP_CODE, .open = MIM_ENTRY + VCP_BODY_OPEN,
        .load = MIM_ENTRY + VCP_BODY_OPEN + 8, .branch = MIM_ENTRY + VCP_BODY_OPEN + 12,
        .sink = PhysicalAddr(MIM_SINK), .revision = *mim_version, .mask_saved = *mask, .compare = MIM_COMPARE,
    };

    if (!quiet()) {
        accu_exact(result, BAD_SETUP, 0);
        return;
    }
    C0_WRITE_STATUS(C0_STATUS() & ~INTERRUPT_MASK);
    p->head.status = C0_STATUS();
    accu_probe_save_video();
    accu_on_cleanup(mim_cleanup);
    accu_after_cleanup(mim_export);
    p->phase_origin = 0;
    if (guarded && (!accu_probe_quiet_ntsc_video() || !accu_rdp_entry_phase(&p->phase_origin))) {
        p->head.flags = BAD_ANCHOR;
        accu_exact(result, p->head.flags, 0);
        return;
    }
    *mask = MIM_SET_VI;
    __asm__ volatile("sync" ::: "memory");
    p->head.mask_live = *mask;

    if (!video() || p->head.mask_live != (p->head.mask_saved | MI_VI)) {
        p->head.flags = BAD_SETUP;
    } else {
        vi[1] = (ACCU_SCRATCH_BASE + VCP_ORIGIN_OFFSET) & 0x1fffffffu;
        p->head.control = vi[0];
        p->head.width = vi[2];
        p->head.horizontal = vi[9];
        p->head.vertical = vi[10];
        accu_install_code(VCP_CODE, mim_image, VCP_RUN_BYTES);
        (void)mim_collect(p, phases);

        if (!quiet() || p->head.complete != p->head.expected ||
            vi[9] != p->head.horizontal || vi[10] != p->head.vertical)
            p->head.flags |= BAD_SETUP;
    }
    mim_score(result, p, phases);
}

static const struct accu_parameter_range mim_ranges[] = {
    {MIM_FULL, MIM_FULL, 1, "All six CPU issue phases"},
    {MIM_GUARDED, MIM_GUARDED, 1, "All six DPC-referenced CPU issue phases"},
};
static const struct accu_parameters mim_parameters = {
    .ranges = mim_ranges, .range_count = sizeof mim_ranges / sizeof *mim_ranges,
};
const struct accu_test_meta accu_meta_2458 = {.parameters = &mim_parameters};
