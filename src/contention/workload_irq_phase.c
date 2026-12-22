#include "probe_devices.h"
#include "probe_capture.h"
#include "rdram_fixtures.h"

#include "../../tests/workload_irq_phase/layout.h"

#include <rdk.h>
#include <stddef.h>
#include <stdint.h>

enum {
    MAGIC = 0x57514931, VISITS = 2, PHASES = 3, RELEASES = 2, PREPARATIONS = 2, MODES = 3,
    SOURCES = 2, SERVICES = 2, LINES = 256, SLICES = 64, VI_REGS = 14, VI_CONTROL = 0x13016,
    ANCHOR_LINE = 112, INTERRUPT_LINE = 118, MI_SP = 1, MI_VI = 8, MI_EVENTS = MI_SP | MI_VI,
    BAD_SETUP = 1, BAD_BEAM = 2, BAD_IRQ = 4, BAD_WORK = 8, BAD_TIMEOUT = 16,
    CACHE_LINE = 16, LINE_STRIDE = 37,
};
enum { LIVE, LIVE_PEER, DEFERRED };
enum { EDGE_POLLED = 1, EDGE_IN_SERVICE = 2 };
enum { SP_EDGE, VI_EDGE };
#define GUARD UINT32_C(0x5ca79b04)

static const uint32_t phases[PHASES] = {5600, 8200, 10800};
static const uint32_t releases[RELEASES] = {640, 4200};
static volatile uint32_t *const vi = (void *)0xa4400000u, *const ai = (void *)0xa4500000u;
static volatile uint32_t *const dp = (void *)0xa4100000u;
static volatile uint32_t *const mi_mask = (void *)0xa430000cu;
static volatile const uint32_t *const mi = (void *)0xa4300008u;
static volatile uint32_t *const sp = (void *)0xa4040010u, *const pc = (void *)0xa4080000u;
static volatile uint32_t *const imem = (void *)0xa4001000u, *const dmem = (void *)0xa4000000u;
static volatile const uint32_t *const pi = (void *)0xa4600010u, *const si = (void *)0xa4800018u;
static volatile uint32_t *const vector = (void *)0x80000180u;
static _Alignas(64) uint16_t framebuffer[320 * 240] ACCU_PROBE_BUFFER(workload_irq_phase);

struct devices {
    uint32_t sp, dpc, start, end, current, clock, busy, pipe, ai_len, ai_status, pi, si, mi;
};
#include "../../tests/dcache_zero_vi/quiet-vi.inc"

struct bracket { uint32_t lo, hi; };
struct edge { struct bracket count; uint32_t mi, observed_at; };
struct peer { struct bracket count; uint32_t checksum; };
struct irq {
    uint32_t entry, status, cause, epc;
    uint32_t mi_lo, mi, mi_hi, beam, sp, acked, before_eret, after_eret, exit_status;
    uint32_t completed_slices, resume_count, resume_pc, resume_next;
    struct peer peer;
};
struct trial {
    uint32_t failed, mode, phase, release, warm;
    struct bracket anchor;
    uint32_t old_line, new_line;
    struct bracket launch, release_count, work;
    uint32_t launch_line, launch_mi, work_count, checksum, terminal, slices, irq_count, sp_tag;
    struct edge edges[SOURCES];
    struct irq irqs[SERVICES];
};
struct slice { struct bracket count; uint32_t next, sum; };
static _Alignas(8192) struct {
    uint32_t before[CACHE_LINE / 4];
    uint32_t line[LINES][CACHE_LINE / 4];
    uint32_t after[CACHE_LINE / 4];
} arena ACCU_PROBE_BUFFER(workload_irq_phase);
struct report {
    uint32_t magic, version, ready, failed, tv, completed;
    uint32_t worker, irq_wait, irq_wait_end, irq_exit, line_base, expected_sum, before_status, after_status;
    uint32_t before_mask, after_mask, before_vector[2], after_vector[2];
    uint32_t vi[VI_REGS];
    struct devices before, after;
    struct trial trials[VISITS][PHASES][RELEASES][PREPARATIONS][MODES];
};
#define storage (*(struct report *)ACCU_SCRATCH(probe_packet))

_Static_assert(offsetof(struct irq, entry) == IRQ_ENTRY && offsetof(struct irq, status) == IRQ_STATUS &&
               offsetof(struct irq, cause) == IRQ_CAUSE && offsetof(struct irq, epc) == IRQ_EPC &&
               offsetof(struct irq, mi_lo) == IRQ_MI_LO && offsetof(struct irq, mi) == IRQ_MI &&
               offsetof(struct irq, mi_hi) == IRQ_MI_HI && offsetof(struct irq, beam) == IRQ_BEAM &&
               offsetof(struct irq, sp) == IRQ_SP && offsetof(struct irq, acked) == IRQ_ACKED_MI &&
               offsetof(struct irq, before_eret) == IRQ_BEFORE_ERET && offsetof(struct irq, after_eret) == IRQ_AFTER_ERET &&
               offsetof(struct irq, exit_status) == IRQ_EXIT_STATUS, "IRQ assembly record layout");
