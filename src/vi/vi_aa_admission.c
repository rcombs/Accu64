#include "probe_capture.h"
#include "probe_devices.h"
#include "contention/device_overlap.h"
#include "rdp/rdp_test.h"
#include "rdp/rdp_vi.h"
#include "rdram_fixtures.h"
#include "scratch_code.h"
#include "test_policy.h"
#include "vi_aa_admission_layout.h"

#include <rdk.h>
#include <stddef.h>
#include <string.h>

enum {
    ID = 2475, MAGIC = 0x56414131, /* VAA1 */
    FAR = 0x240000, NEAR = 0x680000, VICTIM = 0x2000, PRIME = VAA_PRIME_DISP,
    FRAME = 0x640000, WIDTH = 320, HEIGHT = 240, FRAME_WORDS = WIDTH * HEIGHT / 2,
    VB = 0x002501ff, HB = 0x006c02ec, AA0_MODE = 0x13016, AA1_MODE = 0x13116, AA2_MODE = 0x13216,
    SOURCE = 0x486bac17, CLEAN_DATA = 0x6594ad23, MARK = 0x5a, FRAME_GUARD = 0x526e91c4,
    COMMANDS = 0x230000, TEXTURE = 0x233000, COVERAGE_COLOR = 0x0805,
    COVERAGE_BOTTOM = 96, COVERAGE_TOP = 72, WITNESS_X = 11, WITNESS_Y = 81,
    BAD_SETUP = 1, BAD_DEVICE = 2, BAD_BEAM = 4, BAD_DATA = 8, BAD_TAG = 16, BAD_FRAME = 32,
    CLEAR_MI_MASK = 0x555, SET_VI_MASK = 0x080,
};
enum { CLOSED, AA0, AA1, WINDOWS, AA2, CLOSED_AA2 };
enum { BYTE, WORD, BURST, WORKLOADS };
enum { COMPACT, SWEEP, COVERAGE, WORD_SWEEP };
enum { VISITS = 2, PLACES = 2 };
enum { COMPACT_AGE = 1200, SWEEP_NEAR_AGE = 1252, SWEEP_THIRD_AGE = 1340, COVERAGE_CLEAR_AGE = 1284 };
static const uint16_t ages[] = {
    192, 384, 576, 768, 960, 1088, 1120, 1144, 1160, 1168, 1176, 1184,
    1192, 1200, 1208, 1216, 1224, 1232, 1240, 1248, 1256, 1264, 1272,
    1280, 1288, 1296, 1312, 1344, 1408, 1536, 1728, 1920, 2112,
    2304, 2496, 2688, 2816,
};
static const uint16_t burst_ages[] = {576, 1088, 1160, 1200, 1232, 1256, 1280, 1344, 1728, 2304};
static const uint16_t sweep_ages[] = {SWEEP_NEAR_AGE, SWEEP_THIRD_AGE};
enum {
    AGE_COUNT = sizeof ages / sizeof *ages, BURST_COUNT = sizeof burst_ages / sizeof *burst_ages,
    LAYOUT_ARMS = AGE_COUNT * 2 + BURST_COUNT, SWEEP_ARMS = LAYOUT_ARMS + sizeof sweep_ages / sizeof *sweep_ages,
    COVERAGE_ARMS = LAYOUT_ARMS + 1,
    MAX_ROWS = VISITS * WINDOWS * PLACES * SWEEP_ARMS,
};
static volatile uint32_t *const vi = (void *)0xa4400000u, *const dp = (void *)0xa4100000u;
static volatile const uint32_t *const sp = (void *)0xa4040010u, *const ai = (void *)0xa4500000u;
static volatile const uint32_t *const pi = (void *)0xa4600010u, *const si = (void *)0xa4800018u;
static volatile uint32_t *const mi_mask = (void *)0xa430000cu;
static uint32_t saved_mask;
static volatile const uint32_t *const mi = (void *)0xa4300008u, *const ri = (void *)0xa4700010u;

struct sample {
    uint32_t edge_lo, edge_hi, open[VAA_REQUESTS], close[VAA_REQUESTS], value[VAA_REQUESTS];
    uint32_t return_lo, return_vi, return_hi;
    uint32_t prime_lo, prime_word, prime_hi;
};
struct devices {
    uint32_t refresh, sp_status, dp_status, dp_current, dp_end, ai_len, ai_status, pi_status, si_status, mi;
};
struct row {
    uint32_t visit, mode, work, place, age, errors, coverage;
    uint32_t vi_control, vi_h, vi_origin;
    uint32_t pre[VAA_REQUESTS], post[VAA_REQUESTS];
    struct sample s;
    struct devices before, after;
};
struct packet {
    uint32_t magic, version, profile, rows, expected, errors, stride;
    uint32_t code, demand, live, far, near, frame, victim, prime;
    uint32_t frame_expected[2], frame_before[2], frame_after[2], coverage_witness[2];
    uint32_t vi_width, vi_hsync, vi_v, vi_x, vi_y;
    struct row row[MAX_ROWS];
};

