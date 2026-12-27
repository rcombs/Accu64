#include "cbus_acceptance_layout.h"
#include "cpu/count_phase.h"
#include "fault.h"
#include "probe_capture.h"
#include "probe_devices.h"
#include "rdp/rdp_test.h"
#include "refresh.h"
#include "scratch_code.h"
#include "test_policy.h"

#include <rdk.h>
#include <stddef.h>
#include <string.h>

enum { SP_DP, DP_SP, SP_SP, SP_READ, ROUTES };
enum { TAP_NONE, TAP_SP, TAP_DP };
enum { PROBE_NONE, PROBE_SP, PROBE_DP, PROBE_MI, PROBE_DONOR, PROBES };
enum {
    ID = 4022, MAGIC = 0x43424131, /* CBA1 */
    FORWARD = 1, REVERSE = 2, PHASES = 6, MAX_ROWS = 1980,
    CPU = 1, RSP = 2, BOTH = 3, DONOR = 4,
    CMD_DP = 0, CMD_SP, CMD_READ, CMD_DONOR,
    BAD_SETUP = 1, BAD_CLOCK = 2, BAD_STATE = 4, BAD_DATA = 8,
    BAD_CODE = 16, BAD_TIMING = 32, BAD_SPACE = 64, BAD_VISIBILITY = 128,
    OLD = 0x1b6400, NEXT = OLD + 8, GUARD = 0xf2a14b8c,
    FREEZE = 2, SET_FREEZE = 8, CLEAR_FREEZE = 4,
    BANK = 0x10000, REFRESH = 0x20000,
    STAGE_SP = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_BROKE | SP_WSTATUS_CLEAR_INTR |
               SP_WSTATUS_CLEAR_SSTEP | SP_WSTATUS_SET_INTR_BREAK |
               SP_WSTATUS_CLEAR_SIG0 | SP_WSTATUS_CLEAR_SIG1,
};

struct clock {
    uint32_t bank[2], ri, release[3], released, offer[3], reply[6], value, irq[2];
};

struct live {
    struct clock clock;
    uint32_t origin, phase, delay, lag, dest, word, source;
    _Alignas(16) uint64_t save[8];
};

struct visit {
    uint8_t route, phase, delay, clients, tap, slot, probe, lag;
};

struct row {
    struct visit visit;
    uint32_t flags;
    struct clock clock;
    uint32_t sp, dp, start, end, current, mi, observed, returned, donor, final_ri;
};

struct packet {
    uint32_t magic, version, profile, complete, expected, flags, stride, origin;
    uint32_t code, release, offer, reply, rsp_entry, rsp_offer, old, next, elapsed, vi;
    struct row rows[MAX_ROWS];
};

enum { ACCU_cba_code_OFFSET = ACCU_refresh_field_code_OFFSET, ACCU_cba_code_BYTES = 0x800 };
ACCU_SCRATCH_CHECK(cba_code, 0x800, 32);
ACCU_SCRATCH_BEFORE(cba_code, cop1_zero_live);
_Static_assert(ACCU_SCRATCH_BASE + ACCU_cba_code_OFFSET == CBA_CODE &&
               offsetof(struct clock, release) == CBA_RELEASE && offsetof(struct clock, offer) == CBA_OFFER &&
               offsetof(struct clock, reply) == CBA_REPLY && offsetof(struct clock, irq) == CBA_IRQ &&
               offsetof(struct live, origin) == CBA_ORIGIN && offsetof(struct live, source) == CBA_SOURCE &&
               offsetof(struct live, save) == CBA_SAVE && sizeof(struct live) <= ACCU_cop1_zero_live_BYTES &&
               offsetof(struct packet, rows) == 72 && sizeof(struct row) == 128 &&
               sizeof(struct packet) <= ACCU_probe_packet_BYTES, "CBA1 worker and packet layout");

#define REPORT (*(struct packet *)ACCU_SCRATCH(probe_packet))
#define LIVE (*(struct live *)ACCU_SCRATCH(cop1_zero_live))

