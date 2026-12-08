#include <libdragon.h>
#include "packet.h"

static const uint32_t loaded_image[2] = {PROBE_ELF_A, PROBE_ELF_B};

static uint32_t cleared_window(uint32_t base)
{
    const volatile uint32_t *const page = (const volatile uint32_t *)(0xa0000000u | base);
    uint32_t any = 0;
    for (unsigned i = 0; i < PAGE_WORDS; ++i)
        any |= page[i];
    return any;
}

static _Alignas(16) struct boot_rdram_probe saved_probe ACCU_BOOT_PACKET;
void accu_boot_preclear_capture(void)
{
    volatile struct boot_rdram_probe *const report = PROBE_PACKET;
    if (get_memory_size() < PROBE_MIN_RDRAM ||
        report->magic != PROBE_MAGIC || report->version != PROBE_VERSION) {
        accu_boot_probe_unavailable(ACCU_BOOT_RDRAM);
        return;
    }

    report->runtime_memory_size = get_memory_size();
    report->runtime_flags = *(volatile const uint32_t *)0xa4000008;
    report->elf_address = PhysicalAddr(loaded_image);
    const volatile uint32_t *const image = UncachedAddr(loaded_image);
    report->elf_image[0] = image[0];
    report->elf_image[1] = image[1];

    const volatile uint32_t *const control = (const volatile uint32_t *)(0xa0000000u | PROBE_CONTROL);
    report->cleared_control[0] = control[0];
    report->cleared_control[1] = control[1];
    for (unsigned i = 0; i < PAGE_COUNT; ++i)
        report->pages[i].after_clear_or = cleared_window(report->pages[i].address);
    for (unsigned i = 0; i < SUMMARY_COUNT; ++i) {
        const uint32_t base = probe_summary_addresses[i] & ~(PAGE_WORDS * sizeof(uint32_t) - 1);
        report->summaries[i].after_clear_or = cleared_window(base);
    }
    if (report->runtime_memory_size >= PROBE_EXPANSION_RDRAM)
        for (unsigned i = 0; i < EXPANSION_COUNT; ++i)
            report->expansion[i].after_clear_or =
                cleared_window(EXPANSION_START + i * PAGE_WORDS * sizeof(uint32_t));

    for (unsigned i = 0; i < DONOR_COUNT; ++i) {
        const volatile uint32_t *const word =
            (const volatile uint32_t *)(0xa0000000u | probe_donor_addresses[i]);
        report->donor_cleared[i] = *word;
    }

    asm volatile ("sync" : : : "memory");
    report->ready = 1;
    asm volatile ("sync" : : : "memory");
    memcpy(&saved_probe, (const void *)report, sizeof saved_probe);
    unsigned failed = saved_probe.runtime_memory_size != saved_probe.memory_size ||
        saved_probe.runtime_flags != saved_probe.entry_flags ||
        saved_probe.cleared_control[0] || saved_probe.cleared_control[1];
    for (unsigned i = 0; i < PAGE_COUNT; ++i)
        failed |= saved_probe.pages[i].after_clear_or;
    for (unsigned i = 0; i < DONOR_COUNT; ++i)
        failed |= saved_probe.donor_cleared[i];
    for (unsigned i = 0; i < SUMMARY_COUNT; ++i)
        failed |= saved_probe.summaries[i].after_clear_or;
    if (saved_probe.runtime_memory_size >= PROBE_EXPANSION_RDRAM)
        for (unsigned i = 0; i < EXPANSION_COUNT; ++i)
            failed |= saved_probe.expansion[i].after_clear_or;
    accu_boot_probe_record(ACCU_BOOT_RDRAM, failed, &saved_probe, sizeof saved_probe);
}
