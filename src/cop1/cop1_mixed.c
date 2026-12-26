#include "cop1_pack.h"
#include "memory/memory_map.h"
#include "probe_capture.h"
#include "probe_devices.h"
#include "rdp/rdp_vi.h"
#include "refresh.h"
#include "scratch_code.h"
#include "cpu/count_phase.h"

#include <rdk.h>
#include <string.h>

#define MIX_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.33.cop1_mixed")))

enum {
    MIX_HOT = 1, MIX_CLEAN, MIX_DIRTY,
    MIX_INTEGER = 0, MIX_DIRECT, MIX_BRIDGE,
    MIX_VISITS = 8,
    MIX_ARMS = 3 * 3 * 2 * 2,
    MIX_ITERATIONS = COP1_WINDOW_LINES / 2,
    MIX_WORDS = COP1_WINDOW_LINES * COP1_WINDOW_LINE / sizeof(uint32_t),
    MIX_BYTES = MIX_WORDS * sizeof(uint32_t),
    MIX_INPUT = 0x3fc00000,
    MIX_OUTPUT = 0x40300000,
    MIX_UNUSED = 0xdead0000,
    MIX_MAGIC = 0x434d5831, /* CMX1 */
    MIX_SCAN_BYTES = 320 * 240 * 2,
};
enum { BAD_SETUP = 1, BAD_RESULT = 2, BAD_DONOR = 4, BAD_TARGET = 8, BAD_CLOCK = 16 };

struct mix_times {
    uint32_t beam_open, beam_close, beam, open, issue, ordered;
    uint32_t loaded_integer, loaded_cop1, sum, product, fcsr;
};
struct mix_state {
    uint32_t status, cause, mi, mi_mask, busy, ai_status, vi_control, vi_current, ri;
};
struct mix_row {
    uint32_t visit, state, path, dependent, gap, bad;
    struct mix_times time;
    uint32_t first_output, last_output, donor_first, donor_last;
    uint32_t guard_before, guard_after;
};
struct mix_report {
    uint32_t magic, mode, visits, arms, iterations, rows, bad;
    uint32_t code, code_bytes, count_pc, load_pc, store_pc, demand, output, donor, scanout;
    uint32_t vi_origin, vi_width, vi_h_start, vi_v_start, vi_x_scale, vi_y_scale;
    struct mix_state before, after;
    struct mix_row row[MIX_VISITS * MIX_ARMS];
};

_Static_assert(sizeof(struct mix_times) == 44 && offsetof(struct mix_times, fcsr) == 40,
               "mixed COP1 assembly result layout");
_Static_assert(sizeof(struct mix_report) <= ACCU_probe_packet_BYTES, "mixed COP1 packet");
_Static_assert(COP1_WINDOW_INDEX + COP1_WINDOW_ALIAS + MIX_BYTES <= ACCU_cop1_cache_window_BYTES &&
               COP1_WINDOW_INDEX >= sizeof(uint32_t) && COP1_WINDOW_INDEX % COP1_WINDOW_LINE == 0,
               "mixed COP1 data, victim, and guard placement");
ACCU_SCRATCH_CHECK(timed_scanout, MIX_SCAN_BYTES, 64);
ACCU_SCRATCH_BEFORE(fill_end_code, cop1_cache_window);
ACCU_SCRATCH_BEFORE(cop1_cache_window, timed_scanout);
ACCU_SCRATCH_BEFORE(timed_scanout, probe_packet);

static volatile uint32_t *const mi = (void *)0xa4300000u;
static volatile uint32_t *const vi = (void *)0xa4400000u;
static volatile uint32_t *const ai_status = (void *)0xa450000cu;
static volatile uint32_t *const ri_refresh = (void *)0xa4700010u;
static uint32_t saved_mask __attribute__((section(".gnu.linkonce.b.accu64_cop1_mixed")));
extern const uint32_t accu_mix_image[], accu_mix_end[], accu_mix_count[];
extern const uint32_t accu_mix_load[], accu_mix_slots[], accu_mix_mul[], accu_mix_store[];
typedef unsigned (*mix_worker)(uint32_t *, unsigned, struct mix_times *, void *);

static MIX_CODE void restore(void)
{
    accu_cop1_restore_timing();
    accu_probe_restore_video();
    uint32_t command = 0;
    for (unsigned i = 0; i < 6; ++i)
        command |= (saved_mask & (1u << i) ? 2u : 1u) << (2 * i);
    mi[3] = command;
}

