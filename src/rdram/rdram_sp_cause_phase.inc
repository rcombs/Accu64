#define SCP_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.34.sp_cause_phase")))
#define SCP_DATA __attribute__((section(".rodata.accu64.after_scopes.final.34.sp_cause_phase")))

enum { SCP_MI, SCP_CAUSE_ADJACENT, SCP_CAUSE_SPACED, SCP_STATUS, SCP_OBSERVERS };
enum { SCP_MAGIC = 0x53435031, SCP_PHASES = 6, SCP_MI_VI = 8, SCP_VI_SETTLE = 4096 };
static const uint16_t scp_ages[] SCP_DATA = {176, 184, 188, 190, 192, 194, 198, 216};
enum {
    SCP_AGES = sizeof scp_ages / sizeof *scp_ages,
    SCP_ROWS = VISITS * SCP_AGES * SCP_PHASES * SIP_ACTIONS * SCP_OBSERVERS,
};

struct scp_clock { uint32_t anchor; struct stamp release, tap; uint32_t value, consumed; };
struct scp_row {
    uint32_t visit, age, phase, observer, action, flags;
    struct scp_clock clock;
    uint32_t ri_before, ri_after, status_before, mi_before, cause_before;
    uint32_t dram_before, length_before, current_before, dpc_status_before;
    uint32_t status, pc, tag, successor, guard, dram, length, current, dpc_status;
    uint32_t mi, cause, ack, cause_ack, status_ack;
};
struct scp_report {
    uint32_t magic, version, count, completed, flags, stride;
    uint32_t cpu_entry, release_pc, sample_pc, adjacent_pc, spaced_pc;
    uint32_t rsp_entry, rsp_marker, rsp_stop, local, post;
    uint32_t h, v, control, beam, beam_check, mask, cpu_status, peer, peer_ack, peer_cause_ack;
    struct scp_row rows[SCP_ROWS];
};
#define scp (*(struct scp_report *)ACCU_SCRATCH(probe_packet))

_Static_assert(sizeof(struct scp_clock) == 28 && sizeof(struct scp_row) == 144 &&
               offsetof(struct scp_report, rows) == 104 && sizeof scp <= ACCU_probe_packet_BYTES,
               "SP Cause sampling packet layout");
extern const uint32_t accu_scp_cpu[], accu_scp_cpu_end[], accu_scp_release[];
extern const uint32_t accu_scp_access[], accu_scp_adjacent[], accu_scp_spaced[];

static SCP_CODE bool scp_install(void)
{
    const size_t bytes = sizeof(uint32_t) * (accu_scp_cpu_end - accu_scp_cpu);
    const unsigned rsp_words = accu_sip_rsp_end - accu_sip_rsp;
    if (bytes > ACCU_grant_release_code_BYTES || bytes % 32 ||
        SIP_RSP_ENTRY + rsp_words * sizeof(uint32_t) > 0x1000)
        return false;
    accu_install_code(ACCU_SCRATCH(grant_release_code), accu_scp_cpu, bytes);
    for (unsigned i = 0; i < rsp_words; ++i)
        imem[SIP_RSP_ENTRY / sizeof(uint32_t) + i] = accu_sip_rsp[i];
    fence();
    return true;
}

static SCP_CODE bool scp_pending_vi(void)
{
    /* Latch a VI interrupt with scanout closed. Stop the beam without
     * acknowledging it, so there is no competing fetch in the SP sweep. */
    vi[3] = 2;
    vi[4] = 0;
    vi[0] = 0x13016;
    fence();
    const uint32_t start = TICKS_READ();
    while (!(*mi & SCP_MI_VI) && TICKS_READ() - start < TICKS_FROM_MS(40)) {}
    accu_vi_stop_scanout();
    return !!(*mi & SCP_MI_VI);
}

