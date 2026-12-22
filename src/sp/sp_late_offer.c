#include "probe_capture.h"
#include "probe_devices.h"
#include "rdp/rdp_test.h"
#include "rdram_fixtures.h"
#include "scratch_code.h"
#include "sp_late_offer_layout.h"
#include "test_policy.h"

#include <rdk.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

enum {
    SLO_ID = 2488, SLO_MAGIC = 0x534c4f31, /* SLO1 */
    SLO_IP2 = 0x400, SLO_BANK = 0x10000, SLO_REFRESH = 0x20000,
    SLO_SP_IRQ = 1, SLO_DP_IRQ = 0x20, SLO_TIMEOUT = 32768,
    SLO_BAD_SETUP = 1, SLO_BAD_PHASE = 2, SLO_BAD_SP = 4, SLO_BAD_RAM = 8, SLO_BAD_PAYLOAD = 16,
    SLO_BAD_ORDER = 32,
    SLO_EARLY_PAD = 44, SLO_SPLIT_PAD = 116, SLO_LATE_PAD = 188,
};
enum { SLO_PAYLOAD, SLO_PRE, SLO_POST, SLO_DRAIN, SLO_RETIRED, SLO_OBSERVERS };
enum { SLO_ONE, SLO_FOUR, SLO_DISJOINT, SLO_SP_SHAM, SLO_CPU_SHAM, SLO_VARIANTS };
#define SLO_OLD UINT32_C(0xa9106432)
#define SLO_OTHER UINT32_C(0x21e85c76)
#define SLO_GUARD UINT32_C(0xd1954ac3)
#define SLO_LOCAL_SEED UINT32_C(0x2af104b6)

static const uint8_t slots[] = {SLO_EARLY_PAD, 76, 92, 100, 108, SLO_SPLIT_PAD, 124, 136, 148, SLO_LATE_PAD};
static const uint8_t compact_slots[] = {SLO_EARLY_PAD, SLO_SPLIT_PAD, SLO_LATE_PAD};
enum { SLO_ROWS = 2 * sizeof slots * SLO_VARIANTS * SLO_OBSERVERS };

struct slo_bracket { uint32_t lo, hi; };
struct slo_clock {
    struct slo_bracket edge;
    uint32_t ri_before, ri_after, prime, prime_value;
    struct slo_bracket release, issue, drain;
    uint32_t early_lo, early_cause, early_hi;
    struct slo_bracket interrupt;
    uint32_t cause, ready;
    struct slo_bracket ordered;
    uint32_t ordered_value;
};
struct slo_row {
    uint32_t pad, variant, observer, bank, flags;
    struct slo_clock clock;
    uint32_t tag, companion, guard_below, guard_above, backing, backing_errors;
    uint32_t sp_status, sp_pc, sp_mem, sp_dram, sp_len, pending, ack, ri_after;
};
struct slo_packet {
    uint32_t magic, version, stride, profile, count, complete, flags, elapsed;
    uint32_t cpu, issue_pc, drain_pc, rsp_pc, offer_pc, pre_pc, post_pc;
    uint32_t ram, tag, other, local, vi_control, vi_h, vi_v;
    struct slo_row rows[SLO_ROWS];
};

static volatile uint32_t *const sp = (void *)0xa4040000;
static volatile uint32_t *const sp_pc = (void *)0xa4080000;
static volatile uint32_t *const dmem = (void *)0xa4000000;
static volatile uint32_t *const imem = (void *)0xa4001000;
static volatile const uint32_t *const dp = (void *)0xa4100000, *const vi = (void *)0xa4400000;
static volatile const uint32_t *const ai = (void *)0xa4500000, *const pi = (void *)0xa4600010;
static volatile const uint32_t *const si = (void *)0xa4800018, *const ri = (void *)0xa4700010;
static volatile const uint32_t *const mi = (void *)0xa4300008;
static volatile uint32_t *const mi_mask = (void *)0xa430000c;