static volatile uint32_t *const imem = (void *)(0xa4001000u + CBA_IMEM);
static volatile uint32_t *const dmem = (void *)0xa4000000u, *const pc = (void *)0xa4080000u;
static volatile uint32_t *const mi_mask = (void *)0xa430000cu;
static volatile const uint32_t *const ri = (void *)0xa4700010u, *const vi = (void *)0xa4400000u;
static volatile uint32_t *const empty = (void *)(0xa0000000u + OLD);
static const uintptr_t probes[PROBES] = {0, 0xa4040010u, 0xa4100004u, 0xa4300004u, 0xa4000000u + CBA_DONOR};
extern const uint32_t cba_cpu[], cba_cpu_end[], cba_release[], cba_offer[], cba_reply[];
extern const uint32_t cba_rsp[], cba_rsp_end[], cba_break[], cba_commands[], cba_taps[];
typedef unsigned sampler(struct live *);

static bool cpu_dp(const struct visit *v) { return v->route == DP_SP; }
static bool rsp_dp(const struct visit *v) { return v->route == SP_DP; }

static unsigned stage(const struct visit *v, unsigned *previous_tap)
{
    if (accu_refresh_devices_busy() || vi[0] || (*mi_interrupt & (1 | MI_DP)))
        return 1;
    *sp_status = STAGE_SP;
    *pc = CBA_IMEM;
    if (*previous_tap)
        imem[*previous_tap] = 0;
    *previous_tap = v->tap ? v->slot : 0;
    if (v->tap)
        imem[v->slot] = cba_taps[v->tap - 1];
    const unsigned op = v->clients == DONOR ? CMD_DONOR : rsp_dp(v) ? CMD_DP : v->route == SP_READ ? CMD_READ : CMD_SP;
    imem[CBA_RSP_OFFER] = v->clients & (RSP | DONOR) ? cba_commands[op] : 0;
    dmem[CBA_INPUT / 4] = rsp_dp(v) ? NEXT : SP_WSTATUS_SET_SIG1;
    dmem[CBA_OBSERVED / 4] = CBA_EMPTY;
    dmem[CBA_RETURNED / 4] = CBA_EMPTY;
    dmem[CBA_DONOR / 4] = CBA_EMPTY;
    dmem[CBA_MARKER / 4] = CBA_EMPTY;
    dmem[CBA_INPUT / 4 - 1] = GUARD;
    dmem[CBA_MARKER / 4 + 1] = ~GUARD;

    /* Establish a drained, empty mapped range before freezing. A
       pending START has a distinct address, with only an equal END
       permitted in the trial. FREEZE holds throughout the observation. */
    dpc[DPC_START] = OLD;
    dpc[DPC_END] = OLD;
    dma_barrier();
    if (dpc[DPC_CURRENT] != OLD || dpc[DPC_END] != OLD || (dpc[DPC_STATUS] & DPC_BUSY))
        return 2;
    dpc[DPC_STATUS] = SET_FREEZE;
    dpc[DPC_START] = NEXT;
    dma_barrier();
    if (dpc[DPC_START] != NEXT || dpc[DPC_END] != OLD || dpc[DPC_CURRENT] != OLD ||
        (dpc[DPC_STATUS] & (1 | FREEZE | START_VALID | DMA_BUSY)) != (FREEZE | START_VALID))
        return 3;
    return 0;
}

static void park(void)
{
    *sp_status = STAGE_SP;
    const uint32_t start = dpc[DPC_START];
    if (dpc[DPC_STATUS] & START_VALID)
        dpc[DPC_END] = start;
    dma_barrier();
    dpc[DPC_STATUS] = CLEAR_FREEZE;
    dma_barrier();
}

static unsigned half(const uint32_t s[3]) { return s[1] - s[0] - 1; }

static bool triplet(const uint32_t s[3])
{
    return half(s) <= 1 && s[2] - s[0] == 4;
}

