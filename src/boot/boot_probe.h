#ifndef ACCU64_BOOT_PROBE_H
#define ACCU64_BOOT_PROBE_H

#include <stddef.h>
#include <stdint.h>

#define ACCU_BOOT_PACKET __attribute__((section(".accu64_boot_probe")))

enum {
    ACCU_BOOT_DPC_START = 1350, ACCU_BOOT_DPC_ALIAS, ACCU_BOOT_DPC_NOP,
    ACCU_BOOT_PHASE, ACCU_BOOT_RETRACE_SI, ACCU_BOOT_COUNT, ACCU_BOOT_RDRAM,
    ACCU_BOOT_MODE_AUTO, ACCU_BOOT_MODE_SETTLE, ACCU_BOOT_MODE_ACCESS,
    ACCU_VI_CADENCE_FULL,
    ACCU_BOOT_PROBE_FIRST = ACCU_BOOT_DPC_START, ACCU_BOOT_PROBE_LAST = ACCU_BOOT_MODE_ACCESS,
    ACCU_BOOT_PROBE_ROWS = ACCU_BOOT_PROBE_LAST - ACCU_BOOT_PROBE_FIRST + 1,
};

struct accu_result;

void accu_boot_probe_capture(void);
void accu_boot_probe_record(unsigned id, uint32_t failed, const void *data, size_t bytes);
void accu_boot_probe_skip(unsigned id);
void accu_boot_probe_reject_device_state(unsigned id, const void *data, size_t bytes);
void accu_boot_probe_unavailable(unsigned id);

void accu_boot_dpc_capture(void);
void accu_boot_retrace_capture(void);
void accu_boot_clock_ratio(struct accu_result *out);
void accu_vi_cadence_full(struct accu_result *result);
void accu_boot_preclear_capture(void);
void accu_boot_current_test(struct accu_result *result);
const void *accu_boot_current_data(unsigned id, size_t *bytes);
void accu_boot_mode_auto_capture(void);
uint32_t accu_boot_mode_restore(unsigned slot);
void accu_boot_mode_settle_capture(void);
void accu_boot_mode_access_capture(void);
void accu_boot_count_capture(void);
void accu_boot_count_test(struct accu_result *result);

#endif
