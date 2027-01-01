#include "fault.h"
#include "probe_capture.h"
#include "probe_devices.h"
#include "rdp_clock_epoch.h"
#include "rdp_test.h"
#include "refresh.h"
#include "scratch_code.h"
#include "test_policy.h"

#include <rdk.h>
#include <stddef.h>
#include <stdint.h>

enum { HOT, UNCACHED, DMEM, IMEM, PATHS };
enum { OR_DEP, OR_IND, SW_DEP, SW_IND };
enum { ALU, CLOCK, STATUS };
enum {
    DEP_OR, IND_OR, DEP_SW, IND_SW, LEAD_DEP_OR, LEAD_IND_OR, LEAD_DEP_SW, LEAD_IND_SW,
    CLOCK_FIRST, STATUS_FIRST, CLOCK_SECOND, STATUS_SECOND, PAIR, PAIR_GAP, PAIR_SW, PAIR_SW_GAP, ARMS,
};
enum {
    ID = 4016, MAGIC = 0x44465331, /* DFS1 */
    PHASES = 6, VISITS = 2, CELLS = PATHS * PHASES * ARMS, ROWS = VISITS * CELLS,
    IMEM_BODY = DCE_DMEM + 0x1000, BODY_WORDS = 11, DCE_OPERATIONS = 7,
    CLOCK_MASK = 0xffffff, RI_ON = 0x20000, RI_BANK = 0x10000,
    BAD_SETUP = 1, BAD_TAPS = 2, BAD_BANK = 4, BAD_DATA = 8, BAD_CLOCK = 16, BAD_CODE = 32, BAD_TIMING = 64,
    OLD_GPR = 0x6def, DATA_WORD = 0x4f03168a, GUARD_WORD = 0xb22645d7,
};
enum {
    PROGRESS_ID = 4019, PROGRESS_MAGIC = 0x53504331, /* SPC1 */
    PROGRESS_FORWARD = 1, PROGRESS_REVERSE = 2,
    PAIR_FORWARD = 3, PAIR_REVERSE = 4,
    POSITIONS = 5, PROGRESS_PROBES = 1 + 2 * POSITIONS,
    PROGRESS_ARMS = 4 * PROGRESS_PROBES,
    PROGRESS_CELLS = 2 * PHASES * PROGRESS_ARMS,
    PROGRESS_ROWS = VISITS * PROGRESS_CELLS,
    COMPACT_PROBES = 7, COMPACT_ROWS = VISITS * 2 * PHASES * 4 * COMPACT_PROBES,
};

struct plan {
    uint8_t prefix, lead, gap, first, second;
};

static const struct plan plans[ARMS] = {
    [DEP_OR] = {OR_DEP, 0, 0, ALU, ALU},
    [IND_OR] = {OR_IND, 0, 0, ALU, ALU},
    [DEP_SW] = {SW_DEP, 0, 0, ALU, ALU},
    [IND_SW] = {SW_IND, 0, 0, ALU, ALU},
    [LEAD_DEP_OR] = {OR_DEP, 1, 0, ALU, ALU},
    [LEAD_IND_OR] = {OR_IND, 1, 0, ALU, ALU},
    [LEAD_DEP_SW] = {SW_DEP, 1, 0, ALU, ALU},
    [LEAD_IND_SW] = {SW_IND, 1, 0, ALU, ALU},
    [CLOCK_FIRST] = {OR_IND, 0, 0, CLOCK, ALU},
    [STATUS_FIRST] = {OR_IND, 0, 0, STATUS, ALU},
    [CLOCK_SECOND] = {OR_IND, 0, 0, ALU, CLOCK},
    [STATUS_SECOND] = {OR_IND, 0, 0, ALU, STATUS},
    [PAIR] = {OR_IND, 0, 0, CLOCK, CLOCK},
    [PAIR_GAP] = {OR_IND, 0, 1, CLOCK, CLOCK},
    [PAIR_SW] = {SW_DEP, 0, 0, CLOCK, CLOCK},
    [PAIR_SW_GAP] = {SW_DEP, 0, 1, CLOCK, CLOCK},
};

struct row {
    uint32_t visit, path, phase, arm, flags, clocks, stored, guard, sp, status;
    struct dce_sample trace;
};

struct packet {
    uint32_t magic, version, argument, expected, complete, flags, stride, origin;
    uint32_t code, entry[PATHS], data, sp, status, vi, ri, old_gpr, seed, words, elapsed;
    struct row rows[PROGRESS_ROWS];
};

