#include "accu64.h"
#include "fault.h"
#include "probe_capture.h"
#include "probe_devices.h"
#include "rdram_fixtures.h"
#include "refresh.h"
#include "report.h"
#include "scratch_code.h"
#include "sp_return_stream_cross_trace.h"
#include "test_policy.h"

#include <rdk.h>
#include <stddef.h>
#include <string.h>

enum { IMEM, DMEM, BANKS };
enum { SB, SH, SW, SD, WIDTHS };
enum { REGISTERS, LATE_USE, NOW_USE, MODES };
enum {
    STORE_ID = 4162, LOAD_ID = 4163, USE_ID = 4164,
    MAGIC = 0x53575431, /* SWT1 */
    PHASES = 6, GAPS_PER_SCOPE = 2, GAPS = 6, ROUTES = GAPS_PER_SCOPE * WIDTHS * BANKS,
    CELLS = 2 * MODES * PHASES, CODE_WORDS = SWT_BODY_BYTES / 4,
    DEPART = 6, STORE_SLOT = DEPART + 1, TARGET = SRC_TARGET / 4,
    GUARD = 0xaac3ec9d, FIRST = 0xcbf0692a, SECOND = 0x596babde,
    HIGH = 0x6d96a13c, OTHER_SOURCE = 0x25ab6093,
    BAD_SETUP = 1, BAD_PHASE = 2, BAD_DATA = 4, BAD_TIMING = 8,
};

struct swt_row {
    uint32_t gap, width, bank, store, mode, phase, clocks, flags, sp;
    uint32_t words[BANKS][6], code_ok;
    uint64_t operand;
    uint32_t sink, source;
    struct src_trace trace;
    uint32_t reserved;
};
struct swt_packet {
    uint32_t magic, version, id, profile, expected, count, stride, flags, origin;
    uint32_t pc[2], initial_sp, restored, first_gap;
    struct swt_row rows[ROUTES * CELLS];
};

static volatile uint32_t *const sp_code = (void *)0xa4001100;
static volatile uint32_t *const sp_words[BANKS] = {(void *)(SRC_SOURCE - 4), (void *)(SRC_SOURCE - 0x1004)};
static uint32_t saved_code[CODE_WORDS], saved_words[BANKS][6];
extern const uint32_t swt_runner[], swt_runner_end[], swt_stores[];
extern const uint32_t src_body[], src_body_end[], src_store_sham[], src_load_sham[], src_gap_slot[];
#define REPORT (*(struct swt_packet *)ACCU_SCRATCH(probe_packet))

_Static_assert(SRC_RUN_BYTES + SWT_BODY_BYTES <= ACCU_dcr_code_BYTES && TARGET + GAPS + 4 <= CODE_WORDS &&
               sizeof(struct swt_row) == 176 && offsetof(struct swt_packet, rows) == 56 &&
               sizeof REPORT <= ACCU_probe_packet_BYTES && offsetof(struct src_trace, done) == SRC_DONE &&
               offsetof(struct swt_row, operand) + 16 == offsetof(struct swt_row, trace) &&
               offsetof(struct swt_row, sink) + 8 == offsetof(struct swt_row, trace) &&
               offsetof(struct swt_row, source) + 4 == offsetof(struct swt_row, trace),
               "SWT1 sampler and packet layout");

static void prepare_body(uint32_t body[CODE_WORDS], const struct swt_row *r)
{
    memset(body, 0, SWT_BODY_BYTES);
    memcpy(body, src_body, SRC_BODY_BYTES);
    body[STORE_SLOT] = r->store ? swt_stores[r->width] : *src_store_sham;
    const unsigned load = TARGET + r->gap;
    memmove(body + load, body + TARGET, 5 * sizeof *body);
    for (unsigned i = TARGET; i < load; ++i)
        body[i] = *src_gap_slot;
    if (r->mode == REGISTERS)
        body[load] = *src_load_sham;
    if (r->mode != NOW_USE) {
        const uint32_t xor = body[load + 1];
        body[load + 1] = body[load + 2];
        body[load + 2] = xor;
    }
}

static unsigned check_row(const struct swt_packet *p, struct swt_row *r)
{
    const struct src_trace *const t = &r->trace;
    unsigned error = 0;
    if (t->origin != p->origin || !src_phase_valid(t, r->phase, &r->clocks))
        error |= BAD_PHASE;
    if (r->sp != p->initial_sp || !r->code_ok || t->loaded != SRC_WORD ||
        t->result != (SRC_WORD ^ SRC_KEY) || t->alu != SRC_KEY || t->marker != SRC_MARK)
        error |= BAD_DATA;

    /* #1262 witnesses the shifted full word for offset-2 SB/SH, and
       the upper word of SD with the following word still unchanged. */
    static const uint32_t stored[WIDTHS] = {(uint32_t)SRC_STORE_WORD << 8, SRC_STORE_WORD, SRC_STORE_WORD, HIGH};
    for (unsigned bank = 0; bank < BANKS; ++bank) {
        const uint32_t *const w = r->words[bank];
        if (w[0] != GUARD || w[1] != (bank == IMEM ? SRC_WORD : OTHER_SOURCE) || w[2] != ~GUARD ||
            w[3] != (r->store && bank == r->bank ? stored[r->width] : FIRST) ||
            w[4] != SECOND || w[5] != GUARD)
            error |= BAD_DATA;
    }
    return error;
}

