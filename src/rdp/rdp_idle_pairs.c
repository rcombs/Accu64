#include "cpu/count_phase.h"
#include "probe_capture.h"
#include "probe_devices.h"
#include "rdp_clock_epoch.h"
#include "rdp_current_response.h"
#include "rdp_idle_pairs_layout.h"
#include "rdp_vi.h"
#include "rdp_test.h"
#include "rdram_fixtures.h"
#include "scratch_code.h"
#include "test_policy.h"

#include <rdk.h>
#include <string.h>

enum { DRP_ID = 2429, DRP_MAGIC = 0x44525032 }; /* DRP2 */
enum { EMPTY, STATUS_ONLY, CLOCK_ONLY, STATUS_CLOCK, CLOCK_STATUS, STATUS_STATUS, CLOCK_CLOCK, PAIRS };
enum { NO_READ, READ_STATUS, READ_CLOCK };
enum { ADJACENT, SPACED, DEPENDENT, SCHEDULES };
enum {
    PHASES = 6, VISITS = 2, IDLE_CELLS = PAIRS * SCHEDULES,
    ACTIVE_CELLS = STATUS_CLOCK + 1, PER_VISIT = (IDLE_CELLS + ACTIVE_CELLS) * PHASES,
    ROWS = VISITS * PER_VISIT, IDLE_MASK = 0x757,
    IDLE_SETTLE = 4096, IDLE_GCLK_PIPE = 0x28,
    LIST_BYTES = ACCU_dcr_commands_BYTES - 16,
    BAD_SETUP = 1, BAD_PHASE = 2, BAD_TAG = 4, BAD_VALUE = 8, BAD_FINISH = 16,
    TRACE_OFFSET = 0x10000,
};

/* SGI RSP Programmer's Guide, Table 4-4 and $c12: STATUS and the
 * 24-bit CLOCK counter have separate register meanings. The manual
 * leaves the VR4300 MMIO response and the peripheral sample point open. */
static const uint8_t reads[PAIRS][2] = {
    {NO_READ, NO_READ}, {READ_STATUS, NO_READ}, {READ_CLOCK, NO_READ},
    {READ_STATUS, READ_CLOCK}, {READ_CLOCK, READ_STATUS},
    {READ_STATUS, READ_STATUS}, {READ_CLOCK, READ_CLOCK},
};
static const uintptr_t address[] = {0, 0xa410000c, 0xa4100010};

struct drp_sample {
    /* The idle arm uses offer[] for the RI edge bracket. */
    uint32_t stamp[6], offer[2], value[2], used[3], tags_before[DRP_LINES], tags_after[DRP_LINES], end;
};
struct drp_row {
    uint32_t visit, phase, active, pair, schedule, clocks, flags;
    uint32_t before, after, cursor, irq, ack;
    struct drp_sample sample;
};
struct drp_report {
    uint32_t magic, stride, total, complete, flags, code, open, load, close, command, end;
    uint32_t vi_control, vi_h, vi_v, sp_before, sp_after, ri_before, ri_after, elapsed;
    struct drp_row rows[ROWS];
};
struct drp_work {
    struct drp_sample sample;
    uint32_t settle;
};
#define report (*(struct drp_report *)ACCU_SCRATCH(probe_packet))
#define work (*(struct drp_work *)ACCU_SCRATCH(dcr_work))

_Static_assert(DRP_CODE == ACCU_SCRATCH_BASE + ACCU_dcr_code_OFFSET &&
               DRP_CODE_BYTES <= DCR_CODE_BYTES && sizeof work <= ACCU_dcr_work_BYTES &&
               sizeof report <= ACCU_probe_packet_BYTES && LIST_BYTES % 8 == 0,
               "DPC register pair scratch layout");
_Static_assert(sizeof report <= TRACE_OFFSET && TRACE_OFFSET + sizeof report <= ACCU_probe_packet_BYTES,
               "DPC register pair trace control layout");
