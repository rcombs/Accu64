#include "test_policy.h"
#include "accu64.h"
#include "cpu_identity.h"
#include "probe_capture.h"
#include "report.h"
#include "rdram_fixtures.h"
#include "../../tests/boot_rdram/packet.h"
#include "../../tests/boot_rdram/tlb_packet.h"

#include <n64sys.h>
#include <cop0.h>
#include <rsp.h>
#include <stdint.h>
#include <string.h>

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

/* boot_entry.S expands boot_fields.inc to save the incoming registers before
 * _start can change them. BOOT_WORD below expands the same slots into readers.
 * The stamp is an exact check. Its absence invalidates the snapshot, so the
 * individual register rows skip instead of reporting uninitialized words. */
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
    /* Start of the main MMIO scan, after RDK's constructors. */ \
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
    /* Memory size returned by RDK from the loader's published flag. */ \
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

/* Compare what the loader left for the program with what the runtime reports.
 * Reading both values after initialization would lose the handoff this row is
 * meant to check. */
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

static void observe_prid(struct accu_result *result)
{
    accu_observe(result, accu_cpu_prid());
}

static void observe_fcr0(struct accu_result *result)
{
    accu_observe(result, accu_cpu_fcr0());
}

enum { BOOT_TLB_ZERO_ID = 173 };

static unsigned boot_tlb_zero_matches(const struct boot_tlb_probe *probe, unsigned asid)
{
    unsigned matches = 0;
    for (unsigned i = 0; i < BOOT_TLB_ENTRIES; ++i) {
        const struct boot_tlb_entry *const e = &probe->entries[i];
        /* VR4300 UM §5.4.11 and TLBP. VPN2 and ASID/G select the
           entry. EntryLo.V controls accesses through a matching entry. */
        if (!(e->hi_upper & 0xc00000ffu) && !(e->hi_lower & ~(e->mask | 0x1fffu)) &&
            ((e->hi_lower & 0xff) == asid || (e->lo0 & e->lo1 & 1)))
            ++matches;
    }
    return matches;
}

static void test_boot_tlb_zero(struct accu_result *result)
{
    const struct accu_saved_trace *const saved = accu_saved_trace_find(BOOT_TLB_ZERO_ID, 0, false);
    struct boot_tlb_probe *const probe = (void *)ACCU_SCRATCH(probe_packet);
    const bool retained = saved && saved->raw_id == BOOT_TLB_ZERO_ID && saved->bytes == sizeof(*probe);
    /* The archive stores bytes, which do not have the report's alignment. */
    memcpy(probe, retained ? saved->data : (const void *)BOOT_TLB_PACKET, sizeof(*probe));
    accu_probe_capture(BOOT_TLB_ZERO_ID, probe, sizeof(*probe));
    if (probe->tag != BOOT_TLB_MAGIC || probe->version != BOOT_TLB_VERSION ||
        probe->complete != BOOT_TLB_ENTRIES) {
        accu_exact(result, 1, 0);
        return;
    }
    if (!retained) {
        /* The first normal or targeted evaluation precedes tests that
           reuse the temporary loader area for their own RDRAM fixtures. */
        struct accu_saved_trace *const copy = accu_saved_trace_reserve(BOOT_TLB_ZERO_ID, sizeof(*probe), true);
        if (!copy) {
            accu_exact(result, 8, 0);
            return;
        }
        memcpy(copy->data, probe, sizeof(*probe));
        copy->raw_id = BOOT_TLB_ZERO_ID;
        copy->kind = ACCU_OBSERVED;
        copy->crc = accu_report_crc32(copy->data, sizeof(*probe));
    }

    const unsigned misses = ((probe->original_asid_index >> 31) << 1) | (probe->zero_asid_index >> 31);
    if (memcmp(&probe->initial, &probe->restored, sizeof(probe->initial))) {
        accu_exact(result, 2, 0);
        return;
    }
    if (probe->initial_ri_select || sys_reset_type() != RESET_COLD || get_tv_type() != TV_NTSC) {
        accu_observe(result, misses);
        return;
    }

    const unsigned asid = probe->initial.entry.hi_lower & 0xff;
    const unsigned matches = boot_tlb_zero_matches(probe, asid) | boot_tlb_zero_matches(probe, 0);
    accu_exact(result, (matches ? 4u : 0u) | misses, 3);
}

