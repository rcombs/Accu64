#define RVP_TEXT(name) __attribute__((noipa, section(".text.accu64.after_scopes.final.42.rsp_vector_phase." #name)))
#define RVP_DATA __attribute__((section(".rodata.accu64.after_scopes.final.42.rsp_vector_phase")))

enum { RVP_ORIGINAL, RVP_SPLIT_SHAM, RVP_SPLIT_MARK };
enum { RVP_PRE = RVD_CURRENT + 1, RVP_POST, RVP_MARKER };
enum {
    RVP_MARK_DMEM = 0x170, RVP_PHASES = 4, RVP_HALFWAY = RVI_ITERATIONS / 2,
    RVP_MARK_WORD = 0x400, RVP_OLD_MARK = 0x57aa39c1,
};
struct rvp_shot { uint8_t form, observer; int16_t offset; };
#define RVP_SIGNAL(form) \
    {form, RVD_SIG, -64}, {form, RVD_SIG, -40}, {form, RVD_SIG, -24}, {form, RVD_SIG, -12}, \
    {form, RVD_SIG, -6}, {form, RVD_SIG, 0}, {form, RVD_SIG, 6}, {form, RVD_SIG, 12}, \
    {form, RVD_SIG, 18}, {form, RVD_SIG, 30}, {form, RVD_SIG, 56}
static const struct rvp_shot rvp_shots[] RVP_DATA = {
    {RVP_ORIGINAL, RVP_PRE, 224}, {RVP_ORIGINAL, RVP_POST, 0}, {RVP_ORIGINAL, RVP_POST, 8},
    RVP_SIGNAL(RVP_ORIGINAL), RVP_SIGNAL(RVP_SPLIT_SHAM), RVP_SIGNAL(RVP_SPLIT_MARK),
    {RVP_SPLIT_MARK, RVP_MARKER, -64}, {RVP_SPLIT_MARK, RVP_MARKER, -32},
    {RVP_SPLIT_MARK, RVP_MARKER, -8},
    {RVP_SPLIT_MARK, RVP_MARKER, 0}, {RVP_SPLIT_MARK, RVP_MARKER, 8},
    {RVP_SPLIT_MARK, RVP_MARKER, 32}, {RVP_SPLIT_MARK, RVP_MARKER, 64},
    {RVP_ORIGINAL, RVD_IRQ, -64}, {RVP_ORIGINAL, RVD_IRQ, 0}, {RVP_ORIGINAL, RVD_IRQ, 64},
    {RVP_SPLIT_SHAM, RVD_IRQ, -64}, {RVP_SPLIT_SHAM, RVD_IRQ, 64},
    {RVP_SPLIT_MARK, RVD_IRQ, -64}, {RVP_SPLIT_MARK, RVD_IRQ, 64},
    {RVP_ORIGINAL, RVD_CURRENT, 112}, {RVP_ORIGINAL, RVD_CURRENT, 248},
};
#undef RVP_SIGNAL

static const unsigned rvp_centers[][2] RVP_DATA = {
    [RVD_SIG] = {7312, 10772},
    [RVD_IRQ] = {14622, 21530},
    [RVP_MARKER] = {3656, 5386},
};
enum { RVP_SHOTS = sizeof rvp_shots / sizeof *rvp_shots, RVP_ROWS = 2 * 2 * 2 * RVP_PHASES * RVP_SHOTS };
_Static_assert((int)RVP_ROWS <= (int)RVD_ROWS &&
               RVP_MARK_DMEM - 4 >= RVI_OUTPUT + sizeof(struct output) &&
               RVP_MARK_DMEM + 4 < RVI_SAVED, "Fixed phase rows and local marker layout");

extern const uint32_t accu_rvp_cpu[], accu_rvp_cpu_end[], accu_rvp_release[], accu_rvp_phase[];
extern const uint32_t accu_rvp_sled_end[], accu_rvp_offer_a[], accu_rvp_offer_b[], accu_rvp_tap[];
extern const uint32_t accu_rvp_split[], accu_rvp_split_end[], accu_rvp_results_branch[];
extern const uint32_t accu_rvp_signal_branch[], accu_rvp_marker_store[], accu_rvp_loop_branch[];
extern const uint32_t accu_rvi_results[];

