#ifndef ACCU64_REFILL_PAGE_H
#define ACCU64_REFILL_PAGE_H

#include "accu64.h"

enum { REFILL_PAGE_ID = 798, REFILL_PAGE_QUIET_ID = 799 };
struct accu_test_meta;
extern const struct accu_test_meta accu_meta_798;

void accu_refill_page(struct accu_result *);
void accu_refill_page_quiet(struct accu_result *);
struct text_chunk;
void accu_refill_page_emit(unsigned, struct text_chunk *,
                           void (*emit)(struct text_chunk *, const char *, ...));

#endif
