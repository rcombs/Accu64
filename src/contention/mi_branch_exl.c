#include "accu64.h"
#include "probe_capture.h"
#include "rdram_fixtures.h"

#include "../../tests/mi_branch_exl/layout.h"
#include <rdk.h>
#include <stddef.h>
#include <stdint.h>

enum {
    MAGIC = 0x4d424531, VI_REGS = 14, TOTAL = TARGETS * SHIFTS + 2,
    BAD_REGION = 1, BAD_STATUS = 2, BAD_BEAM = 4, BAD_ARM = 8, BAD_RETURN = 16,
    BAD_EXCEPTION = 32,
};

enum { CONTROL, ORIGIN, WIDTH, INTR, CURRENT };

static volatile uint32_t *const vi = (void *)0xa4400000u;
static volatile uint32_t *const mi_mask = (void *)0xa430000cu;
static volatile const uint32_t *const mi_pending = (void *)0xa4300008u;
static volatile uint32_t *const vector = (void *)0x80000180u;

struct entry { uint32_t count, cause, epc, status, mi_lo, mi_hi, mi, beam; };
struct arm {
    uint32_t kind, line, shift, lo, hi, beam, mi, cause, compare, enable;
    struct entry outer, nested;
    uint32_t ack, returned, return_status;
};
struct report {
    uint32_t magic, version, ready, failed, tv, completed;
    uint32_t branch, branch_word, slot_word, control_direct, control_delay, nested_ri, ri_word;
    uint32_t vector_before[2], vector_after[2], mask_before, mask_after, status_before, status_after;
    uint32_t vi[VI_REGS];
    struct arm irq[TARGETS][SHIFTS], control[2];
};
#define storage (*(struct report *)ACCU_SCRATCH(probe_packet))
_Static_assert(sizeof(struct entry) == ENTRY_BYTES && sizeof(struct arm) == ARM_BYTES &&
               offsetof(struct arm, outer) == ARM_OUTER && offsetof(struct arm, nested) == ARM_NESTED &&
               offsetof(struct arm, return_status) == ARM_RETURN_STATUS &&
               sizeof storage == 15220, "Trace layout");

extern void mi_branch_enter(volatile struct arm *, uint32_t status);
extern void mi_branch_vector(void);
extern const uint32_t mi_idle_branch[], mi_control_direct[], mi_control_delay[], mi_nested_ri[];

static void sync_bus(void)
{
    __asm__ volatile("sync" ::: "memory");
}

static uint32_t status_read(void)
{
    uint32_t value;
    __asm__ volatile("mfc0 %0,$12" : "=r"(value) :: "memory");
    return value;
}

static void status_write(uint32_t value)
{
    __asm__ volatile("mtc0 %0,$12; nop; nop; nop" :: "r"(value) : "memory");
}

static uint32_t cause_read(void)
{
    uint32_t value;
    __asm__ volatile("mfc0 %0,$13" : "=r"(value) :: "memory");
    return value;
}

static void set_vector(uint32_t head, uint32_t slot)
{
    vector[0] = head;
    vector[1] = slot;
    data_cache_hit_writeback((void *)vector, 8);
    inst_cache_hit_invalidate((void *)vector, 8);
    sync_bus();
}

static void set_mask(uint32_t sources)
{
    uint32_t command = 0;
    for (unsigned i = 0; i < 6; ++i)
        command |= (sources & (1u << i) ? 2u : 1u) << (2 * i);
    *mi_mask = command;
    sync_bus();
}

static bool wait_line(unsigned target)
{
    const uint32_t start = TICKS_READ();
    do {
        if ((vi[CURRENT] & 0x3fe) == target)
            return true;
    } while (TICKS_READ() - start < TICKS_FROM_MS(40));
    return false;
}

static bool configure_video(volatile uint32_t readback[VI_REGS])
{
    const uint32_t mode[VI_REGS] = {
        0x13016, 0, 320, 1023, 0, 0x03e52239, 525, 3093,
        0x0c150c15, 0, 0x002501ff, 0x000e0204, 512, 1024,
    };
    if ((vi[CONTROL] & 3) && vi[9] && !wait_line(2))
        return false;
    vi[CONTROL] = 0;

    for (unsigned i = 1; i < VI_REGS; ++i)
        if (i != CURRENT)
            vi[i] = mode[i];
    vi[CONTROL] = mode[CONTROL];
    vi[CURRENT] = 0;
    sync_bus();
    if (!wait_line(2) || !wait_line(0))
        return false;
    for (unsigned i = 0; i < VI_REGS; ++i)
        readback[i] = vi[i];
    return true;
}

static bool next_anchor(volatile struct arm *a)
{
    if (!wait_line(ANCHOR - 2))
        return false;
    const uint32_t start = TICKS_READ();
    uint32_t previous = start;
    do {
        const uint32_t lo = TICKS_READ(), beam = vi[CURRENT];
        if ((beam & 0x3fe) == ANCHOR) {
            a->lo = previous;
            a->hi = TICKS_READ();
            a->beam = beam;
            return true;
        }
        previous = lo;
    } while (TICKS_READ() - start < TICKS_FROM_MS(2));
    return false;
}

/* Move the interrupt across the branch and its delay slot. Pair the recorded EPC
 * with Cause.BD to identify where execution stopped, then check the return path
 * under EXL. */
