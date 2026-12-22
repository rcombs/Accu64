#include "probe_capture.h"
#include "probe_devices.h"
#include "rdram_fixtures.h"

#include "../../tests/dcache_byte_vi/layout.h"

#include <rdk.h>
#include <stddef.h>

enum {
    MAGIC = 0x42564931, VISITS = 4, MODES = 4, KERNELS = 3, STATES = 2,
    BLANK = 0, AA0, AA1, AA0_NO_FILTER,
    BYTES = 0, WORD, SPACED,
    BAD_SETUP = 1, BAD_DEVICE = 2, BAD_VIDEO = 4, BAD_BEAM = 8, BAD_DATA = 16,
    VI_REGS = 14, H_VISIBLE = 0x006c02ec,
};

static volatile uint32_t *const vi = (void *)0xa4400000u, *const ai = (void *)0xa4500000u;
static volatile const uint32_t *const sp = (void *)0xa4040010u, *const dp = (void *)0xa410000cu;
static volatile const uint32_t *const pi = (void *)0xa4600010u, *const si = (void *)0xa4800018u;
static volatile const uint32_t *const mi = (void *)0xa4300008u;

struct cache_memory {
    uint32_t before[4], target[CACHE_BYTES / 4], victim[CACHE_BYTES / 4], after[4];
};
#define memory (*(struct cache_memory *)(accu_scratch + 0x9fff0))
#define framebuffer (*(uint16_t (*)[320 * 240])accu_expansion_workspace(0x640000, 320 * 240 * 2))
_Static_assert(0x9fff0 + sizeof memory <= ACCU_PROBE_PACKET_OFFSET, "Byte stream fits before the raw packet");

struct clocks {
    uint32_t edge_lo, edge_hi, previous, current;
    uint32_t start, mid, end, synced, finish_line, victim_first, victim_last;
};
_Static_assert(offsetof(struct clocks, start) == START_COUNT &&
               offsetof(struct clocks, victim_last) == VICTIM_LAST, "assembly report layout");

struct devices { uint32_t sp, dp, ai_len, ai_status, pi, si, mi; };
struct trial {
    uint32_t failed, control, h_start, line_written;
    struct clocks clock;
    struct devices before, after;
    uint32_t target_errors, victim_errors, guard_errors;
};
struct dcache_byte_vi_report {
    uint32_t magic, version, ready, failed, memory_bytes, tv, complete, visits;
    uint32_t addresses[3], setup_vi[VI_REGS];
    struct devices initial;
    struct trial rows[VISITS][MODES][KERNELS][STATES];
};
#define packet (*(struct dcache_byte_vi_report *)ACCU_SCRATCH(probe_packet))
_Static_assert(sizeof packet <= ACCU_probe_packet_BYTES, "Probe packet scratch capacity");
_Static_assert(sizeof(struct trial) == 128 && sizeof packet == 12416, "wire format");

extern int stream_measure(uint32_t *, uint32_t *, unsigned, volatile struct clocks *);

static void fence(void)
{
    __asm__ volatile("sync" ::: "memory");
}

static void sample(volatile struct devices *out)
{
    *out = (struct devices){*sp, *dp, ai[1], ai[3], *pi, *si, *mi};
}

static bool quiet(const volatile struct devices *d)
{
    return (d->sp & 0x0d) == 1 && !(d->dp & 0x742) && !d->ai_len &&
           !(d->ai_status & 0xc0000000u) && !((d->pi | d->si) & 3);
}

/* Some loaders leave a disabled zero-byte AI buffer. Enable it only long
   enough to drain that buffer and require a full millisecond of quiet. */
static bool idle_audio(void)
{
    if (ai[1] || (ai[3] & 0x80000000u))
        return false;
    ai[4] = 1520;
    ai[2] = 1;
    const uint32_t start = TICKS_READ();
    uint32_t quiet_since = start;
    do {
        uint32_t now = TICKS_READ();

        if (ai[1] || (ai[3] & 0xc0000000u))
            quiet_since = now;
        else if (now - quiet_since >= TICKS_FROM_MS(1)) {
            ai[2] = 0;
            ai[3] = 0;
            return true;
        }
    } while (TICKS_READ() - start < TICKS_FROM_MS(10));
    ai[2] = 0;
    return false;
}

static bool line(unsigned wanted)
{
    const uint32_t start = TICKS_READ();
    do {
        if ((vi[4] & 0x3fe) == wanted)
            return true;
    } while (TICKS_READ() - start < TICKS_FROM_MS(40));
    return false;
}

static void configure_vi(const uint32_t values[VI_REGS])
{
    vi[0] = 0;
    for (unsigned i = 1; i < VI_REGS; ++i)
        if (i != 4)
            vi[i] = values[i];
    vi[0] = values[0];
    fence();
}

/* Byte accesses expose the selected lane within the cache line. Control the VI
 * line at launch so changing lanes does not also change the intended scanout
 * phase. */
