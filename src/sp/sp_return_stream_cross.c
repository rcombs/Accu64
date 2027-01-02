#include "accu64.h"
#include "cpu/count_phase.h"
#include "fault.h"
#include "probe_capture.h"
#include "probe_devices.h"
#include "rdram_fixtures.h"
#include "refresh.h"
#include "report.h"
#include "scratch_code.h"
#include "sp_return_stream_cross_layout.h"
#include "test_policy.h"

#include <rdk.h>
#include <stddef.h>
#include <string.h>

enum { WARM, IMEM, UNCACHED };
enum { REGISTERS, LATE_USE, NOW_USE, MODES };
enum { CACHED_CACHED, CACHED_IMEM, IMEM_CACHED, IMEM_IMEM, CACHED_UNCACHED, IMEM_UNCACHED };
enum {
    PORT_ID = 4154, USE_ID = 4155, MAGIC = 0x53524331, /* SRC1 */
    TURN_ID = 4158, TURN_MAGIC = 0x53524a31, /* SRJ1 */
    PHASES = 6, COMPACT_ROUTES = 4, ROUTES = 8, CELLS = MODES * 2 * PHASES,
    MAX_ROWS = ROUTES * CELLS,
    SP_BODY = 0xa4001100u, GUARD = 0xaac3ec9d, SEED = 0xcbf0692a,
    BANK = 0x10000, RI_CONFIG = 0x007e3634,
    DEPART = 6, STORE_SLOT = DEPART + 1, LOAD_SLOT = SRC_TARGET / 4, USE_SLOT = LOAD_SLOT + 1,
    BAD_SETUP = 1, BAD_PHASE = 2, BAD_DATA = 4, BAD_TIMING = 8,
};

struct route { uint8_t depart, arrive; bool straight; };

static const struct route turn_routes[] = {
    {IMEM, IMEM, false}, {IMEM, UNCACHED, false}, {UNCACHED, IMEM, false}, {UNCACHED, UNCACHED, false},
    {IMEM, IMEM, true}, {UNCACHED, UNCACHED, true},
};
enum { TURN_CELLS = 2 * PHASES, TURN_ROWS = sizeof turn_routes / sizeof turn_routes[0] * TURN_CELLS };

static const struct route routes[ROUTES] = {
    {WARM, WARM, false}, {WARM, IMEM, false}, {IMEM, WARM, false}, {IMEM, IMEM, false},
    {WARM, UNCACHED, false}, {IMEM, UNCACHED, false}, {WARM, WARM, true}, {IMEM, IMEM, true},
};

struct src_trace {
    uint32_t origin, stamp[6], edge[2], ri[2], ri_stamp, loaded, result, alu, marker, done;
};
struct src_row {
    uint32_t route, store, mode, phase, clocks, flags, sp, words[5];
    struct src_trace trace;
};
struct src_packet {
    uint32_t magic, version, id, profile, expected, count, stride, flags, origin;
    uint32_t pc[3], initial_sp, restored;
    struct src_row rows[MAX_ROWS];
};

static volatile uint32_t *const sp_body = (void *)SP_BODY;
static volatile uint32_t *const data = (void *)(SRC_SOURCE - 4);
static uint32_t saved[5], saved_body[SRC_BODY_BYTES / 4];
extern const uint32_t src_runner[], src_runner_end[], src_body[], src_body_end[];
extern const uint32_t src_store_sham[], src_load_sham[], src_fallthrough[];
extern const uint32_t src_turn_body[];
#define REPORT (*(struct src_packet *)ACCU_SCRATCH(probe_packet))

_Static_assert(SRC_RUN_BYTES + SRC_BODY_BYTES <= ACCU_dcr_code_BYTES &&
               offsetof(struct src_trace, done) == SRC_DONE && sizeof(struct src_row) == 116 &&
               offsetof(struct src_packet, rows) == 56 && sizeof REPORT <= ACCU_probe_packet_BYTES &&
               SRC_SOURCE + 8 == SRC_SINK, "SRC1 code, trace and guarded words");

