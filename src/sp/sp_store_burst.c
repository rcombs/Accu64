#include "memory/memory_map.h"
#include "probe_capture.h"
#include "probe_devices.h"
#include "rdram_fixtures.h"
#include "scratch_code.h"
#include "sp_store_burst_layout.h"

#include <rdk.h>

#define BURST_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.3.sp_store_burst")))
#define BURST_DATA __attribute__((section(".rodata.accu64.after_scopes.final.3.sp_store_burst")))

enum {
    MAGIC = 0x53574231, VISITS = 4, DATA_OFFSET = 0xa00, MAX_WRITES = 32,
    STORE = 1, SEQUENTIAL = 2, IMEM = 4, READ = 8, GAP = 16, VARIANTS = 8,
    BAD_SETUP = 1, BAD_DEVICE = 2, BAD_DATA = 4, BAD_CODE = 8, BAD_APERTURE = 16,
    BAD_TIMING = 32,
};
#define GUARD UINT32_C(0xb19c724d)
#define DATA_TAG UINT32_C(0x9d0130a7)

static const uint8_t lengths[] BURST_DATA = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 16, 32};
static const uint8_t read_lengths[] BURST_DATA = {1, 5, 6, 8, 10, 32};
static const uint8_t gaps[] BURST_DATA = {0, 2, 4, 8, ACCU_SP_STORE_BURST_MAX_GAP};
enum {
    DENSE_CASES = sizeof lengths, READ_CASES = sizeof read_lengths,
    GAP_CASES = 6 * sizeof gaps, ARMS = VARIANTS * (DENSE_CASES + READ_CASES + GAP_CASES),
};

extern const uint32_t accu_sp_store_burst_image[], accu_sp_store_burst_dense_sw[];
extern const uint32_t accu_sp_store_burst_lw[], accu_sp_store_burst_prefix_sw[];
extern const uint32_t accu_sp_store_burst_jump[], accu_sp_store_burst_gap_end[];
extern const uint32_t accu_sp_store_burst_last_sw[];

struct plan { uintptr_t address; uint32_t trips, stride, gap, last; };
struct observation { uint32_t early, start, issue, read, synced, tail, gap_start, gap_end, value; };
typedef void burst_runner(const struct plan *, struct observation *, uintptr_t);

struct device_state {
    uint32_t sp, full, busy, pc, mi, dp_start, dp_end, dp_current, dp_status;
    uint32_t vi_control, beam, h_start, v_start, ai_control, ai_len, ai_status, pi, si, refresh, cp0;
};
struct row {
    uint32_t sequence, flags, address, writes, gap;
    struct observation stamp;
    uint32_t sp_before, sp_after, first, last, low_guard, high_guard, bad_words;
};
struct burst_report {
    uint32_t magic, version, ready, failed, complete, tv, code, image_bytes, visits, arms;
    struct device_state before, after;
    struct row rows[VISITS][ARMS];
};
#define report (*(struct burst_report *)ACCU_SCRATCH(probe_packet))
_Static_assert(sizeof(struct observation) == 36 && sizeof(struct plan) == 20 &&
               sizeof(struct row) == 84 && offsetof(struct burst_report, rows) == 200 &&
               sizeof report <= ACCU_probe_packet_BYTES, "SP word burst packet layout");
ACCU_SCRATCH_CHECK(sp_store_burst_code, ACCU_SP_STORE_BURST_CODE_BYTES, 32);
ACCU_SCRATCH_BEFORE(sp_store_burst_code, probe_packet);

static volatile const uint32_t *const sp = (void *)0xa4040000u;

BURST_CODE static struct device_state snapshot(void)
{
    volatile const uint32_t *const dp = (void *)0xa4100000u, *const vi = (void *)0xa4400000u;
    volatile const uint32_t *const ai = (void *)0xa4500000u;
    return (struct device_state){sp[4], sp[5], sp[6], *(volatile uint32_t *)0xa4080000u,
        *(volatile uint32_t *)0xa4300008u, dp[0], dp[1], dp[2], dp[3],
        vi[0], vi[4], vi[9], vi[10], ai[2], ai[1], ai[3],
        *(volatile uint32_t *)0xa4600010u, *(volatile uint32_t *)0xa4800018u,
        *(volatile uint32_t *)0xa4700010u, C0_STATUS()};
}

static inline __attribute__((always_inline)) bool halted(uint32_t status)
{
    return (status & 0xd) == 1;
}

static inline __attribute__((always_inline)) bool quiet(const struct device_state *s)
{
    return halted(s->sp) && !s->full && !s->busy && !(s->mi & 0x37) &&
           !(s->dp_status & 0x742) && !(s->cp0 & 1) && !(s->vi_control & 3) &&
           !s->h_start && s->v_start == 0x03ff0000 && !(s->ai_control & 1) &&
           !s->ai_len && !(s->ai_status & 0xc0000000u) && !((s->pi | s->si) & 3);
}

