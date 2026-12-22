#define FIXTURE_BUFFER(name) ACCU_PROBE_BUFFER(name)
#define FIXTURE_CLEAR(name) ACCU_PROBE_CLEAR_BUFFERS(name)

#include "probe_devices.h"
#include "probe_capture.h"
#include "rdram_fixtures.h"

#include <rdk.h>
#include <stdint.h>

enum { FULL = 2048, PAGE = 2048, GUARD_WORDS = 16, PASSES = 4, ARMS = 2, REPEATS = 16,
       LIMIT = 3750000, FRAME_WORDS = 72 * 68, OLD = 0, NEW = 1 };
#ifdef ACCU64_LOADBLOCK_SHORT
enum { MAGIC = 0x4c425331, PROFILES = 2, PLACEMENTS = 3, MAX_SHIFT = 0x780,
       CUTS = 5, FIRST_POLL = 64, POLL_STEP = 192 };
#else
enum { MAGIC = 0x4c423431, PROFILES = 3, PLACEMENTS = 2, MAX_SHIFT = 0x7c8 };
#endif
enum { DPC_START, DPC_END, DPC_CURRENT, DPC_STATUS, DPC_CLOCK, DPC_BUFBUSY, DPC_PIPEBUSY, DPC_TMEM };
enum { ACCEPTED, FETCHED, RAW_DP, EVENTS };
enum { PRIME, LOAD, COPY, PHASES };
enum { BAD_SETUP = 1, BAD_PHASE = 2, BAD_DATA = 4 };

static volatile uint32_t *const dp = (void *)0xa4100000u, *const mi_mode = (void *)0xa4300000u;
static volatile const uint32_t *const mi = (void *)0xa4300008u, *const sp = (void *)0xa4040010u;
static volatile const uint32_t *const pi = (void *)0xa4600010u, *const si = (void *)0xa4800018u;
static volatile uint32_t *const vi = (void *)0xa4400000u, *const ai = (void *)0xa4500000u;

static _Alignas(PAGE) uint16_t sources[(PAGE + MAX_SHIFT) / 2 + FULL + GUARD_WORDS] FIXTURE_BUFFER(PROBE_WORKSPACE);
static _Alignas(64) uint16_t seed[FULL], frame[FRAME_WORDS] FIXTURE_BUFFER(PROBE_WORKSPACE);
static _Alignas(64) uint32_t commands[96] FIXTURE_BUFFER(PROBE_WORKSPACE);

static const uint16_t guard = 0x13ce;
#ifdef ACCU64_LOADBLOCK_SHORT
static const unsigned lengths[PROFILES] = {128, 512};
static const unsigned steps[PROFILES] = {1024, 512};
static const unsigned shifts[PLACEMENTS] = {0, 0x180, MAX_SHIFT};
static const unsigned cut_slots[CUTS] = {0, 1, 3, 7, 15};
#else
static const unsigned lengths[PROFILES] = {2048, 4096, 4096};
static const unsigned steps[PROFILES] = {256, 128, 256};
#endif

struct edge {
    uint32_t lo, hi;
};

struct phase {
    uint32_t origin, offer_lo, offer_hi, end;
    struct edge event[EVENTS];
    uint32_t start_seen, end_seen, current, status, mi, ack, sp, hstart;
    uint32_t before[4], after[4];
};

#ifdef ACCU64_LOADBLOCK_SHORT
struct sample {
    uint32_t target;
    struct edge cursor;
    uint32_t current;
    struct edge irq;
    uint32_t mi;
    struct edge acceptance;
    uint32_t status, end;
};
#endif

struct trial {
    uint32_t sequence, bytes, dxt, source, block_hi, block_lo, stages,
             failed, pixel_hash, bad_pixels, bad_guards, bad_source;
    struct phase phase[PHASES];
    uint32_t witness[8];
#ifdef ACCU64_LOADBLOCK_SHORT
    struct sample cuts[CUTS], last_nonterminal;
    uint32_t polls, max_late;
#endif
};

