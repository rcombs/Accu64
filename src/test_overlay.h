#ifndef ACCU64_TEST_OVERLAY_H
#define ACCU64_TEST_OVERLAY_H

/* Leave one I-cache span for the resident catalog while keeping every
   overlay address on its previous cache index. */
#define ACCU_OVERLAY_BASE 0x80084000
#define ACCU_OVERLAY_BYTES 0x40000
#ifndef __ASSEMBLER__
#include "accu64.h"
#include <stddef.h>

#define ACCU_CATALOG(table) accu_catalog_##table

accu_test_fn accu_overlay_test(const struct accu_test *);
bool accu_test_emit(const struct accu_test *, const struct accu_result *,
                    struct text_chunk *, accu_text_line);
/* Return the physical ROM address of a span in the currently loaded overlay,
   or zero when the span is outside that image. This does not access the PI. */
uint32_t accu_overlay_rom_span(const void *, size_t);
bool accu_overlay_pin(const struct accu_test *);
#endif
#endif
