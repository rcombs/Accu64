#include "cache_probe_short.h"
#include "cache_victim.h"

#include <libdragon.h>
#include <string.h>

enum {
    MAGIC = 0x43565331, VERSION = 4, REGION_VERSION = 5, RETOUCH_VERSION = 6,
    LINE = 116, AUDIO_LINE = 104, DEMAND_AGE = 1040, RETOUCH_AGE = 736, UNRELATED = 0x746af0,
    VI_REGS = 14, VI_MODE = 0x13016, H_VISIBLE = 0x006c02ec,
    PCM_BYTES = 512, PCM_GUARD = 16, DACRATE = 1520,
    VISITS = 2, REGIONS = 2, PLACEMENTS = 4, REGION_PLACEMENTS = 2, VICTIMS = 2, TEMPERATURES = 2,
    BAD_VIDEO = 1, BAD_AUDIO = 2, BAD_DEVICE = 4, BAD_DATA = 8, BAD_TIMING = 16,
};
enum { AI_ADDR, AI_LEN, AI_CONTROL, AI_STATUS, AI_RATE, AI_BITRATE };
enum { SP, DP, PI, SI, DEVICES };
enum touch_row { TOUCH_OLD, TOUCH_INCOMING, TOUCH_UNRELATED, TOUCH_ROWS };
#define BUSY UINT32_C(0x40000000)
#define FULL UINT32_C(0x80000000)
#define MI_AI UINT32_C(4)
#define GUARD UINT32_C(0x2784b6d1)
#define OLD_WORD UINT32_C(0x76438be0)
#define pcm_buffer ACCU_SCRATCH_ARRAY(cache_probe_pcm, uint32_t)
#define scan_buffer ACCU_SCRATCH_ARRAY(cache_probe_scan, uint16_t)
#define executable ACCU_SCRATCH_ARRAY(cache_probe_code, uint8_t)

/* The alternate wait bodies fill gaps skipped by the original phase. */
static const struct schedule {
    unsigned gap, cadence;
} schedules[] = {
    {24, 0}, {25, 0}, {26, 0}, {27, 0}, {28, 0}, {36, 0}, {37, 0}, {52, 0}, {192, 0},
    {31, 1}, {32, 1}, {33, 1}, {34, 1}, {35, 1}, {36, 1}, {37, 1}, {38, 1}, {39, 1},
};
static const struct schedule retouch_schedules[] = {
    {27, 0}, {192, 0},
    {31, 1}, {32, 1}, {33, 1}, {34, 1}, {35, 1}, {36, 1}, {37, 1}, {38, 1}, {39, 1},
};
enum { GAPS = sizeof schedules / sizeof *schedules,
       RETOUCH_GAPS = sizeof retouch_schedules / sizeof *retouch_schedules,
       CELLS = REGIONS * PLACEMENTS * VICTIMS * TEMPERATURES * GAPS,
       RETOUCH_CELLS = REGIONS * REGION_PLACEMENTS * VICTIMS * TEMPERATURES * TOUCH_ROWS * RETOUCH_GAPS };
static const unsigned bases[REGIONS] = {0x430000, 0x530000};
static const unsigned demand_offsets[PLACEMENTS] = {0x2300, 0x0300, 0x4300, 0x4300};
static volatile uint32_t *const vi = (void *)0xa4400000u;
static volatile uint32_t *const ai = (void *)0xa4500000u;
static volatile const uint32_t *const mi = (void *)0xa4300008u;

extern const uint8_t accu_cache_short_work[], accu_cache_short_work_end[];
extern const uint8_t accu_cache_short_delay[], accu_cache_short_delay_end[];
extern const uint8_t accu_cache_short_delay_delay_end[];

extern const uint8_t accu_cache_retouch_work[], accu_cache_retouch_work_end[];
extern const uint8_t accu_cache_retouch_delay[], accu_cache_retouch_delay_end[];
extern const uint8_t accu_cache_retouch_delay_delay_end[];

