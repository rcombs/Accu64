#include "sp_io_full.h"
#include "rdram_fixtures.h"

#include <rdk.h>
#include <string.h>

enum {
    IDLE, STATUS_W, PC_W, IMEM_W_ONE, IMEM_W_PAIR, PC_IMEM_W, IMEM_PC_W, SETUP_W,
    PC_R, IMEM_R, PC_IMEM_R, DMEM_W, DMEM_R, ARMS,
};
enum { DIRECT, NOP_SLOT, SYNC_SLOT, FENCES };
enum {
    OFFSET = 0xe00, PC_INITIAL = 0xe20, PC_WRITTEN = 0xe40,
    MAX_PAD = 96, REPEATS = 4, READS = 4, SETTLE_COUNT = 256,
    IO_FULL = 16, MI_SP = 1, ACTIVITY_BITS = SP_STATUS_HALTED |
        SP_STATUS_DMA_BUSY | SP_STATUS_DMA_FULL | IO_FULL,
};
enum {
    BAD_IDLE = 1, BAD_HALTED = 2, BAD_PAYLOAD = 4,
    BAD_ASSERT = 8, BAD_DECAY = 16, BAD_CONTROL = 32,
};
static const unsigned pads[] = {0, 2, 8, 32, MAX_PAD};
enum { PADS = sizeof pads / sizeof *pads };

#define STORE(base, reg, off) (0xac000000u | (base) << 21 | (reg) << 16 | (off))
#define LOAD(base, off) (0x8c000000u | (base) << 21 | 24u << 16 | (off))
#define HALT_WRITE STORE(8, 3, 0x10)
#define PC_WRITE STORE(9, 5, 0)
#define PC_READ LOAD(9, 0)
#define MEM0 (OFFSET + 0x1000)
#define MEM1 (MEM0 + 4)

static const uint32_t operations[ARMS][4] = {
    [IDLE]        = {0, 0, 0, 0},
    [STATUS_W]    = {0, 0, 0, HALT_WRITE},
    [PC_W]        = {0, 0, 0, PC_WRITE},
    [IMEM_W_ONE]  = {0, 0, 0, STORE(10, 6, MEM0)},
    [IMEM_W_PAIR] = {0, 0, STORE(10, 6, MEM0), STORE(10, 7, MEM1)},
    [PC_IMEM_W]   = {0, PC_WRITE, STORE(10, 6, MEM0), STORE(10, 7, MEM1)},
    [IMEM_PC_W]   = {0, STORE(10, 6, MEM0), STORE(10, 7, MEM1), PC_WRITE},
    [SETUP_W]     = {HALT_WRITE, PC_WRITE, STORE(10, 6, MEM0), STORE(10, 7, MEM1)},
    [PC_R]        = {0, 0, 0, PC_READ},
    [IMEM_R]      = {0, 0, LOAD(10, MEM0), LOAD(10, MEM1)},
    [PC_IMEM_R]   = {0, PC_READ, LOAD(10, MEM0), LOAD(10, MEM1)},
    [DMEM_W]      = {0, 0, STORE(10, 6, OFFSET), STORE(10, 7, OFFSET+4)},
    [DMEM_R]      = {0, 0, LOAD(10, OFFSET), LOAD(10, OFFSET+4)},
};

static const uint32_t old_words[2] = {0x31f702b6, 0xcd650e48};
static const uint32_t new_words[2] = {0x746819af, 0xe8a02f51};
static volatile uint32_t *const imem = SP_IMEM + OFFSET / 4;
static volatile uint32_t *const dmem = SP_DMEM + OFFSET / 4;
static volatile const uint32_t *const mi = (void *)0xa4300008;

struct sp_io_sample {
    uint32_t count[READS+1], status[READS], readback;
    uint32_t before, settled;
};
_Static_assert(offsetof(struct sp_io_sample, count) == 0 && offsetof(struct sp_io_sample, status) == 20 &&
               offsetof(struct sp_io_sample, readback) == 36, "SP I/O probe store layout");

/* Keep the published Count offsets. The generated probe uses a scratch
 * record with the pre-issue Count needed to compute those offsets. */
struct sp_io_trace {
    uint32_t elapsed[READS], status[READS], readback;
    uint32_t before, settled, failed;
};

typedef struct sp_io_trace sp_io_runs[ARMS][FENCES][PADS][REPEATS];
static sp_io_runs sp_io_layout __attribute__((section(".accu64_trace_layout"), aligned(16)));
static sp_io_runs *sp_io_trace;
#define sp_io_results (*sp_io_trace)
static unsigned samples_taken;
static uint32_t probe[160] __attribute__((aligned(32)));
extern const uint32_t accu_sp_io_prefix[], accu_sp_io_reads[], accu_sp_io_end[];
typedef void (*io_probe)(struct sp_io_sample *, uint32_t, uint32_t, uint32_t);
static uint32_t saved_pc, saved_imem[2], saved_dmem[2], saved_status;

