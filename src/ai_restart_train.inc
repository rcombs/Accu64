#include "ai_restart_train_layout.h"

#define ART_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.121.ai_restart_train")))
#define ART_DATA __attribute__((section(".rodata.accu64.after_scopes.final.121.ai_restart_train")))

enum {
    ART_MAGIC = 0x41525431, /* ART1 */
    ART_PHASES = 5, ART_RUNS = VISITS * ART_PHASES * 2,
    ART_OFFERS = 15, ART_FIELDS = ART_OFFERS + 3, ART_CUTS = 4, ART_REWRITES = VISITS * 4,
    ART_PRIMER_BYTES = 64, ART_PRIMER_OFFSET = 0x100, ART_STREAM_OFFSET = PCM_STRIDE + ART_PRIMER_OFFSET,
    ART_SUBMIT_LEAD = 2048, ART_SLOT = 2931, ART_CUT_LEAD = 12000, ART_CUT_TAIL = 5000,
    ART_FINAL_OFFER_PAD = 16384,
    ART_LIMIT = 14000000, ART_STREAM_BYTES = 32384,
};
static const uint32_t art_offsets[ART_PHASES] ART_DATA = {0, 366, 732, 1098, 1465};
static const uint16_t art_lengths[2][ART_OFFERS] ART_DATA = {
    {2240, 2240, 2240, 2240, 2240, 2176, 2112, 2112, 2112, 2112, 2112, 2112, 2112, 2112, 2112},
    {4480, 4480, 4416, 4224, 4224, 4224, 4224, 2112},
};
static const uint8_t art_descriptors[2][ART_CUTS] ART_DATA = {{0, 0, 6, 13}, {0, 0, 3, 6}};
/* Leave the initial two fetches to AIF1/2. This earlier control brackets
 * the 32nd consumed byte, after the initial LEN prefetch. */
static const uint16_t art_remaining[2][ART_CUTS] ART_DATA = {{2216, 328, 328, 328}, {4456, 2568, 2440, 328}};

struct art_submission {
    uint32_t lo, status, middle, confirmed, hi;
    struct bracket store;
    uint32_t length, length_hi, beam;
};
struct art_offer {
    uint32_t field, address, bytes, due;
    struct reading before, after;
    struct art_submission actual;
};
struct art_irq {
    struct bracket edge, acknowledge;
    struct reading service;
    uint32_t pending_after;
};
struct art_transition {
    struct bracket previous, next;
    uint32_t length;
};
struct art_cut {
    uint32_t descriptor, remaining;
    struct art_transition edge;
    struct reading after;
};
struct art_run {
    uint32_t mode, offset, failed, epoch, offered, irqs, fields, cuts, bytes;
    struct bracket field[ART_FIELDS];
    uint32_t beam[ART_FIELDS];
    struct art_offer primer;
    struct art_irq primer_irq;
    struct reading primer_drain, drain;
    struct art_offer offer[ART_OFFERS];
    struct art_irq irq[ART_OFFERS];
    struct art_cut cut[ART_CUTS];
};
struct art_divider_pair {
    uint32_t lo, status, middle, confirmed, hi;
};
struct art_rewrite_sample {
    struct art_divider_pair before;
    struct bracket store;
    struct art_divider_pair after;
};
struct art_rewrite {
    uint32_t write, offset, due, beam, pending, failed;
    struct bracket field;
    struct art_rewrite_sample phase;
    struct reading final;
};
struct art_packet {
    uint32_t magic, version, ready, failed, complete, runs, guard_errors, code, dacrate, bitrate;
    uint32_t video[VI_REGS], peer_before[DEVICES], peer_after[DEVICES];
    struct art_run run[ART_RUNS];
    struct art_rewrite rewrite[ART_REWRITES];
};
#define art_report (*(struct art_packet *)ACCU_SCRATCH(probe_packet))
ACCU_SCRATCH_CHECK(ai_restart_code, ART_CODE_BYTES, 32);
ACCU_SCRATCH_BEFORE(ai_restart_code, ai_graphics_live);
_Static_assert(sizeof(struct art_submission) == 40 && sizeof(struct art_transition) == 20 &&
               offsetof(struct art_packet, run) == 128 &&
               sizeof(struct art_run) == 3092 && sizeof(struct art_rewrite) == 108 &&
               sizeof art_report <= ACCU_probe_packet_BYTES, "ART1 packet layout");
