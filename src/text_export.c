#include "text_export.h"
#include "report.h"

#include <assert.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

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
