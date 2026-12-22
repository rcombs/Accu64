#include "rsp_cpu_yield_layout.h"

#define YTK_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.62.rsp_cpu_yield")))
#define YTK_TABLE __attribute__((section(".rodata.accu64.after_scopes.final.62.rsp_cpu_yield")))

enum { YTK_STATUS, YTK_MI, YTK_CAUSE, YTK_CURRENT, YTK_PRE_RESULT, YTK_OBSERVERS };
enum {
    YTK_MAGIC = 0x59544b31, /* YTK1 */
    YTK_KINDS = 3, YTK_BACKGROUNDS = 2, YTK_RSP_ENTRY = SIP_RSP_ENTRY,
    YTK_TASK = 0xfc0, YTK_TASK_BYTES = 64, YTK_SETTLE = 832,
    YTK_CANARY = 0xc19acbe7u, YTK_CLEAR_SIGNALS = 0x00aaaa00u,
    YTK_LIST_BYTES = ACCU_yield_dpc_list_BYTES - 64,
};
static const uint16_t ytk_ages[] YTK_TABLE = {0, 64, 112, 160, 208, 248, 272, 288, 320, 416};
enum { YTK_AGES = sizeof ytk_ages / sizeof *ytk_ages,
       YTK_ROWS = VISITS * YTK_BACKGROUNDS * YTK_AGES * YTK_OBSERVERS * YTK_KINDS };

struct ytk_plan { uint32_t target, end, gap, address, mask; };
struct ytk_clock {
    uint32_t target, anchor;
    struct stamp offer, release, issue, tap;
    uint32_t sample, last_clear, anchor_next;
    struct stamp pre;
    uint32_t pre_value;
};
struct ytk_row {
    uint32_t visit, background, age, observer, kind, flags;
    struct ytk_clock clock;
    uint32_t status_before, mi_before, cause_before, dram_before, len_before, current_before, dpc_before, ri_before;
    uint32_t status, pc, result, work, guard, kind_after, dram, len, mi, cause, current, dpc_status, ri_after;
    struct stamp settle;
    uint32_t early_status, early_mi, early_cause, settled_count;
    uint32_t ack, cause_ack, final_current, final_status, final_mi;
};
struct ytk_report {
    uint32_t magic, version, count, completed, flags, stride;
    uint32_t cpu_entry, offer_pc, release_pc, write_pc, tap_pc, pre_pc, rsp_entry, poll_pc, break_pc;
    uint32_t list, end, vi_control, vi_h, vi_v, vi_current, mi_mask, cpu_status;
    struct ytk_row rows[YTK_ROWS];
};
#define ytk (*(struct ytk_report *)ACCU_SCRATCH(probe_packet))
_Static_assert(sizeof(struct ytk_plan) == 20 && sizeof(struct ytk_clock) == 64 &&
               offsetof(struct ytk_clock, tap) == 32 && offsetof(struct ytk_report, rows) == 92 &&
               sizeof(struct ytk_row) == 216 && sizeof ytk <= ACCU_probe_packet_BYTES,
               "CPU yield packet and installed sampler layout");
_Static_assert(YTK_TASK + YTK_TASK_BYTES == 0x1000 && YTK_IMAGE_BYTES <= ACCU_grant_release_code_BYTES,
               "CPU yield task header and instruction image ranges");

extern const uint32_t accu_ytk_pre_tap[];
extern const uint32_t accu_ytk_cpu[], accu_ytk_offer[], accu_ytk_release[], accu_ytk_write[], accu_ytk_tap[];
extern const uint32_t accu_ytk_rsp[], accu_ytk_rsp_poll[], accu_ytk_rsp_break[], accu_ytk_rsp_end[];

