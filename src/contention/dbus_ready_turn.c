#include "dbus_ready_turn_layout.h"
#include "fault.h"
#include "probe_capture.h"
#include "probe_devices.h"
#include "rdp/rdp_test.h"
#include "refresh.h"
#include "report.h"
#include "scratch_code.h"
#include "test_policy.h"

#include <rdk.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

enum { CAL, DRY, FAST, CART, BACKING };
enum { OFF, SHAM, IN, OUT, RSP_END, DONOR };
enum { MARK, LOCAL, BUSY, END, WR_LEN, SUCCESSOR, DRAM_CURSOR };
enum { NO_WRITE, EQUAL, CPU_END };
enum {
    ID = 4040, MAGIC = 0x44525431, /* DRT1 */
    MAX_PLANS = 220, PHASES = 2, ORDERS = 2, FIXED_SLOTS = 390,
    OUT_FORWARD = 4, OUT_REVERSE = 5, OUT_TAIL = 48,
    DP_FREEZE = 2, SET_FREEZE = 8, CLEAR_FREEZE = 4,
    OLD_END = 0x1bb400, NEW_END = OLD_END + 8,
    RI_BANK = 0x10000, RI_ON = 0x20000, MI_SP = 1, MI_PI = 0x10,
    BAD_SETUP = 1, BAD_PHASE = 2, BAD_DATA = 4, BAD_DMA = 8,
    BAD_ROUTE = 16, BAD_RESTORE = 32, BAD_TIMING = 64,
};
#define GUARD UINT32_C(0x2bef936a)
#define OLD UINT32_C(0xb34907d1)
#define RAM0 UINT32_C(0x79603c82)
#define RAM1 UINT32_C(0xe5985607)
#define LOCAL0 UINT32_C(0x18be751b)
#define LOCAL1 UINT32_C(0x61f4aba8)
#define NEXT0 UINT32_C(0xa91c7543)
#define NEXT1 UINT32_C(0x52e80bd6)
#define CART_HEADER UINT32_C(0x80371240)

struct plan {
    uint32_t endpoint, latency, rsp, tap, pre, cut, tail, write, delay;
};
struct state {
    uint32_t pi_cart, pi_dram, pi_status, domain[4], mask, vi[3], ri;
};
struct row {
    struct plan plan;
    uint32_t order, flags, outer, pi_cart, pi_status, pi_latency, ri_after;
    uint32_t sp, sp_pc, sp_dram, sp_local, mi, mask, tap, tag;
    uint32_t ram[2], local[2], start, end, current, dp, guards;
    struct dbr_sample sample;
};
struct packet {
    uint32_t magic, version, profile, expected, count, flags, stride, origin;
    uint32_t code, access, write_pc, rsp_entry, offer, tap, rsp_break, ram, primer;
    uint32_t elapsed, mi_version, configured;
    struct accu_cart_identity identity;
    struct state saved, restored;
    struct row rows[MAX_PLANS * PHASES * ORDERS];
};

#define CODE ACCU_SCRATCH(paced_wrap_code)
#define LIVE (*(struct dbr_sample *)ACCU_SCRATCH(paced_wrap_work))
#define RAM ((volatile uint32_t *)UncachedAddr(ACCU_SCRATCH(dcr_source) + 8))
#define PACKET (*(struct packet *)ACCU_SCRATCH(probe_packet))

static volatile uint32_t *const sp = (void *)0xa4040000u;
static volatile uint32_t *const dmem = (void *)0xa4000000u;
static volatile uint32_t *const imem = (void *)0xa4001000u;
static volatile uint32_t *const sp_pc = (void *)0xa4080000u;
static volatile uint32_t *const pi = (void *)0xa4600000u;
static volatile uint32_t *const mi = (void *)0xa4300000u;
static volatile const uint32_t *const vi = (void *)0xa4400000u;
static volatile const uint32_t *const ri = (void *)0xa4700010u;
extern const uint32_t drt_rsp[], drt_offer[], drt_tap[], drt_break[], drt_end[];
extern const uint32_t drt_offers[], drt_taps[], drt_cpu_end[];
extern const uint32_t drt_tap_store[], drt_tap_delay[], drt_full[], drt_next_load[], drt_next_set[];

_Static_assert(sizeof LIVE == DBR_BYTES && sizeof LIVE <= ACCU_paced_wrap_work_BYTES &&
               sizeof(struct row) == 288 && sizeof PACKET <= ACCU_probe_packet_BYTES,
               "DRT1 uses the DBR1 sampler and a bounded scope packet");
_Static_assert(OLD_END % 8 == 0 && ((ACCU_SCRATCH_BASE + ACCU_dcr_source_OFFSET) & 0x7ff) + 0x88 < 2048,
               "Empty END and clean same-row primer");

static struct state state_read(void)
{
    struct state s = {.pi_cart = pi[1], .pi_dram = pi[0], .pi_status = pi[4], .mask = mi[3],
                      .vi = {vi[0], vi[9], vi[10]}, .ri = ri[0] & ~RI_BANK};
    for (unsigned i = 0; i < 4; ++i)
        s.domain[i] = pi[5 + i];
    return s;
}