_Static_assert(ART_PRIMER_OFFSET + ART_PRIMER_BYTES + 4 < ART_STREAM_OFFSET &&
               ART_STREAM_OFFSET + ART_STREAM_BYTES + 4 <= ACCU_ai_pcm_BYTES, "ART1 PCM layout");

extern const uint32_t accu_ai_restart_train_program[];
typedef void (*art_store_fn)(struct art_submission *, uint32_t, uint32_t);
typedef void (*art_len_fn)(struct art_transition *, uint32_t, uint32_t);
typedef void (*art_rewrite_fn)(struct art_rewrite_sample *, uint32_t, uint32_t);

static inline __attribute__((always_inline)) void art_warm_code(void)
{
    for (unsigned i = 0; i < ART_CODE_BYTES; i += 32)
        __asm__ volatile("cache 0x14, 0(%0)" :: "r"(ACCU_SCRATCH(ai_restart_code) + i) : "memory");
    sync_bus();
}

static unsigned art_pcm(bool verify)
{
    unsigned errors = 0;
    for (unsigned stream = 0; stream < 2; ++stream) {
        const unsigned offset = stream ? ART_STREAM_OFFSET : ART_PRIMER_OFFSET;
        uint32_t *const words = (void *)(ACCU_SCRATCH(ai_pcm) + offset);
        const volatile uint32_t *const raw = UncachedAddr(words);
        const unsigned length = (stream ? ART_STREAM_BYTES : ART_PRIMER_BYTES) / 4;
        if (verify) {
            errors += (raw[-1] != GUARD) + (raw[length] != ~GUARD);
            for (unsigned j = 0; j < length; ++j)
                errors += raw[j] != 0;
        } else {
            words[-1] = GUARD;
            memset(words, 0, length * sizeof *words);
            words[length] = ~GUARD;
            data_cache_hit_writeback(words - 1, (length + 2) * sizeof *words);
        }
    }
    if (!verify)
        sync_bus();
    return errors;
}

static bool art_fifo(const struct reading *s, uint32_t flags)
{
    return ((s->status ^ flags) & (BUSY | FULL)) == 0 &&
           ((s->confirmed ^ flags) & (BUSY | FULL)) == 0 &&
           !!s->length == !!flags && !(s->length & 7) && s->length <= 4480;
}

static unsigned art_submit(struct art_offer *o, unsigned offset, unsigned bytes, unsigned field,
                           uint32_t due, uint32_t epoch, bool queued)
{
    o->field = field;
    o->bytes = bytes;
    o->address = PhysicalAddr(ACCU_SCRATCH(ai_pcm) + offset);
    o->due = due;
    o->before = sample(epoch);
    if (!art_fifo(&o->before, queued ? BUSY : 0) || o->before.mi & MI_AI)
        return BAD_QUEUE;
    ai[AI_ADDR] = o->address;
    sync_bus();
    art_warm_code();
    ((art_store_fn)ACCU_SCRATCH(ai_restart_code))(&o->actual, due, bytes);
    o->after = sample(epoch);
    if (!art_fifo(&o->after, queued ? BUSY | FULL : BUSY))
        return BAD_QUEUE;
    if (o->actual.store.lo - due > 96 || o->actual.store.hi - o->actual.store.lo > 48)
        return BAD_PHASE;
    return 0;
}

static bool art_irq(struct art_irq *irq, struct bracket edge, uint32_t epoch)
{
    irq->edge = edge;
    irq->service = sample(epoch);
    irq->acknowledge = ack(&ai[AI_STATUS], epoch);
    irq->pending_after = *mi;
    return (irq->service.mi & MI_AI) && !(irq->pending_after & MI_AI) &&
           art_fifo(&irq->service, BUSY);
}

static unsigned art_primer(struct art_run *run)
{
    unsigned failed = art_submit(&run->primer, ART_PRIMER_OFFSET, ART_PRIMER_BYTES, 0,
                                 run->epoch + PHASE_GAP, run->epoch, false);
    if (failed)
        return failed;
    uint32_t clear = run->primer.actual.store.lo - run->epoch;
    uint32_t before, after;
    do {
        before = TICKS_READ() - run->epoch;
        const uint32_t pending = *mi;
        after = TICKS_READ() - run->epoch;
        if (pending & MI_AI) {
            if (!art_irq(&run->primer_irq, (struct bracket){clear, after}, run->epoch))
                return BAD_IRQ;
            do {
                run->primer_drain = sample(run->epoch);
                if (idle(&run->primer_drain))
                    return run->primer_drain.mi & MI_AI ? BAD_IRQ : 0;
            } while (run->primer_drain.count.hi - after < 60000);
            return BAD_AUDIO;
        }
        clear = before;
    } while (after - (run->primer.actual.store.hi - run->epoch) < 10000);
    return BAD_IRQ;
}

