#include "boot_cart_word.h"

_Static_assert(sizeof(struct boot_cart_word_packet) <= sizeof(struct accu_ipl3_refresh) &&
               BCW_SAVED == ACCU_IPL3_REFRESH_ADDRESS, "BCW1 reuses the preserved refresh slot");

static bool bcw_before(uint32_t earlier, uint32_t later)
{
    return (int32_t)(later - earlier) >= 0;
}

static unsigned bcw_check_epoch(const struct boot_cart_word_epoch *epoch, unsigned profile)
{
    static const uint32_t tuple[4] = {0x40, 0x12, 7, 3};
    unsigned failed = epoch->flags;
    if (epoch->complete != BCW_ROWS || (epoch->vi_control & 3) ||
        (epoch->sp[0] & 13) != 1 || epoch->sp[0] != epoch->sp[1] ||
        ((epoch->pi[0] | epoch->pi[1]) & 7))
        return failed | BCW_SETUP;
    for (unsigned i = 0; i < 4; ++i)
        if (epoch->live[i] != tuple[i] || epoch->restored[i] != epoch->saved[i])
            failed |= BCW_PI;

    /* These taps use the free-running Count of their own epoch.
       Compare consecutive rows in the order they actually ran. */
    uint32_t previous = epoch->enter;
    for (unsigned step = 0; step < BCW_ROWS; ++step) {
        const unsigned cell = profile == BCW_REVERSE ? BCW_ROWS - 1 - step : step;
        const struct boot_cart_word_row *const row = &epoch->rows[cell];
        const unsigned shape = cell / BCW_ARMS;
        const unsigned arm = cell % BCW_ARMS;
        const unsigned count = boot_cart_word_trips(shape);
        const unsigned first = shape >= 3 ? BCW_CROSS / 4 : 0;
        const uint32_t source = BCW_FIRST + first * BCW_STEP;
        const uint32_t sum = (arm & BCW_LOAD) ? count * source + count * (count - 1) / 2 * BCW_STEP :
                                               count * BCW_TAG;
        const uint32_t last = !(arm & BCW_STORE) ? 0x7241bc05u ^ (count - 1) :
                             arm == BCW_COPY ? source + (count - 1) * BCW_STEP : BCW_TAG;
        failed |= row->flags;
        if (row->sum != sum || row->last != last)
            failed |= BCW_PAYLOAD;
        if ((row->pi[0] | row->pi[1]) & 7)
            failed |= BCW_PI;

        const uint32_t taps[] = {row->open[0], row->open[1], row->terminal[0], row->terminal[1],
                                 row->drain[0], row->drain[1]};
        for (unsigned i = 0; i < sizeof taps / sizeof *taps; ++i) {
            if (!bcw_before(previous, taps[i]))
                failed |= BCW_TIMELINE;
            previous = taps[i];
        }
    }
    if (!bcw_before(previous, epoch->leave))
        failed |= BCW_TIMELINE;
    return failed;
}

static void boot_cart_word_result(struct accu_result *result, unsigned profile)
{
    const volatile struct boot_cart_word_packet *const saved = (void *)BCW_SAVED;
    if (!selected_cold_profile(profile) || saved->magic != BCW_MAGIC || saved->profile != profile) {
        accu_skip(result, ACCU_SKIP_BOOT_FIXTURE);
        return;
    }
    struct boot_cart_word_packet *const packet = (void *)ACCU_SCRATCH(probe_packet);
    *packet = *saved;
    unsigned failed = report.failed;
    if (packet->version != 1 || packet->code != BCW_CODE || packet->dest != BCW_DEST ||
        (packet->source & (BCW_PAGE - 1)) || (packet->source >> 28) != 0xb ||
        packet->memory != get_memory_size() || report.ipl3.first != packet->first ||
        report.ipl3.before_reset != packet->before_reset || report.ipl3.after_reset != packet->after_reset ||
        packet->epoch[0].ri_select || !packet->epoch[1].ri_select || !(packet->epoch[1].ri_refresh & 0x20000) ||
        !bcw_before(packet->first, packet->epoch[0].enter) ||
        !bcw_before(packet->epoch[0].leave, packet->before_reset) ||
        !bcw_before(packet->after_reset, packet->epoch[1].enter))
        failed |= BCW_SETUP;
    for (unsigned i = 0; i < 2; ++i)
        failed |= bcw_check_epoch(&packet->epoch[i], profile);
    data_cache_hit_writeback(packet, sizeof *packet);
    accu_boot_probe_record(ACCU_BOOT_COUNT, failed, packet, sizeof *packet);
    accu_exact(result, failed, 0);
}
