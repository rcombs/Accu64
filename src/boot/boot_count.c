#include "accu64.h"
#include "boot_ipl3.h"
#include "boot_probe.h"
#include "rdram_fixtures.h"
#include "scope_mailbox.h"

#include <rdk.h>
#include <stddef.h>
#include <stdlib.h>

enum {
    DEADLINE = 4096, SEED = 8192, RESET_LIMIT = 1024, TIMER_IRQ = 1u << 15,
    BAD_RESET = 1, BAD_RETAIN = 2, BAD_RELEASE = 4, BAD_IPL3_RESET = 8,
    BAD_REFRESH_LEDGER = 16, BAD_REFRESH_ORDER = 32, BAD_REFRESH_CONFIG = 64,
    BAD_TRANSPORT_LEDGER = 128, BAD_TRANSPORT_ORDER = 256,
    BAD_DIVIDER_LEDGER = 512, BAD_DIVIDER_PHASE = 1024,
    BAD_DIVIDER_CURRENT = 2048, BAD_DIVIDER_MANUAL = 4096,
};

struct count_arm {
    uint32_t before, after, at_guard, released, waited;
};
struct count_report {
    uint32_t magic, version, failed, elf_count, deadline;
    struct accu_ipl3_count ipl3;
    struct count_arm reset, retain;
};
static struct count_report report ACCU_BOOT_PACKET;
_Static_assert(sizeof report == 84, "Integrated Count USB layout");

struct count_refresh_report {
    uint32_t magic, version, failed;
    struct count_report count;
    struct accu_ipl3_refresh refresh;
};

struct count_transport_report {
    uint32_t magic, version, failed;
    struct count_report count;
    struct accu_ipl3_transport transport;
};

struct count_divider_report {
    uint32_t magic, version, failed;
    struct count_report count;
    struct accu_ipl3_divider divider;
};

struct count_divider_current {
    struct accu_ipl3_current current;
    struct accu_ipl3_divider_current path;
    struct accu_ipl3_divider_manual manual;
};

_Static_assert(sizeof(struct count_divider_report) + sizeof(struct count_divider_current) <= ACCU_probe_packet_BYTES &&
               sizeof(struct count_divider_current) == 548, "BCD1, CRT1 and manual byte export");

extern volatile uint32_t accu_boot_entry_words[];

void accu_boot_count_capture(void)
{
    const volatile struct accu_ipl3_count *const ipl3 = (void *)ACCU_IPL3_COUNT_ADDRESS;
    if (ipl3->magic == ACCU_IPL3_COUNT_MAGIC) {
        /* The IPL3 ledger lives in word-wide SP DMEM. */
        report.ipl3 = (struct accu_ipl3_count){
            .magic = ACCU_IPL3_COUNT_MAGIC, .first = ipl3->first,
            .before_reset = ipl3->before_reset, .after_reset = ipl3->after_reset,
            .stage2_offer = ipl3->stage2_offer, .stage2_entry = ipl3->stage2_entry,
        };
    }
    const volatile uint32_t *const entry = UncachedAddr(accu_boot_entry_words);
    report.elf_count = entry[0];
}

static void write_count(uint32_t count)
{
    __asm__ volatile("mtc0 %0,$9; nop; nop; nop" :: "r"(count) : "memory");
}

static void run_arm(struct count_arm *arm, bool reset)
{
    write_count(SEED);
    arm->before = C0_COUNT();
    if (reset)
        write_count(0);
    arm->after = C0_COUNT();
    arm->at_guard = C0_COUNT();
    arm->waited = arm->at_guard < DEADLINE;

    uint32_t now = arm->at_guard;
    /* A broken Count must not trap the suite in the deadline wait. */
    for (unsigned i = 0; now < DEADLINE && i < DEADLINE; ++i)
        now = C0_COUNT();
    arm->released = now;
}

static bool selected_cold_profile(unsigned profile)
{
    struct accu_scope_selection selection;
    return get_tv_type() == TV_NTSC && sys_reset_type() == RESET_COLD &&
           accu_scope_read_selection(&selection) && selection.version == ACCU_SCOPE_CONFIG_VERSION &&
           selection.id == ACCU_BOOT_COUNT && selection.parameter == profile;
}

