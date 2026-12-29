#include "probe_capture.h"
#include "sp_waiting_store_turn_layout.h"
#include "test_policy.h"

/* Which CPU store paths can make progress while the RSP repeatedly reads
 * wide rows? Cached clean and dirty allocations use the same target and
 * the same SW. The dirty-plus-posted arm also sends the second word to
 * RDRAM while the same SP transfer runs. */
enum {
    SWT_ID = 2674, SWT_MAGIC = 0x53575431, /* SWT1 */
};
enum {
    SWT_SHAM, SWT_CLEAN, SWT_DIRTY, SWT_POSTED, SWT_PAIR, SWT_MODES,
};
enum {
    SWT_SAME, SWT_OTHER, SWT_DEVICES,
    SWT_ROWS = 64, SWT_AGES = 9, SWT_FIRST_AGE = 4064, SWT_AGE_STEP = 8,
    SWT_REVERSE = 1, SWT_VISITS = 2, SWT_SECOND_BEAM = 320,
    SWT_SHORT_ISSUE = 4120, SWT_LONG_ISSUE = 4072, SWT_PAIR_CONTROL = 4080,
    SWT_LATE_ISSUE_CURSOR = 0x84c0,
    SWT_PARKED = 0, SWT_RUNNING = 1, SWT_STATES = 2,
    SWT_CELLS = SWT_AGES * SWT_DEVICES * SWT_STATES * SWT_MODES,
    SWT_TRIALS = SWT_VISITS * SWT_CELLS,
    SWT_VICTIM = ACCU_EXPANSION_FIXTURE_BASE + 0x840,
    SWT_TARGET = SWT_VICTIM + 0x2000,
    SWT_SECOND = SWT_TARGET + 0x100,
    SWT_LINE_WORDS = 4, SWT_VICTIM_OLD = 0xc0385acb,
    SWT_TARGET_OLD = 0x152cbb49, SWT_SECOND_OLD = 0x63b90a8e, SWT_GUARD = 0x3ebbd563,
    SWT_BAD_SETUP = 1, SWT_BAD_CLOCK = 2, SWT_BAD_ACTIVITY = 4, SWT_BAD_CURSOR = 8,
    SWT_BAD_DATA = 16, SWT_BAD_PAYLOAD = 32, SWT_BAD_TERMINAL = 64,
};
#define SWT_CODE ACCU_SCRATCH(paced_wrap_code)
#define SWT_PACKET (*(struct swt_packet *)ACCU_SCRATCH(probe_packet))
#define SWT_TEXT __attribute__((noipa, section(".text.accu64.after_scopes.final.162.sp_waiting_store")))

struct swt_cut { uint32_t lo, dram, status, hi; };
struct swt_plan {
    uint32_t first, second, ordered, dependent, age, warm, release, dirty;
};
struct swt_window {
    struct swt_plan plan;
    uint32_t beam, release_lo, release_hi;
    struct swt_cut before;
    uint32_t first_lo, first_hi, second_hi, sync_lo, sync_hi;
    uint32_t ordered_hi, ordered_word, dependent_hi, dependent_word;
    struct swt_cut after;
};
struct swt_trial {
    uint32_t order, running, bank, mode, age, bad;
    struct swt_window w;
    int32_t before, after;
    uint32_t start_status, finish_status, finish_pc, finish_dram, finish_len;
    uint32_t dp_current, dp_status, mi, ri_before, ri_after;
    uint32_t first_word, last_word, wrong_words, wrong_cpu;
};
struct swt_packet {
    uint32_t magic, version, scope, trials, expected, stride, failed;
    uint32_t code, release, first, second, vi_control, h_start, v_start, dp_end;
    struct dmem_bw_geometry g;
    struct swt_trial trial[SWT_TRIALS];
};
struct swt_case { unsigned running, bank, mode, age; };

/* Two cuts within each field keep the suite case inside its budget.
 * Both lines are inside the active vertical window with H closed. */
