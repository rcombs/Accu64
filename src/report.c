#include "report.h"

#include <assert.h>

void accu_exact(struct accu_result *out, uint32_t observed, uint32_t expected)
{
    *out = (struct accu_result){observed == expected ? ACCU_EQUAL : ACCU_DIFFERENT,
                                observed, expected, expected};
}

void accu_timing(struct accu_result *out, int32_t observed, int32_t min, int32_t max)
{
    assert(min <= max);
    *out = (struct accu_result){ACCU_TIMING, (uint32_t)observed, (uint32_t)min, (uint32_t)max};
}

void accu_observe(struct accu_result *out, uint32_t value)
{
    *out = (struct accu_result){.kind = ACCU_OBSERVED, .value = value};
}

void accu_observe_interval(struct accu_result *out, uint32_t lower, uint32_t upper)
{
    assert(lower <= upper);
    *out = (struct accu_result){ACCU_OBSERVED, lower + (upper - lower) / 2, lower, upper};
}

void accu_skip(struct accu_result *out, uint32_t reason)
{
    *out = (struct accu_result){.kind = ACCU_SKIPPED, .value = reason};
}

int64_t accu_offset(const struct accu_result *result)
{
    int64_t lower = (int32_t)result->lower;
    int64_t upper = (int32_t)result->upper;
    return (int32_t)result->value - (lower + (upper - lower) / 2);
}

int64_t accu_outside(const struct accu_result *result)
{
    int64_t value = (int32_t)result->value;
    int64_t lower = (int32_t)result->lower;
    int64_t upper = (int32_t)result->upper;
    if (value < lower)
        return value - lower;
    if (value > upper)
        return value - upper;
    return 0;
}

const char *accu_kind_name(uint32_t kind)
{
    static const char *const names[] = {
        "PENDING", "MATCH", "DIFFERENT", "TIMING", "OBSERVED", "SKIPPED", "FAULT", "EXPECTED"
    };
    return kind < sizeof names / sizeof *names ? names[kind] : "INVALID";
}

static void put_u16(uint8_t **out, uint16_t value)
{
    *(*out)++ = value >> 8;
    *(*out)++ = value;
}

static void put_u32(uint8_t **out, uint32_t value)
{
    put_u16(out, value >> 16);
    put_u16(out, value);
}

uint32_t accu_report_crc32(const uint8_t *data, size_t size)
{
    uint32_t crc = UINT32_MAX;
    while (size--) {
        crc ^= *data++;
        for (unsigned bit = 0; bit < 8; ++bit)
            crc = (crc >> 1) ^ (0xEDB88320u & -(crc & 1u));
    }
    return ~crc;
}

void accu_trace_packet(uint8_t out[ACCU_PACKET_MAX], unsigned id, const uint8_t *data,
                       uint16_t bytes, unsigned page, uint32_t checksum)
{
    const unsigned pages = (bytes + ACCU_TRACE_CHUNK - 1) / ACCU_TRACE_CHUNK;
    assert(page < pages);
    const size_t offset = page * ACCU_TRACE_CHUNK;
    unsigned count = bytes - offset;
    if (count > ACCU_TRACE_CHUNK)
        count = ACCU_TRACE_CHUNK;
    uint8_t *p = out;
    put_u32(&p, 0x41543634); /* AT64 */
    *p++ = 1;
    *p++ = count;
    put_u16(&p, page);
    put_u16(&p, pages);
    put_u16(&p, id);
    put_u16(&p, bytes);
    put_u32(&p, checksum);
    for (unsigned i = 0; i < count; ++i)
        *p++ = data[offset + i];
    const uint32_t page_crc = accu_report_crc32(out, p - out);
    put_u32(&p, page_crc);
    while (p < out + ACCU_PACKET_MAX)
        *p++ = 0;
}

static enum accu_skip_class classify_skip(const struct accu_row *row)
{
    uint32_t reason = row->result.value;
    switch (reason) {
    case ACCU_SKIP_BATCH_CONFIG:
        return ACCU_SKIP_CONFIGURED;
    case ACCU_SKIP_RUNTIME_CONFIG:
    case ACCU_SKIP_FAST_MODE:
    case ACCU_SKIP_COLD_RESTART:
    case ACCU_SKIP_TARGETED:
    case ACCU_SKIP_BOOT_FIXTURE:
    case ACCU_SKIP_NO_EEPROM:
        return ACCU_SKIP_EXPECTED;
    case ACCU_SKIP_ON_DEMAND:
        return row->test->on_demand ? ACCU_SKIP_EXPECTED : ACCU_SKIP_UNEXPECTED;
    case ACCU_SKIP_EXPANSION:
        return row->test->expansion ? ACCU_SKIP_EXPECTED : ACCU_SKIP_UNEXPECTED;
    default:
        reason &= ~0xfu;
        return reason == ACCU_SKIP_UNSUPPORTED_CONTROLLER || reason == ACCU_SKIP_CONTROLLER_FIXTURE
               ? ACCU_SKIP_EXPECTED : ACCU_SKIP_UNEXPECTED;
    }
}

