#ifndef ACCU64_IFETCH_LAYOUT_H
#define ACCU64_IFETCH_LAYOUT_H

/* The direct-mapped 16 KiB I-cache repeats these 512-byte groups.
 * Fixed target lines occupy the first three 32-byte indices of a group. */
#define IFETCH_CODE_ALIGN 512
#define IFETCH_TARGET_BYTES 96
#define IFETCH_LINE_BYTES 32

#endif