enum {
    SWT_COMPACT_POSTED_IDLE, SWT_COMPACT_DIRTY_IDLE, SWT_COMPACT_DIRTY_SHORT,
    SWT_COMPACT_SHAM, SWT_COMPACT_DIRTY_LONG, SWT_COMPACT_CLEAN,
    SWT_COMPACT_PAIR, SWT_COMPACT_OTHER_DIRTY, SWT_COMPACT_POSTED, SWT_COMPACT_OTHER_PAIR,
};
static const struct swt_case swt_compact[]
    __attribute__((section(".rodata.accu64.after_scopes.final.162.sp_waiting_store"))) = {
    [SWT_COMPACT_POSTED_IDLE] = {SWT_PARKED, SWT_SAME, SWT_POSTED, 4096},
    [SWT_COMPACT_DIRTY_IDLE] = {SWT_PARKED, SWT_SAME, SWT_DIRTY, 4096},
    [SWT_COMPACT_DIRTY_SHORT] = {SWT_RUNNING, SWT_SAME, SWT_DIRTY, SWT_SHORT_ISSUE},
    [SWT_COMPACT_SHAM] = {SWT_RUNNING, SWT_SAME, SWT_SHAM, 4096},
    [SWT_COMPACT_DIRTY_LONG] = {SWT_RUNNING, SWT_SAME, SWT_DIRTY, SWT_LONG_ISSUE},
    [SWT_COMPACT_CLEAN] = {SWT_RUNNING, SWT_SAME, SWT_CLEAN, 4096},
    [SWT_COMPACT_PAIR] = {SWT_RUNNING, SWT_SAME, SWT_PAIR, SWT_LONG_ISSUE},
    [SWT_COMPACT_OTHER_DIRTY] = {SWT_RUNNING, SWT_OTHER, SWT_DIRTY, SWT_PAIR_CONTROL},
    [SWT_COMPACT_POSTED] = {SWT_RUNNING, SWT_SAME, SWT_POSTED, 4096},
    [SWT_COMPACT_OTHER_PAIR] = {SWT_RUNNING, SWT_OTHER, SWT_PAIR, SWT_PAIR_CONTROL},
};

extern const uint32_t accu_swt_image[], accu_swt_end[], accu_swt_release[];
extern const uint32_t accu_swt_first[], accu_swt_second[];
typedef bool swt_runner(struct swt_window *, unsigned beam);

ACCU_SCRATCH_BEFORE(paced_wrap_code, paced_scanout);
ACCU_SCRATCH_BEFORE(paced_commands, probe_packet);
_Static_assert((SWT_TARGET & 0x1fff) == (SWT_VICTIM & 0x1fff) && SWT_SECOND + 20 < BANK_LOW_SP,
               "SWT1 equally indexed target and victim, outside the SP source");
_Static_assert(SWT_VICTIM - 4 >= ACCU_EXPANSION_FIXTURE_BASE &&
                   SWT_VICTIM / BANK_DEVICE_BYTES == BANK_LOW_SP / BANK_DEVICE_BYTES &&
                   SWT_SECOND / BANK_DEVICE_BYTES == BANK_LOW_SP / BANK_DEVICE_BYTES &&
                   SWT_VICTIM + BANK_DEVICE_BYTES > BANK_LOW_SP + 0x7ee08,
               "SWT1 reserved RDRAM on the source or next device");
_Static_assert(offsetof(struct swt_window, plan) == SWT_PLAN &&
                   offsetof(struct swt_window, beam) == SWT_BEAM &&
                   offsetof(struct swt_window, release_lo) == SWT_RELEASE_LO &&
                   offsetof(struct swt_window, before) == SWT_BEFORE &&
                   offsetof(struct swt_window, first_lo) == SWT_FIRST_LO &&
                   offsetof(struct swt_window, ordered_hi) == SWT_ORDERED &&
                   offsetof(struct swt_window, after) == SWT_AFTER &&
                   sizeof(struct swt_window) == SWT_WINDOW_BYTES &&
                   sizeof(struct swt_trial) == 200 &&
                   offsetof(struct swt_packet, trial) == 84 &&
                   sizeof SWT_PACKET <= ACCU_probe_packet_BYTES, "SWT1 sampler and wire layout");

static inline uint32_t swt_cached(unsigned address)
{
    return 0x80000000u | address;
}

static inline uint32_t swt_uncached(unsigned address)
{
    return 0xa0000000u | address;
}

static SWT_TEXT void swt_seed(unsigned address, uint32_t value)
{
    data_cache_hit_writeback_invalidate((void *)(uintptr_t)swt_cached(address - 4), 24);
    volatile uint32_t *const line = (void *)(uintptr_t)swt_uncached(address);
    line[-1] = line[SWT_LINE_WORDS] = SWT_GUARD;
    for (unsigned i = 0; i < SWT_LINE_WORDS; ++i)
        line[i] = value ^ i;
}