struct rvp_plan {
    struct rvd_plan observe;
    uint32_t when;
};
_Static_assert(offsetof(struct rvp_plan, when) == 32, "Fixed phase sampler plan");

static inline uint32_t rvp_pc(const uint32_t *at)
{
    return ACCU_SCRATCH_BASE + FG_CODE_OFFSET + 4 * (at - accu_rvp_cpu);
}

static RVP_TEXT(patch) void rvp_patch(const uint32_t *site, uint32_t instruction)
{
    void *const cached = (void *)rvp_pc(site);
    *(volatile uint32_t *)UncachedAddr(cached) = instruction;
    sync_bus();
    inst_cache_hit_invalidate(cached, 4);
}

static RVP_TEXT(install) bool rvp_install(const struct rvd_report *p)
{
    const unsigned split = p->imem + 4 * (accu_rvi_worker_end - accu_rvi_worker);
    const unsigned words = accu_rvp_split_end - accu_rvp_split;
    if (split + words * 4 > 0x1000 || accu_rvp_cpu_end - accu_rvp_cpu != FG_CODE_BYTES / 4)
        return false;
    install(accu_rvi_worker, accu_rvi_worker_end);
    for (unsigned i = 0; i < words; ++i)
        imem[split / 4 + i] = accu_rvp_split[i];
    const uint32_t *const sites[] = {accu_rvp_results_branch, accu_rvp_signal_branch, accu_rvp_loop_branch};
    const unsigned targets[] = {
        p->imem + 4 * (accu_rvi_results - accu_rvi_worker), p->signal, p->body,
    };
    for (unsigned i = 0; i < 3; ++i) {
        const unsigned at = split + 4 * (sites[i] - accu_rvp_split);
        imem[at / 4] = rvc_branch(*sites[i], at, targets[i]);
    }
    sync_bus();
    accu_install_code((void *)p->cpu, accu_rvp_cpu, FG_CODE_BYTES);
    return true;
}

static RVP_TEXT(form) void rvp_form(const struct rvd_report *p, unsigned form)
{
    const unsigned loop = p->body + RVI_SLOTS * 4 + 4;
    const unsigned conditional = loop + 8;
    const unsigned split = p->imem + 4 * (accu_rvi_worker_end - accu_rvi_worker);
    const unsigned marker = split + 4 * (accu_rvp_marker_store - accu_rvp_split);
    const uint32_t *const original = accu_rvi_worker + (loop - p->imem) / 4;
    /* $4 is zero in the original MAC/LQV results. The split consumes it
       as a threshold, then clears it before the original second half. */
    imem[p->imem / 4 + 3] = form ? 0x34040000u | RVP_HALFWAY : accu_rvi_worker[3];
    imem[loop / 4] = form ? rvc_branch(0x14240000u, loop, p->body) : original[0];
    imem[conditional / 4] = form ? rvc_branch(0x10000000u, conditional, split) : original[2];
    imem[marker / 4] = form == RVP_SPLIT_MARK ? *accu_rvp_marker_store : 0;
    sync_bus();
}

