#define HFP_TEXT(name) __attribute__((noipa, section(".text.accu64.after_scopes.final.46.rsp_halt_phase." #name)))
#define HFP_DATA __attribute__((section(".rodata.accu64.after_scopes.final.46.rsp_halt_phase")))

enum { HFP_BRANCH, HFP_DELAY, HFP_LINEAR, HFP_NATURAL, HFP_PROGRAMS };
enum { HFP_STATUS, HFP_PC, HFP_MARKERS };
enum {
    HFP_PAIRS = 64, HFP_SPACINGS = 16, HFP_LATE_NOPS = 8, HFP_BREAK_OFFSET = 0x80, HFP_RESTART = 0xb00,
    HFP_MARK = 0x030, HFP_FIRST = 0x140, HFP_SECOND = 0x144, HFP_TARGET = 0x148,
    HFP_ROUTE_OFFSET = 0x2a0, HFP_TOTAL = VISITS * RVP_PHASES * (3 * 56 + 8),
    HFP_BAD_RESTART = 0x1000,
};
static const uint8_t hfp_late_spacings[] HFP_DATA = {0, 3, 7, 15};

struct hfp_row {
    uint32_t key, spacing, tap_delay, flags;
    struct rvd_clock clock;
    uint32_t initial_status, status, pc, mi, marker_lo, marker_hi, marker_guard;
    uint32_t restart_readback, restart_status, restart_pc, restart_mi, first, second, target, ack;
    uint32_t ri_before, ri_after, mem_before, dram_before, mem_after, dram_after;
};
struct hfp_report {
    uint32_t magic, version, count, failed, stride, cpu, release, halt, tap, route;
    uint32_t imem, pairs, natural_break, restart, marker, phases;
    struct hfp_row rows[HFP_TOTAL];
};
struct hfp_work {
    struct rvp_plan plan;
    uint32_t neutral;
    struct hfp_row row;
};
#define hfp_live (*(struct hfp_work *)ACCU_SCRATCH(rsp_halt_live))
ACCU_SCRATCH_CHECK(rsp_halt_live, sizeof(struct hfp_work), 32);
ACCU_SCRATCH_BEFORE(rsp_halt_live, probe_packet);
_Static_assert(sizeof(struct hfp_row) == 152 && sizeof(struct hfp_report) <= ACCU_probe_packet_BYTES &&
               HFP_MARK + HFP_PAIRS * 4 < HFP_FIRST && HFP_TARGET + 8 < RVI_SAVED &&
               RVI_IMEM + HFP_PAIRS * 16 < HFP_RESTART && HFP_RESTART + 16 < 4096 &&
               FG_CODE_OFFSET + FG_CODE_BYTES <= ACCU_rsp_halt_live_OFFSET,
               "Forced halt report, local program and warm CPU placement");

extern const uint32_t accu_hfp_route[], accu_hfp_route_end[], accu_hfp_halt_open[], accu_hfp_halt_store[];
extern const uint32_t accu_hfp_observer_phase[], accu_hfp_observer[], accu_hfp_tap_call[], accu_hfp_wait_jump[];

static HFP_TEXT(path) bool hfp_path(unsigned spacing, unsigned late, bool natural)
{
    const unsigned start = rvp_pc(accu_rvp_cpu) + HFP_ROUTE_OFFSET;
    const unsigned words = accu_hfp_route_end - accu_hfp_route;
    const unsigned stop = accu_hfp_halt_open - accu_hfp_route;
    const unsigned branch = accu_hfp_observer_phase - accu_hfp_route;
    const unsigned observe = accu_hfp_observer - accu_hfp_route;
    const unsigned tap = accu_hfp_tap_call - accu_hfp_route;
    const unsigned wait = accu_hfp_wait_jump - accu_hfp_route;
    if (stop != HFP_SPACINGS || words * 4 + HFP_ROUTE_OFFSET > FG_CODE_BYTES ||
        start <= rvp_pc(accu_rvp_tap) + 16 || late > HFP_LATE_NOPS)
        return false;
    uint32_t route[64];
    memcpy(route, accu_hfp_route, words * 4);
    if (natural)
        route[accu_hfp_halt_store - accu_hfp_route] = 0;
    route[branch] = rvc_branch(0x10000000u, start + branch * 4, start + (observe - late) * 4);
    route[tap] = rvc_branch(0x04110000u, start + tap * 4, rvp_pc(accu_rvp_tap_open));
    route[wait] = rvc_branch(0x10000000u, start + wait * 4, rvp_pc(accu_rvp_wait));
    accu_install_code((void *)start, route, words * 4);
    const unsigned entry = rvp_pc(accu_rvp_after_release);
    const uint32_t redirect[] = {rvc_branch(0x10000000u, entry, start + (stop - spacing) * 4), 0};
    accu_install_code((void *)entry, redirect, sizeof redirect);
    const unsigned release = natural ? FG_RELEASE :
        (FG_RELEASE & ~SP_WSTATUS_SET_INTR_BREAK) | SP_WSTATUS_CLEAR_INTR_BREAK;
    rvp_patch(accu_rvp_release_command, (*accu_rvp_release_command & 0xffff0000u) | release);
    return true;
}