extern const uint32_t accu_slo_cpu[], accu_slo_cpu_end[], accu_slo_tag[], accu_slo_lead[], accu_slo_sync[];
extern const uint32_t accu_slo_read[];
extern const uint32_t accu_slo_rsp[], accu_slo_rsp_end[], accu_slo_rsp_branch[], accu_slo_rsp_pre[];
extern const uint32_t accu_slo_rsp_offer[], accu_slo_rsp_post[], accu_slo_rsp_retire[], accu_slo_rsp_break[];
extern const uint32_t accu_slo_rsp_marker[];

ACCU_SCRATCH_CHECK(grant_release_code, 0xc00, 32);
ACCU_SCRATCH_CHECK(beam_store_trial, 0x100, 32);
ACCU_SCRATCH_BEFORE(beam_store_trial, grant_release_code);
ACCU_SCRATCH_BEFORE(beam_store_trial, dcr_work);
_Static_assert(SLO_IMAGE_BYTES <= ACCU_grant_release_code_BYTES &&
    (ACCU_beam_store_trial_OFFSET & 0x7ff) + ACCU_beam_store_trial_BYTES <= 0x800 &&
    ACCU_dcr_work_BYTES >= sizeof(struct slo_clock) && sizeof(struct slo_packet) <= ACCU_probe_packet_BYTES &&
    sizeof(struct slo_clock) == 88 && sizeof(struct slo_row) == 164 &&
    offsetof(struct slo_clock, issue) == SLO_T_ISSUE && offsetof(struct slo_clock, ready) == SLO_T_READY &&
    offsetof(struct slo_clock, ordered) == SLO_T_ORDERED,
    "SLO1 same-page row, sampler and capture layout");

static bool slo_idle(void)
{
    return (sp[4] & 13) == 1 && !sp[5] && !sp[6] && !(*mi & (SLO_SP_IRQ | SLO_DP_IRQ)) &&
        !(dp[3] & 0x742) && !ai[1] && !(ai[3] & 0xc0000000u) && !((*pi | *si) & 3);
}

static unsigned slo_rsp_pc(const uint32_t *at)
{
    return SLO_RSP_ENTRY + 4 * (at - accu_slo_rsp);
}

static void slo_rsp_word(const uint32_t *at, uint32_t word)
{
    imem[slo_rsp_pc(at) / 4] = word;
}

static uint32_t slo_ram_word(unsigned offset, bool wrote)
{
    switch (offset) {
    case SLO_TAG: return wrote ? SLO_NEW : SLO_OLD;
    case SLO_CONTROL: return SLO_OTHER;
    case SLO_LEAD0: case SLO_LEAD1: case SLO_LEAD2: return SLO_LEAD_VALUE;
    default: return SLO_GUARD ^ offset;
    }
}

static void slo_stage(const struct slo_row *row, uint32_t source)
{
    const unsigned branch = accu_slo_rsp_branch - accu_slo_rsp;
    const unsigned pre = accu_slo_rsp_pre - accu_slo_rsp;
    slo_rsp_word(accu_slo_rsp_branch, (*accu_slo_rsp_branch & 0xffff0000u) | (pre - branch - 1 - row->pad));
    slo_rsp_word(accu_slo_rsp_pre, row->observer == SLO_PRE ? *accu_slo_rsp_marker : 0);
    slo_rsp_word(accu_slo_rsp_offer, row->variant == SLO_SP_SHAM ? 0 : *accu_slo_rsp_offer);
    slo_rsp_word(accu_slo_rsp_post, row->observer == SLO_POST ? *accu_slo_rsp_marker : 0);
    slo_rsp_word(accu_slo_rsp_retire, row->observer == SLO_RETIRED ? *accu_slo_rsp_marker : 0);
    *sp_pc = SLO_RSP_ENTRY;
    dmem[0] = source + (row->variant == SLO_DISJOINT ? SLO_CONTROL : SLO_TAG);

    const unsigned local = SLO_LOCAL / 4;
    dmem[local - 1] = SLO_GUARD;
    dmem[local] = dmem[local + 1] = SLO_LOCAL_SEED;
    dmem[local + 2] = SLO_GUARD;
}

