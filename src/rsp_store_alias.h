#ifndef ACCU64_RSP_STORE_ALIAS_H
#define ACCU64_RSP_STORE_ALIAS_H

#include "rdp_test.h"

/* The three combined diagnostics already fill the fixed code region. */
#define RSP_STORE_ALIAS_INCLUDED (!(ACCU64_AI_SETUP_DIAGNOSTIC && ACCU64_CPU_TRAVERSAL && ACCU64_RDP_FROZEN_QUEUE))
enum { RSP_STORE_ALIAS_ID = 233 };
void accu_rsp_store_alias(struct accu_result *);
void accu_rsp_detail_emit(unsigned id, struct text_chunk *, rdp_text_line);

#endif