#define REPORT (*(struct packet *)ACCU_SCRATCH(probe_packet))
#define LIVE (*(struct dce_sample *)ACCU_SCRATCH(dcr_work))

_Static_assert(sizeof LIVE == DCE_SAMPLE_BYTES && sizeof REPORT <= ACCU_probe_packet_BYTES &&
               offsetof(struct packet, rows) == 88 && sizeof(struct row) == 168,
               "DFS1 follows the DCE1 caller layout and fits the mailbox");
_Static_assert(sizeof REPORT.rows >= ROWS * sizeof(struct row), "Both fetch-source scopes fit");
_Static_assert(DCE_BODY + BODY_WORDS * 4 <= DCE_IMAGE_BYTES && DCE_DMEM + BODY_WORDS * 4 < DCE_STORE &&
               !(DCE_BODY & 31) && !(DCE_DMEM & 31), "Same cache-line position and disjoint SP destination");

extern const uint32_t dce_image[], dce_body[], dce_call_slot[], dce_store_old[];
extern const uint32_t dce_clock0[], dce_clock1[], dce_status0[], dce_status1[];
extern const uint32_t dfs_seed_old[], dfs_copy_independent[], dfs_store_independent[];

static volatile uint32_t *const destination = (void *)DCE_STORE;
static volatile const uint32_t *const vi = (void *)0xa4400000u;
static volatile const uint32_t *const ri = (void *)0xa4700010u;

static unsigned count_half(const uint32_t stamp[3])
{
    return stamp[1] - stamp[0] - 1;
}

static bool valid_taps(const uint32_t stamp[3], unsigned span)
{
    return count_half(stamp) <= 1 && stamp[2] - stamp[0] == span;
}

/* Count is free-running at half PClock (VR4300 UM §6.3.3).
   The cached triplets recover the CPU clock half at either end. */
static int clocks_between(const uint32_t a[3], unsigned index, const uint32_t b[3], unsigned end)
{
    return 2 * (int)(b[end] - a[index]) + (int)count_half(b) - (int)count_half(a);
}

static unsigned relative_phase(const uint32_t open[3], uint32_t origin)
{
    return (2 * ((open[2] - origin) % 3) + count_half(open)) % PHASES;
}

static int ticks_between(uint32_t a, uint32_t b)
{
    return (b - a) & CLOCK_MASK;
}

static uint32_t operation(unsigned slot, unsigned op)
{
    if (op == CLOCK)
        return *(slot ? dce_clock1 : dce_clock0);
    if (op == STATUS)
        return *(slot ? dce_status1 : dce_status0);
    return dce_body[3 + 2 * slot];
}

static void body_words(uint32_t words[BODY_WORDS], const struct plan *p)
{
    const uint32_t prefix[] = {dce_body[1], *dfs_copy_independent, *dce_store_old, *dfs_store_independent};
    memset(words, 0, BODY_WORDS * sizeof *words);
    words[p->lead] = dce_body[0];
    words[p->lead + 1] = prefix[p->prefix];
    words[p->lead + 2] = dce_body[2];
    words[p->lead + 3] = operation(0, p->first);
    words[p->lead + p->gap + 4] = dce_body[4];
    words[p->lead + p->gap + 5] = operation(1, p->second);
    words[p->lead + p->gap + 6] = dce_body[DCE_OPERATIONS - 1];
    /* The moved NOP is paid for out of the pad. JR and its marker
       stay at the same offsets on all four mappings. */
    words[BODY_WORDS - 2] = dce_body[DCE_OPERATIONS];
    words[BODY_WORDS - 1] = dce_body[DCE_OPERATIONS + 1];
}

static unsigned clock_references(const struct dce_sample *s, uint32_t origin)
{
    const struct dce_ref *const before = &s->ref[0], *const after = &s->ref[1];
    for (unsigned i = 0; i < 2; ++i)
        if (!valid_taps(s->ref[i].open, 4) || !valid_taps(s->ref[i].close, 3) ||
            relative_phase(s->ref[i].open, origin) || s->ref[i].value > CLOCK_MASK)
            return BAD_TAPS;

    /* Use one same-PC, phase-zero cached LW on each side. Neither
       the absolute CLOCK counter nor the Count epoch enters the grade. */
    const int ref_clocks = clocks_between(before->open, 2, after->open, 2);
    const int residual = 3 * ticks_between(before->value, after->value) - 2 * ref_clocks;
    return residual < -6 || residual > 6 ? BAD_CLOCK : 0;
}

