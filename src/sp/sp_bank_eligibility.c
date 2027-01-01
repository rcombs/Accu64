#include "sp_dma_response_address.h"
#include "sp_bank_eligibility_layout.h"
#include "scratch_code.h"
#include "test_policy.h"
#include "cpu/count_phase.h"

enum {
    SBE_ID = 2489, SBE_MAGIC = 0x53424531,
    BANK = 0x10000, REFRESH_ENABLE = 0x20000, ARM_COUNT = 12,
};
enum {
    LEADING, TRAILING, RETIRED, SHAM_TRAILING, SHAM_RETIRED,
    DATA_8, DATA_14, DATA_18, DATA_24, DATA_60, BUSY_18, SHAM_BUSY_18,
};
enum { BAD_PHASE = 1 << 12 };

struct bracket { uint32_t lo, hi; };
struct edge { uint32_t lo, hi, ri; };
struct sbe_trace {
    struct edge pre[SBE_PREFETCH], post[SBE_POSTFETCH];
    uint32_t gate;
    struct bracket release, irq;
    uint32_t cause;
    struct edge first_post;
    uint32_t stage;
};
struct sbe_row {
    uint32_t arm, bank;
    int32_t offset, edge_lo, edge_hi;
    uint32_t errors, sample, status, raw, mem, dram, rd_len, wr_len, pc;
    uint32_t payload[PAYLOAD_WORDS], guard_errors, acked;
    struct sbe_trace trace;
};
struct sbe_packet {
    uint32_t magic, version, profile, count, expected, stride, errors, period;
    uint32_t source, destination, dram_pc, offer_pc, sample_pc, end_pc, code, release_pc;
    uint32_t initial_ri, final_ri, vi_before[14], vi_after[14];
    struct sbe_row rows[];
};

enum { FAR_BEFORE = -160, AT_EDGE = -8, AFTER_EDGE = 8, LATE = 48, FAR_AFTER = 144 };
static const int16_t compact_offsets[] = {FAR_BEFORE, AT_EDGE, AFTER_EDGE, LATE, FAR_AFTER};
static const int16_t sweep_offsets[] = {
    FAR_BEFORE, -40, -24, -16, AT_EDGE, 0, AFTER_EDGE, 16, 24, 32, LATE, FAR_AFTER,
};

#define ARRAY_COUNT(a) (sizeof(a) / sizeof *(a))
#define PACKET (*(struct sbe_packet *)ACCU_SCRATCH(probe_packet))
#define CODE ACCU_SCRATCH(grant_release_code)
#define WORK ACCU_SCRATCH(dcr_work)

extern const uint32_t sbe_cpu[], sbe_release_pc[];
extern const uint32_t sbe_rsp[], sbe_rsp_early[], sbe_rsp_offer[], sbe_rsp_slots[], sbe_rsp_end[];
extern const uint32_t sbe_rsp_marker_init[], sbe_rsp_marker[], sbe_rsp_wait[], sbe_rsp_wait_end[];
typedef void sbe_run(volatile struct sbe_trace *, int32_t, uint32_t, void *);

_Static_assert(sizeof(struct sbe_trace) <= ACCU_dcr_work_BYTES &&
               SBE_CPU_BYTES <= ACCU_grant_release_code_BYTES &&
               ACCU_grant_release_code_OFFSET % 32 == 0, "SBE1 scratch placement");
_Static_assert(offsetof(struct sbe_trace, post) == SBE_POST &&
               offsetof(struct sbe_trace, gate) == SBE_GATE &&
               offsetof(struct sbe_trace, release) == SBE_RELEASE &&
               offsetof(struct sbe_trace, irq) == SBE_IRQ &&
               offsetof(struct sbe_trace, cause) == SBE_CAUSE &&
               offsetof(struct sbe_trace, first_post) == SBE_POST_FIRST &&
               offsetof(struct sbe_trace, stage) == SBE_STAGE &&
               sizeof(struct sbe_row) == 236 && offsetof(struct sbe_packet, rows) == 184 &&
               sizeof(struct sbe_packet) + 2 * ARM_COUNT * ARRAY_COUNT(sweep_offsets) *
                   sizeof(struct sbe_row) <= ACCU_probe_packet_BYTES, "SBE1 wire layout");

