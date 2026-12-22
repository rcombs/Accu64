#define FIXTURE_BUFFER(name) ACCU_PROBE_BUFFER(name)
#define FIXTURE_CLEAR(name) ACCU_PROBE_CLEAR_BUFFERS(name)

#include "probe_devices.h"
#include "cpu/count_phase.h"
#include "scratch_code.h"
#include "probe_capture.h"
#include "rdram_fixtures.h"

#include "../../tests/dcache_hit_vi/layout.h"
#include <rdk.h>
#include <stddef.h>
#include <stdint.h>

enum {
    MAGIC = 0x44485631, VISITS = 2, APERTURES = 2, WINDOWS = 2, SHIFTS = 2,
    BODIES = 2, PHASES = 6, MASKS = 4, VI_REGS = 14,
    CACHE_BYTES = 8192, LEFT_OFFSET = 0x4caf0, RIGHT_OFFSET = 0x0bf0, SHIFT = 16,
    VI_CONTROL = 0x13016, H_VISIBLE = 0x006c02ec, BEAM_DELAY = 2048,
    BAD_REGION = 1, BAD_DEVICE = 2, BAD_VIDEO = 4, BAD_EDGE = 8,
    BAD_DATA = 16, BAD_CODE = 32, BAD_TIMING = 64,
    AI_LEN = 1, AI_CONTROL = 2, AI_STATUS = 3, AI_RATE = 4,
};

static volatile uint32_t *const vi = (void *)0xa4400000u, *const ai = (void *)0xa4500000u;
static volatile const uint32_t *const dp = (void *)0xa4100000u, *const sp = (void *)0xa4040010u;
static volatile const uint32_t *const mi = (void *)0xa4300008u, *const pi = (void *)0xa4600010u;
static volatile const uint32_t *const si = (void *)0xa4800018u;
static const unsigned lines[WINDOWS] = {4, 114};

static _Alignas(CACHE_BYTES) uint32_t arena[(LEFT_OFFSET + 128) / 4] FIXTURE_BUFFER(PROBE_WORKSPACE);
static _Alignas(64) uint16_t framebuffer[320 * 240] FIXTURE_BUFFER(PROBE_WORKSPACE);
_Alignas(64) uint8_t hit_code[64] FIXTURE_BUFFER(PROBE_WORKSPACE);

struct work {
    uint32_t target, deadline, selector_count, selector_tag, attempts;
    uint32_t open, forwarded, half, close;
    uint32_t cached[4], backing[4], published[4], refill[4];
    uint32_t post_beam, post_beam_lo, post_beam_hi;
};
_Static_assert(sizeof(struct work) == WORK_BYTES &&
               offsetof(struct work, target) == TARGET_PHASE &&
               offsetof(struct work, deadline) == DEADLINE &&
               offsetof(struct work, selector_count) == SELECT_COUNT &&
               offsetof(struct work, selector_tag) == SELECT_TAG &&
               offsetof(struct work, attempts) == ATTEMPTS &&
               offsetof(struct work, open) == OPEN_COUNT &&
               offsetof(struct work, forwarded) == OPEN_FORWARDED &&
               offsetof(struct work, half) == OPEN_HALF &&
               offsetof(struct work, close) == CLOSE_COUNT &&
               offsetof(struct work, cached) == CACHED &&
               offsetof(struct work, backing) == BACKING &&
               offsetof(struct work, published) == PUBLISHED &&
               offsetof(struct work, refill) == REFILL &&
               offsetof(struct work, post_beam) == POST_BEAM &&
               offsetof(struct work, post_beam_lo) == POST_BEAM_LO &&
               offsetof(struct work, post_beam_hi) == POST_BEAM_HI, "Assembly trace layout");

