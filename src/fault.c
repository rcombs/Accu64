#include "fault.h"
#include "ai/ai_setup.h"
#include "entry_refresh.h"
#include "probe_devices.h"
#include "rdp/rdp_test.h"
#include "refresh.h"
#include "refresh_hw.h"
#include "test_policy.h"
#include "test_overlay.h"

#include <assert.h>
#include <rdk.h>
#include <setjmp.h>

static jmp_buf checkpoint;
static volatile bool armed;
static struct accu_result *active;
static void (*cleanup)(void);
static void (*after_cleanup)(struct accu_result *);
static unsigned expected_code;
static uint32_t saved_sr;
static uint64_t entry_timing;
static exception_handler_t previous_handler;
volatile uint32_t accu_exception_seen;

/* The SDK unwinds its own interrupt frame and executes ERET before the
 * trampoline restores the test runner's stack. Longjmp from inside the
 * exception callback would bypass that unwind and CP0 state restoration. */
extern void accu_fault_entry(void);
extern unsigned accu_call_test_on_stack(accu_test_fn, struct accu_result *, unsigned ram_bytes, uint64_t timing);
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

bool accu_guard_rcp_origin(uint32_t *origin)
{
    *origin = (uint32_t)entry_timing;
    return (entry_timing >> ACCU_ENTRY_TIMING_RCP_SHIFT) != 0;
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

static unsigned entry_bus_state(void)
{
    unsigned error = accu_refresh_devices_busy();
    if (refresh_read(0xa4400000u) & 3u)
        error |= ACCU_ENTRY_REFRESH_VI_BUSY;
    return error;
}

static bool entry_blank_field(void)
{
    accu_probe_save_video();
    const bool blank = accu_probe_quiet_ntsc_video();
    accu_probe_restore_video();
    return blank;
}

static unsigned entry_prepare_ai(void)
{
    const uint32_t sr = C0_STATUS();
    __asm__ volatile("mtc0 %0,$12; nop; nop; nop" :: "r"(sr & ~1u) : "memory");
    const struct accu_ai_sample sample = accu_ai_sample_status();
    const uint32_t busy = 0x40000000u, full = 0x80000000u;
    unsigned error = 0;
    if (sample.length || ((sample.status | sample.confirmed) & full) ||
        ((sample.status ^ sample.confirmed) & busy))
        error = ACCU_ENTRY_AI_BUSY;
    else if ((sample.confirmed & busy) && !accu_ai_finish_empty())
        error = ACCU_ENTRY_AI_TIMEOUT;
    __asm__ volatile("mtc0 %0,$12; nop; nop; nop" :: "r"(sr) : "memory");
    return error;
}

void accu_run_guarded(struct accu_row *row)
{
    accu_test_fn run = row->test->run;
    if (!run)
        run = accu_overlay_test(row->test);
    if (!run) {
        accu_skip(&row->result, ACCU_SKIP_OVERLAY);
        return;
    }
    active = &row->result;
    *active = (struct accu_result){0};
    accu_timing_reset();
    cleanup = NULL;
    after_cleanup = NULL;
    expected_code = 0;
    __asm__ volatile("mfc0 %0,$12" : "=r"(saved_sr));
    __asm__ volatile("move %0,$sp" : "=r"(accu_fault_sp));
    if (setjmp(checkpoint) == 0) {
        armed = true;
        const unsigned flags = row->test->flags;
        const bool group = flags & ACCU_TEST_REFRESH_GROUP_ENTRY;
        const bool field = flags & ACCU_TEST_QUIET_FIELD_ENTRY;
        const bool rcp_phase = flags & ACCU_TEST_RCP_PHASE_ENTRY;
        unsigned error = flags & ACCU_TEST_IDLE_AI_ENTRY ? entry_prepare_ai() : 0;
        unsigned state = entry_bus_state();
        if (!error && (group || field || rcp_phase))
            error = state;
        if (!error && field && !entry_blank_field())
            error = ACCU_ENTRY_FIELD_TIMEOUT;
        if (!error && !state && !(flags & ACCU_TEST_PRESERVE_RDP_ENTRY)) {
            const enum accu_rdp_entry rdp = accu_rdp_prepare_entry();
            if (rdp == ACCU_RDP_ENTRY_FAILED || (rcp_phase && rdp != ACCU_RDP_ENTRY_SETTLED))
                error = ACCU_ENTRY_RDP_FAILED;
            if (rdp == ACCU_RDP_ENTRY_BUSY)
                state = ACCU_ENTRY_DPC_BUSY;
        }
        if (!state && !(refresh_read(0xa4700010u) & 0x20000u))
            state = ACCU_ENTRY_REFRESH_DISABLED;
        if (!error && (group || rcp_phase))
            error = state;
        uint32_t origin = 0;
        if (!error && rcp_phase && !accu_rdp_entry_phase(&origin))
            error = ACCU_ENTRY_RCP_PHASE_FAILED;
        if (!error) {
            const uint64_t phase = state ? ACCU_ENTRY_PHASE_NONE :
                                   group ? ACCU_ENTRY_PHASE_GROUP : ACCU_ENTRY_PHASE_REFRESH;
            entry_timing = (phase << ACCU_ENTRY_TIMING_MODE_SHIFT) |
                           ((uint64_t)rcp_phase << ACCU_ENTRY_TIMING_RCP_SHIFT) | origin;
            error = accu_call_test_on_stack(run, active, get_memory_size(), entry_timing);
        }
        if (error)
            accu_exact(active, ACCU_ENTRY_REFRESH_FAILURE | error, 0);
    }
    armed = false;
    /* Cleanup may grade a caught exception into an exact result (for example,
     * a watchpoint's EPC and access witnesses). Retain the observed event. */
    if (active->kind == ACCU_EXPECTED_FAULT)
        accu_record_handled_exception();
    entry_timing = 0;
    accu_services_cleanup(active);
    if (cleanup)
        cleanup();
    cleanup = NULL;
    __asm__ volatile("mtc0 %0,$12; nop; nop; nop" :: "r"(saved_sr) : "memory");
    if (after_cleanup)
        after_cleanup(active);
    accu_timing_finish(active);
    accu_handled_exception_finish(active);
    if (active->kind == ACCU_PENDING)
        accu_skip(active, 0);
    active = NULL;
}
