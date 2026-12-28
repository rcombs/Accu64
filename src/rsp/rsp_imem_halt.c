#include "rdp/rdp_test.h"
#include "contention/device_overlap.h"
#include "memory/memory_map.h"

#include <rdk.h>

enum { MI_SP = 1, MI_SI = 2, IRQ = MI_SP | MI_DP | MI_SI };
enum { RUNNING, STOPPED, SI_ACTIVE, PROMOTED, DRAINED, SI_DRAINED, REPLAYED, EDGES };
enum { SETUP = 1, ACTIVE = 2, HALT = 4, DMA = 8, GRAPHICS = 16, SERIAL = 32, FETCH = 64 };
enum { BUSY = SP_STATUS_DMA_BUSY, FULL = SP_STATUS_DMA_FULL, WAIT_AFTER = 16384 };
enum { SP_MEM, SP_DRAM };

struct state {
    uint32_t lo, hi, mi, status, dram_lo, mem, dram_hi, pc, si;
    uint32_t dpc_start, dpc_end, dpc_current, dpc_status;
};
struct halt_run {
    struct state edge[EDGES];
    uint32_t failed, source, end, successor, successor_end, stop_lo, stop_hi;
    uint32_t si_before[2], si_after[2], si_ack[2], si_guard[2], reply[2][4];
    uint32_t resident, copied[5], replayed, halt_ack, seen, adjacent;
};

#define LATE(name) __attribute__((aligned(64), section(".gnu.linkonce.b.accu64_" #name)))
static struct halt_run halt_runs[2][IMEM_HALT_ARMS] LATE(imem_halt_runs);
static uint32_t prime[2] LATE(imem_halt_prime);
static struct state initial[2];
static unsigned connected[2], setup_failed[2];
static uint32_t prior_mi[2], prior_end[2];
static bool own_si, own_dp, own_sp, own_vi;
static uint32_t saved_h_video;
static volatile uint32_t *const sp = (void *)0xa4040000;
static volatile uint32_t *const pc = (void *)0xa4080000;
static volatile uint32_t *const si = (void *)0xa4800000;
static volatile uint32_t *const vi = (void *)0xa4400000;

static uint32_t bus(const void *p)
{
    return (uintptr_t)p & 0x1fffffffu;
}

static void capture_tail(struct state *s, uint32_t start)
{
    s->mem = sp[SP_MEM];
    s->dram_hi = sp[SP_DRAM];
    s->pc = *pc;
    s->si = si[6];
    s->dpc_start = dpc[DPC_START];
    s->dpc_end = dpc[DPC_END];
    s->dpc_current = dpc[DPC_CURRENT];
    s->dpc_status = dpc[DPC_STATUS];
    s->hi = TICKS_READ() - start;
}

static void capture(struct state *s, uint32_t start, uint32_t lo)
{
    s->lo = lo;
    s->mi = *mi_interrupt;
    s->status = *sp_status;
    s->dram_lo = sp[SP_DRAM];
    capture_tail(s, start);
}

static bool with_graphics(const struct state *s, const struct state *ref)
{
    return s->dpc_start == ref->dpc_start && s->dpc_end == ref->dpc_end &&
           s->dpc_current == ref->dpc_current && s->dpc_status == ref->dpc_status && !(s->mi & MI_DP);
}

static void observe_dma(struct halt_run *r, uint32_t start, uint32_t before)
{
    const uint32_t status = *sp_status, flags = status & (BUSY | FULL);
    const uint32_t mi = *mi_interrupt;
    r->seen |= mi & MI_SP;
    if (flags == BUSY && !r->edge[PROMOTED].hi) {
        const uint32_t dram = sp[SP_DRAM];
        if (dram - r->successor <= r->successor_end - r->successor) {
            /* Preserve the poll that witnessed promotion. The successor
             * can drain while the rest of the bracket is being read. */
            struct state *const s = &r->edge[PROMOTED];
            s->lo = before;
            s->mi = mi;
            s->status = status;
            s->dram_lo = dram;
            capture_tail(s, start);
        }
    }
    if (!flags && !r->edge[DRAINED].hi)
        capture(&r->edge[DRAINED], start, before);
}

