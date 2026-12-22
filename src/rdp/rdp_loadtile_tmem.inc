#define FIXTURE_BUFFER(name) ACCU_PROBE_BUFFER(name)
#define FIXTURE_CLEAR(name) ACCU_PROBE_CLEAR_BUFFERS(name)

#include "probe_devices.h"
#include "probe_capture.h"
#include "rdram_fixtures.h"

#include <rdk.h>
#include <stdint.h>

enum {
    MAGIC = 0x544c5431, TEXELS = 2048, SEEDS = 2, SOURCE_WORDS = 1024, GUARDS = 32,
    WAIT_LIMIT = 3750000, CLAIM_LIMIT = 2000000, UPLOAD = 0, READBACK = 1,
};
#ifdef ACCU64_LOADTILE_REVERSED_T
enum { VERSION = 2, MODES = 3, PHASES = 3, PRIME = 2, STAMP_SIDE = 8,
       UPLOAD_WORDS = 28, TRIAL_BYTES = 4352, PACKET_BYTES = 26200 };
#else
enum { VERSION = 1, MODES = 7, PHASES = 2, UPLOAD_WORDS = 24,
       TRIAL_BYTES = 4264, PACKET_BYTES = 59776 };
#endif
enum { DPC_START, DPC_END, DPC_CURRENT, DPC_STATUS, DPC_CLOCK, DPC_BUFBUSY, DPC_PIPEBUSY, DPC_TMEM };
enum {
    BAD_START = 1, BAD_UPLOAD = 2, BAD_READBACK = 4, BAD_RDRAM = 8,
    BAD_MARKER = 16, BAD_PRIME = 32, BAD_TMEM = 64,
};
static const uint32_t pending = 0x740u, mi_dp = 0x20u, mi_sp = 1u;
static const uint16_t prefill = 0x17de, guard = 0xdffe;

static volatile uint32_t *const dp = (void *)0xa4100000u, *const mi_mode = (void *)0xa4300000u;
static volatile const uint32_t *const mi = (void *)0xa4300008u, *const sp = (void *)0xa4040010u;
static volatile const uint32_t *const pi = (void *)0xa4600010u, *const si = (void *)0xa4800018u;
static volatile uint32_t *const vi = (void *)0xa4400000u, *const ai = (void *)0xa4500000u;

static _Alignas(64) uint16_t primer[TEXELS], source[SOURCE_WORDS + 2 * GUARDS] FIXTURE_BUFFER(PROBE_WORKSPACE);
static _Alignas(64) uint16_t frame[TEXELS + 2 * GUARDS] FIXTURE_BUFFER(PROBE_WORKSPACE);
static _Alignas(64) uint32_t upload[32], copy[20] FIXTURE_BUFFER(PROBE_WORKSPACE);
#ifdef ACCU64_LOADTILE_REVERSED_T
static _Alignas(64) uint32_t prime[16] FIXTURE_BUFFER(PROBE_WORKSPACE);
static _Alignas(64) uint16_t marker_surface[STAMP_SIDE * STAMP_SIDE + 2 * GUARDS] FIXTURE_BUFFER(PROBE_WORKSPACE);
static const uint16_t marker_color = 0x003f;
#endif

struct control {
    unsigned bits, t, tmem;
};

static const struct control controls[MODES] = {
#ifdef ACCU64_LOADTILE_REVERSED_T
    {0, 0, 0x2f}, {16, 0, 0}, {4, 0, 0x2f},
#else
    {0, 0, 0}, {16, 0, 0}, {8, 0, 0},
    {16, 1, 8}, {8, 1, 8}, {4, 0, 0}, {4, 1, 8},
#endif
};

struct dpc_state {
    uint32_t start, end, current, status, mi, clock, buffer_busy, pipe_busy, tmem;
};

struct phase {
    uint32_t origin, offer_lo, offer_hi, fetch_lo, fetch_hi, dp_lo, dp_hi, acknowledge;
    struct dpc_state settled;
};