static unsigned measure(const struct swt_packet *p, struct swt_row *r, void *entry)
{
    uint32_t body[CODE_WORDS];
    prepare_body(body, r);
    accu_install_code((void *)(uintptr_t)p->pc[0], body, sizeof body);
    for (unsigned i = 0; i < CODE_WORDS; ++i)
        sp_code[i] = body[i];
    for (unsigned bank = 0; bank < BANKS; ++bank) {
        sp_words[bank][0] = GUARD;
        sp_words[bank][1] = bank == IMEM ? SRC_WORD : OTHER_SOURCE;
        sp_words[bank][2] = ~GUARD;
        sp_words[bank][3] = FIRST;
        sp_words[bank][4] = SECOND;
        sp_words[bank][5] = GUARD;
    }
    r->operand = (uint64_t)HIGH << 32 | SRC_STORE_WORD;
    r->sink = (uintptr_t)&sp_words[r->bank][3] + (r->width < SW ? 2 : 0);
    r->source = SRC_SOURCE;
    r->trace.origin = p->origin;
    __asm__ volatile("sync" ::: "memory");
    ((void (*)(struct src_trace *, uintptr_t, uintptr_t, unsigned))entry)(
        &r->trace, p->pc[0] + DEPART * 4, p->pc[1] + SRC_TARGET, r->phase);

    bool intact = true;
    for (unsigned i = 0; i < CODE_WORDS; ++i)
        intact &= sp_code[i] == body[i];
    r->code_ok = intact;
    for (unsigned bank = 0; bank < BANKS; ++bank)
        for (unsigned i = 0; i < 6; ++i)
            r->words[bank][i] = sp_words[bank][i];
    r->sp = *SP_STATUS;
    return check_row(p, r);
}

/* The console timing calibration has the same tuples for all four
   widths. The isolated SW cost (9 in IMEM, 3 in DMEM) is shared by
   SB, SH and SD. Each OR in the IMEM target contributes 30 clocks
   to the register sham. The load and use interactions die away
   at different gaps, independently of the predecessor width. */
static void exact(struct swt_packet *p, struct swt_row *r, int measured, int expected)
{
    if (!accu_timing_in_range(measured, expected, expected)) {
        r->flags |= BAD_TIMING;
        p->flags |= BAD_TIMING;
    }
}

static void grade_path(struct swt_packet *p, struct swt_row *rows[2][MODES], unsigned phase)
{
    const unsigned gap = rows[0][REGISTERS]->gap;
    const unsigned bank = rows[0][REGISTERS]->bank;
    const int quiet = 155 + 30 * (int)gap - (int)(phase % 3);
    const int store_clocks = bank == IMEM ? 9 : 3;
    const int late = quiet + store_clocks + 27 + 3 * (bank == DMEM && gap == 0);
    const int immediate = late + 3 * (gap == (bank == IMEM ? 0u : 1u));
    const int expected[2][MODES] = {
        {quiet, quiet + 27, quiet + 27},
        {quiet + store_clocks, late, immediate},
    };
    if (p->id == STORE_ID) {
        for (unsigned store = 0; store < 2; ++store)
            exact(p, rows[store][REGISTERS], rows[store][REGISTERS]->clocks, expected[store][REGISTERS]);
        exact(p, rows[1][REGISTERS],
              (int)rows[1][REGISTERS]->clocks - (int)rows[0][REGISTERS]->clocks,
              expected[1][REGISTERS] - expected[0][REGISTERS]);
        return;
    }

    const unsigned first = p->id == LOAD_ID ? REGISTERS : LATE_USE;
    const unsigned last = first + 1;
    int observed[2], wanted[2];
    for (unsigned store = 0; store < 2; ++store) {
        observed[store] = (int)rows[store][last]->clocks - (int)rows[store][first]->clocks;
        wanted[store] = expected[store][last] - expected[store][first];
        exact(p, rows[store][last], observed[store], wanted[store]);
    }
    exact(p, rows[1][last], observed[1] - observed[0], wanted[1] - wanted[0]);
}

static void grade(struct swt_packet *p)
{
    const bool reverse = p->profile && !(p->profile & 1);
    for (unsigned gap = 0; gap < GAPS_PER_SCOPE; ++gap)
        for (unsigned phase = 0; phase < PHASES; ++phase) {
            struct swt_row *paths[WIDTHS * BANKS][2][MODES];
            uint32_t low = 0, high = UINT32_MAX;
            for (unsigned route = 0; route < WIDTHS * BANKS; ++route)
                for (unsigned store = 0; store < 2; ++store)
                    for (unsigned mode = 0; mode < MODES; ++mode) {
                        const unsigned cell = (gap * WIDTHS * BANKS + route) * CELLS +
                                              (store * MODES + mode) * PHASES + phase;
                        struct swt_row *const r = &p->rows[reverse ? p->expected - 1 - cell : cell];
                        const struct src_trace *const t = &r->trace;
                        const uint32_t first = t->stamp[2] - t->edge[1], last = t->stamp[2] - t->edge[0];
                        if (first > low)
                            low = first;
                        if (last < high)
                            high = last;
                        paths[route][store][mode] = r;
                    }
            if (low > high) {
                paths[0][0][REGISTERS]->flags |= BAD_PHASE;
                p->flags |= BAD_PHASE;
                continue;
            }
            for (unsigned route = 0; route < WIDTHS * BANKS; ++route)
                grade_path(p, paths[route], phase);
        }
}

