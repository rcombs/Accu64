#define VDT_WORK_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.10.rdp_vi_remaining")))

enum {
    VDT_WORK_MAGIC = 0x56445432, /* VDT2 */
    VDT_WORK_LENGTHS = 2, VDT_WORK_CUTS = 2, VDT_WORK_OBSERVERS = 2,
    VDT_WORK_ARMS = VDT_WORK_LENGTHS * VDT_WORK_CUTS * VDT_WORK_OBSERVERS * VDT_TREATMENTS,
    VDT_WORK_ROWS = VDT_VISITS * VDT_WORK_ARMS,
    VDT_WORK_DELAY = 12288,
};

struct vdt_work_row {
    struct vdt_row base;
    uint32_t draws, delay, prefix;
};
#define VDT_WORK_BYTES (sizeof(struct vdt_packet) + VDT_WORK_ROWS * sizeof(struct vdt_work_row))

_Static_assert(R0E_PACKET_OFFSET + VDT_WORK_BYTES <= ACCU_probe_packet_BYTES &&
               VDT_POLL_AGE + VDT_WORK_DELAY < 32768 &&
               sizeof(struct vdt_work_row) == 316,
               "Remaining-work packet and immediate deadlines");

extern const uint32_t accu_rdp_vi_transition_pre_gate[], accu_rdp_vi_transition_write_gate[],
                      accu_rdp_vi_transition_poll_gate[];

VDT_WORK_CODE static void vdt_work_install(unsigned delay)
{
    uint32_t code[VDT_CODE_BYTES / 4];
    memcpy(code, accu_rdp_vi_transition_code, sizeof code);
    /* The instructions and all PCs are shared. Only the three immediate
       deadlines change for the later visit. */
    code[accu_rdp_vi_transition_pre_gate - accu_rdp_vi_transition_code] += delay;
    code[accu_rdp_vi_transition_write_gate - accu_rdp_vi_transition_code] += delay;
    code[accu_rdp_vi_transition_poll_gate - accu_rdp_vi_transition_code] += delay;
    accu_install_code(ACCU_SCRATCH(rdp_vi_transition_code), code, sizeof code);
}

/* Signed treatment minus same-register rewrite at each write gate and
   offered length. Both independent observers share these console bands. */
static const struct signed_window vdt_work_bands[VDT_WORK_CUTS][VDT_WORK_LENGTHS][2]
    __attribute__((section(".rodata.accu64.after_scopes.final.10.rdp_vi_remaining"))) = {
        {{{768, 2304}, {-7552, -4480}}, {{2560, 4736}, {-14464, -11264}}},
        {{{-5632, -2432}, {-5888, -2816}}, {{-12288, -9216}, {-12800, -9856}}},
    };

VDT_WORK_CODE static void vdt_work_pairs(struct vdt_packet *p, struct vdt_work_row *rows)
{
    const struct vdt_work_row *const ref = &rows[0];
    for (unsigned v = 0; v < VDT_VISITS; ++v)
        for (unsigned base = 0; base < VDT_WORK_ARMS; base += VDT_TREATMENTS) {
            struct bracket write = {0, UINT32_MAX}, offer = {0, UINT32_MAX};
            struct bracket pre = {0, UINT32_MAX}, tap = {0, UINT32_MAX};
            struct vdt_work_row *const group = &rows[v * VDT_WORK_ARMS + base];
            const unsigned length = base / (VDT_WORK_OBSERVERS * VDT_TREATMENTS) % VDT_WORK_LENGTHS;
            const unsigned cut = base / (VDT_WORK_LENGTHS * VDT_WORK_OBSERVERS * VDT_TREATMENTS);
            const struct signed_window *const bands = vdt_work_bands[cut][length];
            const struct vdt_work_row *const same_length = &rows[length * VDT_WORK_OBSERVERS * VDT_TREATMENTS];
            for (unsigned t = 0; t < VDT_TREATMENTS; ++t) {
                struct vdt_work_row *const row = &group[t];
                struct vdt_row *const r = &row->base;
                const struct vdt_plan *const plan = &r->plan;
                if (!vdt_cover(&write, plan->write_lo, plan->write_hi, plan) ||
                    !vdt_cover(&offer, plan->offer.lo, plan->offer.hi, plan) ||
                    !vdt_cover(&pre, plan->pre.lo, plan->pre.hi, plan) ||
                    !vdt_cover(&tap, plan->first.lo, plan->first.hi, plan) ||
                    plan->pre.beam != group[0].base.plan.pre.beam ||
                    plan->pre.current != group[0].base.plan.pre.current ||
                    row->prefix != ref->prefix || r->commands != same_length->base.commands ||
                    r->texture != ref->base.texture || r->color != ref->base.color ||
                    r->depth != ref->base.depth || r->pixel != ref->base.pixel)
                    r->flags |= VDT_BAD_PAIR;
                if (t == VDT_H_ZERO || t == VDT_TYPE_ZERO) {
                    const struct signed_window band = bands[t == VDT_TYPE_ZERO];
                    if (!vdt_event_contrast(&group[t - 1].base.plan, plan, band.lo, band.hi))
                        r->flags |= VDT_BAD_TIME;
                }
                p->flags |= r->flags;
            }
        }
}

