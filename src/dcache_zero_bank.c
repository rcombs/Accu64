#define ZERO_FIRST_STORE
#include "../tests/dcache_zero_phase/layout.h"
#include "accu64.h"
#include "dcache_zero_load.h"
#include "probe_capture.h"
#include "probe_devices.h"
#include "rdram_fixtures.h"

#include <libdragon.h>
#include <stddef.h>

enum {
    MAGIC = 0x5a425631, VI_CONTROL = 0x13016, VI_REGS = 14, VI_WIDTH = 320, VI_HEIGHT = 240,
    V_EMPTY = 0x03ff0000, V_PASS = 0x002501ff, X_SCALE = 0x100, Y_SCALE = 0x400,
    FAR_ORIGIN = 0x4a4400, REFRESH_ENABLED = 0x20000,
    GUARDS = 4, WORDS = WINDOW_BYTES / 4, NODES = WINDOW_BYTES / LINE_BYTES,
    PRIME_INDEX = WORDS + GUARDS - 1, PRIME_VALUE = 0x4105f8b0 + GUARDS - 1,
    WAIT_COUNT = 765000, DWELL_MIN = 750000, DWELL_MAX = 820000,
};
enum { SINGLE, RING, SHAM };
enum { VISITS = 2, ORIGINS = 2, WINDOWS = 2, WORKLOADS = 3, PHASES = 3,
       COHORT = ORIGINS * WINDOWS, ARMS = PHASES * WORKLOADS * COHORT, ROWS = VISITS * ARMS };
enum {
    BAD_DEVICE = 1, BAD_VIDEO = 2, BAD_APERTURE = 4, BAD_DATA = 8, BAD_MATCH = 16,
    BAD_FIRST_EFFECT = 32, BAD_CONTINUATION = 64, BAD_SHAM = 128,
};
static const unsigned phases[PHASES] = {192, 232, 1632};
static const unsigned windows[WINDOWS] = {V_EMPTY, V_PASS};
static volatile uint32_t *const vi = (void *)0xa4400000u, *const ai = (void *)0xa4500000u;
static volatile const uint32_t *const dp = (void *)0xa4100000u, *const sp = (void *)0xa4040010u;
static volatile const uint32_t *const mi = (void *)0xa4300008u, *const pi = (void *)0xa4600010u;
static volatile const uint32_t *const si = (void *)0xa4800018u, *const ri = (void *)0xa4700010u;

#define framebuffer ((uint16_t *)ACCU_SCRATCH(zero_bank_scan))
#define target_ptr ((uint32_t *)ACCU_SCRATCH(zero_bank_target) + GUARDS)
#define alias_ptr ((uint32_t *)ACCU_SCRATCH(zero_bank_alias))

struct devices {
    uint32_t sp, dpc, start, end, current, clock, cmd_busy, pipe_busy, ai_len, ai_status, pi, si, mi;
};
#include "../tests/dcache_zero_vi/quiet-vi.inc"

struct video {
    uint32_t control, origin, width, v_sync, h_sync, leap, h_start, v_start, x_scale, y_scale, refresh, beam;
};

struct row {
    uint32_t sequence, failures, phase, workload, origin, window, target_errors, guard_errors;
    struct sample prime, demand;
    struct video before, after;
    struct devices pre, post;
};

struct report {
    uint32_t magic, version, ready, failures, complete, target, prime, alias, near, far, halfline;
    uint32_t vi[VI_REGS];
    struct row rows[VISITS][PHASES][WORKLOADS][ORIGINS][WINDOWS];
};
#define packet (*(struct report *)ACCU_SCRATCH(probe_packet))

_Static_assert(sizeof(struct sample) == SAMPLE_BYTES && offsetof(struct sample, first_store) == FIRST_STORE &&
               offsetof(struct sample, alias_start) == ALIAS_START && offsetof(struct sample, end) == STORE_END,
               "Assembly read timestamps");
_Static_assert(sizeof(struct row) == 352 && sizeof packet <= ACCU_probe_packet_BYTES, "Bank packet layout");
_Static_assert(ACCU_zero_bank_target_OFFSET + GUARDS * 4 - ACCU_zero_bank_alias_OFFSET == CACHE_BYTES &&
               (PRIME_INDEX + 1) * 4 < 2048, "Target, alias and prime geometry");
