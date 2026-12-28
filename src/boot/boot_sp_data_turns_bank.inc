/* Included by Stage 1's rdram.c only for the existing IMEM diagnostic build. */
#include "boot_sp_data_turns.h"

#define BST_LOADER __attribute__((noipa, section(".accu_boot_refresh")))
extern uint32_t bst_dmem_workspace[];
extern const uint32_t bst_memory_tight[], bst_memory_gap[], bst_reg_tight[], bst_reg_gap[];
extern const uint32_t bst_factor[], bst_adjacent[], bst_factor_templates[];
extern const uint32_t bst_alias_stores[], bst_alias_loads[], bst_alias_templates[];

/* The factorial selectors finish ordinary manual calibration. The IMEM
   automatic-mode leaves and other diagnostic ledgers are idle here. */
_Static_assert(BST_TRACE + sizeof(struct bst_factor_trace) <= 0xa4002000,
               "BST1 and its successor fit the profile-exclusive IMEM ledger");
_Static_assert(BST_RAM + 16 <= 0xa0200000, "BST1 uses only the first calibrated chip");
_Static_assert(BST_RAM - 4 >= 0xa0000400 && BST_RAM + 20 <= 0xa0200000,
               "The alias probe and guards fit the first calibrated chip");

typedef void (*bst_call)(volatile uint32_t *, uint32_t, unsigned,
                         volatile struct bst_stamp *);

static inline __attribute__((always_inline)) uint32_t bst_read(uintptr_t address)
{
    return *(const volatile uint32_t *)address;
}

static BST_LOADER void bst_state(volatile struct bst_state *state)
{
    uint32_t status;
    asm volatile ("mfc0 %0,$12" : "=r"(status));
    state->count = C0_COUNT();
    state->status = status;
    state->ri_mode = *RI_MODE;
    state->ri_config = *RI_CONFIG;
    state->ri_select = *RI_SELECT;
    state->ri_refresh = *RI_REFRESH;
    state->ri_latency = *RI_LATENCY;
    state->vi = bst_read(0xa4400000);
    state->sp = *SP_STATUS;
    state->sp_full = *SP_DMA_FULL;
    state->sp_busy = *SP_DMA_BUSY;
    state->ai = bst_read(0xa450000c);
    state->si = bst_read(0xa4800018);
    state->pi = *PI_STATUS;
    state->dp = bst_read(0xa410000c);
    state->mi = bst_read(0xa4300008);
    state->dp_end = bst_read(0xa4100004);
    state->dp_current = bst_read(0xa4100008);
    state->dp_pipe = bst_read(0xa4100018);
    state->dp_tmem = bst_read(0xa410001c);
    state->dp_start = bst_read(0xa4100000);
    state->dp_buf = bst_read(0xa4100014);
}

static BST_LOADER bool bst_quiet(const volatile struct bst_state *s)
{
    /* On direct cold boot DPC_END and PIPE_BUSY can be stale with no
       valid range. Guard admission and check the fetch witnesses across
       the sweep. Keep the free-running pipe counter as a raw witness. */
    return !(s->status & 1) && s->ri_mode == RI_MODE_STANDARD &&
           s->ri_config == 0x20 && s->ri_select == RI_SELECT_RX_TX &&
           !(s->ri_refresh & RI_REFRESH_AUTO) && !(s->vi & 3) &&
           (s->sp & 1) && !s->sp_full && !s->sp_busy &&
           !(s->ai & 0xc0000000) && !(s->si & 3) && !(s->pi & 3) &&
           !(s->dp & 0x750);
}

static BST_LOADER void bst_factor_slots(volatile uint32_t *code, unsigned description)
{
    enum { STORE_SHAM, LOAD_SHAM, TAIL_SHAM, ACCUMULATE };
    const unsigned start = BST_GROUP_FIRST / 4;
    const unsigned gap = (description & BST_GAP) != 0;
    const uint32_t *const prefix = description & BST_ADJACENT ? bst_adjacent : bst_factor;
    code[2] = prefix[2];
    code[4] = prefix[4];
    code[start] = description & BST_STORE ? bst_factor[start] : bst_factor_templates[STORE_SHAM];
    code[start + 1 + gap] = description & BST_LOAD ? bst_factor[start + 1] : bst_factor_templates[LOAD_SHAM];
    const uint32_t store = description & BST_TAIL ? bst_factor[start + 2] : bst_factor_templates[TAIL_SHAM];
    code[start + 2 + gap] = store;
    code[start + 3 + gap] = store;
    code[start + (gap ? 1 : 4)] = bst_factor_templates[ACCUMULATE];
    code[BST_DRAIN_LOAD / 4] = description & BST_MEMORY ? bst_factor[BST_DRAIN_LOAD / 4]
                                                       : bst_reg_tight[BST_DRAIN_LOAD / 4];
}