_Static_assert(sizeof(struct trial) == 284 && sizeof storage == 20688, "Raw trace layout");

extern bool phase_irq(volatile struct irq *, uint32_t);
extern void phase_irq_vector(void), phase_irq_exit(void);
extern const uint8_t phase_irq_wait[], phase_irq_wait_end[], phase_worker_end[];
extern void phase_worker(struct slice *, uint32_t, uint32_t);
extern void phase_peer(volatile struct peer *);
extern const uint32_t phase_rsp[], phase_rsp_end[];

static uint32_t status_read(void)
{
    uint32_t status;
    __asm__ volatile("mfc0 %0,$12" : "=r"(status) :: "memory");
    return status;
}

static void status_write(uint32_t status)
{
    __asm__ volatile("mtc0 %0,$12; nop; nop; nop" :: "r"(status) : "memory");
}

static void set_mask(uint32_t mask)
{
    uint32_t command = 0;
    for (unsigned i = 0; i < 6; ++i)
        command |= (mask & (1u << i) ? 2u : 1u) << (2 * i);
    *mi_mask = command;
    fence();
}

static void set_vector(uint32_t head, uint32_t slot)
{
    vector[0] = head;
    vector[1] = slot;
    data_cache_hit_writeback((void *)vector, 8);
    inst_cache_hit_invalidate((void *)vector, 8);
    fence();
}

static uint32_t line_address(unsigned i)
{
    return (uintptr_t)arena.line[i];
}

static uint32_t expected_data(unsigned i)
{
    return 0x1145 + 17 * i;
}

static void prepare_workload(bool warm)
{
    data_cache_hit_writeback_invalidate(&arena, sizeof arena);
    volatile uint32_t *const ram = UncachedAddr(&arena);
    for (unsigned i = 0; i < sizeof arena / sizeof *ram; ++i)
        ram[i] = GUARD ^ i;
    for (unsigned i = 0; i < LINES; ++i) {
        ram[4 + i * 4] = line_address((i + LINE_STRIDE) % LINES);
        ram[5 + i * 4] = expected_data(i);
    }
    fence();

    if (warm) {
        const volatile uint32_t *p = arena.line[0];
        for (unsigned i = 0; i < LINES; ++i)
            p = (const volatile uint32_t *)(uintptr_t)*p;
    }
    for (uintptr_t addr = (uintptr_t)phase_worker; addr < (uintptr_t)phase_worker_end; addr += 32)
        __asm__ volatile("cache 0x14,0(%0)" :: "r"(addr) : "memory");
}

static bool guards_hold(void)
{
    const volatile uint32_t *const ram = UncachedAddr(&arena);
    for (unsigned i = 0; i < sizeof arena / sizeof *ram; ++i) {
        uint32_t wanted = GUARD ^ i;
        if (i >= 4 && i < 4 * (LINES + 1)) {
            const unsigned line = i / 4 - 1;
            if ((i & 3) == 0)
                wanted = line_address((line + LINE_STRIDE) % LINES);
            else if ((i & 3) == 1)
                wanted = expected_data(line);
        }

        if (ram[i] != wanted)
            return false;
    }
    return true;
}

static bool anchor(volatile struct trial *t)
{
    if (!wait_line(ANCHOR_LINE - 2))
        return false;
    const uint32_t start = TICKS_READ();
    uint32_t last = start, previous = vi[4];
    do {
        const uint32_t lo = TICKS_READ(), beam = vi[4];
        if ((previous & 0x3fe) == ANCHOR_LINE - 2 && (beam & 0x3fe) == ANCHOR_LINE) {
            t->anchor = (struct bracket){last, TICKS_READ()};
            t->old_line = previous;
            t->new_line = beam;
            return true;
        }
        last = lo;
        previous = beam;
    } while (TICKS_READ() - start < TICKS_FROM_MS(2));
    return false;
}

static void remember_mi(volatile struct trial *t, uint32_t raw, struct bracket count, unsigned observed_at)
{
    const uint32_t masks[SOURCES] = {MI_SP, MI_VI};
    for (unsigned i = 0; i < SOURCES; ++i) {
        volatile struct edge *const e = &t->edges[i];
        if (e->observed_at)
            continue;
        if (raw & masks[i]) {
            e->count.hi = count.hi;
            e->mi = raw;
            e->observed_at = observed_at;
        } else {
            e->count.lo = count.lo;
        }
    }
}

