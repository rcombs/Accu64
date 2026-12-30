/* BCD1 v7 puts the original divider and CRT1 prefixes before the
   application-side trace. Device durations and training choices are
   measurements. Grade chronology and the decisions made from this boot. */
#include "boot_preclear_forecast.inc"
#ifdef ACCU64_BOOT_CACHE_DRAIN
#include "si/si_boot_phase.h"
#include "boot_thermal.h"
#include "boot_first_handoff.inc"
#endif

struct count_budget_report {
    struct count_divider_report base;
    struct accu_ipl3_current current;
    struct accu_ipl3_budget budget;
};

struct count_preclear_report {
    struct count_budget_report base;
    struct accu_ipl3_preclear preclear;
    struct count_preclear_fit fit;
};

struct count_cache_drain_report {
    struct count_preclear_report base;
    struct accu_ipl3_cache_drain cache;
};

enum { BAD_BUDGET_PATH = 32768, BAD_BUDGET_DMA = 65536, BAD_BUDGET_WAIT = 131072,
       BAD_BUDGET_PRECLEAR = 262144, BAD_BUDGET_FORECAST = 524288,
       BAD_BUDGET_CACHE_DRAIN = 1048576, BAD_BUDGET_SI = 2097152,
       BAD_BUDGET_PREPARE = 4194304, BAD_BUDGET_HORIZONTAL = 8388608,
       BAD_BUDGET_HANDOFF = 16777216 };

static bool budget_compare_gaps(const uint32_t stamp[4], unsigned inner, unsigned tail)
{
    return stamp[1] - stamp[0] == 15 && stamp[2] - stamp[1] == inner &&
           stamp[3] - stamp[2] == tail;
}

static bool budget_compare_extension(const uint32_t stamp[4])
{
    return budget_compare_gaps(stamp, 32, 14) || budget_compare_gaps(stamp, 32, 15);
}

static bool budget_cold_compare_split(const struct accu_ipl3_divider *p)
{
    /* CCH1 observed 15/32/14 and 15/32/15 before RI enable at this PC.
       Qualify an isolated extension only with both companion cuts
       at their 15/30/15 pacing. The same leaf serves either Compare. */
    return budget_compare_gaps(p->reset, 30, 15) &&
           ((budget_compare_extension(p->compare_first) && budget_compare_gaps(p->compare, 30, 15)) ||
            (budget_compare_gaps(p->compare_first, 30, 15) && budget_compare_extension(p->compare)));
}

#ifdef ACCU64_BOOT_CACHE_DRAIN
static bool budget_prepare_valid(const struct accu_ipl3_prepare *trace,
                                 const struct accu_ipl3_divider *divider, unsigned selector)
{
    const uint32_t *const t = trace->stamp;
    if (trace->selector != selector || trace->entry < 0xb0001000 || trace->entry >= 0xb0010000 ||
        (trace->entry & 511) || trace->header_words != offsetof(struct accu_ipl3_divider, markers) / 4 ||
        !trace->image_words || trace->image_words > (ACCU_IPL3_DIVIDER_MANUAL_IMEM - ACCU_IPL3_DIVIDER_RESET) / 4 ||
        t[0] <= divider->first || t[3] <= t[0] || t[3] >= divider->wait)
        return false;
    if (selector == ACCU_IPL3_PREPARE_SHAM)
        return !t[1] && !t[2];
    return t[0] < t[1] && t[1] < t[2] && t[2] < t[3];
}

