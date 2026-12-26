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

void accu_timing_check(struct accu_result *out, int32_t observed, int32_t min, int32_t max)
{
    struct accu_result sample;
    accu_timing(&sample, observed, min, max);
    if (out->kind == ACCU_EQUAL || out->kind == ACCU_TIMING_MATCH)
        sample.kind = ACCU_TIMING_MATCH;
    if (accu_has_timing(out)) {
        const int64_t old = accu_outside(out), next = accu_outside(&sample);
        if ((next < 0 ? -next : next) <= (old < 0 ? -old : old))
            return;
    } else if (out->kind != ACCU_EQUAL && out->kind != ACCU_PENDING) {
        return;
    }
    *out = sample;
}

/* Suite-owned reporting state, never read or written by a measurement loop. */
static struct accu_result collected_timing;
static bool relative_timing;
static bool handled_exception;

void accu_timing_reset(void)
{
    collected_timing = (struct accu_result){0};
    relative_timing = false;
    handled_exception = false;
}

void accu_record_handled_exception(void)
{
    handled_exception = true;
}

void accu_handled_exception_finish(struct accu_result *result)
{
    if (!handled_exception)
        return;
    if (result->kind == ACCU_EQUAL)
        result->kind = ACCU_MATCH_EXPECTED;
    else if (result->kind == ACCU_TIMING_MATCH && !accu_outside(result))
        result->kind = ACCU_TIMING_MATCH_EXPECTED;
}

void accu_timing_relative(void)
{
    assert(collected_timing.kind == ACCU_PENDING);
    relative_timing = true;
}

struct accu_result accu_timing_checkpoint(void)
{
    return collected_timing;
}

void accu_timing_restore(struct accu_result checkpoint)
{
    collected_timing = checkpoint;
}

bool accu_timing_require(const struct accu_result *samples, unsigned count, unsigned required)
{
    if (!required || count < required)
        return false;
    for (unsigned i = 0; i < count; ++i) {
        const int64_t offset = accu_has_timing(&samples[i]) ? accu_outside(&samples[i]) : INT64_MAX;
        const int64_t distance = offset < 0 ? -offset : offset;
        unsigned earlier = 0, equal = 0;
        for (unsigned j = 0; j < count; ++j) {
            const int64_t other = accu_has_timing(&samples[j]) ? accu_outside(&samples[j]) : INT64_MAX;
            const int64_t magnitude = other < 0 ? -other : other;
            earlier += magnitude < distance;
            equal += magnitude == distance;
        }
        if (earlier < required && required <= earlier + equal) {
            if (!accu_has_timing(&samples[i]))
                return false; /* Missing evidence is a fixture failure, not a timing sample. */
            accu_timing_check(&collected_timing, (int32_t)samples[i].value,
                              (int32_t)samples[i].lower, (int32_t)samples[i].upper);
            return !distance;
        }
    }
    return false;
}

static int32_t timing_clamp(int64_t value)
{
    return value < INT32_MIN ? INT32_MIN : value > INT32_MAX ? INT32_MAX : value;
}

static void timing_record(int64_t observed, int64_t min, int64_t max, int64_t scale)
{
    if (relative_timing) {
        const int64_t outside = observed < min ? observed - min : observed > max ? observed - max : 0;
        if (scale < 0) scale = -scale;
        if (!scale) scale = 1;
        const int64_t magnitude = outside < 0 ? -outside : outside;
        const int64_t ppm = (magnitude * 1000000 + scale - 1) / scale;
        accu_timing_check(&collected_timing, timing_clamp(outside < 0 ? -ppm : ppm), 0, 0);
        return;
    }
    if (min > INT32_MAX || min < INT32_MIN || max > INT32_MAX || max < INT32_MIN) {
        observed -= min;
        max -= min;
        min = 0;
    }
    if (min <= max)
        accu_timing_check(&collected_timing, timing_clamp(observed), timing_clamp(min), timing_clamp(max));
}