static unsigned clock_check(const struct row *r, const struct plan *p, uint32_t origin)
{
    const struct dce_sample *const s = &r->trace;
    const unsigned errors = clock_references(s, origin);
    if (errors)
        return errors;
    const struct dce_ref *const before = &s->ref[0];
    const unsigned ops[] = {p->first, p->second};
    const int ref_window = 2 * clocks_between(before->open, 2, before->close, 0);
    for (unsigned i = 0; i < 2; ++i) {
        if (ops[i] != CLOCK)
            continue;
        /* The raw internal Count halves are unresolved. Require the
           tick projection to intersect the enclosing Count apertures. */
        const int sample = 3 * ticks_between(before->value, s->value[i]);
        const int offset = 2 * (int)count_half(before->open);
        const int open = 4 * (int)(s->count[i + 1] - before->open[2]) - offset;
        const int close = 4 * (int)(s->count[i + 2] - before->open[2]) - offset + 2;
        if (s->value[i] > CLOCK_MASK || sample - 2 > close || sample + ref_window + 2 < open)
            return BAD_CLOCK;
    }
    return 0;
}

static unsigned check_bracket(struct row *r, const struct packet *p)
{
    const struct dce_sample *const s = &r->trace;
    if (!s->done)
        return BAD_BANK;
    if (s->marker != DCE_MARK || (r->sp & 13) != SP_STATUS_HALTED || r->status != p->status)
        return BAD_SETUP;
    if (!valid_taps(s->open, 4) || !valid_taps(s->close, 3) || relative_phase(s->open, p->origin) != r->phase)
        return BAD_TAPS;
    r->clocks = clocks_between(s->open, 2, s->close, 0);
    if (r->clocks > 1024)
        return BAD_TAPS;
    if ((s->ri[0] & (RI_ON | RI_BANK)) != (RI_ON | RI_BANK) || s->ri[0] != s->ri[1] ||
        s->edge[1] - s->edge[0] > 96 || s->open[2] - s->edge[1] < DCE_BANK_SETTLE ||
        s->ref[1].close[2] - s->edge[0] > 2048)
        return BAD_BANK;
    return 0;
}

static unsigned check(struct row *r, const struct packet *p)
{
    const unsigned errors = check_bracket(r, p);
    if (errors)
        return errors;
    const struct dce_sample *const s = &r->trace;
    uint32_t prior = s->open[2];
    for (unsigned i = 0; i < 4; ++i) {
        if (s->count[i] - prior > s->close[0] - prior)
            return BAD_TAPS;
        prior = s->count[i];
    }

    const struct plan *const plan = &plans[r->arm];
    const unsigned ops[] = {plan->first, plan->second};
    /* An immediate SW can observe the Count at an earlier pipeline
       aperture than the caller's eventual readback of the same GPR.
       Keep both. The matched phase grade checks their exact separation. */
    if (r->guard != GUARD_WORD)
        return BAD_DATA;
    if (plan->prefix == SW_DEP) {
        if (r->stored - s->open[2] > s->count[0] - s->open[2])
            return BAD_DATA;
    } else if (r->stored != (plan->prefix == SW_IND ? p->data : p->seed)) {
        return BAD_DATA;
    }
    for (unsigned i = 0; i < 2; ++i)
        if ((ops[i] == ALU && s->value[i]) || (ops[i] == STATUS && s->value[i] != p->status))
            return BAD_DATA;
    return clock_check(r, plan, p->origin);
}

static void measure(struct row *r, const struct packet *p, const uint32_t body[BODY_WORDS])
{
    /* Set the same backing bytes before warming every visit, including
       SP visits. The uncached DRAM call aliases the warmed RDRAM body. */
    accu_install_code((void *)(uintptr_t)p->entry[HOT], body, BODY_WORDS * sizeof *body);
    for (unsigned path = DMEM; path < PATHS; ++path) {
        volatile uint32_t *const local = (void *)(uintptr_t)p->entry[path];
        for (unsigned i = 0; i < BODY_WORDS; ++i)
            local[i] = body[i];
    }
    destination[0] = DATA_WORD;
    destination[1] = GUARD_WORD;
    memset(&LIVE, 0, sizeof LIVE);
    dma_barrier();

    /* The reused leaf warms the instruction and live-data lines before
       the rising BANK anchor and the six DPC-relative call phases. */
    ((void (*)(struct dce_sample *, uintptr_t, uint32_t, unsigned))DCE_CODE)(
        &LIVE, p->entry[r->path], p->origin, r->phase);

    r->trace = LIVE;
    r->stored = destination[0];
    r->guard = destination[1];
    r->sp = *sp_status;
    r->status = dpc[DPC_STATUS];
    const uintptr_t pc = p->entry[r->path == HOT ? UNCACHED : r->path];
    const volatile uint32_t *const observed = (void *)pc;
    for (unsigned i = 0; i < BODY_WORDS; ++i)
        if (observed[i] != body[i])
            r->flags |= BAD_CODE;
}

