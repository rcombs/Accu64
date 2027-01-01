#ifndef ACCU64_RSP_MEMORY_LAYOUT_H
#define ACCU64_RSP_MEMORY_LAYOUT_H

/* Shared, untimed byte-routing workspaces; the retained packet is separate. */
enum {
    ACCU_rsp_memory_image_OFFSET = 0x10000, ACCU_rsp_memory_image_BYTES = 4096,
    ACCU_rsp_memory_vectors_OFFSET = 0x11000, ACCU_rsp_memory_vectors_BYTES = 32 * 16,
    ACCU_rsp_scalar_expected_OFFSET = 0x12000, ACCU_rsp_scalar_expected_BYTES = 4096,
};

#endif
