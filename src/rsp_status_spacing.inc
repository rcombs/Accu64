#define RSB_TEXT(name) __attribute__((noipa, section(".text.accu64.after_scopes.final.41.rsp_status_spacing." #name)))
#define RSB_DATA __attribute__((section(".rodata.accu64.after_scopes.final.41.rsp_status_spacing")))

enum {
    RSB_ROUTE_WORD = 1, RSB_STORE_WORD = 2, RSB_SYNC_WORD = 3, RSB_LOAD_WORD = 5, RSB_RETURN_WORD = 6,
    RSB_SLED_NOPS = 32, RSB_NEAR_ROUTES = 6, RSB_LONG_ROUTES = 8, RSB_ARMS = 4,
};
static const uint8_t rsb_nops[RSB_LONG_ROUTES] RSB_DATA = {0, 0, 1, 2, 4, 8, 16, 32};
struct rsb_command { uint32_t word, initial, final; };
static const struct rsb_command rsb_commands[] RSB_DATA = {
    {SP_WSTATUS_SET_SIG0, 0, SP_STATUS_SIG0},
    {SP_WSTATUS_SET_SIG0, SP_STATUS_SIG0, SP_STATUS_SIG0},
    {SP_WSTATUS_CLEAR_SIG0, SP_STATUS_SIG0, 0},
    {0, 0, 0},
    {0, SP_STATUS_SIG0, SP_STATUS_SIG0},
};
enum {
    RSB_COMMANDS = sizeof rsb_commands / sizeof *rsb_commands,
    RSB_ROUTES_TOTAL = RSB_LONG_ROUTES + 3 * RSB_NEAR_ROUTES,
    RSB_CELLS = RSB_ROUTES_TOTAL * RSB_COMMANDS * RSB_ARMS,
};
extern const uint32_t accu_rva_prefill_end[];
extern const uint32_t accu_rsb_body[], accu_rsb_body_end[], accu_rsb_store_sham[];
extern const uint32_t accu_rsb_sled[], accu_rsb_sled_return[], accu_rsb_sled_end[];

struct rsb_clock {
    uint32_t beam_lo, beam_hi, release_lo, release_hi, beam, status;
    uint32_t offer_open, load_open, return_close, use_close, fixed_close, tail_close;
    uint32_t loaded, consumed, verified, initial_seed, load_seed, command;
};
struct rsb_row {
    uint32_t visit, running, sync, route, nops, treatment, write, bus, flags;
    struct rsb_clock clock;
    uint32_t staged_sp, control, h_start, v_start, width, compare, beam_after;
    uint32_t ri_before, ri_after, mi_after, sp_after, marker, pc, ack;
};
struct rsb_report {
    uint32_t magic, version, count, flags, stride, code, body, release, offer, load, return_cut, sled;
    uint32_t sled_return, imem, dmem, base_status, old_mask, worker_hash;
    struct rsb_row rows[VISITS * RSB_CELLS];
};
#define rsb (*(struct rsb_report *)ACCU_SCRATCH(probe_packet))

_Static_assert(sizeof(struct rsb_clock) == sizeof(struct rsd_clock) &&
               offsetof(struct rsb_clock, offer_open) == offsetof(struct rsd_clock, offer_open) &&
               offsetof(struct rsb_clock, loaded) == offsetof(struct rsd_clock, loaded) &&
               offsetof(struct rsb_clock, command) == offsetof(struct rsd_clock, reserved) &&
               sizeof(struct rsb_row) == 164 && offsetof(struct rsb_report, rows) == 72 &&
               sizeof rsb <= ACCU_probe_packet_BYTES, "SP_STATUS readback spacing packet layout");

static RSB_TEXT(restore) void rsb_restore(void)
{
    *rvc_mask = 0x555;
    vi[4] = 0;
    sp[4] = STOP_SP;
    sync_bus();
    uint32_t command = 0;
    for (unsigned i = 0; i < 6; ++i)
        command |= (rsb.old_mask & (1u << i) ? 2u : 1u) << (2 * i);
    *rvc_mask = command;
    sync_bus();
    accu_probe_restore_sp_video();
}

