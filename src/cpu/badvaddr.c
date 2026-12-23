#include "badvaddr.h"

#include <rdk.h>

enum { SEED, BREAK, WATCH, STAGES };
enum {
    BAD_SEED = 1, BAD_BREAK = 2, BAD_BREAK_RETENTION = 4,
    BAD_WATCH = 8, BAD_WATCH_RETENTION = 16, BAD_WATCH_CONTROL = 32,
};

extern void accu_badva_seed(void), accu_badva_break(void);
extern void accu_badva_watch(volatile uint32_t *, uint32_t);
extern const char accu_badva_site_seed[], accu_badva_site_break[], accu_badva_site_watch[];
static const char *const sites[STAGES] = {
    accu_badva_site_seed, accu_badva_site_break, accu_badva_site_watch,
};
static const exception_code_t codes[STAGES] = {
    EXCEPTION_CODE_LOAD_I_ADDRESS_ERROR, EXCEPTION_CODE_BREAKPOINT, EXCEPTION_CODE_WATCH,
};

static const uint32_t initial_word = 0xe0082a67, replacement_word = 0x23a97bd1, guard = 0x4d217acd;
static uint32_t watched_words[4] __attribute__((aligned(16)));
static uint32_t saved_watchlo, saved_watchhi;
static exception_handler_t previous_handler;
static volatile unsigned stage;
struct badva_event {
    uint32_t hits, cause, epc, address, after;
};
struct badva_trace {
    uint32_t started, entry, watchlo, watchhi, expected_watchlo, word, guard, failed;
    struct badva_event event[STAGES];
};
static volatile struct badva_trace badva_trace;

static uint32_t read_watchhi(void)
{
    uint32_t value;
    __asm__ volatile("mfc0 %0,$19" : "=r"(value));
    return value;
}

static void write_watch(uint32_t lo, uint32_t hi)
{
    __asm__ volatile("mtc0 $0,$18; mtc0 %1,$19; mtc0 %0,$18; nop; nop; nop"
                     :: "r"(lo), "r"(hi) : "memory");
}

static void capture_exception(exception_t *exception)
{
    unsigned i = stage;
    reg_block_t *regs = exception->regs;
    if (exception->type != EXCEPTION_TYPE_CRITICAL || regs->epc != (uintptr_t)sites[i] ||
        badva_trace.event[i].hits) {
        previous_handler(exception);
        return;
    }

    volatile struct badva_event *event = &badva_trace.event[i];
    event->address = C0_BADVADDR();
    event->epc = regs->epc;
    event->cause = regs->cr;
    event->hits = 1;

    /* Only these three authored single instructions can resume at EPC+4.
       The normal harness handles exceptions at every other PC. */
    regs->epc += 4;
}

static void restore_handler(void)
{
    write_watch(0, 0);
    register_exception_handler(previous_handler);
    write_watch(saved_watchlo, saved_watchhi);
}

static bool delivered(unsigned i)
{
    const volatile struct badva_event *event = &badva_trace.event[i];
    return event->hits == 1 && event->epc == (uintptr_t)sites[i] &&
           (event->cause & 0x8000007c) == (uint32_t)codes[i] << 2;
}

/* Use the address from an earlier exception as a marker. A later exception that
 * leaves BadVAddr alone must preserve that marker. */
static bool retains(unsigned i)
{
    const volatile struct badva_event *event = &badva_trace.event[i];
    uint32_t before = badva_trace.event[i-1].after;
    return event->address == before && event->after == before;
}

static void badvaddr_retention(struct accu_result *result)
{
    badva_trace = (struct badva_trace){0};
    uint32_t sr = C0_STATUS() & ~1u;
    __asm__ volatile("mtc0 %0,$12; nop; nop; nop" :: "r"(sr) : "memory");
    saved_watchlo = C0_WATCHLO();
    saved_watchhi = read_watchhi();
    write_watch(0, 0);
    previous_handler = register_exception_handler(capture_exception);
    accu_on_cleanup(restore_handler);

    badva_trace.started = 1;
    badva_trace.entry = C0_BADVADDR();
    stage = SEED;
    accu_badva_seed();
    badva_trace.event[SEED].after = C0_BADVADDR();

    stage = BREAK;
    accu_badva_break();
    badva_trace.event[BREAK].after = C0_BADVADDR();

    volatile uint32_t *word = UncachedAddr(watched_words);
    word[0] = initial_word;
    word[1] = guard;
    uint32_t watchlo = ((uintptr_t)word & 0x1ffffff8u) | 1; /* Write-only. */
    badva_trace.expected_watchlo = watchlo;
    stage = WATCH;
    write_watch(watchlo, 0);
    badva_trace.watchlo = C0_WATCHLO();
    badva_trace.watchhi = read_watchhi();
    accu_badva_watch(word, replacement_word);
    write_watch(0, 0);
    __asm__ volatile("sync" ::: "memory");
    badva_trace.event[WATCH].after = C0_BADVADDR();
    badva_trace.word = word[0];
    badva_trace.guard = word[1];

    uint32_t bad = 0;
    if (!delivered(SEED) || badva_trace.event[SEED].address != ACCU_BADVADDR_SEED ||
        badva_trace.event[SEED].after != ACCU_BADVADDR_SEED)
        bad |= BAD_SEED;
    if (!delivered(BREAK))
        bad |= BAD_BREAK;
    else if (!retains(BREAK))
        bad |= BAD_BREAK_RETENTION;
    const bool watched = delivered(WATCH);

    if (!watched)
        bad |= BAD_WATCH;
    else if (!retains(WATCH))
        bad |= BAD_WATCH_RETENTION;
    if (badva_trace.watchlo != watchlo || badva_trace.watchhi ||
        badva_trace.word != (watched ? initial_word : replacement_word) || badva_trace.guard != guard)
        bad |= BAD_WATCH_CONTROL;
    badva_trace.failed = bad;
    data_cache_hit_writeback((void *)&badva_trace, sizeof badva_trace);

    accu_exact(result, bad, 0);
    if (!bad)
        accu_record_handled_exception();
}

void accu_badvaddr_report(unsigned, const struct accu_result *, struct text_chunk *, accu_text_line);

ACCU_TEST_TABLE(accu_badvaddr_tests) = {
    {BADVADDR_RETENTION_ID, "BadVAddr exception retention", badvaddr_retention, .emit = accu_badvaddr_report},
    {0},
};

void accu_badvaddr_emit(unsigned id, struct text_chunk *chunk, void (*emit)(struct text_chunk *, const char *, ...))
{
    if (id != BADVADDR_RETENTION_ID || !badva_trace.started)
        return;
    emit(chunk, "ACCU64/1 BADVADDR %u %08x %08x %08x %08x %08x %08x %08x\n",
         id, badva_trace.entry, badva_trace.watchlo, badva_trace.watchhi, badva_trace.expected_watchlo,
         badva_trace.word, badva_trace.guard, badva_trace.failed);
    for (unsigned i = 0; i < STAGES; ++i) {
        const volatile struct badva_event *event = &badva_trace.event[i];
        emit(chunk, "ACCU64/1 BADVADDRTRAP %u %u %u %08x %08x %08x %08x %08x\n",
             id, i, event->hits, event->cause, event->epc, (uint32_t)(uintptr_t)sites[i],
             event->address, event->after);
    }
}

void accu_badvaddr_report(unsigned id, const struct accu_result *r, struct text_chunk *chunk, accu_text_line line)
{
    if (r->kind == ACCU_SKIPPED || r->kind == ACCU_PENDING)
        return;
    accu_badvaddr_emit(id, chunk, line);
}