#define report (*(struct packet *)ACCU_SCRATCH(probe_packet))
#define live_sample (*(struct sample *)ACCU_SCRATCH(cache_pressure_live))
extern const uint32_t accu_vi_aa_admission_image[], accu_vi_aa_admission_offsets[VAA_REQUESTS];

_Static_assert(sizeof report <= ACCU_probe_packet_BYTES && sizeof(struct sample) == VAA_SAMPLE_BYTES &&
               offsetof(struct sample, open) == VAA_OPEN && offsetof(struct sample, close) == VAA_CLOSE &&
               offsetof(struct sample, value) == VAA_VALUE && offsetof(struct sample, return_hi) == VAA_RETURN_HI &&
               offsetof(struct sample, prime_lo) == VAA_PRIME_LO && offsetof(struct sample, prime_hi) == VAA_PRIME_HI &&
               offsetof(struct packet, row) == 112 && sizeof(struct row) == 232,
               "VAA1 packet layout");
ACCU_SCRATCH_CHECK(cache_pressure_code, ACCU_cache_pressure_code_BYTES, 32);
ACCU_SCRATCH_CHECK(cache_pressure_live, ACCU_cache_pressure_live_BYTES, 16);
_Static_assert(VAA_CODE_BYTES <= ACCU_cache_pressure_code_BYTES && VAA_SAMPLE_BYTES <= ACCU_cache_pressure_live_BYTES,
               "VAA1 fits the existing fixed sampler views");
ACCU_SCRATCH_BEFORE(cache_pressure_code, cache_pressure_live);
_Static_assert((FAR & 0x1fff) == (NEAR & 0x1fff) && (FAR & 0x7ff) == (NEAR & 0x7ff) &&
               (ACCU_cache_pressure_live_OFFSET & 0x1fff) >= PRIME + 16 &&
               FRAME + FRAME_WORDS * 4 + 16 < NEAR && (FRAME >> 20) == (NEAR >> 20) &&
               (FRAME >> 21) != (FAR >> 21),
               "Fixed demand indices, row placement and live record are disjoint");

static void fence(void)
{
    __asm__ volatile("sync" ::: "memory");
}

static void restore_compare(void)
{
    accu_rdp_restore();
    accu_overlap_ai_restore();
    accu_probe_restore_video();
    vi[4] = 0;
    uint32_t command = 0;
    for (unsigned source = 0; source < 6; ++source)
        command |= (saved_mask & (1u << source) ? 2u : 1u) << (2 * source);
    *mi_mask = command;
    fence();
}

static uint32_t *cached(uint32_t physical)
{
    return (void *)(uintptr_t)(0x80000000u | physical);
}

static bool wait_line(uint32_t line)
{
    const uint32_t start = TICKS_READ();
    do {
        if ((vi[4] & 0x3ff) == line)
            return true;
    } while (TICKS_READ() - start < 2000000);
    return false;
}

static uint32_t aa_control(unsigned mode)
{
    if (mode == AA2 || mode == CLOSED_AA2)
        return AA2_MODE;
    return mode == AA1 ? AA1_MODE : AA0_MODE;
}

static uint32_t aa_horizontal(unsigned mode)
{
    return mode == CLOSED || mode == CLOSED_AA2 ? 0 : HB;
}

static bool video_start(unsigned mode, uint32_t origin)
{
    const uint32_t values[] = {
        0, origin, WIDTH, 1023, 0, 0x03e52239,
        525, 3093, 0x0c150c15, 0, 0x03ff0000, 0x000e0204, 512, 1024,
    };
    accu_vi_stop_scanout();
    for (unsigned i = 1; i < sizeof values / sizeof *values; ++i)
        if (i != 4)
            vi[i] = values[i];
    fence();
    return accu_vi_start_scanout(aa_control(mode), aa_horizontal(mode), VB);
}

static bool video_switch(unsigned mode)
{
    /* Reset the previously effective aperture in vertical blanking.
       Cross a whole line with type disabled before enabling the new mode. */
    if (!wait_line(0))
        return false;
    vi[0] = 0;
    vi[9] = aa_horizontal(mode);
    fence();
    const uint32_t disabled = TICKS_READ();
    while (TICKS_READ() - disabled < 3200) {}
    vi[0] = aa_control(mode);
    fence();
    return true;
}

