#include "text_export.h"
#include "report.h"

#include <assert.h>
#include <inttypes.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

void accu_raw_text(unsigned id, const void *data, size_t bytes,
                   struct text_chunk *chunk, accu_text_line line)
{
    const uint8_t *raw = data;
    static const char hex[] = "0123456789abcdef";
    char encoded[2 * 96 + 1];
    const size_t block = (sizeof encoded - 1) / 2;
    const uint32_t crc = accu_report_crc32(data, bytes);
    line(chunk, "ACCU64/1 RAW_BEGIN %u %" PRIu32 " %08" PRIx32 "\n", id, (uint32_t)bytes, crc);
    for (size_t offset = 0; offset < bytes; offset += block) {
        const size_t count = bytes - offset < block ? bytes - offset : block;
        for (size_t i = 0; i < count; ++i) {
            encoded[2 * i] = hex[raw[offset + i] >> 4];
            encoded[2 * i + 1] = hex[raw[offset + i] & 15];
        }
        encoded[2 * count] = 0;
        line(chunk, "ACCU64/1 RAW_DATA %" PRIu32 " %s\n", (uint32_t)offset, encoded);
    }
    line(chunk, "ACCU64/1 RAW_END %u %" PRIu32 " %08" PRIx32 "\n", id, (uint32_t)bytes, crc);
}

struct text_window {
    size_t length, offset, capacity;
    uint8_t *data;
    uint32_t crc;
    bool checksum;
};

static void window_line(struct text_chunk *chunk, const char *format, ...)
    __attribute__((format(printf, 2, 3)));

static void window_line(struct text_chunk *chunk, const char *format, ...)
{
    struct text_window *window = (void *)chunk;
    char line[ACCU_TEXT_LINE_BYTES];
    va_list arguments;
    va_start(arguments, format);
    int length = vsnprintf(line, sizeof line, format, arguments);
    va_end(arguments);
    assert(length >= 0 && (size_t)length < sizeof line);
    if (window->checksum)
        window->crc = accu_report_crc32_update(window->crc, (const uint8_t *)line, length);
    const size_t first = window->offset > window->length ? window->offset - window->length : 0;
    if (first < (size_t)length && window->length + length > window->offset) {
        const size_t target = window->length + first - window->offset;
        size_t count = length - first;
        if (target < window->capacity) {
            if (count > window->capacity - target)
                count = window->capacity - target;
            memcpy(window->data + target, line + first, count);
        }
    }
    window->length += length;
}

size_t accu_text_export(accu_text_source source, void *context, size_t offset,
                        void *data, size_t capacity, uint32_t *checksum)
{
    struct text_window window = {.offset = offset, .data = data, .capacity = capacity,
                                  .crc = UINT32_MAX, .checksum = checksum != NULL};
    source(context, (struct text_chunk *)&window, window_line);
    if (checksum)
        *checksum = ~window.crc;
    return window.length;
}
