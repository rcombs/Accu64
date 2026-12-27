enum {
    DMA_PAIR_PHASE_COUNT = 250000, DMA_PAIR_ADMISSION_ARMS = 2,
    DMA_PAIR_ADMISSION_SHORT_ID = 1576, DMA_PAIR_ADMISSION_SHORT_REPEATS = 2, DMA_PAIR_PRESSURE_ID = 2857,
    DMA_PAIR_TIMEOUT_COUNT = 1440000,
};
enum { ADMIT_FIRST, ADMIT_ISSUE, ADMIT_ACTIVE, ADMIT_DRAIN, ADMIT_BREAK, ADMIT_EVENTS };

struct dma_pair_sample {
    struct overlap_sp_sample sp;
    uint32_t status_after, rd_len, wr_len, mi;
};

struct dma_pair_admission_trial {
    struct onset_edge event[ADMIT_EVENTS];
    struct dma_pair_sample accepted, drained, checkpoint;
    uint32_t release_hi, handshake_lo, handshake_hi, first_mem, first_dram;
    uint32_t final_status, final_pc, final_mi, ack, words[5], failed;
};

struct dma_pair_admission_capture {
    struct dma_pair_geometry geometry;
    struct dma_pair_admission_trial visits[OVERLAP_REPEATS][DMA_PAIR_ADMISSION_ARMS];
};

static struct dma_pair_admission_capture pair_admission, pair_admission_short;
ACCU_SCRATCH_CHECK(overlap_admission_short, sizeof(struct dma_pair_admission_capture), 8);
ACCU_SCRATCH_CHECK(overlap_admission, sizeof(struct dma_pair_admission_capture), 8);

enum { PRESSURE_SP, PRESSURE_RESIDENT, PRESSURE_MI, PRESSURE_ARMS, PRESSURE_VISITS = 1 + 2 * PRESSURE_ARMS };
enum { PRESSURE_FORWARD = 1, PRESSURE_REVERSE, PRESSURE_DEFAULT };
enum { SPACING_FORWARD = 4, SPACING_REVERSE, SPACING_DEFAULT };
enum { CADENCE_FORWARD = 7, CADENCE_REVERSE, CADENCE_DEFAULT, DMA_PAIR_CADENCE_ID = 2860 };
enum {
    PRESSURE_ENABLE = 1u << 17, PRESSURE_BANK = 1u << 16, PRESSURE_EDGE_TIMEOUT = 9375,
    PRESSURE_DRAIN_APERTURE = 16,
};

struct pressure_gap {
    uint32_t enter, leave, slots;
};

struct pressure_phase {
    uint32_t ri_lower, ri_upper, ri_old, ri_new, release, vi_control, vi_current, vi_end, ri_end;
};

struct pressure_visit {
    uint32_t round, arm;
    struct pressure_phase phase;
    struct pressure_gap gaps[2];
    uint32_t last_unaccepted_status, last_busy_status;
    struct dma_pair_admission_trial trial;
};

struct pressure_packet {
    uint32_t magic, version, order, count, errors;
    struct dma_pair_geometry geometry;
    struct pressure_visit rows[PRESSURE_VISITS];
};
_Static_assert(sizeof(struct pressure_packet) <= ACCU_probe_packet_BYTES, "WPP1 packet fits");
enum { PRESSURE_VISIT_OFFSET = 0x100 };
_Static_assert(PRESSURE_VISIT_OFFSET + sizeof(struct pressure_visit) <= ACCU_cache_probe_code_BYTES,
               "WPP1 work fits after the wait code");

/* Both suppressing arms call the same fixed entry. Patch only the access.
 * There is one scheduled slot per 32 Count, with no memory logging. */
extern const uint32_t pair_wait_image[], pair_wait_access[], pair_wait_end[];
__asm__(
    ".pushsection .rodata.pair_wait_image,\"a\",@progbits\n"
    ".set push\n.set noreorder\n"
    ".balign 32\npair_wait_image:\n"
    "mfc0 $8,$9\n"
    "move $2,$0\n"
    "1: mfc0 $9,$9\n"
    "subu $10,$9,$4\n"
    "bgez $10,2f\n"
    " subu $10,$9,$8\n"
    "bltz $10,1b\n"
    " nop\n"
    "pair_wait_access: lw $11,0($5)\n"
    "addiu $8,$8,32\n"
    "b 1b\n"
    " addiu $2,$2,1\n"
    "2: jr $31\n"
    " nop\n"
    ".balign 32\npair_wait_end:\n"
    ".set pop\n.popsection\n");

