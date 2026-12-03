#ifndef ACCU64_DEVICE_OVERLAP_H
#define ACCU64_DEVICE_OVERLAP_H

#include "accu64.h"

enum { SI_SP_DP_ID = 1020, SI_SP_AI_ID = 1024, SI_AI_DP_ID = 1026, OVERLAP_REPEATS = 3 };
enum {
    OVERLAP_FIRST_WIDTH = 4096, OVERLAP_FIRST_ROWS = 125, OVERLAP_FIRST_SKIP = 8,
    OVERLAP_SECOND_WIDTH = 32, OVERLAP_SECOND_ROWS = 64, OVERLAP_SECOND_SKIP = 32,
    OVERLAP_SECOND_DEST = 0x300,
    OVERLAP_TAG_DEST = 0x1f00, OVERLAP_TAG_BYTES = 64,
};

struct overlap_sp_geometry {
    uint32_t first, first_end, second, second_end, launch_pc, terminal_pc;
};

bool accu_overlap_si_claim(struct accu_result *, unsigned *connected);
bool accu_overlap_si_stage(void);
uint32_t accu_overlap_si_finish(unsigned connected, uint32_t *reply);
void accu_overlap_si_restore(void);

bool accu_overlap_sp_claim(struct accu_result *);
__attribute__((cold)) bool accu_overlap_sp_prepare(struct overlap_sp_geometry *, bool normal);
void accu_overlap_sp_reset(bool normal);
void accu_overlap_sp_launch(bool normal);
void accu_overlap_sp_delay(unsigned loops);
__attribute__((cold)) bool accu_overlap_sp_payload(uint32_t *tags);
void accu_overlap_sp_restore(void);

__attribute__((cold)) bool accu_overlap_ai_claim(struct accu_result *);
void accu_overlap_ai_start(bool active);
bool accu_overlap_ai_drain(void);
void accu_overlap_ai_restore(void);

struct text_chunk;
typedef void (*overlap_text_line)(struct text_chunk *, const char *, ...);
__attribute__((cold)) void accu_overlap_emit(unsigned id, struct text_chunk *, overlap_text_line);
extern const struct accu_test accu_overlap_tests[];

#endif
