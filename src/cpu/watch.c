#include "test_overlay.h"
#include "watch_probe.h"
#include "fault.h"

#include <rdk.h>
#include <string.h>

enum {
    CACHE_LOAD, UNCACHED_LOAD, CACHE_STORE, UNCACHED_STORE,
    SP_STORE, SP_DELAY, SP_DEFERRED, RSP_HALT, WATCH_ARMS,
};
enum {
    WATCH_W = 1, WATCH_R = 2, EXL = 2, ERL = 4,
    WATCH_EXCEPTION = 23, CAUSE_EXCCODE = 0x7c,
    CAUSE_22 = 1u << 22, CAUSE_BD = 1u << 31,
    RSP_CODE = 0xf00, RSP_GATE = 0xf80, RSP_MARK = 0x7bd1,
};
enum {
    BAD_WATCH = 1, BAD_HITS = 2, BAD_CAUSE = 4, BAD_EPC = 8,
    BAD_PHASE = 16, BAD_ACCESS = 32, BAD_TARGET = 64, BAD_EXL = 128,
    BAD_RSP = 256, BAD_SP_IRQ = 512,
};

static const uint32_t original_word = 0x4d6729ba, new_word = 0x2397b149, guard_word = 0x8a16530f;
static uint32_t words[4] __attribute__((aligned(16)));
static volatile const uint32_t *const mi_pending = (void *)0xa4300008;

struct watch_steps {
    uint32_t phase, read, exl_cause, exl_status, exl_device;
};
_Static_assert(offsetof(struct watch_steps, phase) == WATCH_PHASE &&
               offsetof(struct watch_steps, read) == WATCH_READ_VALUE &&
               offsetof(struct watch_steps, exl_cause) == WATCH_EXL_CAUSE &&
               offsetof(struct watch_steps, exl_status) == WATCH_EXL_STATUS &&
               offsetof(struct watch_steps, exl_device) == WATCH_EXL_DEVICE,
               "WatchLo instruction witness layout");

struct watch_trace {
    uint32_t request, programmed_lo, programmed_hi, recovery_lo, recovery_hi;
    uint32_t cause, epc, expected_epc, badvaddr, hits, before, after, backing;
    uint32_t sp_pc, sp_status, sp_marker, mi, failed;
    struct watch_steps steps;
};
static struct watch_trace traces[WATCH_ARMS];
static struct watch_trace *trace;
static struct accu_result *result;
static unsigned arm;
static uint32_t entry_lo, entry_hi, entry_hits;

typedef void (*probe_fn)(volatile uint32_t *, uint32_t, struct watch_steps *, uint32_t);
extern void accu_watch_load(volatile uint32_t *, uint32_t, struct watch_steps *, uint32_t);
extern void accu_watch_store(volatile uint32_t *, uint32_t, struct watch_steps *, uint32_t);
extern void accu_watch_delay(volatile uint32_t *, uint32_t, struct watch_steps *, uint32_t);
extern void accu_watch_deferred(volatile uint32_t *, uint32_t, struct watch_steps *, uint32_t);
extern const char accu_watch_site_load[], accu_watch_site_store[], accu_watch_site_delay[], accu_watch_site_deferred[];

static const uint32_t rsp_body[] = {
    0x8c080f80, /* lw t0, gate(zero) */
    0x1100fffe, /* beq t0, zero, wait_gate */
    0,          /* delay slot */
    0x34097bd1, /* ori t1, zero, RSP_MARK */
    0xac090f84, /* sw t1, marker(zero) */
    0x340a0002, /* ori t2, zero, SET_HALT */
    0x408a2000, /* mtc0 t2, SP_STATUS */
    /* SP can advance past the writer before HALT takes effect. Keep the
     * fallback branch out of those slots so a later run starts cleanly. */
    0, 0, 0, 0,
    0x080003cb, /* self loop if halt is ignored */
    0,
};
static uint32_t saved_imem[sizeof rsp_body / sizeof *rsp_body], saved_dmem[2], saved_pc;
static bool sp_owned;
static volatile uint32_t *const gate = SP_DMEM + RSP_GATE / 4;

static void read_watch(uint32_t *lo, uint32_t *hi)
{
    __asm__ volatile("mfc0 %0,$18; mfc0 %1,$19" : "=r"(*lo), "=r"(*hi));
}

