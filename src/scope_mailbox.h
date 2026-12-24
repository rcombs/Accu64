#ifndef ACCU64_SCOPE_MAILBOX_H
#define ACCU64_SCOPE_MAILBOX_H

/* One 16-byte selection record at the end of the ROM payload. */
#define ACCU_SCOPE_CONFIG_BYTES 16
#define ACCU_SCOPE_CONFIG_MAGIC 0x41534346 /* ASCF */
#define ACCU_SCOPE_CONFIG_VERSION 1

#define ACCU_SCOPE_MAILBOX_BYTES 64
#define ACCU_SCOPE_MAILBOX_MAGIC 0x41534d42 /* ASMB */
#define ACCU_SCOPE_MAILBOX_VERSION 1

#ifndef __ASSEMBLER__
#include <stdbool.h>
#include <stdint.h>

struct accu_scope_selection {
    uint32_t id, parameter, version;
};

bool accu_scope_read_selection(struct accu_scope_selection *);
#endif

#endif