static HFP_TEXT(program) bool hfp_program(unsigned program, bool marker)
{
    if (!auxiliary(accu_rfr_seed, accu_rfr_seed_end) ||
        dmem[RFR_SEED_WORD / 4] != RFR_WORD || dmem[RFR_SEED_WORD / 4 + 1])
        return false;
    sp[4] = STOP_SP;
    const bool linear = program == HFP_LINEAR;
    for (unsigned i = 0; i < HFP_PAIRS; ++i) {
        const unsigned step = linear ? 8 : 16;
        const unsigned at = (RVI_IMEM + i * step) / 4;
        const unsigned next = RVI_IMEM + ((i + 1) % HFP_PAIRS) * step;
        imem[at] = linear || program == HFP_NATURAL ? 0 : 0x08000000u | (next / 4);
        imem[at + 1] = marker ? 0xac010000u | (HFP_MARK + i * 4) : 0;
        if (!linear)
            imem[at + 2] = imem[at + 3] = 0;
        dmem[HFP_MARK / 4 + i] = RVP_OLD_MARK;
    }
    if (linear)
        imem[(RVI_IMEM + HFP_PAIRS * 8) / 4] = 13;
    if (program == HFP_NATURAL)
        imem[(RVI_IMEM + HFP_BREAK_OFFSET) / 4] = 13;
    dmem[HFP_MARK / 4 - 1] = GUARD;
    dmem[HFP_MARK / 4 + HFP_PAIRS] = ~GUARD;
    dmem[HFP_FIRST / 4] = dmem[HFP_SECOND / 4] = dmem[HFP_TARGET / 4] = RVP_OLD_MARK;
    *pc = RVI_IMEM + (program == HFP_DELAY ? 4 : 0);
    sync_bus();
    return true;
}

static HFP_TEXT(markers) void hfp_markers(struct hfp_row *r, bool marker)
{
    for (unsigned i = 0; i < HFP_PAIRS; ++i) {
        const uint32_t value = dmem[HFP_MARK / 4 + i];
        if (marker && value == RFR_WORD) {
            if (i < 32)
                r->marker_lo |= 1u << i;
            else
                r->marker_hi |= 1u << (i - 32);
        } else if (value != RVP_OLD_MARK) {
            r->flags |= BAD_DATA;
        }
    }
    const uint64_t retired = (uint64_t)r->marker_hi << 32 | r->marker_lo;
    if (retired & (retired + 1))
        r->flags |= BAD_DATA;
    r->marker_guard = dmem[HFP_MARK / 4 + HFP_PAIRS];
    if (r->marker_guard != ~GUARD || dmem[HFP_MARK / 4 - 1] != GUARD)
        r->flags |= BAD_DATA;
}