static void write_watch(uint32_t lo, uint32_t hi)
{
    __asm__ volatile("mtc0 $0,$18; mtc0 %1,$19; mtc0 %0,$18; nop; nop; nop"
                     :: "r"(lo), "r"(hi) : "memory");
}

static uint32_t physical(uintptr_t address)
{
    return address & 0x1fffffff;
}

static bool halted_with_marker(void)
{
    uint32_t start = TICKS_READ();
    do {
        if ((*SP_STATUS & SP_STATUS_HALTED) && gate[1] == RSP_MARK)
            return true;
    } while ((uint32_t)(TICKS_READ() - start) < TICKS_FROM_MS(10));
    return false;
}

static void sync_sp(void)
{
    __asm__ volatile("sync" ::: "memory");
}

static void prepare_sp(void)
{
    saved_pc = *SP_PC;
    for (unsigned i = 0; i < sizeof rsp_body / sizeof *rsp_body; ++i) {
        saved_imem[i] = SP_IMEM[RSP_CODE / 4 + i];
        SP_IMEM[RSP_CODE / 4 + i] = rsp_body[i];
    }
    for (unsigned i = 0; i < 2; ++i) {
        saved_dmem[i] = gate[i];
        gate[i] = 0;
    }
    *SP_PC = RSP_CODE;
    sync_sp();
}

static uint32_t finish_sp(struct watch_trace *t, unsigned which)
{
    uint32_t bad = 0;
    t->after = *SP_STATUS;
    const uint32_t want_sig = (t->before & SP_STATUS_SIG7) ^
                              (which == SP_DEFERRED ? SP_STATUS_SIG7 : 0);
    if ((t->after & SP_STATUS_SIG7) != want_sig)
        bad |= BAD_TARGET;
    if (which == SP_DEFERRED) {
        if (t->after & SP_STATUS_HALTED)
            bad |= BAD_TARGET;
        gate[0] = 1;
        sync_sp();

        if (!halted_with_marker())
            bad |= BAD_RSP;
    }
    t->sp_status = *SP_STATUS;
    t->sp_pc = *SP_PC;
    t->sp_marker = gate[1];
    t->mi = *mi_pending;
    if (!(t->sp_status & SP_STATUS_HALTED) ||
        ((t->sp_status ^ t->before) & SP_STATUS_BROKE))
        bad |= BAD_RSP;

    const bool ran = which == SP_DEFERRED || which == RSP_HALT;
    if (t->sp_marker != (ran ? RSP_MARK : 0) || (!ran && t->sp_pc != RSP_CODE))
        bad |= BAD_RSP;
    if (t->mi & 1)
        bad |= BAD_SP_IRQ;

    /* Stop the gated program even if the native watch was missed. */
    *SP_STATUS = SP_WSTATUS_SET_HALT |
                 (t->before & SP_STATUS_SIG7 ? SP_WSTATUS_SET_SIG7 : SP_WSTATUS_CLEAR_SIG7) |
                 (t->mi & 1 ? SP_WSTATUS_CLEAR_INTR : 0);
    sync_sp();
    for (unsigned i = 0; i < sizeof rsp_body / sizeof *rsp_body; ++i)
        SP_IMEM[RSP_CODE / 4 + i] = saved_imem[i];
    for (unsigned i = 0; i < 2; ++i)
        gate[i] = saved_dmem[i];
    *SP_PC = saved_pc;
    sync_sp();
    return bad;
}

static uint32_t finish_ram(struct watch_trace *t, unsigned which)
{
    t->after = ((volatile uint32_t *)words)[0];
    data_cache_hit_writeback_invalidate(words, sizeof words);
    volatile const uint32_t *const backing = UncachedAddr(words);
    t->backing = backing[0];
    const uint32_t want = which <= UNCACHED_LOAD ? new_word : original_word;
    return t->before != original_word || t->after != want || t->backing != want ||
           backing[1] != guard_word ? BAD_TARGET : 0;
}