_Static_assert(offsetof(struct drp_sample, stamp) == DRP_STAMP &&
               offsetof(struct drp_sample, offer) == DRP_OFFER &&
               offsetof(struct drp_sample, value) == DRP_VALUE &&
               offsetof(struct drp_sample, used) == DRP_USED &&
               offsetof(struct drp_sample, tags_before) == DRP_IPRE &&
               offsetof(struct drp_sample, tags_after) == DRP_IPOST &&
               offsetof(struct drp_sample, end) == DRP_END &&
               offsetof(struct drp_work, settle) == DRP_SETTLE &&
               offsetof(struct drp_report, rows) == 76 && sizeof(struct drp_row) == 128,
               "DPC register pair sampler and packet layout");

extern const uint32_t drp_image[], drp_body[], drp_end[];
typedef void (*drp_run)(uintptr_t first, uintptr_t second, struct drp_sample *, unsigned phase);

static volatile uint32_t *const vi = (void *)0xa4400000u;
static volatile const uint32_t *const ai = (void *)0xa4500000u;
static volatile const uint32_t *const ri = (void *)0xa4700010u;
static volatile const uint32_t *const pi = (void *)0xa4600010u;
static volatile const uint32_t *const si = (void *)0xa4800018u;

static bool drp_idle(void)
{
    return (*sp_status & 13u) == 1 && !ai[1] && !(ai[3] & 0xc0000000u) &&
           !((*pi | *si) & 3u) && !(*mi_interrupt & MI_DP) && !(dpc[DPC_STATUS] & IDLE_MASK);
}

static bool drp_wait(uint32_t end, bool irq)
{
    const uint32_t start = TICKS_READ();
    do {
        if (dpc[DPC_CURRENT] == end && !(dpc[DPC_STATUS] & IDLE_MASK) &&
            !!(*mi_interrupt & MI_DP) == irq)
            return true;
    } while (TICKS_READ() - start < TICKS_FROM_MS(10));
    return false;
}

static uint32_t drp_command(unsigned index)
{
    if (index == LIST_BYTES / 4 - 2)
        return 0xe9000000u;
    if (index >= LIST_BYTES / 4)
        return 0x7b8da70fu ^ index;
    return 0;
}

static unsigned drp_grade_row(struct drp_row *r)
{
    const struct drp_sample *const s = &r->sample;
    unsigned flags = 0;
    if (!accu_count_phase_cycles(s->stamp, &r->clocks) ||
        2u * (s->stamp[2] % 3u) + s->stamp[1] - s->stamp[0] - 1u != r->phase)
        flags |= BAD_PHASE;
    const uint32_t bracket = s->offer[1] - s->offer[0];
    const uint32_t age = s->stamp[2] - s->offer[1];

    if (r->active) {
        if (bracket > 64 || age > 96)
            flags |= BAD_PHASE;
    } else if (!s->offer[1] || bracket > 96 || age < IDLE_SETTLE || age > IDLE_SETTLE + 96) {
        flags |= BAD_SETUP;
    }

    for (unsigned i = 0; i < DRP_LINES; ++i) {
        const uint32_t physical = PhysicalAddr(ACCU_SCRATCH(dcr_code) + DRP_OPEN + 32 * i);
        const uint32_t tag = ((physical >> 4) & 0xffffff00u) | 0x80u;
        if ((s->tags_before[i] & 0xffffff80u) != tag || (s->tags_after[i] & 0xffffff80u) != tag)
            flags |= BAD_TAG;
    }
    for (unsigned i = 0; i < 2; ++i) {
        const unsigned reg = reads[r->pair][i];
        const uint32_t value = s->value[i];

        if (s->used[i] != value ||
            (reg == NO_READ && value != (i ? 0x5678u : 0x1234u)) ||
            (reg == READ_CLOCK && (value & 0xff000000u)) ||
            (reg == READ_STATUS && (value & (r->active ? 7u : IDLE_MASK))))
            flags |= BAD_VALUE;
    }
    if (s->used[2] != (r->schedule == DEPENDENT ? s->value[0] : 0))
        flags |= BAD_VALUE;
    return flags;
}

