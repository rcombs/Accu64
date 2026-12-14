#define RFO_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.45.rdp_fullsync_producer")))
#define RFO_DATA __attribute__((section(".rodata.accu64.after_scopes.final.45.rdp_fullsync_producer")))

enum {
    RFO_MAGIC = 0x52464f31, /* RFO1 */
    RFO_IMEM = 0x520, RFO_LOCAL = 0x20, RFO_LOCAL_SENTINEL = 0x6b1d88a7, RFO_VISITS = 2,
};
enum { RFO_CPU, RFO_RSP };
enum { RFO_CURRENT, RFO_STATUS, RFO_IRQ, RFO_END, RFO_ACK, RFO_SIGNALS, RFO_LOCAL_CURRENT, RFO_LOCAL_STATUS };
enum { RFO_QUIET, RFO_PRIMED };
enum { RFO_FULLSYNC, RFO_NOP };

static const uint8_t rfo_ages[] RFO_DATA = {0, 1, 2, 3, 8, 12, 16, 20, 24, 30, 36, 44, 52, 60, 68, 76, 88, 104, 128, 160};
static const uint8_t rfo_nop_ages[] RFO_DATA = {0, 24, 96};
static const uint8_t rfo_signal_ages[] RFO_DATA = {0, 1, 2, 3, 8, 10, 12, 16, 20, 26, 36};
static const uint8_t rfo_local_slots[] RFO_DATA = {2, 8, 16};
/* Keep the observer table with the late scope. A compiler-generated
   switch table lands before #1464's aligned completion observer. */
static const uint32_t rfo_observer_address[] RFO_DATA = {
    [RFO_CURRENT] = 0xa4100008, [RFO_STATUS] = 0xa410000c, [RFO_IRQ] = 0xa4300008,
    [RFO_END] = 0xa4100004, [RFO_ACK] = 0xa4300008, [RFO_SIGNALS] = 0xa4040010,
    [RFO_LOCAL_CURRENT] = 0xa4100008, [RFO_LOCAL_STATUS] = 0xa410000c,
};
enum {
    RFO_FULL_ROWS = 4 * sizeof rfo_ages + 1,
    RFO_NOP_ROWS = 4 * sizeof rfo_nop_ages + 1,
    RFO_RSP_ROWS = sizeof rfo_signal_ages + 2 * sizeof rfo_local_slots,
    RFO_ROWS = RFO_VISITS * 2 * (2 * (RFO_FULL_ROWS + RFO_NOP_ROWS) + RFO_RSP_ROWS),
};

struct rfo_row {
    uint32_t visit, producer, history, command, observer, age, slot, flags;
    struct bracket dispatch;
    struct short_read clock, sample;
    struct short_state before, after;
    struct bracket ack_ticks;
    uint32_t ack, old_start, old_end, start, end, beam_before, beam_after;
    struct fullsync_devices devices_before, devices_after;
    uint32_t sp_pc, local_word, local_guard, mem_before, dram_before, mem_after, dram_after;
    uint32_t words[SFR_WORDS];
};
struct rfo_report {
    uint32_t magic, stride, total, complete, flags, base, code, plan;
    uint32_t vi_control, h_start, v_start, cpu_write, cpu_lw;
    uint32_t sp_pre, sp_end, sp_post, sp_break;
    struct rfo_row rows[RFO_ROWS];
};

#define rfo_packet (*(struct rfo_report *)ACCU_SCRATCH(probe_packet))
ACCU_SCRATCH_CHECK(rdp_fullsync_live, sizeof(struct rfo_row), 16);
ACCU_SCRATCH_BEFORE(rdp_short_tmem_plan, rdp_fullsync_live);
ACCU_SCRATCH_BEFORE(rdp_fullsync_live, probe_packet);
_Static_assert(offsetof(struct rfo_report, rows) == 68 && sizeof(struct rfo_row) == 264 &&
               sizeof rfo_packet <= ACCU_probe_packet_BYTES &&
               (ACCU_rdp_fullsync_live_OFFSET & 0x1fffu) >=
               (ACCU_rdp_short_tmem_plan_OFFSET & 0x1fffu) + ACCU_rdp_short_tmem_plan_BYTES &&
               (ACCU_rdp_fullsync_live_OFFSET & 0x1fffu) + ACCU_rdp_fullsync_live_BYTES <= 0x2000,
               "Producer crossover packet and separate D-cache indices");

