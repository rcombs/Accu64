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
    PERIOD = SIR_PERIOD_COUNT, CLOCKS = 2 * PERIOD, CLOSE_SKEW = 3,
    POSITIONS = 6, READS = 1 + 2 * POSITIONS, RECOVERED = SIR_QUIET_COUNT,
    MAX_BOOT_SPAN = 1 << 20,
    RI_ENABLE = 0x20000, RI_BANK = 0x10000,
    BAD_BOOT = 1, BAD_STATE = 2, BAD_STAMPS = 4, BAD_WORD = 8, BAD_TIMING = 16,
    BAD_ENTRY = 32, BAD_EPOCH = 64,
    DPC_CLOCK_MASK = 0xffffff, MAX_EPOCH_CUT = 1024,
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
static struct sbp_trace entry_trace __attribute__((section(".data.sbp_entry"), aligned(8)));

static struct sbp_packet {
    uint32_t magic, version, flags, complete, expected, stride, code, load;
    uint32_t region, reset, elf_stamp, elf_count, elf_si, elf_mi, count_begin, count_end;
    uint32_t status_before, status_after, cause_before, cause_after, mask_before, mask_after;
    uint32_t busy_before, busy_after, ri_before, ri_after, vi_before, vi_after;
    struct accu_ipl3_count ipl3;
    struct sbp_row rows[READS];
    uint32_t entry_scope, entry_flags;
    struct sbp_trace entry;
    struct accu_ipl3_epoch epoch;
} packet ACCU_BOOT_PACKET;

extern const uint32_t sbp_image[], sbp_end[];
extern void sbp_entry_sample(volatile struct sbp_trace *, bool read);
extern volatile uint32_t accu_boot_entry_words[];
_Static_assert(sizeof(struct sbp_trace) == SBP_TRACE_BYTES &&
               offsetof(struct sbp_trace, open) == SBP_OPEN &&
               offsetof(struct sbp_trace, close) == SBP_CLOSE &&
               offsetof(struct sbp_trace, done) == SBP_DONE &&
               offsetof(struct sbp_packet, rows) == 136 &&
               sizeof(struct sbp_row) == 56 && offsetof(struct sbp_packet, entry_scope) == 864 &&
               offsetof(struct sbp_packet, epoch) == 920 &&
               sizeof(struct sbp_packet) == 972, "SBP1 sampler and packet layout");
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

static unsigned residue(const uint32_t taps[3], unsigned index)
{
    return 2 * (taps[index] % PERIOD) + half(taps);
}

static int elapsed(const struct sbp_trace *trace)
{
    return (int)(2 * (trace->close[0] - trace->open[2])) +
           (int)half(trace->close) - (int)half(trace->open);
}

static bool idle(const struct sbp_trace *trace)
{
    return trace->done && !(trace->before_si & SBP_SI_ACTIVE) &&
           trace->before_si == trace->after_si && !(trace->before_mi & SBP_MI_SI) &&
           trace->before_mi == trace->after_mi;
}

/* Boot is well within half of the 32-bit Count range. */
static bool ordered(uint32_t first, uint32_t second)
{
    return second - first <= INT32_MAX;
}

/* The initialized ELF record survives startup's BSS scan and clear. */
static void capture_entry(uint32_t id, uint32_t parameter)
{
    if (id == SI_COMPLETION_OWNER && (parameter == SBP_ENTRY_CONTROL_SCOPE ||
        parameter == SBP_ENTRY_READ_SCOPE || accu_ipl3_epoch_profile(parameter)))
        sbp_entry_sample(UncachedAddr(&entry_trace), parameter != SBP_ENTRY_CONTROL_SCOPE);
}

static unsigned check_entry(void)
{
    const struct sbp_trace *const trace = &packet.entry;
    if (!idle(trace))
        return BAD_STATE;
    if (!taps(trace->open) || !taps(trace->close) || !ordered(packet.elf_count, trace->open[0]) ||
        !ordered(trace->open[2], trace->close[0]) ||
        !ordered(trace->close[2], packet.count_begin) || trace->close[2] == packet.count_begin)
        return BAD_STAMPS;
    if (trace->value)
        return BAD_WORD;
    const int clocks = elapsed(trace);
    return (packet.entry_scope == SBP_ENTRY_CONTROL_SCOPE ? clocks != SBP_CONTROL_CLOCKS :
            clocks <= SBP_CONTROL_CLOCKS) ? BAD_TIMING : 0;
}

