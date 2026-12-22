#include "cache_beam_copy.h"
#include "cache_probe_short.h"
#include "cache_victim.h"
#include "memory/memory_map.h"
#include "scratch_code.h"

#include <rdk.h>
#include <string.h>

#define BEAM_LATE(name) __attribute__((section(".text.accu64.after_timing.beam_copy." #name)))
#define CACHE_PROBE_PLATFORM(name) BEAM_LATE(name)
#define beam_edge beam_copy_anchor
#include "cache_probe_short_shared.inc"
#undef beam_edge
#undef CACHE_PROBE_PLATFORM

#define code_area ACCU_SCRATCH_ARRAY(beam_copy_code, uint8_t)
#define source_area ACCU_SCRATCH_ARRAY(beam_copy_source, uint32_t)
#define dest_area ACCU_SCRATCH_ARRAY(beam_copy_dest, uint32_t)

enum { BEAM_COPY_VERSION = 13, BEAM_STORE_VERSION = 15, SOURCE_STATES = 2, ALIGNMENTS = 2 };
enum { NO_TAP, FIRST_SW, FOUR_SW, STORE_TAPS };
enum { STORE_CELLS = 2 * ALIGNMENTS * SOURCE_STATES * STORE_TAPS };
enum { SHAM, WORDS, PACED_COPY, KERNELS };
enum { UNCACHED, COLD, RESIDENT, DEST_STATES };
enum { CELLS = KERNELS * DEST_STATES * SOURCE_STATES * ALIGNMENTS };

extern const uint8_t accu_cache_beam_copy_work[], accu_cache_beam_copy_work_end[];
extern const uint8_t accu_cache_beam_copy_words[], accu_cache_beam_copy_sham[];
extern const uint8_t accu_cache_beam_copy_paced[], accu_cache_beam_store_paced[];
extern const uint8_t accu_cache_beam_store_work[], accu_cache_beam_store_work_end[];
extern const uint8_t accu_cache_beam_store_first[], accu_cache_beam_store_group[];
extern const uint32_t accu_cache_beam_store_count[];

struct copy_window {
    uint32_t source, dest, kernel, paced_kernel, pcm, timeout;
    struct edge launch;
    uint32_t tag[4];
    struct bracket copy, return_call;
    union {
        struct bracket submit;
        uint32_t store_opening;
    };
};

struct copy_trial {
    struct copy_window timed;
    struct edge anchor;
    struct sound opening;
    uint32_t devices[DEVICES];
    uint32_t errors, failed;
};

struct store_trial {
    struct copy_window timed;
    uint32_t stamp;
    struct edge audio_edge;
    struct bracket offer;
    struct sound before, after;
    uint32_t devices[DEVICES], errors, failed;
};

_Static_assert(offsetof(struct store_trial, stamp) == BEAM_COPY_STORE_STAMP &&
               offsetof(struct store_trial, timed.store_opening) == BEAM_STORE_OPENING &&
               offsetof(struct store_trial, audio_edge) == BEAM_STORE_AUDIO_EDGE &&
               offsetof(struct store_trial, offer) == BEAM_STORE_OFFER &&
               offsetof(struct store_trial, before) == BEAM_STORE_BEFORE &&
               offsetof(struct store_trial, after) == BEAM_STORE_AFTER &&
               OLD_WORD == BEAM_STORE_OLD_WORD && GUARD == BEAM_STORE_GUARD &&
               sizeof(struct store_trial) == 188 &&
               sizeof(struct store_trial) <= ACCU_beam_store_trial_BYTES &&
               sizeof(struct packet) + VISITS * STORE_CELLS * sizeof(struct store_trial) <= ACCU_probe_packet_BYTES,
               "Beam store packet and assembly layout");

