#ifndef ACCU64_RSP_STORE_ALIAS_H
#define ACCU64_RSP_STORE_ALIAS_H

#include "rdp/rdp_test.h"

#define RSP_STORE_ALIAS_INCLUDED 1
enum { RSP_STORE_ALIAS_ID = 233 };
void accu_rsp_store_alias(struct accu_result *);
void accu_rsp_detail_emit(unsigned id, struct text_chunk *, rdp_text_line);

#endif
