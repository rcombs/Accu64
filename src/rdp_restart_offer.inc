#define RDO_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.49.rdp_restart_offer")))
#define RDO_DATA __attribute__((section(".rodata.accu64.after_scopes.final.49.rdp_restart_offer")))

enum {
    RDO_MAGIC = 0x52444f31, /* RDO1 */
    RDO_FIRST_PC = 0x620, RDO_START_DATA = 0x30, RDO_MI_SP = 1,
    RDO_BREAK_BITS = SP_STATUS_HALTED | SP_STATUS_BROKE, RDO_START_PENDING = 0x400,
    RDO_PIPE_BUSY = 0x20, RDO_IRQ_BITS = RDO_MI_SP | MI_DP, RDO_VISITS = 2, RDO_PRODUCERS = 3, RDO_IRQ_MODES = 2,
};
enum { RDO_FRESH, RDO_SHAM, RDO_RESTART };
enum { RDO_END, RDO_CURRENT, RDO_STATUS, RDO_SIGNALS, RDO_BREAK, RDO_SP, RDO_DP, RDO_LOCAL_CURRENT };

#define RDO_AGE(obs, n) {obs, n, 0}
static const struct rdo_tap { uint8_t observer, age, slot; } rdo_taps[] RDO_DATA = {
    RDO_AGE(RDO_END, 0), RDO_AGE(RDO_END, 1), RDO_AGE(RDO_END, 2), RDO_AGE(RDO_END, 3),
    RDO_AGE(RDO_END, 8), RDO_AGE(RDO_END, 12), RDO_AGE(RDO_END, 20), RDO_AGE(RDO_END, 36),
    RDO_AGE(RDO_CURRENT, 0), RDO_AGE(RDO_CURRENT, 3), RDO_AGE(RDO_CURRENT, 8), RDO_AGE(RDO_CURRENT, 12),
    RDO_AGE(RDO_CURRENT, 16), RDO_AGE(RDO_CURRENT, 20), RDO_AGE(RDO_CURRENT, 24), RDO_AGE(RDO_CURRENT, 32),
    RDO_AGE(RDO_CURRENT, 48), RDO_AGE(RDO_CURRENT, 96),
    RDO_AGE(RDO_STATUS, 8), RDO_AGE(RDO_STATUS, 20), RDO_AGE(RDO_STATUS, 36), RDO_AGE(RDO_STATUS, 48),
    RDO_AGE(RDO_STATUS, 56), RDO_AGE(RDO_STATUS, 64), RDO_AGE(RDO_STATUS, 72), RDO_AGE(RDO_STATUS, 88),
    RDO_AGE(RDO_STATUS, 104), RDO_AGE(RDO_STATUS, 240),
    RDO_AGE(RDO_SIGNALS, 0), RDO_AGE(RDO_SIGNALS, 1), RDO_AGE(RDO_SIGNALS, 2), RDO_AGE(RDO_SIGNALS, 3),
    RDO_AGE(RDO_SIGNALS, 8), RDO_AGE(RDO_SIGNALS, 10), RDO_AGE(RDO_SIGNALS, 12), RDO_AGE(RDO_SIGNALS, 16),
    RDO_AGE(RDO_SIGNALS, 20), RDO_AGE(RDO_SIGNALS, 30),
    RDO_AGE(RDO_BREAK, 0), RDO_AGE(RDO_BREAK, 16), RDO_AGE(RDO_BREAK, 24), RDO_AGE(RDO_BREAK, 32),
    RDO_AGE(RDO_BREAK, 40), RDO_AGE(RDO_BREAK, 56), RDO_AGE(RDO_BREAK, 64), RDO_AGE(RDO_BREAK, 96),
    RDO_AGE(RDO_BREAK, 240),
    RDO_AGE(RDO_SP, 0), RDO_AGE(RDO_SP, 16), RDO_AGE(RDO_SP, 24), RDO_AGE(RDO_SP, 32),
    RDO_AGE(RDO_SP, 40), RDO_AGE(RDO_SP, 48), RDO_AGE(RDO_SP, 56), RDO_AGE(RDO_SP, 72),
    RDO_AGE(RDO_SP, 96), RDO_AGE(RDO_SP, 240),
    RDO_AGE(RDO_DP, 0), RDO_AGE(RDO_DP, 24), RDO_AGE(RDO_DP, 32), RDO_AGE(RDO_DP, 40),
    RDO_AGE(RDO_DP, 48), RDO_AGE(RDO_DP, 52), RDO_AGE(RDO_DP, 56), RDO_AGE(RDO_DP, 60),
    RDO_AGE(RDO_DP, 68), RDO_AGE(RDO_DP, 72), RDO_AGE(RDO_DP, 88), RDO_AGE(RDO_DP, 104),
    RDO_AGE(RDO_DP, 240),
    {RDO_LOCAL_CURRENT, 128, 2}, {RDO_LOCAL_CURRENT, 128, 8}, {RDO_LOCAL_CURRENT, 128, 16},
};
#undef RDO_AGE

