#include "boot_sp_absent_read.h"

static void boot_sp_absent_read_result(struct accu_result *result, unsigned profile)
{
    if (!selected_cold_profile(profile) || get_memory_size() != 0x800000) {
        accu_skip(result, ACCU_SKIP_BOOT_FIXTURE);
        return;
    }

    const struct car_packet *const p = (void *)ACCU_IPL3_REFRESH_ADDRESS;
    if (p->magic != CAR_MAGIC || p->version != CAR_VERSION || p->profile != profile || p->visits > CAR_ROWS) {
        accu_exact(result, CAR_BAD_CAPTURE, 0);
        return;
    }

    unsigned failed = p->flags;
    if (p->visits != CAR_ROWS || p->memory_size != 0x800000 ||
        p->installed != 15 || p->installed_after != p->installed ||
        p->code_bytes != BST_CODE_BYTES || p->code_pc < 0xa4000040 ||
        p->code_pc > 0xa4000e40 - BST_CODE_BYTES - 16 ||
        p->store_address != p->code_pc + BST_CODE_BYTES + 4 || p->local_address != p->store_address + 4 ||
        p->installed_address != CAR_RAM_GUARD + 4 || p->absent_address != CAR_ABSENT ||
        ((p->before.ri_refresh | p->after.ri_refresh) & ACCU_IPL3_REFRESH_AUTO) ||
        !(p->enable_value & ACCU_IPL3_REFRESH_AUTO) ||
        ((p->refresh_restored ^ p->enable_value) & ~ACCU_IPL3_REFRESH_BANK) ||
        p->before.ri_mode != p->after.ri_mode || p->before.ri_select != p->after.ri_select ||
        p->before.ri_config != p->after.ri_config || p->before.ri_latency != p->after.ri_latency)
        failed |= CAR_BAD_CONTEXT;

    for (unsigned i = 0; i < 4; ++i)
        if (p->mode[i] != p->mode_after[i] || p->original[i] != p->restored[i])
            failed |= CAR_BAD_DATA;
    for (unsigned i = 0; i < CAR_ABSENT_WORDS; ++i)
        if (p->opening.absent[i] || p->closing.absent[i])
            failed |= CAR_BAD_POPULATION;

    const uint32_t start = p->before.count;
    const uint32_t end = p->after.count - start;
    if (end > BST_MAX_COUNT || end > p->enable_before - start || p->enable_before - start >= p->enable_after - start)
        failed |= CAR_BAD_TIME;
    for (unsigned i = 0; i < p->visits; ++i) {
        const struct car_row *const row = &p->rows[i];
        const struct bst_stamp *const s = &row->stamp.timed;
        const unsigned arm = car_arm(profile, i);
        const unsigned route = arm % CAR_ROUTES;
        const uint32_t word = route == CAR_INSTALLED_ROUTE || route == CAR_DMEM_ROUTE ? CAR_VALUE : 0;
        const uint32_t stored = (arm / CAR_ROUTES) & 1 ? CAR_STORE_WORD : ~CAR_STORE_WORD;
        if (row->arm != arm || row->stamp.store_address != p->store_address ||
            s->loaded != word || s->drained != stored || s->mismatch ||
            row->local_before[0] != BST_GUARD_LOW || row->local_before[1] != ~CAR_STORE_WORD ||
            row->local_before[2] != CAR_VALUE || row->local_before[3] != BST_GUARD_HIGH ||
            row->local_after[0] != BST_GUARD_LOW || row->local_after[1] != stored ||
            row->local_after[2] != CAR_VALUE || row->local_after[3] != BST_GUARD_HIGH ||
            row->installed_after[0] != BST_GUARD_LOW || row->installed_after[1] != CAR_VALUE ||
            row->installed_after[2] != ~CAR_VALUE || row->installed_after[3] != BST_GUARD_HIGH)
            failed |= CAR_BAD_DATA;
        if ((row->ri_before | row->ri_after) & ACCU_IPL3_REFRESH_AUTO)
            failed |= CAR_BAD_CONTEXT;
        if (row->release - start >= s->open - start || s->open - start >= s->complete - start ||
            s->complete - start > s->drain_open - start || s->drain_open - start >= s->drain_close - start ||
            s->drain_close - start >= end)
            failed |= CAR_BAD_TIME;
    }

    const size_t bytes = offsetof(struct car_packet, rows) + p->visits * sizeof(struct car_row);
    accu_boot_probe_record(ACCU_BOOT_COUNT, failed, p, bytes);
    accu_exact(result, failed, 0);
}
