#define SIP_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.32.sp_irq_publication")))
#define SIP_DATA __attribute__((section(".rodata.accu64.after_scopes.final.32.sp_irq_publication")))

enum { SIP_STATUS, SIP_MI, SIP_CAUSE, SIP_DMEM, SIP_SUCCESSOR, SIP_SHAM, SIP_OBSERVERS };
enum { SIP_HALT, SIP_HALT_IRQ, SIP_BREAK, SIP_BREAK_IRQ, SIP_ACTIONS };
enum {
    SIP_MAGIC = 0x53495031, /* SIP1 */
    SIP_RSP_ENTRY = 0x100, SIP_MARK = 0x100, SIP_POST = 0x104, SIP_GUARD = 0x108,
    SIP_OLD = 0x69784219, SIP_NEW = 0x49a700f0, SIP_POST_OLD = 0x51495f30, SIP_CANARY = 0x172ad361,
    SIP_QUIET = 0x03ff0000, SIP_IP2 = 0x400, SIP_SETTLE = 512,
    SIP_STATUS_MASK = SP_STATUS_HALTED | SP_STATUS_BROKE | SP_STATUS_DMA_BUSY |
                      SP_STATUS_DMA_FULL | SP_STATUS_SSTEP | SP_STATUS_INTERRUPT_ON_BREAK | SP_STATUS_SIG0,
};
static const uint16_t sip_gaps[] SIP_DATA = {
    128, 160, 162, 164, 166, 168, 170, 172, 174, 176, 178, 180, 182,
    184, 186, 188, 190, 192, 194, 196, 198, 200, 202, 204, 206, 208,
    210, 212, 214, 216, 248, 320, 360,
};
enum {
    SIP_GAPS = sizeof sip_gaps / sizeof *sip_gaps,
    SIP_ROWS = VISITS * SIP_GAPS * SIP_ACTIONS * SIP_OBSERVERS,
};
struct sip_clock { struct stamp release, tap; uint32_t value; };
struct sip_row {
    uint32_t visit, gap, observer, action, flags;
    struct sip_clock clock;
    uint32_t ri_before, ri_after, status_before, mi_before, cause_before;
    uint32_t sp_dram_before, sp_len_before, dpc_before, dpc_status_before;
    uint32_t status, pc, tag, successor, guard, sp_dram, sp_len, dpc, dpc_status;
    uint32_t mi, cause, ack, cause_ack, status_ack;
};
struct sip_report {
    uint32_t magic, version, count, completed, flags, stride;
    uint32_t cpu_entry, cpu_release, cpu_tap, rsp_entry, rsp_marker, rsp_stop;
    uint32_t local, post, h, v, control, beam, mask, cpu_status;
    struct sip_row rows[SIP_ROWS];
};
#define sip (*(struct sip_report *)ACCU_SCRATCH(probe_packet))
_Static_assert(sizeof(struct sip_clock) == 20 && sizeof(struct sip_row) == 132 &&
               offsetof(struct sip_report, rows) == 80 && sizeof sip <= ACCU_probe_packet_BYTES,
               "SP interrupt publication packet layout");

extern const uint32_t accu_sip_cpu[], accu_sip_cpu_end[], accu_sip_release[], accu_sip_access[];
extern const uint32_t accu_sip_rsp[], accu_sip_rsp_end[], accu_sip_marker[], accu_sip_stop[];

static inline uint32_t sip_cause(void)
{
    uint32_t value;
    __asm__ volatile("mfc0 %0,$13" : "=r"(value));
    return value;
}

static SIP_CODE bool sip_install(void)
{
    const size_t bytes = 4 * (accu_sip_cpu_end - accu_sip_cpu);
    if (bytes > ACCU_grant_release_code_BYTES || bytes % 32 ||
        SIP_RSP_ENTRY + 4 * (accu_sip_rsp_end - accu_sip_rsp) > 0x1000)
        return false;
    accu_install_code(ACCU_SCRATCH(grant_release_code), accu_sip_cpu, bytes);
    for (unsigned i = 0; i < (unsigned)(accu_sip_rsp_end - accu_sip_rsp); ++i)
        imem[SIP_RSP_ENTRY / 4 + i] = accu_sip_rsp[i];
    fence();
    return true;
}

