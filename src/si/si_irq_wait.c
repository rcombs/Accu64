#include "accu64.h"

#include <rdk.h>

enum { WAIT_ITERATIONS = 131072 };

static uint32_t volatile *const si_dram = (void *)0xa4800000;
static volatile uint32_t completion = 1;
static uint32_t saved_dram;

extern uint32_t accu_si_wait_gpr(const volatile uint32_t *, unsigned);
extern uint32_t accu_si_wait_count(const volatile uint32_t *, unsigned);

static void completed(uint64_t *reply, void *context)
{
    (void)reply;
    (void)context;
    completion = 1;
}

/* The initialized pointer keeps the callback resident even if a late
 * interrupt arrives after the SI overlay has been replaced. */
static void (*volatile completion_callback)(uint64_t *, void *) = completed;

static void drain(void)
{
    /* Score the observation before this recovery path. A CP0 read here
     * can let the emulator finish a transfer that missed the GPR loop. */
    uint32_t start = TICKS_READ();
    for (unsigned i = 0; i < WAIT_ITERATIONS && !completion; ++i)
        if ((uint32_t)(TICKS_READ() - start) >= TICKS_FROM_MS(50))
            break;
    if (completion)
        *si_dram = saved_dram;
}

/* Vary the instructions executed while SI is busy. Reading Count during the wait
 * would change the very instruction sequence the GPR-only case exercises. */
static void wait_for_irq(struct accu_result *r,
                         uint32_t (*sample)(const volatile uint32_t *, unsigned))
{
    static const uint64_t packet[8] = {UINT64_C(0xfe00000000000000), 0, 0, 0, 0, 0, 0, 1};
    if (!completion) {
        accu_skip(r, 1); /* A previous probe still owns the transfer. */
        return;
    }
    saved_dram = *si_dram;
    completion = 0;
    accu_on_cleanup(drain);
    joybus_exec_async(packet, completion_callback, NULL);
    /* The result only depends on work done by the interrupt callback.
     * The guest wait loop never polls the SI or MI registers. */
    accu_exact(r, sample(&completion, WAIT_ITERATIONS), 1);
}

static void gpr_wait(struct accu_result *r)
{
    wait_for_irq(r, accu_si_wait_gpr);
}

static void count_wait(struct accu_result *r)
{
    wait_for_irq(r, accu_si_wait_count);
}

ACCU_TEST_TABLE(accu_si_irq_wait_tests) = {
    {586, "SI IRQ during GPR-only wait", gpr_wait, .flags = ACCU_TEST_QUIET},
    {587, "SI IRQ during Count-read wait", count_wait, .flags = ACCU_TEST_QUIET},
    {0},
};