static void install_pair_wait(unsigned arm)
{
    uint32_t *const code = (void *)ACCU_SCRATCH(cache_probe_code);
    accu_install_code(code, pair_wait_image, (pair_wait_end - pair_wait_image) * sizeof *code);
    if (arm != PRESSURE_MI) {
        const uint32_t nop = 0;
        accu_install_code(code + (pair_wait_access - pair_wait_image), &nop, sizeof nop);
    }
    __asm__ volatile("cache 0x14,0(%0); cache 0x14,32(%0)" :: "r"(code) : "memory");
}

static __attribute__((noinline)) void pair_gap(struct pressure_gap *gap, uint32_t start, unsigned age)
{
    typedef uint32_t (*wait_fn)(uint32_t, const volatile uint32_t *);
    wait_fn wait = (wait_fn)ACCU_SCRATCH(cache_probe_code);
    uint32_t enter = TICKS_READ();
    uint32_t slots = wait(start + age, mi_interrupt);
    uint32_t leave = TICKS_READ();
    *gap = (struct pressure_gap){enter - start, leave - start, slots};
}

#include "wrapping_poll_spacing_layout.h"

#define WRAPPING_OBSERVER __attribute__((noipa, section(".text.accu64.after_scopes.final.303.wrapping_observer")))

extern const uint32_t wpp_spacing_image[], wpp_spacing_end[];
extern const char accu_wrapping_observer_start[], accu_wrapping_observer_end[];

static inline __attribute__((always_inline)) void warm_wrapping_observer(void)
{
    for (uintptr_t line = (uintptr_t)accu_wrapping_observer_start;
        line < (uintptr_t)accu_wrapping_observer_end; line += 32)
        __asm__ volatile("cache 0x14,0(%0)" :: "r"(line) : "memory");
}

static inline __attribute__((always_inline)) void warm_spacing(void)
{
    const uint32_t *const code = (const void *)ACCU_SCRATCH(cache_spacing_code);
    for (size_t i = 0; i < (size_t)(wpp_spacing_end - wpp_spacing_image); i += 8)
        __asm__ volatile("cache 0x14,0(%0)" :: "r"(code + i) : "memory");
}

struct spacing_stamps {
    uint32_t open, open_next, stop;
};

struct spacing_live {
    uint32_t origin, phase;
    struct spacing_stamps stamps[2];
};

enum { SPACING_LIVE_OFFSET = 0x260 };
_Static_assert(offsetof(struct spacing_stamps, open) == WPS_OPEN &&
               offsetof(struct spacing_stamps, open_next) == WPS_OPEN_NEXT &&
               offsetof(struct spacing_stamps, stop) == WPS_STOP &&
               PRESSURE_VISIT_OFFSET + sizeof(struct pressure_visit) <= SPACING_LIVE_OFFSET &&
               SPACING_LIVE_OFFSET + sizeof(struct spacing_live) <= ACCU_cache_probe_code_BYTES,
               "Wrapping spacing sampler layout");

typedef uint32_t spacing_runner(uint32_t, struct spacing_stamps *, uint32_t, unsigned);

static WRAPPING_OBSERVER void pair_spacing_gap(struct pressure_gap *gap, uint32_t start,
                                               unsigned age, struct spacing_live *live,
                                               unsigned leg)
{
    spacing_runner *const wait = (void *)ACCU_SCRATCH(cache_spacing_code);
    const uint32_t enter = TICKS_READ();
    /* The shared gate labels the third stamp of a Count triplet. The
     * first stamp here is eight CPU clocks earlier, and the read is six
     * clocks after that first stamp. Shift the gate label by two. */
    const uint32_t slots = wait(start + age, &live->stamps[leg], live->origin, live->phase + 2);
    const uint32_t leave = TICKS_READ();
    gap->enter = enter - start;
    gap->leave = leave - start;
    gap->slots = slots;
}

