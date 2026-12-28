#include "boot_sp_data_turns.h"

static void boot_sp_data_turns_result(struct accu_result *result, unsigned profile)
{
    if (!selected_cold_profile(profile)) {
        accu_skip(result, ACCU_SKIP_BOOT_FIXTURE);
        return;
    }

    const struct bst_packet *const packet = (void *)ACCU_IPL3_REFRESH_ADDRESS;
    if (packet->magic != BST_MAGIC || packet->version != BST_VERSION || packet->profile != profile ||
        packet->visits > BST_VISITS) {
        accu_exact(result, BST_BAD_CAPTURE, 0);
        return;
    }

    unsigned failed = packet->flags;
    const unsigned expected_visits = profile == BST_NO_PROBE ? 0 : BST_VISITS;
    if (packet->visits != expected_visits || packet->code_bytes != BST_CODE_BYTES ||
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
    if (end > BST_MAX_COUNT || end > packet->enable_before - start ||
        packet->enable_before - start >= packet->enable_after - start)
        failed |= BST_BAD_TIME;
    for (unsigned i = 0; i < packet->visits; ++i) {
        const struct bst_row *const row = &packet->rows[i];
        const struct bst_stamp *const s = &row->stamp;
        const unsigned arm = profile == BST_REVERSE ? BST_VISITS - 1 - i : i;
        const uint32_t value = (arm / (4 * BST_ROUTES)) ? UINT32_MAX : 0;
        const uint32_t backing = arm % BST_ROUTES == BST_REG_ROUTE ? ~value : value;
        if (row->arm != arm || s->loaded != value || s->drained != value || s->mismatch ||
            row->before[0] != BST_GUARD_LOW || row->before[1] != ~value ||
            row->before[2] != ~value || row->before[3] != BST_GUARD_HIGH ||
            row->after[0] != BST_GUARD_LOW || row->after[1] != backing ||
            row->after[2] != backing || row->after[3] != BST_GUARD_HIGH)
            failed |= BST_BAD_DATA;
        if ((row->ri_before | row->ri_after) & ACCU_IPL3_REFRESH_AUTO)
            failed |= BST_BAD_CONTEXT;
        if (s->open - start >= s->complete - start || s->complete - start > s->drain_open - start ||
            s->drain_open - start >= s->drain_close - start || s->drain_close - start >= end)
            failed |= BST_BAD_TIME;
    }

    const size_t bytes = offsetof(struct bst_packet, rows) + packet->visits * sizeof(struct bst_row);
    accu_boot_probe_record(ACCU_BOOT_COUNT, failed, packet, bytes);
    accu_exact(result, failed, 0);
}
