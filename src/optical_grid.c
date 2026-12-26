#include "optical_grid.h"
#include <string.h>

#ifndef ACCU64_HUE_PURPLE
#define ACCU64_HUE_PURPLE 1
#endif

enum { GRID_X = 10, GRID_Y = 24, GRID_WIDTH = 300, BAND_ROWS = 24, BANDS = 4,
       MAX_BYTES = 2400, MAX_PACKETS = 31, OFFSET_BYTES = 2 };

unsigned accu_grid_packet_size(const uint8_t packet[ACCU_PACKET_MAX])
{
    if (packet[1] == 'T')
        return packet[4] == 4 ? 33 + packet[6] : (packet[4] == 2 ? 28 : 22) + packet[5];
    if (packet[1] == 'I') {
        if (packet[4] == 1)
            return ACCU_IDENT_V1_PACKET_BYTES;
        return packet[4] == 2 ? ACCU_IDENT_V2_PACKET_BYTES : ACCU_IDENT_PACKET_BYTES;
    }
    if (packet[1] == 'S') {
        if (packet[4] == 8)
            return ACCU_SUMMARY_V8_BYTES;
        if (packet[4] == 6)
            return ACCU_SUMMARY_V6_BYTES;
        if (packet[4] == 5)
            return ACCU_SUMMARY_V5_BYTES;
        return packet[4] == 4 ? ACCU_SUMMARY_V4_BYTES :
               15 + 2 * SUMMARY_KINDS + (packet[4] >= 2 ? ACCU_BUILD_LABEL_BYTES : 0);
    }
    const unsigned unit = packet[0] == 'E' ? 4 : packet[0] == 'C' ? 1 : 15;
    return ACCU_TRACE_OVERHEAD + unit * packet[5];
}

unsigned accu_grid_fit(const uint8_t packets[][ACCU_PACKET_MAX], unsigned count, bool hue)
{
    unsigned available = hue ? MAX_BYTES : MAX_BYTES / 2;
    unsigned fit = 0;
    for (; fit < count && fit < MAX_PACKETS; ++fit) {
        const unsigned size = OFFSET_BYTES + accu_grid_packet_size(packets[fit]);
        if (size > available)
            break;
        available -= size;
    }
    return fit;
}

static uint32_t hue_color(unsigned symbol)
{
    /* Lesbian orange, bisexual pink and purple, and trans blue. Stagger
     * the brightness levels so luma helps separate neighboring hues. */
    static const uint32_t palette[] = {
        0x8a250a, 0xf4238f, 0x690362, 0x004a74,
        0xf46d48, 0xfbcbe4, 0xf651eb, 0x68cdf4,
    };
    const uint32_t rgb = palette[symbol];
    return graphics_make_color(rgb >> 16, (rgb >> 8) & 255, rgb & 255, 255);
}

static unsigned grid_header(unsigned count, bool hue)
{
    const unsigned hue_header = ACCU64_HUE_PURPLE ? 0x8800u : 0x9800u;
    unsigned word = (hue ? hue_header : 0xa000u) | (count << 6);
    unsigned remainder = word;
    for (unsigned bit = 16; bit-- > 6;)
        if (remainder & (1u << bit))
            remainder ^= 0x43u << (bit - 6);
    return word | remainder;
}

static void draw_hue_swatches(surface_t *screen, const uint32_t palette[8], uint32_t white)
{
    enum { WHITE_REFERENCE = 8 };
    static const struct { uint8_t x, count, swatches[4]; } flags[] = {
        {133, 3, {7, 5, WHITE_REFERENCE}}, /* Trans */
        {184, 4, {1, 6, 2, 3}},           /* Bi */
        {249, 4, {0, 4, 5, 1}},           /* Lesbian */
    };
    for (unsigned flag = 0; flag < sizeof flags / sizeof *flags; ++flag)
        for (unsigned stripe = 0; stripe < flags[flag].count; ++stripe) {
            const unsigned index = flags[flag].swatches[stripe];
            const uint32_t color = index == WHITE_REFERENCE ? white : palette[index];
            graphics_draw_box(screen, flags[flag].x + stripe * 14, 16, 13, 6, color);
        }
}

void accu_draw_grid(surface_t *screen, const uint8_t packets[][ACCU_PACKET_MAX],
                    unsigned count, bool hue)
{
    _Static_assert(MAX_BYTES == BANDS * BAND_ROWS * (GRID_WIDTH / 6) / 2, "Hue grid capacity");
    assert(count && accu_grid_fit(packets, count, hue) == count);
    /* Independent offsets let the reader recover later packets after damage. */
    uint8_t bytes[MAX_BYTES];
    unsigned data_end = count * OFFSET_BYTES;
    for (unsigned i = 0; i < count; ++i) {
        const unsigned size = accu_grid_packet_size(packets[i]);
        bytes[2 * i] = data_end >> 8;
        bytes[2 * i + 1] = data_end;
        memcpy(bytes + data_end, packets[i], size);
        data_end += size;
    }
    const unsigned pitch = hue ? 6 : 3;
    const unsigned columns = GRID_WIDTH / pitch;
    const unsigned symbols_per_byte = hue ? 2 : 8;
    const unsigned symbol_bits = hue ? 4 : 1;
    const unsigned symbol_mask = (1u << symbol_bits) - 1;
    const uint32_t black = graphics_make_color(0, 0, 0, 255);
    const uint32_t white = graphics_make_color(255, 255, 255, 255);
    uint32_t palette[8] = { black, white };
    const unsigned header = grid_header(count, hue);
    for (unsigned i = 0; i < 16; ++i)
        graphics_draw_box(screen, 10 + i * 6, 16, 6, 6,
                          header & (0x8000u >> i) ? white : black);
    if (hue) {
        for (unsigned i = 0; i < 8; ++i)
            palette[i] = hue_color(i);
        draw_hue_swatches(screen, palette, white);
    } else {
        graphics_draw_box(screen, 133, 16, 16, 6, black);
        graphics_draw_box(screen, 154, 16, 16, 6, white);
    }

    unsigned symbol_index = 0;
    for (unsigned band = 0; band < BANDS; ++band) {
        const unsigned top = GRID_Y + band * (BAND_ROWS * 2 + 4);
        graphics_draw_box(screen, GRID_X - 2, top - 2, GRID_WIDTH + 4, BAND_ROWS * 2 + 4, white);
        graphics_draw_box(screen, GRID_X, top, GRID_WIDTH, BAND_ROWS * 2, black);
        for (unsigned cell = 0; cell < columns * BAND_ROWS; ++cell, ++symbol_index) {
            const unsigned byte = symbol_index / symbols_per_byte;
            if (byte >= data_end)
                break;
            const unsigned shift = 8 - symbol_bits * (1 + symbol_index % symbols_per_byte);
            const unsigned symbol = (bytes[byte] >> shift) & symbol_mask;
            const unsigned x = GRID_X + cell % columns * pitch;
            const unsigned y = top + cell / columns * 2;
            if (hue) {
                /* The band is already black, including zero-valued symbols. */
                if (!symbol)
                    continue;
                /* In the default mapping black replaces purple/purple.
                   Move symbol 2 to the otherwise unused orange/orange pair. */
                const unsigned pair = ACCU64_HUE_PURPLE && symbol == 2 ? 0 : symbol;
                graphics_draw_box(screen, x, y, 3, 2, palette[pair & 7]);
                graphics_draw_box(screen, x + 3, y, 3, 2, palette[(pair & 3) | ((pair & 8) >> 1)]);
            } else if (symbol) {
                graphics_draw_box(screen, x, y, 3, 2, white);
            }
        }
    }
}