struct clock_change {
    int8_t elapsed, first, second, ticks;
};

static int projection(const struct row *r, unsigned slot)
{
    const struct dce_sample *const s = &r->trace;
    return 3 * ticks_between(s->ref[0].value, s->value[slot]) -
           2 * clocks_between(s->ref[0].open, 2, s->open, 2);
}

/* Normalize Count, DPC ticks and resolved PClocks to half CPU clocks.
   Keep each mismatch on the affected visit in the raw packet. */
static void exact_time(struct accu_result *result, struct row *r, int actual, int expected)
{
    accu_timing_check(result, actual, expected, expected);
    if (actual != expected)
        r->flags |= BAD_TIMING;
}

static void outer(struct accu_result *result, const struct row *base, struct row *r, int expected)
{
    exact_time(result, r, 2 * ((int)r->clocks - (int)base->clocks), 2 * expected);
}

static int pair_ticks(const struct row *r)
{
    return ticks_between(r->trace.value[0], r->trace.value[1]);
}

static void grade_pair_change(struct accu_result *result, const struct row *base, struct row *r,
                              struct clock_change expected)
{
    outer(result, base, r, expected.elapsed);
    exact_time(result, r, projection(r, 0) - projection(base, 0), expected.first);
    exact_time(result, r, projection(r, 1) - projection(base, 1), expected.second);
    exact_time(result, r, 3 * (pair_ticks(r) - pair_ticks(base)), 3 * expected.ticks);
}

