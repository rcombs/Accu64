#include "fault.h"
#include "probe_capture.h"
#include "probe_devices.h"
#include "rdram_fixtures.h"
#include "refresh.h"
#include "scratch_code.h"
#include "test_policy.h"
#include "cpu/count_phase.h"
#include "sp_cpu_timing_layout.h"
#include "sp_narrow_load_layout.h"

#include <rdk.h>
#include <stddef.h>

enum { OP_REG, OP_LB, OP_LBU, OP_LH, OP_LHU, OP_WORD, OP_COUNT };
enum {
    ID = 4008, MAGIC = 0x534e4c31, PHASES = 6, LOCATIONS = 3,
    SINGLE_SB = 2 * OP_COUNT, LOOP_REG, LOOP_LBU, LOOP_SB, CASES,
    ROWS = CASES * LOCATIONS * PHASES,
    BAD_DEVICE = 1, BAD_IMAGE = 2, BAD_DATA = 4, BAD_PHASE = 8,
    BAD_RESULT = 16, BAD_TIMING = 32,
    CACHED_TARGET_OFFSET = 0x2000 + SNL_CODE_OFFSET,
};

#define DMEM 0xa4000000u
#define IMEM 0xa4001000u
#define RI_BANK 0x10000u
#define RI_ENABLE 0x20000u
#define GUARD UINT32_C(0x647e2a51)

extern const uint32_t sp_cpu_clock[];
#define BODY_SET(shape) \
    snl_##shape##_reg[], snl_##shape##_lb[], snl_##shape##_lbu[], \
    snl_##shape##_lh[], snl_##shape##_lhu[], snl_##shape##_lw[]
extern const uint32_t BODY_SET(single), BODY_SET(burst);
#undef BODY_SET
extern const uint32_t snl_single_sb[], snl_loop_reg[], snl_loop_lbu[], snl_loop_sb[];
#define BODIES(shape) \
    snl_##shape##_reg, snl_##shape##_lb, snl_##shape##_lbu, snl_##shape##_lh, snl_##shape##_lhu, snl_##shape##_lw
static const uint32_t *const images[CASES] = {
    BODIES(single), BODIES(burst), snl_single_sb, snl_loop_reg, snl_loop_lbu, snl_loop_sb,
};
#undef BODIES

struct snl_observation { uint32_t stamp[6], edge[2], value; };
struct snl_plan {
    uint32_t target, data, seed, origin, phase, span;
    struct snl_observation *sample;
};
typedef void snl_runner(const struct snl_plan *, unsigned unused, uintptr_t runner);
struct snl_row {
    struct snl_observation sample;
    uint32_t clocks, word_after, flags, expected_clocks;
};
struct snl_state { uint32_t status, pc, full, busy, interrupt, video, ri; };
struct snl_packet {
    uint32_t magic, version, profile, count, flags, origin, elapsed, code;
    struct snl_state before, after;
    struct snl_row rows[ROWS];
};
#define PACKET (*(struct snl_packet *)ACCU_SCRATCH(probe_packet))

_Static_assert(offsetof(struct snl_plan, target) == SCT_TARGET && offsetof(struct snl_plan, data) == SCT_DATA &&
               offsetof(struct snl_plan, seed) == SCT_SEED && offsetof(struct snl_plan, origin) == SCT_ORIGIN &&
               offsetof(struct snl_plan, phase) == SCT_PHASE && offsetof(struct snl_plan, span) == SCT_SPAN &&
               offsetof(struct snl_plan, sample) == SCT_SAMPLE &&
               offsetof(struct snl_observation, edge) == SCT_EDGE &&
               offsetof(struct snl_observation, value) == SCT_VALUE,
               "Shared SCT1 phase runner layout");
_Static_assert(SCT_CODE_OFFSET + SCT_RUNNER_BYTES <= CACHED_TARGET_OFFSET &&
               CACHED_TARGET_OFFSET + SNL_BODY_BYTES <= ACCU_PROBE_PACKET_OFFSET &&
               SNL_CODE_OFFSET + SNL_BODY_BYTES <= SCT_CHAIN_OFFSET - 4 &&
               (CACHED_TARGET_OFFSET & 0x3fff) + SNL_BODY_BYTES <= 0x4000 &&
               !(SNL_CODE_OFFSET & 31) && !(SNL_BODY_BYTES & 31),
               "Disjoint fixed code and data footprints");
