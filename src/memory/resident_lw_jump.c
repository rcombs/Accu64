#include "accu64.h"
#include "cpu/count_phase.h"
#include "probe_capture.h"
#include "rdram_fixtures.h"
#include "rdp/rdp_test.h"
#include "resident_lw_jump_layout.h"
#include "scratch_code.h"

#include <stddef.h>
#include <string.h>

enum {
    ID = 2444, MAGIC = 0x524c4a31, /* RLJ1 */
    PASSES = 4, HALVES = 2,
    BAD_SETUP = 1, BAD_DATA = 2, BAD_STAMPS = 4, BAD_RESTORE = 8,
    JR = 8, JALR = 9, DIRECT = 2,
};
enum { INDEPENDENT, TARGET, ALU, LINK, STORE, DRY };

struct arm { uint8_t jump, use, gap, hops; };
#define PAIRS(j, n) {j, INDEPENDENT, 0, n}, {j, TARGET, 0, n}, \
                    {j, INDEPENDENT, 1, n}, {j, TARGET, 1, n}
static const struct arm arms[] = {
    PAIRS(JR, 1), PAIRS(JALR, 1), PAIRS(JR, RLJ_HOPS), PAIRS(JALR, RLJ_HOPS),
    {JR, ALU, 1, 1}, {JALR, ALU, 1, 1}, {JALR, LINK, 0, 1}, {JALR, LINK, 1, 1},
    {DIRECT, DRY, 0, 1}, {DIRECT, STORE, 0, 1}, {DIRECT, STORE, 1, 1},
};
#undef PAIRS
enum { ARMS = sizeof arms / sizeof *arms, ROWS = PASSES * HALVES * ARMS };

struct trace {
    uint32_t stamp[6], load[RLJ_HOPS], link[RLJ_HOPS], visited, alu, stored;
};
struct row {
    uint32_t pass, arm, half, flags, clocks;
    struct trace sample;
};
struct packet {
    uint32_t magic, version, stride, count, expected, flags, runner, first_jump;
    uint32_t close, decoy, frame, live, elapsed, arms, passes, reserved;
    struct row rows[ROWS];
};

#define REPORT (*(struct packet *)ACCU_SCRATCH(probe_packet))
#define RLJ_PC(symbol) (RLJ_CODE + 4u * ((symbol) - accu_rlj_image))
#define FRAME_SEED 0xc3b29586u

extern const uint32_t accu_rlj_image[], accu_rlj_end[], accu_rlj_body[], accu_rlj_close[], accu_rlj_decoy[];

_Static_assert(sizeof(struct trace) == RLJ_TRACE_BYTES && offsetof(struct trace, load) == RLJ_LOADS &&
               offsetof(struct trace, link) == RLJ_LINKS && offsetof(struct trace, visited) == RLJ_VISITED &&
               offsetof(struct trace, alu) == RLJ_ALU && offsetof(struct trace, stored) == RLJ_STORED &&
               sizeof(struct row) == 88 && offsetof(struct packet, rows) == 64 &&
               sizeof(REPORT) + 64 <= ACCU_probe_packet_BYTES && RLJ_CODE + RLJ_CODE_MAX <= RLJ_FRAME &&
               (RLJ_FRAME & 0x1fff) == 0x0800 && (RLJ_LIVE & 0x1fff) == 0x1c00 &&
               RLJ_LIVE + RLJ_TRACE_BYTES < ACCU_SCRATCH_BASE + ACCU_PROBE_PACKET_OFFSET,
               "RLJ1 fixed code, operand and trace placement");

static uint32_t saved_status;
static bool status_armed;

static void restore(void)
{
    if (status_armed) {
        C0_WRITE_STATUS(saved_status);
        status_armed = false;
    }
}

static uint32_t target_pc(unsigned hop)
{
    return RLJ_CODE + RLJ_BODY + hop * RLJ_STEP + RLJ_TARGET;
}

static void install(const struct arm *arm, size_t bytes)
{
    static const uint8_t load_regs[] = {2, 3, 6, 7};
    uint32_t image[RLJ_CODE_MAX / 4];
    memcpy(image, accu_rlj_image, bytes);
    uint32_t *const body = image + (accu_rlj_body - accu_rlj_image);
    for (unsigned i = 0; i < arm->hops; ++i) {
        uint32_t *const slot = body + i * (RLJ_STEP / 4);
        const unsigned link = 12 + i;

        const unsigned dst = arm->use == LINK ? link : load_regs[i];
        if (arm->use == STORE)
            slot[1 - arm->gap] = 0xae900010u; /* sw s0,16(s4) */
        else if (arm->use != DRY)
            slot[1 - arm->gap] = 0x8e800000u | dst << 16 | 4 * i; /* lw dst,4*i(s4) */
        if (arm->use == ALU)
            slot[1] = 0x26d60001u; /* addiu s6,s6,1 */

        if (arm->jump == DIRECT)
            slot[RLJ_JUMP / 4] = 0x08000000u | ((target_pc(i) >> 2) & 0x03ffffffu);
        else {
            const unsigned source = arm->use == TARGET ? dst : 16 + i;
            slot[RLJ_JUMP / 4] = (source << 21) | (arm->jump == JALR ? link << 11 : 0) | arm->jump;
        }
    }
    if (arm->hops == 1) {
        const unsigned finish = (RLJ_BODY + RLJ_STEP) / 4;

        const unsigned offset = (accu_rlj_close - accu_rlj_image) - finish - 1;
        image[finish] = 0x10000000u | (offset & 0xffffu);
    }
    accu_install_code((void *)RLJ_CODE, image, bytes);
}

