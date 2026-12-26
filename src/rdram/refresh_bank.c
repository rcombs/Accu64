#include "test_policy.h"
#include "refresh.h"
#include "memory/memory_map.h"
#include "probe_capture.h"
#include "rdram_fixtures.h"
#include "refresh_hw.h"


enum {
    RI_REFRESH = 0xa4700010u, VI_CONTROL = 0xa4400000u,
    VI_H_TOTAL_ADDR = 0xa440001cu, VI_LEAP = 0xa4400020u,
    ENABLE = 1u << 17, BANK = 1u << 16,
    FAST_TOTAL = 1023, SLOW_TOTAL = 2047,
};

enum {
    BANK_PERIODS = 8, BANK_EDGES = BANK_PERIODS + 1, BANK_SETTINGS = 2, BANK_HOLD = 16384,
    BAD_CLOCK = 1, BAD_ENABLED = 2, BAD_DISABLED = 4, BAD_RESTORED = 8,
};
struct bank_edge { uint32_t lo, hi, ri; };
struct bank_phase {
    unsigned count;
    uint32_t first, last, elapsed;
    struct bank_edge edge[BANK_EDGES];
};
struct bank_run {
    uint32_t total, leap, failed;
    uint32_t off_lo, off_hi, off_first, off_last, off_edges, on_lo, on_hi;
    struct bank_phase phase[2];
};
static struct bank_run bank_runs[BANK_SETTINGS]
    __attribute__((section(".gnu.linkonce.b.accu64_ri_bank_runs")));
static uint32_t bank_saved_total, bank_saved_leap;
static bool bank_paused, bank_claimed;

void accu_refresh_bank_fault(void)
{
    if (bank_paused) {
        const uint32_t ri = refresh_read(RI_REFRESH);
        if (!(ri & ENABLE))
            refresh_write(RI_REFRESH, ri | ENABLE);
        bank_paused = false;
    }
}

static void restore_bank_witness(void)
{
    if (!bank_claimed)
        return;
    accu_refresh_bank_fault();
    bank_claimed = false;
    refresh_write(VI_H_TOTAL_ADDR, bank_saved_total);
    refresh_write(VI_LEAP, bank_saved_leap);
}

static bool collect_bank_edges(struct bank_phase *p, uint32_t epoch, uint32_t timeout)
{
    uint32_t lo = refresh_count() - epoch;
    const uint32_t began = lo;
    uint32_t prior = p->first = refresh_read(RI_REFRESH);
    do {
        const uint32_t before = refresh_count() - epoch;
        const uint32_t word = refresh_read(RI_REFRESH);
        p->elapsed = refresh_count() - epoch;

        if ((word ^ prior) & BANK) {
            p->edge[p->count++] = (struct bank_edge){lo, p->elapsed, word};
            prior = word;
        }
        p->last = word;
        lo = before;
    } while (p->count < BANK_EDGES && p->elapsed - began < timeout);
    p->elapsed -= began;
    return p->count == BANK_EDGES && (p->first & ENABLE) && (p->last & ENABLE);
}

static bool pause_bank_witness(struct bank_run *r, uint32_t epoch)
{
    /* The last observed edge is fresh. Let its refresh complete before
       changing enable, mirroring the guard used for other quiet probes. */
    uint32_t t = refresh_count();
    while (refresh_count() - t < TICKS_FROM_US(2)) {}
    const uint32_t on = refresh_read(RI_REFRESH);
    if (!(on & ENABLE))
        return false;
    bank_paused = true;
    r->off_lo = refresh_count() - epoch;
    refresh_write(RI_REFRESH, on & ~ENABLE);
    r->off_hi = refresh_count() - epoch;
    r->off_first = r->off_last = refresh_read(RI_REFRESH);
    do {
        const uint32_t word = refresh_read(RI_REFRESH);
        r->off_edges += !!((word ^ r->off_last) & BANK);
        r->off_last = word;
        r->on_lo = refresh_count() - epoch;
    } while (r->on_lo - r->off_hi < BANK_HOLD);
    refresh_write(RI_REFRESH, r->off_last | ENABLE);
    r->on_hi = refresh_count() - epoch;
    bank_paused = false;
    return !r->off_edges && !((r->off_first | r->off_last) & ENABLE) &&
           !((r->off_first ^ on) & BANK);
}

