/* BCD1 v6 puts the original divider and CRT1 prefixes before the
   application-side trace. Device durations and training choices are
   measurements. Grade chronology and the decisions made from this boot. */
struct count_budget_report {
    struct count_divider_report base;
    struct accu_ipl3_current current;
    struct accu_ipl3_budget budget;
};

enum { BAD_BUDGET_PATH = 32768, BAD_BUDGET_DMA = 65536, BAD_BUDGET_WAIT = 131072 };
_Static_assert(sizeof(struct count_budget_report) <= ACCU_probe_packet_BYTES, "BCD1 budget report");

static bool budget_ordered(const uint32_t *times, unsigned count)
{
    for (unsigned i = 1; i < count; ++i)
        if ((int32_t)(times[i] - times[i - 1]) < 0)
            return false;
    return true;
}

static bool budget_manual_valid(const uint16_t *steps, const struct accu_ipl3_current_trial *trial)
{
    const unsigned count = trial->manual >> 24;
    if (!count || count > ACCU_IPL3_AUTO_CODES)
        return false;
    float previous = 0.0f, weighted = 0.0f;
    for (unsigned code = 0; code < ACCU_IPL3_AUTO_CODES; ++code) {
        const unsigned bits = steps[code] >> 8;
        const unsigned shifts = steps[code] & 255;
        if (code >= count) {
            if (steps[code])
                return false;
            continue;
        }
        if (bits > shifts || shifts > 80 || (!bits && shifts) || (bits == 80 && code + 1 != count))
            return false;
        if (count - code <= 3 && bits != ((trial->manual >> (8 * (count - code - 1))) & 255))
            return false;
        /* Repeat the original floating-point calculation from the
           integer values used by memory_test. */
        const float accuracy = bits * (1.0f / 80);
        weighted += (accuracy - previous) * code;
        previous = accuracy;
    }
    return (int)(weighted * 2.2f + 0.5f) == trial->target &&
           (previous == 1.0f) == !!(trial->result & ACCU_IPL3_MANUAL_FULL) &&
           (previous == 1.0f || count == ACCU_IPL3_AUTO_CODES);
}

static bool budget_dma_valid(const struct accu_ipl3_budget_dma *dma, uint32_t lower, uint32_t upper, bool wait)
{
    if (!dma->bytes || dma->before < lower || dma->after < dma->before || dma->after > upper)
        return false;
    if (!wait)
        return !dma->decoded && !dma->drained;
    return dma->drained >= dma->after && dma->drained <= upper &&
           (!dma->decoded || (dma->after <= dma->decoded && dma->decoded <= dma->drained));
}