static void drain_empty(void)
{
    if (dpc[DPC_STATUS] & START_VALID)
        dpc[DPC_END] = dpc[DPC_START];
    dma_barrier();
    dpc[DPC_STATUS] = CLEAR_FREEZE;
    dma_barrier();
}

static void restore(void)
{
    struct packet *const p = &PACKET;
    if (p->configured) {
        sp[4] = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_INTR;
        drain_empty();
        if (!(pi[4] & 3)) {
            pi[5] = p->saved.domain[0];
            pi[0] = p->saved.pi_dram;
            pi[1] = p->saved.pi_cart;
            dma_barrier();
        }
    }
    accu_probe_restore_rdp_sp_video();
    dma_barrier();
    p->restored = state_read();
    if (memcmp(&p->saved, &p->restored, sizeof p->saved) || (mi[2] & (MI_SP | MI_DP | MI_PI)))
        p->flags |= BAD_RESTORE;
}

static void capture(struct accu_result *result)
{
    struct packet *const p = &PACKET;
    p->elapsed = TICKS_READ() - p->elapsed;
    if (result->kind != ACCU_FAULT)
        accu_exact(result, p->flags, 0);
    accu_probe_capture(ID, p, offsetof(struct packet, rows) + p->count * sizeof *p->rows);
}

static unsigned half(const uint32_t t[3])
{
    return t[1] - t[0] - 1;
}

static bool phase_at(const uint32_t t[3], uint32_t origin, unsigned phase)
{
    return half(t) <= 1 && t[2] - t[0] == 4 &&
           2 * ((t[2] - origin) % 3) + half(t) == phase;
}

static bool calibrated_cart(const struct packet *p)
{
    static const uint32_t domain[] = {0x40, 0x12, 0x07, 0x03};
    return p->identity.signature == 0x53437632 && p->identity.firmware_version == 0x00020014 &&
           p->identity.firmware_revision == 2 && !memcmp(p->saved.domain, domain, sizeof domain);
}

static bool stage(const struct packet *p, const struct plan *q)
{
    drain_empty();
    dpc[DPC_START] = OLD_END;
    dpc[DPC_END] = OLD_END;
    dma_barrier();
    if (dpc[DPC_CURRENT] != OLD_END || (dpc[DPC_STATUS] & DPC_BUSY))
        return false;
    dpc[DPC_STATUS] = SET_FREEZE;
    dpc[DPC_START] = NEW_END;
    dma_barrier();
    if (dpc[DPC_START] != NEW_END || dpc[DPC_END] != OLD_END ||
        (dpc[DPC_STATUS] & (1 | DP_FREEZE | DMA_BUSY | START_VALID)) != (DP_FREEZE | START_VALID))
        return false;

    const bool successor = q->tap == SUCCESSOR;
    RAM[-1] = RAM[successor ? 4 : 2] = GUARD;
    RAM[0] = RAM0;
    RAM[1] = RAM1;
    dmem[DBR_CPU_TAG / 4 - 1] = dmem[DBR_CPU_TAG / 4 + 1] = GUARD;
    dmem[DBR_CPU_TAG / 4] = OLD;
    dmem[DBR_DMA_LOCAL / 4 - 1] = dmem[DBR_DMA_LOCAL / 4 + (successor ? 4 : 2)] = GUARD;
    dmem[DBR_DMA_LOCAL / 4] = LOCAL0;
    dmem[DBR_DMA_LOCAL / 4 + 1] = LOCAL1;
    if (successor) {
        RAM[2] = RAM0;
        RAM[3] = RAM1;
        dmem[DBR_DMA_LOCAL / 4 + 2] = NEXT0;
        dmem[DBR_DMA_LOCAL / 4 + 3] = NEXT1;
        dmem[DRT_NEXT_LOCAL / 4] = DBR_DMA_LOCAL + 8;
        dmem[DRT_NEXT_DRAM / 4] = p->ram + 8;
        /* Load the successor operands in the quiet pre-offer runway.
           These two writes are the first two slots after the offer's
           jump. Descriptor length is still written at the tap PC. */
        for (unsigned i = 0; i < 2; ++i) {
            imem[p->offer / 4 - 8 + i] = drt_next_load[i];
            imem[p->tap / 4 - q->cut + i] = drt_next_set[i];
        }
    }
    dmem[DBR_RESULT / 4] = GUARD;
    dmem[DRT_PRE_TARGET / 4] = p->offer - 4 * q->pre;
    dmem[DRT_POST_TARGET / 4] = p->tap - 4 * q->cut;
    dmem[DRT_TAIL_TARGET / 4] = p->rsp_break - 4 * q->tail;
    dmem[DRT_ARG / 4] = q->rsp == RSP_END ? NEW_END : 7;
    imem[p->offer / 4] = drt_offers[q->rsp == OFF ? 0 : q->rsp - 1];
    imem[p->tap / 4] = drt_taps[q->tap];
    /* The successor issues at the same tap PC, then reads FULL in the
       next slot. Its result store moves to the jump's delay slot. */
    imem[p->tap / 4 + (drt_tap_store - drt_tap)] = successor ? *drt_full : *drt_tap_store;
    imem[p->tap / 4 + (drt_tap_delay - drt_tap)] = successor ? *drt_tap_store : *drt_tap_delay;
    *sp_pc = DBR_RSP_ENTRY;
    sp[0] = DBR_DMA_LOCAL;
    sp[1] = p->ram;
    sp[4] = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_BROKE | SP_WSTATUS_CLEAR_INTR |
            SP_WSTATUS_CLEAR_SSTEP | SP_WSTATUS_SET_INTR_BREAK;
    pi[5] = p->saved.domain[0] + q->latency;
    pi[1] = 0x10000020;
    dma_barrier();
    return true;
}

