#include "memory/memory_map.h"
#include "probe_capture.h"
#include "probe_devices.h"
#include "rdp/rdp_sustained_rsp_clock.h"
#include "rdp/rdp_sustained_rsp_layout.h"
#include "rdp/rdp_test.h"
#include "rdp/rdp_vi.h"
#include "scratch_code.h"
#include "sp_row_width_layout.h"
#include "sp_imem_pressure_layout.h"

#include <rdk.h>
#include <stddef.h>
#include <string.h>

enum {
    TEST_ID = 1543, MAGIC = 0x534d5031, /* SMP1 */
    WIDTH = 320, HEIGHT = 240, PIXELS = WIDTH * HEIGHT, GUARD_PIXELS = 16,
    BG = 0x296b, FAR_Z = 0xfffc, PIXEL_GUARD = 0x38e7,
    COMMAND = SCA_COMMAND, PRIMER = 0x506000, COLOR = 0x508000,
    TEXTURE = 0x555000, SCAN = 0x560000, DEPTH = 0x730000,
    DRAW_WORDS = 44, DRAWS = 64, COMMAND_WORDS = DRAWS * DRAW_WORDS + 2,
    CPU_FIRST = 0x422800, CPU_HOT = 0x422810, CPU_ALIAS = 0x424800, CPU_SINK = 0x422a00,
    SOURCE = RWS_SOURCE, SOURCE_PAGE = SOURCE & ~0x7ff, SOURCE_TOGGLE = 0x400,
    SP_PRIMER = SCA_SOURCE - 0x100, SP_PRIMER_LOCAL = 0x300, SP_PRIMER_WORD = 0xa5d7f163,
    GUARD = 0x624bd739, MI_SP = 1, DPC_IDLE = 0x772,
    PROOF_A = 0x3b741ca1, PROOF_B = 0xde2895cf,
    H_OPEN = 0x006c02ec, V_WINDOW = 0x002501ff, VI_CONTROL = 0x13016,
    CLOSED_ARMS = 5 * 2 * 2, OPEN_ARMS = 2 * 2 * 2, PER_VISIT = CLOSED_ARMS + 3 * OPEN_ARMS,
    ROWS = 2 * PER_VISIT,
    BAD_SETUP = 1, BAD_PHASE = 2, BAD_SP = 4, BAD_DP = 8, BAD_CPU = 16, BAD_DATA = 32,
};
enum { CLOSED, OPEN, DRAW_CURRENT, DRAW_IRQ };

struct sp_state { uint32_t status, pc, mem, dram, rd, wr; };

struct row {
    uint32_t visit, width, clean, live, treatment, flags, imem;
    uint32_t ri_before, ri_after, pending, ack, start, end, current, dpc_status;
    struct sp_state before, after;
    uint32_t groups, sum, source_hash, dmem_hash, imem_hash, worker_hash, cpu_backing;
    uint32_t command_hash, color_hash, depth_hash, color_touched, depth_touched, guards;
    struct sca_clock clock;
    uint32_t polls[RWS_ROWS];
};

struct packet {
    uint32_t magic, version, count, completed, flags, stride, per_visit;
    uint32_t source, toggle, primer, local, rows, issue_to_poll, poll_period;
    uint32_t cpu_code, cpu_lw, live, cpu_first, cpu_hot, cpu_alias, cpu_sink;
    uint32_t sp_start, sp_offer, sp_poll, sp_break;
    uint32_t line, end_age, release_age, command, command_end, scan, color, depth, texture;
    uint32_t vi_control, h_open, v_window, scan_hash, command_hash, local_bytes, proof_local;
    struct row row[ROWS];
};

extern const uint32_t accu_smp_cpu[], accu_smp_cpu_padding[], accu_smp_load_group[];
extern const uint32_t accu_smp_rsp[], accu_smp_rsp_end[], accu_smp_issue[];
extern const uint32_t accu_smp_poll[], accu_smp_after_pad[], accu_smp_break[], accu_smp_advance[];

