/* Quiet store-allocation companion to DLR1. */
enum {
    DSA_ID = 4143, DSA_MAGIC = 0x44534131, /* DSA1 */
    DSA_LINES = 8, DSA_AGE = 512, DSA_CUTS = 3, DSA_TIMING = 256,
};
enum { DSA_LOW, DSA_HIGH, DSA_WORD, DSA_ONE, DSA_GAP, DSA_LEAD, DSA_USE };

static const struct dsa_shape {
    uint8_t kind, lines;
} dsa_shapes[] = {
    {DSA_LOW, 1}, {DSA_LOW, 2}, {DSA_LOW, 4}, {DSA_LOW, 6},
    {DSA_HIGH, 1}, {DSA_HIGH, 2}, {DSA_HIGH, 4}, {DSA_HIGH, 6},
    {DSA_WORD, 1}, {DSA_WORD, 2}, {DSA_WORD, 4}, {DSA_WORD, 6},
    {DSA_ONE, 1}, {DSA_ONE, 2}, {DSA_ONE, 4}, {DSA_ONE, 6},
    {DSA_GAP, 6}, {DSA_LEAD, 6}, {DSA_USE, 1},
};

enum {
    DSA_SHAPES = sizeof dsa_shapes / sizeof *dsa_shapes,
    DSA_ARMS = DSA_SHAPES * DLR_STATES * DLR_PLACEMENTS,
    DSA_ROWS = DSA_ARMS * DLR_PHASES,
};
#define DSA_ARM(shape, state, placement) (((shape) * DLR_PLACEMENTS + (placement)) * DLR_STATES + (state))
static const uint8_t dsa_default[] = {
    DSA_ARM(0, DLR_CLEAN, 0), DSA_ARM(0, DLR_DIRTY, 0),
    DSA_ARM(3, DLR_HOT, 0), DSA_ARM(3, DLR_CLEAN, 0), DSA_ARM(3, DLR_DIRTY, 0),
    DSA_ARM(3, DLR_DIRTY, 1), DSA_ARM(7, DLR_DIRTY, 0), DSA_ARM(11, DLR_DIRTY, 0),
    DSA_ARM(16, DLR_DIRTY, 0), DSA_ARM(17, DLR_DIRTY, 0),
    DSA_ARM(12, DLR_DIRTY, 0), DSA_ARM(18, DLR_DIRTY, 0),
};
#undef DSA_ARM

struct dsa_row {
    uint32_t arm, phase, flags, busy;
    uint32_t stamp[6], ri[6], beam[2], pre[DSA_LINES], post[DSA_LINES];
    uint32_t tail_pre, tail_post, primer, lines, victim_first, victim_last;
    uint64_t value;
};
struct dsa_packet {
    uint32_t magic, version, complete, expected, flags, stride, profile, elapsed;
    uint32_t runner, body, frame, tail, victim[DLR_PLACEMENTS], primer, origin;
    uint32_t vi[4];
    struct dsa_row rows[DSA_ROWS];
};
struct dsa_op {
    uint8_t offset, bytes, source;
};

#define DSA_PACKET (*(struct dsa_packet *)ACCU_SCRATCH(probe_packet))
extern const uint32_t dsa_image[], dsa_end[], dsa_body[], dsa_close[], dsa_report[];
_Static_assert(DSA_LINES <= DLR_SLOTS && 2 * 6 + 1 <= DLR_SLOTS * 2 &&
    DLR_FRAME + 16 * (DSA_LINES + 1) < DLR_TAIL &&
    sizeof(struct dsa_row) == 168 && offsetof(struct dsa_packet, rows) == 80 &&
    sizeof DSA_PACKET <= ACCU_probe_packet_BYTES, "DSA1 inputs, samples and packet");

/* Keep each first-store PC and the line cadence fixed within the matched
   controls. Swap the halves in the high-first arm so both store orders
   write the same bytes. The lead control crosses a skipped index. */
