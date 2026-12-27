/* Included by the staged RDK Stage 1, before its first memory clear. */
#include "boot_rdram_packet.h"
#include "tlb_capture.inc"

_Static_assert((0xa0000000u | (PROBE_BASE + BOOT_CURRENT_OFFSET)) +
                   sizeof(struct accu_ipl3_current) <= ACCU_IPL3_REFRESH_ADDRESS &&
               ACCU_IPL3_REFRESH_ADDRESS + sizeof(struct accu_ipl3_refresh) <=
                   (0xa0000000u | (PROBE_BASE + BOOT_TLB_OFFSET)),
               "Refresh ledger must fit between the current calibration and TLB ledgers");
_Static_assert(sizeof(struct accu_ipl3_auto) <= sizeof(struct accu_ipl3_refresh),
               "Automatic calibration scope shares the preserved refresh ledger slot");
_Static_assert(ACCU_IPL3_BUDGET_ADDRESS >= (0xa0000000u | PROBE_BASE) &&
               ACCU_IPL3_BUDGET_WAIT_CODE + 64 - 0x20000000u <= ACCU_IPL3_DIVIDER_CURRENT_ADDRESS,
               "The diagnostic budget reuses the page snapshot area");
_Static_assert((0xa0000000u | PROBE_BASE) + sizeof(struct boot_rdram_probe) <=
                   ACCU_IPL3_DIVIDER_CURRENT_ADDRESS &&
               ACCU_IPL3_DIVIDER_CURRENT_ADDRESS + sizeof(struct accu_ipl3_divider_current) <=
                   (0xa0000000u | (PROBE_BASE + BOOT_CURRENT_OFFSET)),
               "Automatic paths fit between the RDRAM and CRT1 records");
_Static_assert((0xa0000000u | (PROBE_BASE + BOOT_TLB_OFFSET)) + sizeof(struct boot_tlb_probe) <=
                   ACCU_IPL3_DIVIDER_MANUAL_ADDRESS &&
               ACCU_IPL3_DIVIDER_MANUAL_ADDRESS + sizeof(struct accu_ipl3_divider_manual) <=
                   (0xa0000000u | (PROBE_BASE + PROBE_RESERVED)),
               "Manual paths fit after the TLB ledger in the existing preserved snapshot");

static void postpone_bank_clear(int chip_id, bool last)
{
    (void)chip_id;
    (void)last;
}

static uint32_t probe_count(void)
{
    uint32_t count;
    asm volatile ("sync; mfc0 %0,$9" : "=r"(count) : : "memory");
    return count;
}

/* Inlined into the mapped Stage 1 capture section, including the KSEG1 loads. */
static inline __attribute__((always_inline)) void capture_page(
    volatile struct probe_page *page, uint32_t address)
{
    const volatile uint32_t *const source = (const volatile uint32_t *)(0xa0000000u | address);
    page->address = address;
    page->count_before = probe_count();
    for (unsigned i = 0; i < PAGE_WORDS; ++i)
        page->words[i] = source[i];
    page->count_after = probe_count();
}

static inline __attribute__((always_inline)) void capture_boot_current(
    unsigned size, uint32_t ri_in, const volatile struct accu_ipl3_current_trial *trials)
{
    const volatile struct accu_ipl3_mode *const mode = (void *)ACCU_IPL3_MODE_ADDRESS;
    volatile struct accu_ipl3_current *const current = BOOT_CURRENT_PACKET;
    const uint32_t installed = ri_in == 0 && mode->magic == ACCU_IPL3_MODE_MAGIC ? mode->installed : 0;
    current->initial_ri_select = ri_in;
    current->memory_size = size;
    current->installed = installed;
    for (unsigned slot = 0; slot < ACCU_IPL3_CURRENT_SLOTS; ++slot) {
        const bool mapped = installed & (1u << slot);
        current->trials[slot].manual = mapped ? trials[slot].manual : 0;
        current->trials[slot].target = mapped ? trials[slot].target : 0;
        current->trials[slot].automatic = mapped ? trials[slot].automatic : 0;
        current->trials[slot].result = mapped ? trials[slot].result : 0;
        current->command[slot] = mapped ? mode->command[slot] : 0;
    }
    current->magic = ACCU_IPL3_CURRENT_MAGIC;
}

