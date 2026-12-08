#include <libdragon.h>
#include <stdint.h>
#include <usb.h>

enum {
    MAGIC = 0x43564144, CACHE_BYTES = 8192, ARENA_BYTES = 32768,
    LINE = 116, AUDIO_LINE = 104, DEMAND_AGE = 1040,
    VI_REGS = 14, VI_MODE = 0x13016, H_VISIBLE = 0x006c02ec,
    PCM_BYTES = 512, PCM_GUARD = 16, DACRATE = 1520,
    VISITS = 2, AUDIO = 2, VICTIMS = 2, TEMPERATURES = 2,
#ifdef ACCU64_ADMISSION_HISTORY
    VERSION = 2, PLACEMENTS = 3, HISTORIES = 2, GAPS = 1,
#else
    VERSION = 1, PLACEMENTS = 2, HISTORIES = 1, GAPS = 4,
#endif
    CELLS = PLACEMENTS * HISTORIES * AUDIO * VICTIMS * TEMPERATURES * GAPS,
    BAD_REGION = 1, BAD_VIDEO = 2, BAD_AUDIO = 4, BAD_DEVICE = 8,
    BAD_DATA = 16, BAD_SIGNAL = 32, BAD_TIMEOUT = 64, BAD_PCM = 128,
};
enum { AI_ADDR, AI_LEN, AI_CONTROL, AI_STATUS, AI_RATE, AI_BITRATE };
enum { SP, DP, PI, SI, DEVICES };
#define BUSY UINT32_C(0x40000000)
#define FULL UINT32_C(0x80000000)
#define MI_AI UINT32_C(4)
#define GUARD UINT32_C(0x2784b6d1)
#define UPDATED UINT32_C(0xac1d611e)
#define PLACEMENT(name) __attribute__((section(".walk_" #name)))

#ifdef ACCU64_ADMISSION_HISTORY
static const unsigned gaps[GAPS] = {192};
/* The intervening load uses its own cache index, in the third demand's row. */
static const unsigned refill_offset = 0x4200;
static const unsigned refill_lead = 96;
static const unsigned demand_offsets[PLACEMENTS] = {0x2300, 0x300, 0x4300};
#else
static const unsigned gaps[GAPS] = {28, 36, 48, 192};
#endif
static volatile uint32_t *const vi = (void *)0xa4400000u;
static volatile uint32_t *const ai = (void *)0xa4500000u;
static volatile const uint32_t *const mi = (void *)0xa4300008u;

static _Alignas(2 * CACHE_BYTES) uint32_t arena[ARENA_BYTES / 4] PLACEMENT(arena);
static _Alignas(CACHE_BYTES) uint32_t pcm[PCM_BYTES / 4 + 2 * PCM_GUARD] PLACEMENT(pcm);
static _Alignas(64) uint16_t scan[320 * 240] PLACEMENT(scan);
static _Alignas(32) uint8_t executable[1024] PLACEMENT(code);
extern const uint8_t admission_observer[], admission_observer_end[];

struct bracket { uint32_t lo, hi; };
struct edge { struct bracket count; uint32_t previous, current; };
struct sound { struct bracket count; uint32_t status, len, confirmed, beam, mi; };
struct timing {
    uint32_t incoming, demand, trigger, deadline;
    uint32_t issued, primary_return, demand_start, demand_return, incoming_data, demand_data;
#ifdef ACCU64_ADMISSION_HISTORY
    uint32_t refill, refill_trigger, refill_start, refill_return, refill_data;
#endif
};
struct trial {
    uint32_t failed;
    struct edge launch, anchor;
    struct bracket submit;
    struct sound before, after;
    struct timing timed;
    uint32_t backing_before, backing_after;
};
struct packet {
    uint32_t magic, version, ready, failed, tv, completed, steps, code, arena, pcm, scan, pcm_errors;
    uint32_t vi[VI_REGS], before[DEVICES], after[DEVICES];
#ifdef ACCU64_ADMISSION_HISTORY
    struct trial trials[VISITS][HISTORIES][PLACEMENTS][AUDIO][VICTIMS][TEMPERATURES][GAPS];
#else
    struct trial trials[VISITS][PLACEMENTS][AUDIO][VICTIMS][TEMPERATURES][GAPS];
#endif
};
static _Alignas(16) struct packet storage;
_Static_assert(offsetof(struct timing, issued) == 16, "Assembly timing layout");
#ifdef ACCU64_ADMISSION_HISTORY
_Static_assert(offsetof(struct timing, refill) == 40, "Assembly refill layout");
_Static_assert(sizeof(struct trial) == 168 && sizeof(struct packet) == 16264, "History packet layout");
#else
_Static_assert(sizeof(struct trial) == 148 && sizeof(struct packet) == 19080, "Admission packet layout");
#endif

static void sync_bus(void)
{
    __asm__ volatile("sync" ::: "memory");
}

#include "platform.inc"