static void settle(void)
{
    __asm__ volatile("sync" ::: "memory");
    uint32_t start = TICKS_READ();
    while ((uint32_t)(TICKS_READ() - start) < SETTLE_COUNT) {}
}

static void restore_sp(void)
{
    *SP_PC = saved_pc;
    for (unsigned i = 0; i < 2; ++i) {
        imem[i] = saved_imem[i];
        dmem[i] = saved_dmem[i];
    }
    uint32_t command = saved_status & SP_STATUS_INTERRUPT_ON_BREAK ?
                       SP_WSTATUS_SET_INTR_BREAK : SP_WSTATUS_CLEAR_INTR_BREAK;
    for (unsigned signal = 0; signal < 8; ++signal)
        command |= (saved_status & (SP_STATUS_SIG0 << signal) ?
                    SP_WSTATUS_SET_SIG0 : SP_WSTATUS_CLEAR_SIG0) << (2 * signal);
    *SP_STATUS = command | SP_WSTATUS_CLEAR_INTR;
    settle();
}

static void prime_sp(void)
{
    imem[0] = dmem[0] = old_words[0];
    imem[1] = dmem[1] = old_words[1];
    *SP_PC = PC_INITIAL;
    settle();
}

static io_probe configure_probe(unsigned arm, unsigned fence, unsigned pad)
{
    size_t prefix = (uintptr_t)accu_sp_io_reads - (uintptr_t)accu_sp_io_prefix;
    size_t suffix = (uintptr_t)accu_sp_io_end - (uintptr_t)accu_sp_io_reads;
    size_t length = prefix + sizeof operations[arm] + (pad + (fence != DIRECT))*sizeof(uint32_t) + suffix;
    assert(length <= sizeof probe);
    memcpy(probe, accu_sp_io_prefix, prefix);
    uint32_t *next = probe + prefix / 4;
    memcpy(next, operations[arm], sizeof operations[arm]);
    next += 4;
    if (fence != DIRECT)
        *next++ = fence == SYNC_SLOT ? 0x0000000f : 0;
    memset(next, 0, pad * sizeof *next);
    memcpy(next+pad, accu_sp_io_reads, suffix);
    data_cache_hit_writeback(probe, length);
    inst_cache_hit_invalidate(probe, length);
    return (io_probe)(uintptr_t)probe;
}

static bool ends_in_imem_write(unsigned arm)
{
    return arm == IMEM_W_ONE || arm == IMEM_W_PAIR || arm == PC_IMEM_W || arm == SETUP_W;
}

/* Check the IO_FULL observation against the actual access sequence. The last
 * write can still be outstanding when the CPU samples SP status. */
static uint32_t verify_trial(const struct sp_io_sample *sample, unsigned arm)
{
    uint32_t bad = 0;
    if ((sample->before & ACTIVITY_BITS) != SP_STATUS_HALTED ||
        (sample->settled & ACTIVITY_BITS) != SP_STATUS_HALTED)
        bad |= BAD_IDLE;
    for (unsigned i = 0; i < READS; ++i) {
        if ((sample->status[i] & (ACTIVITY_BITS & ~IO_FULL)) != SP_STATUS_HALTED)
            bad |= BAD_HALTED;

        if (i && (sample->status[i] & IO_FULL))
            bad |= BAD_DECAY;
    }
    /* The delayed first reads can still observe FULL on silicon. */
    if ((sample->status[0] & IO_FULL) && !ends_in_imem_write(arm))
        bad |= BAD_CONTROL;

    const bool pc_changed = arm == PC_W || arm == PC_IMEM_W || arm == IMEM_PC_W || arm == SETUP_W;
    const bool imem_first = arm >= IMEM_W_ONE && arm <= SETUP_W;
    const bool imem_second = arm >= IMEM_W_PAIR && arm <= SETUP_W;
    const uint32_t *want_dmem = arm == DMEM_W ? new_words : old_words;
    const uint32_t want_read = arm == PC_R ? PC_INITIAL :
                               arm == IMEM_R || arm == PC_IMEM_R || arm == DMEM_R ? old_words[1] : 0;
    if (*SP_PC != (pc_changed ? PC_WRITTEN : PC_INITIAL) ||
        imem[0] != (imem_first ? new_words[0] : old_words[0]) ||
        imem[1] != (imem_second ? new_words[1] : old_words[1]) ||
        dmem[0] != want_dmem[0] || dmem[1] != want_dmem[1] ||
        sample->readback != want_read || (*mi & MI_SP))
        bad |= BAD_PAYLOAD;
    return bad;
}

