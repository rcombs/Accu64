#include "probe_capture.h"
#include "probe_devices.h"
#include "rdp_test.h"
#include "scratch_code.h"

#include <rdk.h>
#include <string.h>

enum { DCR_MAGIC = 0x44435231, PHASES = 6, VISITS = 2, CONTROL_AGE = 96 };
enum { IDLE, FETCH, COMPLETE, SP_ONLY, SP_FETCH, STATES };
enum { DCR_DRY, DCR_CURRENT, DCR_START, DCR_END, DCR_STATUS, DCR_MI, DCR_SP_STATUS, CPU_TAPS, DCR_RSP_CURRENT = CPU_TAPS, DCR_RSP_DRY };
enum { CONTROL, CPU_SWEEP, RSP_SWEEP };
enum { BAD_SETUP = 1, BAD_CLOCK = 2, BAD_SAMPLE = 4, BAD_DP = 8, BAD_SP = 16, BAD_DATA = 32, BAD_ACK = 64 };
enum { MI_SP = 1, DP_ACTIVE = 0x742, DCR_SP_PC = 0xa4080000u, DCR_RI_REFRESH = 0xa4700010u };
#define GUARD UINT32_C(0x85adb462)
#define DRY_VALUE UINT32_C(0xa4100008)
#define OBSERVER_XOR 0x5149u

static const uint16_t ages[] = {44, 48, 52, 56, 60, 64, 68, 72, 76, 80, 88, 96, 112, 144, 208,
                                256, 320, 384, 448, 512, 640};
static const uint8_t sp_slots[] = {48, 52, 56, 60, 64, 68, 72, 76, 80, 84, 88, 92, 96, 100,
                                   104, 108, 112, 116, 120, 128, 144, 160};
static const uint32_t addresses[] = {
    DRY_VALUE, 0xa4100008u, 0xa4100000u, 0xa4100004u, 0xa410000cu, 0xa4300008u, 0xa4040010u,
};
static const uint8_t sweep_taps[] = {DCR_CURRENT, DCR_DRY, DCR_SP_STATUS};

enum {
    AGES = sizeof ages / sizeof *ages,
    CONTROLS = STATES * CPU_TAPS * PHASES,
    CPU_CUTS = 2 * AGES * sizeof sweep_taps * PHASES,
    RSP_CUTS = 2 * sizeof sp_slots * 2,
    PER_VISIT = CONTROLS + CPU_CUTS + RSP_CUTS,
    ROWS = VISITS * PER_VISIT,
};

struct dcr_plan {
    uint32_t end, age, phase_pc, address, rsp;
};
struct dcr_clock {
    uint32_t release_early, release_open, release_close, end_open, end_close;
    uint32_t tap_early, tap_open, tap_close, tap_tail, value, negative_open, negative_close;
};
struct dcr_work {
    struct dcr_plan plan;
    struct dcr_clock clock;
};
struct dcr_key {
    uint32_t group, state, tap, age, slot;
};
struct dcr_row {
    uint32_t visit, flags;
    struct dcr_key key;
    struct dcr_clock clock;
    uint32_t beam, ri_before, ri_after;
    uint32_t sample, current, status, sp_status, sp_dram, sp_mem, sp_pc, irq, ack;
};
struct dcr_device {
    uint32_t vi_control, vi_origin, vi_width, vi_h, vi_v, vi_hsync, beam, ri;
    uint32_t ai_len, ai_status, pi, si, mi_mask;
};
struct dcr_packet {
    uint32_t magic, version, count, complete, flags, stride;
    uint32_t cpu, cpu_lw, cpu_end, rsp_probe, source, command, end;
    struct dcr_device before, after;
    struct dcr_row rows[];
};
#define report (*(struct dcr_packet *)ACCU_SCRATCH(probe_packet))
#define work (*(struct dcr_work *)ACCU_SCRATCH(dcr_work))
_Static_assert(sizeof report + ROWS * sizeof(struct dcr_row) <= ACCU_probe_packet_BYTES, "DPC CPU scope mailbox");
_Static_assert(sizeof work <= ACCU_dcr_work_BYTES && sizeof addresses / sizeof *addresses == CPU_TAPS,
               "DPC CPU scope setup");