_Static_assert(AUDIO_LINE == BEAM_COPY_AUDIO_LINE && PCM_BYTES == BEAM_COPY_PCM_BYTES &&
               offsetof(struct copy_window, launch) == BEAM_COPY_VALUES &&
               offsetof(struct copy_window, tag) == BEAM_COPY_TAGS &&
               offsetof(struct copy_window, copy) == BEAM_COPY_BEFORE &&
               offsetof(struct copy_window, return_call) == BEAM_COPY_LEAVE &&
               offsetof(struct copy_window, submit) == BEAM_COPY_SUBMIT &&
               sizeof(struct copy_window) == BEAM_COPY_ARG_BYTES &&
               sizeof(struct copy_trial) == 148 &&
               sizeof(struct packet) + VISITS * CELLS * sizeof(struct copy_trial) <= ACCU_probe_packet_BYTES,
               "Beam copy packet and assembly layout");

#include "cache_beam_lines.inc"

static BEAM_LATE(check) unsigned check_lines(volatile const struct copy_window *w,
                                            unsigned align, bool copied)
{
    data_cache_hit_writeback(source_area, sizeof source_area);
    data_cache_hit_writeback(dest_area, sizeof dest_area);
    volatile const uint32_t *const source = UncachedAddr(source_area);
    volatile const uint32_t *const dest = UncachedAddr(dest_area);
    const uint32_t stamp[] = {w->launch.count.lo, w->launch.count.hi, w->launch.previous, w->launch.current};
    const unsigned source_offset = (w->source - (uintptr_t)source_area) / 4;
    unsigned errors = 0;
    for (unsigned i = 0; i < 8; ++i) {
        const unsigned source_word = i - source_offset;
        errors += source[i] != (source_word < 4 ? stamp[source_word] : OLD_WORD + i);
        const unsigned word = i - align;
        errors += dest[i] != (copied && word < 4 ? stamp[word] : GUARD + i);
    }
    return errors;
}

static BEAM_LATE(tags) bool tags_match(volatile const struct copy_window *w,
                                      bool source_warm, bool dest_warm)
{
    for (unsigned i = 0; i < 2; ++i) {
        const uint32_t source_tag = w->tag[i];
        const uint32_t dest_tag = w->tag[i + 2];
        const uint32_t off = i * 16;
        if ((source_warm ? (source_tag & 0xffffff80u) != valid_tag(w->source + off) : source_tag & 0x80) ||
            (dest_warm ? (dest_tag & 0xffffff80u) != valid_tag(w->dest + off) : dest_tag & 0x80))
            return false;
    }
    return true;
}