static volatile uint32_t *const sp = (void *)0xa4040000;
static volatile uint32_t *const pc = (void *)0xa4080000;
static volatile uint32_t *const dmem = (void *)0xa4000000;
static volatile uint32_t *const imem = (void *)0xa4001000;
static volatile uint32_t *const vi = (void *)0xa4400000;
static volatile uint32_t *const mi_mask = (void *)0xa430000c;
static volatile const uint32_t *const ri = (void *)0xa4700010;

#define REPORT (*(struct packet *)ACCU_SCRATCH(probe_packet))
#define CLOCK (*(struct sca_clock *)ACCU_SCRATCH(cache_pressure_live))
#define CODE ((void *)ACCU_SCRATCH(cache_pressure_code))
#define RSP_PC(word) (SCA_RSP_PC + 4 * ((word) - accu_smp_rsp))

_Static_assert(sizeof(struct sca_clock) == SCA_SAMPLE_BYTES &&
    offsetof(struct sca_clock, iterations) == SCA_CPU &&
    offsetof(struct row, clock) == 160 && sizeof(struct row) == 576 &&
    offsetof(struct packet, row) == 164 && sizeof REPORT + 64 <= ACCU_probe_packet_BYTES,
    "SMP1 mailbox and original CPU sampler ABI");
_Static_assert((SOURCE_PAGE & 0x7ff) == 0 && (SOURCE ^ SOURCE_TOGGLE) + SIP_LOCAL_BYTES < SOURCE_PAGE + 2048 &&
    SOURCE_PAGE > CPU_ALIAS + 16 && (CPU_FIRST & 0x1fff) == (CPU_ALIAS & 0x1fff) &&
    ((ACCU_SCRATCH_BASE + PRESS_LIVE_OFFSET) & 0x1fff) == 0x1000 &&
    SCA_CODE_BYTES <= ACCU_cache_pressure_code_BYTES && sizeof CLOCK <= ACCU_cache_pressure_live_BYTES &&
    RWS_POLLS + RWS_ROWS * 4 <= SP_PRIMER_LOCAL && SP_PRIMER_LOCAL + 8 <= SIP_PROOF_LOCAL && SIP_PROOF_LOCAL + 8 < SIP_LOCAL - 4 &&
    SIP_LOCAL + SIP_LOCAL_BYTES + 4 < 4096 &&
    COMMAND + COMMAND_WORDS * 4 < PRIMER && SCAN + PIXELS * 2 < DEPTH,
    "SMP1 contained row, fixed cache indices, and non-overlapping guards");

#include "sp_read_pressure_common.inc"

static uint32_t local_word(unsigned bank, unsigned i)
{
    return (bank ? 0x34f874e9u : 0xe9c74d93u) ^ (i * 0x10204081u);
}

static volatile uint32_t *local_guard(unsigned bank)
{
    return (bank ? imem : dmem) + SIP_LOCAL / 4 - 1;
}

static uint32_t local_address(const struct row *r)
{
    return SIP_LOCAL | (r->imem << 12);
}