static void count_refresh_result(struct accu_result *result, unsigned profile)
{
    if (!selected_cold_profile(profile)) {
        accu_skip(result, ACCU_SKIP_BOOT_FIXTURE);
        return;
    }
    const volatile struct accu_ipl3_refresh *const saved = (void *)ACCU_IPL3_REFRESH_ADDRESS;
    if (saved->magic != ACCU_IPL3_REFRESH_MAGIC || saved->profile != profile) {
        accu_skip(result, ACCU_SKIP_BOOT_FIXTURE);
        return;
    }
    struct count_refresh_report *const packet = (void *)ACCU_SCRATCH(probe_packet);
    packet->refresh = *saved;
    const struct accu_ipl3_refresh *const raw = &packet->refresh;
    uint32_t failed = report.failed;
    if (report.ipl3.magic != ACCU_IPL3_COUNT_MAGIC || report.ipl3.first != raw->first ||
        report.ipl3.before_reset != raw->before_reset || report.ipl3.after_reset != raw->after_reset)
        failed |= BAD_REFRESH_LEDGER;
    if (raw->nreads != ACCU_IPL3_REFRESH_READS || (raw->vi_control & 3) ||
        !(raw->sp_status & 1) || raw->sp_dma_full || raw->sp_dma_busy ||
        !(raw->enable_value & ACCU_IPL3_REFRESH_AUTO))
        failed |= BAD_REFRESH_CONFIG;
    if ((int32_t)(raw->before_wait - raw->first) < 0 ||
        (int32_t)(raw->before_reset - raw->before_wait) <
            (profile == ACCU_IPL3_REFRESH_DELAYED ? ACCU_IPL3_REFRESH_DELAY : 0) ||
        raw->enable_before < raw->after_reset)
        failed |= BAD_REFRESH_ORDER;
    uint32_t previous = raw->enable_before;
    for (unsigned i = 0; i < raw->nreads && i < ACCU_IPL3_REFRESH_READS; ++i) {
        const struct accu_ipl3_refresh_read *const read = &raw->reads[i];
        if (read->before < previous || read->after < read->before)
            failed |= BAD_REFRESH_ORDER;
        if ((read->value ^ raw->enable_value) & ~ACCU_IPL3_REFRESH_BANK)
            failed |= BAD_REFRESH_CONFIG;
        previous = read->after;
    }
    packet->magic = 0x42435231; /* BCR1 */
    packet->version = 1;
    packet->failed = failed;
    packet->count = report;
    data_cache_hit_writeback(packet, sizeof *packet);
    accu_boot_probe_record(ACCU_BOOT_COUNT, failed, packet, sizeof *packet);
    accu_exact(result, failed, 0);
}

static void count_transport_result(struct accu_result *result, unsigned profile)
{
    const volatile struct accu_ipl3_transport *const saved = (void *)ACCU_IPL3_REFRESH_ADDRESS;
    if (!selected_cold_profile(profile) || saved->magic != ACCU_IPL3_TRANSPORT_MAGIC ||
        saved->profile != profile) {
        accu_skip(result, ACCU_SKIP_BOOT_FIXTURE);
        return;
    }

    struct count_transport_report *const packet = (void *)ACCU_SCRATCH(probe_packet);
    packet->magic = ACCU_IPL3_TRANSPORT_MAGIC;
    packet->version = 1;
    packet->count = report;
    packet->transport = *saved;
    const struct accu_ipl3_transport *const raw = &packet->transport;
    uint32_t failed = report.failed;
    if (report.ipl3.magic != ACCU_IPL3_COUNT_MAGIC || raw->pipe > 4 ||
        (raw->print_target == raw->sham_target) != (profile == ACCU_IPL3_TRANSPORT_SHAM))
        failed |= BAD_TRANSPORT_LEDGER;

    /* All Stage 1 stamps precede the existing Count write. Check their
       ordering across rollover without grading any transport duration. */
    const uint32_t timeline[] = {
        report.ipl3.first, raw->select_before, raw->select_after, raw->stamp_before, raw->stamp_after,
        raw->pi_before, raw->pi_after, raw->before_init, raw->after_init, raw->before_print,
        raw->after_print, raw->finished, report.ipl3.before_reset,
    };
    for (unsigned i = 1; i < sizeof timeline / sizeof *timeline; ++i) {
        if ((int32_t)(timeline[i] - timeline[i - 1]) < 0)
            failed |= BAD_TRANSPORT_ORDER;
    }
    packet->failed = failed;
    data_cache_hit_writeback(packet, sizeof *packet);
    accu_boot_probe_record(ACCU_BOOT_COUNT, failed, packet, sizeof *packet);
    accu_exact(result, failed, 0);
}

