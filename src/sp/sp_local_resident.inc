#include "sp_local_resident_layout.h"

/* Keep CPU instruction fetch in warmed RDRAM while only the data
   operations visit SP memory. The RSP intervention has no GPR writes. */
enum { RSL_NONE, RSL_LOAD, RSL_USE, RSL_MODES };
enum {
    RSL_HALTED_ID = 4149, RSL_RUNNING_ID = 4150, RSL_MAGIC = 0x52534c31,
    RSL_ROW_GROUP = 2 * RSL_MODES * PHASES,
    RSL_ROWS = 2 * 2 * 2 * RSL_ROW_GROUP,
    RSL_DISTANCE_FORWARD = 3, RSL_DISTANCE_REVERSE, RSL_ALU_FORWARD, RSL_ALU_REVERSE,
    RSL_DISTANCES = 13, RSL_DISTANCE_ROWS = 2 * RSL_DISTANCES * RSL_ROW_GROUP,
    RSL_STORED = (RSL_STORED_HI << 16) | RSL_STORED_LO,
    RSL_MARKER_SEED = 0x3d0c7258,
};
static const uint8_t rsl_edge_gaps[2][2] = {{5, 6}, {9, 10}};
static const uint8_t rsl_alu_gaps[] = {1, 2, 5, 6};
static const uint8_t rsl_compact_alu[] = {1, 6};
enum {
    RSL_EDGE_ROWS = 4 * RSL_ROW_GROUP, RSL_COMPACT_ALU_ROWS = sizeof rsl_compact_alu * RSL_ROW_GROUP,
    RSL_ALU_ROWS = 2 * sizeof rsl_alu_gaps * RSL_ROW_GROUP, RSL_ALU_STALL = 4,
};

struct rsl_case { unsigned bank, source, gap, store, mode, phase; bool recovery, alu; };
struct rsl_row {
    struct snl_observation sample;
    uint32_t lo, hi, ri, end, cell, clocks, flags, sp_status;
    uint32_t words[2][4];
};
struct rsl_packet {
    uint32_t magic, version, profile, running, count, expected, flags, origin, elapsed, code;
    struct snl_state before, after, restored;
    uint32_t horizontal[2], release[2], launch_status, marker, stop[2];
    struct rsl_row rows[RSL_DISTANCE_ROWS];
};
struct rsl_saved {
    struct snl_state state;
    uint32_t mask, dma[2], video[14], words[2][4], code[RSL_RSP_BYTES / 4], marker[3];
};

static struct rsl_saved rsl_saved;
static volatile uint32_t *const rsl_sp = (void *)0xa4040000u;
static volatile uint32_t *const rsl_pc = (void *)0xa4080000u;
static volatile uint32_t *const rsl_rsp_code = (void *)(IMEM + RSL_RSP_ENTRY);
static volatile uint32_t *const rsl_rsp_marker = (void *)(DMEM + RSL_RSP_MARKER);
static const uint32_t rsl_seed[2][4] = {
    {GUARD, 0x49c48129, 0x293c65be, ~GUARD},
    {GUARD, 0x4ad12376, 0xec54b032, ~GUARD},
};
extern const uint32_t rsl_cpu[], rsl_slots[], rsl_stores[], rsl_loads[], rsl_dependent[], rsl_rsp[];
extern const uint32_t rsl_recovery_cpu[], rsl_recovery_slots[];
extern const uint32_t rsl_arithmetic[];

#define RSL_PACKET (*(struct rsl_packet *)ACCU_SCRATCH(probe_packet))
_Static_assert(offsetof(struct rsl_row, lo) == STP_OBS_LO && offsetof(struct rsl_row, end) == STP_OBS_END &&
               sizeof(struct rsl_row) == 100 && offsetof(struct rsl_packet, rows) == 156 &&
               sizeof RSL_PACKET <= ACCU_probe_packet_BYTES &&
               RSL_RSP_ENTRY + RSL_RSP_BYTES < SCT_CHAIN_OFFSET &&
               RSL_RSP_MARKER + 4 < SCT_CHAIN_OFFSET &&
               SCT_CODE_OFFSET + SCT_RUNNER_BYTES <= CACHED_TARGET_OFFSET - RSL_RECOVERY_PREFIX &&
               CACHED_TARGET_OFFSET + RSL_CPU_BYTES <= ACCU_PROBE_PACKET_OFFSET,
               "RSL1 shared sampler and fixed code, data and trace placement");

static volatile uint32_t *rsl_words(unsigned bank)
{
    return (void *)(DMEM + bank * (IMEM - DMEM) + SCT_CHAIN_OFFSET);
}

