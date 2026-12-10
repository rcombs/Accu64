#include "cache_beam_copy.h"
#include "cache_probe_short.h"
#include "cache_victim.h"
#include "memory_map.h"

#include <libdragon.h>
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

enum { BEAM_COPY_VERSION = 9, SOURCE_STATES = 2, ALIGNMENTS = 2 };
enum { SHAM, WORDS, LIBRARY, KERNELS };
enum { UNCACHED, COLD, RESIDENT, DEST_STATES };
enum { CELLS = KERNELS * DEST_STATES * SOURCE_STATES * ALIGNMENTS };

extern const uint8_t accu_cache_beam_copy_work[], accu_cache_beam_copy_work_end[];
extern const uint8_t accu_cache_beam_copy_words[], accu_cache_beam_copy_sham[];

struct copy_window {
    uint32_t source, dest, kernel, library, pcm, timeout;
    struct edge launch;
    uint32_t tag[4];
    struct bracket copy, return_call, submit;
};

struct copy_trial {
    struct copy_window timed;
    struct edge anchor;
    struct sound opening;
    uint32_t devices[DEVICES];
    uint32_t errors, failed;
};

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

static BEAM_LATE(prepare) void prepare_lines(uint32_t *line, bool warm, uint32_t mark)
{
    /* A previously resident alias would introduce a dirty-victim
     * writeback in the intended empty-index arm. */
    __asm__ volatile("cache 0x01,0(%0); cache 0x01,16(%0); sync" :: "r"(line) : "memory");
    volatile uint32_t *const backing = UncachedAddr(line);
    for (unsigned i = 0; i < 8; ++i)
        backing[i] = mark + i;
    sync_bus();
    if (warm) {
        volatile const uint32_t *const cached = line;
        (void)cached[0];
        (void)cached[4];
    }
}

static BEAM_LATE(check) unsigned check_lines(volatile const struct copy_window *w,
                                            unsigned align, bool copied)
{
    data_cache_hit_writeback(source_area, sizeof source_area);
    data_cache_hit_writeback(dest_area, sizeof dest_area);
    volatile const uint32_t *const source = UncachedAddr(source_area);
    volatile const uint32_t *const dest = UncachedAddr(dest_area);
    const uint32_t stamp[] = {w->launch.count.lo, w->launch.count.hi, w->launch.previous, w->launch.current};
    unsigned errors = 0;
    for (unsigned i = 0; i < 8; ++i) {
        errors += source[i] != (i < 4 ? stamp[i] : OLD_WORD + i);
        const unsigned word = i - align;
        errors += dest[i] != (copied && word < 4 ? stamp[word] : GUARD + i);
    }
    return errors;
}

static BEAM_LATE(measure) uint32_t measure(volatile struct copy_trial *trial, uint32_t kernel,
                                          uint32_t pcm, size_t code_bytes, unsigned mode,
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
    w->library = (uintptr_t)memcpy;
    w->pcm = pcm;
    w->timeout = TICKS_FROM_MS(40);

    for (size_t offset = 0; offset < code_bytes; offset += 32)
        __asm__ volatile("cache 0x14,0(%0)" :: "r"(code_area + offset) : "memory");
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
    for (unsigned i = 0; i < 2; ++i) {
        const uint32_t source_tag = w->tag[i];
        const uint32_t dest_tag = w->tag[i + 2];
        const uint32_t off = i * 16;
        if ((source_warm ? (source_tag & 0xffffff80u) != valid_tag(w->source + off) : source_tag & 0x80) ||
            (dest_state == RESIDENT ? (dest_tag & 0xffffff80u) != valid_tag(w->dest + off) : dest_tag & 0x80))
            failed |= BAD_DATA;
    }
    trial->errors = check_lines(w, align, mode != SHAM);
    if (trial->errors)
        failed |= BAD_DATA;
    const uint32_t stage = w->copy.lo - w->launch.count.hi;
    const uint32_t copy = w->copy.hi - w->copy.lo;
    if (w->launch.count.hi - w->launch.count.lo >= 128 ||
        (source_warm ? stage < 6 || stage > 9 : stage < 48 || stage > 96) ||
        (mode == SHAM ? copy < 2 || copy > 4 : copy <= 4 || copy >= 192) ||
        w->return_call.lo - w->copy.hi >= 4 ||
        w->return_call.hi - w->return_call.lo >= 4 ||
        w->submit.lo - w->return_call.hi >= 4 ||
        w->submit.hi - w->submit.lo >= 128 ||
        w->submit.hi - w->launch.count.hi >= 512)
        failed |= BAD_TIMING;
    return failed;
}

static BEAM_LATE(run) void accu_cache_beam_copy(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC || get_memory_size() <= ACCU_BASE_RAM_BYTES) {
        accu_skip(result, 1);
        return;
    }
    if (!accu_cache_probe_claim(result))
        return;
    const size_t bytes = sizeof storage + VISITS * CELLS * sizeof(struct copy_trial);
    memset(&storage, 0, bytes);
    data_cache_hit_writeback_invalidate(&storage, bytes);
    volatile struct packet *const r = UncachedAddr(&storage);
    const size_t length = (uintptr_t)accu_cache_beam_copy_work_end - (uintptr_t)accu_cache_beam_copy_work;
    r->magic = MAGIC;
    r->version = BEAM_COPY_VERSION;
    r->tv = get_tv_type();
    r->code = (uintptr_t)code_area;
    r->pcm = PhysicalAddr(pcm_buffer + PCM_GUARD);
    r->scan = PhysicalAddr(scan_buffer);
    memcpy(code_area, accu_cache_beam_copy_work, length);
    data_cache_hit_writeback(code_area, length);
    inst_cache_hit_invalidate(code_area, length);
    const uint32_t kernels[] = {
        (uintptr_t)code_area + (uintptr_t)accu_cache_beam_copy_sham - (uintptr_t)accu_cache_beam_copy_work,
        (uintptr_t)code_area + (uintptr_t)accu_cache_beam_copy_words - (uintptr_t)accu_cache_beam_copy_work,
        (uintptr_t)memcpy,
    };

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

    volatile struct copy_trial *const rows = (volatile void *)r->trials;
    for (unsigned visit = 0; visit < VISITS; ++visit)
        for (unsigned step = 0; step < CELLS; ++step) {
            const unsigned arm = visit ? CELLS - 1 - step : step;
            const unsigned mode = arm % KERNELS;
            const unsigned dest = arm / KERNELS % DEST_STATES;
            const bool warm = arm / (KERNELS * DEST_STATES) % SOURCE_STATES;
            const unsigned align = arm / (KERNELS * DEST_STATES * SOURCE_STATES);
            volatile struct copy_trial *const trial = &rows[visit * CELLS + arm];
            trial->failed = measure(trial, kernels[mode], r->pcm, length, mode, dest, warm, align);
            r->failed |= trial->failed;
            r->completed++;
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
    accu_exact(result, r->failed, 0);
}

void accu_cache_sustain_timing(struct accu_result *);

BEAM_LATE(dispatch) void accu_cache_sustain(struct accu_result *result)
{
    if (accu_memory_map_argument() == ACCU_CACHE_BEAM_COPY)
        accu_cache_beam_copy(result);
    else
        accu_cache_sustain_timing(result);
}