static bool divider_current_valid(const struct accu_ipl3_divider *p, const struct count_divider_current *tail)
{
    const struct accu_ipl3_current *const current = &tail->current;
    const struct accu_ipl3_divider_current *const path = &tail->path;
    struct accu_result current_result;
    accu_boot_current_test(&current_result);
    if (current_result.kind != ACCU_EQUAL || path->magic != ACCU_IPL3_DIVIDER_CURRENT_MAGIC ||
        path->profile != p->profile)
        return false;

    for (unsigned slot = 0; slot < ACCU_IPL3_CURRENT_SLOTS; ++slot) {
        const struct accu_ipl3_divider_trial *const chip = &p->chip[slot];
        const struct accu_ipl3_current_trial *const trial = &current->trials[slot];
        const unsigned count = chip->counts & 255;
        const uint32_t begin = path->automatic_begin[slot];
        if (count ? !chip->before || begin <= chip->before || begin >= chip->after : begin != 0)
            return false;
        const bool mapped = current->installed & (1u << slot);
        if (mapped && (count != (trial->automatic >> 24) || !(chip->counts & 0x100u) ||
                       (chip->counts >> 24) != (trial->manual >> 24)))
            return false;

        /* Reuse the same terminal, previous and winner fields that
           #2501 saw. Only compare winner order inside the saved suffix. */
        const uint8_t *const values = path->readback[slot];
        const unsigned winner = trial->automatic & 255;
        for (unsigned i = 0; i < ACCU_IPL3_AUTO_TAIL_COUNT; ++i) {
            const unsigned code = ACCU_IPL3_AUTO_TAIL_FIRST + i;
            const unsigned sample = values[i];
            if (code >= count) {
                if (sample != ACCU_IPL3_CURRENT_MISSING)
                    return false;
                continue;
            }
            if (sample > 63)
                return false;
            if (!mapped)
                continue;
            const bool terminal = code + 1 == count;
            if (terminal ? sample != ((trial->automatic >> 8) & 255) : (int)sample > trial->target)
                return false;
            if (code + 2 == count && sample != ((trial->automatic >> 16) & 255))
                return false;
            if (winner >= ACCU_IPL3_AUTO_TAIL_FIRST) {
                const unsigned selected = values[winner - ACCU_IPL3_AUTO_TAIL_FIRST];
                const unsigned error = abs((int)sample - trial->target);
                const unsigned best = abs((int)selected - trial->target);
                if (error < best || (error == best && code < winner))
                    return false;
            }
        }
    }
    return true;
}

