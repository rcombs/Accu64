#include "cache_probe_short.h"
#include "cache_probe_sustain.h"
#include "cache_victim.h"
#include "memory/memory_map.h"

#include <rdk.h>
#include <string.h>

#define beam_edge sustain_beam_edge
#include "cache_probe_short_shared.inc"
#undef beam_edge

#include "cache_probe_sustain_rows.inc"

enum {
    SUSTAIN_VERSION = 7, SPACING_VERSION = 8,
    PRIMARY_AGE = 1536, HISTORIES = 3, PAUSES = 2, PHASES = 5, AGED_PHASE = PHASES - 1, DEMAND_GAPS = 2,
    OLD = 0x180, INCOMING = 0x2180, DEMAND = 0x4300,
    HISTORY_CELLS = VICTIMS * PHASES * DEMAND_GAPS,
    CELL_COUNT = REGIONS * HISTORIES * HISTORY_CELLS,
    SPACING_CELLS = REGIONS * PAUSES * HISTORY_CELLS,
    SPACING_LEAD = 448, SPACING_AGED_LEAD = 160,
    SPACING_SEVENTH_LATE = 37,
};
/* Admit each prefix early enough to meet the common primary deadline.
 * The aged dirty arm opens ten Count later to match the measured ages. */
static const unsigned prefix_lead[HISTORIES] = {22, 165, 290};
static const unsigned aged_lead[HISTORIES] = {160, 160, 150};
static const unsigned gaps[DEMAND_GAPS] = {37, 192};
extern const uint8_t accu_cache_sustain_work[], accu_cache_sustain_work_end[];
extern const uint8_t accu_cache_sustain_spacing_work[], accu_cache_sustain_spacing_work_end[];
#define spacing_code ACCU_SCRATCH_ARRAY(cache_spacing_code, uint8_t)

_Static_assert(offsetof(struct sustain_trial, history) - offsetof(struct trial, timed) == SUSTAIN_HISTORY &&
               offsetof(struct sustain_trial, ordered.hi) - offsetof(struct trial, timed) == SUSTAIN_ORDER_RETURN &&
               sizeof(struct sustain_trial) == 260 &&
               sizeof(struct packet) + VISITS * CELL_COUNT * sizeof(struct sustain_trial) <= ACCU_probe_packet_BYTES,
               "Sustained refill packet and assembly layout");
_Static_assert(offsetof(struct spacing_trial, iterations) - offsetof(struct trial, timed) == SUSTAIN_PAUSE_ITERATIONS &&
               offsetof(struct spacing_trial, penultimate.lo) - offsetof(struct trial, timed) == SUSTAIN_PENULT_START &&
               offsetof(struct spacing_trial, penultimate.hi) - offsetof(struct trial, timed) == SUSTAIN_PENULT_RETURN &&
               sizeof(struct spacing_trial) == 272 &&
               sizeof(struct packet) + VISITS * SPACING_CELLS * sizeof(struct spacing_trial) <= ACCU_probe_packet_BYTES,
               "Refill spacing packet and assembly layout");
_Static_assert((OLD & 0x1fff) == (INCOMING & 0x1fff) && (INCOMING & 0x1fff) != (DEMAND & 0x1fff) &&
               (OLD & 0x7ff) >= SUSTAIN_LINES * 16 && (INCOMING & 0x7ff) >= SUSTAIN_LINES * 16,
               "Prefix stays on both primary pages at distinct cache indices");

static uint32_t *workspace(uint32_t region, unsigned address, size_t bytes)
{
    return accu_expansion_workspace(region + address, bytes);
}

static inline __attribute__((always_inline)) void sustain_witness(volatile struct sound *out)
{
    const struct sound s = sample();
    out->count.lo = s.count.lo;
    out->count.hi = s.count.hi;
    out->status = s.status;
    out->len = s.len;
    out->confirmed = s.confirmed;
    out->beam = s.beam;
    out->mi = s.mi;
}

