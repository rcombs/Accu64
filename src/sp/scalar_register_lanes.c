#include "cpu/count_phase.h"
#include "fault.h"
#include "probe_capture.h"
#include "probe_devices.h"
#include "rdram_fixtures.h"
#include "refresh.h"
#include "scratch_code.h"
#include "test_policy.h"
#include "scalar_register_lanes_layout.h"
#include "sp_cpu_timing_layout.h"

#include <rdk.h>
#include <stddef.h>
#include <string.h>

enum { SHAM, WORD, BYTE, UBYTE, HALF, UHALF, OPERATIONS };
enum { DELAYED_USE, IMMEDIATE_USE, TRAIN };
enum { VERSION, STATUS, PATTERN };
enum {
    MI_ID = 4159, SP_ID = 4160, SEM_ID = 4161, MAGIC = 0x4d524c31, /* MRL1 */
    PHASES = 6, LANES = 14, CELLS = LANES * MRL_SHAPES * PHASES,
    MAX_ROWS = 2 * CELLS, REVERSE = 2,
    MI_VERSION_VALUE = 0x02020102, SP_STATUS_VALUE = 0x4081,
    RI_BANK = 0x10000, RI_CONFIG = 0x007e3634,
    BAD_SETUP = 1, BAD_PHASE = 2, BAD_DATA = 4, BAD_TIMING = 8,
};

#define DMEM_WORD 0xa4000a00u
#define PATTERN_WORD 0x96c28137u
#define SEED 0x4963a52du
#define GUARD 0x4273bc95u

static const uintptr_t targets[] = {0xa4300004u, 0xa4040010u, DMEM_WORD};
static const struct lane { uint8_t op, offset; } lanes[LANES] = {
    {SHAM, 0}, {WORD, 0},
    {BYTE, 0}, {BYTE, 1}, {BYTE, 2}, {BYTE, 3},
    {UBYTE, 0}, {UBYTE, 1}, {UBYTE, 2}, {UBYTE, 3},
    {HALF, 0}, {HALF, 2}, {UHALF, 0}, {UHALF, 2},
};
extern const uint32_t sp_cpu_clock[];
extern const uint32_t mrl_bodies[OPERATIONS][MRL_SHAPES][MRL_BODY_BYTES / 4];

struct sample { uint32_t stamp[6], edge[2], signature; };
struct plan {
    uint32_t entry, address, seed, origin, phase, span;
    struct sample *sample;
};
typedef void runner(const struct plan *, unsigned, uintptr_t);
struct row {
    uint32_t target, mode, lane, phase, flags, clocks, expected;
    struct sample sample;
};
struct packet {
    uint32_t magic, version, id, profile, count, flags, origin, code, entry;
    uint32_t word[3], ri[2], status[2], elapsed, guard[2];
    struct row rows[MAX_ROWS];
};
#define REPORT (*(struct packet *)ACCU_SCRATCH(probe_packet))

_Static_assert(offsetof(struct plan, entry) == SCT_TARGET && offsetof(struct plan, address) == SCT_DATA &&
               offsetof(struct plan, seed) == SCT_SEED && offsetof(struct plan, origin) == SCT_ORIGIN &&
               offsetof(struct plan, phase) == SCT_PHASE && offsetof(struct plan, span) == SCT_SPAN &&
               offsetof(struct plan, sample) == SCT_SAMPLE && offsetof(struct sample, edge) == SCT_EDGE &&
               offsetof(struct sample, signature) == SCT_VALUE, "SCT1 sampler ABI");
_Static_assert(sizeof REPORT <= ACCU_probe_packet_BYTES && sizeof(struct row) == 64 &&
               offsetof(struct packet, rows) == 76, "MRL1 capture layout");
_Static_assert(SCT_CODE_OFFSET + SCT_RUNNER_BYTES <= MRL_TARGET_OFFSET &&
               MRL_TARGET_OFFSET + MRL_BODY_BYTES <= ACCU_PROBE_PACKET_OFFSET &&
               MRL_TARGET_OFFSET + MRL_BODY_BYTES - SCT_CODE_OFFSET <= 0x4000 &&
               (MRL_TARGET_OFFSET & 31) == 0, "Fixed, nonconflicting cached instruction images");