BURST_CODE static void install(uint32_t *image, unsigned flags, unsigned gap)
{
    memcpy(image, accu_sp_store_burst_image, ACCU_SP_STORE_BURST_CODE_BYTES);
    if (!(flags & STORE)) {
        image[accu_sp_store_burst_dense_sw - accu_sp_store_burst_image] = 0;
        image[accu_sp_store_burst_prefix_sw - accu_sp_store_burst_image] = 0;
        image[accu_sp_store_burst_last_sw - accu_sp_store_burst_image] = 0;
    }
    if (!(flags & READ))
        image[accu_sp_store_burst_lw - accu_sp_store_burst_image] = 0;
    const unsigned branch = accu_sp_store_burst_jump - accu_sp_store_burst_image;
    const unsigned target = accu_sp_store_burst_gap_end - accu_sp_store_burst_image - gap;
    image[branch] = (image[branch] & 0xffff0000u) | (target - branch - 1);
    accu_install_code(ACCU_SCRATCH(sp_store_burst_code), image, ACCU_SP_STORE_BURST_CODE_BYTES);
}

BURST_CODE static void measure(struct row *r)
{
    const unsigned flags = r->flags;
    const unsigned words = flags & SEQUENTIAL ? r->writes : 1;
    volatile uint32_t *const data = (void *)(uintptr_t)r->address;
    data[-1] = GUARD;
    for (unsigned i = 0; i <= MAX_WRITES; ++i)
        data[i] = (i == words || i == MAX_WRITES) ? GUARD : DATA_TAG ^ i;
    __asm__ volatile("sync" ::: "memory");

    uint32_t image[ACCU_SP_STORE_BURST_CODE_BYTES / sizeof(uint32_t)];
    install(image, flags, r->gap);
    const uintptr_t entry = (uintptr_t)ACCU_SCRATCH(sp_store_burst_code);
    const struct plan plan = {r->address, r->writes - !!(flags & GAP),
                              flags & SEQUENTIAL ? 4 : 0, !!(flags & GAP),
                              r->address + 4 * (words - 1)};
    r->sp_before = sp[4];
    ((burst_runner *)entry)(&plan, &r->stamp, entry);
    r->sp_after = sp[4];
    if (!halted(r->sp_before) || r->sp_before != r->sp_after)
        report.failed |= BAD_DEVICE;

    r->first = data[0];
    r->last = data[words - 1];
    r->low_guard = data[-1];
    r->high_guard = data[words];
    uint32_t mismatch = r->low_guard != GUARD;
    for (unsigned i = 0; i <= MAX_WRITES; ++i) {
        const uint32_t expected = i == words || i == MAX_WRITES ? GUARD :
                                  (flags & STORE) && i < words ? ACCU_SP_STORE_BURST_WORD : DATA_TAG ^ i;
        mismatch += data[i] != expected;
    }
    r->bad_words = mismatch;
    const uint32_t read_word = flags & STORE ? ACCU_SP_STORE_BURST_WORD : DATA_TAG ^ (words - 1);
    if (mismatch || r->stamp.value != ((flags & READ) ? read_word : 0))
        report.failed |= BAD_DATA;

    volatile const uint32_t *const code = UncachedAddr((const uint32_t *)entry);
    for (unsigned i = 0; i < sizeof image / sizeof *image; ++i)
        if (code[i] != image[i])
            report.failed |= BAD_CODE;

    const struct observation *const t = &r->stamp;
    const unsigned pre = t->start - t->early, tail = t->tail - t->synced;
    const unsigned gap_ticks = t->gap_end - t->gap_start;
    const unsigned gap_min = 1 + r->gap / 2;
    if (pre < 2 || pre > 3 || tail > 1 || t->issue == t->start ||
        t->issue - t->start >= 4096 || t->read - t->issue >= 4096 || t->synced - t->read >= 4096 ||
        ((flags & GAP) ? gap_ticks < gap_min || gap_ticks > gap_min + 1 : t->gap_start || t->gap_end))
        report.failed |= BAD_APERTURE;
    ++report.complete;
}

BURST_CODE static void run(void)
{
    for (unsigned visit = 0; visit < VISITS; ++visit)
        for (unsigned i = 0; i < ARMS; ++i) {
            const unsigned slot = visit & 1 ? ARMS - 1 - i : i;
            const unsigned profile = slot / VARIANTS;
            struct row *const r = &report.rows[visit][slot];
            r->sequence = visit * ARMS + i + 1;
            r->flags = slot % VARIANTS;
            r->address = 0xa4000000u + ((r->flags & IMEM) ? 0x1000 : 0) + DATA_OFFSET;
            if (profile < DENSE_CASES) {
                r->writes = lengths[profile];
            } else if (profile < DENSE_CASES + READ_CASES) {
                r->writes = read_lengths[profile - DENSE_CASES];
                r->flags |= READ;
            } else {
                const unsigned gap_profile = profile - DENSE_CASES - READ_CASES;
                r->writes = 4 + gap_profile / sizeof gaps;
                r->gap = gaps[gap_profile % sizeof gaps];
                r->flags |= GAP;
            }
            measure(r);
            if (report.failed & BAD_DEVICE)
                return;
        }
}