extern const uint32_t accu_rdp_short_tmem_offer[], accu_rdp_short_tmem_read[];
extern const uint32_t accu_rfo_worker[], accu_rfo_worker_end[], accu_rfo_pre[], accu_rfo_end[], accu_rfo_post[], accu_rfo_break[];

static volatile uint32_t *const rfo_sp_regs = (void *)0xa4040000u;
static volatile uint32_t *const rfo_sp_pc = (void *)0xa4080000u;
static volatile uint32_t *const rfo_imem = (void *)0xa4001000u;
static volatile uint32_t *const rfo_dmem = (void *)0xa4000000u;
enum {
    RFO_SP_STOP = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_BROKE | SP_WSTATUS_CLEAR_INTR |
                  SP_WSTATUS_CLEAR_INTR_BREAK | SP_WSTATUS_CLEAR_SIG0 | SP_WSTATUS_CLEAR_SIG1 |
                  SP_WSTATUS_CLEAR_SSTEP,
    RFO_SP_SIGNALS = SP_STATUS_SIG0 | SP_STATUS_SIG1,
    RFO_SP_FINISHED = SP_STATUS_HALTED | SP_STATUS_BROKE | RFO_SP_SIGNALS,
};

RFO_CODE static unsigned rfo_pc(const uint32_t *label)
{
    return RFO_IMEM + (label - accu_rfo_worker) * 4;
}

RFO_CODE static void rfo_prepare_worker(unsigned pc_end, unsigned slot, unsigned observer, uint32_t end)
{
    rfo_sp_regs[4] = RFO_SP_STOP;
    *rfo_sp_pc = RFO_IMEM;
    for (unsigned i = 0; i < accu_rfo_worker_end - accu_rfo_worker; ++i)
        rfo_imem[RFO_IMEM / 4 + i] = accu_rfo_worker[i];
    if (slot) {
        const unsigned cp0 = observer == RFO_LOCAL_CURRENT ? 10 : 11;
        rfo_imem[pc_end / 4 + slot] = 0x40060000u | (cp0 << 11);
    }
    rfo_dmem[RFO_LOCAL / 4] = end;
    rfo_dmem[RFO_LOCAL / 4 + 1] = ~SFR_GUARD;
    rfo_dmem[RFO_LOCAL / 4 + 2] = SFR_GUARD;
    rfo_dmem[RFO_LOCAL / 4 + 3] = SFR_GUARD;
    barrier();
}

RFO_CODE static bool rfo_predecessor(const struct rfo_row *r)
{
    const uint32_t prime[] = {0xe7000000, 0, 0xe9000000, 0};
    if (r->history == RFO_PRIMED) {
        if (!submit_auxiliary(prime, sizeof prime / sizeof *prime))
            return false;
    } else if (rfo_packet.complete || dp[END] == rfo_packet.base + 8) {
        /* Give END a distinct idle readback without fetching a predecessor. */
        dp[START] = AUXILIARY;
        barrier();
        dp[END] = AUXILIARY;
        barrier();
    }
    wait_until(TICKS_READ(), 256);
    return !(dp[STATUS] & DPC_UNSETTLED) && !(*mi & MI_DP);
}