struct devices {
    uint32_t sp, dpc, start, end, current, clock, cmd_busy, pipe_busy, ai_len, ai_status, pi, si, mi;
};
struct trial {
    uint32_t failed, sequence, anchor_lo, anchor_hi, anchor_beam, guard_errors, control, h_start;
    struct work work;
};
struct dcache_hit_vi_report {
    uint32_t magic, version, ready, failed, tv, complete, arena, code, left, right,
             screen, short_bytes, full_bytes, beam_delay;
    uint32_t vi[VI_REGS];
    struct devices before, after;
    struct trial trials[VISITS][APERTURES][WINDOWS][SHIFTS][BODIES][PHASES][MASKS];
    uint32_t origin;
};
#define storage (*(struct dcache_hit_vi_report *)ACCU_SCRATCH(probe_packet))
_Static_assert(sizeof storage <= ACCU_probe_packet_BYTES, "Probe packet scratch capacity");
_Static_assert(sizeof(struct trial) == 144 && sizeof storage == 110812, "USB packet layout");

extern const uint8_t hit_short[], hit_short_end[], hit_full[], hit_full_end[];
extern const uint32_t hit_measure[];
typedef void hit_runner(volatile struct work *, uint32_t *, uint32_t *, unsigned);
#define HIT_GATE (ACCU_SCRATCH(probe_packet) + HIT_GATE_OFFSET)
_Static_assert(sizeof storage <= HIT_GATE_OFFSET && HIT_GATE_OFFSET + HIT_GATE_BYTES <= ACCU_probe_packet_BYTES,
               "Phase selector after the packet");
static uint32_t phase_origin;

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

static bool set_aperture(bool visible)
{
    if (!wait_line(522))
        return false;
    vi[9] = visible ? H_VISIBLE : 0;
    sync_bus();
    return wait_line(0) && wait_line(522) && vi[9] == (visible ? H_VISIBLE : 0);
}

static bool wait_edge(volatile struct trial *r, unsigned line)
{
    if (!wait_line(line - 2))
        return false;
    const uint32_t start = TICKS_READ();
    uint32_t previous = start;
    do {
        const uint32_t stamp = TICKS_READ(), beam = vi[4];
        if ((beam & 0x3fe) == line) {
            r->anchor_lo = previous;
            r->anchor_hi = TICKS_READ();
            r->anchor_beam = beam;
            return true;
        }
        previous = stamp;
    } while (TICKS_READ() - start < TICKS_FROM_MS(2));
    return false;
}

static void install_body(bool full)
{
    const uint8_t *const begin = full ? hit_full : hit_short;
    const uint8_t *const end = full ? hit_full_end : hit_short_end;
    const size_t size = (uintptr_t)end - (uintptr_t)begin;
    memcpy(hit_code, begin, size);
    data_cache_hit_writeback(hit_code, sizeof hit_code);
    inst_cache_hit_invalidate(hit_code, sizeof hit_code);
    sync_bus();
}

static void populate(uint32_t *line, uint32_t first, uint32_t tail)
{
    data_cache_hit_writeback_invalidate(line, 16);
    volatile uint32_t *const backing = UncachedAddr(line);
    backing[-1] = 0x43e865f1u;
    backing[0] = first;
    backing[1] = 0xf080d123u;
    backing[2] = 0x0dbacd77u;
    backing[3] = tail;
    backing[4] = 0x76a59302u;
}

static unsigned guard_errors(uint32_t *line)
{
    volatile const uint32_t *const backing = UncachedAddr(line);
    return (backing[-1] != 0x43e865f1u) + (backing[1] != 0xf080d123u) +
           (backing[2] != 0x0dbacd77u) + (backing[4] != 0x76a59302u);
}

/* Cache hits can leave a newer copy in the cache than in RAM. Check the contents
 * as well as elapsed time before interpreting the maintenance cost. */
static bool contents_equal(const volatile uint32_t *actual, const uint32_t expected[4])
{
    for (unsigned i = 0; i < 4; ++i)
        if (actual[i] != expected[i])
            return false;
    return true;
}