static bool divider_manual_valid(const struct accu_ipl3_divider *p, const struct count_divider_current *tail)
{
    for (unsigned slot = 0; slot < ACCU_IPL3_CURRENT_SLOTS; ++slot) {
        const struct accu_ipl3_divider_trial *const chip = &p->chip[slot];
        const struct accu_ipl3_current_trial *const trial = &tail->current.trials[slot];
        const struct accu_ipl3_manual_slot *const trace = &tail->manual.slot[slot];
        const unsigned count = chip->counts >> 24;
        const bool mapped = tail->current.installed & (1u << slot);
        const unsigned marks[] = {trace->first_zero, trace->first_nonzero,
                                  count ? count - 1 : ACCU_IPL3_CURRENT_MISSING};
        const uint32_t end = (chip->counts & 255) ? tail->path.automatic_begin[slot] : chip->after;
        if (count > ACCU_IPL3_MANUAL_CODES || trace->present != (count > 0) ||
            (mapped && trace->first_nonzero == ACCU_IPL3_CURRENT_MISSING) ||
            (count && marks[ACCU_IPL3_MANUAL_ZERO] != 0 && marks[ACCU_IPL3_MANUAL_NONZERO] != 0))
            return false;
        if (trace->first_zero != ACCU_IPL3_CURRENT_MISSING && trace->first_nonzero != ACCU_IPL3_CURRENT_MISSING) {
            const unsigned earlier = trace->first_zero < trace->first_nonzero ? ACCU_IPL3_MANUAL_ZERO :
                                     ACCU_IPL3_MANUAL_NONZERO;
            const unsigned later = earlier ^ 1;
            if (trace->cut[earlier].after_block >= trace->cut[later].before_mode)
                return false;
        }

        for (unsigned block = 0; block < ACCU_IPL3_MANUAL_BLOCKS; ++block) {
            const struct accu_ipl3_manual_cut *const cut = &trace->cut[block];
            if (marks[block] == ACCU_IPL3_CURRENT_MISSING) {
                if (cut->before_mode || cut->before_block || cut->after_block)
                    return false;
            } else {
                if (marks[block] >= count || cut->before_mode <= chip->before ||
                    cut->before_block <= cut->before_mode || cut->after_block <= cut->before_block ||
                    cut->after_block >= end)
                    return false;
                const struct accu_ipl3_manual_cut *const terminal = &trace->cut[ACCU_IPL3_MANUAL_TERMINAL];
                if (marks[block] == count - 1) {
                    if (cut->before_mode != terminal->before_mode || cut->before_block != terminal->before_block ||
                        cut->after_block != terminal->after_block)
                        return false;
                } else if (cut->after_block >= terminal->before_mode) {
                    return false;
                }
            }

            unsigned hits = 0;
            for (unsigned i = 0; i < ACCU_IPL3_MANUAL_SAMPLES; ++i)
                hits += __builtin_popcount(trace->bytes[block][i]);
            const unsigned code = ACCU_IPL3_MANUAL_FIRST + block;
            if (code >= count) {
                if (hits || trace->hits[block] != ACCU_IPL3_CURRENT_MISSING)
                    return false;
                continue;
            }
            /* The untouched float accumulator counts each surviving bit
               exactly. Match it against the data prior to the shift loop. */
            if (hits != trace->hits[block] ||
                (hits ? code < trace->first_nonzero || code == trace->first_zero :
                        code < trace->first_zero || code == trace->first_nonzero) ||
                (code + 1 < count && hits == 8 * ACCU_IPL3_MANUAL_SAMPLES))
                return false;
            if (mapped && count - code <= 3 &&
                hits != ((trial->manual >> (8 * (count - code - 1))) & 255))
                return false;
        }
    }
    return true;
}