static BEAM_LATE(measure) uint32_t measure(volatile struct copy_trial *trial, uint32_t kernel,
                                          uint32_t pcm, uint32_t paced_kernel, unsigned mode,
                                          unsigned dest_state, bool source_warm, unsigned align)
{
    volatile struct copy_window *const w = &trial->timed;
    devices(trial->devices);
    if (!quiet(trial->devices))
        return BAD_DEVICE;
    prepare_lines(source_area, source_warm, OLD_WORD);
    prepare_lines(dest_area, dest_state == RESIDENT, GUARD);
    w->source = (uintptr_t)source_area;
    uint32_t *const dest = dest_area + align;
    w->dest = (uintptr_t)(dest_state == UNCACHED ? UncachedAddr(dest) : dest);
    w->kernel = kernel;
    w->paced_kernel = paced_kernel;
    w->pcm = pcm;
    w->timeout = TICKS_FROM_MS(40);

    typedef bool (*run_fn)(volatile struct copy_window *);
    if (!((run_fn)(uintptr_t)code_area)(w))
        return BAD_VIDEO;

    unsigned failed = 0;
    if (!beam_copy_anchor(&trial->anchor, LINE)) {
        failed |= BAD_VIDEO;
    } else {
        trial->opening = sample();
        const volatile struct sound *const ai_open = &trial->opening;
        if ((ai_open->status & (BUSY | FULL)) != BUSY ||
            (ai_open->confirmed & (BUSY | FULL)) != BUSY ||
            !ai_open->len || ai_open->len > PCM_BYTES || !(ai_open->mi & MI_AI))
            failed |= BAD_AUDIO;
        if ((ai_open->beam & 0x3fe) != LINE)
            failed |= BAD_VIDEO;
    }

    if ((w->launch.previous & 0x3fe) != AUDIO_LINE - 2 ||
        (w->launch.current & 0x3fe) != AUDIO_LINE || vi[9])
        failed |= BAD_VIDEO;
    if (!drain_audio())
        failed |= BAD_AUDIO;
    ai[AI_STATUS] = 0;
    sync_bus();
    devices(trial->devices);
    if (!quiet(trial->devices))
        failed |= BAD_DEVICE;
    if (!tags_match(w, source_warm, dest_state == RESIDENT))
        failed |= BAD_DATA;
    trial->errors = check_lines(w, align, mode != SHAM);
    if (trial->errors)
        failed |= BAD_DATA;
    const uint32_t stage = w->copy.lo - w->launch.count.hi;
    const uint32_t copy = w->copy.hi - w->copy.lo;
    if ((!accu_timing_at_most(w->launch.count.hi - w->launch.count.lo, (128) - 1) ||
         (source_warm ? !accu_timing_in_range(stage, 6, 9) : !accu_timing_in_range(stage, 48, 96)) ||
         (mode == SHAM ? !accu_timing_in_range(copy, 2, 4) : !accu_timing_in_range(copy, (4) + 1, (192) - 1)) ||
         !accu_timing_at_most(w->return_call.lo - w->copy.hi, (4) - 1) ||
         !accu_timing_at_most(w->return_call.hi - w->return_call.lo, (4) - 1) ||
         !accu_timing_at_most(w->submit.lo - w->return_call.hi, (4) - 1) ||
         !accu_timing_at_most(w->submit.hi - w->submit.lo, (128) - 1) ||
         !accu_timing_at_most(w->submit.hi - w->launch.count.hi, (512) - 1)))
        failed |= BAD_TIMING;
    return failed;
}

