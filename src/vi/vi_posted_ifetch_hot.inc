enum {
    VIH_SCOPE = 5, VIH_MAGIC = 0x56494831, /* VIH1 */
    VIH_GROUP = 6, VIH_LONE = 3 * VIH_GROUP, VIH_PLANS = VIH_LONE + 2,
    VIH_VISIT_ROWS = VIF_PHASES * VIH_PLANS * 2,
    VIH_ROWS = PASSES * VIH_VISIT_ROWS, VIH_WITNESS_OFF = 0x18000,
    VIH_GUARD = 0x3e51cad7, VIH_D_BAD = 1u << 22,
};
enum { VIH_ALU_INPUTS, VIH_INDEPENDENT, VIH_DEPENDENT };

struct vih_work {
    struct vif_work common;
    uint32_t origin, d_pre, d_post, loaded[3], alu;
};
struct vih_witness {
    uint32_t origin, d_pre, d_post, loaded[3], alu, before[3], after[3];
};

#define VIH_LIVE (*(struct vih_work *)ACCU_SCRATCH(cop1_zero_live))
#define VIH_WITNESSES ((struct vih_witness *)((uint8_t *)&VIF_REPORT + VIH_WITNESS_OFF))
_Static_assert(sizeof VIH_LIVE <= ACCU_cop1_zero_live_BYTES &&
               offsetof(struct vih_work, origin) == VIH_ORIGIN &&
               offsetof(struct vih_work, d_pre) == VIH_D_PRE && offsetof(struct vih_work, d_post) == VIH_D_POST &&
               offsetof(struct vih_work, loaded) == VIH_LOADED && offsetof(struct vih_work, alu) == VIH_ALU &&
               sizeof(struct vih_witness) == 52 &&
               sizeof(struct vif_packet) + VIH_ROWS * (sizeof(struct vif_row) + sizeof(struct vih_witness)) <= VIH_WITNESS_OFF &&
               VIH_WITNESS_OFF + VIH_ROWS * sizeof(struct vih_witness) <= ACCU_probe_packet_BYTES,
               "VIH1 work and appended witness layout");
_Static_assert((VIH_DATA & 15) == 0 &&
               (VIH_DATA & 0x1ff0) != ((ACCU_SCRATCH_BASE + ACCU_cop1_zero_live_OFFSET) & 0x1ff0),
               "VIH1 private resident input line");

extern const uint32_t vih_image[], vih_end[], vih_boundary[], vih_read[], vih_slots[];

struct vih_plan { unsigned inputs, prior, final; bool lone; };

static struct vih_plan vih_schedule(unsigned plan)
{
    if (plan >= VIH_LONE)
        return (struct vih_plan){VIH_INDEPENDENT, plan - VIH_LONE, 0, true};
    return (struct vih_plan){plan / VIH_GROUP, (plan % VIH_GROUP) / 2, plan % 2, false};
}

static void vih_install(struct vih_plan plan, unsigned bytes)
{
    uint32_t image[ACCU_cop1_zero_code_BYTES / 4];
    memcpy(image, vih_image, bytes);
    uint32_t *const successor = image + VIF_NEXT_OFF / 4;
    const uint32_t *const inputs = vih_slots + (plan.inputs == VIH_ALU_INPUTS ? 0 : 3);
    const uint32_t *const stores = vih_slots + (plan.inputs == VIH_DEPENDENT ? 9 : 6);

    /* VR4300 UM §§4.6 and 4.9. Only the store's source register changes
       between the independent and adjacent load-to-store treatments. */
    if (!plan.lone) {
        successor[-5] = inputs[0];
        successor[-3] = inputs[1];
    }
    successor[-1] = inputs[2];
    if (plan.prior == 2)
        successor[-4] = stores[0];
    if (plan.prior)
        successor[-2] = stores[1];
    if (plan.final)
        successor[0] = stores[2];
    accu_install_code((void *)VIF_CODE, image, bytes);
}

static bool vih_data_tag(uint32_t tag)
{
    return (tag & 0x0fffffc0u) == (((VIH_DATA & 0x1ffff000) >> 4) | 0xc0);
}