static RSB_TEXT(stage) bool rsb_stage(struct rsb_row *r, const struct rsb_command *command)
{
    accu_vi_stop_scanout();
    if ((sp[4] & DMA_FLAGS) || (*mi & (SP_IRQ | RVD_MI_DP)))
        return false;
    sp[4] = STOP_SP;
    if (command->initial)
        sp[4] = SP_WSTATUS_SET_SIG0;
    *pc = RVI_IMEM;
    dmem[RVA_MARKER / 4] = RVA_UNTOUCHED;
    dmem[RVA_MARKER / 4 - 1] = GUARD;
    dmem[RVA_MARKER / 4 + 1] = ~GUARD;
    vi[3] = 1023;
    vi[4] = 0;

    volatile uint32_t *const body = UncachedAddr((void *)rsb.body);
    body[RSB_ROUTE_WORD] = r->route ? rvc_branch(0x10000000u, rsb.body + 4 * RSB_ROUTE_WORD,
                                                 rsb.sled_return - 4 * r->nops) : 0;
    body[RSB_STORE_WORD] = r->write ? accu_rsb_body[RSB_STORE_WORD] : *accu_rsb_store_sham;
    body[RSB_SYNC_WORD] = r->sync ? accu_rsb_body[RSB_SYNC_WORD] : 0;
    body[RSB_LOAD_WORD] = r->bus ? accu_rsb_body[RSB_LOAD_WORD] : *accu_rsd_load_sham;
    sync_bus();
    inst_cache_hit_invalidate((void *)rsb.body, (accu_rsb_body_end - accu_rsb_body) * 4);

    if (!accu_vi_start_scanout(RVA_CONTROL, 0, RVA_EMPTY))
        return false;
    vi[3] = RSD_COMPARE;
    vi[4] = 0;
    sync_bus();
    r->staged_sp = sp[4];
    const uint32_t sp_mask = SP_STATUS_HALTED | SP_STATUS_BROKE | DMA_FLAGS | SP_STATUS_SIG0;
    return (r->staged_sp & sp_mask) == (SP_STATUS_HALTED | command->initial) &&
           !(*mi & (RVC_MASK_VI | SP_IRQ | RVD_MI_DP));
}

static RSB_TEXT(visit) void rsb_visit(struct rsb_row *r)
{
    const struct rsb_command *const command = &rsb_commands[r->treatment];
    if (!rsb_stage(r, command)) {
        r->flags = BAD_SETUP;
        return;
    }
    const uint32_t halted = r->running ? 0 : SP_STATUS_HALTED;
    const uint32_t final = r->write ? command->final : command->initial;
    const struct rva_plan plan = {
        rsb.base_status, rsb.base_status, RVA_CONTROL,
        r->running ? SP_WSTATUS_CLEAR_HALT : SP_WSTATUS_SET_HALT,
        command->initial, halted | final, command->word,
    };
    r->ri_before = *ri_select;
    typedef unsigned rsb_sampler(const struct rva_plan *, struct rsb_clock *, uintptr_t);
    if (((rsb_sampler *)(uintptr_t)rsb.code)(&plan, &r->clock, rsb.code)) {
        r->flags = BAD_PHASE;
        return;
    }

    r->ri_after = *ri_select;
    r->mi_after = *mi;
    r->sp_after = sp[4];
    r->pc = *pc;
    r->marker = dmem[RVA_MARKER / 4];
    r->beam_after = vi[4];
    r->control = vi[0];
    r->width = vi[2];
    r->compare = vi[3];
    r->h_start = vi[9];
    r->v_start = vi[10];
    sp[4] = STOP_SP;
    vi[4] = 0;
    sync_bus();
    r->ack = *mi;

    const struct rsb_clock *const c = &r->clock;
    if (c->status != plan.status || C0_STATUS() != plan.kernel)
        r->flags |= BAD_CPU;
    if ((c->beam & 0x3fe) != 192 || c->beam_hi - c->beam_lo > 128 ||
        c->release_lo - c->beam_hi - RVA_RELEASE_AGE > 16 ||
        c->release_hi - c->release_lo > 128 || c->offer_open - c->beam_hi - RVA_OPEN_AGE > 16 ||
        c->load_open - c->offer_open > 96 || c->return_close - c->load_open > 128 ||
        c->use_close - c->return_close > 16 || (r->beam_after & 0x3fe) != 192)
        r->flags |= BAD_PHASE;
    if (r->control != RVA_CONTROL || r->h_start || r->v_start != RVA_EMPTY ||
        r->width != 320 || r->compare != RSD_COMPARE)
        r->flags |= BAD_SETUP;
    const uint32_t irq_mask = RVC_MASK_VI | SP_IRQ | RVD_MI_DP;
    if ((r->mi_after & irq_mask) != RVC_MASK_VI || (r->ack & irq_mask))
        r->flags |= BAD_ACK;
    const uint32_t bits = SP_STATUS_HALTED | SP_STATUS_SIG0;
    const uint32_t guard = SP_STATUS_HALTED | SP_STATUS_BROKE | DMA_FLAGS;
    if ((c->loaded & guard) != halted ||
        ((!r->bus || command->initial == final) && (c->loaded & bits) != (halted | final)) ||
        c->verified != (c->loaded & bits) || c->consumed != c->verified ||
        c->initial_seed != plan.mi || c->load_seed != plan.sp || c->command != plan.readback ||
        (r->sp_after & (guard | SP_STATUS_SIG0)) != (halted | final) ||
        r->marker != (r->running ? 0 : RVA_UNTOUCHED) ||
        (!r->running && r->pc != RVI_IMEM) ||
        (sp[4] & (guard | SP_STATUS_SIG0)) != SP_STATUS_HALTED)
        r->flags |= BAD_RSP;
    if (dmem[RVA_MARKER / 4 - 1] != GUARD || dmem[RVA_MARKER / 4 + 1] != ~GUARD)
        r->flags |= BAD_DATA;
}