static SIP_CODE void sip_visit(unsigned visit, unsigned gap, unsigned observer, unsigned action)
{
    const bool brk = action >= SIP_BREAK;
    const bool irq = action & 1;
    const uint32_t irq_break = action == SIP_BREAK_IRQ ? SP_STATUS_INTERRUPT_ON_BREAK : 0;
    struct sip_row *const r = &sip.rows[sip.completed++];
    r->visit = visit;
    r->gap = gap;
    r->observer = observer;
    r->action = action;

    const uintptr_t address[] = {
        0xa4040010, 0xa4300008, 0, 0xa4000000 | SIP_MARK, 0xa4000000 | SIP_POST, 0,
    };
    uint32_t *const code = (void *)ACCU_SCRATCH(grant_release_code);
    uint32_t *const access = code + (accu_sip_access - accu_sip_cpu);
    *(volatile uint32_t *)UncachedAddr(access) =
        observer == SIP_CAUSE ? 0x400b6800u : /* mfc0 t3,Cause */
        observer == SIP_SHAM ? 0x00005825u : *accu_sip_access; /* or t3,zero,zero */
    fence();
    inst_cache_hit_invalidate(access, sizeof *access);
    sp[4] = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_BROKE | SP_WSTATUS_CLEAR_INTR |
            SP_WSTATUS_CLEAR_SIG0 | SP_WSTATUS_CLEAR_SSTEP |
            (irq_break ? SP_WSTATUS_SET_INTR_BREAK : SP_WSTATUS_CLEAR_INTR_BREAK);
    const uint32_t halt_word = SP_WSTATUS_SET_HALT | (action == SIP_HALT_IRQ ? SP_WSTATUS_SET_INTR : 0);
    dmem[(SIP_MARK - 4) / 4] = halt_word;
    dmem[SIP_MARK / 4] = SIP_OLD;
    dmem[SIP_POST / 4] = SIP_POST_OLD;
    dmem[SIP_GUARD / 4] = SIP_CANARY;
    imem[sip.rsp_stop / 4] = brk ? 0x0000000du : *accu_sip_stop;
    REG(0xa4080000u) = SIP_RSP_ENTRY;
    fence();

    r->status_before = sp[4];
    r->mi_before = *mi;
    r->cause_before = sip_cause();
    r->sp_dram_before = sp[1];
    r->sp_len_before = sp[2];
    r->dpc_before = dp[2];
    r->dpc_status_before = dp[3];
    r->ri_before = REG(0xa4700010u);
    if ((r->status_before & SIP_STATUS_MASK) != (SP_STATUS_HALTED | irq_break) ||
        (r->mi_before & (MI_SP | MI_DP)) || (r->cause_before & SIP_IP2) ||
        (r->dpc_status_before & DPC_BUSY_MASK)) {
        r->flags = BAD_SETUP;
        sip.flags |= r->flags;
        return;
    }

    typedef void (*worker)(struct sip_clock *, uintptr_t, unsigned, const void *);
    ((worker)(uintptr_t)code)(&r->clock, address[observer], gap * 2 + visit, code);
    /* Delay settled reads until well beyond the latest primary aperture. */
    while (TICKS_READ() - r->clock.release.lo < SIP_SETTLE) {}
    r->status = sp[4];
    r->pc = REG(0xa4080000u);
    r->sp_dram = sp[1];
    r->sp_len = sp[2];
    r->mi = *mi;
    r->cause = sip_cause();
    r->tag = dmem[SIP_MARK / 4];
    r->successor = dmem[SIP_POST / 4];
    r->guard = dmem[SIP_GUARD / 4];
    r->dpc = dp[2];
    r->dpc_status = dp[3];
    r->ri_after = REG(0xa4700010u);
    sp[4] = SP_WSTATUS_CLEAR_INTR;
    fence();
    r->ack = *mi;
    r->cause_ack = sip_cause();
    r->status_ack = sp[4];

    const uint32_t expected = SP_STATUS_HALTED | SP_STATUS_SIG0 | irq_break | (brk ? SP_STATUS_BROKE : 0);
    const bool retired_successor = r->pc == sip.rsp_stop + 8 && !brk;
    if ((r->status & SIP_STATUS_MASK) != expected ||
        (r->pc != sip.rsp_stop + 4 && !retired_successor) ||
        r->sp_dram != r->sp_dram_before || r->sp_len != r->sp_len_before)
        r->flags |= BAD_SP;
    if (r->tag != SIP_NEW || r->guard != SIP_CANARY ||
        r->successor != (retired_successor ? halt_word : SIP_POST_OLD))
        r->flags |= BAD_DATA;
    if ((r->dpc_status & DPC_BUSY_MASK) || r->dpc != r->dpc_before || (r->mi & MI_DP))
        r->flags |= BAD_DP;
    if (!!(r->mi & MI_SP) != irq || !!(r->cause & SIP_IP2) != irq ||
        (r->ack & MI_SP) || (r->cause_ack & SIP_IP2) || r->status_ack != r->status)
        r->flags |= BAD_ACK;
    const uint32_t release_width = r->clock.release.hi - r->clock.release.lo;
    const uint32_t tap_width = r->clock.tap.hi - r->clock.tap.lo;
    const uint32_t actual_gap = r->clock.tap.lo - r->clock.release.hi;
    if (!release_width || release_width > 128 || !tap_width || tap_width > 128 ||
        actual_gap - gap > 12)
        r->flags |= BAD_CLOCK;
    const uint32_t value = r->clock.value;
    if ((observer == SIP_DMEM && value != SIP_OLD && value != SIP_NEW) ||
        (observer == SIP_SUCCESSOR && value != SIP_POST_OLD && value != r->successor) ||
        (observer == SIP_SHAM && value) ||
        (!irq && ((observer == SIP_MI && (value & MI_SP)) || (observer == SIP_CAUSE && (value & SIP_IP2)))))
        r->flags |= BAD_DATA;
    sip.flags |= r->flags;
}

