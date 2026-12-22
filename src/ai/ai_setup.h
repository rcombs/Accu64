#ifndef ACCU64_AI_SETUP_H
#define ACCU64_AI_SETUP_H

#include "accu64.h"
#include "rdp/rdp_vi.h"

enum { AI_SETUP_ID = 418, AI_BOOT_SETUP_ID = 419, ACCU_AI_IDLE_SCOPE = 1, ACCU_AI_DIVIDER_SCOPE = 2, AI_CONTINUITY_ID = 420, ACCU_SHORT_DAC_ROWS = 1 };
enum { ACCU_AI_FIRST_DIVIDER = 3, ACCU_AI_FIRST_DIVIDER_LAST = 8 };
enum { ACCU_AI_WRITE_ORDER = 9, ACCU_AI_WRITE_ORDER_LAST = 14 };
struct accu_ai_sample {
    uint32_t status, length, confirmed, mi, mask;
};
struct accu_ai_sample accu_ai_sample_status(void);
void accu_ai_setup_case(struct accu_result *);
void accu_ai_boot_setup(struct accu_result *);
void accu_ai_setup_diagnostic_emit(struct text_chunk *, rdp_vi_text_line);
void accu_ai_boot_setup_emit(struct text_chunk *, rdp_vi_text_line);
void accu_ai_continuity_emit(struct text_chunk *, rdp_vi_text_line);

void accu_ai_stage_setup_descriptor(unsigned length);
void accu_ai_cleanup_setup_descriptor(void);

/* The caller has disabled CPU interrupt dispatch. */
bool accu_ai_finish_empty(void);
bool accu_ai_retrace_ready(struct accu_result *, uint32_t sp);
void accu_ai_setup_emit(struct text_chunk *, rdp_vi_text_line);

#endif