static HFP_TEXT(restart) void hfp_restart(struct hfp_row *r, unsigned program, bool marker)
{
    const bool branched = program == HFP_BRANCH || program == HFP_DELAY;
    if (branched) {
        for (unsigned i = 0; i < HFP_PAIRS; ++i) {
            const unsigned at = (RVI_IMEM + i * 16) / 4;
            imem[at] = marker ? 0xac010000u | HFP_TARGET : 0;
            imem[at + 1] = 13;
        }
    }
    imem[HFP_RESTART / 4] = marker ? 0xac010000u | HFP_FIRST : 0;
    imem[HFP_RESTART / 4 + 1] = marker ? 0xac010000u | HFP_SECOND : 0;
    imem[HFP_RESTART / 4 + 2] = 13;
    *pc = HFP_RESTART;
    sync_bus();
    r->restart_readback = *pc;
    sp[4] = FG_RELEASE;
    sync_bus();
    const uint32_t start = TICKS_READ();
    do {
        r->restart_status = sp[4];
        if ((r->restart_status & (SP_STATUS_HALTED | SP_STATUS_BROKE | DMA_FLAGS)) ==
            (SP_STATUS_HALTED | SP_STATUS_BROKE) && (*mi & SP_IRQ))
            break;
    } while (TICKS_READ() - start < TICKS_FROM_MS(5));
    r->restart_pc = *pc;
    r->restart_mi = *mi;
    r->first = dmem[HFP_FIRST / 4];
    r->second = dmem[HFP_SECOND / 4];
    r->target = dmem[HFP_TARGET / 4];
    const bool delay = branched && ((r->pc - RVI_IMEM) & 15) == 4 &&
                       (program != HFP_DELAY || r->pc != RVI_IMEM + 4);
    const unsigned next = ((r->pc - RVI_IMEM) / 16 + 1) % HFP_PAIRS;
    const unsigned end = delay ? RVI_IMEM + next * 16 + 8 : HFP_RESTART + 12;
    if (r->restart_readback != HFP_RESTART || !(r->restart_mi & SP_IRQ) ||
        (r->restart_status & (SP_STATUS_HALTED | SP_STATUS_BROKE | DMA_FLAGS)) !=
            (SP_STATUS_HALTED | SP_STATUS_BROKE) || (marker && (r->restart_pc != end ||
            r->first != RFR_WORD || r->second != (delay ? RVP_OLD_MARK : RFR_WORD) ||
            r->target != (delay ? RFR_WORD : RVP_OLD_MARK))))
        r->flags |= HFP_BAD_RESTART;
}

static HFP_TEXT(visit) void hfp_visit(struct hfp_report *p, unsigned key, unsigned spacing, unsigned late)
{
    memset(&hfp_live, 0, sizeof hfp_live);
    struct hfp_row *const r = &hfp_live.row;
    r->key = key;
    r->spacing = spacing;
    r->tap_delay = late;
    const unsigned program = key & 3, observer = (key >> 2) & 3, phase = (key >> 4) & 3;
    const bool natural = program == HFP_NATURAL, marker = observer == HFP_MARKERS;
    const unsigned address = marker ? (uintptr_t)&hfp_live.neutral :
                             observer == HFP_PC ? 0xa4080000u : 0xa4040010u;
    if (!quiet() || (*mi & (SP_IRQ | RVD_MI_DP)) || (sp[4] & DMA_FLAGS) ||
        !hfp_path(spacing, late, natural) || !hfp_program(program, marker)) {
        r->flags = BAD_SETUP;
        goto record;
    }
    hfp_live.plan = (struct rvp_plan){{0, 0, 0xa4040010u, SP_WSTATUS_SET_HALT, 0, 0, address, 0}, 0};
    r->initial_status = sp[4];
    r->mem_before = sp[0];
    r->dram_before = sp[1];
    rvp_patch(accu_rvp_phase, rvc_branch(*accu_rvp_phase, rvp_pc(accu_rvp_phase),
                                        rvp_pc(accu_rvp_sled_end) - phase * 8));
    r->ri_before = *ri_select;
    vi[0] = 0x13016;
    sync_bus();
    typedef unsigned hfp_sampler(const struct rvp_plan *, struct rvd_clock *);
    struct rvd_clock *const c = &r->clock;
    if (((hfp_sampler *)(uintptr_t)p->cpu)(&hfp_live.plan, c)) {
        r->flags = BAD_PHASE | RVD_NO_CLOCK;
        goto record;
    }
    c->b_lo = c->b_hi = 0;
    r->ri_after = *ri_select;
    r->status = sp[4];
    r->pc = *pc;
    r->mi = *mi;
    r->mem_after = sp[0];
    r->dram_after = sp[1];
    hfp_markers(r, marker);
    const uint32_t expected_status = SP_STATUS_HALTED | (natural ? SP_STATUS_BROKE : 0);
    const bool linear = program == HFP_LINEAR;
    const uint32_t limit = RVI_IMEM + HFP_PAIRS * (linear ? 8 : 16);
    if ((r->initial_status & (SP_STATUS_HALTED | SP_STATUS_BROKE | DMA_FLAGS)) != SP_STATUS_HALTED ||
        (r->status & (SP_STATUS_HALTED | SP_STATUS_BROKE | DMA_FLAGS)) != expected_status ||
        !!(r->mi & SP_IRQ) != natural || (r->mi & RVD_MI_DP) ||
        (natural ? r->pc != p->natural_break + 4 : (r->pc < RVI_IMEM || r->pc > limit || (r->pc & 3))) ||
        r->mem_before != r->mem_after || r->dram_before != r->dram_after || !quiet())
        r->flags |= BAD_RSP;
    if (c->edge_hi - c->edge_lo > 128 || c->stop - c->edge_hi > 128 ||
        c->release_lo - c->edge_hi - RVD_RELEASE_AGE > 24 || c->release_hi - c->release_lo > 80 ||
        c->a_lo - c->release_hi > 32 || c->a_hi - c->a_lo > 80 ||
        c->tap_lo - c->a_hi > 32 || c->tap_hi - c->tap_lo > 128 ||
        c->close - c->release_hi < RVD_WAIT_AGE)
        r->flags |= BAD_PHASE;
    if ((observer == HFP_STATUS && (c->value & DMA_FLAGS)) ||
        (observer == HFP_PC && (c->value & ~0xffcu)) || (marker && c->value))
        r->flags |= RVD_BAD_SAMPLE;
    if (!natural && (r->status & SP_STATUS_HALTED) && !(r->status & DMA_FLAGS))
        hfp_restart(r, program, marker);
    sp[4] = STOP_SP;
    sync_bus();
    r->ack = *mi;
    if (r->ack & (SP_IRQ | RVD_MI_DP))
        r->flags |= BAD_ACK;
record:
    p->rows[p->count++] = *r;
    p->failed |= r->flags;
}