/* Identify the word supplied by the CPU store. Its appearance in the SP result
 * tells us whether the buffered write reached memory before the DMA read. */
static void slo_cpu_word(const uint32_t *at, uint32_t word)
{
    uint32_t *const slot = ACCU_SCRATCH_ARRAY(grant_release_code, uint32_t) + (at - accu_slo_cpu);
    *(volatile uint32_t *)UncachedAddr(slot) = word;
    inst_cache_hit_invalidate(slot, sizeof *slot);
}

static bool slo_visit(struct slo_row *row, volatile uint32_t *ram)
{
    const bool marker = row->observer == SLO_PRE || row->observer == SLO_POST || row->observer == SLO_RETIRED;
    const bool lead = row->variant == SLO_FOUR || row->variant == SLO_DISJOINT || row->variant == SLO_SP_SHAM;
    const bool wrote = row->variant != SLO_CPU_SHAM;
    const unsigned words = ACCU_beam_store_trial_BYTES / 4;
    for (unsigned i = 0; i < words; ++i)
        ram[i] = slo_ram_word(i * 4, false);
    sp[4] = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_BROKE | SP_WSTATUS_CLEAR_INTR |
        SP_WSTATUS_CLEAR_SSTEP | SP_WSTATUS_CLEAR_INTR_BREAK | 0x00aaaa00u;
    slo_stage(row, PhysicalAddr(ram));

    for (unsigned i = 0; i < 3; ++i)
        slo_cpu_word(accu_slo_lead + i, lead ? accu_slo_lead[i] : 0);
    slo_cpu_word(accu_slo_tag, wrote ? *accu_slo_tag : 0);
    slo_cpu_word(accu_slo_sync, row->observer == SLO_DRAIN ? *accu_slo_sync : 0);
    slo_cpu_word(accu_slo_read, row->observer == SLO_DRAIN ? *accu_slo_read : 0);
    struct slo_clock *const work = UncachedAddr(ACCU_SCRATCH(dcr_work));
    *work = (struct slo_clock){0};
    dma_barrier();
    if (!slo_idle() || (C0_CAUSE() & SLO_IP2)) {
        row->flags = SLO_BAD_SETUP;
        return false;
    }

    const uintptr_t code = (uintptr_t)ACCU_SCRATCH(grant_release_code);
    typedef void slo_runner(struct slo_clock *, uintptr_t, uint32_t, uintptr_t);
    ((slo_runner *)code)(work, (uintptr_t)ram, row->bank ? SLO_BANK : 0, code);
    const uint32_t start = TICKS_READ();
    while ((sp[6] || !(sp[4] & SP_STATUS_HALTED)) && TICKS_READ() - start < SLO_TIMEOUT) {}
    row->clock = *work;
    row->sp_status = sp[4];
    row->sp_pc = *sp_pc;
    row->sp_mem = sp[0];
    row->sp_dram = sp[1];
    row->sp_len = sp[2];
    row->pending = *mi;
    row->ri_after = *ri;

    const uint32_t payload_offset = row->variant == SLO_DISJOINT ? SLO_CONTROL : SLO_TAG;
    if (sp[5] || sp[6] || (row->sp_status & 15) != 3 ||
        row->sp_pc != slo_rsp_pc(accu_slo_rsp_break) + 4 ||
        (row->variant != SLO_SP_SHAM && (row->sp_mem != SLO_LOCAL + 8 ||
         row->sp_dram != PhysicalAddr(ram) + payload_offset + 8 || row->sp_len != 0xff8)) ||
        (row->pending & (SLO_SP_IRQ | SLO_DP_IRQ)) != (marker ? SLO_SP_IRQ : 0))
        row->flags |= SLO_BAD_SP;
    sp[4] = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_BROKE | SP_WSTATUS_CLEAR_INTR;
    dma_barrier();
    row->ack = *mi;

    if (row->ack & (SLO_SP_IRQ | SLO_DP_IRQ))
        row->flags |= SLO_BAD_SP;
    if (row->flags & SLO_BAD_SP)
        return false;

    const unsigned local = SLO_LOCAL / 4;
    row->guard_below = dmem[local - 1];
    row->tag = dmem[local];
    row->companion = dmem[local + 1];
    row->guard_above = dmem[local + 2];
    row->backing = ram[SLO_TAG / 4];
    for (unsigned i = 0; i < words; ++i)
        row->backing_errors += ram[i] != slo_ram_word(i * 4, wrote);
    if (row->backing_errors || row->clock.ordered_value != (row->observer == SLO_DRAIN ? SLO_OTHER : 0))
        row->flags |= SLO_BAD_RAM;

    const uint32_t companion = row->variant == SLO_SP_SHAM ? SLO_LOCAL_SEED : slo_ram_word(payload_offset + 4, false);
    const bool good_tag = row->tag == (row->variant == SLO_SP_SHAM ? SLO_LOCAL_SEED :
                         slo_ram_word(payload_offset, false)) ||
                         (wrote && payload_offset == SLO_TAG && row->variant != SLO_SP_SHAM && row->tag == SLO_NEW);
    if (!good_tag || row->companion != companion || row->guard_below != SLO_GUARD || row->guard_above != SLO_GUARD)
        row->flags |= SLO_BAD_PAYLOAD;
    const struct slo_clock *const s = &row->clock;
    if (!s->ready || !(s->ri_after & SLO_REFRESH) || (s->ri_before ^ s->ri_after) != SLO_BANK ||
        !!(s->ri_after & SLO_BANK) != row->bank || s->edge.hi - s->edge.lo >= 96 ||
        s->prime - s->edge.hi < SLO_SETTLE || s->prime - s->edge.hi > SLO_SETTLE + 128 ||
        s->prime_value != slo_ram_word(SLO_PRIMER, false) || s->release.hi - s->release.lo >= 64 ||
        s->issue.lo - s->release.hi < SLO_CPU_AGE || s->issue.lo - s->release.hi > SLO_CPU_AGE + 64 ||
        s->issue.hi - s->issue.lo >= 32 || !!(s->cause & SLO_IP2) != marker ||
        (marker && s->interrupt.hi - s->interrupt.lo > SLO_WINDOW))
        row->flags |= SLO_BAD_PHASE;
    return !(row->flags & SLO_BAD_PHASE);
}

