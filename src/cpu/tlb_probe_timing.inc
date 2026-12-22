#include "probe_capture.h"
#include "probe_devices.h"
#include "rdp/rdp_test.h"

enum {
    TLB_CLOCK_ID = 1710, TLB_CLOCK_ARMS = 8, TLB_CLOCK_PHASES = 6, TLB_CLOCK_VISITS = 2,
    TLB_CLOCK_SWEEP = TLB_CLOCK_ARMS * TLB_CLOCK_PHASES,
    TLB_CLOCK_CODE = 0x801d0000, TLB_CLOCK_FALL = 0x40, TLB_CLOCK_RETURN = 0x80,
    TLB_CLOCK_ASID = 0x35, TLB_CLOCK_LO0 = 0x140, TLB_CLOCK_LO1 = 0x180,
    TLB_CLOCK_RI_BANK = 1 << 16, TLB_CLOCK_RI_ENABLED = 1 << 17,
    TLB_CLOCK_RI_LIMIT = 24000, TLB_CLOCK_AGE = 512,
};

struct tlb_clock_sample {
    uint32_t open, branch, fall, jump, close, index, lo0, lo1, fall_tag;
    uint32_t open_first, open_second, branch_before, close_second, close_third;
};

struct tlb_clock_row {
    uint32_t visit, hit, warm, ri_before, ri_after, edge_lo, edge_hi, phase;
    struct tlb_clock_sample sample;
};

struct tlb_clock_packet {
    uint32_t tag, version, ready, complete, code, fall_pc, return_pc, status, h_start, elapsed;
    uint32_t phase_origin;
    struct tlb_clock_row rows[TLB_CLOCK_VISITS * TLB_CLOCK_SWEEP];
};

_Static_assert(offsetof(struct tlb_clock_sample, open_first) == 36 &&
               offsetof(struct tlb_clock_sample, open_second) == 40 &&
               sizeof(struct tlb_clock_sample) == 56 &&
               offsetof(struct tlb_clock_packet, rows) == 44 &&
               sizeof(struct tlb_clock_row) == 88 &&
               sizeof(struct tlb_clock_packet) <= ACCU_probe_packet_BYTES, "TPC1 packet layout");
_Static_assert(TLB_CLOCK_CODE == ACCU_SCRATCH_BASE + ACCU_cache_probe_arena_OFFSET,
               "TPC1 worker placement");

extern const uint32_t tlb_probe_timing_image[], tlb_probe_timing_entry[], tlb_probe_timing_end[];

static void tlb_clock_cleanup(void)
{
    cleanup();
    accu_probe_restore_video();
}

static unsigned tlb_clock_fill(unsigned phase)
{
    /* The extra fill clock occurs at residue 2 relative to the slow
       idle DPC_STATUS read used as the RCP phase origin. */
    return 43 + (phase % 3 == 2);
}

static void tlb_clock_align(struct tlb_clock_row *row, const volatile uint32_t *ri)
{
    const uint32_t deadline = C0_COUNT() + TLB_CLOCK_RI_LIMIT;
    uint32_t prior = *ri;
    uint32_t after;
    do {
        const uint32_t before = C0_COUNT();
        const uint32_t current = *ri;
        after = C0_COUNT();

        if ((current ^ prior) == TLB_CLOCK_RI_BANK && (current & TLB_CLOCK_RI_BANK)) {
            row->edge_lo = before;
            row->edge_hi = after;
            return;
        }
        prior = current;
    } while ((int32_t)(after - deadline) < 0);
}

/* Check Index for the expected hit or miss independently of timing. The
 * timestamps split the probe, branch and return paths and expose the half-tick
 * phase of Count. */