static HFP_TEXT(run) void hfp_run(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    if (!accu_probe_claim_sp_video(result))
        return;
    struct hfp_report *const p = (void *)ACCU_SCRATCH(probe_packet);
    memset(p, 0, sizeof *p);
    p->magic = 0x48465031;
    p->version = 1;
    p->stride = sizeof(struct hfp_row);
    p->cpu = rvp_pc(accu_rvp_cpu);
    p->release = rvp_pc(accu_rvp_release);
    p->halt = p->cpu + HFP_ROUTE_OFFSET + 4 * (accu_hfp_halt_store - accu_hfp_route);
    p->tap = rvp_pc(accu_rvp_tap);
    p->route = p->cpu + HFP_ROUTE_OFFSET;
    p->imem = RVI_IMEM;
    p->pairs = HFP_PAIRS;
    p->natural_break = RVI_IMEM + HFP_BREAK_OFFSET;
    p->restart = HFP_RESTART;
    p->marker = HFP_MARK;
    p->phases = RVP_PHASES;
    if (!accu_probe_quiet_ntsc_video() || !quiet() || !auxiliary(accu_rvi_save, accu_rvi_save_end)) {
        p->failed = BAD_SETUP;
        goto report;
    }
    const uint32_t status = C0_STATUS();
    C0_WRITE_STATUS(status & ~1u);
    accu_install_code((void *)p->cpu, accu_rvp_cpu, FG_CODE_BYTES);
    for (unsigned visit = 0; visit < VISITS && !p->failed; ++visit) {
        for (unsigned i = 0; i < HFP_PROGRAMS * RVP_PHASES && !p->failed; ++i) {
            const unsigned cell = visit ? HFP_PROGRAMS * RVP_PHASES - 1 - i : i;
            const unsigned program = cell / RVP_PHASES, phase = cell % RVP_PHASES;
            const unsigned key = (visit << 6) | (phase << 4) | program;
            const unsigned total = program == HFP_NATURAL ? 8 : 56;
            for (unsigned j = 0; j < total && !p->failed; ++j) {
                const unsigned slot = visit ? total - 1 - j : j;
                if (program != HFP_NATURAL && slot < 48)
                    hfp_visit(p, key | ((slot % 3) << 2), slot / 3, 0);
                else {
                    const unsigned tail = program == HFP_NATURAL ? slot : slot - 48;
                    hfp_visit(p, key | ((tail & 1) << 2), hfp_late_spacings[tail / 2], HFP_LATE_NOPS);
                }
            }
        }
    }
    if (!auxiliary(accu_rvi_restore, accu_rvi_restore_end))
        p->failed |= BAD_RESTORE;
    C0_WRITE_STATUS(status);
report:
    accu_probe_capture(ACCU_RSP_FOREGROUND, p, offsetof(struct hfp_report, rows) + p->count * sizeof p->rows[0]);
    accu_exact(result, p->failed, 0);
}

static HFP_TEXT(dispatch_other) void hfp_dispatch_other(struct accu_result *result)
{
    if (accu_memory_map_argument() == HFP_SCOPE)
        hfp_run(result);
    else
        run_other_scope(result);
}
