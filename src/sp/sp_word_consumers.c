#include "cpu/count_phase.h"
#include "fault.h"
#include "probe_capture.h"
#include "probe_devices.h"
#include "rdram_fixtures.h"
#include "refresh.h"
#include "scratch_code.h"
#include "sp_cpu_timing_layout.h"
#include "sp_word_consumers_layout.h"
#include "test_policy.h"

#include <rdk.h>
#include <stddef.h>

enum { VERSION, STATUS, DMEM, RESIDENT, TARGETS };
enum { SHAM, WORD, UNSIGNED, LEFT_FULL, LEFT_PART, RIGHT_FULL, RIGHT_PART, COP1, FORMS };
enum {
    ID = 4166, MAGIC = 0x4d574331, /* MWC1 */
    PHASES = 6, ROWS = TARGETS * FORMS * PHASES, REVERSE = 2,
    VERSION_WORD = 0x02020102, STATUS_WORD = 0x4081,
    RI_BANK = 0x10000, RI_CONFIG = 0x007e3634, CU1_FR = 0x24000000,
    BAD_SETUP = 1, BAD_PHASE = 2, BAD_DATA = 4, BAD_TIMING = 8,
};

#define DMEM_ADDR 0xa4000a00u
#define RI_REFRESH (*(volatile const uint32_t *)0xa4700010)
#define DATA_WORD UINT32_C(0x96c38137)
#define GUARD UINT32_C(0x4273bc95)
#define GPR_SEED (((uint64_t)MWC_GPR_HIGH << 32) | MWC_GPR_LOW)

struct observation { uint32_t stamp[6], edge[2]; uint64_t gpr; uint32_t fpr, witness; };
struct plan {
    uint32_t entry, address, seed, origin, phase, span;
    struct observation *observation;
};
typedef void runner(const struct plan *, unsigned, uintptr_t);

struct row {
    uint32_t target, form, phase, flags, clocks, reserved;
    struct observation sample;
};
struct packet {
    uint32_t magic, version, profile, count, flags, origin, code, entry;
    uint32_t word[TARGETS], ri[2], sp[2], sr, elapsed, have_fpr, restored;
    uint32_t guard[4];
    uint64_t saved_fpr;
    struct row rows[ROWS];
};

#define REPORT (*(struct packet *)ACCU_SCRATCH(probe_packet))
extern const uint32_t sp_cpu_clock_wide[], mwc_bodies[FORMS][MWC_BODY_BYTES / 4];
static volatile const uint32_t *const version = (void *)0xa4300004u;
static volatile uint32_t *const dmem = (void *)DMEM_ADDR;

_Static_assert(offsetof(struct plan, entry) == SCT_TARGET && offsetof(struct plan, address) == SCT_DATA &&
               offsetof(struct plan, seed) == SCT_SEED && offsetof(struct plan, origin) == SCT_ORIGIN &&
               offsetof(struct plan, phase) == SCT_PHASE && offsetof(struct plan, span) == SCT_SPAN &&
               offsetof(struct plan, observation) == SCT_SAMPLE &&
               offsetof(struct observation, edge) == SCT_EDGE && offsetof(struct observation, gpr) == SCT_VALUE &&
               offsetof(struct observation, fpr) == MWC_FPR_RESULT && offsetof(struct observation, witness) == MWC_WITNESS,
               "SCT1 wide sampler ABI");
_Static_assert(offsetof(struct packet, rows) == 104 && sizeof(struct row) == 72 &&
               sizeof REPORT <= ACCU_probe_packet_BYTES, "MWC1 packet layout");
_Static_assert(SCT_CODE_OFFSET + SCT_RUNNER_BYTES <= MWC_BODY_OFFSET &&
               MWC_BODY_OFFSET + MWC_BODY_BYTES <= MWC_DATA_OFFSET - 16 &&
               MWC_DATA_OFFSET + 16 <= ACCU_PROBE_PACKET_OFFSET &&
               MWC_BODY_OFFSET + MWC_BODY_BYTES - SCT_CODE_OFFSET <= 0x4000 &&
               (MWC_BODY_OFFSET & 31) == 0 && (MWC_DATA_OFFSET & 15) == 0, "Fixed disjoint instruction and data spans");