static inline __attribute__((always_inline)) int32_t sync_clocks(const struct observation *stamp)
{
    /* The opening taps are five CPU clocks apart. The final taps
       straddle one clock and expose the closing half of Count. */
    const unsigned start_half = 3 - (stamp->start - stamp->early);
    const unsigned end_half = stamp->tail - stamp->synced;
    return (int32_t)(2 * (stamp->synced - stamp->start) + end_half) - (int32_t)start_half;
}

BURST_CODE static bool timing_matches(void)
{
    /* Signed store-minus-sham CPU clocks through SYNC, with the two
       sampled Count halves removed. The aperture includes the loop's
       branch and delay slot, so its knee is specific to these visits. */
    static const int16_t bands[DENSE_CASES][2] BURST_DATA = {
        {-1, 1}, {-1, 1}, {-1, 1}, {-1, 1}, {-1, 1}, {-1, 1},
        {1, 5}, {7, 12}, {13, 18}, {19, 27}, {58, 66}, {161, 170},
    };
    for (unsigned visit = 0; visit < VISITS; ++visit)
        for (unsigned variant = 0; variant < VARIANTS; variant += 2) {
            const struct row *const rows = &report.rows[visit][variant];
            for (unsigned i = 0; i < DENSE_CASES; ++i) {
                const struct row *const pair = rows + i * VARIANTS;
                const int32_t delta = sync_clocks(&pair[1].stamp) - sync_clocks(&pair[0].stamp);
                if (!accu_timing_in_range(delta, bands[i][0], bands[i][1]))
                    return false;
            }
            const struct row *const first = &rows[DENSE_CASES * VARIANTS];
            const struct row *const last = first + (READ_CASES - 1) * VARIANTS;
            const int32_t read_first = (int32_t)(first[1].stamp.read - first[1].stamp.issue) -
                                       (int32_t)(first[0].stamp.read - first[0].stamp.issue);
            const int32_t read_last = (int32_t)(last[1].stamp.read - last[1].stamp.issue) -
                                      (int32_t)(last[0].stamp.read - last[0].stamp.issue);
            if (!accu_timing_at_least(2 * (int64_t)(read_last - read_first), 24))
                return false;

            const unsigned eight_writes = DENSE_CASES + READ_CASES + (8 - 4) * sizeof gaps;
            const struct row *const tight = &rows[eight_writes * VARIANTS];
            const struct row *const spaced = tight + (sizeof gaps - 1) * VARIANTS;
            const int32_t tight_excess = sync_clocks(&tight[1].stamp) - sync_clocks(&tight[0].stamp);
            const int32_t spaced_excess = sync_clocks(&spaced[1].stamp) - sync_clocks(&spaced[0].stamp);
            if (!accu_timing_at_least(tight_excess - spaced_excess, 2))
                return false;
        }
    return true;
}

BURST_CODE void accu_sp_store_burst(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_sp_video(result))
        return;
    memset(&report, 0, sizeof report);
    report.magic = MAGIC;
    report.version = 2;
    report.tv = get_tv_type();
    report.code = PhysicalAddr(ACCU_SCRATCH(sp_store_burst_code));
    report.image_bytes = ACCU_SP_STORE_BURST_CODE_BYTES;
    report.visits = VISITS;
    report.arms = ARMS;
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    if (!accu_probe_quiet_ntsc_video()) {
        report.failed |= BAD_SETUP;
    } else {
        report.before = snapshot();
        if (quiet(&report.before))
            run();
        else
            report.failed |= BAD_DEVICE;
        report.after = snapshot();
        if (!quiet(&report.after) || report.before.sp != report.after.sp ||
            report.before.pc != report.after.pc || report.before.dp_start != report.after.dp_start ||
            report.before.dp_end != report.after.dp_end || report.before.dp_current != report.after.dp_current ||
            (report.before.refresh ^ report.after.refresh) & ~0x10000u)
            report.failed |= BAD_DEVICE;
    }
    if ((!report.failed && !timing_matches()))
        report.failed |= BAD_TIMING;
    report.ready = 1;
    data_cache_hit_writeback(&report, sizeof report);
    accu_probe_capture(ACCU_SP_CPU_ISSUER, &report, sizeof report);
    accu_exact_scored(result, report.failed, BAD_TIMING);
}