static uint32_t measure_burst(volatile struct sustain_trial *s, uint32_t region,
                              bool dirty, uint32_t pcm, uint8_t *code, size_t length,
                              volatile const struct spacing_trial *spaced)
{
    uint32_t *const old_prefix = workspace(region, OLD - 16 * SUSTAIN_LINES, 16 * (SUSTAIN_LINES + 1));
    uint32_t *const incoming_prefix = workspace(region, INCOMING - 16 * SUSTAIN_LINES, 16 * (SUSTAIN_LINES + 1));
    uint32_t *const demand = workspace(region, DEMAND, 16);
    if (!old_prefix || !incoming_prefix || !demand)
        return BAD_DEVICE;
    uint32_t *const old = old_prefix + SUSTAIN_LINES * 4;
    uint32_t *const incoming = incoming_prefix + SUSTAIN_LINES * 4;
    for (unsigned line = 0; line <= SUSTAIN_LINES; ++line) {
        seed(old_prefix + line * 4, true);
        seed(incoming_prefix + line * 4, false);
    }
    seed(demand, false);

    volatile struct trial *const t = &s->trial;
    devices(t->devices_before);
    if (!quiet(t->devices_before))
        return BAD_DEVICE;
    volatile struct timing *const p = &t->timed;
    p->old = (uintptr_t)old;
    p->incoming = (uintptr_t)incoming;
    p->demand = (uintptr_t)demand;
    p->dirty = dirty;
    for (size_t offset = 0; offset < length; offset += 32)
        __asm__ volatile("cache 0x14,0(%0)" :: "r"(code + offset) : "memory");

    if (!sustain_beam_edge(&t->launch, AUDIO_LINE))
        return BAD_VIDEO;
    t->submit.lo = TICKS_READ();
    ai[AI_ADDR] = pcm;
    ai[AI_LEN] = PCM_BYTES;
    sync_bus();
    t->submit.hi = TICKS_READ();

    unsigned failed = 0;
    if (!sustain_beam_edge(&t->anchor, LINE)) {
        failed |= BAD_VIDEO;
    } else {
        p->trigger = t->anchor.count.hi + PRIMARY_AGE;
        p->deadline = p->trigger + s->gap;
        s->prefix_target = p->trigger - s->lead;
        sustain_witness(&t->before);
        ((void (*)(volatile struct timing *))(uintptr_t)code)(p);
        sustain_witness(&t->after);
        devices(t->devices_after);
        if (!quiet(t->devices_after) || vi[9])
            failed |= BAD_DEVICE;
        if (!matches_audio(t))
            failed |= BAD_AUDIO;
        if ((t->before.beam & 0x3fe) != LINE || (t->after.beam & 0x3fe) != LINE)
            failed |= BAD_VIDEO;
        const uint32_t age = p->issued - s->last_return;
        if ((!accu_timing_at_most(s->prefix_target - p->prime_end, (PRIMARY_AGE)-1) ||
             !accu_timing_at_most(s->first_issue - s->prefix_target, (16) - 1) ||
             !accu_timing_at_most(s->first_return - s->first_issue, (128) - 1) ||
             !accu_timing_at_most(s->last_issue - s->first_return, (512) - 1) ||
             !accu_timing_at_most(s->last_return - s->last_issue, (128) - 1) ||
             !accu_timing_at_most(p->issued - p->trigger, (24) - 1) ||
             !accu_timing_at_most(p->primary_return - p->issued, (128) - 1) ||
             !accu_timing_at_most(p->demand_start - p->deadline, (32) - 1) ||
             !accu_timing_at_most(p->demand_start - p->primary_return, (256) - 1) ||
             !accu_timing_at_most(p->demand_return - p->demand_start, (128) - 1) ||
             !accu_timing_at_most(s->ordered.lo - p->demand_return, (12) - 1) ||
             !accu_timing_at_most(s->ordered.hi - s->ordered.lo, (128) - 1)))
            failed |= BAD_TIMING;
        const uint32_t first = s->first_return - s->first_issue;
        const uint32_t last = s->last_return - s->last_issue;
        if (spaced) {
            const uint32_t pause = s->last_issue - spaced->penultimate.hi;
            const uint32_t seventh = spaced->penultimate.hi - spaced->penultimate.lo;
            const bool short_pause = spaced->iterations == SUSTAIN_SHORT_ITERATIONS;
            /* The final return is phase sensitive. The close-spaced arm has
             * a persistent late-refill increase with the whole body warm. */
            if ((!accu_timing_at_most(spaced->penultimate.lo - s->first_return, (512) - 1) ||
                 !accu_timing_at_least(first, 21) || !accu_timing_at_most(first, 25) ||
                 (short_pause ? !accu_timing_in_range(seventh, 31, 37)
                              : !accu_timing_in_range(seventh, 21, SPACING_SEVENTH_LATE)) ||
                 !accu_timing_at_least(last, 21) || !accu_timing_at_most(last, 48) ||
                 (short_pause && !accu_timing_at_least(last, first + 4)) ||
                 !accu_timing_at_least(pause, spaced->iterations + 1) ||
                 !accu_timing_at_most(pause, spaced->iterations + 2) || !accu_timing_at_most(age, (s->lead) - 1)))
                failed |= BAD_TIMING;
        } else {
            const bool aged = s->lead - prefix_lead[s->history] >= 128;
            if (((aged ? !accu_timing_in_range(age, 128, (224) - 1) : !accu_timing_at_most(age, (64) - 1)) ||
                 (s->history == SUSTAIN_HOT && (!accu_timing_at_most(first, 4) || !accu_timing_at_most(last, 4))) ||
                 (s->history == SUSTAIN_DIRTY && !accu_timing_at_least(last, (first) + 1))))
                failed |= BAD_TIMING;
        }

        uint32_t sum = 0;
        for (unsigned line = 0; line < SUSTAIN_LINES; ++line) {
            uint32_t *const victim = old_prefix + line * 4;
            uint32_t *const source = incoming_prefix + line * 4;
            sum += payload((uintptr_t)source, 0);
            volatile const uint32_t *const words = UncachedAddr(victim);
            for (unsigned word = 0; word < 4; ++word) {
                const uint32_t expected = word == 2 ? (s->history == SUSTAIN_HOT ? OLD_WORD : SHORT_MARKER)
                                                    : payload((uintptr_t)victim, word);
                t->byte_errors += words[word] != expected;
            }
            t->byte_errors += verify_words(source, false);
        }
        t->byte_errors += verify_words(old, true) + verify_words(incoming, false) + verify_words(demand, false);
        if (s->sum != sum || p->incoming_data != payload((uintptr_t)incoming, 0) ||
            p->demand_data != payload((uintptr_t)demand, 0) ||
            (p->primary_before & 0xffffff80u) != valid_tag((uintptr_t)old) || (p->demand_before & 0x80) ||
            (p->primary_after & 0xffffff80u) != valid_tag((uintptr_t)incoming) ||
            (p->demand_after & 0xffffff80u) != valid_tag((uintptr_t)demand) ||
            p->backing_before != (dirty ? OLD_WORD : SHORT_MARKER) ||
            p->backing_after != SHORT_MARKER || t->byte_errors)
            failed |= BAD_DATA;
    }
    if (!drain_audio())
        failed |= BAD_AUDIO;
    ai[AI_STATUS] = 0;
    sync_bus();
    return failed;
}