VDT_WORK_CODE static void vi_remaining_scope(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_rdp_claim(result) || !accu_probe_claim_ai_video(result))
        return;
    accu_on_cleanup(r0e_restore);
    FIXTURE_CLEAR(PROBE_WORKSPACE);
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    struct vdt_packet *const p = &vdt_report;
    memset(p, 0, VDT_WORK_BYTES);
    *p = (struct vdt_packet){
        .magic = VDT_WORK_MAGIC, .version = 1, .stride = sizeof(struct vdt_work_row), .total = VDT_WORK_ROWS,
        .code = (uintptr_t)ACCU_SCRATCH(rdp_vi_transition_code), .plan = (uintptr_t)&vdt_live,
        .list = PhysicalAddr(arena.upper), .scan = PhysicalAddr(arena.scan),
        .color = PhysicalAddr(arena.color + GUARDS), .depth = PhysicalAddr(arena.depth + GUARDS),
        .texture = PhysicalAddr(arena.texture), .line = VDT_LINE, .write_age = VDT_WRITE_AGE,
        .offer_age = VDT_OFFER_AGE, .step = VDT_STEP, .words = VDT_WORDS,
    };
    struct vdt_work_row *const rows = (void *)p->rows;
    report.upper = p->list;
    report.framebuffer = p->color;
    report.depth = p->depth;
    report.scan = p->scan;
    const size_t bytes = 4 * (accu_rdp_vi_transition_end - accu_rdp_vi_transition_code);
    if (bytes != VDT_CODE_BYTES || !prepare_ai() || !quiet()) {
        p->flags = VDT_BAD_SETUP;
        goto finished;
    }

    vdt_seed();
    const uint32_t texture_hash = hash(UncachedAddr(arena.texture), 2 * TILE_TEXELS);
    uint32_t depth_hash = 2166136261u;
    for (unsigned i = 0; i < WIDTH * HEIGHT; ++i)
        depth_hash = (depth_hash ^ FAR_Z) * 16777619u;
    unsigned installed_delay = UINT32_MAX;
    for (unsigned v = 0; v < VDT_VISITS; ++v)
        for (unsigned i = 0; i < VDT_WORK_ARMS; ++i) {
            unsigned key = v ? VDT_WORK_ARMS - 1 - i : i;
            struct vdt_work_row *const row = &rows[v * VDT_WORK_ARMS + key];
            struct vdt_row *const r = &row->base;
            r->sequence = v * VDT_WORK_ARMS + i + 1;
            r->visit = v;
            r->workload = VDT_DRAW;
            r->treatment = key % VDT_TREATMENTS;
            key /= VDT_TREATMENTS;
            r->plan.observer = key % VDT_WORK_OBSERVERS;
            key /= VDT_WORK_OBSERVERS;
            const unsigned groups = r0e_length_groups[key % VDT_WORK_LENGTHS];
            row->draws = groups * DRAWS;
            row->delay = key / VDT_WORK_LENGTHS * VDT_WORK_DELAY;
            if (row->delay != installed_delay) {
                vdt_work_install(row->delay);
                installed_delay = row->delay;
            }
            const bool complete = vdt_run(r, depth_hash, texture_hash,
                                          groups * R0E_GROUP_WORDS + 2, row->delay);
            row->prefix = hash(UncachedAddr(arena.upper), 2 * R0E_SHORT_GROUPS * R0E_GROUP_WORDS);
            p->flags |= r->flags;
            p->completed++;
            if (!complete)
                goto finished;
        }
    vdt_work_pairs(p, rows);
finished:
    data_cache_hit_writeback(p, VDT_WORK_BYTES);
    accu_probe_capture(ACCU_RDP_VI_WRAP, p, VDT_WORK_BYTES);
    accu_exact_scored(result, p->flags, VDT_BAD_TIME);
}