static bool serial_read(struct halt_run *r, unsigned variant, unsigned phase, uint32_t start)
{
    /* The first outgoing PIF command was prepared before launch. */
    if (phase && !accu_overlap_si_stage())
        return false;
    r->si_before[phase] = TICKS_READ() - start;
    si[1] = 0x1fc007c0;
    dma_barrier();
    r->si_after[phase] = TICKS_READ() - start;
    const uint32_t timeout = r->si_after[phase] + TICKS_FROM_MS(12);
    uint32_t lo = r->si_before[phase];
    do {
        uint32_t now = TICKS_READ() - start;

        if (*mi_interrupt & MI_SI) {
            capture(&r->edge[phase ? SI_DRAINED : SI_ACTIVE], start, lo);
            r->si_guard[phase] = accu_overlap_si_finish(connected[variant], r->reply[phase]);
            r->si_ack[phase] = *mi_interrupt;
            return r->si_guard[phase] == 0;
        }
        observe_dma(r, start, lo);
        lo = now;
    } while (lo < timeout);
    return false;
}

static bool wait_halt(struct state *s, uint32_t start, uint32_t lo)
{
    const uint32_t limit = TICKS_READ() - start + TICKS_FROM_MS(12);
    do {
        uint32_t now = TICKS_READ() - start;
        if (*sp_status & SP_STATUS_HALTED) {
            capture(s, start, lo);
            return true;
        }
        lo = now;
    } while (lo < limit);
    return false;
}

static void restore_devices(void)
{
    if (own_sp)
        accu_wrapping_imem_restore();
    if (own_dp)
        accu_rdp_restore();
    if (own_si)
        accu_overlap_si_restore();
    if (own_vi)
        vi[9] = saved_h_video;
}

/* HALT controls the instruction stream. Observe the queued transfer separately to
 * see whether the DMA engine continues after the halt. */
