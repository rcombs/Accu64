#include "accu64.h"

#include <n64sys.h>
#include <cop0.h>
#include <rsp.h>
#include <stdint.h>

enum boot_word {
#define BOOT_WORD(slot, name, operation, address) boot_word_##name = slot,
#include "boot_fields.inc"
#undef BOOT_WORD
};

/* A nonzero reserve word keeps this storage in a loaded ELF segment. */
_Alignas(32) volatile uint32_t accu_boot_entry_words[ACCU_BOOT_ENTRY_WORDS + 1] = {
    [ACCU_BOOT_ENTRY_WORDS] = 0xacc00000,
};
volatile uint32_t accu_boot_bss_bits = UINT32_MAX;
uint32_t accu_boot_flashcart = UINT32_MAX;

enum {
    no_entry_snapshot = 1,
    no_runtime_snapshot = 2,
    runtime_stamp = 0x4d41494e,
    initialization_cookie = 0x1b37c9f2,
    constructor_cookie = 0x78ba2e16,
};

static volatile uint32_t initialized_word = initialization_cookie;
static volatile uint32_t empty_words[8];
static volatile uint32_t constructed_word;

static void __attribute__((constructor)) mark_constructor(void)
{
    constructed_word = constructor_cookie;
}

struct runtime_snapshot {
    uint32_t count_begin;
    uint32_t cp0_badvaddr;
    uint32_t cp0_status;
    uint32_t cp0_cause;
    uint32_t mi_intr;
    uint32_t mi_mask;
    uint32_t dpc_status;
    uint32_t vi_control;
    uint32_t vi_current;
    uint32_t count_end;
    uint32_t memsize;
    uint32_t tv_type;
    uint32_t reset_type;
    uint32_t stamp;
};

static struct runtime_snapshot runtime;

static uint32_t read_register(uintptr_t address)
{
    return *(volatile const uint32_t *)address;
}

void accu_boot_capture_runtime(void)
{
    runtime.count_begin = C0_COUNT();
    runtime.cp0_badvaddr = C0_BADVADDR();
    runtime.cp0_status = C0_STATUS();
    runtime.cp0_cause = C0_CAUSE();
    runtime.mi_intr = read_register(0xa4300008);
    runtime.mi_mask = read_register(0xa430000c);
    runtime.dpc_status = read_register(0xa410000c);
    runtime.vi_control = read_register(0xa4400000);
    runtime.vi_current = read_register(0xa4400010);
    runtime.count_end = C0_COUNT();

    runtime.memsize = (uint32_t)get_memory_size();
    runtime.tv_type = (uint32_t)get_tv_type();
    runtime.reset_type = (uint32_t)sys_reset_type();
    runtime.stamp = runtime_stamp;
}

static const volatile uint32_t *entry_words(void)
{
    return UncachedAddr(accu_boot_entry_words);
}

static bool entry_snapshot_available(void)
{
    return entry_words()[ACCU_BOOT_ENTRY_WORDS] == ACCU_BOOT_ENTRY_STAMP;
}

static void test_entry_stamp(struct accu_result *result)
{
    accu_exact(result, entry_words()[ACCU_BOOT_ENTRY_WORDS], ACCU_BOOT_ENTRY_STAMP);
}

/* Share the result path across the raw entry observations. */
static __attribute__((noinline)) void observe_entry_register(struct accu_result *result, unsigned slot)
{
    if (entry_snapshot_available())
        accu_observe(result, entry_words()[slot]);
    else
        accu_skip(result, no_entry_snapshot);
}

#define BOOT_WORD(slot, name, operation, address) \
    static void test_entry_##name(struct accu_result *result) \
    { \
        observe_entry_register(result, slot); \
    }
#include "boot_fields.inc"
#undef BOOT_WORD

/* A reset-style launch leaves the VI pixel format disabled. The X7 menu
 * can hand off with 16-bit scanout enabled while its picture is black.
 * ID 119 provides the complete register for tracing the inherited timing. */
static void test_entry_video_off(struct accu_result *result)
{
    if (entry_snapshot_available())
        accu_exact(result, entry_words()[boot_word_vi_control] & 3, 0);
    else
        accu_skip(result, no_entry_snapshot);
}

