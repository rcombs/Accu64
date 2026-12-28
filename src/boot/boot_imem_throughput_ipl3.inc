/* Staged next to the opt-in RDK loader. The trace survives training in
   unused IMEM and is published before the normal IMEM zero-source DMA. */
#include "boot_imem_throughput.h"
#include "boot_count_phase.h"
#include "boot_imem_throughput_common.inc"
#include "boot_sp_data_turns_publish.inc"

_Static_assert(EIT_TRACE + sizeof(struct boot_imem_epoch) <= EIT_TARGET &&
               EIT_TARGET + EIT_IMAGE_BYTES <= EIT_EARLY_CALLER &&
               EIT_EARLY_CALLER + EIT_RUNNER_BYTES <= EIT_DATA &&
               EIT_DATA + 4 * EIT_DATA_WORDS <= 0xa4002000,
               "Early ledger, code and operands occupy disjoint IMEM ranges");
_Static_assert(EIT_SAVED >= (0xa0000000u | (PROBE_BASE + BOOT_CURRENT_OFFSET)) +
                   sizeof(struct accu_ipl3_current) &&
               EIT_SAVED + sizeof(struct boot_imem_epoch) <= (0xa0000000u | (PROBE_BASE + BOOT_TLB_OFFSET)),
               "Early ledger uses the profile-exclusive refresh slot");

__attribute__((noipa, section(".accu_boot_refresh")))
static bool boot_imem_early(unsigned profile, uint32_t selector_entry)
{
    if (!(eit_read(0xa4040010u) & 1u) || eit_read(0xa4040014u) || eit_read(0xa4040018u))
        return false;
    volatile struct boot_imem_epoch *const epoch = (void *)EIT_TRACE;
    eit_clear(epoch);
    epoch->profile = profile;
    epoch->first = ((const volatile struct accu_ipl3_count *)ACCU_IPL3_COUNT_ADDRESS)->first;
    epoch->selector_entry = selector_entry;
    eit_state(&epoch->before);
    if (!eit_idle(&epoch->before) || epoch->before.ri_select) {
        epoch->flags = EIT_BAD_CONTEXT;
        epoch->magic = EIT_MAGIC;
        return true;
    }

    extern const uint32_t eit_uncached[];
    volatile uint32_t *const caller = (void *)EIT_EARLY_CALLER;
    for (unsigned i = 0; i < EIT_RUNNER_BYTES / 4; ++i)
        caller[i] = eit_runner[i];
    __asm__ volatile("sync" ::: "memory");
    const eit_call call = (eit_call)(EIT_EARLY_CALLER + 4 * (eit_uncached - eit_runner));
    for (unsigned i = 0; i < EIT_VISITS; ++i) {
        volatile struct boot_imem_visit *const row = &epoch->rows[i];
        const unsigned order = profile == EIT_REVERSE ? EIT_VISITS - 1 - i : i;
        eit_prepare(row, order);
        row->ri[0] = eit_read(0xa4700010u);
        call(&row->stamp, row->requested);
        row->ri[1] = eit_read(0xa4700010u);
        eit_check(row);
        epoch->flags |= row->flags;
        ++epoch->visits;
    }

    eit_state(&epoch->after);
    if (!eit_same_context(epoch))
        epoch->flags |= EIT_BAD_CONTEXT;
    epoch->magic = EIT_MAGIC;
    return true;
}

__attribute__((noipa, section(".accu_boot_refresh")))
static void boot_imem_publish(unsigned profile)
{
    const volatile struct boot_imem_epoch *const trace = (void *)EIT_TRACE;
    volatile struct boot_imem_epoch *const saved = (void *)EIT_SAVED;
    saved->magic = 0;
    if (!(profile & EIT_REJECTED) && trace->magic == EIT_MAGIC && trace->profile == profile)
        eit_copy(saved, trace);
}