static void count_budget_result(struct accu_result *result, unsigned profile)
{
    const volatile struct accu_ipl3_budget *const saved = (void *)ACCU_IPL3_BUDGET_ADDRESS;
    const volatile struct accu_ipl3_divider *const divider = (void *)ACCU_IPL3_REFRESH_ADDRESS;
    if (!selected_cold_profile(profile) || saved->magic != ACCU_IPL3_BUDGET_MAGIC || saved->profile != profile) {
        accu_skip(result, ACCU_SKIP_BOOT_FIXTURE);
        return;
    }
    struct count_budget_report *const packet = (void *)ACCU_SCRATCH(probe_packet);
    packet->base.magic = 0x42434431;
    packet->base.version = 6;
    packet->base.count = report;
    packet->base.divider = *divider;
    packet->budget = *saved;
    const struct accu_ipl3_divider *const p = &packet->base.divider;
    const struct accu_ipl3_budget *const b = &packet->budget;
    uint32_t failed = report.failed;
    size_t bytes;
    const void *const current = accu_boot_current_data(2501, &bytes);
    if (current && bytes == sizeof packet->current)
        memcpy(&packet->current, current, bytes);
    else {
        memset(&packet->current, 0, sizeof packet->current);
        failed |= BAD_BUDGET_PATH;
    }
    const struct accu_ipl3_count *const ipl3 = &report.ipl3;
    const uint32_t pre[] = {p->first, p->wait, p->compare_first[0], p->compare_first[1],
                            p->compare_first[2], p->compare_first[3], p->compare[0], p->compare[1],
                            p->compare[2], p->compare[3], p->reset[0], p->reset[1]};
    const uint32_t post[] = {p->reset[2], p->reset[3], b->compare_after_reset[0], b->compare_after_reset[1],
                             b->compare_after_reset[2], b->compare_after_reset[3], p->calibration_enter, p->calibration_exit,
                             p->enable_store, p->readback[0], p->readback[2], p->install_before, p->install_after,
                             p->clear_entry, b->clear_init, p->clear_offer_end, p->clear_drained,
                             ipl3->stage2_offer, b->stage2.after, b->stage2_drained, ipl3->stage2_entry,
                             b->transport[0], b->transport[1], b->transport[2],
                             b->stage3_enter, b->stage3_drained, b->wait[0], b->wait[1], b->wait[2], b->wait[3],
                             b->landing, p->anchor[0], p->anchor[1], p->marker_end, b->observed_end,
                             b->handoff, report.elf_count};
    if (ipl3->magic != ACCU_IPL3_COUNT_MAGIC || ipl3->first != p->first ||
        ipl3->before_reset != p->reset[1] || ipl3->after_reset != p->reset[2] ||
        p->magic != ACCU_IPL3_DIVIDER_MAGIC || p->profile != profile || p->flags || b->flags ||
        p->code != ACCU_IPL3_BUDGET_CODE || p->count != ACCU_IPL3_DIVIDER_ROWS ||
        !budget_ordered(pre, sizeof pre / sizeof *pre) || !budget_ordered(post, sizeof post / sizeof *post))
        failed |= BAD_DIVIDER_LEDGER;

    const uint32_t mask = ~ACCU_IPL3_REFRESH_BANK;
    if (!(p->enable & ACCU_IPL3_REFRESH_AUTO) || p->anchor[2] != ACCU_IPL3_REFRESH_BANK ||
        (p->readback[1] & mask) != p->enable || (b->vi_enable[0] & 3) || b->vi_enable[2] != 0x7ff ||
        memcmp(b->vi_before, b->vi_enable, sizeof b->vi_enable) ||
        memcmp(b->vi_enable, b->vi_landing, sizeof b->vi_enable))
        failed |= BAD_DIVIDER_LEDGER;
    uint32_t previous = p->anchor[1];
    for (unsigned i = 0; i < ACCU_IPL3_DIVIDER_ROWS; ++i) {
        const struct accu_ipl3_divider_marker *const row = &p->markers[i];
        const uint32_t times[] = {previous, row->before, row->open[0], row->open[1],
                                  row->close[0], row->close[1], row->after, p->marker_end};
        if (!budget_ordered(times, sizeof times / sizeof *times) ||
            row->open[1] - row->open[0] != 1 || row->close[1] - row->close[0] - 1 > 1 ||
            (row->old & mask) != p->enable || (row->value & mask) != p->enable ||
            (row->confirm & mask) != p->enable)
            failed |= BAD_DIVIDER_PHASE;
        previous = row->after;
    }

    const unsigned half_a = b->wait[1] - b->wait[0] - 1, half_b = b->wait[3] - b->wait[2] - 1;
    const unsigned delay = profile == ACCU_IPL3_BUDGET_WAIT ? ACCU_IPL3_BUDGET_DELAY : 0;
    if (half_a > 1 || half_b > 1 || 2 * (b->wait[2] - b->wait[0]) + half_b - half_a != 6 + 2 * delay)
        failed |= BAD_BUDGET_WAIT;

    if (!b->sp_count || b->sp_count > ACCU_IPL3_BUDGET_SP_MAX ||
        !b->pi_count || b->pi_count > ACCU_IPL3_BUDGET_PI_MAX)
        failed |= BAD_BUDGET_DMA;
    previous = b->clear_init;
    for (unsigned i = 0; i < b->sp_count && i < ACCU_IPL3_BUDGET_SP_MAX; ++i) {
        if (!budget_dma_valid(&b->sp[i], previous, p->clear_offer_end, false) || b->sp[i].device != 0x1000)
            failed |= BAD_BUDGET_DMA;
        previous = b->sp[i].after;
    }
    if (b->stage2.before != ipl3->stage2_offer || b->stage2.drained != b->stage2_drained ||
        !budget_dma_valid(&b->stage2, p->clear_drained, ipl3->stage2_entry, true) ||
        !budget_dma_valid(&b->phdr, ipl3->stage2_entry, b->stage3_enter, true) ||
        !budget_dma_valid(&b->cleanup[0], b->stage3_enter, b->stage3_drained, false) ||
        !budget_dma_valid(&b->cleanup[1], b->cleanup[0].after, b->stage3_drained, false))
        failed |= BAD_BUDGET_DMA;
    previous = b->phdr.drained;
    for (unsigned i = 0; i < b->pi_count && i < ACCU_IPL3_BUDGET_PI_MAX; ++i) {
        if (!budget_dma_valid(&b->pi[i], previous, b->stage3_enter, true))
            failed |= BAD_BUDGET_DMA;
        previous = b->pi[i].drained;
    }

    const struct accu_ipl3_auto_header *const h = &b->auto_path.header;
    if (h->magic != ACCU_IPL3_AUTO_MAGIC || h->profile != profile || h->interior_code != 24 ||
        h->code != ACCU_IPL3_AUTO_CODE || h->pre_reset != p->reset[1] ||
        h->reset != p->reset[2] || h->enable != p->enable || !packet->current.installed)
        failed |= BAD_BUDGET_PATH;
    previous = p->calibration_enter;
    for (unsigned i = 0; i < ACCU_IPL3_CURRENT_SLOTS; ++i) {
        if (!(packet->current.installed & (1u << i)))
            continue;
        const struct accu_ipl3_current_trial *const trial = &packet->current.trials[i];
        const struct accu_ipl3_auto_slot *const slot = &b->auto_path.slot[i];
        const struct accu_ipl3_divider_trial *const chip = &p->chip[i];
        if (slot->chip_id != 2 * i || chip->before < previous ||
            chip->after < slot->stop_decision || chip->after > slot->restore.entry ||
            (chip->counts >> 24) != (trial->manual >> 24) ||
            (chip->counts & 255) != (trial->automatic >> 24) ||
            !budget_manual_valid(b->manual[i], trial) || !auto_sequence_matches(slot, trial) ||
            !auto_slot_ordered(slot, trial->automatic >> 24, 24, chip->before, p->calibration_exit))
            failed |= BAD_BUDGET_PATH;
        previous = slot->restore.readback;
    }
    packet->base.failed = failed;
    data_cache_hit_writeback(packet, sizeof *packet);
    accu_boot_probe_record(ACCU_BOOT_COUNT, failed, packet, sizeof *packet);
    accu_exact(result, failed, 0);
}