static SCP_CODE void scp_visit(unsigned visit, unsigned age, unsigned phase,
                               unsigned observer, unsigned action)
{
    const bool brk = action >= SIP_BREAK;
    const bool irq = !!(action & 1);
    const uint32_t irq_break = action == SIP_BREAK_IRQ ? SP_STATUS_INTERRUPT_ON_BREAK : 0;
    const uint32_t halt_word = SP_WSTATUS_SET_HALT | (action == SIP_HALT_IRQ ? SP_WSTATUS_SET_INTR : 0);
    const uint32_t baseline_cause = scp.peer ? SIP_IP2 : 0;
    struct scp_row *const r = &scp.rows[scp.completed++];
    r->visit = visit;
    r->age = age;
    r->phase = phase;
    r->observer = observer;
    r->action = action;

    const bool cause = observer == SCP_CAUSE_ADJACENT || observer == SCP_CAUSE_SPACED;
    uint32_t *const code = ACCU_SCRATCH_ARRAY(grant_release_code, uint32_t);
    volatile uint32_t *const access = UncachedAddr(code + (accu_scp_access - accu_scp_cpu));
    const bool separated = observer == SCP_CAUSE_SPACED;
    access[0] = cause ? 0x400b6800u : *accu_scp_access; /* MFC0 t3,Cause or LW t3,0(a1). */
    access[1] = separated ? 0 : *accu_scp_adjacent;
    access[2] = separated ? *accu_scp_adjacent : 0;
    fence();
    inst_cache_hit_invalidate(code + (accu_scp_access - accu_scp_cpu), 3 * sizeof *access);

    sp[4] = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_BROKE | SP_WSTATUS_CLEAR_INTR |
            SP_WSTATUS_CLEAR_SIG0 | SP_WSTATUS_CLEAR_SSTEP |
            (irq_break ? SP_WSTATUS_SET_INTR_BREAK : SP_WSTATUS_CLEAR_INTR_BREAK);
    dmem[(SIP_MARK - 4) / 4] = halt_word;
    dmem[SIP_MARK / 4] = SIP_OLD;
    dmem[SIP_POST / 4] = SIP_POST_OLD;
    dmem[SIP_GUARD / 4] = SIP_CANARY;
    imem[scp.rsp_stop / 4] = brk ? 0x0000000du : *accu_sip_stop;
    REG(0xa4080000u) = SIP_RSP_ENTRY;
    fence();

    r->status_before = sp[4];
    r->mi_before = *mi;
    r->cause_before = sip_cause();
    r->dram_before = sp[1];
    r->length_before = sp[2];
    r->current_before = dp[2];
    r->dpc_status_before = dp[3];
    r->ri_before = REG(RI_REFRESH);
    if ((r->status_before & SIP_STATUS_MASK) != (SP_STATUS_HALTED | irq_break) ||
        (r->mi_before & (MI_SP | MI_DP | SCP_MI_VI)) != scp.peer ||
        (r->cause_before & SIP_IP2) != baseline_cause || (r->dpc_status_before & DPC_BUSY_MASK)) {
        r->flags = BAD_SETUP;
        scp.flags |= r->flags;
        return;
    }

    const uintptr_t address = observer == SCP_STATUS ? 0xa4040010u : 0xa4300008u;
    typedef void (*worker)(struct scp_clock *, uintptr_t, uint32_t, const void *);
    ((worker)(uintptr_t)code)(&r->clock, address, (phase << 16) | (age * 2), code);
    while (TICKS_READ() - r->clock.release.lo < SIP_SETTLE) {}
    r->status = sp[4];
    r->pc = REG(0xa4080000u);
    r->dram = sp[1];
    r->length = sp[2];
    r->mi = *mi;
    r->cause = sip_cause();
    r->tag = dmem[SIP_MARK / 4];
    r->successor = dmem[SIP_POST / 4];
    r->guard = dmem[SIP_GUARD / 4];
    r->current = dp[2];
    r->dpc_status = dp[3];
    r->ri_after = REG(RI_REFRESH);
    sp[4] = SP_WSTATUS_CLEAR_INTR;
    fence();
    r->ack = *mi;
    r->cause_ack = sip_cause();
    r->status_ack = sp[4];

    const uint32_t expected = SP_STATUS_HALTED | SP_STATUS_SIG0 | irq_break | (brk ? SP_STATUS_BROKE : 0);
    const bool retired = !brk && r->pc == scp.rsp_stop + 8;
    if ((r->status & SIP_STATUS_MASK) != expected ||
        (r->pc != scp.rsp_stop + 4 && !retired) ||
        r->dram != r->dram_before || r->length != r->length_before)
        r->flags |= BAD_SP;
    if (r->tag != SIP_NEW || r->guard != SIP_CANARY ||
        r->successor != (retired ? halt_word : SIP_POST_OLD))
        r->flags |= BAD_DATA;
    if ((r->dpc_status & DPC_BUSY_MASK) || r->current != r->current_before || (r->mi & MI_DP))
        r->flags |= BAD_DP;
    if ((r->mi & (MI_SP | SCP_MI_VI)) != (scp.peer | (irq ? MI_SP : 0)) ||
        (r->cause & SIP_IP2) != (irq ? SIP_IP2 : baseline_cause) ||
        (r->ack & (MI_SP | SCP_MI_VI)) != scp.peer ||
        (r->cause_ack & SIP_IP2) != baseline_cause || r->status_ack != r->status)
        r->flags |= BAD_ACK;

    const struct scp_clock *const c = &r->clock;
    const uint32_t release_width = c->release.hi - c->release.lo;
    const uint32_t tap_width = c->tap.hi - c->tap.lo;
    const uint32_t actual_gap = c->tap.lo - c->release.hi;
    if (c->anchor % 64 > 16 || !release_width || release_width > 128 ||
        !tap_width || tap_width > 128 || actual_gap - (age - 3) > 16)
        r->flags |= BAD_CLOCK;
    /* The raw and consumed Cause bits are separate observations. Either
     * can be informative near the edge. Only the dry/held-line controls
     * require a specific value at the tap. */
    if ((c->consumed & ~SIP_IP2) ||
        (cause && (!irq || scp.peer) && ((c->value & SIP_IP2) != baseline_cause || c->consumed != baseline_cause)) ||
        (observer == SCP_MI && (!irq && (c->value & MI_SP))) ||
        (observer == SCP_MI && (c->value & SCP_MI_VI) != scp.peer))
        r->flags |= BAD_DATA;
    scp.flags |= r->flags;
}

