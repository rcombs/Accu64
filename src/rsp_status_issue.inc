#define RSD_TEXT(name) __attribute__((noipa, section(".text.accu64.after_scopes.final.40.rsp_status_issue." #name)))

enum { RSD_ADJACENT, RSD_INDEPENDENT, RSD_SEPARATED, RSD_RETURN, RSD_SHAPES };
enum {
    RSD_COMPARE = RVA_COMPARE_PENDING,
    RSD_STORE_WORD = 1, RSD_SYNC_WORD = 2, RSD_LOAD_WORD = 4, RSD_USE_WORD = 5,
    RSD_USE_WORDS = 3, RSD_CELLS = 2 * 2 * 2 * 2 * 2 * RSD_SHAPES,
};
extern const uint32_t accu_rva_body_end[];
extern const uint32_t accu_rsd_body[], accu_rsd_body_end[], accu_rsd_load_sham[];
extern const uint32_t accu_rsd_consumers[], accu_rsd_consumers_end[];

struct rsd_clock {
    uint32_t beam_lo, beam_hi, release_lo, release_hi, beam, status;
    uint32_t offer_open, load_open, pre_use, sample_close, fixed_close, tail_close;
    uint32_t loaded, consumed, verified, independent_seed, load_seed, reserved;
};
struct rsd_row {
    uint32_t visit, width, exl, running, readback, bus, shape, flags;
    struct rsd_clock clock;
    uint32_t control, h_start, v_start, width_echo, compare;
    uint32_t ri_before, ri_after, beam_after, mi_after, sp_after, marker, pc, ack;
};
struct rsd_report {
    uint32_t magic, version, count, flags, stride, code, body, release, offer, load, use, fixed_close;
    uint32_t imem, dmem, base_status, old_mask, worker_hash;
    struct rsd_row rows[VISITS * RSD_CELLS];
};

#define rsd (*(struct rsd_report *)ACCU_SCRATCH(probe_packet))
_Static_assert(sizeof(struct rsd_clock) == sizeof(struct rva_clock) &&
               offsetof(struct rsd_clock, offer_open) == offsetof(struct rva_clock, opening) &&
               offsetof(struct rsd_clock, loaded) == offsetof(struct rva_clock, mi) &&
               offsetof(struct rsd_clock, reserved) == offsetof(struct rva_clock, readback_dep) &&
               sizeof(struct rsd_row) == 156 && offsetof(struct rsd_report, rows) == 68 &&
               sizeof rsd <= ACCU_probe_packet_BYTES, "SP return and dependent issue packet layout");

static RSD_TEXT(restore) void rsd_restore(void)
{
    *rvc_mask = 0x555;
    vi[4] = 0;
    sp[4] = STOP_SP;
    sync_bus();
    uint32_t command = 0;
    for (unsigned i = 0; i < 6; ++i)
        command |= (rsd.old_mask & (1u << i) ? 2u : 1u) << (2 * i);
    *rvc_mask = command;
    sync_bus();
    accu_probe_restore_sp_video();
}

static RSD_TEXT(stage) bool rsd_stage(const struct rsd_row *r)
{
    accu_vi_stop_scanout();
    if ((sp[4] & DMA_FLAGS) || (*mi & (SP_IRQ | RVD_MI_DP)))
        return false;
    sp[4] = STOP_SP;
    *pc = RVI_IMEM;
    dmem[RVA_MARKER / 4] = RVA_UNTOUCHED;
    dmem[RVA_MARKER / 4 - 1] = GUARD;
    dmem[RVA_MARKER / 4 + 1] = ~GUARD;
    vi[2] = r->width;
    vi[3] = 1023;
    vi[4] = 0;

    volatile uint32_t *const body = UncachedAddr((void *)rsd.body);
    body[RSD_STORE_WORD] = r->readback ? accu_rsd_body[RSD_STORE_WORD] : accu_rva_shams[RVA_STORE];
    body[RSD_SYNC_WORD] = r->readback ? accu_rsd_body[RSD_SYNC_WORD] : accu_rva_shams[RVA_SYNC];
    body[RSD_LOAD_WORD] = r->bus ? accu_rsd_body[RSD_LOAD_WORD] : *accu_rsd_load_sham;
    const uint32_t *const use = accu_rsd_consumers + r->shape * RSD_USE_WORDS;
    for (unsigned i = 0; i < RSD_USE_WORDS; ++i)
        body[RSD_USE_WORD + i] = use[i];
    sync_bus();
    inst_cache_hit_invalidate((void *)rsd.body, (accu_rsd_body_end - accu_rsd_body) * 4);

    if (!accu_vi_start_scanout(RVA_CONTROL, 0, RVA_EMPTY))
        return false;
    vi[3] = RSD_COMPARE;
    vi[4] = 0;
    sync_bus();
    return !(*mi & (RVC_MASK_VI | SP_IRQ | RVD_MI_DP));
}