static bool drp_trial(struct drp_row *r)
{
    uint32_t ops[3] = {
        reads[r->pair][0] == NO_READ ? 0 : 0x8c820000u, /* lw v0,0(a0) */
        r->schedule == DEPENDENT ? 0x0040c025u : 0,   /* or t8,v0,zero */
        0,
    };
    if (reads[r->pair][1] != NO_READ)
        ops[r->schedule == ADJACENT ? 1 : 2] = 0x8ca30000u; /* lw v1,0(a1) */
    accu_install_code(ACCU_SCRATCH(dcr_code) + DRP_BODY, ops, sizeof ops);
    work.sample.end = r->active ? report.end : 0;
    work.settle = r->active ? 0 : IDLE_SETTLE;
    r->before = dpc[DPC_STATUS];
    const uint32_t idle_cursor = dpc[DPC_CURRENT];
    /* Count modulo three changes discontinuously at rollover. Begin
       the warm phase gate with room for its prefill and both stamps. */
    while (TICKS_READ() >= UINT32_MAX - 32768u) {}
    if (r->active)
        dpc[DPC_START] = report.command;
    dma_barrier();
    ((drp_run)(uintptr_t)DRP_CODE)(address[reads[r->pair][0]], address[reads[r->pair][1]], &work.sample, r->phase);
    const uint32_t end = r->active ? report.end : idle_cursor;
    const bool done = drp_wait(end, r->active);
    r->after = dpc[DPC_STATUS];
    r->cursor = dpc[DPC_CURRENT];
    r->irq = *mi_interrupt;

    if (r->active)
        *mi_mode = 0x800;
    dma_barrier();
    r->ack = *mi_interrupt;
    r->sample = work.sample;
    r->flags = drp_grade_row(r);
    const unsigned idle_mask = IDLE_MASK | (r->active ? 0 : IDLE_GCLK_PIPE);
    if (!done || ((r->before | r->after) & idle_mask) || (r->ack & MI_DP))
        r->flags |= BAD_FINISH;
    return done;
}

static unsigned drp_residue(const struct drp_row *r, uint32_t origin)
{
    return accu_count_phase_unwrap(r->phase, r->sample.stamp[2], origin) % 3;
}

/* Idle DP removes command processing from the measurement. Use the launch phase
 * to compare the cost of the second register read after different first reads. */
static unsigned drp_phase_anchor(const struct drp_row *rows, uint32_t origin)
{
    /* The Count origin can move relative to the RCP clock. Find the
       28-clock residue from independent single STATUS reads, then use
       that same rotation for the rest of the idle matrix. */
    unsigned peaks[3] = {0};
    for (unsigned i = 0; i < ROWS; ++i) {
        const struct drp_row *const r = &rows[i];
        if (!r->active && r->pair == STATUS_ONLY && r->schedule != DEPENDENT && r->clocks == 28)
            ++peaks[drp_residue(r, origin)];
    }
    unsigned anchor = 0;
    for (unsigned i = 1; i < 3; ++i)
        if (peaks[i] > peaks[anchor])
            anchor = i;
    return anchor;
}