static void probe_timing(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    const uint32_t started = C0_COUNT();
    struct tlb_clock_packet *const p = (void *)ACCU_SCRATCH(probe_packet);
    memset(p, 0, sizeof(*p));
    p->tag = 0x54504331;
    p->version = 4;
    p->code = TLB_CLOCK_CODE;
    p->fall_pc = TLB_CLOCK_CODE + TLB_CLOCK_FALL;
    p->return_pc = TLB_CLOCK_CODE + TLB_CLOCK_RETURN;

    accu_probe_capture(TLB_CLOCK_ID, p, sizeof(*p));
    struct semantic_log log;
    semantic_reset(&log, TLB_CLOCK_ID);
    if (!begin(result))
        return;
    accu_probe_save_video();
    accu_on_cleanup(tlb_clock_cleanup);
    if (!accu_probe_quiet_ntsc_video()) {
        accu_exact(result, 1, 0);
        return;
    }

    const volatile uint32_t *const vi = (void *)0xa4400000;
    const volatile uint32_t *const ri_refresh = (void *)0xa4700010;
    p->status = vi[0];
    p->h_start = vi[9];
    if (!accu_rdp_entry_phase(&p->phase_origin)) {
        accu_exact(result, 0x52435020, 0);
        return;
    }
    void *const code = (void *)TLB_CLOCK_CODE;
    accu_install_code(code, tlb_probe_timing_image, 4 * (tlb_probe_timing_end - tlb_probe_timing_image));
    void (*const run)(struct tlb_clock_sample *, unsigned, void *, uint32_t) =
        (void *)(TLB_CLOCK_CODE + 4 * (tlb_probe_timing_entry - tlb_probe_timing_image));

    struct entry probe = {.hi = VA | TLB_CLOCK_ASID, .index = SLOT, .lo0 = TLB_CLOCK_LO0, .lo1 = TLB_CLOCK_LO1};
    write_entry(probe);
    for (unsigned visit = 0; visit < TLB_CLOCK_VISITS; ++visit)
        for (unsigned i = 0; i < TLB_CLOCK_SWEEP; ++i) {
            const unsigned cell = visit & 1 ? TLB_CLOCK_SWEEP - 1 - i : i;
            const unsigned arm = cell % TLB_CLOCK_ARMS;
            const unsigned hit = arm & 1, warm = arm >> 1;
            struct tlb_clock_row *const r = &p->rows[p->complete++];
            r->visit = visit;
            r->hit = hit;
            r->warm = warm;
            r->phase = cell / TLB_CLOCK_ARMS;
            probe.hi = VA | (TLB_CLOCK_ASID + !hit);
            regs(probe);
            tlb_clock_align(r, ri_refresh);
            r->ri_before = *ri_refresh;
            r->sample.open_first = r->edge_lo || r->edge_hi ? r->edge_hi + TLB_CLOCK_AGE : C0_COUNT();
            r->sample.open_second = p->phase_origin;
            run(&r->sample, warm, code, r->phase);
            r->ri_after = *ri_refresh;
        }
    cleanup();
    p->ready = 1;
    p->elapsed = C0_COUNT() - started;

    const uint32_t fall_tag = ((TLB_CLOCK_CODE & 0x1ffff000u) >> 4) | 0x80;
    for (unsigned i = 0; i < p->complete; ++i) {
        const struct tlb_clock_row *const r = &p->rows[i];
        const struct tlb_clock_sample *const s = &r->sample;
        const uint32_t age = s->open - r->edge_hi;
        const bool anchored = (r->edge_lo || r->edge_hi) && r->edge_hi - r->edge_lo <= 128 &&
                              age >= TLB_CLOCK_AGE && age <= TLB_CLOCK_AGE + 128 &&
                              (r->ri_before & (TLB_CLOCK_RI_ENABLED | TLB_CLOCK_RI_BANK)) ==
                                  (TLB_CLOCK_RI_ENABLED | TLB_CLOCK_RI_BANK) &&
                              r->ri_before == r->ri_after;
        semantic_check(&log, i, 8, anchored, true);
        semantic_check(&log, i, 0, s->index >> 31, !r->hit);

        if (r->hit) {
            semantic_check(&log, i, 1, s->index & 31, SLOT);
            semantic_check(&log, i, 2, s->lo0, TLB_CLOCK_LO0);
            semantic_check(&log, i, 3, s->lo1, TLB_CLOCK_LO1);
        } else {
            semantic_check(&log, i, 5, s->fall | s->jump | s->lo0 | s->lo1, 0);
        }
        const bool fall_resident = (s->fall_tag & 0xffffffc0u) == fall_tag;
        semantic_check(&log, i, 4, fall_resident, r->hit || (r->warm & 1));
    }
    semantic_check(&log, 0, 6, p->status & 3, 0);
    semantic_check(&log, 0, 7, p->h_start, 0);

    accu_exact(result, log.failures, 0);
    if (log.failures)
        return;

    for (unsigned i = 0; i < p->complete; ++i) {
        const struct tlb_clock_row *const r = &p->rows[i];
        const struct tlb_clock_sample *const s = &r->sample;
        const uint32_t opening = s->open_second - s->open_first;
        const uint32_t branch_gap = s->branch - s->branch_before;
        const uint32_t closing = s->close_second - s->close;
        if (opening < 1 || opening > 2 || s->open - s->open_first != 4 ||
            branch_gap < 1 || branch_gap > 2 || closing > 1 || s->close_third - s->close != 1 ||
            2 * ((s->open - p->phase_origin) % 3) + opening - 1 != r->phase) {
            accu_exact(result, 0x50484153, 0);
            return;
        }
        /* The earlier branch stamp uses a backward three-clock step.
           The first step of the closing triplet takes one clock. */
        const int32_t probe = 2 * (s->branch - s->open) + 3 - branch_gap - opening;
        const int32_t elapsed = 2 * (s->close - s->open) + 1 + closing - opening;
        unsigned expected = r->hit ? 30 : 16;
        /* The fall-through follows the probe branch and its delay slot. */
        if (r->hit && !(r->warm & 1))
            expected += tlb_clock_fill(r->phase + 16);
        /* On a hit the first fill shifts the issue phase of the return. */
        if (!(r->warm & 2))
            expected += tlb_clock_fill(r->phase + expected);
        accu_timing_check(result, probe, 13, 13);
        accu_timing_check(result, elapsed, expected, expected);
    }
}