static unsigned check(struct row *r, const struct packet *p)
{
    const struct plan *const q = &r->plan;
    const struct dbr_sample *const s = &r->sample;
    const bool running = q->rsp != OFF;
    const bool dma = q->rsp == IN || q->rsp == OUT;
    const bool end = q->rsp == RSP_END || q->write == CPU_END;
    const bool successor = q->tap == SUCCESSOR;
    const unsigned bytes = successor ? 16 : 8;
    const unsigned expected_pc = q->rsp == OFF ? p->rsp_entry : 4 + (q->rsp == DONOR ? p->offer : p->rsp_break);
    unsigned flags = 0;
    if (!s->done || (s->bank & (RI_BANK | RI_ON)) != (RI_BANK | RI_ON) ||
        ((s->bank ^ r->ri_after) & ~RI_BANK) || s->edge[1] - s->edge[0] > 96 ||
        s->prime[2] != GUARD || s->prime[0] - s->edge[1] < DBR_BANK_SETTLE ||
        s->launch[0] - s->prime[1] > 64 || s->launch[1] - s->launch[0] > 48 ||
        !phase_at(s->release_taps, p->origin, s->phase) ||
        (running && (s->irq[1] - s->launch[0] > DBR_TIMEOUT || s->irq[1] - s->irq[0] > DBR_TIMEOUT)))
        flags |= BAD_PHASE;
    if (q->endpoint != CAL) {
        if (!phase_at(s->gate, p->origin, s->phase) || !phase_at(s->open, p->origin, (s->phase + 3) % 6) ||
            half(s->close) > 1 || s->close[2] - s->close[0] != 4 ||
            s->gate[2] - s->launch[0] < s->delay || s->gate[2] - s->launch[0] > s->delay + 72 ||
            s->close[0] - s->open[2] > 640)
            flags |= BAD_PHASE;
        /* The DPC origin phases the realized CPU opening. The bounded
           age also ties the read to the sampled SP release, including
           the different Count half and poll exit in the two phases. */
        const uint32_t open_after_delay = s->open[2] - s->launch[0] - q->delay;
        if (q->tail == OUT_TAIL && (open_after_delay < 49 || open_after_delay > 52))
            flags |= BAD_PHASE;
        r->outer = 2 * (s->close[0] - s->open[2]) + half(s->close) - half(s->open);
        const uint32_t expected = q->endpoint == FAST ? p->mi_version : q->endpoint == CART ? CART_HEADER : 0;
        if (q->endpoint == BACKING ? s->value != RAM0 && (q->rsp != OUT || s->value != LOCAL0) :
                                    s->value != expected)
            flags |= BAD_DATA;
        if ((q->endpoint == DRY && r->outer != 3) || (q->endpoint == FAST && r->outer != 15))
            flags |= BAD_TIMING;
        if (q->endpoint == CART && !successor && calibrated_cart(p)) {
            /* Move the reply by three Count with LAT +4 and move the
               offer by the same three Count with four RSP NOPs.
               The extra CPU clock follows that matched pair. */
            const bool turn = dma && ((q->latency == 0 && q->pre == 320) ||
                                      (q->latency == 4 && q->pre == 324));
            if (r->outer != 218 + 3 * q->latency / 2 + turn)
                flags |= BAD_TIMING;
        }
        if (q->endpoint == BACKING && q->rsp == OUT && (q->delay == 196 || q->delay == 220)) {
            const bool published = q->pre == 300 || (q->pre == 324 && q->delay == 220);
            if (s->value != (published ? LOCAL0 : RAM0))
                flags |= BAD_DATA;
        }
    }
    if (r->pi_cart != (q->endpoint == CART ? 0x10000004u : 0x10000020u) || (r->pi_status & 7) ||
        r->pi_latency != p->saved.domain[0] + q->latency || r->tag != OLD || r->guards)
        flags |= BAD_DATA;
    if ((r->sp & 15) != (running ? 3u : 1u) || r->sp_pc != expected_pc ||
        (r->mi & (MI_SP | MI_DP | MI_PI)) != (running ? MI_SP : 0) || r->mask != MI_SP ||
        (dma && (r->sp_local != DBR_DMA_LOCAL + bytes || r->sp_dram != p->ram + bytes)) ||
        r->local[0] != (successor ? NEXT0 : q->rsp == IN ? RAM0 : LOCAL0) ||
        r->local[1] != (successor ? NEXT1 : q->rsp == IN ? RAM1 : LOCAL1) ||
        r->ram[0] != (q->rsp == OUT ? LOCAL0 : RAM0) || r->ram[1] != (q->rsp == OUT ? LOCAL1 : RAM1))
        flags |= BAD_DMA;
    if (r->start != NEW_END || r->end != (end ? NEW_END : OLD_END) || r->current != r->end ||
        (r->dp & (1 | DP_FREEZE | DMA_BUSY | START_VALID)) != (DP_FREEZE | (end ? 0 : START_VALID)))
        flags |= BAD_ROUTE;
    if (!running || q->rsp == DONOR) {
        if (r->tap != GUARD)
            flags |= BAD_DATA;
    } else if (q->tap == SUCCESSOR) {
        if (r->tap > 1 || ((q->cut == 4 || q->cut == 24) && !r->tap))
            flags |= BAD_DATA;
    } else if (q->tap == WR_LEN) {
        if (q->rsp == OUT && (q->cut == 4 || q->cut == 24) && r->tap != 0xff8)
            flags |= BAD_DATA;
    } else if (q->tap == DRAM_CURSOR) {
        if (r->tap != p->ram + 8 && (r->tap != p->ram || q->cut == 4 || q->cut == 24))
            flags |= BAD_DATA;
    } else if (q->tap == BUSY && q->rsp == OUT &&
               (q->endpoint == BACKING || (q->tail == OUT_TAIL && q->cut != 4 && q->cut != 24))) {
        if (r->tap > 1)
            flags |= BAD_DATA;
    } else {
        /* The early and late observers are separate visits. Grade
           visible state at their calibrated cuts, without equating
           BUSY retirement with backing-word publication. */
        const bool early_busy = (q->rsp == IN && q->cut == 0) || (q->rsp == OUT && q->cut <= 4);
        const uint32_t expected = q->tap == MARK ? 0 : q->tap == BUSY ? early_busy :
                                  q->tap == LOCAL ? (q->cut == 24 ? RAM0 : LOCAL0) :
                                  (end ? NEW_END : OLD_END);
        if (r->tap != expected)
            flags |= BAD_DATA;
    }
    return flags;
}