static RVP_TEXT(visit) void rvp_visit(struct rvd_report *p, unsigned key, const struct rvp_shot *shot,
                                     const struct output *want)
{
    struct rvd_row *const r = &p->rows[p->count++];
    const unsigned observer = shot->observer;
    const unsigned worker = (key >> 5) & 1;
    const unsigned phase = (key >> 9) & 3;
    const bool joint = key & RVD_SP;
    const uint32_t end = p->list + RVD_BYTES;
    const uint32_t source = p->source[1];
    const uint32_t addresses[] = {
        [RVD_SIG] = 0xa4040010u, [RVD_IRQ] = 0xa4300008u, [RVD_CURRENT] = 0xa4100008u,
        [RVP_PRE] = 0xa4040010u, [RVP_POST] = 0xa4040010u, [RVP_MARKER] = 0xa4000000u + RVP_MARK_DMEM,
    };
    const unsigned target = rvp_centers[observer][worker] + shot->offset;
    const struct rvp_plan plan = {
        {RVD_FIRST_AGE, RVD_FIRST_AGE, 0xa4040008u, RVD_BYTES - 1, 0xa4100004u, end,
         addresses[observer], target},
        observer == RVP_PRE ? 1 : observer == RVP_POST ? 2 : 0,
    };
    r->key = key | (shot->form << 11);
    r->observer = observer;
    r->target = target;
    if (!rvd_stage(p, source)) {
        r->flags = BAD_SETUP;
        goto record;
    }
    rvp_form(p, shot->form);
    dmem[RVP_MARK_DMEM / 4 - 1] = GUARD;
    dmem[RVP_MARK_DMEM / 4] = RVP_OLD_MARK;
    dmem[RVP_MARK_DMEM / 4 + 1] = ~GUARD;
    rvp_patch(accu_rvp_phase, rvc_branch(*accu_rvp_phase, rvp_pc(accu_rvp_phase),
                                        rvp_pc(accu_rvp_sled_end) - phase * 8));
    rvp_patch(accu_rvp_offer_a, joint ? *accu_rvp_offer_a : 0);
    rvp_patch(accu_rvp_offer_b, joint ? *accu_rvp_offer_b : 0);
    r->ri_before = *ri_select;
    vi[0] = 0x13016;
    sync_bus();
    typedef unsigned rvp_sampler(const struct rvp_plan *, struct rvd_clock *);
    if (((rvp_sampler *)(uintptr_t)p->cpu)(&plan, &r->clock)) {
        r->flags = BAD_PHASE | RVD_NO_CLOCK;
        goto record;
    }

    r->ri_after = *ri_select;
    r->mi = *mi;
    r->pc = *pc;
    r->status = sp[4];
    r->mem = sp[0];
    r->cursor = sp[1];
    r->len = sp[2];
    r->start = dp[0];
    r->end = dp[1];
    r->current = dp[2];
    r->dp_status = dp[3];
    sp[4] = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_INTR;
    if (joint)
        *mi_mode_word = 0x800;
    sync_bus();
    r->ack = *mi;

    const struct rvd_clock *const c = &r->clock;
    if (!quiet() || c->edge_hi - c->edge_lo > 128 || c->stop - c->edge_hi > 128 ||
        c->release_lo - c->edge_hi - RVD_RELEASE_AGE > 24 ||
        c->release_hi - c->release_lo > 80 ||
        c->a_lo - c->release_hi - plan.observe.a_age > 16 ||
        c->b_lo - c->a_hi > 24 || c->tap_hi - c->tap_lo > 128 ||
        c->close - c->release_hi < RVD_WAIT_AGE)
        r->flags |= BAD_PHASE;
    if (observer == RVP_PRE) {
        if (!(c->value & SP_STATUS_HALTED) || c->release_lo - c->tap_hi > 64)
            r->flags |= RVD_BAD_SAMPLE;
    } else if (observer == RVP_POST) {
        if (c->tap_lo - c->release_hi > 32 || c->a_lo - c->tap_hi > 64 || (c->value & DMA_FLAGS))
            r->flags |= RVD_BAD_SAMPLE;
    } else if (c->tap_lo - c->release_hi - target > 16) {
        r->flags |= BAD_PHASE;
    }
    const uint32_t terminal = SP_STATUS_HALTED | SP_STATUS_BROKE | SP_STATUS_SIG0;
    if (!(r->mi & SP_IRQ) || (r->status & (terminal | DMA_FLAGS)) != terminal || r->pc != p->stop + 4 ||
        r->mem != RVD_LOCAL + (joint ? RVD_BYTES : 0) || r->cursor != source + (joint ? RVD_BYTES : 0))
        r->flags |= BAD_RSP;
    if (!!(r->mi & RVD_MI_DP) != joint || r->start != p->list ||
        r->end != (joint ? end : p->list) || r->current != r->end || (r->dp_status & RVD_DP_ACTIVE))
        r->flags |= RVD_BAD_DP;
    if (r->ack & (SP_IRQ | RVD_MI_DP))
        r->flags |= BAD_ACK;
    if (observer == RVD_CURRENT &&
        (c->value < p->list || c->value > r->current || (c->value - p->list) % 8))
        r->flags |= RVD_BAD_SAMPLE;
    if (observer == RVP_MARKER && c->value != RVP_OLD_MARK && c->value != RVP_MARK_WORD)
        r->flags |= RVD_BAD_SAMPLE;
    const unsigned marker = shot->form == RVP_SPLIT_MARK ? RVP_MARK_WORD : RVP_OLD_MARK;
    if (dmem[RVP_MARK_DMEM / 4] != marker ||
        dmem[RVP_MARK_DMEM / 4 - 1] != GUARD || dmem[RVP_MARK_DMEM / 4 + 1] != ~GUARD)
        r->flags |= BAD_DATA;
    r->flags |= rvd_check_words(r, want);

record:
    p->failed |= r->flags;
}

