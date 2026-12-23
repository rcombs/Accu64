#include "probe_capture.h"
#include "probe_devices.h"
#include "rdp/rdp_test.h"
#include "rdram_fixtures.h"
#include "scratch_code.h"
#include "sp_mi_command_layout.h"
#include "test_policy.h"

#include <rdk.h>
#include <stddef.h>
#include <string.h>

enum {
    MIC_ID = 2679, MIC_MAGIC = 0x4d494331, /* MIC1 */
};
enum { COMPACT, COMMAND, OTHER_CLIENTS, CONSUMER, CALIBRATION, TRAIN };
enum { SHAM, MASK, INERT, WIDTH_SHAM, REPEAT0, REPEAT7, REPEAT15, REPEAT63, REPEAT127, COMMANDS };
enum { CLIENT_SP, CLIENT_PI, CLIENT_DP };
enum { NO_READBACK, MODE_READBACK, FILL_READBACK };
enum { BAD_SETUP = 1, BAD_APERTURE = 2, BAD_MODE = 4, BAD_MEMORY = 8, BAD_CLIENT = 16 };
enum {
    ROWS = 1024, SP_BYTES = 320, PI_BYTES = 128, DP_BYTES = 512, RSP_PC = 0x680,
    DMEM_OFFSET = 0x600, FILL_OFFSET = 0x80, SINK_OFFSET = 0x180, PRIME_OFFSET = 0x280,
    SP_IRQ = 1, PI_IRQ = 0x10, DP_IRQ = 0x20, IP2 = 0x400,
    RI_ENABLE = 0x20000,
};
#define MIC_SEED UINT32_C(0xcdcdcdcd)
#define MIC_CART UINT32_C(0x10001000)

struct mic_clock {
    uint32_t bank, command_age, fill_age, launch_addr, launch_value;
    uint32_t command_addr, command, mode_addr, fill_addr, sink_addr;
    uint32_t edge_lo, edge_hi, ri_edge, release_lo, release_hi;
    uint32_t issue_lo, issue_hi, drain, fill_lo, fill_hi;
    uint32_t irq_lo, irq_hi, endpoint, latch, cause, ordered, fill_return, fill_word;
};
struct mic_row {
    uint32_t client, live, arm, readback, calibrate, consume, flags;
    struct mic_clock time;
    uint32_t mode_after, ri_after, width, vi_control;
    uint32_t mi, ack, progress, status, fill_bytes, sink_bytes, guard_errors;
    uint32_t first, last, expected_first, expected_last, irq_mask;
};
struct mic_packet {
    uint32_t magic, version, stride, profile, count, complete, flags, elapsed;
    uint32_t cpu, launch_pc, command_pc, fill_pc, rsp_offer_pc;
    uint32_t source, fill, sink, pi_cart, dp_list, initial_mode, restored_mode;
    struct mic_row rows[ROWS];
};

_Static_assert(sizeof(struct mic_clock) == MIC_BYTES &&
    offsetof(struct mic_clock, issue_lo) == MIC_ISSUE_LO &&
    offsetof(struct mic_clock, cause) == MIC_CAUSE &&
    sizeof(struct mic_packet) <= ACCU_probe_packet_BYTES &&
    PRIME_OFFSET + 128 <= ACCU_dcr_commands_BYTES &&
    DP_BYTES + 12 <= ACCU_dcr_source_BYTES && DMEM_OFFSET + SP_BYTES < 4096 &&
    (ACCU_dcr_commands_OFFSET & 0x7ff) + PRIME_OFFSET + 128 <= 0x800,
    "MI command assembly, packet and guarded write areas");

extern const uint32_t accu_mic_cpu[], accu_mic_cpu_end[], accu_mic_launch[], accu_mic_command[];
extern const uint32_t accu_mic_drain[], accu_mic_fill[], accu_mic_latch[], accu_mic_restore[];
extern const uint32_t accu_mic_rsp[], accu_mic_rsp_end[], accu_mic_rsp_offer[];

