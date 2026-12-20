#include "probe_capture.h"
#include "probe_devices.h"

enum {
    TLB_CLOCK_ID = 1710, TLB_CLOCK_ARMS = 8, TLB_CLOCK_VISITS = 4,
    TLB_CLOCK_CODE = 0x801d0000, TLB_CLOCK_FALL = 0x40, TLB_CLOCK_RETURN = 0x80,
    TLB_CLOCK_ASID = 0x35, TLB_CLOCK_LO0 = 0x140, TLB_CLOCK_LO1 = 0x180,
    TLB_CLOCK_RI_BANK = 1 << 16, TLB_CLOCK_RI_ENABLED = 1 << 17,
    TLB_CLOCK_RI_LIMIT = 24000, TLB_CLOCK_AGE = 512,
};

struct tlb_clock_sample {
    uint32_t open, branch, fall, jump, close, index, lo0, lo1, fall_tag;
};

struct tlb_clock_row {
    uint32_t visit, hit, warm, ri_before, ri_after, edge_lo, edge_hi;
    struct tlb_clock_sample sample;
};

struct tlb_clock_packet {
    uint32_t tag, version, ready, complete, code, fall_pc, return_pc, status, h_start, elapsed;
    struct tlb_clock_row rows[TLB_CLOCK_VISITS * TLB_CLOCK_ARMS];
};

_Static_assert(sizeof(struct tlb_clock_sample) == 36 &&
               offsetof(struct tlb_clock_packet, rows) == 40 &&
               sizeof(struct tlb_clock_row) == 64, "TPC1 packet layout");
_Static_assert(TLB_CLOCK_CODE == ACCU_SCRATCH_BASE + ACCU_cache_probe_arena_OFFSET,
               "TPC1 worker placement");

extern const uint32_t tlb_probe_timing_image[], tlb_probe_timing_entry[], tlb_probe_timing_end[];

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

static void probe_timing(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    const uint32_t started = C0_COUNT();
    struct tlb_clock_packet *const p = (void *)ACCU_SCRATCH(probe_packet);
    *p = (struct tlb_clock_packet){.tag = 0x54504331, .version = 2, .code = TLB_CLOCK_CODE,
                                 .fall_pc = TLB_CLOCK_CODE + TLB_CLOCK_FALL,
                                 .return_pc = TLB_CLOCK_CODE + TLB_CLOCK_RETURN};
    accu_probe_capture(TLB_CLOCK_ID, p, sizeof(*p));
    struct semantic_log log;
    semantic_reset(&log, TLB_CLOCK_ID);
    if (!begin(result))
        return;
    accu_probe_save_video();
    accu_on_cleanup(accu_probe_restore_video);
    if (!accu_probe_quiet_ntsc_video()) {
        accu_exact(result, 1, 0);
        return;
    }
    const volatile uint32_t *const vi = (void *)0xa4400000;
    const volatile uint32_t *const ri_refresh = (void *)0xa4700010;
    p->status = vi[0];
    p->h_start = vi[9];
    void *const code = (void *)TLB_CLOCK_CODE;
    accu_install_code(code, tlb_probe_timing_image, 4 * (tlb_probe_timing_end - tlb_probe_timing_image));
    void (*const run)(struct tlb_clock_sample *, unsigned, void *, uint32_t) =
        (void *)(TLB_CLOCK_CODE + 4 * (tlb_probe_timing_entry - tlb_probe_timing_image));
    struct entry probe = {.hi = VA | TLB_CLOCK_ASID, .index = SLOT, .lo0 = TLB_CLOCK_LO0, .lo1 = TLB_CLOCK_LO1};
    write_entry(probe);
    for (unsigned visit = 0; visit < TLB_CLOCK_VISITS; ++visit)
        for (unsigned i = 0; i < TLB_CLOCK_ARMS; ++i) {
            const unsigned arm = visit & 1 ? TLB_CLOCK_ARMS - 1 - i : i;
            const unsigned hit = arm & 1, warm = arm >> 1;
            struct tlb_clock_row *const r = &p->rows[p->complete++];
            r->visit = visit;
            r->hit = hit;
            r->warm = warm;
            probe.hi = VA | (TLB_CLOCK_ASID + !hit);
            regs(probe);
            tlb_clock_align(r, ri_refresh);
            r->ri_before = *ri_refresh;
            const uint32_t deadline = r->edge_lo || r->edge_hi ? r->edge_hi + TLB_CLOCK_AGE : C0_COUNT();
            run(&r->sample, warm, code, deadline);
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

    /* The hot path bounds the CPU scaffold. Score the isolated line fills
       in each pass with the same CP0 and cache preparation of the other line. */
    static const uint8_t full[2][4][2] = {
        {{29, 30}, {29, 30}, {8, 8}, {8, 8}},
        {{58, 59}, {36, 37}, {36, 37}, {15, 15}},
    };
    for (unsigned visit = 0; visit < TLB_CLOCK_VISITS; ++visit) {
        int32_t spans[2][4];
        for (unsigned i = 0; i < TLB_CLOCK_ARMS; ++i) {
            const struct tlb_clock_row *const r = &p->rows[visit * TLB_CLOCK_ARMS + i];
            const struct tlb_clock_sample *const s = &r->sample;
            const int32_t elapsed = (int32_t)(s->close - s->open);
            spans[r->hit][r->warm] = elapsed;
            accu_timing_check(result, (int32_t)(s->branch - s->open), 6, 7);
            accu_timing_check(result, elapsed, full[r->hit][r->warm][0], full[r->hit][r->warm][1]);
        }
        for (unsigned hit = 0; hit < 2; ++hit)
            for (unsigned warm = 0; warm < 2; ++warm) {
                accu_timing_check(result, spans[hit][warm] - spans[hit][warm + 2], 21, 23);
                accu_timing_check(result, spans[hit][2 * warm] - spans[hit][2 * warm + 1],
                                  hit ? 21 : -1, hit ? 23 : 1);
            }
    }
}
