#define AIR_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.3.ai_idle_refill")))
#define AIR_DATA __attribute__((section(".rodata.accu64.after_scopes.final.3.ai_idle_refill")))

enum { AIR_LEN, AIR_STATUS, AIR_MI };
enum {
    AIR_MAGIC = 0x41494631, AIR_VISITS = 2, AIR_PHASES = 2, AIR_LENGTHS = 3,
    AIR_LEN_CUTS = 9, AIR_STATUS_CUTS = 4, AIR_MI_CUTS = 5,
    AIR_CUTS = AIR_LEN_CUTS + AIR_STATUS_CUTS + AIR_MI_CUTS,
    AIR_PER_VISIT = AIR_LENGTHS * AIR_PHASES * AIR_CUTS,
    AIR_ROWS = AIR_VISITS * AIR_PER_VISIT, AIR_DRAIN_LIMIT = 2200000,
    AIR_SCAN_MAGIC = 0x41494632, AIR_SCAN_LENGTH = 128,
    AIR_SCAN_LEN_CUTS = 4, AIR_SCAN_ANCHOR_TAPS = 4,
    AIR_SCANLINE_COUNT = 2979, AIR_SCAN_REFERENCE = 42, AIR_SCAN_NEXT = 44,
};
static const uint32_t air_lengths[AIR_LENGTHS] AIR_DATA = {16, 128, 2112};
static const uint32_t air_ages[AIR_PHASES] AIR_DATA = {65536, 66304};
static const uint32_t air_scan_ages[] AIR_DATA = {
    65536, 65664, 65792, 65920, 66048, 66176, 66304,
    65536 + AIR_SCANLINE_COUNT, 66304 + AIR_SCANLINE_COUNT,
};
enum {
    AIR_SCAN_AGES = sizeof air_scan_ages / sizeof *air_scan_ages,
    AIR_SCAN_WAVE = AIR_SCAN_AGES * AIR_SCAN_LEN_CUTS,
    AIR_SCAN_PER_VISIT = AIR_SCAN_WAVE + AIR_PHASES * AIR_SCAN_ANCHOR_TAPS,
    AIR_SCAN_ROWS = AIR_VISITS * AIR_SCAN_PER_VISIT,
};
static const struct air_cut {
    uint32_t tap, delay, reg;
} air_cuts[AIR_CUTS] AIR_DATA = {
    {AIR_LEN, 0, 0xa4500004}, {AIR_LEN, 12, 0xa4500004}, {AIR_LEN, 24, 0xa4500004},
    {AIR_LEN, 48, 0xa4500004}, {AIR_LEN, 80, 0xa4500004}, {AIR_LEN, 128, 0xa4500004},
    {AIR_LEN, 256, 0xa4500004}, {AIR_LEN, 512, 0xa4500004}, {AIR_LEN, 1024, 0xa4500004},
    {AIR_STATUS, 0, 0xa450000c}, {AIR_STATUS, 24, 0xa450000c},
    {AIR_STATUS, 96, 0xa450000c}, {AIR_STATUS, 256, 0xa450000c},
    {AIR_MI, 0, 0xa4300008}, {AIR_MI, 24, 0xa4300008}, {AIR_MI, 96, 0xa4300008},
    {AIR_MI, 256, 0xa4300008}, {AIR_MI, 512, 0xa4300008},
};

static const unsigned air_scan_anchor_cuts[AIR_SCAN_ANCHOR_TAPS] AIR_DATA = {
    AIR_LEN_CUTS, AIR_LEN_CUTS + 1,
    AIR_LEN_CUTS + AIR_STATUS_CUTS, AIR_LEN_CUTS + AIR_STATUS_CUTS + 1,
};

struct air_trial {
    uint32_t sequence, failed, tap, age;
    struct bracket edge;
    struct ai_refill_live live;
    struct reading idle, service, drain;
    struct bracket irq, acknowledge;
    uint32_t mi_after, peer[DEVICES];
    struct ai_refill_sample beam_after;
};
struct air_report {
    uint32_t magic, rows, complete, failed, code, source, rate, bitrate, guard_errors;
    uint32_t mode[VI_REGS];
    union {
        struct air_trial trials[AIR_ROWS];
        struct {
            struct air_trial trials[AIR_SCAN_ROWS];
            struct bracket line_edges[AIR_SCAN_ROWS][2];
        } scan;
    };
};
_Static_assert(sizeof(struct ai_refill_live) == AIR_LIVE_BYTES &&
               offsetof(struct ai_refill_live, samples) == AIR_SAMPLES &&
               sizeof(struct air_trial) == 268 && offsetof(struct air_report, trials) == 92,
               "AIF1 packet layout");
_Static_assert(sizeof air_scan_ages / sizeof *air_scan_ages == 9 &&
               AIR_SCAN_ROWS == 88 && sizeof(struct bracket) == 8 &&
               sizeof(((struct air_report *)0)->scan) <= sizeof(((struct air_report *)0)->trials),
               "AIF2 packet layout");