static SWT_TEXT unsigned swt_check_line(unsigned address, uint32_t seeded, uint32_t value)
{
    data_cache_hit_writeback_invalidate((void *)(uintptr_t)swt_cached(address), 16);
    dma_barrier();
    const volatile uint32_t *const line = (void *)(uintptr_t)swt_uncached(address);
    unsigned wrong = (line[-1] != SWT_GUARD) + (line[SWT_LINE_WORDS] != SWT_GUARD) + (line[0] != value);
    for (unsigned i = 1; i < SWT_LINE_WORDS; ++i)
        wrong += line[i] != (seeded ^ i);
    return wrong;
}

static SWT_TEXT void swt_check_window(struct swt_trial *t, const struct dmem_bw_geometry *g, unsigned beam)
{
    const struct swt_window *const w = &t->w;
    const uint32_t open = w->first_lo - w->release_lo;
    if ((w->beam & 0x3feu) != beam || open - t->age > 12 ||
            w->release_hi - w->release_lo > 64 ||
            w->before.lo - w->release_lo - (t->age - SWT_BEFORE_LEAD) > 12 ||
            w->first_lo - w->before.hi > SWT_BEFORE_LEAD + 12 ||
            w->sync_lo - w->second_hi - SWT_DRAIN_GAP > 12 ||
            w->after.hi - w->release_lo < w->after.lo - w->release_lo ||
            w->after.lo - w->release_lo < w->dependent_hi - w->release_lo ||
            w->dependent_hi - w->release_lo >= TICKS_FROM_MS(20))
        t->bad |= SWT_BAD_CLOCK;

    if (t->running) {
        t->before = position(g, w->before.dram);
        t->after = position(g, w->after.dram);
        if ((w->before.status & 0xf) != SP_STATUS_DMA_BUSY ||
                (w->after.status & 0xf) != SP_STATUS_DMA_BUSY ||
                t->before < 0 || t->after <= t->before || w->after.dram >= BANK_SPLIT)
            t->bad |= SWT_BAD_CURSOR;
    } else if ((w->before.status & 0xf) != SP_STATUS_HALTED ||
                   (w->after.status & 0xf) != SP_STATUS_HALTED || w->before.dram != w->after.dram) {
        t->bad |= SWT_BAD_CURSOR;
    }

    /* The ordered read observes the dirty victim, posted target, or
       untouched victim. For the cached second store, backing is still
       unmodified during the ordered read. */
    const bool dirty = w->plan.dirty;
    const bool posted = t->mode == SWT_POSTED;
    const bool paired = t->mode == SWT_PAIR;
    const uint32_t ordered = posted ? SWT_STORE_VALUE : dirty ? SWT_DIRTY_VALUE : SWT_VICTIM_OLD;
    if (w->ordered_word != ordered || w->dependent_word != (paired ? SWT_PAIR_VALUE : SWT_SECOND_OLD))
        t->bad |= SWT_BAD_DATA;
}