static bool clock_running(const uint32_t taps[5])
{
    const unsigned ticks = (taps[3] - taps[1]) & DPC_CLOCK_MASK;
    /* A bracket contains both device samples, allowing the fractional
       edge of one DPC tick and the unknown Count half at either end. */
    return ticks && ticks <= MAX_EPOCH_CUT &&
           3 * ticks / 2 <= 2 * (taps[4] - taps[0]) + 3;
}

static bool valid_epoch(void)
{
    const struct accu_ipl3_epoch *const e = &packet.epoch;
    const uint32_t *const old = e->old, *const new = e->new;
    if (e->magic != ACCU_IPL3_EPOCH_MAGIC || e->profile != packet.entry_scope ||
        e->code != ACCU_IPL3_EPOCH_CODE || packet.ipl3.before_reset - old[0] > MAX_EPOCH_CUT ||
        old[2] - old[0] > old[4] - old[0] || old[4] - old[0] > MAX_EPOCH_CUT ||
        new[0] - packet.ipl3.after_reset > new[4] - packet.ipl3.after_reset ||
        new[2] - new[0] > new[4] - new[0] || new[4] - packet.ipl3.after_reset > MAX_EPOCH_CUT)
        return false;
    if (e->profile == ACCU_IPL3_EPOCH_UNBROKEN) {
        if (packet.ipl3.after_reset - packet.ipl3.before_reset > MAX_EPOCH_CUT ||
            !ordered(packet.ipl3.first, packet.ipl3.before_reset))
            return false;
    } else if (new[4] > MAX_EPOCH_CUT) {
        return false;
    }
    if (e->profile != ACCU_IPL3_EPOCH_CLOCK)
        return !(old[1] | old[3] | new[1] | new[3]);
    const unsigned ticks = (new[1] - old[3]) & DPC_CLOCK_MASK;
    return clock_running(old) && clock_running(new) && ticks && ticks <= MAX_EPOCH_CUT;
}

static uint32_t next_gate(unsigned arm, uint32_t previous)
{
    const unsigned position = arm <= POSITIONS ? arm - 1 : READS - 1 - arm;
    const uint32_t ready = previous + RECOVERED;
    /* Visit both sides of the critical opening even if the first
       dependent close is delayed by up to three CPU clocks. */
    const unsigned phase = residue(packet.rows[0].trace.close, 0);
    const unsigned opening =
        (phase + CLOCKS - SIR_MIN_READ_CLOCKS % CLOCKS - CLOSE_SKEW - 1 + position) % CLOCKS;
    return ((ready + PERIOD - 1) / PERIOD) * CLOCKS + opening;
}

static void check(struct sbp_row *r)
{
    const struct sbp_trace *const t = &r->trace;
    if (!taps(t->open) || !taps(t->close) || t->close[0] - t->open[2] > 4096 ||
        (r->gate && 2 * t->open[2] + half(t->open) != r->gate))
        r->flags |= BAD_STAMPS;
    /* RDK's boot-end write and the PIF's acknowledgement leave
       the final word zero on the direct cold path. */
    if (t->done && t->value)
        r->flags |= BAD_WORD;
}

static void score(struct accu_result *result)
{
    if (accu_ipl3_epoch_pair(packet.entry_scope)) {
        /* The late anchor uses the same ungated PIF read as the first
           row of the phase sweep. Its absolute phase is observed. */
        const int clocks = elapsed(&packet.rows[0].trace);
        accu_timing_check(result, clocks < SIR_MIN_READ_CLOCKS ? clocks - SIR_MIN_READ_CLOCKS : 0, 0, 0);
        return;
    }
    /* A PIF reply can reach the CPU use witness up to one bridge
       quantum after its serial edge. Intersect the phase brackets
       from all closes, including the first, on the same 96-clock
       lattice. Extra full periods do not excuse an early reply. */
    const unsigned first = residue(packet.rows[0].trace.close, 0);
    unsigned phases = (1u << (CLOSE_SKEW + 1)) - 1;
    for (unsigned i = 0; i < packet.complete; ++i) {
        const struct sbp_trace *const t = &packet.rows[i].trace;
        const int clocks = elapsed(t);
        const unsigned ready = (residue(t->open, 2) + SIR_MIN_READ_CLOCKS) % CLOCKS;
        accu_timing_check(result, clocks < SIR_MIN_READ_CLOCKS ? clocks - SIR_MIN_READ_CLOCKS : 0, 0, 0);
        for (unsigned delay = 0; delay <= CLOSE_SKEW; ++delay) {
            const unsigned phase = (first + CLOCKS - delay) % CLOCKS;
            const int earliest = SIR_MIN_READ_CLOCKS + (phase + CLOCKS - ready) % CLOCKS;
            const int excess = clocks - earliest;
            if (excess < 0 || excess % CLOCKS > CLOSE_SKEW)
                phases &= ~(1u << delay);
        }
    }
    accu_timing_check(result, phases != 0, 1, 1);
}