static uint32_t operand(struct lane lane, uint32_t word)
{
    /* VR4300 UM §3.2.2 and LB/LBU/LH/LHU give the big-endian lane
       and extension. Test whether the RCP supplies the aligned word. */
    uint32_t value = lane.op == SHAM ? SEED : word;
    if (lane.op == BYTE || lane.op == UBYTE) {
        value = (word >> (24 - 8 * lane.offset)) & 0xff;
        if (lane.op == BYTE)
            value = (value ^ 0x80) - 0x80;
    } else if (lane.op == HALF || lane.op == UHALF) {
        value = (word >> (16 - 8 * lane.offset)) & 0xffff;
        if (lane.op == HALF)
            value = (value ^ 0x8000) - 0x8000;
    }
    return value;
}

static uint32_t signature(struct lane lane, unsigned mode, uint32_t word)
{
    const uint32_t value = operand(lane, word);
    const uint32_t upper = lane.op != UBYTE && lane.op != UHALF && (value >> 31) ? UINT32_MAX : 0;
    const uint32_t peer = mode == TRAIN ? value : SEED;
    return (((value + (peer << 3)) ^ (peer << 7)) + (peer << 11)) ^ upper;
}

static void install(struct row *r)
{
    const struct lane lane = lanes[r->lane];
    uint32_t body[MRL_BODY_BYTES / 4];
    memcpy(body, mrl_bodies[lane.op][r->mode], sizeof body);
    /* Each actual load has an immediate of zero in the source image.
       Keep the aligned base even for a lane at +1, +2 or +3. */
    if (r->mode == TRAIN)
        for (unsigned i = 1; i < 4; ++i)
            body[i] |= lane.offset;
    body[0] |= lane.offset;
    accu_install_code((void *)(uintptr_t)REPORT.entry, body, sizeof body);
}

static void check_sample(const struct packet *p, struct row *r)
{
    const uint32_t *const stamp = r->sample.stamp;
    const uint32_t *const edge = r->sample.edge;
    const uint32_t age = stamp[2] - edge[1];
    if (!accu_count_phase_cycles(stamp, &r->clocks) || r->clocks > 1000 ||
        accu_count_phase_elapsed(stamp[2], p->origin, stamp[1] - stamp[0] - 1) != r->phase ||
        edge[1] - edge[0] > 128 || age < SCT_RI_AGE || age > SCT_RI_AGE + 64)
        r->flags |= BAD_PHASE;
    r->expected = signature(lanes[r->lane], r->mode, p->word[r->target]);
    if (r->sample.signature != r->expected)
        r->flags |= BAD_DATA;
}

static void measure(struct row *r)
{
    const struct plan plan = {
        .entry = REPORT.entry, .address = targets[r->target], .seed = SEED,
        .origin = REPORT.origin, .phase = r->phase, .span = MRL_BODY_BYTES, .sample = &r->sample,
    };
    /* The runner loads this plan and warms both copied spans before
       priming the aligned target. The fresh BANK edge is the last
       external access before the phase gate and the Count triplet. */
    ((runner *)(uintptr_t)REPORT.code)(&plan, 0, REPORT.code);
    check_sample(&REPORT, r);
    REPORT.flags |= r->flags;
}

static struct row *cell(struct packet *p, unsigned target, unsigned mode, unsigned lane, unsigned phase)
{
    const unsigned index = ((target * MRL_SHAPES + mode) * LANES + lane) * PHASES + phase;
    return &p->rows[p->profile == REVERSE ? p->count - 1 - index : index];
}

static void grade(struct packet *p)
{
    /* The two Count halves share the same absolute signatures. Grade
       the no-read and LW anchors as well as each signed lane-minus-LW
       contrast so a common extra stall cannot hide in the subtraction. */
    static const uint8_t word_clocks[][MRL_SHAPES][3] = {
        [VERSION] = {{28, 29, 29}, {29, 30, 30}, {61, 62, 62}},
        [STATUS] = {{39, 39, 40}, {40, 40, 41}, {103, 104, 104}},
        [PATTERN] = {{45, 45, 46}, {46, 46, 47}, {127, 128, 128}},
    };
    for (unsigned offset = 0; offset < p->count / CELLS; ++offset)
        for (unsigned mode = 0; mode < MRL_SHAPES; ++mode)
            for (unsigned phase = 0; phase < PHASES; ++phase) {
                const struct row *const word = cell(p, offset, mode, 1, phase);
                for (unsigned lane = 0; lane < LANES; ++lane) {
                    struct row *const r = cell(p, offset, mode, lane, phase);
                    const int measured = lane < 2 ? (int)r->clocks : (int)r->clocks - (int)word->clocks;
                    const int expected = lane == 0 ? 18 : lane == 1 ? word_clocks[r->target][mode][phase % 3] : 0;
                    if (!accu_timing_in_range(measured, expected, expected))
                        r->flags |= BAD_TIMING;
                    p->flags |= r->flags;
                }
            }
}

