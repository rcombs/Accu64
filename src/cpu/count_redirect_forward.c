#include "accu64.h"
#include "count_redirect_forward_score.h"
#include "fault.h"
#include "probe_capture.h"
#include "probe_devices.h"
#include "rdram_fixtures.h"
#include "refresh.h"
#include "scratch_code.h"
#include "test_policy.h"

#include <rdk.h>
#include <string.h>

#define CRF_WORK (*(struct crf_live *)(void *)CRF_LIVE)
#define CRF_PACKET (*(struct crf_packet *)(void *)ACCU_SCRATCH(probe_packet))

_Static_assert(sizeof(struct crf_live) == CRF_DONE + 4 &&
               offsetof(struct crf_live, count) == CRF_CLOCKS &&
               offsetof(struct crf_live, target) == CRF_TARGET_CLOCK &&
               offsetof(struct crf_live, pre_tag) == CRF_PRE_TAG &&
               offsetof(struct crf_live, cpu_origin) == CRF_CPU_ORIGIN &&
               CRF_LIVE == ACCU_SCRATCH_BASE + ACCU_count_target_live_OFFSET &&
               sizeof(struct crf_live) <= ACCU_count_target_live_BYTES &&
               sizeof(struct crf_packet) <= ACCU_probe_packet_BYTES,
               "Count redirect scratch and capture layout");
_Static_assert((CRF_ORIGIN_IMEM & 31) == (CRF_ORIGIN & 31) &&
               (CRF_TARGET_IMEM & 31) == (CRF_TARGET & 31) &&
               (CRF_TARGET_DMEM & 31) == (CRF_TARGET & 31) &&
               (CRF_ALIAS & 0x3fff) == (CRF_TARGET & 0x3fff) &&
               (CRF_SHAM & 0x3fff) != (CRF_TARGET & 0x3fff),
               "All target opcodes keep their positions within the line");

extern const uint32_t crf_runner[], crf_runner_end[], crf_origin_body[], crf_origin_end[];
extern const uint32_t crf_target_body[], crf_target_end[], crf_first_copy[], crf_gap_copy[];

static const volatile uint32_t *const ri_refresh = (void *)0xa4700010u;
static const volatile uint32_t *const vi = (void *)0xa4400000u;

static void write_sp_code(uintptr_t address, const uint32_t *words, unsigned count)
{
    volatile uint32_t *destination = (void *)address;
    for (unsigned i = 0; i < count; ++i)
        destination[i] = words[i];
    __asm__ volatile("sync" ::: "memory");
}

static void install_target(unsigned target, unsigned consumer)
{
    uint32_t image[16] = {0};
    memcpy(image, crf_target_body, 4 * (crf_target_end - crf_target_body));
    if (consumer == CRF_COPY_NOW)
        image[CRF_LANDING / 4] = *crf_first_copy;
    if (consumer == CRF_COPY_GAP)
        image[CRF_LANDING / 4 + 1] = *crf_gap_copy;
    /* Prime the same cached tags even when the CPU executes the SP copy. */
    accu_install_code((void *)CRF_TARGET, image, sizeof image);
    if (target >= CRF_IMEM)
        write_sp_code(target == CRF_IMEM ? CRF_TARGET_IMEM : CRF_TARGET_DMEM, image, sizeof image / 4);
}

static void capture_forward(struct accu_result *result)
{
    (void)result;
    struct crf_packet *const p = &CRF_PACKET;
    p->elapsed = C0_COUNT() - p->elapsed;
    accu_probe_capture(CRF_ID, p, offsetof(struct crf_packet, row) + p->count * sizeof p->row[0]);
}

static bool crf_prepare(struct accu_result *result, uint32_t *origin)
{
    if (!accu_guard_rcp_origin(origin) || !accu_probe_claim_sp_video(result) ||
        !accu_probe_quiet_ntsc_video() || crf_target_end - crf_target_body > 16 ||
        crf_runner_end - crf_runner > 0x480 / 4)
        return false;
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    return true;
}