static unsigned measure(volatile struct trial *r, bool visible, unsigned window, unsigned shift,
                        bool full, unsigned phase, unsigned mask)
{
    uint32_t *const left = arena + (LEFT_OFFSET + shift * SHIFT) / 4;
    uint32_t *const right = arena + (RIGHT_OFFSET + shift * SHIFT) / 4;
    install_body(full);
    populate(left, LEFT_OLD, LEFT_TAIL);
    populate(right, RIGHT_OLD, RIGHT_TAIL);
    sync_bus();
    r->control = vi[0];
    r->h_start = vi[9];

    if (r->control != VI_CONTROL || r->h_start != (visible ? H_VISIBLE : 0))
        return BAD_VIDEO;
    if (!wait_edge(r, lines[window]))
        return BAD_EDGE;
    r->work.target = (phase / 2) | ((phase & 1) << 8);
    r->work.deadline = r->anchor_hi + BEAM_DELAY;
    /* The runner consumes these two inputs before replacing the slots
       with the actual selector stamp and the visit count. */
    r->work.selector_count = phase_origin;
    /* The phase gate targets a third stamp eight CPU clocks after
       the selector. On the second half, MFC0 retires one Count
       ahead of the forwarded value used to identify that half.
       Compensate for that tick when targeting the retired stamp. */
    const unsigned gate_phase = (phase + 2 - 2 * (phase & 1)) % PHASES;
    r->work.attempts = accu_count_phase_relative(gate_phase, phase_origin);
    ((hit_runner *)HIT_GATE)(&r->work, left, right, mask);
    const unsigned selector_half = r->work.selector_tag;
    r->work.selector_tag = (r->work.selector_count % 3) | (selector_half << 8);
    const unsigned selected = accu_count_phase_unwrap(2 * (r->work.selector_count % 3) + selector_half,
                                                       r->work.selector_count, phase_origin);
    const unsigned opened = accu_count_phase_unwrap(2 * (r->work.open % 3) + r->work.half,
                                                     r->work.open, phase_origin);

    if (selector_half > 1 || selected % PHASES != phase || opened % PHASES != phase ||
        r->work.open - r->work.selector_count != 3)
        return BAD_EDGE;

    const bool l = mask & 1, q = mask & 2;
    const uint32_t cached[] = {l ? LEFT_DIRTY : LEFT_OLD, LEFT_TAIL,
                               q ? RIGHT_DIRTY : RIGHT_OLD, RIGHT_TAIL};
    const uint32_t backing[] = {LEFT_OLD, LEFT_EXTERNAL, RIGHT_OLD, RIGHT_EXTERNAL};
    const uint32_t published[] = {
        full ? LEFT_STORE : cached[0], l ? LEFT_TAIL : LEFT_EXTERNAL,
        full ? RIGHT_STORE : cached[2], q ? RIGHT_TAIL : RIGHT_EXTERNAL,
    };
    const uint32_t refill[] = {LEFT_REFILL, LEFT_REFILL, RIGHT_REFILL, RIGHT_REFILL};
    r->guard_errors = guard_errors(left) + guard_errors(right);
    return r->guard_errors || !contents_equal(r->work.cached, cached) ||
           !contents_equal(r->work.backing, backing) ||
           !contents_equal(r->work.published, published) ||
           !contents_equal(r->work.refill, refill) ? BAD_DATA : 0;
}

static void sweep(volatile typeof(storage) *r)
{
    for (unsigned visit = 0; visit < VISITS && !r->failed; ++visit)
        for (unsigned v = 0; v < APERTURES && !r->failed; ++v) {
            const unsigned aperture = v ^ visit;
            if (!set_aperture(aperture)) {
                r->failed = BAD_VIDEO;
                break;
            }
            for (unsigned w = 0; w < WINDOWS && !r->failed; ++w)
                for (unsigned g = 0; g < SHIFTS && !r->failed; ++g)
                    for (unsigned b = 0; b < BODIES && !r->failed; ++b)
                        for (unsigned p = 0; p < PHASES && !r->failed; ++p)
                            for (unsigned m = 0; m < MASKS && !r->failed; ++m) {
                                const unsigned window = w ^ visit, shift = g ^ visit, body = b ^ visit;
                                const unsigned phase = visit ? PHASES - 1 - p : p;
                                const unsigned mask = visit ? MASKS - 1 - m : m;
                                volatile struct trial *const t =
                                    &r->trials[visit][aperture][window][shift][body][phase][mask];
                                t->sequence = r->complete + 1;
                                t->failed = measure(t, aperture, window, shift, body, phase, mask);
                                r->failed |= t->failed;
                                r->complete += !t->failed;
                            }
        }
}