static uint64_t signed_word(uint32_t word)
{
    return (uint64_t)(int64_t)(int32_t)word;
}

static uint64_t expected_gpr(unsigned form, uint32_t word)
{
    /* VR4300 UM Ch. 16. Big-endian LWL+1 replaces the high three bytes.
       LWR+2 replaces the low three and keeps the old upper GPR bits. */
    switch (form) {
    case WORD:
    case LEFT_FULL:
    case RIGHT_FULL:
        return signed_word(word);
    case UNSIGNED:
        return word;
    case LEFT_PART:
        return signed_word((word << 8) | (MWC_GPR_LOW & 0xff));
    case RIGHT_PART:
        return (GPR_SEED & ~UINT64_C(0xffffff)) | (word >> 8);
    default:
        return GPR_SEED;
    }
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
    const uint32_t word = p->word[r->target];
    if (r->sample.gpr != expected_gpr(r->form, word) ||
        r->sample.fpr != (r->form == COP1 ? word : MWC_FPR_SEED) || r->sample.witness != MWC_MARK)
        r->flags |= BAD_DATA;
}

static void measure(struct packet *p)
{
    const uintptr_t addresses[TARGETS] = {(uintptr_t)version, (uintptr_t)SP_STATUS, DMEM_ADDR,
                                         (uintptr_t)accu_scratch + MWC_DATA_OFFSET};
    for (unsigned i = 0; i < ROWS; ++i) {
        const unsigned k = p->profile == REVERSE ? ROWS - 1 - i : i;
        struct row *const r = &p->rows[p->count++];
        r->phase = k % PHASES;
        r->form = k / PHASES % FORMS;
        r->target = k / (PHASES * FORMS);
        if (i % PHASES == 0)
            accu_install_code((void *)(uintptr_t)p->entry, mwc_bodies[r->form], MWC_BODY_BYTES);

        /* The sampler reads this plan and fills both instruction spans.
           For the resident arm its aligned primer warms the KSEG0 line.
           The fresh RI edge follows all warming and priming accesses. */
        const struct plan plan = {
            .entry = p->entry, .address = addresses[r->target], .seed = MWC_GPR_LOW,
            .origin = p->origin, .phase = r->phase, .span = MWC_BODY_BYTES, .observation = &r->sample,
        };
        ((runner *)(uintptr_t)p->code)(&plan, 0, p->code);
        check_sample(p, r);
        p->flags |= r->flags;
    }
}

static struct row *cell(struct packet *p, unsigned target, unsigned form, unsigned phase)
{
    const unsigned index = (target * FORMS + form) * PHASES + phase;
    return &p->rows[p->profile == REVERSE ? ROWS - 1 - index : index];
}

static void grade(struct packet *p)
{
    static const uint8_t word_clocks[TARGETS][3] = {
        [VERSION] = {28, 29, 29},
        [STATUS] = {39, 39, 40},
        [DMEM] = {45, 45, 46},
        [RESIDENT] = {18, 18, 18},
    };
    /* Score both anchors at each realized phase to reject a common
       delay. Each other opcode must then match the sampled LW. The
       resident data row repeats the contrast without external service. */
    for (unsigned target = 0; target < TARGETS; ++target)
        for (unsigned phase = 0; phase < PHASES; ++phase) {
            const struct row *const lw = cell(p, target, WORD, phase);
            for (unsigned form = SHAM; form < FORMS; ++form) {
                struct row *const r = cell(p, target, form, phase);
                const int measured = form <= WORD ? (int)r->clocks : (int)r->clocks - (int)lw->clocks;
                const int expected = form == SHAM ? 18 : form == WORD ? word_clocks[target][phase % 3] : 0;
                if (!accu_timing_in_range(measured, expected, expected))
                    r->flags |= BAD_TIMING;
                p->flags |= r->flags;
            }
        }
}

static void restore(void)
{
    if (REPORT.have_fpr) {
        __asm__ volatile("ldc1 $f12,%0" :: "m"(REPORT.saved_fpr) : "memory");
        uint64_t restored;
        __asm__ volatile("sdc1 $f12,%0" : "=m"(restored) :: "memory");
        REPORT.restored = restored == REPORT.saved_fpr;
        if (!REPORT.restored)
            REPORT.flags |= BAD_SETUP;
    }
    accu_probe_restore_rdp_sp_video();
}