static RSD_TEXT(visit) void rsd_visit(struct rsd_row *r)
{
    if (!rsd_stage(r)) {
        r->flags = BAD_SETUP;
        return;
    }
    const uint32_t status_mask = SP_STATUS_HALTED | SP_STATUS_SIG0;
    const uint32_t expected = (r->running ? 0 : SP_STATUS_HALTED) | (r->readback ? SP_STATUS_SIG0 : 0);
    const struct rva_plan plan = {
        rsd.base_status, rsd.base_status | (r->exl << 1), RVA_CONTROL,
        r->running ? SP_WSTATUS_CLEAR_HALT : SP_WSTATUS_SET_HALT,
        expected ^ status_mask, expected, 0,
    };
    r->ri_before = *ri_select;
    typedef unsigned rsd_sampler(const struct rva_plan *, struct rsd_clock *, uintptr_t);
    if (((rsd_sampler *)(uintptr_t)rsd.code)(&plan, &r->clock, rsd.code)) {
        r->flags = BAD_PHASE;
        return;
    }
    struct rsd_clock *const c = &r->clock;
    if (r->shape != RSD_RETURN)
        c->pre_use = 0; /* The adjacent and independent-gap arms have no such MFC0. */
    r->ri_after = *ri_select;
    r->mi_after = *mi;
    r->sp_after = sp[4];
    r->pc = *pc;
    r->marker = dmem[RVA_MARKER / 4];
    r->beam_after = vi[4];
    r->control = vi[0];
    r->width_echo = vi[2];
    r->compare = vi[3];
    r->h_start = vi[9];
    r->v_start = vi[10];
    sp[4] = STOP_SP;
    vi[4] = 0;
    sync_bus();
    r->ack = *mi;

    if (c->status != plan.status || C0_STATUS() != plan.kernel)
        r->flags |= BAD_CPU;
    if ((c->beam & 0x3fe) != 192 || c->beam_hi - c->beam_lo > 128 ||
        c->release_lo - c->beam_hi - RVA_RELEASE_AGE > 16 ||
        c->release_hi - c->release_lo > 128 || c->offer_open - c->beam_hi - RVA_OPEN_AGE > 16 ||
        c->load_open - c->offer_open > 64 || c->fixed_close - c->load_open > 128 ||
        (r->shape == RSD_RETURN && (c->pre_use - c->load_open > c->sample_close - c->load_open)) ||
        c->sample_close - c->load_open > c->fixed_close - c->load_open ||
        (r->beam_after & 0x3fe) != 192)
        r->flags |= BAD_PHASE;
    if (r->control != RVA_CONTROL || r->h_start || r->v_start != RVA_EMPTY ||
        r->width_echo != r->width || r->compare != RSD_COMPARE)
        r->flags |= BAD_SETUP;
    const uint32_t irq_mask = RVC_MASK_VI | SP_IRQ | RVD_MI_DP;
    if ((r->mi_after & irq_mask) != RVC_MASK_VI || (r->ack & irq_mask))
        r->flags |= BAD_ACK;
    const uint32_t sp_mask = status_mask | SP_STATUS_BROKE | DMA_FLAGS;
    if ((c->loaded & sp_mask) != expected || c->verified != expected ||
        c->independent_seed != plan.mi || c->load_seed != plan.sp ||
        c->consumed != (r->shape == RSD_INDEPENDENT ? plan.mi : expected) ||
        (r->sp_after & sp_mask) != expected ||
        r->marker != (r->running ? 0 : RVA_UNTOUCHED) ||
        (!r->running && r->pc != RVI_IMEM) ||
        (sp[4] & sp_mask) != SP_STATUS_HALTED)
        r->flags |= BAD_RSP;
    if (dmem[RVA_MARKER / 4 - 1] != GUARD || dmem[RVA_MARKER / 4 + 1] != ~GUARD)
        r->flags |= BAD_DATA;
}

