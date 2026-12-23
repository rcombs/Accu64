#include "semantic.h"
#include "rdram_fixtures.h"
#include "scratch_code.h"
#include "probe_capture.h"
#include <string.h>

_Static_assert(sizeof(struct semantic_cpu) == 96 && offsetof(struct semantic_cpu, fcsr) == 80 &&
                   offsetof(struct semantic_trap, recovery) == 56 &&
                   sizeof(struct semantic_trap) <= SEM_TRAP_BYTES,
               "Semantic assembly layout");
ACCU_SCRATCH_CHECK(semantic_code, SEM_CODE_BYTES, 32);
ACCU_SCRATCH_CHECK(semantic_trap, SEM_TRAP_BYTES, 16);
ACCU_SCRATCH_BEFORE(semantic_code, semantic_trap);
_Static_assert(ACCU_SCRATCH_BASE + ACCU_semantic_code_OFFSET == SEM_CODE &&
                   ACCU_SCRATCH_BASE + ACCU_semantic_trap_OFFSET == (SEM_TRAP & 0x9fffffffu) &&
                   sizeof(struct semantic_log) == 64,
               "Fixed instruction and diagnostic locations");

static uint32_t heads[3][2], saved_status, saved_fcsr, saved_epc, saved_error_epc;
static uint64_t saved_context, saved_xcontext, saved_entryhi;
static bool claimed;
static uint32_t started;
static struct semantic_log *active_log;
static const uintptr_t vectors[] = {0x80000000u, 0x80000080u, 0x80000180u};
extern void semantic_exception_vector(void);

static void vector_write(unsigned v, uint32_t first, uint32_t second)
{
    void *const cached = (void *)vectors[v];
    volatile uint32_t *const p = UncachedAddr(cached);
    data_cache_hit_writeback_invalidate(cached, 8);
    p[0] = first;
    p[1] = second;
    __asm__ volatile("sync" ::: "memory");
    inst_cache_hit_invalidate(cached, 8);
}

void semantic_cpu_end(void)
{
    if (!claimed)
        return;
    uint64_t end_context, end_xcontext;
    __asm__ volatile("dmfc0 %0,$4; dmfc0 %1,$20" : "=r"(end_context), "=r"(end_xcontext));
    for (unsigned v = 0; v < 3; ++v)
        vector_write(v, heads[v][0], heads[v][1]);
    __asm__ volatile(
        "dmtc0 %1,$20; nop; nop; nop; dmtc0 %0,$4; nop; nop; nop; dmtc0 %2,$10; nop; nop; nop;"
        "mtc0 %3,$14; nop; nop; nop; mtc0 %4,$30; nop; nop; nop; ctc1 %5,$31; nop; nop; nop" ::"r"(
            saved_context),
        "r"(saved_xcontext), "r"(saved_entryhi), "r"(saved_epc), "r"(saved_error_epc),
        "r"(saved_fcsr)
        : "memory");
    claimed = false;
    /* Interrupt delivery is restored by the guarded runner after cleanup. */
    C0_WRITE_STATUS(saved_status & ~1u);
    for (unsigned v = 0; v < 3; ++v) {
        volatile const uint32_t *p = (void *)vectors[v];
        semantic_cleanup_check(0xff00 + v * 2, p[0], heads[v][0]);
        semantic_cleanup_check(0xff01 + v * 2, p[1], heads[v][1]);
    }
    uint64_t context, xcontext, hi;
    __asm__ volatile("dmfc0 %0,$4; dmfc0 %1,$20; dmfc0 %2,$10"
                     : "=r"(context), "=r"(xcontext), "=r"(hi));
    semantic_cleanup_check(0xff06, context,
                           (saved_context & ~UINT64_C(0x7fffff)) |
                               (end_context & UINT64_C(0x7fffff)));
    semantic_cleanup_check(0xff07, xcontext,
                           (saved_xcontext & ~UINT64_C(0x1ffffffff)) |
                               (end_xcontext & UINT64_C(0x1ffffffff)));
    semantic_cleanup_check(0xff08, hi, saved_entryhi);
    semantic_cleanup_check(0xff09, C0_STATUS(), saved_status & ~1u);
}

bool semantic_cpu_begin(struct accu_result *result)
{
    saved_status = C0_STATUS();
    if (saved_status & 6) {
        accu_skip(result, 1);
        return false;
    }
    C0_WRITE_STATUS(saved_status & ~1u);
    __asm__ volatile("cfc1 %0,$31; mfc0 %1,$14; mfc0 %2,$30;"
                     "dmfc0 %3,$4; dmfc0 %4,$20; dmfc0 %5,$10"
                     : "=r"(saved_fcsr), "=r"(saved_epc), "=r"(saved_error_epc),
                       "=r"(saved_context), "=r"(saved_xcontext), "=r"(saved_entryhi));
    for (unsigned v = 0; v < 3; ++v) {
        volatile const uint32_t *p = (void *)vectors[v];
        heads[v][0] = p[0];
        heads[v][1] = p[1];
    }
    claimed = true;
    accu_on_cleanup(semantic_cpu_end);
    for (unsigned v = 0; v < 3; ++v)
        vector_write(v, 0x08000000u | (((uintptr_t)semantic_exception_vector >> 2) & 0x03ffffff),
                     SEM_I(13, 0, 27, v));
    return true;
}