static void count_divider_result(struct accu_result *result, unsigned profile)
{
    const volatile struct accu_ipl3_divider *const saved = (void *)ACCU_IPL3_REFRESH_ADDRESS;
    if (!selected_cold_profile(profile) || saved->magic != ACCU_IPL3_DIVIDER_MAGIC || saved->profile != profile) {
        accu_skip(result, ACCU_SKIP_BOOT_FIXTURE);
        return;
    }
    struct count_divider_report *const packet = (void *)ACCU_SCRATCH(probe_packet);
    const unsigned rows = saved->count <= ACCU_IPL3_DIVIDER_ROWS ? saved->count : 0;
    const size_t bytes = offsetof(struct count_divider_report, divider.markers) + rows * sizeof saved->markers[0];
    const volatile uint32_t *const source = (const volatile void *)saved;
    uint32_t *const dest = (void *)&packet->divider;
    for (unsigned i = 0; i < (bytes - offsetof(struct count_divider_report, divider)) / 4; ++i)
        dest[i] = source[i];

    const struct accu_ipl3_divider *const p = &packet->divider;
    uint32_t failed = report.failed;
    if (report.ipl3.magic != ACCU_IPL3_COUNT_MAGIC || report.ipl3.first != p->first ||
        report.ipl3.before_reset != p->reset[1] || report.ipl3.after_reset != p->reset[2] ||
        rows != ACCU_IPL3_DIVIDER_ROWS || p->flags ||
        (p->vi[0] & 3) || !(p->sp[0] & 1) || p->sp[1] || p->sp[2] ||
        p->dpc_before != p->dpc_after || p->code != ACCU_IPL3_DIVIDER_CODE ||
        !(p->enable & ACCU_IPL3_REFRESH_AUTO) || p->anchor[2] != ACCU_IPL3_REFRESH_BANK)
        failed |= BAD_DIVIDER_LEDGER;

    const uint32_t pre[] = {p->first, p->wait, p->compare_first[0], p->compare_first[1],
                            p->compare_first[2], p->compare_first[3], p->compare[0], p->compare[1],
                            p->compare[2], p->compare[3], p->reset[0], p->reset[1]};
    const uint32_t post[] = {p->reset[2], p->reset[3], p->calibration_enter, p->calibration_exit,
                             p->enable_store, p->readback[0], p->readback[2], p->install_before,
                             p->install_after, p->anchor[0], p->anchor[1], p->marker_end,
                             p->clear_entry, p->clear_offer_end, p->clear_drained,
                             report.ipl3.stage2_offer, report.ipl3.stage2_entry, report.elf_count};
    for (unsigned i = 1; i < sizeof pre / sizeof *pre; ++i)
        if ((int32_t)(pre[i] - pre[i - 1]) < 0)
            failed |= BAD_DIVIDER_LEDGER;
    for (unsigned i = 1; i < sizeof post / sizeof *post; ++i)
        if ((int32_t)(post[i] - post[i - 1]) < 0)
            failed |= BAD_DIVIDER_LEDGER;
    const unsigned wait = profile == ACCU_IPL3_DIVIDER_DELAYED ? ACCU_IPL3_REFRESH_DELAY : 0;
    if ((int32_t)(p->compare_first[0] - p->wait) < (int32_t)wait || p->reset[2] >= RESET_LIMIT)
        failed |= BAD_DIVIDER_LEDGER;

    uint32_t previous = p->calibration_enter;
    for (unsigned i = 0; i < sizeof p->chip / sizeof *p->chip; ++i) {
        const struct accu_ipl3_divider_trial *const chip = &p->chip[i];
        if (!chip->before)
            continue;
        if (chip->before < previous || chip->after < chip->before || chip->after > p->calibration_exit ||
            !(chip->counts >> 24) || (chip->counts >> 24) > 64 || (chip->counts & 0xff) > 64)
            failed |= BAD_DIVIDER_LEDGER;
        previous = chip->after;
    }

    const uint32_t metadata = p->enable & ~ACCU_IPL3_REFRESH_BANK;
    if ((p->readback[1] & ~ACCU_IPL3_REFRESH_BANK) != metadata)
        failed |= BAD_DIVIDER_LEDGER;
    previous = p->anchor[1];
    for (unsigned i = 0; i < rows; ++i) {
        const struct accu_ipl3_divider_marker *const r = &p->markers[i];
        if (r->before < previous || r->open[0] <= r->before || r->close[0] <= r->open[1] ||
            r->after <= r->close[1] || r->after > p->marker_end ||
            r->open[1] - r->open[0] != 1 || r->close[1] - r->close[0] - 1 > 1)
            failed |= BAD_DIVIDER_PHASE;
        if ((r->old & ~ACCU_IPL3_REFRESH_BANK) != metadata ||
            (r->value & ~ACCU_IPL3_REFRESH_BANK) != metadata || (r->confirm & ~ACCU_IPL3_REFRESH_BANK) != metadata)
            failed |= BAD_DIVIDER_LEDGER;
        previous = r->after;
    }
    const volatile struct accu_ipl3_divider_current *const path = (void *)ACCU_IPL3_DIVIDER_CURRENT_ADDRESS;
    struct count_divider_current *const tail = (void *)((uint8_t *)packet + bytes);
    size_t current_bytes = 0;
    const void *const current = accu_boot_current_data(2501, &current_bytes);
    memset(tail, 0, sizeof *tail);
    if (current && current_bytes == sizeof tail->current)
        memcpy(&tail->current, current, sizeof tail->current);
    tail->path = *path;
    tail->manual = *(const volatile struct accu_ipl3_divider_manual *)ACCU_IPL3_DIVIDER_MANUAL_ADDRESS;
    if (!divider_current_valid(p, tail))
        failed |= BAD_DIVIDER_CURRENT;
    if (!divider_manual_valid(p, tail))
        failed |= BAD_DIVIDER_MANUAL;

    packet->magic = 0x42434431; /* BCD1 */
    packet->version = 4;
    packet->failed = failed;
    packet->count = report;
    data_cache_hit_writeback(packet, bytes + sizeof *tail);
    accu_boot_probe_record(ACCU_BOOT_COUNT, failed, packet, bytes + sizeof *tail);
    accu_exact(result, failed, 0);
}

