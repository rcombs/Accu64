/* Reuse MRQ4's slot-12 RSP image. The installed CPU gate changes only
   when clear-HALT is issued and never reads RI with either DMA live. */
#include "cpu/count_phase.h"
#include "rdram/ri_own_strobe_fit.h"
#include "test_policy.h"

#define PREOFFER_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.30.medium_phase")))
#define PREOFFER_DATA __attribute__((section(".rodata.accu64.after_scopes.final.30.medium_phase")))

enum { PREOFFER_MAGIC = 0x4d525135, PREOFFER_SLOT = 12, PREOFFER_BYTES = 16 }; /* MRQ5 */

static const uint8_t preoffer_delays[] PREOFFER_DATA = {64, 68, 72, 76, 80, 96, 128, 192};
enum { PREOFFER_PER_VISIT = PREOFFER_ANCHORS * 2 * sizeof preoffer_delays,
       PREOFFER_ROWS = VISITS * PREOFFER_PER_VISIT,
       PREOFFER_OBSERVER = 1, PREOFFER_OBSERVER_REVERSE,
       PREOFFER_REPEAT_STEPS = 24, PREOFFER_GUARD_STEPS = 2,
       PREOFFER_SHOT_LOW = 2953, PREOFFER_SHOT_PHASES = 6, PREOFFER_SHOT_STEPS = 7 * PREOFFER_SHOT_PHASES,
       PREOFFER_OBSERVER_CELLS = 2 * (PREOFFER_REPEAT_STEPS + PREOFFER_GUARD_STEPS + PREOFFER_SHOT_STEPS + 2),
       PREOFFER_OBSERVER_ROWS = VISITS * PREOFFER_OBSERVER_CELLS, PREOFFER_BAD_CONFIRM = 256 };

struct preoffer_row {
    struct latch_row latch;
    struct preoffer_phase phase;
};
struct preoffer_sites { uint32_t release, poll, shot, guard_before, guard_after; };
extern const uint32_t accu_medium_preoffer_cpu_release[], accu_medium_preoffer_cpu_poll[];
extern const uint32_t accu_medium_preoffer_cpu_shot[];
extern const uint32_t accu_medium_preoffer_cpu_guard_before[], accu_medium_preoffer_cpu_guard_after[];
static const struct accu_parameter_range preoffer_ranges[] = {
    {PREOFFER_OBSERVER, PREOFFER_OBSERVER, 1, "Stopped VI BANK observers"},
    {PREOFFER_OBSERVER_REVERSE, PREOFFER_OBSERVER_REVERSE, 1, "Stopped VI BANK observers, reverse first"},
};
static const struct accu_parameters preoffer_parameters = {
    .ranges = preoffer_ranges, .range_count = sizeof preoffer_ranges / sizeof *preoffer_ranges,
};
const struct accu_test_meta accu_meta_medium_preoffer = {.parameters = &preoffer_parameters};
_Static_assert(sizeof(struct preoffer_row) == 596 &&
               sizeof report + PREOFFER_OBSERVER_ROWS * sizeof(struct preoffer_row) +
                   sizeof(struct preoffer_sites) <= ACCU_probe_packet_BYTES,
               "MRQ5 wire record and capacity");

static bool preoffer_meta(uint32_t a, uint32_t b)
{
    return (a & PREOFFER_RI_ENABLE) && !((a ^ b) & ~PREOFFER_RI_BANK);
}

static PREOFFER_CODE unsigned preoffer_grade_observer(const struct preoffer_phase *p)
{
    if (!(p->initial.hi - p->initial.lo) || p->initial.hi - p->initial.lo > 64 ||
        !preoffer_meta(p->confirm[0].value, p->initial.value) ||
        !preoffer_meta(p->confirm[1].value, p->initial.value) ||
        (p->confirm[0].value ^ p->confirm[1].value) != PREOFFER_RI_BANK)
        return PREOFFER_BAD_CONFIRM;
    for (unsigned i = 0; i < 2; ++i)
        if (!p->confirm[i].hi || p->confirm[i].hi - p->confirm[i].lo > 64)
            return PREOFFER_BAD_CONFIRM;
    if (p->policy == MEDIUM_PHASE_REPEAT)
        return 0;
    uint32_t clocks;
    const unsigned half = p->shot[1] - p->shot[0] - 1;
    const unsigned residue = (2 * ((p->shot[0] - p->origin) % 3) + half + 9) % 3;
    const unsigned quiet = 25 + (residue == 1);
    if (!accu_count_phase_cycles(p->shot, &clocks) ||
        !accu_timing_in_range(p->shot[2] - p->beam.hi - p->age, 7, 16) ||
        !preoffer_meta(p->first_before, p->initial.value))
        return PREOFFER_BAD_CONFIRM;
    struct ros_span slots[2];
    const int extra = (int)clocks - (int)quiet;
    const bool missed = p->first_before == p->confirm[0].value;
    const bool ri = p->policy == MEDIUM_PHASE_SHOT_RI;
    const bool next = p->value != p->first_before;
    if (!ros_spans(slots, residue, extra, ri, next, false) ||
        (ri ? !preoffer_meta(p->value, p->initial.value) || missed != (!next && extra == 3) :
         p->value || missed))
        return PREOFFER_BAD_CONFIRM;
    return 0;
}