struct trial {
    uint32_t mode, seed, bits, t, tmem, failure, output_guards, source_mismatches;
    struct phase phase[PHASES];
    uint16_t pixels[TEXELS];
#ifdef ACCU64_LOADTILE_REVERSED_T
    uint32_t load_w0, load_w1, marker_errors, marker_guards, marker;
#endif
};

struct rdp_loadtile_tmem_report {
    uint32_t magic, version, ready, failed, completed, tv, source, primer, frame,
             upload, copy, entry_sp, entry_dp, entry_mi, entry_pi, entry_si, entry_ai,
             entry_ai_len, vi_control, timeout;
#ifdef ACCU64_LOADTILE_REVERSED_T
    uint32_t prime, marker_surface;
#endif
    struct trial trial[MODES][SEEDS];
};
#define report (*(struct rdp_loadtile_tmem_report *)ACCU_SCRATCH(probe_packet))
_Static_assert(sizeof report <= ACCU_probe_packet_BYTES, "Probe packet scratch capacity");
_Static_assert(sizeof(struct phase) == 68 && sizeof(struct trial) == TRIAL_BYTES, "Row layout");
_Static_assert(sizeof report == PACKET_BYTES, "USB packet layout");

static uint32_t bus(const void *p)
{
    return PhysicalAddr(p);
}

static void sync_bus(void)
{
    __asm__ volatile("sync" ::: "memory");
}

static uint16_t tag(unsigned seed, unsigned i)
{
    return seed ? (0x6001u | (((i * 621u + 143u) & 2047u) << 1)) : (0x2001u | (i << 1));
}

static uint16_t source_word(unsigned i)
{
    return 0xa001u | (((i * 293u + 17u) & 2047u) << 1);
}

static void prepare_source(void)
{
    for (unsigned i = 0; i < GUARDS; ++i) {
        source[i] = guard;
        source[GUARDS + SOURCE_WORDS + i] = guard;
    }
    for (unsigned i = 0; i < SOURCE_WORDS; ++i)
        source[GUARDS + i] = source_word(i);
    data_cache_hit_writeback(source, sizeof source);
}

#ifdef ACCU64_LOADTILE_REVERSED_T
static void prepare_probe(struct trial *r, const struct control *config)
{
    /* Use the requested YUV4 source and tile descriptor in the matched
       NOP and reversed-T arms. The source and marker buffers are ours. */
    const bool legal = config->bits == 16;
    r->load_w0 = legal ? 0xf4000000 : config->bits ? 0x34353637 : 0;
    r->load_w1 = legal ? 0x0000c00c : config->bits ? 0x38394142 : 0;
    const uint32_t commands[] = {
        0xe7000000, 0,
        0xef000000, 0,
        legal ? 0xfd10003f : 0xfd20030a, bus(source + GUARDS),
        legal ? 0xf5100200 : 0xf578202f, legal ? 0 : 0x00253578,
        0xf2000000, legal ? 0 : 0x0003c03c,
        0xe6000000, 0,
        r->load_w0, r->load_w1,
        0xe7000000, 0,
        0xff100007, bus(marker_surface + GUARDS),
        0xed000000, 0x00020020,
        0xef300000, 0,
        0xf7000000, ((uint32_t)marker_color << 16) | marker_color,
        0xf6014014, 0x00008008,
        0xe9000000, 0,
    };
    _Static_assert(sizeof commands == UPLOAD_WORDS * 4, "Probe END");

    memcpy(upload, commands, sizeof commands);

    volatile uint16_t *const f = UncachedAddr(marker_surface);
    for (unsigned i = 0; i < STAMP_SIDE * STAMP_SIDE + 2 * GUARDS; ++i)
        f[i] = i >= GUARDS && i < GUARDS + STAMP_SIDE * STAMP_SIDE ? prefill : guard;
}