static size_t load_work(bool delay, bool retouch)
{
    const uint8_t *start = delay ? accu_cache_short_delay : accu_cache_short_work;
    const uint8_t *end = delay ? accu_cache_short_delay_end : accu_cache_short_work_end;
    if (retouch) {
        start = delay ? accu_cache_retouch_delay : accu_cache_retouch_work;
        end = delay ? accu_cache_retouch_delay_end : accu_cache_retouch_work_end;
    }
    const size_t length = (uintptr_t)end - (uintptr_t)start;
    if (length > sizeof executable)
        return 0;
    memcpy(executable, start, length);
    data_cache_hit_writeback(executable, length);
    inst_cache_hit_invalidate(executable, length);
    return length;
}

struct bracket { uint32_t lo, hi; };
struct edge { struct bracket count; uint32_t previous, current; };
struct sound { struct bracket count; uint32_t status, len, confirmed, beam, mi; };
struct timing {
    uint32_t old, incoming, demand, trigger, deadline, dirty, hot;
    uint32_t prime_end, issued, primary_return, demand_start, demand_return;
    uint32_t incoming_data, demand_data, primary_before, demand_before, primary_after, demand_after;
    uint32_t backing_before, backing_after;
};
struct trial {
    uint32_t failed;
    struct edge launch, anchor;
    struct bracket submit;
    struct sound before, after;
    struct timing timed;
    uint32_t devices_before[DEVICES], devices_after[DEVICES], byte_errors;
};
struct retouch {
    uint32_t address, target;
    struct bracket count;
    uint32_t value;
};
struct retouch_trial {
    struct trial trial;
    struct retouch touch;
};
struct packet {
    uint32_t magic, version, ready, failed, tv, completed, code, pcm, scan, pcm_errors;
    uint32_t vi[VI_REGS];
    struct trial trials[];
};
#define storage (*(struct packet *)ACCU_SCRATCH(probe_packet))
_Static_assert(sizeof(struct packet) + VISITS * CELLS * sizeof(struct trial) <= ACCU_probe_packet_BYTES,
               "Capture capacity");
_Static_assert(sizeof(struct packet) + VISITS * RETOUCH_CELLS * sizeof(struct retouch_trial) <=
               ACCU_probe_packet_BYTES, "Retouch capture capacity");
_Static_assert(offsetof(struct retouch_trial, touch) - offsetof(struct trial, timed) == SHORT_RETOUCH_ADDRESS &&
               sizeof(struct retouch_trial) == 236, "Retouch packet layout");
_Static_assert(offsetof(struct timing, backing_after) == SHORT_BACKING_AFTER &&
               offsetof(struct timing, issued) == SHORT_PRIMARY_START &&
               sizeof(struct timing) == SHORT_TIMED_BYTES && sizeof(struct trial) == 216,
               "Short refill packet layout");

static void sync_bus(void)
{
    __asm__ volatile("sync" ::: "memory");
}

#include "../tests/cache_victim_walk/platform.inc"

static uint32_t payload(uintptr_t address, unsigned word)
{
    return GUARD ^ (address & 0x1fffffffu) ^ (word * 0x01010101u);
}

static void seed(uint32_t *line, bool old)
{
    data_cache_hit_writeback_invalidate(line, 16);
    volatile uint32_t *const ram = UncachedAddr(line);
    for (unsigned word = 0; word < 4; ++word)
        ram[word] = old && word == 2 ? OLD_WORD : payload((uintptr_t)line, word);
}

static unsigned verify_words(uint32_t *line, bool old)
{
    unsigned errors = 0;
    volatile const uint32_t *const ram = UncachedAddr(line);
    for (unsigned word = 0; word < 4; ++word)
        errors += ram[word] != (old && word == 2 ? SHORT_MARKER : payload((uintptr_t)line, word));
    return errors;
}

static uint32_t valid_tag(uint32_t address)
{
    return ((address & 0x1ffff000u) >> 4) | 0x80;
}

static bool matches_audio(volatile const struct trial *t)
{
    return (t->before.status & (BUSY | FULL)) == BUSY &&
           (t->after.status & (BUSY | FULL)) == BUSY &&
           (t->before.confirmed & (BUSY | FULL)) == BUSY &&
           (t->after.confirmed & (BUSY | FULL)) == BUSY &&
           (t->before.mi & MI_AI) && (t->after.mi & MI_AI) &&
           t->after.len && t->after.len <= t->before.len && t->before.len <= PCM_BYTES;
}

struct addresses { uint32_t old, incoming, demand; };