static RVP_TEXT(run) void rvp_run(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    if (!accu_probe_claim_rdp_sp_video(result))
        return;
    struct rvd_report *const p = (void *)ACCU_SCRATCH(probe_packet);
    memset(p, 0, sizeof *p);
    p->magic = 0x52565031; /* RVP1 */
    p->version = 1;
    p->mode = RVP_SCOPE;
    p->row_bytes = sizeof(struct rvd_row);
    p->imem = RVI_IMEM;
    p->body = RVI_IMEM + 4 * (accu_rvi_body - accu_rvi_worker);
    p->signal = RVI_IMEM + 4 * (accu_rvi_signal - accu_rvi_worker);
    p->stop = RVI_IMEM + 4 * (accu_rvi_break - accu_rvi_worker);
    p->cpu = rvp_pc(accu_rvp_cpu);
    p->release = rvp_pc(accu_rvp_release);
    p->offer_a = rvp_pc(accu_rvp_offer_a);
    p->offer_b = rvp_pc(accu_rvp_offer_b);
    p->tap = rvp_pc(accu_rvp_tap);
    p->list = RVD_LIST;
    p->source[0] = RVD_SAME_PAGE;
    p->source[1] = RVD_OTHER_PAGE;
    p->bytes = RVD_BYTES;
    p->local = RVD_LOCAL;

    if (!accu_probe_quiet_ntsc_video() || !quiet() ||
        !auxiliary(accu_rvi_save, accu_rvi_save_end)) {
        p->failed = BAD_SETUP;
        goto report;
    }
    const uint32_t status = C0_STATUS();
    C0_WRITE_STATUS(status & ~1u);
    restore_inputs();
    prepare();
    rvd_init_memory(p);
    if (!rvp_install(p)) {
        p->failed = BAD_SETUP;
        goto restore;
    }

    const enum kernel kernels[] = {MAC_INDEPENDENT, LQV_IMMEDIATE};
    for (unsigned w = 0; w < 2; ++w)
        memcpy(p->work[w], accu_rvi_bodies + kernels[w] * RVI_SLOTS, sizeof p->work[w]);

    for (unsigned visit = 0; visit < VISITS && !(p->failed & RVD_ABORT); ++visit)
        for (unsigned w = 0; w < 2 && !(p->failed & RVD_ABORT); ++w) {
            const unsigned worker = w ^ visit;
            struct output want;
            expected(kernels[worker], &want);
            for (unsigned i = 0; i < RVI_SLOTS; ++i)
                imem[p->body / 4 + i] = p->work[worker][i];
            sync_bus();
            for (unsigned j = 0; j < 2 * RVP_PHASES && !(p->failed & RVD_ABORT); ++j) {
                const unsigned phase_arm = visit ? 2 * RVP_PHASES - 1 - j : j;
                const unsigned key = ((phase_arm % RVP_PHASES) << 9) | (visit << 8) | (worker << 5) | 8 |
                                     (phase_arm >= RVP_PHASES ? RVD_BOTH : 0);
                /* Reciprocal order does not change which requester offers first. */
                for (unsigned i = 0; i < RVP_SHOTS && !(p->failed & RVD_ABORT); ++i)
                    rvp_visit(p, key, &rvp_shots[visit ? RVP_SHOTS - 1 - i : i], &want);
            }
        }
restore:
    if (!auxiliary(accu_rvi_restore, accu_rvi_restore_end))
        p->failed |= BAD_RESTORE;
    C0_WRITE_STATUS(status);
report:
    accu_probe_capture(ACCU_RSP_FOREGROUND, p, offsetof(struct rvd_report, rows) + p->count * sizeof p->rows[0]);
    accu_exact(result, p->failed, 0);
}