static void measure(unsigned pass, unsigned index, unsigned half)
{
    const struct arm *const arm = &arms[index];
    struct row *const r = &REPORT.rows[REPORT.count++];
    *r = (struct row){.pass = pass, .arm = index, .half = half};
    uint32_t *const frame = (void *)RLJ_FRAME;
    volatile struct trace *const live = (void *)RLJ_LIVE;
    for (unsigned i = 0; i < RLJ_HOPS; ++i) {
        frame[i] = target_pc(i);
        frame[RLJ_HOPS + i] = FRAME_SEED + i;
    }
    ((void (*)(volatile struct trace *, unsigned))RLJ_CODE)(live, half);
    r->sample = *live;

    const uint32_t stored = arm->use == STORE ? target_pc(0) : FRAME_SEED;
    if (r->sample.visited != (1u << arm->hops) - 1 || r->sample.alu != (arm->use == ALU) ||
        r->sample.stored != stored)
        r->flags |= BAD_DATA;
    for (unsigned i = 0; i < RLJ_HOPS; ++i) {
        const bool active = i < arm->hops;
        const bool loads = active && arm->use != DRY && arm->use != STORE && arm->use != LINK;
        const uint32_t value = loads ? target_pc(i) : REPORT.decoy;
        const uint32_t link = active && arm->jump == JALR ?
            target_pc(i) - RLJ_TARGET + RLJ_JUMP + 8 : UINT32_MAX;

        if (r->sample.load[i] != value || r->sample.link[i] != link || frame[i] != target_pc(i) ||
            frame[RLJ_HOPS + i] != (i ? FRAME_SEED + i : stored))
            r->flags |= BAD_DATA;
    }
    const uint32_t a = r->sample.stamp[1] - r->sample.stamp[0];
    if (!accu_count_phase_cycles(r->sample.stamp, &r->clocks) || a - 1 != half)
        r->flags |= BAD_STAMPS;
    REPORT.flags |= r->flags;
}

/* A jump through the loaded value forces the CPU to consume it. With the line
 * resident, delays here expose instruction dependencies without a data refill. */
static unsigned expected_clocks(const struct arm *arm)
{
    /* VR4300 Table 3-1 and §§4.5.2, 4.6.5 predict one clock for
       adjacent target use. Hardware shows the same timing as the
       independent control when LW instead writes JALR's link register.
       Each hop issues two slots, the jump, its NOP and its target
       marker. The final branch and its NOP bring us to Count. */
    const bool interlock = !arm->gap && arm->use == TARGET;
    return (5 + interlock) * arm->hops + 3;
}

static void resident_lw_jump(struct accu_result *result)
{
    struct packet *const p = &REPORT;
    const uint32_t begin = TICKS_READ();
    *p = (struct packet){
        .magic = MAGIC, .version = 1, .stride = sizeof(struct row), .expected = ROWS,
        .runner = RLJ_CODE, .first_jump = RLJ_PC(accu_rlj_body) + RLJ_JUMP,
        .close = RLJ_PC(accu_rlj_close), .decoy = RLJ_PC(accu_rlj_decoy), .frame = RLJ_FRAME,
        .live = RLJ_LIVE, .arms = ARMS, .passes = PASSES,
    };

    const size_t bytes = 4 * (accu_rlj_end - accu_rlj_image);
    if (bytes > RLJ_CODE_MAX) {
        p->flags |= BAD_SETUP;
    } else {
        saved_status = C0_STATUS();
        status_armed = true;
        accu_on_cleanup(restore);
        C0_WRITE_STATUS(saved_status & ~1u);
        for (unsigned pass = 0; pass < PASSES; ++pass)
            for (unsigned i = 0; i < ARMS; ++i) {
                const unsigned index = pass & 1 ? ARMS - 1 - i : i;
                install(&arms[index], bytes);
                for (unsigned half = 0; half < HALVES; ++half)
                    measure(pass, index, half ^ (pass & 1));
            }
        restore();

        if (C0_STATUS() != saved_status)
            p->flags |= BAD_RESTORE;
    }
    p->elapsed = TICKS_READ() - begin;
    accu_probe_capture(ID, p, offsetof(struct packet, rows) + p->count * sizeof p->rows[0]);
    if (p->flags) {
        accu_exact(result, p->flags, 0);
        return;
    }

    accu_exact(result, p->count, p->expected);
    for (unsigned i = 0; i < p->count; ++i) {
        const struct row *const r = &p->rows[i];
        const unsigned expected = expected_clocks(&arms[r->arm]);
        accu_timing_check(result, r->clocks, expected, expected);
    }
}

ACCU_TEST_TABLE(accu_resident_lw_jump_tests) = {
    {ID, "cpu.resident-lw-register-jump (CPU clocks)", resident_lw_jump, .flags = ACCU_TEST_QUIET},
    {0},
};