static void bank_witness(struct accu_result *r)
{
    memset(bank_runs, 0, sizeof bank_runs);
    const uint32_t profile = accu_test_argument();
    if (profile == RI_BANK_PROGRESS_PROFILE || profile == RI_BANK_OBSERVER_PROFILE) {
        accu_refresh_progress(r, RI_BANK_WITNESS, profile == RI_BANK_OBSERVER_PROFILE);
        return;
    }
    uint32_t sr;
    __asm__ volatile("mfc0 %0,$12" : "=r"(sr));
    __asm__ volatile("mtc0 %0,$12; nop; nop; nop" :: "r"(sr & ~1u) : "memory");

    const uint32_t busy = accu_refresh_devices_busy();
    const uint32_t vi = refresh_read(VI_CONTROL);
    if (vi || busy) {
        accu_skip(r, 1);
        return;
    }
    bank_saved_total = refresh_read(VI_H_TOTAL_ADDR);
    bank_saved_leap = refresh_read(VI_LEAP);
    bank_claimed = true;
    accu_on_cleanup(restore_bank_witness);

    uint32_t failures = 0;
    static const unsigned totals[BANK_SETTINGS] = {FAST_TOTAL, SLOW_TOTAL};
    for (unsigned i = 0; i < BANK_SETTINGS; ++i) {
        struct bank_run *run = &bank_runs[i];
        run->total = totals[i];
        run->leap = (run->total << 16) | run->total;
        refresh_write(VI_H_TOTAL_ADDR, run->total);
        refresh_write(VI_LEAP, run->leap);
        const uint32_t epoch = refresh_count();

        if (refresh_read(VI_H_TOTAL_ADDR) != run->total || refresh_read(VI_LEAP) != run->leap ||
            refresh_read(VI_CONTROL))
            run->failed |= BAD_CLOCK;
        if (!collect_bank_edges(&run->phase[0], epoch, TICKS_FROM_US(700))) {
            run->failed |= BAD_ENABLED;
        } else {
            if (!pause_bank_witness(run, epoch))
                run->failed |= BAD_DISABLED;
            if (!collect_bank_edges(&run->phase[1], epoch, TICKS_FROM_US(700)))
                run->failed |= BAD_RESTORED;
        }
        failures |= run->failed << (8 * i);
    }
    /* Compare the full eight-interval spans. Individual intervals overlap
     * across settings on hardware. The trace keeps every bracket. */
    if (!failures)
        for (unsigned phase = 0; phase < 2; ++phase) {
            const struct bank_edge *fast = bank_runs[0].phase[phase].edge;
            const struct bank_edge *slow = bank_runs[1].phase[phase].edge;
            const uint32_t fast_upper = fast[BANK_PERIODS].hi - fast[0].lo;
            const uint32_t slow_lower = slow[BANK_PERIODS].lo - slow[0].hi;
            if (fast_upper >= slow_lower)
                failures |= 1u << 16;
        }
    restore_bank_witness();

    if (refresh_read(VI_H_TOTAL_ADDR) != bank_saved_total || refresh_read(VI_LEAP) != bank_saved_leap ||
        !(refresh_read(RI_REFRESH) & ENABLE))
        failures |= 1u << 17;
    data_cache_hit_writeback(bank_runs, sizeof bank_runs);
    accu_exact(r, failures, 0);
}

static void row_witness(struct accu_result *);
static void row_emit(struct text_chunk *, void (*emit)(struct text_chunk *, const char *, ...));

static __attribute__((section(".text.accu64.after_timing.refresh_progress_entry")))
void bank_progress(struct accu_result *result)
{
    accu_refresh_progress(result, ACCU_RI_BANK_PROGRESS, false);
}

void accu_refresh_bank_report(unsigned, const struct accu_result *, struct text_chunk *, accu_text_line);

static const struct accu_parameter_range ranges_1230[] = {
    {0x1, 0x1, 1, "Bank progress"},
    {0x4, 0x4, 4, "Scope"},
};

static const struct accu_parameters parameters_1230 = {
    .ranges = ranges_1230,
    .range_count = 2
};

const struct accu_test_service service_1230 = {
    .order = 20, .fault = accu_refresh_bank_fault
};

const struct accu_test_service service_1231 = {
    .order = 21, .fault = accu_refresh_fault, .cleanup = accu_refresh_cleanup
};

