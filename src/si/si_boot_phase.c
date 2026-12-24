#include "boot/boot_probe.h"
#include "boot_ipl3.h"
#include "probe_capture.h"
#include "refresh.h"
#include "report.h"
#include "scope_mailbox.h"
#include "scratch_code.h"
#include "si_boot_phase.h"
#include "si_read_recovery_layout.h"
#include "si_visibility.h"
#include "test_policy.h"

#include <rdk.h>

enum {
    SBP_MAGIC = 0x53425031, /* SBP1 */
    PERIOD = SIR_PERIOD_COUNT, CLOCKS = 2 * PERIOD, MIN_READ = 2 * SIR_MIN_READ_COUNT,
    POSITIONS = 6, READS = 1 + 2 * POSITIONS, RECOVERED = SIR_QUIET_COUNT,
    SI_ACTIVE = 0x100b, MI_SI = 2, RI_ENABLE = 0x20000, RI_BANK = 0x10000,
    BAD_BOOT = 1, BAD_STATE = 2, BAD_STAMPS = 4, BAD_WORD = 8, BAD_TIMING = 16,
};

enum {
#define BOOT_WORD(slot, name, operation, address) ENTRY_##name = slot,
#include "boot/boot_fields.inc"
#undef BOOT_WORD
};

struct sbp_trace {
    uint32_t before_si, before_mi, open[3], close[3], value, after_si, after_mi, done;
};
struct sbp_row {
    uint32_t gate, flags;
    struct sbp_trace trace;
};
static struct sbp_packet {
    uint32_t magic, version, flags, complete, expected, stride, code, load;
    uint32_t region, reset, elf_stamp, elf_count, elf_si, elf_mi, count_begin, count_end;
    uint32_t status_before, status_after, cause_before, cause_after, mask_before, mask_after;
    uint32_t busy_before, busy_after, ri_before, ri_after, vi_before, vi_after;
    struct accu_ipl3_count ipl3;
    struct sbp_row rows[READS];
} packet ACCU_BOOT_PACKET;

extern const uint32_t sbp_image[], sbp_end[], sbp_load[];
extern volatile uint32_t accu_boot_entry_words[];
_Static_assert(sizeof(struct sbp_trace) == SBP_TRACE_BYTES &&
               offsetof(struct sbp_trace, open) == SBP_OPEN &&
               offsetof(struct sbp_trace, close) == SBP_CLOSE &&
               offsetof(struct sbp_trace, done) == SBP_DONE &&
               offsetof(struct sbp_packet, rows) == 136 &&
               sizeof(struct sbp_row) == 56, "SBP1 sampler and packet layout");
ACCU_SCRATCH_CHECK(si_stream_code, SIL_CODE_BYTES, 32);

static const volatile uint32_t *const mi = (void *)0xa4300008u;
static const volatile uint32_t *const ri = (void *)0xa4700010u;
static const volatile uint32_t *const vi = (void *)0xa4400000u;

static unsigned half(const uint32_t stamps[3])
{
    return stamps[1] - stamps[0] - 1;
}

static bool taps(const uint32_t stamps[3])
{
    return half(stamps) < 2 && stamps[2] - stamps[0] == 3;
}

static uint32_t next_gate(unsigned arm, uint32_t previous)
{
    const unsigned position = arm <= POSITIONS ? arm - 1 : READS - 1 - arm;
    const uint32_t ready = previous + RECOVERED;
    return ((ready + PERIOD - 1) / PERIOD) * PERIOD + (PERIOD / POSITIONS) * position;
}

static void check(struct sbp_row *r)
{
    const struct sbp_trace *const t = &r->trace;
    const uint32_t age = t->open[2] - r->gate;
    if (!t->done || ((t->before_si | t->after_si) & SI_ACTIVE) ||
        t->before_si != t->after_si || (t->before_mi & MI_SI) || t->before_mi != t->after_mi ||
        t->before_mi != packet.rows[0].trace.before_mi)
        r->flags |= BAD_STATE;
    if (!taps(t->open) || !taps(t->close) || t->close[0] - t->open[2] > 4096 ||
        (r->gate && (age < 4 || age > 11)))
        r->flags |= BAD_STAMPS;
    /* RDK's boot-end write and the PIF's acknowledgement leave
       the final word zero on the direct cold path. */
    if (t->done && t->value)
        r->flags |= BAD_WORD;
}

static unsigned residue(const uint32_t taps[3], unsigned index)
{
    return 2 * (taps[index] % PERIOD) + half(taps);
}

static void score(struct accu_result *result)
{
    /* The IPL3 reset can change the absolute phase across power-ons.
       The first dependent close anchors this boot's PIF cadence.
       Every settled arm must obey that cadence and the SIR1 lower
       bound. Additional periods are retained as observations. */
    const unsigned phase = residue(packet.rows[0].trace.close, 0);
    for (unsigned i = 0; i < packet.complete; ++i) {
        const struct sbp_trace *const t = &packet.rows[i].trace;
        const int elapsed = (int)(2 * (t->close[0] - t->open[2])) +
                            (int)half(t->close) - (int)half(t->open);
        const unsigned ready = (residue(t->open, 2) + MIN_READ) % CLOCKS;
        const int earliest = MIN_READ + (phase + CLOCKS - ready) % CLOCKS;
        accu_timing_check(result, (int)residue(t->close, 0) - (int)phase, 0, 0);
        accu_timing_check(result, elapsed < earliest ? elapsed - earliest : 0, 0, 0);
    }
}