static unsigned dsa_ops(struct dsa_op ops[DLR_SLOTS], const struct dsa_shape *shape)
{
    const bool gap = shape->kind == DSA_GAP || shape->kind == DSA_LEAD;
    unsigned count = 0;
    if (gap)
        ops[count++] = (struct dsa_op){4, shape->kind == DSA_LEAD ? 4 : 0, 0};
    for (unsigned i = 0; i < shape->lines; ++i) {
        const unsigned line = i + gap + (gap && i >= 2);
        const unsigned first = gap || shape->kind == DSA_HIGH;
        const unsigned width = shape->kind == DSA_WORD ? 4 : 8;
        const bool single = shape->kind == DSA_ONE || shape->kind == DSA_USE;
        ops[count++] = (struct dsa_op){16 * line + 8 * first, width, first};
        ops[count++] = (struct dsa_op){16 * line + 8 * (first ^ 1), single ? 0 : width, first ^ 1};
    }
    return count;
}

static void dsa_install(const struct dsa_op *ops, unsigned count, bool dependent)
{
    uint32_t image[ACCU_refresh_field_code_BYTES / 4];
    const size_t bytes = 4 * (dsa_end - dsa_image);
    memcpy(image, dsa_image, bytes);
    uint32_t *const body = image + (dsa_body - dsa_image);
    for (unsigned i = 0; i < count; ++i)
        body[i] = ops[i].bytes ? memory_instruction(ops[i].bytes == 8 ? 0x3f : 0x2b,
                                                   17, 2 + ops[i].source, ops[i].offset) : 0;

    /* The dependent continuation uses the same LD and opening PC, with
       the just-stored doubleword as its address. DLR_TAIL is invalid in
       both arms at the start, so the independent LD necessarily misses. */
    memcpy(body + count, dsa_close, 5 * 4);
    if (dependent)
        body[count + 1] = memory_instruction(0x37, 17, 5, 0);
    const unsigned branch = count + 3;
    const unsigned offset = dsa_report - dsa_body - branch - 1;
    body[branch] = 0x10000000u | (offset & 0xffffu);
    accu_install_code((void *)CLR_RUNNER, image, bytes);
}

static bool dsa_data(struct dsa_row *r, const struct dsa_op *ops, unsigned count,
                     unsigned state, uintptr_t victim, const uint64_t *source)
{
    /* Inspect victim backing before writing back the new target lines.
       Untouched indices must still carry their original tags. */
    const volatile uint32_t *const old = UncachedAddr((void *)victim);
    const volatile uint32_t *const target = UncachedAddr((void *)DLR_FRAME);
    uint32_t words[(DSA_LINES + 2) * 4];
    const bool dirty = state == DLR_DIRTY;
    bool ok = true;
    unsigned touched = 0;
    for (int line = -1; line <= DSA_LINES; ++line)
        for (unsigned j = 0; j < 4; ++j)
            words[(line + 1) * 4 + j] = dlr_word(DLR_FRAME + line * 16, j);

    for (unsigned i = 0; i < count; ++i) {
        const struct dsa_op *const op = &ops[i];
        if (!op->bytes)
            continue;
        const uint64_t value = source[op->source];
        unsigned word = 4 + op->offset / 4;
        if (op->bytes == 8)
            words[word++] = value >> 32;
        words[word] = value;
        touched |= 1u << (op->offset / 16);
    }
    r->lines = touched;
    r->victim_first = old[0];
    r->victim_last = old[4 * (DSA_LINES - 1)];
    for (int line = -1; line <= DSA_LINES; ++line)
        for (unsigned j = 0; j < 4; ++j) {
            const bool evicted = line >= 0 && line < DSA_LINES && (touched & (1u << line));
            const uint32_t want = dirty && evicted && !j ? DLR_DIRT : dlr_word(victim + line * 16, j);
            ok &= old[line * 4 + (int)j] == want;
        }
    data_cache_hit_writeback_invalidate((void *)DLR_FRAME, DSA_LINES * 16);
    for (int line = -1; line <= DSA_LINES; ++line)
        for (unsigned j = 0; j < 4; ++j)
            ok &= target[line * 4 + (int)j] == words[(line + 1) * 4 + j];
    return ok && dlr_words(DLR_TAIL, 1, false);
}