static unsigned run_trials(volatile struct report *r, uint32_t masked_status)
{
    set_mask(8);
    for (unsigned shift = 0; shift < SHIFTS; ++shift)
        for (unsigned i = 0; i < TARGETS; ++i) {
            const unsigned target = shift & 1 ? TARGETS - 1 - i : i;
            volatile struct arm *const a = &r->irq[target][shift];
            a->line = ANCHOR + 6 + 2 * target;
            a->shift = shift;
            if (!next_anchor(a))
                return BAD_BEAM;
            vi[INTR] = a->line;
            vi[CURRENT] = 0;
            sync_bus();
            a->mi = *mi_pending;
            a->cause = cause_read();
            if ((a->mi & 8) || (a->cause & 0x400))
                return BAD_ARM;
            mi_branch_enter(a, masked_status);
            if (!a->returned)
                return BAD_RETURN;
            ++r->completed;
        }

    set_mask(0);
    vi[INTR] = 1023;
    vi[CURRENT] = 0;
    sync_bus();
    for (unsigned i = 0; i < 2; ++i) {
        volatile struct arm *const a = &r->control[i];
        a->kind = SYSCALL_DIRECT + i;
        mi_branch_enter(a, masked_status);
        if (!a->returned)
            return BAD_RETURN;
        ++r->completed;
    }
    return 0;
}

/* Grade after every measured arm and restoration. Under EXL, the nested RI
 * or BREAK must retain the outer EPC and BD (VR4300 UM 6.4.11). */
static bool expected_frames(const volatile struct report *r)
{
    const uint32_t masked = r->status_before & ~0xff01u;
    for (unsigned i = 0; i < TOTAL; ++i) {
        const volatile struct arm *a = i < TOTAL - 2 ?
            &r->irq[i / SHIFTS][i % SHIFTS] : &r->control[i - (TOTAL - 2)];
        const unsigned control = i >= TOTAL - 2 ? i - (TOTAL - 2) + 1 : 0;
        const uint32_t epc = control ? (control == 1 ? r->control_direct : r->control_delay) : r->branch;
        const uint32_t status = masked | 2u | (control ? 0 : 0x8401u);
        if (a->kind != control || a->returned != 1 || a->return_status != masked || (a->ack & 8) ||
            a->outer.status != status || a->nested.status != status ||
            (a->outer.cause & 0x7c) != (control ? 8u << 2 : 0) ||
            (a->nested.cause & 0x7c) != (control ? 9u << 2 : 10u << 2) ||
            a->outer.epc != epc || a->nested.epc != epc ||
            ((a->outer.cause ^ a->nested.cause) & 0x80000000u) ||
            (control && (a->outer.cause >> 31) != (control == 2)))
            return false;
    }
    return true;
}

static void test(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    memset(&storage, 0, sizeof storage);
    data_cache_hit_writeback_invalidate(&storage, sizeof storage);
    volatile struct report *const r = UncachedAddr(&storage);
    r->magic = MAGIC;
    r->version = 1;
    r->tv = get_tv_type();
    r->branch = (uintptr_t)mi_idle_branch;
    r->branch_word = mi_idle_branch[0];
    r->slot_word = mi_idle_branch[1];
    r->control_direct = (uintptr_t)mi_control_direct;
    r->control_delay = (uintptr_t)mi_control_delay;
    r->nested_ri = (uintptr_t)mi_nested_ri;
    r->ri_word = mi_nested_ri[0];

    const uint32_t status = status_read();
    if (r->tv != TV_NTSC)
        r->failed = BAD_REGION;
    else if (status & 0x40001eu)
        r->failed = BAD_STATUS;
    else {
        const uint32_t masked = status & ~0xff01u;
        status_write(masked);
        uint32_t saved[VI_REGS], compare, epc;

        for (unsigned i = 0; i < VI_REGS; ++i)
            saved[i] = vi[i];
        __asm__ volatile("mfc0 %0,$11; mfc0 %1,$14" : "=r"(compare), "=r"(epc));
        r->status_before = status;
        r->mask_before = *mi_mask & 0x3f;
        r->vector_before[0] = vector[0];
        r->vector_before[1] = vector[1];
        set_mask(0);
        if (!configure_video(r->vi))
            r->failed = BAD_BEAM;
        else {
            const uint32_t jump = 0x08000000u | (((uintptr_t)mi_branch_vector >> 2) & 0x03ffffffu);
            /* mfc0 k1, Count in the jump delay slot. */
            set_vector(jump, 0x401b4800);
            r->failed = run_trials(r, masked);
            set_vector(r->vector_before[0], r->vector_before[1]);
        }
        r->vector_after[0] = vector[0];
        r->vector_after[1] = vector[1];
        vi[CONTROL] = 0;
        for (unsigned i = 1; i < VI_REGS; ++i)
            if (i != CURRENT)
                vi[i] = saved[i];
        vi[CURRENT] = 0;
        vi[CONTROL] = saved[CONTROL];
        sync_bus();
        set_mask(r->mask_before);
        r->mask_after = *mi_mask & 0x3f;
        __asm__ volatile("mtc0 %0,$11; mtc0 %1,$14; nop; nop; nop" :: "r"(compare), "r"(epc) : "memory");
        status_write(status);
        r->status_after = status_read();
    }
    r->ready = 1;
    sync_bus();

    if (!r->failed && r->completed == TOTAL) {
        if (expected_frames(r))
            accu_record_handled_exception();
        else
            r->failed |= BAD_EXCEPTION;
    }

    accu_probe_capture(ACCU_MI_BRANCH_EXL, &storage, sizeof storage);
    accu_exact(result, r->failed | (r->completed == TOTAL ? 0 : BAD_RETURN), 0);
}

ACCU_TEST_TABLE(accu_mi_branch_exl_tests) = {
    ACCU_ON_DEMAND(ACCU_MI_BRANCH_EXL, "mi.branch-exl", test, .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI),
    {0},
};