static struct rsl_case rsl_describe(unsigned cell, const struct rsl_packet *p)
{
    const unsigned group = cell / RSL_ROW_GROUP;
    const unsigned pair = group / (p->running ? 1 : 2);
    struct rsl_case c = {
        .bank = pair / 2, .source = pair % 2, .gap = !p->running && (group & 1),
        .store = cell / (RSL_MODES * PHASES) % 2, .mode = cell / PHASES % RSL_MODES, .phase = cell % PHASES,
    };
    if (!p->running && !p->profile && cell >= RSL_ROWS) {
        const unsigned edge = group - RSL_ROWS / RSL_ROW_GROUP;
        c.recovery = true;
        c.alu = cell >= RSL_ROWS + RSL_EDGE_ROWS;
        c.bank = c.alu ? edge - 4 : edge / 2;
        c.gap = c.alu ? rsl_compact_alu[c.bank] : rsl_edge_gaps[c.bank][edge % 2];
        c.source = 0;
    } else if (p->profile >= RSL_ALU_FORWARD) {
        c.recovery = c.alu = true;
        c.bank = group / sizeof rsl_alu_gaps;
        c.gap = rsl_alu_gaps[group % sizeof rsl_alu_gaps];
        c.source = 0;
    } else if (p->profile >= RSL_DISTANCE_FORWARD) {
        c.recovery = true;
        c.bank = group / RSL_DISTANCES;
        c.gap = group % RSL_DISTANCES;
        c.source = 0;
    }
    return c;
}

static void rsl_save(struct snl_state state, uint32_t mask, bool running)
{
    rsl_saved.state = state;
    rsl_saved.mask = mask;
    rsl_saved.dma[0] = sp[0];
    rsl_saved.dma[1] = sp[1];
    for (unsigned i = 0; i < 14; ++i)
        if (i != 4)
            rsl_saved.video[i] = vi[i];
    for (unsigned bank = 0; bank < 2; ++bank)
        for (unsigned i = 0; i < 4; ++i)
            rsl_saved.words[bank][i] = rsl_words(bank)[i];
    if (running) {
        for (unsigned i = 0; i < RSL_RSP_BYTES / 4; ++i)
            rsl_saved.code[i] = rsl_rsp_code[i];
        for (int i = -1; i <= 1; ++i)
            rsl_saved.marker[i + 1] = rsl_rsp_marker[i];
    }
}

static void rsl_start_loop(struct rsl_packet *p)
{
    for (unsigned i = 0; i < RSL_RSP_BYTES / 4; ++i)
        rsl_rsp_code[i] = rsl_rsp[i];
    rsl_rsp_marker[-1] = GUARD;
    rsl_rsp_marker[0] = RSL_MARKER_SEED;
    rsl_rsp_marker[1] = ~GUARD;
    *rsl_pc = RSL_RSP_ENTRY;
    dma_barrier();
    p->release[0] = TICKS_READ();
    rsl_sp[4] = SP_WSTATUS_CLEAR_HALT;
    p->release[1] = TICKS_READ();
    do {
        p->marker = *rsl_rsp_marker;
    } while (p->marker && TICKS_READ() - p->release[1] < TICKS_FROM_MS(2));
    p->launch_status = sp[4];
    if (p->marker || (p->launch_status & 0xf))
        p->flags |= BAD_DEVICE;
}

static void rsl_stop_loop(struct rsl_packet *p)
{
    p->stop[0] = TICKS_READ();
    rsl_sp[4] = SP_WSTATUS_SET_HALT;
    while (!(sp[4] & 1) && TICKS_READ() - p->stop[0] < TICKS_FROM_MS(2)) {}
    p->stop[1] = TICKS_READ();
    if (*rsl_rsp_marker || rsl_rsp_marker[-1] != GUARD || rsl_rsp_marker[1] != ~GUARD)
        p->flags |= BAD_DATA;
    for (unsigned i = 0; i < RSL_RSP_BYTES / 4; ++i)
        if (rsl_rsp_code[i] != rsl_rsp[i])
            p->flags |= BAD_IMAGE;
}