static void dsa_visit(struct dsa_row *r, unsigned state, uintptr_t victim, bool dependent,
                      const struct dsa_op *ops, unsigned count, uint32_t origin)
{
    dlr_seed(DLR_FRAME, DSA_LINES);
    dlr_seed(victim, DSA_LINES);
    dlr_seed(DLR_TAIL, 1);
    r->beam[0] = dlr_vi[4];
    r->busy = accu_refresh_devices_busy();
    DLB_WORK = (struct dlb_work){
        .common = {.phase = r->phase, .age = DSA_AGE, .slots = DSA_LINES,
                   .victim = victim, .state = state, .origin = origin},
        .primer = DLB_SAME | 0x20000000u, .source = {dlb_source[0], dlb_source[1]},
    };
    ((void (*)(struct dlb_work *))CLR_RUNNER)(&DLB_WORK);

    const struct dlr_work *const w = &DLB_WORK.common;
    memcpy(r->stamp, w->stamp, sizeof r->stamp);
    memcpy(r->ri, w->ri, sizeof r->ri);
    memcpy(r->pre, w->pre, sizeof r->pre);
    memcpy(r->post, w->post, sizeof r->post);
    r->tail_pre = w->pre[DLR_SLOTS];
    r->tail_post = w->post[DLR_SLOTS];
    r->beam[1] = w->beam;
    r->primer = DLB_WORK.primed;
    r->value = w->values[2];
    r->busy |= accu_refresh_devices_busy();
    if (!dsa_data(r, ops, count, state, victim, w->values) ||
        w->values[0] != dlb_source[0] || w->values[1] != dlb_source[1] ||
        r->primer != dlr_word(DLB_SAME, 0) ||
        r->value != (dependent ? dlb_source[0] : dlr_value(DLR_LD, DLR_TAIL, 0)))
        r->flags |= BAD_DATA;

    const unsigned half = r->stamp[1] - r->stamp[0] - 1;
    if (half > 1 || r->stamp[2] - r->stamp[0] != 4 ||
        2 * ((r->stamp[2] - origin) % 3) + half != r->phase)
        r->flags |= BAD_STAMPS;
    const uint32_t age = r->stamp[2] - r->ri[1];
    if ((!r->ri[0] && !r->ri[1]) || r->ri[1] - r->ri[0] > 128 ||
        (r->ri[2] & 0x30000) != 0x30000 || r->ri[2] != r->ri[5] ||
        age < DSA_AGE || age > DSA_AGE + 96 || r->stamp[5] - r->ri[0] >= 1600)
        r->flags |= DLR_BAD_RI;
    if (r->busy || dlr_vi[0] || dlr_vi[9])
        r->flags |= BAD_SETUP;

    for (unsigned line = 0; line < DSA_LINES; ++line) {
        const uintptr_t old = (state == DLR_HOT ? DLR_FRAME : victim) + 16 * line;
        const uintptr_t next = (r->lines & (1u << line)) ? DLR_FRAME + 16 * line : old;
        if (!dlr_tag(r->pre[line], old) || !dlr_tag(r->post[line], next))
            r->flags |= DLR_BAD_TAG;
    }
    if ((r->tail_pre & 0xc0) || (dependent ? (r->tail_post & 0xc0) != 0 :
        !dlr_tag(r->tail_post, DLR_TAIL)))
        r->flags |= DLR_BAD_TAG;
}