static MIX_CODE bool snapshot(struct mix_state *state, bool visible)
{
    __asm__ volatile("mfc0 %0,$12; mfc0 %1,$13" : "=r"(state->status), "=r"(state->cause));
    state->mi = mi[2];
    state->mi_mask = mi[3];
    state->busy = accu_refresh_devices_busy();
    state->ai_status = *ai_status;
    state->vi_control = vi[0];
    state->vi_current = vi[4];
    state->ri = *ri_refresh;
    /* A disabled zero-byte AI descriptor need not generate bus traffic. */
    return !(state->status & 7u) && !state->mi_mask && !(state->cause & 0x400u) &&
           !(state->busy & ~8u) && !(state->ai_status & 0x80000000u) &&
           state->vi_control == (visible ? 0x13016u : 0);
}

static MIX_CODE bool prepare_video(bool visible)
{
    if (!accu_probe_quiet_ntsc_video())
        return false;
    if (!visible)
        return true;

    uint16_t *const pixels = ACCU_SCRATCH_ARRAY(timed_scanout, uint16_t);
    for (unsigned i = 0; i < MIX_SCAN_BYTES / sizeof *pixels; ++i)
        pixels[i] = 1;
    data_cache_hit_writeback_invalidate(pixels, MIX_SCAN_BYTES);
    vi[1] = PhysicalAddr(pixels);
    vi[2] = 320;
    vi[3] = 1023;
    vi[9] = 0;
    vi[11] = 0x000e0204;
    vi[12] = 0x200;
    vi[13] = 0x400;
    return accu_vi_start_scanout(0x13016, 0x006c02ec, 0x002501ff);
}

static MIX_CODE void install(uint32_t *code, size_t bytes, unsigned path, bool dependent, bool gap)
{
    enum {
        LW = 0x8c880000, LWC1 = 0xc4800000, SW = 0xace90000, SWC1 = 0xe4ee0000,
        MTC1_T0_F2 = 0x44881000, MTC1_T3_F2 = 0x448b1000, ADVANCE = 0x24840010,
        ADD = 0x46080100, MUL = 0x460a0182,
    };
    uint32_t image[ACCU_fill_end_code_BYTES / 4];
    memcpy(image, accu_mix_image, bytes);

    const unsigned fs = dependent ? (path == MIX_INTEGER ? 2 : 0) : 12;
    const uint32_t bridge = path == MIX_INTEGER && dependent ? MTC1_T0_F2 : MTC1_T3_F2;
    const uint32_t add = ADD | (fs << 11);
    uint32_t *const slots = image + (accu_mix_slots - accu_mix_image);
    slots[0] = path == MIX_DIRECT ? (gap ? ADVANCE : add) : bridge;
    slots[1] = path == MIX_DIRECT ? (gap ? add : ADVANCE) : (gap ? ADVANCE : add);
    slots[2] = path == MIX_DIRECT ? bridge : (gap ? add : ADVANCE);
    image[accu_mix_load - accu_mix_image] = path == MIX_INTEGER ? LW : LWC1;
    image[accu_mix_mul - accu_mix_image] = MUL | (fs << 11);
    image[accu_mix_store - accu_mix_image] = path == MIX_INTEGER ? SW : SWC1;
    accu_install_code(code, image, bytes);
}

static inline uint32_t target_word(unsigned i)
{
    return i < MIX_WORDS / 2 && !(i & 3) ? MIX_INPUT : (0x53a94b00u ^ i);
}

static inline uint32_t donor_word(unsigned i)
{
    return 0x81e3d624u ^ (i * 0x010203u);
}