#define air_trace (*(struct air_report *)ACCU_SCRATCH(ai_idle_refill_report))
ACCU_SCRATCH_CHECK(ai_idle_refill_report, sizeof air_trace, 16);
_Static_assert(ACCU_ai_idle_refill_report_OFFSET >= ACCU_probe_packet_OFFSET + sizeof report,
               "Keep the shared video and PCM setup fields outside AIF1");

AIR_CODE static bool air_finish(struct air_trial *trial)
{
    const uint32_t start = trial->live.write_lo;
    uint32_t negative = trial->live.write_lo;
    if (trial->tap == AIR_MI)
        for (unsigned i = 0; i < AIR_SAMPLE_COUNT; ++i) {
            const struct ai_refill_sample *const tap = &trial->live.samples[i];
            if (tap->value & MI_AI) {
                trial->irq = (struct bracket){negative, tap->hi};
                break;
            }
            negative = tap->lo;
        }

    do {
        const uint32_t lo = TICKS_READ();
        if (*mi & MI_AI) {
            if (!trial->irq.hi)
                trial->irq = (struct bracket){negative, TICKS_READ()};
            trial->service = sample(0);
            trial->acknowledge = ack(&ai[AI_STATUS], 0);
            trial->mi_after = *mi;
            if (!(trial->service.mi & MI_AI) || trial->mi_after & MI_AI)
                return false;
            do {
                trial->drain = sample(0);
                if (idle(&trial->drain))
                    return (trial->drain.mi & MI_AI) == 0;
            } while (trial->drain.count.hi - start < AIR_DRAIN_LIMIT);
            return false;
        }
        negative = lo;
    } while (TICKS_READ() - start < AIR_DRAIN_LIMIT);
    return false;
}

AIR_CODE static unsigned air_check(const struct air_trial *trial)
{
    const struct ai_refill_live *const l = &trial->live;
    const uint32_t start = l->write_lo;
    if ((int32_t)(start - l->due) < 0 || start - l->due > 96 ||
        l->write_hi - start > 32 || (l->beam.value & 0x3fe) < 40 || (l->beam.value & 0x3fe) > 52 ||
        l->beam.hi - l->beam.lo > 96 || l->dac.hi - l->dac.lo > 96 ||
        (int32_t)(start - l->dac.hi) < 0 || start - l->dac.hi > 128 ||
        l->dac.value & (BUSY | FULL))
        return BAD_PHASE;

    if ((trial->tap == AIR_LEN && l->samples[0].value != l->length) ||
        (trial->tap == AIR_STATUS && !(l->samples[0].value & BUSY)) ||
        (trial->tap == AIR_MI && !(l->samples[0].value & MI_AI)))
        return BAD_AUDIO;

    uint32_t previous = l->length;
    for (unsigned i = 0; i < AIR_SAMPLE_COUNT; ++i) {
        const struct ai_refill_sample *const s = &l->samples[i];
        if (s->hi - s->lo > 128 || s->lo - start > l->delay + 256 ||
            (i && (int32_t)(s->lo - l->samples[i - 1].hi) < 0))
            return BAD_PHASE;
        if (trial->tap == AIR_LEN) {
            if (s->value & 7 || s->value > previous)
                return BAD_AUDIO;
            previous = s->value;
        } else if (trial->tap == AIR_STATUS && s->value & FULL) {
            return BAD_QUEUE;
        }
    }

    /* The early holdout checks the offered length. Use the +80 and +128
       bursts to check the two-beat result while leaving edge times raw. */
    if (trial->tap == AIR_LEN && (l->delay == 80 || l->delay == 128) &&
        previous != l->length - 16)
        return BAD_AUDIO;

    if (!quiet(trial->peer))
        return BAD_DEVICE;
    if (trial->acknowledge.hi - start > AIR_DRAIN_LIMIT || !idle(&trial->drain))
        return BAD_IRQ;
    return 0;
}

/* Observe two line transitions before either aperture and leave the
   original pre-offer beam, DAC and LEN-store assembly untouched. */
AIR_CODE static bool air_scan_edges(struct bracket edges[2], uint32_t start)
{
    unsigned target = AIR_SCAN_REFERENCE;
    uint32_t negative = start;
    do {
        const uint32_t lo = TICKS_READ();
        const unsigned beam = vi[VI_CURRENT] & 0x3fe;
        if (beam == target) {
            edges[(target - AIR_SCAN_REFERENCE) / 2] = (struct bracket){negative, TICKS_READ()};
            if (target == AIR_SCAN_NEXT)
                return edges[1].lo - edges[0].hi >= 2800 && edges[1].hi - edges[0].lo <= 3200;
            target = AIR_SCAN_NEXT;
        }
        negative = lo;
    } while (TICKS_READ() - start < 64000);
    return false;
}