struct rdp_loadblock_4k_report {
    uint32_t magic, version, ready, failed, completed, tv, passes, repeats, source_base,
             command_base, seed_base, frame_base, limit, entry_sp, entry_dp, entry_mi,
             entry_pi, entry_si, entry_ai, entry_ai_len;
    struct trial trials[PASSES][PROFILES][PLACEMENTS][ARMS];
};
#define report (*(struct rdp_loadblock_4k_report *)ACCU_SCRATCH(probe_packet))
_Static_assert(sizeof report <= ACCU_probe_packet_BYTES, "Probe packet scratch capacity");
_Static_assert(sizeof(struct phase) == 104, "Phase layout");
#ifdef ACCU64_LOADBLOCK_SHORT
_Static_assert(sizeof(struct sample) == 44 && sizeof(struct trial) == 664, "Short trial layout");
_Static_assert(sizeof report == 31952, "Short USB packet layout");
#else
_Static_assert(sizeof(struct trial) == 392, "Trial layout");
_Static_assert(sizeof report == 18896, "USB packet layout");
#endif

static uint32_t bus(const void *p)
{
    return PhysicalAddr(p);
}

static void sync_bus(void)
{
    __asm__ volatile("sync" ::: "memory");
}

static uint16_t tag(unsigned i, unsigned which)
{
    return which == NEW ? (0xa001u | (((i * 293u + 17u) & 2047u) << 1)) : (0x2001u | (i << 1));
}

static uint32_t xy(unsigned x, unsigned y)
{
    return (x * 4 << 12) | y * 4;
}

static unsigned prime_list(unsigned cols, unsigned rows)
{
    const uint32_t words[] = {
        0xe7000000, 0, /* PipeSync, then one-cycle uploads. */
        0xef000000, 0,
        0xfd100000u | (cols - 1), bus(seed),
        0xf5100000u | ((cols / 4) << 9), 7u << 24,
        0xe6000000, 0,
        0xf4000000, (7u << 24) | xy(cols - 1, rows - 1),
        0xe9000000, 0,
    };
    memcpy(commands, words, sizeof words);
    return sizeof words / 4;
}

static unsigned timed_list(struct trial *r, bool load)
{
    const uint32_t head[] = {
        0xe7000000, 0,
        0xfd100000, r->source, /* RGBA16, SetTextureImage width one. */
        0xf5100000, 7u << 24,  /* RGBA16 tile 7, line=0, TMEM=0. */
    };
    const uint32_t tail[] = {
        0xe6000000, 0,
        0xe7000000, 0,
        0xff10001f, bus(frame),
        0xed000000, xy(32, 4),
        0xf5100000u | ((2048u / r->dxt) << 9), 0x00080200,
        0xf2000000, xy(7, 1),
        0xef200000, 0,
        0, 0, 0, 0, 0, 0, 0, 0,
        0xe9000000, 0,
    };

    unsigned n = sizeof head / 4;
    memcpy(commands, head, sizeof head);
    r->block_hi = load ? 0xf3000000 : 0;
    r->block_lo = load ? (7u << 24) | ((r->bytes / 2 - 1) << 12) | r->dxt : 0;
    for (unsigned i = 0; i < REPEATS; ++i) {
        commands[n++] = 0xe6000000;
        commands[n++] = 0;
        commands[n++] = r->block_hi;
        commands[n++] = r->block_lo;
    }

    memcpy(commands + n, tail, sizeof tail);
    return n + sizeof tail / 4;
}

static unsigned copy_list(unsigned cols, unsigned rows)
{
    const uint32_t words[] = {
        0xe7000000, 0,
        0xff100000u | (cols + 7), bus(frame),
        0xed000000, xy(cols + 8, rows + 4),
        0xf5100000u | ((cols / 4) << 9), 0,
        0xf2000000, xy(cols - 1, rows - 1),
        0xef200000, 0,
        0xe4000000u | xy(4 + cols - 1, 2 + rows - 1), xy(4, 2), 0, 0x10000400,
        0xe9000000, 0,
    };

    memcpy(commands, words, sizeof words);
    return sizeof words / 4;
}

