#ifndef ACCU64_TRACE_STREAM_H
#define ACCU64_TRACE_STREAM_H

#include "text_export.h"
#include "report.h"

/* Version 4: one compression stream, independently checksummed transport chunks. */
#define ACCU_TRACE_STREAM_CHUNK 136
uint32_t accu_trace_stream_open(const void *data, uint32_t bytes, accu_text_source source, void *context);
void accu_trace_stream_close(void);
void accu_trace_stream_read(uint32_t offset, void *data, size_t capacity);
void accu_trace_stream_packet(uint8_t out[ACCU_PACKET_MAX], unsigned id, const void *slice,
                              uint32_t bytes, unsigned page, uint32_t crc);
#endif
