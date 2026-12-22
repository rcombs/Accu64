#include "probe_capture.h"
#include "rdram_fixtures.h"
#include "test_policy.h"

#include <rdk.h>

enum {
    ID = 2405, MAGIC = 0x524c5231, /* RLR1 */
    RI_LATENCY = 0xa4700014u, MI_VERSION_PORT = 0xa4300004u, PI_DOM1_LAT = 0xa4600014u,
    LATENCY_MASK = 0xf,
};
enum {
#define BOOT_WORD(slot, name, operation, address) ENTRY_##name = slot,
#include "boot/boot_fields.inc"
#undef BOOT_WORD
};

struct sample {
    uint32_t predecessor, previous, before, word, after;
};
struct ri_state {
    uint32_t mode, config, select, refresh;
};
struct packet {
    uint32_t magic, version, count, entry_stamp, entry_begin, entry_end, entry_metadata;
    uint32_t entry_mode, entry_select, entry_refresh, mi_version, reset_type, tv_type, memsize;
    struct ri_state before, after;
    struct sample samples[4];
};

#define PACKET (*(struct packet *)ACCU_SCRATCH(probe_packet))
_Static_assert(sizeof(struct packet) == 168, "RI latency read packet layout");
extern volatile uint32_t accu_boot_entry_words[];

static uint32_t reg(uint32_t address)
{
    return *(volatile const uint32_t *)(uintptr_t)address;
}

static struct ri_state state(void)
{
    return (struct ri_state){reg(0xa4700000u), reg(0xa4700004u), reg(0xa470000cu), reg(0xa4700010u)};
}

static __attribute__((noinline)) void read_latency(struct sample *sample, uint32_t predecessor)
{
    uint32_t previous, before, word, after;
    /* The only intervening instruction between the two MMIO reads is MFC0.
     * The patent's RI register 1060 describes DMA latency and overlap. The
     * published nibble is graded separately from all upper readback bits. */
    __asm__ volatile(".set push\n\t.set noreorder\n\t"
                     "lw %[previous],0(%[port])\n\tmfc0 %[before],$9\n\t"
                     "lw %[word],0(%[latency])\n\tmfc0 %[after],$9\n\t.set pop"
        : [previous] "=&r"(previous), [before] "=&r"(before), [word] "=&r"(word), [after] "=&r"(after)
        : [port] "r"(predecessor), [latency] "r"(RI_LATENCY) : "memory");
    *sample = (struct sample){predecessor, previous, before, word, after};
}

/* Separate the latency bits retained by the register from the time the CPU spends
 * accessing it. These are independent observations. */
static void check_latency(struct accu_result *result)
{
    const volatile uint32_t *const entry = UncachedAddr(accu_boot_entry_words);
    PACKET = (struct packet){
        .magic = MAGIC, .version = 1, .count = 4, .entry_stamp = entry[ACCU_BOOT_ENTRY_WORDS],
        .entry_begin = entry[ENTRY_count_begin], .entry_end = entry[ENTRY_count_end],
        .entry_metadata = entry[ENTRY_flags_metadata], .entry_mode = entry[ENTRY_ri_mode],
        .entry_select = entry[ENTRY_ri_select], .entry_refresh = entry[ENTRY_ri_refresh],
        .mi_version = reg(MI_VERSION_PORT), .reset_type = sys_reset_type(),
        .tv_type = get_tv_type(), .memsize = get_memory_size(),
    };
    PACKET.before = state();

    const uint32_t status = C0_STATUS();
    C0_WRITE_STATUS(status & ~1u);
    read_latency(&PACKET.samples[0], MI_VERSION_PORT);
    read_latency(&PACKET.samples[1], PI_DOM1_LAT);
    read_latency(&PACKET.samples[2], PI_DOM1_LAT);
    read_latency(&PACKET.samples[3], MI_VERSION_PORT);
    C0_WRITE_STATUS(status);
    PACKET.after = state();

    unsigned mismatches = 0;
    for (unsigned i = 0; i < PACKET.count; ++i)
        if ((PACKET.samples[i].word & LATENCY_MASK) != LATENCY_MASK)
            mismatches |= 1u << i;
    if (PACKET.samples[0].previous != PACKET.samples[3].previous ||
        PACKET.samples[1].previous != PACKET.samples[2].previous ||
        PACKET.samples[0].previous == PACKET.samples[1].previous)
        mismatches |= 1u << 4;
    accu_exact(result, mismatches, 0);

    accu_probe_capture(ID, &PACKET, sizeof PACKET);
}

ACCU_TEST_TABLE(accu_ri_latency_tests) = {
    {ID, "ri.latency-readback", check_latency},
    {0},
};