bool accu_timing_in_range(int64_t observed, int64_t min, int64_t max)
{
    const bool inside = observed >= min && observed <= max;
    const int64_t abs_min = min < 0 ? -min : min, abs_max = max < 0 ? -max : max;
    timing_record(observed, min, max, abs_min > abs_max ? abs_min : abs_max);
    return inside;
}

void accu_exact_scored(struct accu_result *out, uint32_t failures, uint32_t timing_mask)
{
    /* An unmeasured fixture failure must never disappear with a timing bit.
     * Keep it exact unless a numeric timing miss accounts for the bit. */
    if (!accu_has_timing(&collected_timing) || !accu_outside(&collected_timing))
        timing_mask = 0;
    accu_exact(out, failures & ~timing_mask, 0);
}

bool accu_timing_not_equal(int64_t observed, int64_t forbidden)
{
    if (observed < forbidden)
        return accu_timing_at_most(observed, forbidden - 1);
    return accu_timing_at_least(observed, forbidden + 1);
}

bool accu_timing_at_least(int64_t observed, int64_t min)
{
    /* One-sided checks report signed distance from the reference endpoint. */
    timing_record(observed < min ? observed - min : 0, 0, 0, min);
    return observed >= min;
}

bool accu_timing_at_most(int64_t observed, int64_t max)
{
    timing_record(observed > max ? observed - max : 0, 0, 0, max);
    return observed <= max;
}

bool accu_timing_overlaps(int32_t lower, int32_t upper, int32_t min, int32_t max)
{
    /* Use the closest feasible point, preserving the original overlap rule. */
    const int32_t observed = upper < min ? upper : lower > max ? lower :
                             lower < min ? min : lower;
    accu_timing_in_range(observed, min, max);
    return upper >= min && lower <= max;
}