static RSD_TEXT(run) void rsd_run(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    if (!accu_probe_claim_sp_video(result))
        return;
    memset(&rsd, 0, sizeof rsd);
    rsd.magic = 0x52534431; /* RSD1 */
    rsd.version = 1;
    rsd.stride = sizeof(struct rsd_row);
    rsd.code = rva_code_pc(accu_rva_cpu);
    rsd.body = rva_code_pc(accu_rva_body);
    rsd.release = rva_code_pc(accu_rva_release);
    rsd.offer = rsd.body + 4 * RSD_STORE_WORD;
    rsd.load = rsd.body + 4 * RSD_LOAD_WORD;
    rsd.use = rsd.body + 4 * RSD_USE_WORD;
    rsd.fixed_close = rsd.body + 4 * (RSD_USE_WORD + RSD_USE_WORDS);
    rsd.imem = RVI_IMEM;
    rsd.dmem = RVA_MARKER;
    rsd.old_mask = *rvc_mask;
    rsd.base_status = C0_STATUS() & ~0xff07u;
    accu_on_cleanup(rsd_restore);
    const size_t bytes = 4 * (accu_rva_cpu_end - accu_rva_cpu);
    const size_t body_bytes = 4 * (accu_rsd_body_end - accu_rsd_body);
    if (bytes > FG_CODE_BYTES || body_bytes != (accu_rva_body_end - accu_rva_body) * 4 ||
        accu_rsd_consumers_end - accu_rsd_consumers != RSD_SHAPES * RSD_USE_WORDS ||
        rsd.load != rva_code_pc(accu_rva_status) || (rsd.body & 31) ||
        (rsd.base_status & 0x400018u) || !accu_probe_quiet_ntsc_video() || !quiet()) {
        rsd.flags = BAD_SETUP;
        goto done;
    }

    C0_WRITE_STATUS(rsd.base_status);
    *rvc_mask = 0x555;
    vi[1] = 0;
    vi[11] = 0x000e0204;
    vi[12] = 0x200;
    vi[13] = 0x400;
    accu_install_code((void *)rsd.code, accu_rva_cpu, bytes);
    accu_install_code((void *)rsd.body, accu_rsd_body, body_bytes);
    install(accu_rva_worker, accu_rva_worker_end);
    for (unsigned i = 0; i < (unsigned)(accu_rva_worker_end - accu_rva_worker); ++i)
        rsd.worker_hash = rvd_hash(rsd.worker_hash, imem[RVI_IMEM / 4 + i]);
    sync_bus();

    for (unsigned visit = 0; visit < VISITS && !rsd.flags; ++visit)
        for (unsigned i = 0; i < RSD_CELLS && !rsd.flags; ++i) {
            unsigned cell = visit ? RSD_CELLS - 1 - i : i;
            struct rsd_row *const row = &rsd.rows[rsd.count++];
            row->visit = visit;
            row->shape = cell % RSD_SHAPES;
            cell /= RSD_SHAPES;
            row->bus = cell & 1;
            row->readback = (cell >> 1) & 1;
            row->running = (cell >> 2) & 1;
            row->exl = (cell >> 3) & 1;
            row->width = (cell >> 4) * 320;
            rsd_visit(row);
            rsd.flags |= row->flags;
        }

done:
    accu_probe_capture(ACCU_RSP_FOREGROUND, &rsd, offsetof(struct rsd_report, rows) + rsd.count * rsd.stride);
    accu_exact(result, rsd.flags, 0);
}