static struct addresses addresses_for(unsigned region, unsigned placement, bool split_profile)
{
    if (split_profile) {
        static const struct addresses placements[REGIONS][REGION_PLACEMENTS] = {
            {{0x606af0, 0x5baaf0, 0x4aac80}, {0x506af0, 0x5baaf0, 0x4aac80}},
            {{0x5baaf0, 0x606af0, 0x4aac80}, {0x6baaf0, 0x606af0, 0x4aac80}},
        };
        return placements[region][placement];
    }
    const uint32_t local = bases[region];
    const uint32_t target = placement == PLACEMENTS - 1 ? bases[region ^ 1] : local;
    return (struct addresses){local + 0x180, local + 0x2180, target + demand_offsets[placement]};
}

static unsigned measure(volatile struct trial *t, struct addresses addresses,
                        bool dirty, bool hot, struct schedule plan, uint32_t pcm_address, size_t length,
                        volatile struct retouch *touch, enum touch_row row)
{
    uint32_t *const old = accu_expansion_workspace(addresses.old, 16);
    uint32_t *const incoming = accu_expansion_workspace(addresses.incoming, 16);
    uint32_t *const demand = accu_expansion_workspace(addresses.demand, 16);
    if (!old || !incoming || !demand)
        return BAD_DEVICE;
    seed(old, true);
    seed(incoming, false);
    seed(demand, false);
    uint32_t *unrelated = NULL;
    if (touch) {
        unrelated = accu_expansion_workspace(UNRELATED, 16);
        if (!unrelated)
            return BAD_DEVICE;
        seed(unrelated, false);
        uint32_t *const touch_lines[] = {old, incoming, unrelated};
        touch->address = (uintptr_t)UncachedAddr(touch_lines[row]);
    }
    devices(t->devices_before);
    if (!quiet(t->devices_before))
        return BAD_DEVICE;

    volatile struct timing *const timed = &t->timed;
    timed->old = (uintptr_t)old;
    timed->incoming = (uintptr_t)incoming;
    timed->demand = (uintptr_t)demand;
    timed->dirty = dirty;
    timed->hot = hot;
    for (size_t offset = 0; offset < length; offset += 32)
        __asm__ volatile("cache 0x14,0(%0)" :: "r"(executable + offset) : "memory");

    if (!beam_edge(&t->launch, AUDIO_LINE))
        return BAD_VIDEO;
    t->submit.lo = TICKS_READ();
    ai[AI_ADDR] = pcm_address;
    ai[AI_LEN] = PCM_BYTES;
    sync_bus();
    t->submit.hi = TICKS_READ();

    unsigned failed = 0;
    if (!beam_edge(&t->anchor, LINE)) {
        failed |= BAD_VIDEO;
    } else {
        timed->deadline = t->anchor.count.hi + DEMAND_AGE;
        timed->trigger = timed->deadline - plan.gap;
        if (touch)
            touch->target = t->anchor.count.hi + RETOUCH_AGE;
        t->before = sample();
        const uintptr_t delay_offset = touch
            ? (uintptr_t)accu_cache_retouch_delay_delay_end - (uintptr_t)accu_cache_retouch_delay
            : (uintptr_t)accu_cache_short_delay_delay_end - (uintptr_t)accu_cache_short_delay;
        const uint8_t *delay_end = plan.cadence ? executable + delay_offset : NULL;
        ((void (*)(volatile struct timing *, const uint8_t *))(uintptr_t)executable)(timed, delay_end);
        t->after = sample();
        devices(t->devices_after);
        if (!quiet(t->devices_after) || vi[9])
            failed |= BAD_DEVICE;
        if (!matches_audio(t))
            failed |= BAD_AUDIO;
        if ((t->before.beam & 0x3fe) != LINE || (t->after.beam & 0x3fe) != LINE)
            failed |= BAD_VIDEO;
        if (timed->trigger - timed->prime_end >= DEMAND_AGE ||
            timed->issued - timed->trigger >= 16 || timed->primary_return - timed->issued >= 128 ||
            timed->demand_start - timed->deadline >= 128 ||
            timed->demand_start - timed->primary_return >= 256 ||
            timed->demand_return - timed->demand_start >= 128)
            failed |= BAD_TIMING;

        t->byte_errors = verify_words(old, true) + verify_words(incoming, false) + verify_words(demand, false);
        if (touch) {
            if (touch->count.lo - touch->target >= 16 || touch->count.hi - touch->count.lo >= 128 ||
                timed->issued - touch->count.hi >= DEMAND_AGE ||
                touch->count.lo - timed->prime_end >= DEMAND_AGE)
                failed |= BAD_TIMING;
            t->byte_errors += verify_words(unrelated, false);
            if (touch->value != payload(touch->address, 0))
                failed |= BAD_DATA;
        }
        if (timed->incoming_data != payload((uintptr_t)incoming, 0) ||
            timed->demand_data != payload((uintptr_t)demand, 0) ||
            (timed->primary_before & 0xffffff80u) != valid_tag((uintptr_t)old) ||
            (hot ? (timed->demand_before & 0xffffff80u) != valid_tag((uintptr_t)demand)
                 : (timed->demand_before & 0x80u) != 0) ||
            (timed->primary_after & 0xffffff80u) != valid_tag((uintptr_t)incoming) ||
            (timed->demand_after & 0xffffff80u) != valid_tag((uintptr_t)demand) ||
            timed->backing_before != (dirty ? OLD_WORD : SHORT_MARKER) ||
            timed->backing_after != SHORT_MARKER || t->byte_errors)
            failed |= BAD_DATA;
    }
    if (!drain_audio())
        failed |= BAD_AUDIO;
    ai[AI_STATUS] = 0;
    sync_bus();
    return failed;
}