static bool valid_clock(const struct clock *s, unsigned phase, uint32_t final_ri, uint32_t origin)
{
    uint32_t clocks;
    return triplet(s->release) && triplet(s->offer) && accu_count_phase_cycles(s->reply, &clocks) &&
        2 * ((s->release[2] - origin) % 3u) + half(s->release) == phase &&
        s->released - s->release[2] <= 64 && s->offer[2] - s->released <= 200 &&
        s->reply[5] - s->offer[2] <= 128 && s->irq[1] - s->release[2] <= 768 && s->irq[1] - s->irq[0] <= 32 &&
        s->bank[1] - s->bank[0] <= 96 && s->release[2] - s->bank[1] >= 384 &&
        s->irq[1] - s->bank[0] <= 2304 && (s->ri & (BANK | REFRESH)) == (BANK | REFRESH) &&
        !((s->ri ^ final_ri) & ~BANK);
}

static unsigned inspect(const struct row *r, uint32_t origin)
{
    const struct clock *s = &r->clock;
    const struct visit *v = &r->visit;
    unsigned flags = valid_clock(s, v->phase, r->final_ri, origin) ? 0 : BAD_CLOCK;

    const bool cpu = v->clients & CPU, rsp = v->clients & RSP;
    const bool end = (cpu && cpu_dp(v)) || (rsp && rsp_dp(v));
    const unsigned signals = (cpu && !cpu_dp(v) ? SP_STATUS_SIG0 : 0) |
                             (rsp && (v->route == DP_SP || v->route == SP_SP) ? SP_STATUS_SIG1 : 0);
    if ((r->sp & (0x7f | SP_STATUS_SIG0 | SP_STATUS_SIG1)) != (0x43 | signals) ||
        (r->mi & (1 | MI_DP)) != 1 || *pc != CBA_IMEM + 4 * (cba_break - cba_rsp + 1) ||
        r->start != NEXT || r->end != (end ? NEXT : OLD) ||
        r->current != (end ? NEXT : OLD) || (r->dp & (1 | FREEZE | START_VALID | DMA_BUSY)) !=
        (FREEZE | (end ? 0 : START_VALID)))
        flags |= BAD_STATE;
    if (r->donor != (v->clients == DONOR ? CBA_TAG : CBA_EMPTY) ||
        r->returned != (rsp && v->route == SP_READ ? OLD : CBA_EMPTY) ||
        dmem[CBA_MARKER / 4] != CBA_TAG || dmem[CBA_INPUT / 4 - 1] != GUARD ||
        dmem[CBA_MARKER / 4 + 1] != ~GUARD || empty[-1] != GUARD || empty[0] || empty[1] ||
        empty[2] || empty[3] || empty[4] != ~GUARD)
        flags |= BAD_DATA;
    if ((v->tap == TAP_NONE && r->observed != CBA_EMPTY) ||
        (v->tap == TAP_DP && r->observed != OLD && (!end || r->observed != NEXT)) ||
        (v->tap == TAP_SP && (r->observed & (0x7f | (0x180u & ~signals))) != 0x40) ||
        (v->probe == PROBE_NONE && s->value) ||
        (v->probe == PROBE_MI && s->value != 0x02020102u) ||
        (v->probe == PROBE_DP && s->value != OLD && (!end || s->value != NEXT)) ||
        (v->probe == PROBE_SP && (s->value & (0x7cu | (0x180u & ~signals))) != 0x40) ||
        (v->probe == PROBE_DONOR && s->value != CBA_EMPTY && (v->clients != DONOR || s->value != CBA_TAG)))
        flags |= BAD_DATA;
    return flags;
}