static void rsl_install(const struct rsl_packet *p, struct rsl_case c)
{
    uint32_t image[RSL_RECOVERY_BYTES / 4];
    const unsigned bytes = c.recovery ? RSL_RECOVERY_BYTES : RSL_CPU_BYTES;
    const uint32_t *const body = c.recovery ? rsl_recovery_cpu : rsl_cpu;
    memcpy(image, body, bytes);
    uint32_t *const slots = image + ((c.recovery ? rsl_recovery_slots : rsl_slots) - body);
    if (c.store)
        slots[1 - (int)c.gap] = rsl_stores[c.bank];
    /* On the arithmetic arm MULTU starts one slot ahead of the SW (or
       sham). Its result is used by MFLO one slot after the SW. */
    if (c.alu) {
        slots[-(int)c.gap] = rsl_arithmetic[0];
        slots[2 - (int)c.gap] = rsl_arithmetic[1];
    }
    if (c.mode != RSL_NONE)
        slots[2] = rsl_loads[c.source];
    if (c.mode == RSL_USE)
        slots[3] = *rsl_dependent;
    accu_install_code((void *)(uintptr_t)(p->code - (c.recovery ? RSL_RECOVERY_PREFIX : 0)), image, bytes);
}

static void rsl_visit(struct rsl_packet *p, unsigned cell)
{
    const struct rsl_case c = rsl_describe(cell, p);
    struct rsl_row *const r = &p->rows[p->count++];
    r->cell = cell;
    for (unsigned bank = 0; bank < 2; ++bank)
        for (unsigned i = 0; i < 4; ++i)
            rsl_words(bank)[i] = rsl_seed[bank][i];
    dma_barrier();
    /* SCT1 fills both instruction spans before the rising BANK poll.
       No stack or logging access falls inside the Count triplets. */
    const struct snl_plan plan = {
        .target = p->code - (c.recovery ? RSL_RECOVERY_PREFIX : 0),
        .data = (uintptr_t)rsl_words(0), .seed = rsl_seed[c.source][2],
        .origin = p->origin, .phase = c.phase, .span = c.recovery ? RSL_RECOVERY_BYTES : RSL_CPU_BYTES,
        .sample = &r->sample,
    };
    stp_call(&plan, (uintptr_t)accu_scratch + SCT_CODE_OFFSET);
    r->sp_status = sp[4];
    r->flags = snl_check_phase(&plan, &r->clocks);
    if (r->end - r->sample.edge[0] >= STP_REFRESH_LIMIT ||
        r->ri != (p->before.ri | RI_BANK))
        r->flags |= BAD_PHASE;
    if ((r->sp_status & 0xf) != !p->running)
        r->flags |= BAD_DEVICE;
    if (r->sample.value != RSL_SIGNATURE)
        r->flags |= BAD_RESULT;
    if (c.alu && (r->hi != 0x2a5d5bb6 || r->lo != 0x877f0e91))
        r->flags |= BAD_RESULT;
    for (unsigned bank = 0; bank < 2; ++bank)
        for (unsigned i = 0; i < 4; ++i) {
            const uint32_t value = rsl_words(bank)[i];
            r->words[bank][i] = value;
            const uint32_t expected = c.store && bank == c.bank && i == 1 ? RSL_STORED : rsl_seed[bank][i];
            if (value != expected)
                r->flags |= BAD_DATA;
        }
    p->flags |= r->flags;
}

static int rsl_expected(struct rsl_case c)
{
    /* With resident code the isolated SW fits under the closing
       bracket. A following LW exposes the turn. Neither its target
       bank nor the disjoint RSP loop changes the calibrated clocks.
       The dependent XOR costs one CPU clock throughout. See VR4300
       UM §4.6.5 for the load-result interlock. */
    static const uint8_t with_store[2][2][3] = {
        {{50, 51, 51}, {50, 49, 50}}, /* DMEM SW, gaps zero and one. */
        {{55, 55, 56}, {55, 54, 54}}, /* IMEM SW, gaps zero and one. */
    };
    static const uint8_t recovery[2][RSL_DISTANCES][3] = {
        {{4, 6, 6}, {4, 4, 5}, {3, 4, 3}, {1, 3, 3}, {1, 1, 2}, {0, 1, 0}},
        {{9, 10, 11}, {9, 9, 9}, {7, 9, 8}, {6, 7, 8}, {6, 6, 6},
         {4, 6, 5}, {3, 4, 5}, {3, 3, 3}, {1, 3, 2}, {0, 1, 2}},
    };
    /* The no-load controls measure four additional MFLO clocks. Those
       clocks change the read's residue. Recovery matches the original
       number of intervening slots at that residue. */
    const unsigned stall = c.alu ? RSL_ALU_STALL : 0;
    const int prefix = (c.recovery ? RSL_RECOVERY_PREFIX / 4 : 0) + stall;
    if (c.mode == RSL_NONE)
        return 18 + prefix;
    const unsigned residue = (c.phase + stall) % 3;
    const int quiet = 45 + (residue == 0);
    const int base = !c.store ? quiet : c.recovery ? quiet + recovery[c.bank][c.gap][residue] :
                    with_store[c.bank][c.gap][residue];
    return base + prefix + (c.mode == RSL_USE);
}

