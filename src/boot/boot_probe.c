#include "test_policy.h"
#include "accu64.h"
#include "boot_ipl3.h"
#include "boot_imem_throughput.h"
#include "boot_sp_data_turns.h"
#include "boot_probe.h"
#include "boot_compare_return_layout.h"
#include "probe_capture.h"
#include "vi/vi_clock_ratio.h"

#include <n64sys.h>

struct boot_raw_capture { const void *data; size_t bytes; };
static struct boot_raw_capture boot_raw[ACCU_BOOT_PROBE_ROWS];

void accu_probe_capture_boot(unsigned id, const void *data, size_t bytes)
{
    boot_raw[id - ACCU_BOOT_PROBE_FIRST] = (struct boot_raw_capture){data, bytes};
}

const void *accu_boot_probe_data(unsigned id, size_t *bytes)
{
    const struct boot_raw_capture *capture = &boot_raw[id - ACCU_BOOT_PROBE_FIRST];
    if (!capture->data) return NULL;
    *bytes = capture->bytes;
    return capture->data;
}

enum { CAPTURE_MISSING = 1u << 31 };
static uint32_t failures[ACCU_BOOT_PROBE_ROWS];
static uint32_t skip_reason[ACCU_BOOT_PROBE_ROWS];

void accu_boot_probe_record(unsigned id, uint32_t failed, const void *data, size_t bytes)
{
    failures[id - ACCU_BOOT_PROBE_FIRST] = failed;
    accu_probe_capture_boot(id, data, bytes);
}

void accu_boot_probe_skip(unsigned id)
{
    skip_reason[id - ACCU_BOOT_PROBE_FIRST] = ACCU_SKIP_BOOT_FIXTURE;
}

void accu_boot_probe_reject_device_state(unsigned id, const void *data, size_t bytes)
{
    skip_reason[id - ACCU_BOOT_PROBE_FIRST] = ACCU_SKIP_BOOT_DEVICE_STATE;
    accu_probe_capture_boot(id, data, bytes);
}

void accu_boot_probe_unavailable(unsigned id)
{
    failures[id - ACCU_BOOT_PROBE_FIRST] = CAPTURE_MISSING;
}

void accu_boot_probe_capture(void)
{
    const volatile struct accu_ipl3_mode *const mode = (void *)ACCU_IPL3_MODE_ADDRESS;
    accu_boot_count_capture();
    if (get_memory_size() >= (4u << 20))
        accu_boot_preclear_capture();
    else
        accu_boot_probe_skip(ACCU_BOOT_RDRAM);

    if (mode->magic == ACCU_IPL3_MODE_MAGIC && get_tv_type() == TV_NTSC) {
        accu_boot_mode_auto_capture();
        accu_boot_mode_settle_capture();
        accu_boot_mode_access_capture();
    } else {
        for (unsigned id = ACCU_BOOT_MODE_AUTO; id <= ACCU_BOOT_MODE_ACCESS; ++id)
            accu_boot_probe_skip(id);
    }
    accu_boot_retrace_capture();
}

/* These rows consume evidence gathered by the startup services below. Running a
 * second probe here would measure a console already modified by the suite. An
 * unavailable capture has a skip reason distinct from the saved failure mask. */
static void result(struct accu_result *out, unsigned id)
{
    unsigned slot = id - ACCU_BOOT_PROBE_FIRST;
    if (skip_reason[slot])
        accu_skip(out, skip_reason[slot]);
    else
        accu_exact(out, failures[slot], 0);
}

#define BOOT_RESULT(fn, id) \
    static void fn(struct accu_result *out) { result(out, id); }
BOOT_RESULT(dpc_start, ACCU_BOOT_DPC_START)
BOOT_RESULT(dpc_alias, ACCU_BOOT_DPC_ALIAS)
BOOT_RESULT(dpc_nop, ACCU_BOOT_DPC_NOP)
BOOT_RESULT(phase, ACCU_BOOT_PHASE)
BOOT_RESULT(retrace, ACCU_BOOT_RETRACE_SI)
BOOT_RESULT(rdram, ACCU_BOOT_RDRAM)
BOOT_RESULT(mode_auto, ACCU_BOOT_MODE_AUTO)
BOOT_RESULT(mode_settle, ACCU_BOOT_MODE_SETTLE)
BOOT_RESULT(mode_access, ACCU_BOOT_MODE_ACCESS)
#undef BOOT_RESULT

const struct accu_test_service service_1350 = {
    .order = 3, .early = accu_boot_probe_capture
};

const struct accu_test_service service_1351 = {
    .order = 4, .after_rows = accu_boot_dpc_capture
};

const struct accu_test_meta accu_meta_1350 = {
    .capture = accu_boot_probe_data,
    .service = &service_1350
};

const struct accu_test_meta accu_meta_1351 = {
    .capture = accu_boot_probe_data,
    .service = &service_1351
};

const struct accu_test_meta boot_capture_meta = {
    .capture = accu_boot_probe_data
};