static void read_marker(struct trial *r)
{
    const volatile uint16_t *const f = UncachedAddr(marker_surface);
    r->marker = f[GUARDS + 3 * STAMP_SIDE + 3];
    for (unsigned y = 0; y < STAMP_SIDE; ++y)
        for (unsigned x = 0; x < STAMP_SIDE; ++x) {
            const bool painted = x >= 2 && x <= 5 && y >= 2 && y <= 5;
            r->marker_errors += f[GUARDS + y * STAMP_SIDE + x] != (painted ? marker_color : prefill);
        }

    for (unsigned i = 0; i < GUARDS; ++i) {
        r->marker_guards += f[i] != guard;
        r->marker_guards += f[GUARDS + STAMP_SIDE * STAMP_SIDE + i] != guard;
    }
}
#endif

static void prepare_trial(const struct control *config, unsigned seed
#ifdef ACCU64_LOADTILE_REVERSED_T
                          , struct trial *r
#endif
)
{
    for (unsigned i = 0; i < TEXELS; ++i)
        primer[i] = tag(seed, i);
    data_cache_hit_writeback(primer, sizeof primer);

    volatile uint16_t *const f = UncachedAddr(frame);
    for (unsigned i = 0; i < GUARDS; ++i) {
        f[i] = guard;
        f[GUARDS + TEXELS + i] = guard;
    }
    for (unsigned i = 0; i < TEXELS; ++i)
        f[GUARDS + i] = prefill;

    /* Write all 4 KiB, using the same RGBA16 row packing as readback. */
    const uint32_t seed_commands[] = {
        0xe7000000, 0,
        0xef000000, 0,
        0xfd10001f, bus(primer),
        0xf5101000, 7u << 24, /* Tile 7, eight qwords per row. */
        0xe6000000, 0,
        0xf4000000, (7u << 24) | (31u * 4u << 12) | (63u * 4u),
#ifdef ACCU64_LOADTILE_REVERSED_T
        0xe9000000, 0,
#endif
    };
#ifdef ACCU64_LOADTILE_REVERSED_T
    memcpy(prime, seed_commands, sizeof seed_commands);
    data_cache_hit_writeback(prime, sizeof prime);
    prepare_probe(r, config);
#else
    memcpy(upload, seed_commands, sizeof seed_commands);

    /* All probe arms use the same bytes in RDRAM, width 64, and tile
     * pitch one. The shifted arm loads T=1..4 at TMEM qword 8. */
    const unsigned size = config->bits == 16 ? 2 : config->bits == 8 ? 1 : 0;
    const uint32_t probe[] = {
        0xe7000000, 0,
        0xfd00003fu | (size << 19), bus(source + GUARDS),
        0xf5000200u | (size << 19) | config->tmem, 0,
        0xe6000000, 0,
        0xf4000000u | (config->t * 4), (3u * 4u << 12) | ((config->t + 3) * 4u),
    };
    if (config->bits)
        memcpy(upload + 12, probe, sizeof probe);
    else
        memset(upload + 12, 0, sizeof probe);
    upload[22] = 0xe9000000;
    upload[23] = 0;
#endif
    data_cache_hit_writeback(upload, sizeof upload);

    const uint32_t readback_commands[] = {
        0xe7000000, 0,
        0xf5101000, 0, /* RGBA16 tile 0, TMEM 0, eight qwords per row. */
        0xf2000000, 0x0007c0fc,
        0xff10001f, bus(frame + GUARDS),
        0xed000000, 0x00080100,
        0xef200000, 0, /* COPY cycle. */
        0xe407c0fc, 0, 0, 0x10000400, /* 32 x 64, one texel per destination pixel. */
        0xe9000000, 0,
    };
    memcpy(copy, readback_commands, sizeof readback_commands);
    data_cache_hit_writeback(copy, sizeof copy);
    sync_bus();
}

static struct dpc_state state(void)
{
    return (struct dpc_state){
        dp[DPC_START], dp[DPC_END], dp[DPC_CURRENT], dp[DPC_STATUS], *mi,
        dp[DPC_CLOCK], dp[DPC_BUFBUSY], dp[DPC_PIPEBUSY], dp[DPC_TMEM],
    };
}