static const uint32_t rdo_prime[] RDO_DATA = {0xe7000000, 0, 0xe9000000, 0};
static const uint32_t rdo_command[SFR_WORDS] RDO_DATA = {0xe9000000, 0, 0, 0, 0, 0, 0, SFR_GUARD};

static const uint32_t rdo_address[] RDO_DATA = {
    [RDO_END] = 0xa4100004, [RDO_CURRENT] = 0xa4100008, [RDO_STATUS] = 0xa410000c,
    [RDO_SIGNALS] = 0xa4040010, [RDO_BREAK] = 0xa4040010, [RDO_SP] = 0xa4300008,
    [RDO_DP] = 0xa4300008, [RDO_LOCAL_CURRENT] = 0xa4100008,
};
enum {
    RDO_TAPS = sizeof rdo_taps / sizeof *rdo_taps,
    RDO_CELLS = RDO_PRODUCERS * RDO_IRQ_MODES,
    RDO_ROWS = RDO_VISITS * RDO_CELLS * RDO_TAPS,
};

struct rdo_row {
    uint32_t visit, producer, irq, observer, age, slot, flags;
    struct bracket first_release;
    struct short_read first_break;
    uint32_t first_pc, first_mi;
    struct short_read first_ack;
    struct bracket dispatch;
    struct short_read clock, tap;
    uint32_t old_start, old_end, old_current, start_status, prior_current;
    struct short_state settled;
    uint32_t final_start, final_end, final_pc;
    struct short_read final_ack;
    struct fullsync_devices before, after;
    uint32_t beam_before, beam_after, mem_before, dram_before, mem_after, dram_after;
    uint32_t local_word, local_guard, first_guard;
    uint32_t words[SFR_WORDS];
};
struct rdo_packet {
    uint32_t magic, stride, total, complete, flags, base, code, plan;
    uint32_t vi_control, h_start, v_start, cpu_write, cpu_lw;
    uint32_t sp_start, sp_first_break, sp_pre, sp_end, sp_post, sp_break;
    struct rdo_row rows[RDO_ROWS];
};

#define RDO_PACKET (*(struct rdo_packet *)ACCU_SCRATCH(probe_packet))
ACCU_SCRATCH_CHECK(rdp_restart_offer_live, sizeof(struct rdo_row), 16);
ACCU_SCRATCH_BEFORE(rdp_short_tmem_plan, rdp_restart_offer_live);
ACCU_SCRATCH_BEFORE(rdp_restart_offer_live, probe_packet);
_Static_assert(offsetof(struct rdo_packet, rows) == 76 && sizeof RDO_PACKET <= ACCU_probe_packet_BYTES &&
               (ACCU_rdp_restart_offer_live_OFFSET & 0x1fff) >=
               (ACCU_rdp_short_tmem_plan_OFFSET & 0x1fff) + ACCU_rdp_short_tmem_plan_BYTES &&
               (ACCU_rdp_restart_offer_live_OFFSET & 0x1fff) + ACCU_rdp_restart_offer_live_BYTES <= 0x2000,
               "Restart visits use fixed non-conflicting plan and row addresses");
extern const uint32_t accu_rdo_first[], accu_rdo_first_end[], accu_rdo_start[], accu_rdo_first_break[];

static RDO_CODE struct short_read rdo_ack(volatile uint32_t *reg, uint32_t command)
{
    struct short_read r;
    __asm__ volatile(
        ".set push\n\t.set noreorder\n\t"
        "mfc0 %0,$9\n\tsw %3,0(%4)\n\tsync\n\tlw %1,0(%5)\n\tmfc0 %2,$9\n\t.set pop"
        : "=&r"(r.lo), "=&r"(r.value), "=&r"(r.hi)
        : "r"(command), "r"(reg), "r"(mi) : "memory");
    return r;
}