enum {
    CP0_STATUS_KSU = 0x18, CP0_K0_MASK = 7,
    MI_INTERRUPT_MASK = 0x3f,
    DPC_QUEUE_AND_DMA = 0x740,
    PI_BUSY_OR_ERROR = 7, SI_BUSY_OR_ERROR = 0xb,
    RI_REFRESH_ENABLE = 1u << 17,
};

/* The raw entry rows retain the other bits for diagnosis. */
#define ENTRY_REGISTER_CHECKS(X) \
    X(186, cp0_status, "cp0-kernel-interrupts-off", \
      CP0_STATUS_KSU | C0_STATUS_ERL | C0_STATUS_EXL | C0_STATUS_IE, 0) \
    X(187, cp0_config, "cp0-kseg0-cacheable", CP0_K0_MASK, 3) \
    X(188, mi_mask, "mi-interrupts-masked", MI_INTERRUPT_MASK, 0) \
    X(189, sp_status, "sp-halted-dma-idle", SP_STATUS_HALTED | SP_STATUS_DMA_BUSY | SP_STATUS_DMA_FULL, SP_STATUS_HALTED) \
    X(190, dpc_status, "dpc-queue-idle", DPC_QUEUE_AND_DMA, 0) \
    X(191, ai_status, "ai-dma-idle", 0xc0000000u, 0) \
    X(192, pi_status, "pi-idle", PI_BUSY_OR_ERROR, 0) \
    X(193, si_status, "si-idle", SI_BUSY_OR_ERROR, 0) \
    X(194, ri_refresh, "ri-refresh-enabled", RI_REFRESH_ENABLE, RI_REFRESH_ENABLE)

static __attribute__((noinline)) void check_entry_register(struct accu_result *result, unsigned slot,
                                                           uint32_t mask, uint32_t expected)
{
    if (entry_snapshot_available())
        accu_exact(result, entry_words()[slot] & mask, expected);
    else
        accu_skip(result, no_entry_snapshot);
}