_Static_assert((FAR_ORIGIN & 0xfffff) == ((ACCU_SCRATCH_BASE + ACCU_zero_bank_scan_OFFSET) & 0xfffff) &&
               FAR_ORIGIN % 64 == 0 && FAR_ORIGIN >= ACCU_EXPANSION_FIXTURE_BASE &&
               FAR_ORIGIN + VI_WIDTH * VI_HEIGHT * 2 <= ACCU_EXPANSION_FIXTURE_END, "Independent scanout plane");

static struct video read_video(void)
{
    return (struct video){vi[0], vi[1], vi[2], vi[6], vi[7], vi[8], vi[9], vi[10], vi[12], vi[13], *ri, vi[4]};
}

static bool video_matches(const struct video *v, uint32_t origin, uint32_t window)
{
    return v->control == VI_CONTROL && v->origin == origin && v->width == VI_WIDTH && v->v_sync == 525 &&
           v->h_sync == 3093 && v->leap == 0x0c150c15 && !v->h_start && v->v_start == window &&
           v->x_scale == X_SCALE && v->y_scale == Y_SCALE && (v->refresh & REFRESH_ENABLED);
}

static bool initial_video_matches(const volatile uint32_t v[VI_REGS], uint32_t origin)
{
    return v[0] == VI_CONTROL && v[1] == origin && v[2] == VI_WIDTH && v[3] == 1023 &&
           v[6] == 525 && v[7] == 3093 && v[8] == 0x0c150c15 && !v[9] && v[10] == V_PASS;
}

static uint32_t ring_value(unsigned word)
{
    const uintptr_t base = (uintptr_t)UncachedAddr(target_ptr);
    return word % (LINE_BYTES / 4) ? OLD_FILL : base + ((word * 4 + LINE_BYTES) % WINDOW_BYTES);
}

static void seed_ring(void)
{
    volatile uint32_t *const target = UncachedAddr(target_ptr), *const alias = UncachedAddr(alias_ptr);
    data_cache_hit_writeback_invalidate(target_ptr - GUARDS, ACCU_zero_bank_target_BYTES);
    data_cache_hit_writeback_invalidate(alias_ptr, ACCU_zero_bank_alias_BYTES);
    for (unsigned i = 0; i < WORDS; ++i) {
        target[i] = ring_value(i);
        alias[i] = OLD_VICTIM;
    }
    for (unsigned i = 0; i < GUARDS; ++i) {
        target[(int)i - GUARDS] = 0x523d6ac0u + i;
        target[WORDS + i] = 0x4105f8b0u + i;
    }
    fence();
}

static bool aperture(const struct sample *s, unsigned delay, bool single)
{
    const uint32_t beam = s->end_beam & 0x3feu;
    const uint32_t low = s->start - s->edge_hi, high = s->start - s->edge_lo;
    return s->delay == delay &&
           (s->previous & 0x3feu) == HALF_LINE - 2 && (s->current & 0x3feu) == HALF_LINE &&
           low >= delay && low <= high && high <= delay + 128 &&
           s->first_store - s->start > 0 && s->first_store - s->start < 512 &&
           (single ? s->first_store == s->end
                   : s->first_store - s->start < s->first_eight - s->start &&
                     s->first_eight - s->start < s->end - s->start && s->end - s->start < 5000) &&
           beam >= HALF_LINE && beam <= HALF_LINE + (single ? 0 : 4) &&
           s->end_beam_count - s->end > 0 && s->end_beam_count - s->end < 256;
}