static PREOFFER_CODE unsigned preoffer_visit(struct preoffer_row *r)
{
    struct latch_row *const latch = &r->latch;
    struct queue_row *const q = &latch->dma;
    const unsigned second_bytes = sizes[READ_200];
    if (!latch_prepare(latch, second_bytes))
        return BAD_SETUP;
    phase_work.medium.clock = (struct medium_clock){0};
    phase_work.phase = r->phase;
    third_run();
    r->phase = phase_work.phase;

    const struct preoffer_phase *const phase = &r->phase;
    q->clock = work.clock;
    if (vi[0] || (phase->line & 0x3fe) != 8)
        return PREOFFER_GATE;
    if (phase->policy >= MEDIUM_PHASE_SHOT_RI ||
        (phase->policy == MEDIUM_PHASE_REPEAT && !q->clock.release.hi)) {
        if (q->clock.release.hi || (sp[4] & 15) != 1 || dpc[3] & DPC_ACTIVE || (*mi & (MI_SP | MI_DP)))
            return PREOFFER_GATE;
        return preoffer_grade_observer(phase);
    }
    if (!(phase->bank_before & PREOFFER_RI_ENABLE) ||
        (phase->anchor == PREOFFER_BANK &&
         ((phase->bank_before ^ phase->bank_after) != PREOFFER_RI_BANK ||
          !(phase->bank_after & PREOFFER_RI_BANK) || !phase->refresh.hi)) ||
        !q->clock.release.hi)
        return PREOFFER_GATE;

    unsigned failure = latch_finish(latch, second_bytes);
    const struct span edge = phase->anchor == PREOFFER_LINE ? phase->beam : phase->refresh;
    const int32_t lateness = q->clock.release.lo - edge.hi - phase->delay;
    if (!accu_timing_in_range(lateness, 0, 12) ||
        !accu_timing_in_range(edge.hi - edge.lo, 1, 96))
        failure |= BAD_APERTURE;
    if (phase->policy == MEDIUM_PHASE_GUARDED &&
        (!preoffer_meta(phase->first_before, phase->bank_before) ||
         (phase->first_before ^ phase->first_after) != PREOFFER_RI_BANK ||
         !accu_timing_in_range(phase->first.lo - phase->beam.hi - phase->age, MEDIUM_BANK_EARLY, MEDIUM_BANK_EARLY + 8) ||
         !accu_timing_in_range(phase->first.hi - phase->beam.hi - phase->age, MEDIUM_BANK_LATE, MEDIUM_BANK_LATE + 24) ||
         (phase->first_before & PREOFFER_RI_BANK ?
          !accu_timing_in_range(edge.lo - phase->first.lo, MEDIUM_BANK_PERIOD - 8, MEDIUM_BANK_PERIOD + 8) :
          phase->first.lo != edge.lo || phase->first.hi != edge.hi)))
        failure |= PREOFFER_GATE;
    if (q->sp_rd != 0xff8 || q->sp_wr != 0xff8)
        failure |= BAD_SP;
    return failure;
}

static PREOFFER_CODE unsigned preoffer_grade(const struct latch_row *r)
{
    const struct queue_row *const q = &r->dma;
    const bool offer = q->kind == LATCH_OFFER;
    unsigned failure = 0;
    /* Both cold phase sweeps see the first row's page boundary before
       the writes and the second source at the following DRAM_ADDR tap. */
    if (r->taps.dram_before != q->source[0] + 32 || r->taps.full_before != 1 ||
        r->taps.dram_after != q->source[1] || r->taps.full_after != offer ||
        q->sp_mem != (offer ? MEDIUM_THIRD_LOCAL + PREOFFER_BYTES : MEDIUM_QUEUE_LOCAL + sizes[READ_200]) ||
        q->sp_dram != (offer ? r->source + PREOFFER_BYTES : q->source[1] + sizes[READ_200]))
        failure |= BAD_SP;
    if ((q->sample & 3) != 3)
        failure |= BAD_PAYLOAD;
    for (int i = 0; i < LATCH_MAX_BYTES / 4; ++i) {
        const uint32_t seed = offer && i < PREOFFER_BYTES / 4 ? THIRD_SEED_RAM : THIRD_SEED_LOCAL;

        if (r->third_words[i + 1] != tag(seed, i))
            failure |= BAD_PAYLOAD;
    }
    if (q->clock.negative.hi &&
        !accu_timing_overlaps(q->clock.negative.lo - q->clock.release.hi,
                              q->clock.tap.hi - q->clock.release.lo, 55, 63))
        failure |= BAD_APERTURE;
    return failure;
}