static bool visit(struct row *r, const struct packet *p, unsigned phase)
{
    const struct plan *const q = &r->plan;
    if (!stage(p, q)) {
        r->flags = BAD_SETUP;
        return false;
    }
    const uint32_t nop = 0;
    const uintptr_t target = q->endpoint == CART ? 0xb0000000u :
                             q->endpoint == FAST ? 0xa4300004u : (uintptr_t)RAM;
    accu_install_code(CODE + (dbr_target_base - dbr_code) * 4, q->write == CPU_END ? drt_cpu_end : dbr_target_base, 4);
    accu_install_code(CODE + (dbr_near - dbr_code) * 4,
                      q->write == CPU_END ? drt_cpu_end + 1 : q->write == EQUAL ? dbr_write : &nop, 4);
    accu_install_code(CODE + (dbr_access - dbr_code) * 4,
                      q->endpoint == CAL || q->endpoint == DRY ? dbr_access : dbr_read, 4);
    LIVE = (struct dbr_sample){
        .target = target, .origin = p->origin, .phase = phase,
        .release = q->rsp == OFF ? 0 : SP_WSTATUS_CLEAR_HALT,
        .pointer = p->primer, .tag = q->write == CPU_END ? NEW_END : OLD,
        .delay = q->delay, .cal = q->endpoint == CAL,
    };
    dma_barrier();

    /* DBR1 warms the whole copied image and the trace. The clean row
       prime is followed by phase gates, the release and the selected
       access. While RSP runs, observations are cached Count/Cause
       or the single selected read. Count runs at half PClock
       (VR4300 UM §6.3.3). RSP taps occur on separate visits
       (RSP Programmer's Guide, Chapter 4). */
    ((void (*)(struct dbr_sample *))CODE)(&LIVE);
    r->sample = LIVE;
    const uint32_t start = TICKS_READ();
    while (((sp[4] & 0x0d) != 1 || sp[6]) && TICKS_READ() - start < DBR_TIMEOUT) {}
    r->sp = sp[4];
    r->sp_pc = *sp_pc;
    r->sp_local = sp[0];
    r->sp_dram = sp[1];
    r->pi_cart = pi[1];
    r->pi_status = pi[4];
    r->pi_latency = pi[5];
    r->ri_after = ri[0];
    r->mi = mi[2];
    r->mask = mi[3];
    r->tap = dmem[DBR_RESULT / 4];
    r->tag = dmem[DBR_CPU_TAG / 4];
    r->start = dpc[DPC_START];
    r->end = dpc[DPC_END];
    r->current = dpc[DPC_CURRENT];
    r->dp = dpc[DPC_STATUS];
    r->ram[0] = RAM[0];
    r->ram[1] = RAM[1];
    const bool successor = q->tap == SUCCESSOR;
    const unsigned guard_word = successor ? 4 : 2;
    /* Reuse these two packet words for the second destination on
       successor visits. The DMEM sources still have their own checks. */
    r->local[0] = successor ? RAM[2] : dmem[DBR_DMA_LOCAL / 4];
    r->local[1] = successor ? RAM[3] : dmem[DBR_DMA_LOCAL / 4 + 1];
    r->guards = (RAM[-1] != GUARD) + (RAM[guard_word] != GUARD) +
                (dmem[DBR_CPU_TAG / 4 - 1] != GUARD) + (dmem[DBR_CPU_TAG / 4 + 1] != GUARD) +
                (dmem[DBR_DMA_LOCAL / 4 - 1] != GUARD) + (dmem[DBR_DMA_LOCAL / 4 + guard_word] != GUARD);
    if (successor)
        r->guards += (dmem[DBR_DMA_LOCAL / 4] != LOCAL0) + (dmem[DBR_DMA_LOCAL / 4 + 1] != LOCAL1) +
                     (dmem[DBR_DMA_LOCAL / 4 + 2] != NEXT0) + (dmem[DBR_DMA_LOCAL / 4 + 3] != NEXT1);
    if (successor && (r->sp & 0x0d) == 1) {
        for (unsigned i = 0; i < 2; ++i) {
            imem[p->offer / 4 - 8 + i] = 0;
            imem[p->tap / 4 - q->cut + i] = 0;
        }
    }
    r->flags = check(r, p);
    return (r->sp & 0x0d) == 1 && !(r->pi_status & 3);
}