static void finish_watch(void)
{
    struct watch_trace *const t = trace;
    read_watch(&t->recovery_lo, &t->recovery_hi);
    write_watch(0, 0);
    const unsigned which = arm;
    const struct accu_result caught = *result;
    t->hits = accu_exception_seen - entry_hits;
    if (t->hits) {
        t->cause = caught.value;
        t->epc = caught.lower;
        t->badvaddr = caught.upper;
    }

    uint32_t bad = sp_owned ? finish_sp(t, which) : finish_ram(t, which);
    if (t->programmed_lo != t->request || t->programmed_hi ||
        t->recovery_lo != t->request || t->recovery_hi)
        bad |= BAD_WATCH;
    const bool want_trap = which != RSP_HALT;
    if (t->hits != want_trap)
        bad |= BAD_HITS;
    if (want_trap) {
        const uint32_t cause = (WATCH_EXCEPTION << 2) | (which == SP_DELAY ? CAUSE_BD : 0);

        if ((t->cause & (CAUSE_EXCCODE | CAUSE_22 | CAUSE_BD)) != cause)
            bad |= BAD_CAUSE;
        if (t->epc != t->expected_epc)
            bad |= BAD_EPC;
        const unsigned want_phase = which == SP_DEFERRED ? 2 : 1;
        if (t->steps.phase != want_phase)
            bad |= BAD_PHASE;
    }
    if (which >= CACHE_STORE && which <= SP_STORE && t->steps.read != t->before)
        bad |= BAD_ACCESS;

    if (which == SP_DEFERRED &&
        (!(t->steps.exl_status & EXL) || (t->steps.exl_cause & CAUSE_22) ||
         (t->steps.exl_device & SP_STATUS_HALTED) ||
         !((t->steps.exl_device ^ t->before) & SP_STATUS_SIG7)))
        bad |= BAD_EXL;
    if (which == RSP_HALT && t->steps.phase != 2)
        bad |= BAD_PHASE;
    t->failed = bad;
    data_cache_hit_writeback(t, sizeof *t);
    write_watch(entry_lo, entry_hi);

    if (caught.kind != ACCU_FAULT)
        accu_exact(result, bad, 0);
}

/* Arm WatchLo on the physical address so the cached and uncached probes
 * exercise the same comparator. The CPU cases should leave through the trap
 * handler. The RSP can halt itself without a CPU watch exception. finish_watch
 * grades both paths during cleanup, including EPC, delay-slot state and the
 * memory or SP side effects that survived the access. */
static void watch_case(struct accu_result *r, unsigned which)
{
    struct watch_trace *const t = &traces[which];
    memset(t, 0, sizeof *t);
    uint32_t sr;
    __asm__ volatile("mfc0 %0,$12" : "=r"(sr));
    if (sr & (EXL | ERL)) {
        accu_skip(r, 1);
        return;
    }
    sr &= ~1u;
    __asm__ volatile("mtc0 %0,$12; nop; nop; nop" :: "r"(sr) : "memory");

    const bool use_sp = which >= SP_STORE;
    if (use_sp && ((*SP_STATUS & (SP_STATUS_HALTED | SP_STATUS_SSTEP | SP_STATUS_IO_BUSY)) !=
                    SP_STATUS_HALTED || *SP_DMA_BUSY || *SP_DMA_FULL || (*mi_pending & 1))) {
        accu_skip(r, 2);
        return;
    }
    read_watch(&entry_lo, &entry_hi);
    trace = t;
    result = r;
    arm = which;
    entry_hits = accu_exception_seen;
    sp_owned = use_sp;
    accu_on_cleanup(finish_watch);
    write_watch(0, 0);

    volatile uint32_t *target;
    uint32_t operand;
    if (use_sp) {
        target = SP_STATUS;
        t->before = *SP_STATUS;
        operand = SP_WSTATUS_CLEAR_HALT | (t->before & SP_STATUS_SIG7 ?
                  SP_WSTATUS_CLEAR_SIG7 : SP_WSTATUS_SET_SIG7);
        prepare_sp();
        if (which == RSP_HALT) {
            /* The closed DMEM gate holds the RSP before MTC0. The
             * CPU releases HALT before arming WatchLo. */
            *SP_STATUS = SP_WSTATUS_CLEAR_HALT;
            sync_sp();
        }
    } else {
        words[0] = original_word;
        words[1] = guard_word;
        data_cache_hit_writeback_invalidate(words, sizeof words);
        const bool uncached = which == UNCACHED_LOAD || which == UNCACHED_STORE;
        target = uncached ? UncachedAddr(words) : words;
        t->before = *target; /* Also warm the KSEG0 target before arming. */
        operand = new_word;
    }

    probe_fn probe = accu_watch_store;
    const char *site = accu_watch_site_store;
    if (which <= UNCACHED_LOAD) {
        probe = accu_watch_load;
        site = accu_watch_site_load;
    } else if (which == SP_DELAY) {
        probe = accu_watch_delay;
        site = accu_watch_site_delay;
    } else if (which == SP_DEFERRED) {
        probe = accu_watch_deferred;
        site = accu_watch_site_deferred;
    }
    t->request = physical((uintptr_t)target) | (which <= UNCACHED_LOAD ? WATCH_R : WATCH_W);

    if (which != RSP_HALT) {
        t->expected_epc = (uintptr_t)site;
        accu_expect_exception(WATCH_EXCEPTION);
    }
    write_watch(t->request, 0);
    read_watch(&t->programmed_lo, &t->programmed_hi);
    if (which != RSP_HALT) {
        probe(target, operand, &t->steps, sr);
    } else {
        t->steps.phase = 1;
        gate[0] = 1;
        sync_sp();

        if (halted_with_marker())
            t->steps.phase = 2;
    }
}