static void install(unsigned mode, bool store, bool straight, bool turn, void *cached)
{
    uint32_t body[SRC_BODY_BYTES / 4];
    memcpy(body, turn ? src_turn_body : src_body, sizeof body);
    if (turn) {
        if (straight)
            body[DEPART] = *src_fallthrough;
        if (mode == REGISTERS)
            body[STORE_SLOT] = *src_load_sham;
    } else {
        if (!store)
            body[STORE_SLOT] = *src_store_sham;
        if (straight) {
            body[LOAD_SLOT - 2] = *src_fallthrough;
            body[LOAD_SLOT - 1] = body[STORE_SLOT];
        }
        if (mode == REGISTERS)
            body[LOAD_SLOT] = *src_load_sham;
        if (mode != NOW_USE) {
            const uint32_t xor = body[USE_SLOT];
            body[USE_SLOT] = body[USE_SLOT + 1];
            body[USE_SLOT + 1] = xor;
        }
    }
    accu_install_code(cached, body, sizeof body);
    for (unsigned i = 0; i < sizeof body / sizeof *body; ++i)
        sp_body[i] = body[i];
}

static unsigned check_row(const struct src_packet *p, struct src_row *r)
{
    const struct src_trace *const t = &r->trace;
    unsigned error = 0;
    if (!t->done || !accu_count_phase_cycles(t->stamp, &r->clocks) ||
        accu_count_phase_elapsed(t->stamp[2], p->origin, t->stamp[1] - t->stamp[0] - 1) != r->phase ||
        t->edge[1] - t->edge[0] > 96 ||
        t->stamp[2] - t->edge[1] < SRC_LEAD || t->stamp[2] - t->edge[1] > SRC_LEAD + 96 ||
        /* This RI configuration repeats BANK edges about every 2979 Count. */
        t->ri_stamp - t->edge[0] >= 2400 || t->ri[0] != (RI_CONFIG | BANK) ||
        t->ri[1] != t->ri[0])
        error |= BAD_PHASE;
    if (r->sp != p->initial_sp || t->loaded != SRC_WORD || t->result != (SRC_WORD ^ SRC_KEY) ||
        t->alu != SRC_KEY || t->marker != SRC_MARK ||
        r->words[0] != GUARD || r->words[1] != SRC_WORD || r->words[2] != ~GUARD ||
        r->words[3] != (r->store ? SRC_STORE_WORD : SEED) || r->words[4] != GUARD)
        error |= BAD_DATA;
    return error;
}

static unsigned measure(const struct src_packet *p, struct src_row *r, void *code)
{
    const bool turn = p->id == TURN_ID;
    const struct route path = turn ? turn_routes[r->route] : routes[r->route];
    install(r->mode, r->store, path.straight, turn, (void *)(uintptr_t)p->pc[WARM]);
    data[0] = GUARD;
    data[1] = SRC_WORD;
    data[2] = ~GUARD;
    data[3] = SEED;
    data[4] = GUARD;
    __asm__ volatile("sync" ::: "memory");
    r->trace.origin = p->origin;
    const unsigned departure = !turn && path.straight ? LOAD_SLOT - 2 : DEPART;
    ((void (*)(struct src_trace *, uintptr_t, uintptr_t, unsigned))code)(
        &r->trace, p->pc[path.depart] + departure * 4, p->pc[path.arrive] + LOAD_SLOT * 4, r->phase);
    for (unsigned i = 0; i < 5; ++i)
        r->words[i] = data[i];
    r->sp = *SP_STATUS;
    return check_row(p, r);
}

/* The two cold orders agree at all six openings. Each line gives
   register, delayed-use and immediate-use clocks for the sham and SW.
   The fall-through routes share the corresponding homogeneous tuple. */
static const uint16_t expected_clocks[][3][2][MODES] = {
    [CACHED_CACHED] = {
        {{10, 37, 38}, {10, 47, 48}}, {{10, 37, 38}, {10, 48, 49}}, {{10, 38, 39}, {10, 47, 48}},
    },
    [CACHED_IMEM] = {
        {{155, 182, 182}, {164, 191, 194}}, {{154, 181, 181}, {163, 190, 193}}, {{153, 180, 180}, {162, 189, 192}},
    },
    [IMEM_CACHED] = {
        {{67, 94, 95}, {67, 104, 105}}, {{66, 93, 94}, {66, 103, 104}}, {{68, 95, 96}, {68, 105, 106}},
    },
    [IMEM_IMEM] = {
        {{212, 239, 239}, {221, 248, 251}}, {{211, 238, 238}, {220, 247, 250}}, {{213, 240, 240}, {222, 249, 252}},
    },
    [CACHED_UNCACHED] = {
        {{171, 201, 201}, {177, 210, 210}}, {{170, 200, 200}, {176, 209, 209}}, {{172, 202, 202}, {178, 211, 211}},
    },
    [IMEM_UNCACHED] = {
        {{228, 258, 258}, {234, 267, 267}}, {{227, 257, 257}, {233, 266, 266}}, {{229, 259, 259}, {235, 268, 268}},
    },
};