static bool stage_sp(const struct row *r)
{
    const unsigned size = accu_smp_rsp_end - accu_smp_rsp;
    if (SCA_RSP_PC + size * 4 > SIP_LOCAL - 4)
        return false;
    for (unsigned i = 0; i < size; ++i)
        imem[SCA_RSP_PC / 4 + i] = accu_smp_rsp[i];
    imem[RSP_PC(accu_smp_advance) / 4] = 0x3a100000 | SOURCE_TOGGLE; /* XORI s0,s0,toggle. */
    if (!r->live)
        for (unsigned i = 0; i < 3; ++i)
            imem[RSP_PC(accu_smp_issue) / 4 - i] = 0;

    for (unsigned i = 0; i < RWS_ROWS; ++i)
        dmem[RWS_POLLS / 4 + i] = 0;
    for (unsigned bank = 0; bank < 2; ++bank) {
        volatile uint32_t *const guard = local_guard(bank);
        volatile uint32_t *const local = guard + 1;
        guard[0] = local[SIP_LOCAL_BYTES / 4] = GUARD;
        for (unsigned i = 0; i < SIP_LOCAL_BYTES / 4; ++i)
            local[i] = local_word(bank, i);
    }
    dmem[SIP_PROOF_LOCAL / 4] = PROOF_A;
    dmem[SIP_PROOF_LOCAL / 4 + 1] = PROOF_B;
    dmem[SIP_DEST_ARG / 4] = local_address(r);
    dmem[RWS_ADDRESS / 4] = SOURCE;
    dmem[RWS_LENGTH / 4] = r->width - 1;
    dmem[RWS_COUNT / 4] = RWS_ROWS;
    dmem[RWS_PRE_PC / 4] = RSP_PC(accu_smp_poll);
    dmem[RWS_POST_PC / 4] = RSP_PC(accu_smp_after_pad) - (RWS_PHASES - 1) * 4;
    dmem[RWS_DONE / 4] = dmem[RWS_SUM / 4] = 0;
    dmem[SP_PRIMER_LOCAL / 4] = dmem[SP_PRIMER_LOCAL / 4 + 1] = 0;
    *pc = SCA_RSP_PC;
    sp[4] = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_INTR | SP_WSTATUS_CLEAR_BROKE |
        SP_WSTATUS_CLEAR_SSTEP | SP_WSTATUS_SET_INTR_BREAK;
    sp[0] = SP_PRIMER_LOCAL;
    sp[1] = SP_PRIMER;
    dma_barrier();
    sp[2] = 7;
    dma_barrier();

    const uint32_t start = TICKS_READ();
    while ((sp[5] | sp[6]) && TICKS_READ() - start < TICKS_FROM_MS(2)) {}
    return quiet() && dmem[SP_PRIMER_LOCAL / 4] == SP_PRIMER_WORD &&
        dmem[SP_PRIMER_LOCAL / 4 + 1] == ~SP_PRIMER_WORD;
}

static bool check_payload(struct row *r, uint32_t source_hash)
{
    const unsigned words = r->width / 4;
    const unsigned last_source = source_for(RWS_ROWS - 1);
    bool good = dmem[SP_PRIMER_LOCAL / 4] == SP_PRIMER_WORD &&
        dmem[SP_PRIMER_LOCAL / 4 + 1] == ~SP_PRIMER_WORD &&
        dmem[SIP_PROOF_LOCAL / 4] == PROOF_A && dmem[SIP_PROOF_LOCAL / 4 + 1] == PROOF_B;
    for (unsigned i = 0; i < RWS_ROWS; ++i) {
        r->polls[i] = dmem[RWS_POLLS / 4 + i];
        good &= r->live ? r->polls[i] > 0 : r->polls[i] == 1;
    }

    for (unsigned bank = 0; bank < 2; ++bank) {
        const volatile uint32_t *const guard = local_guard(bank);
        const volatile uint32_t *const local = guard + 1;
        good &= guard[0] == GUARD && local[SIP_LOCAL_BYTES / 4] == GUARD;
        for (unsigned i = 0; i < SIP_LOCAL_BYTES / 4; ++i) {
            const uint32_t want = r->live && bank == r->imem && i < words
                ? source_word(last_source + i * 4) : local_word(bank, i);
            good &= local[i] == want;
        }
    }

    for (unsigned i = 0; i < (unsigned)(accu_smp_rsp_end - accu_smp_rsp); ++i) {
        const unsigned at = SCA_RSP_PC + 4 * i;
        uint32_t word = accu_smp_rsp[i];
        if (at == RSP_PC(accu_smp_advance))
            word = 0x3a100000 | SOURCE_TOGGLE;
        if (!r->live && at >= RSP_PC(accu_smp_issue) - 8 && at <= RSP_PC(accu_smp_issue))
            word = 0;
        good &= imem[at / 4] == word;
    }
    r->dmem_hash = hash(local_guard(0), SIP_LOCAL_BYTES / 4 + 2);
    r->imem_hash = hash(local_guard(1), SIP_LOCAL_BYTES / 4 + 2);
    r->worker_hash = hash(imem + SCA_RSP_PC / 4, accu_smp_rsp_end - accu_smp_rsp);
    r->source_hash = hash(ram(SOURCE_PAGE), 2048 / 4);
    return good && r->sum == RWS_ROWS * (PROOF_A + (uint32_t)PROOF_B) && r->source_hash == source_hash;
}