static inline __attribute__((always_inline)) void rfo_install_route(unsigned age, bool rsp)
{
    const uint32_t idle_route[] = {0, 0};
    const uint32_t sp_route[] = {0x3c18a404, 0x3718000c}; /* $t8 = SP_STATUS - 4 */
    const unsigned offer_word = accu_rdp_short_tmem_offer - accu_rdp_short_tmem;
    const unsigned tap_open = accu_rdp_short_tmem_read - accu_rdp_short_tmem - 1;
    const unsigned branch_slot = offer_word + 4;
    const unsigned target = tap_open - 2 * age;
    /* The quick ages use up to six padding NOPs at the end of the normal
       Count gate before reaching the same Count/LW/dependency/Count. */
    const uint32_t branch = age < 4 ? 0x10000000u | (target - branch_slot - 1) :
        accu_rdp_short_tmem[branch_slot];
    uint32_t *const sampler = (void *)ACCU_SCRATCH(rdp_short_tmem_code);
    accu_install_code(sampler + offer_word - 2, rsp ? sp_route : idle_route, sizeof sp_route);
    accu_install_code(sampler + branch_slot, &branch, sizeof branch);
}

RFO_CODE static void rfo_trial(struct rfo_row *r)
{
    if (!rfo_predecessor(r)) {
        r->flags |= BAD_SETUP;
        return;
    }
    const uint32_t end = rfo_packet.base + 8;
    const bool rsp = r->producer == RFO_RSP, fullsync = r->command == RFO_FULLSYNC;
    const uint32_t words[SFR_WORDS] = {
        fullsync ? 0xe9000000u : 0, 0, 0, 0, 0, 0, 0, SFR_GUARD,
    };
    memcpy(commands, words, sizeof words);
    data_cache_hit_writeback(commands, sizeof words);
    rfo_prepare_worker(rfo_packet.sp_end, r->slot, r->observer, end);
    r->mem_before = rfo_sp_regs[0];
    r->dram_before = rfo_sp_regs[1];
    r->old_start = dp[START];
    r->old_end = dp[END];
    r->devices_before = fullsync_devices();
    r->beam_before = vi[4];
    r->before = short_state();
    if (!fullsync_quiet(&r->devices_before) || r->old_end == end ||
        (r->before.mi & (MI_DP | 1)) || (r->before.status & DPC_UNSETTLED)) {
        r->flags |= BAD_SETUP;
        return;
    }

    rfo_install_route(r->age, rsp);
    uint32_t *const sampler = (void *)ACCU_SCRATCH(rdp_short_tmem_code);
    short_live = (struct short_plan){
        .end = rsp ? SP_WSTATUS_CLEAR_HALT : end,
        .age = r->age,
        .kind = SHORT_TAP,
    };
    const volatile uint32_t *const address = (void *)(uintptr_t)rfo_observer_address[r->observer];
    dp[START] = rfo_packet.base;
    barrier();
    ((void (*)(struct short_plan *, const volatile uint32_t *, uint32_t, uint32_t))sampler)
        (&short_live, address, UINT32_MAX, 0);

    const uint32_t epoch = short_live.offer.lo;
    wait_until(epoch, SHORT_SETTLE);
    r->dispatch = short_live.offer;
    r->clock = short_live.clock;
    r->sample = short_live.first.after;
    r->after = short_state();
    uint32_t ack_open, ack_value, ack_close;
    __asm__ volatile(
        ".set push\n\t.set noreorder\n\t"
        "mfc0 %0,$9\n\tsw %3,0(%4)\n\tsync\n\tlw %1,8(%4)\n\tmfc0 %2,$9\n\t.set pop"
        : "=&r"(ack_open), "=&r"(ack_value), "=&r"(ack_close)
        : "r"(0x800u), "r"(mi_mode) : "memory");
    r->ack_ticks = (struct bracket){ack_open, ack_close};
    r->ack = ack_value;
    r->devices_after = fullsync_devices();
    r->beam_after = vi[4];
    r->start = dp[START];
    r->end = dp[END];
    r->sp_pc = *rfo_sp_pc;
    r->local_word = rfo_dmem[RFO_LOCAL / 4 + 2];
    r->local_guard = rfo_dmem[RFO_LOCAL / 4 + 3];
    r->mem_after = rfo_sp_regs[0];
    r->dram_after = rfo_sp_regs[1];

    const volatile uint32_t *source = UncachedAddr(commands);
    for (unsigned i = 0; i < SFR_WORDS; ++i) {
        r->words[i] = source[i];
        if (r->words[i] != words[i])
            r->flags |= BAD_DATA;
    }
    const uint32_t expected_pc = rsp ? rfo_packet.sp_break + 4 : RFO_IMEM;
    const uint32_t expected_sp = rsp ? RFO_SP_FINISHED : SP_STATUS_HALTED;
    if (!fullsync_quiet(&r->devices_after) ||
        (r->devices_after.sp_status & (RFO_SP_FINISHED | SP_STATUS_INTERRUPT_ON_BREAK)) != expected_sp ||
        r->sp_pc != expected_pc || r->mem_before != r->mem_after || r->dram_before != r->dram_after ||
        r->local_guard != SFR_GUARD || rfo_dmem[RFO_LOCAL / 4 + 1] != ~SFR_GUARD ||
        (!r->slot && r->local_word != (rsp ? RFO_LOCAL_SENTINEL : SFR_GUARD)))
        r->flags |= BAD_DATA;
    if (r->slot && ((r->observer == RFO_LOCAL_CURRENT && r->local_word != rfo_packet.base &&
                     r->local_word != end && r->local_word != r->before.current) ||
                    (r->observer == RFO_LOCAL_STATUS && r->local_word == RFO_LOCAL_SENTINEL)))
        r->flags |= BAD_DATA;
    if (r->start != rfo_packet.base || r->end != end || r->after.current != end ||
        (r->after.status & (DPC_UNSETTLED | SHORT_TMEM_BUSY)) ||
        ((r->after.tmem - r->before.tmem) & SHORT_MASK) ||
        !!(r->after.mi & MI_DP) != fullsync || (r->after.mi & 1) || (r->ack & (MI_DP | 1)))
        r->flags |= BAD_DP;
    if ((r->observer == RFO_END && r->sample.value != r->old_end && r->sample.value != end) ||
        (r->observer == RFO_CURRENT && r->sample.value != r->before.current &&
         r->sample.value != rfo_packet.base && r->sample.value != end) ||
        (!fullsync && address == mi && (r->sample.value & MI_DP)) ||
        (r->observer == RFO_ACK && !!(r->sample.value & MI_DP) != fullsync))
        r->flags |= BAD_DP;
    if (r->dispatch.hi - epoch > 64 || epoch - r->clock.hi > 32 ||
        r->clock.hi - r->clock.lo > 128 || r->sample.lo - epoch - r->age > 96 ||
        r->sample.hi - r->sample.lo > 128 || r->after.ticks.lo - epoch < SHORT_SETTLE ||
        r->ack_ticks.hi - r->ack_ticks.lo > 128 ||
        r->beam_before != r->beam_after || vi[0] || vi[9] || vi[10] != rfo_packet.v_start)
        r->flags |= BAD_PACE;
}