static void dsa_score(struct accu_result *result, struct dsa_packet *p)
{
    /* Independent prefixes observe allocation and write-buffer pressure
       (VR4300 UM §§4.6.6–7, 4.9, 11.3.2). The first two cumulative
       checkpoints are keyed by RCP residue. Clean and resident values
       agree across placements, and all ordered closes add four clocks. */
    static const uint16_t clocks[][4][3][2] = {
        { /* One paired line. */
            {{4,39}, {4,39}, {4,40}},
            {{42,78}, {41,77}, {41,76}},
            {{42,106}, {41,105}, {41,106}},
            {{42,88}, {41,87}, {41,88}},
        }, { /* Two paired lines. */
            {{8,43}, {8,44}, {8,43}},
            {{84,120}, {83,119}, {82,118}},
            {{112,177}, {111,176}, {112,176}},
            {{94,141}, {93,140}, {94,140}},
        }, { /* Four paired lines. */
            {{16,51}, {16,51}, {16,52}},
            {{168,204}, {167,203}, {166,202}},
            {{253,318}, {252,317}, {253,317}},
            {{199,246}, {198,245}, {199,245}},
        }, { /* Six paired lines. */
            {{24,60}, {24,59}, {24,59}},
            {{252,288}, {251,287}, {250,286}},
            {{394,459}, {393,458}, {394,458}},
            {{304,351}, {303,350}, {304,350}},
        }, { /* One line with SD + NOP. */
            {{3,39}, {3,38}, {3,38}},
            {{41,76}, {40,75}, {40,76}},
            {{41,106}, {40,105}, {40,106}},
            {{41,88}, {40,87}, {40,88}},
        }, { /* Two lines with SD + NOP. */
            {{5,40}, {5,41}, {5,40}},
            {{80,115}, {79,114}, {79,115}},
            {{111,177}, {110,176}, {111,176}},
            {{93,141}, {92,140}, {93,140}},
        }, { /* Four lines with SD + NOP. */
            {{9,45}, {9,44}, {9,44}},
            {{158,193}, {157,192}, {157,193}},
            {{252,318}, {251,317}, {252,317}},
            {{198,246}, {197,245}, {198,245}},
        }, { /* Six lines with SD + NOP. */
            {{13,48}, {13,48}, {13,49}},
            {{236,271}, {235,270}, {235,271}},
            {{393,459}, {392,458}, {393,458}},
            {{303,351}, {302,350}, {303,350}},
        }, { /* High-first gap control with a leading NOP. */
            {{25,60}, {25,60}, {25,61}},
            {{252,288}, {251,287}, {253,289}},
            {{394,459}, {395,459}, {395,460}},
            {{304,351}, {305,351}, {305,352}},
        }, { /* High-first gap with a leading SW. */
            {{26,61}, {26,62}, {26,61}},
            {{291,327}, {290,326}, {289,325}},
            {{465,529}, {464,528}, {464,529}},
            {{357,403}, {356,402}, {356,403}},
        }, { /* One SD + NOP with same-address LD. */
            {{3,5}, {3,5}, {3,5}},
            {{41,43}, {40,42}, {40,42}},
            {{41,43}, {40,42}, {40,42}},
            {{41,43}, {40,42}, {40,42}},
        },
    };
    static const uint8_t profile[DSA_SHAPES] = {0,1,2,3, 0,1,2,3, 0,1,2,3, 4,5,6,7, 8,9,10};

    accu_exact(result, p->complete, p->expected);
    if (p->complete != p->expected)
        return;
    accu_exact(result, p->flags, 0);
    if (p->flags)
        return;

    for (unsigned i = 0; i < p->complete; ++i) {
        struct dsa_row *const r = &p->rows[i];
        const unsigned shape = r->arm / (DLR_STATES * DLR_PLACEMENTS);
        const unsigned state = r->arm % DLR_STATES;
        const unsigned placement = r->arm / DLR_STATES % DLR_PLACEMENTS;
        const unsigned index = state + (state == DLR_DIRTY && placement);
        const uint16_t *const want = clocks[profile[shape]][index][r->phase % 3];
        const unsigned expected[DSA_CUTS] = {want[0], want[1], want[1] + 4u};
        const unsigned half = r->stamp[1] - r->stamp[0] - 1;
        for (unsigned cut = 0; cut < DSA_CUTS; ++cut) {
            const unsigned observed = 2 * (r->stamp[3 + cut] - r->stamp[2]) - half;
            const unsigned target = expected[cut] - ((expected[cut] + half) & 1);
            accu_timing_check(result, observed, target, target);
            if (observed != target)
                r->flags |= DSA_TIMING;
        }
        p->flags |= r->flags;
    }
}

