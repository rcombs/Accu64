#ifndef ACCU64_AI_SETUP_H
#define ACCU64_AI_SETUP_H

#include "accu64.h"
#include "rdp_vi.h"

enum { AI_SETUP_ID = 418 };
void accu_ai_setup_case(struct accu_result *);
void accu_ai_setup_diagnostic_emit(struct text_chunk *, rdp_vi_text_line);

void accu_ai_stage_setup_descriptor(unsigned length);
void accu_ai_cleanup_setup_descriptor(void);

/* The caller has disabled CPU interrupt dispatch. */
bool accu_ai_finish_empty(void);
bool accu_ai_retrace_ready(struct accu_result *, uint32_t sp);
void accu_ai_setup_emit(struct text_chunk *, rdp_vi_text_line);

#endif
