#include <rdk.h>
#include "packet.h"
#include "tlb_packet.h"

static const uint32_t loaded_image[2] = {PROBE_ELF_A, PROBE_ELF_B};

_Static_assert(sizeof(struct accu_ipl3_current) == 96, "CRT1 boot capture layout");
_Static_assert(sizeof(struct boot_rdram_probe) <= BOOT_CURRENT_OFFSET &&
               BOOT_CURRENT_OFFSET + sizeof(struct accu_ipl3_current) <= BOOT_TLB_OFFSET,
               "CRT1 must fit between the preclear and TLB boot reports");

static _Alignas(16) struct accu_ipl3_current saved_current ACCU_BOOT_PACKET;

const void *accu_boot_current_data(unsigned id, size_t *bytes)
{
    (void)id;
    if (saved_current.magic != ACCU_IPL3_CURRENT_MAGIC)
        return NULL;
    *bytes = sizeof saved_current;
    return &saved_current;
}

static bool valid_survival(unsigned bits, bool present)
{
    return present ? bits < 80 : bits == ACCU_IPL3_CURRENT_MISSING;
}

/* Decode the two search histories saved at boot. A manual search can stop before
 * trial 64 only after all 80 bits survive. Earlier attempts must fall short, and
 * history slots preceding the first attempt must carry the missing marker. */
static bool valid_trial(const struct accu_ipl3_current_trial *trial, uint32_t command)
{
    const unsigned manual = trial->manual >> 24;
    const unsigned older = (trial->manual >> 16) & 0xff;
    const unsigned previous = (trial->manual >> 8) & 0xff;
    const unsigned last = trial->manual & 0xff;
    const unsigned auto_count = trial->automatic >> 24;
    const unsigned prior = (trial->automatic >> 16) & 0xff;
    const unsigned terminal = (trial->automatic >> 8) & 0xff;

    const unsigned winner = trial->automatic & 0xff;
    const unsigned flags = trial->result & 0xff;
    const bool full = flags & ACCU_IPL3_MANUAL_FULL;
    const bool crossed = flags & ACCU_IPL3_AUTO_CROSSED;
    if (!manual || manual > 64 || last > 80 || full != (last == 80) || (!full && manual != 64) ||
        !valid_survival(older, manual > 2) || !valid_survival(previous, manual > 1) ||
        !auto_count || auto_count > 64 || !winner || winner >= auto_count || !trial->target ||
        terminal > 63 || crossed != ((int)terminal > trial->target) || (!crossed && auto_count != 64) ||
        (auto_count > 1 ? prior > 63 || (int)prior > trial->target : prior != ACCU_IPL3_CURRENT_MISSING) ||
        (trial->result >> 24) != 1 || ((trial->result >> 8) & 0xffff) > 63 ||
        flags & ~(ACCU_IPL3_MANUAL_FULL | ACCU_IPL3_AUTO_CROSSED))
        return false;

    /* Decode the actual final MODE command retained for #1357. The SDK
     * reverses the six current bits before writing the split fields. */
    const uint32_t mode = __builtin_bswap32(command);
    const unsigned cc = ((mode >> 30) & 1) | ((mode >> 21) & 2) | ((mode >> 12) & 4) |
                        ((mode >> 28) & 8) | ((mode >> 19) & 16) | ((mode >> 10) & 32);
    return (mode & 0x3f3f3fffu) == 0xc6 && (cc ^ 63) == winner;
}

void accu_boot_current_test(struct accu_result *result)
{
    const struct accu_ipl3_current *const p = &saved_current;
    if (p->magic != ACCU_IPL3_CURRENT_MAGIC || p->initial_ri_select) {
        accu_skip(result, ACCU_SKIP_BOOT_FIXTURE);
        return;
    }
    const unsigned mapped = get_memory_size() >> 21;
    if ((mapped != 2 && mapped != 4) || p->memory_size != get_memory_size() ||
        p->installed != ((1u << mapped) - 1u)) {
        accu_exact(result, 1u << ACCU_IPL3_CURRENT_SLOTS, 0);
        return;
    }

    unsigned failed = 0;
    for (unsigned slot = 0; slot < ACCU_IPL3_CURRENT_SLOTS; ++slot) {
        const struct accu_ipl3_current_trial *const trial = &p->trials[slot];
        const bool valid = slot < mapped ? valid_trial(trial, p->command[slot]) :
            !(trial->manual || trial->target || trial->automatic || trial->result || p->command[slot]);
        if (!valid)
            failed |= 1u << slot;
    }
    accu_exact(result, failed, 0);
}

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
    if (get_memory_size() < PROBE_MIN_RDRAM) {
        accu_boot_probe_unavailable(ACCU_BOOT_RDRAM);
        return;
    }

    /* Calibration is published independently of the optional page snapshot. */
    memcpy(&saved_current, (const void *)BOOT_CURRENT_PACKET, sizeof saved_current);
    if (report->magic != PROBE_MAGIC || report->version != PROBE_VERSION) {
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