/* The SP cursor before the next offer shows how far the current DMA progressed.
 * Waiting until the queue drains would lose that position. */
PREOFFER_CODE void accu_rdp_medium_preoffer(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    if (!accu_probe_claim_rdp_sp_video(result))
        return;
    const unsigned profile = accu_test_argument();
    const bool observer = profile == PREOFFER_OBSERVER || profile == PREOFFER_OBSERVER_REVERSE;
    const unsigned cells = observer ? PREOFFER_OBSERVER_CELLS : PREOFFER_PER_VISIT;
    const unsigned count = observer ? PREOFFER_OBSERVER_ROWS : PREOFFER_ROWS;
    const size_t bytes = sizeof report + count * sizeof(struct preoffer_row) + sizeof(struct preoffer_sites);

    memset(&report, 0, bytes);
    struct preoffer_row *const rows = (void *)report.row;
    struct preoffer_sites *const sites = (void *)(rows + count);
    report.magic = PREOFFER_MAGIC;
    report.version = 7;
    report.count = count;
    report.stride = sizeof *rows;
    uint32_t origin = 0;
    if (!third_phase_install(true, observer ? &origin : NULL)) {
        report.flags = BAD_SETUP;
        goto done;
    }
#define PREOFFER_PC(label) (report.cpu_pc + 4 * (accu_medium_preoffer_cpu_##label - accu_medium_preoffer_cpu))
    *sites = (struct preoffer_sites){
        PREOFFER_PC(release), PREOFFER_PC(poll), PREOFFER_PC(shot), PREOFFER_PC(guard_before), PREOFFER_PC(guard_after),
    };
#undef PREOFFER_PC
    for (unsigned visit = 0; visit < VISITS; ++visit) {
        for (unsigned i = 0; i < cells; ++i) {
            const unsigned cell = (visit != (profile == PREOFFER_OBSERVER_REVERSE)) ? cells - i - 1 : i;
            struct preoffer_row *const r = &rows[report.complete++];
            struct queue_row *const q = &r->latch.dma;
            q->sequence = report.complete;
            q->visit = visit;
            q->first_bytes = sizes[READ_72];
            q->kind = cell % 2 ? LATCH_OFFER : LATCH_ADDRESS;
            q->slot = PREOFFER_SLOT;
            r->latch.bytes = PREOFFER_BYTES;
            r->latch.placement = LATCH_BASELINE;
            r->latch.marker = LATCH_BEFORE;
            if (observer) {
                const unsigned step = cell / 2;
                r->phase.anchor = PREOFFER_BANK;
                r->phase.delay = 192;
                r->phase.origin = origin;
                if (step < PREOFFER_REPEAT_STEPS) {
                    r->phase.policy = MEDIUM_PHASE_REPEAT;
                    r->phase.age = step;
                } else if (step < PREOFFER_REPEAT_STEPS + PREOFFER_GUARD_STEPS) {
                    r->phase.policy = MEDIUM_PHASE_GUARDED;
                    r->phase.age = (step - PREOFFER_REPEAT_STEPS) * MEDIUM_BANK_PERIOD;
                } else {
                    const unsigned shot = step - PREOFFER_REPEAT_STEPS - PREOFFER_GUARD_STEPS;
                    q->kind = LATCH_ADDRESS;
                    r->phase.policy = MEDIUM_PHASE_SHOT_RI + cell % 2;
                    r->phase.age = shot < PREOFFER_SHOT_STEPS ?
                        PREOFFER_SHOT_LOW + 2 * (shot / PREOFFER_SHOT_PHASES) :
                        (shot == PREOFFER_SHOT_STEPS ? 2920 : 3020);
                    r->phase.delay = shot % PREOFFER_SHOT_PHASES;
                }
            } else {
                r->phase.anchor = cell / (2 * sizeof preoffer_delays);
                r->phase.delay = preoffer_delays[cell / 2 % sizeof preoffer_delays];
                if (r->phase.anchor == PREOFFER_BANK)
                    r->phase.policy = MEDIUM_PHASE_GUARDED;
            }
            q->flags = preoffer_visit(r);
            report.flags |= q->flags;
            if (q->flags & BAD_SETUP)
                goto done;
        }
    }
    /* Keep the qualified checks outside the acquisition sequence. */
    for (unsigned i = 0; i < report.complete; ++i) {
        struct latch_row *const r = &rows[i].latch;
        if (r->dma.clock.release.hi && !(r->dma.flags & PREOFFER_GATE))
            r->dma.flags |= preoffer_grade(r);
        report.flags |= r->dma.flags;
    }
done:
    if (report.complete != report.count)
        report.flags |= BAD_SETUP;

    data_cache_hit_writeback(&report, bytes);
    accu_probe_capture(MEDIUM_PREOFFER_ID, &report, bytes);
    accu_exact_scored(result, report.flags, BAD_APERTURE);
}