static void exact(struct src_packet *p, struct src_row *r, int measured, int expected)
{
    if (!accu_timing_in_range(measured, expected, expected)) {
        r->flags |= BAD_TIMING;
        p->flags |= BAD_TIMING;
    }
}

static void grade_phase(struct src_packet *p, unsigned route, unsigned phase)
{
    int clocks[2][MODES];
    struct src_row *rows[2][MODES];
    uint32_t latest = 0, earliest = UINT32_MAX;
    for (unsigned store = 0; store < 2; ++store)
        for (unsigned mode = 0; mode < MODES; ++mode) {
            const unsigned cell = route * CELLS + store * MODES * PHASES + mode * PHASES + phase;
            struct src_row *const r = &p->rows[p->profile == 2 ? p->expected - 1 - cell : cell];
            const struct src_trace *const t = &r->trace;
            const uint32_t low = t->stamp[2] - t->edge[1], high = t->stamp[2] - t->edge[0];
            if (low > latest)
                latest = low;
            if (high < earliest)
                earliest = high;
            rows[store][mode] = r;
            clocks[store][mode] = r->clocks;
        }
    if (latest > earliest) {
        rows[0][REGISTERS]->flags |= BAD_PHASE;
        p->flags |= BAD_PHASE;
        return;
    }

    const unsigned reference = !routes[route].straight ? route :
                               routes[route].depart == WARM ? CACHED_CACHED : IMEM_IMEM;
    const uint16_t (*const expected)[MODES] = expected_clocks[reference][phase % 3];
    int measured[2], want[2];
    for (unsigned store = 0; store < 2; ++store) {
        if (p->id == PORT_ID) {
            for (unsigned mode = REGISTERS; mode <= LATE_USE; ++mode)
                exact(p, rows[store][mode], clocks[store][mode], expected[store][mode]);
            measured[store] = clocks[store][LATE_USE] - clocks[store][REGISTERS];
            want[store] = expected[store][LATE_USE] - expected[store][REGISTERS];
        } else {
            measured[store] = clocks[store][NOW_USE] - clocks[store][LATE_USE];
            want[store] = expected[store][NOW_USE] - expected[store][LATE_USE];
            exact(p, rows[store][NOW_USE], measured[store], want[store]);
        }
    }
    const unsigned mode = p->id == PORT_ID ? LATE_USE : NOW_USE;
    exact(p, rows[1][mode], measured[1] - measured[0], want[1] - want[0]);
}

static void grade(struct src_packet *p)
{
    for (unsigned route = 0; route < p->expected / CELLS; ++route)
        for (unsigned phase = 0; phase < PHASES; ++phase)
            grade_phase(p, route, phase);
}

/* The route contrast subtracts the branch and target fetch cost in the
   register sham. All routes at a given DPC phase share a BANK opening.
   JR executes its delay slot before transferring control (VR4300 UM
   §4.2). The independent instruction after it isolates the result from
   the load-use interlock (§4.6.5). */
static void grade_turn(struct src_packet *p)
{
    /* Sham clocks from the cold SRJ1 controls, in the order
       [uncached issuer][uncached successor][phase % 3]. The straight
       and JR controls agree at the same source and phase. */
    static const uint16_t sham[2][2][3] = {
        {{182, 181, 183}, {195, 194, 196}},
        {{188, 190, 189}, {201, 203, 202}},
    };
    for (unsigned phase = 0; phase < PHASES; ++phase) {
        uint32_t latest = 0, earliest = UINT32_MAX;
        for (unsigned cell = phase; cell < p->expected; cell += PHASES) {
            struct src_row *const r = &p->rows[p->profile == 2 ? p->expected - 1 - cell : cell];
            const struct src_trace *const t = &r->trace;
            const uint32_t low = t->stamp[2] - t->edge[1], high = t->stamp[2] - t->edge[0];
            if (low > latest)
                latest = low;
            if (high < earliest)
                earliest = high;
        }
        if (latest > earliest) {
            p->flags |= BAD_PHASE;
            return;
        }
        for (unsigned route = 0; route < sizeof turn_routes / sizeof turn_routes[0]; ++route) {
            const unsigned off = route * TURN_CELLS + phase;
            const unsigned on = off + PHASES;
            struct src_row *const a = &p->rows[p->profile == 2 ? p->expected - 1 - off : off];
            struct src_row *const b = &p->rows[p->profile == 2 ? p->expected - 1 - on : on];
            const bool ri_depart = turn_routes[route].depart == UNCACHED;
            const bool ri_arrive = turn_routes[route].arrive == UNCACHED;
            const int base = sham[ri_depart][ri_arrive][phase % 3];
            const int increment = ri_arrive ? 30 : 27;
            exact(p, a, a->clocks, base);
            exact(p, b, b->clocks, base + increment);
            exact(p, b, (int)b->clocks - (int)a->clocks, increment);
        }
    }
}