static bool phase(struct sbe_row *r, uint32_t initial)
{
    const struct sbe_trace *const s = &r->trace;
    const uint32_t anchor = s->pre[SBE_PREFETCH - 1].hi;
    const int period = SBE_REFRESH_PERIOD;
    int32_t lo = INT32_MIN, hi = INT32_MAX;
    int post_skip = 0;
    for (int i = 0; i < SBE_PREFETCH + SBE_POSTFETCH; ++i) {
        const struct edge *const e = i < SBE_PREFETCH ? &s->pre[i] : &s->post[i - SBE_PREFETCH];

        const int nominal = i < SBE_PREFETCH ? i - SBE_PREFETCH + 1 : i - SBE_PREFETCH + 2;
        const int32_t end = (int32_t)(e->hi - anchor);
        const int index = (end + (end < 0 ? -period / 2 : period / 2)) / period;
        /* If BANK held at the second opportunity, the post-read series
           can start one period later while keeping its observed parity. */
        if (i == SBE_PREFETCH) {
            post_skip = index - nominal;
            if (post_skip < 0 || post_skip > 1)
                return false;
        }
        const int steps = 1 - index;
        const int margin = 2 * (steps < 0 ? -steps : steps);
        const unsigned bank = r->bank ^ ((nominal & 1) == 0);
        if (index != nominal + post_skip ||
                ((e->ri ^ initial) & ~(uint32_t)BANK) || !!(e->ri & BANK) != bank ||
                !((int32_t)(e->hi - e->lo) > 0 && e->hi - e->lo < 96))
            return false;

        const int32_t low = (int32_t)(e->lo - anchor) + steps * period - margin;
        const int32_t high = end + steps * period + margin;
        if (low > lo)
            lo = low;
        if (high < hi)
            hi = high;
    }
    if (lo > hi || hi - lo > 48 ||
            ((s->first_post.ri ^ initial) & ~(uint32_t)BANK) ||
            !!(s->first_post.ri & BANK) != r->bank ||
            (int32_t)(s->first_post.lo - anchor) <= hi)
        return false;
    r->edge_lo = (int32_t)(anchor + lo - s->release.lo);
    r->edge_hi = (int32_t)(anchor + hi - s->release.lo);
    return true;
}

static void patch_rsp(const struct sbe_row *r)
{
    static const uint8_t data_slots[] = {8, 14, 18, 24, 60};
    const unsigned offer = sbe_rsp_offer - sbe_rsp;
    const unsigned slots = sbe_rsp_slots - sbe_rsp;
    imem[offer - 1] = r->arm == LEADING ? *sbe_rsp_marker : 0;
    imem[offer] = r->arm == SHAM_TRAILING || r->arm == SHAM_RETIRED ||
                  r->arm == SHAM_BUSY_18 ? 0 : *sbe_rsp_offer;
    for (unsigned i = 0; i <= RESPONSE_MAX_GAP; ++i)
        imem[slots + i] = 0;

    if (r->arm == TRAILING || r->arm == SHAM_TRAILING)
        imem[slots] = *sbe_rsp_marker;
    if (r->arm == RETIRED || r->arm == SHAM_RETIRED)
        for (unsigned i = 0; i < sbe_rsp_wait_end - sbe_rsp_wait; ++i)
            imem[slots + i] = sbe_rsp_wait[i];
    if (r->arm >= DATA_8 && r->arm <= DATA_60)
        imem[slots + data_slots[r->arm - DATA_8]] = 0x8c0f0000 | RESPONSE_DESTINATION;
    if (r->arm == BUSY_18 || r->arm == SHAM_BUSY_18)
        imem[slots + 18] = 0x400f3000;
    sync_bus();
}

static bool base_phase(int32_t offset)
{
    return offset <= -16 || offset >= 32;
}