static RDO_CODE bool rdo_first_release(struct rdo_row *r)
{
    *rfo_sp_pc = RDO_FIRST_PC;
    barrier();
    __asm__ volatile(
        ".set push\n\t.set noreorder\n\t"
        "mfc0 %0,$9\n\tsw %2,0(%3)\n\tsync\n\tmfc0 %1,$9\n\t.set pop"
        : "=&r"(r->first_release.lo), "=&r"(r->first_release.hi)
        : "r"(SP_WSTATUS_CLEAR_HALT), "r"(&rfo_sp_regs[4]) : "memory");
    do {
        r->first_break.lo = TICKS_READ();
        r->first_break.value = *sp;
        r->first_break.hi = TICKS_READ();
        if ((r->first_break.value & RDO_BREAK_BITS) == RDO_BREAK_BITS)
            break;
    } while (r->first_break.hi - r->first_release.hi < SHORT_SETTLE);
    r->first_pc = *rfo_sp_pc;
    do {
        r->first_mi = *mi;
    } while (r->irq && !(r->first_mi & RDO_MI_SP) &&
             TICKS_READ() - r->first_release.hi < SHORT_SETTLE);
    r->first_ack = rdo_ack(&rfo_sp_regs[4], SP_WSTATUS_CLEAR_INTR);
    return (r->first_break.value & RDO_BREAK_BITS) == RDO_BREAK_BITS &&
           r->first_pc == RDO_PACKET.sp_first_break + 4 &&
           (r->first_mi & RDO_IRQ_BITS) == (r->irq ? RDO_MI_SP : 0) &&
           !(r->first_ack.value & RDO_IRQ_BITS);
}

static RDO_CODE bool rdo_start_range(struct rdo_row *r)
{
    if (!submit_auxiliary(rdo_prime, sizeof rdo_prime / sizeof *rdo_prime))
        return false;
    wait_until(TICKS_READ(), 256);
    r->prior_current = dp[2];
    if (r->prior_current != AUXILIARY + sizeof rdo_prime || (dp[STATUS] & DPC_UNSETTLED) || (*mi & RDO_IRQ_BITS))
        return false;
    memcpy(commands, rdo_command, sizeof rdo_command);
    data_cache_hit_writeback(commands, sizeof rdo_command);
    rfo_prepare_worker(RDO_PACKET.sp_end, r->slot, RFO_LOCAL_CURRENT, COMMANDS + 8);
    const unsigned start_slot = accu_rdo_start - accu_rdo_first;
    for (unsigned i = 0; i < accu_rdo_first_end - accu_rdo_first; ++i)
        rfo_imem[RDO_FIRST_PC / 4 + i] = (i == start_slot && r->producer != RDO_RESTART) ? 0 : accu_rdo_first[i];
    rfo_dmem[RDO_START_DATA / 4] = COMMANDS;
    rfo_dmem[RDO_START_DATA / 4 + 1] = SFR_GUARD;
    if (r->irq)
        rfo_sp_regs[4] = SP_WSTATUS_SET_INTR_BREAK;
    if (r->producer != RDO_RESTART)
        dp[START] = COMMANDS;
    barrier();
    if (r->producer != RDO_FRESH && !rdo_first_release(r)) {
        r->flags |= BAD_DATA;
        return false;
    }
    /* The next worker and interrupt latch start from the same state. */
    if (r->producer != RDO_FRESH) {
        rfo_sp_regs[4] = RFO_SP_STOP;
        if (r->irq)
            rfo_sp_regs[4] = SP_WSTATUS_SET_INTR_BREAK;
        *rfo_sp_pc = RFO_IMEM;
        barrier();
    }
    wait_until(TICKS_READ(), 256);
    r->old_start = dp[START];
    r->old_end = dp[END];
    r->old_current = dp[2];
    r->start_status = dp[STATUS];
    r->before = fullsync_devices();
    r->beam_before = vi[4];
    r->mem_before = rfo_sp_regs[0];
    r->dram_before = rfo_sp_regs[1];
    return r->old_start == COMMANDS && r->old_end == AUXILIARY + sizeof rdo_prime &&
           r->old_current == r->prior_current &&
           (r->start_status & DPC_UNSETTLED) == RDO_START_PENDING &&
           !(*mi & RDO_IRQ_BITS) && fullsync_quiet(&r->before) &&
           (r->before.sp_status & (RFO_SP_FINISHED | SP_STATUS_INTERRUPT_ON_BREAK)) ==
               (SP_STATUS_HALTED | (r->irq ? SP_STATUS_INTERRUPT_ON_BREAK : 0));
}