_Static_assert(sizeof(struct dcr_clock) == 48 && offsetof(struct dcr_clock, value) == DCR_TAP_VALUE &&
               offsetof(struct dcr_plan, rsp) == DCR_PLAN_RSP, "DPC CPU scope assembly layout");
_Static_assert(DCR_SP_BYTES < DCR_SP_INPUT && DCR_SP_RESULT + 4 <= 4096, "DPC CPU scope DMEM guards");

extern const uint32_t accu_dcr_cpu[], accu_dcr_cpu_end[], accu_dcr_phase[], accu_dcr_load[], accu_dcr_end_store[];
extern const uint32_t accu_dcr_rsp[], accu_dcr_rsp_end[], accu_dcr_sp_dma[], accu_dcr_sp_sample[], accu_dcr_sp_signal[];

static volatile uint32_t *const sp = (void *)0xa4040000u, *const sp_pc = (void *)DCR_SP_PC;
static volatile uint32_t *const dmem = (void *)0xa4000000u;
static volatile uint32_t *const imem = (void *)(0xa4001000u + DCR_SP_ENTRY);
static volatile uint32_t *const vi = (void *)0xa4400000u, *const ai = (void *)0xa4500000u;
static volatile uint32_t *const mask = (void *)0xa430000cu;

static uint32_t reg(uintptr_t addr)
{
    return *(volatile uint32_t *)addr;
}

static uint32_t seed(unsigned word)
{
    return (word * 0x53a76d89u) ^ 0x24f8c6b1u;
}

static struct dcr_device device(void)
{
    return (struct dcr_device){vi[0], vi[1], vi[2], vi[9], vi[10], vi[7], vi[4], reg(DCR_RI_REFRESH),
                              ai[1], ai[3], reg(0xa4600010u), reg(0xa4800018u), *mask};
}

static bool video_quiet(struct dcr_device d)
{
    return !(d.vi_control & 3) && !d.vi_h && d.vi_v == 0x03ff0000u &&
           !d.ai_len && !(d.ai_status & 0xc0000000u) && !((d.pi | d.si) & 3) && d.mi_mask == MI_SP;
}

static bool wait_dp(uint32_t end, bool irq)
{
    const uint32_t origin = TICKS_READ();
    do {
        if (dpc[DPC_CURRENT] == end && !(dpc[DPC_STATUS] & DP_ACTIVE) &&
            (!irq || (*mi_interrupt & MI_DP)))
            return true;
    } while (TICKS_READ() - origin < TICKS_FROM_MS(20));
    return false;
}

static bool mapped(unsigned state)
{
    return state == FETCH || state == SP_FETCH;
}

static bool active(unsigned state)
{
    return state == SP_ONLY || state == SP_FETCH;
}

static bool prepare(const struct dcr_key *key)
{
    sp[4] = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_BROKE | SP_WSTATUS_CLEAR_INTR |
            SP_WSTATUS_CLEAR_INTR_BREAK | SP_WSTATUS_CLEAR_SSTEP;
    dma_barrier();
    if ((sp[4] & 13) != SP_STATUS_HALTED)
        return false;

    dpc[DPC_STATUS] = 0x15; /* RDRAM command source, clear freeze and flush. */
    dpc[DPC_START] = report.command;
    const bool done = key->state == COMPLETE;
    dpc[DPC_END] = done ? report.end : report.command;
    dma_barrier();
    if (!wait_dp(done ? report.end : report.command, done))
        return false;
    *mi_mode = 0x800;
    if (mapped(key->state))
        dpc[DPC_START] = report.command;
    dma_barrier();
    return !(*mi_interrupt & (MI_SP | MI_DP));
}

