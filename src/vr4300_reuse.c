#include "vr4300_reuse.h"

#include <inttypes.h>
#include <libdragon.h>

enum {
    LINE = 16, CACHE_BYTES = 8192, DISTANT = 65536,
    SLOT_OFFSET = 0x110, REPEATS = 4, BIAS = 1 << 24,
};
enum { TWO_LINE, LOCAL, FAR };
static const uint32_t initial[] = {0x14352ac7u, 0x9a3146d2u};
static uint32_t reuse_ram[(DISTANT + CACHE_BYTES + SLOT_OFFSET + 2 * LINE) / 4]
    __attribute__((aligned(CACHE_BYTES)));
static volatile uint32_t *const reuse_vi = (void *)0xa4400000;
static volatile uint32_t *const reuse_sp = (void *)0xa4040010;
static volatile uint32_t *const reuse_dpc = (void *)0xa410000c;
static volatile uint32_t *const reuse_ai = (void *)0xa4500004;
static volatile uint32_t *const reuse_pi = (void *)0xa4600010;
static volatile uint32_t *const reuse_si = (void *)0xa4800018;
static uint32_t saved_vi;

struct reuse_sample {
    uint32_t count, observed[4], backing[2], after_flush[2];
};

_Static_assert(offsetof(struct reuse_sample, backing) == 20 &&
               offsetof(struct reuse_sample, after_flush) == 28, "Reuse assembly record");

struct reuse_arm {
    unsigned geometry, shift;
};

struct reuse_trace {
    unsigned count;
    uint32_t address[2][4];
    struct reuse_sample samples[REPEATS][2];
};

static struct reuse_trace traces[REUSE_LAST - REUSE_FIRST + 1] __attribute__((aligned(16)));

extern void accu_reuse_clean(uint32_t *, volatile struct reuse_sample *);
extern void accu_reuse_dirty(uint32_t *, volatile struct reuse_sample *);

static void restore_vi(void)
{
    *reuse_vi = saved_vi;
}

static void write_word(uint32_t *address, uint32_t value)
{
    volatile uint32_t *ram = UncachedAddr(address);
    *ram = value;
}

static uint32_t read_word(const uint32_t *address)
{
    volatile const uint32_t *ram = UncachedAddr(address);
    return *ram;
}

static void flush_lines(uint32_t *const addr[4])
{
    for (unsigned i = 0; i < 4; ++i)
        data_cache_hit_writeback_invalidate((void *)((uintptr_t)addr[i] & ~(LINE - 1u)), LINE);
}

static uint32_t sample(struct reuse_arm arm, bool dirty, volatile struct reuse_sample *out,
                       volatile uint32_t address[4])
{
    uint32_t *const slot = reuse_ram + SLOT_OFFSET / 4;
    uint32_t *const other = slot + CACHE_BYTES / 4;
    uint32_t *const a = slot + arm.shift / 4;
    unsigned third_offset = arm.geometry == FAR ? DISTANT : 0;
    uint32_t *const c = arm.geometry == TWO_LINE ? a + 1 : slot - LINE / 4 + third_offset / 4;
    uint32_t *const d = arm.geometry == TWO_LINE ? other + 1 : other - LINE / 4 + third_offset / 4;
    uint32_t *const nodes[] = {a, c, other, d};

    flush_lines(nodes);
    for (unsigned i = 0; i < 4; ++i) {
        address[i] = (uintptr_t)nodes[i];
        write_word(nodes[i], (uintptr_t)nodes[(i + 1) & 3]);
    }
    write_word(a + 2, initial[0]);
    write_word(other + 2, initial[1]);
    __asm__ volatile("sync" ::: "memory");
    if (dirty)
        accu_reuse_dirty(a, out);
    else
        accu_reuse_clean(a, out);

    flush_lines(nodes);
    out->after_flush[0] = read_word(a + 2);
    out->after_flush[1] = read_word(other + 2);
    uint32_t failed = 0;
    for (unsigned i = 0; i < 4; ++i) {
        failed |= (uint32_t)(out->observed[i] != (uintptr_t)nodes[i]) << i;
        failed |= (uint32_t)(read_word(nodes[i]) != (uintptr_t)nodes[(i + 1) & 3]) << 4;
    }
    uint32_t backing_a = dirty && !arm.shift ? 1 : initial[0];
    /* The penultimate B stamp is visible here on the N64. The final B
     * stamp becomes visible after the explicit flush. */
    uint32_t backing_b = dirty && !arm.shift ? 0x8002 : initial[1];
    failed |= (uint32_t)(out->backing[0] != backing_a || out->backing[1] != backing_b) << 5;
    failed |= (uint32_t)(out->after_flush[0] != (dirty ? 1u : initial[0]) ||
                         out->after_flush[1] != (dirty ? 0x8001u : initial[1])) << 6;
    failed |= (uint32_t)(!out->count || out->count >= BIAS) << 7;
    return failed;
}