static SWT_TEXT bool swt_trial(struct swt_trial *t, const struct swt_packet *p,
                               const uint32_t *expected, unsigned beam)
{
    const unsigned victim = SWT_VICTIM + t->bank * BANK_DEVICE_BYTES;
    const unsigned target = SWT_TARGET + t->bank * BANK_DEVICE_BYTES;
    const unsigned second = SWT_SECOND + t->bank * BANK_DEVICE_BYTES;
    const bool posted = t->mode == SWT_POSTED;
    const bool paired = t->mode == SWT_PAIR;
    const bool dirty = t->mode == SWT_DIRTY || paired;
    volatile const uint32_t *const ri = (void *)0xa4700010u;
    const struct dmem_bw_geometry *const g = &p->g;

    accu_dmem_bw_reset();
    swt_seed(victim, SWT_VICTIM_OLD);
    swt_seed(target, SWT_TARGET_OLD);
    swt_seed(second, SWT_SECOND_OLD);
    t->before = t->after = -1;
    t->start_status = *sp_status;
    t->ri_before = *ri;
    t->w.plan = (struct swt_plan){
        .first = posted ? swt_uncached(target) : swt_cached(target),
        .second = paired ? swt_uncached(second) : swt_cached(second),
        .ordered = swt_uncached(posted ? target : victim),
        .dependent = swt_uncached(second),
        .age = t->age,
        .warm = swt_cached(t->mode == SWT_SHAM ? target : victim),
        .release = t->running ? 1 : 2,
        .dirty = dirty,
    };
    if ((t->start_status & 0xf) != SP_STATUS_HALTED || !(t->ri_before & 0x20000) ||
            bw_vi[9] || bw_vi[10] != p->v_start || (dpc[DPC_STATUS] & DPC_BUSY) ||
            dpc[DPC_CURRENT] != p->dp_end || (*mi_interrupt & (1 | MI_DP)) ||
            !((swt_runner *)SWT_CODE)(&t->w, beam)) {
        t->bad |= SWT_BAD_SETUP;
        return false;
    }

    /* No RI reads while SP might still be busy. The cursor and ordered
       timestamps are already captured, so this wait is outside grading. */
    const uint32_t start = TICKS_READ();
    const unsigned status = t->running ? 3 : SP_STATUS_HALTED;
    do {
        t->finish_status = *sp_status;
    } while ((t->finish_status & 0xf) != status && TICKS_READ() - start < TICKS_FROM_MS(20));
    if ((t->finish_status & 0xf) != status) {
        t->bad |= SWT_BAD_TERMINAL;
        return false;
    }

    t->finish_dram = bw_sp[1];
    t->finish_len = bw_sp[2];
    t->finish_pc = *(volatile const uint32_t *)0xa4080000;
    t->dp_status = dpc[DPC_STATUS];
    t->dp_current = dpc[DPC_CURRENT];
    t->mi = *mi_interrupt;
    t->ri_after = *ri;
    if ((t->dp_status & DPC_BUSY) || t->dp_current != p->dp_end || (t->mi & (1 | MI_DP)) ||
            !(t->ri_after & 0x20000) || bw_sp[5] || bw_sp[6] || bw_vi[9] || bw_vi[10] != p->v_start)
        t->bad |= SWT_BAD_ACTIVITY;
    if (t->running) {
        if (t->finish_pc != g->terminal_pc || bw_sp[0] || t->finish_dram != g->source + g->span ||
                t->finish_len != 0xff800ff8u || bw_sp[3] != t->finish_len)
            t->bad |= SWT_BAD_TERMINAL;
        t->wrong_words = accu_dmem_bw_payload(g->rows, expected, &t->first_word, &t->last_word);
        const volatile uint32_t *const tail =
            (const void *)(uintptr_t)swt_uncached(g->source + g->span - g->width);
        for (unsigned i = 0; i < g->width / 4; ++i)
            t->wrong_words += tail[i] != expected[i];
    } else {
        if (t->finish_dram != t->w.before.dram)
            t->bad |= SWT_BAD_TERMINAL;
        t->wrong_words = !accu_dmem_bw_finish(g, false);
    }
    if (t->wrong_words)
        t->bad |= SWT_BAD_PAYLOAD;

    t->wrong_cpu = swt_check_line(victim, SWT_VICTIM_OLD, dirty ? SWT_DIRTY_VALUE : SWT_VICTIM_OLD) +
                  swt_check_line(target, SWT_TARGET_OLD, SWT_STORE_VALUE) +
                  swt_check_line(second, SWT_SECOND_OLD, SWT_PAIR_VALUE);
    if (t->wrong_cpu)
        t->bad |= SWT_BAD_DATA;
    swt_check_window(t, g, beam);
    return true;
}

static inline int32_t swt_total(const struct swt_trial *t)
{
    return t->w.dependent_hi - t->w.first_lo;
}

static inline int32_t swt_drain(const struct swt_trial *t)
{
    return t->w.ordered_hi - t->w.sync_lo;
}