void accu_timing_finish(struct accu_result *result)
{
    if (collected_timing.kind == ACCU_TIMING &&
        (result->kind == ACCU_EQUAL || accu_has_timing(result)))
        accu_timing_check(result, (int32_t)collected_timing.value,
                          (int32_t)collected_timing.lower, (int32_t)collected_timing.upper);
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
        "PENDING", "MATCH", "DIFFERENT", "TIMING", "OBSERVED", "SKIPPED", "FAULT", "EXPECTED", "TIMING_MATCH",
        "MATCH_EXPECTED", "TIMING_MATCH_EXPECTED"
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

uint32_t accu_report_crc32_update(uint32_t crc, const uint8_t *data, size_t size)
{
    while (size--) {
        crc ^= *data++;
        for (unsigned bit = 0; bit < 8; ++bit)
            crc = (crc >> 1) ^ (0xEDB88320u & -(crc & 1u));
    }
    return crc;
}

uint32_t accu_report_crc32(const uint8_t *data, size_t size)
{
    return ~accu_report_crc32_update(UINT32_MAX, data, size);
}

void accu_trace_packet_slice(uint8_t out[ACCU_PACKET_MAX], unsigned id, const uint8_t *slice,
                             uint32_t bytes, unsigned page, uint32_t checksum)
{
    const unsigned pages = (bytes + ACCU_TRACE_CHUNK - 1) / ACCU_TRACE_CHUNK;
    assert(page < pages);
    const size_t offset = page * ACCU_TRACE_CHUNK;
    unsigned count = bytes - offset;
    if (count > ACCU_TRACE_CHUNK)
        count = ACCU_TRACE_CHUNK;
    uint8_t *p = out;
    put_u32(&p, 0x41543634); /* AT64 */
    *p++ = 2;
    *p++ = count;
    put_u32(&p, page);
    put_u32(&p, pages);
    put_u16(&p, id);
    put_u32(&p, bytes);
    put_u32(&p, checksum);
    for (unsigned i = 0; i < count; ++i)
        *p++ = slice[i];
    const uint32_t page_crc = accu_report_crc32(out, p - out);
    put_u32(&p, page_crc);
    while (p < out + ACCU_PACKET_MAX)
        *p++ = 0;
}

void accu_trace_packet(uint8_t out[ACCU_PACKET_MAX], unsigned id, const uint8_t *data,
                       uint32_t bytes, unsigned page, uint32_t checksum)
{
    accu_trace_packet_slice(out, id, data + (size_t)page * ACCU_TRACE_CHUNK, bytes, page, checksum);
}

enum accu_skip_class accu_classify_skip(const struct accu_row *row)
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
    case ACCU_SKIP_TV_REGION:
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
        case ACCU_MATCH_EXPECTED:
            ++summary.counts[SUMMARY_EXPECTED];
            /* fall through */
        case ACCU_EQUAL: kind = SUMMARY_MATCH; break;
        case ACCU_DIFFERENT: kind = SUMMARY_DIFFERENT; break;
        case ACCU_TIMING_MATCH_EXPECTED:
            ++summary.counts[SUMMARY_EXPECTED];
            /* fall through */
        case ACCU_TIMING_MATCH:
            ++summary.counts[SUMMARY_MATCH];
            /* One row contributes to both component counts. */
            /* fall through */
        case ACCU_TIMING: kind = accu_outside(r) ? SUMMARY_TIMING_OUT : SUMMARY_TIMING_IN; break;
        case ACCU_OBSERVED: kind = SUMMARY_OBSERVED; break;
        case ACCU_SKIPPED: {
            enum accu_skip_class skip = accu_classify_skip(row);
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

static void put_build_label(uint8_t **p, const char *label)
{
    for (unsigned i = 0; i < ACCU_BUILD_LABEL_BYTES; ++i)
        *(*p)++ = *label ? *label++ : 0;
}

static void put_identity(uint8_t **p, const struct accu_export_identity *identity)
{
    put_build_label(p, identity->build);
    put_u32(p, identity->rom_crc1);
    put_u32(p, identity->rom_crc2);
    put_u32(p, identity->ram_bytes);
    put_u32(p, identity->cart.signature);
    put_u32(p, identity->cart.usb_status);
    put_u32(p, identity->cart.hardware_revision);
    put_u32(p, identity->cart.firmware_version);
    put_u32(p, identity->cart.firmware_revision);
    *(*p)++ = identity->usb_cart;
    *(*p)++ = identity->tv_type;
    *(*p)++ = identity->reset_type;
    *(*p)++ = identity->controller_mask;
    for (unsigned i = 0; i < 4; ++i)
        *(*p)++ = identity->controller_styles[i];
    put_u32(p, identity->cpu_prid);
    put_u32(p, identity->cpu_fcr0);
}

static uint8_t *summary_header(uint8_t *out, const struct accu_summary *summary,
                               uint32_t generation, uint8_t version)
{
    uint8_t *p = out;
    put_u32(&p, 0x41533634); /* AS64 */
    *p++ = version; /* Component counts may overlap for mixed tests. */
    put_u32(&p, generation);
    put_u16(&p, summary->total);
    for (unsigned i = 0; i < SUMMARY_KINDS; ++i)
        put_u16(&p, summary->counts[i]);
    return p;
}

size_t accu_summary_packet(uint8_t *out, const struct accu_summary *summary, uint32_t generation,
                           const char *build_label)
{
    uint8_t *p = summary_header(out, summary, generation, 7);
    put_build_label(&p, build_label);
    put_u32(&p, accu_report_crc32(out, p - out));
    return p - out;
}

size_t accu_summary_identified(uint8_t *out, const struct accu_summary *summary,
                              uint32_t generation, const struct accu_export_identity *identity)
{
    uint8_t *p = summary_header(out, summary, generation, 8);
    put_identity(&p, identity);
    put_u32(&p, accu_report_crc32(out, p - out));
    return p - out;
}

size_t accu_trace_identity_packet(uint8_t *out, uint16_t id, uint32_t bytes, uint32_t crc,
                                 const struct accu_export_identity *identity)
{
    uint8_t *p = out;
    put_u32(&p, 0x41493634); /* AI64 */
    *p++ = 3;
    put_u16(&p, id);
    put_u32(&p, bytes);
    put_u32(&p, crc);
    put_identity(&p, identity);
    put_u32(&p, accu_report_crc32(out, p - out));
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