static const struct slo_row *slo_arm(const struct slo_packet *p, unsigned per_bank,
                                    unsigned bank, unsigned slot, unsigned variant, unsigned observer)
{
    const unsigned key = (slot * SLO_VARIANTS + variant) * SLO_OBSERVERS + observer;
    return &p->rows[bank ? 2 * per_bank - 1 - key : key];
}

static int32_t slo_separation(const struct slo_clock *after_clock, struct slo_bracket after,
                              const struct slo_clock *before_clock, struct slo_bracket before)
{
    return (int32_t)(after.lo - after_clock->release.hi) -
           (int32_t)(before.hi - before_clock->release.lo);
}

static void slo_score(struct accu_result *result, struct slo_packet *p,
                      const uint8_t *pads, unsigned n, unsigned per_bank)
{
    for (unsigned bank = 0; bank < 2; ++bank)
        for (unsigned i = 0; i < n; ++i) {
            const struct slo_row *const one = slo_arm(p, per_bank, bank, i, SLO_ONE, SLO_PAYLOAD);
            const struct slo_row *const four = slo_arm(p, per_bank, bank, i, SLO_FOUR, SLO_PAYLOAD);
            switch (pads[i]) {
            case SLO_EARLY_PAD:
                if (one->tag != SLO_OLD || four->tag != SLO_OLD)
                    p->flags |= SLO_BAD_ORDER;
                break;
            case SLO_SPLIT_PAD:
                if (one->tag != SLO_NEW || four->tag != SLO_OLD)
                    p->flags |= SLO_BAD_ORDER;
                break;
            case SLO_LATE_PAD:
                if (one->tag != SLO_NEW || four->tag != SLO_NEW)
                    p->flags |= SLO_BAD_ORDER;
                break;
            }
        }

    accu_exact(result, p->flags, 0);
    if (p->flags)
        return;

    for (unsigned bank = 0; bank < 2; ++bank)
        for (unsigned i = 0; i < n; ++i) {
            const struct slo_clock *const four = &slo_arm(p, per_bank, bank, i, SLO_FOUR, SLO_PAYLOAD)->clock;
            const struct slo_clock *const pre = &slo_arm(p, per_bank, bank, i, SLO_FOUR, SLO_PRE)->clock;
            const struct slo_clock *const retired = &slo_arm(p, per_bank, bank, i, SLO_FOUR, SLO_RETIRED)->clock;
            const struct slo_clock *const four_drain = &slo_arm(p, per_bank, bank, i, SLO_FOUR, SLO_DRAIN)->clock;
            switch (pads[i]) {
            case SLO_EARLY_PAD:
                /* BUSY retirement is witnessed before the same visit's tag store. */
                accu_timing_check(result, retired->issue.lo - retired->interrupt.hi, 1, SLO_WINDOW);
                break;
            case SLO_SPLIT_PAD: {
                const struct slo_clock *const one_drain = &slo_arm(p, per_bank, bank, i, SLO_ONE, SLO_DRAIN)->clock;
                const struct slo_clock *const same = &slo_arm(p, per_bank, bank, i, SLO_DISJOINT, SLO_RETIRED)->clock;
                const struct slo_clock *const sham = &slo_arm(p, per_bank, bank, i, SLO_SP_SHAM, SLO_RETIRED)->clock;
                accu_timing_check(result, slo_separation(pre, pre->interrupt, four, four->issue), 1, SLO_WINDOW);
                const int32_t drain_delta = (int32_t)(four_drain->ordered.hi - four_drain->ordered.lo) -
                                            (int32_t)(one_drain->ordered.hi - one_drain->ordered.lo);
                accu_timing_check(result, drain_delta, 1, SLO_WINDOW);
                accu_timing_check(result, slo_separation(retired, retired->interrupt, sham, sham->interrupt),
                                  1, SLO_WINDOW);
                accu_timing_check(result, slo_separation(same, same->interrupt, sham, sham->interrupt),
                                  1, SLO_WINDOW);
                break;
            }
            case SLO_LATE_PAD:
                accu_timing_check(result, slo_separation(pre, pre->interrupt, four_drain, four_drain->ordered),
                                  1, SLO_WINDOW);
                break;
            }
        }
}