static void sp_io_full(struct accu_result *r)
{
    samples_taken = 0;
    sp_io_trace = accu_trace_work(&sp_io_layout, sizeof sp_io_layout);
    uint32_t cpu_status;
    __asm__ volatile("mfc0 %0,$12" : "=r"(cpu_status));
    __asm__ volatile("mtc0 %0,$12; nop; nop; nop" :: "r"(cpu_status & ~1u) : "memory");
    saved_status = *SP_STATUS;
    if ((saved_status & (ACTIVITY_BITS | SP_STATUS_SSTEP)) != SP_STATUS_HALTED || (*mi & MI_SP)) {
        accu_skip(r, 1);
        return;
    }
    saved_pc = *SP_PC;

    for (unsigned i = 0; i < 2; ++i) {
        saved_imem[i] = imem[i];
        saved_dmem[i] = dmem[i];
    }
    accu_on_cleanup(restore_sp);
    uint32_t failed = 0;
    for (unsigned arm = 0; arm < ARMS; ++arm) {
        for (unsigned fence = 0; fence < FENCES; ++fence) {
            for (unsigned pad = 0; pad < PADS; ++pad) {
                io_probe run = configure_probe(arm, fence, pads[pad]);
                struct sp_io_trace *repeats = sp_io_results[arm][fence][pad];
                struct sp_io_sample probe_sample;
                prime_sp();
                run(&probe_sample, PC_WRITTEN, new_words[0], new_words[1]); /* Warm the code. */
                bool first_full = false;
                for (unsigned n = 0; n < REPEATS; ++n) {
                    prime_sp();
                    probe_sample.before = *SP_STATUS;
                    run(&probe_sample, PC_WRITTEN, new_words[0], new_words[1]);
                    settle();
                    probe_sample.settled = *SP_STATUS;
                    struct sp_io_trace *s = &repeats[n];
                    s->before = probe_sample.before;
                    s->settled = probe_sample.settled;
                    s->readback = probe_sample.readback;
                    s->failed = verify_trial(&probe_sample, arm);
                    for (unsigned i = 0; i < READS; ++i) {
                        s->elapsed[i] = probe_sample.count[i + 1] - probe_sample.count[0];
                        s->status[i] = probe_sample.status[i];
                    }
                    failed |= s->failed;
                    first_full |= (s->status[0] & IO_FULL) != 0;
                    ++samples_taken;
                }
                if (ends_in_imem_write(arm) && pads[pad] == 0 && !first_full)
                    failed |= BAD_ASSERT;
            }
        }
    }

    data_cache_hit_writeback(sp_io_results, sizeof sp_io_results);
    accu_exact(r, failed, 0);
}

void accu_sp_io_full_report(unsigned, const struct accu_result *, struct text_chunk *, accu_text_line);

ACCU_TEST_TABLE(accu_sp_io_tests) = {
    {SP_IO_FULL_ID, "SP CPU I/O full and decay", sp_io_full, .emit = accu_sp_io_full_report, .flags = ACCU_TEST_QUIET},
    {0},
};

void accu_sp_io_emit(unsigned id, struct text_chunk *chunk, void (*emit)(struct text_chunk *, const char *, ...))
{
    if (id != SP_IO_FULL_ID || samples_taken != ARMS * FENCES * PADS * REPEATS)
        return;
    for (unsigned arm = 0; arm < ARMS; ++arm)
        for (unsigned fence = 0; fence < FENCES; ++fence)
            for (unsigned pad = 0; pad < PADS; ++pad)
                for (unsigned n = 0; n < REPEATS; ++n) {
                    const struct sp_io_trace *s = &sp_io_results[arm][fence][pad][n];
                    emit(chunk, "ACCU64/1 SPIO %u %u %u %u %u %08x %08x %08x %08x"
                         " %u %08x %u %08x %u %08x %u %08x\n",
                         id, arm, fence, pads[pad], n, s->before, s->settled, s->readback, s->failed,
                         s->elapsed[0], s->status[0], s->elapsed[1], s->status[1],
                         s->elapsed[2], s->status[2], s->elapsed[3], s->status[3]);
                }
}

void accu_sp_io_full_report(unsigned id, const struct accu_result *r, struct text_chunk *chunk, accu_text_line line)
{
    if (r->kind == ACCU_SKIPPED || r->kind == ACCU_PENDING)
        return;
    accu_sp_io_emit(id, chunk, line);
}