static void vih_collect(struct vif_packet *p, unsigned bytes)
{
    uint32_t origin;
    if (!accu_rdp_entry_phase(&origin)) {
        p->flags |= BAD_ANCHOR;
        return;
    }
    /* Install one clean data-cache line. The copied worker warms it
       before priming any instruction lines and checks its tag again
       after the timed observations. */
    uint32_t *const data = (void *)VIH_DATA;
    data[0] = data[1] = data[2] = VIH_VALUE;
    data[3] = VIH_GUARD;
    data_cache_hit_writeback_invalidate(data, 16);

    static const uint8_t registers[3] = {12, 13, 2};
    static const uint16_t initial[3] = {512, 1024, VIR_WIDTH};
    for (unsigned visit = 0; visit < PASSES; ++visit)
        for (unsigned i = 0; i < VIH_VISIT_ROWS; ++i) {
            const unsigned cell = visit ? VIH_VISIT_ROWS - 1 - i : i;
            const unsigned plan = cell / (2 * VIF_PHASES);
            const unsigned phase = cell / 2 % VIF_PHASES;
            const struct vih_plan layout = vih_schedule(plan);
            if (i % (2 * VIF_PHASES) == 0)
                vih_install(layout, bytes);
            struct vih_witness *const w = &VIH_WITNESSES[p->complete];
            struct vif_row *const r = &p->rows[p->complete++];
            *r = (struct vif_row){.visit = visit, .plan = plan, .words = layout.prior + layout.final,
                                  .gap = layout.inputs, .cold = cell % 2};
            for (unsigned j = 0; j < 3; ++j)
                vi[registers[j]] = initial[j];
            __asm__ volatile("sync" ::: "memory");
            for (unsigned j = 0; j < 3; ++j)
                w->before[j] = vi[registers[j]];
            r->mi_before = *pending;
            r->cause_before = cause() & IP2;
            VIH_LIVE = (struct vih_work){
                .common = {.phase = phase, .invalidate = VIF_CODE + (r->cold ? VIF_NEXT_OFF : VIF_DUMMY_OFF)},
                .origin = origin,
            };
            ((void (*)(struct vih_work *))VIF_CODE)(&VIH_LIVE);
            r->work = VIH_LIVE.common;
            r->mi_after = *pending;
            r->cause_after = cause() & IP2;
            r->flags = vif_inspect(r, layout.final ? VIH_VALUE : initial[2], 0, origin);
            w->origin = origin;
            w->d_pre = VIH_LIVE.d_pre;
            w->d_post = VIH_LIVE.d_post;
            w->alu = VIH_LIVE.alu;
            if (!vih_data_tag(w->d_pre) || w->d_pre != w->d_post || w->alu != VIH_ALU_VALUE)
                r->flags |= VIH_D_BAD;
            const bool issued[] = {layout.prior == 2, layout.prior != 0, layout.final != 0};
            for (unsigned j = 0; j < 3; ++j) {
                w->loaded[j] = VIH_LIVE.loaded[j];
                w->after[j] = vi[registers[j]];
                if ((!layout.lone || j == 2) && w->loaded[j] != VIH_VALUE)
                    r->flags |= VIH_D_BAD;
                if (w->before[j] != initial[j] || w->after[j] != (issued[j] ? VIH_VALUE : initial[j]))
                    r->flags |= VIR_BAD_WRITES;
            }
            p->flags |= r->flags;
        }
    data_cache_hit_invalidate(data, 16);
    if (data[0] != VIH_VALUE || data[1] != VIH_VALUE || data[2] != VIH_VALUE || data[3] != VIH_GUARD)
        p->flags |= VIH_D_BAD;
}

static const struct vif_row *vih_cell(const struct vif_packet *p, unsigned visit,
                                     unsigned phase, unsigned plan, unsigned cold)
{
    const unsigned cell = 2 * (VIF_PHASES * plan + phase) + cold;
    return &p->rows[visit * VIH_VISIT_ROWS + (visit ? VIH_VISIT_ROWS - 1 - cell : cell)];
}