static unsigned terminal_common(struct sbe_row *r, unsigned end_pc, uint32_t source, bool sham, bool marker)
{
    unsigned errors = 0;
    r->sample = dmem[RESULT_WORD];
    r->status = sp[4];
    r->raw = *mi;
    r->mem = sp[0];
    r->dram = sp[1];
    r->rd_len = sp[2];
    r->wr_len = sp[3];
    r->pc = *pc;

    if ((r->status & (SP_STATUS_HALTED | SP_STATUS_BROKE | DMA_FLAGS)) !=
            (SP_STATUS_HALTED | SP_STATUS_BROKE) || r->pc != end_pc)
        errors |= BAD_STOP;
    if (!!(r->raw & 1) != marker || !!(r->trace.cause & 0x400) != marker ||
            (marker && (r->trace.irq.hi - r->trace.irq.lo == 0 ||
                        r->trace.irq.hi - r->trace.irq.lo > 16)))
        errors |= BAD_IRQ;
    if ((!sham && (r->mem != RESPONSE_DESTINATION + ADDRESS_LENGTH || r->dram != source + ADDRESS_LENGTH)) ||
            (sham && ((r->mem != PRIME_LOCAL + 8 && r->mem != RESPONSE_DESTINATION) ||
                      (r->dram != PRIME_SOURCE + 8 && r->dram != source))) ||
            r->rd_len != 0xff8 || r->wr_len != 0xff8)
        errors |= BAD_CURSOR;

    for (unsigned i = 0; i < PAYLOAD_WORDS; ++i) {
        r->payload[i] = dmem[RESPONSE_DESTINATION / 4 + i];
        if (r->payload[i] != (!sham && i < ADDRESS_LENGTH / 4 ? tag(i) : GUARD))
            errors |= BAD_PAYLOAD;
    }
    r->guard_errors = (dmem[RESPONSE_DESTINATION / 4 - 1] != GUARD) |
                      (dmem[RESPONSE_DESTINATION / 4 + PAYLOAD_WORDS] != GUARD) << 1;
    if (r->guard_errors)
        errors |= BAD_PAYLOAD;
    sp[4] = SP_WSTATUS_CLEAR_INTR | SP_WSTATUS_CLEAR_BROKE;
    sync_bus();
    r->acked = *mi;
    return errors | ((r->acked & 1) ? BAD_IRQ : 0);
}

static unsigned terminal(struct sbe_row *r, unsigned end_pc)
{
    const bool sham = r->arm == SHAM_TRAILING || r->arm == SHAM_RETIRED || r->arm == SHAM_BUSY_18;
    const bool marker = r->arm <= SHAM_RETIRED;
    unsigned errors = terminal_common(r, end_pc, SOURCE, sham, marker);
    if ((marker && r->sample != RESPONSE_SHAM_VALUE) ||
            (r->arm == SHAM_BUSY_18 && r->sample) ||
            (r->arm == BUSY_18 && r->sample > 1))
        errors |= BAD_SHAM;

    if (r->arm >= DATA_8 && r->arm <= DATA_60) {
        const bool old_word = r->arm == DATA_8 ||
                              (r->offset == AT_EDGE && r->arm >= DATA_24) ||
                              (r->offset == AFTER_EDGE && r->arm == DATA_24);
        const bool new_word = (base_phase(r->offset) && r->arm >= DATA_24) ||
                              (r->offset == AFTER_EDGE && r->arm == DATA_60);
        if ((r->sample != GUARD && r->sample != tag(0)) ||
                (old_word && r->sample != GUARD) || (new_word && r->sample != tag(0)))
            errors |= BAD_SAMPLE_DATA;
    }

    if (r->arm == BUSY_18 && r->sample != 1)
        errors |= BAD_BUSY;
    return errors;
}

static unsigned launch_checks(struct sbe_row *r, uint32_t initial_ri)
{
    const struct sbe_trace *const s = &r->trace;
    if (s->stage != 2)
        return BAD_STAMP;
    unsigned errors = 0;
    if (s->release.lo - s->gate > 12 || !((s->release.hi - s->release.lo) < 48 &&
                                          s->release.hi != s->release.lo))
        errors |= BAD_STAMP;

    if (!phase(r, initial_ri))
        errors |= BAD_PHASE;
    return errors;
}

