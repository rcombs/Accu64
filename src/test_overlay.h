#ifndef ACCU64_TEST_OVERLAY_H
#define ACCU64_TEST_OVERLAY_H

#define ACCU_OVERLAY_BASE 0x80080000
#define ACCU_OVERLAY_BYTES 0x40000
#ifndef __ASSEMBLER__
#include "accu64.h"

#define ACCU_CATALOG(table) accu_catalog_##table

accu_test_fn accu_overlay_test(const struct accu_test *);
bool accu_overlay_pin(const struct accu_test *);
#endif
#endif