static void drp_score(struct accu_result *result, const struct drp_row *rows)
{
    static const uint8_t single[] = {28, 27, 27};
    static const uint8_t pair[SCHEDULES][3] = {
        {49, 48, 49}, {50, 49, 48}, {50, 49, 49},
    };
    const uint32_t origin = rows[0].sample.stamp[2];
    const unsigned anchor = drp_phase_anchor(rows, origin);
    bool spaced_status_nominal[3] = {false};

    bool dependent_clock_nominal = false;
    for (unsigned i = 0; i < ROWS; ++i) {
        const struct drp_row *const r = &rows[i];
        if (r->active)
            continue;
        const unsigned residue = (drp_residue(r, origin) + 3u - anchor) % 3u;
        if (r->pair == STATUS_STATUS && r->schedule == SPACED && r->clocks == pair[SPACED][residue])
            spaced_status_nominal[residue] = true;
        if (r->pair == CLOCK_CLOCK && r->schedule == DEPENDENT && residue == 2 &&
            r->clocks == pair[DEPENDENT][residue])
            dependent_clock_nominal = true;
    }

    for (unsigned i = 0; i < ROWS; ++i) {
        const struct drp_row *const r = &rows[i];
        if (r->active)
            continue; /* The newly offered list is a separate contention diagnostic. */
        const unsigned residue = (drp_residue(r, origin) + 3u - anchor) % 3u;
        unsigned expected = 6;
        if (r->pair == STATUS_ONLY || r->pair == CLOCK_ONLY)
            expected = single[residue] + (r->schedule == DEPENDENT);
        else if (r->pair >= STATUS_CLOCK)
            expected = pair[r->schedule][residue];
        /* Two cold Default boots of the same ROM reproduce a second
           response three CPU clocks later for the spaced STATUS pair.
           Both endpoints remain exact and a matched nominal visit is
           required, so a uniformly slow pair still fails. */
        const bool spaced_status_late = r->pair == STATUS_STATUS && r->schedule == SPACED &&
            spaced_status_nominal[residue] && r->clocks == expected + 3;
        /* The unchanged ROM also reproduces a 54-clock dependent pair
           with 19 RDP ticks between samples at the 49-clock residue. */
        const uint32_t clock_gap = (r->sample.value[1] - r->sample.value[0]) & 0xffffffu;
        const bool dependent_clock_late = r->pair == CLOCK_CLOCK && r->schedule == DEPENDENT &&
            residue == 2 && dependent_clock_nominal && r->clocks == expected + 5 && clock_gap == 19;
        if (spaced_status_late || dependent_clock_late) {
            const unsigned qualified = expected + (spaced_status_late ? 3 : 5);
            accu_timing_check(result, r->clocks, qualified, qualified);
            continue;
        }
        /* Exact-ROM repeats show an extra one to three CPU clocks
           when a pair starts with CLOCK. The matched first CLOCK
           stamp is unchanged and the second CLOCK can be later. */
        const unsigned slow = r->pair == CLOCK_STATUS || r->pair == CLOCK_CLOCK ? 3 : 0;
        accu_timing_check(result, r->clocks, expected, expected + slow);
    }
}

