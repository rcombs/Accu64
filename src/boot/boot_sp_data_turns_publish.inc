#include "boot_sp_data_turns.h"
#include "boot_sp_absent_read.h"
#include <stddef.h>

_Static_assert(ACCU_IPL3_REFRESH_ADDRESS + sizeof(struct bst_factor_trace) <=
                   (0xa0000000u | (PROBE_BASE + BOOT_TLB_OFFSET)),
               "BST1 fits the reserved RDRAM refresh ledger");
_Static_assert(ACCU_IPL3_REFRESH_ADDRESS + sizeof(struct car_packet) <=
                   (0xa0000000u | (PROBE_BASE + BOOT_TLB_OFFSET)),
               "CAR1 fits the reserved RDRAM refresh ledger");

__attribute__((noipa, section(".accu_boot_refresh")))
static void boot_sp_absent_read_publish(unsigned profile)
{
    const volatile struct car_packet *const trace = (void *)BST_TRACE;
    const volatile uint32_t *const raw = (void *)BST_TRACE;
    volatile uint32_t *const saved = (void *)ACCU_IPL3_REFRESH_ADDRESS;
    saved[0] = 0;
    if (trace->magic != CAR_MAGIC || trace->profile != profile || trace->visits > CAR_ROWS)
        return;
    const unsigned words = (offsetof(struct car_packet, rows) + trace->visits * sizeof(struct car_row)) / 4;
    for (unsigned i = 1; i < words; ++i)
        saved[i] = raw[i];
    asm volatile ("sync" ::: "memory");
    saved[0] = CAR_MAGIC;
}

__attribute__((noipa, section(".accu_boot_refresh")))
static void boot_sp_data_turns_publish(unsigned profile)
{
    if (car_profile(profile)) {
        boot_sp_absent_read_publish(profile);
        return;
    }
    const volatile uint32_t *const raw = (void *)BST_TRACE;
    volatile uint32_t *const saved = (void *)ACCU_IPL3_REFRESH_ADDRESS;
    const volatile struct bst_factor_trace *const live = (void *)BST_TRACE;
    const volatile struct bst_packet *const trace = &live->packet;
    saved[0] = 0;
    if (trace->magic != BST_MAGIC || trace->profile != profile || trace->visits > bst_visits(profile))
        return;
    const unsigned words = (offsetof(struct bst_packet, rows) +
                            trace->visits * sizeof(struct bst_row)) / 4;
    for (unsigned i = 1; i < words; ++i)
        saved[i] = raw[i];
    if (bst_factor_profile(profile))
        for (unsigned i = 0; i < trace->visits; ++i)
            saved[words + i] = live->release[i];
    asm volatile ("sync" ::: "memory");
    saved[0] = BST_MAGIC;
}