SCP_CODE void accu_rdram_sp_cause_phase(struct accu_result *result, bool pending_vi)
{
    if (get_tv_type() != TV_NTSC || get_memory_size() != 0x800000) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_rdp_sp_video(result))
        return;
    const uint32_t saved_status = C0_STATUS();
    C0_WRITE_STATUS(saved_status & ~1u);
    memset(&scp, 0, sizeof scp);
    scp.magic = SCP_MAGIC; /* SCP1 */
    scp.version = 2;
    scp.count = SCP_ROWS;
    scp.stride = sizeof(struct scp_row);
    scp.cpu_entry = (uintptr_t)ACCU_SCRATCH(grant_release_code);
    scp.release_pc = scp.cpu_entry + 4 * (accu_scp_release - accu_scp_cpu);
    scp.sample_pc = scp.cpu_entry + 4 * (accu_scp_access - accu_scp_cpu);
    scp.adjacent_pc = scp.cpu_entry + 4 * (accu_scp_adjacent - accu_scp_cpu);
    scp.spaced_pc = scp.cpu_entry + 4 * (accu_scp_spaced - accu_scp_cpu);
    scp.rsp_entry = SIP_RSP_ENTRY;
    scp.rsp_marker = SIP_RSP_ENTRY + 4 * (accu_sip_marker - accu_sip_rsp);
    scp.rsp_stop = SIP_RSP_ENTRY + 4 * (accu_sip_stop - accu_sip_rsp);
    scp.local = SIP_MARK;
    scp.post = SIP_POST;
    scp.peer = pending_vi ? SCP_MI_VI : 0;
    REG(0xa430000cu) = scp.peer ? 0x596 : 0x556;
    fence();
    if (!accu_probe_quiet_ntsc_video() || !scp_install() || REG(0xa4500004u) ||
        (REG(0xa450000cu) & 0xc0000000u) || ((REG(0xa4600010u) | REG(0xa4800018u)) & 3) ||
        (scp.peer && !scp_pending_vi())) {
        scp.flags = BAD_SETUP;
    } else {
        /* Clear a masked VI latch as well, so the isolated MI samples have
         * the same known starting line state throughout their matrix. */
        if (!scp.peer)
            vi[4] = 0;
        fence();
        scp.h = vi[9];
        scp.v = vi[10];
        scp.control = vi[0];
        if (scp.peer) {
            /* CURRENT can retain the old line briefly after CONTROL stops
             * scanout. Allow it to settle before testing for a stable echo. */
            const uint32_t stop = TICKS_READ();
            while (TICKS_READ() - stop < SCP_VI_SETTLE) {}
        }
        scp.beam = vi[4];
        if (scp.peer) {
            const uint32_t first = TICKS_READ();
            while (TICKS_READ() - first < SCP_VI_SETTLE) {}
        }
        scp.beam_check = vi[4];
        scp.mask = REG(0xa430000cu);
        scp.cpu_status = C0_STATUS();
        if (scp.h || scp.v != SIP_QUIET || (scp.control & 3) ||
            scp.beam != scp.beam_check || (!scp.peer && scp.beam) ||
            scp.mask != (MI_SP | scp.peer) || (scp.cpu_status & 7))
            scp.flags = BAD_SETUP;
        for (unsigned v = 0; v < VISITS && !(scp.flags & BAD_SETUP); ++v)
            for (unsigned a = 0; a < SCP_AGES && !(scp.flags & BAD_SETUP); ++a)
                for (unsigned p = 0; p < SCP_PHASES && !(scp.flags & BAD_SETUP); ++p)
                    for (unsigned o = 0; o < SCP_OBSERVERS && !(scp.flags & BAD_SETUP); ++o)
                        for (unsigned m = 0; m < SIP_ACTIONS && !(scp.flags & BAD_SETUP); ++m)
                            scp_visit(v, scp_ages[ordered(a, SCP_AGES, v)], ordered(p, SCP_PHASES, v),
                                      ordered(o, SCP_OBSERVERS, v), ordered(m, SIP_ACTIONS, v));
    }
    vi[4] = 0;
    fence();
    scp.peer_ack = *mi;
    scp.peer_cause_ack = sip_cause();
    if ((scp.peer_ack & (MI_SP | SCP_MI_VI)) || (scp.peer_cause_ack & SIP_IP2))
        scp.flags |= BAD_ACK;
    const size_t bytes = offsetof(struct scp_report, rows) + scp.completed * sizeof(struct scp_row);
    data_cache_hit_writeback(&scp, bytes);
    accu_probe_capture(ACCU_RDP_MAPPED_SP_PHASE, &scp, bytes);
    accu_exact(result, scp.flags, 0);
    C0_WRITE_STATUS(saved_status);
}