/* Anchor after staging the RSP and warming the suppression slot. Refresh
 * stays enabled in every arm. Keep the RI traffic outside the timed pair. */
static WRAPPING_OBSERVER bool pair_phase(struct pressure_phase *phase)
{
    volatile uint32_t *const ri = (void *)0xa4700010;
    const uint32_t began = TICKS_READ();
    phase->vi_control = vi[0];
    phase->vi_current = vi[4];
    uint32_t previous_lo = TICKS_READ();
    uint32_t previous = *ri;
    do {
        uint32_t lo = TICKS_READ();
        uint32_t current = *ri;
        uint32_t hi = TICKS_READ();
        if (!(previous & PRESSURE_BANK) && (current & PRESSURE_BANK)) {
            phase->ri_lower = previous_lo;
            phase->ri_upper = hi;
            phase->ri_old = previous;
            phase->ri_new = current;
            /* Space out the final RI read and the original launch sequence. */
            while (TICKS_READ() - hi < 512) {}
            return !phase->vi_control && (previous & current & PRESSURE_ENABLE);
        }
        previous = current;
        previous_lo = lo;
        while (TICKS_READ() - hi < 16) {}
    } while (TICKS_READ() - began < PRESSURE_EDGE_TIMEOUT);
    return false;
}

/* Write directly into the visit slot. A structure return and the copy
 * into the slot can call libc while the SP transfer is still active. */
static WRAPPING_OBSERVER __attribute__((aligned(32))) void pair_dma_sample(
    struct dma_pair_sample *sample, uint32_t start)
{
    sample->sp.lo = TICKS_READ() - start;
    sample->sp.status = *sp_status;
    sample->sp.pc = *sp_pc;
    sample->sp.dram_before = sp_regs[1];
    sample->sp.mem = sp_regs[0];
    sample->sp.dram_after = sp_regs[1];
    sample->rd_len = sp_regs[2];
    sample->wr_len = sp_regs[3];
    sample->status_after = *sp_status;
    sample->mi = *mi_interrupt;
    sample->sp.hi = TICKS_READ() - start;
}

static inline __attribute__((always_inline)) void pair_observe_gap(struct pressure_visit *pressure,
    struct spacing_live *spacing, uint32_t start, unsigned leg)
{
    const unsigned age = leg ? 242000 : 120000;
    if (spacing)
        pair_spacing_gap(&pressure->gaps[leg], start, age, spacing, leg);
    else
        pair_gap(&pressure->gaps[leg], start, age);
}

static inline __attribute__((always_inline)) void pair_spacing_setup(void)
{
    volatile uint32_t *const dmem = (void *)0xa4000000;
    dmem[RSP_GFX_OBSERVATION / 4] = 0;
    *sp_pc = RSP_GFX_ENTRY;
    dma_barrier();
}

/* Keep the launch on the observer's cache indices. The parked case changes
 * only the command's HALT bit. */
static inline __attribute__((always_inline)) uint32_t pair_spacing_status(bool halted)
{
    return (halted ? SP_WSTATUS_SET_HALT : SP_WSTATUS_CLEAR_HALT) |
           SP_WSTATUS_CLEAR_BROKE | SP_WSTATUS_CLEAR_SSTEP |
           SP_WSTATUS_SET_INTR_BREAK | SP_WSTATUS_CLEAR_INTR | SP_WSTATUS_CLEAR_SIG0 |
           SP_WSTATUS_CLEAR_SIG1 | SP_WSTATUS_CLEAR_SIG2;
}

static inline __attribute__((always_inline)) void pair_spacing_command(bool halted)
{
    *sp_status = pair_spacing_status(halted);
    dma_barrier();
}