static void dsa_capture(struct accu_result *result)
{
    struct dsa_packet *const p = &DSA_PACKET;
    p->elapsed = TICKS_READ() - p->elapsed;
    if (result->kind != ACCU_FAULT)
        dsa_score(result, p);
    accu_probe_capture(DSA_ID, p, offsetof(struct dsa_packet, rows) + p->complete * sizeof p->rows[0]);
}

static void cached_sd_context(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    /* Establish the same quiet opening before warming the installed image
       and priming the target page. From that primer to the first close the
       worker executes cached, register-only code and the chosen prefix. */
    const unsigned profile = accu_test_argument();
    const unsigned arms = profile ? DSA_ARMS : sizeof dsa_default;
    struct dsa_packet *const p = &DSA_PACKET;
    *p = (struct dsa_packet){.magic = DSA_MAGIC, .version = 1,
        .expected = arms * DLR_PHASES, .stride = sizeof p->rows[0], .profile = profile,
        .elapsed = TICKS_READ(), .runner = CLR_RUNNER,
        .body = CLR_RUNNER + 4 * (dsa_body - dsa_image),
        .frame = DLR_FRAME, .tail = DLR_TAIL, .victim = {DLR_NEAR, DLR_FAR}, .primer = DLB_SAME};
    accu_after_cleanup(dsa_capture);
    if (dsa_end - dsa_image > ACCU_refresh_field_code_BYTES / 4 ||
        !accu_expansion_workspace(PhysicalAddr((void *)DLB_SAME) - 16, DLR_TAIL - DLB_SAME + 32) ||
        !accu_expansion_workspace(PhysicalAddr((void *)DLR_NEAR) - 16, 16 * (DSA_LINES + 2)) ||
        !accu_expansion_workspace(PhysicalAddr((void *)DLR_FAR) - 16, 16 * (DSA_LINES + 2)) ||
        !accu_probe_quiet_ntsc_video() || accu_refresh_devices_busy() || !accu_rdp_entry_phase(&p->origin)) {
        p->flags |= BAD_SETUP;
        return;
    }
    dlr_seed(DLB_SAME, 1);
    p->vi[0] = dlr_vi[0];
    p->vi[1] = dlr_vi[9];
    p->vi[2] = dlr_vi[10];
    p->vi[3] = dlr_vi[7];
    for (unsigned i = 0; i < arms; ++i) {
        const unsigned order = profile == 2 ? arms - 1 - i : i;
        const unsigned arm = profile ? order : dsa_default[order];
        const struct dsa_shape *const shape = &dsa_shapes[arm / (DLR_STATES * DLR_PLACEMENTS)];
        const unsigned state = arm % DLR_STATES;
        const uintptr_t victim = dlr_victims[arm / DLR_STATES % DLR_PLACEMENTS];
        const bool dependent = shape->kind == DSA_USE;
        struct dsa_op ops[DLR_SLOTS];
        const unsigned count = dsa_ops(ops, shape);
        dsa_install(ops, count, dependent);
        for (unsigned j = 0; j < DLR_PHASES; ++j) {
            /* The fixed test stack keeps the observation disjoint from
               the target indices. Appending the variable-index packet
               row before the backing check can evict a live guard. */
            struct dsa_row row = {.arm = arm, .phase = profile == 2 ? DLR_PHASES - 1 - j : j};
            dsa_visit(&row, state, victim, dependent, ops, count, p->origin);
            p->rows[p->complete++] = row;
            p->flags |= row.flags;
        }
    }
}

static const struct accu_parameter_range dsa_ranges[] = {
    {1, 1, 1, "All cached store prefixes and placements"},
    {2, 2, 1, "All cached store prefixes and placements in reverse order"},
};
static const struct accu_parameters dsa_parameters = {
    .ranges = dsa_ranges, .range_count = sizeof dsa_ranges / sizeof *dsa_ranges,
};
const struct accu_test_meta accu_meta_4143 = {.parameters = &dsa_parameters};