_Static_assert(offsetof(struct snl_packet, rows) == 88 && sizeof(struct snl_row) == 52 &&
               sizeof(PACKET) <= ACCU_probe_packet_BYTES, "SNL1 trace layout");

static volatile const uint32_t *const sp = (void *)0xa4040000u;
static volatile const uint32_t *const pc = (void *)0xa4080000u;
static volatile const uint32_t *const mi = (void *)0xa4300008u;
static volatile const uint32_t *const vi = (void *)0xa4400000u;
static volatile const uint32_t *const ri = (void *)0xa4700010u;
static volatile uint32_t *const data = (void *)(DMEM + SCT_CHAIN_OFFSET);
static const uint32_t input[] = {
    UINT32_C(0x91c3a5fe), UINT32_C(0x957a604d), UINT32_C(0xc7296ad4), UINT32_C(0x84391f72),
};

static struct snl_state snl_state(void)
{
    return (struct snl_state){sp[4], *pc, sp[5], sp[6], *mi & 1, vi[0], *ri};
}

static bool quiet(struct snl_state state)
{
    return (state.status & 0xdu) == 1 && !state.full && !state.busy && !state.interrupt &&
           !(state.video & 3) && (state.ri & RI_ENABLE) && !accu_refresh_devices_busy();
}

static bool has_store(unsigned which)
{
    return which == SINGLE_SB || which == LOOP_SB;
}

static uint32_t expected_word(unsigned which)
{
    /* #1262 checks the SP port's full shifted word on CPU subword
       stores. A lane-zero SB of this seed zeroes the other lanes. */
    return has_store(which) ? (uint32_t)SNL_STORE_BYTE << 24 : input[0];
}

static uint32_t operand(unsigned op, unsigned lane, uint32_t first)
{
    /* VR4300 UM §3.2.2 and the individual load entries specify
       big-endian lane selection, alignment and sign extension. */
    if (op == OP_REG)
        return SNL_STORE_BYTE;
    if (op == OP_WORD)
        return lane ? input[lane] : first;
    if (op == OP_LB || op == OP_LBU) {
        const uint32_t byte = (first >> (24 - 8 * lane)) & 255;
        return op == OP_LB ? (byte ^ 128) - 128 : byte;
    }
    const uint32_t half = ((lane < 2 ? first : input[1]) >> (lane & 1 ? 0 : 16)) & 0xffff;
    return op == OP_LH ? (half ^ 0x8000) - 0x8000 : half;
}

static uint32_t expected_value(unsigned which)
{
    const uint32_t first = expected_word(which);
    if (which >= LOOP_REG) {
        const uint32_t byte = operand(which == LOOP_REG ? OP_REG : OP_LBU, 0, first);
        uint32_t value = 0;
        for (unsigned i = 0; i < SNL_ITERATIONS; ++i)
            value = (value << 1) ^ (byte ^ (byte & 0x5a));
        return value;
    }
    const unsigned op = which == SINGLE_SB ? OP_LBU : which % OP_COUNT;
    const unsigned tail = which >= OP_COUNT && which < SINGLE_SB ? op : OP_REG;
    const uint32_t a = operand(op, 0, first), b = operand(tail, 1, first);
    const uint32_t c = operand(tail, 2, first), d = operand(tail, 3, first);
    return ((a ^ (b << 1)) + (c << 3)) ^ (d << 5);
}

static bool check_data(uint32_t word)
{
    return data[-1] == GUARD && data[0] == word && data[1] == input[1] && data[2] == input[2] &&
           data[3] == input[3] && data[4] == GUARD;
}

static void prepare_image(uintptr_t target, const uint32_t *source)
{
    if (target < 0xa0000000u) {
        accu_install_code((void *)target, source, SNL_BODY_BYTES);
    } else {
        volatile uint32_t *const code = (void *)target;
        for (unsigned i = 0; i < SNL_BODY_BYTES / 4; ++i)
            code[i] = source[i];
        __asm__ volatile("sync" ::: "memory");
    }
}

static bool check_image(uintptr_t target, const uint32_t *source)
{
    const volatile uint32_t *const code = UncachedAddr((void *)target);
    for (unsigned i = 0; i < SNL_BODY_BYTES / 4; ++i)
        if (code[i] != source[i])
            return false;
    return true;
}

