#include "fault.h"
#include "test_policy.h"
#include "test_overlay.h"

#include <assert.h>
#include <libdragon.h>
#include <setjmp.h>

static jmp_buf checkpoint;
static volatile bool armed;
static struct accu_result *active;
static unsigned active_id;
static void (*cleanup)(void);
static void (*after_cleanup)(struct accu_result *);
static unsigned expected_code;
static uint32_t saved_sr;
static exception_handler_t previous_handler;
volatile uint32_t accu_exception_seen;

/* The SDK unwinds its own interrupt frame and executes ERET before the
 * trampoline restores the test runner's stack. Longjmp from inside the
 * exception callback would bypass that unwind and CP0 state restoration. */
extern void accu_fault_entry(void);
extern void accu_call_test_on_stack(accu_test_fn, struct accu_result *);
uintptr_t accu_fault_sp;

_Noreturn void accu_fault_jump(void)
{
    longjmp(checkpoint, 1);
}

static void fault_handler(exception_t *exception)
{
    if (!armed || exception->type != EXCEPTION_TYPE_CRITICAL) {
        previous_handler(exception);
        return;
    }
    uint32_t address;
    __asm__ volatile("mfc0 %0,$8" : "=r"(address));
    accu_services_fault();
    enum accu_kind kind = exception->code == expected_code ? ACCU_EXPECTED_FAULT : ACCU_FAULT;
    *active = (struct accu_result){kind, exception->regs->cr, exception->regs->epc, address};
    ++accu_exception_seen;
    armed = false;
    exception->regs->sr = saved_sr | 2;
    exception->regs->epc = (uintptr_t)accu_fault_entry;
}

void accu_guard_init(void)
{
    previous_handler = register_exception_handler(fault_handler);
}

void accu_on_cleanup(void (*restore)(void))
{
    assert(armed && restore);
    cleanup = restore;
}

void accu_after_cleanup(void (*check)(struct accu_result *))
{
    assert(armed && check);
    after_cleanup = check;
}

void accu_expect_exception(unsigned code)
{
    assert(armed && code > 0 && code < 32);
    expected_code = code;
}

unsigned accu_test_running_id(void)
{
    return active_id;
}

void accu_run_guarded(struct accu_row *row)
{
    const struct accu_test *test = row->test;
    if (test->meta && test->meta->select_run) {
        const struct accu_test *selected = test->meta->select_run(accu_test_argument());
        if (selected)
            test = selected;
    }
    accu_test_fn run = test->run;
    if (!run)
        run = accu_overlay_test(test);
    if (!run) {
        accu_skip(&row->result, ACCU_SKIP_OVERLAY);
        return;
    }
    active = &row->result;
    active_id = row->test->id;
    *active = (struct accu_result){0};
    accu_timing_reset();
    cleanup = NULL;
    after_cleanup = NULL;
    expected_code = 0;
    __asm__ volatile("mfc0 %0,$12" : "=r"(saved_sr));
    __asm__ volatile("move %0,$sp" : "=r"(accu_fault_sp));
    if (setjmp(checkpoint) == 0) {
        armed = true;
        accu_call_test_on_stack(run, active);
    }
    armed = false;
    accu_services_cleanup(active);
    if (cleanup)
        cleanup();
    cleanup = NULL;
    __asm__ volatile("mtc0 %0,$12; nop; nop; nop" :: "r"(saved_sr) : "memory");
    if (after_cleanup)
        after_cleanup(active);
    accu_timing_finish(active);
    if (active->kind == ACCU_PENDING)
        accu_skip(active, 0);
    active = NULL;
    active_id = 0;
}