static void stage_rsp(const struct dcr_key *key)
{
    const bool rsp = key->group == RSP_SWEEP;
    const unsigned slot = rsp ? key->slot : 64;
    const unsigned sample = accu_dcr_sp_sample - accu_dcr_rsp;
    dmem[DCR_SP_INPUT / 4] = report.source;
    dmem[DCR_SP_INPUT / 4 + 1] = DCR_SP_BYTES - 1;
    dmem[DCR_SP_INPUT / 4 + 2] = DCR_SP_ENTRY + 4 * (sample - (slot - 3));
    dmem[DCR_SP_RESULT / 4] = GUARD;
    dmem[0] = ~seed(0);
    dmem[DCR_SP_BYTES / 4 - 1] = ~seed(DCR_SP_BYTES / 4 - 1);
    dmem[DCR_SP_BYTES / 4] = GUARD;
    imem[accu_dcr_sp_dma - accu_dcr_rsp] = active(key->state) ? 0x40821000u : 0;
    imem[sample] = key->tap == DCR_RSP_CURRENT ? 0x400c5000u : 0;
    imem[accu_dcr_sp_signal - accu_dcr_rsp] = rsp ? 0x40882000u : 0;
    *sp_pc = DCR_SP_ENTRY;
    dma_barrier();
}

static unsigned validate_sample(const struct dcr_row *row)
{
    const uint32_t sample = row->sample;
    const bool offered = mapped(row->key.state);
    const bool done = row->key.state == COMPLETE;
    switch (row->key.tap) {
    case DCR_DRY: return sample != DRY_VALUE ? BAD_SAMPLE : 0;
    case DCR_RSP_DRY: return sample ? BAD_SAMPLE : 0;
    case DCR_CURRENT:
    case DCR_RSP_CURRENT:
        if (offered)
            return sample - report.command > report.end - report.command || (sample & 7) ? BAD_SAMPLE : 0;
        return sample != (done ? report.end : report.command) ? BAD_SAMPLE : 0;
    case DCR_START: return sample != report.command ? BAD_SAMPLE : 0;
    case DCR_END: return sample != (offered || done ? report.end : report.command) ? BAD_SAMPLE : 0;
    default: return 0; /* Live STATUS and interrupt bits are observations. */
    }
}

/* Reading CURRENT should observe progress without modifying the command data.
 * Check the payload after the timed reads. */
static bool payload_unchanged(bool dma)
{
    const unsigned words = DCR_SP_BYTES / 4;
    if (dmem[words] != GUARD)
        return false;
    if (!dma)
        return dmem[0] == ~seed(0) && dmem[words - 1] == ~seed(words - 1);
    for (unsigned i = 0; i < words; ++i)
        if (dmem[i] != seed(i))
            return false;
    return true;
}