static struct plan fixed_work(unsigned endpoint, unsigned latency, unsigned rsp, unsigned tap,
                              unsigned pre, unsigned cut, unsigned write)
{
    return (struct plan){endpoint, latency, rsp, tap, pre, cut, FIXED_SLOTS - pre - cut, write, DBR_ISSUE_AGE};
}

static unsigned full_plans(struct plan *plans)
{
    static const unsigned pre_slots[] = {300, 324, 348};
    static const unsigned taps[] = {0, 4, 12, 24};
    static const unsigned backing_delays[] = {196, 204, 212, 220};
    unsigned n = 0;
    for (unsigned latency = 0; latency <= 12; latency += 4)
        plans[n++] = (struct plan){CART, latency, OFF, MARK, 0, 0, 0, NO_WRITE, DBR_ISSUE_AGE};
    plans[n++] = fixed_work(FAST, 0, OFF, MARK, 324, 0, NO_WRITE);
    plans[n++] = fixed_work(CART, 0, SHAM, MARK, 324, 0, NO_WRITE);
    plans[n++] = fixed_work(CART, 0, SHAM, MARK, 324, 0, EQUAL);
    for (unsigned i = 0; i < sizeof pre_slots / sizeof *pre_slots; ++i) {
        const unsigned pre = pre_slots[i];
        plans[n++] = (struct plan){CAL, 0, DONOR, MARK, pre, 0, 0, NO_WRITE, DBR_ISSUE_AGE};
        for (unsigned rsp = IN; rsp <= OUT; ++rsp) {
            const unsigned primary = rsp == IN ? LOCAL : BUSY;
            for (unsigned j = 0; j < sizeof taps / sizeof *taps; ++j)
                plans[n++] = (struct plan){CAL, 0, rsp, primary, pre, taps[j], 0, NO_WRITE, DBR_ISSUE_AGE};
            if (rsp == IN) {
                plans[n++] = (struct plan){CAL, 0, rsp, BUSY, pre, 0, 0, NO_WRITE, DBR_ISSUE_AGE};
                plans[n++] = (struct plan){CAL, 0, rsp, BUSY, pre, 24, 0, NO_WRITE, DBR_ISSUE_AGE};
            }
            plans[n++] = fixed_work(DRY, 0, rsp, MARK, pre, 4, NO_WRITE);
            plans[n++] = fixed_work(DRY, 0, rsp, primary, pre, 4, NO_WRITE);
            for (unsigned latency = 0; latency <= (i == 1 ? 12u : 0); latency += 4) {
                for (unsigned j = 0; j < sizeof taps / sizeof *taps; ++j)
                    plans[n++] = (struct plan){CART, latency, rsp, primary, pre, taps[j], 0, NO_WRITE, DBR_ISSUE_AGE};
                if (rsp == IN) {
                    plans[n++] = (struct plan){CART, latency, rsp, BUSY, pre, 0, 0, NO_WRITE, DBR_ISSUE_AGE};
                    plans[n++] = (struct plan){CART, latency, rsp, BUSY, pre, 24, 0, NO_WRITE, DBR_ISSUE_AGE};
                }
                plans[n++] = fixed_work(CART, latency, rsp, MARK, pre, 4, NO_WRITE);
                plans[n++] = fixed_work(CART, latency, rsp, primary, pre, 4, NO_WRITE);
            }
        }
    }
    for (unsigned rsp = IN; rsp <= OUT; ++rsp) {
        plans[n++] = fixed_work(FAST, 0, rsp, MARK, 324, 4, NO_WRITE);
        plans[n++] = fixed_work(CART, 0, rsp, MARK, 324, 4, EQUAL);
        plans[n++] = fixed_work(CART, 4, rsp, MARK, 324, 4, EQUAL);
    }
    /* Hold the narrowed LAT treatment fixed and step the autonomous
       offer on either side of the initial 324-slot aperture. */
    static const unsigned reciprocal[] = {300, 320, 324, 328, 348};
    for (unsigned i = 0; i < sizeof reciprocal / sizeof *reciprocal; ++i) {
        const unsigned pre = reciprocal[i];
        plans[n++] = fixed_work(CART, 4, SHAM, MARK, pre, 4, NO_WRITE);
        if (pre == 324)
            continue;
        const bool narrow = pre == 320 || pre == 328;
        if (narrow)
            plans[n++] = (struct plan){CAL, 0, DONOR, MARK, pre, 0, 0, NO_WRITE, DBR_ISSUE_AGE};
        for (unsigned rsp = IN; rsp <= OUT; ++rsp) {
            const unsigned primary = rsp == IN ? LOCAL : BUSY;
            plans[n++] = fixed_work(CART, 4, rsp, MARK, pre, 4, NO_WRITE);
            if (narrow)
                plans[n++] = fixed_work(CART, 4, rsp, primary, pre, 4, NO_WRITE);
            for (unsigned cut = 4; cut <= 24; cut += 20) {
                if (narrow)
                    plans[n++] = (struct plan){CAL, 0, rsp, primary, pre, cut, 0, NO_WRITE, DBR_ISSUE_AGE};
                plans[n++] = (struct plan){CART, 4, rsp, primary, pre, cut, 0, NO_WRITE, DBR_ISSUE_AGE};
            }
            if (narrow)
                plans[n++] = fixed_work(CART, 0, rsp, MARK, pre, 4, NO_WRITE);
        }
    }
    for (unsigned j = 0; j < sizeof backing_delays / sizeof *backing_delays; ++j) {
        plans[n++] = (struct plan){BACKING, 0, OFF, MARK, 0, 0, 0, NO_WRITE, backing_delays[j]};
        for (unsigned i = 0; i < sizeof pre_slots / sizeof *pre_slots; ++i) {
            plans[n] = fixed_work(BACKING, 0, OUT, MARK, pre_slots[i], 4, NO_WRITE);
            plans[n++].delay = backing_delays[j];
        }
    }
    static const unsigned route_latencies[] = {0, 4, 12};
    for (unsigned i = 0; i < sizeof route_latencies / sizeof *route_latencies; ++i) {
        const unsigned lat = route_latencies[i];
        plans[n++] = (struct plan){CAL, lat, RSP_END, END, 324, 0, 0, NO_WRITE, DBR_ISSUE_AGE};
        plans[n++] = (struct plan){CART, lat, RSP_END, END, 324, 0, 0, NO_WRITE, DBR_ISSUE_AGE};
        plans[n++] = (struct plan){CART, lat, SHAM, END, 324, 0, 0, NO_WRITE, DBR_ISSUE_AGE};
        plans[n++] = (struct plan){CART, lat, SHAM, END, 324, 0, 0, CPU_END, DBR_ISSUE_AGE};
    }
    return n;
}