static void capture(struct accu_result *result)
{
    REPORT.elapsed = TICKS_READ() - REPORT.elapsed;
    accu_probe_capture(REPORT.id, &REPORT, offsetof(struct packet, rows) + REPORT.count * sizeof(struct row));
    if (result->kind != ACCU_FAULT)
        accu_exact_scored(result, REPORT.flags, BAD_TIMING);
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
    const bool external = id == SP_ID;
    const unsigned count = external ? MAX_ROWS : CELLS;
    const unsigned profile = accu_test_argument();
    const unsigned first = external ? STATUS : VERSION;
    const uint32_t begin = TICKS_READ();
    accu_probe_clear_buffers(&REPORT, sizeof REPORT);
    REPORT.magic = MAGIC;
    REPORT.version = 1;
    REPORT.id = id;
    REPORT.profile = profile;
    REPORT.code = (uintptr_t)accu_scratch + SCT_CODE_OFFSET;
    REPORT.entry = (uintptr_t)accu_scratch + MRL_TARGET_OFFSET;
    REPORT.elapsed = begin;
    accu_after_cleanup(capture);

    if (!accu_guard_rcp_origin(&REPORT.origin) || !accu_probe_quiet_ntsc_video() ||
        accu_refresh_devices_busy()) {
        REPORT.flags = BAD_SETUP;
        return;
    }
    volatile uint32_t *const data = (void *)DMEM_WORD;
    volatile const uint32_t *const version = (void *)targets[VERSION];
    /* Claiming SP parks it and clears its signals. Use signals 7 and 0
       to give SP_STATUS two distinct low bytes, including a signed LB.
       The shared SP cleanup restores the incoming status and memory. */
    if (external) {
        *SP_STATUS = SP_WSTATUS_SET_SIG7 | SP_WSTATUS_SET_SIG0;
        __asm__ volatile("sync" ::: "memory");
    }
    REPORT.word[VERSION] = *version;
    REPORT.word[STATUS] = REPORT.status[0] = *SP_STATUS;
    REPORT.ri[0] = *(volatile const uint32_t *)0xa4700010;
    /* The standard refresh cadence leaves the complete timed body
       inside the quiet interval following the observed rising edge. */
    if (REPORT.word[VERSION] != MI_VERSION_VALUE ||
        REPORT.status[0] != (external ? SP_STATUS_VALUE : 1u) ||
        (REPORT.ri[0] & ~RI_BANK) != RI_CONFIG) {
        REPORT.flags = BAD_SETUP;
        return;
    }
    if (external) {
        data[-1] = GUARD;
        data[0] = PATTERN_WORD;
        data[1] = ~GUARD;
        REPORT.word[PATTERN] = PATTERN_WORD;
    }

    accu_install_code((void *)(uintptr_t)REPORT.code, sp_cpu_clock, SCT_RUNNER_BYTES);
    for (unsigned i = 0; i < count; ++i) {
        const unsigned k = profile == REVERSE ? count - 1 - i : i;
        struct row *const r = &REPORT.rows[REPORT.count++];
        r->target = first + k / CELLS;
        r->mode = k / (PHASES * LANES) % MRL_SHAPES;
        r->lane = k / PHASES % LANES;
        r->phase = k % PHASES;
        if (i % PHASES == 0)
            install(r);
        measure(r);
    }
    REPORT.status[1] = *SP_STATUS;
    REPORT.ri[1] = *(volatile const uint32_t *)0xa4700010;
    if (external) {
        REPORT.guard[0] = data[-1];
        REPORT.guard[1] = data[1];
        if (data[0] != PATTERN_WORD || REPORT.guard[0] != GUARD || REPORT.guard[1] != (uint32_t)~GUARD)
            REPORT.flags |= BAD_DATA;
    }
    if (*version != REPORT.word[VERSION] || REPORT.status[1] != REPORT.status[0] ||
        ((REPORT.ri[1] ^ REPORT.ri[0]) & ~RI_BANK) || accu_refresh_devices_busy())
        REPORT.flags |= BAD_SETUP;
    if (!REPORT.flags)
        grade(&REPORT);
}

static void mi_lanes(struct accu_result *result) { run(result, MI_ID); }
static void sp_lanes(struct accu_result *result) { run(result, SP_ID); }

/* SP_SEMAPHORE is destructive. Its cleared/held cases have a separate
   verdict and do not share the timed runner, whose prime is itself a read. */