static SWT_TEXT void swt_grade(struct accu_result *result, const struct swt_packet *p)
{
    static const int16_t parked[SWT_MODES][2] = {
        [SWT_SHAM] = {77, 88}, [SWT_CLEAN] = {98, 111}, [SWT_DIRTY] = {95, 109},
        [SWT_POSTED] = {69, 81}, [SWT_PAIR] = {99, 113},
    };
    static const int16_t running[SWT_DEVICES][SWT_MODES][2] = {
        [SWT_SAME] = {
            [SWT_SHAM] = {88, 120}, [SWT_CLEAN] = {123, 158}, [SWT_DIRTY] = {120, 152},
            [SWT_POSTED] = {88, 118}, [SWT_PAIR] = {134, 166},
        },
        [SWT_OTHER] = {
            [SWT_SHAM] = {88, 119}, [SWT_CLEAN] = {120, 151}, [SWT_DIRTY] = {112, 152},
            [SWT_POSTED] = {77, 113}, [SWT_PAIR] = {125, 169},
        },
    };
    for (unsigned i = 0; i < p->trials; ++i) {
        const struct swt_trial *const t = &p->trial[i];
        const uint32_t issue = t->w.first_hi - t->w.first_lo;
        const int16_t *const bounds = t->running ? running[t->bank][t->mode] : parked[t->mode];
        const bool allocation = t->mode != SWT_SHAM && t->mode != SWT_POSTED;
        const bool evicts = t->mode == SWT_DIRTY || t->mode == SWT_PAIR;

        /* The cached miss is visible immediately. A posted word and
           the resident sham both leave the first issue bracket in one
           Count. Use the later dependency to expose waiting service. */
        if (!allocation)
            accu_timing_check(result, issue, 1, 1);
        else if (!t->running)
            accu_timing_check(result, issue, 22, 25);
        /* At 4120 the opening witness can already be one SP packet
           farther into the row. On the source device that cursor uses
           the same long issue band as the dedicated 4072 control. */
        else if (evicts && t->age == SWT_SHORT_ISSUE) {
            const bool late = t->bank == SWT_SAME && t->before == SWT_LATE_ISSUE_CURSOR;
            accu_timing_check(result, issue, late ? 34 : 27, late ? 45 : 35);
        } else if (evicts && t->age == SWT_LONG_ISSUE)
            accu_timing_check(result, issue, 34, 45);
        else
            accu_timing_check(result, issue, 26, 47);
        accu_timing_check(result, swt_total(t), bounds[0], bounds[1]);
        if (t->running && t->mode == SWT_PAIR)
            accu_timing_check(result, swt_drain(t), t->bank == SWT_SAME ? 40 : 34,
                                            t->bank == SWT_SAME ? 54 : 62);

        if (!p->scope || !t->running)
            continue;
        const int step = t->order == SWT_REVERSE ? -1 : 1;
        if (t->mode == SWT_PAIR && (t->age == SWT_PAIR_CONTROL || t->age == SWT_LONG_ISSUE)) {
            const struct swt_trial *const dirty = t - step * (SWT_PAIR - SWT_DIRTY);
            /* At the selected issue windows, compare ordered service
               after allocation. Other openings can move the first
               ordered read across its own grant boundary. */
            accu_timing_check(result, swt_drain(t) - swt_drain(dirty), 5,
                                                           t->bank == SWT_SAME ? 24 : 37);
        }
        if (t->mode == SWT_POSTED) {
            const struct swt_trial *const parked = t - step * SWT_DEVICES * SWT_MODES;
            accu_timing_check(result, swt_total(t) - swt_total(parked), 5, t->bank == SWT_SAME ? 44 : 38);
        }
    }

    if (!p->scope) {
        const struct swt_trial *const t = p->trial;
        accu_timing_check(result, swt_total(&t[SWT_COMPACT_POSTED]) - swt_total(&t[SWT_COMPACT_POSTED_IDLE]), 5, 44);
        accu_timing_check(result, swt_drain(&t[SWT_COMPACT_PAIR]) - swt_drain(&t[SWT_COMPACT_DIRTY_LONG]), 5, 24);
        accu_timing_check(result, swt_drain(&t[SWT_COMPACT_OTHER_PAIR]) - swt_drain(&t[SWT_COMPACT_OTHER_DIRTY]), 5, 37);
    }
}