static void sp_late_offer(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    if (!accu_probe_claim_rdp_sp_video(result))
        return;
    const uint32_t status = C0_STATUS(), start = TICKS_READ();

    C0_WRITE_STATUS(status & ~1u);
    *mi_mask = 0x5556; /* Unmask only SP. The shared cleanup restores MI_MASK. */
    dma_barrier();
    const bool full = accu_test_argument() != 0;
    const uint8_t *const pads = full ? slots : compact_slots;
    const unsigned n = full ? sizeof slots : sizeof compact_slots;
    const unsigned per_bank = n * SLO_VARIANTS * SLO_OBSERVERS;
    data_cache_hit_writeback_invalidate(ACCU_SCRATCH(probe_packet), sizeof(struct slo_packet));
    struct slo_packet *const p = UncachedAddr(ACCU_SCRATCH(probe_packet));
    memset(p, 0, offsetof(struct slo_packet, rows));
    p->magic = SLO_MAGIC;
    p->version = 2;
    p->stride = sizeof(struct slo_row);
    p->profile = full;
    p->count = 2 * per_bank;
    void *const code = ACCU_SCRATCH(grant_release_code);
    p->cpu = (uintptr_t)code;
    p->issue_pc = p->cpu + 4 * (accu_slo_tag - accu_slo_cpu);
    p->drain_pc = p->cpu + 4 * (accu_slo_sync - accu_slo_cpu);
    p->rsp_pc = SLO_RSP_ENTRY;
    p->offer_pc = slo_rsp_pc(accu_slo_rsp_offer);
    p->pre_pc = slo_rsp_pc(accu_slo_rsp_pre);
    p->post_pc = slo_rsp_pc(accu_slo_rsp_post);
    p->ram = PhysicalAddr(ACCU_SCRATCH(beam_store_trial));
    p->tag = p->ram + SLO_TAG;
    p->other = p->ram + SLO_CONTROL;
    p->local = SLO_LOCAL;

    if (!slo_idle() || !accu_probe_quiet_ntsc_video() || !(*ri & SLO_REFRESH)) {
        p->flags = SLO_BAD_SETUP;
        goto done;
    }
    p->vi_control = vi[0];
    p->vi_h = vi[9];
    p->vi_v = vi[10];
    if (p->vi_control || p->vi_h || p->vi_v != 0x03ff0000) {
        p->flags = SLO_BAD_SETUP;
        goto done;
    }
    accu_install_code(code, accu_slo_cpu, (accu_slo_cpu_end - accu_slo_cpu) * sizeof *accu_slo_cpu);

    for (unsigned i = 0; i < accu_slo_rsp_end - accu_slo_rsp; ++i)
        slo_rsp_word(accu_slo_rsp + i, accu_slo_rsp[i]);
    data_cache_hit_writeback_invalidate(ACCU_SCRATCH(dcr_work), sizeof(struct slo_clock));
    data_cache_hit_writeback_invalidate(ACCU_SCRATCH(beam_store_trial), ACCU_beam_store_trial_BYTES);
    volatile uint32_t *const ram = UncachedAddr(ACCU_SCRATCH(beam_store_trial));

    for (unsigned bank = 0; bank < 2; ++bank) {
        for (unsigned i = 0; i < per_bank; ++i) {
            const unsigned key = bank ? per_bank - 1 - i : i;
            struct slo_row row = {.pad = pads[key / (SLO_VARIANTS * SLO_OBSERVERS)],
                                  .variant = key / SLO_OBSERVERS % SLO_VARIANTS,
                                  .observer = key % SLO_OBSERVERS, .bank = bank};
            const bool usable = slo_visit(&row, ram);
            p->rows[p->complete++] = row;
            p->flags |= row.flags;
            if (!usable)
                goto done;
        }
    }

done:
    p->elapsed = TICKS_READ() - start;
    if (p->complete == p->count && !p->flags)
        slo_score(result, p, pads, n, per_bank);
    else
        accu_exact(result, p->flags, 0);
    C0_WRITE_STATUS(status);
    accu_probe_capture(SLO_ID, p, offsetof(struct slo_packet, rows) + p->complete * sizeof(struct slo_row));
}

static const struct accu_parameter_range slo_ranges[] = {{1, 1, 1, "Full SP offer sweep"}};
static const struct accu_parameters slo_parameters = {.ranges = slo_ranges, .range_count = 1};
const struct accu_test_meta accu_meta_2488 = {.parameters = &slo_parameters};

ACCU_TEST_TABLE(accu_sp_late_offer_tests) = {
    {SLO_ID, "sp.read-versus-buffered-cpu-store (Count)", sp_late_offer,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_2488},
    {0},
};