RFO_CODE static void rfo_run_trial(unsigned visit, unsigned producer, unsigned history, unsigned command, unsigned i)
{
    struct rfo_row *const r = (void *)ACCU_SCRATCH(rdp_fullsync_live);
    memset(r, 0, sizeof *r);
    r->visit = visit;
    r->producer = producer;
    r->history = history;
    r->command = command;
    const bool nop = command == RFO_NOP;
    const unsigned count = nop ? sizeof rfo_nop_ages : sizeof rfo_ages;
    if (i < 4 * count) {
        r->observer = i / count;
        r->age = (nop ? rfo_nop_ages : rfo_ages)[i % count];
    } else if (i == 4 * count) {
        r->observer = RFO_ACK;
        r->age = 192;
    } else if ((i -= 4 * count + 1) < sizeof rfo_signal_ages) {
        r->observer = RFO_SIGNALS;
        r->age = rfo_signal_ages[i];
    } else {
        i -= sizeof rfo_signal_ages;
        r->observer = RFO_LOCAL_CURRENT + i / sizeof rfo_local_slots;
        r->slot = rfo_local_slots[i % sizeof rfo_local_slots];
        r->age = 128;
    }
    rfo_trial(r);
    rfo_packet.rows[rfo_packet.complete++] = *r;
    rfo_packet.flags |= r->flags;
}

