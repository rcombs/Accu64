#include "cart_swap.h"

#include <libdragon.h>

static exception_handler_t previous_handler;
static uint32_t resume_sr;
static uint32_t saved_watchlo;
static volatile bool swap_prepared;

extern void accu_cart_swap_wait(void);
extern void accu_cart_swap_resume(void);
extern uint32_t __real_exception_reset_time(void);

uint32_t __wrap_exception_reset_time(void)
{
    /* Keep the SDK's controller polling alive once Reset has been handled. */
    return swap_prepared ? 0 : __real_exception_reset_time();
}

static void watch_boot_rom(void)
{
    /* WatchLo survives a soft reset. Trap the boot ROM's early SP_STATUS
     * read before it completes the PIF/CIC restart. */
    C0_WRITE_WATCHLO(PhysicalAddr(SP_STATUS) | 2u);
}

static void resume_after_reset(exception_t *exception)
{
    /* The NTSC and PAL boot ROMs both reach this load before changing SP
     * or the return address. Ignore any watch exception outside that code. */
    const uint32_t epc = exception->regs->epc;
    if (exception->type != EXCEPTION_TYPE_CRITICAL ||
        exception->code != EXCEPTION_CODE_WATCH ||
        epc < 0xbfc00000u || epc >= 0xbfc007c0u) {
        previous_handler(exception);
        return;
    }

    C0_WRITE_WATCHLO(saved_watchlo);
    swap_prepared = true;
    exception->regs->sr = resume_sr;
    exception->regs->epc = (uintptr_t)accu_cart_swap_resume;
}

void accu_cart_swap_prepare(void)
{
    /* Return via libdragon's exception frame with PRENMI masked and EXL
     * set until ERET. See N64-SwapDumper's src/pif.c for the reset takeover. */
    resume_sr = (C0_STATUS() & ~C0_INTERRUPT_PRENMI) | C0_STATUS_EXL;
    saved_watchlo = C0_WATCHLO();
    previous_handler = register_exception_handler(resume_after_reset);
    register_RESET_handler(watch_boot_rom);
    set_RESET_interrupt(1);
    accu_cart_swap_wait();
    unregister_RESET_handler(watch_boot_rom);
    register_exception_handler(previous_handler);
}