static unsigned measure(volatile struct row *r, uint32_t origin)
{
    seed_ring();
    if (!wait_line(522))
        return BAD_VIDEO;
    vi[1] = origin;
    vi[10] = windows[r->window];
    vi[12] = X_SCALE;
    fence();
    if (!wait_line(0))
        return BAD_VIDEO;
    const struct video before = read_video();
    r->before = before;
    sample_devices(&r->pre);
    if (!video_matches(&before, origin, windows[r->window]))
        return BAD_VIDEO;
    if (!quiet(&r->pre))
        return BAD_DEVICE;

    /* Prime the final guard word in the target's 2 KiB page, then leave
     * refresh running through a complete field. The existing load bodies
     * take the next 382-to-384 edge with their original register cuts. */
    const unsigned delay = phases[r->phase];
    struct sample prime, demand;
    volatile struct sample *const p = &r->prime, *const d = &r->demand;
    p->delay = delay;
    d->delay = delay;
    if (accu_dcache_zero_scale_load(target_ptr + PRIME_INDEX, alias_ptr, p))
        return BAD_APERTURE;
    const uint32_t prime_start = p->start;
    while (TICKS_READ() - prime_start < WAIT_COUNT) {}
    bool single = r->workload == SINGLE;
    unsigned error = single
        ? accu_dcache_zero_scale_load(target_ptr, alias_ptr, d)
        : accu_dcache_zero_scale_ring(target_ptr, alias_ptr, d, r->workload == SHAM);
    if (error)
        return BAD_APERTURE;

    const struct video after = read_video();
    r->after = after;
    sample_devices(&r->post);
    if (!video_matches(&after, origin, windows[r->window]))
        return BAD_VIDEO;
    if (!quiet(&r->post) || r->pre.start != r->post.start || r->pre.end != r->post.end ||
            r->pre.current != r->post.current)
        return BAD_DEVICE;
    prime = *p;
    demand = *d;
    const uint32_t dwell_low = demand.start - prime.end, dwell_high = demand.start - prime.start;
    if (!aperture(&prime, delay, true) || !aperture(&demand, delay, single) ||
            dwell_low < DWELL_MIN || dwell_low > dwell_high || dwell_high > DWELL_MAX)
        return BAD_APERTURE;

    const volatile uint32_t *const target = UncachedAddr(target_ptr), *const alias = UncachedAddr(alias_ptr);
    const uint32_t base = (uintptr_t)target;
    unsigned errors = prime.alias_start != PRIME_VALUE || prime.alias_end != (PRIME_VALUE ^ 0x5e37);
    if (single)
        errors += demand.alias_start != base + LINE_BYTES || demand.alias_end != ((base + LINE_BYTES) ^ 0x5e37);
    else
        errors += demand.alias_start != base + LINE_BYTES || demand.alias_end != base + PREFIX_LINES * LINE_BYTES ||
                  demand.target_start != base || demand.target_end != base;
    for (unsigned i = 0; i < WORDS; ++i)
        errors += target[i] != ring_value(i) || alias[i] != OLD_VICTIM;
    unsigned guards = 0;
    for (unsigned i = 0; i < GUARDS; ++i)
        guards += (target[(int)i - GUARDS] != 0x523d6ac0u + i) + (target[WORDS + i] != 0x4105f8b0u + i);
    r->target_errors = errors;
    r->guard_errors = guards;
    return errors || guards ? BAD_DATA : 0;
}

static bool common_aperture(const volatile struct row group[ORIGINS][WINDOWS])
{
    uint32_t low[3] = {0}, high[3] = {UINT32_MAX, UINT32_MAX, UINT32_MAX};
    for (unsigned o = 0; o < ORIGINS; ++o)
        for (unsigned v = 0; v < WINDOWS; ++v) {
            const volatile struct row *const r = &group[o][v];
            const uint32_t lo[] = {
                r->prime.start - r->prime.edge_hi, r->demand.start - r->demand.edge_hi,
                r->demand.start - r->prime.end,
            };
            const uint32_t hi[] = {
                r->prime.start - r->prime.edge_lo, r->demand.start - r->demand.edge_lo,
                r->demand.start - r->prime.start,
            };
            for (unsigned n = 0; n < 3; ++n) {
                if (lo[n] > low[n])
                    low[n] = lo[n];
                if (hi[n] < high[n])
                    high[n] = hi[n];
            }
        }
    return low[0] <= high[0] && low[1] <= high[1] && low[2] <= high[2];
}

/* Work only with four-cell cohorts that share both real beam apertures
 * and a possible return-to-demand dwell. The two cold pilots establish
 * +3..+5 Count passing, -1..+1 empty, and -1..+1 for each continuation. */