static bool submit(struct phase *p, const uint32_t *list, unsigned words)
{
    const uint32_t start = bus(list), end = start + words * 4;
    p->origin = TICKS_READ();
    dp[DPC_START] = start;
    sync_bus();
    p->offer_lo = TICKS_READ() - p->origin;
    dp[DPC_END] = end;
    sync_bus();
    p->offer_hi = TICKS_READ() - p->origin;

    do {
        if (!p->fetch_hi) {
            const uint32_t before = TICKS_READ() - p->origin;
            if (dp[DPC_CURRENT] == end)
                p->fetch_hi = TICKS_READ() - p->origin;
            else
                p->fetch_lo = before;
        }
        if (!p->dp_hi) {
            const uint32_t before = TICKS_READ() - p->origin;
            if (*mi & mi_dp)
                p->dp_hi = TICKS_READ() - p->origin;
            else
                p->dp_lo = before;
        }

        if (p->fetch_hi && p->dp_hi)
            break;
    } while (TICKS_READ() - p->origin < WAIT_LIMIT);

    p->settled = state();
    *mi_mode = 0x800;
    sync_bus();
    p->acknowledge = *mi;
    return p->fetch_hi && p->dp_hi && p->settled.start == start && p->settled.end == end &&
           p->settled.current == end && !(p->settled.status & (pending | 2u)) &&
           (p->settled.mi & mi_dp) && !(p->acknowledge & mi_dp);
}

static uint16_t expected_pixel(const struct trial *r, unsigned i)
{
#ifdef ACCU64_LOADTILE_REVERSED_T
    if (r->bits == 4)
        return tag(r->seed, i); /* The reversed-T load leaves the primer intact. */
#endif
    const unsigned relative = i - 4 * r->tmem;
    if (r->bits && relative < 16) {
        const unsigned t = r->t + relative / 4;
        const unsigned stride = r->bits == 16 ? 64 : 32;
        return source_word(t * stride + ((relative % 4) ^ (2 * (t & 1))));
    }
#ifndef ACCU64_LOADTILE_REVERSED_T
    if (r->bits == 4 && relative >= 16 && relative < 28) {
        /* Three extra qwords rotate the last nominal qword by 1, 2 and 3 bytes. */
        const unsigned t = r->t + 3, swap = 2 * (t & 1);
        const unsigned byte = (2 * (relative % 4) + relative / 4 - 3) % 8;
        const uint16_t first = source_word(t * 32 + ((byte / 2) ^ swap));
        if (!(byte & 1))
            return first;
        const uint16_t next = source_word(t * 32 + ((((byte + 1) % 8) / 2) ^ swap));
        return (uint16_t)((first << 8) | (next >> 8));
    }
#endif
    return tag(r->seed, i);
}

static void read_pixels(struct trial *r)
{
    volatile const uint16_t *const f = UncachedAddr(frame), *const s = UncachedAddr(source);
    for (unsigned i = 0; i < TEXELS; ++i)
        r->pixels[i] = f[GUARDS + i];
    for (unsigned i = 0; i < GUARDS; ++i) {
        r->output_guards += f[i] != guard;
        r->output_guards += f[GUARDS + TEXELS + i] != guard;
        r->source_mismatches += s[i] != guard;
        r->source_mismatches += s[GUARDS + SOURCE_WORDS + i] != guard;
    }

    for (unsigned i = 0; i < SOURCE_WORDS; ++i)
        r->source_mismatches += s[GUARDS + i] != source_word(i);
    if (r->output_guards || r->source_mismatches)
        r->failure |= BAD_RDRAM;
}

/* Use the rendered pixels to read out what reached texture memory. Completing
 * LoadTile alone does not prove the texels landed at the intended addresses. */