static bool rsl_reverse(unsigned profile)
{
    return profile == ACCU_RECIPROCAL_REVERSE || profile == RSL_DISTANCE_REVERSE || profile == RSL_ALU_REVERSE;
}

static const struct rsl_row *rsl_row_at(const struct rsl_packet *p, unsigned cell)
{
    return &p->rows[rsl_reverse(p->profile) ? p->count - 1 - cell : cell];
}

static unsigned rsl_match_openings(const struct rsl_packet *p)
{
    /* Intersect BANK age intervals for each phase across both store
       treatments and all three load/use treatments. */
    const unsigned first = p->profile ? 0 : RSL_ROWS;
    for (unsigned group = first; group < p->count; group += RSL_ROW_GROUP)
        for (unsigned phase = 0; phase < PHASES; ++phase) {
            uint32_t lower = 0, upper = UINT32_MAX;
            for (unsigned cell = group + phase; cell < group + RSL_ROW_GROUP; cell += PHASES) {
                const struct snl_observation *const m = &rsl_row_at(p, cell)->sample;
                const uint32_t lo = m->stamp[2] - m->edge[1], hi = m->stamp[2] - m->edge[0];
                if (lo > lower)
                    lower = lo;
                if (hi < upper)
                    upper = hi;
            }
            if (lower > upper)
                return BAD_PHASE;
        }
    return 0;
}

static void rsl_grade(struct accu_result *result, const struct rsl_packet *p)
{
    unsigned flags = p->flags;
    if (!flags && p->version == 2)
        flags = rsl_match_openings(p);
    accu_exact(result, flags, 0);
    if (flags)
        return;
    if (p->version == 2) {
        const unsigned first = p->profile ? 0 : RSL_ROWS;
        for (unsigned group = first; group < p->count; group += RSL_ROW_GROUP)
            for (unsigned phase = 0; phase < PHASES; ++phase) {
                int clocks[2 * RSL_MODES];
                for (unsigned i = 0; i < 2 * RSL_MODES; ++i)
                    clocks[i] = rsl_row_at(p, group + phase + i * PHASES)->clocks;
                struct rsl_case c = rsl_describe(group + phase, p);
                c.mode = RSL_LOAD;
                const int quiet = rsl_expected(c);
                c.store = 1;
                const int extra = rsl_expected(c) - quiet;
                const int store_by_lw = (clocks[RSL_MODES + RSL_LOAD] - clocks[RSL_MODES + RSL_NONE]) -
                                        (clocks[RSL_LOAD] - clocks[RSL_NONE]);
                const int store_by_use = (clocks[RSL_MODES + RSL_USE] - clocks[RSL_MODES + RSL_LOAD]) -
                                         (clocks[RSL_USE] - clocks[RSL_LOAD]);
                accu_timing_check(result, store_by_lw, extra, extra);
                accu_timing_check(result, store_by_use, 0, 0);
            }
    }
    for (unsigned i = 0; i < p->count; ++i) {
        const struct rsl_row *const r = &p->rows[i];
        const int expected = rsl_expected(rsl_describe(r->cell, p));
        accu_timing_check(result, r->clocks, expected, expected);
    }
}

static void rsl_capture(struct accu_result *result)
{
    struct rsl_packet *const p = &RSL_PACKET;
    p->restored = snl_state();
    const struct snl_state a = p->restored, b = rsl_saved.state;
    bool restored = a.status == b.status && a.pc == b.pc && a.interrupt == b.interrupt &&
        a.full == b.full && a.busy == b.busy && !((a.ri ^ b.ri) & ~RI_BANK) &&
        mi[1] == rsl_saved.mask && sp[0] == rsl_saved.dma[0] && sp[1] == rsl_saved.dma[1];
    for (unsigned i = 0; i < 14; ++i)
        if (i != 4)
            restored &= vi[i] == rsl_saved.video[i];
    for (unsigned bank = 0; bank < 2; ++bank)
        for (unsigned i = 0; i < 4; ++i)
            restored &= rsl_words(bank)[i] == rsl_saved.words[bank][i];
    if (p->running) {
        for (unsigned i = 0; i < RSL_RSP_BYTES / 4; ++i)
            restored &= rsl_rsp_code[i] == rsl_saved.code[i];
        for (int i = -1; i <= 1; ++i)
            restored &= rsl_rsp_marker[i] == rsl_saved.marker[i + 1];
    }
    if (!restored)
        p->flags |= BAD_DEVICE;
    if (p->count != p->expected)
        p->flags |= BAD_PHASE;
    accu_probe_capture(p->running ? RSL_RUNNING_ID : RSL_HALTED_ID, p, offsetof(struct rsl_packet, rows)
                       + p->count * sizeof *p->rows);
    if (result->kind != ACCU_FAULT)
        rsl_grade(result, p);
}