const struct accu_test_service service_1232 = {
    .order = 22, .before_park = accu_vi_setup_before_park
};

static const uint32_t cadence_visits[] = {REFRESH_NTSC_TOTAL, REFRESH_PAL_NTSC_PERIOD_TOTAL, REFRESH_PAL_NTSC_PERIOD_TOTAL, REFRESH_NTSC_TOTAL};
const struct accu_trace_action accu_refresh_cadence_action = {
    .name = "cadence", .label = "A/B", .kind = ACCU_TRACE_VISITS,
    .visits = cadence_visits, .visit_count = 4, .select = accu_refresh_cadence_select,
    .emit = accu_refresh_cadence_emit, .result_tag = "CADENCERESULT",
    .buffer = (void *)ACCU_SCRATCH(refresh_cadence_text), .capacity = UINT16_MAX,
};

const struct accu_test_meta accu_meta_1230 = {
    .parameters = &parameters_1230,
    .service = &service_1230
};

const struct accu_test_meta accu_meta_1231 = {
    .service = &service_1231
};

const struct accu_test_meta accu_meta_1232 = {
    .before_park = accu_vi_setup_before_park,
    .service = &service_1232
};

ACCU_TEST_TABLE(accu_refresh_bank_tests) = {
    {RI_BANK_WITNESS, "ri.refresh-bank-period", bank_witness, NULL, .emit = accu_refresh_bank_report, .flags = ACCU_TEST_QUIET, .meta = &accu_meta_1230},
    {RI_ROW_WITNESS, "ri.refresh-bank-ref-row", row_witness, NULL, .emit = accu_refresh_bank_report, .flags = ACCU_TEST_QUIET, .meta = &accu_meta_1231},
    {VI_SETUP_WITNESS, "vi.setup-and-beam", accu_vi_setup_witness, NULL, .emit = accu_refresh_bank_report, .flags = ACCU_TEST_QUIET | ACCU_TEST_PREPARE_VI, .meta = &accu_meta_1232},
    {VI_RESTART_WITNESS, "vi.short-restart", accu_vi_restart_witness, NULL, .emit = accu_refresh_bank_report, .flags = ACCU_TEST_QUIET | ACCU_TEST_SLOW},
    {VI_PUBLICATION_WITNESS, "vi.current-publication", accu_vi_publication_witness, NULL,
     .emit = accu_refresh_bank_report, .flags = ACCU_TEST_QUIET | ACCU_TEST_SLOW, .meta = &accu_meta_vi_publication},
    {VI_ROLLOVER_WITNESS, "vi.rsp-ai-count-rollover", accu_vi_rollover, NULL, .emit = accu_refresh_bank_report, .flags = ACCU_TEST_QUIET | ACCU_TEST_BATCH_TARGETED},
    {ACCU_RI_BANK_PROGRESS, "ri.refresh-bank-progress", bank_progress, .emit = accu_refresh_bank_report, .flags = ACCU_TEST_QUIET},
    {0},
};

void accu_refresh_bank_emit(unsigned id, struct text_chunk *chunk,
                           void (*emit)(struct text_chunk *, const char *, ...))
{
    if (id == VI_SETUP_WITNESS) {
        accu_vi_setup_emit(chunk, emit);
        return;
    }
    if (id == VI_RESTART_WITNESS) {
        accu_vi_restart_emit(chunk, emit);
        return;
    }

    if (id == VI_PUBLICATION_WITNESS) {
        accu_vi_publication_emit(chunk, emit);
        return;
    }
    if (id == RI_ROW_WITNESS) {
        row_emit(chunk, emit);
        return;
    }
    if (id != RI_BANK_WITNESS)
        return;

    for (unsigned i = 0; i < BANK_SETTINGS; ++i) {
        const struct bank_run *r = &bank_runs[i];
        if (!r->total)
            continue;
        emit(chunk, "ACCU64/1 RIBANK %u %u %u %08x %02x %u %u %08x %08x %u %u %u\n",
             id, i, r->total, r->leap, r->failed, r->off_lo, r->off_hi, r->off_first, r->off_last,
             r->off_edges, r->on_lo, r->on_hi);
        for (unsigned j = 0; j < 2; ++j) {
            const struct bank_phase *p = &r->phase[j];
            emit(chunk, "ACCU64/1 RIBANKPHASE %u %u %u %u %u %08x %08x\n",
                 id, i, j, p->count, p->elapsed, p->first, p->last);
            for (unsigned k = 0; k < p->count; ++k) {
                const struct bank_edge *e = &p->edge[k];
                const int32_t lo = k ? (int32_t)e->lo - (int32_t)p->edge[k - 1].hi : 0;
                const int32_t hi = k ? (int32_t)e->hi - (int32_t)p->edge[k - 1].lo : 0;
                emit(chunk, "ACCU64/1 RIBANKEDGE %u %u %u %u %u %u %08x %+d %+d\n",
                     id, i, j, k, e->lo, e->hi, e->ri, lo, hi);
            }
        }
    }
}