const volatile struct semantic_trap *semantic_cpu_trap(void) { return (void *)SEM_TRAP; }

struct semantic_cpu semantic_cpu_init(void)
{
    return (struct semantic_cpu){.status = (C0_STATUS() | SEM_FR | 0x20000000u) & ~0x1ffu};
}

static void run(struct semantic_cpu *s, const uint32_t *words, unsigned count, uint32_t entry,
                bool mapped)
{
    uint32_t image[SEM_CODE_BYTES / 4] = {0};
    assert(count + 4 <= SEM_CODE_BYTES / 4);
    memcpy(image, words, count * 4);
    /* t7 points to the assembly landing pad. Tests may change RA. */
    image[count] = mapped ? 12 : SEM_R(15, 0, 0, 0, 8);
    image[count + 1] = 0;
    if (mapped && (s->status & 0x02000018u) == 0x02000010u)
        for (unsigned i = 0; i < SEM_CODE_BYTES / 4; i += 2) {
            uint32_t temp = image[i];
            image[i] = image[i + 1];
            image[i + 1] = temp;
        }
    accu_install_code(ACCU_SCRATCH(semantic_code), image, sizeof image);
    volatile struct semantic_trap *t = (void *)SEM_TRAP;
    memset((void *)t, 0, SEM_TRAP_BYTES);
    t->recovery = (uintptr_t)semantic_cpu_recovery;
    t->kernel_status = (s->status | 0x20000000u) & ~0x1fu;
    s->normal = 0;
    semantic_cpu_enter(s, (void *)(uintptr_t)entry);
    /* The owning row grades this frame and recovery before it can pass.
     * Interrupt delivery (ExcCode zero) is not a synchronous fault. */
    if (t->hits && (t->cause & 0x7c))
        accu_record_handled_exception();
}

void semantic_cpu_run(struct semantic_cpu *s, const uint32_t *words, unsigned count)
{
    run(s, words, count, SEM_CODE, false);
}

void semantic_cpu_run_mapped(struct semantic_cpu *s, const uint32_t *words, unsigned count,
                             uint32_t entry)
{
    run(s, words, count, entry, true);
}

void semantic_check(struct semantic_log *l, unsigned arm, unsigned field, uint64_t actual,
                    uint64_t expected)
{
    ++l->checks;
    /* Keep the checker usable while bringing up full-width comparisons.
       Volatile word reads prevent folding this into a doubleword branch. */
    volatile union {
        uint64_t wide;
        uint32_t word[2];
    } a = {.wide = actual}, e = {.wide = expected};
    if (a.word[0] == e.word[0] && a.word[1] == e.word[1])
        return;
    if (!l->failures) {
        l->arm = arm;
        l->field = field;
        l->actual = actual;
        l->expected = expected;
    }
    ++l->failures;
}

void semantic_finish(struct accu_result *r, struct semantic_log *l)
{
    l->elapsed = TICKS_READ() - started;
    static struct {
        uint32_t magic, version, id, bytes;
        struct semantic_log log;
    } packet;
    packet.magic = 0x53454d31; /* SEM1 */
    packet.version = 1;
    packet.id = l->id;
    packet.bytes = sizeof packet;
    packet.log = *l;
    accu_probe_capture(l->id, &packet, sizeof packet);
    accu_exact(r, l->checks ? l->failures : UINT32_MAX, 0);
}

void semantic_reset(struct semantic_log *l, unsigned id)
{
    *l = (struct semantic_log){.id = id};
    active_log = l;
    started = TICKS_READ();
}

void semantic_cleanup_check(unsigned field, uint64_t actual, uint64_t expected)
{
    if (active_log)
        semantic_check(active_log, UINT32_MAX, field, actual, expected);
}

void semantic_emit(unsigned id, const struct semantic_log *l, struct text_chunk *c,
                   accu_text_line emit)
{
    if (!l->checks)
        return;
    emit(c, "ACCU64/1 SEMANTIC %u %u %u %u %u %08x%08x %08x%08x %08x %08x %08x %08x %08x%08x %u\n",
         id, l->checks, l->failures, l->arm, l->field, (uint32_t)(l->actual >> 32),
         (uint32_t)l->actual, (uint32_t)(l->expected >> 32), (uint32_t)l->expected, l->cause,
         l->epc, l->status, l->fcsr, (uint32_t)(l->badvaddr >> 32), (uint32_t)l->badvaddr,
         l->elapsed);
}