static BEAM_LATE(store_measure) __attribute__((noinline, noclone)) uint32_t measure_stores(volatile struct store_trial *trial,
                                                        uint32_t pcm, uint32_t paced_kernel,
                                                        bool active, bool source_warm,
                                                        bool split, unsigned tap)
{
    volatile struct copy_window *const w = &trial->timed;
    devices(trial->devices);
    if (!quiet(trial->devices))
        return BAD_DEVICE;
    const size_t first = (uintptr_t)accu_cache_beam_store_first - (uintptr_t)accu_cache_beam_store_work;
    const size_t group = (uintptr_t)accu_cache_beam_store_group - (uintptr_t)accu_cache_beam_store_work;
    volatile uint32_t *const first_slot = (void *)(code_area + first);
    volatile uint32_t *const group_slot = (void *)(code_area + group);
    *first_slot = tap == FIRST_SW ? *accu_cache_beam_store_count : 0;
    *group_slot = tap == FOUR_SW ? *accu_cache_beam_store_count : 0;
    __asm__ volatile("cache 0x19,0(%0); cache 0x19,0(%1); sync;"
                     "cache 0x10,0(%0); cache 0x10,0(%1)"
                     :: "r"(first_slot), "r"(group_slot) : "memory");
    w->source = (uintptr_t)(source_area + (split ? 2 : 0));
    w->dest = (uintptr_t)UncachedAddr(dest_area + 1);
    w->kernel = w->paced_kernel = paced_kernel;
    w->pcm = active ? pcm : 0;
    w->timeout = TICKS_FROM_MS(40);

    typedef bool (*run_fn)(volatile struct store_trial *, bool);
    const bool observed = ((run_fn)(uintptr_t)code_area)(trial, source_warm);
    unsigned failed = 0;
    if (!drain_audio())
        failed |= BAD_AUDIO;
    ai[AI_STATUS] = 0;
    sync_bus();
    if (!observed)
        return failed | BAD_VIDEO;
    if (!store_audio_matches(&trial->before, active) || !store_audio_matches(&trial->after, active) ||
        trial->after.len > trial->before.len)
        failed |= BAD_AUDIO;
    devices(trial->devices);
    if (!quiet(trial->devices))
        failed |= BAD_DEVICE;
    const uint32_t opening = w->store_opening;
    if ((trial->audio_edge.previous & 0x3fe) != BEAM_STORE_AUDIO_LINE - 2 ||
        (trial->audio_edge.current & 0x3fe) != BEAM_STORE_AUDIO_LINE ||
        (trial->before.beam & 0x3fe) != BEAM_STORE_AUDIO_LINE || (trial->after.beam & 0x3fe) != AUDIO_LINE ||
        (w->launch.previous & 0x3fe) != AUDIO_LINE - 2 || (w->launch.current & 0x3fe) != AUDIO_LINE ||
        opening - trial->offer.hi > TICKS_FROM_MS(1) || vi[9])
        failed |= BAD_VIDEO;
    trial->errors = check_lines(w, 1, true);
    if (trial->errors || !tags_match(w, source_warm, false))
        failed |= BAD_DATA;

    const uint32_t stage = w->copy.lo - opening;
    const uint32_t copy = w->copy.hi - w->copy.lo;
    const uint32_t stamp = trial->stamp - opening;
    if ((!accu_timing_at_most(w->launch.count.hi - w->launch.count.lo, 63) ||
         !accu_timing_at_most(trial->audio_edge.count.hi - trial->audio_edge.count.lo, 63) ||
         !accu_timing_in_range(opening - w->launch.count.hi, BEAM_STORE_DELAY, BEAM_STORE_DELAY + 4) ||
         (source_warm ? !accu_timing_in_range(stage, 7, 8) :
          split ? !accu_timing_in_range(stage, 48, 49) : !accu_timing_in_range(stage, 29, 30)) ||
         !accu_timing_at_least(copy, 23) || !accu_timing_at_most(copy, 24) ||
         !accu_timing_at_most(w->return_call.lo - w->copy.hi, (4) - 1) ||
         !accu_timing_at_most(w->return_call.hi - w->return_call.lo, (4) - 1)))
        failed |= BAD_TIMING;
    if (tap == FIRST_SW) {
        /* Keep the variable allocation interval separate from the
         * remainder, where a split cold source adds a second allocation. */
        const unsigned tail = !source_warm && split ? 24 : 5;
        if (!(source_warm ? accu_timing_in_range(stamp, 2, 2) : accu_timing_in_range(stamp, 24, 25)) ||
            !accu_timing_in_range(stage - stamp, tail, tail + 1))
            failed |= BAD_TIMING;
    } else if (tap == FOUR_SW) {
        const unsigned low = source_warm ? 5 : split ? 45 : 27;
        const unsigned high = source_warm ? 5 : split ? 47 : 28;
        if (!accu_timing_in_range(stamp, low, high) || !accu_timing_in_range(stage - stamp, 2, 3))
            failed |= BAD_TIMING;
    } else if (trial->stamp) {
        failed |= BAD_TIMING | BAD_DATA;
    }
    return failed;
}