static void snapshot(struct devices *d)
{
    *d = (struct devices){*ri, *sp, dp[3], dp[2], dp[1], ai[1], ai[3], *pi, *si, *mi};
}

static bool quiet(const struct devices *d)
{
    return (d->refresh & 0x20000) && (d->sp_status & 0xd) == 1 &&
           !(d->dp_status & (DPC_BUSY | 1u)) && d->dp_current == d->dp_end &&
           !d->ai_len && !(d->ai_status & 0xc0000000u) &&
           !((d->pi_status | d->si_status) & 3) && !(d->mi & MI_DP);
}

extern const uint32_t vaa_warm_end[], vaa_end[], vaa_compare_poll[], vaa_precise_poll[], vaw_end[];

static void patch_work(uint32_t *image, unsigned work)
{
    for (unsigned i = 0; i < VAA_REQUESTS; ++i) {
        uint32_t *const instruction = &image[accu_vi_aa_admission_offsets[i] / 4];
        if (i && work != BURST)
            *instruction = 0;
        else if (work == WORD)
            *instruction = (*instruction & 0x03ffffff) | 0x8c000000;
    }
}

static size_t copy_precise(uint32_t *image, const uint32_t *poll)
{
    const uint32_t *const start = accu_vi_aa_admission_image;
    const size_t bytes = 4 * (vaw_end - start);
    if (bytes > PRESS_CODE_BYTES)
        return 0;
    memcpy(image, start, bytes);
    image[vaa_warm_end - start] += 4 * (vaw_end - vaa_end);
    image[vaa_compare_poll - start] = 0x10000000u | ((poll - vaa_compare_poll - 1) & 0xffffu);
    image[vaa_compare_poll - start + 1] = 0;
    return bytes;
}

static bool install(unsigned work, bool precise)
{
    if (precise) {
        uint32_t image[PRESS_CODE_BYTES / 4];
        const size_t bytes = copy_precise(image, vaa_precise_poll);
        if (!bytes)
            return false;
        patch_work(image, work);
        accu_install_code(ACCU_SCRATCH(cache_pressure_code), image, bytes);
    } else {
        uint32_t image[VAA_CODE_BYTES / 4];
        memcpy(image, accu_vi_aa_admission_image, sizeof image);
        patch_work(image, work);
        accu_install_code(ACCU_SCRATCH(cache_pressure_code), image, sizeof image);
    }
    return true;
}

static uint32_t cache_tag(const void *index)
{
    uint32_t result;
    __asm__ volatile("cache 0x05,0(%1); nop; nop; mfc0 %0,$28" : "=r"(result) : "r"(index) : "memory");
    return result;
}

static uint32_t expected_tag(uint32_t addr, unsigned state)
{
    return (addr >> 4 & 0xffffff00u) | state;
}

