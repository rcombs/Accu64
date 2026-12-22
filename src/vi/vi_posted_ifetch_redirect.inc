enum {
    VIR_ID = 2528, VIR_FULL = 3, VIR_COMPACT = 4,
    VIR_GAPS = 3, VIR_FLOW_PLANS = 1 + 2 * VIR_GAPS, VIR_PLANS = 2 * VIR_FLOW_PLANS,
    VIR_ROWS = PASSES * VIF_PHASES * VIR_PLANS * 2,
    VIR_WITNESS_OFF = sizeof(struct vif_packet) + VIF_ROWS * sizeof(struct vif_row),
    VIR_BAD_WRITES = 1u << 21,
};

struct vir_work {
    struct vif_work common;
    uint32_t pre[2], post[2];
};
struct vir_witness {
    uint32_t pre[2], post[2], initial[4], after[4];
};

#define VIR_LIVE (*(struct vir_work *)ACCU_SCRATCH(cop1_zero_live))
#define VIR_WITNESSES ((struct vir_witness *)((uint8_t *)&VIF_REPORT + VIR_WITNESS_OFF))

_Static_assert(offsetof(struct vir_work, pre) == VIR_PRE_TAGS &&
               offsetof(struct vir_work, post) == VIR_POST_TAGS && sizeof VIR_LIVE <= ACCU_cop1_zero_live_BYTES &&
               VIR_DUMMY_OFF + 32 <= ACCU_cop1_zero_code_BYTES && VIR_OPEN_OFF % 32 == 0 &&
               VIR_END_OFF - VIR_OPEN_OFF == VIF_NEXT_OFF - VIF_OPEN_OFF &&
               sizeof(struct vir_witness) == 48 &&
               sizeof(struct vif_packet) + VIR_ROWS * (sizeof(struct vif_row) + sizeof(struct vir_witness)) <= VIR_WITNESS_OFF &&
               VIR_WITNESS_OFF + VIR_ROWS * sizeof(struct vir_witness) <= ACCU_probe_packet_BYTES,
               "VIF1 redirect worker and appended witnesses");

extern const uint32_t vir_image[], vir_end[], vir_boundary[], vir_read[], vir_gate_branch[], vir_stores[];
static const uint8_t vir_gaps[VIR_GAPS] = {0, 2, 3};
static const uint8_t vir_registers[] = {1, 12, 13, 2};
static const uint32_t vir_initial[] = {VWT_ORIGIN + 64, 512, 1024, 320};
static const uint32_t vir_written[] = {VWT_ORIGIN, 320, 320, VIR_WIDTH};

static struct vif_plan vir_schedule(unsigned plan)
{
    const unsigned slot = plan % VIR_FLOW_PLANS;
    if (!slot)
        return (struct vif_plan){0};
    return (struct vif_plan){slot <= VIR_GAPS ? 1 : 4, vir_gaps[(slot - 1) % VIR_GAPS], false};
}

static void vir_install(struct vif_plan plan, bool taken, unsigned bytes)
{
    uint32_t image[ACCU_cop1_zero_code_BYTES / 4];
    memcpy(image, vir_image, bytes);
    uint32_t *const end = image + (taken ? VIR_END_OFF : VIF_NEXT_OFF) / 4;
    if (taken) {
        /* Redirect the phase gate to the alternate opening. It executes
           the same slot count before the common, 32-byte-aligned target. */
        image[vir_gate_branch - vir_image] += (VIR_OPEN_OFF - VIF_OPEN_OFF) / 4;
    }
    if (plan.words == 4)
        for (unsigned i = 0; i < 3; ++i)
            end[(int)i - 9] = vir_stores[i];
    if (plan.words)
        end[-1 - (int)plan.gap] = vir_stores[3];
    accu_install_code((void *)VIF_CODE, image, bytes);
}

static void vir_collect(struct vif_packet *p, unsigned phases, unsigned bytes)
{
    const unsigned visits = VIR_PLANS * phases * 2;
    for (unsigned visit = 0; visit < PASSES; ++visit)
        for (unsigned i = 0; i < visits; ++i) {
            const unsigned cell = visit ? visits - 1 - i : i;
            const unsigned plan = cell / (2 * phases);
            const unsigned phase = (cell / 2 % phases) * (VIF_PHASES / phases);
            const struct vif_plan layout = vir_schedule(plan);
            if (i % (2 * phases) == 0)
                vir_install(layout, plan >= VIR_FLOW_PLANS, bytes);
            struct vir_witness *const w = &VIR_WITNESSES[p->complete];
            *w = (struct vir_witness){0};
            struct vif_row *const r = &p->rows[p->complete++];
            *r = (struct vif_row){.visit = visit, .plan = plan, .words = layout.words,
                                  .gap = layout.gap, .cold = cell % 2};
            for (unsigned j = 0; j < 4; ++j)
                vi[vir_registers[j]] = vir_initial[j];
            __asm__ volatile("sync" ::: "memory");
            for (unsigned j = 0; j < 4; ++j)
                w->initial[j] = vi[vir_registers[j]];
            vif_visit(r, phase, r->cold ? VIF_NEXT_OFF : VIR_DUMMY_OFF,
                      r->words ? VIR_WIDTH : vir_initial[3], 0);
            for (unsigned j = 0; j < 2; ++j) {
                w->pre[j] = VIR_LIVE.pre[j];
                w->post[j] = VIR_LIVE.post[j];
                if (!vif_hot_tag(w->pre[j]) || !vif_hot_tag(w->post[j]))
                    r->flags |= MPT_BAD_TAG;
            }
            for (unsigned j = 0; j < 4; ++j) {
                const bool written = r->words == 4 || (r->words == 1 && j == 3);
                w->after[j] = vi[vir_registers[j]];
                if (w->initial[j] != vir_initial[j] || w->after[j] != (written ? vir_written[j] : vir_initial[j]))
                    r->flags |= VIR_BAD_WRITES;
            }
            p->flags |= r->flags;
        }
}