static uint32_t poll(volatile struct trial *t)
{
    const uint32_t lo = TICKS_READ(), raw = *mi, hi = TICKS_READ();
    remember_mi(t, raw, (struct bracket){lo, hi}, EDGE_POLLED);
    return raw;
}

static volatile struct irq *service(volatile struct trial *t, uint32_t sr, unsigned slices)
{
    if (t->irq_count >= SERVICES) {
        t->failed |= BAD_IRQ;
        return NULL;
    }
    volatile struct irq *const irq = &t->irqs[t->irq_count++];
    irq->completed_slices = slices;
    if (!phase_irq(irq, sr) || (irq->cause & 0x47c) != 0x400 || (irq->status & 3) != 3 ||
        (irq->exit_status & 7) || !(irq->mi & MI_EVENTS) || (irq->acked & irq->mi & MI_EVENTS)) {
        t->failed |= BAD_IRQ;
        return NULL;
    }
    remember_mi(t, irq->mi, (struct bracket){irq->mi_lo, irq->mi_hi}, EDGE_IN_SERVICE);

    if (t->mode == LIVE_PEER && slices && slices < SLICES) {
        phase_peer(&irq->peer);
        if (irq->peer.checksum != PEER_ROUNDS * 9)
            t->failed |= BAD_WORK;
    }
    return irq;
}

static bool all_serviced(const volatile struct trial *t)
{
    uint32_t acked = 0;
    for (unsigned i = 0; i < t->irq_count; ++i)
        acked |= t->irqs[i].mi;
    return (acked & MI_EVENTS) == MI_EVENTS;
}

/* The workload keeps several interrupt sources active. Track the pending bits and
 * service history separately so acknowledging one source cannot hide a second
 * event. */
static void run_trial(volatile struct trial *t, uint32_t sr, uint32_t expected_sum)
{
    const bool live = t->mode != DEFERRED;
    *sp = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_BROKE | SP_WSTATUS_CLEAR_INTR | SP_WSTATUS_SET_INTR_BREAK;
    *pc = 0;
    dmem[0] = GUARD;
    vi[3] = INTERRUPT_LINE;
    vi[4] = 0;
    fence();
    prepare_workload(t->warm != 0);

    if (!anchor(t)) {
        t->failed = BAD_BEAM;
        return;
    }
    const uint32_t epoch = t->anchor.hi;
    const uint32_t release = epoch + releases[t->release], launch = epoch + phases[t->phase];
    if (poll(t) & MI_EVENTS) {
        t->failed = BAD_IRQ;
        return;
    }

    while ((int32_t)(TICKS_READ() - release) < 0) {}
    t->release_count.lo = TICKS_READ();
    *sp = SP_WSTATUS_CLEAR_HALT;
    fence();
    t->release_count.hi = TICKS_READ();

    do {
        const uint32_t raw = poll(t);
        if (live && (raw & MI_EVENTS) && !service(t, sr, 0))
            return;
    } while ((int32_t)(TICKS_READ() - launch) < 0);
    t->launch.lo = TICKS_READ();
    t->launch_line = vi[4];
    t->launch_mi = *mi;
    t->launch.hi = TICKS_READ();

    uint32_t next = line_address(0), sum = 0;
    volatile struct irq *continuation = NULL;
    for (unsigned i = 0; i < SLICES; ++i) {
        struct slice s;
        phase_worker(&s, next, sum);
        if (continuation) {
            continuation->resume_count = s.count.lo;
            continuation->resume_pc = (uintptr_t)phase_worker;
            continuation->resume_next = next;
            continuation = NULL;
        }

        if (!i)
            t->work.lo = s.count.lo;
        t->work.hi = s.count.hi;
        t->work_count += s.count.hi - s.count.lo;
        t->slices = i + 1;
        sum = s.sum;
        next = s.next;
        const uint32_t raw = poll(t);
        if (live && (raw & MI_EVENTS)) {
            continuation = service(t, sr, i + 1);
            if (!continuation || t->failed)
                return;
        }
    }

    const uint32_t drain_start = TICKS_READ();
    while (!all_serviced(t)) {
        if ((poll(t) & MI_EVENTS) && !service(t, sr, SLICES))
            return;
        if (TICKS_READ() - drain_start >= TICKS_FROM_MS(4)) {
            t->failed = BAD_TIMEOUT;
            return;
        }
    }
    t->terminal = next;
    t->checksum = sum;
    t->sp_tag = dmem[0];

    if (next != line_address(0) || sum != expected_sum || t->sp_tag != SP_ROUNDS * 7 || !guards_hold())
        t->failed |= BAD_WORK;
}