static struct plan outbound_plan(unsigned endpoint, unsigned lat, unsigned rsp, unsigned tap,
                                 unsigned cut, unsigned delay)
{
    return (struct plan){endpoint, lat, rsp, tap, 324, cut, OUT_TAIL, NO_WRITE, delay};
}

static unsigned outbound_plans(struct plan *plans)
{
    static const unsigned cuts[] = {4, 5, 6, 7, 8, 9, 10, 11, 12, 24};
    enum { BACKING_STEPS = 9 };
    _Static_assert(1 + 2 * (2 + 8 + 7 * (sizeof cuts / sizeof *cuts) + 2 + 3 * BACKING_STEPS) <= MAX_PLANS,
                   "Outbound schedule fits the packet");
    unsigned n = 0;
    plans[n++] = (struct plan){CAL, 0, DONOR, MARK, 324, 0, 0, NO_WRITE, DBR_ISSUE_AGE};
    for (unsigned lat = 0; lat <= 4; lat += 4) {
        for (unsigned cut = 4; cut <= 24; cut += 20)
            plans[n++] = (struct plan){CART, lat, OUT, BUSY, 324, cut, 0, NO_WRITE, DBR_ISSUE_AGE};
        for (unsigned cut = 0; cut < 4; ++cut) {
            plans[n++] = outbound_plan(CART, lat, OUT, BUSY, cut, DBR_ISSUE_AGE);
            plans[n++] = outbound_plan(CART, lat, OUT, WR_LEN, cut, DBR_ISSUE_AGE);
        }
        for (unsigned i = 0; i < sizeof cuts / sizeof *cuts; ++i) {
            const unsigned cut = cuts[i];
            plans[n++] = outbound_plan(CART, lat, SHAM, MARK, cut, DBR_ISSUE_AGE);
            plans[n++] = outbound_plan(CART, lat, SHAM, BUSY, cut, DBR_ISSUE_AGE);
            if (cut == 4 || cut == 24)
                plans[n++] = outbound_plan(CART, lat, SHAM, WR_LEN, cut, DBR_ISSUE_AGE);
            plans[n++] = outbound_plan(CART, lat, OUT, MARK, cut, DBR_ISSUE_AGE);
            plans[n++] = outbound_plan(CART, lat, OUT, BUSY, cut, DBR_ISSUE_AGE);
            plans[n++] = outbound_plan(CART, lat, OUT, WR_LEN, cut, DBR_ISSUE_AGE);
            plans[n++] = outbound_plan(CART, lat, OUT, SUCCESSOR, cut, DBR_ISSUE_AGE);
            plans[n++] = outbound_plan(CART, lat, OUT, DRAM_CURSOR, cut, DBR_ISSUE_AGE);
        }
        /* Move the uncached load by three Count per cell and the independent
           BUSY tap by four RSP slots. Retain realized stamps for comparison.
           BACKING replaces the cartridge LW in every matched launch. */
        for (unsigned i = 0; i < BACKING_STEPS; ++i) {
            const unsigned delay = 196 + 3 * i;
            const unsigned cut = i ? 4 * i - 2 : 0;
            plans[n++] = outbound_plan(BACKING, lat, SHAM, MARK, cut, delay);
            plans[n++] = outbound_plan(BACKING, lat, OUT, MARK, cut, delay);
            plans[n++] = outbound_plan(BACKING, lat, OUT, BUSY, cut, delay);
        }
    }
    return n;
}