static unsigned art_mark(struct art_run *run, unsigned descriptor, uint32_t now)
{
    struct art_cut *const cut = &run->cut[run->cuts];
    const unsigned remaining = art_remaining[run->mode][run->cuts];
    const unsigned slots = (run->offer[descriptor].bytes - remaining + 8) / 8;
    const uint32_t expected = run->irq[descriptor].edge.hi + slots * ART_SLOT;
    if (run->cuts && (int32_t)(now - expected) < -ART_CUT_LEAD)
        return 0;
    cut->descriptor = descriptor;
    cut->remaining = remaining;
    art_warm_code();
    ((art_len_fn)(ACCU_SCRATCH(ai_restart_code) + ART_LEN_ENTRY))(
        &cut->edge, remaining, run->epoch + expected + ART_CUT_TAIL);
    cut->after = sample(run->epoch);
    ++run->cuts;
    if (cut->edge.length != remaining - 8 ||
        cut->edge.next.hi - cut->edge.previous.lo > 128 || !art_fifo(&cut->after, BUSY | (cut->after.status & FULL)))
        return BAD_PHASE_TIME;
    return 0;
}

static ART_CODE unsigned art_run(struct art_run *run, unsigned count)
{
    struct bracket anchor;
    (void)ack(&vi[VI_CURRENT], 0);
    if (!wait_anchor(&anchor))
        return BAD_BEAM;
    run->epoch = anchor.hi;
    run->field[0] = (struct bracket){anchor.lo - run->epoch, 0};
    run->beam[0] = vi[VI_CURRENT];
    run->fields = 1;
    unsigned failed = art_primer(run);
    if (failed)
        return failed;
    uint32_t vi_clear = run->primer_drain.count.lo, ai_clear = vi_clear;
    unsigned measurement_errors = 0;
    while (true) {
        const uint32_t before = TICKS_READ() - run->epoch;
        const uint32_t pending = *mi;
        const uint32_t after = TICKS_READ() - run->epoch;
        if (after > ART_LIMIT)
            return BAD_TIMEOUT;
        if (pending & MI_VI) {
            if (run->fields == ART_FIELDS)
                return BAD_BEAM;
            const unsigned index = run->fields++;
            run->field[index] = (struct bracket){vi_clear, after};
            run->beam[index] = vi[VI_CURRENT];
            (void)ack(&vi[VI_CURRENT], run->epoch);
            const uint32_t span = after - run->field[index - 1].hi;
            if ((run->beam[index] & 0x3fe) != 2 || span < 760000 || span > 805000 || (*mi & MI_VI))
                return BAD_BEAM;
        } else {
            vi_clear = before;
        }
        if (pending & MI_AI) {
            if (run->irqs >= run->offered ||
                !art_irq(&run->irq[run->irqs], (struct bracket){ai_clear, after}, run->epoch))
                return BAD_IRQ;
            ++run->irqs;
        } else {
            ai_clear = before;
        }
        if (run->offered < count) {
            const unsigned index = run->offered;
            const unsigned field = 1 + index * (run->mode ? 2 : 1);
            if (field < run->fields) {
                /* Leave space for the same late LEN cut before the final
                 * offer, including small differences in the VI field clock. */
                const uint32_t offset = index == 0 ? run->offset : (index == count - 1 ? ART_FINAL_OFFER_PAD : 0);
                const uint32_t due = run->field[field].hi + PHASE_GAP + offset;
                if (after + ART_SUBMIT_LEAD >= due) {
                    if (run->irqs != index)
                        return BAD_IRQ;
                    const unsigned bytes = art_lengths[run->mode][index];
                    /* Keep the same physical stream in both arms. Neither
                     * schedule has a descriptor ending at an 8 KiB wrap. */
                    const unsigned offset = ART_STREAM_OFFSET + run->bytes;
                    failed = art_submit(&run->offer[index], offset, bytes, field,
                                        run->epoch + due, run->epoch, index != 0);
                    if (failed)
                        return failed;
                    if (!index)
                        ai_clear = run->offer[0].actual.store.lo - run->epoch;
                    run->bytes += bytes;
                    ++run->offered;
                }
            }
        }
        if (run->cuts < ART_CUTS) {
            const unsigned descriptor = art_descriptors[run->mode][run->cuts];
            if (descriptor < run->irqs)
                measurement_errors |= art_mark(run, descriptor, after);
        }
        if (run->irqs == count) {
            run->drain = sample(run->epoch);
            if (idle(&run->drain))
                return measurement_errors |
                       (run->bytes == ART_STREAM_BYTES && run->cuts == ART_CUTS &&
                        !(run->drain.mi & MI_AI) ? 0 : BAD_AUDIO);
        }
    }
}