void accu_cache_check_spacing_reciprocals(volatile struct packet *r, unsigned cells, unsigned phases);

__attribute__((section(".text.accu64.after_timing.cache_refill_sustain")))
void accu_cache_sustain_timing(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC || get_memory_size() <= ACCU_BASE_RAM_BYTES) {
        accu_skip(result, 1);
        return;
    }
    if (!accu_cache_probe_claim(result))
        return;

    const bool spacing = accu_test_argument() == ACCU_CACHE_SUSTAIN_SPACING;
    uint8_t *const code = spacing ? spacing_code : executable;
    const unsigned cells = spacing ? SPACING_CELLS : CELL_COUNT;
    const size_t stride = spacing ? sizeof(struct spacing_trial) : sizeof(struct sustain_trial);
    const size_t bytes = sizeof storage + VISITS * cells * stride;
    memset(&storage, 0, bytes);
    data_cache_hit_writeback_invalidate(&storage, bytes);
    volatile struct packet *const r = UncachedAddr(&storage);
    r->magic = MAGIC;
    r->version = spacing ? SPACING_VERSION : SUSTAIN_VERSION;
    r->tv = get_tv_type();
    r->code = (uintptr_t)code;
    r->pcm = PhysicalAddr(pcm_buffer + PCM_GUARD);
    r->scan = PhysicalAddr(scan_buffer);
    const uint8_t *const work = spacing ? accu_cache_sustain_spacing_work : accu_cache_sustain_work;
    const uint8_t *const end = spacing ? accu_cache_sustain_spacing_work_end : accu_cache_sustain_work_end;
    const size_t length = (uintptr_t)end - (uintptr_t)work;
    if (length > (spacing ? sizeof spacing_code : sizeof executable)) {
        r->failed = BAD_DEVICE;
        goto done;
    }
    memcpy(code, work, length);
    data_cache_hit_writeback(code, length);
    inst_cache_hit_invalidate(code, length);

    for (unsigned i = 0; i < sizeof scan_buffer / sizeof *scan_buffer; ++i)
        scan_buffer[i] = 0x294b;
    for (unsigned i = 0; i < sizeof pcm_buffer / sizeof *pcm_buffer; ++i)
        pcm_buffer[i] = i >= PCM_GUARD && i < PCM_GUARD + PCM_BYTES / 4 ? 0 : GUARD;
    data_cache_hit_writeback(scan_buffer, sizeof scan_buffer);
    data_cache_hit_writeback(pcm_buffer, sizeof pcm_buffer);

    ai[AI_RATE] = DACRATE;
    ai[AI_BITRATE] = 15;
    ai[AI_CONTROL] = 1;
    if (!drain_audio()) {
        r->failed = BAD_AUDIO;
        goto done;
    }
    ai[AI_STATUS] = 0;
    if (!configure_video(r) || !video_aperture(false)) {
        r->failed = BAD_VIDEO;
        goto done;
    }
    volatile struct sustain_trial *const rows = (volatile void *)r->trials;
    for (unsigned visit = 0; visit < VISITS; ++visit)
        for (unsigned step = 0; step < cells; ++step) {
            const unsigned arm = visit ? cells - 1 - step : step;
            volatile void *const row = (volatile uint8_t *)rows + (visit * cells + arm) * stride;
            volatile struct sustain_trial *const trial = row;
            unsigned key = arm;
            const unsigned phase = key % PHASES;
            key /= PHASES;
            trial->gap = gaps[key % DEMAND_GAPS];
            key /= DEMAND_GAPS;
            const bool dirty = key % VICTIMS;
            key /= VICTIMS;
            volatile struct spacing_trial *const spaced = spacing ? row : NULL;
            unsigned region;
            if (spacing) {
                trial->history = SUSTAIN_DIRTY;
                spaced->iterations = key % PAUSES ? SUSTAIN_SPACED_ITERATIONS : SUSTAIN_SHORT_ITERATIONS;
                trial->lead = SPACING_LEAD + (phase == AGED_PHASE ? SPACING_AGED_LEAD : 8 * phase);
                region = key / PAUSES;
            } else {
                const unsigned history = key % HISTORIES;
                trial->history = history;
                trial->lead = prefix_lead[history] + (phase == AGED_PHASE ? aged_lead[history] : 8 * phase);
                region = key / HISTORIES;
            }
            trial->trial.failed = measure_burst(trial, bases[region], dirty, r->pcm, code, length, spaced);
            r->failed |= trial->trial.failed;
            r->completed++;
        }

    for (unsigned visit = 0; !spacing && visit < VISITS; ++visit)
        for (unsigned region = 0; region < REGIONS; ++region)
            for (unsigned cell = 0; cell < HISTORY_CELLS; ++cell) {
                const unsigned base = visit * CELL_COUNT + region * HISTORIES * HISTORY_CELLS + cell;
                for (unsigned history = SUSTAIN_CLEAN; history < HISTORIES; ++history) {
                    volatile struct sustain_trial *const current = &rows[base + history * HISTORY_CELLS];
                    const volatile struct sustain_trial *const prior = current - HISTORY_CELLS;
                    if (!accu_timing_at_least((int32_t)(current->last_return - current->first_issue) -
                                                  (int32_t)(prior->last_return - prior->first_issue),
                                              1)) {
                        current->trial.failed |= BAD_TIMING;
                        r->failed |= BAD_TIMING;
                    }
                }
            }

    if (spacing)
        accu_cache_check_spacing_reciprocals(r, SPACING_CELLS, PHASES);

    volatile const uint32_t *const pcm = UncachedAddr(pcm_buffer);
    for (unsigned i = 0; i < sizeof pcm_buffer / sizeof *pcm_buffer; ++i)
        r->pcm_errors += pcm[i] != (i >= PCM_GUARD && i < PCM_GUARD + PCM_BYTES / 4 ? 0 : GUARD);
    if (r->pcm_errors)
        r->failed |= BAD_DATA;

done:
    sync_bus();
    r->ready = 1;
    sync_bus();
    accu_probe_capture(CACHE_VICTIM_SHORT, &storage, bytes);
    accu_exact_scored(result, r->failed, BAD_TIMING);
}