static void capture(struct accu_result *result)
{
    struct swt_packet *const p = &REPORT;
    bool restored = true;
    for (unsigned i = 0; i < CODE_WORDS; ++i)
        restored &= sp_code[i] == saved_code[i];
    for (unsigned bank = 0; bank < BANKS; ++bank)
        for (unsigned i = 0; i < 6; ++i)
            restored &= sp_words[bank][i] == saved_words[bank][i];
    p->restored = restored;
    if (!restored || p->count != p->expected)
        p->flags |= BAD_SETUP;
    accu_probe_capture(p->id, p, offsetof(struct swt_packet, rows) + p->count * sizeof p->rows[0]);
    if (result->kind != ACCU_FAULT)
        accu_exact_scored(result, p->flags, BAD_TIMING);
}

static void run(struct accu_result *result, unsigned id)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    if (!accu_probe_claim_rdp_sp_ram_video(result))
        return;
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    const uintptr_t code = (uintptr_t)ACCU_SCRATCH(dcr_code);
    const unsigned profile = accu_test_argument();
    struct swt_packet *const p = &REPORT;
    *p = (struct swt_packet){
        .magic = MAGIC, .version = 1, .id = id, .profile = profile,
        .expected = ROUTES * CELLS, .stride = sizeof p->rows[0],
        .pc = {code + SRC_RUN_BYTES, (uintptr_t)sp_code},
        .first_gap = profile ? ((profile - 1) / 2) * GAPS_PER_SCOPE : 0,
    };
    for (unsigned i = 0; i < CODE_WORDS; ++i)
        saved_code[i] = sp_code[i];
    for (unsigned bank = 0; bank < BANKS; ++bank)
        for (unsigned i = 0; i < 6; ++i)
            saved_words[bank][i] = sp_words[bank][i];
    accu_after_cleanup(capture);
    if (!accu_guard_rcp_origin(&p->origin) || !accu_probe_quiet_ntsc_video() || accu_refresh_devices_busy() ||
        (swt_runner_end - swt_runner) * 4 != SRC_RUN_BYTES || (src_body_end - src_body) * 4 != SRC_BODY_BYTES) {
        p->flags = BAD_SETUP;
        return;
    }

    p->initial_sp = *SP_STATUS;
    accu_install_code((void *)code, swt_runner, SRC_RUN_BYTES);
    for (unsigned i = 0; i < p->expected; ++i) {
        const unsigned cell = profile && !(profile & 1) ? p->expected - 1 - i : i;
        const unsigned route = cell / CELLS;
        struct swt_row *const r = &p->rows[p->count++];
        r->phase = cell % PHASES;
        r->mode = cell / PHASES % MODES;
        r->store = cell / (PHASES * MODES) % 2;
        r->bank = route % BANKS;
        r->width = route / BANKS % WIDTHS;
        r->gap = p->first_gap + route / (BANKS * WIDTHS);
        r->flags = measure(p, r, (void *)code);
        p->flags |= r->flags;
    }
    if (accu_refresh_devices_busy())
        p->flags |= BAD_SETUP;
    if (!p->flags)
        grade(p);
}

static void store_only(struct accu_result *result)
{
    run(result, STORE_ID);
}

static void store_load(struct accu_result *result)
{
    run(result, LOAD_ID);
}

static void store_use(struct accu_result *result)
{
    run(result, USE_ID);
}

static const struct accu_parameter_range ranges[] = {{1, 6, 1, "Two gaps per reciprocal bank and width scope"}};
static const struct accu_parameters parameters = {.ranges = ranges, .range_count = 1};
const struct accu_test_meta accu_meta_4162 = {.parameters = &parameters};
const struct accu_test_meta accu_meta_4163 = {.parameters = &parameters};
const struct accu_test_meta accu_meta_4164 = {.parameters = &parameters};

ACCU_TEST_TABLE(accu_sp_store_width_turn_tests) = {
    {STORE_ID, "sp.store-width-return (CPU clocks)", store_only,
     .flags = ACCU_TEST_RCP_PHASE_ENTRY | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_4162},
    {LOAD_ID, "sp.store-width-load-turn (CPU clocks)", store_load,
     .flags = ACCU_TEST_RCP_PHASE_ENTRY | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_4163},
    {USE_ID, "sp.store-width-dependent-use (CPU clocks)", store_use,
     .flags = ACCU_TEST_RCP_PHASE_ENTRY | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_4164},
    {0},
};