static unsigned trial(struct row *r, bool compare, bool precise)
{
    const uint32_t addr = r->place ? NEAR : FAR;
    uint32_t *const target = cached(addr), *const victim = cached(addr + VICTIM);
    volatile uint32_t *const backing = UncachedAddr(target), *const prior = UncachedAddr(victim);
    const unsigned count = r->work == BURST ? VAA_REQUESTS : 1;
    data_cache_hit_writeback_invalidate(target, VAA_REQUESTS * 16);
    data_cache_hit_writeback_invalidate(victim, VAA_REQUESTS * 16);
    for (unsigned i = 0; i < VAA_REQUESTS * 4; ++i) {
        backing[i] = SOURCE ^ i;
        prior[i] = CLEAN_DATA ^ i;
    }

    volatile uint32_t *const same_page = UncachedAddr(cached(addr + PRIME));
    *same_page = FRAME_GUARD;
    fence();
    for (unsigned i = 0; i < VAA_REQUESTS; ++i) {
        if (((volatile uint32_t *)victim)[i * 4] != (CLEAN_DATA ^ (i * 4)))
            return BAD_DATA;
        r->pre[i] = cache_tag(target + i * 4);
    }
    memset(&live_sample, 0, sizeof live_sample);
    snapshot(&r->before);
    r->vi_control = vi[0];
    r->vi_origin = vi[1];
    r->vi_h = vi[9];

    if (!quiet(&r->before))
        return BAD_DEVICE;
    int (*const measure)(struct sample *, uint32_t *, unsigned, unsigned) =
        (void *)(uintptr_t)ACCU_SCRATCH(cache_pressure_code);
    if (measure(&live_sample, target, r->age, compare))
        return BAD_BEAM;
    r->s = live_sample;
    snapshot(&r->after);
    unsigned errors = 0;

    if (!quiet(&r->after) || r->before.dp_current != r->after.dp_current)
        errors |= BAD_DEVICE;
    if (r->vi_control != (r->mode == AA1 ? AA1_MODE : AA0_MODE) || r->vi_origin != FRAME ||
        r->vi_h != (r->mode == CLOSED ? 0 : HB) || r->s.prime_word != FRAME_GUARD)
        errors |= BAD_SETUP;
    const struct sample *const s = &r->s;
    const uint32_t edge_width = s->edge_hi - s->edge_lo;
    const uint32_t age = s->open[0] - (s->edge_lo + edge_width / 2);
    const bool opening_ok = compare ? edge_width <= 8 &&
        (int32_t)(s->open[0] - s->edge_hi) >= (int32_t)r->age - 2 &&
        (int32_t)(s->open[0] - s->edge_lo) <= (int32_t)r->age + 8 :
        edge_width <= 128 && age - r->age <= 20;

    if (!edge_width || !opening_ok || (precise && (edge_width != 3 || s->open[0] - s->edge_hi != r->age + 2)) ||
        (s->return_vi & 0x3ff) != VAA_BEAM ||
        s->return_hi - s->return_lo > 128 || s->prime_hi - s->prime_lo > 128 ||
        s->edge_lo - s->prime_hi > 3100 || s->edge_lo - s->prime_hi < 2700)
        errors |= BAD_BEAM;
    for (unsigned i = 0; i < VAA_REQUESTS; ++i) {
        r->post[i] = cache_tag(target + i * 4);
        const uint32_t old = expected_tag(addr + VICTIM + 16 * i, 0xc0u);
        const uint32_t new = expected_tag(addr + 16 * i, 0xc0u);
        if ((r->pre[i] & 0xffffffc0) != old ||
            (r->post[i] & 0xffffffc0) != (i < count ? new : old))
            errors |= BAD_TAG;

        if (i < count && (s->close[i] - s->open[i] > 256 || s->close[i] == s->open[i] ||
                          s->value[i] != (r->work == WORD ? SOURCE : MARK)))
            errors |= BAD_DATA;
    }
    data_cache_hit_writeback_invalidate(target, VAA_REQUESTS * 16);
    fence();
    for (unsigned i = 0; i < VAA_REQUESTS * 4; ++i) {
        const uint32_t value = r->work != WORD && i / 4 < count && !(i & 3) ?
            ((SOURCE ^ i) & 0x00ffffffu) | (MARK << 24) : SOURCE ^ i;

        if (backing[i] != value || prior[i] != (CLEAN_DATA ^ i))
            errors |= BAD_DATA;
    }
    return errors;
}

static uint32_t frame_hash(volatile const uint32_t *p)
{
    /* Read the current plane after CPU or RDP preparation. The scanout
       aperture and the timed CPU indices do not include this pass. */
    data_cache_hit_invalidate((void *)p, FRAME_WORDS * 4);
    uint32_t hash = 2166136261u;
    for (unsigned i = 0; i < FRAME_WORDS; ++i)
        hash = (hash ^ p[i]) * 16777619u;
    return hash;
}

static uint32_t frame_bvi(volatile uint32_t *p)
{
    uint32_t expected = 2166136261u;
    for (unsigned i = 0; i < FRAME_WORDS; ++i) {
        const uint32_t pixel = (i / (WIDTH / 2) & 16) ? 0x216d216du : 0x39b739b7u;
        p[i] = pixel;
        expected = (expected ^ pixel) * 16777619u;
    }
    return expected;
}

static bool render(unsigned words)
{
    data_cache_hit_writeback(cached(COMMANDS), words * 4);
    fence();
    dp[0] = COMMANDS;
    dp[1] = COMMANDS + words * 4;
    fence();
    const bool irq = accu_rdp_wait_dp();
    const bool done = dp[2] == COMMANDS + words * 4 && !(dp[3] & DPC_BUSY);
    *mi_mode = 0x800;
    fence();
    return irq && done && !(*mi & MI_DP);
}