#define WATCH_CASE(fn, which) static void fn(struct accu_result *r) { watch_case(r, which); }
WATCH_CASE(cache_load, CACHE_LOAD)
WATCH_CASE(uncached_load, UNCACHED_LOAD)
WATCH_CASE(cache_store, CACHE_STORE)
WATCH_CASE(uncached_store, UNCACHED_STORE)
WATCH_CASE(sp_store, SP_STORE)
WATCH_CASE(sp_delay, SP_DELAY)
WATCH_CASE(sp_deferred, SP_DEFERRED)
WATCH_CASE(rsp_halt, RSP_HALT)

void accu_watch_report(unsigned, const struct accu_result *, struct text_chunk *, accu_text_line);

ACCU_TEST_TABLE(accu_watch_tests) = {
    {3, "WatchLo cached read mask", cache_load, .emit = accu_watch_report},
    {4, "WatchLo uncached read mask", uncached_load, .emit = accu_watch_report},
    {5, "WatchLo cached write mask", cache_store, .emit = accu_watch_report},
    {6, "WatchLo uncached write mask", uncached_store, .emit = accu_watch_report},
    {7, "WatchLo blocks SP release", sp_store, .emit = accu_watch_report},
    {8, "WatchLo SP delay-slot store", sp_delay, .emit = accu_watch_report},
    {9, "WatchLo SP store under EXL", sp_deferred, .emit = accu_watch_report},
    {14, "WatchLo RSP self-HALT bypass", rsp_halt, .emit = accu_watch_report},
    {0},
};

extern const struct accu_test ACCU_CATALOG(accu_watch_tests)[];

void accu_watch_emit(unsigned id, struct text_chunk *chunk, void (*emit)(struct text_chunk *, const char *, ...))
{
    for (unsigned i = 0; ACCU_CATALOG(accu_watch_tests)[i].id; ++i) {
        const struct watch_trace *t = &traces[i];
        if (id != ACCU_CATALOG(accu_watch_tests)[i].id || !t->request)
            continue;
        emit(chunk, "ACCU64/1 WATCH %u %08x %08x %08x %08x %08x %u %08x %08x %08x %08x %08x\n",
             id, t->request, t->programmed_lo, t->programmed_hi, t->recovery_lo, t->recovery_hi,
             t->hits, t->cause, t->epc, t->expected_epc, t->badvaddr, t->failed);
        emit(chunk, "ACCU64/1 WATCHACCESS %u %u %08x %08x %08x %08x %08x %08x %08x\n",
             id, t->steps.phase, t->before, t->after, t->backing, t->steps.read,
             t->steps.exl_cause, t->steps.exl_status, t->steps.exl_device);

        if (i >= SP_STORE)
            emit(chunk, "ACCU64/1 WATCHSP %u %03x %08x %08x %02x\n",
                 id, t->sp_pc, t->sp_status, t->sp_marker, t->mi);
        return;
    }
}

void accu_watch_report(unsigned id, const struct accu_result *r, struct text_chunk *chunk, accu_text_line line)
{
    if (r->kind == ACCU_SKIPPED || r->kind == ACCU_PENDING)
        return;
    accu_watch_emit(id, chunk, line);
}