/* Ordered after the existing runtime snapshot and before the boot SI
   probes. The SDK has acknowledged SI, but neither it nor this hook
   launches a Joybus transaction before the first timed direct read. */
static void capture(void)
{
    struct accu_scope_selection selection;
    if (!accu_scope_read_selection(&selection) || selection.version != ACCU_SCOPE_CONFIG_VERSION)
        return;
    const bool continuous = selection.id == ACCU_BOOT_COUNT && accu_ipl3_budget_continuous(selection.parameter);
#ifdef ACCU64_BOOT_CACHE_DRAIN
    if (selection.id == ACCU_BOOT_COUNT && (selection.parameter == ACCU_IPL3_CACHE_DRAIN_NOW || continuous ||
        boot_reset_transfer_profile(selection.parameter))) {
        selection.id = SI_COMPLETION_OWNER;
        selection.parameter = SI_BOOT_PHASE_SCOPE;
    }
#endif
    if (selection.id != SI_COMPLETION_OWNER || (selection.parameter != SI_BOOT_PHASE_SCOPE &&
        selection.parameter != SBP_ENTRY_CONTROL_SCOPE && selection.parameter != SBP_ENTRY_READ_SCOPE &&
        !accu_ipl3_epoch_profile(selection.parameter)))
        return;

    const volatile uint32_t *const elf = UncachedAddr(accu_boot_entry_words);
    const volatile struct accu_ipl3_count *const ipl3 = (void *)ACCU_IPL3_COUNT_ADDRESS;
    const size_t bytes = (uintptr_t)sbp_end - (uintptr_t)sbp_image;
    /* This early service runs once, with the retained packet zeroed by
       startup. Fill the header without clearing the rows a second time. */
    packet.magic = SBP_MAGIC;
    packet.version = accu_ipl3_epoch_profile(selection.parameter) ? 4 :
                     selection.parameter == SI_BOOT_PHASE_SCOPE ? 2 : 3;
    const bool pair = accu_ipl3_epoch_pair(selection.parameter);
    packet.expected = pair ? 1 : READS;
    packet.stride = sizeof(struct sbp_row);
    packet.code = SIL_RUNNER;
    packet.load = SIL_RUNNER + SBP_LOAD_OFF;
    packet.region = get_tv_type();
    packet.reset = sys_reset_type();
    packet.elf_stamp = elf[ACCU_BOOT_ENTRY_WORDS];
    packet.elf_count = elf[ENTRY_count_begin];
    packet.elf_si = elf[ENTRY_si_status];
    packet.elf_mi = elf[ENTRY_mi_intr];
    packet.count_begin = C0_COUNT();
    packet.status_before = C0_STATUS();
    /* SP DMEM is word-wide MMIO. An aggregate copy can emit LD
       from the aligned ledger and stall the original console. */
    packet.ipl3.magic = ipl3->magic;
    packet.ipl3.first = ipl3->first;
    packet.ipl3.before_reset = ipl3->before_reset;
    packet.ipl3.after_reset = ipl3->after_reset;
    packet.ipl3.stage2_offer = ipl3->stage2_offer;
    packet.ipl3.stage2_entry = ipl3->stage2_entry;
    if (packet.version >= 3)
        packet.entry_scope = selection.parameter;
    if (packet.region != TV_NTSC || packet.reset != RESET_COLD)
        return;
    if (packet.version >= 3) {
        packet.entry = *(const volatile struct sbp_trace *)UncachedAddr(&entry_trace);
        packet.entry_flags = check_entry();
    }
    if (packet.version == 4) {
        packet.epoch = *(const volatile struct accu_ipl3_epoch *)ACCU_IPL3_REFRESH_ADDRESS;
        if (!valid_epoch())
            packet.entry_flags |= BAD_EPOCH;
    }
    const bool origin = continuous || selection.parameter == ACCU_IPL3_EPOCH_UNBROKEN ||
                        packet.ipl3.after_reset < MAX_EPOCH_CUT;
    if (packet.elf_stamp != ACCU_BOOT_ENTRY_STAMP || packet.ipl3.magic != ACCU_IPL3_COUNT_MAGIC ||
        !origin || !ordered(packet.ipl3.after_reset, packet.elf_count) ||
        !ordered(packet.elf_count, packet.count_begin) ||
        (!pair && packet.count_begin > UINT32_MAX / 2 - MAX_BOOT_SPAN) ||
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
        for (unsigned i = 0; i < packet.expected; ++i) {
            struct sbp_row *const r = &packet.rows[packet.complete++];
            if (i)
                r->gate = next_gate(i, packet.rows[i - 1].trace.close[0]);
            read_pif(&r->trace, r->gate);
            const struct sbp_trace *const t = &r->trace;
            if (!idle(t) || t->before_mi != packet.rows[0].trace.before_mi) {
                r->flags = BAD_STATE;
                packet.flags |= BAD_STATE;
                break;
            }
            if (!taps(t->close) || t->close[0] - packet.count_begin >= MAX_BOOT_SPAN) {
                r->flags = BAD_STAMPS;
                packet.flags |= BAD_STAMPS;
                break;
            }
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

const struct accu_test_service service_559 = {.order = 2, .early = capture, .boot_scope = capture_entry};

#ifdef ACCU64_BOOT_CACHE_DRAIN
size_t accu_si_boot_phase_copy(void *out, uint32_t handoff, unsigned *failed)
{
    if (packet.magic != SBP_MAGIC || packet.version != 2) {
        *failed = BAD_BOOT;
        return 0;
    }
    *failed = packet.flags;
    if (packet.complete != READS || packet.region != TV_NTSC || packet.reset != RESET_COLD ||
        !ordered(handoff, packet.elf_count) || !ordered(packet.count_begin, packet.rows[0].trace.open[0]) ||
        !ordered(packet.rows[READS - 1].trace.close[2], packet.count_end))
        *failed |= BAD_BOOT;
    for (unsigned i = 0; i < packet.complete; ++i) {
        check(&packet.rows[i]);
        *failed |= packet.rows[i].flags;
    }
    const size_t bytes = offsetof(struct sbp_packet, rows) + packet.complete * sizeof(struct sbp_row);
    memcpy(out, &packet, bytes);
    return bytes;
}
#endif

void accu_si_boot_phase_result(struct accu_result *result)
{
    if (!packet.magic) {
        accu_skip(result, ACCU_SKIP_BOOT_FIXTURE);
        return;
    }
    for (unsigned i = 0; i < packet.complete; ++i) {
        check(&packet.rows[i]);
        packet.flags |= packet.rows[i].flags;
    }
    if (packet.region != TV_NTSC || packet.reset != RESET_COLD) {
        accu_skip(result, packet.region != TV_NTSC ? ACCU_SKIP_TV_REGION : ACCU_SKIP_BOOT_FIXTURE);
    } else {
        /* A warm rerun regrades the retained cold packet. */
        const unsigned faults = packet.flags & ~(BAD_TIMING | BAD_ENTRY);
        accu_exact(result, faults | (packet.complete != packet.expected ? BAD_STATE : 0), 0);
        if (!faults && packet.complete == packet.expected) {
            score(result);
            if (accu_outside(result))
                packet.flags |= BAD_TIMING;
        }
        if (packet.entry_flags) {
            accu_exact(result, packet.entry_flags, 0);
            packet.flags |= BAD_ENTRY;
        }
    }
    const size_t bytes = packet.version == 4 ? sizeof packet :
                         packet.version == 3 ? offsetof(struct sbp_packet, epoch) :
                         offsetof(struct sbp_packet, rows) + packet.complete * sizeof(struct sbp_row);
    accu_probe_capture(SI_COMPLETION_OWNER, &packet, bytes);
}
