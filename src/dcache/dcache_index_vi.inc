#define FIXTURE_BUFFER(name) ACCU_PROBE_BUFFER(name)
#define FIXTURE_CLEAR(name) ACCU_PROBE_CLEAR_BUFFERS(name)

#include "probe_devices.h"
#include "probe_capture.h"
#include "rdram_fixtures.h"

#include "../../tests/dcache_index_vi/layout.h"
#include <rdk.h>
#include <stddef.h>
#include <stdint.h>

enum {
    MAGIC = 0x44495631, VISITS = 4, APERTURES = 2, ARMS = 5, GUARDS = 4,
    VI_REGS = 14, VI_CONTROL = 0x13016, H_VISIBLE = 0x006c02ec,
    BAD_REGION = 1, BAD_DEVICE = 2, BAD_VIDEO = 4, BAD_EDGE = 8, BAD_DATA = 16,
    AI_LEN = 1, AI_CONTROL = 2, AI_STATUS = 3, AI_RATE = 4,
};

static volatile uint32_t *const vi = (void *)0xa4400000u, *const ai = (void *)0xa4500000u;
static volatile const uint32_t *const dp = (void *)0xa4100000u, *const sp = (void *)0xa4040010u;
static volatile const uint32_t *const mi = (void *)0xa4300008u, *const pi = (void *)0xa4600010u;
static volatile const uint32_t *const si = (void *)0xa4800018u;
static const int dirty[ARMS] = {-1, 0, 16, 128, INDICES};

struct index_memory {
    uint32_t padding[CACHE_BYTES / 4 - GUARDS];
    uint32_t before[GUARDS], data[STORE_BYTES / 4], after[GUARDS];
};
#define memory (*(struct index_memory *)(accu_scratch + 0xa8000))
#define framebuffer (*(uint16_t (*)[320 * 240])(accu_scratch + 0x82240))
_Static_assert(0xa8000 + sizeof memory <= ACCU_PROBE_PACKET_OFFSET, "Index store fits before RAW");
_Static_assert(offsetof(typeof(memory), data) == CACHE_BYTES, "Aligned cached store area");

struct edge { uint32_t lo, hi, previous, current; };
struct counts { uint32_t start, issued, drained; };
struct work {
    struct edge store_edge;
    struct counts store;
    struct edge sweep_edge;
    struct counts sweep;
    uint32_t cached_before, backing_before, writeback_errors, stale_errors;
};
_Static_assert(sizeof(struct work) == WORK_BYTES &&
               offsetof(struct work, store) == STORE_COUNT &&
               offsetof(struct work, sweep_edge) == SWEEP_EDGE &&
               offsetof(struct work, sweep) == SWEEP_COUNT &&
               offsetof(struct work, cached_before) == CACHED_BEFORE &&
               offsetof(struct work, backing_before) == BACKING_BEFORE &&
               offsetof(struct work, writeback_errors) == WRITEBACK_ERRORS &&
               offsetof(struct work, stale_errors) == STALE_ERRORS, "Assembly trace layout");

struct devices {
    uint32_t sp, dpc, start, end, current, clock, cmd_busy, pipe_busy, ai_len, ai_status, pi, si, mi;
};
struct trial {
    uint32_t failed, h_start, mode_write_line, control, prefix_errors, tail_errors, guard_errors;
    int32_t dirty;
    struct devices before, after;
    struct work work;
};
struct dcache_index_vi_report {
    uint32_t magic, version, ready, failed, tv, complete, store_bytes, indices, data, screen;
    uint32_t vi[VI_REGS];
    struct trial rows[VISITS][APERTURES][ARMS];
};
#define storage (*(struct dcache_index_vi_report *)ACCU_SCRATCH(probe_packet))
_Static_assert(sizeof storage <= ACCU_probe_packet_BYTES, "Probe packet scratch capacity");
_Static_assert(sizeof(struct trial) == 208 && sizeof storage == 8416, "USB packet layout");

