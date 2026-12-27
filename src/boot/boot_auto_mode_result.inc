/* #1355 owns the cold automatic-calibration verdict. The analogue
   target and each MODE response come from this boot's own training. */
struct count_auto_report {
    uint32_t magic, version, failed;
    struct count_report count;
    struct accu_ipl3_current current;
    struct accu_ipl3_auto trace;
    struct accu_ipl3_auto_boundary boundary;
};

enum { BAD_AUTO_SEQUENCE = 8192, BAD_AUTO_ORDER = 16384, BAD_AUTO_BOUNDARY = 32768 };
_Static_assert(offsetof(struct count_auto_report, boundary) == 764 &&
               sizeof(struct count_auto_report) == 848 && sizeof(struct count_auto_report) <= ACCU_probe_packet_BYTES,
               "BCD1 v5 prefix and v6 boundary appendix fit the capture buffer");

static bool auto_sequence_matches(const struct accu_ipl3_auto_slot *slot,
                                  const struct accu_ipl3_current_trial *trial)
{
    const unsigned count = trial->automatic >> 24;
    if (!count || count > ACCU_IPL3_AUTO_CODES)
        return false;
    unsigned winner = 0, prior = ACCU_IPL3_CURRENT_MISSING, terminal = ACCU_IPL3_CURRENT_MISSING;
    int best = 0;
    for (unsigned code = 0; code < ACCU_IPL3_AUTO_CODES; ++code) {
        const unsigned sample = slot->readback[code];
        if (code >= count) {
            if (sample != ACCU_IPL3_CURRENT_MISSING)
                return false;
            continue;
        }
        if (sample > 63)
            return false;
        const int error = abs((int)sample - trial->target);
        if (code == 0 || error < best) {
            best = error;
            winner = code;
        }
        const bool stop = (int)sample > trial->target || code == ACCU_IPL3_AUTO_CODES - 1;
        if (stop != (code + 1 == count))
            return false;
        if (stop)
            terminal = sample;
        else
            prior = sample;
    }
    const uint32_t automatic = (count << 24) | (prior << 16) | (terminal << 8) | winner;
    return automatic == trial->automatic &&
           ((int)terminal > trial->target) == !!(trial->result & ACCU_IPL3_AUTO_CROSSED) &&
           slot->restored <= 63 && slot->restored == ((trial->result >> 8) & 255);
}

static bool auto_cut_ordered(const struct accu_ipl3_auto_cut *cut)
{
    return cut->entry < cut->issue && cut->issue < cut->spin_begin &&
           cut->spin_begin < cut->spin_end && cut->spin_end < cut->readback;
}

static bool auto_slot_ordered(const struct accu_ipl3_auto_slot *slot, unsigned count, unsigned interior,
                              uint32_t after, uint32_t before)
{
    const struct accu_ipl3_auto_cut *const cut = &slot->interior;
    if (slot->launch <= after || slot->launch >= slot->stop_read || slot->stop_read >= slot->stop_decision ||
        slot->stop_decision >= slot->restore.entry || !auto_cut_ordered(&slot->restore) ||
        slot->restore.readback >= before)
        return false;
    if (count <= interior)
        return !cut->entry && !cut->issue && !cut->spin_begin && !cut->spin_end && !cut->readback && !slot->next;
    if (cut->entry <= slot->launch || !auto_cut_ordered(cut))
        return false;
    if (count == interior + 1)
        return cut->readback == slot->stop_read && !slot->next;
    return cut->readback < slot->next && slot->next < slot->stop_read;
}

static bool auto_boundary_header_matches(const struct accu_ipl3_auto_boundary *h, unsigned profile)
{
    return h->magic == ACCU_IPL3_AUTO_BOUNDARY_MAGIC && h->profile == profile &&
           (h->sp_status & 1) && !h->sp_full && !h->sp_busy && !(h->ri_before & ACCU_IPL3_REFRESH_AUTO) &&
           h->read_pc >= 0xa4000040u && h->read_pc < 0xa4001000u &&
           h->wait_pc >= 0xa4000040u && h->wait_pc < 0xa4001000u &&
           (profile == ACCU_IPL3_AUTO_UNTAPPED ? !h->tap_pc :
               h->tap_pc >= ACCU_IPL3_AUTO_CODE && h->tap_pc < 0xa4002000u && !(h->tap_pc & 3));
}