__attribute__((noinline, far, section(".accu_rdram_capture")))
static void capture_boot_rdram(int size, uint32_t ri_in, uint32_t count, uint32_t flags,
                               const volatile struct accu_ipl3_current_trial *trials)
{
    static const uint32_t addresses[PAGE_COUNT] = {0x00181000, 0x00367000, 0x0036a000, 0x0036c000};
    volatile struct boot_rdram_probe *const report = PROBE_PACKET;
    report->ready = 0;
    report->ri_in = ri_in;
    report->entry_count = count;
    report->entry_flags = flags;
    report->ri_ready = *RI_SELECT;
    report->memory_size = size;

    /* Read Expansion Pak contents first. A base-memory boot never accesses those addresses. */
    for (unsigned i = 0; i < EXPANSION_COUNT; ++i) {
        volatile struct probe_page *const page = &report->expansion[i];
        if (size >= PROBE_EXPANSION_RDRAM) {
            capture_page(page, EXPANSION_START + i * PAGE_WORDS * sizeof(uint32_t));
        } else {
            page->address = 0;
            page->count_before = 0;
            page->count_after = 0;
            page->after_clear_or = 0;
            for (unsigned j = 0; j < PAGE_WORDS; ++j)
                page->words[j] = 0;
        }
    }

    report->donor_count_before = probe_count();
    for (unsigned i = 0; i < DONOR_COUNT; ++i) {
        const volatile uint32_t *const word =
            (const volatile uint32_t *)(0xa0000000u | probe_donor_addresses[i]);
        report->donor_words[i] = *word;
    }
    report->donor_count_after = probe_count();
    for (unsigned i = 0; i < PAGE_COUNT; ++i)
        capture_page(&report->pages[i], addresses[i]);

    for (unsigned i = 0; i < SUMMARY_COUNT; ++i) {
        volatile struct probe_page_summary *const summary = &report->summaries[i];
        const uint32_t address = probe_summary_addresses[i];
        const uint32_t base = address & ~(PAGE_WORDS * sizeof(uint32_t) - 1);
        const unsigned target = (address - base) / sizeof(uint32_t);
        const volatile uint32_t *const src = (const volatile uint32_t *)(0xa0000000u | base);
        uint32_t word = 0, nonzero = 0;
        summary->address = address;
        summary->count_before = probe_count();
        for (unsigned j = 0; j < PAGE_WORDS; ++j) {
            const uint32_t value = src[j];
            nonzero += ((value >> 16) != 0) + ((value & 0xffffu) != 0);
            if (j == target)
                word = value;
        }
        summary->count_after = probe_count();
        summary->word = word;
        summary->nonzero_halfwords = nonzero;
    }

    /* Independently check the trampoline's DMEM load and a disjoint RDRAM write/read. */
    const volatile uint32_t *const loaded = (const volatile uint32_t *)banner;
    report->stage1_image[0] = loaded[0];
    report->stage1_image[1] = loaded[1];
    volatile uint32_t *const control = (volatile uint32_t *)(0xa0000000u | PROBE_CONTROL);
    control[0] = PROBE_TAG_A;
    control[1] = PROBE_TAG_B;
    asm volatile ("sync" : : : "memory");
    report->initialized[0] = control[0];
    report->initialized[1] = control[1];
    report->version = PROBE_VERSION;
    report->magic = PROBE_MAGIC;
    asm volatile ("sync" : : : "memory");
    capture_boot_tlb(ri_in, flags);

    /* Collect from the Stage 1 stack after calibration and memory mapping. */
    capture_boot_current(size, ri_in, trials);
}
