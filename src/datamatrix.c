/* ECC200 placement adapted from ZXing DefaultPlacement.java.
 * Copyright 2006 Jeremias Maerki.
 * Licensed under the Apache License, Version 2.0; see
 * LICENSES/Apache-2.0.txt and LICENSES/ZXing-NOTICE.txt.
 * Modified for a fixed 48x48 symbol and a C, allocation-free interface.
 */
#include "datamatrix.h"

#include <assert.h>
#include <string.h>

enum { MAP = 44, DATA = 174, ECC = 68 };

static uint8_t multiply(unsigned a, unsigned b)
{
    unsigned result = 0;
    for (; b; b >>= 1) {
        if (b & 1)
            result ^= a;
        a <<= 1;
        if (a & 256)
            a ^= 0x12d;
    }
    return result;
}

static uint8_t randomized(unsigned value, unsigned position)
{
    return value + (149 * position % 255) + 1;
}

static void module(uint8_t *map, int row, int col, uint8_t word, int bit)
{
    if (row < 0) {
        row += MAP;
        col += 4 - ((MAP + 4) % 8);
    }
    if (col < 0) {
        col += MAP;
        row += 4 - ((MAP + 4) % 8);
    }
    assert(row >= 0 && row < MAP && col >= 0 && col < MAP);
    map[row * MAP + col] = (word >> (8 - bit)) & 1;
}

static void utah(uint8_t *map, int r, int c, uint8_t word)
{
    module(map, r - 2, c - 2, word, 1);
    module(map, r - 2, c - 1, word, 2);
    module(map, r - 1, c - 2, word, 3);
    module(map, r - 1, c - 1, word, 4);
    module(map, r - 1, c, word, 5);
    module(map, r, c - 2, word, 6);
    module(map, r, c - 1, word, 7);
    module(map, r, c, word, 8);
}

bool accu_datamatrix(uint8_t out[ACCU_DM_SIZE * ACCU_DM_SIZE],
                     const uint8_t *data, size_t length)
{
    if (!length || length > ACCU_DM_CAPACITY)
        return false;
    uint8_t words[DATA + ECC] = {231}; /* Base256 latch. */
    words[1] = randomized(length, 2);
    for (size_t i = 0; i < length; ++i)
        words[i + 2] = randomized(data[i], i + 3);
    unsigned used = length + 2;
    if (used < DATA)
        words[used++] = 129; /* Return to ASCII padding after Base256. */
    while (used < DATA) {
        unsigned pad = 129 + (149 * (used + 1) % 253) + 1;
        words[used++] = pad > 254 ? pad - 254 : pad;
    }

    /* Generator polynomial (x + alpha^1)...(x + alpha^68), GF(256). */
    uint8_t poly[ECC + 1] = {1};
    unsigned root = 1;
    for (int degree = 1; degree <= ECC; ++degree) {
        root = multiply(root, 2);
        for (int j = degree; j >= 0; --j)
            poly[j] = (j ? poly[j - 1] : 0) ^ multiply(poly[j], root);
    }
    uint8_t remainder[ECC] = {0};
    for (int i = 0; i < DATA; ++i) {
        uint8_t feedback = words[i] ^ remainder[ECC - 1];
        for (int j = ECC - 1; j >= 0; --j)
            remainder[j] = (j ? remainder[j - 1] : 0) ^ multiply(feedback, poly[j]);
    }
    for (int i = 0; i < ECC; ++i)
        words[DATA + i] = remainder[ECC - 1 - i];

    uint8_t map[MAP * MAP];
    memset(map, 255, sizeof map);
    int row = 4, col = 0, pos = 0;
    do {
        /* Only corner cases 1 and 3 can occur for a 44x44 mapping. */
        if ((row == MAP && col == 0) || (row == MAP - 2 && col == 0)) {
            uint8_t word = words[pos++];
            if (row == MAP) {
                module(map, MAP - 1, 0, word, 1);
                module(map, MAP - 1, 1, word, 2);
                module(map, MAP - 1, 2, word, 3);
            } else {
                module(map, MAP - 3, 0, word, 1);
                module(map, MAP - 2, 0, word, 2);
                module(map, MAP - 1, 0, word, 3);
            }
            module(map, 0, MAP - 2, word, 4);
            module(map, 0, MAP - 1, word, 5);
            module(map, 1, MAP - 1, word, 6);
            module(map, 2, MAP - 1, word, 7);
            module(map, 3, MAP - 1, word, 8);
        }
        do {
            if (row < MAP && col >= 0 && map[row * MAP + col] == 255)
                utah(map, row, col, words[pos++]);
            row -= 2;
            col += 2;
        } while (row >= 0 && col < MAP);
        row++;
        col += 3;
        do {
            if (row >= 0 && col < MAP && map[row * MAP + col] == 255)
                utah(map, row, col, words[pos++]);
            row += 2;
            col -= 2;
        } while (row < MAP && col >= 0);
        row += 3;
        col++;
    } while (row < MAP || col < MAP);
    assert(pos == DATA + ECC);

    /* Four 22x22 data regions, each with its own finder/timing border. */
    for (int y = 0; y < ACCU_DM_SIZE; ++y) {
        for (int x = 0; x < ACCU_DM_SIZE; ++x) {
            bool black;
            if (y % 24 == 0)
                black = x % 2 == 0;
            else if (y % 24 == 23 || x % 24 == 0)
                black = true;
            else if (x % 24 == 23)
                black = y % 2 != 0;
            else
                black = map[(y - 1 - 2 * (y / 24)) * MAP + x - 1 - 2 * (x / 24)] == 1;
            out[y * ACCU_DM_SIZE + x] = black;
        }
    }
    return true;
}