static unsigned observe(struct sbe_row *r, const struct sbe_packet *p)
{
    if (!prepare(ADDRESS_LENGTH))
        return BAD_SETUP;
    patch_rsp(r);
    volatile struct sbe_trace *const work = UncachedAddr(WORK);
    *work = (struct sbe_trace){0};
    ((sbe_run *)CODE)(work, r->offset, r->bank * BANK, CODE);
    r->trace = *work;

    unsigned errors = terminal(r, p->end_pc) | launch_checks(r, p->initial_ri);
    const struct sbe_trace *const s = &r->trace;
    if (!(errors & (BAD_STAMP | BAD_PHASE)) && r->arm == TRAILING) {
        const int32_t lo = (int32_t)(s->irq.lo - s->release.lo) - r->edge_hi;
        const int32_t hi = (int32_t)(s->irq.hi - s->release.lo) - r->edge_lo;
        if ((r->offset == FAR_BEFORE && hi >= 0) ||
                (r->offset == AT_EDGE && (lo > 0 || hi < 0)) ||
                (r->offset == AFTER_EDGE && lo <= 0) ||
                (r->offset == LATE && lo < 36) ||
                (r->offset == FAR_AFTER && lo < 128))
            errors |= BAD_PHASE;
    }
    return errors;
}

static void install_rsp(unsigned dram_pc)
{
    prepare_source();
    for (unsigned i = 0; i < sbe_rsp_end - sbe_rsp; ++i)
        imem[i] = sbe_rsp[i];
    imem[sbe_rsp_early - sbe_rsp] = 0;
    imem[dram_pc / 4] = *sbe_rsp_early;
    imem[64] = *sbe_rsp_marker_init;
    sync_bus();
}

static const struct sbe_row *arm_row(const struct sbe_packet *p, unsigned group,
                                     unsigned arm, unsigned bank)
{
    return &p->rows[(group * ARM_COUNT + arm) * 2 + (bank ^ ((group + arm) & 1))];
}

/* Observe which bank can accept service as the preceding request retires. The
 * final idle state alone loses the ordering at this boundary. */
static void score_retirement(struct accu_result *result, const struct sbe_packet *p)
{
    for (unsigned group = 0; group < p->count / (2 * ARM_COUNT); ++group)
        for (unsigned bank = 0; bank < 2; ++bank) {
            const struct sbe_row *const active = arm_row(p, group, RETIRED, bank);
            const struct sbe_row *const sham = arm_row(p, group, SHAM_RETIRED, bank);
            const int32_t age = active->offset;
            if (!base_phase(age) && age != AT_EDGE && age != AFTER_EDGE)
                continue;
            /* Both endpoints are the first positive Cause poll in the
               same sampler. Their difference is relative to each launch. */
            const int32_t excess = (int32_t)(active->trace.irq.hi - active->trace.release.lo) -
                                   (int32_t)(sham->trace.irq.hi - sham->trace.release.lo);
            if (age == AT_EDGE)
                accu_timing_check(result, excess, 52, 61);
            else if (age == AFTER_EDGE)
                accu_timing_check(result, excess, 36, 45);
            else
                accu_timing_check(result, excess, 17, 24);
        }
}

