#define RVA_TEXT(name) __attribute__((noipa, section(".text.accu64.after_scopes.final.39.rsp_access." #name)))
#define RVA_DATA __attribute__((section(".rodata.accu64.after_scopes.final.39.rsp_access")))

enum { RVA_STOPPED_320, RVA_CLOSED_320, RVA_VISIBLE, RVA_STOPPED_0, RVA_CLOSED_0, RVA_VIDEO_MODES };
enum { RVA_MI, RVA_STATUS, RVA_STORE, RVA_SYNC, RVA_READBACK, RVA_SLOTS };
enum {
    RVA_FULL = (1 << RVA_SLOTS) - 1,
    RVA_MARKER = 0x380, RVA_UNTOUCHED = 0x713a53c1,
    RVA_CONTROL = 0x13016, RVA_HORIZONTAL = 0x006c02ec, RVA_VERTICAL = 0x002501ff,
    RVA_EMPTY = 0x03ff0000, RVA_COMPARE_PENDING = 190, RVA_COMPARE_CLEAR = 240,
    RVA_RELEASE_AGE = 192, RVA_OPEN_AGE = 384,
};
static const uint8_t rva_masks[] RVA_DATA = {
    RVA_FULL, RVA_FULL ^ (1 << RVA_MI), RVA_FULL ^ (1 << RVA_STATUS),
    RVA_FULL ^ (1 << RVA_STORE), RVA_FULL ^ (1 << RVA_SYNC),
    RVA_FULL ^ (1 << RVA_READBACK), 0,
};
enum { RVA_VARIANTS = sizeof rva_masks, RVA_CELLS = RVA_VIDEO_MODES * 2 * 2 * 2 * RVA_VARIANTS };

extern const uint32_t accu_rva_cpu[], accu_rva_cpu_end[], accu_rva_body[], accu_rva_release[];
extern const uint32_t accu_rva_mi[], accu_rva_status[], accu_rva_store[], accu_rva_sync[], accu_rva_readback[];
extern const uint32_t accu_rva_shams[], accu_rva_worker[], accu_rva_worker_end[];
static const uint32_t *const rva_slots[] RVA_DATA = {
    accu_rva_mi, accu_rva_status, accu_rva_store, accu_rva_sync, accu_rva_readback,
};

struct rva_plan {
    uint32_t kernel, status, control, release, mi, sp, readback;
};
struct rva_clock {
    uint32_t beam_lo, beam_hi, release_lo, release_hi, beam, status;
    uint32_t opening, mi_close, status_close, store_close, sync_close, readback_close;
    uint32_t mi, sp, readback, mi_dep, status_dep, readback_dep;
};
struct rva_row {
    uint32_t visit, video, exl, pending, running, mask, flags;
    struct rva_clock clock;
    uint32_t control, h_start, v_start, width, origin, compare;
    uint32_t ri_before, ri_after, beam_after, mi_after, sp_after, marker, pc, ack;
};
struct rva_report {
    uint32_t magic, version, count, flags, stride, code, body, release, slots[RVA_SLOTS];
    uint32_t imem, dmem, base_status, old_mask, scanout, worker_hash;
    struct rva_row rows[VISITS * RVA_CELLS];
};

#define rva (*(struct rva_report *)ACCU_SCRATCH(probe_packet))
#define RVA_SCANOUT ACCU_SCRATCH(rdp_suffix_scan)
_Static_assert(sizeof(struct rva_plan) == 28 && sizeof(struct rva_clock) == 72 &&
               offsetof(struct rva_clock, opening) == 24 && offsetof(struct rva_clock, mi) == 48 &&
               offsetof(struct rva_clock, readback_dep) == 68 && sizeof(struct rva_row) == 156 &&
               offsetof(struct rva_report, rows) == 76 &&
               sizeof rva <= ACCU_probe_packet_BYTES, "MI and SP access packet layout");
_Static_assert(ACCU_rdp_suffix_scan_BYTES == 320 * 240 * 2 &&
               FG_CODE_OFFSET + FG_CODE_BYTES <= ACCU_rdp_suffix_scan_OFFSET,
               "Scanout and the CPU image do not overlap");
ACCU_SCRATCH_BEFORE(rdp_suffix_scan, probe_packet);

static inline uint32_t rva_code_pc(const uint32_t *at)
{
    return ACCU_SCRATCH_BASE + FG_CODE_OFFSET + 4 * (at - accu_rva_cpu);
}

static RVA_TEXT(restore) void rva_restore(void)
{
    *rvc_mask = 0x555;
    vi[4] = 0;
    sp[4] = STOP_SP;
    sync_bus();
    uint32_t command = 0;
    for (unsigned i = 0; i < 6; ++i)
        command |= (rva.old_mask & (1u << i) ? 2u : 1u) << (2 * i);
    *rvc_mask = command;
    sync_bus();
    accu_probe_restore_sp_video();
}