static SWT_TEXT void sp_waiting_store_turn(struct accu_result *result)
{
    struct swt_packet *const p = &SWT_PACKET;
    const unsigned profile = accu_test_argument();
    const bool scope = profile == 1;
    /* The fixed Count delays assume the NTSC VI line period even with
       H_START closed. The compact controls vary the period alone. */
    const unsigned total = profile == 2 ? REFRESH_NTSC_TOTAL :
                           profile == 3 ? REFRESH_NTSC_PAL_PERIOD_TOTAL : refresh_vi_ntsc_total();
    const unsigned compact = sizeof swt_compact / sizeof *swt_compact;
    const size_t image_bytes = (accu_swt_end - accu_swt_image) * sizeof(*accu_swt_image);
    memset(p, 0, offsetof(struct swt_packet, trial) + (scope ? SWT_TRIALS : compact) * sizeof(*p->trial));
    p->magic = SWT_MAGIC;
    p->version = 1;
    p->scope = scope;
    p->stride = sizeof(*p->trial);
    p->expected = scope ? SWT_TRIALS : compact;
    p->code = (uintptr_t)SWT_CODE;
    p->release = p->code + (accu_swt_release - accu_swt_image) * 4;
    p->first = p->code + (accu_swt_first - accu_swt_image) * 4;
    p->second = p->code + (accu_swt_second - accu_swt_image) * 4;
    if (!max_claim(result))
        return;

    /* The inbound ranges overlap live RAM outside our reserved CPU
       workspace. The shared program reads those rows without modifying
       them. Save the last incoming row for the exact SP payload check. */
    if (!accu_expansion_workspace(SWT_VICTIM - 4, SWT_SECOND - SWT_VICTIM + 24) ||
            !accu_expansion_workspace(SWT_VICTIM - 4 + BANK_DEVICE_BYTES, SWT_SECOND - SWT_VICTIM + 24) ||
            !accu_dmem_bw_match_stage(&p->g, BANK_LOW_SP, SWT_ROWS, true) ||
            !image_bytes || image_bytes > ACCU_paced_wrap_code_BYTES)
        goto setup;
    accu_install_code(SWT_CODE, accu_swt_image, image_bytes);

    struct dmem_bw_video v;
    struct max_trial dp;
    accu_dmem_bw_video(&v, true, true);
    accu_dmem_bw_dp_reset();
    if (!setup_vi_at(&v, false, total) || bw_vi[7] != total || bw_vi[8] != (total << 16 | total) ||
            !wait_line(2) || !wait_line(0) ||
            !max_submit(&dp, &v, TICKS_READ(), false) || !accu_dmem_bw_dp_payload())
        goto setup;
    p->vi_control = bw_vi[0];
    p->h_start = bw_vi[9];
    p->v_start = bw_vi[10];
    p->dp_end = v.end;
    if (p->h_start || p->v_start != 0x002501ff)
        goto setup;

    uint32_t expected[MATCH_ROW_BYTES / 4];
    const volatile uint32_t *const tail =
        (const void *)(uintptr_t)swt_uncached(p->g.source + p->g.span - p->g.width);
    for (unsigned i = 0; i < sizeof expected / sizeof *expected; ++i)
        expected[i] = tail[i];

    for (unsigned i = 0; i < p->expected; ++i) {
        struct swt_trial *const t = &p->trial[p->trials++];
        if (scope) {
            t->order = i / SWT_CELLS;
            const unsigned index = i % SWT_CELLS;
            const unsigned cell = t->order == SWT_REVERSE ? SWT_CELLS - index - 1 : index;
            t->mode = cell % SWT_MODES;
            t->bank = cell / SWT_MODES % SWT_DEVICES;
            t->running = cell / (SWT_MODES * SWT_DEVICES) % SWT_STATES;
            t->age = SWT_FIRST_AGE + cell / (SWT_MODES * SWT_DEVICES * SWT_STATES) * SWT_AGE_STEP;
        } else {
            const struct swt_case *const c = &swt_compact[i];
            t->running = c->running;
            t->bank = c->bank;
            t->mode = c->mode;
            t->age = c->age;
        }
        const unsigned beam = !scope && (i & 1) ? SWT_SECOND_BEAM : PHASE;
        const bool ok = swt_trial(t, p, expected, beam);
        p->failed |= t->bad;
        if (!ok)
            break;
    }
    if (p->trials == p->expected)
        goto finished;
setup:
    p->failed |= SWT_BAD_SETUP;
finished:
    accu_exact(result, p->failed, 0);
    if (!p->failed)
        swt_grade(result, p);
    accu_probe_capture(SWT_ID, p, offsetof(struct swt_packet, trial) + p->trials * sizeof(*p->trial));
}

static const struct accu_parameter_range swt_ranges[] = {
    {1, 1, 1, "Packet-turn sweep, forward and reverse"},
    {2, 2, 1, "Compact original VI cadence"},
    {3, 3, 1, "Compact shorter VI cadence"},
};
static const struct accu_parameters swt_parameters = {
    .ranges = swt_ranges, .range_count = sizeof swt_ranges / sizeof *swt_ranges,
};
const struct accu_test_meta accu_meta_2674 = {.parameters = &swt_parameters};

ACCU_TEST_TABLE(accu_sp_waiting_store_tests) = {
    ACCU_EXPANSION_TEST(SWT_ID, "rsp.store.waiting-packet-turn [Count]", sp_waiting_store_turn,
                        .meta = &accu_meta_2674, .flags = ACCU_TEST_QUIET),
    {0},
};