static void rsl_test(struct accu_result *result, bool running)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    const struct snl_state state = snl_state();
    const uint32_t mask = mi[1];
    if (!accu_probe_claim_sp_video(result))
        return;
    rsl_save(state, mask, running);
    struct rsl_packet *const p = &RSL_PACKET;
    const unsigned profile = accu_test_argument();
    const bool distance = !running && (!profile || profile >= RSL_DISTANCE_FORWARD);
    const unsigned visits = running ? RSL_ROWS / 2 : profile >= RSL_ALU_FORWARD ? RSL_ALU_ROWS :
                            profile >= RSL_DISTANCE_FORWARD ? RSL_DISTANCE_ROWS :
                            RSL_ROWS + (!profile ? RSL_EDGE_ROWS + RSL_COMPACT_ALU_ROWS : 0);
    accu_probe_clear_buffers(p, offsetof(struct rsl_packet, rows) + visits * sizeof *p->rows);
    p->magic = RSL_MAGIC;
    p->version = distance ? 2 : 1;
    p->expected = visits;
    p->running = running;
    p->profile = profile;
    p->code = (uintptr_t)accu_scratch + CACHED_TARGET_OFFSET;
    p->elapsed = TICKS_READ();
    accu_after_cleanup(rsl_capture);
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    if (!accu_probe_quiet_ntsc_video())
        p->flags |= BAD_DEVICE;
    p->before = snl_state();
    p->horizontal[0] = vi[7];
    p->horizontal[1] = vi[8];
    if (!quiet(p->before) || (p->before.ri & ~RI_BANK) != 0x007e3634 ||
        p->horizontal[0] != 3093 || p->horizontal[1] != 0x0c150c15 || vi[9] || vi[10] != 0x03ff0000)
        p->flags |= BAD_DEVICE;
    if (!accu_guard_rcp_origin(&p->origin))
        p->flags |= BAD_PHASE;
    if (!p->flags) {
        accu_install_code(accu_scratch + SCT_CODE_OFFSET, sp_cpu_clock, SCT_RUNNER_BYTES);
        if (running)
            rsl_start_loop(p);
        if (!p->flags)
            for (unsigned i = 0; i < visits; ++i) {
                const unsigned cell = rsl_reverse(profile) ? visits - 1 - i : i;
                if (i % PHASES == 0)
                    rsl_install(p, rsl_describe(cell, p));
                rsl_visit(p, cell);
            }
        if (running)
            rsl_stop_loop(p);
    }
    p->after = snl_state();
    if (!quiet(p->after) || vi[7] != p->horizontal[0] || vi[8] != p->horizontal[1] ||
        vi[9] || vi[10] != 0x03ff0000)
        p->flags |= BAD_DEVICE;
    p->elapsed = TICKS_READ() - p->elapsed;
}

static void rsl_halted(struct accu_result *result) { rsl_test(result, false); }
static void rsl_running(struct accu_result *result) { rsl_test(result, true); }

static const struct accu_parameter_range rsl_ranges[] = {
    {ACCU_RECIPROCAL_FORWARD, ACCU_RECIPROCAL_REVERSE, 1, "Resident CPU SW and LW in reciprocal orders"},
};
static const struct accu_parameter_range rsl_distance_ranges[] = {
    {ACCU_RECIPROCAL_FORWARD, ACCU_RECIPROCAL_REVERSE, 1, "Original resident SW and LW in reciprocal orders"},
    {RSL_DISTANCE_FORWARD, RSL_DISTANCE_REVERSE, 1, "Halted resident recovery distance in reciprocal orders"},
    {RSL_ALU_FORWARD, RSL_ALU_REVERSE, 1, "Halted resident arithmetic interlock controls in reciprocal orders"},
};
static const struct accu_parameters rsl_parameters = {
    .ranges = rsl_ranges, .range_count = sizeof rsl_ranges / sizeof *rsl_ranges,
};
static const struct accu_parameters rsl_distance_parameters = {
    .ranges = rsl_distance_ranges, .range_count = sizeof rsl_distance_ranges / sizeof *rsl_distance_ranges,
};
const struct accu_test_meta accu_meta_4149 = {.parameters = &rsl_distance_parameters};
const struct accu_test_meta accu_meta_4150 = {.parameters = &rsl_parameters};