unsigned accu_refresh_cadence_total;
static struct {
    uint32_t total, leap;
    struct bank_phase phase;
    bool valid;
} cadence;

void accu_refresh_cadence_select(unsigned total)
{
    accu_refresh_cadence_total = total;
    if (total)
        memset(&cadence, 0, sizeof cadence);
}

void accu_refresh_cadence_witness(void)
{
    const unsigned total = accu_refresh_cadence_total;
    const uint32_t leap = (total << 16) | total;
    cadence.total = refresh_read(VI_H_TOTAL_ADDR);
    cadence.leap = refresh_read(VI_LEAP);
    if ((refresh_read(VI_CONTROL) & 3u) || accu_refresh_devices_busy())
        return;
    /* BANK can toggle between reads. The brackets retain gaps that
     * span several lines as well as the single-line gaps. */
    const bool enabled = collect_bank_edges(&cadence.phase, refresh_count(), TICKS_FROM_MS(3));
    cadence.valid = enabled && cadence.total == total && cadence.leap == leap;
}

void accu_refresh_cadence_emit(unsigned id, unsigned visit, struct text_chunk *chunk,
                               void (*emit)(struct text_chunk *, const char *, ...))
{
    const struct bank_phase *p = &cadence.phase;
    emit(chunk, "ACCU64/1 CADENCE %u %u %u %08x %08x %u %u %08x %08x\n",
         id, visit, accu_refresh_cadence_total, cadence.total, cadence.leap,
         (unsigned)cadence.valid, p->count, p->first, p->last);
    for (unsigned i = 0; i < p->count; ++i) {
        const struct bank_edge *edge = &p->edge[i];
        emit(chunk, "ACCU64/1 CADENCEEDGE %u %u %u %u %u %08x\n",
             id, visit, i, edge->lo, edge->hi, edge->ri);
    }
}

enum {
    ROW_ARMS = 4, ROW_PHASES = 3, ROW_SAMPLES = 28, OPT = 1u << 18,
    RI_ROW = 0xa3f00014u, ROW_VI_CURRENT = 0xa4400010u, ROW_MI_MODE = 0xa4300000u,
    ROW_V_SYNC = 0xa4400018u, ROW_FIELD = 525,
    ROW_H_VIDEO = 0xa4400024u, ROW_V_VIDEO = 0xa4400028u, ROW_HOLD = 22000,
    MI_RDRAM = 0x200, MI_CLR_RDRAM = 0x1000, MI_SET_RDRAM = 0x2000,
};
struct row_sample { uint32_t lo, row_lo, row_hi, hi, ri[2], beam[2], row; };
struct row_arm {
    uint32_t period, opt, before, after, paused, resumed, finished;
    struct row_sample phase[ROW_PHASES][ROW_SAMPLES];
};
/* Preserve the last trace for USB without growing the linked 4 MiB image. */
static struct row_arm *row_runs;
static uint32_t row_saved_mi, row_saved_opt, row_saved_h, row_saved_v, row_saved_v_sync;

static bool row_safe_edge(void)
{
    const uint32_t start = refresh_count();
    const uint32_t initial = refresh_read(RI_REFRESH);
    do {
        if ((refresh_read(RI_REFRESH) ^ initial) & BANK) {
            const uint32_t edge = refresh_count();
            while (refresh_count() - edge < TICKS_FROM_US(2)) {}
            return true;
        }
    } while (refresh_count() - start < TICKS_FROM_US(250));
    return false;
}

