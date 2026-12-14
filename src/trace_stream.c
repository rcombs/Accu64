#include "trace_stream.h"
#include <assert.h>
#include <stdlib.h>
#include <string.h>

/* A whole-output LZ stream, with a 32 KiB history rather than per-packet
 * dictionaries. Literals: token+1 bytes (0..127). Matches: (token&127)+3
 * bytes (128..255), followed by a big-endian 16-bit backward distance.
 * The pull interface bounds RAM use even when the encoded output is large.
 * All allocation and compression happen outside hardware measurements. */
enum { RING = 65536, WINDOW = 32768, HASH = 4096, LOOK = 4096, CACHE = 65536 };
struct encoder {
    uint8_t ring[RING], pending[129], last[31 * ACCU_TRACE_STREAM_CHUNK];
    unsigned last_bytes;
    uint32_t hash[HASH];
    uint16_t chain[WINDOW];
    uint32_t at, loaded, output;
    unsigned pending_at, pending_bytes;
};
static struct {
    const uint8_t *data;
    uint32_t bytes, encoded;
    accu_text_source source;
    void *context;
    struct encoder *encoder;
    uint8_t *cache;
    bool compressed;
} stream;

static void input(uint32_t offset, void *data, size_t bytes)
{
    if (stream.source)
        accu_text_export(stream.source, stream.context, offset, data, bytes, NULL);
    else
        memcpy(data, stream.data + offset, bytes);
}

static void reset(void)
{
    struct encoder *e = stream.encoder;
    memset(e->hash, 0, sizeof e->hash);
    e->at = e->loaded = e->output = 0;
    e->pending_at = e->pending_bytes = e->last_bytes = 0;
}

static uint8_t byte(uint32_t at)
{
    return stream.encoder->ring[at & (RING - 1)];
}

static void fill(void)
{
    struct encoder *e = stream.encoder;
    if (e->loaded - e->at >= 130 || e->loaded == stream.bytes)
        return;
    unsigned count = stream.bytes - e->loaded;
    if (count > LOOK)
        count = LOOK;
    unsigned contiguous = RING - (e->loaded & (RING - 1));
    if (count > contiguous)
        count = contiguous;
    input(e->loaded, e->ring + (e->loaded & (RING - 1)), count);
    e->loaded += count;
    /* A ring boundary can leave fewer than 130 lookahead bytes. */
    if (e->loaded - e->at < 130 && e->loaded < stream.bytes)
        fill();
}

static void token(void)
{
    struct encoder *e = stream.encoder;
    unsigned literal = 0;
    while (e->at < stream.bytes) {
        fill();
        unsigned match = 0, distance = 0;
        if (stream.bytes - e->at >= 3) {
            unsigned hash = (byte(e->at) * 251u + byte(e->at + 1) * 31u + byte(e->at + 2)) & (HASH - 1);
            uint32_t head = e->hash[hash], previous = head;
            for (unsigned trial = 0; previous && trial < 32; ++trial) {
                unsigned back = e->at - (previous - 1);
                if (back > WINDOW)
                    break;
                unsigned length = 0;
                while (length < 130 && length < stream.bytes - e->at &&
                       byte(previous - 1 + length) == byte(e->at + length))
                    ++length;
                if (length > match) {
                    match = length;
                    distance = back;
                }
                if (length == 130 || length == stream.bytes - e->at)
                    break;
                unsigned step = e->chain[(previous - 1) & (WINDOW - 1)];
                if (!step)
                    break;
                previous -= step;
            }
            /* Leave a discovered match for the next token after literals. */
            if (match < 3 || !literal) {
                unsigned back = head ? e->at - (head - 1) : 0;
                e->chain[e->at & (WINDOW - 1)] = back <= WINDOW ? back : 0;
                e->hash[hash] = e->at + 1;
            }
        }
        if (match >= 3) {
            if (literal)
                break;
            e->pending[0] = 128 | (match - 3);
            e->pending[1] = distance >> 8;
            e->pending[2] = distance;
            e->at += match;
            e->pending_bytes = 3;
            e->pending_at = 0;
            return;
        }
        e->pending[1 + literal++] = byte(e->at++);
        if (literal == 128)
            break;
    }
    e->pending[0] = literal - 1;
    e->pending_bytes = 1 + literal;
    e->pending_at = 0;
}