static void capture(struct accu_result *result)
{
    struct src_packet *const p = &REPORT;
    bool restored = true;
    for (unsigned i = 0; i < 5; ++i)
        restored &= data[i] == saved[i];
    for (unsigned i = 0; i < SRC_BODY_BYTES / 4; ++i)
        restored &= sp_body[i] == saved_body[i];
    p->restored = restored;
    if (!restored)
        p->flags |= BAD_SETUP;
    if (p->count != p->expected)
        p->flags |= BAD_SETUP;
    accu_probe_capture(p->id, p, offsetof(struct src_packet, rows) + p->count * sizeof p->rows[0]);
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
    struct src_packet *const p = &REPORT;
    const unsigned profile = accu_test_argument();
    const bool turn = id == TURN_ID;
    const uintptr_t code = (uintptr_t)ACCU_SCRATCH(dcr_code);
    const uintptr_t warm = code + SRC_RUN_BYTES;
    *p = (struct src_packet){
        .magic = turn ? TURN_MAGIC : MAGIC, .version = 1, .id = id, .profile = profile, .stride = sizeof p->rows[0],
        .expected = turn ? TURN_ROWS : (profile ? ROUTES : COMPACT_ROUTES) * CELLS,
        .pc = {warm, SP_BODY, warm | 0x20000000u},
    };
    for (unsigned i = 0; i < 5; ++i)
        saved[i] = data[i];
    for (unsigned i = 0; i < SRC_BODY_BYTES / 4; ++i)
        saved_body[i] = sp_body[i];
    accu_after_cleanup(capture);
    if (!accu_guard_rcp_origin(&p->origin) || !accu_probe_quiet_ntsc_video() || accu_refresh_devices_busy() ||
        (src_runner_end - src_runner) * 4 != SRC_RUN_BYTES || (src_body_end - src_body) * 4 != SRC_BODY_BYTES ||
        (turn && warm % SRC_BODY_BYTES)) {
        p->flags = BAD_SETUP;
        return;
    }
    p->initial_sp = *SP_STATUS;
    accu_install_code((void *)code, src_runner, SRC_RUN_BYTES);
    for (unsigned i = 0; i < p->expected; ++i) {
        const unsigned k = profile == 2 ? p->expected - 1 - i : i;
        struct src_row *const r = &p->rows[p->count++];
        r->phase = k % PHASES;
        r->mode = k / PHASES % (turn ? 2 : MODES);
        r->store = !turn && k / (PHASES * MODES) % 2;
        r->route = k / (turn ? TURN_CELLS : CELLS);
        r->flags = measure(p, r, (void *)code);
        p->flags |= r->flags;
    }
    if (accu_refresh_devices_busy())
        p->flags |= BAD_SETUP;
    if (!p->flags) {
        if (turn)
            grade_turn(p);
        else
            grade(p);
    }
}

static void store_load(struct accu_result *result)
{
    run(result, PORT_ID);
}

static void dependent_use(struct accu_result *result)
{
    run(result, USE_ID);
}

static void ri_turnaround(struct accu_result *result)
{
    run(result, TURN_ID);
}

static const struct accu_parameter_range ranges[] = {{1, 2, 1, "Crossed streams and holdouts in reciprocal order"}};
static const struct accu_parameters parameters = {.ranges = ranges, .range_count = 1};
const struct accu_test_meta accu_meta_4154 = {.parameters = &parameters};
const struct accu_test_meta accu_meta_4155 = {.parameters = &parameters};
const struct accu_test_meta accu_meta_4158 = {.parameters = &parameters};

ACCU_TEST_TABLE(accu_sp_return_stream_cross_tests) = {
    {PORT_ID, "sp.return-stream-store-load (CPU clocks)", store_load,
     .flags = ACCU_TEST_RCP_PHASE_ENTRY | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_4154},
    {USE_ID, "sp.return-stream-dependent-use (CPU clocks)", dependent_use,
     .flags = ACCU_TEST_RCP_PHASE_ENTRY | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_4155},
    {TURN_ID, "sp.ri-delay-slot-load-turnaround (CPU clocks)", ri_turnaround,
     .flags = ACCU_TEST_RCP_PHASE_ENTRY | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_4158},
    {0},
};