static bool take(struct packet *p, struct visit v, unsigned *previous_tap)
{
    ++p->expected;
    if (p->complete == MAX_ROWS) {
        p->flags |= BAD_SPACE;
        return false;
    }
    struct row *const row = &p->rows[p->complete++];
    *row = (struct row){.visit = v};
    const unsigned setup = stage(&v, previous_tap);
    if (setup) {
        row->flags = BAD_SETUP;
        row->sp = *sp_status;
        row->dp = dpc[DPC_STATUS];
        row->start = dpc[DPC_START];
        row->end = dpc[DPC_END];
        row->current = dpc[DPC_CURRENT];
        row->mi = *mi_interrupt;
        row->donor = setup;
        row->final_ri = *ri;
    } else {
        LIVE.origin = p->origin;
        LIVE.phase = v.phase;
        LIVE.delay = v.delay;
        LIVE.lag = v.lag;
        LIVE.dest = !(v.clients & CPU) ? 0 : cpu_dp(&v) ? (uintptr_t)&dpc[DPC_END] : (uintptr_t)sp_status;
        LIVE.word = cpu_dp(&v) ? NEXT : SP_WSTATUS_SET_SIG0;
        LIVE.source = probes[v.probe];
        const unsigned timeout = ((sampler *)CBA_CODE)(&LIVE);
        row->clock = LIVE.clock;
        row->sp = *sp_status;
        row->dp = dpc[DPC_STATUS];
        row->start = dpc[DPC_START];
        row->end = dpc[DPC_END];
        row->current = dpc[DPC_CURRENT];
        row->mi = *mi_interrupt;
        row->observed = dmem[CBA_OBSERVED / 4];
        row->returned = dmem[CBA_RETURNED / 4];
        row->donor = dmem[CBA_DONOR / 4];
        row->final_ri = *ri;
        row->flags = timeout ? BAD_CLOCK : inspect(row, p->origin);
    }
    if (setup != 1)
        park();
    p->flags |= row->flags;
    return !(row->flags & (BAD_SETUP | BAD_CLOCK | BAD_STATE));
}

static void sweep(struct packet *p)
{
    static const uint8_t primary[] = {60, 76, 78, 79, 80, 81, 82, 83, 84, 85, 86, 90, 126};
    static const uint8_t controls[] = {60, 78, 80, 82, 84, 90, 126};
    static const uint8_t solo[] = {60, 82, 126};
    static const uint8_t donor[] = {60, 68, 70, 71, 72, 73, 74, 75, 76, 77, 78, 80, 84, 90, 126};
    static const uint8_t slots[] = {CBA_RSP_OFFER - 1, CBA_RSP_OFFER + 1, CBA_RSP_OFFER + 2};
    const bool compact = p->profile == 0, reverse = p->profile == REVERSE;
    unsigned previous_tap = 0;

    /* Donors replace the RSP offer with a local publication and omit
       the CPU command. Controls move only the command enable bits. */
    for (unsigned phase_step = 0; phase_step < PHASES; ++phase_step) {
        const unsigned phase = reverse ? PHASES - 1 - phase_step : phase_step;
        if (compact && phase > 1)
            continue;
        for (unsigned k = 0; k < sizeof donor; ++k) {
            const unsigned i = reverse ? sizeof donor - 1 - k : k;
            if (compact && i != 0 && i != 6 && i != 10 && i != sizeof donor - 1)
                continue;
            if (!take(p, (struct visit){SP_DP, phase, donor[i], DONOR, TAP_NONE, 0, PROBE_DONOR, 0}, &previous_tap))
                return;
        }
        for (unsigned route_step = 0; route_step < ROUTES; ++route_step) {
            const unsigned route = reverse ? ROUTES - 1 - route_step : route_step;
            if (route != SP_DP && phase > 2)
                continue;
            const unsigned cpu_tap = route == DP_SP ? TAP_DP : TAP_SP;
            const unsigned rsp_tap = route == SP_DP || route == SP_READ ? TAP_DP : TAP_SP;
            const unsigned last_tap = route == SP_DP || route == DP_SP ? TAP_DP : TAP_SP;
            const unsigned count = route == SP_DP && !compact ? sizeof primary : compact ? sizeof solo : sizeof controls;
            const uint8_t *const delays = route == SP_DP && !compact ? primary : compact ? solo : controls;
            for (unsigned k = 0; k < count; ++k) {
                const unsigned delay = delays[reverse ? count - 1 - k : k];
                for (unsigned tap = TAP_SP; tap <= last_tap; ++tap)
                    for (unsigned j = 0; j < sizeof slots; ++j)
                        if (!take(p, (struct visit){route, phase, delay, BOTH, tap, slots[j], PROBE_NONE, 8},
                                  &previous_tap))
                            return;
                for (unsigned probe = PROBE_NONE; probe <= PROBE_MI; ++probe)
                    if (!take(p, (struct visit){route, phase, delay, BOTH, TAP_NONE, 0, probe, 8}, &previous_tap))
                        return;
            }
            for (unsigned k = 0; k < sizeof solo; ++k) {
                const unsigned delay = solo[reverse ? sizeof solo - 1 - k : k];
                for (unsigned j = 0; j < sizeof slots; ++j) {
                    if (!take(p, (struct visit){route, phase, delay, CPU, cpu_tap, slots[j], PROBE_NONE, 8},
                              &previous_tap) ||
                        !take(p, (struct visit){route, phase, delay, RSP, rsp_tap, slots[j], PROBE_NONE, 8},
                              &previous_tap))
                        return;
                }
                for (unsigned probe = PROBE_NONE; probe <= PROBE_MI; ++probe)
                    if (!take(p, (struct visit){route, phase, delay, CPU, TAP_NONE, 0, probe, 8}, &previous_tap))
                        return;
            }
            if (!take(p, (struct visit){route, phase, 82, 0, TAP_SP, CBA_RSP_OFFER + 2, PROBE_NONE, 8},
                      &previous_tap) ||
                !take(p, (struct visit){route, phase, 82, 0, TAP_DP, CBA_RSP_OFFER + 2, PROBE_NONE, 8},
                      &previous_tap))
                return;
        }
    }
}

