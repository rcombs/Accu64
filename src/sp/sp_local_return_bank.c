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

enum { IMEM, DMEM, BANKS, CACHED = BANKS };
enum { REGISTERS, LATE_USE, NOW_USE, MODES };
enum {
    PORT_ID = 4156, USE_ID = 4157, MAGIC = 0x53524231, /* SRB1 */
    PHASES = 6, PATHS = 9, ROUTES = 2 * PATHS, CELLS = 2 * MODES * PHASES,
    CODE_WORDS = SRC_BODY_BYTES / 4,
    DEPART = 6, STORE_SLOT = DEPART + 1, TARGET = SRC_TARGET / 4,
    GUARD = 0xaac3ec9d, SEED = 0xcbf0692a, OTHER_SOURCE = 0x25ab6093,
    BAD_SETUP = 1, BAD_PHASE = 2, BAD_DATA = 4, BAD_TIMING = 8,
};

/* The final path is a cached arrival with both data operands in IMEM. */
static const struct path { uint8_t fetch, store, load; } paths[PATHS] = {
    {IMEM, IMEM, IMEM}, {IMEM, IMEM, DMEM}, {IMEM, DMEM, IMEM}, {IMEM, DMEM, DMEM},
    {DMEM, IMEM, IMEM}, {DMEM, IMEM, DMEM}, {DMEM, DMEM, IMEM}, {DMEM, DMEM, DMEM},
    {CACHED, IMEM, IMEM},
};

struct srb_row {
    uint32_t route, store, mode, phase, clocks, flags, sp, words[BANKS][5], code_ok;
    uint32_t sink, source;
    struct src_trace trace;
};
struct srb_packet {
    uint32_t magic, version, id, profile, expected, count, stride, flags, origin;
    uint32_t pc[3], initial_sp, restored;
    struct srb_row rows[ROUTES * CELLS];
};

static volatile uint32_t *const sp_code[BANKS] = {(void *)0xa4001100, (void *)0xa4000100};
static volatile uint32_t *const sp_words[BANKS] = {(void *)(SRC_SOURCE - 4), (void *)(SRC_SOURCE - 0x1004)};
static uint32_t saved_code[BANKS][CODE_WORDS], saved_words[BANKS][5];
extern const uint32_t srb_runner[], srb_runner_end[], src_body[], src_body_end[];
extern const uint32_t src_store_sham[], src_load_sham[], src_gap_slot[];
#define REPORT (*(struct srb_packet *)ACCU_SCRATCH(probe_packet))

_Static_assert(SRC_RUN_BYTES + SRC_BODY_BYTES <= ACCU_dcr_code_BYTES &&
               sizeof(struct srb_row) == 148 && offsetof(struct srb_packet, rows) == 56 &&
               sizeof REPORT <= ACCU_probe_packet_BYTES &&
               offsetof(struct src_trace, done) == SRC_DONE &&
               offsetof(struct srb_row, sink) + 8 == offsetof(struct srb_row, trace) &&
               offsetof(struct srb_row, source) + 4 == offsetof(struct srb_row, trace),
               "SRB1 sampler and packet layout");

static void prepare_body(uint32_t body[CODE_WORDS], const struct srb_row *r)
{
    memcpy(body, src_body, SRC_BODY_BYTES);
    if (!r->store)
        body[STORE_SLOT] = *src_store_sham;
    const unsigned gap = r->route / PATHS;
    const unsigned load = TARGET + gap;
    if (gap) {
        /* Enter the same aligned target, with an independent OR before LW. */
        memmove(body + load, body + TARGET, 5 * sizeof *body);
        body[TARGET] = *src_gap_slot;
    }
    if (r->mode == REGISTERS)
        body[load] = *src_load_sham;
    if (r->mode != NOW_USE) {
        const uint32_t xor = body[load + 1];
        body[load + 1] = body[load + 2];
        body[load + 2] = xor;
    }
}

static unsigned check_row(const struct srb_packet *p, struct srb_row *r)
{
    const struct path path = paths[r->route % PATHS];
    const struct src_trace *const t = &r->trace;
    unsigned error = 0;
    if (t->origin != p->origin || !src_phase_valid(t, r->phase, &r->clocks))
        error |= BAD_PHASE;
    if (r->sp != p->initial_sp || r->code_ok != 3 || t->loaded != SRC_WORD ||
        t->result != (SRC_WORD ^ SRC_KEY) || t->alu != SRC_KEY || t->marker != SRC_MARK)
        error |= BAD_DATA;
    for (unsigned bank = 0; bank < BANKS; ++bank) {
        const uint32_t *const w = r->words[bank];
        if (w[0] != GUARD || w[1] != (bank == path.load ? SRC_WORD : OTHER_SOURCE) ||
            w[2] != ~GUARD || w[3] != (bank == path.store && r->store ? SRC_STORE_WORD : SEED) ||
            w[4] != GUARD)
            error |= BAD_DATA;
    }
    return error;
}