static unsigned measure(struct dcr_row *row)
{
    const struct dcr_key *const key = &row->key;
    if (!prepare(key))
        return BAD_SETUP;
    stage_rsp(key);
    const bool rsp = key->group == RSP_SWEEP;
    const bool dma = active(key->state);
    const bool offer = mapped(key->state);

    uint32_t *const code = (uint32_t *)ACCU_SCRATCH(dcr_code);
    accu_install_code((void *)code, accu_dcr_cpu, 4 * (accu_dcr_cpu_end - accu_dcr_cpu));
    if (key->tap == DCR_DRY) {
        volatile uint32_t *const words = UncachedAddr(code);
        words[accu_dcr_load - accu_dcr_cpu] = 0x03205025u; /* or t2,t9,zero */
        dma_barrier();
    }
    const uint32_t phase = (uintptr_t)(code + (accu_dcr_phase - accu_dcr_cpu) + (5 - (rsp ? 0 : key->slot)));
    work.plan = (struct dcr_plan){offer ? report.end : 0, key->age, phase,
                                 rsp ? 0 : addresses[key->tap], rsp};
    row->beam = vi[4];
    row->ri_before = reg(DCR_RI_REFRESH);
    typedef void (*runner)(const struct dcr_plan *, struct dcr_clock *, const void *);
    ((runner)(uintptr_t)code)(&work.plan, &work.clock, (const void *)code);
    row->clock = work.clock;

    const struct dcr_clock *const clk = &row->clock;
    unsigned flags = 0;
    if (clk->release_open - clk->release_early < 2 || clk->release_open - clk->release_early > 3 ||
        clk->release_close - clk->release_open >= 128 ||
        clk->end_open - clk->release_open < DCR_END_AGE || clk->end_close - clk->end_open >= 128 ||
        clk->tap_close - clk->tap_open >= 160 || (rsp ? !(clk->value & 0x400u) :
        (clk->tap_open - clk->tap_early < 2 || clk->tap_open - clk->tap_early > 3 ||
         clk->tap_tail - clk->tap_close > 1 || clk->tap_open - clk->release_open < key->age)))
        flags |= BAD_CLOCK;

    const uint32_t terminal = offer || key->state == COMPLETE ? report.end : report.command;
    if (!wait_dp(terminal, offer))
        flags |= BAD_DP;
    const uint32_t deadline = TICKS_READ();
    while ((sp[4] & (SP_STATUS_HALTED | SP_STATUS_DMA_BUSY)) != SP_STATUS_HALTED &&
           TICKS_READ() - deadline < TICKS_FROM_MS(20)) {}
    row->sp_status = sp[4];
    row->sp_dram = sp[1];
    row->sp_mem = sp[0];
    row->sp_pc = *sp_pc;
    row->irq = *mi_interrupt;
    row->sample = rsp ? dmem[DCR_SP_RESULT / 4] : clk->value ^ OBSERVER_XOR;
    row->current = dpc[DPC_CURRENT];
    row->status = dpc[DPC_STATUS];
    /* The address writes stage a descriptor. Only check the public
       cursors against it after a real length offer. */
    if ((row->sp_status & 15u) != 3 ||
        row->sp_pc != DCR_SP_ENTRY + 4 * (accu_dcr_rsp_end - accu_dcr_rsp) ||
        (dma && (row->sp_mem != DCR_SP_BYTES || row->sp_dram != report.source + DCR_SP_BYTES)))
        flags |= BAD_SP;
    if (!payload_unchanged(dma))
        flags |= BAD_DATA;
    if (row->current != terminal || (row->status & DP_ACTIVE) ||
        (row->irq & (MI_SP | MI_DP)) != ((rsp ? MI_SP : 0) | (offer ? MI_DP : 0)))
        flags |= BAD_ACK;
    sp[4] = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_BROKE | SP_WSTATUS_CLEAR_INTR;
    *mi_mode = 0x800;
    dma_barrier();
    row->ack = *mi_interrupt;
    row->ri_after = reg(DCR_RI_REFRESH);

    if (row->ack & (MI_SP | MI_DP))
        flags |= BAD_ACK;
    return flags | validate_sample(row);
}

static struct dcr_key key_at(unsigned cell)
{
    if (cell < CONTROLS)
        return (struct dcr_key){CONTROL, cell / (CPU_TAPS * PHASES), cell / PHASES % CPU_TAPS,
                                CONTROL_AGE, cell % PHASES};
    cell -= CONTROLS;
    if (cell < CPU_CUTS) {
        const unsigned taps = PHASES * sizeof sweep_taps;
        return (struct dcr_key){CPU_SWEEP, cell / (taps * AGES) ? SP_FETCH : FETCH,
                                sweep_taps[cell / PHASES % sizeof sweep_taps],
                                ages[cell / taps % AGES], cell % PHASES};
    }
    cell -= CPU_CUTS;
    return (struct dcr_key){RSP_SWEEP, cell / (2 * sizeof sp_slots) ? SP_FETCH : FETCH,
                            cell % 2 ? DCR_RSP_DRY : DCR_RSP_CURRENT, 0, sp_slots[cell / 2 % sizeof sp_slots]};
}