static RSB_TEXT(run) void rsb_run(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    if (!accu_probe_claim_sp_video(result))
        return;
    memset(&rsb, 0, sizeof rsb);
    rsb.magic = 0x52534231; /* RSB1 */
    rsb.version = 1;
    rsb.stride = sizeof(struct rsb_row);
    rsb.code = rva_code_pc(accu_rva_cpu);
    rsb.body = rva_code_pc(accu_rva_body);
    rsb.release = rva_code_pc(accu_rva_release);
    rsb.offer = rsb.body + 4 * RSB_STORE_WORD;
    rsb.load = rsb.body + 4 * RSB_LOAD_WORD;
    rsb.return_cut = rsb.body + 4 * RSB_RETURN_WORD;
    rsb.sled = rva_code_pc(accu_rva_cpu_end);
    rsb.sled_return = rsb.sled + 4 * (accu_rsb_sled_return - accu_rsb_sled);
    rsb.imem = RVI_IMEM;
    rsb.dmem = RVA_MARKER;
    rsb.old_mask = *rvc_mask;
    rsb.base_status = C0_STATUS() & ~0xff07u;
    accu_on_cleanup(rsb_restore);

    const size_t cpu_bytes = (accu_rva_cpu_end - accu_rva_cpu) * 4;
    const size_t sled_bytes = (accu_rsb_sled_end - accu_rsb_sled) * 4;
    const size_t body_bytes = (accu_rsb_body_end - accu_rsb_body) * 4;
    if (cpu_bytes + sled_bytes > FG_CODE_BYTES || ((cpu_bytes | sled_bytes | rsb.body) & 31) ||
        body_bytes != (accu_rva_body_end - accu_rva_body) * 4 ||
        accu_rsb_sled_return - accu_rsb_sled != RSB_SLED_NOPS ||
        (*accu_rva_prefill_end & 0xffffu) != cpu_bytes ||
        (rsb.base_status & 0x400018u) || !accu_probe_quiet_ntsc_video() || !quiet()) {
        rsb.flags = BAD_SETUP;
        goto done;
    }

    C0_WRITE_STATUS(rsb.base_status);
    *rvc_mask = 0x555;
    vi[1] = 0;
    vi[2] = 320;
    vi[11] = 0x000e0204;
    vi[12] = 0x200;
    vi[13] = 0x400;
    accu_install_code((void *)rsb.code, accu_rva_cpu, cpu_bytes);
    accu_install_code((void *)rsb.body, accu_rsb_body, body_bytes);
    accu_install_code((void *)rsb.sled, accu_rsb_sled, sled_bytes);

    void *const prefill = (void *)rva_code_pc(accu_rva_prefill_end);
    const uint32_t bound = (*accu_rva_prefill_end & 0xffff0000u) | (cpu_bytes + sled_bytes);
    accu_install_code(prefill, &bound, sizeof bound);
    const uint32_t back = rvc_branch(0x10000000u, rsb.sled_return, rsb.body + 4 * RSB_SYNC_WORD);
    accu_install_code((void *)rsb.sled_return, &back, sizeof back);
    install(accu_rva_worker, accu_rva_worker_end);
    for (unsigned i = 0; i < (unsigned)(accu_rva_worker_end - accu_rva_worker); ++i)
        rsb.worker_hash = rvd_hash(rsb.worker_hash, imem[RVI_IMEM / 4 + i]);
    sync_bus();

    for (unsigned visit = 0; visit < VISITS && !rsb.flags; ++visit)
        for (unsigned i = 0; i < RSB_CELLS && !rsb.flags; ++i) {
            const unsigned cell = visit ? RSB_CELLS - 1 - i : i;
            struct rsb_row *const row = &rsb.rows[rsb.count++];
            row->visit = visit;
            row->bus = cell & 1;
            row->write = (cell >> 1) & 1;
            row->treatment = cell / RSB_ARMS % RSB_COMMANDS;
            const unsigned slot = cell / (RSB_ARMS * RSB_COMMANDS);
            const unsigned state = slot < RSB_LONG_ROUTES ? 0 : 1 + (slot - RSB_LONG_ROUTES) / RSB_NEAR_ROUTES;
            row->route = state ? (slot - RSB_LONG_ROUTES) % RSB_NEAR_ROUTES : slot;
            row->nops = rsb_nops[row->route];
            row->running = state >> 1;
            row->sync = !(state & 1);
            rsb_visit(row);
            rsb.flags |= row->flags;
        }

done:
    accu_probe_capture(ACCU_RSP_FOREGROUND, &rsb, offsetof(struct rsb_report, rows) + rsb.count * rsb.stride);
    accu_exact(result, rsb.flags, 0);
}