static void score(struct packet *p)
{
    static const uint8_t reply_clocks[PROBES][3] = {
        {5, 5, 5}, {27, 28, 27}, {27, 28, 27}, {17, 17, 16}, {33, 34, 33},
    };
    for (unsigned i = 0; i < p->complete; ++i) {
        struct row *const r = &p->rows[i];
        const struct visit *const v = &r->visit;
        const struct clock *const s = &r->clock;
        uint32_t clocks = 0;
        if (!accu_count_phase_cycles(s->reply, &clocks)) {
            p->flags |= r->flags |= BAD_CLOCK;
            continue;
        }
        const unsigned phase = (2 * ((s->reply[2] - p->origin) % 3u) + half(s->reply)) % 3u;
        const int reply = reply_clocks[v->probe][phase];
        const int offer_age = 2 * (int)(s->offer[2] - s->release[2]) + (int)half(s->offer) - (int)half(s->release) + 3;
        const int reply_gap = 2 * (int)(s->reply[2] - s->offer[2]) + (int)half(s->reply) - (int)half(s->offer);
        const int expected_offer = 18 + v->delay, expected_gap = 14 + v->lag;
        const bool offer_ok = accu_timing_in_range(2 * offer_age, 2 * expected_offer, 2 * expected_offer);
        const bool gap_ok = accu_timing_in_range(2 * reply_gap, 2 * expected_gap, 2 * expected_gap);
        const bool reply_ok = accu_timing_in_range(2 * (int)clocks, 2 * reply, 2 * reply);
        if (!offer_ok || !gap_ok || !reply_ok)
            r->flags |= BAD_TIMING;

        /* Score visibility at the programmed local tap PC. Its result
           includes the observer path and is not an acceptance timestamp. */
        const bool cpu = v->clients & CPU, rsp = v->clients & RSP;
        const bool cpu_tap = v->tap == (cpu_dp(v) ? TAP_DP : TAP_SP);
        if (cpu && cpu_tap) {
            const bool seen = cpu_dp(v) ? r->observed == NEXT : !!(r->observed & SP_STATUS_SIG0);
            const unsigned parity_cut = v->phase % 3 == 1;
            const unsigned last_new = v->slot == CBA_RSP_OFFER - 1 ? 82 - parity_cut :
                                      v->slot == CBA_RSP_OFFER + 1 ? 85 - parity_cut : 86;
            const unsigned first_old = v->slot == CBA_RSP_OFFER + 2 ? 90 : last_new + 1;
            if ((v->delay <= last_new && !seen) || (v->delay >= first_old && seen))
                r->flags |= BAD_VISIBILITY;
        }
        const bool rsp_signal = v->route == DP_SP || v->route == SP_SP;
        if (rsp && ((v->tap == TAP_DP && rsp_dp(v)) || (v->tap == TAP_SP && rsp_signal))) {
            const bool seen = rsp_dp(v) ? r->observed == NEXT : !!(r->observed & SP_STATUS_SIG1);
            if (seen != (v->slot > CBA_RSP_OFFER))
                r->flags |= BAD_VISIBILITY;
        }

        /* Independently read back the isolated early and late controls.
           Near openings remain in the packet without a latch-time grade. */
        if (v->delay == 60 || v->delay == 126) {
            const bool late = v->delay == 126;
            if ((v->probe == PROBE_DONOR && s->value != (late ? CBA_TAG : CBA_EMPTY)) ||
                (v->probe == PROBE_DP && s->value != ((cpu && cpu_dp(v)) || (late && rsp && rsp_dp(v)) ? NEXT : OLD)))
                r->flags |= BAD_VISIBILITY;
            if (v->probe == PROBE_SP) {
                const uint32_t signals = (cpu && !cpu_dp(v) ? SP_STATUS_SIG0 : 0) |
                                         (late && rsp && rsp_signal ? SP_STATUS_SIG1 : 0);
                if ((s->value & (SP_STATUS_SIG0 | SP_STATUS_SIG1)) != signals)
                    r->flags |= BAD_VISIBILITY;
            }
        }
        p->flags |= r->flags;
    }
}