static bool timing_matches(volatile typeof(storage) *r)
{
    for (unsigned v = 0; v < VISITS; ++v)
        for (unsigned a = 0; a < APERTURES; ++a)
            for (unsigned w = 0; w < WINDOWS; ++w)
                for (unsigned s = 0; s < SHIFTS; ++s)
                    for (unsigned b = 0; b < BODIES; ++b)
                        for (unsigned p = 0; p < PHASES; ++p)
                            for (unsigned m = 0; m < MASKS; ++m) {
                                const volatile struct work *t = &r->trials[v][a][w][s][b][p][m].work;
                                if (t->attempts != 1 || t->half > 1) {
                                    r->failed |= BAD_CODE;
                                    return false;
                                }
                                const unsigned dirty = !!(m & 1) + !!(m & 2);
                                const unsigned base = DCACHE_HIT_SHORT_BODY == HIT_SHORT_EMPTY ? 4 : 10 + 2 * dirty;
                                const unsigned expected = b ? 11 + 2 * dirty : base - t->half;
                                if (!accu_timing_in_range(t->close - t->open, expected, expected))
                                    return false;
                            }
    return true;
}

static void test(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_ai_video(result))
        return;
    FIXTURE_CLEAR(PROBE_WORKSPACE);

    memset(&storage, 0, sizeof storage);
    data_cache_hit_writeback_invalidate(&storage, sizeof storage);
    volatile typeof(storage) *const r = UncachedAddr(&storage);
    const size_t gate_size = (uintptr_t)hit_short - (uintptr_t)hit_measure;
    const unsigned offset = ((uintptr_t)hit_code - (uintptr_t)HIT_GATE) & 0x3fff;
    if (gate_size > HIT_GATE_BYTES || offset < gate_size) {
        accu_exact(result, BAD_CODE, 0);
        return;
    }
    accu_install_code(HIT_GATE, hit_measure, gate_size);
    phase_origin = TICKS_READ();
    r->magic = MAGIC;
    r->version = 2;
    r->origin = phase_origin;
    r->tv = get_tv_type();
    r->arena = PhysicalAddr(arena);
    r->code = (uintptr_t)hit_code;
    r->left = r->arena + LEFT_OFFSET;
    r->right = r->arena + RIGHT_OFFSET;
    r->screen = PhysicalAddr(framebuffer);
    r->short_bytes = (uintptr_t)hit_short_end - (uintptr_t)hit_short;
    r->full_bytes = (uintptr_t)hit_full_end - (uintptr_t)hit_full;
    r->beam_delay = BEAM_DELAY;

    if (r->tv != TV_NTSC)
        r->failed = BAD_REGION;
    else if (r->short_bytes != 44 || r->full_bytes != 56 || memcmp(hit_short, hit_full, HIT_MATCHED_PREFIX_BYTES))
        r->failed = BAD_CODE;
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
            sample_devices(&r->before);
            if (!quiet(&r->before))
                r->failed = BAD_DEVICE;
            else
                sweep(r);
            sample_devices(&r->after);
            if (!quiet(&r->after) || r->before.start != r->after.start ||
                r->before.end != r->after.end || r->before.current != r->after.current)
                r->failed |= BAD_DEVICE;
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

    if ((!r->failed && !timing_matches(r)))
        r->failed |= BAD_TIMING;
    r->ready = 1;
    sync_bus();
    accu_probe_capture(PROBE_ID, &storage, sizeof storage);
    accu_exact_scored(result, r->failed, BAD_TIMING);
}