static MIX_CODE void visit(struct mix_row *row, uint32_t *target, uint32_t *code,
                           size_t bytes, bool visible)
{
    uint32_t *const alias = target + COP1_WINDOW_ALIAS / sizeof *target;
    volatile uint32_t *const ram = UncachedAddr(target);
    volatile uint32_t *const donor = UncachedAddr(alias);
    const uint32_t before = 0x17c2834b, after = 0xb7294d6e;
    install(code, bytes, row->path, row->dependent, row->gap);
    data_cache_hit_writeback_invalidate(target, MIX_BYTES);

    data_cache_hit_writeback_invalidate(alias, MIX_BYTES);
    ram[-1] = before;
    ram[MIX_WORDS] = after;
    for (unsigned i = 0; i < MIX_WORDS; ++i) {
        ram[i] = target_word(i);
        donor[i] = donor_word(i);
    }

    mix_worker worker = (mix_worker)(uintptr_t)code;
    if (worker(target, row->state | (visible ? 0x100 : 0), &row->time, code)) {
        row->bad |= BAD_CLOCK;
        return;
    }
    const bool integer = row->path == MIX_INTEGER;
    if (row->time.loaded_integer != (integer ? MIX_INPUT : MIX_UNUSED) ||
        row->time.loaded_cop1 != (integer ? MIX_UNUSED : MIX_INPUT) ||
        row->time.sum != 0x40100000u || row->time.product != 0xc0400000u || row->time.fcsr)
        row->bad |= BAD_RESULT;

    row->donor_first = donor[0];
    row->donor_last = donor[MIX_WORDS - 4];
    for (unsigned i = 0; i < MIX_WORDS; ++i) {
        const uint32_t changed = row->state == MIX_DIRTY && !(i & 3) ? 0xffffu : 0;
        if (donor[i] != (donor_word(i) ^ changed))
            row->bad |= BAD_DONOR;
    }
    data_cache_hit_writeback_invalidate(target, MIX_BYTES);
    for (unsigned i = 0; i < MIX_WORDS; ++i) {
        const uint32_t expected = i >= MIX_WORDS / 2 && !(i & 3) ? MIX_OUTPUT : target_word(i);

        if (ram[i] != expected)
            row->bad |= BAD_TARGET;
    }
    row->first_output = ram[MIX_WORDS / 2];
    row->last_output = ram[MIX_WORDS - 4];
    row->guard_before = ram[-1];
    row->guard_after = ram[MIX_WORDS];
    if (row->guard_before != before || row->guard_after != after)
        row->bad |= BAD_TARGET;

    if (row->time.issue == row->time.open ||
        (visible && (row->time.beam != 192 ||
                     row->time.open - row->time.beam_open > 1024)))
        row->bad |= BAD_CLOCK;
}

/* Independent hot schedules and the connected hot schedules have stable
 * issue differentials in the stopped-scanout captures. */
static MIX_CODE void score_hot(struct accu_result *result, const struct mix_report *report)
{
    for (unsigned repeat = 0; repeat < MIX_VISITS; ++repeat) {
        const struct mix_row *const first = &report->row[repeat * MIX_ARMS];
        uint32_t elapsed[3][2][2];
        for (unsigned arm = 0; arm < 12; ++arm) {
            const struct mix_row *const row = first + ((repeat & 1) ? MIX_ARMS - 1 - arm : arm);
            elapsed[row->path][row->dependent][row->gap] = row->time.issue - row->time.open;
        }

        for (unsigned path = 0; path < 3; ++path) {
            for (unsigned gap = 0; gap < 2; ++gap) {
                const int32_t observed = (int32_t)elapsed[path][1][gap] - (int32_t)elapsed[path][0][gap];
                const int32_t expected = (path == MIX_INTEGER || (path == MIX_DIRECT && !gap)) ? 32 : 0;
                accu_timing_check(result, observed, expected, expected);
            }
            const int32_t gap_cost = (int32_t)elapsed[path][0][1] - (int32_t)elapsed[path][0][0];
            accu_timing_check(result, gap_cost, 0, 0);
        }
    }
}

