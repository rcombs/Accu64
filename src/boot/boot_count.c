#include "accu64.h"
#include "boot_ipl3.h"
#include "boot_probe.h"

#include <rdk.h>

enum {
    DEADLINE = 4096, SEED = 8192, RESET_LIMIT = 1024, TIMER_IRQ = 1u << 15,
    BAD_RESET = 1, BAD_RETAIN = 2, BAD_RELEASE = 4, BAD_IPL3_RESET = 8,
};

struct count_arm {
    uint32_t before, after, at_guard, released, waited;
};
static struct {
    uint32_t magic, version, failed, elf_count, deadline;
    struct accu_ipl3_count ipl3;
    struct count_arm reset, retain;
} report ACCU_BOOT_PACKET;
_Static_assert(sizeof report == 84, "Integrated Count USB layout");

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
    accu_exact(result, failed, 0);
}