static const uint32_t count_profiles[] = {
    ACCU_IPL3_REFRESH_IMMEDIATE, ACCU_IPL3_REFRESH_DELAYED,
    ACCU_IPL3_TRANSPORT_PRINT, ACCU_IPL3_TRANSPORT_SHAM,
    ACCU_IPL3_DIVIDER_IMMEDIATE, ACCU_IPL3_DIVIDER_DELAYED,
    BCT_FORWARD, BCT_REVERSE,
    BCT_STORES_FORWARD, BCT_STORES_REVERSE,
    ACCU_IPL3_AUTO_EARLY, ACCU_IPL3_AUTO_LATE,
    ACCU_IPL3_BUDGET_NOW, ACCU_IPL3_BUDGET_WAIT,
    ACCU_IPL3_PRECLEAR_NOW, ACCU_IPL3_PRECLEAR_WAIT,
    ACCU_IPL3_CACHE_DRAIN_NOW, ACCU_IPL3_CACHE_DRAIN_WAIT,
    EIT_FORWARD, EIT_REVERSE,
#if ACCU64_BOOT_IMEM_ENABLED
    BST_FORWARD, BST_REVERSE, BST_NO_PROBE,
    BST_FACTOR_RAM_FORWARD, BST_FACTOR_RAM_REVERSE, BST_FACTOR_DMEM_FORWARD, BST_FACTOR_DMEM_REVERSE,
    CAR_FORWARD, CAR_REVERSE,
    BST_ALIAS_LOW_FORWARD, BST_ALIAS_LOW_REVERSE, BST_ALIAS_HIGH_FORWARD, BST_ALIAS_HIGH_REVERSE,
#endif
};
static const struct accu_parameter_range count_boundary_range = {
    ACCU_IPL3_AUTO_UNTAPPED, ACCU_IPL3_AUTO_CONSUMED, 1, "IPL3 automatic MODE publication cuts",
};
static const struct accu_parameters count_parameters = {
    .values = count_profiles, .value_count = sizeof count_profiles / sizeof *count_profiles,
    .ranges = &count_boundary_range, .range_count = 1,
};
const struct accu_test_meta accu_meta_1355 = {
    .capture = accu_boot_probe_data, .parameters = &count_parameters,
};

const struct accu_test_meta accu_meta_2501 = {
    .capture = accu_boot_current_data
};

/* IPL3 writes Count zero before RDRAM setup. RDK extends that clock
 * across wraps. Sample the dispatch boundary even for a reordered batch. */
static uint64_t suite_start;
static void mark_suite_start(void)
{
    suite_start = get_ticks();
}

static void elapsed_since_boot(struct accu_result *out)
{
    /* An individual RUN before the first suite measures its own start. */
    accu_observe(out, TICKS_TO_MS(suite_start ? suite_start : get_ticks()));
}

static const struct accu_detail elapsed_detail = {"Boot to run ms", ACCU_DETAIL_DECIMAL};
const struct accu_test_service service_175 = {.order = 5, .before_park = mark_suite_start};
const struct accu_test_meta accu_meta_174 = {.detail = &clock_detail};
const struct accu_test_meta accu_meta_175 = {.detail = &elapsed_detail, .service = &service_175};

ACCU_TEST_TABLE(accu_boot_probe_tests) = {
    ACCU_OBSERVATION(174, "boot.cpu-vi-ratio (ppb)", accu_boot_clock_ratio, .meta = &accu_meta_174),
    ACCU_OBSERVATION(175, "boot.to-suite-start (ms)", elapsed_since_boot, .meta = &accu_meta_175),
    {ACCU_BOOT_DPC_START, "boot.dpc-start", dpc_start, .meta = &accu_meta_1350},
    {ACCU_BOOT_DPC_ALIAS, "boot.dpc-start.alias", dpc_alias, .meta = &accu_meta_1351},
    {ACCU_BOOT_DPC_NOP, "boot.dpc-start.nop", dpc_nop, .meta = &boot_capture_meta},
    {ACCU_BOOT_PHASE, "boot.phase-drift", phase, .meta = &boot_capture_meta},
    {ACCU_BOOT_RETRACE_SI, "boot.first-retrace-si", retrace, .meta = &boot_capture_meta},
    {ACCU_BOOT_COUNT, "cpu.count-write-and-deadline", accu_boot_count_test, .meta = &accu_meta_1355},
    {ACCU_BOOT_RDRAM, "boot.preclear-rdram", rdram, .meta = &boot_capture_meta},
    {ACCU_BOOT_MODE_AUTO, "memory.rdram-mode-auto", mode_auto, .meta = &boot_capture_meta},
    {ACCU_BOOT_MODE_SETTLE, "memory.rdram-mode-settle", mode_settle, .meta = &boot_capture_meta},
    {ACCU_BOOT_MODE_ACCESS, "memory.rdram-mode-access", mode_access, .meta = &boot_capture_meta},
    ACCU_ON_DEMAND(ACCU_VI_CADENCE_FULL, "vi.cadence-full", accu_vi_cadence_full, .flags = ACCU_TEST_QUIET | ACCU_TEST_REOPEN_DISPLAY),
    {2501, "boot.rdram-current-trials", accu_boot_current_test, .meta = &accu_meta_2501},
    {0},
};