static unsigned score(const volatile struct row group[ORIGINS][WINDOWS], unsigned workload)
{
    if (!common_aperture(group))
        return BAD_MATCH;
    int32_t first[WINDOWS], middle[WINDOWS], last[WINDOWS];
    for (unsigned window = 0; window < WINDOWS; ++window) {
        const volatile struct sample *const a = &group[0][window].demand;
        const volatile struct sample *const b = &group[1][window].demand;
        first[window] = (int32_t)((a->first_store - a->start) - (b->first_store - b->start));
        if (workload != SINGLE) {
            middle[window] = (int32_t)((a->first_eight - a->first_store) - (b->first_eight - b->first_store));
            last[window] = (int32_t)((a->end - a->first_eight) - (b->end - b->first_eight));
        }
    }
    if (workload == SHAM) {
        for (unsigned origin = 0; origin < ORIGINS; ++origin)
            for (unsigned window = 0; window < WINDOWS; ++window) {
                const volatile struct sample *const s = &group[origin][window].demand;
                if (s->first_store - s->start > 2 || s->first_eight - s->start != 6 ||
                        s->end - s->start != 35)
                    return BAD_SHAM;
            }
        return 0;
    }
    const int32_t interaction = first[1] - first[0];
    unsigned failed = first[0] < -2 || first[0] > 2 || first[1] < 2 || first[1] > 6 ||
                      interaction < 1 || interaction > 7 ? BAD_FIRST_EFFECT : 0;
    if (workload == RING)
        for (unsigned window = 0; window < WINDOWS; ++window)
            if (middle[window] < -2 || middle[window] > 2 || last[window] < -2 || last[window] > 2)
                failed |= BAD_CONTINUATION;
    return failed;
}

static void test(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    uint16_t *const far = accu_expansion_workspace(FAR_ORIGIN, VI_WIDTH * VI_HEIGHT * 2);
    if (!far) {
        accu_skip(result, ACCU_SKIP_EXPANSION);
        return;
    }
    if (!accu_probe_claim_ai_video(result))
        return;
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    accu_probe_clear_buffers(&packet, sizeof packet);
    volatile struct report *const p = UncachedAddr(&packet);
    p->magic = MAGIC;
    p->version = 1;
    p->target = PhysicalAddr(target_ptr);
    p->prime = p->target + PRIME_INDEX * 4;
    p->alias = PhysicalAddr(alias_ptr);
    p->near = PhysicalAddr(framebuffer);
    p->far = PhysicalAddr(far);
    p->halfline = HALF_LINE;
    const uint32_t origins[ORIGINS] = {p->near, p->far};
    volatile uint16_t *const near_pixels = UncachedAddr(framebuffer), *const far_pixels = UncachedAddr(far);
    for (unsigned i = 0; i < VI_WIDTH * VI_HEIGHT; ++i)
        near_pixels[i] = far_pixels[i] = i / VI_WIDTH & 16 ? 0x2151 : 0x39ad;
    fence();
    if (!drain_empty_ai())
        p->failures = BAD_DEVICE;
    else if (!configure_vi_at(p->vi, p->near) || !initial_video_matches(p->vi, p->near))
        p->failures = BAD_VIDEO;
    else {
        for (unsigned visit = 0; visit < VISITS; ++visit)
            for (unsigned step = 0; step < ARMS; ++step) {
                const unsigned arm = visit ? ARMS - 1 - step : step;
                const unsigned phase = arm / (WORKLOADS * COHORT);
                const unsigned work = arm / COHORT % WORKLOADS;
                const unsigned origin = arm / WINDOWS % ORIGINS, window = arm % WINDOWS;
                volatile struct row *const r = &p->rows[visit][phase][work][origin][window];
                r->sequence = visit * ARMS + step + 1;
                r->phase = phase;
                r->workload = work;
                r->origin = origin;
                r->window = window;
                r->failures = measure(r, origins[origin]);
                p->failures |= r->failures;
                p->complete += !r->failures;
            }
        if (p->complete == ROWS)
            for (unsigned visit = 0; visit < VISITS; ++visit)
                for (unsigned phase = 0; phase < PHASES; ++phase)
                    for (unsigned work = 0; work < WORKLOADS; ++work)
                        p->failures |= score(p->rows[visit][phase][work], work);
    }
    p->ready = 1;
    fence();
    accu_probe_capture(ACCU_DCACHE_ZERO_BANK, &packet, sizeof packet);
    accu_exact(result, p->failures, 0);
}


ACCU_TEST_TABLE(accu_dcache_zero_bank_tests) = {
    ACCU_ON_DEMAND(ACCU_DCACHE_ZERO_BANK, "cpu.dcache-zero-vi-bank", test),
    {0},
};