static YTK_CODE void ytk_install(void)
{
    uint32_t *const words = ACCU_SCRATCH_ARRAY(yield_dpc_list, uint32_t);
    uint32_t *const list = words + 8;
    memset(words, 0, ACCU_yield_dpc_list_BYTES);
    list[YTK_LIST_BYTES / 4 - 2] = 0xe9000000; /* Terminal FullSync. */
    list[-1] = list[YTK_LIST_BYTES / 4] = YTK_CANARY;
    data_cache_hit_writeback(words, ACCU_yield_dpc_list_BYTES);
    ytk.list = PhysicalAddr(list);
    ytk.end = ytk.list + YTK_LIST_BYTES;
    accu_install_code(ACCU_SCRATCH(grant_release_code), accu_ytk_cpu, YTK_IMAGE_BYTES);
    for (unsigned i = 0; i < (unsigned)(accu_ytk_rsp_end - accu_ytk_rsp); ++i)
        imem[YTK_RSP_ENTRY / 4 + i] = accu_ytk_rsp[i];
    fence();
}

static YTK_CODE void ytk_run(struct ytk_row *r)
{
    uint32_t *const code = (void *)ACCU_SCRATCH(grant_release_code);
    uint32_t *const write = code + (accu_ytk_write - accu_ytk_cpu);
    uint32_t *const tap = code + (accu_ytk_tap - accu_ytk_cpu);
    uint32_t *const pre = code + (accu_ytk_pre_tap - accu_ytk_cpu);
    *(volatile uint32_t *)UncachedAddr(pre) =
        r->observer == YTK_PRE_RESULT ? *accu_ytk_pre_tap : 0x00006025u; /* or t4,zero,zero */
    *(volatile uint32_t *)UncachedAddr(write) = r->age ? *accu_ytk_write : 0;
    *(volatile uint32_t *)UncachedAddr(tap) =
        r->observer == YTK_CAUSE ? 0x400b6800u : /* mfc0 t3,Cause */
        r->observer == YTK_PRE_RESULT ? 0x00005825u : *accu_ytk_tap;
    fence();
    inst_cache_hit_invalidate(pre, sizeof *pre);
    inst_cache_hit_invalidate(write, sizeof *write);
    inst_cache_hit_invalidate(tap, sizeof *tap);

    const uint32_t stopped = SP_STATUS_HALTED | SP_STATUS_INTERRUPT_ON_BREAK;
    sp[4] = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_BROKE | SP_WSTATUS_CLEAR_INTR |
            SP_WSTATUS_SET_INTR_BREAK | SP_WSTATUS_CLEAR_SSTEP | YTK_CLEAR_SIGNALS;
    REG(0xa4080000u) = YTK_RSP_ENTRY;
    for (unsigned addr = YTK_TASK; addr < YTK_TASK + YTK_TASK_BYTES; addr += 4)
        dmem[addr / 4] = addr == YTK_TASK ? r->kind : 0;
    dmem[YTK_RESULT / 4] = OLD;
    dmem[YTK_WORK / 4] = 0;
    dmem[YTK_GUARD / 4] = YTK_CANARY;
    dp[3] = 0x15; /* Mapped mode, unfrozen, unflushed. */
    if (r->background)
        dp[0] = ytk.list;
    else
        dp[3] = 0;
    fence();

    r->status_before = sp[4];
    r->mi_before = *mi;
    r->cause_before = sip_cause();
    r->dram_before = sp[1];
    r->len_before = sp[2];
    r->current_before = dp[2];
    r->dpc_before = dp[3];
    r->ri_before = REG(RI_REFRESH);
    if ((r->status_before & SIP_STATUS_MASK) != stopped || (r->mi_before & (MI_SP | MI_DP)) ||
        (r->cause_before & SIP_IP2) || (r->dpc_before & DPC_BUSY_MASK) != (r->background ? 0x400u : 0)) {
        r->flags = BAD_SETUP;
        return;
    }

    const uint32_t addresses[] = {0xa4040010, 0xa4300008, 0, 0xa4100008, 0xa4000000 | YTK_RESULT};
    const uint32_t masks[] = {0, MI_SP, SIP_IP2, 0, 0};
    const struct ytk_plan plan = {
        r->background ? 0xa4100004u : 0xa410000cu, r->background ? ytk.end : 0,
        r->age ? r->age : 64, addresses[r->observer], masks[r->observer],
    };
    typedef void (*worker)(struct ytk_clock *, const struct ytk_plan *, const void *);
    ((worker)(uintptr_t)code)(&r->clock, &plan, code);

    while (TICKS_READ() - r->clock.release.lo < YTK_SETTLE) {}
    r->settle.lo = TICKS_READ();
    r->early_status = sp[4];
    r->early_mi = *mi;
    r->early_cause = sip_cause();
    r->settle.hi = TICKS_READ();
    /* Preserve the fixed-age result above even when an engine posts
       BREAK later. Drain the old interrupt before staging the next visit. */
    uint32_t status = r->early_status, pending = r->early_mi;
    while ((!(status & SP_STATUS_HALTED) || !(pending & MI_SP)) &&
           TICKS_READ() - r->settle.hi < TIMEOUT) {
        status = sp[4];
        pending = *mi;
    }
    r->settled_count = TICKS_READ();
    r->status = status;
    r->pc = REG(0xa4080000u);
    r->result = dmem[YTK_RESULT / 4];
    r->work = dmem[YTK_WORK / 4];
    r->guard = dmem[YTK_GUARD / 4];
    r->kind_after = dmem[YTK_TASK / 4];
    r->dram = sp[1];
    r->len = sp[2];
    r->mi = *mi;
    r->cause = sip_cause();
    r->current = dp[2];
    r->dpc_status = dp[3];
    r->ri_after = REG(RI_REFRESH);
    sp[4] = SP_WSTATUS_CLEAR_INTR | (status & SP_STATUS_HALTED ? 0 : SP_WSTATUS_SET_HALT);
    fence();
    r->ack = *mi;
    r->cause_ack = sip_cause();

    const uint32_t expected = stopped | SP_STATUS_BROKE | (r->age ? SP_STATUS_SIG0 : 0);
    if ((r->status & SIP_STATUS_MASK) != expected || r->pc != ytk.break_pc + 4 ||
        r->dram != r->dram_before || r->len != r->len_before)
        r->flags |= BAD_SP;
    if (r->result == YTK_NORMAL ? r->work != YTK_ITERATIONS * YTK_ADDITIONS :
        r->result != YTK_YIELDED || !r->age || r->work < YTK_ADDITIONS ||
        r->work > YTK_ITERATIONS * YTK_ADDITIONS || r->work % YTK_ADDITIONS)
        r->flags |= BAD_DATA;
    if (r->guard != YTK_CANARY || r->kind_after != r->kind)
        r->flags |= BAD_DATA;
    /* The early offers precede a worker poll by many slots. The late
       offers and no-write body must keep the ordinary completion path. */
    if ((!r->age || r->age >= 320) && r->result != YTK_NORMAL)
        r->flags |= BAD_DATA;
    for (unsigned addr = YTK_TASK + 4; addr < YTK_TASK + YTK_TASK_BYTES; addr += 4)
        if (dmem[addr / 4])
            r->flags |= BAD_DATA;
    if (!(r->mi & MI_SP) || !(r->cause & SIP_IP2) || (r->ack & MI_SP) || (r->cause_ack & SIP_IP2))
        r->flags |= BAD_ACK;

    if (r->background) {
        const uint32_t start = TICKS_READ();
        while (!(*mi & MI_DP) && TICKS_READ() - start < TIMEOUT) {}
    }
    r->final_current = dp[2];
    r->final_status = dp[3];
    r->final_mi = *mi;
    REG(0xa4300000u) = 0x800;
    fence();
    if ((r->final_status & DPC_BUSY_MASK) || (*mi & MI_DP) ||
        (!!(r->final_mi & MI_DP) != r->background) ||
        r->final_current != (r->background ? ytk.end : r->current_before))
        r->flags |= BAD_DP;
    const volatile uint32_t *const list = (const void *)(uintptr_t)(0xa0000000u | ytk.list);
    if (list[-1] != YTK_CANARY || list[YTK_LIST_BYTES / 4] != YTK_CANARY ||
        list[YTK_LIST_BYTES / 4 - 2] != 0xe9000000u || list[YTK_LIST_BYTES / 4 - 1])
        r->flags |= BAD_DATA;

    const struct ytk_clock *const t = &r->clock;
    if (t->anchor - t->target > 8 || t->anchor_next - t->anchor > 1 || t->release.lo - t->target > 32 ||
        t->release.hi - t->release.lo > 64 || t->offer.lo - (t->target - 48) > 8 ||
        (int32_t)(t->release.lo - t->offer.hi) <= 0 ||
        t->pre.lo - t->release.hi - (plan.gap - YTK_PROBE_LEAD) > 12 ||
        (int32_t)(t->issue.lo - t->pre.hi) < 0 ||
        t->issue.lo - t->release.hi - plan.gap > 12 || t->issue.hi - t->issue.lo > 64 ||
        (int32_t)(t->tap.lo - t->issue.hi) < 0 || t->tap.hi - t->tap.lo > 128)
        r->flags |= BAD_CLOCK;
    if (r->observer == YTK_CURRENT &&
        (r->background ? (t->sample < ytk.list || t->sample > ytk.end || (t->sample & 7)) :
         t->sample != r->current_before))
        r->flags |= BAD_DP;
    if (r->observer == YTK_PRE_RESULT ? (t->pre_value != OLD && t->pre_value != YTK_NORMAL) : t->pre_value != 0)
        r->flags |= BAD_DATA;
}

