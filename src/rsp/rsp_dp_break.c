#include "rdp/rdp_test.h"
#include "contention/device_overlap.h"
#include "dmem_bandwidth.h"

#include <rdk.h>

enum { OUTSTANDING, DRAINED, IRQ_DISABLED, ARMS, REPEATS = 2 };
enum { PRIOR_DP, AUDIO_SP, GRAPHICS_SP, AUDIO_BREAK, LATER_DP, EVENTS };
enum { MI_SP = 1, IRQ_BITS = MI_SP | MI_DP, SP_HALTED_BROKE = SP_STATUS_HALTED | SP_STATUS_BROKE,
       SP_COMPLETION_MASK = 0x3ff, DPC_FROZEN = 2, DPC_FREEZE = 8, DPC_UNFREEZE = 4 };
enum { SETUP = 1, EARLY_EVENTS = 2, AUDIO_EVENTS = 4, GRAPHICS_ORDER = 8, FINAL_STATE = 16 };

struct time_span { uint32_t lo, hi; };
struct device_state { uint32_t mi, sp, pc, start, end, current, dpc; };
struct notice {
    struct time_span tick, ack;
    struct device_state device;
    uint32_t after_mi, after_status;
};
struct break_run {
    uint32_t failed, base, end, beam;
    struct time_span release[3], accepted, current;
    struct device_state prior_at_launch, before_break;
    struct notice events[EVENTS];
};
struct observer {
    struct break_run *run;
    uint32_t start, dp_clear;
    bool graphics_offered;
};

#define LATE(name) __attribute__((aligned(64), section(".gnu.linkonce.b.accu64_" #name)))
static struct break_run graphics_break_runs[REPEATS][ARMS] LATE(graphics_break_runs);
static uint32_t prior_command[2] LATE(graphics_break_prior);
static volatile uint32_t *const sp_pc = (void *)0xa4080000;
static volatile uint32_t *const vi = (void *)0xa4400000;
static uint32_t saved_h_video;
static bool graphics_inflight;

static struct device_state snapshot(uint32_t mi)
{
    struct device_state r;
    r.mi = mi;
    r.sp = *sp_status;
    r.pc = *sp_pc;
    r.start = dpc[DPC_START];
    r.end = dpc[DPC_END];
    r.current = dpc[DPC_CURRENT];
    r.dpc = dpc[DPC_STATUS];
    return r;
}

static void observe_graphics(struct observer *p)
{
    struct break_run *r = p->run;
    uint32_t before = TICKS_READ() - p->start;
    if (!r->accepted.hi) {
        if (dpc[DPC_END] == r->end && !(dpc[DPC_STATUS] & (START_VALID | END_VALID)))
            r->accepted.hi = TICKS_READ() - p->start;
        else
            r->accepted.lo = before;
    }
    before = TICKS_READ() - p->start;

    if (!r->current.hi) {
        if (dpc[DPC_CURRENT] == r->end)
            r->current.hi = TICKS_READ() - p->start;
        else
            r->current.lo = before;
    }
}

static void notify(struct observer *p, struct notice *e, uint32_t lo, uint32_t hi, uint32_t mi,
                   unsigned ack)
{
    e->tick = (struct time_span){lo, hi};
    e->device = snapshot(mi);
    if (ack) {
        e->ack.lo = TICKS_READ() - p->start;
        if (ack == MI_DP)
            *mi_mode = 0x800;
        else
            *sp_status = SP_WSTATUS_CLEAR_INTR;
        dma_barrier();
        e->ack.hi = TICKS_READ() - p->start;
    }
    e->after_mi = *mi_interrupt;
    e->after_status = *sp_status;
}