static volatile uint32_t *const mi = (void *)0xa4300000, *const sp = (void *)0xa4040000;
static volatile uint32_t *const sp_pc = (void *)0xa4080000, *const imem = (void *)0xa4001000;
static volatile uint32_t *const dmem = (void *)0xa4000000, *const pi = (void *)0xa4600000;
static volatile uint32_t *const dp = (void *)0xa4100000, *const vi = (void *)0xa4400000;
static volatile const uint32_t *const ri = (void *)0xa4700010, *const ai = (void *)0xa4500000;
static volatile const uint32_t *const si = (void *)0xa4800018;
extern const uint32_t accu_mic_fill_read[], accu_mic_train[];

static const uint8_t counts[COMMANDS - REPEAT0] = {0, 7, 15, 63, 127};
static const uint16_t sp_ages[] = {0, 64, 112, 136, 144, 152, 160, 168, 176, 184, 192, 200, 216, 288};

static uintptr_t mic_cpu_pc(const uint32_t *symbol)
{
    return (uintptr_t)ACCU_SCRATCH(dcr_code) + 4 * (symbol - accu_mic_cpu);
}

static void mic_patch(const uint32_t *symbol, uint32_t opcode)
{
    uint32_t *const pc = (void *)mic_cpu_pc(symbol);
    *(volatile uint32_t *)UncachedAddr(pc) = opcode;
    inst_cache_hit_invalidate(pc, sizeof *pc);
}

static unsigned mic_irq(unsigned client)
{
    return client == CLIENT_SP ? SP_IRQ : client == CLIENT_PI ? PI_IRQ : DP_IRQ;
}

static uint32_t mic_word(unsigned offset)
{
    return UINT32_C(0xba0137b5) ^ (offset * UINT32_C(0x1020304));
}

static bool mic_idle(void)
{
    return (sp[4] & 13) == 1 && !sp[5] && !sp[6] && !(mi[2] & (SP_IRQ | PI_IRQ | DP_IRQ)) &&
        !(pi[4] & 3) && !(dp[3] & 0x742) && !(ai[3] & 0xc0000000u) && !(*si & 3);
}

static void mic_prepare(struct mic_row *row, volatile uint32_t *source)
{
    struct mic_clock *const t = &row->time;
    /* Mask all other RCP sources. CPU IE stays clear. */
    const unsigned mask_shift = 2 * (row->client == CLIENT_SP ? 0 : row->client == CLIENT_PI ? 4 : 5);
    mi[3] = 0x555 ^ (3u << mask_shift);
    switch (row->client) {
    case CLIENT_SP:
        for (unsigned i = 0; i < SP_BYTES; i += 4)
            source[i / 4] = mic_word(i);
        for (unsigned i = 0; i <= SP_BYTES + 4; i += 4)
            dmem[(DMEM_OFFSET - 4 + i) / 4] = MIC_SEED;
        for (unsigned i = 0; i < (unsigned)(accu_mic_rsp_end - accu_mic_rsp); ++i)
            imem[RSP_PC / 4 + i] = &accu_mic_rsp[i] == accu_mic_rsp_offer && !row->live ? 0 : accu_mic_rsp[i];
        sp[4] = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_BROKE | SP_WSTATUS_CLEAR_INTR |
            SP_WSTATUS_SET_INTR_BREAK | SP_WSTATUS_CLEAR_SSTEP;
        *sp_pc = RSP_PC;
        sp[0] = DMEM_OFFSET;
        sp[1] = PhysicalAddr(source);
        t->launch_addr = (uintptr_t)&sp[4];
        t->launch_value = SP_WSTATUS_CLEAR_HALT;
        break;
    case CLIENT_PI:
        for (unsigned i = 0; i < PI_BYTES; i += 4)
            source[i / 4] = MIC_SEED;
        pi[0] = PhysicalAddr(source);
        pi[1] = MIC_CART;
        t->launch_addr = (uintptr_t)&pi[3];
        t->launch_value = PI_BYTES - 1;
        break;
    case CLIENT_DP:
        for (unsigned i = 0; i < DP_BYTES; i += 4)
            source[i / 4] = i == DP_BYTES - 8 ? 0xe9000000 : 0;
        dp[3] = 0x15; /* Clear XBUS, FREEZE and FLUSH. */
        dp[0] = PhysicalAddr(source);
        t->launch_addr = (uintptr_t)&dp[1];
        t->launch_value = PhysicalAddr(source) + DP_BYTES;
        break;
    }
    if (row->arm == MASK) {
        t->command_addr = (uintptr_t)&mi[3];
        t->command = 0;
    } else if (row->arm == WIDTH_SHAM) {
        t->command_addr = (uintptr_t)&vi[2];
        t->command = vi[2];
    } else {
        t->command_addr = (uintptr_t)mi;
        t->command = row->arm >= REPEAT0 ? 0x100 | counts[row->arm - REPEAT0] : 15;
    }
}