static bool frame_coverage(bool partial)
{
    /* Same edge seed, combiner and render modes as the CVR1 coverage
       witness. A vertical one-pixel strip repeats the same left edge.
       Only the edge's fractional X changes between the two planes. */
    const uint64_t combiner = RDPQ_COMBINER_FLAT;
    const uint32_t prefix[] = {
        0xe7000000, 0, 0xed000000, (WIDTH * 4 << 12) | (HEIGHT * 4),
        0xff100000 | (WIDTH - 1), FRAME, 0xef300000, 0,
        0xf7000000, COVERAGE_COLOR * 0x10001u,
        0xf6000000 | (((WIDTH - 1) * 4) << 12) | ((HEIGHT - 1) * 4), 0,
        0xe7000000, 0, 0xef882c3f, 0x00552008,
        0xfa000000, 0x080010ff, 0xfc000000 | ((combiner >> 32) & 0xffffff), (uint32_t)combiner,
    };

    uint32_t *const list = cached(COMMANDS);
    memcpy(list, prefix, sizeof prefix);
    unsigned words = sizeof prefix / 4;
    for (unsigned x = 0; x < WIDTH; ++x) {
        const uint32_t right = (x + 1) << 16, left = (x << 16) + (partial ? 0x4000 : 0);
        const uint32_t strip[] = {
            0x08800000 | (COVERAGE_BOTTOM * 4), (COVERAGE_BOTTOM * 4 << 16) | (COVERAGE_TOP * 4),
            right, 0, left, 0, right, 0,
        };

        memcpy(&list[words], strip, sizeof strip);
        words += sizeof strip / 4;
    }
    list[words++] = 0xe9000000;
    list[words++] = 0;
    _Static_assert(COMMANDS + (sizeof prefix + WIDTH * 32 + 8) <= TEXTURE && TEXTURE + 16 < FAR,
                   "Coverage seed commands and texture are disjoint from CPU demands");
    return render(words);
}

static uint16_t coverage_witness(void)
{
    /* Destructive one-pixel CVR1 consumer, executed after all timed cuts
       and after checking the visible framebuffer hash. */
    const uint64_t combiner = RDPQ_COMBINER_TEX;
    const uint32_t right = (WITNESS_X + 1) << 16;
    const uint32_t bottom = (WITNESS_Y + 1) * 4;
    const uint32_t prefix[] = {
        0xe7000000, 0, 0xef882c3f, 0x00552048,
        0xfd100007, TEXTURE, 0xf5100000, 0x07000000,
        0xe6000000, 0, 0xf3000000, 0x07007000, 0xe7000000, 0,
        0xf5100400, 0x00080200, 0xf2000000, 0x0001c000,
        0xfc000000 | ((combiner >> 32) & 0xffffff), (uint32_t)combiner,
    };

    const uint32_t triangle[40] = {
        [0] = 0x0e800000 | bottom, [1] = (bottom << 16) | (WITNESS_Y * 4),
        [2] = right, [4] = (WITNESS_X << 16) + 0xc000, [6] = right,
        [8] = 0x00ff00ff, [9] = 0x00ff00ff, [25] = 0x40000000,
    };
    uint32_t *const texture = cached(TEXTURE), *const list = cached(COMMANDS);
    for (unsigned i = 0; i < 4; ++i)
        texture[i] = 0xf801f801;
    data_cache_hit_writeback(texture, 16);

    memcpy(list, prefix, sizeof prefix);
    memcpy(list + sizeof prefix / 4, triangle, sizeof triangle);
    const unsigned end = (sizeof prefix + sizeof triangle) / 4;
    list[end] = 0xe9000000;
    list[end + 1] = 0;
    if (!render(end + 2))
        return 0;
    volatile const uint16_t *const frame = UncachedAddr(cached(FRAME));
    return frame[WITNESS_Y * WIDTH + WITNESS_X];
}

static void visit(struct packet *p, unsigned index, unsigned order, unsigned group, unsigned *current)
{
    struct row *const r = &p->row[p->rows++];
    *r = (struct row){.visit = order};
    if (p->profile == COMPACT) {
        r->mode = index;
        r->work = BURST;
        r->place = 1;
        r->age = COMPACT_AGE;
    } else {
        const unsigned per_place = p->profile == SWEEP ? SWEEP_ARMS : COVERAGE_ARMS;
        r->mode = p->profile == SWEEP ? index / (PLACES * per_place) : AA1;
        r->place = index / per_place % PLACES;

        const unsigned within = index % per_place;
        r->work = within < AGE_COUNT * 2 ? within / AGE_COUNT : BURST;
        if (within >= LAYOUT_ARMS)
            r->age = p->profile == SWEEP ? sweep_ages[within - LAYOUT_ARMS] : COVERAGE_CLEAR_AGE;
        else
            r->age = r->work == BURST ? burst_ages[within - AGE_COUNT * 2] : ages[within % AGE_COUNT];
        r->coverage = group;
    }
    if (*current != r->mode && !(*current == WINDOWS ? video_start(r->mode, FRAME) : video_switch(r->mode))) {
        r->errors = BAD_SETUP;
    } else {
        *current = r->mode;
        const bool precise = r->work == BURST &&
                             ((p->profile == SWEEP && r->place && r->age == SWEEP_THIRD_AGE) ||
                              (p->profile == COVERAGE && !r->place && r->age == COVERAGE_CLEAR_AGE));
        r->errors = install(r->work, precise) ? trial(r, p->profile != COMPACT, precise) : BAD_SETUP;
    }
    p->errors |= r->errors;
}