static void score_cell(struct accu_result *result, const struct row *cached, struct row *const r[ARMS])
{
    /* Both cold starting orders repeat these signed comparisons at
       each measured opening. Cached DPC timing repeats every three
       CPU clocks. The stored Count also follows the resolved half. */
    static const uint8_t cached_load[3][3] = {{21, 21, 42}, {22, 21, 44}, {21, 22, 43}};
    static const uint8_t cached_ticks[3] = {15, 16, 16};
    static const int8_t sp_store[PHASES] = {-14, -14, -15, -15, -15, -14};
    static const uint8_t dram_lead[PHASES] = {64, 64, 68, 68, 68, 64};
    static const struct clock_change cached_gap[2][3] = {
        {{0, 0, 3, 1}, {-1, 0, 0, 0}, {-1, 0, 0, 0}},
        {{0, 0, 3, 1}, {0, 0, 3, 1}, {-1, 0, 0, 0}},
    };
    static const struct clock_change cached_store[2][3] = {
        {{6, 12, 12, 0}, {3, 9, 6, -1}, {6, 12, 12, 0}},
        {{6, 12, 12, 0}, {4, 9, 9, 0}, {6, 12, 12, 0}},
    };
    const unsigned path = r[IND_OR]->path, phase = r[IND_OR]->phase, residue = phase % 3;
    const bool hot = path == HOT, dram = path == UNCACHED;
    const int dependency = hot ? 1 : dram ? 3 : 0;
    static const uint16_t dram_vs_cached[3] = {361, 360, 362};
    const int stream = hot ? 0 : dram_vs_cached[residue] - (dram ? 0 : 43);
    const int first = hot ? cached_load[residue][0] : dram ? 24 : 21;
    const int second = hot ? cached_load[residue][1] : first;
    const int pair = hot ? cached_load[residue][2] : 2 * first;

    outer(result, cached, r[IND_OR], stream);
    for (unsigned lead = 0; lead <= 1; ++lead) {
        const unsigned index = 4 * lead;
        outer(result, r[IND_OR + index], r[DEP_OR + index], dependency);
        outer(result, r[IND_SW + index], r[DEP_SW + index], dependency);
        if (lead)
            for (unsigned arm = DEP_OR; arm <= IND_SW; ++arm)
                outer(result, r[arm], r[arm + index], 0);
    }
    const struct dce_sample *const lead = &r[LEAD_IND_OR]->trace, *const plain = &r[IND_OR]->trace;
    const int first_lead = 4 * ((int)(lead->count[0] - lead->open[2]) - (int)(plain->count[0] - plain->open[2]));
    exact_time(result, r[LEAD_IND_OR], first_lead, hot ? (phase & 1 ? 0 : 4) : dram ? dram_lead[phase] : 60);

    static const uint8_t stores[] = {DEP_SW, LEAD_DEP_SW, PAIR_SW, PAIR_SW_GAP};
    for (unsigned i = 0; i < sizeof stores / sizeof *stores; ++i) {
        struct row *const store = r[stores[i]];
        const int offset = hot ? -(int)((phase & 1) == plans[store->arm].lead) : dram ? -17 : sp_store[phase];
        exact_time(result, store, 4 * (int)(store->stored - store->trace.count[0]), 4 * offset);
    }

    outer(result, r[IND_OR], r[CLOCK_FIRST], first);
    outer(result, r[IND_OR], r[STATUS_FIRST], first);
    outer(result, r[IND_OR], r[CLOCK_SECOND], second);
    outer(result, r[IND_OR], r[STATUS_SECOND], second);
    outer(result, r[IND_OR], r[PAIR], pair);
    outer(result, r[DEP_SW], r[PAIR_SW], hot ? cached_load[residue][2] + (residue == 1 ? 2 : 5) : dram ? 45 : 42);
    exact_time(result, r[PAIR], projection(r[PAIR], 0) - projection(r[CLOCK_FIRST], 0), 0);
    exact_time(result, r[PAIR], 3 * pair_ticks(r[PAIR]), 3 * (hot ? cached_ticks[residue] : dram ? 60 : 54));

    const struct clock_change gap = {0, 0, dram ? 66 : 60, dram ? 22 : 20};
    const struct clock_change store = dram ? (struct clock_change){6, 15, 12, -1} :
                                             (struct clock_change){3, 9, 6, -1};
    grade_pair_change(result, r[PAIR], r[PAIR_GAP], hot ? cached_gap[0][residue] : gap);
    grade_pair_change(result, r[PAIR_SW], r[PAIR_SW_GAP], hot ? cached_gap[1][residue] : gap);
    grade_pair_change(result, r[PAIR], r[PAIR_SW], hot ? cached_store[0][residue] : store);
    grade_pair_change(result, r[PAIR_GAP], r[PAIR_SW_GAP], hot ? cached_store[1][residue] : store);
}

static void score(struct accu_result *result, struct packet *p)
{
    for (unsigned visit = 0; visit < VISITS; ++visit) {
        const bool reverse = (visit != 0) != (p->argument == 2);
        for (unsigned phase = 0; phase < PHASES; ++phase) {
            const struct row *cached = NULL;
            for (unsigned path = 0; path < PATHS; ++path) {
                struct row *rows[ARMS];
                for (unsigned arm = 0; arm < ARMS; ++arm) {
                    const unsigned cell = (path * PHASES + phase) * ARMS + arm;
                    rows[arm] = &p->rows[visit * CELLS + (reverse ? CELLS - 1 - cell : cell)];
                }
                if (path == HOT)
                    cached = rows[IND_OR];
                score_cell(result, cached, rows);
                for (unsigned arm = 0; arm < ARMS; ++arm)
                    p->flags |= rows[arm]->flags;
            }
        }
    }
}

#include "rdp_fetch_progression.inc"
#include "rdp_fetch_clock_pair.inc"