static bool wait_notice(struct observer *p, unsigned event, bool irq)
{
    struct break_run *r = p->run;
    struct notice *wanted = &r->events[event];
    const uint32_t limit = TICKS_READ() - p->start + TICKS_FROM_MS(25);
    uint32_t last_clear = event < GRAPHICS_SP ? r->release[0].lo
                         : event == GRAPHICS_SP ? r->release[1].lo : r->release[2].lo;
    while (!wanted->tick.hi) {
        const uint32_t lo = TICKS_READ() - p->start;

        if (lo >= limit)
            return false;
        const uint32_t mi = *mi_interrupt;
        const uint32_t hi = TICKS_READ() - p->start;
        if (p->graphics_offered) {
            observe_graphics(p);
            struct notice *dp = &r->events[LATER_DP];
            if ((mi & MI_DP) && !dp->tick.hi) {
                notify(p, dp, p->dp_clear, hi, mi, MI_DP);
                graphics_inflight = false;
            } else if (!(mi & MI_DP)) {
                p->dp_clear = lo;
            }
        }

        if (event == PRIOR_DP && (mi & MI_DP)) {
            notify(p, wanted, last_clear, hi, mi, MI_DP);
        } else if (event != PRIOR_DP && event != LATER_DP) {
            if (irq && (mi & MI_SP))
                notify(p, wanted, last_clear, hi, mi, MI_SP);
            else if (!irq && (*sp_status & SP_HALTED_BROKE) == SP_HALTED_BROKE)
                notify(p, wanted, last_clear, TICKS_READ() - p->start, mi, 0);
            else
                last_clear = lo;
        } else {
            last_clear = lo;
        }
    }
    return true;
}

static void audio_release(struct observer *p, unsigned ordinal, bool normal, bool irq)
{
    *sp_status = SP_WSTATUS_CLEAR_BROKE | SP_WSTATUS_CLEAR_INTR | SP_WSTATUS_CLEAR_SSTEP | SP_WSTATUS_CLEAR_SIG0 | SP_WSTATUS_CLEAR_SIG1 |
                 (normal ? SP_WSTATUS_SET_SIG2 : SP_WSTATUS_CLEAR_SIG2) | (irq ? SP_WSTATUS_SET_INTR_BREAK : SP_WSTATUS_CLEAR_INTR_BREAK);
    *sp_pc = RSP_AUDIO_ENTRY;
    dma_barrier();
    struct time_span *release = &p->run->release[ordinal];
    release->lo = TICKS_READ() - p->start;
    *sp_status = SP_WSTATUS_CLEAR_HALT;
    dma_barrier();
    release->hi = TICKS_READ() - p->start;
}

static bool sp_completed(const struct notice *e, unsigned pc, uint32_t status, bool irq)
{
    return (e->device.mi & IRQ_BITS) == (irq ? MI_SP : 0) &&
           (e->after_mi & IRQ_BITS) == 0 &&
           (e->device.sp & SP_COMPLETION_MASK) == status &&
           (e->after_status & SP_COMPLETION_MASK) == status && e->device.pc == pc;
}

static bool dp_completed(const struct notice *e, uint32_t end)
{
    return (e->device.mi & IRQ_BITS) == MI_DP && !(e->after_mi & IRQ_BITS) &&
           e->device.current == end && e->device.end == end && !(e->device.dpc & DPC_BUSY);
}

/* Follow SP and DP completion separately. Reaching BREAK stops the RSP, while
 * work already submitted to the graphics pipeline can remain pending. */
