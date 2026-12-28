#ifndef ACCU64_BOOT_SP_DATA_TURNS_H
#define ACCU64_BOOT_SP_DATA_TURNS_H

#define BST_FORWARD 0x34
#define BST_REVERSE 0x35
#define BST_NO_PROBE 0x36

/* The assembler image, and four local guard/data words immediately after it. */
#define BST_CODE_BYTES 0x90
#define BST_GROUP_FIRST 0x14
#define BST_GROUP_SLOTS 5
#define BST_DRAIN_LOAD 0x44
#define BST_TRACE 0xa4001000
#define BST_RAM 0xa01ff800
#define BST_MAGIC 0x42535431 /* BST1 */
#define BST_VERSION 3
#define BST_VISITS 24
#define BST_GUARD_LOW 0x936d8a4b
#define BST_GUARD_HIGH 0x2ca712e5

/* Bound the extension to the normal calibration window. */
#define BST_MAX_COUNT 0x100000

#ifndef __ASSEMBLER__
#include <stdbool.h>
#include <stdint.h>

enum {
    BST_RAM_ROUTE, BST_DMEM_ROUTE, BST_REG_ROUTE, BST_ROUTES,
    BST_BAD_CONTEXT = 1, BST_BAD_DATA = 2, BST_BAD_TIME = 4, BST_BAD_CAPTURE = 8
};

struct bst_stamp {
    uint32_t open, complete, drain_open, drain_close, loaded, drained, mismatch;
};

struct bst_row {
    uint32_t arm, ri_before, ri_after;
    struct bst_stamp stamp;
    uint32_t before[4], after[4];
};

struct bst_state {
    uint32_t count, status, ri_mode, ri_config, ri_select, ri_refresh, ri_latency;
    uint32_t vi, sp, sp_full, sp_busy, ai, si, pi, dp, mi;
    uint32_t dp_end, dp_current, dp_pipe, dp_tmem, dp_start, dp_buf;
};

struct bst_packet {
    uint32_t magic, version, profile, flags, visits, memory_size, code_pc, code_bytes;
    uint32_t installed, mode[4], installed_after, mode_after[4];
    uint32_t enable_before, enable_value, enable_after;
    struct bst_state before, after;
    struct bst_row rows[BST_VISITS];
};

static inline bool boot_sp_data_turns_profile(unsigned profile)
{
    return profile - BST_FORWARD <= BST_NO_PROBE - BST_FORWARD;
}
#endif
#endif