static ART_CODE unsigned art_rewrite(struct art_rewrite *r)
{
    (void)ack(&vi[VI_CURRENT], 0);
    if (!wait_anchor(&r->field))
        return BAD_BEAM;
    r->beam = vi[VI_CURRENT];
    r->due = r->field.hi + PHASE_GAP + r->offset;
    art_warm_code();
    ((art_rewrite_fn)(ACCU_SCRATCH(ai_restart_code) + ART_REWRITE_ENTRY))(&r->phase, r->due, r->write);
    r->final = sample(0);
    r->pending = r->final.mi;
    const struct art_rewrite_sample *p = &r->phase;
    if (!idle(&r->final) || r->pending & MI_AI ||
        ((p->before.status | p->before.confirmed | p->after.status | p->after.confirmed) & (BUSY | FULL)))
        return BAD_AUDIO;
    if (p->store.lo - r->due > 96 || p->store.hi - p->store.lo > 48 ||
        p->after.hi - p->before.lo > 192)
        return BAD_PHASE;
    return 0;
}

static ART_CODE void ai_restart_train(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_ai_video(result))
        return;
    memset(&art_report, 0, sizeof art_report);
    art_report.magic = ART_MAGIC;
    art_report.version = 1;
    art_report.runs = ART_RUNS;
    art_report.dacrate = DACRATE;
    art_report.bitrate = PRECISION;
    art_report.code = (uint32_t)ACCU_SCRATCH(ai_restart_code);
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    devices(art_report.peer_before);
    if (!quiet(art_report.peer_before) || !drain_audio()) {
        art_report.failed = BAD_DEVICE;
    } else if (!configure_video(art_report.video)) {
        art_report.failed = BAD_BEAM;
    } else {
        ai[AI_RATE] = DACRATE;
        ai[AI_BITRATE] = PRECISION;
        ai[AI_CONTROL] = 1;
        (void)ack(&ai[AI_STATUS], 0);
        accu_install_code(ACCU_SCRATCH(ai_restart_code), accu_ai_restart_train_program, ART_CODE_BYTES);
        for (unsigned visit = 0; visit < VISITS; ++visit)
            for (unsigned j = 0; j < ART_PHASES; ++j)
                for (unsigned arm = 0; arm < 2; ++arm) {
                    const unsigned phase = visit ? ART_PHASES - 1 - j : j;
                    const unsigned mode = (arm ^ phase ^ visit) & 1;
                    const unsigned count = mode ? 8 : ART_OFFERS;
                    struct art_run *const run = &art_report.run[visit * ART_PHASES * 2 + j * 2 + arm];
                    run->mode = mode;
                    run->offset = art_offsets[phase];
                    (void)art_pcm(false);
                    run->failed = art_run(run, count);
                    if (!drain_audio())
                        run->failed |= BAD_AUDIO;
                    art_report.guard_errors += art_pcm(true);
                    art_report.complete += !run->failed;
                    art_report.failed |= run->failed;
                    (void)ack(&ai[AI_STATUS], 0);
                }
        for (unsigned visit = 0; visit < VISITS; ++visit)
            for (unsigned arm = 0; arm < 4; ++arm) {
                struct art_rewrite *const r = &art_report.rewrite[visit * 4 + arm];
                r->offset = (arm ^ (visit ? 3 : 0)) & 2 ? 732 : 0;
                r->write = (arm ^ visit) & 1;
                r->failed = art_rewrite(r);
                art_report.failed |= r->failed;
            }
        ai[AI_CONTROL] = 0;
    }
    devices(art_report.peer_after);
    if (!quiet(art_report.peer_after))
        art_report.failed |= BAD_DEVICE;
    if (art_report.guard_errors)
        art_report.failed |= BAD_GUARD;
    art_report.ready = 1;
    data_cache_hit_writeback(&art_report, sizeof art_report);
    accu_probe_capture(ACCU_AI_FIFO_PHASE, &art_report, sizeof art_report);
    accu_exact_scored(result, art_report.failed, BAD_PHASE_TIME);
}
