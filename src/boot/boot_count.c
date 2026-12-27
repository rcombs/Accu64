#include "accu64.h"
#include "boot_ipl3.h"
#include "boot_probe.h"
#include "rdram_fixtures.h"
#include "scope_mailbox.h"

#include <rdk.h>

enum {
    DEADLINE = 4096, SEED = 8192, RESET_LIMIT = 1024, TIMER_IRQ = 1u << 15,
    BAD_RESET = 1, BAD_RETAIN = 2, BAD_RELEASE = 4, BAD_IPL3_RESET = 8,
    BAD_REFRESH_LEDGER = 16, BAD_REFRESH_ORDER = 32, BAD_REFRESH_CONFIG = 64,
    BAD_TRANSPORT_LEDGER = 128, BAD_TRANSPORT_ORDER = 256,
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

/* Both arms start above the deadline. Writing zero must force the wait, while
 * retaining Count must pass straight through. Check the release value as well as
 * which branch ran, then account for both intervals when restoring the caller's
 * clock. */
void accu_boot_count_test(struct accu_result *result)
{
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
    if (report.ipl3.magic == ACCU_IPL3_COUNT_MAGIC && get_tv_type() == TV_NTSC &&
        sys_reset_type() == RESET_COLD && report.ipl3.after_reset != 0)
        failed |= BAD_IPL3_RESET;
    report.magic = 0x41434354;
    report.version = 1;
    report.failed = failed;
    report.deadline = DEADLINE;

    data_cache_hit_writeback(&report, sizeof report);
    accu_boot_probe_record(ACCU_BOOT_COUNT, failed, &report, sizeof report);
    const unsigned profile = accu_test_argument();
    if (profile == ACCU_IPL3_TRANSPORT_PRINT || profile == ACCU_IPL3_TRANSPORT_SHAM)
        count_transport_result(result, profile);
    else if (profile)
        count_refresh_result(result, profile);
    else
        accu_exact(result, failed, 0);
}