static unsigned snl_check_phase(const struct snl_plan *plan, uint32_t *clocks)
{
    const struct snl_observation *const m = plan->sample;
    const uint32_t age = m->stamp[2] - m->edge[1];
    const unsigned half = m->stamp[1] - m->stamp[0] - 1u;
    /* A timed-out runner leaves the Count triplets empty. A real
       BANK bracket may end at zero when free-running Count wraps. */
    if (!accu_count_phase_cycles(m->stamp, clocks) || *clocks > 5000 ||
        m->edge[1] - m->edge[0] > 128 ||
        age < SCT_RI_AGE || age > SCT_RI_AGE + 64 ||
        2 * ((m->stamp[2] - plan->origin) % 3u) + half != plan->phase)
        return BAD_PHASE;
    return 0;
}

static void visit(uintptr_t target, unsigned which, unsigned phase)
{
    struct snl_row *const row = &PACKET.rows[PACKET.count++];
    /* Separate setup writes and checks from the fixed sampler. It
       reads the plan before warming and waits past an observed BANK
       edge. Stack, body installation, and logs stay outside the stamps. */
    data[0] = input[0];
    __asm__ volatile("sync" ::: "memory");
    const struct snl_plan plan = {
        .target = target, .data = (uintptr_t)data, .seed = SNL_STORE_BYTE,
        .origin = PACKET.origin, .phase = phase,
        .span = target < 0xa0000000u ? SNL_BODY_BYTES : 0, .sample = &row->sample,
    };
    ((snl_runner *)(uintptr_t)PACKET.code)(&plan, 0, PACKET.code);
    row->word_after = data[0];
    row->flags |= snl_check_phase(&plan, &row->clocks);
    if (row->sample.value != expected_value(which))
        row->flags |= BAD_RESULT;
    if (!check_data(expected_word(which)))
        row->flags |= BAD_DATA;
    PACKET.flags |= row->flags;
}

static void measure(bool reverse)
{
    const uintptr_t targets[LOCATIONS] = {
        DMEM + SNL_CODE_OFFSET, IMEM + SNL_CODE_OFFSET, (uintptr_t)accu_scratch + CACHED_TARGET_OFFSET,
    };
    data[-1] = data[4] = GUARD;
    for (unsigned i = 0; i < 4; ++i)
        data[i] = input[i];
    for (unsigned i = 0; i < CASES; ++i) {
        const unsigned which = reverse ? CASES - 1 - i : i;
        for (unsigned j = 0; j < LOCATIONS; ++j) {
            const uintptr_t target = targets[reverse ? LOCATIONS - 1 - j : j];
            prepare_image(target, images[which]);
            if (!check_image(target, images[which])) {
                PACKET.flags |= BAD_IMAGE;
                return;
            }
            for (unsigned k = 0; k < PHASES; ++k)
                visit(target, which, reverse ? PHASES - 1 - k : k);
            if (!check_image(target, images[which]))
                PACKET.flags |= BAD_IMAGE;
        }
    }
}

static void grade(bool reverse)
{
    struct signature { uint16_t sp, cached[3]; };
    static const struct signature timing[] = {
        {395, {18, 18, 18}},        /* Straight-line register control. */
        {422, {45, 46, 45}},        /* One isolated load, every width. */
        {503, {129, 128, 127}},     /* Four loads, every width. */
        {428, {51, 50, 51}},        /* One preceding SB and LBU. */
        {3485, {121, 121, 121}},    /* Eight register-only iterations. */
        {4133, {800, 801, 801}},    /* Three LBUs per iteration. */
        {4181, {847, 849, 848}},    /* Same loop with SB before LBU. */
    };
    /* Each uncached absolute cost falls by one clock per residue.
       Both Count halves have the same timings. Compare the absolute
       tuple, including its register control, so matching differences
       cannot hide offsetting errors in fetch or load service. */
    for (unsigned i = 0; i < PACKET.count; ++i) {
        const unsigned cell = reverse ? ROWS - 1 - i : i;
        const unsigned which = cell / (LOCATIONS * PHASES);
        const unsigned loc = cell / PHASES % LOCATIONS;
        const unsigned residue = cell % PHASES % 3;
        const unsigned kind = which >= SINGLE_SB ? 3 + which - SINGLE_SB :
                              which % OP_COUNT == OP_REG ? 0 : which < OP_COUNT ? 1 : 2;
        struct snl_row *const row = &PACKET.rows[i];
        const struct signature *const reference = &timing[kind];
        row->expected_clocks = loc == LOCATIONS - 1 ? reference->cached[residue] : reference->sp - residue;
        if (!accu_timing_in_range(row->clocks, row->expected_clocks, row->expected_clocks))
            row->flags |= BAD_TIMING;
        PACKET.flags |= row->flags;
    }
}

