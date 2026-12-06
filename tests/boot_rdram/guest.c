#include <libdragon.h>
#include <usb.h>
#include "packet.h"

static const uint32_t loaded_image[2] = {PROBE_ELF_A, PROBE_ELF_B};

int main(void)
{
    volatile struct boot_rdram_probe *const report = PROBE_PACKET;
    if (get_memory_size() < PROBE_MIN_RDRAM ||
        report->magic != PROBE_MAGIC || report->version != PROBE_VERSION)
        return 1;

    report->runtime_memory_size = get_memory_size();
    report->runtime_flags = *(volatile const uint32_t *)0xa4000008;
    report->elf_address = PhysicalAddr(loaded_image);
    const volatile uint32_t *const image = UncachedAddr(loaded_image);
    report->elf_image[0] = image[0];
    report->elf_image[1] = image[1];

    const volatile uint32_t *const control = (const volatile uint32_t *)(0xa0000000u | PROBE_CONTROL);
    report->cleared_control[0] = control[0];
    report->cleared_control[1] = control[1];
    for (unsigned i = 0; i < PAGE_COUNT; ++i) {
        volatile struct probe_page *const page = &report->pages[i];
        const volatile uint32_t *const cleared = (const volatile uint32_t *)(0xa0000000u | page->address);
        uint32_t any = 0;
        for (unsigned j = 0; j < PAGE_WORDS; ++j)
            any |= cleared[j];
        page->after_clear_or = any;
    }

    for (unsigned i = 0; i < DONOR_COUNT; ++i) {
        const volatile uint32_t *const word =
            (const volatile uint32_t *)(0xa0000000u | probe_donor_addresses[i]);
        report->donor_cleared[i] = *word;
    }

    asm volatile ("sync" : : : "memory");
    report->ready = 1;
    asm volatile ("sync" : : : "memory");
    if (usb_initialize())
        usb_write(DATATYPE_RAWBINARY, (const void *)report, sizeof *report);
    for (;;) {}
}