static void encoded_read(uint32_t offset, uint8_t *data, size_t capacity)
{
    struct encoder *e = stream.encoder;
    if (offset < e->output)
        reset();
    while (capacity && (e->at < stream.bytes || e->pending_at < e->pending_bytes)) {
        if (e->pending_at == e->pending_bytes)
            token();
        unsigned available = e->pending_bytes - e->pending_at;
        if (offset > e->output) {
            unsigned skip = offset - e->output;
            if (skip > available)
                skip = available;
            e->pending_at += skip;
            e->output += skip;
            continue;
        }
        unsigned count = capacity < available ? capacity : available;
        memcpy(data, e->pending + e->pending_at, count);
        e->pending_at += count;
        e->output += count;
        capacity -= count;
        data += count;
    }
}

void accu_trace_stream_close(void)
{
    free(stream.encoder);
    free(stream.cache);
    memset(&stream, 0, sizeof stream);
}

uint32_t accu_trace_stream_open(const void *data, uint32_t bytes, accu_text_source source, void *context)
{
    accu_trace_stream_close();
    stream.data = data;
    stream.bytes = stream.encoded = bytes;
    stream.source = source;
    stream.context = context;
    stream.encoder = malloc(sizeof *stream.encoder);
    if (!stream.encoder)
        return bytes; /* Full raw export remains available under memory pressure. */
    reset();
    uint32_t encoded = 0;
    while (stream.encoder->at < bytes) {
        token();
        encoded += stream.encoder->pending_bytes;
    }
    stream.compressed = encoded < bytes;
    if (!stream.compressed) {
        free(stream.encoder);
        stream.encoder = NULL;
        return bytes;
    }
    stream.encoded = encoded;
    reset();
    if (encoded <= CACHE && (stream.cache = malloc(encoded))) {
        encoded_read(0, stream.cache, encoded);
        free(stream.encoder);
        stream.encoder = NULL;
    }
    return encoded;
}

void accu_trace_stream_read(uint32_t offset, void *data, size_t capacity)
{
    assert(offset <= stream.encoded);
    if (capacity > stream.encoded - offset)
        capacity = stream.encoded - offset;
    if (stream.cache)
        memcpy(data, stream.cache + offset, capacity);
    else if (stream.compressed) {
        struct encoder *e = stream.encoder;
        /* The cached window ends at the encoder's initialized output cursor. */
        unsigned available = e->output - offset;
        if (offset <= e->output && available <= e->last_bytes && capacity <= available)
            memcpy(data, e->last + e->last_bytes - available, capacity);
        else {
            encoded_read(offset, data, capacity);
            if (capacity <= sizeof e->last) {
                memcpy(e->last, data, capacity);
                e->last_bytes = capacity;
            } else
                e->last_bytes = 0;
        }
    }
    else
        input(offset, data, capacity);
}

static void put32(uint8_t *out, uint32_t value)
{
    out[0] = value >> 24; out[1] = value >> 16; out[2] = value >> 8; out[3] = value;
}

void accu_trace_stream_packet(uint8_t out[ACCU_PACKET_MAX], unsigned id, const void *slice,
                              uint32_t bytes, unsigned page, uint32_t crc)
{
    uint32_t pages = (stream.encoded + ACCU_TRACE_STREAM_CHUNK - 1) / ACCU_TRACE_STREAM_CHUNK;
    assert(page < pages && bytes == stream.bytes);
    unsigned count = stream.encoded - page * ACCU_TRACE_STREAM_CHUNK;
    if (count > ACCU_TRACE_STREAM_CHUNK)
        count = ACCU_TRACE_STREAM_CHUNK;
    memcpy(out, "AT64", 4);
    out[4] = 4; out[5] = stream.compressed; out[6] = count;
    put32(out + 7, page); put32(out + 11, pages);
    out[15] = id >> 8; out[16] = id;
    put32(out + 17, stream.encoded); put32(out + 21, bytes); put32(out + 25, crc);
    memcpy(out + 29, slice, count);
    put32(out + 29 + count, accu_report_crc32(out, 29 + count));
    memset(out + 33 + count, 0, ACCU_PACKET_MAX - 33 - count);
}