static void crf_install_images(void)
{
    static const uint32_t inert[16] = {0};
    accu_install_code((void *)CRF_RUNNER, crf_runner, 4 * (crf_runner_end - crf_runner));
    const unsigned origin_words = crf_origin_end - crf_origin_body;
    accu_install_code((void *)CRF_ORIGIN, crf_origin_body, 4 * origin_words);
    write_sp_code(CRF_ORIGIN_IMEM, crf_origin_body, origin_words);
    accu_install_code((void *)CRF_ALIAS, inert, sizeof inert);
    accu_install_code((void *)CRF_SHAM, inert, sizeof inert);
}

static void crf_run_visit(struct crf_row *r, uint32_t origin, unsigned gate, unsigned fill,
                          uintptr_t target_pc, uintptr_t source_pc)
{
    CRF_WORK = (struct crf_live){.cpu_origin = origin, .phase = gate, .fill = fill};
    r->ri_before = *ri_refresh;
    ((void (*)(struct crf_live *, uintptr_t, uintptr_t))CRF_RUNNER)(&CRF_WORK, target_pc, source_pc);
    r->ri_after = *ri_refresh;
    r->timed = CRF_WORK;
}

static void count_redirect_forward(struct accu_result *result)
{
    static const uintptr_t target_pc[] = {CRF_TARGET, CRF_TARGET, CRF_TARGET_IMEM, CRF_TARGET_DMEM};
    struct crf_packet *const p = &CRF_PACKET;
    *p = (struct crf_packet){.magic = 0x43524631, .version = 1, .id = CRF_ID,
                             .parameter = accu_test_argument(), .elapsed = C0_COUNT()};
    accu_after_cleanup(capture_forward);
    if (!crf_prepare(result, &p->origin)) {
        p->failures = CRF_BAD_SETUP;
        accu_exact(result, p->failures, 0);
        return;
    }
    p->vi_control = vi[0];
    p->hstart = vi[9];
    p->vstart = vi[10];
    p->busy_before = accu_refresh_devices_busy();
    if (p->busy_before || p->vi_control || p->hstart || p->vstart != 0x03ff0000u)
        p->failures |= CRF_BAD_SETUP;

    crf_install_images();
    for (unsigned visit = 0; visit < CRF_ROWS; ++visit) {
        const unsigned cell = p->parameter ? CRF_ROWS - 1 - visit : visit;
        const unsigned source = cell / (CRF_TARGETS * CRF_CONSUMERS * CRF_PHASES);
        const unsigned target = cell / (CRF_CONSUMERS * CRF_PHASES) % CRF_TARGETS;
        const unsigned consumer = cell / CRF_PHASES % CRF_CONSUMERS;
        const unsigned phase = cell % CRF_PHASES;
        struct crf_row *const r = &p->row[p->count++];
        *r = (struct crf_row){.source = source, .target = target, .consumer = consumer, .phase = phase};
        install_target(target, consumer);
        crf_run_visit(r, p->origin, phase, target == CRF_COLD_NEXT ? CRF_ALIAS : CRF_SHAM,
                      target_pc[target] + CRF_LANDING, source ? CRF_ORIGIN_IMEM : CRF_ORIGIN);
        r->failures = crf_score_visit(r, p->origin);
        p->failures |= r->failures;
    }
    p->busy_after = accu_refresh_devices_busy();
    if (p->busy_after)
        p->failures |= CRF_BAD_SETUP;
    if (!p->failures)
        p->failures |= crf_bank_match(p);
    accu_exact(result, p->failures, 0);
}

static const struct accu_parameter_range crf_ranges[] = {
    {0, 0, 1, "Forward matrix"}, {1, 1, 1, "Reciprocal matrix"},
};
static const struct accu_parameters crf_parameters = {.ranges = crf_ranges, .range_count = 2};
const struct accu_test_meta accu_meta_4068 = {.parameters = &crf_parameters};

#include "sp_target_dependency.inc"

ACCU_TEST_TABLE(accu_count_redirect_forward_tests) = {
    {CRF_ID, "cpu.count-redirect-forwarding (CPU clocks)", count_redirect_forward,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_RCP_PHASE_ENTRY, .meta = &accu_meta_4068},
    {STD_ID, "cpu.sp-target-dependency (CPU clocks)", sp_target_dependency,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_RCP_PHASE_ENTRY, .meta = &accu_meta_4069},
    {0},
};
