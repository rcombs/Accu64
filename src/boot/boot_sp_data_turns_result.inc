#include "boot_sp_data_turns.h"

static bool bst_alias_data_ok(const struct bst_row *row, unsigned profile, unsigned arm)
{
    const unsigned read = bst_alias_read_word(profile);
    const unsigned write = bst_alias_write_word(read, arm);
    const unsigned description = bst_alias_description(arm);
    const uint32_t value = ~bst_alias_seed(read);
    for (unsigned i = 0; i < 4; ++i) {
        const uint32_t seed = bst_alias_seed(i);
        const uint32_t after = (description & BST_STORE) && i == write ? value : seed;
        if (row->before[i] != seed || row->after[i] != after)
            return false;
    }
    return row->stamp.loaded == bst_alias_loaded(value, arm) &&
           row->stamp.drained == BST_GUARD_HIGH && !row->stamp.mismatch;
}

static void boot_sp_data_turns_result(struct accu_result *result, unsigned profile)
{
    if (!selected_cold_profile(profile)) {
        accu_skip(result, ACCU_SKIP_BOOT_FIXTURE);
        return;
    }

    const struct bst_packet *const packet = (void *)ACCU_IPL3_REFRESH_ADDRESS;
    const bool factor = bst_has_release(profile);
    const bool alias = bst_alias_profile(profile);
    const unsigned expected_visits = bst_visits(profile);
    const unsigned version = bst_version(profile);
    if (packet->magic != BST_MAGIC || packet->version != version || packet->profile != profile ||
        packet->visits > expected_visits) {
        accu_exact(result, BST_BAD_CAPTURE, 0);
        return;
    }

    unsigned failed = packet->flags;
    if (packet->visits != expected_visits || packet->code_bytes != BST_CODE_BYTES ||
        (alias && packet->code_pc != 0xa4000428) ||
        packet->code_pc < 0xa4000040 || packet->code_pc > 0xa4000e40 - BST_CODE_BYTES - 16 ||
        packet->installed != packet->installed_after ||
        ((packet->before.ri_refresh | packet->after.ri_refresh) & ACCU_IPL3_REFRESH_AUTO) ||
        !(packet->enable_value & ACCU_IPL3_REFRESH_AUTO) ||
        packet->before.ri_mode != packet->after.ri_mode ||
        packet->before.ri_config != packet->after.ri_config ||
        packet->before.ri_select != packet->after.ri_select ||
        packet->before.ri_latency != packet->after.ri_latency)
        failed |= BST_BAD_CONTEXT;
    for (unsigned i = 0; i < 4; ++i)
        if (packet->mode[i] != packet->mode_after[i])
            failed |= BST_BAD_CONTEXT;

    /* All timing values are observations. Check only ordering, successful
       training and the data/dependency witnesses. */
    const uint32_t start = packet->before.count;
    const uint32_t end = packet->after.count - start;
    const uint32_t *const release = (const void *)&packet->rows[packet->visits];
    if (end > BST_MAX_COUNT || end > packet->enable_before - start ||
        packet->enable_before - start >= packet->enable_after - start)
        failed |= BST_BAD_TIME;
    for (unsigned i = 0; i < packet->visits; ++i) {
        const struct bst_row *const row = &packet->rows[i];
        const struct bst_stamp *const s = &row->stamp;
        const unsigned arm = bst_arm(profile, i);
        const unsigned description = bst_description(profile, arm);
        const uint32_t value = bst_value(profile, description);
        const uint32_t load_seed = bst_seed_load(value, description);
        const uint32_t final_store = description & BST_TAIL ? value : ~value;
        const uint32_t final_load = description & BST_STORE ? value : load_seed;
        const uint32_t drain = description & BST_MEMORY ? final_store : value;
        if (row->arm != arm ||
            (alias ? !bst_alias_data_ok(row, profile, arm)
                   : s->loaded != value || s->drained != drain || s->mismatch ||
                     row->before[0] != BST_GUARD_LOW || row->before[1] != ~value ||
                     row->before[2] != load_seed || row->before[3] != BST_GUARD_HIGH ||
                     row->after[0] != BST_GUARD_LOW || row->after[1] != final_store ||
                     row->after[2] != final_load || row->after[3] != BST_GUARD_HIGH))
            failed |= BST_BAD_DATA;
        if ((row->ri_before | row->ri_after) & ACCU_IPL3_REFRESH_AUTO)
            failed |= BST_BAD_CONTEXT;
        if (s->open - start >= s->complete - start || s->complete - start > s->drain_open - start ||
            s->drain_open - start >= s->drain_close - start || s->drain_close - start >= end)
            failed |= BST_BAD_TIME;
        if (factor && release[i] - start >= s->open - start)
            failed |= BST_BAD_TIME;
    }

    const size_t bytes = offsetof(struct bst_packet, rows) + packet->visits *
                         (sizeof(struct bst_row) + (factor ? sizeof(uint32_t) : 0));
    accu_boot_probe_record(ACCU_BOOT_COUNT, failed, packet, bytes);
    accu_exact(result, failed, 0);
}
