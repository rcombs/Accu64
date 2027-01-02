#include "sp_local_resident_layout.h"

/* Keep CPU instruction fetch in warmed RDRAM while only the data
   operations visit SP memory. The RSP intervention has no GPR writes. */
enum { RSL_NONE, RSL_LOAD, RSL_USE, RSL_MODES };
enum {
    RSL_HALTED_ID = 4149, RSL_RUNNING_ID = 4150, RSL_MAGIC = 0x52534c31,
    RSL_ROW_GROUP = 2 * RSL_MODES * PHASES,
    RSL_ROWS = 2 * 2 * 2 * RSL_ROW_GROUP,
    RSL_STORED = (RSL_STORED_HI << 16) | RSL_STORED_LO,
    RSL_MARKER_SEED = 0x3d0c7258,
};

struct rsl_case { unsigned bank, source, gap, store, mode, phase; };
struct rsl_row {
    struct snl_observation sample;
    uint32_t lo, hi, ri, end, cell, clocks, flags, sp_status;
    uint32_t words[2][4];
};
struct rsl_packet {
    uint32_t magic, version, profile, running, count, expected, flags, origin, elapsed, code;
    struct snl_state before, after, restored;
    uint32_t horizontal[2], release[2], launch_status, marker, stop[2];
    struct rsl_row rows[RSL_ROWS];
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

#define RSL_PACKET (*(struct rsl_packet *)ACCU_SCRATCH(probe_packet))
_Static_assert(offsetof(struct rsl_row, lo) == STP_OBS_LO && offsetof(struct rsl_row, end) == STP_OBS_END &&
               sizeof(struct rsl_row) == 100 && offsetof(struct rsl_packet, rows) == 156 &&
               sizeof RSL_PACKET <= ACCU_probe_packet_BYTES &&
               RSL_RSP_ENTRY + RSL_RSP_BYTES < SCT_CHAIN_OFFSET &&
               RSL_RSP_MARKER + 4 < SCT_CHAIN_OFFSET &&
               CACHED_TARGET_OFFSET + RSL_CPU_BYTES <= ACCU_PROBE_PACKET_OFFSET,
               "RSL1 shared sampler and fixed code, data and trace placement");

static volatile uint32_t *rsl_words(unsigned bank)
{
    return (void *)(DMEM + bank * (IMEM - DMEM) + SCT_CHAIN_OFFSET);
}

static struct rsl_case rsl_describe(unsigned cell, bool running)
{
    const unsigned pair = cell / RSL_ROW_GROUP / (running ? 1 : 2);
    return (struct rsl_case){
        .bank = pair / 2, .source = pair % 2, .gap = !running && (cell / RSL_ROW_GROUP & 1),
        .store = cell / (RSL_MODES * PHASES) % 2, .mode = cell / PHASES % RSL_MODES, .phase = cell % PHASES,
    };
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
    uint32_t image[RSL_CPU_BYTES / 4];
    memcpy(image, rsl_cpu, sizeof image);
    uint32_t *const slots = image + (rsl_slots - rsl_cpu);
    if (c.store)
        slots[1 - c.gap] = rsl_stores[c.bank];
    if (c.mode != RSL_NONE)
        slots[2] = rsl_loads[c.source];
    if (c.mode == RSL_USE)
        slots[3] = *rsl_dependent;
    accu_install_code((void *)(uintptr_t)p->code, image, sizeof image);
}

static void rsl_visit(struct rsl_packet *p, unsigned cell)
{
    const struct rsl_case c = rsl_describe(cell, p->running);
    struct rsl_row *const r = &p->rows[p->count++];
    r->cell = cell;
    for (unsigned bank = 0; bank < 2; ++bank)
        for (unsigned i = 0; i < 4; ++i)
            rsl_words(bank)[i] = rsl_seed[bank][i];
    dma_barrier();
    /* SCT1 fills both instruction spans before the rising BANK poll.
       No stack or logging access falls inside the Count triplets. */
    const struct snl_plan plan = {
        .target = p->code, .data = (uintptr_t)rsl_words(0), .seed = rsl_seed[c.source][2],
        .origin = p->origin, .phase = c.phase, .span = RSL_CPU_BYTES, .sample = &r->sample,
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
    if (c.mode == RSL_NONE)
        return 18;
    const unsigned residue = c.phase % 3;
    const int base = c.store ? with_store[c.bank][c.gap][residue] : 45 + (residue == 0);
    return base + (c.mode == RSL_USE);
}

static void rsl_grade(struct accu_result *result, const struct rsl_packet *p)
{
    accu_exact(result, p->flags, 0);
    if (!p->flags)
        for (unsigned i = 0; i < p->count; ++i) {
            const struct rsl_row *const r = &p->rows[i];
            const int expected = rsl_expected(rsl_describe(r->cell, p->running));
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
    const unsigned visits = running ? RSL_ROWS / 2 : RSL_ROWS;
    accu_probe_clear_buffers(p, offsetof(struct rsl_packet, rows) + visits * sizeof *p->rows);
    p->magic = RSL_MAGIC;
    p->version = 1;
    p->expected = visits;
    p->running = running;
    p->profile = accu_test_argument();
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
                const unsigned cell = p->profile == ACCU_RECIPROCAL_REVERSE ? visits - 1 - i : i;
                if (i % PHASES == 0)
                    rsl_install(p, rsl_describe(cell, running));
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
static const struct accu_parameters rsl_parameters = {
    .ranges = rsl_ranges, .range_count = sizeof rsl_ranges / sizeof *rsl_ranges,
};
const struct accu_test_meta accu_meta_4149 = {.parameters = &rsl_parameters};
const struct accu_test_meta accu_meta_4150 = {.parameters = &rsl_parameters};