RFO_CODE static void short_fullsync_producer(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_rdp_sp_video(result))
        return;
    memset(&rfo_packet, 0, sizeof rfo_packet);
    rfo_packet.magic = RFO_MAGIC;
    rfo_packet.stride = sizeof(struct rfo_row);
    rfo_packet.total = RFO_ROWS;
    rfo_packet.base = PhysicalAddr(commands);
    rfo_packet.code = (uintptr_t)ACCU_SCRATCH(rdp_short_tmem_code);
    rfo_packet.plan = (uintptr_t)&short_live;
    rfo_packet.cpu_write = rfo_packet.code + 4 * (accu_rdp_short_tmem_offer - accu_rdp_short_tmem + 1);
    rfo_packet.cpu_lw = rfo_packet.code + 4 * (accu_rdp_short_tmem_read - accu_rdp_short_tmem);
    rfo_packet.sp_pre = rfo_pc(accu_rfo_pre);
    rfo_packet.sp_end = rfo_pc(accu_rfo_end);
    rfo_packet.sp_post = rfo_pc(accu_rfo_post);
    rfo_packet.sp_break = rfo_pc(accu_rfo_break);
    const unsigned bytes = (accu_rdp_short_tmem_end - accu_rdp_short_tmem) * 4;
    const uint32_t saved_sr = C0_STATUS();
    C0_WRITE_STATUS(saved_sr & ~1u);
    const unsigned prefix = accu_rdp_short_tmem_offer - accu_rdp_short_tmem;
    const unsigned tap_open = accu_rdp_short_tmem_read - accu_rdp_short_tmem - 1;
    bool padding = !accu_rdp_short_tmem[prefix - 1] && !accu_rdp_short_tmem[prefix - 2];
    for (unsigned i = 1; i <= 6; ++i)
        padding &= !accu_rdp_short_tmem[tap_open - i];
    if (bytes > ACCU_rdp_short_tmem_code_BYTES || !padding || !accu_probe_quiet_ntsc_video()) {
        rfo_packet.flags = BAD_SETUP;
    } else {
        dp[STATUS] = 0x15;
        barrier();
        rfo_packet.vi_control = vi[0];
        rfo_packet.h_start = vi[9];
        rfo_packet.v_start = vi[10];
        accu_install_code(ACCU_SCRATCH(rdp_short_tmem_code), accu_rdp_short_tmem, bytes);
        for (unsigned visit = 0; visit < RFO_VISITS && !rfo_packet.flags; ++visit) {
            for (unsigned n = 0; n < 8 && !rfo_packet.flags; ++n) {
                const unsigned cell = visit ? 7 - n : n;
                const unsigned producer = RFO_CPU + (cell & 1);
                const unsigned history = (cell >> 1) & 1;
                const unsigned command = cell >> 2;
                const unsigned total = command == RFO_NOP ? RFO_NOP_ROWS :
                    RFO_FULL_ROWS + (producer == RFO_RSP ? RFO_RSP_ROWS : 0);
                for (unsigned i = 0; i < total && !rfo_packet.flags; ++i)
                    rfo_run_trial(visit, producer, history, command, visit ? total - 1 - i : i);
            }
        }
    }
    rfo_sp_regs[4] = RFO_SP_STOP;
    if (*mi & MI_DP)
        ack_dp();
    C0_WRITE_STATUS(saved_sr);
    data_cache_hit_writeback(&rfo_packet, sizeof rfo_packet);
    accu_probe_capture(PROBE_ID, &rfo_packet, sizeof rfo_packet);
    accu_exact(result, rfo_packet.flags, 0);
}

#include "rdp_restart_offer.inc"

RFO_CODE static void fullsync_profiles(struct accu_result *result)
{
    if (accu_load_pipe_plan == ACCU_RDP_SHORT_PRODUCER)
        short_fullsync_producer(result);
    else if (accu_load_pipe_plan == ACCU_RDP_SHORT_RESTART_OFFER)
        short_restart_offer(result);
    else
        test(result);
}