#include "sp_narrow_store_fetch.inc"
#include "sp_posted_store_distance.inc"
#include "sp_imem_store_stream.inc"
#include "sp_consumer_spacing.inc"
#include "sp_store_phase.inc"
#include "sp_consumer_endpoint.inc"
#include "sp_read_pairs.inc"
#include "sp_redirect_store.inc"
#include "sp_prebranch_window.inc"
#include "sp_store_read.inc"
#include "sp_local_read_write.inc"
#include "sp_redirect_multiply.inc"
#include "sp_sustained_mixed.inc"
#include "sp_product_store_return.inc"
#include "sp_return_caller_phase.inc"
#include "sp_return_lsu_followers.inc"
#include "sp_local_resident.inc"

static void test(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    const unsigned profile = accu_test_argument();
    const bool psr_scope = profile >= PSR_FORWARD && profile <= PSR_LOAD_REVERSE;
    const bool product_store = !profile || psr_scope;
    const uint32_t status = product_store ? sp[4] : 0;
    const uint32_t mask = product_store ? mi[1] : 0;
    if (!accu_probe_claim_sp_video(result))
        return;
    if (product_store)
        psr_save(status, mask);

    if (psr_scope) {
        psr_run((void *)ACCU_SCRATCH(probe_packet), profile);
        return;
    }
    if (profile == SNF_FORWARD || profile == SNF_REVERSE) {
        snf_run(result, profile);
        return;
    }
    if (profile == SPD_FORWARD || profile == SPD_REVERSE) {
        spd_run(result, profile);
        return;
    }
    if (profile == STT_FORWARD || profile == STT_REVERSE) {
        stt_run(result, profile);
        return;
    }
    if (profile == SPU_FORWARD || profile == SPU_REVERSE) {
        spu_run(result, profile);
        return;
    }
    if (profile == STP_FORWARD || profile == STP_REVERSE) {
        stp_run(result, profile);
        return;
    }
    if (profile == SRP_FORWARD || profile == SRP_REVERSE) {
        srp_run(result, profile);
        return;
    }
    if (profile == SRTD_FORWARD || profile == SRTD_REVERSE) {
        srtd_run(result, profile);
        return;
    }
    if (profile == SRI_FORWARD || profile == SRI_REVERSE) {
        sri_run(result, profile);
        return;
    }
    if (profile == LRW_FORWARD || profile == LRW_REVERSE) {
        lrw_run(result, profile);
        return;
    }
    if (profile == SRM_FORWARD || profile == SRM_REVERSE) {
        srm_run(result, profile);
        return;
    }
    if (profile == SMX_FORWARD || profile == SMX_REVERSE) {
        smx_run(result, profile);
        return;
    }
    accu_probe_clear_buffers(&PACKET, sizeof PACKET);
    PACKET.magic = MAGIC;
    PACKET.version = 2;
    PACKET.profile = profile;
    PACKET.code = (uintptr_t)(accu_scratch + SCT_CODE_OFFSET);
    PACKET.elapsed = TICKS_READ();
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    if (!accu_probe_quiet_ntsc_video())
        PACKET.flags |= BAD_DEVICE;
    PACKET.before = snl_state();
    if (!quiet(PACKET.before))
        PACKET.flags |= BAD_DEVICE;
    if (!accu_guard_rcp_origin(&PACKET.origin))
        PACKET.flags |= BAD_PHASE;
    if (!PACKET.flags) {
        accu_install_code((void *)(uintptr_t)PACKET.code, sp_cpu_clock, SCT_RUNNER_BYTES);
        measure(PACKET.profile == ACCU_RECIPROCAL_REVERSE);
    }
    PACKET.after = snl_state();
    if (!quiet(PACKET.after) || PACKET.before.status != PACKET.after.status ||
        PACKET.before.pc != PACKET.after.pc || ((PACKET.before.ri ^ PACKET.after.ri) & ~RI_BANK))
        PACKET.flags |= BAD_DEVICE;
    if (!PACKET.flags)
        grade(PACKET.profile == ACCU_RECIPROCAL_REVERSE);
    size_t bytes = offsetof(struct snl_packet, rows) + PACKET.count * sizeof(struct snl_row);
    if (!profile && !(PACKET.flags & ~BAD_TIMING)) {
        struct spd_packet *const appended = (void *)((uint8_t *)&PACKET + bytes);
        bytes += spd_collect(appended, profile);
        PACKET.version = 3;
        PACKET.flags |= appended->flags;
    }
    if (PACKET.version == 3 && !(PACKET.flags & ~BAD_TIMING)) {
        struct spu_packet *const appended = (void *)((uint8_t *)&PACKET + bytes);
        bytes += spu_collect(appended, profile);
        PACKET.version = 4;
        PACKET.flags |= appended->flags;
    }
    if (PACKET.version == 4 && !(PACKET.flags & ~BAD_TIMING)) {
        PACKET.version = 5;
        psr_run((void *)((uint8_t *)&PACKET + bytes), profile);
        return;
    }
    PACKET.elapsed = TICKS_READ() - PACKET.elapsed;
    accu_probe_capture(ID, &PACKET, bytes);
    accu_exact_scored(result, PACKET.flags, BAD_TIMING);
}