static inline __attribute__((always_inline)) bool pair_admission_run_body(
    const struct dma_pair_geometry *g, struct dma_pair_admission_trial *t, bool autonomous,
    struct pressure_visit *pressure, struct spacing_live *spacing, bool compact)
{
    const uint32_t initial_dp = dpc[DPC_CURRENT];
    accu_dma_pair_admission_stage(g, autonomous);
    /* Staging calls resident IMEM writers that may evict the copied gap
     * sampler. Refill after staging and before acquiring the RI anchor. */
    if (compact)
        warm_wrapping_observer();
    if (spacing)
        warm_spacing();
    else if (compact && pressure->arm != PRESSURE_SP) {
        const void *const wait = (void *)ACCU_SCRATCH(cache_probe_code);
        __asm__ volatile("cache 0x14,0(%0); cache 0x14,32(%0)" :: "r"(wait) : "memory");
    }
    if (pressure && !pair_phase(&pressure->phase)) {
        t->failed = 128;
        return false;
    }
    /* The compact arms share a release bracket around the SP STATUS
     * store. Preparing DMEM and the PC does not release the RSP. */
    uint32_t start, end;
    if (compact) {
        pair_spacing_setup();
        __asm__ volatile(
            ".set push\n.set noreorder\n.balign 32\n"
            "mfc0 %[start],$9\n"
            "sw %[command],0(%[status])\n"
            "sync\n"
            "mfc0 %[end],$9\n"
            ".set pop\n"
            : [start] "=&r"(start), [end] "=r"(end)
            : [status] "r"(sp_status), [command] "r"(pair_spacing_status(false))
            : "memory");
    } else {
        start = TICKS_READ();
        if (spacing) {
            pair_spacing_setup();
            pair_spacing_command(false);
        } else {
            accu_rsp_yield_start(RSP_GFX_ENTRY, false);
        }
        end = TICKS_READ();
    }
    t->release_hi = end - start;
    const bool suppress = pressure && pressure->arm != PRESSURE_SP;
    if (suppress)
        pair_observe_gap(pressure, spacing, start, 0);

    uint32_t previous = 0, last_unaccepted = 0, last_busy = 0, last_no_irq = 0;
    uint32_t unaccepted_status = 0, busy_status = 0;
    /* A runtime time conversion reloads RDK's console type on each pass.
     * Its cache line can alias the visit's live edge flags and repeatedly
     * refill from RDRAM during this otherwise resident completion poll. */
    while (TICKS_READ() - start < DMA_PAIR_TIMEOUT_COUNT) {
        uint32_t lo = TICKS_READ() - start;
        uint32_t status = *sp_status;
        uint32_t hi = TICKS_READ() - start;
        const bool first = status & SP_STATUS_SIG1, issued = status & SP_STATUS_SIG2;
        const bool busy = status & SP_STATUS_DMA_BUSY;
        if (first && !t->event[ADMIT_FIRST].hi) {
            t->event[ADMIT_FIRST] = (struct onset_edge){previous, hi, status};
            if (!autonomous) {
                t->first_mem = sp_regs[0];
                t->first_dram = sp_regs[1];
                t->handshake_lo = TICKS_READ() - start;
                *sp_status = SP_WSTATUS_SET_SIG0;
                dma_barrier();
                t->handshake_hi = TICKS_READ() - start;
            }
        }

        if (issued && !t->event[ADMIT_ISSUE].hi) {
            t->event[ADMIT_ISSUE] = (struct onset_edge){previous, hi, status};
            if (suppress && t->event[ADMIT_ACTIVE].hi)
                pair_observe_gap(pressure, spacing, start, 1);
        }
        if (first && busy) {
            last_busy = lo;
            busy_status = status;
            if (!t->event[ADMIT_ACTIVE].hi) {
                t->event[ADMIT_ACTIVE] = (struct onset_edge){last_unaccepted, hi, status};
                if (pressure)
                    pressure->last_unaccepted_status = unaccepted_status;
                pair_dma_sample(&t->accepted, start);
                if (suppress && issued)
                    pair_observe_gap(pressure, spacing, start, 1);
            }
        } else if (t->event[ADMIT_ACTIVE].hi && !t->event[ADMIT_DRAIN].hi) {
            t->event[ADMIT_DRAIN] = (struct onset_edge){last_busy, hi, status};
            if (pressure)
                pressure->last_busy_status = busy_status;
            pair_dma_sample(&t->drained, start);
        } else if (!issued) {
            last_unaccepted = lo;
            unaccepted_status = status;
        }

        if (hi >= DMA_PAIR_PHASE_COUNT && !t->checkpoint.sp.hi)
            pair_dma_sample(&t->checkpoint, start);
        if (first && (status & 0xfu) == 3u) {
            uint32_t irq_lo = TICKS_READ() - start;
            t->final_mi = *mi_interrupt;
            if (t->final_mi & MI_SP) {
                t->event[ADMIT_BREAK] = (struct onset_edge){last_no_irq, TICKS_READ() - start, status};
                break;
            }
            last_no_irq = irq_lo;
        } else {
            /* A fresh IRQ-on-BREAK cannot precede HALT/BROKE. */
            last_no_irq = lo;
        }
        previous = lo;
    }