static uint32_t mic_footprint(struct mic_row *row, volatile const uint8_t *area, unsigned base)
{
    unsigned bytes = 0;
    bool stopped = false;
    for (unsigned offset = 0; offset < 128; ++offset) {
        const uint8_t value = area[base + offset];
        if (value == MIC_WORD && !stopped) {
            ++bytes;
        } else {
            stopped = true;
            row->guard_errors += value != 0xcd;
        }
    }
    return bytes;
}

static void mic_client_check(struct mic_row *row, volatile uint32_t *source, const uint32_t *rom)
{
    switch (row->client) {
    case CLIENT_SP:
        row->status = sp[4];
        row->progress = sp[1];
        if ((row->status & 15) != 3 || (row->live && row->progress != PhysicalAddr(source) + SP_BYTES))
            row->flags |= BAD_CLIENT;
        for (unsigned i = 0; i < SP_BYTES; i += 4)
            row->guard_errors += dmem[(DMEM_OFFSET + i) / 4] != (row->live ? mic_word(i) : MIC_SEED);
        row->guard_errors += (dmem[(DMEM_OFFSET - 4) / 4] != MIC_SEED) +
                             (dmem[(DMEM_OFFSET + SP_BYTES) / 4] != MIC_SEED);
        sp[4] = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_INTR | SP_WSTATUS_CLEAR_BROKE;
        break;
    case CLIENT_PI:
        row->first = source[0];
        row->last = source[PI_BYTES / 4 - 1];
        row->expected_first = row->live ? rom[0] : MIC_SEED;
        row->expected_last = row->live ? rom[PI_BYTES / 4 - 1] : MIC_SEED;
        row->status = pi[4];
        row->progress = pi[0];
        if ((row->status & 3) || (row->live && row->progress != PhysicalAddr(source) + PI_BYTES))
            row->flags |= BAD_CLIENT;
        for (unsigned i = 0; i < PI_BYTES / 4; ++i)
            row->guard_errors += source[i] != (row->live ? rom[i] : MIC_SEED);
        if (row->live)
            pi[4] = 2;
        break;
    case CLIENT_DP:
        row->status = dp[3];
        row->progress = dp[2];
        if (row->live && (row->progress != PhysicalAddr(source) + DP_BYTES || (row->status & 0x742)))
            row->flags |= BAD_CLIENT;
        for (unsigned i = 0; i < DP_BYTES; i += 4)
            row->guard_errors += source[i / 4] != (i == DP_BYTES - 8 ? 0xe9000000 : 0);
        if (row->live)
            mi[0] = 0x800 | (mi[0] & 0x7f);
        else {
            /* Release START_VALID with an empty range outside the aperture. */
            dp[1] = PhysicalAddr(source);
            dma_barrier();
        }
        break;
    }
}