static void capture(struct row *r, const struct packet *p, uint32_t source_hash)
{
    const bool draw = r->treatment >= DRAW_CURRENT;
    const unsigned end = draw ? p->command_end : COMMAND;
    surface(COLOR, BG);
    surface(DEPTH, FAR_Z);
    if (!quiet() || (draw && !prime_draw()) || !stage_sp(r) || !park_dpc()) {
        r->flags |= BAD_SETUP;
        return;
    }
    r->before = state();
    stage_cpu(r, end);

    if (r->treatment != CLOSED)
        r->ri_before = *ri;
    ((void (*)(struct sca_clock *))(uintptr_t)CODE)(&CLOCK);
    r->clock = CLOCK;
    if (r->treatment == CLOSED) {
        r->ri_before = r->clock.observer;
        r->clock.observer = 0;
    }
    const struct sca_clock *const c = &r->clock;
    r->after = state();
    r->groups = dmem[RWS_DONE / 4];
    r->sum = dmem[RWS_SUM / 4];

    if ((r->after.status & 15) != 3 || r->after.pc != p->sp_break + 4 ||
        r->groups != RWS_ROWS || !(c->cause & 0x400) ||
        (r->live ? (r->after.dram != source_for(RWS_ROWS - 1) + r->width ||
                    r->after.mem != local_address(r) + r->width || r->after.rd != 0xff8) :
                   (r->after.mem != r->before.mem || r->after.dram != r->before.dram ||
                    r->after.rd != r->before.rd || r->after.wr != r->before.wr)))
        r->flags |= BAD_SP;

    const uint32_t start = TICKS_READ();
    if (draw)
        while (TICKS_READ() - start < TICKS_FROM_MS(20) &&
               (!(*mi_interrupt & MI_DP) || dpc[DPC_CURRENT] != end || (dpc[DPC_STATUS] & DPC_IDLE))) {}
    r->pending = *mi_interrupt;
    r->start = dpc[DPC_START];
    r->end = dpc[DPC_END];
    r->current = dpc[DPC_CURRENT];
    r->dpc_status = dpc[DPC_STATUS];

    if (r->start != COMMAND || r->end != end || r->current != end ||
        (r->dpc_status & (draw ? DPC_IDLE : DPC_IDLE & ~0x20)) ||
        (r->pending & (MI_SP | MI_DP)) != (draw ? MI_SP | MI_DP : MI_SP) ||
        c->before_sp.value < COMMAND || c->current.value < c->before_sp.value || c->current.value > end ||
        ((c->before_sp.value | c->current.value) & 7) ||
        (draw && (r->treatment == DRAW_IRQ ? !(c->dp_first.value & MI_DP) : c->dp_first.value != end)))
        r->flags |= BAD_DP;
    if (!(r->flags & (BAD_SP | BAD_DP)))
        r->ri_after = *ri;
    sp[4] = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_INTR | SP_WSTATUS_CLEAR_BROKE;
    *mi_mode = 0x800;
    dma_barrier();
    r->ack = *mi_interrupt;

    if (r->ack & (MI_SP | MI_DP))
        r->flags |= BAD_DP;
    if (!phase_ok(c, draw, r->treatment == CLOSED) || !(r->ri_before & r->ri_after & 0x20000) || vi[0] != VI_CONTROL ||
        vi[1] != SCAN || vi[2] != WIDTH || vi[9] != (r->treatment == CLOSED ? 0 : H_OPEN) ||
        vi[10] != V_WINDOW || vi[12] != 512 || vi[13] != 1024)
        r->flags |= BAD_PHASE;
    if (r->flags & (BAD_SP | BAD_DP))
        return;
    if (!check_cpu(r))
        r->flags |= BAD_CPU;

    const bool render_ok = check_surfaces(r, draw);
    r->command_hash = hash(ram(COMMAND), COMMAND_WORDS);
    if (!check_payload(r, source_hash) || !render_ok || r->command_hash != p->command_hash)
        r->flags |= BAD_DATA;
}