    if (!t->event[ADMIT_BREAK].hi) {
        t->failed |= 1;
        return false;
    }
    if (!t->checkpoint.sp.hi) {
        while (TICKS_READ() - start < DMA_PAIR_PHASE_COUNT) {}
        pair_dma_sample(&t->checkpoint, start);
    }
    t->final_status = *sp_status;
    t->final_pc = *sp_pc;
    *sp_status = SP_WSTATUS_CLEAR_INTR;
    dma_barrier();
    t->ack = *mi_interrupt;

    if (!autonomous && (t->first_mem || t->first_dram != g->dmem_end))
        t->failed |= 2;
    if (!t->event[ADMIT_FIRST].hi || !t->event[ADMIT_ISSUE].hi ||
        !t->event[ADMIT_ACTIVE].hi || !t->event[ADMIT_DRAIN].hi ||
        t->event[ADMIT_ACTIVE].hi >= t->event[ADMIT_DRAIN].lo)
        t->failed |= 4;
    if (t->event[ADMIT_ACTIVE].hi &&
        ((t->accepted.sp.mem & 0x1000u) == 0 ||
         (t->accepted.rd_len & 0xff800000u) != 0xff800000u ||
         !(t->accepted.status_after & SP_STATUS_DMA_BUSY)))
        t->failed |= 8;

    if (t->event[ADMIT_DRAIN].hi &&
        (t->drained.sp.mem != 0x13f0 || t->drained.sp.dram_before != g->imem_end ||
         t->drained.sp.dram_after != g->imem_end || t->drained.rd_len != 0xff800ff8u ||
         t->drained.wr_len != 0xff800ff8u))
        t->failed |= 16;
    if (!accu_dma_pair_payload(t->words) || t->final_pc != g->pc ||
        (t->final_status & 0x3cfu) != 0x343u ||
        sp_regs[0] != 0x13f0 || sp_regs[1] != g->imem_end ||
        sp_regs[2] != 0xff800ff8u || sp_regs[3] != 0xff800ff8u)
        t->failed |= 32;

    if ((t->final_mi & MI_DP) || (t->ack & (MI_DP | MI_SP)) ||
        dpc[DPC_CURRENT] != initial_dp || (dpc[DPC_STATUS] & DPC_BUSY))
        t->failed |= 64;
    if (pressure) {
        pressure->phase.release = start;
        pressure->phase.vi_end = vi[4];
        pressure->phase.ri_end = *(volatile uint32_t *)0xa4700010;
    }
    return true;
}

static __attribute__((noipa)) bool pair_admission_run(const struct dma_pair_geometry *g,
    struct dma_pair_admission_trial *t, bool autonomous, struct pressure_visit *pressure)
{
    return pair_admission_run_body(g, t, autonomous, pressure, NULL, false);
}

static WRAPPING_OBSERVER bool pair_spacing_run(const struct dma_pair_geometry *g,
    struct dma_pair_admission_trial *t, struct pressure_visit *pressure, struct spacing_live *spacing,
    bool compact)
{
    return pair_admission_run_body(g, t, true, pressure, spacing, compact);
}

/* Compare the wrapping read against the sequential case. The admission question
 * is whether the second request can enter while the first still owns the engine.
 * Final payload alone cannot distinguish queuing from serial issue. */