extern unsigned index_vi_work(uint32_t *, volatile uint32_t *, int, volatile struct work *);

static void sync_bus(void)
{
    __asm__ volatile("sync" ::: "memory");
}

static void sample_devices(volatile struct devices *d)
{
    *d = (struct devices){
        *sp, dp[3], dp[0], dp[1], dp[2], dp[4], dp[5], dp[6],
        ai[AI_LEN], ai[AI_STATUS], *pi, *si, *mi,
    };
}

static bool quiet(const volatile struct devices *d)
{
    return (d->sp & 0xd) == 1 && !(d->dpc & 0x742) && !d->ai_len &&
           !(d->ai_status & 0xc0000000u) && !((d->pi | d->si) & 3);
}

static bool drain_empty_ai(void)
{
    if (ai[AI_LEN] || (ai[AI_STATUS] & 0x80000000u))
        return false;
    ai[AI_RATE] = 1520;
    ai[AI_CONTROL] = 1;
    const uint32_t start = TICKS_READ();
    uint32_t idle = start;
    do {
        const uint32_t status = ai[AI_STATUS], len = ai[AI_LEN], now = TICKS_READ();

        if ((status & 0xc0000000u) || len)
            idle = now;
        else if (now - idle >= TICKS_FROM_MS(1)) {
            ai[AI_CONTROL] = 0;
            ai[AI_STATUS] = 0;
            return true;
        }
    } while (TICKS_READ() - start < TICKS_FROM_MS(10));
    ai[AI_CONTROL] = 0;
    return false;
}

static bool wait_line(unsigned target)
{
    const uint32_t start = TICKS_READ();
    do {
        if ((vi[4] & 0x3fe) == target)
            return true;
    } while (TICKS_READ() - start < TICKS_FROM_MS(40));
    return false;
}

static bool configure_video(volatile uint32_t trace[VI_REGS])
{
    const uint32_t mode[VI_REGS] = {
        VI_CONTROL, PhysicalAddr(framebuffer), 320, 1023, 0, 0x03e52239,
        525, 3093, 0x0c150c15, 0, 0x03ff0000, 0x000e0204, 512, 1024,
    };
    if ((vi[0] & 3) && vi[9] && !wait_line(2))
        return false;
    vi[0] = 0;

    for (unsigned i = 1; i < VI_REGS; ++i)
        if (i != 4)
            vi[i] = mode[i];
    vi[0] = VI_CONTROL;
    sync_bus();
    if (!wait_line(2) || !wait_line(0))
        return false;
    vi[10] = 0x002501ff;
    sync_bus();

    for (unsigned i = 0; i < VI_REGS; ++i)
        trace[i] = vi[i];
    return true;
}

/* The indexed operations can generate writebacks. Align their issue with the
 * programmed display so the measured cost includes the intended VI traffic. */
