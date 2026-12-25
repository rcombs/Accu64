#include "icache_index_timing_layout.h"
#include "icache_bank_gate.inc"
#include "probe_capture.h"
#include "probe_devices.h"
#include "rdp/rdp_vi.h"
#include "rdram_fixtures.h"

#include <rdk.h>
#include <stddef.h>

#define IC_INDEX_ID ACCU_ICACHE_INDEX_TIMING

enum {
    MAGIC = 0x49434931, VISITS = 2, VIDEOS = 2, TAG_STATES = 2, OPERATIONS = 2,
    BAD_DEVICE = 1, BAD_CODE = 2, BAD_TAG = 4, BAD_APERTURE = 8, BAD_TIMING = 16,
    SHAM_WORD = 0x00804825, CACHE_WORD = 0xbc800000,
    BLANK_CONTROL = 0x13016, LIVE_V_START = 0x002501ff, EMPTY_V_START = 0x03ff0000,
};

enum { DISJOINT, MATCHED_SELF, FULL_SELF, SWEEPS };

struct arm {
    uint32_t start, end, beam, anchor_lo, anchor_hi, cursor, timeout, errors;
    uint32_t before[IC_INDEX_LINES], after[IC_INDEX_LINES];
};
typedef void (*sweep_fn)(volatile struct arm *, uintptr_t, unsigned, uintptr_t);

struct device_state {
    uint32_t vi_status, vi_origin, vi_width, vi_beam, h_start, v_start, h_sync, v_sync;
    uint32_t ai_status, ai_len, sp_status, dpc_status, pi_status, si_status, mi, refresh;
};
struct packet {
    uint32_t magic, version, ready, failed, completed, tv, body, wrapper, target;
    struct device_state before[VISITS][VIDEOS], after[VISITS][VIDEOS];
    struct arm arms[VISITS][VIDEOS][SWEEPS][TAG_STATES][OPERATIONS];
};
#define report (*(struct packet *)ACCU_SCRATCH(probe_packet))
_Static_assert(offsetof(struct arm, before) == IC_INDEX_TAGS_BEFORE &&
               offsetof(struct arm, after) == IC_INDEX_TAGS_AFTER &&
               offsetof(struct arm, errors) == IC_INDEX_ERRORS && sizeof report <= ACCU_probe_packet_BYTES,
               "Indexed I-cache timing packet ABI");
_Static_assert(ACCU_SCRATCH_BASE + IC_INDEX_CODE_OFFSET == IC_INDEX_CODE &&
               ACCU_SCRATCH_BASE + IC_INDEX_TARGET_OFFSET == IC_INDEX_TARGET &&
               IC_INDEX_CODE % (IC_INDEX_LINE * IC_INDEX_LINES) == 0 &&
               IC_INDEX_TARGET % (IC_INDEX_LINE * IC_INDEX_LINES) == 0,
               "Code and tag backing must have the same starting index");
ACCU_SCRATCH_CHECK(ic_index_code, IC_INDEX_CODE_BYTES, 32);
ACCU_SCRATCH_CHECK(ic_index_target, IC_INDEX_LINE * IC_INDEX_LINES, 32);
ACCU_SCRATCH_BEFORE(ic_index_code, ic_index_target);
ACCU_SCRATCH_BEFORE(ic_index_target, probe_packet);
_Static_assert(IC_INDEX_CODE_OFFSET > 320 * 240 * sizeof(uint16_t), "Keep scanout backing disjoint");

extern const uint32_t icache_index_program[], icache_index_program_end[];
static volatile uint32_t *const vi = (void *)0xa4400000u;

static struct device_state devices(void)
{
    volatile const uint32_t *const ai = (void *)0xa4500000u, *const sp = (void *)0xa4040000u;
    volatile const uint32_t *const dp = (void *)0xa4100000u, *const pi = (void *)0xa4600000u;
    volatile const uint32_t *const si = (void *)0xa4800000u, *const mi = (void *)0xa4300000u;
    volatile const uint32_t *const ri = (void *)0xa4700000u;
    return (struct device_state){vi[0], vi[1], vi[2], vi[4], vi[9], vi[10], vi[7], vi[6],
                                 ai[3], ai[1], sp[4], dp[3], pi[4], si[6], mi[2], ri[4]};
}

static bool idle(const struct device_state *s, bool closed)
{
    /* An already-completed PI transfer can leave its latch set. The PI
       status guard excludes active work and CPU delivery stays masked. */
    return s->vi_status == (closed ? BLANK_CONTROL : 0) && !s->h_start &&
           s->v_start == (closed ? LIVE_V_START : EMPTY_V_START) &&
           s->vi_origin == PhysicalAddr(accu_scratch) && s->vi_width == 320 &&
           s->h_sync == 3093 && s->v_sync == 525 &&
           (s->sp_status & 0xd) == 1 && !(s->dpc_status & 0x742) &&
           !s->ai_len && !(s->ai_status & 0xc0000000) && !((s->pi_status | s->si_status) & 3) &&
           !(s->mi & 0x27) && (s->refresh & 0xff);
}