static void warm_code(void)
{
    const size_t length = (uintptr_t)admission_observer_end - (uintptr_t)admission_observer;
    for (size_t offset = 0; offset < length; offset += 32)
        __asm__ volatile("cache 0x14,0(%0)" :: "r"(executable + offset) : "memory");
}

static bool audio_matches(const volatile struct trial *t, bool active)
{
    const uint32_t wanted = active ? BUSY : 0;
    const uint32_t before = t->before.len, after = t->after.len;
    return (t->before.status & (BUSY | FULL)) == wanted &&
           (t->after.status & (BUSY | FULL)) == wanted &&
           (t->before.confirmed & (BUSY | FULL)) == wanted &&
           (t->after.confirmed & (BUSY | FULL)) == wanted &&
           (t->before.mi & MI_AI) == (active ? MI_AI : 0) &&
           (t->after.mi & MI_AI) == (active ? MI_AI : 0) &&
           (active ? after && after <= before && before <= PCM_BYTES : !before && !after);
}

static unsigned measure(volatile struct trial *t, bool active, bool dirty, bool hot,
#ifdef ACCU64_ADMISSION_HISTORY
                        unsigned placement, bool refill_cold, unsigned gap, uint32_t pcm_address)
#else
                        bool near_victim, unsigned gap, uint32_t pcm_address)
#endif
{
    uint32_t *const old = arena + 0x180 / 4;
    uint32_t *const incoming = arena + 0x2180 / 4;
#ifdef ACCU64_ADMISSION_HISTORY
    uint32_t *const demand = arena + demand_offsets[placement] / 4;
#else
    uint32_t *const demand = arena + (near_victim ? 0x300 : 0x2300) / 4;
#endif
    data_cache_hit_writeback_invalidate(arena, sizeof arena);
    volatile uint32_t *const old_ram = UncachedAddr(old);
    volatile uint32_t *const incoming_ram = UncachedAddr(incoming);
    volatile uint32_t *const demand_ram = UncachedAddr(demand);
    old_ram[0] = incoming_ram[0] = demand_ram[0] = GUARD;
    old_ram[2] = GUARD;
    old_ram[3] = incoming_ram[3] = demand_ram[3] = GUARD;
#ifdef ACCU64_ADMISSION_HISTORY
    uint32_t *const refill = arena + refill_offset / 4;
    volatile uint32_t *const refill_ram = UncachedAddr(refill);
    refill_ram[0] = UPDATED;
    refill_ram[3] = GUARD;
#endif
    sync_bus();

    /* Keep the same cached payload in the old line and commit it early
       in the clean arm. The hot control primes the upcoming demand. */
    old[2] = UPDATED;
    if (!dirty)
        data_cache_hit_writeback(old, 16);
    if (hot && *(volatile uint32_t *)demand != GUARD)
        return BAD_DATA;
#ifdef ACCU64_ADMISSION_HISTORY
    if (!refill_cold && *(volatile uint32_t *)refill != UPDATED)
        return BAD_DATA;
#endif
    t->backing_before = old_ram[2];
    warm_code();

    if (!beam_edge(&t->launch, AUDIO_LINE))
        return BAD_VIDEO;
    t->submit.lo = TICKS_READ();
    if (active) {
        ai[AI_ADDR] = pcm_address;
        ai[AI_LEN] = PCM_BYTES;
    }
    sync_bus();
    t->submit.hi = TICKS_READ();

    unsigned failed = 0;
    if (!beam_edge(&t->anchor, LINE)) {
        failed = BAD_VIDEO;
    } else {
        const uint32_t deadline = t->anchor.count.hi + DEMAND_AGE;
        struct timing timed = {(uintptr_t)incoming, (uintptr_t)demand, deadline - gap, deadline};
#ifdef ACCU64_ADMISSION_HISTORY
        timed.refill = (uintptr_t)refill;
        timed.refill_trigger = deadline - refill_lead;
#endif
        t->before = sample();
        ((void (*)(struct timing *))(uintptr_t)executable)(&timed);
        t->after = sample();
        t->timed = timed;
        if (!audio_matches(t, active))
            failed |= BAD_SIGNAL;
        if (timed.issued - timed.trigger >= 256 || timed.primary_return - timed.issued >= 256 ||
            timed.demand_start - deadline >= 256 || timed.demand_return - timed.demand_start >= 256)
            failed |= BAD_TIMEOUT;
        sync_bus();
        t->backing_after = old_ram[2];
#ifdef ACCU64_ADMISSION_HISTORY
        if (timed.refill_data != UPDATED || refill_ram[3] != GUARD)
            failed |= BAD_DATA;
        if (timed.refill_start - timed.refill_trigger >= 256 ||
            timed.refill_start - timed.primary_return >= 256 ||
            timed.refill_return - timed.refill_start >= 256 ||
            timed.demand_start - timed.refill_return >= 256)
            failed |= BAD_TIMEOUT;
#endif
        if (timed.incoming_data != GUARD || timed.demand_data != GUARD ||
            (t->backing_before != UPDATED && (!dirty || t->backing_before != GUARD)) ||
            t->backing_after != UPDATED || old_ram[3] != GUARD ||
            incoming_ram[3] != GUARD || demand_ram[3] != GUARD)
            failed |= BAD_DATA;
    }
    if (active) {
        if (!drain_audio())
            failed |= BAD_AUDIO;
        ai[AI_STATUS] = 0;
        sync_bus();
    }
    return failed;
}