static unsigned measure(volatile struct trial *r, bool visible, int count)
{
    data_cache_hit_writeback_invalidate(memory.data, sizeof memory.data);
    volatile uint32_t *const data = UncachedAddr(memory.data);
    volatile uint32_t *const before = UncachedAddr(memory.before), *const after = UncachedAddr(memory.after);
    for (unsigned i = 0; i < STORE_BYTES / 4; ++i)
        data[i] = OLD_WORD;
    for (unsigned i = 0; i < GUARDS; ++i) {
        before[i] = 0xa8b4c3f0u + i;
        after[i] = 0x09dbafc0u + i;
    }
    sync_bus();
    r->dirty = count;

    if (!wait_line(522))
        return BAD_VIDEO;
    r->mode_write_line = vi[4];
    vi[9] = visible ? H_VISIBLE : 0;
    sync_bus();
    if (!wait_line(0) || !wait_line(522))
        return BAD_VIDEO;
    r->h_start = vi[9];
    r->control = vi[0];

    if (r->h_start != (visible ? H_VISIBLE : 0) || r->control != VI_CONTROL)
        return BAD_VIDEO;
    sample_devices(&r->before);
    if (!quiet(&r->before))
        return BAD_DEVICE;

    if (index_vi_work(memory.data, data, count, &r->work))
        return BAD_EDGE;
    sample_devices(&r->after);

    unsigned failed = 0;
    if (!quiet(&r->after) || r->before.start != r->after.start ||
        r->before.end != r->after.end || r->before.current != r->after.current)
        failed |= BAD_DEVICE;
    unsigned prefix = 0, tail = 0, guards = 0;
    for (unsigned i = 0; i < (STORE_BYTES - CACHE_BYTES) / 4; ++i)
        prefix += data[i] != 0;
    for (unsigned i = (STORE_BYTES - CACHE_BYTES) / 4; i < STORE_BYTES / 4; ++i)
        tail += data[i] != (i % (LINE_BYTES / 4) ? 0u : REFILL_WORD);

    for (unsigned i = 0; i < GUARDS; ++i)
        guards += (before[i] != 0xa8b4c3f0u + i) + (after[i] != 0x09dbafc0u + i);
    r->prefix_errors = prefix;
    r->tail_errors = tail;
    r->guard_errors = guards;
    if (prefix || tail || guards || r->work.cached_before || r->work.backing_before ||
        r->work.writeback_errors || r->work.stale_errors)
        failed |= BAD_DATA;
    return failed;
}

static void test(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_ai_video(result))
        return;
    /* Both buffers keep their calibrated spacing and offsets in the next 2 MiB device. */
    accu_probe_clear_buffers(&memory, sizeof memory);
    memset(&storage, 0, sizeof storage);
    data_cache_hit_writeback_invalidate(&storage, sizeof storage);
    volatile typeof(storage) *const r = UncachedAddr(&storage);
    r->magic = MAGIC;
    r->version = 1;
    r->tv = get_tv_type();
    r->store_bytes = STORE_BYTES;
    r->indices = INDICES;
    r->data = PhysicalAddr(memory.data);
    r->screen = PhysicalAddr(framebuffer);

    if (r->tv != TV_NTSC)
        r->failed = BAD_REGION;
    else {
        C0_WRITE_STATUS(C0_STATUS() & ~1u);
        uint32_t saved[VI_REGS];
        for (unsigned i = 0; i < VI_REGS; ++i)
            saved[i] = vi[i];
        volatile uint16_t *const scan = UncachedAddr(framebuffer);
        for (unsigned i = 0; i < 320 * 240; ++i)
            scan[i] = i / 320 & 16 ? 0x4a53 : 0x294b;
        sync_bus();

        if (!drain_empty_ai())
            r->failed = BAD_DEVICE;
        else if (!configure_video(r->vi))
            r->failed = BAD_VIDEO;
        else {
            for (unsigned visit = 0; visit < VISITS && !r->failed; ++visit)
                for (unsigned i = 0; i < ARMS && !r->failed; ++i)
                    for (unsigned a = 0; a < APERTURES && !r->failed; ++a) {
                        const unsigned arm = visit & 1 ? ARMS - 1 - i : i;
                        const unsigned aperture = a ^ ((visit + arm) & 1);
                        volatile struct trial *const t = &r->rows[visit][aperture][arm];
                        t->failed = measure(t, aperture, dirty[arm]);
                        r->failed |= t->failed;
                        r->complete += !t->failed;
                    }
        }

        if ((vi[0] & 3) && vi[9])
            (void)wait_line(2);
        vi[0] = 0;
        for (unsigned i = 1; i < VI_REGS; ++i)
            if (i != 4)
                vi[i] = saved[i];
        vi[0] = saved[0];
        sync_bus();
    }
    r->ready = 1;
    sync_bus();

    accu_probe_capture(PROBE_ID, &storage, sizeof storage);
    accu_exact(result, r->failed, 0);
}