static void dpc_idle_pairs(struct accu_result *result)
{
    const unsigned argument = accu_test_argument();
    if (argument) {
        accu_dpc_clock_epoch(result, DRP_ID, argument);
        return;
    }
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    if (!drp_idle()) {
        accu_skip(result, 1);
        return;
    }

    if (!accu_probe_claim_rdp_video(result))
        return;

    void *const trace = ACCU_SCRATCH(probe_packet) + TRACE_OFFSET;
    data_cache_hit_writeback_invalidate(trace, sizeof report);
    struct drp_report *const capture = UncachedAddr(trace);
    const uint32_t start = TICKS_READ();
    memset(&report, 0, offsetof(struct drp_report, rows));
    report.magic = DRP_MAGIC;
    report.stride = sizeof(struct drp_row);
    report.total = ROWS;
    report.code = DRP_CODE;
    report.open = DRP_CODE + DRP_OPEN;
    report.load = DRP_CODE + DRP_BODY;
    report.close = DRP_CODE + DRP_CLOSE;
    report.command = PhysicalAddr(ACCU_SCRATCH(dcr_commands));
    report.end = report.command + LIST_BYTES;

    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    if (!accu_probe_quiet_ntsc_video() || !drp_idle()) {
        report.flags = BAD_SETUP;
        goto export;
    }
    report.vi_control = vi[0];
    report.vi_h = vi[9];
    report.vi_v = vi[10];
    report.sp_before = *sp_status;
    report.ri_before = *ri;

    if (report.vi_control || report.vi_h || report.vi_v != 0x03ff0000u) {
        report.flags = BAD_SETUP;
        goto export;
    }

    volatile uint32_t *const commands = UncachedAddr(ACCU_SCRATCH(dcr_commands));
    for (unsigned i = 0; i < ACCU_dcr_commands_BYTES / 4; ++i)
        commands[i] = drp_command(i);
    accu_install_code(ACCU_SCRATCH(dcr_code), drp_image, (drp_end - drp_image) * sizeof *drp_image);
    const uint32_t idle_end = PhysicalAddr(ACCU_SCRATCH(rdp_entry_list)) + 8;
    if (dpc[DPC_END] != idle_end || dpc[DPC_CURRENT] != idle_end ||
        (dpc[DPC_STATUS] & IDLE_GCLK_PIPE)) {
        report.flags = BAD_SETUP;
        goto export;
    }

    for (unsigned visit = 0; visit < VISITS; ++visit) {
        for (unsigned i = 0; i < PER_VISIT; ++i) {
            const unsigned key = visit ? PER_VISIT - 1 - i : i;
            const unsigned cell = key / PHASES;
            const bool active = cell >= IDLE_CELLS;
            struct drp_row row = {.visit = visit, .phase = key % PHASES, .active = active,
                 .pair = active ? cell - IDLE_CELLS : cell / SCHEDULES,
                 .schedule = active ? ADJACENT : cell % SCHEDULES};
            const bool done = drp_trial(&row);
            report.flags |= row.flags;
            /* Cached trace rows can evict dirty data during later preparation.
               Publish completed rows through KSEG1, before the next sampler dwell. */
            capture->rows[report.complete++] = row;
            if (!done)
                goto export;
        }
    }
    for (unsigned i = 0; i < ACCU_dcr_commands_BYTES / 4; ++i)
        if (commands[i] != drp_command(i))
            report.flags |= BAD_VALUE;
    report.sp_after = *sp_status;
    report.ri_after = *ri;

    if (!drp_idle() || vi[0] || vi[9] || vi[10] != report.vi_v)
        report.flags |= BAD_FINISH;

export:
    report.elapsed = TICKS_READ() - start;
    const size_t bytes = offsetof(struct drp_report, rows) + report.complete * sizeof(struct drp_row);
    memcpy(capture, &report, offsetof(struct drp_report, rows));
    dma_barrier();
    accu_probe_capture(DRP_ID, capture, bytes);
    accu_exact(result, report.flags, 0);
    if (!report.flags)
        drp_score(result, capture->rows);
}

#include "rdp_end_ram.inc"
#include "rdp_end_ram_scanout.inc"

static const struct accu_parameter_range dce_ranges[] = {{1, 2, 1, "DMEM clock epoch"}};
static const struct accu_parameters dce_parameters = {.ranges = dce_ranges, .range_count = 1};
const struct accu_test_meta accu_meta_2429 = {.parameters = &dce_parameters};

ACCU_TEST_TABLE(accu_dpc_idle_pairs_tests) = {
    {DRP_ID, "rdp.dpc-idle-read-pairs (CPU clocks)", dpc_idle_pairs,
     .flags = ACCU_TEST_RCP_PHASE_ENTRY | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_2429},
    {ERA_ID, "rdp.end-ram-phase-anchor (CPU clocks)", era_run,
     .flags = ACCU_TEST_RCP_PHASE_ENTRY | ACCU_TEST_QUIET_FIELD_ENTRY | ACCU_TEST_CLEAR_PI,
     .meta = &accu_meta_2482},
    {ERA_SCAN_SHORT_ID, "rdp.end-ram-vi-compare (CPU clocks)", era_scan_default,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI},
    {0},
};