struct accu_summary accu_summarize(const struct accu_row *rows, size_t count)
{
    assert(count <= UINT16_MAX);
    struct accu_summary summary = {.total = count};
    for (size_t i = 0; i < count; ++i) {
        const struct accu_row *row = &rows[i];
        const struct accu_result *r = &row->result;
        bool missing = row->test->observation && r->kind != ACCU_OBSERVED;
        bool failed_skip = false;
        enum accu_summary_kind kind;
        switch (r->kind) {
        case ACCU_EQUAL: kind = SUMMARY_MATCH; break;
        case ACCU_DIFFERENT: kind = SUMMARY_DIFFERENT; break;
        case ACCU_TIMING: kind = accu_outside(r) ? SUMMARY_TIMING_OUT : SUMMARY_TIMING_IN; break;
        case ACCU_OBSERVED: kind = SUMMARY_OBSERVED; break;
        case ACCU_SKIPPED: {
            enum accu_skip_class skip = classify_skip(row);
            ++summary.skips[skip];
            failed_skip = skip != ACCU_SKIP_EXPECTED;
            missing &= skip == ACCU_SKIP_UNEXPECTED;
            kind = SUMMARY_SKIPPED;
            break;
        }
        case ACCU_EXPECTED_FAULT: kind = SUMMARY_EXPECTED; break;
        case ACCU_FAULT: kind = SUMMARY_FAULT; break;
        default: kind = SUMMARY_PENDING; break;
        }
        ++summary.counts[kind];
        summary.missing_observations += missing;
        bool failed = kind == SUMMARY_DIFFERENT || kind == SUMMARY_TIMING_OUT ||
                      kind == SUMMARY_FAULT || failed_skip || (missing && kind != SUMMARY_PENDING);
        summary.failed += failed;
        summary.passed += !failed &&
            (kind == SUMMARY_MATCH || kind == SUMMARY_TIMING_IN || kind == SUMMARY_EXPECTED ||
             kind == SUMMARY_OBSERVED);
    }
    return summary;
}

size_t accu_summary_packet(uint8_t *out, const struct accu_summary *summary, uint32_t generation,
                           const char *build_label)
{
    uint8_t *p = out;
    put_u32(&p, 0x41533634); /* AS64 */
    *p++ = 2;
    put_u32(&p, generation);
    put_u16(&p, summary->total);
    for (unsigned i = 0; i < SUMMARY_KINDS; ++i)
        put_u16(&p, summary->counts[i]);
    for (unsigned i = 0; i < ACCU_BUILD_LABEL_BYTES; ++i)
        *p++ = *build_label ? *build_label++ : 0;
    uint32_t checksum = accu_report_crc32(out, p - out);
    put_u32(&p, checksum);
    return p - out;
}

size_t accu_packet(uint8_t *out, const struct accu_row *rows, size_t count,
                   uint16_t page, uint16_t pages, uint32_t generation)
{
    _Static_assert(15 * ACCU_PAGE_SIZE + 20 <= ACCU_PACKET_MAX, "Packet exceeds optical grid");
    assert(count <= ACCU_PAGE_SIZE);
    uint8_t *p = out;
    put_u32(&p, 0x41433634); /* AC64 */
    *p++ = 1;               /* Protocol version */
    *p++ = count;
    put_u16(&p, page);
    put_u16(&p, pages);
    put_u32(&p, generation);
    for (size_t i = 0; i < count; ++i) {
        const struct accu_result *result = &rows[i].result;
        put_u16(&p, rows[i].test->id);
        *p++ = result->kind;
        put_u32(&p, result->value);
        put_u32(&p, result->lower);
        put_u32(&p, result->upper);
    }
    uint32_t checksum = accu_report_crc32(out, p - out);
    put_u32(&p, checksum);
    return p - out;
}

size_t accu_eeprom_packet(uint8_t *out, const uint32_t *words, unsigned count,
                          uint16_t page, uint16_t pages, uint32_t generation)
{
    assert(count && count <= ACCU_TRACE_PAGE_WORDS);
    uint8_t *p = out;
    put_u32(&p, 0x45453634); /* EE64 */
    *p++ = 1;
    *p++ = count;
    put_u16(&p, page);
    put_u16(&p, pages);
    put_u32(&p, generation);
    for (unsigned i = 0; i < count; ++i)
        put_u32(&p, words[i]);
    put_u32(&p, accu_report_crc32(out, p - out));
    return p - out;
}

size_t accu_cart_packet(uint8_t *out, const uint8_t *header,
                        uint16_t page, uint16_t pages, uint32_t generation)
{
    const unsigned count = header ? ACCU_CART_HEADER_BYTES : 0;
    uint8_t *p = out;
    put_u32(&p, 0x43483634); /* CH64 */
    *p++ = 1;
    *p++ = count;
    put_u16(&p, page);
    put_u16(&p, pages);
    put_u32(&p, generation);
    for (unsigned i = 0; i < count; ++i)
        *p++ = header[i];
    put_u32(&p, accu_report_crc32(out, p - out));
    return p - out;
}