static bool trial(struct halt_run *r, const struct imem_halt_geometry *g, unsigned variant, unsigned arm)
{
    const bool break_irq = arm == IMEM_HALT_BREAK, normal = arm == IMEM_HALT_NORMAL;
    const uint32_t sp_irq = break_irq || normal ? MI_SP : 0;
    const uint32_t retired = SP_STATUS_HALTED | SP_STATUS_INTERRUPT_ON_BREAK | SP_STATUS_SIG0 * (arm != IMEM_HALT_CPU) |
                             (break_irq ? SP_STATUS_BROKE : 0) | (normal ? SP_STATUS_SIG2 : 0);
    const uint32_t state_bits = 0x3ff & ~(BUSY | FULL);
    r->source = g->source;
    r->end = g->end;
    r->successor = g->successor;
    r->successor_end = g->successor_end;
    r->resident = accu_imem_halt_stage(g, arm);

    if (!accu_overlap_si_stage())
        return false;
    *sp_status = SP_WSTATUS_CLEAR_INTR | SP_WSTATUS_CLEAR_BROKE | SP_WSTATUS_CLEAR_SSTEP |
                 SP_WSTATUS_SET_INTR_BREAK | SP_WSTATUS_CLEAR_SIG0 | SP_WSTATUS_CLEAR_SIG1 | SP_WSTATUS_CLEAR_SIG2;
    dma_barrier();
    const uint32_t start = TICKS_READ();
    *sp_status = SP_WSTATUS_CLEAR_HALT;
    while (TICKS_READ() - start < WAIT_AFTER) {}
    capture(&r->edge[RUNNING], start, WAIT_AFTER);
    r->stop_lo = TICKS_READ() - start;
    *sp_status = arm == IMEM_HALT_CPU ? SP_WSTATUS_SET_HALT : SP_WSTATUS_SET_SIG0;
    dma_barrier();
    r->stop_hi = TICKS_READ() - start;

    if (!wait_halt(&r->edge[STOPPED], start, r->stop_lo))
        return false;

    const struct state *run = &r->edge[RUNNING], *halt = &r->edge[STOPPED];
    if ((run->status & (BUSY | FULL | SP_STATUS_HALTED)) != (BUSY | FULL) ||
        (halt->status & (BUSY | FULL)) != (BUSY | FULL) ||
        run->dram_lo < g->source || run->dram_hi >= g->end ||
        halt->dram_lo < g->source || halt->dram_hi >= g->end)
        r->failed |= ACTIVE;
    if ((run->mi & IRQ) || (halt->mi & IRQ) != sp_irq || (halt->status & state_bits) != retired)
        r->failed |= HALT;
    if (sp_irq) {
        *sp_status = SP_WSTATUS_CLEAR_INTR;
        dma_barrier();
    }
    r->halt_ack = *mi_interrupt;

    if (r->halt_ack & IRQ)
        r->failed |= HALT;

    if (!serial_read(r, variant, 0, start))
        r->failed |= SERIAL;
    uint32_t lo = TICKS_READ() - start;
    while (!r->edge[DRAINED].hi && lo < TICKS_FROM_MS(25)) {
        observe_dma(r, start, lo);
        lo = TICKS_READ() - start;
    }
    const struct state *drained = &r->edge[DRAINED], *promoted = &r->edge[PROMOTED];
    if (!drained->hi)
        return false;

    if (!promoted->hi || (promoted->status & (BUSY | FULL)) != BUSY ||
        drained->dram_hi != g->successor_end || drained->mem != 0x1000 || drained->hi <= halt->hi)
        r->failed |= DMA;
    if (!accu_imem_halt_payload(g, r->copied) || r->resident != 0x340b0000u + IMEM_HALT_OLD ||
        r->copied[2] != 0)
        r->failed |= FETCH;
    if (!serial_read(r, variant, 1, start))
        r->failed |= SERIAL;
    if ((r->edge[SI_ACTIVE].status & (BUSY | FULL)) != (BUSY | FULL) ||
        (r->edge[SI_DRAINED].status & (BUSY | FULL)) || r->edge[SI_DRAINED].dram_hi != g->successor_end ||
        (r->si_ack[0] & IRQ) || (r->si_ack[1] & IRQ))
        r->failed |= SERIAL;

    for (unsigned i = RUNNING; i <= SI_DRAINED; ++i) {
        const struct state *s = &r->edge[i];
        if (!s->hi)
            continue;
        if (!with_graphics(s, &initial[variant]))
            r->failed |= GRAPHICS;
        if (i >= SI_ACTIVE && ((s->status & state_bits) != retired || s->pc != halt->pc || (s->mi & MI_SP)))
            r->failed |= HALT;
    }

    if (r->seen)
        r->failed |= HALT;

    /* Read the copied instruction independently at a known PC after drain. */
    accu_imem_halt_replay(g);
    *sp_status = SP_WSTATUS_CLEAR_BROKE | SP_WSTATUS_CLEAR_INTR_BREAK | SP_WSTATUS_CLEAR_SIG0;
    dma_barrier();
    lo = TICKS_READ() - start;
    *sp_status = SP_WSTATUS_CLEAR_HALT;
    if (!wait_halt(&r->edge[REPLAYED], start, lo))
        return false;
    r->replayed = accu_imem_halt_witness(&r->adjacent);
    if ((arm == IMEM_HALT_RSP || normal ? r->adjacent != 0 && r->adjacent != IMEM_HALT_OLD : r->adjacent != 0) ||
        r->replayed != IMEM_HALT_NEW || (r->edge[REPLAYED].status & (BUSY | FULL | 3)) != 3 ||
        r->edge[REPLAYED].pc != g->stop_pc + 16 || (r->edge[REPLAYED].mi & IRQ))
        r->failed |= FETCH;

    if (!with_graphics(&r->edge[REPLAYED], &initial[variant]))
        r->failed |= GRAPHICS;
    return true;
}