static void score_pair_admission(struct accu_result *result,
                                 const struct dma_pair_admission_capture *capture, unsigned repeats)
{
    if (result->kind != ACCU_EQUAL || get_tv_type() != TV_NTSC)
        return;
    for (unsigned n = 0; n < repeats; ++n) {
        const struct dma_pair_admission_trial *const cpu = &capture->visits[n][0];
        const struct dma_pair_admission_trial *const rsp = &capture->visits[n][1];
        const struct onset_edge *const host = cpu->event, *const autonomous = rsp->event;

        const int32_t accepted = autonomous[ADMIT_ACTIVE].lo - rsp->release_hi;
        const int32_t drained = autonomous[ADMIT_DRAIN].lo - rsp->release_hi;
        (void)accu_timing_overlaps(accepted, autonomous[ADMIT_ACTIVE].hi, 122660, 123060);
        (void)accu_timing_overlaps(drained, autonomous[ADMIT_DRAIN].hi, 245460, 245780);
        (void)accu_timing_overlaps(autonomous[ADMIT_DRAIN].lo - autonomous[ADMIT_ACTIVE].hi,
                                   autonomous[ADMIT_DRAIN].hi - autonomous[ADMIT_ACTIVE].lo, 122540, 122980);
        (void)accu_timing_overlaps(drained - (int32_t)host[ADMIT_DRAIN].hi,
                                  (int32_t)autonomous[ADMIT_DRAIN].hi -
                                      (int32_t)(host[ADMIT_DRAIN].lo - cpu->release_hi), -600, 85);
    }
}

static __attribute__((cold, noinline)) void dma_pair_pressure(
    struct accu_result *result, struct dma_pair_admission_capture *capture, unsigned order)
{
    struct pressure_packet *p = (void *)ACCU_SCRATCH(probe_packet);
    struct pressure_visit *v = (void *)(ACCU_SCRATCH(cache_probe_code) + PRESSURE_VISIT_OFFSET);
    struct dma_pair_admission_trial *t = &capture->visits[0][1];
    const bool compact = order == PRESSURE_DEFAULT;
    const unsigned groups = compact ? 1 : 2;
    const bool reverse_first = order == PRESSURE_REVERSE;
    memset(p, 0, sizeof *p);
    p->magic = 0x57505031; /* WPP1 */
    p->version = 1;
    p->order = order;
    p->geometry = capture->geometry;
    if ((si_regs[6] & 3u) || (*(volatile uint32_t *)0xa4600010 & 3u)) {
        p->errors = 16u;
        goto capture_pressure;
    }
    /* The same predetermined full visit warms release, the wait entry,
     * and both SP_STATUS edge windows.
     * Keep its raw edges and check its guards along with the measured
     * groups. Its cold release does not enter a contrast. */
    for (unsigned group = 0; group <= groups; ++group) {
        const unsigned count = group ? PRESSURE_ARMS : 1;
        uint32_t phase_lo = 0, phase_hi = UINT32_MAX;
        for (unsigned i = 0; i < count; ++i) {
            unsigned arm = PRESSURE_RESIDENT;
            if (group)
                arm = (reverse_first ^ (group - 1)) ? PRESSURE_ARMS - 1 - i : i;
            memset(v, 0, sizeof *v);
            memset(t, 0, sizeof *t);
            v->round = group;
            v->arm = arm;
            install_pair_wait(arm);
            bool complete = pair_admission_run(&capture->geometry, t, true, v);
            v->trial = *t;
            p->rows[p->count++] = *v;
            if (t->failed)
                p->errors |= 1u;
            if (!complete)
                goto capture_pressure;

            const struct pressure_phase *phase = &v->phase;
            const uint32_t lo = phase->release - phase->ri_upper;
            const uint32_t hi = phase->release + t->release_hi - phase->ri_lower;
            if (lo > phase_lo)
                phase_lo = lo;
            if (hi < phase_hi)
                phase_hi = hi;
            if (phase->vi_current != phase->vi_end || !(phase->ri_end & PRESSURE_ENABLE))
                p->errors |= 2u;
            const uint32_t active_flags = SP_STATUS_SIG1 | SP_STATUS_DMA_BUSY;
            if (!t->event[ADMIT_ACTIVE].lo ||
                (v->last_unaccepted_status & active_flags) == active_flags ||
                !(v->last_busy_status & SP_STATUS_DMA_BUSY) ||
                (arm != PRESSURE_SP &&
                 (!v->gaps[0].slots || !v->gaps[1].slots ||
                  t->event[ADMIT_ACTIVE].lo <= v->gaps[0].leave ||
                  t->event[ADMIT_DRAIN].lo <= v->gaps[1].leave)))
                p->errors |= 4u;
        }
        if (phase_lo > phase_hi)
            p->errors |= 8u;
    }
capture_pressure:
    accu_exact(result, p->errors, 0);
    if (result->kind == ACCU_EQUAL) {
        for (unsigned group = 1; group <= groups; ++group) {
            const struct pressure_visit *rows = &p->rows[1 + (group - 1) * PRESSURE_ARMS];
            const bool reverse = reverse_first ^ (group - 1);
            const struct dma_pair_admission_trial *ordinary = &rows[reverse ? PRESSURE_ARMS - 1 : 0].trial;
            for (unsigned i = 0; i < PRESSURE_ARMS; ++i) {
                if (rows[i].arm == PRESSURE_SP)
                    continue;
                /* Grade the latest possible drain contrast with aperture
                 * margin. The separate admission and second-leg duration
                 * contrast includes zero on the original console. */
                int32_t latest = (int32_t)rows[i].trial.event[ADMIT_DRAIN].hi -
                    ((int32_t)ordinary->event[ADMIT_DRAIN].lo - (int32_t)ordinary->release_hi);
                (void)accu_timing_at_most(latest, PRESSURE_DRAIN_APERTURE);
            }
        }
    }
    accu_probe_capture(compact ? DMA_PAIR_PRESSURE_ID : DMA_PAIR_ADMISSION_SHORT_ID, p,
                       offsetof(struct pressure_packet, rows) + p->count * sizeof(*p->rows));
}