static inline bool rva_stopped(unsigned video)
{
    return video == RVA_STOPPED_320 || video == RVA_STOPPED_0;
}

static inline unsigned rva_width(unsigned video)
{
    return video <= RVA_VISIBLE ? 320 : 0;
}

static RVA_TEXT(stage) bool rva_stage(struct rva_row *r)
{
    accu_vi_stop_scanout();
    if ((sp[4] & DMA_FLAGS) || (*mi & (SP_IRQ | RVD_MI_DP)))
        return false;
    sp[4] = STOP_SP;
    *pc = RVI_IMEM;
    dmem[RVA_MARKER / 4] = RVA_UNTOUCHED;
    dmem[RVA_MARKER / 4 - 1] = GUARD;
    dmem[RVA_MARKER / 4 + 1] = ~GUARD;
    vi[2] = rva_width(r->video);
    vi[3] = 1023;
    vi[4] = 0;
    sync_bus();

    for (unsigned i = 0; i < RVA_SLOTS; ++i) {
        volatile uint32_t *const instruction = (void *)rva.slots[i];
        *(volatile uint32_t *)UncachedAddr((void *)instruction) =
            r->mask & (1u << i) ? *rva_slots[i] : accu_rva_shams[i];
        inst_cache_hit_invalidate((void *)instruction, 4);
    }
    sync_bus();
    if (!accu_vi_start_scanout(RVA_CONTROL, r->video == RVA_VISIBLE ? RVA_HORIZONTAL : 0,
                                r->video == RVA_VISIBLE ? RVA_VERTICAL : RVA_EMPTY))
        return false;
    vi[3] = r->pending ? RVA_COMPARE_PENDING : RVA_COMPARE_CLEAR;
    vi[4] = 0;
    sync_bus();
    return !(*mi & (RVC_MASK_VI | SP_IRQ | RVD_MI_DP));
}

static RVA_TEXT(visit) void rva_visit(struct rva_row *r)
{
    if (!rva_stage(r)) {
        r->flags = BAD_SETUP;
        return;
    }
    const uint32_t pending = r->pending ? RVC_MASK_VI : 0;
    const uint32_t halted = r->running ? 0 : SP_STATUS_HALTED;
    const uint32_t signal = r->mask & (1 << RVA_STORE) ? SP_STATUS_SIG0 : 0;
    const struct rva_plan plan = {
        rva.base_status, rva.base_status | (r->exl << 1),
        rva_stopped(r->video) ? 0 : RVA_CONTROL,
        r->running ? SP_WSTATUS_CLEAR_HALT : SP_WSTATUS_SET_HALT,
        pending, halted, halted | signal,
    };
    r->ri_before = *ri_select;
    typedef unsigned rva_sampler(const struct rva_plan *, struct rva_clock *, uintptr_t);
    if (((rva_sampler *)(uintptr_t)rva.code)(&plan, &r->clock, rva.code)) {
        r->flags = BAD_PHASE;
        return;
    }

    r->ri_after = *ri_select;
    r->mi_after = *mi;
    r->sp_after = sp[4];
    r->pc = *pc; /* Active PC readback is a diagnostic; the DMEM marker verifies execution. */
    r->marker = dmem[RVA_MARKER / 4];
    r->beam_after = vi[4];
    r->control = vi[0];
    r->origin = vi[1];
    r->width = vi[2];
    r->compare = vi[3];
    r->h_start = vi[9];
    r->v_start = vi[10];
    sp[4] = STOP_SP;
    vi[4] = 0;
    sync_bus();
    r->ack = *mi;

    const struct rva_clock *const c = &r->clock;
    if (c->status != plan.status || C0_STATUS() != plan.kernel)
        r->flags |= BAD_CPU;
    if ((c->beam & 0x3fe) != 192 || c->beam_hi - c->beam_lo > 128 ||
        c->release_lo - c->beam_hi - RVA_RELEASE_AGE > 16 ||
        c->release_hi - c->release_lo > 128 || c->opening - c->beam_hi - RVA_OPEN_AGE > 16 ||
        c->readback_close - c->opening > 256 ||
        (!rva_stopped(r->video) && (r->beam_after & 0x3fe) != 192))
        r->flags |= BAD_PHASE;
    if (r->control != plan.control || r->h_start != (r->video == RVA_VISIBLE ? RVA_HORIZONTAL : 0) ||
        r->v_start != (r->video == RVA_VISIBLE ? RVA_VERTICAL : RVA_EMPTY) ||
        r->origin != rva.scanout || r->width != rva_width(r->video) ||
        r->compare != (r->pending ? RVA_COMPARE_PENDING : RVA_COMPARE_CLEAR))
        r->flags |= BAD_SETUP;
    if ((c->mi & (RVC_MASK_VI | SP_IRQ | RVD_MI_DP)) != pending ||
        (r->mi_after & (RVC_MASK_VI | SP_IRQ | RVD_MI_DP)) != pending ||
        c->mi_dep != pending || (r->ack & (RVC_MASK_VI | SP_IRQ | RVD_MI_DP)))
        r->flags |= BAD_ACK;
    const uint32_t sp_mask = SP_STATUS_HALTED | SP_STATUS_BROKE | DMA_FLAGS | SP_STATUS_SIG0;
    if ((c->sp & sp_mask) != halted || c->status_dep != halted ||
        (r->sp_after & sp_mask) != (halted | signal) ||
        (c->readback & (sp_mask & ~SP_STATUS_SIG0)) != halted ||
        c->readback_dep != (c->readback & SP_STATUS_SIG0) ||
        ((r->mask & (1 << RVA_SYNC)) && c->readback_dep != signal) ||
        (!signal && c->readback_dep) ||
        r->marker != (r->running ? 0 : RVA_UNTOUCHED) ||
        (!r->running && r->pc != RVI_IMEM) ||
        (sp[4] & (SP_STATUS_HALTED | SP_STATUS_SIG0 | DMA_FLAGS)) != SP_STATUS_HALTED)
        r->flags |= BAD_RSP;
    if (dmem[RVA_MARKER / 4 - 1] != GUARD || dmem[RVA_MARKER / 4 + 1] != ~GUARD)
        r->flags |= BAD_DATA;
}