static MIX_CODE void mixed(struct accu_result *result)
{
    const bool visible = accu_test_argument() == COP1_MIX_VISIBLE;
    struct mix_report *const report = (void *)ACCU_SCRATCH(probe_packet);
    uint32_t *const code = ACCU_SCRATCH_ARRAY(fill_end_code, uint32_t);
    uint32_t *const target = accu_cop1_cache_window + COP1_WINDOW_INDEX / sizeof *target;
    const size_t bytes = sizeof(uint32_t) * (accu_mix_end - accu_mix_image);

    if (get_tv_type() != TV_NTSC && visible) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    /* The geometry is NTSC even with scanout stopped. */
    memset(report, 0, sizeof *report);
    report->magic = MIX_MAGIC;
    report->mode = visible;
    report->visits = MIX_VISITS;
    report->arms = MIX_ARMS;
    report->iterations = MIX_ITERATIONS;
    report->code = (uintptr_t)code;
    report->code_bytes = bytes;
    report->count_pc = (uintptr_t)(code + (accu_mix_count - accu_mix_image));
    report->load_pc = (uintptr_t)(code + (accu_mix_load - accu_mix_image));
    report->store_pc = (uintptr_t)(code + (accu_mix_store - accu_mix_image));
    report->demand = PhysicalAddr(target);
    report->output = report->demand + MIX_BYTES / 2;
    report->donor = report->demand + COP1_WINDOW_ALIAS;
    report->scanout = visible ? PhysicalAddr(ACCU_SCRATCH(timed_scanout)) : 0;

    saved_mask = mi[3];
    accu_probe_save_video();
    accu_cop1_begin_timing();
    accu_on_cleanup(restore);
    mi[3] = 0x555;
    if (!bytes || bytes > ACCU_fill_end_code_BYTES || !prepare_video(visible) ||
        !snapshot(&report->before, visible)) {
        report->bad |= BAD_SETUP;
    } else {
        report->vi_origin = vi[1];
        report->vi_width = vi[2];
        report->vi_h_start = vi[9];
        report->vi_v_start = vi[10];
        report->vi_x_scale = vi[12];
        report->vi_y_scale = vi[13];

        for (unsigned repeat = 0; repeat < MIX_VISITS; ++repeat) {
            for (unsigned i = 0; i < MIX_ARMS; ++i) {
                unsigned arm = (repeat & 1) ? MIX_ARMS - 1 - i : i;
                struct mix_row *const row = &report->row[report->rows++];
                row->visit = repeat;
                row->state = MIX_HOT + arm / 12;
                row->path = arm / 4 % 3;
                row->dependent = arm / 2 % 2;
                row->gap = arm % 2;
                visit(row, target, code, bytes, visible);
                report->bad |= row->bad;
            }
        }

        if (!snapshot(&report->after, visible))
            report->bad |= BAD_SETUP;
    }
    const size_t raw_bytes = offsetof(struct mix_report, row) + report->rows * sizeof *report->row;
    data_cache_hit_writeback(report, raw_bytes);
    accu_probe_capture(COP1_EDGE_ID, report, raw_bytes);
    if (report->bad) {
        accu_exact(result, report->bad, 0);
        return;
    }

    accu_exact(result, report->rows, MIX_VISITS * MIX_ARMS);
    if (!visible && report->rows == MIX_VISITS * MIX_ARMS)
        score_hot(result, report);
}

#include "cop1_cache_triples.inc"
#include "cop1_load_spacing.inc"
#include "cop1_triple_issue.inc"
#include "cop1_load_arithmetic.inc"
#include "cop1_refill_overlap.inc"
#include "cop1_refill_prefix.inc"
#include "cop1_grouped_interlocks.inc"
#include "cop1_refill_recurrence.inc"
#include "cop1_integer_backedge.inc"
#include "cop1_cross_bank.inc"
#include "cop1_triple_replacement.inc"

MIX_CODE void accu_cop1_edge_select(struct accu_result *result)
{
    if (!accu_test_argument()) {
        accu_cop1_edges(result);
        return;
    }
    accu_cop1_edges_discard();
    if (accu_test_argument() == COP1_CACHE_TRIPLES)
        descending_triples(result);
    else if (accu_test_argument() == COP1_LOAD_SPACING)
        cached_load_spacing(result);
    else if (accu_test_argument() == COP1_TRIPLE_ISSUE)
        triple_issue_writeback(result);
    else if (accu_test_argument() == COP1_LOAD_ARITHMETIC)
        cached_load_arithmetic(result);
    else if (accu_test_argument() == COP1_REFILL_OVERLAP)
        refill_spacing_overlap(result);
    else if (accu_test_argument() == COP1_GROUPED_INTERLOCKS ||
             accu_test_argument() == COP1_CONVERSION_THROUGHPUT ||
             accu_test_argument() == COP1_CONVERSION_BOUNDARY ||
             accu_test_argument() == COP1_CONVERSION_OPERANDS)
        grouped_conversion_interlocks(result, accu_test_argument());
    else if (accu_test_argument() == COP1_REFILL_RECURRENCE ||
             accu_test_argument() == COP1_INTEGER_RECURRENCE ||
             accu_test_argument() == COP1_INTEGER_PAIR_PHASE)
        refill_recurrence_phase(result, accu_test_argument());
    else if (accu_test_argument() == COP1_INTEGER_BACKEDGE)
        integer_refill_backedge(result);
    else if (accu_test_argument() == COP1_TRIPLE_REPLACEMENT)
        triple_replacement(result);
    else if (accu_test_argument() >= COP1_REFILL_PREFIX && accu_test_argument() <= COP1_REFILL_H_FIRST_LAUNCH_REVERSE)
        refill_visible_prefix(result, accu_test_argument());
    else
        mixed(result);
}
