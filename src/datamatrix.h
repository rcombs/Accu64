#ifndef ACCU64_DATAMATRIX_H
#define ACCU64_DATAMATRIX_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Fixed ECC200 48x48 symbol, excluding the one-module white quiet zone.
 * Output is one byte per module in top-to-bottom row order; 1 means black.
 * Base256 preserves arbitrary packet bytes, including embedded NULs. */
#define ACCU_DM_SIZE 48
#define ACCU_DM_CAPACITY 172
bool accu_datamatrix(uint8_t out[ACCU_DM_SIZE * ACCU_DM_SIZE],
                     const uint8_t *data, size_t length);

#endif