#define ENTRY_REGISTER_CHECK(id, field, name, mask, expected) \
    static void check_entry_##field(struct accu_result *result) \
    { \
        check_entry_register(result, boot_word_##field, mask, expected); \
    }
ENTRY_REGISTER_CHECKS(ENTRY_REGISTER_CHECK)
#undef ENTRY_REGISTER_CHECK

static void test_runtime_stamp(struct accu_result *result)
{
    accu_exact(result, runtime.stamp, runtime_stamp);
}

#define RUNTIME_OBSERVATIONS(X)            \
    /* Start of the main MMIO scan, after libdragon's constructors. */ \
    X(151, count_begin) \
    /* Compare the entry Status with the SDK's startup CPU mode. */ \
    X(152, cp0_status) \
    /* CPU pending state at main, after any startup interrupt activity. */ \
    X(153, cp0_cause) \
    /* Latched device sources by the time main begins. */ \
    X(154, mi_intr) \
    /* Mask established by the SDK before Accu64 initializes its devices. */ \
    X(155, mi_mask) \
    /* Compare entry and main for command and pipe activity during startup. */ \
    X(156, dpc_status) \
    /* Main's inherited VI mode before Accu64 configures display. */ \
    X(157, vi_control) \
    /* Sampled beam and field phase after the constructors. */ \
    X(158, vi_current) \
    /* End of the main register scan. Subtract count_begin modulo 2^32. */ \
    X(159, count_end) \
    /* Memory size returned by libdragon from the loader's published flag. */ \
    X(160, memsize) \
    /* SDK's imported TV flag, useful when matching regional timing modes. */ \
    X(161, tv_type) \
    /* SDK's imported reset flag. Pair it with the recorded launch method. */ \
    X(162, reset_type) \
    X(170, cp0_badvaddr)

#define RUNTIME_WORD(id, name)                                            \
    static void test_runtime_##name(struct accu_result *result)           \
    {                                                                    \
        if (runtime.stamp == runtime_stamp)                               \
            accu_observe(result, runtime.name);                           \
        else                                                             \
            accu_skip(result, no_runtime_snapshot);                      \
    }
RUNTIME_OBSERVATIONS(RUNTIME_WORD)
#undef RUNTIME_WORD

static void test_initialized_data(struct accu_result *result)
{
    accu_exact(result, initialized_word, initialization_cookie);
}

static void test_zero_bss(struct accu_result *result)
{
    uint32_t nonzero = 0;
    for (unsigned i = 0; i < sizeof(empty_words) / sizeof(empty_words[0]); ++i)
        nonzero |= empty_words[i];
    accu_exact(result, nonzero, 0);
}

static void test_entry_bss(struct accu_result *result)
{
    if (entry_snapshot_available())
        accu_exact(result, *(volatile const uint32_t *)UncachedAddr(&accu_boot_bss_bits), 0);
    else
        accu_skip(result, no_entry_snapshot);
}

static void test_constructor(struct accu_result *result)
{
    accu_exact(result, constructed_word, constructor_cookie);
}

static bool metadata_available(struct accu_result *result)
{
    if (!entry_snapshot_available()) {
        accu_skip(result, no_entry_snapshot);
        return false;
    }
    if (runtime.stamp != runtime_stamp) {
        accu_skip(result, no_runtime_snapshot);
        return false;
    }
    return true;
}

static void test_memsize_handoff(struct accu_result *result)
{
    if (metadata_available(result))
        accu_exact(result, runtime.memsize, entry_words()[boot_word_flags_memsize]);
}

static void test_tv_type_handoff(struct accu_result *result)
{
    if (metadata_available(result))
        accu_exact(result, runtime.tv_type, (entry_words()[boot_word_flags_metadata] >> 16) & 0xff);
}

static void test_reset_type_handoff(struct accu_result *result)
{
    if (metadata_available(result))
        accu_exact(result, runtime.reset_type, (entry_words()[boot_word_flags_metadata] >> 8) & 0xff);
}

static void observe_boot_flashcart(struct accu_result *result)
{
    accu_observe(result, accu_boot_flashcart);
}

ACCU_TEST_TABLE(accu_boot_tests) = {
    /* A missing marker can indicate a fixed loader jump that bypasses ELF e_entry. */
    {100, "boot.entry.stamp", test_entry_stamp},
#define BOOT_WORD(slot, name, operation, address) ACCU_OBSERVATION(101 + slot, "boot.entry." #name, test_entry_##name),
#include "boot_fields.inc"
#undef BOOT_WORD
    {139, "boot.entry.vi-format-off", test_entry_video_off},
    ACCU_OBSERVATION(183, "boot.entry.inherited-vi-v-sync", test_entry_vi_v_sync),
    ACCU_OBSERVATION(184, "boot.entry.inherited-vi-h-sync", test_entry_vi_h_sync),
    ACCU_OBSERVATION(185, "boot.entry.inherited-vi-leap", test_entry_vi_leap),
#define ENTRY_REGISTER_TEST(id, field, name, mask, expected) {id, "boot.entry." name, check_entry_##field},
    ENTRY_REGISTER_CHECKS(ENTRY_REGISTER_TEST)
#undef ENTRY_REGISTER_TEST
    {169, "boot.entry.bss", test_entry_bss},
    /* Confirms that the first main call captured state before Accu64's setup. */
    {150, "boot.main.stamp", test_runtime_stamp},
#define RUNTIME_WORD(id, name) ACCU_OBSERVATION(id, "boot.main." #name, test_runtime_##name),
    RUNTIME_OBSERVATIONS(RUNTIME_WORD)
#undef RUNTIME_WORD
    /* Checks that the ELF loader copied the initialized data word. */
    {163, "boot.main.data", test_initialized_data},
    /* Nonzero sampled BSS words indicate incomplete startup zeroing. */
    {164, "boot.main.bss", test_zero_bss},
    /* Checks that startup dispatched the registered constructor before main. */
    {165, "boot.main.constructor", test_constructor},
    /* Checks the complete memory-size word across the DMEM-to-runtime handoff. */
    {166, "boot.handoff.memsize", test_memsize_handoff},
    /* Checks that startup imported the TV byte from the correct big-endian lane. */
    {167, "boot.handoff.tv_type", test_tv_type_handoff},
    /* Checks the reset flag import independently of the host's reset mechanism. */
    {168, "boot.handoff.reset_type", test_reset_type_handoff},
    ACCU_OBSERVATION(ACCU_BOOT_FLASHCART_ID, "boot.flashcart", observe_boot_flashcart),
    {0},
};