/* Ordered after the existing runtime snapshot and before the boot SI
   probes. The SDK has acknowledged SI, but neither it nor this hook
   launches a Joybus transaction before the first timed direct read. */
static void capture(void)
{
    struct accu_scope_selection selection;
    if (!accu_scope_read_selection(&selection) || selection.version != ACCU_SCOPE_CONFIG_VERSION ||
        selection.id != SI_COMPLETION_OWNER || selection.parameter != SI_BOOT_PHASE_SCOPE)
        return;

    const volatile uint32_t *const elf = UncachedAddr(accu_boot_entry_words);
    const volatile struct accu_ipl3_count *const ipl3 = (void *)ACCU_IPL3_COUNT_ADDRESS;
    const size_t bytes = (uintptr_t)sbp_end - (uintptr_t)sbp_image;
    packet = (struct sbp_packet){
        .magic = SBP_MAGIC, .version = 1, .expected = READS, .stride = sizeof(struct sbp_row),
        .code = SIL_RUNNER, .load = SIL_RUNNER + (uintptr_t)sbp_load - (uintptr_t)sbp_image,
        .region = get_tv_type(), .reset = sys_reset_type(),
        .elf_stamp = elf[ACCU_BOOT_ENTRY_WORDS], .elf_count = elf[ENTRY_count_begin],
        .elf_si = elf[ENTRY_si_status], .elf_mi = elf[ENTRY_mi_intr],
        .count_begin = C0_COUNT(), .status_before = C0_STATUS(),
    };
    /* SP DMEM is word-wide MMIO. An aggregate copy can emit LD
       from the aligned ledger and stall the original console. */
    packet.ipl3.magic = ipl3->magic;
    packet.ipl3.first = ipl3->first;
    packet.ipl3.before_reset = ipl3->before_reset;
    packet.ipl3.after_reset = ipl3->after_reset;
    packet.ipl3.stage2_offer = ipl3->stage2_offer;
    packet.ipl3.stage2_entry = ipl3->stage2_entry;
    if (packet.region != TV_NTSC || packet.reset != RESET_COLD)
        return;
    if (packet.elf_stamp != ACCU_BOOT_ENTRY_STAMP || packet.ipl3.magic != ACCU_IPL3_COUNT_MAGIC ||
        packet.ipl3.after_reset >= 1024 || packet.elf_count < packet.ipl3.after_reset ||
        packet.count_begin < packet.elf_count || packet.count_begin > UINT32_MAX - (1u << 20) ||
        bytes > SIL_CODE_BYTES) {
        packet.flags = BAD_BOOT;
        return;
    }

    C0_WRITE_STATUS(packet.status_before & ~1u);
    packet.cause_before = C0_CAUSE();
    packet.mask_before = mi[1];
    packet.ri_before = *ri;
    packet.vi_before = *vi;
    packet.busy_before = accu_refresh_devices_busy();
    if (packet.busy_before || packet.vi_before || !(packet.ri_before & RI_ENABLE)) {
        packet.flags = BAD_STATE;
    } else {
        accu_install_code(ACCU_SCRATCH(si_stream_code), sbp_image, bytes);
        typedef void worker(struct sbp_trace *, uint32_t);
        worker *const read_pif = (worker *)ACCU_SCRATCH(si_stream_code);
        for (unsigned i = 0; i < READS; ++i) {
            struct sbp_row *const r = &packet.rows[packet.complete++];
            if (i)
                r->gate = next_gate(i, packet.rows[i - 1].trace.close[0]);
            read_pif(&r->trace, r->gate);
            check(r);
            packet.flags |= r->flags;
            if (r->flags)
                break;
        }
    }
    packet.busy_after = accu_refresh_devices_busy();
    packet.vi_after = *vi;
    packet.ri_after = *ri;
    packet.mask_after = mi[1];
    packet.cause_after = C0_CAUSE();
    packet.count_end = C0_COUNT();
    C0_WRITE_STATUS(packet.status_before);
    packet.status_after = C0_STATUS();
    if (packet.busy_after || packet.vi_before != packet.vi_after ||
        ((packet.ri_before ^ packet.ri_after) & ~RI_BANK) ||
        packet.mask_before != packet.mask_after || packet.status_before != packet.status_after)
        packet.flags |= BAD_STATE;
}

const struct accu_test_service service_559 = {.order = 2, .early = capture};

void accu_si_boot_phase_result(struct accu_result *result)
{
    if (!packet.magic) {
        accu_skip(result, ACCU_SKIP_BOOT_FIXTURE);
        return;
    }
    accu_probe_capture(SI_COMPLETION_OWNER, &packet,
                       offsetof(struct sbp_packet, rows) + packet.complete * sizeof(struct sbp_row));
    if (packet.region != TV_NTSC || packet.reset != RESET_COLD) {
        accu_skip(result, packet.region != TV_NTSC ? ACCU_SKIP_TV_REGION : ACCU_SKIP_BOOT_FIXTURE);
        return;
    }
    /* A warm rerun of a scope-selected ROM grades the retained cold
       packet again. Keep the exact guard independent of its timing flag. */
    accu_exact(result, (packet.flags & ~BAD_TIMING) | (packet.complete != READS ? BAD_STATE : 0), 0);
    if (!(packet.flags & ~BAD_TIMING) && packet.complete == READS) {
        score(result);
        if (accu_outside(result))
            packet.flags |= BAD_TIMING;
    }
}