static bool trial(struct break_run *r, const struct dmem_bw_video *gfx, unsigned arm)
{
    const bool drained = arm == DRAINED, irq = arm != IRQ_DISABLED;
    const uint32_t prior = (uintptr_t)prior_command & 0x1fffffffu;
    r->base = gfx->start;
    r->end = gfx->end;
    accu_dmem_bw_dp_reset();
    r->beam = vi[4];

    struct observer p = {.run = r, .start = TICKS_READ()};
    graphics_inflight = true;
    dpc[DPC_STATUS] = DPC_FREEZE; /* Keep the earlier FullSync outstanding at audio release. */
    dpc[DPC_START] = prior;
    dpc[DPC_END] = prior + sizeof prior_command;
    dma_barrier();
    r->prior_at_launch = snapshot(*mi_interrupt);
    audio_release(&p, 0, true, true);
    dpc[DPC_STATUS] = DPC_UNFREEZE;
    dma_barrier();
    if (!wait_notice(&p, PRIOR_DP, true)) {
        r->failed |= SETUP;
        return false;
    }
    graphics_inflight = false;

    if ((r->prior_at_launch.mi & IRQ_BITS) || !(r->prior_at_launch.dpc & DPC_FROZEN) ||
        r->prior_at_launch.end != prior + sizeof prior_command ||
        !dp_completed(&r->events[PRIOR_DP], prior + sizeof prior_command))
        r->failed |= EARLY_EVENTS;

    if (!wait_notice(&p, AUDIO_SP, true)) {
        r->failed |= SETUP;
        return false;
    }
    const uint32_t normal = SP_STATUS_SIG2 | SP_HALTED_BROKE | SP_STATUS_INTERRUPT_ON_BREAK;
    if (!sp_completed(&r->events[AUDIO_SP], RSP_AUDIO_HALT, normal, true) ||
        r->events[PRIOR_DP].ack.hi >= r->events[AUDIO_SP].tick.lo)
        r->failed |= EARLY_EVENTS;

    p.graphics_offered = true;
    graphics_inflight = true;
    r->release[1].lo = TICKS_READ() - p.start;
    p.dp_clear = r->release[1].lo;
    accu_rsp_yield_start(RSP_GFX_ENTRY, false);
    r->release[1].hi = TICKS_READ() - p.start;
    if (!wait_notice(&p, GRAPHICS_SP, true)) {
        r->failed |= SETUP;
        return false;
    }

    if (!sp_completed(&r->events[GRAPHICS_SP], RSP_GFX_HALT, normal, true) ||
        accu_rsp_yield_segments() != RSP_GFX_SEGMENTS)
        r->failed |= EARLY_EVENTS;

    if (drained && !wait_notice(&p, LATER_DP, true)) {
        r->failed |= SETUP;
        return false;
    }
    r->before_break = snapshot(*mi_interrupt);
    audio_release(&p, 2, false, irq);
    if (!wait_notice(&p, AUDIO_BREAK, irq) || !wait_notice(&p, LATER_DP, true)) {
        r->failed |= SETUP;
        return false;
    }

    const struct notice *last = &r->events[AUDIO_BREAK], *dp = &r->events[LATER_DP];
    if (!sp_completed(last, RSP_AUDIO_HALT, SP_HALTED_BROKE | (irq ? SP_STATUS_INTERRUPT_ON_BREAK : 0), irq))
        r->failed |= AUDIO_EVENTS;
    if (!r->accepted.hi || !r->current.hi || (r->before_break.mi & IRQ_BITS) ||
        r->before_break.start != r->base || r->before_break.end != r->end ||
        (drained ? dp->ack.hi >= r->release[2].lo || (r->before_break.dpc & DPC_BUSY)
                 : !(r->before_break.dpc & COMMAND_BUSY) || !(last->device.dpc & COMMAND_BUSY) ||
                   last->tick.hi >= dp->tick.lo))
        r->failed |= GRAPHICS_ORDER;

    if (!dp_completed(dp, gfx->end) || dp->device.start != gfx->start ||
        !accu_dmem_bw_dp_payload() || (*mi_interrupt & IRQ_BITS))
        r->failed |= FINAL_STATE;
    return true;
}

static void restore_graphics_break(void)
{
    if (graphics_inflight) {
        dpc[DPC_STATUS] = 0x20; /* Flush an incomplete test-owned list. */
        dma_barrier();
    }
    vi[9] = saved_h_video;
    accu_overlap_sp_restore();
    accu_rdp_restore();
}

