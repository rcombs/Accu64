#include "sp_target_dependency_score.h"
#include "sp_target_shift_score.h"

#define STD_PACKET (*(struct std_packet *)(void *)ACCU_SCRATCH(probe_packet))
_Static_assert(sizeof(struct std_packet) <= ACCU_probe_packet_BYTES, "SP dependency capture");
_Static_assert(CRF_LANDING + 6 * 4 <= 64 && 6 * 4 <= CRF_LANDING,
               "Disjoint copies of the target on one SP bank");

extern const uint32_t std_swap_copy[], std_add_copy[], std_overwrite[], sts_xor_copy[];

static void std_target_image(uint32_t image[16], unsigned consumer)
{
    const unsigned landing = CRF_LANDING / 4;
    const uint32_t *const body = crf_target_body + landing;
    memcpy(image, body, 4 * (crf_target_end - body));
    if (consumer == CRF_COPY_NOW)
        image[0] = *crf_first_copy;
    else if (consumer == CRF_COPY_GAP)
        image[1] = *crf_gap_copy;
    else if (consumer == STD_SWAP)
        image[0] = *std_swap_copy;
    else if (consumer == STD_ADDIU)
        image[0] = *std_add_copy;
    else if (consumer == STD_WAW)
        image[0] = *std_overwrite;
    else if (consumer == STS_XOR)
        image[0] = *sts_xor_copy;
    memcpy(image + landing, image, 4 * (crf_target_end - body));
}

static void std_install_targets(unsigned consumer)
{
    uint32_t image[16] = {0};
    std_target_image(image, consumer);
    accu_install_code((void *)CRF_TARGET, image, sizeof image);
    write_sp_code(CRF_TARGET_IMEM, image, sizeof image / 4);
}

#include "sp_target_shift.inc"

static void std_capture(struct accu_result *result)
{
    struct std_packet *const p = &STD_PACKET;
    p->elapsed = C0_COUNT() - p->elapsed;
    size_t bytes = offsetof(struct std_packet, row) + p->count * sizeof p->row[0];
    if (p->version == 2) {
        sts_finish(result);
        p->failures |= STS_PACKET.failures;
        bytes = sizeof *p + sts_capture_bytes(&STS_PACKET);
    }
    accu_probe_capture(STD_ID, p, bytes);
}

static void sp_target_dependency(struct accu_result *result)
{
    const unsigned parameter = accu_test_argument();
    if (parameter >= STS_FORWARD) {
        sp_target_shift(result, parameter);
        return;
    }
    struct std_packet *const p = &STD_PACKET;
    *p = (struct std_packet){.magic = 0x53544431, .version = 1, .id = STD_ID,
                             .parameter = accu_test_argument(), .elapsed = C0_COUNT()};
    accu_after_cleanup(std_capture);
    if (!crf_prepare(result, &p->origin) ||
        crf_target_end - crf_target_body != CRF_LANDING / 4 + 6 ||
        crf_origin_end - crf_origin_body != 2) {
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
    const uint32_t cached_origin[] = {0, crf_origin_body[0], crf_origin_body[1]};
    accu_install_code((void *)CRF_ORIGIN, cached_origin, sizeof cached_origin);
    for (unsigned visit = 0; visit < STD_ROWS; ++visit) {
        const unsigned cell = p->parameter ? STD_ROWS - 1 - visit : visit;
        struct std_row *const row = &p->row[p->count++];
        struct crf_row *const r = &row->raw;
        r->source = cell >= STD_CACHED_ROWS;
        r->target = CRF_IMEM;
        r->phase = cell % STD_PHASES;
        if (r->source) {
            r->consumer = (cell - STD_CACHED_ROWS) / STD_PHASES;
            row->offset = CRF_LANDING;
        } else {
            const unsigned slice = cell / (STD_CONSUMERS * STD_PHASES);
            r->consumer = cell / STD_PHASES % STD_CONSUMERS;
            row->offset = slice / STD_HISTORIES ? 0 : CRF_LANDING;
            row->spacer = slice % STD_HISTORIES;
        }
        std_install_targets(r->consumer);
        /* Only the first PC into the warmed origin changes. Both visits
         * issue the JR and its MFC0 at the same instruction addresses. */
        const uintptr_t source = r->source ? CRF_ORIGIN_IMEM : CRF_ORIGIN + 4 * (1 - row->spacer);
        crf_run_visit(r, p->origin, std_gate_phase(row), CRF_SHAM, CRF_TARGET_IMEM + row->offset, source);
        r->failures = std_score_visit(row, p->origin);
        p->failures |= r->failures;
    }
    p->busy_after = accu_refresh_devices_busy();
    if (p->busy_after)
        p->failures |= CRF_BAD_SETUP;
    if (!p->failures)
        p->failures |= std_bank_match(p);
    if (!p->failures) {
        p->version = 2;
        sts_run(parameter ? STS_REVERSE : STS_FORWARD, true);
        p->failures |= STS_PACKET.failures;
    }
    accu_exact(result, p->failures, 0);
}

static const struct accu_parameter_range std_ranges[] = {
    {0, 0, 1, "Forward dependency matrix"}, {1, 1, 1, "Reciprocal dependency matrix"},
    {STS_FORWARD, STS_REVERSE, 1, "Posted SP store before the cached redirect"},
    {STS_DISTANCE_FORWARD, STS_DISTANCE_REVERSE, 1, "SP store distance and reciprocal code/data banks"},
    {STS_TAIL_FORWARD, STS_TAIL_REVERSE, 1, "SP store release at longer distances"},
};
static const struct accu_parameters std_parameters = {.ranges = std_ranges, .range_count = sizeof std_ranges / sizeof std_ranges[0]};
const struct accu_test_meta accu_meta_4069 = {.parameters = &std_parameters};