static void mic_visit(struct mic_row *row, const uint32_t *rom, bool train)
{
    struct mic_clock *const t = &row->time;
    volatile uint32_t *const source = UncachedAddr(ACCU_SCRATCH(dcr_source) + 8);
    volatile uint32_t *const area = UncachedAddr(ACCU_SCRATCH(dcr_commands));
    struct mic_clock *const clock = UncachedAddr(ACCU_SCRATCH(dcr_work));
    if (!mic_idle() || !(ri[0] & RI_ENABLE) || (mi[0] & 0x380)) {
        row->flags = BAD_SETUP;
        return;
    }

    const unsigned client_bytes = row->client == CLIENT_SP ? SP_BYTES :
        row->client == CLIENT_PI ? PI_BYTES : DP_BYTES;
    source[-1] = MIC_SEED;
    source[client_bytes / 4] = MIC_SEED;
    for (unsigned i = 0; i < ACCU_dcr_commands_BYTES / 4; ++i)
        area[i] = MIC_SEED;
    t->mode_addr = (uintptr_t)mi;
    t->fill_addr = (uintptr_t)area + FILL_OFFSET;
    t->sink_addr = (uintptr_t)area + SINK_OFFSET;
    mic_prepare(row, source);
    mic_patch(accu_mic_launch, row->client == CLIENT_SP || row->live ? *accu_mic_launch : 0x0220c025);
    mic_patch(accu_mic_command, row->arm == SHAM ? 0x0200c025 : *accu_mic_command);
    const unsigned count = row->arm >= REPEAT0 ? counts[row->arm - REPEAT0] : 15;
    const unsigned final_word = row->arm >= REPEAT0 ? count & ~3u : 4;
    const uint32_t drain = row->readback == MODE_READBACK ? 0x8e8e0000 : 0;
    const uint32_t train_branch = 0x10000000 | (uint16_t)(accu_mic_train - accu_mic_drain - 1);
    mic_patch(accu_mic_drain, train ? train_branch : drain);
    if (train)
        for (unsigned slot = 0; slot < MIC_TRAIN_STORES; ++slot)
            mic_patch(accu_mic_train + slot * MIC_TRAIN_STRIDE / 4,
                      row->arm == SHAM ? 0x0200c025 : *accu_mic_train);
    mic_patch(accu_mic_fill, row->consume ? 0xfe4c0000 : 0);
    mic_patch(accu_mic_fill_read, row->readback == FILL_READBACK ? 0x8e4d0000 | final_word : 0);
    mic_patch(accu_mic_latch, row->calibrate ? 0x8e8a0000 : 0);
    *clock = *t;
    dma_barrier();

    typedef void mic_runner(struct mic_clock *, uintptr_t);
    const uintptr_t entry = mic_cpu_pc(accu_mic_cpu);
    ((mic_runner *)entry)(clock, entry);

    *t = *clock;
    if (t->endpoint == t->release_hi) {
        if (row->client == CLIENT_DP) {
            dp[1] = PhysicalAddr(source);
            dma_barrier();
        }
        row->flags = BAD_APERTURE;
        return;
    }
    row->mode_after = mi[0];
    row->ri_after = *ri;
    row->width = vi[2];
    row->vi_control = vi[0];
    row->mi = mi[2];
    row->irq_mask = mi[3];
    const unsigned irq = row->live || row->client == CLIENT_SP ? mic_irq(row->client) : 0;
    if (t->edge_hi - t->edge_lo > 96 || (t->ri_edge & MIC_BANK_BIT) != t->bank ||
        t->release_lo - t->edge_hi < MIC_SETTLE || t->release_lo - t->edge_hi > MIC_SETTLE + 24 ||
        t->issue_lo - t->release_hi < t->command_age ||
        t->issue_lo - t->release_hi > t->command_age + 40 ||
        t->fill_lo - t->release_hi < t->fill_age || t->fill_lo - t->release_hi > t->fill_age + 96 ||
        t->issue_hi - t->issue_lo > 64 || t->endpoint - t->release_hi < MIC_WINDOW)
        row->flags |= BAD_APERTURE;
    if (row->mode_after != count ||
        (row->calibrate && t->latch != (count | (row->arm >= REPEAT0 && !row->consume ? 0x80 : 0))))
        row->flags |= BAD_MODE;
    if ((row->mi & (SP_IRQ | PI_IRQ | DP_IRQ)) != irq || !!(t->cause & IP2) != !!irq ||
        (irq && (t->irq_hi - t->irq_lo > 128 || t->irq_hi - t->release_lo >= MIC_WINDOW)))
        row->flags |= BAD_CLIENT;

    mic_client_check(row, source, rom);
    row->ack = mi[2];
    if (row->ack & (SP_IRQ | PI_IRQ | DP_IRQ))
        row->flags |= BAD_CLIENT;

    volatile const uint8_t *const bytes = (const volatile uint8_t *)area;
    row->fill_bytes = mic_footprint(row, bytes, FILL_OFFSET);
    row->sink_bytes = mic_footprint(row, bytes, SINK_OFFSET);
    row->guard_errors += mic_footprint(row, bytes, PRIME_OFFSET) != 16;
    for (unsigned offset = 0; offset < ACCU_dcr_commands_BYTES; ++offset)
        if ((offset & ~127u) != FILL_OFFSET && (offset & ~127u) != SINK_OFFSET &&
            (offset & ~127u) != PRIME_OFFSET)
            row->guard_errors += bytes[offset] != 0xcd;
    row->guard_errors += (source[-1] != MIC_SEED) +
                         (source[client_bytes / 4] != MIC_SEED);
    const unsigned footprint = row->arm >= REPEAT0 ? count + 1 : 8;
    if (row->guard_errors || row->fill_bytes != (row->consume ? footprint : 0) ||
        row->sink_bytes != (row->consume ? 8 : footprint))
        row->flags |= BAD_MEMORY;
}