static void vih_expected(unsigned plan, unsigned phase, unsigned cold, int32_t windows[VIF_WINDOWS])
{
    /* Every phase in the scout agreed with its reciprocal visit and
       the opposite Count half three clocks away. Preserve the measured
       RCP residue in the absolute windows and compare both halves. */
    static const uint8_t refill[2 * VIH_GROUP][3] = {
        {61, 62, 61}, {61, 62, 61}, {61, 62, 61},
        {61, 62, 61}, {64, 65, 65}, {64, 65, 65},
        {61, 62, 61}, {62, 63, 62}, {63, 62, 62},
        {64, 63, 63}, {66, 66, 65}, {67, 67, 66},
    };
    static const uint8_t ordered[2 * VIH_GROUP][2][3] = {
        {{26, 25, 25}, {25, 26, 26}}, {{26, 25, 25}, {25, 26, 26}},
        {{26, 25, 25}, {25, 26, 26}}, {{32, 31, 31}, {31, 32, 32}},
        {{29, 29, 30}, {25, 26, 25}}, {{39, 40, 40}, {31, 32, 31}},
        {{26, 25, 25}, {25, 26, 26}}, {{25, 25, 26}, {25, 25, 25}},
        {{25, 25, 26}, {26, 26, 25}}, {{30, 30, 31}, {31, 31, 30}},
        {{28, 29, 28}, {26, 25, 25}}, {{38, 38, 37}, {31, 30, 30}},
    };
    const struct vih_plan layout = vih_schedule(plan);
    const bool dependent = layout.inputs == VIH_DEPENDENT;
    const unsigned cell = layout.lone ? 0 : plan % VIH_GROUP + dependent * VIH_GROUP;
    const unsigned residue = phase % 3;
    const int32_t successor = cold ? refill[cell][residue] : 18 + dependent * (layout.prior + layout.final);
    const int32_t read = ordered[cell][cold][residue];
    windows[VIF_SUCCESSOR] = successor;
    windows[VIF_READ] = read;
    windows[VIF_TOTAL] = successor + 6 + read;
}

static void vih_score_pair(struct accu_result *result, struct vif_packet *p,
                           unsigned visit, unsigned phase, unsigned plan, unsigned control)
{
    const struct vif_row *const arms[] = {
        vih_cell(p, visit, phase, control, 0), vih_cell(p, visit, phase, control, 1),
        vih_cell(p, visit, phase, plan, 0), vih_cell(p, visit, phase, plan, 1),
    };
    if (!vif_match(arms)) {
        p->flags |= BAD_FIT;
        return;
    }

    /* Grade the shift in the warm path separately from the change in
       cold-minus-warm. A warm scheduling stall must not count as an
       extra refill delay. Use only arms with the same opening. */
    int32_t actual[4][VIF_WINDOWS], expected[4][VIF_WINDOWS];
    for (unsigned j = 0; j < 4; ++j) {
        vif_intervals(arms[j], actual[j]);
        vih_expected(arms[j]->plan, phase, arms[j]->cold, expected[j]);
    }
    for (unsigned k = 0; k < VIF_WINDOWS; ++k) {
        const int32_t warm_change = actual[2][k] - actual[0][k];
        const int32_t warm_expected = expected[2][k] - expected[0][k];
        const int32_t refill_change = actual[3][k] - actual[1][k] - warm_change;
        const int32_t refill_expected = expected[3][k] - expected[1][k] - warm_expected;
        accu_timing_check(result, warm_change, warm_expected, warm_expected);
        accu_timing_check(result, refill_change, refill_expected, refill_expected);
    }
}

static void vih_score(struct accu_result *result, struct vif_packet *p)
{
    for (unsigned i = 0; i < p->complete; ++i) {
        const struct vif_row *const r = &p->rows[i];
        int32_t actual[VIF_WINDOWS], expected[VIF_WINDOWS];
        vif_intervals(r, actual);
        vih_expected(r->plan, r->work.phase, r->cold, expected);
        accu_timing_check(result, 2 * (r->work.stamp[3] - r->work.stamp[2]), 10, 10);
        for (unsigned k = 0; k < VIF_WINDOWS; ++k)
            accu_timing_check(result, actual[k], expected[k], expected[k]);
    }
    for (unsigned visit = 0; visit < PASSES; ++visit)
        for (unsigned phase = 0; phase < VIF_PHASES; ++phase)
            for (unsigned plan = 1; plan < VIH_PLANS; ++plan) {
                const unsigned clear = plan >= VIH_LONE ? VIH_LONE : (plan / VIH_GROUP) * VIH_GROUP + plan % 2;
                vih_score_pair(result, p, visit, phase, plan, clear);
                if (plan >= VIH_GROUP && plan < VIH_LONE)
                    vih_score_pair(result, p, visit, phase, plan, plan - VIH_GROUP);
            }
    if (p->flags)
        accu_exact(result, p->flags, 0);
}

static unsigned vih_append_witnesses(struct vif_packet *p)
{
    const unsigned bytes = p->complete * sizeof(struct vih_witness);
    memcpy(p->rows + p->complete, VIH_WITNESSES, bytes);
    return sizeof *p + p->complete * sizeof(struct vif_row) + bytes;
}