static const struct vif_row *vir_cell(const struct vif_packet *p, unsigned visit,
                                     unsigned phase, unsigned plan, unsigned cold)
{
    const unsigned phases = p->full == VIR_FULL ? VIF_PHASES : VIF_COMPACT_PHASES;
    const unsigned visits = VIR_PLANS * phases * 2;
    const unsigned cell = 2 * (phases * plan + phase) + cold;
    return &p->rows[visit * visits + (visit ? visits - 1 - cell : cell)];
}

static void vir_score(struct accu_result *result, struct vif_packet *p)
{
    /* Original NTSC, all six phases and both visit orders. Each
       absolute cold bound spans one clock of phase variation. */
    static const uint8_t cold_start[VIR_FLOW_PLANS] = {59, 59, 63, 62, 78, 89, 89};
    static const struct vif_band interaction[VIR_FLOW_PLANS][VIF_WINDOWS] = {
        {{0, 0}, {0, 0}, {0, 0}},
        {{0, 0}, {0, 0}, {0, 0}},
        {{4, 5}, {0, 0}, {4, 5}},
        {{3, 4}, {0, 0}, {3, 4}},
        {{19, 20}, {-23, -21}, {-4, -2}},
        {{30, 30}, {-23, -21}, {7, 9}},
        {{30, 30}, {-23, -21}, {7, 9}},
    };
    for (unsigned i = 0; i < p->complete; ++i) {
        const struct vif_row *const r = &p->rows[i];
        int32_t windows[VIF_WINDOWS];
        vif_intervals(r, windows);
        const int start = r->cold ? cold_start[r->plan % VIR_FLOW_PLANS] : 16;
        const int read = !r->cold && r->words == 4 ? 47 : 25;
        accu_timing_check(result, windows[VIF_SUCCESSOR], start, start + r->cold);
        accu_timing_check(result, windows[VIF_READ], read, read + !r->cold);
        accu_timing_check(result, windows[VIF_TOTAL], start + 6 + read, start + 7 + read);
        accu_timing_check(result, 2 * (r->work.stamp[3] - r->work.stamp[2]), 10, 10);
    }

    /* Within a phase, subtract the hot path from the cold path, then
     * remove the same cost from the no-store control. This isolates
     * the interaction between posted VI writes and the instruction
     * refill. The taken and sequential paths must agree in each window. */
    const unsigned phases = p->full == VIR_FULL ? VIF_PHASES : VIF_COMPACT_PHASES;
    for (unsigned visit = 0; visit < PASSES; ++visit)
        for (unsigned phase = 0; phase < phases; ++phase)
            for (unsigned slot = 0; slot < VIR_FLOW_PLANS; ++slot) {
                const struct vif_row *const arms[] = {
                    vir_cell(p, visit, phase, 0, 0), vir_cell(p, visit, phase, 0, 1),
                    vir_cell(p, visit, phase, slot, 0), vir_cell(p, visit, phase, slot, 1),
                    vir_cell(p, visit, phase, VIR_FLOW_PLANS, 0), vir_cell(p, visit, phase, VIR_FLOW_PLANS, 1),
                    vir_cell(p, visit, phase, VIR_FLOW_PLANS + slot, 0), vir_cell(p, visit, phase, VIR_FLOW_PLANS + slot, 1),
                };
                if (!vif_match_arms(arms, sizeof arms / sizeof *arms)) {
                    p->flags |= BAD_FIT;
                    continue;
                }
                int32_t windows[8][VIF_WINDOWS];
                for (unsigned i = 0; i < sizeof arms / sizeof *arms; ++i)
                    vif_intervals(arms[i], windows[i]);
                for (unsigned k = 0; k < VIF_WINDOWS; ++k) {
                    const struct vif_band band = interaction[slot][k];
                    const int32_t seq = windows[3][k] - windows[2][k] - (windows[1][k] - windows[0][k]);
                    const int32_t taken = windows[7][k] - windows[6][k] - (windows[5][k] - windows[4][k]);
                    accu_timing_check(result, seq, band.lo, band.hi);
                    accu_timing_check(result, taken, band.lo, band.hi);
                    accu_timing_check(result, taken - seq, 0, 0);
                }
            }
    if (p->flags)
        accu_exact(result, p->flags, 0);
}

static unsigned vir_append_witnesses(struct vif_packet *p)
{
    const unsigned bytes = p->complete * sizeof(struct vir_witness);
    memcpy(p->rows + p->complete, VIR_WITNESSES, bytes);
    return offsetof(struct vif_packet, rows) + p->complete * sizeof(struct vif_row) + bytes;
}