static void row_restore(void)
{
    if (!bank_claimed)
        return;
    const uint32_t ri = refresh_read(RI_REFRESH);
    refresh_write(ROW_MI_MODE, (row_saved_mi & 0x7f) |
                           ((row_saved_mi & MI_RDRAM) ? MI_SET_RDRAM : MI_CLR_RDRAM));
    if ((ri & OPT) != row_saved_opt)
        refresh_write(RI_REFRESH, (ri & ~OPT) | row_saved_opt | ENABLE);
    refresh_write(VI_CONTROL, 0);
    refresh_write(ROW_V_SYNC, row_saved_v_sync);
    refresh_write(ROW_H_VIDEO, row_saved_h);
    refresh_write(ROW_V_VIDEO, row_saved_v);
    restore_bank_witness();
}

static void sample_rows(struct row_arm *r, unsigned phase, uint32_t epoch)
{
    const uint32_t mode = row_saved_mi & 0x7f;
    for (unsigned i = 0; i < ROW_SAMPLES; ++i) {
        struct row_sample s;
        s.lo = refresh_count() - epoch;
        s.beam[0] = refresh_read(ROW_VI_CURRENT);
        s.ri[0] = refresh_read(RI_REFRESH);
        refresh_write(ROW_MI_MODE, mode | MI_SET_RDRAM);
        s.row_lo = refresh_count() - epoch;
        s.row = refresh_read(RI_ROW);
        s.row_hi = refresh_count() - epoch;
        refresh_write(ROW_MI_MODE, mode | MI_CLR_RDRAM);
        s.ri[1] = refresh_read(RI_REFRESH);
        s.beam[1] = refresh_read(ROW_VI_CURRENT);
        s.hi = refresh_count() - epoch;
        r->phase[phase][i] = s;

        while (refresh_count() - epoch - s.lo < r->period) {}
    }
}

/* Use the row contents to check what survived the refresh experiment. The bank
 * bit at the end records parity and cannot count intervening transitions. */