static unsigned measure(const struct srb_packet *p, struct srb_row *r, void *entry)
{
    const struct path path = paths[r->route % PATHS];
    uint32_t body[CODE_WORDS];
    prepare_body(body, r);
    accu_install_code((void *)(uintptr_t)p->pc[CACHED], body, sizeof body);

    /* All writes precede warming. Both data destinations are disjoint
       from either executable image even when they share that SP bank. */
    for (unsigned bank = 0; bank < BANKS; ++bank) {
        for (unsigned i = 0; i < CODE_WORDS; ++i)
            sp_code[bank][i] = body[i];
        sp_words[bank][0] = GUARD;
        sp_words[bank][1] = bank == path.load ? SRC_WORD : OTHER_SOURCE;
        sp_words[bank][2] = ~GUARD;
        sp_words[bank][3] = SEED;
        sp_words[bank][4] = GUARD;
    }
    r->sink = (uintptr_t)&sp_words[path.store][3];
    r->source = (uintptr_t)&sp_words[path.load][1];
    r->trace.origin = p->origin;
    __asm__ volatile("sync" ::: "memory");
    ((void (*)(struct src_trace *, uintptr_t, uintptr_t, unsigned))entry)(
        &r->trace, p->pc[CACHED] + DEPART * 4, p->pc[path.fetch] + SRC_TARGET, r->phase);

    for (unsigned bank = 0; bank < BANKS; ++bank) {
        bool intact = true;
        for (unsigned i = 0; i < CODE_WORDS; ++i)
            intact &= sp_code[bank][i] == body[i];
        r->code_ok |= (unsigned)intact << bank;
        for (unsigned i = 0; i < 5; ++i)
            r->words[bank][i] = sp_words[bank][i];
    }
    r->sp = *SP_STATUS;
    return check_row(p, r);
}

/* The reciprocal cold orders agree at all six openings. Index by the
   independent slot count and SW bank for SP arrivals, or by CACHED for
   the cached holdout. The two fetch banks and the two LW banks give
   identical tuples for each SP group. Each tuple retains the register,
   delayed-use and immediate-use clocks for both SW treatments. */
static const uint16_t expected_clocks[2][CACHED + 1][3][2][MODES] = {
    {
        [IMEM] = {
            {{155, 182, 182}, {164, 191, 194}},
            {{154, 181, 181}, {163, 190, 193}},
            {{153, 180, 180}, {162, 189, 192}},
        },
        [DMEM] = {
            {{155, 182, 182}, {158, 188, 188}},
            {{154, 181, 181}, {157, 187, 187}},
            {{153, 180, 180}, {156, 186, 186}},
        },
        [CACHED] = {
            {{10, 37, 38}, {10, 47, 48}},
            {{10, 37, 38}, {10, 48, 49}},
            {{10, 38, 39}, {10, 47, 48}},
        },
    },
    {
        [IMEM] = {
            {{185, 212, 212}, {194, 221, 221}},
            {{184, 211, 211}, {193, 220, 220}},
            {{183, 210, 210}, {192, 219, 219}},
        },
        [DMEM] = {
            {{185, 212, 212}, {188, 215, 218}},
            {{184, 211, 211}, {187, 214, 217}},
            {{183, 210, 210}, {186, 213, 216}},
        },
        [CACHED] = {
            {{11, 38, 39}, {11, 47, 48}},
            {{11, 39, 40}, {11, 48, 49}},
            {{11, 38, 39}, {11, 47, 48}},
        },
    },
};

static void exact(struct srb_packet *p, struct srb_row *r, int measured, int expected)
{
    if (!accu_timing_in_range(measured, expected, expected)) {
        r->flags |= BAD_TIMING;
        p->flags |= BAD_TIMING;
    }
}

static void grade_phase(struct srb_packet *p, unsigned route, unsigned phase)
{
    struct srb_row *rows[2][MODES];
    uint32_t low = 0, high = UINT32_MAX;
    for (unsigned store = 0; store < 2; ++store)
        for (unsigned mode = 0; mode < MODES; ++mode) {
            const unsigned cell = route * CELLS + store * MODES * PHASES + mode * PHASES + phase;
            struct srb_row *const r = &p->rows[p->profile == 2 ? p->expected - 1 - cell : cell];
            const struct src_trace *const t = &r->trace;
            const uint32_t first = t->stamp[2] - t->edge[1], last = t->stamp[2] - t->edge[0];
            if (first > low)
                low = first;
            if (last < high)
                high = last;
            rows[store][mode] = r;
        }
    if (low > high) {
        rows[0][REGISTERS]->flags |= BAD_PHASE;
        p->flags |= BAD_PHASE;
        return;
    }

    const struct path path = paths[route % PATHS];
    const unsigned group = path.fetch == CACHED ? CACHED : path.store;
    const uint16_t (*const expected)[MODES] = expected_clocks[route / PATHS][group][phase % 3];
    int observed[2], wanted[2];
    for (unsigned store = 0; store < 2; ++store) {
        if (p->id == PORT_ID) {
            for (unsigned mode = REGISTERS; mode <= LATE_USE; ++mode)
                exact(p, rows[store][mode], rows[store][mode]->clocks, expected[store][mode]);
            observed[store] = (int)rows[store][LATE_USE]->clocks - (int)rows[store][REGISTERS]->clocks;
            wanted[store] = expected[store][LATE_USE] - expected[store][REGISTERS];
        } else {
            observed[store] = (int)rows[store][NOW_USE]->clocks - (int)rows[store][LATE_USE]->clocks;
            wanted[store] = expected[store][NOW_USE] - expected[store][LATE_USE];
            exact(p, rows[store][NOW_USE], observed[store], wanted[store]);
        }
    }
    const unsigned mode = p->id == PORT_ID ? LATE_USE : NOW_USE;
    exact(p, rows[1][mode], observed[1] - observed[0], wanted[1] - wanted[0]);
}