enum { SEM_MAGIC = 0x4d525332, SEM_CASES = 2 * (LANES - 1) }; /* MRS2 */
struct sem_row { uint32_t lane, held, primer, value, sticky, cleared; };
struct sem_packet {
    uint32_t magic, version, profile, count, flags, entry, saved, have_saved, restored, elapsed;
    struct sem_row rows[SEM_CASES];
};
#define SEM_REPORT (*(struct sem_packet *)ACCU_SCRATCH(probe_packet))
static volatile uint32_t *const semaphore = (void *)0xa404001cu;
extern const uint32_t mrl_sem_body[8];

static void sem_clear(void)
{
    *semaphore = 0;
    __asm__ volatile("sync" ::: "memory");
}

static void sem_restore(void)
{
    if (SEM_REPORT.have_saved) {
        sem_clear();
        if (SEM_REPORT.saved == 1)
            (void)*semaphore;
        SEM_REPORT.restored = *semaphore;
        if (!SEM_REPORT.saved)
            sem_clear();
    }
    accu_probe_restore_sp_video();
}

static void sem_grade(struct sem_packet *p)
{
    if (!p->have_saved || p->saved > 1 || p->saved != p->restored || p->count != SEM_CASES)
        p->flags |= BAD_SETUP;
    for (unsigned i = 0; i < p->count; ++i) {
        const struct sem_row *const r = &p->rows[i];
        if (r->primer || r->value != operand(lanes[r->lane], r->held) ||
            r->sticky != 1 || r->cleared)
            p->flags |= BAD_DATA;
    }
}

static void sem_capture(struct accu_result *result)
{
    SEM_REPORT.elapsed = TICKS_READ() - SEM_REPORT.elapsed;
    if (result->kind != ACCU_FAULT) {
        sem_grade(&SEM_REPORT);
        accu_exact(result, SEM_REPORT.flags, 0);
    }
    accu_probe_capture(SEM_ID, &SEM_REPORT, offsetof(struct sem_packet, rows) +
                       SEM_REPORT.count * sizeof(struct sem_row));
}

static void sem_lanes(struct accu_result *result)
{
    if (!accu_probe_claim_sp_video(result))
        return;
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    struct sem_packet *const p = &SEM_REPORT;
    *p = (struct sem_packet){
        .magic = SEM_MAGIC, .version = 1, .profile = accu_test_argument(),
        .entry = (uintptr_t)accu_scratch + MRL_TARGET_OFFSET, .elapsed = TICKS_READ(),
    };
    accu_on_cleanup(sem_restore);
    accu_after_cleanup(sem_capture);
    p->saved = *semaphore;
    p->have_saved = true;

    typedef uint32_t read_lane(unsigned unused, uintptr_t address);
    for (unsigned i = 0; i < SEM_CASES; ++i) {
        const unsigned k = p->profile == REVERSE ? SEM_CASES - 1 - i : i;
        struct sem_row *const r = &p->rows[p->count++];
        r->lane = 1 + k / 2;
        r->held = k % 2;
        const struct lane lane = lanes[r->lane];
        uint32_t body[8];
        memcpy(body, mrl_sem_body, sizeof body);
        body[0] = mrl_bodies[lane.op][DELAYED_USE][0] | lane.offset;
        accu_install_code((void *)(uintptr_t)p->entry, body, sizeof body);
        sem_clear();
        if (r->held)
            r->primer = *semaphore;
        r->value = ((read_lane *)(uintptr_t)p->entry)(0, (uintptr_t)semaphore);
        r->sticky = *semaphore;
        sem_clear();
        r->cleared = *semaphore;
    }
}

static const struct accu_parameter_range ranges[] = {{1, REVERSE, 1, "All lanes in reciprocal order"}};
static const struct accu_parameters parameters = {.ranges = ranges, .range_count = 1};
const struct accu_test_meta accu_meta_4159 = {.parameters = &parameters};
const struct accu_test_meta accu_meta_4160 = {.parameters = &parameters};
const struct accu_test_meta accu_meta_4161 = {.parameters = &parameters};

ACCU_TEST_TABLE(accu_scalar_register_lanes_tests) = {
    {MI_ID, "mi.version-scalar-lanes (CPU clocks)", mi_lanes,
     .flags = ACCU_TEST_RCP_PHASE_ENTRY | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_4159},
    {SP_ID, "sp.status-scalar-lanes (CPU clocks)", sp_lanes,
     .flags = ACCU_TEST_RCP_PHASE_ENTRY | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_4160},
    {SEM_ID, "sp.semaphore-scalar-lanes", sem_lanes,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_4161},
    {0},
};
