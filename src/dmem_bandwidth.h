#ifndef ACCU64_DMEM_BANDWIDTH_H
#define ACCU64_DMEM_BANDWIDTH_H

#include "accu64.h"

enum { DMEM_BW_FIRST = 1021, DMEM_BW_LAST = 1023, DMEM_BW_MAX_ID = 1035, DMEM_BW_BANK_ID = 1036,
       DMEM_BW_MATCH_ID = 1037 };

struct dmem_bw_geometry {
    uint32_t source, span, width, stride, rows, terminal_pc;
};

struct dmem_bw_video {
    uint32_t scanout, start, end;
};

bool accu_dmem_bw_prepare(struct dmem_bw_geometry *);
void accu_dmem_bw_reset(void);
void accu_dmem_bw_start(void);
bool accu_dmem_bw_finish(const struct dmem_bw_geometry *, bool running);

bool accu_dmem_bw_max_prepare(struct dmem_bw_geometry *);
bool accu_dmem_bw_max_reserve(uint32_t first, uint32_t last);
bool accu_dmem_bw_max_stage(struct dmem_bw_geometry *, uint32_t *source, bool save);
bool accu_dmem_bw_match_reserve(void);
bool accu_dmem_bw_match_stage(struct dmem_bw_geometry *, uint32_t, unsigned rows, bool save);
unsigned accu_dmem_bw_payload(unsigned rows, const uint32_t *expected,
                              uint32_t *first, uint32_t *last);

void accu_dmem_bw_video(struct dmem_bw_video *, bool scanout, bool draw);
void accu_dmem_bw_dp_reset(void);
bool accu_dmem_bw_dp_payload(void);

struct text_chunk;
typedef void (*dmem_bw_text_line)(struct text_chunk *, const char *, ...);
void accu_dmem_bw_emit(unsigned id, struct text_chunk *, dmem_bw_text_line);
extern const struct accu_test accu_dmem_bw_tests[];

#endif