static struct row plan(unsigned visit, unsigned i)
{
    static const unsigned widths[] = {320, 408, 408, 544, 544};
    const unsigned treatment = i < CLOSED_ARMS ? CLOSED : OPEN + (i - CLOSED_ARMS) / OPEN_ARMS;
    const unsigned arm = i < CLOSED_ARMS ? i : (i - CLOSED_ARMS) % OPEN_ARMS;
    const unsigned shape = arm / 4;
    return (struct row){
        .visit = visit, .treatment = treatment, .live = arm % 2, .clean = arm / 2 % 2,
        .width = treatment == CLOSED ? widths[shape] : 408,
        .imem = treatment == CLOSED ? shape == 2 || shape == 4 : shape != 0,
    };
}

struct window { int32_t lo, hi; };

static struct window difference(struct window a, struct window b)
{
    return (struct window){a.lo - b.hi, a.hi - b.lo};
}

static struct window sp_duration(const struct sca_clock *c)
{
    return (struct window){(int32_t)(c->sp_last_lo - c->release_hi),
                           (int32_t)(c->sp_first_hi - c->release_lo)};
}

/* Compare IMEM and DMEM pressure at a common launch age. The bounds come from
 * observations on either side of the synchronization event. */
static void intersect(struct window *phase, uint32_t lo, uint32_t hi, const struct sca_clock *c)
{
    const int32_t first = (int32_t)(lo - c->edge_hi);
    const int32_t last = (int32_t)(hi - c->edge_lo);
    if (first > phase->lo)
        phase->lo = first;
    if (last < phase->hi)
        phase->hi = last;
}

static void check_pairs(struct packet *p)
{
    uint32_t colors[2] = {0}, depths[2] = {0};
    bool seen[2] = {false};
    struct window offer[2][4], release[2][4];
    for (unsigned v = 0; v < 2; ++v)
        for (unsigned t = CLOSED; t <= DRAW_IRQ; ++t)
            offer[v][t] = release[v][t] = (struct window){0, INT32_MAX};
    for (unsigned i = 0; i < p->completed; ++i) {
        const struct row *const r = &p->row[i];

        const unsigned draw = r->treatment >= DRAW_CURRENT;
        if (seen[draw] && (r->color_hash != colors[draw] || r->depth_hash != depths[draw]))
            p->flags |= BAD_DATA;
        colors[draw] = r->color_hash;
        depths[draw] = r->depth_hash;
        seen[draw] = true;
        const struct sca_clock *const c = &r->clock;
        struct window *const o = &offer[r->visit][r->treatment], *const l = &release[r->visit][r->treatment];
        intersect(o, c->offer_lo, c->offer_hi, c);
        intersect(l, c->release_lo, c->release_hi, c);

        if (o->lo > o->hi || l->lo > l->hi)
            p->flags |= BAD_PHASE;
    }
}

static void score_closed(const struct packet *p)
{
    /* Count bands for the observed excess on hardware, including coarse
     * CPU Cause brackets in the refill arms. DP and BUSY ordinals remain raw. */
    static const struct window pressure_band[] = {
        {2700, 3030}, {3400, 3950}, {3200, 3750}, {3900, 4900}, {3900, 4900},
    };
    for (unsigned visit = 0; visit < 2; ++visit) {
        struct window warm[sizeof pressure_band / sizeof *pressure_band];
        for (unsigned shape = 0; shape < sizeof pressure_band / sizeof *pressure_band; ++shape) {
            struct window times[4];
            for (unsigned arm = 0; arm < 4; ++arm) {
                const unsigned index = 4 * shape + arm;
                const unsigned row = visit ? ROWS - 1 - index : index;
                times[arm] = sp_duration(&p->row[row].clock);
            }
            warm[shape] = difference(times[1], times[0]);
            const struct window clean = difference(times[3], times[2]);
            const struct window pressure = difference(clean, warm[shape]);
            ACCU_TIMING_WINDOW(pressure, pressure_band[shape]);
        }

        const struct window imem = difference(warm[2], warm[1]);
        accu_timing_overlaps(imem.lo, imem.hi, 155, 260);
    }
}