static void row_witness(struct accu_result *r)
{
    static __typeof__(*row_runs) layout[ROW_ARMS] ACCU_TRACE_LAYOUT;
    row_runs = accu_trace_work(&layout, sizeof layout);
    memset(row_runs, 0, ROW_ARMS * sizeof *row_runs);
    uint32_t sr;
    __asm__ volatile("mfc0 %0,$12" : "=r"(sr));
    __asm__ volatile("mtc0 %0,$12; nop; nop; nop" :: "r"(sr & ~1u) : "memory");
    const uint32_t ri = refresh_read(RI_REFRESH);

    if (accu_refresh_devices_busy() || refresh_read(VI_CONTROL) || !(ri & ENABLE)) {
        accu_skip(r, 1);
        return;
    }
    row_saved_opt = ri & OPT;
    row_saved_mi = refresh_read(ROW_MI_MODE);
    row_saved_h = refresh_read(ROW_H_VIDEO);
    row_saved_v = refresh_read(ROW_V_VIDEO);
    row_saved_v_sync = refresh_read(ROW_V_SYNC);
    bank_saved_total = refresh_read(VI_H_TOTAL_ADDR);
    bank_saved_leap = refresh_read(VI_LEAP);
    bank_claimed = true;
    accu_on_cleanup(row_restore);
    refresh_write(ROW_V_SYNC, ROW_FIELD);
    refresh_write(VI_H_TOTAL_ADDR, FAST_TOTAL);
    refresh_write(VI_LEAP, (FAST_TOTAL << 16) | FAST_TOTAL);
    /* Advance the beam with empty fetch windows, including after a cold
     * launch that left the vertical period at zero. */
    refresh_write(ROW_H_VIDEO, 0);
    refresh_write(ROW_V_VIDEO, 0);
    refresh_write(VI_CONTROL, 2);

    uint32_t failed = 0;
    const unsigned order[ROW_ARMS] = {0, 3, 1, 2};
    for (unsigned i = 0; i < ROW_ARMS; ++i) {
        const unsigned arm = order[i];
        struct row_arm *const run = &row_runs[arm];
        run->period = arm & 1 ? 769 : 193;
        run->opt = arm & 2 ? OPT : 0;
        run->before = refresh_read(RI_REFRESH);
        if (!row_safe_edge()) {
            failed |= 1u << arm;
            continue;
        }

        uint32_t current = refresh_read(RI_REFRESH);
        if ((current & OPT) != run->opt)
            refresh_write(RI_REFRESH, (current & ~OPT) | run->opt);
        uint32_t epoch = refresh_count();
        sample_rows(run, 0, epoch);
        if (!row_safe_edge()) {
            failed |= 1u << arm;
            continue;
        }
        current = refresh_read(RI_REFRESH);
        bank_paused = true;
        run->paused = refresh_count() - epoch;
        refresh_write(RI_REFRESH, current & ~ENABLE);
        sample_rows(run, 1, epoch);

        while (refresh_count() - epoch - run->paused < ROW_HOLD) {}
        run->resumed = refresh_count() - epoch;
        refresh_write(RI_REFRESH, current);
        bank_paused = false;
        sample_rows(run, 2, epoch);
        run->after = refresh_read(RI_REFRESH);
        run->finished = 1;

        bool beam_moved = false;
        const struct row_sample *const held = &run->phase[1][0];
        for (unsigned phase = 0; phase < ROW_PHASES; ++phase) {
            const uint32_t expected = run->opt | (phase == 1 ? 0 : ENABLE);
            for (unsigned j = 0; j < ROW_SAMPLES; ++j) {
                const struct row_sample *s = &run->phase[phase][j];
                beam_moved |= s->beam[1] != run->phase[0][0].beam[0];
                if (phase == 1 && (s->row != held->row ||
                    ((s->ri[0] ^ held->ri[0]) | (s->ri[1] ^ held->ri[0])) & BANK))
                    failed |= 0x200u << arm;
                if ((s->ri[0] & (OPT | ENABLE)) != expected || (s->ri[1] & (OPT | ENABLE)) != expected)
                    failed |= 0x10u << arm;
            }
        }

        if (!beam_moved)
            failed |= 0x2000u << arm;
    }
    row_safe_edge();
    row_restore();
    if (refresh_read(VI_H_TOTAL_ADDR) != bank_saved_total || refresh_read(VI_LEAP) != bank_saved_leap ||
        refresh_read(ROW_V_SYNC) != row_saved_v_sync ||
        refresh_read(VI_CONTROL) || refresh_read(ROW_H_VIDEO) != row_saved_h ||
        refresh_read(ROW_V_VIDEO) != row_saved_v ||
        (refresh_read(RI_REFRESH) & (OPT | ENABLE)) != (row_saved_opt | ENABLE) ||
        (refresh_read(ROW_MI_MODE) & (MI_RDRAM | 0x7f)) != (row_saved_mi & (MI_RDRAM | 0x7f)))
        failed |= 0x100;

    data_cache_hit_writeback(row_runs, ROW_ARMS * sizeof *row_runs);
    accu_exact(r, failed, 0);
}

static void row_emit(struct text_chunk *chunk, void (*emit)(struct text_chunk *, const char *, ...))
{
    if (!row_runs)
        return;
    for (unsigned arm = 0; arm < ROW_ARMS; ++arm) {
        const struct row_arm *r = &row_runs[arm];
        if (!r->period)
            continue;
        emit(chunk, "ACCU64/1 RIROW %u %u %u %u %08x %08x %u %u %u\n",
             RI_ROW_WITNESS, arm, r->period, !!r->opt, r->before, r->after, r->paused, r->resumed, r->finished);

        for (unsigned phase = 0; phase < ROW_PHASES; ++phase)
            for (unsigned i = 0; i < ROW_SAMPLES; ++i) {
                const struct row_sample *s = &r->phase[phase][i];
                if (s->hi)
                    emit(chunk, "ACCU64/1 RIROWS %u %u %u %u %u %u %u %u %08x %08x %03x %03x %08x\n",
                         RI_ROW_WITNESS, arm, phase, i, s->lo, s->row_lo, s->row_hi, s->hi,
                         s->ri[0], s->ri[1], s->beam[0], s->beam[1], s->row);
            }
    }
}

void accu_refresh_bank_report(unsigned id, const struct accu_result *r, struct text_chunk *chunk, accu_text_line line)
{
    if (r->kind == ACCU_SKIPPED && r->value == ACCU_SKIP_FAST_MODE)
        return;
    accu_refresh_bank_emit(id, chunk, line);
    if (r->kind != ACCU_SKIPPED && r->kind != ACCU_PENDING && id == VI_ROLLOVER_WITNESS)
        accu_vi_rollover_emit(chunk, line);
}
