/* Reuse MRQ4's slot-12 RSP image. The installed CPU gate changes only
   when clear-HALT is issued and never reads RI with either DMA live. */
#define PREOFFER_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.30.medium_phase")))
#define PREOFFER_DATA __attribute__((section(".rodata.accu64.after_scopes.final.30.medium_phase")))

enum { PREOFFER_MAGIC = 0x4d525135, PREOFFER_SLOT = 12, PREOFFER_BYTES = 16 }; /* MRQ5 */
enum { PREOFFER_LINE, PREOFFER_BANK, PREOFFER_ANCHORS };
enum { PREOFFER_RI_BANK = 0x10000, PREOFFER_RI_ENABLE = 0x20000, PREOFFER_GATE = 128 };

static const uint8_t preoffer_delays[] PREOFFER_DATA = {64, 68, 72, 76, 80, 96, 128, 192};
enum { PREOFFER_PER_VISIT = PREOFFER_ANCHORS * 2 * sizeof preoffer_delays,
       PREOFFER_ROWS = VISITS * PREOFFER_PER_VISIT };

struct preoffer_phase {
    uint32_t delay, anchor, line;
    struct span beam, refresh;
    uint32_t bank_before, bank_after;
};
struct preoffer_row {
    struct latch_row latch;
    struct preoffer_phase phase;
};
struct preoffer_work {
    struct medium_work medium;
    struct preoffer_phase phase;
};

_Static_assert(sizeof(struct preoffer_work) <= ACCU_medium_clock_BYTES &&
               offsetof(struct preoffer_work, phase) == 16 + MEDIUM_PHASE_DELAY &&
               offsetof(struct preoffer_work, phase.beam) == 16 + MEDIUM_PHASE_LINE &&
               offsetof(struct preoffer_work, phase.refresh) == 16 + MEDIUM_PHASE_RI &&
               offsetof(struct preoffer_work, phase.bank_before) == 16 + MEDIUM_PHASE_BANK,
               "MRQ5 sampler fields");
_Static_assert(sizeof(struct preoffer_row) == 504 &&
               sizeof report + PREOFFER_ROWS * sizeof(struct preoffer_row) <= ACCU_probe_packet_BYTES,
               "MRQ5 wire record and capacity");

#define phase_work (*(struct preoffer_work *)ACCU_SCRATCH(medium_clock))
extern const uint32_t accu_medium_phase_cpu[], accu_medium_phase_cpu_end[];
extern const uint32_t accu_medium_phase_cpu_read[], accu_medium_phase_cpu_dpc[];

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
    if (vi[0] ||
        !(phase->bank_before & PREOFFER_RI_ENABLE) ||
        (phase->anchor == PREOFFER_BANK &&
         ((phase->bank_before ^ phase->bank_after) != PREOFFER_RI_BANK ||
          !(phase->bank_after & PREOFFER_RI_BANK) || !phase->refresh.hi)) ||
        !q->clock.release.hi || (phase->line & 0x3fe) != 8)
        return PREOFFER_GATE;

    unsigned failure = latch_finish(latch, second_bytes);
    const struct span edge = phase->anchor == PREOFFER_LINE ? phase->beam : phase->refresh;
    const int32_t lateness = q->clock.release.lo - edge.hi - phase->delay;
    if (!accu_timing_in_range(lateness, 0, 12) ||
        !accu_timing_in_range(edge.hi - edge.lo, 1, 96))
        failure |= BAD_APERTURE;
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

PREOFFER_CODE void accu_rdp_medium_preoffer(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    if (!accu_probe_claim_rdp_sp_video(result))
        return;
    const size_t bytes = sizeof report + PREOFFER_ROWS * sizeof(struct preoffer_row);
    memset(&report, 0, bytes);
    struct preoffer_row *const rows = (void *)report.row;
    report.magic = PREOFFER_MAGIC;
    report.version = 5;
    report.count = PREOFFER_ROWS;
    report.stride = sizeof *rows;
    const size_t code_bytes = 4 * (accu_medium_phase_cpu_end - accu_medium_phase_cpu);
    if (!third_install() || code_bytes > MEDIUM_CODE_BYTES) {
        report.flags = BAD_SETUP;
        goto done;
    }
    accu_install_code(ACCU_SCRATCH(medium_code), accu_medium_phase_cpu, code_bytes);
    report.cpu_read = report.cpu_pc + 4 * (accu_medium_phase_cpu_read - accu_medium_phase_cpu);
    report.cpu_dpc = report.cpu_pc + 4 * (accu_medium_phase_cpu_dpc - accu_medium_phase_cpu);
    for (unsigned visit = 0; visit < VISITS; ++visit) {
        for (unsigned i = 0; i < PREOFFER_PER_VISIT; ++i) {
            const unsigned cell = visit ? PREOFFER_PER_VISIT - i - 1 : i;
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
            r->phase.anchor = cell / (2 * sizeof preoffer_delays);
            r->phase.delay = preoffer_delays[cell / 2 % sizeof preoffer_delays];
            q->flags = preoffer_visit(r);
            report.flags |= q->flags;
            if (q->flags & BAD_SETUP)
                goto done;
        }
    }
    /* Keep the qualified checks outside the acquisition sequence. */
    for (unsigned i = 0; i < report.complete; ++i) {
        struct latch_row *const r = &rows[i].latch;
        if (!(r->dma.flags & PREOFFER_GATE))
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