static RDO_CODE void rdo_trial(struct rdo_row *r)
{
    if (!rdo_start_range(r)) {
        r->flags |= BAD_SETUP;
        return;
    }
    rfo_install_route(r->age, true);
    short_live = (struct short_plan){
        .end = SP_WSTATUS_CLEAR_HALT, .age = r->age, .kind = SHORT_TAP,
    };
    typedef void sampler_t(struct short_plan *, const volatile uint32_t *, uint32_t, uint32_t);
    ((sampler_t *)ACCU_SCRATCH(rdp_short_tmem_code))(
        &short_live, (const volatile uint32_t *)(uintptr_t)rdo_address[r->observer], UINT32_MAX, 0);
    const uint32_t epoch = short_live.offer.lo;
    wait_until(epoch, SHORT_SETTLE);
    r->dispatch = short_live.offer;
    r->clock = short_live.clock;
    r->tap = short_live.first.after;
    r->settled = short_state();
    r->final_start = dp[START];
    r->final_end = dp[END];
    r->final_pc = *rfo_sp_pc;
    r->after = fullsync_devices();
    r->beam_after = vi[4];
    r->mem_after = rfo_sp_regs[0];
    r->dram_after = rfo_sp_regs[1];
    r->local_word = rfo_dmem[RFO_LOCAL / 4 + 2];
    r->local_guard = rfo_dmem[RFO_LOCAL / 4 + 3];
    r->first_guard = rfo_dmem[RDO_START_DATA / 4 + 1];
    rfo_sp_regs[4] = SP_WSTATUS_CLEAR_INTR;
    barrier();
    r->final_ack = rdo_ack(mi_mode, 0x800);
    const volatile uint32_t *const source = UncachedAddr(commands);
    for (unsigned i = 0; i < SFR_WORDS; ++i) {
        r->words[i] = source[i];
        if (r->words[i] != rdo_command[i])
            r->flags |= BAD_DATA;
    }
    const unsigned end = COMMANDS + 8;
    if (r->final_start != COMMANDS || r->final_end != end || r->settled.current != end ||
        (r->settled.status & (DPC_UNSETTLED | SHORT_TMEM_BUSY | RDO_PIPE_BUSY)) ||
        (r->settled.mi & RDO_IRQ_BITS) != (MI_DP | (r->irq ? RDO_MI_SP : 0)) ||
        (r->final_ack.value & RDO_IRQ_BITS))
        r->flags |= BAD_DP;
    if (!fullsync_quiet(&r->after) || r->final_pc != RDO_PACKET.sp_break + 4 ||
        (r->after.sp_status & (RFO_SP_FINISHED | SP_STATUS_INTERRUPT_ON_BREAK)) !=
            (RFO_SP_FINISHED | (r->irq ? SP_STATUS_INTERRUPT_ON_BREAK : 0)) ||
        r->mem_before != r->mem_after || r->dram_before != r->dram_after ||
        r->local_guard != SFR_GUARD || r->first_guard != SFR_GUARD ||
        rfo_dmem[RFO_LOCAL / 4 + 1] != ~SFR_GUARD || rfo_dmem[RDO_START_DATA / 4] != COMMANDS ||
        rfo_dmem[RFO_LOCAL / 4] != end)
        r->flags |= BAD_DATA;
    const uint32_t seen = r->tap.value;
    if ((!r->slot && r->local_word != RFO_LOCAL_SENTINEL) ||
        (r->slot && r->local_word != r->old_current && r->local_word != COMMANDS && r->local_word != end) ||
        (r->observer == RDO_END && seen != r->old_end && seen != end) ||
        (r->observer == RDO_CURRENT && seen != r->old_current && seen != COMMANDS && seen != end) ||
        (r->observer == RDO_SP && !r->irq && (seen & RDO_MI_SP)))
        r->flags |= BAD_DATA;
    if (r->dispatch.hi - epoch > 64 || epoch - r->clock.hi > 32 ||
        r->clock.hi - r->clock.lo > 128 || r->tap.lo - epoch - r->age > 96 ||
        r->tap.hi - r->tap.lo > 128 || r->settled.ticks.lo - epoch < SHORT_SETTLE ||
        r->final_ack.hi - r->final_ack.lo > 128 || r->beam_before != r->beam_after ||
        vi[0] || vi[9] || vi[10] != RDO_PACKET.v_start)
        r->flags |= BAD_PACE;
}