void accu_cache_short(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC || get_memory_size() <= ACCU_BASE_RAM_BYTES) {
        accu_skip(result, 1);
        return;
    }
    if (!accu_cache_probe_claim(result))
        return;

    const bool split_profile = accu_cache_short_profile != CACHE_SHORT_DEFAULT;
    const bool retouch = accu_cache_short_profile == CACHE_SHORT_RETOUCH;
    const unsigned placements = split_profile ? REGION_PLACEMENTS : PLACEMENTS;
    const unsigned gaps = retouch ? RETOUCH_GAPS : GAPS;
    const unsigned touches = retouch ? TOUCH_ROWS : 1;
    const unsigned cells = REGIONS * placements * VICTIMS * TEMPERATURES * touches * gaps;
    const size_t row_bytes = retouch ? sizeof(struct retouch_trial) : sizeof(struct trial);
    const size_t bytes = sizeof storage + VISITS * cells * row_bytes;
    memset(&storage, 0, bytes);
    data_cache_hit_writeback_invalidate(&storage, bytes);
    volatile struct packet *const r = UncachedAddr(&storage);
    r->magic = MAGIC;
    r->version = retouch ? RETOUCH_VERSION : split_profile ? REGION_VERSION : VERSION;
    r->tv = get_tv_type();
    r->code = (uintptr_t)executable;
    r->pcm = PhysicalAddr(pcm_buffer + PCM_GUARD);
    r->scan = PhysicalAddr(scan_buffer);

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
    unsigned cadence = (unsigned)-1;
    size_t length = 0;
    for (unsigned visit = 0; visit < VISITS; ++visit)
        for (unsigned step = 0; step < cells; ++step) {
            unsigned arm = visit ? cells - 1 - step : step;
            const unsigned gap = arm % gaps;
            const struct schedule plan = retouch ? retouch_schedules[gap] : schedules[gap];
            if (plan.cadence != cadence) {
                cadence = plan.cadence;
                length = load_work(cadence, retouch);
                if (!length) {
                    r->failed |= BAD_DEVICE;
                    goto done;
                }
            }
            unsigned pair = arm / gaps;
            const enum touch_row row = pair % touches;
            pair /= touches;
            const bool hot = pair % TEMPERATURES;
            pair /= TEMPERATURES;
            const bool dirty = pair % VICTIMS;
            pair /= VICTIMS;
            const unsigned placement = pair % placements;
            const unsigned region = pair / placements;
            volatile void *const sample = (volatile uint8_t *)r->trials + (visit * cells + arm) * row_bytes;
            volatile struct trial *const t = sample;
            volatile struct retouch *const touch = retouch ? &((volatile struct retouch_trial *)sample)->touch : NULL;
            t->failed = measure(t, addresses_for(region, placement, split_profile),
                                dirty, hot, plan, r->pcm, length, touch, row);
            r->failed |= t->failed;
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
