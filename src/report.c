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

static uint32_t crc32(const uint8_t *data, size_t size)
{
    uint32_t crc = UINT32_MAX;
    while (size--) {
        crc ^= *data++;
        for (unsigned bit = 0; bit < 8; ++bit)
            crc = (crc >> 1) ^ (0xEDB88320u & -(crc & 1u));
    }
    return ~crc;
}

struct accu_summary accu_summarize(const struct accu_row *rows, size_t count)
{
    assert(count <= UINT16_MAX);
    struct accu_summary summary = {.total = count};
    for (size_t i = 0; i < count; ++i) {
        const struct accu_result *r = &rows[i].result;
        enum accu_summary_kind kind;
        switch (r->kind) {
        case ACCU_EQUAL: kind = SUMMARY_MATCH; break;
        case ACCU_DIFFERENT: kind = SUMMARY_DIFFERENT; break;
        case ACCU_TIMING: kind = accu_outside(r) ? SUMMARY_TIMING_OUT : SUMMARY_TIMING_IN; break;
        case ACCU_OBSERVED: kind = SUMMARY_OBSERVED; break;
        case ACCU_SKIPPED: kind = SUMMARY_SKIPPED; break;
        case ACCU_EXPECTED_FAULT: kind = SUMMARY_EXPECTED; break;
        case ACCU_FAULT: kind = SUMMARY_FAULT; break;
        default: kind = SUMMARY_PENDING; break;
        }
        ++summary.counts[kind];
    }
    return summary;
}

size_t accu_summary_packet(uint8_t *out, const struct accu_summary *summary, uint32_t generation)
{
    uint8_t *p = out;
    put_u32(&p, 0x41533634); /* AS64 */
    *p++ = 1;
    put_u32(&p, generation);
    put_u16(&p, summary->total);
    for (unsigned i = 0; i < SUMMARY_KINDS; ++i)
        put_u16(&p, summary->counts[i]);
    uint32_t checksum = crc32(out, p - out);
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
    uint32_t checksum = crc32(out, p - out);
    put_u32(&p, checksum);
    return p - out;
}