static const struct row *sample_at(const struct packet *p, unsigned visit_number, unsigned mode,
                                    unsigned place, unsigned work, unsigned age, unsigned coverage)
{
    for (unsigned i = 0; i < p->rows; ++i) {
        const struct row *const r = &p->row[i];
        if (r->visit == visit_number && r->mode == mode && r->place == place &&
            r->work == work && r->age == age && r->coverage == coverage)
            return r;
    }
    return NULL;
}

static int32_t span(const struct row *r, unsigned i)
{
    return r->s.close[i] - r->s.open[i];
}

static int32_t total(const struct row *r)
{
    return r->s.close[r->work == BURST ? VAA_REQUESTS - 1 : 0] - r->s.open[0];
}

static bool paired(const struct row *a, const struct row *b)
{
    return a && b && !a->errors && !b->errors &&
           (int32_t)(a->s.open[0] - a->s.edge_hi) <= (int32_t)(b->s.open[0] - b->s.edge_lo) &&
           (int32_t)(b->s.open[0] - b->s.edge_hi) <= (int32_t)(a->s.open[0] - a->s.edge_lo);
}

/* Before the first affected interval, the active and control spans must agree
 * within two ticks. A delay already present there would contaminate the total
 * difference below. */
static bool score_leading(struct accu_result *result, const struct row *base, const struct row *active,
                          unsigned first)
{
    if (!paired(base, active))
        return false;
    for (unsigned i = 0; i < first; ++i)
        accu_timing_check(result, span(active, i) - span(base, i), -2, 2);
    return true;
}

/* The total includes all spans. Subtract the control only after checking that the
 * pair started together and the leading spans were unaffected. */
static bool score_delta(struct accu_result *result, const struct row *base, const struct row *active,
                        unsigned first, int32_t lower, int32_t upper)
{
    if (!score_leading(result, base, active, first))
        return false;
    accu_timing_check(result, total(active) - total(base), lower, upper);
    return true;
}

static void score(struct accu_result *result, struct packet *p)
{
    const unsigned profile = p->profile;
    bool valid = true;
    for (unsigned i = 0; i < p->rows; ++i) {
        const struct row *const r = &p->row[i];
        if (r->mode != CLOSED)
            continue;
        if (r->work == BURST)
            accu_timing_check(result, total(r), r->place ? 85 : 81, r->place ? 88 : 84);
        else {
            const int32_t base = 19 + 4 * r->place - 2 * (r->work == WORD);
            accu_timing_check(result, total(r), base - 1, base + 2);
        }
    }

    for (unsigned v = 0; v < VISITS; ++v) {
        if (profile == COVERAGE) {
            const struct row *const full_near = sample_at(p, v, AA1, 1, BURST, 1728, 0);
            const struct row *const partial_near = sample_at(p, v, AA1, 1, BURST, 1728, 1);
            const struct row *const full_far = sample_at(p, v, AA1, 0, BURST, 1728, 0);
            const struct row *const partial_far = sample_at(p, v, AA1, 0, BURST, 1728, 1);
            /* The first demand and excess ceiling hold in both grant
             * states. The report retains the phase-dependent interior
             * and tail delays. The fixed signed cuts below grade the
             * coverage effect independently in each visit. */
            valid &= score_delta(result, full_near, partial_near, 1, INT32_MIN, 30);
            valid &= score_delta(result, full_far, partial_far, 1, INT32_MIN, 9);
            valid &= score_delta(result, sample_at(p, v, AA1, 0, BURST, COVERAGE_CLEAR_AGE, 0),
                                 sample_at(p, v, AA1, 0, BURST, COVERAGE_CLEAR_AGE, 1), 0, -2, 3);
            valid &= score_delta(result, sample_at(p, v, AA1, 1, BURST, 1160, 0),
                                 sample_at(p, v, AA1, 1, BURST, 1160, 1), 1, 3, 9);
            valid &= score_delta(result, sample_at(p, v, AA1, 1, BURST, 1280, 0),
                                 sample_at(p, v, AA1, 1, BURST, 1280, 1), 1, 3, 9);
            /* At +1200 the first three requests stay matched. The
             * fourth changes across intersecting compare brackets, so
             * retain its signed contrast without grading that stall. */
            valid &= score_leading(result, sample_at(p, v, AA1, 1, BURST, 1200, 0),
                                   sample_at(p, v, AA1, 1, BURST, 1200, 1), 3);
            continue;
        }
        const struct row *const closed = sample_at(p, v, CLOSED, 1, BURST, COMPACT_AGE, 0);
        /* Compact AA0 reaches +19 on both a cold boot and the original
           warm replay. Keep the fourth-store phase variation in the band. */
        valid &= score_delta(result, closed, sample_at(p, v, AA0, 1, BURST, COMPACT_AGE, 0), 3, 10, 21);
        const struct row *const aa1 = sample_at(p, v, AA1, 1, BURST, COMPACT_AGE, 0);
        const bool aa1_valid = score_delta(result, closed, aa1, 3, 2, 16);
        /* The short AA1 visits on independent warm boots add four Count
           at store four. Their total also includes first-store rounding. */
        if (aa1_valid)
            accu_timing_check(result, span(aa1, 3) - span(closed, 3), 3, 17);
        valid &= aa1_valid;
        if (profile == SWEEP) {
            /* The compare-relative second- and third-store cuts retain
             * their bands on the measured sides of the grant changes. */
            valid &= score_delta(result, sample_at(p, v, CLOSED, 0, BURST, SWEEP_NEAR_AGE, 0),
                                 sample_at(p, v, AA1, 0, BURST, SWEEP_NEAR_AGE, 0), 0, -2, 2);
            valid &= score_delta(result, sample_at(p, v, CLOSED, 1, BURST, SWEEP_NEAR_AGE, 0),
                                 sample_at(p, v, AA1, 1, BURST, SWEEP_NEAR_AGE, 0), 1, 1, 7);
            valid &= score_delta(result, sample_at(p, v, CLOSED, 1, BURST, SWEEP_THIRD_AGE, 0),
                                 sample_at(p, v, AA1, 1, BURST, SWEEP_THIRD_AGE, 0), 2, 7, 17);
            valid &= score_delta(result, sample_at(p, v, CLOSED, 0, BYTE, 2496, 0),
                                 sample_at(p, v, AA0, 0, BYTE, 2496, 0), 0, 8, 16);
        }
    }

    if (!valid) {
        p->errors |= BAD_BEAM;
        accu_exact(result, p->errors, 0);
    }
}

