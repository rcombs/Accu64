/* Staged in the opt-in RDK loader after the shared BST1 guards. */
#include "boot_sp_absent_read.h"

#define CAR_LOADER __attribute__((noipa, section(".accu_boot_refresh")))
extern const uint32_t car_image[], car_templates[];

_Static_assert(BST_TRACE + sizeof(struct car_packet) <= 0xa4001800 &&
               CAR_RAM_GUARD + 4 + 0x800000 == CAR_ABSENT &&
               CAR_RAM_GUARD + 16 <= 0xa0400000,
               "CAR1 ledger and installed alias guard");
_Static_assert(offsetof(struct car_stamp, store_address) == CAR_STORE_ADDRESS,
               "CAR1 timed word layout");

static CAR_LOADER bool car_types(volatile struct car_inventory *snapshot)
{
    snapshot->mi_version = *MI_VERSION;
    snapshot->mi_mode = *MI_MODE;
    /* TYPE is an even, readable register in both the installed and
       absent selectors. These witnesses need no MI mode writes. */
    if (snapshot->mi_version != 0x02020102 || (snapshot->mi_mode & 0x380))
        return false;

    static const uint32_t selectors[CAR_SELECTORS] = {
        0xa3f00000, 0xa3f00800, 0xa3f01000, 0xa3f01800,
        0xa3f02000, 0xa3f02800, 0xa3f7fc00,
    };
    bool present = true;
    for (unsigned i = 0; i < CAR_SELECTORS; ++i) {
        const uint32_t type = bst_read(selectors[i]);
        snapshot->types[i] = type;
        present &= i < 4 ? type && type != UINT32_MAX : !type;
    }
    return present;
}

static CAR_LOADER bool car_zero_words(volatile struct car_inventory *snapshot)
{
    for (unsigned i = 0; i < CAR_ABSENT_WORDS; ++i) {
        uint32_t donor, value;
        const uintptr_t address = CAR_ABSENT + 4 * i;
        /* Match the installed-to-unmapped read order of the SAM1 witness.
           The donor remains the known nonzero installed alias guard. */
        asm volatile (".set push\n.set noreorder\n"
                      "lw %0,0(%2)\nlw %1,0(%3)\n.set pop"
                      : "=&r"(donor), "=r"(value)
                      : "r"(CAR_RAM_GUARD + 4u), "r"(address) : "memory");
        snapshot->absent[i] = value;
        if (value)
            return false;
    }
    return true;
}

static CAR_LOADER bool car_installed_guard(const volatile uint32_t *words)
{
    return words[0] == BST_GUARD_LOW && words[1] == CAR_VALUE &&
           words[2] == ~CAR_VALUE && words[3] == BST_GUARD_HIGH;
}

static CAR_LOADER unsigned car_visit(volatile struct car_row *row, unsigned arm)
{
    typedef void (*car_call)(uintptr_t, uint32_t, unsigned, volatile struct car_stamp *);
    const unsigned route = arm % CAR_ROUTES;
    const bool store = (arm / CAR_ROUTES) & 1;
    const unsigned groups = arm >= 2 * CAR_ROUTES ? 10 : 1;
    const uint32_t value = route == CAR_INSTALLED_ROUTE || route == CAR_DMEM_ROUTE ? CAR_VALUE : 0;
    volatile uint32_t *const code = bst_dmem_workspace;
    volatile uint32_t *const local = code + BST_CODE_BYTES / 4;
    const uintptr_t address = route == CAR_UNMAPPED_ROUTE ? CAR_ABSENT :
                              route == CAR_INSTALLED_ROUTE ? CAR_RAM_GUARD + 4 : (uintptr_t)&local[2];

    row->arm = arm;
    row->stamp.store_address = (uintptr_t)&local[1];
    code[CAR_PRED_SLOT / 4] = store ? car_templates[0] : car_image[CAR_PRED_SLOT / 4];
    code[CAR_LOAD_SLOT / 4] = route == CAR_REG_ROUTE ? car_image[CAR_LOAD_SLOT / 4] : car_templates[1];
    local[0] = BST_GUARD_LOW;
    local[1] = ~CAR_STORE_WORD;
    local[2] = CAR_VALUE;
    local[3] = BST_GUARD_HIGH;
    asm volatile ("sync" ::: "memory");
    for (unsigned i = 0; i < 4; ++i)
        row->local_before[i] = local[i];
    row->ri_before = *RI_REFRESH;
    if ((row->ri_before & RI_REFRESH_AUTO) || row->local_before[0] != BST_GUARD_LOW ||
        row->local_before[1] != ~CAR_STORE_WORD || row->local_before[2] != CAR_VALUE ||
        row->local_before[3] != BST_GUARD_HIGH) {
        row->stamp.timed = (struct bst_stamp){0};
        row->release = 0;
        row->ri_after = row->ri_before;
        for (unsigned i = 0; i < 4; ++i) {
            row->local_after[i] = row->local_before[i];
            row->installed_after[i] = bst_read(CAR_RAM_GUARD + 4 * i);
        }
        return row->ri_before & RI_REFRESH_AUTO ? CAR_BAD_CONTEXT : CAR_BAD_DATA;
    }

    car_call call = (car_call)code;
    asm volatile ("" : "+r"(call));
    const uint32_t release = C0_COUNT();
    call(address, value, groups, &row->stamp);
    row->ri_after = *RI_REFRESH;
    row->release = release;
    for (unsigned i = 0; i < 4; ++i) {
        row->local_after[i] = local[i];
        row->installed_after[i] = bst_read(CAR_RAM_GUARD + 4 * i);
    }
    if (row->ri_after & RI_REFRESH_AUTO)
        return CAR_BAD_CONTEXT;
    if (!car_installed_guard(row->installed_after) || row->stamp.timed.mismatch)
        return CAR_BAD_DATA;
    return 0;
}