static BEAM_LATE(run) void accu_cache_beam_copy(struct accu_result *result, bool stores)
{
    if (get_tv_type() != TV_NTSC || get_memory_size() <= ACCU_BASE_RAM_BYTES) {
        accu_skip(result, 1);
        return;
    }
    if (!accu_cache_probe_claim(result))
        return;
    const size_t bytes = sizeof storage + VISITS * (stores ? STORE_CELLS * sizeof(struct store_trial)
                                                            : CELLS * sizeof(struct copy_trial));
    memset(&storage, 0, bytes);
    data_cache_hit_writeback_invalidate(&storage, bytes);
    volatile struct packet *const r = UncachedAddr(&storage);
    const uint8_t *const work = stores ? accu_cache_beam_store_work : accu_cache_beam_copy_work;
    const uint8_t *const end = stores ? accu_cache_beam_store_work_end : accu_cache_beam_copy_work_end;
    const size_t length = (uintptr_t)end - (uintptr_t)work;
    r->magic = MAGIC;
    r->version = stores ? BEAM_STORE_VERSION : BEAM_COPY_VERSION;
    r->tv = get_tv_type();
    r->code = (uintptr_t)code_area;
    r->pcm = PhysicalAddr(pcm_buffer + PCM_GUARD);
    r->scan = PhysicalAddr(scan_buffer);
    accu_install_code(code_area, (const void *)work, length);
    const uint32_t kernels[] = {
        (uintptr_t)code_area + (uintptr_t)accu_cache_beam_copy_sham - (uintptr_t)accu_cache_beam_copy_work,
        (uintptr_t)code_area + (uintptr_t)accu_cache_beam_copy_words - (uintptr_t)accu_cache_beam_copy_work,
        (uintptr_t)code_area + (uintptr_t)accu_cache_beam_copy_paced - (uintptr_t)accu_cache_beam_copy_work,
    };
    const uint32_t store_kernel =
        (uintptr_t)code_area + (uintptr_t)accu_cache_beam_store_paced - (uintptr_t)accu_cache_beam_store_work;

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

    if (stores) {
        volatile struct store_trial *const live = UncachedAddr(ACCU_SCRATCH(beam_store_trial));
        volatile struct store_trial *const rows = (volatile void *)r->trials;
        for (unsigned visit = 0; visit < VISITS; ++visit)
            for (unsigned step = 0; step < STORE_CELLS; ++step) {
                const unsigned arm = visit ? STORE_CELLS - 1 - step : step;
                const bool active = arm / (STORE_TAPS * SOURCE_STATES * ALIGNMENTS);
                const bool split = arm / (STORE_TAPS * SOURCE_STATES) % ALIGNMENTS;
                const bool warm = arm / STORE_TAPS % SOURCE_STATES;
                memset((void *)live, 0, sizeof(*live));
                live->failed = measure_stores(live, r->pcm, store_kernel, active, warm, split, arm % STORE_TAPS);
                rows[visit * STORE_CELLS + arm] = *live;
                r->failed |= live->failed;
                r->completed++;
            }
    } else {
        volatile struct copy_trial *const rows = (volatile void *)r->trials;
        for (unsigned visit = 0; visit < VISITS; ++visit)
            for (unsigned step = 0; step < CELLS; ++step) {
                const unsigned arm = visit ? CELLS - 1 - step : step;
                const unsigned mode = arm % KERNELS;
                const unsigned dest = arm / KERNELS % DEST_STATES;
                const bool warm = arm / (KERNELS * DEST_STATES) % SOURCE_STATES;
                const unsigned align = arm / (KERNELS * DEST_STATES * SOURCE_STATES);
                volatile struct copy_trial *const trial = &rows[visit * CELLS + arm];
                trial->failed = measure(trial, kernels[mode], r->pcm, kernels[PACED_COPY], mode, dest, warm, align);
                r->failed |= trial->failed;
                r->completed++;
            }
    }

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

void accu_cache_beam_first_profile(struct accu_result *, unsigned);

void accu_cache_sustain_timing(struct accu_result *);

BEAM_LATE(dispatch) void accu_cache_sustain(struct accu_result *result)
{
    const uint32_t scope = accu_test_argument();
    if (scope >= ACCU_CACHE_BEAM_FIRST)
        accu_cache_beam_first_profile(result, scope);
    else if (scope == ACCU_CACHE_BEAM_COPY || scope == ACCU_CACHE_BEAM_STORES)
        accu_cache_beam_copy(result, scope == ACCU_CACHE_BEAM_STORES);
    else
        accu_cache_sustain_timing(result);
}