static YTK_CODE void ytk_score(void)
{
    /* Aligned NTSC control captures, allowing one observer period at
       either edge. The nearest offer (+288) can take either exit. */
    static const struct { uint16_t lo, hi; } irq[] YTK_TABLE = {
        {280, 336}, {57, 105}, {105, 158}, {155, 202}, {214, 261},
        {256, 302}, {281, 336}, {282, 332},
    };
    static const uint16_t work[] YTK_TABLE = {288, 72, 120, 168, 216, 264, 288, 288, 288, 288};
    accu_timing_relative();
    for (unsigned i = 0; i < ytk.completed; ++i) {
        const struct ytk_row *const r = &ytk.rows[i];
        const struct ytk_clock *const t = &r->clock;
        const unsigned slot = ordered(i % (YTK_ROWS / VISITS), YTK_ROWS / VISITS, r->visit);
        const unsigned age = slot / (YTK_OBSERVERS * YTK_KINDS) % YTK_AGES;
        accu_timing_in_range(t->release.lo - t->target, 15, 15);
        accu_timing_in_range(r->work, work[age], work[age]);
        if (r->background && r->observer == YTK_CURRENT)
            accu_timing_in_range(t->sample - ytk.list, 8, YTK_LIST_BYTES - 8);
        if (r->observer == YTK_PRE_RESULT) {
            if (t->pre_value == YTK_NORMAL)
                accu_timing_at_least(t->pre.hi - t->release.lo, 280);
            else
                accu_timing_at_most(t->pre.lo - t->release.hi, 336);
        }
        if ((r->observer == YTK_MI || r->observer == YTK_CAUSE) && age < sizeof irq / sizeof *irq) {
            const uint32_t mask = r->observer == YTK_MI ? MI_SP : SIP_IP2;
            if (t->sample & mask) {
                const uint32_t lo = t->last_clear ? t->last_clear : t->release.lo;
                accu_timing_overlaps(lo - t->release.hi, t->tap.hi - t->release.lo, irq[age].lo, irq[age].hi);
            } else {
                accu_timing_at_most(t->tap.lo - t->release.hi, irq[age].hi);
            }
        }
    }
}

