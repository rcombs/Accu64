#include <libdragon.h>
#include <stdint.h>
#include <usb.h>

enum {
    MAGIC = 0x544c5431, TEXELS = 2048, SEEDS = 2, MODES = 7, SOURCE_WORDS = 1024, GUARDS = 32,
    WAIT_LIMIT = 3750000, CLAIM_LIMIT = 2000000, UPLOAD = 0, READBACK = 1, PHASES = 2,
};
enum { DPC_START, DPC_END, DPC_CURRENT, DPC_STATUS, DPC_CLOCK, DPC_BUFBUSY, DPC_PIPEBUSY, DPC_TMEM };
enum { BAD_START = 1, BAD_UPLOAD = 2, BAD_READBACK = 4, BAD_RDRAM = 8 };
static const uint32_t pending = 0x740u, mi_dp = 0x20u, mi_sp = 1u;
static const uint16_t prefill = 0x17de, guard = 0xdffe;

static volatile uint32_t *const dp = (void *)0xa4100000u, *const mi_mode = (void *)0xa4300000u;
static volatile const uint32_t *const mi = (void *)0xa4300008u, *const sp = (void *)0xa4040010u;
static volatile const uint32_t *const pi = (void *)0xa4600010u, *const si = (void *)0xa4800018u;
static volatile uint32_t *const vi = (void *)0xa4400000u, *const ai = (void *)0xa4500000u;

static _Alignas(64) uint16_t primer[TEXELS], source[SOURCE_WORDS + 2 * GUARDS];
static _Alignas(64) uint16_t frame[TEXELS + 2 * GUARDS];
static _Alignas(64) uint32_t upload[32], copy[20];

struct control {
    unsigned bits, t, tmem;
};

static const struct control controls[MODES] = {
    {0, 0, 0}, {16, 0, 0}, {8, 0, 0},
    {16, 1, 8}, {8, 1, 8}, {4, 0, 0}, {4, 1, 8},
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
};

static _Alignas(16) struct {
    uint32_t magic, version, ready, failed, completed, tv, source, primer, frame,
             upload, copy, entry_sp, entry_dp, entry_mi, entry_pi, entry_si, entry_ai,
             entry_ai_len, vi_control, timeout;
    struct trial trial[MODES][SEEDS];
} report;
_Static_assert(sizeof(struct phase) == 68 && sizeof(struct trial) == 4264, "Row layout");
_Static_assert(sizeof report == 59776, "USB packet layout");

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

static void prepare_trial(const struct control *config, unsigned seed)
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
    };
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
           p->settled.current == end && !(p->settled.status & pending) &&
           (p->settled.mi & mi_dp) && !(p->acknowledge & mi_dp);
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

int main(void)
{
    report.magic = MAGIC;
    report.version = 1;
    report.tv = get_tv_type();
    report.source = bus(source + GUARDS);
    report.primer = bus(primer);
    report.frame = bus(frame + GUARDS);
    report.upload = bus(upload);
    report.copy = bus(copy);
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
        disable_interrupts();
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
                    prepare_trial(config, seed);
                    if (!submit(&r->phase[UPLOAD], upload, 24))
                        r->failure |= BAD_UPLOAD;
                    else if (!submit(&r->phase[READBACK], copy, 18))
                        r->failure |= BAD_READBACK;
                    read_pixels(r);
                    report.failed |= r->failure;
                    ++report.completed;
                }
            }
        }
        vi[0] = saved_vi;
        sync_bus();
        enable_interrupts();
    }
    data_cache_hit_writeback(&report, sizeof report);
    report.ready = 1;
    data_cache_hit_writeback(&report, 16);
    if (usb_initialize())
        usb_write(DATATYPE_RAWBINARY, &report, sizeof report);
    for (;;) {}
}