static void sweep(volatile struct report *r, uint32_t sr)
{
    const unsigned arms = PHASES * RELEASES * PREPARATIONS * MODES;
    for (unsigned visit = 0; visit < VISITS && !r->failed; ++visit)
        for (unsigned step = 0; step < arms && !r->failed; ++step) {
            unsigned arm = visit ? arms - 1 - step : step;
            const unsigned mode = arm % MODES;
            arm /= MODES;
            const unsigned warm = arm % PREPARATIONS;
            arm /= PREPARATIONS;
            const unsigned release = arm % RELEASES, phase = arm / RELEASES;
            volatile struct trial *const t = &r->trials[visit][phase][release][warm][mode];
            t->mode = mode;
            t->warm = warm;
            t->release = release;
            t->phase = phase;
            run_trial(t, sr, r->expected_sum);
            r->failed = t->failed;
            r->completed += !t->failed;
        }
}

static void test(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_rdp_sp_video(result))
        return;
    ACCU_PROBE_CLEAR_BUFFERS(workload_irq_phase);

    memset(&storage, 0, sizeof storage);
    data_cache_hit_writeback_invalidate(&storage, sizeof storage);
    volatile struct report *const r = UncachedAddr(&storage);
    r->magic = MAGIC;
    r->version = 1;
    r->tv = get_tv_type();
    r->worker = (uintptr_t)phase_worker;
    r->irq_wait = (uintptr_t)phase_irq_wait;
    r->irq_wait_end = (uintptr_t)phase_irq_wait_end;
    r->irq_exit = (uintptr_t)phase_irq_exit;
    r->line_base = line_address(0);

    for (unsigned i = 0; i < LINES; ++i)
        r->expected_sum += expected_data(i) * (LOADS_PER_SLICE * SLICES / LINES);

    const uint32_t sr = status_read();
    if (r->tv != TV_NTSC || (sr & 0x40001e)) {
        r->failed = BAD_SETUP;
    } else {
        const uint32_t masked = sr & ~0xff01u;
        status_write(masked);
        uint32_t saved_vi[VI_REGS], saved_epc;
        for (unsigned i = 0; i < VI_REGS; ++i)
            saved_vi[i] = vi[i];
        __asm__ volatile("mfc0 %0,$14" : "=r"(saved_epc));

        const uint32_t saved_ai_enable = ai[2], saved_ai_rate = ai[4];
        r->before_status = sr;
        r->before_mask = *mi_mask & 0x3f;
        r->before_vector[0] = vector[0];
        r->before_vector[1] = vector[1];
        set_mask(0);
        sample_devices(&r->before);
        if (!quiet(&r->before) || !drain_empty_ai() || !configure_vi(r->vi)) {
            r->failed = BAD_SETUP;
        } else {
            const uint32_t jump = 0x08000000u | (((uintptr_t)phase_irq_vector >> 2) & 0x03ffffffu);
            set_vector(jump, 0x401b4800); /* mfc0 k1, Count */
            for (unsigned i = 0; i < phase_rsp_end - phase_rsp; ++i)
                imem[i] = phase_rsp[i];
            fence();
            set_mask(MI_EVENTS);
            sweep(r, masked);
            *sp = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_BROKE | SP_WSTATUS_CLEAR_INTR | SP_WSTATUS_CLEAR_INTR_BREAK;
            set_mask(0);
            set_vector(r->before_vector[0], r->before_vector[1]);
        }
        vi[0] = 0;
        vi[4] = 0;

        for (unsigned i = 1; i < VI_REGS; ++i)
            if (i != 4)
                vi[i] = saved_vi[i];
        vi[0] = saved_vi[0];
        ai[4] = saved_ai_rate;
        ai[2] = saved_ai_enable;
        __asm__ volatile("mtc0 %0,$14; nop; nop; nop" :: "r"(saved_epc) : "memory");
        set_mask(r->before_mask);
        sample_devices(&r->after);
        r->after_mask = *mi_mask & 0x3f;
        r->after_vector[0] = vector[0];
        r->after_vector[1] = vector[1];
        status_write(sr);
        r->after_status = status_read();
    }
    r->ready = 1;
    fence();

    accu_probe_capture(ACCU_WORKLOAD_IRQ_PHASE, &storage, sizeof storage);
    accu_exact(result, r->failed, 0);
}

ACCU_TEST_TABLE(accu_workload_irq_phase_tests) = {
    ACCU_ON_DEMAND(ACCU_WORKLOAD_IRQ_PHASE, "cpu.workload-irq-phase", test, .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI),
    {0},
};