#include "vi_aa_word.inc"
#include "vi_aa_row.inc"
#include "vi_aa_bend.inc"

static void test(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    if (!accu_probe_claim_rdp_ai_video(result))
        return;
    C0_WRITE_STATUS(C0_STATUS() & ~1u);

    const unsigned profile = accu_test_argument();
    if (profile == VAB_FORWARD || profile == VAB_REVERSE) {
        vab_test(result, profile);
        return;
    }
    if (profile == WORD_SWEEP) {
        vaw_test(result);
        return;
    }
    if (profile == VRD_PROFILE || profile == VRD_HORIZONTAL || vrd_demand_profile(profile) ||
            vrd_tap_profile(profile)) {
        vrd_test(result, profile);
        return;
    }
    if (profile != COMPACT) {
        saved_mask = *mi_mask;
        accu_on_cleanup(restore_compare);
        *mi_mask = CLEAR_MI_MASK;
        *mi_mask = SET_VI_MASK;
        fence();
    }
    const unsigned groups = profile == COVERAGE ? 2 : 1;

    const unsigned arms = profile == COMPACT ? WINDOWS :
                          PLACES * (profile == SWEEP ? WINDOWS * SWEEP_ARMS : COVERAGE_ARMS);
    data_cache_hit_writeback_invalidate(&report, offsetof(struct packet, row) + VISITS * groups * arms * sizeof(struct row));
    struct packet *const p = UncachedAddr(&report);
    memset(p, 0, offsetof(struct packet, row));
    p->magic = MAGIC;
    p->version = 1;
    p->profile = profile;
    p->expected = VISITS * arms * groups;
    p->stride = sizeof(struct row);
    p->code = PhysicalAddr(ACCU_SCRATCH(cache_pressure_code));
    p->live = PhysicalAddr(&live_sample);
    p->far = FAR;
    p->near = NEAR;
    p->frame = FRAME;
    p->victim = VICTIM;
    p->prime = PRIME;
    p->demand = p->code + accu_vi_aa_admission_offsets[0];

    data_cache_hit_writeback_invalidate(cached(FRAME) - 1, (FRAME_WORDS + 2) * 4);
    uint32_t *const frame = cached(FRAME);
    volatile uint32_t *const backing = UncachedAddr(frame);
    backing[-1] = backing[FRAME_WORDS] = FRAME_GUARD;
    unsigned current = WINDOWS;
    if (profile != COVERAGE) {
        if (video_start(CLOSED, FRAME))
            current = CLOSED;
        else
            p->errors |= BAD_SETUP;
        p->frame_expected[0] = frame_bvi(frame);

        data_cache_hit_writeback(frame, FRAME_WORDS * 4);
        p->frame_before[0] = frame_hash(frame);
    } else {
        uint32_t expected = 2166136261u;
        for (unsigned i = 0; i < FRAME_WORDS; ++i)
            expected = (expected ^ (COVERAGE_COLOR * 0x10001u)) * 16777619u;
        p->frame_expected[0] = p->frame_expected[1] = expected;
    }
    fence();

    const unsigned stop = BAD_BEAM | BAD_SETUP | BAD_DEVICE | BAD_FRAME;
    for (unsigned order = 0; order < VISITS && !(p->errors & stop); ++order)
        for (unsigned g = 0; g < groups && !(p->errors & stop); ++g) {
            const unsigned group = order ? groups - 1 - g : g;
            if (profile == COVERAGE) {
                accu_vi_stop_scanout();
                current = WINDOWS;
                if (!frame_coverage(group != 0)) {
                    p->errors |= BAD_DEVICE;
                    break;
                }
                p->frame_before[group] = frame_hash(frame);
            }
            for (unsigned step = 0; step < arms && !(p->errors & stop); ++step)
                visit(p, order ? arms - 1 - step : step, order, group, &current);
            if (profile == COVERAGE) {
                p->frame_after[group] = frame_hash(frame);
                if (p->frame_before[group] != p->frame_expected[group] || p->frame_after[group] != p->frame_expected[group])
                    p->errors |= BAD_FRAME;
            }
            if (profile == COVERAGE && !(p->errors & stop)) {
                accu_vi_stop_scanout();
                const uint16_t witness = coverage_witness();
                p->coverage_witness[group] = witness;
                if (witness != (group ? 0xb003u : 0xf800u))
                    p->errors |= BAD_FRAME;
            }
        }

    if (profile != COVERAGE) {
        p->frame_after[0] = frame_hash(frame);
        if (p->frame_before[0] != p->frame_expected[0] || p->frame_after[0] != p->frame_expected[0])
            p->errors |= BAD_FRAME;
    }
    if (backing[-1] != FRAME_GUARD || backing[FRAME_WORDS] != FRAME_GUARD)
        p->errors |= BAD_FRAME;
    p->vi_width = vi[2];
    p->vi_hsync = vi[7];
    p->vi_v = vi[10];
    p->vi_x = vi[12];
    p->vi_y = vi[13];

    if (p->vi_width != WIDTH || p->vi_hsync != 3093 || p->vi_v != VB || p->vi_x != 512 || p->vi_y != 1024 ||
        p->rows != p->expected)
        p->errors |= BAD_SETUP;
    accu_exact(result, p->errors, 0);
    if (!p->errors)
        score(result, p);
    fence();
    accu_probe_capture(ID, p, offsetof(struct packet, row) + p->rows * sizeof(struct row));
}