static unsigned install_fixture(uint32_t *origin, uint32_t *video)
{
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    if (!accu_probe_quiet_ntsc_video() || !accu_guard_rcp_origin(origin) || accu_refresh_devices_busy())
        return BAD_SETUP;
    *video = vi[0];
    *mi_mask = 0x556;
    *sp_status = STAGE_SP;
    data_cache_hit_writeback_invalidate((void *)(0x80000000u + OLD - 16), 48);
    empty[-1] = GUARD;
    empty[0] = empty[1] = empty[2] = empty[3] = 0;
    empty[4] = ~GUARD;
    for (unsigned i = 0; i < (unsigned)(cba_rsp_end - cba_rsp); ++i)
        imem[i] = cba_rsp[i];
    const unsigned bytes = 4 * (cba_cpu_end - cba_cpu);
    if (bytes > ACCU_cba_code_BYTES)
        return BAD_CODE;
    accu_install_code((void *)CBA_CODE, cba_cpu, bytes);
    dma_barrier();
    return 0;
}

#include "cbus_command_order.inc"

static void test(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    const uint32_t start = TICKS_READ();
    if (!accu_probe_claim_rdp_sp_video(result))
        return;
    if (accu_test_argument() == ORDER_FORWARD || accu_test_argument() == ORDER_REVERSE) {
        run_command_order(result, start);
        return;
    }
    struct packet *const p = &REPORT;
    memset(p, 0, offsetof(struct packet, rows));
    p->magic = MAGIC;
    p->version = 1;
    p->profile = accu_test_argument();
    p->stride = sizeof *p->rows;
    p->code = CBA_CODE;
    p->release = CBA_CODE + 4 * (cba_release - cba_cpu);
    p->offer = CBA_CODE + 4 * (cba_offer - cba_cpu);
    p->reply = CBA_CODE + 4 * (cba_reply - cba_cpu);
    p->rsp_entry = CBA_IMEM;
    p->rsp_offer = CBA_IMEM + 4 * CBA_RSP_OFFER;
    p->old = OLD;
    p->next = NEXT;
    p->flags = install_fixture(&p->origin, &p->vi);
    if (!p->flags)
        sweep(p);
    p->elapsed = TICKS_READ() - start;
    if (!p->flags)
        score(p);
    accu_exact_scored(result, p->flags, BAD_TIMING);
    accu_probe_capture(ID, p, offsetof(struct packet, rows) + p->complete * sizeof *p->rows);
}

static const struct accu_parameter_range ranges[] = {
    {FORWARD, REVERSE, 1, "C-bus sweep in reciprocal order"},
    {ORDER_FORWARD, ORDER_REVERSE, 1, "Register command order in reciprocal order"},
};
static const struct accu_parameters parameters = {.ranges = ranges, .range_count = sizeof ranges / sizeof *ranges};
const struct accu_test_meta accu_meta_4022 = {.parameters = &parameters};

ACCU_TEST_TABLE(accu_cbus_acceptance_tests) = {
    {ID, "rcp.cbus-command-acceptance (half CPU clocks)", test,
     .flags = ACCU_TEST_RCP_PHASE_ENTRY | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_4022},
    {0},
};