static void score_pixels(void)
{
    for (unsigned index = 0; index < report.completed; ++index) {
        struct trial *const r = &report.trial[index / SEEDS][index % SEEDS];
        if (r->failure & (BAD_PRIME | BAD_UPLOAD | BAD_READBACK))
            continue;
        for (unsigned i = 0; i < TEXELS; ++i)
            if (r->pixels[i] != expected_pixel(r, i)) {
                r->failure |= BAD_TMEM;
                report.failed |= BAD_TMEM;
                break;
            }
    }
}

static bool quiet_ai(void)
{
    ai[2] = 1;
    const uint32_t begin = TICKS_READ();
    while (ai[1] || (ai[3] & 0xc0000000u))
        if (TICKS_READ() - begin >= CLAIM_LIMIT)
            return false;
    ai[3] = 0;
    ai[2] = 0;
    return true;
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
    report.version = VERSION;
    report.tv = get_tv_type();
    report.source = bus(source + GUARDS);
    report.primer = bus(primer);
    report.frame = bus(frame + GUARDS);
    report.upload = bus(upload);
    report.copy = bus(copy);
#ifdef ACCU64_LOADTILE_REVERSED_T
    report.prime = bus(prime);
    report.marker_surface = bus(marker_surface + GUARDS);
#endif
    report.entry_sp = *sp;
    report.entry_dp = dp[DPC_STATUS];
    report.entry_mi = *mi;
    report.entry_pi = *pi;
    report.entry_si = *si;
    report.entry_ai = ai[3];
    report.entry_ai_len = ai[1];
    report.timeout = WAIT_LIMIT;

    if (report.tv != TV_NTSC || (report.entry_sp & 0xd) != 1 || (report.entry_dp & pending) ||
        (report.entry_mi & (mi_sp | mi_dp)) || (report.entry_pi & 3) || (report.entry_si & 3) ||
        report.entry_ai_len || (report.entry_ai & 0x80000000u)) {
        report.failed = BAD_START;
    } else {
        C0_WRITE_STATUS(C0_STATUS() & ~1u);
        const uint32_t saved_vi = vi[0];
        if (!quiet_ai()) {
            report.failed = BAD_START;
        } else {
            vi[0] = 0;
            dp[DPC_STATUS] = 0x15;
            sync_bus();
            report.vi_control = vi[0];
            prepare_source();
            for (unsigned mode = 0; mode < MODES && !report.failed; ++mode) {
                const struct control *const config = &controls[mode];
                for (unsigned seed = 0; seed < SEEDS && !report.failed; ++seed) {
                    struct trial *const r = &report.trial[mode][seed];
                    r->mode = mode;
                    r->seed = seed;
                    r->bits = config->bits;
                    r->t = config->t;
                    r->tmem = config->tmem;
#ifdef ACCU64_LOADTILE_REVERSED_T
                    prepare_trial(config, seed, r);
                    if (!submit(&r->phase[PRIME], prime, 14))
                        r->failure |= BAD_PRIME;
                    else {
                        if (!submit(&r->phase[UPLOAD], upload, UPLOAD_WORDS))
                            r->failure |= BAD_UPLOAD;
                        read_marker(r);
                        if (r->marker_errors || r->marker_guards)
                            r->failure |= BAD_MARKER;
                        if (!(r->failure & BAD_UPLOAD) && !submit(&r->phase[READBACK], copy, 18))
                            r->failure |= BAD_READBACK;
                    }
#else
                    prepare_trial(config, seed);
                    if (!submit(&r->phase[UPLOAD], upload, UPLOAD_WORDS))
                        r->failure |= BAD_UPLOAD;
                    else if (!submit(&r->phase[READBACK], copy, 18))
                        r->failure |= BAD_READBACK;
#endif
                    read_pixels(r);
                    report.failed |= r->failure;
                    ++report.completed;
                }
            }
        }
        vi[0] = saved_vi;
        sync_bus();
        }
    score_pixels();

    data_cache_hit_writeback(&report, sizeof report);
    report.ready = 1;
    data_cache_hit_writeback(&report, 16);
    accu_probe_capture(PROBE_ID, &report, sizeof report);
    accu_exact(result, report.failed, 0);
}