static RDO_CODE void rdo_score(struct accu_result *result, const struct rdo_packet *p)
{
    int32_t returned[RDO_VISITS * RDO_CELLS];
    int32_t still_clear[RDO_VISITS * RDO_CELLS] = {0};
    for (unsigned i = 0; i < RDO_VISITS * RDO_CELLS; ++i)
        returned[i] = INT32_MAX;
    for (unsigned i = 0; i < p->complete; ++i) {
        const struct rdo_row *const r = &p->rows[i];
        if (r->observer == RDO_SIGNALS) {
            const unsigned cell = r->visit * RDO_CELLS + r->producer * RDO_IRQ_MODES + r->irq;
            if (r->tap.value & SP_STATUS_SIG1) {
                const int32_t age = r->tap.hi - r->dispatch.lo;
                if (age < returned[cell])
                    returned[cell] = age;
            } else {
                const int32_t age = r->tap.lo - r->dispatch.hi;
                if (age > still_clear[cell])
                    still_clear[cell] = age;
            }
        } else if (r->observer <= RDO_STATUS) {
            /* DPC register response, including the fixed consumer and Count stamps. */
            accu_timing_check(result, r->tap.hi - r->tap.lo, 11, 16);
        }
    }
    /* Both pilots returned the earliest observed SIG1 at +26 or +27.
       A missing positive tap can still give a release-relative lower bound. */
    for (unsigned i = 0; i < RDO_VISITS * RDO_CELLS; ++i)
        accu_timing_check(result, returned[i] == INT32_MAX ? still_clear[i] : returned[i], 24, 30);
}

static RDO_CODE void short_restart_offer(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_rdp_sp_video(result))
        return;
    struct rdo_packet *const p = &RDO_PACKET;
    memset(p, 0, sizeof *p);
    p->magic = RDO_MAGIC;
    p->stride = sizeof(struct rdo_row);
    p->total = RDO_ROWS;
    p->base = PhysicalAddr(commands);
    p->code = (uintptr_t)ACCU_SCRATCH(rdp_short_tmem_code);
    p->plan = (uintptr_t)&short_live;
    p->cpu_write = p->code + 4 * (accu_rdp_short_tmem_offer - accu_rdp_short_tmem + 1);
    p->cpu_lw = p->code + 4 * (accu_rdp_short_tmem_read - accu_rdp_short_tmem);
    p->sp_start = RDO_FIRST_PC + 4 * (accu_rdo_start - accu_rdo_first);
    p->sp_first_break = RDO_FIRST_PC + 4 * (accu_rdo_first_break - accu_rdo_first);
    p->sp_pre = rfo_pc(accu_rfo_pre);
    p->sp_end = rfo_pc(accu_rfo_end);
    p->sp_post = rfo_pc(accu_rfo_post);
    p->sp_break = rfo_pc(accu_rfo_break);
    const unsigned bytes = (accu_rdp_short_tmem_end - accu_rdp_short_tmem) * 4;
    const uint32_t saved_sr = C0_STATUS();
    C0_WRITE_STATUS(saved_sr & ~1u);
    if (bytes > ACCU_rdp_short_tmem_code_BYTES || !accu_probe_quiet_ntsc_video()) {
        p->flags = BAD_SETUP;
        goto finished;
    }
    dp[STATUS] = 0x15;
    barrier();
    p->vi_control = vi[0];
    p->h_start = vi[9];
    p->v_start = vi[10];
    accu_install_code(ACCU_SCRATCH(rdp_short_tmem_code), accu_rdp_short_tmem, bytes);
    struct rdo_row *const r = (void *)ACCU_SCRATCH(rdp_restart_offer_live);
    for (unsigned v = 0; v < RDO_VISITS; ++v)
        for (unsigned i = 0; i < RDO_CELLS * RDO_TAPS; ++i) {
            const unsigned index = v ? RDO_CELLS * RDO_TAPS - 1 - i : i;
            const struct rdo_tap *const tap = &rdo_taps[index % RDO_TAPS];
            const unsigned cell = index / RDO_TAPS;
            memset(r, 0, sizeof *r);
            r->visit = v;
            r->producer = cell / RDO_IRQ_MODES;
            r->irq = cell % RDO_IRQ_MODES;
            r->observer = tap->observer;
            r->age = tap->age;
            r->slot = tap->slot;
            rdo_trial(r);
            p->rows[p->complete++] = *r;
            p->flags |= r->flags;
            if (r->flags & BAD_SETUP)
                goto finished;
        }
finished:
    rfo_sp_regs[4] = RFO_SP_STOP;
    if (*mi & MI_DP)
        ack_dp();
    C0_WRITE_STATUS(saved_sr);
    data_cache_hit_writeback(p, sizeof *p);
    accu_probe_capture(PROBE_ID, p, sizeof *p);
    accu_exact(result, p->flags, 0);
    if (!p->flags)
        rdo_score(result, p);
}