static bool budget_reset_transfer_valid(unsigned profile, const struct brt_timer *timer,
                                        const struct brt_launch *launch, const struct accu_ipl3_divider *p,
                                        const struct accu_ipl3_budget *b)
{
    const bool keep = profile & BRT_KEEP_COUNT;
    const bool enable_pair = profile & BRT_ENABLE_PAIR;
    const unsigned before = profile & BRT_WORK_BEFORE ? BRT_LONG_TRIPS : BRT_SHORT_TRIPS;
    const uint32_t left = enable_pair ? p->calibration_exit : p->compare[3];
    const uint32_t slot_before = enable_pair ? p->enable_store : p->reset[0];
    const uint32_t slot_after = enable_pair ? p->readback[2] : p->reset[3];
    const uint32_t right = enable_pair ? p->install_before : b->compare_after_reset[0];
    if (timer->profile != profile || timer->opcode != (keep ? 0 : 0x40804800) ||
        timer->before_trips != before || timer->before_trips + timer->after_trips != BRT_LONG_TRIPS + BRT_SHORT_TRIPS ||
        !(left < timer->before[0] && timer->before[0] < timer->before[1] &&
          timer->before[1] < slot_before && slot_after < timer->after[0] &&
          timer->after[0] < timer->after[1] && timer->after[1] < right))
        return false;
    if (launch->flags || launch->target != BRT_LAUNCH_AGE + (keep ? p->reset[2] : 0) ||
        launch->ready <= b->stage3_drained || launch->ready >= launch->goal ||
        !(launch->goal <= launch->initial.open && launch->initial.open < launch->initial.close))
        return false;
    const uint32_t mask = ACCU_IPL3_REFRESH_BANK;
    uint32_t previous = launch->initial.close;
    uint32_t ri = launch->initial.ri;
    for (unsigned i = 0; i < 2; ++i) {
        const struct brt_bank_edge *const edge = &launch->edge[i];
        if (!(previous <= edge->old.close && edge->old.open < edge->old.close &&
              edge->old.close < edge->next.open && edge->next.open < edge->next.close) ||
            edge->old.ri != ri || (edge->next.ri ^ ri) != mask || (ri & ~mask) != p->enable)
            return false;
        ri = edge->next.ri;
        previous = edge->next.close;
    }
    for (unsigned i = 0; i < 2; ++i) {
        const bool active = i ^ !!(profile & BRT_WORK_BEFORE);
        const struct brt_alloc *const alloc = &launch->alloc[active];
        if (alloc->goal != launch->goal + 32 * (1 + i) * ACCU_IPL3_DIVIDER_NOMINAL ||
            !(previous < alloc->open && alloc->goal <= alloc->open && alloc->open < alloc->close) ||
            alloc->sum != (active ? 8 * 0x19 + 28 : 0))
            return false;
        previous = alloc->close;
    }
    return previous < b->landing;
}
#endif
_Static_assert(sizeof(struct count_cache_drain_report) + 864 + sizeof(struct blh_report) <= ACCU_probe_packet_BYTES &&
               offsetof(struct count_preclear_report, preclear) == sizeof(struct count_budget_report) &&
               offsetof(struct count_cache_drain_report, cache) == sizeof(struct count_preclear_report),
               "Each BCD1 diagnostic extends its predecessor's layout");
#ifdef ACCU64_BOOT_CACHE_DRAIN
_Static_assert(sizeof(struct count_cache_drain_report) + 864 + sizeof(struct btf_report) <= ACCU_probe_packet_BYTES,
               "BTF1 fits the boot raw export");
#endif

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

static bool budget_preclear_valid(const struct count_preclear_report *packet)
{
    const struct accu_ipl3_preclear *const early = &packet->preclear;
    const struct accu_ipl3_budget *const b = &packet->base.budget;
    const struct accu_ipl3_divider *const p = &packet->base.base.divider;
    const uint32_t times[] = {p->install_after, early->enter, early->anchor[0], early->anchor[1],
                              early->marker_end, early->exit, p->clear_entry, b->sp[0].before,
                              p->clear_drained, b->wait[0], b->wait[2], early->wait_landing[0],
                              early->wait_landing[1], b->landing};
    const uint32_t mask = ~ACCU_IPL3_REFRESH_BANK;
    if (early->magic != ACCU_IPL3_PRECLEAR_MAGIC || early->count != ACCU_IPL3_PRECLEAR_ROWS ||
        early->span != ACCU_IPL3_DIVIDER_SPAN || early->anchor[2] != ACCU_IPL3_REFRESH_BANK ||
        early->anchor[0] < BPC_ANCHOR_MARGIN || p->marker_end > (INT32_MAX - 2 * BPC_ANCHOR_MARGIN) / 2 ||
        early->anchor[1] - early->anchor[0] > 128 || !b->sp_count ||
        early->wait_landing[0] - b->wait[2] != ACCU_IPL3_PRECLEAR_LANDING_TICKS ||
        early->wait_landing[1] - early->wait_landing[0] != b->wait[3] - b->wait[2] ||
        b->sp[0].before - early->exit < 2 * (ACCU_IPL3_DIVIDER_NOMINAL + 1) ||
        !budget_ordered(times, sizeof times / sizeof *times) ||
        memcmp(early->vi[0], b->vi_enable, sizeof b->vi_enable) ||
        memcmp(early->vi[0], early->vi[1], sizeof early->vi[0]))
        return false;
    for (unsigned i = 0; i < 3; ++i)
        if (early->compare[i] || (early->ri[i] & mask) != p->enable)
            return false;

    uint32_t previous = early->anchor[1];
    for (unsigned g = 0; g < ACCU_IPL3_PRECLEAR_GROUPS; ++g) {
        bool observed = false;
        for (unsigned j = 0; j < ACCU_IPL3_DIVIDER_MARKS; ++j) {
            const struct accu_ipl3_divider_marker *const row = &early->markers[g * ACCU_IPL3_DIVIDER_MARKS + j];
            const uint32_t stamps[] = {previous, row->before, row->open[0], row->open[1],
                                       row->close[0], row->close[1], row->after, early->marker_end};
            if (!budget_ordered(stamps, sizeof stamps / sizeof *stamps) ||
                row->open[1] - row->open[0] != 1 || row->close[1] - row->close[0] - 1 > 1 ||
                (row->old & mask) != p->enable || (row->value & mask) != p->enable ||
                (row->confirm & mask) != p->enable)
                return false;
            observed |= ((row->old ^ row->confirm) & ACCU_IPL3_REFRESH_BANK) != 0;
            previous = row->after;
        }
        if (!observed)
            return false;
    }
    return true;
}