static bool auto_boundary_sample_matches(const struct accu_ipl3_auto_boundary_sample *sample,
                                         const struct accu_ipl3_auto_slot *slot, unsigned profile,
                                         unsigned count, unsigned interior)
{
    if (count <= interior)
        return !sample->tap && !sample->first && !sample->second;
    const uint32_t value = sample->second;
    const unsigned response = ((value >> 30) & 1) | ((value >> 21) & 2) |
                              ((value >> 12) & 4) | ((value >> 28) & 8) |
                              ((value >> 19) & 16) | ((value >> 10) & 32);
    if (response != slot->readback[interior])
        return false;
    if (profile <= ACCU_IPL3_AUTO_SHAM)
        return !sample->tap;
    const struct accu_ipl3_auto_cut *const cut = &slot->interior;
    if (profile <= ACCU_IPL3_AUTO_STORE_PLUS_2)
        return cut->issue < sample->tap && sample->tap < cut->spin_begin;
    if (profile == ACCU_IPL3_AUTO_WAIT_DELAY)
        return cut->spin_begin < sample->tap && sample->tap < cut->spin_end;
    return cut->spin_end < sample->tap && sample->tap < cut->readback;
}

static void count_auto_result(struct accu_result *result, unsigned profile)
{
    const volatile struct accu_ipl3_auto *const saved = (void *)ACCU_IPL3_REFRESH_ADDRESS;
    if (!selected_cold_profile(profile) || saved->header.magic != ACCU_IPL3_AUTO_MAGIC ||
        saved->header.profile != profile) {
        accu_skip(result, ACCU_SKIP_BOOT_FIXTURE);
        return;
    }

    struct count_auto_report *const packet = (void *)ACCU_SCRATCH(probe_packet);
    packet->trace = *saved;
    packet->count = report;
    packet->magic = 0x42434431; /* BCD1 */
    const bool boundary = accu_ipl3_auto_boundary_profile(profile);
    packet->version = boundary ? 6 : 5;
    uint32_t failed = report.failed;
    if (boundary) {
        const volatile struct accu_ipl3_auto_boundary *const trace = (const volatile void *)(saved + 1);
        packet->boundary = *trace;
        if (!auto_boundary_header_matches(&packet->boundary, profile))
            failed |= BAD_AUTO_BOUNDARY;
    }
    size_t bytes = 0;
    const void *const current = accu_boot_current_data(2501, &bytes);
    if (current && bytes == sizeof packet->current)
        memcpy(&packet->current, current, bytes);
    else {
        memset(&packet->current, 0, sizeof packet->current);
        failed |= BAD_AUTO_SEQUENCE;
    }

    const struct accu_ipl3_auto_header *const h = &packet->trace.header;
    const unsigned interior = profile == ACCU_IPL3_AUTO_LATE ? 24 : 8;
    if (h->interior_code != interior || h->code != ACCU_IPL3_AUTO_CODE ||
        h->pre_reset != report.ipl3.before_reset || h->reset != report.ipl3.after_reset ||
        report.ipl3.magic != ACCU_IPL3_COUNT_MAGIC || !(h->enable & ACCU_IPL3_REFRESH_AUTO))
        failed |= BAD_AUTO_ORDER;

    struct accu_result current_result;
    accu_boot_current_test(&current_result);
    if (current_result.kind != ACCU_EQUAL)
        failed |= BAD_AUTO_SEQUENCE;
    uint32_t previous = h->reset;
    for (unsigned i = 0; i < ACCU_IPL3_CURRENT_SLOTS; ++i) {
        const struct accu_ipl3_auto_slot *const slot = &packet->trace.slot[i];
        const struct accu_ipl3_current_trial *const trial = &packet->current.trials[i];
        const unsigned count = packet->current.installed & (1u << i) ? trial->automatic >> 24 : 0;
        if (boundary && !auto_boundary_sample_matches(&packet->boundary.sample[i], slot, profile, count, interior))
            failed |= BAD_AUTO_BOUNDARY;
        if (!(packet->current.installed & (1u << i))) {
            for (unsigned code = 0; code < ACCU_IPL3_AUTO_CODES; ++code)
                if (slot->readback[code] != ACCU_IPL3_CURRENT_MISSING)
                    failed |= BAD_AUTO_SEQUENCE;
            if (slot->launch || slot->stop_read || slot->restore.readback)
                failed |= BAD_AUTO_ORDER;
            continue;
        }
        if (slot->chip_id != 2 * i || !auto_sequence_matches(slot, trial))
            failed |= BAD_AUTO_SEQUENCE;
        if (!auto_slot_ordered(slot, count, interior, previous, report.ipl3.stage2_offer))
            failed |= BAD_AUTO_ORDER;
        previous = slot->restore.readback;
    }
    packet->failed = failed;
    bytes = boundary ? sizeof *packet : offsetof(struct count_auto_report, boundary);
    data_cache_hit_writeback(packet, bytes);
    accu_boot_probe_record(ACCU_BOOT_COUNT, failed, packet, bytes);
    accu_exact(result, failed, 0);
}