static void watch(struct edge *e, bool seen, uint32_t t, uint32_t origin)
{
    if (!e->hi) {
        if (seen)
            e->hi = TICKS_READ() - origin;
        else
            e->lo = t;
    }
}

#ifdef ACCU64_LOADBLOCK_SHORT
static void observe_timed(struct phase *p, struct trial *r)
{
    unsigned cut = 0;
    uint32_t target = p->offer_hi + FIRST_POLL;
    for (unsigned slot = 0; target < LIMIT; ++slot, target += POLL_STEP) {
        uint32_t now;
        do {
            now = TICKS_READ() - p->origin;
        } while (now < target);

        struct sample s;
        s.target = target;
        s.cursor.lo = now;
        s.current = dp[DPC_CURRENT];
        s.cursor.hi = TICKS_READ() - p->origin;
        s.irq.lo = TICKS_READ() - p->origin;
        s.mi = *mi;
        s.irq.hi = TICKS_READ() - p->origin;
        s.acceptance.lo = TICKS_READ() - p->origin;
        s.status = dp[DPC_STATUS];
        s.end = dp[DPC_END];
        s.acceptance.hi = TICKS_READ() - p->origin;

        if (!p->event[FETCHED].hi) {
            if (s.current == p->end)
                p->event[FETCHED].hi = s.cursor.hi;
            else {
                p->event[FETCHED].lo = s.cursor.lo;
                r->last_nonterminal = s;
            }
        }
        if (!p->event[RAW_DP].hi) {
            if (s.mi & 0x20)
                p->event[RAW_DP].hi = s.irq.hi;
            else
                p->event[RAW_DP].lo = s.irq.lo;
        }

        if (!p->event[ACCEPTED].hi) {
            if (!(s.status & 0x600) && s.end == p->end)
                p->event[ACCEPTED].hi = s.acceptance.hi;
            else
                p->event[ACCEPTED].lo = s.acceptance.lo;
        }
        ++r->polls;
        if (now - target > r->max_late)
            r->max_late = now - target;

        if (cut < CUTS && slot == cut_slots[cut])
            r->cuts[cut++] = s;
        if (cut == CUTS && p->event[ACCEPTED].hi && p->event[FETCHED].hi && p->event[RAW_DP].hi)
            break;
    }
}

static bool submit(struct phase *p, unsigned words, struct trial *timed)
#else
static bool submit(struct phase *p, unsigned words)
#endif
{
    data_cache_hit_writeback(commands, words * 4);
    const uint32_t base = bus(commands);
    p->end = base + words * 4;
    dp[DPC_START] = base;
    sync_bus();

    for (unsigned i = 0; i < 4; ++i)
        p->before[i] = dp[DPC_CLOCK + i];
    p->origin = TICKS_READ();
    p->offer_lo = TICKS_READ() - p->origin;
    dp[DPC_END] = p->end;
    sync_bus();
    p->offer_hi = TICKS_READ() - p->origin;
#ifdef ACCU64_LOADBLOCK_SHORT
    if (timed)
        observe_timed(p, timed);
    else
#endif
    do {
        uint32_t before = TICKS_READ() - p->origin;
        watch(&p->event[RAW_DP], (*mi & 0x20) != 0, before, p->origin);
        before = TICKS_READ() - p->origin;
        watch(&p->event[FETCHED], dp[DPC_CURRENT] == p->end, before, p->origin);
        before = TICKS_READ() - p->origin;
        watch(&p->event[ACCEPTED], !(dp[DPC_STATUS] & 0x600) && dp[DPC_END] == p->end, before, p->origin);

        if (p->event[ACCEPTED].hi && p->event[FETCHED].hi && p->event[RAW_DP].hi)
            break;
    } while (TICKS_READ() - p->origin < LIMIT);

    p->mi = *mi;
    p->start_seen = dp[DPC_START];
    p->end_seen = dp[DPC_END];
    p->current = dp[DPC_CURRENT];
    p->status = dp[DPC_STATUS];
    for (unsigned i = 0; i < 4; ++i)
        p->after[i] = dp[DPC_CLOCK + i];
    p->sp = *sp;
    p->hstart = vi[9];
    *mi_mode = 0x800;
    sync_bus();
    p->ack = *mi;
    return p->event[ACCEPTED].hi && p->event[FETCHED].hi && p->event[RAW_DP].hi &&
           (p->mi & 0x20) && !(p->ack & 0x20) && (p->sp & 0xd) == 1 && !p->hstart &&
           p->start_seen == base && p->end_seen == p->end && p->current == p->end && !(p->status & 0x742);
}