static bool budget_cache_drain_valid(const struct accu_ipl3_budget *b, const struct accu_ipl3_cache_drain *c)
{
    if (c->magic != ACCU_IPL3_CACHE_DRAIN_MAGIC || c->segment >= ACCU_IPL3_BUDGET_PI_MAX ||
        c->segment + 1 != b->pi_count || !c->output_bytes ||
        c->output < 0x80000000u || c->output >= 0x80800000u ||
        c->output_bytes > 0x80800000u - c->output)
        return false;
    const struct accu_ipl3_budget_dma *const last = &b->pi[c->segment];
    const uint32_t early[] = {b->stage2.after, c->d_clear, c->i_clear, c->stage2_wait, b->stage2.drained};
    const uint32_t late[] = {last->after, last->decoded, c->cache_done, c->segment_wait, last->drained};
    return last->decoded && b->stage2.bytes == 0x968 && b->stage2.device == 0x10001e38 &&
           b->stage2.dram == 0x80000000u + get_memory_size() - b->stage2.bytes &&
           budget_ordered(early, sizeof early / sizeof *early) &&
           budget_ordered(late, sizeof late / sizeof *late);
}

static void count_budget_result(struct accu_result *result, unsigned profile)
{
    const volatile struct accu_ipl3_budget *const saved = (void *)ACCU_IPL3_BUDGET_ADDRESS;
    const volatile struct accu_ipl3_divider *const divider = (void *)ACCU_IPL3_REFRESH_ADDRESS;
    const bool continuous = accu_ipl3_budget_continuous(profile);
#ifdef ACCU64_BOOT_CACHE_DRAIN
    const bool transfer = boot_reset_transfer_profile(profile);
#else
    const bool transfer = false;
#endif
    const unsigned loader_profile = continuous || transfer ? ACCU_IPL3_CACHE_DRAIN_NOW : profile;
    if (!selected_cold_profile(profile) || saved->magic != ACCU_IPL3_BUDGET_MAGIC || saved->profile != loader_profile) {
        accu_skip(result, ACCU_SKIP_BOOT_FIXTURE);
        return;
    }
    struct count_cache_drain_report *const extended = (void *)ACCU_SCRATCH(probe_packet);
    struct count_preclear_report *const full = &extended->base;
    struct count_budget_report *const packet = &full->base;
    const bool preclear = accu_ipl3_preclear_profile(loader_profile);
    const bool cache_drain = accu_ipl3_cache_drain_profile(loader_profile);
    packet->base.magic = 0x42434431;
    packet->base.version = cache_drain ? 9 : preclear ? 8 : 7;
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
        p->magic != ACCU_IPL3_DIVIDER_MAGIC || p->profile != loader_profile || p->flags || b->flags ||
        p->code != ACCU_IPL3_BUDGET_CODE || p->count != ACCU_IPL3_DIVIDER_ROWS ||
        !budget_ordered(pre, sizeof pre / sizeof *pre) || !budget_ordered(post, sizeof post / sizeof *post))
        failed |= BAD_DIVIDER_LEDGER;
    if (continuous) {
        /* The two Compare apertures use the same adjacent IMEM
           instructions. Admit the enclosing Count-half uncertainty. */
        const uint32_t a = p->compare_first[2] - p->compare_first[1];
        const uint32_t b = p->compare[2] - p->compare[1];
        const uint32_t sham = p->reset[2] - p->reset[1];
        if (p->reset[2] <= p->reset[1] || !a || !b || sham >= RESET_LIMIT ||
            ((sham - a + 1 > 2 || sham - b + 1 > 2) && !budget_cold_compare_split(p)))
            failed |= BAD_DIVIDER_LEDGER;
    }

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
    const unsigned delay = accu_ipl3_budget_delay(loader_profile);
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
    if (h->magic != ACCU_IPL3_AUTO_MAGIC || h->profile != loader_profile || h->interior_code != 24 ||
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
    if (preclear) {
        const volatile struct accu_ipl3_preclear *const before = (void *)ACCU_IPL3_PRECLEAR_ADDRESS;
        full->preclear = *before;
        memset(&full->fit, 0, sizeof full->fit);
        if (!budget_preclear_valid(full))
            failed |= BAD_BUDGET_PRECLEAR;
        else if (!failed &&
                 (!bpc_forecast(&full->fit, &full->preclear, b->wait, delay) ||
                  !bpc_holdout(&full->fit, &full->preclear, p)))
            failed |= BAD_BUDGET_FORECAST;
    }
    if (cache_drain) {
        const volatile struct accu_ipl3_cache_drain *const saved_cache = (void *)ACCU_IPL3_CACHE_DRAIN_ADDRESS;
        extended->cache = *saved_cache;
        if (!budget_cache_drain_valid(b, &extended->cache))
            failed |= BAD_BUDGET_CACHE_DRAIN;
    }
    size_t size = cache_drain ? sizeof *extended : preclear ? sizeof *full : sizeof *packet;
#ifdef ACCU64_BOOT_CACHE_DRAIN
    if (profile == ACCU_IPL3_CACHE_DRAIN_NOW || continuous || transfer) {
        unsigned serial_faults;
        packet->base.version = continuous ? 11 : 10;
        size += accu_si_boot_phase_copy(extended + 1, b->handoff, &serial_faults);
        if (serial_faults)
            failed |= BAD_BUDGET_SI;
    }
    if (accu_ipl3_handoff_profile(profile)) {
        packet->base.version = 19;
        struct bfh_packet *const replay = (void *)((uint8_t *)packet + size);
        if (bfh_capture(replay, result, profile))
            failed |= BAD_BUDGET_HANDOFF;
        size += sizeof *replay;
    }
    if (accu_ipl3_prepare_profile(profile)) {
        const struct accu_ipl3_prepare trace = *(const volatile struct accu_ipl3_prepare *)ACCU_IPL3_PREPARE_ADDRESS;
        if (!budget_prepare_valid(&trace, p, profile))
            failed |= BAD_BUDGET_PREPARE;
        packet->base.version = 12;
        memcpy((uint8_t *)packet + size, &trace, sizeof trace);
        size += sizeof trace;
    }
    if (boot_horizontal_profile(profile)) {
        const volatile struct bhe_report *const epoch = (void *)BHE_SAVED;
        if (epoch->magic != BHE_MAGIC || epoch->version != 1 || epoch->profile != profile ||
            epoch->flags || epoch->start < b->observed_end || epoch->end > b->handoff)
            failed |= BAD_BUDGET_HORIZONTAL;
        packet->base.version = 13;
        volatile const uint32_t *const from = (const void *)epoch;
        uint32_t *const to = (void *)((uint8_t *)packet + size);
        for (unsigned i = 0; i < sizeof *epoch / 4; ++i)
            to[i] = from[i];
        size += sizeof *epoch;
    }
    if (boot_local_horizontal_profile(profile)) {
        const volatile struct blh_report *const local = (void *)BHE_SAVED;
        if (local->magic != BLH_MAGIC || local->version != 1 || local->profile != profile || local->flags ||
            local->stage[0].start < p->install_after || local->stage[0].end > full->preclear.enter ||
            local->stage[1].start < b->observed_end || local->stage[1].end > b->handoff)
            failed |= BAD_BUDGET_HORIZONTAL;
        packet->base.version = 14;
        volatile const uint32_t *const from = (const void *)local;
        uint32_t *const to = (void *)((uint8_t *)packet + size);
        for (unsigned i = 0; i < sizeof *local / 4; ++i)
            to[i] = from[i];
        size += sizeof *local;
    }
    if (boot_compare_horizontal_profile(profile)) {
        const volatile struct cch_report *const cold = (void *)CCH_SAVED;
        if (cold->magic != CCH_MAGIC || cold->profile != profile || cold->flags ||
            cold->count != CCH_CUTS + CCH_TAPS || cold->opcode != 0x40805800 ||
            cold->begin <= b->compare_after_reset[3] || cold->end >= p->calibration_enter)
            failed |= BAD_BUDGET_HORIZONTAL;
        packet->base.version = 15;
        volatile const uint32_t *const from = (const void *)cold;
        uint32_t *const to = (void *)((uint8_t *)packet + size);
        for (unsigned i = 0; i < sizeof *cold / 4; ++i)
            to[i] = from[i];
        size += sizeof *cold;
    }
    if (boot_thermal_profile(profile) || boot_pretrain_profile(profile)) {
        const bool train = boot_pretrain_profile(profile);
        const bool calibration = boot_train_calibration_profile(profile);
        const bool before_reset = transfer && (profile & BRT_OBSERVE_BEFORE);
        const unsigned windows = train ? 2 : BTF_WINDOWS;
        const volatile struct btf_report *const thermal = (void *)BTF_SAVED;
        const volatile struct cch_report *const cold = &thermal->early;
        if (thermal->magic != BTF_MAGIC || thermal->profile != profile || thermal->flags ||
            thermal->first != p->first || thermal->count != windows ||
            cold->magic != (train ? BHT_TRACE_MAGIC : BTF_MAGIC) || cold->profile != profile || cold->flags ||
            cold->count != (train ? BHT_VISITS : CCH_CUTS + CCH_TAPS) ||
            (before_reset ? cold->begin <= p->wait || cold->end >= p->compare_first[0] :
                           cold->begin <= b->compare_after_reset[3] || cold->end >= p->calibration_enter) ||
            thermal->start < p->install_after || thermal->end >= b->handoff ||
            thermal->window[1].leading.begin <= b->observed_end ||
            (!calibration && thermal->window[0].trailing.anchor[3] >= full->preclear.enter))
            failed |= BAD_BUDGET_HORIZONTAL;
        uint32_t previous = thermal->start;
        for (unsigned i = 0; i < windows; ++i) {
            const volatile struct btf_window *const w = &thermal->window[i];
            if (w->goal < previous || w->leading.begin < w->goal ||
                w->leading.anchor[3] >= w->before || w->before >= w->after ||
                w->after >= w->trailing.begin || w->trailing.anchor[3] >= thermal->end)
                failed |= BAD_BUDGET_HORIZONTAL;
            previous = w->trailing.anchor[3];
        }
        if (calibration) {
            const volatile struct bhc_replay *const r = (void *)(BTF_SAVED + BHC_OFFSET);
            const volatile struct cch_report *const post = &r->train;
            if (post->magic != BHT_TRACE_MAGIC || post->profile != profile || post->flags ||
                post->count != BHT_VISITS || post->begin >= post->end ||
                post->row[BHT_CAPACITY - 2] != cold->row[BHT_CAPACITY - 2] ||
                post->row[BHT_CAPACITY - 1] != cold->row[BHT_CAPACITY - 1] ||
                post->before.select != post->after.select ||
                (post->before.refresh ^ post->after.refresh) & ~ACCU_IPL3_REFRESH_BANK ||
                !(post->before.refresh & ACCU_IPL3_REFRESH_AUTO) ||
                thermal->window[0].leading.begin <= b->observed_end ||
                thermal->window[0].trailing.anchor[3] >= r->bank[0].begin ||
                r->bank[0].anchor[3] >= post->begin || post->end >= r->bank[1].begin ||
                r->bank[1].anchor[3] >= thermal->window[1].leading.begin)
                failed |= BAD_BUDGET_HORIZONTAL;
        }
        const size_t bytes = calibration ? BHC_BYTES :
            offsetof(struct btf_report, window) + windows * sizeof thermal->window[0];
        packet->base.version = calibration ? 18 : train ? 17 : 16;
        volatile const uint32_t *const from = (const void *)thermal;
        uint32_t *const to = (void *)((uint8_t *)packet + size);
        for (unsigned i = 0; i < bytes / 4; ++i)
            to[i] = from[i];
        size += bytes;
        if (transfer) {
            const struct brt_timer timer = *(const volatile struct brt_timer *)ACCU_IPL3_PREPARE_ADDRESS;
            const struct brt_launch launch = *(const volatile struct brt_launch *)BRT_LAUNCH;
            if (!budget_reset_transfer_valid(profile, &timer, &launch, p, b) ||
                launch.alloc[0].close >= thermal->window[1].goal || launch.alloc[1].close >= thermal->window[1].goal)
                failed |= BAD_BUDGET_HORIZONTAL;
            packet->base.version = 20;
            memcpy((uint8_t *)packet + size, &timer, sizeof timer);
            size += sizeof timer;
            memcpy((uint8_t *)packet + size, &launch, sizeof launch);
            size += sizeof launch;
        }
    }
#endif
    packet->base.failed = failed;
    data_cache_hit_writeback(packet, size);
    accu_boot_probe_record(ACCU_BOOT_COUNT, failed, packet, size);
    accu_exact(result, failed, 0);
}