static unsigned measure(volatile struct trial *out, unsigned mode, unsigned kernel, unsigned dirty)
{
    static const uint32_t controls[MODES] = {
        [BLANK] = 0x13016, [AA0] = 0x13016, [AA1] = 0x13116, [AA0_NO_FILTER] = 0x03016,
    };
    volatile typeof(memory) *const backing = UncachedAddr(&memory);

    data_cache_hit_writeback_invalidate(&memory, sizeof memory);
    for (unsigned i = 0; i < CACHE_BYTES / 4; ++i) {
        backing->target[i] = OLD_TARGET;
        backing->victim[i] = OLD_VICTIM;
    }
    for (unsigned i = 0; i < 4; ++i) {
        backing->before[i] = 0x18a35ce0 + i;
        backing->after[i] = 0x5274b8d0 + i;
    }
    fence();

    if (!line(522))
        return BAD_VIDEO;
    out->line_written = vi[4];
    vi[0] = controls[mode];
    vi[9] = mode ? H_VISIBLE : 0;
    fence();
    /* Measure in the second field after switching, at the same halfline. */
    if (!line(0) || !line(522))
        return BAD_VIDEO;
    out->control = vi[0];
    out->h_start = vi[9];
    unsigned failed = 0;
    /* Dither-filter readback is exported independently. */
    if ((out->control & ~0x10000u) != (controls[mode] & ~0x10000u) ||
            out->h_start != (mode ? H_VISIBLE : 0))
        failed |= BAD_VIDEO;
    sample(&out->before);
    if (!quiet(&out->before))
        return failed | BAD_DEVICE;
    if (stream_measure(memory.target, memory.victim, (dirty << 2) | kernel, &out->clock))
        return failed | BAD_BEAM;
    sample(&out->after);

    if (!quiet(&out->after))
        failed |= BAD_DEVICE;

    data_cache_hit_writeback_invalidate(memory.target, CACHE_BYTES);
    fence();
    unsigned target_errors = 0, victim_errors = 0, guard_errors = 0;
    for (unsigned i = 0; i < CACHE_BYTES / 4; ++i) {
        const bool first_word = i % (LINE_BYTES / 4) == 0;
        target_errors += backing->target[i] != ((kernel == BYTES || first_word) ? 0 : OLD_TARGET);
        victim_errors += backing->victim[i] != (first_word ? VICTIM_TAG : OLD_VICTIM);
    }
    for (unsigned i = 0; i < 4; ++i)
        guard_errors += (backing->before[i] != 0x18a35ce0 + i) + (backing->after[i] != 0x5274b8d0 + i);
    out->target_errors = target_errors;
    out->victim_errors = victim_errors;
    out->guard_errors = guard_errors;

    uint32_t pre_victim = dirty ? OLD_VICTIM : VICTIM_TAG;
    if (target_errors || victim_errors || guard_errors || out->clock.victim_first != pre_victim ||
            out->clock.victim_last != pre_victim)
        failed |= BAD_DATA;
    return failed;
}

static void test(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (get_memory_size() != 0x800000u) {
        accu_skip(result, ACCU_SKIP_EXPANSION);
        return;
    }

    if (!accu_probe_claim_ai_video(result))
        return;
    memset(&packet, 0, sizeof packet);
    data_cache_hit_writeback_invalidate(&packet, sizeof packet);
    volatile typeof(packet) *const out = UncachedAddr(&packet);
    out->magic = MAGIC;
    out->version = 1;
    out->memory_bytes = get_memory_size();
    out->tv = get_tv_type();
    out->visits = VISITS;
    out->addresses[0] = PhysicalAddr(memory.target);
    out->addresses[1] = PhysicalAddr(memory.victim);
    out->addresses[2] = PhysicalAddr(framebuffer);

    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    sample(&out->initial);
    if (out->memory_bytes != 0x800000 || out->tv != TV_NTSC) {
        out->failed = BAD_SETUP;
    } else if (!idle_audio()) {
        out->failed = BAD_DEVICE;
    } else {
        uint32_t saved[VI_REGS];
        for (unsigned i = 0; i < VI_REGS; ++i)
            saved[i] = vi[i];

        volatile uint16_t *const screen = UncachedAddr(framebuffer);
        for (unsigned i = 0; i < 320 * 240; ++i)
            screen[i] = (i / 320 & 16) ? 0x216d : 0x39b7; /* Opaque RGBA5551. */
        const uint32_t initial[VI_REGS] = {
            0x13016, PhysicalAddr(framebuffer), 320, 1023, 0, 0x03e52239,
            525, 3093, 0x0c150c15, 0, 0x03ff0000, 0x000e0204, 512, 1024,
        };
        if ((vi[0] & 3) && vi[9])
            (void)line(2);
        configure_vi(initial);
        if (!line(2) || !line(0)) {
            out->failed |= BAD_VIDEO;
        } else {
            vi[10] = 0x002501ff;
            fence();
            for (unsigned i = 0; i < VI_REGS; ++i)
                out->setup_vi[i] = vi[i];
            for (unsigned visit = 0; visit < VISITS; ++visit)
                for (unsigned m = 0; m < MODES; ++m)
                    for (unsigned k = 0; k < KERNELS; ++k)
                        for (unsigned d = 0; d < STATES; ++d) {
                            const unsigned mode = visit & 1 ? MODES - 1 - m : m;
                            const unsigned kernel = visit & 1 ? KERNELS - 1 - k : k;
                            const unsigned dirty = d ^ ((visit / 2 + visit + mode + kernel) & 1);
                            volatile struct trial *row = &out->rows[visit][mode][kernel][dirty];
                            row->failed = measure(row, mode, kernel, dirty);
                            out->failed |= row->failed;
                            out->complete += !row->failed;
                        }
        }

        if (vi[9])
            (void)line(2);
        configure_vi(saved);
    }
    out->ready = 1;
    fence();
    accu_probe_capture(ACCU_DCACHE_BYTE_VI, &packet, sizeof packet);
    accu_exact(result, out->failed, 0);
}

ACCU_TEST_TABLE(accu_dcache_byte_vi_tests) = {
    ACCU_ON_DEMAND(ACCU_DCACHE_BYTE_VI, "cpu.dcache-byte-vi", test, .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI),
    {0},
};