SIP_CODE void accu_rdram_sp_irq_publication(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC || get_memory_size() != 0x800000) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_rdp_sp_video(result))
        return;
    const uint32_t saved_status = C0_STATUS();
    C0_WRITE_STATUS(saved_status & ~1u);
    memset(&sip, 0, sizeof sip);
    sip.magic = SIP_MAGIC;
    sip.version = 2;
    sip.count = SIP_ROWS;
    sip.stride = sizeof(struct sip_row);
    sip.cpu_entry = (uintptr_t)ACCU_SCRATCH(grant_release_code);
    sip.cpu_release = sip.cpu_entry + 4 * (accu_sip_release - accu_sip_cpu);
    sip.cpu_tap = sip.cpu_entry + 4 * (accu_sip_access - accu_sip_cpu);
    sip.rsp_entry = SIP_RSP_ENTRY;
    sip.rsp_marker = SIP_RSP_ENTRY + 4 * (accu_sip_marker - accu_sip_rsp);
    sip.rsp_stop = SIP_RSP_ENTRY + 4 * (accu_sip_stop - accu_sip_rsp);
    sip.local = SIP_MARK;
    sip.post = SIP_POST;
    REG(0xa430000cu) = 0x556; /* MI masks SP only. */
    fence();
    if (!accu_probe_quiet_ntsc_video() || !sip_install() || REG(0xa4500004u) ||
        (REG(0xa450000cu) & 0xc0000000u) || ((REG(0xa4600010u) | REG(0xa4800018u)) & 3)) {
        sip.flags = BAD_SETUP;
    } else {
        sip.h = vi[9];
        sip.v = vi[10];
        sip.control = vi[0];
        sip.beam = vi[4];
        sip.mask = REG(0xa430000cu);
        sip.cpu_status = C0_STATUS();
        if (sip.h || sip.v != SIP_QUIET || (sip.control & 3) || sip.beam || sip.mask != MI_SP || (sip.cpu_status & 1))
            sip.flags = BAD_SETUP;
        for (unsigned v = 0; v < VISITS && !(sip.flags & BAD_SETUP); ++v)
            for (unsigned g = 0; g < SIP_GAPS && !(sip.flags & BAD_SETUP); ++g)
                for (unsigned o = 0; o < SIP_OBSERVERS && !(sip.flags & BAD_SETUP); ++o)
                    for (unsigned a = 0; a < SIP_ACTIONS && !(sip.flags & BAD_SETUP); ++a)
                        sip_visit(v, sip_gaps[ordered(g, SIP_GAPS, v)],
                                  ordered(o, SIP_OBSERVERS, v), ordered(a, SIP_ACTIONS, v));
    }
    const uint32_t bytes = offsetof(struct sip_report, rows) + sip.completed * sizeof(struct sip_row);
    data_cache_hit_writeback(&sip, bytes);
    accu_probe_capture(ACCU_RDP_MAPPED_SP_PHASE, &sip, bytes);
    accu_exact(result, sip.flags, 0);
    C0_WRITE_STATUS(saved_status);
}