static BST_LOADER unsigned bst_visit(volatile struct bst_row *row, unsigned profile, unsigned arm,
                                    volatile uint32_t *opening)
{
    const unsigned description = bst_description(profile, arm);
    const bool factor = bst_factor_profile(profile);
    const bool use_ram = factor ? profile <= BST_FACTOR_RAM_REVERSE : arm % BST_ROUTES == BST_RAM_ROUTE;
    const uint32_t value = bst_value(profile, description);
    const uint32_t load_seed = bst_seed_load(value, description);
    volatile uint32_t *const code = bst_dmem_workspace;
    volatile uint32_t *const data = use_ram
        ? (void *)BST_RAM : (void *)((uintptr_t)code + BST_CODE_BYTES);
    row->arm = arm;
    if (factor) {
        bst_factor_slots(code, description);
    } else {
        const bool gap = (description & BST_GAP) != 0;
        const uint32_t *const image = description & BST_MEMORY
            ? (gap ? bst_memory_gap : bst_memory_tight) : (gap ? bst_reg_gap : bst_reg_tight);
        #pragma GCC unroll 5
        for (unsigned i = BST_GROUP_FIRST / 4; i < BST_GROUP_FIRST / 4 + BST_GROUP_SLOTS; ++i)
            code[i] = image[i];
        code[BST_DRAIN_LOAD / 4] = image[BST_DRAIN_LOAD / 4];
    }

    /* Seed a word on each side. The scratch is never read by the loader
       and the normal post-training clear still covers it. */
    data[0] = BST_GUARD_LOW;
    data[1] = ~value;
    data[2] = load_seed;
    data[3] = BST_GUARD_HIGH;
    asm volatile ("sync" ::: "memory");
    #pragma GCC unroll 4
    for (unsigned i = 0; i < 4; ++i)
        row->before[i] = data[i];
    row->ri_before = *RI_REFRESH;
    if ((row->ri_before & RI_REFRESH_AUTO) || row->before[0] != BST_GUARD_LOW ||
        row->before[1] != ~value || row->before[2] != load_seed || row->before[3] != BST_GUARD_HIGH) {
        row->stamp = (struct bst_stamp){0};
        row->ri_after = row->ri_before;
        for (unsigned i = 0; i < 4; ++i)
            row->after[i] = row->before[i];
        if (opening)
            *opening = 0;
        return row->ri_before & RI_REFRESH_AUTO ? BST_BAD_CONTEXT : BST_BAD_DATA;
    }
    bst_call call = (bst_call)code;
    asm volatile ("" : "+r"(call));
    const uint32_t release = C0_COUNT();
    call(data + 1, value, description & BST_TEN ? 10 : 1, &row->stamp);
    row->ri_after = *RI_REFRESH;
    if (opening)
        *opening = release;
    #pragma GCC unroll 4
    for (unsigned i = 0; i < 4; ++i)
        row->after[i] = data[i];
    return row->ri_after & RI_REFRESH_AUTO ? BST_BAD_CONTEXT : 0;
}

static BST_LOADER unsigned bst_alias_visit(volatile struct bst_row *row, unsigned profile, unsigned arm,
                                          volatile uint32_t *opening)
{
    enum { EXPECT_OLD, EXPECT_NEW, LOAD_SHAM, CHECK_LOAD, FIXED_DRAIN };
    const unsigned description = bst_alias_description(arm);
    const unsigned read = bst_alias_read_word(profile);
    const unsigned write = bst_alias_write_word(read, arm);
    const uint32_t value = ~bst_alias_seed(read);
    const unsigned start = BST_GROUP_FIRST / 4;
    const unsigned gap = (description & BST_GAP) != 0;
    volatile uint32_t *const data = (void *)BST_RAM;
    volatile uint32_t *const code = bst_dmem_workspace;

    /* Keep the branch, Count and drain cuts fixed. Only the two operation
       slots, the independent gap and the expected value change. */
    bst_factor_slots(code, description);
    code[4] = bst_alias_templates[bst_alias_loaded(value, arm) == value ? EXPECT_NEW : EXPECT_OLD];
    if (description & BST_STORE)
        code[start] = bst_alias_stores[write];
    code[start + 1 + gap] = description & BST_LOAD ? bst_alias_loads[read - 2]
                                                  : bst_alias_templates[LOAD_SHAM];
    code[BST_CHECK_LOAD / 4] = bst_alias_templates[CHECK_LOAD];
    code[BST_DRAIN_LOAD / 4] = bst_alias_templates[FIXED_DRAIN];

    /* Every mask starts with identical data and a read of the same open row.
       The outer words are guards. The upper one is also the fixed drain. */
    row->arm = arm;
    data[-1] = BST_GUARD_LOW;
    data[4] = BST_GUARD_HIGH;
    for (unsigned i = 0; i < 4; ++i)
        data[i] = bst_alias_seed(i);
    asm volatile ("sync" ::: "memory");
    bool intact = data[-1] == BST_GUARD_LOW && data[4] == BST_GUARD_HIGH;
    for (unsigned i = 0; i < 4; ++i) {
        row->before[i] = data[i];
        intact &= row->before[i] == bst_alias_seed(i);
    }
    row->ri_before = *RI_REFRESH;
    if (!intact || (row->ri_before & RI_REFRESH_AUTO)) {
        row->stamp = (struct bst_stamp){0};
        row->ri_after = row->ri_before;
        for (unsigned i = 0; i < 4; ++i)
            row->after[i] = row->before[i];
        *opening = 0;
        return row->ri_before & RI_REFRESH_AUTO ? BST_BAD_CONTEXT : BST_BAD_DATA;
    }

    bst_call call = (bst_call)code;
    asm volatile ("" : "+r"(call));
    const uint32_t release = C0_COUNT();
    call(data, value, 10, &row->stamp);
    row->ri_after = *RI_REFRESH;
    *opening = release;
    for (unsigned i = 0; i < 4; ++i)
        row->after[i] = data[i];
    if (row->ri_after & RI_REFRESH_AUTO)
        return BST_BAD_CONTEXT;
    return data[-1] == BST_GUARD_LOW && data[4] == BST_GUARD_HIGH ? 0 : BST_BAD_DATA;
}

