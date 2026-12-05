#ifndef ACCU64_SI_FIXTURE_DATA_H
#define ACCU64_SI_FIXTURE_DATA_H

#include <stdint.h>
#include <stdbool.h>

/* Shared fixture wire format: uint16 sequence, mixed data, big-endian CRC32. */
static uint32_t si_fixture_crc_table[256];
static bool si_fixture_crc_ready;

static inline void si_fixture_init(void)
{
    if (si_fixture_crc_ready)
        return;
    for (unsigned i = 0; i < 256; ++i) {
        uint32_t value = i;
        for (unsigned bit = 0; bit < 8; ++bit)
            value = (value >> 1) ^ ((value & 1) ? UINT32_C(0xedb88320) : 0);
        si_fixture_crc_table[i] = value;
    }
    si_fixture_crc_ready = true;
}

static inline uint32_t si_fixture_crc32(const uint8_t *data, unsigned length)
{
    uint32_t crc = UINT32_MAX;
    for (unsigned i = 0; i < length; ++i)
        crc = si_fixture_crc_table[(crc ^ data[i]) & 255] ^ (crc >> 8);
    return ~crc;
}

static inline void si_fixture_fill(uint8_t *data, unsigned length, unsigned port,
                                   uint16_t sequence)
{
    data[0] = sequence >> 8;
    data[1] = sequence;
    uint32_t state = UINT32_C(0xa55a3cc3) ^ sequence ^ ((port + 1) << 20);
    for (unsigned i = 2; i < length - 4; ++i) {
        state ^= state << 13;
        state ^= state >> 17;
        state ^= state << 5;
        data[i] = state >> 24;
    }
    uint32_t crc = si_fixture_crc32(data, length - 4);
    for (unsigned i = 0; i < 4; ++i)
        data[length - 4 + i] = crc >> (24 - 8 * i);
}

#endif