static void capture(struct accu_result *result)
{
    REPORT.elapsed = TICKS_READ() - REPORT.elapsed;
    accu_probe_capture(ID, &REPORT, offsetof(struct packet, rows) + REPORT.count * sizeof(struct row));
    if (result->kind != ACCU_FAULT)
        accu_exact_scored(result, REPORT.flags, BAD_TIMING);
}

/* VR4300 UM Ch. 16 leaves uncached LL undefined. All selected external
   arms are non-destructive single word responses. */
static void test(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    if (!accu_probe_claim_rdp_sp_video(result))
        return;
    const uint32_t begin = TICKS_READ();
    C0_WRITE_STATUS((C0_STATUS() & ~1u) | CU1_FR);
    struct packet *const p = &REPORT;
    accu_probe_clear_buffers(p, sizeof *p);
    p->magic = MAGIC;
    p->version = 1;
    p->profile = accu_test_argument();
    p->code = (uintptr_t)accu_scratch + SCT_CODE_OFFSET;
    p->entry = (uintptr_t)accu_scratch + MWC_BODY_OFFSET;
    p->elapsed = begin;
    p->sr = C0_STATUS();
    accu_after_cleanup(capture);
    if ((p->sr & CU1_FR) != CU1_FR || !accu_guard_rcp_origin(&p->origin) ||
        !accu_probe_quiet_ntsc_video() || accu_refresh_devices_busy()) {
        p->flags = BAD_SETUP;
        return;
    }

    __asm__ volatile("sdc1 $f12,%0" : "=m"(p->saved_fpr) :: "memory");
    p->have_fpr = 1;
    accu_on_cleanup(restore);
    *SP_STATUS = SP_WSTATUS_SET_SIG0 | SP_WSTATUS_SET_SIG7;
    __asm__ volatile("sync" ::: "memory");
    p->word[VERSION] = *version;
    p->word[STATUS] = p->sp[0] = *SP_STATUS;
    p->ri[0] = RI_REFRESH;
    if (p->word[VERSION] != VERSION_WORD || p->word[STATUS] != STATUS_WORD ||
        (p->ri[0] & ~RI_BANK) != RI_CONFIG) {
        p->flags = BAD_SETUP;
        return;
    }

    volatile uint32_t *const warm = (void *)(accu_scratch + MWC_DATA_OFFSET);
    /* Initialize the warm RDRAM control before the runner's cached
       primer. SP DMEM and both guards are restored by the fixture. */
    warm[-1] = dmem[-1] = GUARD;
    warm[0] = dmem[0] = DATA_WORD;
    warm[1] = dmem[1] = ~GUARD;
    __asm__ volatile("sync" ::: "memory");
    p->word[DMEM] = p->word[RESIDENT] = DATA_WORD;
    accu_install_code((void *)(uintptr_t)p->code, sp_cpu_clock_wide, SCT_RUNNER_BYTES);
    measure(p);

    p->ri[1] = RI_REFRESH;
    p->sp[1] = *SP_STATUS;
    p->guard[0] = dmem[-1];
    p->guard[1] = dmem[1];
    p->guard[2] = warm[-1];
    p->guard[3] = warm[1];
    if (*version != p->word[VERSION] || p->sp[1] != p->sp[0] ||
        ((p->ri[1] ^ p->ri[0]) & ~RI_BANK) || accu_refresh_devices_busy())
        p->flags |= BAD_SETUP;
    if (dmem[0] != DATA_WORD || warm[0] != DATA_WORD ||
        p->guard[0] != GUARD || p->guard[1] != ~GUARD ||
        p->guard[2] != GUARD || p->guard[3] != ~GUARD)
        p->flags |= BAD_DATA;
    if (!p->flags)
        grade(p);
}

static const struct accu_parameter_range ranges[] = {{1, REVERSE, 1, "Word consumers in reciprocal order"}};
static const struct accu_parameters parameters = {.ranges = ranges, .range_count = 1};
const struct accu_test_meta accu_meta_4166 = {.parameters = &parameters};

ACCU_TEST_TABLE(accu_sp_word_consumers_tests) = {
    {ID, "rcp.word-consumers (CPU clocks)", test,
     .flags = ACCU_TEST_RCP_PHASE_ENTRY | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_4166},
    {0},
};
