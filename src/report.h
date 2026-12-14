#ifndef ACCU64_REPORT_H
#define ACCU64_REPORT_H

#include "accu64.h"

#define ACCU_PAGE_SIZE 10
#define ACCU_GRID_COLUMNS 100
#define ACCU_GRID_ROWS 16
#define ACCU_PACKET_MAX (ACCU_GRID_COLUMNS * ACCU_GRID_ROWS / 8)
#define ACCU_BUILD_LABEL_BYTES 14
#define ACCU_TRACE_CHUNK (ACCU_PACKET_MAX - 28)

struct accu_row {
    const struct accu_test *test;
    struct accu_result result;
};

enum accu_summary_kind {
    SUMMARY_MATCH, SUMMARY_DIFFERENT, SUMMARY_TIMING_IN, SUMMARY_TIMING_OUT,
    SUMMARY_OBSERVED, SUMMARY_SKIPPED, SUMMARY_EXPECTED, SUMMARY_FAULT,
    SUMMARY_PENDING, SUMMARY_KINDS,
};

enum accu_skip_class {
    ACCU_SKIP_EXPECTED, ACCU_SKIP_CONFIGURED, ACCU_SKIP_UNEXPECTED, ACCU_SKIP_CLASSES,
};

struct accu_summary {
    uint16_t total;
    uint16_t passed, failed;
    uint16_t counts[SUMMARY_KINDS];
    uint16_t skips[ACCU_SKIP_CLASSES];
    uint16_t missing_observations;
};

void accu_timing_reset(void);
void accu_timing_finish(struct accu_result *);

struct accu_summary accu_summarize(const struct accu_row *rows, size_t count);
size_t accu_summary_packet(uint8_t *out, const struct accu_summary *, uint32_t generation,
                           const char *build_label);
size_t accu_packet(uint8_t *out, const struct accu_row *rows, size_t count,
                   uint16_t page, uint16_t pages, uint32_t generation);
uint32_t accu_report_crc32(const uint8_t *data, size_t bytes);
uint32_t accu_report_crc32_update(uint32_t crc, const uint8_t *data, size_t bytes);
void accu_trace_packet_slice(uint8_t out[ACCU_PACKET_MAX], unsigned id, const uint8_t *slice,
                             uint32_t bytes, unsigned page, uint32_t checksum);
void accu_trace_packet(uint8_t out[ACCU_PACKET_MAX], unsigned id, const uint8_t *data,
                       uint32_t bytes, unsigned page, uint32_t checksum);
int64_t accu_offset(const struct accu_result *);
int64_t accu_outside(const struct accu_result *);
const char *accu_kind_name(uint32_t kind);

#endif