static bool setup_video(bool closed)
{
    const uint32_t mode[14] = {
        0, PhysicalAddr(accu_scratch), 320, 1023, 0, 0x03e52239,
        525, 3093, 0x0c150c15, 0, EMPTY_V_START, 0x000e0204, 512, 1024,
    };
    vi[0] = 0;
    for (unsigned i = 1; i < 14; ++i)
        if (i != 4)
            vi[i] = mode[i];

    if (!accu_vi_start_scanout(BLANK_CONTROL, 0, closed ? LIVE_V_START : EMPTY_V_START))
        return false;
    if (!closed)
        accu_vi_stop_scanout();
    return true;
}

static bool expected_tag(uint32_t raw, uintptr_t address, bool valid)
{
    const uint32_t state = raw & 0xc0;
    const uint32_t tag = (address & 0x1ffff000) >> 4;
    return valid ? state == 0x80 && (raw & 0x0fffff00) == tag : state == 0;
}

/* Index invalidation selects a slot by address bits. Compare the observed tag
 * with the expected occupant as well as timing the operation. */
static unsigned score_arm(const volatile struct arm *r, bool closed, unsigned sweep, bool valid, bool invalidate)
{
    unsigned errors = 0;
    const uint32_t body_age = r->start - r->anchor_hi;
    const unsigned cursor = IC_INDEX_LINES - (sweep == MATCHED_SELF);
    const uint32_t anchor_width = r->anchor_hi - r->anchor_lo;
    /* The uncached wrapper brackets successive VI reads with scanout
       enabled, or an RI BANK transition with VI stopped. */
    const bool anchor_ok = anchor_width && anchor_width <= 288 &&
        (closed ? (r->beam & 0x3fe) == IC_INDEX_ANCHOR_LINE && body_age && body_age <= 160 :
                  (r->beam & ICACHE_BANK_ENABLED) &&
                  body_age >= ICACHE_BANK_SETTLE && body_age <= 512);
    if (r->timeout || r->cursor != IC_INDEX_TARGET + cursor * IC_INDEX_LINE ||
            !anchor_ok)
        errors |= BAD_APERTURE;
    if (r->timeout)
        return errors;

    for (unsigned index = 0; index < IC_INDEX_LINES; ++index) {
        /* Both schedules prime the resident loop at index zero. In the full
         * sweep it refills its own line before finishing the remaining work. */
        const uintptr_t address = index ? IC_INDEX_TARGET + index * IC_INDEX_LINE : IC_INDEX_CODE;
        const bool untouched = sweep == MATCHED_SELF && index == IC_INDEX_LINES - 1;
        if (!expected_tag(r->before[index], address, !index || valid) ||
                !expected_tag(r->after[index], address, !index || (valid && (!invalidate || untouched))))
            errors |= BAD_TAG;
    }
    return errors;
}

static __attribute__((noinline, section(".text.accu64.after_timing.icache_index_grade")))
void score_timing(volatile struct packet *p)
{
    static const struct { unsigned lo, hi; } bands[SWEEPS][OPERATIONS] = {
        [DISJOINT] = {{1022, 1023}, {2300, 2300}},
        [MATCHED_SELF] = {{1022, 1023}, {2322, 2322}},
        [FULL_SELF] = {{1024, 1025}, {2326, 2327}},
    };
    for (unsigned visit = 0; visit < VISITS; ++visit)
        for (unsigned closed = 0; closed < VIDEOS; ++closed)
            for (unsigned sweep = 0; sweep < SWEEPS; ++sweep)
                for (unsigned valid = 0; valid < TAG_STATES; ++valid) {
                    volatile struct arm *const pair = p->arms[visit][closed][sweep][valid];
                    if (closed && (pair[0].start - pair[0].anchor_hi > pair[1].start - pair[1].anchor_lo ||
                                   pair[1].start - pair[1].anchor_hi > pair[0].start - pair[0].anchor_lo)) {
                        pair[0].errors |= BAD_APERTURE;
                        pair[1].errors |= BAD_APERTURE;
                    }
                    for (unsigned op = 0; op < OPERATIONS; ++op) {
                        const uint32_t elapsed = pair[op].end - pair[op].start;
                        if (!accu_timing_in_range(elapsed, bands[sweep][op].lo, bands[sweep][op].hi))
                            pair[op].errors |= BAD_TIMING;
                        p->failed |= pair[op].errors;
                    }
                }
}

static uint32_t target_word(unsigned word)
{
    return 0xd5b71a00u ^ (word * 0x00010205u);
}

#include "icache_index_refresh.inc"