#include "wrapping_poll_spacing.inc"
#include "wrapping_poll_cadence.inc"

__attribute__((cold)) static void dma_pair_admission(struct accu_result *result,
                                                       struct dma_pair_admission_capture *report,
                                                       struct dma_pair_admission_capture *capture, unsigned repeats,
                                                       unsigned pressure_order)
{
    if (report)
        memset(report, 0, sizeof *report);
    memset(capture, 0, sizeof *capture);
    owned_si = owned_dp = owned_sp = owned_vi = owned_ai = dp_inflight = false;
    if ((dpc[DPC_STATUS] & DPC_BUSY) || (*mi_interrupt & MI_DP) || *ai || (ai[2] & AI_FIFO)) {
        accu_skip(result, 2);
        return;
    }

    if (!accu_overlap_sp_claim(result))
        return;
    owned_sp = true;
    accu_on_cleanup(restore_dma_pair_overlap);
    if (!accu_dma_pair_admission_prepare(&capture->geometry)) {
        accu_exact(result, 1, 0);
        return;
    }
    uint32_t sr;
    __asm__ volatile("mfc0 %0,$12" : "=r"(sr));
    __asm__ volatile("mtc0 %0,$12; nop; nop; nop" :: "r"(sr & ~1u) : "memory");
    configure_vi();
    vi[10] = 0;
    dma_barrier();

    if (!wait_line(PHASE) || !wait_line(2)) {
        accu_exact(result, 1, 0);
        return;
    }
    vi[0] = 0;
    dma_barrier();

    if (pressure_order >= CADENCE_FORWARD) {
        dma_pair_cadence(result, capture, pressure_order);
        return;
    }
    if (pressure_order >= SPACING_FORWARD) {
        dma_pair_spacing(result, capture, pressure_order);
        return;
    }
    if (pressure_order) {
        dma_pair_pressure(result, capture, pressure_order);
        return;
    }

    uint32_t failed = 0;
    for (unsigned n = 0; n < repeats; ++n) {
        for (unsigned i = 0; i < DMA_PAIR_ADMISSION_ARMS; ++i) {
            unsigned arm = i ^ (n & 1);
            struct dma_pair_admission_trial *t = &capture->visits[n][arm];
            const bool complete = pair_admission_run(&capture->geometry, t, arm != 0, NULL);
            failed |= t->failed << (arm * 8);
            if (!complete)
                goto done;
        }
    }
done:
    accu_exact(result, failed, 0);
    score_pair_admission(result, capture, repeats);
    *report = *capture;

}

static void dma_pair_admission_case(struct accu_result *result)
{
    dma_pair_admission(result, &pair_admission,
                       (void *)ACCU_SCRATCH(overlap_admission), OVERLAP_REPEATS, 0);
}