static void grade(struct srb_packet *p)
{
    for (unsigned route = 0; route < p->expected / CELLS; ++route)
        for (unsigned phase = 0; phase < PHASES; ++phase)
            grade_phase(p, route, phase);
}

static void capture(struct accu_result *result)
{
    struct srb_packet *const p = &REPORT;
    bool restored = true;
    for (unsigned bank = 0; bank < BANKS; ++bank) {
        for (unsigned i = 0; i < CODE_WORDS; ++i)
            restored &= sp_code[bank][i] == saved_code[bank][i];
        for (unsigned i = 0; i < 5; ++i)
            restored &= sp_words[bank][i] == saved_words[bank][i];
    }
    p->restored = restored;
    if (!restored || p->count != p->expected)
        p->flags |= BAD_SETUP;
    accu_probe_capture(p->id, p, offsetof(struct srb_packet, rows) + p->count * sizeof p->rows[0]);
    if (result->kind != ACCU_FAULT)
        accu_exact_scored(result, p->flags, BAD_TIMING);
}

static void run(struct accu_result *result, unsigned id)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    if (!accu_probe_claim_rdp_sp_video(result))
        return;
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    const uintptr_t code = (uintptr_t)ACCU_SCRATCH(dcr_code);
    struct srb_packet *const p = &REPORT;
    *p = (struct srb_packet){
        .magic = MAGIC, .version = 1, .id = id, .profile = accu_test_argument(),
        .expected = ROUTES * CELLS, .stride = sizeof p->rows[0],
        .pc = {(uintptr_t)sp_code[IMEM], (uintptr_t)sp_code[DMEM], code + SRC_RUN_BYTES},
    };
    for (unsigned bank = 0; bank < BANKS; ++bank) {
        for (unsigned i = 0; i < CODE_WORDS; ++i)
            saved_code[bank][i] = sp_code[bank][i];
        for (unsigned i = 0; i < 5; ++i)
            saved_words[bank][i] = sp_words[bank][i];
    }
    accu_after_cleanup(capture);
    if (!accu_guard_rcp_origin(&p->origin) || !accu_probe_quiet_ntsc_video() || accu_refresh_devices_busy() ||
        (srb_runner_end - srb_runner) * 4 != SRC_RUN_BYTES || (src_body_end - src_body) * 4 != SRC_BODY_BYTES) {
        p->flags = BAD_SETUP;
        return;
    }

    p->initial_sp = *SP_STATUS;
    accu_install_code((void *)code, srb_runner, SRC_RUN_BYTES);
    for (unsigned i = 0; i < p->expected; ++i) {
        const unsigned cell = p->profile == 2 ? p->expected - 1 - i : i;
        struct srb_row *const r = &p->rows[p->count++];
        r->phase = cell % PHASES;
        r->mode = cell / PHASES % MODES;
        r->store = cell / (PHASES * MODES) % 2;
        r->route = cell / CELLS;
        r->flags = measure(p, r, (void *)code);
        p->flags |= r->flags;
    }
    if (accu_refresh_devices_busy())
        p->flags |= BAD_SETUP;
    if (!p->flags)
        grade(p);
}

static void store_load(struct accu_result *result)
{
    run(result, PORT_ID);
}

static void dependent_use(struct accu_result *result)
{
    run(result, USE_ID);
}

static const struct accu_parameter_range ranges[] = {{1, 2, 1, "Bank and gap matrix in reciprocal order"}};
static const struct accu_parameters parameters = {.ranges = ranges, .range_count = 1};
const struct accu_test_meta accu_meta_4156 = {.parameters = &parameters};
const struct accu_test_meta accu_meta_4157 = {.parameters = &parameters};

ACCU_TEST_TABLE(accu_sp_local_return_bank_tests) = {
    {PORT_ID, "sp.local-return-bank-store-load (CPU clocks)", store_load,
     .flags = ACCU_TEST_RCP_PHASE_ENTRY | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_4156},
    {USE_ID, "sp.local-return-bank-dependent-use (CPU clocks)", dependent_use,
     .flags = ACCU_TEST_RCP_PHASE_ENTRY | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_4157},
    {0},
};