static CAR_LOADER void car_run(volatile struct car_packet *trace)
{
    /* The ordinary loader has calibrated all four installed chips. The
       remaining guards precede even the first unpopulated data read. */
    if (!car_types(&trace->opening)) {
        trace->flags = CAR_BAD_POPULATION;
        return;
    }

    volatile uint32_t *const installed = (void *)CAR_RAM_GUARD;
    for (unsigned i = 0; i < 4; ++i)
        trace->original[i] = installed[i];
    installed[0] = BST_GUARD_LOW;
    installed[1] = CAR_VALUE;
    installed[2] = ~CAR_VALUE;
    installed[3] = BST_GUARD_HIGH;
    asm volatile ("sync" ::: "memory");

    if (!car_installed_guard(installed) || !car_zero_words(&trace->opening)) {
        trace->flags = CAR_BAD_POPULATION;
    } else {
        volatile uint32_t *const code = bst_dmem_workspace;
        for (unsigned i = 0; i < BST_CODE_BYTES / 4; ++i)
            code[i] = car_image[i];
        for (unsigned i = 0; i < CAR_ROWS; ++i) {
            if (C0_COUNT() - trace->before.count >= BST_MAX_COUNT) {
                trace->flags = CAR_BAD_TIME;
                break;
            }
            trace->flags = car_visit(&trace->rows[i], car_arm(trace->profile, i));
            ++trace->visits;
            if (trace->flags)
                break;
        }
        if (!trace->flags) {
            if ((*RI_REFRESH & RI_REFRESH_AUTO) || !(*SP_STATUS & 1) || *SP_DMA_FULL || *SP_DMA_BUSY) {
                trace->flags = CAR_BAD_CONTEXT;
            } else {
                if (!car_types(&trace->closing) || trace->closing.mi_mode != trace->opening.mi_mode ||
                    !car_zero_words(&trace->closing))
                    trace->flags |= CAR_BAD_POPULATION;
                for (unsigned i = 0; i < CAR_SELECTORS; ++i)
                    if (trace->opening.types[i] != trace->closing.types[i])
                        trace->flags |= CAR_BAD_POPULATION;
            }
        }
    }

    for (unsigned i = 0; i < 4; ++i)
        installed[i] = trace->original[i];
    asm volatile ("sync" ::: "memory");
    for (unsigned i = 0; i < 4; ++i) {
        trace->restored[i] = installed[i];
        if (trace->restored[i] != trace->original[i])
            trace->flags |= CAR_BAD_DATA;
    }
}

static CAR_LOADER void boot_sp_absent_read_enable(unsigned profile, unsigned memory_size, uint32_t enable)
{
    /* In the invalid case resume ordinary startup without using IMEM. */
    if (!(*SP_STATUS & 1) || *SP_DMA_FULL || *SP_DMA_BUSY) {
        *RI_REFRESH = enable;
        (void)*RI_REFRESH;
        return;
    }
    volatile struct car_packet *const trace = (void *)BST_TRACE;
    const volatile struct accu_ipl3_mode *const mode = (void *)ACCU_IPL3_MODE_ADDRESS;
    volatile uint32_t *const header = (volatile void *)trace;
    for (unsigned i = 0; i < offsetof(struct car_packet, rows) / 4; ++i)
        header[i] = 0;
    trace->version = CAR_VERSION;
    trace->profile = profile;
    trace->memory_size = memory_size;
    trace->code_pc = (uintptr_t)bst_dmem_workspace;
    trace->code_bytes = BST_CODE_BYTES;
    trace->installed = mode->installed;
    trace->absent_address = CAR_ABSENT;
    trace->installed_address = CAR_RAM_GUARD + 4;
    trace->store_address = trace->code_pc + BST_CODE_BYTES + 4;
    trace->local_address = trace->store_address + 4;
    bst_state(&trace->before);
    if (!bst_quiet(&trace->before) || mode->magic != ACCU_IPL3_MODE_MAGIC ||
        memory_size != 0x800000 || trace->installed != 15) {
        trace->flags = CAR_BAD_CONTEXT;
    } else {
        for (unsigned i = 0; i < 4; ++i) {
            trace->mode[i] = mode->command[i];
            if ((trace->mode[i] & ~byteswap32(CCVALUE(63))) != byteswap32(0xc6))
                trace->flags |= CAR_BAD_CONTEXT;
        }
        if (!trace->flags)
            car_run(trace);
    }

    bst_state(&trace->after);
    trace->installed_after = mode->installed;
    if (trace->installed_after == 15)
        for (unsigned i = 0; i < 4; ++i)
            trace->mode_after[i] = mode->command[i];
    if (!bst_quiet(&trace->after) ||
        trace->before.dp_start != trace->after.dp_start ||
        trace->before.dp_end != trace->after.dp_end ||
        trace->before.dp_current != trace->after.dp_current ||
        trace->before.dp_buf != trace->after.dp_buf ||
        trace->before.dp_tmem != trace->after.dp_tmem)
        trace->flags |= CAR_BAD_CONTEXT;
    trace->enable_value = enable;
    trace->enable_before = C0_COUNT();
    *RI_REFRESH = enable;
    trace->refresh_restored = *RI_REFRESH;
    trace->enable_after = C0_COUNT();
    trace->magic = CAR_MAGIC;
}
#undef CAR_LOADER