static void run_fetch_sources(struct accu_result *result, bool progression)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    if (!accu_probe_claim_rdp_sp_video(result))
        return;

    struct packet *const p = &REPORT;
    const unsigned argument = accu_test_argument();
    const bool pair = progression && argument >= PAIR_FORWARD;
    const bool compact = progression && !argument;
    const uint32_t start = TICKS_READ();
    memset(p, 0, offsetof(struct packet, rows));
    p->magic = progression ? PROGRESS_MAGIC : MAGIC;
    p->version = pair ? 4 : compact ? 5 : 1;
    p->argument = argument;
    p->expected = pair ? CLOCK_PAIR_ROWS : compact ? COMPACT_ROWS + CLOCK_PAIR_CELLS : progression ? PROGRESS_ROWS : ROWS;
    p->stride = sizeof *p->rows;
    p->code = DCE_CODE;
    p->entry[HOT] = DCE_CODE + DCE_BODY;
    p->entry[UNCACHED] = (DCE_CODE + DCE_BODY) | 0x20000000u;
    p->entry[DMEM] = DCE_DMEM;
    p->entry[IMEM] = IMEM_BODY;
    p->data = DCE_STORE;
    p->old_gpr = progression ? 0 : OLD_GPR;
    p->seed = DATA_WORD;
    p->words = BODY_WORDS;
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    if (!accu_probe_quiet_ntsc_video() || !accu_guard_rcp_origin(&p->origin) || accu_refresh_devices_busy()) {
        p->flags = BAD_SETUP;
        goto finish;
    }
    p->sp = *sp_status;
    p->status = dpc[DPC_STATUS];
    p->vi = vi[0];
    p->ri = ri[0];
    if (p->vi || !(p->ri & RI_ON) || (p->sp & 13) != SP_STATUS_HALTED) {
        p->flags = BAD_SETUP;
        goto finish;
    }
    accu_install_code((void *)DCE_CODE, dce_image, DCE_IMAGE_BYTES);
    /* Patch the new scope's copy in place. The original DCE1 delay slot
       remains a NOP. The same prior GPR value reaches every new visit. */
    if (!progression) {
        const uint32_t call_slot = DCE_CODE + 4 * (dce_call_slot - dce_image);
        accu_install_code((void *)(uintptr_t)call_slot, dfs_seed_old, sizeof *dfs_seed_old);
    }

    if (pair) {
        collect_clock_pairs(p, VISITS);
    } else if (progression) {
        collect_progression(p);
        if (compact)
            collect_clock_pairs(p, 1);
    } else {
        for (unsigned visit = 0; visit < VISITS; ++visit) {
            const bool reverse = (visit != 0) != (argument == 2);
            for (unsigned i = 0; i < CELLS; ++i) {
                const unsigned cell = reverse ? CELLS - i - 1 : i;
                struct row *const r = &p->rows[p->complete++];
                *r = (struct row){.visit = visit, .path = cell / (PHASES * ARMS),
                                  .phase = cell / ARMS % PHASES, .arm = cell % ARMS};
                uint32_t body[BODY_WORDS];
                body_words(body, &plans[r->arm]);
                measure(r, p, body);
                r->flags |= check(r, p);
                p->flags |= r->flags;
            }
        }
    }
    if (accu_refresh_devices_busy() || vi[0])
        p->flags |= BAD_SETUP;

finish:
    p->elapsed = TICKS_READ() - start;
    accu_exact(result, p->flags, 0);
    if (!p->flags && p->complete == p->expected) {
        if (pair)
            score_clock_pairs(result, p, 0);
        else if (progression) {
            score_progression(result, p, compact ? COMPACT_ROWS : p->complete);
            if (compact)
                score_clock_pairs(result, p, COMPACT_ROWS);
        }
        else
            score(result, p);
    }
    accu_probe_capture(progression ? PROGRESS_ID : ID, p, offsetof(struct packet, rows) + p->complete * sizeof *p->rows);
}

static void fetch_sources(struct accu_result *result)
{
    run_fetch_sources(result, false);
}

static void store_progression(struct accu_result *result)
{
    run_fetch_sources(result, true);
}

static const struct accu_parameter_range ranges[] = {{1, 2, 1, "Fetch sources in reciprocal order"}};
static const struct accu_parameters parameters = {.ranges = ranges, .range_count = 1};
const struct accu_test_meta accu_meta_4016 = {.parameters = &parameters};

static const struct accu_parameter_range progress_ranges[] = {
    {PROGRESS_FORWARD, PROGRESS_REVERSE, 1, "SP store progression in reciprocal order"},
    {PAIR_FORWARD, PAIR_REVERSE, 1, "SP store and independent CLOCK pairs in reciprocal order"},
};
static const struct accu_parameters progress_parameters = {.ranges = progress_ranges, .range_count = 2};
const struct accu_test_meta accu_meta_4019 = {.parameters = &progress_parameters};

ACCU_TEST_TABLE(accu_rdp_fetch_sources_tests) = {
    ACCU_ON_DEMAND(ID, "rdp.dpc-clock-fetch-sources (half CPU clocks)", fetch_sources,
                   .flags = ACCU_TEST_RCP_PHASE_ENTRY | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_4016),
    {PROGRESS_ID, "sp.store-clock-progression (half CPU clocks)", store_progression,
     .flags = ACCU_TEST_RCP_PHASE_ENTRY | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_4019},
    {0},
};
