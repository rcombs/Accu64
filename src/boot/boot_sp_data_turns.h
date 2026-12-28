#ifndef ACCU64_BOOT_SP_DATA_TURNS_H
#define ACCU64_BOOT_SP_DATA_TURNS_H

#define BST_FORWARD 0x34
#define BST_REVERSE 0x35
#define BST_NO_PROBE 0x36
#define BST_FACTOR_RAM_FORWARD 0x37
#define BST_FACTOR_RAM_REVERSE 0x38
#define BST_FACTOR_DMEM_FORWARD 0x39
#define BST_FACTOR_DMEM_REVERSE 0x3a
#define CAR_FORWARD 0x3b
#define CAR_REVERSE 0x3c
#define BST_ALIAS_LOW_FORWARD 0x3d
#define BST_ALIAS_LOW_REVERSE 0x3e
#define BST_ALIAS_HIGH_FORWARD 0x3f
#define BST_ALIAS_HIGH_REVERSE 0x40

/* The assembler image, and four local guard/data words immediately after it. */
#define BST_CODE_BYTES 0x90
#define BST_GROUP_FIRST 0x14
#define BST_GROUP_SLOTS 5
#define BST_CHECK_LOAD 0x30
#define BST_DRAIN_LOAD 0x44
#define BST_TRACE 0xa4001000
#define BST_RAM 0xa01ff800
#define BST_MAGIC 0x42535431 /* BST1 */
#define BST_VERSION 3
#define BST_FACTOR_VERSION 4
#define BST_ALIAS_VERSION 5
#define BST_VISITS 24
#define BST_FACTOR_VISITS 26
#define BST_ALIAS_VISITS 24
#define BST_FACTOR_VALUE 0x3956a7c8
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
enum {
    BST_STORE = 1, BST_LOAD = 2, BST_TAIL = 4, BST_GAP = 8,
    BST_TEN = 16, BST_ADJACENT = 32, BST_ONES = 64, BST_MEMORY = 7,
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
    struct bst_row rows[BST_FACTOR_VISITS];
};

struct bst_factor_trace {
    struct bst_packet packet;
    uint32_t release[BST_FACTOR_VISITS];
};

static inline bool bst_alias_profile(unsigned profile)
{
    return profile - BST_ALIAS_LOW_FORWARD <= BST_ALIAS_HIGH_REVERSE - BST_ALIAS_LOW_FORWARD;
}

static inline bool boot_sp_data_turns_profile(unsigned profile)
{
    return profile - BST_FORWARD <= BST_ALIAS_HIGH_REVERSE - BST_FORWARD;
}

static inline __attribute__((always_inline)) bool bst_factor_profile(unsigned profile)
{
    return profile - BST_FACTOR_RAM_FORWARD <= BST_FACTOR_DMEM_REVERSE - BST_FACTOR_RAM_FORWARD;
}

static inline bool bst_has_release(unsigned profile)
{
    return bst_factor_profile(profile) || bst_alias_profile(profile);
}

static inline __attribute__((always_inline)) unsigned bst_visits(unsigned profile)
{
    if (profile == BST_NO_PROBE)
        return 0;
    if (bst_alias_profile(profile))
        return BST_ALIAS_VISITS;
    return bst_factor_profile(profile) ? BST_FACTOR_VISITS : BST_VISITS;
}

static inline unsigned bst_version(unsigned profile)
{
    if (bst_alias_profile(profile))
        return BST_ALIAS_VERSION;
    return bst_factor_profile(profile) ? BST_FACTOR_VERSION : BST_VERSION;
}

static inline unsigned bst_arm(unsigned profile, unsigned visit)
{
    const bool reverse = profile == BST_REVERSE || profile == BST_FACTOR_RAM_REVERSE ||
                         profile == BST_FACTOR_DMEM_REVERSE || profile == BST_ALIAS_LOW_REVERSE ||
                         profile == BST_ALIAS_HIGH_REVERSE;
    return reverse ? bst_visits(profile) - 1 - visit : visit;
}

static inline __attribute__((always_inline)) unsigned bst_description(unsigned profile, unsigned arm)
{
    if (!bst_factor_profile(profile)) {
        return BST_ADJACENT | (arm % BST_ROUTES == BST_REG_ROUTE ? 0 : BST_MEMORY) |
               ((arm / BST_ROUTES) & 1 ? BST_GAP : 0) |
               ((arm / (2 * BST_ROUTES)) & 1 ? BST_TEN : 0) |
               (arm >= 4 * BST_ROUTES ? BST_ONES : 0);
    }
    if (arm < 16)
        return (arm & BST_MEMORY) | (arm >= 8 ? BST_TEN : 0);
    const unsigned length = arm & 1 ? BST_TEN : 0;
    if (arm < 20)
        return length | BST_GAP | (arm < 18 ? BST_STORE | BST_LOAD : BST_MEMORY);
    return length | BST_ADJACENT | (arm < 22 ? 0 : arm < 24 ? BST_STORE : BST_MEMORY);
}

static inline unsigned bst_alias_description(unsigned arm)
{
    return BST_TEN | (arm & (BST_STORE | BST_LOAD)) | ((arm & 4) ? BST_GAP : 0);
}

static inline uint32_t bst_value(unsigned profile, unsigned description)
{
    return bst_factor_profile(profile) ? BST_FACTOR_VALUE : description & BST_ONES ? UINT32_MAX : 0;
}

static inline uint32_t bst_seed_load(uint32_t value, unsigned description)
{
    return (description & (BST_STORE | BST_LOAD)) == BST_LOAD ? value : ~value;
}

static inline unsigned bst_alias_read_word(unsigned profile)
{
    return 2 + (profile - BST_ALIAS_LOW_FORWARD) / 2;
}

static inline unsigned bst_alias_write_word(unsigned read, unsigned arm)
{
    /* Same word, opposite word in the beat, then the same lane one beat below. */
    return read ^ (arm / 8);
}

static inline uint32_t bst_alias_seed(unsigned word)
{
    return ~(BST_FACTOR_VALUE ^ ((word ^ 2) * 0x01010101u));
}

static inline uint32_t bst_alias_loaded(uint32_t value, unsigned arm)
{
    return (arm & BST_STORE) && arm / 8 == 0 ? value : ~value;
}
#endif
#endif