static void reuse_case(struct accu_result *result, unsigned index)
{
    const bool locality = index >= 6;
    const bool dirty = locality ? index == 7 : index >= 3;
    const unsigned geometry = TWO_LINE + index % 3;
    const struct reuse_arm arms[] = {
        {locality ? LOCAL : geometry, locality ? 0 : LINE},
        {locality ? FAR : geometry, 0},
    };
    volatile struct reuse_trace *const trace = UncachedAddr(&traces[index]);
    data_cache_hit_writeback_invalidate(&traces[index], sizeof traces[index]);
    trace->count = 0;

    uint32_t sr;
    __asm__ volatile("mfc0 %0,$12" : "=r"(sr));
    __asm__ volatile("mtc0 %0,$12; nop; nop; nop" :: "r"(sr & ~1u) : "memory");
    if ((*reuse_sp & 0xfu) != 1 || (*reuse_dpc & 0x740u) ||
        *reuse_ai || (*reuse_pi & 3u) || (*reuse_si & 3u)) {
        accu_skip(result, 1);
        return;
    }
    saved_vi = *reuse_vi;
    accu_on_cleanup(restore_vi);
    *reuse_vi = 0;
    __asm__ volatile("sync" ::: "memory");

    uint32_t paired[REPEATS], failed = 0;
    for (unsigned n = 0; n < REPEATS; ++n) {
        for (unsigned i = 0; i < 2; ++i) {
            unsigned arm = i ^ (n & 1);
            failed |= sample(arms[arm], dirty, &trace->samples[n][arm],
                             trace->address[arm]) << (arm * 8);
        }
        trace->count = n + 1;
        paired[n] = BIAS + trace->samples[n][1].count - trace->samples[n][0].count;
    }
    if (failed)
        accu_exact(result, failed, 0);
    else {
        /* TAS-Mini paired centers, in Count before scaling. */
        static const int32_t center[] = {
            172032, 142848, 173888, 238432, 279744, 279744, 31040, 0,
        };
        int32_t margin = index == 7 ? 128 : 256;
        accu_timing(result, accu_twice_median(paired, REPEATS) - BIAS * 2,
                    2 * (center[index] - margin), 2 * (center[index] + margin));
    }
}

void accu_reuse_emit(unsigned id, struct text_chunk *chunk, reuse_text_line emit)
{
    if (id < REUSE_FIRST || id > REUSE_LAST)
        return;
    volatile const struct reuse_trace *const trace = UncachedAddr(&traces[id - REUSE_FIRST]);
    if (!trace->count)
        return;
    for (unsigned arm = 0; arm < 2; ++arm) {
        volatile const uint32_t *a = trace->address[arm];
        emit(chunk, "ACCU64/1 REUSEADDR %u %u %08" PRIx32 " %08" PRIx32 " %08" PRIx32
                    " %08" PRIx32 "\n", id, arm, a[0], a[1], a[2], a[3]);
    }
    for (unsigned n = 0; n < trace->count; ++n) {
        for (unsigned arm = 0; arm < 2; ++arm) {
            volatile const struct reuse_sample *s = &trace->samples[n][arm];
            emit(chunk, "ACCU64/1 REUSEROW %u %u %u %" PRIu32
                        " %08" PRIx32 " %08" PRIx32 " %08" PRIx32 " %08" PRIx32
                        " %08" PRIx32 " %08" PRIx32 " %08" PRIx32 " %08" PRIx32 "\n",
                 id, n, arm, s->count, s->observed[0], s->observed[1], s->observed[2], s->observed[3],
                 s->backing[0], s->backing[1], s->after_flush[0], s->after_flush[1]);
        }
        emit(chunk, "ACCU64/1 REUSEDELTA %u %u %+" PRId32 "\n", id, n,
             (int32_t)trace->samples[n][1].count - (int32_t)trace->samples[n][0].count);
    }
}

#define REUSE_CASES(X) \
    X(0, "clean.pair") X(1, "clean.local") X(2, "clean.distant") \
    X(3, "dirty.pair") X(4, "dirty.local") X(5, "dirty.distant") \
    X(6, "clean.distance") X(7, "dirty.distance")
#define DEFINE(n, name) static void reuse_##n(struct accu_result *r) { reuse_case(r, n); }
REUSE_CASES(DEFINE)
#undef DEFINE

const struct accu_test accu_reuse_tests[] = {
#define REGISTER(n, name) {REUSE_FIRST + n, "dcache.reuse." name, reuse_##n},
    REUSE_CASES(REGISTER)
#undef REGISTER
    {0},
};