static void ready_turn(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    if (mi[2] & (MI_SP | MI_PI | MI_DP)) {
        accu_skip(result, 1);
        return;
    }
    const struct state original = state_read();
    if (!accu_probe_claim_rdp_sp_video(result))
        return;
    struct packet *const p = &PACKET;
    memset(p, 0, offsetof(struct packet, rows));
    p->elapsed = TICKS_READ();
    p->magic = MAGIC;
    p->version = 1;
    p->profile = accu_test_argument();
    p->stride = sizeof *p->rows;
    p->saved = original;
    p->code = (uintptr_t)CODE;
    p->access = p->code + 4 * (dbr_access - dbr_code);
    p->write_pc = p->code + 4 * (dbr_near - dbr_code);
    p->rsp_entry = DBR_RSP_ENTRY;
    p->offer = DBR_RSP_ENTRY + 4 * (drt_offer - drt_rsp);
    p->tap = DBR_RSP_ENTRY + 4 * (drt_tap - drt_rsp);
    p->rsp_break = DBR_RSP_ENTRY + 4 * (drt_break - drt_rsp);
    p->ram = PhysicalAddr(RAM);
    p->primer = (uintptr_t)RAM + 0x80;
    p->identity = *accu_boot_cart_identity();
    p->mi_version = mi[1];
    accu_on_cleanup(restore);
    accu_after_cleanup(capture);
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    if (!accu_guard_rcp_origin(&p->origin) || accu_refresh_devices_busy() ||
        (p->saved.pi_status & 7) || p->saved.domain[0] > 0xf3 || !accu_probe_quiet_ntsc_video() ||
        vi[0] || vi[9] || vi[10] != 0x03ff0000 || !(p->saved.ri & RI_ON) ||
        (drt_end - drt_rsp) * 4 + DBR_RSP_ENTRY > 0x1000 ||
        (dbr_end - dbr_code) * 4 > ACCU_paced_wrap_code_BYTES) {
        p->flags = BAD_SETUP;
        return;
    }
    p->configured = 1;
    mi[3] = 0x556;
    data_cache_hit_writeback_invalidate(ACCU_SCRATCH(dcr_source), ACCU_dcr_source_BYTES);
    *(volatile uint32_t *)(uintptr_t)p->primer = GUARD;
    for (unsigned i = 0; i < drt_end - drt_rsp; ++i)
        imem[DBR_RSP_ENTRY / 4 + i] = drt_rsp[i];
    accu_install_code(CODE, dbr_code, (dbr_end - dbr_code) * sizeof *dbr_code);

    static const struct plan compact[] = {
        {FAST, 0, OFF, MARK, 0, 0, 0, NO_WRITE, DBR_ISSUE_AGE},
        {CART, 0, OFF, MARK, 0, 0, 0, NO_WRITE, DBR_ISSUE_AGE},
        {CART, 12, OFF, MARK, 0, 0, 0, NO_WRITE, DBR_ISSUE_AGE},
        {CAL, 0, DONOR, MARK, 324, 0, 0, NO_WRITE, DBR_ISSUE_AGE},
        /* Sample each side of LOCAL publication and BUSY retirement
           in separate launches with the same cartridge access. */
        {CART, 0, IN, LOCAL, 324, 12, 0, NO_WRITE, DBR_ISSUE_AGE},
        {CART, 0, IN, LOCAL, 324, 24, 0, NO_WRITE, DBR_ISSUE_AGE},
        {CART, 0, OUT, BUSY, 324, 4, 0, NO_WRITE, DBR_ISSUE_AGE},
        {CART, 0, OUT, BUSY, 324, 24, 0, NO_WRITE, DBR_ISSUE_AGE},
        {CART, 0, OUT, BUSY, 324, 24, 0, EQUAL, DBR_ISSUE_AGE},
        {CART, 0, IN, MARK, 320, 4, 66, NO_WRITE, DBR_ISSUE_AGE},
        {CART, 0, OUT, MARK, 320, 4, 66, NO_WRITE, DBR_ISSUE_AGE},
        {CART, 4, OFF, MARK, 0, 0, 0, NO_WRITE, DBR_ISSUE_AGE},
        {CART, 4, SHAM, MARK, 324, 4, 62, NO_WRITE, DBR_ISSUE_AGE},
        {CART, 4, IN, LOCAL, 324, 12, 0, NO_WRITE, DBR_ISSUE_AGE},
        {CART, 4, IN, LOCAL, 324, 24, 0, NO_WRITE, DBR_ISSUE_AGE},
        {CART, 4, OUT, BUSY, 324, 4, 0, NO_WRITE, DBR_ISSUE_AGE},
        {CART, 4, OUT, BUSY, 324, 24, 0, NO_WRITE, DBR_ISSUE_AGE},
        {CART, 0, RSP_END, END, 324, 0, 0, NO_WRITE, DBR_ISSUE_AGE},
        {CART, 0, SHAM, END, 324, 0, 0, CPU_END, DBR_ISSUE_AGE},
        {CART, 0, SHAM, END, 324, 0, 0, NO_WRITE, DBR_ISSUE_AGE},
    };
    struct plan plan[MAX_PLANS];
    const bool full = p->profile == 1 || p->profile == 2;
    const bool outbound = p->profile == OUT_FORWARD || p->profile == OUT_REVERSE;
    unsigned n;
    if (full) {
        n = full_plans(plan);
    } else if (outbound) {
        n = outbound_plans(plan);
    } else {
        memcpy(plan, compact, sizeof compact);
        n = sizeof compact / sizeof *compact;
        for (unsigned lat = 0; lat <= 4; lat += 4) {
            for (unsigned cut = 4; cut <= 24; cut += 20) {
                plan[n++] = outbound_plan(CART, lat, OUT, WR_LEN, cut, DBR_ISSUE_AGE);
                plan[n++] = outbound_plan(CART, lat, OUT, DRAM_CURSOR, cut, DBR_ISSUE_AGE);
                plan[n++] = outbound_plan(CART, lat, OUT, SUCCESSOR, cut, DBR_ISSUE_AGE);
            }
            plan[n++] = outbound_plan(BACKING, lat, SHAM, MARK, 0, 196);
            plan[n++] = outbound_plan(BACKING, lat, OUT, MARK, 0, 196);
            plan[n++] = outbound_plan(BACKING, lat, SHAM, MARK, 30, 220);
            plan[n++] = outbound_plan(BACKING, lat, OUT, MARK, 30, 220);
        }
    }
    const unsigned cells = n * PHASES;
    p->expected = cells * ORDERS;
    for (unsigned order = 0; order < ORDERS; ++order) {
        const bool reverse = (order != 0) != (p->profile == 2 || p->profile == OUT_REVERSE);
        for (unsigned i = 0; i < cells; ++i) {
            const unsigned cell = reverse ? cells - 1 - i : i;
            struct row *const r = &p->rows[p->count++];
            *r = (struct row){.order = order, .plan = plan[cell % n]};
            const bool settled = visit(r, p, 3 * (cell / n));
            p->flags |= r->flags;
            if (!settled)
                goto done;
        }
    }
done:
    if (vi[0] || !(ri[0] & RI_ON) || p->count != p->expected)
        p->flags |= BAD_SETUP;
}

static const struct accu_parameter_range drt_ranges[] = {
    {ACCU_RECIPROCAL_FORWARD, ACCU_RECIPROCAL_COMPACT, 1, "Forward, reverse, compact"},
    {OUT_FORWARD, OUT_REVERSE, 1, "Outbound release and successor, reciprocal orders"},
};
static const struct accu_parameters drt_parameters = {
    .ranges = drt_ranges, .range_count = sizeof drt_ranges / sizeof *drt_ranges,
};
const struct accu_test_meta accu_meta_4040 = {.parameters = &drt_parameters};

ACCU_TEST_TABLE(accu_dbus_ready_turn_tests) = {
    {ID, "rcp.dbus-ready-reply-turn (CPU clocks)", ready_turn,
     .flags = ACCU_TEST_RCP_PHASE_ENTRY | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_4040},
    {0},
};