static RVA_TEXT(run) void rva_run(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    if (!accu_probe_claim_sp_video(result))
        return;
    memset(&rva, 0, sizeof rva);
    rva.magic = 0x52564131; /* RVA1 */
    rva.version = 1;
    rva.stride = sizeof(struct rva_row);
    rva.code = rva_code_pc(accu_rva_cpu);
    rva.body = rva_code_pc(accu_rva_body);
    rva.release = rva_code_pc(accu_rva_release);
    rva.imem = RVI_IMEM;
    rva.dmem = RVA_MARKER;
    rva.scanout = PhysicalAddr(RVA_SCANOUT);
    rva.old_mask = *rvc_mask;
    rva.base_status = C0_STATUS() & ~0xff07u;
    accu_on_cleanup(rva_restore);
    const size_t bytes = 4 * (accu_rva_cpu_end - accu_rva_cpu);
    if (bytes > FG_CODE_BYTES || (rva.base_status & 0x400018u) ||
        !accu_probe_quiet_ntsc_video() || !quiet()) {
        rva.flags = BAD_SETUP;
        goto done;
    }

    C0_WRITE_STATUS(rva.base_status);
    *rvc_mask = 0x555;
    memset(RVA_SCANOUT, 0x5a, ACCU_rdp_suffix_scan_BYTES);
    data_cache_hit_writeback_invalidate(RVA_SCANOUT, ACCU_rdp_suffix_scan_BYTES);
    vi[1] = rva.scanout;
    vi[11] = 0x000e0204;
    vi[12] = 0x200;
    vi[13] = 0x400;
    accu_install_code((void *)rva.code, accu_rva_cpu, bytes);
    for (unsigned i = 0; i < RVA_SLOTS; ++i)
        rva.slots[i] = rva_code_pc(rva_slots[i]);
    install(accu_rva_worker, accu_rva_worker_end);
    for (unsigned i = 0; i < (unsigned)(accu_rva_worker_end - accu_rva_worker); ++i)
        rva.worker_hash = rvd_hash(rva.worker_hash, imem[RVI_IMEM / 4 + i]);
    sync_bus();

    for (unsigned visit = 0; visit < VISITS && !rva.flags; ++visit)
        for (unsigned i = 0; i < RVA_CELLS && !rva.flags; ++i) {
            unsigned cell = visit ? RVA_CELLS - 1 - i : i;
            struct rva_row *const row = &rva.rows[rva.count++];
            row->visit = visit;
            row->mask = rva_masks[cell % RVA_VARIANTS];
            cell /= RVA_VARIANTS;
            row->running = cell & 1;
            row->pending = (cell >> 1) & 1;
            row->exl = (cell >> 2) & 1;
            row->video = cell >> 3;
            rva_visit(row);
            rva.flags |= row->flags;
        }

done:
    accu_probe_capture(ACCU_RSP_FOREGROUND, &rva, offsetof(struct rva_report, rows) + rva.count * rva.stride);
    accu_exact(result, rva.flags, 0);
}