static void imem_pressure(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC || get_memory_size() != 0x800000) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_rdp_sp_video(result))
        return;

    const uint32_t status = C0_STATUS();
    C0_WRITE_STATUS(status & ~1u);
    struct packet *const p = &REPORT;
    *p = (struct packet){
        .magic = MAGIC, .version = 1, .count = ROWS, .stride = sizeof(struct row), .per_visit = PER_VISIT,
        .source = SOURCE, .toggle = SOURCE_TOGGLE, .primer = SP_PRIMER, .local = SIP_LOCAL,
        .local_bytes = SIP_LOCAL_BYTES, .proof_local = SIP_PROOF_LOCAL,
        .rows = RWS_ROWS, .issue_to_poll = 3, .poll_period = 3, .cpu_code = (uintptr_t)CODE,
        .cpu_lw = (uintptr_t)CODE + (accu_smp_load_group - accu_smp_cpu) * 4,
        .live = (uintptr_t)&CLOCK, .cpu_first = CPU_FIRST, .cpu_hot = CPU_HOT, .cpu_alias = CPU_ALIAS,
        .cpu_sink = CPU_SINK, .sp_start = SCA_RSP_PC, .sp_offer = RSP_PC(accu_smp_issue),
        .sp_poll = RSP_PC(accu_smp_poll), .sp_break = RSP_PC(accu_smp_break),
        .line = SCA_LINE, .end_age = SCA_END_AGE, .release_age = SCA_SP_AGE,
        .command = COMMAND, .command_end = COMMAND + COMMAND_WORDS * 4, .scan = SCAN, .color = COLOR,
        .depth = DEPTH, .texture = TEXTURE, .vi_control = VI_CONTROL, .h_open = H_OPEN, .v_window = V_WINDOW,
    };

    if (accu_smp_cpu_padding - accu_smp_cpu > SCA_CODE_BYTES / 4) {
        p->flags = BAD_SETUP;
        goto done;
    }
    data_cache_hit_writeback_invalidate(cached(SOURCE_PAGE), 2048);
    for (unsigned i = 0; i < 2048 / 4; ++i)
        ram(SOURCE_PAGE)[i] = source_word(SOURCE_PAGE + i * 4);
    const uint32_t source_hash = hash(ram(SOURCE_PAGE), 2048 / 4);
    data_cache_hit_writeback_invalidate(cached(SP_PRIMER), 16);
    ram(SP_PRIMER)[0] = SP_PRIMER_WORD;
    ram(SP_PRIMER)[1] = ~SP_PRIMER_WORD;

    for (unsigned i = 0; i < 16; ++i)
        cached(TEXTURE)[i] = 0xd687d687;
    data_cache_hit_writeback(cached(TEXTURE), 64);
    surface(SCAN, 0x39cf);
    p->scan_hash = hash(ram(SCAN - 32), PIXELS / 2 + 16);
    plan_draw();
    p->command_hash = hash(ram(COMMAND), COMMAND_WORDS);
    accu_install_code(CODE, accu_smp_cpu, SCA_CODE_BYTES);
    unsigned last_h = UINT32_MAX;

    for (unsigned i = 0; i < p->count; ++i) {
        const unsigned visit = i / PER_VISIT, index = i % PER_VISIT;
        struct row *const r = &p->row[p->completed++];
        *r = plan(visit, visit ? PER_VISIT - 1 - index : index);
        const unsigned horizontal = r->treatment == CLOSED ? 0 : H_OPEN;
        if (horizontal != last_h && !video(horizontal))
            r->flags = BAD_SETUP;
        else
            capture(r, p, source_hash);
        last_h = horizontal;
        p->flags |= r->flags;

        if (r->flags & (BAD_SETUP | BAD_SP | BAD_DP))
            break;
    }
    if (!p->flags)
        check_pairs(p);
    if (p->scan_hash != hash(ram(SCAN - 32), PIXELS / 2 + 16))
        p->flags |= BAD_DATA;
done:
    C0_WRITE_STATUS(status);

    accu_probe_capture(TEST_ID, p, offsetof(struct packet, row) + p->completed * sizeof(struct row));
    accu_exact(result, p->flags, 0);
    if (!p->flags) {
        accu_exact(result, p->completed, p->count);
        if (p->completed == p->count)
            score_closed(p);
    }
}

ACCU_TEST_TABLE(accu_sp_imem_pressure_tests) = {
    ACCU_ON_DEMAND(TEST_ID, "sp.imem-dmem-pressure", imem_pressure,
                   .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI),
    {0},
};