static void prepare(uint16_t *src, unsigned words)
{
    volatile uint16_t *const pixels = UncachedAddr(frame);
    for (unsigned i = 0; i < FRAME_WORDS; ++i)
        pixels[i] = guard;
    for (unsigned i = 0; i < FULL; ++i)
        seed[i] = tag(i, OLD);
    for (int i = -GUARD_WORDS; i < 0; ++i)
        src[i] = guard;

    for (unsigned i = 0; i < words; ++i)
        src[i] = tag(i, NEW);
    for (unsigned i = 0; i < GUARD_WORDS; ++i)
        src[words + i] = guard;
    data_cache_hit_writeback(seed, sizeof seed);
    data_cache_hit_writeback(src - GUARD_WORDS, (words + 2 * GUARD_WORDS) * sizeof *src);
    sync_bus();
}

static void verify(struct trial *r, uint16_t *src, unsigned cols, unsigned rows, bool load)
{
    volatile const uint16_t *const pixels = UncachedAddr(frame), *const source = UncachedAddr(src);
    unsigned words = r->bytes / 2, width = cols + 8;
    uint32_t hash = 2166136261u;
    for (unsigned i = 0; i < FRAME_WORDS; ++i) {
        const unsigned x = i % width - 4, y = i / width - 2;
        const uint16_t actual = pixels[i];
        if (x < cols && y < rows) {
            const unsigned index = y * cols + x;
            r->bad_pixels += actual != tag(index, load && index < words ? NEW : OLD);
            hash = (hash ^ actual) * 16777619u;
        } else {
            r->bad_guards += actual != guard;
        }
    }
    r->pixel_hash = hash;

    const unsigned sample_rows[] = {0, 1, rows / 2, rows - 1};
    for (unsigned i = 0; i < 4; ++i) {
        const unsigned start = (2 + sample_rows[i]) * width + 4;
        r->witness[2 * i] = pixels[start];
        r->witness[2 * i + 1] = pixels[start + cols - 1];
    }
    for (unsigned i = 0; i < words; ++i)
        r->bad_source += source[i] != tag(i, NEW);
    for (unsigned i = 0; i < GUARD_WORDS; ++i) {
        r->bad_source += source[(int)i - GUARD_WORDS] != guard;
        r->bad_source += source[words + i] != guard;
    }

    if (r->bad_pixels || r->bad_guards || r->bad_source)
        r->failed |= BAD_DATA;
}

/* A 4 KiB upload occupies the full texture memory. Measure the load separately
 * from the CPU preparation of the source. */
