#ifndef ACCU64_COP1_PACK_H
#define ACCU64_COP1_PACK_H

#include "accu64.h"
#include "rdram_fixtures.h"

enum {
    COP1_FR_ID = 699,
    COP1_PACK_ID = 796,
    COP1_EDGE_ID = 797,
    COP1_CROSS_BANK_ID = 764,
    COP1_MIX_QUIET = 1, COP1_MIX_VISIBLE = 2, COP1_CACHE_TRIPLES = 3,
    COP1_LOAD_SPACING = 4, COP1_TRIPLE_ISSUE = 5, COP1_LOAD_ARITHMETIC = 6, COP1_REFILL_OVERLAP = 7,
    COP1_GROUPED_INTERLOCKS = 8, COP1_REFILL_RECURRENCE = 9, COP1_INTEGER_RECURRENCE = 10,
    COP1_CONVERSION_THROUGHPUT = 11, COP1_CONVERSION_BOUNDARY = 12, COP1_INTEGER_PAIR_PHASE = 13,
    COP1_CONVERSION_OPERANDS = 14, COP1_INTEGER_BACKEDGE = 15, COP1_TRIPLE_REPLACEMENT = 16,
    COP1_REFILL_PREFIX = 17, COP1_REFILL_PREFIX_REVERSE = 18,
    COP1_REFILL_BANK = 19, COP1_REFILL_BANK_REVERSE = 20,
    COP1_REFILL_MIRROR = 21, COP1_REFILL_MIRROR_REVERSE = 22,
    COP1_REFILL_BEAM = 23, COP1_REFILL_BEAM_REVERSE = 24,
    COP1_REFILL_ONE_ROW = 25, COP1_REFILL_ONE_ROW_REVERSE = 26,
    COP1_REFILL_H_END = 27, COP1_REFILL_H_END_REVERSE = 28,
    COP1_REFILL_H_THRESHOLD = 29, COP1_REFILL_H_THRESHOLD_REVERSE = 30, COP1_REFILL_H_WITNESS = 31,
    COP1_REFILL_H_TRANSLATE = 32, COP1_REFILL_H_TRANSLATE_REVERSE = 33,
    COP1_REFILL_H_FIRST_GROUP = 34, COP1_REFILL_H_FIRST_GROUP_REVERSE = 35,
    COP1_REFILL_H_FIRST_LAUNCH = 36, COP1_REFILL_H_FIRST_LAUNCH_REVERSE = 37,
    COP1_WINDOW_INDEX = 0x400,
    COP1_WINDOW_ALIAS = 8192,
    COP1_WINDOW_LINES = 128,
    COP1_WINDOW_LINE = 16,
};

#define accu_cop1_cache_window ACCU_SCRATCH_ARRAY(cop1_cache_window, uint32_t)
void accu_cop1_begin_timing(void);
void accu_cop1_restore_timing(void);
void accu_cop1_zero_store(struct accu_result *);
void accu_vr4300_mult_div(struct accu_result *);
void accu_cop1_pack(struct accu_result *);
void accu_cop1_edges(struct accu_result *);
void accu_cop1_edge_select(struct accu_result *);
void accu_cop1_edges_discard(void);
void accu_cop1_cross_bank(struct accu_result *);
extern const struct accu_test accu_cop1_fr_tests[];
extern const struct accu_test_meta accu_meta_796;

struct text_chunk;
void accu_cop1_pack_emit(unsigned, struct text_chunk *,
                         void (*emit)(struct text_chunk *, const char *, ...));

void accu_cop1_edges_emit(unsigned, struct text_chunk *,
                         void (*emit)(struct text_chunk *, const char *, ...));

#endif
