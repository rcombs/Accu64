#ifndef ACCU64_TEXT_EXPORT_H
#define ACCU64_TEXT_EXPORT_H

#include "accu64.h"

/* Shared bound for a formatted diagnostic line on both transports. */
#define ACCU_TEXT_LINE_BYTES 512
typedef void (*accu_text_source)(void *, struct text_chunk *, accu_text_line);

/* Replay a resident, side-effect-free emitter. Copy only the requested byte
 * window, while computing the complete stream's length and CRC. No heap or
 * full transcript buffer is needed, even for multi-megabyte reports. */
size_t accu_text_export(accu_text_source source, void *context, size_t offset,
                        void *data, size_t capacity, uint32_t *checksum);

/* Lossless ASCII framing for retained packets on USB and ISViewer. Optical
 * exports retain the original bytes. Each data line carries at most 96 bytes. */
void accu_raw_text(unsigned id, const void *data, size_t bytes,
                   struct text_chunk *chunk, accu_text_line line);

#endif
