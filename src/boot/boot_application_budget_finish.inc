/* Only included in the diagnostic Stage 3 loader. */
#include "boot_application_budget_io.inc"
#ifdef ACCU64_BOOT_CACHE_DRAIN
#include "scope_mailbox.h"
#include "boot_horizontal_epoch_ipl3.inc"
#endif

__attribute__((noinline, noipa))
static void boot_budget_landing(void)
{
    volatile struct accu_ipl3_budget *const budget = BOOT_BUDGET;
    volatile struct accu_ipl3_divider *const divider = (void *)ACCU_IPL3_REFRESH_ADDRESS;
    volatile struct accu_ipl3_divider *const marks = (void *)ACCU_IPL3_DIVIDER_IMEM;
#ifdef ACCU64_BOOT_CACHE_DRAIN
    const volatile uint32_t *const selection =
        (void *)(0xb0001000u + ACCU_ROM_PAYLOAD_BYTES - ACCU_SCOPE_CONFIG_BYTES);
    const unsigned requested = selection[3];
    if (boot_reset_transfer_profile(requested))
        boot_local_horizontal_on_stack(requested, 2);
#endif
    const volatile uint32_t *const vi = (void *)0xa4400000;
    budget->vi_landing[0] = vi[0];
    budget->vi_landing[1] = vi[6];
    budget->vi_landing[2] = vi[7];
    budget->vi_landing[3] = vi[8];
    const bool preclear = accu_ipl3_preclear_profile(budget->profile);
    volatile struct accu_ipl3_preclear *const saved = (void *)ACCU_IPL3_PRECLEAR_ADDRESS;
    if (preclear) {
        for (unsigned i = 0; i < 4; ++i)
            saved->vi[1][i] = budget->vi_landing[i];
        saved->vi[1][4] = vi[9];
        saved->vi[1][5] = vi[10];
        saved->compare[2] = accu_ipl3_read_compare();
        saved->ri[2] = *(const volatile uint32_t *)0xa4700010;
    }
    if ((budget->vi_landing[0] & 3) || !divider->code || !(*SP_STATUS & 1)) {
        budget->flags |= ACCU_IPL3_DIVIDER_SETUP;
        return;
    }

    /* The copied images are in the reserved snapshot, beyond any
       payload DMA. Warm the full register sampler before the handoff. */
    extern const uint32_t bdl_marker_image[], bdl_marker_end[];
    for (unsigned offset = 0; offset < (bdl_marker_end - bdl_marker_image) * sizeof(uint32_t); offset += 32)
        asm volatile ("cache 0x14,0(%0)" :: "r"(ACCU_IPL3_BUDGET_CODE + offset) : "memory");
    for (unsigned offset = 0; offset < (preclear ? 96u : 64u); offset += 32)
        asm volatile ("cache 0x14,0(%0)" :: "r"(ACCU_IPL3_BUDGET_WAIT_CODE + offset) : "memory");
    void (*const wait)(volatile uint32_t *, unsigned, volatile uint32_t *) = (void *)ACCU_IPL3_BUDGET_WAIT_CODE;
    wait(budget->wait, accu_ipl3_budget_delay(budget->profile), saved->wait_landing);

    /* This is the diagnostic application handoff, before the first RI
       observer. The unchanged ELF entry records its own later stamp. */
    budget->landing = boot_budget_count();
    unsigned (*const sample)(volatile struct accu_ipl3_divider_marker *, volatile uint32_t *) =
        (void *)ACCU_IPL3_BUDGET_CODE;
    const unsigned count = sample(marks->markers, marks->anchor);
    budget->observed_end = boot_budget_count();
    divider->count = count;
    divider->anchor[0] = marks->anchor[0];
    divider->anchor[1] = marks->anchor[1];
    divider->anchor[2] = marks->anchor[2];
    divider->marker_end = marks->marker_end;
    for (unsigned i = 0; i < count; ++i) {
        const volatile uint32_t *const from = (const void *)&marks->markers[i];
        volatile uint32_t *const to = (void *)&divider->markers[i];
        for (unsigned word = 0; word < ACCU_IPL3_DIVIDER_STRIDE / sizeof *to; ++word)
            to[word] = from[word];
    }
#ifdef ACCU64_BOOT_CACHE_DRAIN
    /* Keep the original divider captures and SP DMA cleanup first. */
    if (boot_horizontal_profile(requested))
        boot_horizontal_capture(requested);
    else if (boot_local_horizontal_profile(requested) || boot_thermal_profile(requested) ||
             boot_pretrain_profile(requested))
        boot_local_horizontal_on_stack(requested, 1);
#endif
    budget->handoff = boot_budget_count();
}