static void test(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    const unsigned profile = accu_test_argument();
    if (profile >= IRE_FORWARD && profile <= IRE_COMPACT) {
        ire_run(result, profile);
        return;
    }
    accu_probe_save_video();
    accu_on_cleanup(accu_probe_restore_video);
    memset(&report, 0, sizeof report);

    data_cache_hit_writeback_invalidate(&report, sizeof report);
    volatile struct packet *const p = UncachedAddr(&report);
    p->magic = MAGIC;
    p->version = 3;
    p->tv = get_tv_type();
    p->target = IC_INDEX_TARGET;
    p->body = IC_INDEX_CODE;
    p->wrapper = (IC_INDEX_CODE + IC_INDEX_WRAPPER) | 0x20000000u;

    uint32_t *const staged = (void *)ACCU_SCRATCH(ic_index_code);
    uint32_t *const backing = (void *)ACCU_SCRATCH(ic_index_target);
    const unsigned bytes = (icache_index_program_end - icache_index_program) * sizeof(uint32_t);
    data_cache_hit_writeback_invalidate(staged, ACCU_ic_index_code_BYTES);
    data_cache_hit_writeback_invalidate(backing, ACCU_ic_index_target_BYTES);
    volatile uint32_t *const bus_code = UncachedAddr(staged);
    volatile uint32_t *const bus_backing = UncachedAddr(backing);
    for (unsigned i = 0; i < bytes / 4; ++i)
        bus_code[i] = icache_index_program[i];

    for (unsigned i = 0; i < ACCU_ic_index_target_BYTES / 4; ++i)
        bus_backing[i] = target_word(i);
    __asm__ volatile("sync" ::: "memory");

    const sweep_fn run = (void *)(uintptr_t)p->wrapper;
    const uint32_t status = C0_STATUS();
    C0_WRITE_STATUS(status & ~1u);
    uint32_t tag_lo, tag_hi;
    __asm__ volatile("mfc0 %0,$28; mfc0 %1,$29" : "=r"(tag_lo), "=r"(tag_hi));
    for (unsigned visit = 0; visit < VISITS; ++visit)
        for (unsigned video = 0; video < VIDEOS; ++video) {
            const bool closed = visit ? !video : video;
            if (!setup_video(closed)) {
                p->failed |= BAD_DEVICE;
                goto finish;
            }
            const struct device_state before = devices();
            p->before[visit][closed] = before;
            if (!idle(&before, closed)) {
                p->failed |= BAD_DEVICE;
                goto finish;
            }
            for (unsigned i = 0; i < SWEEPS * TAG_STATES * OPERATIONS; ++i) {
                const unsigned cell = visit ? SWEEPS * TAG_STATES * OPERATIONS - 1 - i : i;
                const unsigned sweep = cell / (TAG_STATES * OPERATIONS);
                const bool valid = (cell >> 1) & 1, invalidate = cell & 1;
                volatile struct arm *const r = &p->arms[visit][closed][sweep][valid][invalidate];
                bus_code[IC_INDEX_OPCODE / 4] = invalidate ? CACHE_WORD : SHAM_WORD;
                __asm__ volatile("sync" ::: "memory");
                const unsigned first = sweep == DISJOINT;
                const unsigned last = IC_INDEX_LINES - 1 - (sweep == MATCHED_SELF);
                run(r, IC_INDEX_TARGET + first * IC_INDEX_LINE,
                    (valid ? IC_INDEX_CACHED : 0) | (closed ? IC_INDEX_VI_CLOSED : 0),
                    IC_INDEX_TARGET + last * IC_INDEX_LINE);
                r->errors = score_arm(r, closed, sweep, valid, invalidate);
                p->failed |= r->errors;
                ++p->completed;
            }
            const struct device_state after = devices();
            p->after[visit][closed] = after;
            if (!idle(&after, closed) || before.dpc_status != after.dpc_status ||
                    ((before.refresh ^ after.refresh) & ~0x10000u))
                p->failed |= BAD_DEVICE;
        }

finish:
    __asm__ volatile("mtc0 %0,$28; mtc0 %1,$29; nop; nop; nop" :: "r"(tag_lo), "r"(tag_hi) : "memory");
    C0_WRITE_STATUS(status);
    for (unsigned i = 0; i < ACCU_ic_index_target_BYTES / 4; ++i)
        if (bus_backing[i] != target_word(i))
            p->failed |= BAD_CODE;
    for (unsigned i = 0; i < bytes / 4; ++i) {
        const uint32_t expected = i == IC_INDEX_OPCODE / 4 ? SHAM_WORD : icache_index_program[i];
        if (bus_code[i] != expected)
            p->failed |= BAD_CODE;
    }

    if (p->completed == VISITS * VIDEOS * SWEEPS * TAG_STATES * OPERATIONS)
        score_timing(p);
    p->ready = 1;
    __asm__ volatile("sync" ::: "memory");
    accu_probe_capture(IC_INDEX_ID, &report, sizeof report);
    accu_exact_scored(result, p->failed, BAD_TIMING);
}

ACCU_TEST_TABLE(accu_icache_index_timing_tests) = {
    ACCU_ON_DEMAND(IC_INDEX_ID, "cpu.icache-index-invalidate", test, .flags = ACCU_TEST_QUIET, .meta = &accu_meta_reciprocal_scope),
    {0},
};
