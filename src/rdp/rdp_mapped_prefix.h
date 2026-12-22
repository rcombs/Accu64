#ifndef ACCU64_RDP_MAPPED_PREFIX_H
#define ACCU64_RDP_MAPPED_PREFIX_H

/* #1157 and #1162 use this exact opening in the opaque workspace. */
enum {
    RDP_MAPPED_COMMANDS = 0x10000,
    RDP_MAPPED_SOURCE = 0x19400,
    RDP_MAPPED_READ_BYTES = 320,
    RDP_MAPPED_NOP_BYTES = 1536,
};

#endif