static void sp_bank_eligibility(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_rdp_sp_video(result))
        return;
    C0_WRITE_STATUS(C0_STATUS() & ~1u);

    volatile uint32_t *const mask = (void *)0xa430000cu;
    volatile const uint32_t *const ri = (void *)0xa4700010u;
    *mask = 0x5556; /* Clear all other MI masks and set SP. */
    const unsigned profile = accu_test_argument() != 0;
    const int16_t *const offsets = profile ? sweep_offsets : compact_offsets;
    const unsigned count = profile ? ARRAY_COUNT(sweep_offsets) : ARRAY_COUNT(compact_offsets);
    const size_t bytes = sizeof(PACKET) + 2 * ARM_COUNT * count * sizeof(struct sbe_row);
    struct sbe_packet *const p = &PACKET;
    memset(p, 0, bytes);
    p->magic = SBE_MAGIC;
    p->version = 1;
    p->profile = profile;
    p->expected = 2 * ARM_COUNT * count;
    p->stride = sizeof(struct sbe_row);
    p->period = SBE_REFRESH_PERIOD;
    p->source = SOURCE;
    p->destination = RESPONSE_DESTINATION;
    p->offer_pc = (sbe_rsp_offer - sbe_rsp) * 4;
    p->dram_pc = p->offer_pc - 5 * 4;
    p->sample_pc = (sbe_rsp_slots - sbe_rsp) * 4;
    p->end_pc = (sbe_rsp_end - sbe_rsp - 1) * 4;
    p->code = (uintptr_t)CODE;
    p->release_pc = p->code + (sbe_release_pc - sbe_cpu) * 4;

    if (!address_video(false) || !address_video_guard(device_state(), false)) {
        p->errors |= BAD_VIDEO;
        goto finished;
    }
    for (unsigned i = 0; i < 14; ++i)
        p->vi_before[i] = vi[i];
    p->initial_ri = *ri;
    if (!(p->initial_ri & REFRESH_ENABLE)) {
        p->errors |= BAD_SETUP;
        goto finished;
    }

    install_rsp(p->dram_pc);
    accu_install_code(CODE, sbe_cpu, SBE_CPU_BYTES);
    for (unsigned i = 0; i < count; ++i)
        for (unsigned arm = 0; arm < ARM_COUNT; ++arm)
            for (unsigned b = 0; b < 2; ++b) {
                struct sbe_row *const r = &p->rows[p->count++];
                r->offset = offsets[i];
                r->bank = b ^ ((i + arm) & 1);
                r->arm = arm;
                r->errors = observe(r, p);
                p->errors |= r->errors;
                if (r->errors & (BAD_SETUP | BAD_STOP))
                    goto finished;
            }
finished:
    for (unsigned i = 0; i < 14; ++i)
        p->vi_after[i] = vi[i];
    p->final_ri = *ri;

    if (!address_video_guard(device_state(), false) || ((p->initial_ri ^ p->final_ri) & ~(uint32_t)BANK))
        p->errors |= BAD_VIDEO;
    accu_probe_capture(SBE_ID, p, sizeof(*p) + p->count * sizeof(struct sbe_row));
    accu_exact(result, p->errors, 0);
    if (!p->errors)
        score_retirement(result, p);
}

static const struct accu_parameter_range ranges[] = {{1, 1, 1, "Full BANK phase sweep"}};
static const struct accu_parameters parameters = {.ranges = ranges, .range_count = 1};
const struct accu_test_meta accu_meta_2489 = {.parameters = &parameters};

#include "sp_word_cause_grid.inc"
#include "sp_word_bank_service.inc"
#include "sp_word_relative_retirement.inc"
#include "sp_word_offer_phase.inc"
#include "sp_1508_bank_publication.inc"
#include "sp_address_marker_cause_phase.inc"
#include "sp_refresh_packet_drain.inc"

ACCU_TEST_TABLE(accu_sp_bank_eligibility_tests) = {
    { SBE_ID, "rsp.dma-read-bank-eligibility", sp_bank_eligibility,
      .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_2489 },
    { SCG_ID, "rsp.dma-read-cause-grid (Count)", sp_word_cause_grid,
      .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_2490 },
    ACCU_EXPANSION_TEST(SWB_ID, "rsp.dma-read-bank-service (Count)", sp_word_bank_service,
                        .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_2494),
    { SBP_ID, "rsp.dma-address-bank-publication", sp_address_bank_publication,
      .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_2495 },
    { SMC_ID, "rsp.dma-address-marker-cause (Count)", sp_address_marker_cause_phase,
      .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_2496 },
    ACCU_EXPANSION_TEST(SPD_ID, "rsp.dma-refresh-packet-visibility", sp_refresh_packet_drain,
                        .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_2541),
    ACCU_EXPANSION_TEST(SWR_ID, "rsp.dma-length-local-retirement", sp_word_relative_retirement,
                        .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_2844),
    { SOP_ID, "rsp.dma-length-offer-phase (quarter Count)", sp_word_offer_phase,
      .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_2856 },
    { SRA_ID, "rsp.dma-length-local-acceptance", sp_length_acceptance,
      .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_4123 },
    {0},
};