static BST_LOADER void boot_sp_data_turns_enable(uint32_t profile, unsigned memory_size, uint32_t enable)
{
    /* Calibration and final per-chip geometry checks have returned.
       Stage 1 will never call its MODE writer again on this boot. The
       linker reserves that writer's DMEM workspace for the sampler. */
    volatile struct bst_factor_trace *const live = (void *)BST_TRACE;
    volatile struct bst_packet *const trace = &live->packet;
    const volatile struct accu_ipl3_mode *const mode = (void *)ACCU_IPL3_MODE_ADDRESS;
    const bool factor = bst_has_release(profile);
    trace->magic = 0;
    trace->version = bst_version(profile);
    trace->profile = profile;
    trace->flags = 0;
    trace->visits = 0;
    trace->memory_size = memory_size;
    trace->code_pc = (uintptr_t)bst_dmem_workspace;
    trace->code_bytes = BST_CODE_BYTES;
    trace->installed = mode->installed;
    for (unsigned i = 0; i < 4; ++i)
        trace->mode[i] = (mode->installed & (1u << i)) ? mode->command[i] : 0;

    bst_state(&trace->before);
    if (!bst_quiet(&trace->before) || mode->magic != ACCU_IPL3_MODE_MAGIC ||
        (memory_size != 0x400000 && memory_size != 0x800000) ||
        trace->installed != ((1u << (memory_size >> 21)) - 1) ||
        (trace->mode[0] & ~byteswap32(CCVALUE(63))) != byteswap32(0xc6)) {
        trace->flags = BST_BAD_CONTEXT;
    } else if (profile != BST_NO_PROBE) {
        volatile uint32_t *const code = bst_dmem_workspace;
        const uint32_t *const image = factor ? bst_factor : bst_memory_tight;
        for (unsigned i = 0; i < BST_CODE_BYTES / 4; ++i)
            code[i] = image[i];
        const unsigned total = bst_visits(profile);
        for (unsigned i = 0; i < total; ++i) {
            if (C0_COUNT() - trace->before.count >= BST_MAX_COUNT) {
                trace->flags = BST_BAD_TIME;
                break;
            }
            unsigned arm = bst_arm(profile, i);
            trace->flags = bst_alias_profile(profile)
                ? bst_alias_visit(&trace->rows[i], profile, arm, &live->release[i])
                : bst_visit(&trace->rows[i], profile, arm, factor ? &live->release[i] : 0);
            ++trace->visits;
            if (trace->flags)
                break;
        }
    }
    bst_state(&trace->after);
    if (!bst_quiet(&trace->after) ||
        trace->before.dp_start != trace->after.dp_start ||
        trace->before.dp_end != trace->after.dp_end ||
        trace->before.dp_current != trace->after.dp_current ||
        trace->before.dp_buf != trace->after.dp_buf ||
        trace->before.dp_tmem != trace->after.dp_tmem)
        trace->flags |= BST_BAD_CONTEXT;
    trace->installed_after = mode->installed;
    for (unsigned i = 0; i < 4; ++i)
        trace->mode_after[i] = (mode->installed & (1u << i)) ? mode->command[i] : 0;
    trace->enable_value = enable;
    trace->enable_before = C0_COUNT();
    *RI_REFRESH = enable;
    (void)*RI_REFRESH;
    trace->enable_after = C0_COUNT();
    trace->magic = BST_MAGIC;
}
#undef BST_LOADER