static bool measure(struct trial *r, unsigned profile, unsigned placement, bool load)
{
#ifdef ACCU64_LOADBLOCK_SHORT
    uint16_t *const src = sources + (PAGE + shifts[placement]) / 2;
#else
    uint16_t *const src = sources + (PAGE + (placement ? MAX_SHIFT : 0)) / 2;
#endif
    r->source = bus(src);
    r->bytes = lengths[profile];
    r->dxt = steps[profile];

    const unsigned cols = (2048 / r->dxt) * 4, rows = FULL / cols;
    prepare(src, r->bytes / 2);
#ifdef ACCU64_LOADBLOCK_SHORT
    if (!submit(&r->phase[PRIME], prime_list(cols, rows), NULL))
        goto timeout;
    ++r->stages;
    if (!submit(&r->phase[LOAD], timed_list(r, load), r))
        goto timeout;
    ++r->stages;

    if (!submit(&r->phase[COPY], copy_list(cols, rows), NULL))
        goto timeout;
#else
    if (!submit(&r->phase[PRIME], prime_list(cols, rows)))
        goto timeout;
    ++r->stages;
    if (!submit(&r->phase[LOAD], timed_list(r, load)))
        goto timeout;
    ++r->stages;

    if (!submit(&r->phase[COPY], copy_list(cols, rows)))
        goto timeout;
#endif
    ++r->stages;
    verify(r, src, cols, rows, load);
    return true;
timeout:
    r->failed |= BAD_PHASE;
    return false;
}

static bool quiet_ai(void)
{
    ai[2] = 1;
    const uint32_t begin = TICKS_READ();
    while (ai[1] || (ai[3] & 0xc0000000u))
        if (TICKS_READ() - begin >= LIMIT)
            return false;
    ai[3] = 0;
    ai[2] = 0;
    return true;
}

static void sweep(void)
{
#ifdef ACCU64_LOADBLOCK_SHORT
    /* Keep the cold observer's first I-cache fill out of the pairs. */
    struct trial warm = {0};
    if (!measure(&warm, 0, 0, false) || warm.failed) {
        report.failed = warm.failed;
        return;
    }
#endif
    unsigned sequence = 0;
    for (unsigned pass = 0; pass < PASSES; ++pass)
        for (unsigned i = 0; i < PROFILES * PLACEMENTS; ++i) {
            const unsigned group = (pass & 1) ? PROFILES * PLACEMENTS - 1 - i : i;
            const unsigned profile = group / PLACEMENTS, placement = group % PLACEMENTS;
            for (unsigned j = 0; j < ARMS; ++j) {
                const unsigned arm = (j + pass) % ARMS;
                struct trial *const r = &report.trials[pass][profile][placement][arm];
                r->sequence = ++sequence;
                const bool complete = measure(r, profile, placement, arm);
                ++report.completed;
                report.failed |= r->failed;
                if (!complete)
                    return;
            }
        }
}

static void test(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_rdp_video(result))
        return;
    FIXTURE_CLEAR(PROBE_WORKSPACE);

    memset(&report, 0, sizeof report);
    report.magic = MAGIC;
    report.version = 1;
    report.tv = get_tv_type();
    report.passes = PASSES;
    report.repeats = REPEATS;
    report.source_base = bus(sources);
    report.command_base = bus(commands);
    report.seed_base = bus(seed);
    report.frame_base = bus(frame);
    report.limit = LIMIT;
    report.entry_sp = *sp;
    report.entry_dp = dp[DPC_STATUS];
    report.entry_mi = *mi;
    report.entry_pi = *pi;
    report.entry_si = *si;
    report.entry_ai = ai[3];
    report.entry_ai_len = ai[1];

    if (report.tv != TV_NTSC || (report.entry_sp & 0xd) != 1 || (report.entry_dp & 0x742) ||
        (report.entry_mi & 0x21) || (report.entry_pi & 3) || (report.entry_si & 3) ||
        report.entry_ai_len || (report.entry_ai & 0x80000000u)) {
        report.failed = BAD_SETUP;
    } else {
        C0_WRITE_STATUS(C0_STATUS() & ~1u);
        const uint32_t hstart = vi[9];
        if (!quiet_ai()) {
            report.failed = BAD_SETUP;
        } else {
            vi[9] = 0;
            dp[DPC_STATUS] = 0x15;
            sync_bus();
            sweep();
        }
        vi[9] = hstart;
        sync_bus();
        }

    data_cache_hit_writeback(&report, sizeof report);
    report.ready = 1;
    data_cache_hit_writeback(&report, 16);
    accu_probe_capture(PROBE_ID, &report, sizeof report);
    accu_exact(result, report.failed, 0);
}
