#ifndef ACCU64_SP_IO_FULL_H
#define ACCU64_SP_IO_FULL_H

#ifndef __ASSEMBLER__
#include "accu64.h"

enum { SP_IO_FULL_ID = 1034 };

extern const struct accu_test accu_sp_io_tests[];

struct text_chunk;
void accu_sp_io_emit(unsigned id, struct text_chunk *, void (*)(struct text_chunk *, const char *, ...));
#endif
#endif