static void dpc_current_response(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_rdp_sp_video(result))
        return;
    const size_t bytes = sizeof report + ROWS * sizeof(struct dcr_row);

    memset(&report, 0, bytes);
    report.magic = DCR_MAGIC;
    report.version = 1;
    report.count = ROWS;
    report.stride = sizeof(struct dcr_row);
    report.cpu = (uintptr_t)ACCU_SCRATCH(dcr_code);
    report.cpu_lw = report.cpu + 4 * (accu_dcr_load - accu_dcr_cpu);
    report.cpu_end = report.cpu + 4 * (accu_dcr_end_store - accu_dcr_cpu) + 4;
    report.rsp_probe = DCR_SP_ENTRY + 4 * (accu_dcr_sp_sample - accu_dcr_rsp);
    report.source = PhysicalAddr(ACCU_SCRATCH(dcr_source));
    report.command = PhysicalAddr(ACCU_SCRATCH(dcr_commands));
    report.end = report.command + ACCU_dcr_commands_BYTES;

    if (!accu_probe_quiet_ntsc_video()) {
        report.flags = BAD_SETUP;
        goto finish;
    }
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    *mask = 0x556;
    dma_barrier();
    report.before = device();
    if (!video_quiet(report.before)) {
        report.flags = BAD_SETUP;
        goto finish;
    }

    volatile uint32_t *const commands = UncachedAddr(ACCU_SCRATCH(dcr_commands));
    volatile uint32_t *const source = UncachedAddr(ACCU_SCRATCH(dcr_source));
    for (unsigned i = 0; i < DCR_SP_BYTES / 4; ++i)
        source[i] = seed(i);
    source[DCR_SP_BYTES / 4] = GUARD;
    for (unsigned i = 0; i < ACCU_dcr_commands_BYTES / 4; ++i)
        commands[i] = i == ACCU_dcr_commands_BYTES / 4 - 2 ? 0xe9000000u : 0;
    for (unsigned i = 0; i < (unsigned)(accu_dcr_rsp_end - accu_dcr_rsp); ++i)
        imem[i] = accu_dcr_rsp[i];
    dma_barrier();

    for (unsigned v = 0; v < VISITS; ++v) {
        for (unsigned i = 0; i < PER_VISIT; ++i) {
            struct dcr_row *const row = &report.rows[report.complete++];
            row->visit = v;
            row->key = key_at(v ? PER_VISIT - 1 - i : i);
            row->flags = measure(row);
            report.flags |= row->flags;
            if (row->flags & (BAD_SETUP | BAD_DP | BAD_SP))
                goto finish;
        }
    }

    for (unsigned i = 0; i <= DCR_SP_BYTES / 4; ++i)
        if (source[i] != (i == DCR_SP_BYTES / 4 ? GUARD : seed(i)))
            report.flags |= BAD_DATA;
    for (unsigned i = 0; i < ACCU_dcr_commands_BYTES / 4; ++i)
        if (commands[i] != (i == ACCU_dcr_commands_BYTES / 4 - 2 ? 0xe9000000u : 0))
            report.flags |= BAD_DATA;

finish:
    report.after = device();
    if (report.complete != report.count || !video_quiet(report.after))
        report.flags |= BAD_SETUP;
    data_cache_hit_writeback(&report, bytes);
    accu_probe_capture(ACCU_DPC_RESPONSE, &report, bytes);
    accu_exact(result, report.flags, 0);
}

ACCU_TEST_TABLE(accu_dpc_response_tests) = {
    {ACCU_DPC_RESPONSE, "rdp.cpu-current-response", dpc_current_response, .on_demand = true},
    {0},
};