static const struct accu_parameter_range ranges[] = {
    {SWEEP, SWEEP, 1, "Horizontal sweep"}, {COVERAGE, COVERAGE, 1, "Matched coverage sweep"},
    {WORD_SWEEP, WORD_SWEEP, 1, "AA word admission"},
    {VRD_PROFILE, VRD_PROFILE, 1, "VI row and bank crossover"},
    {VRD_HORIZONTAL, VRD_HORIZONTAL, 1, "First eight AA windows"},
    {VRD_DEMAND_AA0, VRD_DEMAND_AA0, 1, "AA0 CPU demand placement"},
    {VRD_DEMAND_AA2, VRD_DEMAND_AA2, 1, "AA2 CPU demand placement"},
    {VRD_TAP_AA0, VRD_TAP_AA0, 1, "AA0 origin sweep at the first and seventh windows"},
    {VRD_TAP_AA2, VRD_TAP_AA2, 1, "AA2 origin sweep at the first and seventh windows"},
    {VRD_TAP_FINE, VRD_TAP_FINE, 1, "AA0 origin, 32-byte steps"},
    {VAB_FORWARD, VAB_REVERSE, 1, "AA0 word pair"},
};
static const struct accu_parameters parameters = {.ranges = ranges, .range_count = sizeof ranges / sizeof *ranges};
const struct accu_test_meta accu_meta_2475 = {.parameters = &parameters};
ACCU_TEST_TABLE(accu_vi_aa_admission_tests) = {
    ACCU_EXPANSION_TEST(ID, "vi.aa-horizontal-admission (Count)", test,
                        .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_2475),
    {0},
};