static void dma_pair_admission_short(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    /* Preserve the qualified D-cache indices while polling both DMA legs. */
    unsigned order = accu_test_argument();
    if (order >= 5)
        order += CADENCE_FORWARD - 5;
    else if (order >= 3)
        order += SPACING_FORWARD - 3;
    dma_pair_admission(result, &pair_admission_short,
                       (void *)ACCU_SCRATCH(overlap_admission_short), DMA_PAIR_ADMISSION_SHORT_REPEATS,
                       order);
}

static void dma_pair_pressure_default(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    dma_pair_admission(result, NULL, (void *)ACCU_SCRATCH(overlap_admission_short), 0, SPACING_DEFAULT);
}

static void dma_pair_cadence_default(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    dma_pair_admission(result, NULL, (void *)ACCU_SCRATCH(overlap_admission_short), 0, CADENCE_DEFAULT);
}

static const struct accu_parameter_range ranges_1576[] = {
    {PRESSURE_FORWARD, PRESSURE_REVERSE, 1, "Autonomous poll pressure, reciprocal order"},
    {3, 4, 1, "Fixed SP_STATUS poll spacing, reciprocal order"},
    {5, 6, 1, "SP_STATUS cadence with DMA and parked SP controls"},
};
static const struct accu_parameters parameters_1576 = {
    .ranges = ranges_1576, .range_count = sizeof ranges_1576 / sizeof *ranges_1576,
};
static const struct accu_link_placement wrapping_placement[] = {
    {.rank = 610, .alignment = 0x4000, .start_symbol = "accu_wrapping_observer_start"},
    {.rank = 612, .end_symbol = "accu_wrapping_observer_end"},
};
const struct accu_test_meta accu_meta_1576 = {
    .parameters = &parameters_1576,
    .placements = wrapping_placement,
    .placement_count = sizeof wrapping_placement / sizeof *wrapping_placement,
};

void accu_pair_admission_report(unsigned id, const struct accu_result *result,
                                struct text_chunk *chunk, overlap_text_line emit)
{
    if (result->kind == ACCU_SKIPPED || result->kind == ACCU_PENDING)
        return;
    const struct dma_pair_admission_capture *const capture =
        id == DMA_PAIR_ADMISSION_SHORT_ID ? &pair_admission_short : &pair_admission;
    for (unsigned n = 0; n < OVERLAP_REPEATS; ++n) {
        for (unsigned arm = 0; arm < DMA_PAIR_ADMISSION_ARMS; ++arm) {
            const struct dma_pair_admission_trial *t = &capture->visits[n][arm];
            if (!t->release_hi && !t->failed)
                continue;
            emit(chunk, "ACCU64/1 DMACHAIN %u %u %u %02x %06x %06x %06x %u %u %u %04x %06x %03x %03x %02x %02x\n",
                 id, n, arm, t->failed, capture->geometry.source,
                 capture->geometry.dmem_end, capture->geometry.imem_end, t->release_hi,
                 t->handshake_lo, t->handshake_hi, t->first_mem, t->first_dram,
                 t->final_status, t->final_pc, t->final_mi, t->ack);
            emit(chunk, "ACCU64/1 DMACHAINWORDS %u %u %u %08x %08x %08x %08x %08x\n",
                 id, n, arm, t->words[0], t->words[1], t->words[2], t->words[3], t->words[4]);
            for (unsigned i = 0; i < ADMIT_EVENTS; ++i) {
                const struct onset_edge *e = &t->event[i];
                if (e->hi)
                    emit(chunk, "ACCU64/1 DMACHAINEDGE %u %u %u %u %u %u %03x\n",
                         id, n, arm, i, e->lo, e->hi, e->status);
            }
            const struct dma_pair_sample *const samples[] = {&t->accepted, &t->drained, &t->checkpoint};
            for (unsigned i = 0; i < sizeof samples / sizeof *samples; ++i) {
                const struct dma_pair_sample *s = samples[i];
                if (!s->sp.hi)
                    continue;
                emit_sp(id, n, arm, i, &s->sp, chunk, emit);
                emit(chunk, "ACCU64/1 DMACHAINSTATE %u %u %u %u %03x %08x %08x %02x\n",
                     id, n, arm, i, s->status_after, s->rd_len, s->wr_len, s->mi);
            }
        }
    }
}