static const struct accu_parameter_range ranges[] = {
    {ACCU_RECIPROCAL_FORWARD, ACCU_RECIPROCAL_COMPACT, 1, "Narrow loads in forward, reverse or compact order"},
    {SNF_FORWARD, SNF_REVERSE, 1, "Posted store and likely branch cuts in forward or reverse order"},
    {SPD_FORWARD, SPD_REVERSE, 1, "Posted store distance in forward or reverse order"},
    {STT_FORWARD, STT_REVERSE, 1, "Cross-bank stores and store trains in forward or reverse order"},
    {SPU_FORWARD, SPU_REVERSE, 1, "Post-load consumer spacing in forward or reverse order"},
    {STP_FORWARD, STP_REVERSE, 1, "SP store phase in forward or reverse order"},
    {SRP_FORWARD, SRP_REVERSE, 1, "SP read pairs in forward or reverse order"},
    {SRTD_FORWARD, SRTD_REVERSE, 1, "SP redirect and store turnaround in forward or reverse order"},
    {SRI_FORWARD, SRI_REVERSE, 1, "SP paired store and read composition in forward or reverse order"},
    {LRW_FORWARD, LRW_REVERSE, 1, "SP local load and store in forward or reverse order"},
    {SRM_FORWARD, SRM_REVERSE, 1, "SP redirect and multiply overlap in forward or reverse order"},
    {SMX_FORWARD, SMX_REVERSE, 1, "Cold sustained IMEM groups in forward or reverse order"},
    {PSR_FORWARD, PSR_REVERSE, 1, "IMEM product stores and return in forward or reverse order"},
    {PSR_PREFIX_FORWARD, PSR_PREFIX_REVERSE, 1, "One to four IMEM store-and-return calls in forward or reverse order"},
    {PSR_LOAD_FORWARD, PSR_LOAD_REVERSE, 1, "IMEM return reload placement in forward or reverse order"},
};
static const struct accu_parameters parameters = {.ranges = ranges, .range_count = sizeof ranges / sizeof *ranges};
const struct accu_test_meta accu_meta_4008 = {.parameters = &parameters};

ACCU_TEST_TABLE(accu_sp_narrow_load_tests) = {
    {PBW_ID, "sp.prebranch-fetch-window (CPU clocks)", pbw_test,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI | ACCU_TEST_RCP_PHASE_ENTRY,
     .meta = &accu_meta_4151},
    {ID, "sp.narrow-loads", test,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI | ACCU_TEST_RCP_PHASE_ENTRY,
     .meta = &accu_meta_4008},
    {PCP_ID, "sp.imem-call-predecessor", pcp_test,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI | ACCU_TEST_RCP_PHASE_ENTRY,
     .meta = &accu_meta_4147},
    {LSF_ID, "sp.imem-return-lsu", lsf_test,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI | ACCU_TEST_RCP_PHASE_ENTRY,
     .meta = &accu_meta_4148},
    {RSL_HALTED_ID, "sp.resident-local-turn-halted (CPU clocks)", rsl_halted,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI | ACCU_TEST_RCP_PHASE_ENTRY,
     .meta = &accu_meta_4149},
    {RSL_RUNNING_ID, "sp.resident-local-turn-running (CPU clocks)", rsl_running,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI | ACCU_TEST_RCP_PHASE_ENTRY,
     .meta = &accu_meta_4150},
    {CEP_ID, "sp.imem-consumer-endpoint (CPU clocks)", cep_test,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI | ACCU_TEST_RCP_PHASE_ENTRY,
     .meta = &accu_meta_4152},
    {0},
};
