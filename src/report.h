#ifndef ACCU64_REPORT_H
#define ACCU64_REPORT_H

#include "accu64.h"
#include "pi/cart_rom.h"

#define ACCU_PAGE_SIZE 10
#define ACCU_GRID_COLUMNS 100
#define ACCU_GRID_ROWS 16
#define ACCU_PACKET_MAX (ACCU_GRID_COLUMNS * ACCU_GRID_ROWS / 8)
#define ACCU_BUILD_LABEL_BYTES 14
#define ACCU_IDENTITY_V1_BYTES (ACCU_BUILD_LABEL_BYTES + 40)
#define ACCU_IDENTITY_V2_BYTES (ACCU_IDENTITY_V1_BYTES + 4)
#define ACCU_IDENTITY_BYTES (ACCU_IDENTITY_V2_BYTES + 4)
#define ACCU_IDENT_V1_PACKET_BYTES (19 + ACCU_IDENTITY_V1_BYTES)
#define ACCU_IDENT_V2_PACKET_BYTES (19 + ACCU_IDENTITY_V2_BYTES)
#define ACCU_IDENT_PACKET_BYTES (19 + ACCU_IDENTITY_BYTES)
#define ACCU_SUMMARY_V4_BYTES (15 + 2 * SUMMARY_KINDS + ACCU_IDENTITY_V1_BYTES)
#define ACCU_SUMMARY_V5_BYTES (15 + 2 * SUMMARY_KINDS + ACCU_IDENTITY_V2_BYTES)
#define ACCU_SUMMARY_V6_BYTES (15 + 2 * SUMMARY_KINDS + ACCU_IDENTITY_BYTES)
#define ACCU_SUMMARY_V8_BYTES ACCU_SUMMARY_V6_BYTES
#define ACCU_TRACE_CHUNK (ACCU_PACKET_MAX - 28)
#define ACCU_TRACE_OVERHEAD 18
#define ACCU_TRACE_PAGE_WORDS ((172 - ACCU_TRACE_OVERHEAD) / 4)

struct accu_row {
    const struct accu_test *test;
    struct accu_result result;
};

struct accu_cart_identity {
    uint32_t signature, usb_status, hardware_revision, firmware_version, firmware_revision;
};

struct accu_export_identity {
    char build[ACCU_BUILD_LABEL_BYTES + 1];
    uint32_t rom_crc1, rom_crc2, ram_bytes, cpu_prid, cpu_fcr0;
    struct accu_cart_identity cart;
    uint8_t usb_cart, tv_type, reset_type, controller_mask, controller_styles[4];
};

const struct accu_cart_identity *accu_boot_cart_identity(void);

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
void accu_handled_exception_finish(struct accu_result *);

struct accu_summary accu_summarize(const struct accu_row *rows, size_t count);
size_t accu_summary_packet(uint8_t *out, const struct accu_summary *, uint32_t generation,
                           const char *build_label);
size_t accu_summary_identified(uint8_t *out, const struct accu_summary *, uint32_t generation,
                              const struct accu_export_identity *);
size_t accu_trace_identity_packet(uint8_t *out, uint16_t id, uint32_t bytes, uint32_t crc,
                                 const struct accu_export_identity *);
size_t accu_packet(uint8_t *out, const struct accu_row *rows, size_t count,
                   uint16_t page, uint16_t pages, uint32_t generation);
uint32_t accu_report_crc32(const uint8_t *data, size_t bytes);
uint32_t accu_report_crc32_update(uint32_t crc, const uint8_t *data, size_t bytes);
void accu_trace_packet_slice(uint8_t out[ACCU_PACKET_MAX], unsigned id, const uint8_t *slice,
                             uint32_t bytes, unsigned page, uint32_t checksum);
void accu_trace_packet(uint8_t out[ACCU_PACKET_MAX], unsigned id, const uint8_t *data,
                       uint32_t bytes, unsigned page, uint32_t checksum);
size_t accu_eeprom_packet(uint8_t *out, const uint32_t *words, unsigned count,
                          uint16_t page, uint16_t pages, uint32_t generation);
size_t accu_cart_packet(uint8_t *out, const uint8_t *header,
                        uint16_t page, uint16_t pages, uint32_t generation);
int64_t accu_offset(const struct accu_result *);
int64_t accu_outside(const struct accu_result *);
const char *accu_kind_name(uint32_t kind);
enum accu_skip_class accu_classify_skip(const struct accu_row *);

static inline bool accu_row_failed(const struct accu_row *row)
{
    const struct accu_result *r = &row->result;
    if (r->kind == ACCU_SKIPPED)
        return accu_classify_skip(row) == ACCU_SKIP_UNEXPECTED;
    return r->kind == ACCU_DIFFERENT || r->kind == ACCU_FAULT ||
           (accu_has_timing(r) && accu_outside(r)) ||
           (row->test->observation && r->kind != ACCU_OBSERVED && r->kind != ACCU_PENDING);
}

#endif