const struct accu_test_service service_100 = {
    .order = 1, .early = accu_boot_capture_runtime
};

const struct accu_test_meta accu_meta_100 = {
    .service = &service_100
};

ACCU_TEST_TABLE(accu_boot_tests) = {
    {100, "boot.entry.stamp", test_entry_stamp, .meta = &accu_meta_100},
    {101 + 0, "boot.entry." "count_begin", test_entry_count_begin, 1, },
    {101 + 39, "boot.entry." "cp0_badvaddr", test_entry_cp0_badvaddr, 1, },
    {101 + 1, "boot.entry." "cp0_status", test_entry_cp0_status, 1, },
    {101 + 2, "boot.entry." "cp0_cause", test_entry_cp0_cause, 1, },
    {101 + 3, "boot.entry." "cp0_config", test_entry_cp0_config, 1, },
    {101 + 4, "boot.entry." "sp", test_entry_sp, 1, },
    {101 + 5, "boot.entry." "ra", test_entry_ra, 1, },
    {101 + 6, "boot.entry." "flags_memsize", test_entry_flags_memsize, 1, },
    {101 + 7, "boot.entry." "flags_metadata", test_entry_flags_metadata, 1, },
    {101 + 8, "boot.entry." "mi_intr", test_entry_mi_intr, 1, },
    {101 + 9, "boot.entry." "mi_mask", test_entry_mi_mask, 1, },
    {101 + 10, "boot.entry." "sp_status", test_entry_sp_status, 1, },
    {101 + 11, "boot.entry." "sp_dma_full", test_entry_sp_dma_full, 1, },
    {101 + 12, "boot.entry." "sp_dma_busy", test_entry_sp_dma_busy, 1, },
    {101 + 13, "boot.entry." "sp_pc", test_entry_sp_pc, 1, },
    {101 + 14, "boot.entry." "dpc_start", test_entry_dpc_start, 1, },
    {101 + 15, "boot.entry." "dpc_end", test_entry_dpc_end, 1, },
    {101 + 16, "boot.entry." "dpc_current", test_entry_dpc_current, 1, },
    {101 + 17, "boot.entry." "dpc_status", test_entry_dpc_status, 1, },
    {101 + 18, "boot.entry." "vi_control", test_entry_vi_control, 1, },
    {101 + 19, "boot.entry." "vi_origin", test_entry_vi_origin, 1, },
    {101 + 20, "boot.entry." "vi_width", test_entry_vi_width, 1, },
    {101 + 21, "boot.entry." "vi_intr", test_entry_vi_intr, 1, },
    {101 + 22, "boot.entry." "vi_current", test_entry_vi_current, 1, },
    {101 + 23, "boot.entry." "vi_v_sync", test_entry_vi_v_sync, 1, },
    {101 + 24, "boot.entry." "vi_h_start", test_entry_vi_h_start, 1, },
    {101 + 25, "boot.entry." "vi_v_start", test_entry_vi_v_start, 1, },
    {101 + 26, "boot.entry." "ai_len", test_entry_ai_len, 1, },
    {101 + 27, "boot.entry." "ai_status", test_entry_ai_status, 1, },
    {101 + 28, "boot.entry." "pi_status", test_entry_pi_status, 1, },
    {101 + 29, "boot.entry." "pi_dom1_lat", test_entry_pi_dom1_lat, 1, },
    {101 + 30, "boot.entry." "pi_dom1_pwd", test_entry_pi_dom1_pwd, 1, },
    {101 + 31, "boot.entry." "pi_dom1_pgs", test_entry_pi_dom1_pgs, 1, },
    {101 + 32, "boot.entry." "pi_dom1_rls", test_entry_pi_dom1_rls, 1, },
    {101 + 33, "boot.entry." "ri_mode", test_entry_ri_mode, 1, },
    {101 + 34, "boot.entry." "ri_select", test_entry_ri_select, 1, },
    {101 + 35, "boot.entry." "ri_refresh", test_entry_ri_refresh, 1, },
    {101 + 36, "boot.entry." "si_status", test_entry_si_status, 1, },
    {101 + 40, "boot.entry." "vi_h_sync", test_entry_vi_h_sync, 1, },
    {101 + 41, "boot.entry." "vi_leap", test_entry_vi_leap, 1, },
    {101 + 42, "boot.entry." "vi_burst", test_entry_vi_burst, 1, },
    {101 + 43, "boot.entry." "vi_v_burst", test_entry_vi_v_burst, 1, },
    {101 + 44, "boot.entry." "vi_x_scale", test_entry_vi_x_scale, 1, },
    {101 + 45, "boot.entry." "vi_y_scale", test_entry_vi_y_scale, 1, },
    {101 + 37, "boot.entry." "count_end", test_entry_count_end, 1, },
    {139, "boot.entry.vi-format-off", test_entry_video_off},
    {183, "boot.entry.inherited-vi-v-sync", test_entry_vi_v_sync, 1, },
    {184, "boot.entry.inherited-vi-h-sync", test_entry_vi_h_sync, 1, },
    {185, "boot.entry.inherited-vi-leap", test_entry_vi_leap, 1, },
    {186, "boot.entry." "cp0-kernel-interrupts-off", check_entry_cp0_status},
    {187, "boot.entry." "cp0-kseg0-cacheable", check_entry_cp0_config},
    {188, "boot.entry." "mi-interrupts-masked", check_entry_mi_mask},
    {189, "boot.entry." "sp-halted-dma-idle", check_entry_sp_status},
    {190, "boot.entry." "dpc-queue-idle", check_entry_dpc_status},
    {191, "boot.entry." "ai-dma-idle", check_entry_ai_status},
    {192, "boot.entry." "pi-idle", check_entry_pi_status},
    {193, "boot.entry." "si-idle", check_entry_si_status},
    {194, "boot.entry." "ri-refresh-enabled", check_entry_ri_refresh},
    {169, "boot.entry.bss", test_entry_bss},
    {150, "boot.main.stamp", test_runtime_stamp},
    {151, "boot.main." "count_begin", test_runtime_count_begin, 1, },
    {152, "boot.main." "cp0_status", test_runtime_cp0_status, 1, },
    {153, "boot.main." "cp0_cause", test_runtime_cp0_cause, 1, },
    {154, "boot.main." "mi_intr", test_runtime_mi_intr, 1, },
    {155, "boot.main." "mi_mask", test_runtime_mi_mask, 1, },
    {156, "boot.main." "dpc_status", test_runtime_dpc_status, 1, },
    {157, "boot.main." "vi_control", test_runtime_vi_control, 1, },
    {158, "boot.main." "vi_current", test_runtime_vi_current, 1, },
    {159, "boot.main." "count_end", test_runtime_count_end, 1, },
    {160, "boot.main." "memsize", test_runtime_memsize, 1, },
    {161, "boot.main." "tv_type", test_runtime_tv_type, 1, },
    {162, "boot.main." "reset_type", test_runtime_reset_type, 1, },
    {170, "boot.main." "cp0_badvaddr", test_runtime_cp0_badvaddr, 1, },
    {171, "boot.cpu.prid", observe_prid, .observation = true},
    {172, "boot.cpu.fcr0", observe_fcr0, .observation = true},
    {BOOT_TLB_ZERO_ID, "boot.tlb.probe-zero", test_boot_tlb_zero},
    {163, "boot.main.data", test_initialized_data},
    {164, "boot.main.bss", test_zero_bss},
    {165, "boot.main.constructor", test_constructor},
    {166, "boot.handoff.memsize", test_memsize_handoff},
    {167, "boot.handoff.tv_type", test_tv_type_handoff},
    {168, "boot.handoff.reset_type", test_reset_type_handoff},
    {ACCU_BOOT_FLASHCART_ID, "boot.flashcart", observe_boot_flashcart, 1, },
    {0},
};