static void mic_add(struct mic_packet *packet, const struct mic_row row, const uint32_t *rom, bool train)
{
    if (packet->complete >= ROWS)
        return;
    struct mic_row *const next = &packet->rows[packet->complete++];
    *next = row;
    mic_visit(next, rom, train);
    packet->flags |= next->flags;
}

static void mic_sweep(struct mic_packet *packet, const uint32_t *rom, bool reverse)
{
    const unsigned profile = packet->profile & 0x7f;
    const unsigned clients = profile == OTHER_CLIENTS ? 2 : 1;
    const unsigned ages = profile == COMMAND ? sizeof sp_ages / sizeof *sp_ages :
        profile == OTHER_CLIENTS || profile == CONSUMER || profile == TRAIN ? 3 : 1;
    const unsigned arms = profile == COMPACT ? 3 : COMMANDS;
    const unsigned repetitions = profile == COMMAND || profile == CONSUMER ? 2 : 1;
    packet->count = 2 * clients * ages * arms * repetitions * 2 *
                    (profile == CONSUMER ? 2 : 1);
    const unsigned passes = packet->count / 2;
    for (unsigned bank = 0; bank < 2; ++bank) {
        for (unsigned visit = 0; visit < passes; ++visit) {
            unsigned index = (bank != reverse) ? passes - 1 - visit : visit;
            const unsigned live = index % 2;
            index /= 2;
            const unsigned readback = index % repetitions ?
                (profile == CONSUMER ? FILL_READBACK : MODE_READBACK) : NO_READBACK;
            index /= repetitions;
            const unsigned consume = profile == CONSUMER ? index % 2 : 0;
            index /= profile == CONSUMER ? 2 : 1;
            unsigned arm = index % arms;
            index /= arms;
            const unsigned age = index % ages;
            const unsigned client = profile == OTHER_CLIENTS ? CLIENT_PI + index / ages : CLIENT_SP;
            if (profile == COMPACT && arm != SHAM)
                arm = arm == 1 ? REPEAT15 : REPEAT127;
            const unsigned command_age = profile == COMMAND ? sp_ages[age] :
                profile == OTHER_CLIENTS ? (client == CLIENT_PI && age == 2 ? 1024 : 24 + 88 * age) :
                profile == CONSUMER ? (age == 0 ? 8 : age == 1 ? 152 : 176) :
                profile == TRAIN ? 112 + 32 * age : 96;
            mic_add(packet, (struct mic_row){
                .client = client, .live = live, .arm = arm, .readback = readback,
                .calibrate = profile == CALIBRATION || profile == COMPACT || profile == TRAIN,
                .consume = consume,
                .time = {.bank = bank ? MIC_BANK_BIT : 0, .command_age = command_age,
                         .fill_age = profile == CONSUMER ? 192 : command_age >= 480 ? 1152 : 480},
            }, rom, profile == TRAIN);
        }
    }
}