static void sweep(volatile struct packet *r)
{
    devices(r->before);
    const size_t length = (uintptr_t)admission_observer_end - (uintptr_t)admission_observer;
    if (!quiet(r->before) || length > sizeof executable) {
        r->failed = BAD_DEVICE;
        return;
    }
    memcpy(executable, admission_observer, length);
    data_cache_hit_writeback(executable, length);
    sync_bus();
    inst_cache_hit_invalidate(executable, length);
    for (unsigned visit = 0; visit < VISITS && !r->failed; ++visit)
        for (unsigned step = 0; step < CELLS && !r->failed; ++step) {
            unsigned arm = visit ? CELLS - 1 - step : step;
            const unsigned gap = arm % GAPS;
            arm /= GAPS;
            const bool hot = arm % TEMPERATURES;
            arm /= TEMPERATURES;
            const bool dirty = arm % VICTIMS;
            arm /= VICTIMS;
            const bool active = arm % AUDIO;
#ifdef ACCU64_ADMISSION_HISTORY
            arm /= AUDIO;
            const unsigned placement = arm % PLACEMENTS;
            const bool refill_cold = arm / PLACEMENTS;
            volatile struct trial *const t = &r->trials[visit][refill_cold][placement][active][dirty][hot][gap];
            t->failed = measure(t, active, dirty, hot, placement, refill_cold, gaps[gap], r->pcm);
#else
            const bool near_victim = arm / AUDIO;
            volatile struct trial *const t = &r->trials[visit][near_victim][active][dirty][hot][gap];
            t->failed = measure(t, active, dirty, hot, near_victim, gaps[gap], r->pcm);
#endif
            r->failed = t->failed;
            r->completed += !t->failed;
        }
    devices(r->after);
    if (!quiet(r->after))
        r->failed |= BAD_DEVICE;
}

int main(void)
{
    data_cache_hit_writeback_invalidate(&storage, sizeof storage);
    volatile struct packet *const r = UncachedAddr(&storage);
    r->magic = MAGIC;
    r->version = VERSION;
    r->tv = get_tv_type();
    r->steps = 1;
    r->code = (uintptr_t)executable;
    r->arena = (uintptr_t)arena;
    r->pcm = PhysicalAddr(pcm + PCM_GUARD);
    r->scan = PhysicalAddr(scan);
    if (r->tv != TV_NTSC)
        r->failed = BAD_REGION;
    else if (ai[AI_LEN] || (ai[AI_STATUS] & FULL))
        r->failed = BAD_AUDIO;
    else {
        disable_interrupts();
        uint32_t saved[VI_REGS];
        for (unsigned i = 0; i < VI_REGS; ++i)
            saved[i] = vi[i];
        for (unsigned i = 0; i < sizeof scan / sizeof scan[0]; ++i)
            scan[i] = i / 320 & 16 ? 0x4a53 : 0x294b;
        for (unsigned i = 0; i < sizeof pcm / sizeof pcm[0]; ++i)
            pcm[i] = i >= PCM_GUARD && i < PCM_GUARD + PCM_BYTES / 4 ? 0 : GUARD;
        data_cache_hit_writeback(scan, sizeof scan);
        data_cache_hit_writeback(pcm, sizeof pcm);
        ai[AI_RATE] = DACRATE;
        ai[AI_BITRATE] = 15;
        ai[AI_CONTROL] = 1;
        if (!drain_audio())
            r->failed = BAD_AUDIO;
        else if (!configure_video(r) || !video_aperture(false))
            r->failed = BAD_VIDEO;
        else {
            ai[AI_STATUS] = 0;
            sync_bus();
            sweep(r);
            const volatile uint32_t *const audio = UncachedAddr(pcm);
            for (unsigned i = 0; i < sizeof pcm / sizeof pcm[0]; ++i) {
                const uint32_t expected = i >= PCM_GUARD && i < PCM_GUARD + PCM_BYTES / 4 ? 0 : GUARD;
                r->pcm_errors += audio[i] != expected;
            }
            if (r->pcm_errors)
                r->failed |= BAD_PCM;
        }
        if (!drain_audio())
            r->failed |= BAD_AUDIO;
        ai[AI_CONTROL] = 0;
        ai[AI_STATUS] = 0;
        vi[0] = 0;
        for (unsigned i = 1; i < VI_REGS; ++i)
            vi[i] = i == 4 ? 0 : saved[i];
        vi[0] = saved[0];
        sync_bus();
        enable_interrupts();
    }
    r->ready = 1;
    sync_bus();
    if (usb_initialize())
        usb_write(DATATYPE_RAWBINARY, &storage, sizeof storage);
    for (;;) {}
}