void accu_rsp_graphics_break(struct accu_result *result)
{
    memset(graphics_break_runs, 0, sizeof graphics_break_runs);
    if (!accu_rdp_claim(result) || !accu_overlap_sp_claim(result))
        return;
    saved_h_video = vi[9];
    graphics_inflight = false;
    accu_on_cleanup(restore_graphics_break);

    struct dmem_bw_video gfx;
    vi[9] = 0;
    dma_barrier();
    accu_dmem_bw_video(&gfx, false, true);
    prior_command[0] = 0xe9000000;
    prior_command[1] = 0;
    data_cache_hit_writeback(prior_command, sizeof prior_command);
    if (!accu_rsp_yield_prepare(gfx.start, gfx.end)) {
        accu_exact(result, SETUP, 0);
        return;
    }
    accu_rsp_yield_loops(128);

    uint32_t failed = 0;
    for (unsigned rep = 0; rep < REPEATS; ++rep)
        for (unsigned i = 0; i < ARMS; ++i) {
            const unsigned arm = (i + rep) % ARMS;
            struct break_run *r = &graphics_break_runs[rep][arm];
            const bool complete = trial(r, &gfx, arm);
            failed |= r->failed << (8 * arm);
            if (!complete)
                goto done;
        }
done:
    data_cache_hit_writeback(graphics_break_runs, sizeof graphics_break_runs);

    accu_exact(result, failed, 0);
}

void accu_rsp_graphics_break_emit(unsigned id, struct text_chunk *chunk, rdp_text_line emit)
{
    if (id != RSP_GRAPHICS_BREAK_ID)
        return;
    for (unsigned rep = 0; rep < REPEATS; ++rep)
        for (unsigned arm = 0; arm < ARMS; ++arm) {
            const struct break_run *r = &graphics_break_runs[rep][arm];
            if (!r->base)
                continue;
            emit(chunk, "ACCU64/1 GFXBREAK %u %u %u %x %06x %06x %u %u %u %u %u\n",
                 id, rep, arm, r->failed, r->base, r->end, r->beam,
                 r->accepted.lo, r->accepted.hi, r->current.lo, r->current.hi);
            const struct device_state *s = &r->prior_at_launch;
            emit(chunk, "ACCU64/1 GFXBREAKPRIOR %u %u %u %02x %03x %03x %06x %06x %06x %03x\n",
                 id, rep, arm, s->mi, s->sp, s->pc, s->start, s->end, s->current, s->dpc);
            s = &r->before_break;
            emit(chunk, "ACCU64/1 GFXBREAKBEFORE %u %u %u %02x %03x %03x %06x %06x %06x %03x\n",
                 id, rep, arm, s->mi, s->sp, s->pc, s->start, s->end, s->current, s->dpc);
            for (unsigned e = 0; e < 3; ++e)
                emit(chunk, "ACCU64/1 GFXBREAKSTART %u %u %u %u %u %u\n",
                     id, rep, arm, e, r->release[e].lo, r->release[e].hi);
            for (unsigned e = 0; e < EVENTS; ++e) {
                const struct notice *n = &r->events[e];
                s = &n->device;
                if (n->tick.hi)
                    emit(chunk, "ACCU64/1 GFXBREAKIRQ %u %u %u %u %u %u %02x %03x %03x %06x %06x %06x %03x %u %u %02x %03x\n",
                         id, rep, arm, e, n->tick.lo, n->tick.hi, s->mi, s->sp, s->pc, s->start, s->end, s->current,
                         s->dpc, n->ack.lo, n->ack.hi, n->after_mi, n->after_status);
            }
            const struct time_span sp = r->events[GRAPHICS_SP].tick, dp = r->events[LATER_DP].tick;
            if (sp.hi && dp.hi)
                emit(chunk, "ACCU64/1 GFXBREAKTAIL %u %u %u %d %d\n", id, rep, arm,
                     (int32_t)dp.lo - (int32_t)sp.hi, (int32_t)dp.hi - (int32_t)sp.lo);
        }
}