static void mic_test(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    const uint32_t start = TICKS_READ();
    struct mic_packet *const p = (void *)ACCU_SCRATCH(probe_packet);
    memset(p, 0, offsetof(struct mic_packet, rows));
    p->magic = MIC_MAGIC;
    p->version = 4;
    p->stride = sizeof *p->rows;
    p->profile = accu_test_argument();
    if (!accu_probe_claim_rdp_sp_video(result))
        return;
    const uint32_t initial_mode = mi[0];
    p->initial_mode = initial_mode;
    const uint32_t cpu_bytes = 4 * (accu_mic_cpu_end - accu_mic_cpu);
    if (cpu_bytes > ACCU_dcr_code_BYTES || !mic_idle() || (initial_mode & ~0x7f) ||
        !(ri[0] & RI_ENABLE) || !accu_probe_quiet_ntsc_video()) {
        p->flags = BAD_SETUP;
        goto export;
    }

    uint32_t rom[PI_BYTES / 4];
    const bool other_clients = (p->profile & 0x7f) == OTHER_CLIENTS;
    if (other_clients) {
        /* Load the reference through the CPU cart window before timing.
           The witness does not depend on a cached alias of a PI result. */
        const volatile uint32_t *const cart = (const void *)(0xa0000000 | MIC_CART);
        for (unsigned i = 0; i < PI_BYTES / 4; ++i)
            rom[i] = cart[i];
    }
    const uint32_t pi_dram = pi[0], pi_cart = pi[1];
    data_cache_hit_writeback_invalidate(ACCU_SCRATCH(dcr_source), ACCU_dcr_source_BYTES);
    data_cache_hit_writeback_invalidate(ACCU_SCRATCH(dcr_commands), ACCU_dcr_commands_BYTES);
    data_cache_hit_writeback_invalidate(ACCU_SCRATCH(dcr_work), ACCU_dcr_work_BYTES);
    accu_install_code(ACCU_SCRATCH(dcr_code), accu_mic_cpu, cpu_bytes);
    p->cpu = mic_cpu_pc(accu_mic_cpu);
    p->launch_pc = mic_cpu_pc(accu_mic_launch);
    p->command_pc = mic_cpu_pc(accu_mic_command);
    p->fill_pc = mic_cpu_pc(accu_mic_fill);
    p->rsp_offer_pc = RSP_PC + 4 * (accu_mic_rsp_offer - accu_mic_rsp);
    p->source = p->dp_list = PhysicalAddr(ACCU_SCRATCH(dcr_source) + 8);
    p->fill = PhysicalAddr(ACCU_SCRATCH(dcr_commands)) + FILL_OFFSET;
    p->sink = PhysicalAddr(ACCU_SCRATCH(dcr_commands)) + SINK_OFFSET;
    p->pi_cart = MIC_CART;

    const uint32_t status = C0_STATUS();
    C0_WRITE_STATUS(status & ~1u);
    mic_sweep(p, rom, p->profile & 0x80);
    const uintptr_t restore = mic_cpu_pc(accu_mic_restore);
    typedef void mic_restore(uint32_t, uintptr_t, uintptr_t);
    ((mic_restore *)restore)(initial_mode, (uintptr_t)UncachedAddr(ACCU_SCRATCH(dcr_commands)) + SINK_OFFSET, restore);
    p->restored_mode = mi[0];
    if (p->restored_mode != initial_mode)
        p->flags |= BAD_MODE;
    if (other_clients && !(pi[4] & 3)) {
        pi[0] = pi_dram;
        pi[1] = pi_cart;
    }
    C0_WRITE_STATUS(status);
export:
    p->elapsed = TICKS_READ() - start;
    const size_t bytes = offsetof(struct mic_packet, rows) + sizeof *p->rows * p->complete;
    data_cache_hit_writeback(p, bytes);
    accu_probe_capture(MIC_ID, p, bytes);
    accu_exact(result, p->flags, 0);
}

static const struct accu_parameter_range mic_ranges[] = {
    {COMMAND, COMMAND, 1, "SP command and independent MI readback"},
    {OTHER_CLIENTS, OTHER_CLIENTS, 1, "PI and mapped RDP command controls"},
    {CONSUMER, CONSUMER, 1, "Fixed consuming store and setup-only controls"},
    {CALIBRATION, CALIBRATION, 1, "Direct MI latch calibration"},
    {TRAIN, TRAIN, 1, "Eight command slots, no consuming store"},
    {0x80, 0x85, 1, "Reciprocal visit order"},
};
static const struct accu_parameters mic_parameters = {
    .ranges = mic_ranges, .range_count = sizeof mic_ranges / sizeof *mic_ranges,
};
const struct accu_test_meta accu_meta_2679 = {.parameters = &mic_parameters};
ACCU_TEST_TABLE(accu_sp_mi_command_tests) = {
    {MIC_ID, "sp.mi-mode-command-contention", mic_test, .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI,
     .meta = &accu_meta_2679},
    {0},
};
