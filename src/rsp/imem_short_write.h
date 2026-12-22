#ifndef ACCU64_IMEM_SHORT_WRITE_H
#define ACCU64_IMEM_SHORT_WRITE_H

#define ISW_LOCAL 0x13f0
#define ISW_SOURCE 8
#define ISW_DESTINATION 12
#define ISW_REPLACEMENT 16
#define ISW_BEFORE 24
#define ISW_OWNER 28
#define ISW_AFTER 32
#define ISW_MUTATED 36
#define ISW_MAILBOX_BYTES 40

#ifndef __ASSEMBLER__
#include "rdp/rdp_test.h"

enum { SP_IMEM_SHORT_WRITE_ID = 1044, SP_IMEM_REFRESH_ID = 1045 };

struct imem_short_write_geometry {
    uint32_t source, end, destination;
};

bool accu_imem_short_write_prepare(struct imem_short_write_geometry *, const uint32_t *code, unsigned words);
bool accu_imem_short_write_payload(void);
void accu_imem_short_write_emit(unsigned id, struct text_chunk *, rdp_text_line);
enum { ACCU_IMEM_REFRESH_STACK_BYTES = 8192, ACCU_IMEM_REFRESH_TRACE_BYTES = 2904 };
void accu_imem_refresh_set_storage(void *);
extern const struct accu_test accu_imem_short_write_tests[];
#endif

#endif