AIR_CODE static unsigned air_measure(struct air_trial *trial, uint32_t length,
                                     uint32_t age, const struct air_cut *cut,
                                     struct bracket *edges)
{
    trial->tap = cut->tap;
    trial->age = age;
    trial->idle = sample(0);
    if (!idle(&trial->idle) || trial->idle.mi & MI_AI)
        return BAD_QUEUE;
    vi[VI_CURRENT] = 0;
    sync_bus();
    if (!wait_anchor(&trial->edge) || (edges && !air_scan_edges(edges, trial->edge.hi)))
        return BAD_BEAM;

    struct ai_refill_live *const live = (void *)ACCU_SCRATCH(ai_idle_refill_live);
    *live = (struct ai_refill_live){
        .address = air_trace.source, .length = length,
        .due = trial->edge.hi + age, .reg = cut->reg, .delay = cut->delay,
    };
    ((void (*)(struct ai_refill_live *))ACCU_SCRATCH(ai_idle_refill_code))(live);
    trial->live = *live;
    trial->beam_after.lo = TICKS_READ();
    trial->beam_after.value = vi[VI_CURRENT];
    trial->beam_after.hi = TICKS_READ();
    if (!air_finish(trial))
        return BAD_IRQ;
    devices(trial->peer);
    return air_check(trial);
}

AIR_CODE static unsigned air_scan_trial(unsigned slot, struct air_trial *trial, struct bracket edges[2])
{
    unsigned phase, cut;
    if (slot < AIR_SCAN_WAVE) {
        phase = slot / AIR_SCAN_LEN_CUTS;
        cut = slot % AIR_SCAN_LEN_CUTS;
    } else {
        slot -= AIR_SCAN_WAVE;
        phase = slot < AIR_SCAN_ANCHOR_TAPS ? 0 : AIR_SCAN_AGES - 3;
        cut = air_scan_anchor_cuts[slot % AIR_SCAN_ANCHOR_TAPS];
    }
    return air_measure(trial, AIR_SCAN_LENGTH, air_scan_ages[phase], &air_cuts[cut], edges);
}

AIR_CODE static void measure_idle_refill(struct accu_result *result, bool scan)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_ai_video(result))
        return;
    memset(&air_trace, 0, sizeof air_trace);
    const unsigned per_visit = scan ? AIR_SCAN_PER_VISIT : AIR_PER_VISIT;
    air_trace.magic = scan ? AIR_SCAN_MAGIC : AIR_MAGIC;
    air_trace.rows = AIR_VISITS * per_visit;
    air_trace.code = (uintptr_t)ACCU_SCRATCH(ai_idle_refill_code);
    air_trace.rate = DACRATE;
    air_trace.bitrate = PRECISION;

    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    uint32_t peers[DEVICES];
    devices(peers);
    if (!quiet(peers)) {
        air_trace.failed = BAD_DEVICE;
        goto done;
    }

    ai[AI_RATE] = DACRATE;
    ai[AI_BITRATE] = PRECISION;
    ai[AI_CONTROL] = 1;
    if (!drain_audio()) {
        air_trace.failed = BAD_AUDIO;
        goto finish;
    }
    if (!configure_video(report.vi)) {
        air_trace.failed = BAD_BEAM;
        goto finish;
    }
    memcpy(air_trace.mode, report.vi, sizeof air_trace.mode);
    (void)ack(&ai[AI_STATUS], 0);
    prepare_pcm();
    air_trace.source = report.sources[0];
    accu_install_code(ACCU_SCRATCH(ai_idle_refill_code), accu_ai_idle_refill_program, AI_REFILL_CODE_BYTES);
    for (unsigned v = 0; v < AIR_VISITS; ++v)
        for (unsigned i = 0; i < per_visit; ++i) {
            const unsigned slot = v ? per_visit - i - 1 : i;
            const unsigned row = v * per_visit + slot;
            struct air_trial *const trial = scan ? &air_trace.scan.trials[row] : &air_trace.trials[row];
            trial->sequence = v * per_visit + i + 1;
            if (scan) {
                trial->failed = air_scan_trial(slot, trial, air_trace.scan.line_edges[row]);
            } else {
                const unsigned length = slot / (AIR_PHASES * AIR_CUTS);
                const unsigned phase = slot / AIR_CUTS % AIR_PHASES, cut = slot % AIR_CUTS;
                trial->failed = air_measure(trial, air_lengths[length], air_ages[phase], &air_cuts[cut], NULL);
            }
            air_trace.failed |= trial->failed;
            if (trial->failed & (BAD_QUEUE | BAD_BEAM | BAD_IRQ))
                goto finish;
            ++air_trace.complete;
        }
finish:
    air_trace.guard_errors = air_trace.source ? pcm_errors() : 0;
    if (air_trace.guard_errors)
        air_trace.failed |= BAD_GUARD;
    if (!drain_audio())
        air_trace.failed |= BAD_AUDIO;
    ai[AI_CONTROL] = 0;
    (void)ack(&ai[AI_STATUS], 0);
done:
    accu_probe_capture(ACCU_AI_FIFO_PHASE, &air_trace,
                       scan ? offsetof(struct air_report, scan) + sizeof air_trace.scan : sizeof air_trace);
    accu_exact(result, air_trace.failed, 0);
}