static void halt_case(struct accu_result *result, unsigned variant)
{
    memset(halt_runs[variant], 0, sizeof halt_runs[variant]);
    initial[variant] = (struct state){0};
    setup_failed[variant] = 0;
    own_si = own_dp = own_sp = own_vi = false;
    if (!accu_overlap_si_claim(result, &connected[variant]))
        return;
    own_si = true;
    accu_on_cleanup(restore_devices);

    if (!accu_rdp_claim(result))
        return;
    own_dp = true;
    accu_on_cleanup(restore_devices);
    if (!accu_overlap_sp_claim(result))
        return;
    own_sp = true;
    accu_on_cleanup(restore_devices);
    uint32_t sr;
    __asm__ volatile("mfc0 %0,$12" : "=r"(sr));
    __asm__ volatile("mtc0 %0,$12; nop; nop; nop" :: "r"(sr & ~1u) : "memory");
    saved_h_video = vi[9];
    own_vi = true;
    vi[9] = 0;
    dma_barrier();

    struct imem_halt_geometry g;
    if (!accu_imem_halt_prepare(&g)) {
        accu_skip(result, 8);
        return;
    }
    if (variant) {
        setup_failed[variant] = !accu_copy_0d_block(&prior_mi[variant], &prior_end[variant]);
    } else {
        prime[0] = 0xe9000000;
        prime[1] = 0;

        data_cache_hit_writeback(prime, sizeof prime);
        dpc[DPC_START] = bus(prime);
        dpc[DPC_END] = bus(prime) + 8;
        setup_failed[variant] = !accu_rdp_wait_dp() || dpc[DPC_CURRENT] != bus(prime) + 8;
        prior_mi[variant] = *mi_interrupt;
        prior_end[variant] = bus(prime) + 8;
        *mi_mode = 0x800;
        dma_barrier();
    }
    capture(&initial[variant], TICKS_READ(), 0);
    setup_failed[variant] |= !(prior_mi[variant] & MI_DP) || (initial[variant].mi & IRQ) != 0 ||
                             initial[variant].dpc_status != (variant ? 0x0e0 : 0x080);

    uint32_t failed = 0;
    for (unsigned arm = 0; arm < IMEM_HALT_ARMS; ++arm) {
        struct halt_run *r = &halt_runs[variant][arm];
        bool complete = trial(r, &g, variant, arm);
        if (!complete)
            r->failed |= SETUP;
        failed |= r->failed << (8 * arm);
        if (!complete)
            break;
    }

    if (setup_failed[variant])
        failed |= UINT32_C(0x80000000);
    data_cache_hit_writeback(halt_runs[variant], sizeof halt_runs[variant]);
    accu_exact(result, failed, 0);
}

__attribute__((noipa)) void accu_imem_halt_drained(struct accu_result *r) { halt_case(r, 0); }
void accu_imem_halt_blocked(struct accu_result *r) { halt_case(r, 1); }

void accu_imem_halt_emit(unsigned id, struct text_chunk *chunk, rdp_text_line emit)
{
    if (id != RSP_IMEM_HALT_ID && id != RSP_IMEM_HALT_BLOCKED_ID)
        return;
    const unsigned variant = id == RSP_IMEM_HALT_BLOCKED_ID;
    if (!initial[variant].hi)
        return;
    const struct state *in = &initial[variant];
    emit(chunk, "ACCU64/1 IMEMHALTINIT %u %u %x %06x %06x %06x %03x %02x %02x %06x\n",
         id, connected[variant], setup_failed[variant], in->dpc_start, in->dpc_end,
         in->dpc_current, in->dpc_status, in->mi, prior_mi[variant], prior_end[variant]);

    for (unsigned arm = 0; arm < IMEM_HALT_ARMS; ++arm) {
        const struct halt_run *r = &halt_runs[variant][arm];
        if (!r->source)
            continue;
        emit(chunk, "ACCU64/1 IMEMHALT %u %u %x %06x %06x %06x %06x %u %u %02x %08x %08x %u %04x %08x %08x %04x %08x\n",
             id, arm, r->failed, r->source, r->end, r->successor, r->successor_end,
             r->stop_lo, r->stop_hi, r->halt_ack, r->resident, r->copied[1], r->copied[0],
             r->copied[2], r->copied[3], r->copied[4], r->replayed, r->adjacent);
        for (unsigned i = 0; i < EDGES; ++i) {
            const struct state *s = &r->edge[i];
            if (s->hi)
                emit(chunk, "ACCU64/1 IMEMHALTEDGE %u %u %u %u %u %02x %03x %06x %04x %06x %03x %x %06x %06x %06x %03x\n",
                     id, arm, i, s->lo, s->hi, s->mi, s->status, s->dram_lo, s->mem, s->dram_hi,
                     s->pc, s->si, s->dpc_start, s->dpc_end, s->dpc_current, s->dpc_status);
        }

        for (unsigned i = 0; i < 2; ++i)
            emit(chunk, "ACCU64/1 IMEMHALTSI %u %u %u %u %u %x %02x %08x %08x %08x %08x\n",
                 id, arm, i, r->si_before[i], r->si_after[i], r->si_guard[i], r->si_ack[i],
                 r->reply[i][0], r->reply[i][1], r->reply[i][2], r->reply[i][3]);
    }
}

__attribute__((section(".text.accu64.after_scopes.final.51.imem_write_aperture_select"), noipa))
void accu_imem_halt_select(struct accu_result *r)
{
    if (accu_test_argument() == IMEM_WRITE_APERTURE_SCOPE) {
        initial[0].hi = 0;
        accu_imem_write_aperture_run(r);
    } else {
        accu_imem_halt_drained(r);
    }
}