YTK_CODE void accu_rsp_cpu_yield(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC || get_memory_size() != 0x800000) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_rdp_sp_video(result))
        return;
    const uint32_t saved = C0_STATUS();
    C0_WRITE_STATUS(saved & ~1u);
    memset(&ytk, 0, sizeof ytk);
    ytk.magic = YTK_MAGIC;
    ytk.version = 1;
    ytk.count = YTK_ROWS;
    ytk.stride = sizeof(struct ytk_row);
    ytk.cpu_entry = (uintptr_t)ACCU_SCRATCH(grant_release_code);
    ytk.offer_pc = ytk.cpu_entry + 4 * (accu_ytk_offer - accu_ytk_cpu);
    ytk.release_pc = ytk.cpu_entry + 4 * (accu_ytk_release - accu_ytk_cpu);
    ytk.write_pc = ytk.cpu_entry + 4 * (accu_ytk_write - accu_ytk_cpu);
    ytk.tap_pc = ytk.cpu_entry + 4 * (accu_ytk_tap - accu_ytk_cpu);
    ytk.pre_pc = ytk.cpu_entry + 4 * (accu_ytk_pre_tap - accu_ytk_cpu);
    ytk.rsp_entry = YTK_RSP_ENTRY;
    ytk.poll_pc = YTK_RSP_ENTRY + 4 * (accu_ytk_rsp_poll - accu_ytk_rsp);
    ytk.break_pc = YTK_RSP_ENTRY + 4 * (accu_ytk_rsp_break - accu_ytk_rsp);
    REG(0xa430000cu) = 0x556; /* MI masks SP only. */
    fence();
    if (!accu_probe_quiet_ntsc_video() || REG(0xa4500004u) ||
        (REG(0xa450000cu) & 0xc0000000u) || ((REG(0xa4600010u) | REG(0xa4800018u)) & 3)) {
        ytk.flags = BAD_SETUP;
    } else {
        vi[4] = 0;
        fence();
        ytk_install();
        ytk.vi_control = vi[0];
        ytk.vi_current = vi[4];
        ytk.vi_h = vi[9];
        ytk.vi_v = vi[10];
        ytk.mi_mask = REG(0xa430000cu);
        ytk.cpu_status = C0_STATUS();
        if ((ytk.vi_control & 3) || ytk.vi_current || ytk.vi_h || ytk.vi_v != SIP_QUIET ||
            ytk.mi_mask != MI_SP || (ytk.cpu_status & 1))
            ytk.flags = BAD_SETUP;
        for (unsigned visit = 0; visit < VISITS && !(ytk.flags & BAD_SETUP); ++visit)
            for (unsigned step = 0; step < YTK_ROWS / VISITS && !(ytk.flags & BAD_SETUP); ++step) {
                const unsigned i = ordered(step, YTK_ROWS / VISITS, visit);
                struct ytk_row *const r = &ytk.rows[ytk.completed++];
                r->visit = visit;
                r->background = i / (YTK_AGES * YTK_OBSERVERS * YTK_KINDS);
                r->age = ytk_ages[i / (YTK_OBSERVERS * YTK_KINDS) % YTK_AGES];
                r->observer = i / YTK_KINDS % YTK_OBSERVERS;
                r->kind = i % YTK_KINDS;
                ytk_run(r);
                ytk.flags |= r->flags;
            }
    }
    const unsigned bytes = offsetof(struct ytk_report, rows) + ytk.completed * sizeof(struct ytk_row);
    data_cache_hit_writeback(&ytk, bytes);
    accu_probe_capture(ACCU_RDP_MAPPED_SP_PHASE, &ytk, bytes);
    accu_exact(result, ytk.flags, 0);
    if (!ytk.flags)
        ytk_score();
    C0_WRITE_STATUS(saved);
}