#include "boot_compare_return.inc"
#include "boot_auto_mode_result.inc"
#include "boot_application_budget_result.inc"
#include "boot_imem_throughput_result.inc"
#if ACCU64_BOOT_IMEM_ENABLED
#include "boot_sp_data_turns_result.inc"
#include "boot_sp_absent_read_result.inc"
#endif

/* Both arms start above the deadline. Writing zero must force the wait, while
 * retaining Count must pass straight through. Check the release value as well as
 * which branch ran, then account for both intervals when restoring the caller's
 * clock. */
void accu_boot_count_test(struct accu_result *result)
{
    const unsigned profile = accu_test_argument();
#if ACCU64_BOOT_IMEM_ENABLED
    if (car_profile(profile)) {
        boot_sp_absent_read_result(result, profile);
        return;
    }
    if (boot_sp_data_turns_profile(profile)) {
        boot_sp_data_turns_result(result, profile);
        return;
    }
#endif
    if (boot_imem_profile(profile)) {
        boot_imem_result(result, profile);
        return;
    }
    if (profile == BCT_FORWARD || profile == BCT_REVERSE ||
        profile == BCT_STORES_FORWARD || profile == BCT_STORES_REVERSE) {
        count_compare_return_result(result, profile);
        return;
    }
    const uint32_t status = C0_STATUS();
    C0_WRITE_STATUS(status & ~1u);
    const uint32_t compare = C0_COMPARE();
    const bool pending = (C0_CAUSE() & TIMER_IRQ) != 0;
    const uint32_t saved = C0_COUNT();

    run_arm(&report.reset, true);
    run_arm(&report.retain, false);

    if (!pending && (C0_CAUSE() & TIMER_IRQ))
        C0_WRITE_COMPARE(compare);
    const uint32_t elapsed = (report.reset.before - SEED) + report.reset.released +
                             (report.retain.released - SEED);
    write_count(saved + elapsed);
    C0_WRITE_STATUS(status);

    uint32_t failed = 0;
    if (report.reset.before - SEED >= RESET_LIMIT || report.reset.after >= RESET_LIMIT ||
        !report.reset.waited)
        failed |= BAD_RESET;
    if (report.retain.before - SEED >= RESET_LIMIT || report.retain.after < report.retain.before ||
        report.retain.after - report.retain.before >= RESET_LIMIT || report.retain.waited)
        failed |= BAD_RETAIN;
    if (report.reset.released < DEADLINE || report.reset.released >= DEADLINE + RESET_LIMIT ||
        report.retain.released != report.retain.at_guard)
        failed |= BAD_RELEASE;
    /* The instrumented cold NTSC IPL3 uses adjacent MTC0, MFC0 and
       SW in uncached SP DMEM. That saved ledger is independent of
       the runtime C arm and the first SI transaction. */
    if (!accu_ipl3_calibration_profile(profile) && !accu_ipl3_budget_continuous(profile) &&
        report.ipl3.magic == ACCU_IPL3_COUNT_MAGIC && get_tv_type() == TV_NTSC &&
        sys_reset_type() == RESET_COLD && report.ipl3.after_reset != 0)
        failed |= BAD_IPL3_RESET;
    report.magic = 0x41434354;
    report.version = 1;
    report.failed = failed;
    report.deadline = DEADLINE;

    data_cache_hit_writeback(&report, sizeof report);
    accu_boot_probe_record(ACCU_BOOT_COUNT, failed, &report, sizeof report);
    if (profile == ACCU_IPL3_TRANSPORT_PRINT || profile == ACCU_IPL3_TRANSPORT_SHAM)
        count_transport_result(result, profile);
    else if (accu_ipl3_divider_profile(profile))
        count_divider_result(result, profile);
    else if (accu_ipl3_auto_profile(profile))
        count_auto_result(result, profile);
    else if (accu_ipl3_budget_profile(profile) || accu_ipl3_budget_continuous(profile)
#ifdef ACCU64_BOOT_CACHE_DRAIN
             || boot_reset_transfer_profile(profile)
#endif
             )
        count_budget_result(result, profile);
    else if (profile)
        count_refresh_result(result, profile);
    else
        accu_exact(result, failed, 0);
}
