#include "cache_index_tag_layout.h"
#include "cpu/count_phase.h"
#include "probe_capture.h"
#include "probe_devices.h"
#include "rdp/rdp_test.h"
#include "rdram_fixtures.h"
#include "scratch_code.h"
#include "test_policy.h"

#include <rdk.h>
#include <stddef.h>

enum {
    CST_ID = 2502, CST_MAGIC = 0x43535431, /* CST1 */
    VISITS = 2, ISSUERS = 2, CACHES = 2, OPS = 3, SIZES = 3, MAX_LINES = 128,
    SEED_TAG = 0x00023000, STORE_TAG = 0x00027000, GUARD_TAG = 0x0002b000,
    TAG_MASK = 0x0fffffc0, TAG_STATE = 0xc0,
    BAD_DEVICE = 1, BAD_BODY = 2, BAD_INITIAL = 4, BAD_TAG = 8,
    BAD_CACHE = 16, BAD_TIMING = 32,
};
enum { SHAM, STORE, INVALIDATE };

static const unsigned lengths[SIZES] = {1, 32, MAX_LINES};
static volatile uint32_t *const dmem = (void *)CST_DMEM;
static volatile const uint32_t *const vi = (void *)0xa4400000;
static volatile const uint32_t *const sp = (void *)0xa4040000;
static volatile const uint32_t *const ai = (void *)0xa4500000;
static volatile const uint32_t *const dp = (void *)0xa4100000;
static volatile const uint32_t *const si = (void *)0xa4800018;
static volatile const uint32_t *const pi = (void *)0xa4600010;
static volatile const uint32_t *const ri_refresh = (void *)0xa4700010;
extern const uint32_t cst_body[], cst_wrapper[], cst_operations[CACHES][OPS];

struct bus {
    uint32_t control, h_start, v_start, current, sp_status, sp_full, sp_busy,
        ai_status, ai_len, dp_status, pi_status, si_status, ri;
};
struct sample {
    uint32_t entry, first, last, step, open, close, cursor, flags;
    union {
        struct { uint32_t before[2], after[2]; } cached_code;
        struct { uint32_t origin, launch, bank[2]; } dmem_entry;
    };
    uint32_t before[MAX_LINES + 2], after[MAX_LINES + 2];
};
struct packet {
    uint32_t magic, version, bytes, complete, flags, cached, dmem, saved_lo, saved_hi;
    struct bus before, after;
    struct sample samples[VISITS][ISSUERS][CACHES][SIZES][OPS];
};

enum { ACCU_cst_code_OFFSET = CST_CODE_OFFSET, ACCU_cst_code_BYTES = CST_CODE_BYTES,
       ACCU_cst_wrapper_OFFSET = CST_WRAPPER_OFFSET, ACCU_cst_wrapper_BYTES = CST_WRAPPER_BYTES,
       ACCU_cst_saved_OFFSET = CST_CODE_OFFSET + 0x100, ACCU_cst_saved_BYTES = CST_CODE_BYTES };
ACCU_SCRATCH_CHECK(cst_code, ACCU_cst_code_BYTES, 32);
ACCU_SCRATCH_CHECK(cst_wrapper, CST_WRAPPER_BYTES, 32);
ACCU_SCRATCH_CHECK(cst_saved, CST_CODE_BYTES, 16);
ACCU_SCRATCH_BEFORE(cst_wrapper, cst_code);
ACCU_SCRATCH_BEFORE(cst_code, cst_saved);
ACCU_SCRATCH_BEFORE(cst_saved, probe_packet);
_Static_assert(offsetof(struct sample, entry) == CST_ENTRY && offsetof(struct sample, first) == CST_FIRST &&
               offsetof(struct sample, last) == CST_LAST && offsetof(struct sample, step) == CST_STEP &&
               offsetof(struct sample, open) == CST_OPEN && offsetof(struct sample, close) == CST_CLOSE &&
               offsetof(struct sample, dmem_entry.bank[0]) == CST_BANK_LO &&
               offsetof(struct sample, dmem_entry.bank[1]) == CST_BANK_HI &&
               offsetof(struct sample, cursor) == CST_CURSOR && sizeof(struct packet) <= ACCU_probe_packet_BYTES,
               "CST1 observation ABI");
_Static_assert((ACCU_SCRATCH_BASE + CST_CODE_OFFSET) % 0x4000 == 0x1200 &&
               (ACCU_SCRATCH_BASE + CST_CODE_OFFSET) % 0x4000 + CST_CODE_BYTES < CST_I_INDEX - 32 &&
               CST_DMEM % 32 == 0 &&
               CST_D_INDEX + 16 * MAX_LINES == 0x1800,
               "Issuer lines, indexed range and guarded-stack indices");

#define REPORT ((volatile struct packet *)UncachedAddr(ACCU_SCRATCH(probe_packet)))

static struct bus observe_bus(void)
{
    return (struct bus){vi[0], vi[9], vi[10], vi[4], sp[4], sp[5], sp[6],
                        ai[3], ai[1], dp[3], *pi, *si, *ri_refresh};
}

static bool quiet(struct bus b)
{
    return !b.control && !b.h_start && b.v_start == 0x03ff0000 &&
           (b.sp_status & 0xd) == 1 && !b.sp_full && !b.sp_busy &&
           !(b.ai_status & 0xc0000000) && !b.ai_len &&
           !(b.dp_status & 0x742) && !((b.pi_status | b.si_status) & 3);
}

/* VR4300 manual §5.4.8 and ch. 16, CACHE. Both invalid sentinels
   leave PState zero. TagHi is reserved. See Table 19-1 for hazards. */
static inline void set_cop0_tag(uint32_t lo, uint32_t hi)
{
    __asm__ volatile("mtc0 %0,$28; mtc0 %1,$29; nop; nop; nop" :: "r"(lo), "r"(hi) : "memory");
}

static inline void seed_tag(uintptr_t address, uint32_t tag, bool data)
{
    /* Write back any unrelated old D line before claiming the index. */
    if (data)
        __asm__ volatile("cache 0x01,0(%0)" :: "r"(address) : "memory");
    set_cop0_tag(tag, 0);
    if (data)
        __asm__ volatile("cache 0x09,0(%0)" :: "r"(address) : "memory");
    else
        __asm__ volatile("cache 0x08,0(%0)" :: "r"(address) : "memory");
}

static inline uint32_t read_tag(uintptr_t address, bool data)
{
    uint32_t tag;
    if (data)
        __asm__ volatile("cache 0x05,0(%1); nop; nop; mfc0 %0,$28; nop; nop"
                         : "=r"(tag) : "r"(address) : "memory");
    else
        __asm__ volatile("cache 0x04,0(%1); nop; nop; mfc0 %0,$28; nop; nop"
                         : "=r"(tag) : "r"(address) : "memory");
    return tag;
}

static void restore(void)
{
    volatile const struct packet *const p = REPORT;
    volatile const uint32_t *const saved = UncachedAddr(ACCU_SCRATCH(cst_saved));
    for (unsigned i = 0; i < CST_CODE_BYTES / 4; ++i)
        dmem[i] = saved[i];
    __asm__ volatile("sync" ::: "memory");
    accu_probe_restore_video();
    set_cop0_tag(p->saved_lo, p->saved_hi);
}

/* Seed the selected slot before running the issuer. Read the tag back to see
 * which slot the operation actually addressed. */
static void run_sample(volatile struct sample *s, unsigned issuer, bool data, unsigned lines, unsigned op,
                       uint32_t origin)
{
    uint32_t image[CST_CODE_BYTES / 4];
    const uintptr_t code = (uintptr_t)ACCU_SCRATCH(cst_code);
    const uintptr_t first = 0x80000000u + (data ? CST_D_INDEX : CST_I_INDEX);
    const unsigned step = data ? 16 : 32;
    uint32_t flags = 0;
    for (unsigned i = 0; i < CST_CODE_BYTES / 4; ++i)
        image[i] = cst_body[i];
    image[CST_OPCODE / 4] = cst_operations[data][op];

    if (issuer) {
        accu_install_code((void *)code, image, sizeof image);
        /* Retain an independent residency witness before patching TagLo. */
        __asm__ volatile("cache 0x14,0(%0); cache 0x14,32(%0)" :: "r"(code) : "memory");
        for (unsigned i = 0; i < 2; ++i)
            s->cached_code.before[i] = read_tag(code + 32 * i, false);
    } else {
        for (unsigned i = 0; i < CST_CODE_BYTES / 4; ++i)
            dmem[i] = image[i];
    }
    s->entry = issuer ? code : CST_DMEM;
    s->first = first;
    s->last = first + step * (lines - 1);
    s->step = step;

    /* The surrounding invalid tags catch a visit beyond either endpoint. */
    for (unsigned i = 0; i < lines + 2; ++i) {
        const uintptr_t address = first - step + i * step;
        const uint32_t initial = i == 0 || i == lines + 1 ? GUARD_TAG : SEED_TAG;
        seed_tag(address, initial, data);
    }
    for (unsigned i = 0; i < lines + 2; ++i) {
        s->before[i] = read_tag(first - step + i * step, data);
        const uint32_t initial = i == 0 || i == lines + 1 ? GUARD_TAG : SEED_TAG;
        if ((s->before[i] & TAG_MASK) != initial)
            flags |= BAD_INITIAL;
    }

    __asm__ volatile("sync" ::: "memory");
    set_cop0_tag(STORE_TAG, 0);
    uint32_t (*const run)(volatile struct sample *, uint32_t) =
        UncachedAddr(ACCU_SCRATCH(cst_wrapper));
    const uint32_t launch = run(s, origin);

    if (s->cursor != first + lines * step || s->close == s->open)
        flags |= BAD_BODY;
    if (!issuer) {
        s->dmem_entry.origin = origin;
        s->dmem_entry.launch = launch;
        if (launch % 6)
            flags |= BAD_BODY;
        const uint32_t bank_lo = s->dmem_entry.bank[0], bank_hi = s->dmem_entry.bank[1];
        const uint32_t bank_age = s->open - bank_hi;
        /* The 128-line observation spans refresh opportunities. The
           graded short arms fit between the rise and the next BANK edge. */
        if (bank_hi - bank_lo > 128 || bank_age < CST_BANK_SETTLE || bank_age > 512 ||
            (lines < MAX_LINES && s->close - bank_lo > 2600))
            flags |= BAD_DEVICE;
    }
    for (unsigned i = 0; i < lines + 2; ++i) {
        s->after[i] = read_tag(first - step + i * step, data);
        const bool guard = i == 0 || i == lines + 1;
        const uint32_t expected = guard ? GUARD_TAG : op == STORE ? STORE_TAG : SEED_TAG;
        const uint32_t mask = !guard && op == INVALIDATE ? TAG_STATE : TAG_MASK;
        if ((s->after[i] & mask) != (expected & mask))
            flags |= BAD_TAG;
    }

    if (issuer)
        for (unsigned i = 0; i < 2; ++i) {
            s->cached_code.after[i] = read_tag(code + 32 * i, false);
            const uint32_t expected = (PhysicalAddr((void *)code) >> 4 & 0x0fffff00u) | 0x80;
            if ((s->cached_code.before[i] & TAG_MASK) != expected || (s->cached_code.after[i] & TAG_MASK) != expected)
                flags |= BAD_CACHE;
        }
    volatile const uint32_t *const installed = issuer ? UncachedAddr((void *)code) : dmem;
    for (unsigned i = 0; i < CST_CODE_BYTES / 4; ++i)
        if (installed[i] != image[i])
            flags |= BAD_BODY;
    s->flags = flags;
}

static __attribute__((noinline, section(".text.accu64.after_timing.cache_index_tag_grade")))
void grade_cached(volatile struct packet *p, struct accu_result *result)
{
    /* One Count-opening clock, then the three loop slots and the
       cache-operation cost. Either Count half-phase can open the body. */
    static const unsigned added_clocks[CACHES][OPS] = {{0, 6, 5}, {0, 5, 4}};
    for (unsigned visit = 0; visit < VISITS; ++visit)
        for (unsigned data = 0; data < CACHES; ++data)
            for (unsigned size = 0; size < SIZES; ++size)
                for (unsigned op = 0; op < OPS; ++op) {
                    volatile struct sample *const s = &p->samples[visit][1][data][size][op];
                    const unsigned clocks = 1 + (3 + added_clocks[data][op]) * lengths[size];
                    const uint32_t lo = clocks / 2, hi = (clocks + 1) / 2;
                    const uint32_t span = s->close - s->open;
                    accu_timing_check(result, (int32_t)span, lo, hi);
                    if (span < lo || span > hi) {
                        s->flags |= BAD_TIMING;
                        p->flags |= BAD_TIMING;
                    }
                }
}

#include "cache_index_train.inc"
#include "cache_index_recovery.inc"

static void test(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    if (accu_test_argument() == ACCU_RECIPROCAL_FORWARD || accu_test_argument() == ACCU_RECIPROCAL_REVERSE) {
        cst_train_test(result, accu_test_argument());
        return;
    }
    volatile struct packet *const p = REPORT;
    data_cache_hit_writeback_invalidate(ACCU_SCRATCH(probe_packet), sizeof *p);
    data_cache_hit_writeback_invalidate(ACCU_SCRATCH(cst_saved), CST_CODE_BYTES);

    memset((void *)p, 0, sizeof *p);
    p->magic = CST_MAGIC;
    p->version = 3;
    p->bytes = sizeof(struct sample);
    p->cached = (uintptr_t)ACCU_SCRATCH(cst_code);
    p->dmem = CST_DMEM;
    accu_probe_capture(CST_ID, (const void *)p, sizeof *p);

    if ((sp[4] & 0xd) != 1 || sp[5] || sp[6]) {
        p->flags = BAD_DEVICE;
        accu_exact(result, p->flags, 0);
        return;
    }
    uint32_t lo, hi;
    __asm__ volatile("mfc0 %0,$28; mfc0 %1,$29; nop; nop" : "=r"(lo), "=r"(hi));
    p->saved_lo = lo;
    p->saved_hi = hi;

    volatile uint32_t *const saved = UncachedAddr(ACCU_SCRATCH(cst_saved));
    for (unsigned i = 0; i < CST_CODE_BYTES / 4; ++i)
        saved[i] = dmem[i];
    accu_probe_save_video();
    accu_on_cleanup(restore);
    uint32_t origin;
    if (!accu_probe_quiet_ntsc_video() || !accu_rdp_entry_phase(&origin)) {
        p->flags = BAD_DEVICE;
        accu_exact(result, p->flags, 0);
        return;
    }
    p->before = observe_bus();

    if (!quiet(p->before) || (p->before.ri & ~TRAIN_RI_BANK) != TRAIN_RI_PROGRAM) {
        p->flags = BAD_DEVICE;
        accu_exact(result, p->flags, 0);
        return;
    }
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    accu_install_code(ACCU_SCRATCH(cst_wrapper), cst_wrapper, CST_WRAPPER_BYTES);
    enum { CELLS = ISSUERS * CACHES * SIZES * OPS };
    for (unsigned visit = 0; visit < VISITS; ++visit)
        for (unsigned i = 0; i < CELLS; ++i) {
            const unsigned cell = visit ? CELLS - 1 - i : i;
            const unsigned issuer = cell / (CACHES * SIZES * OPS), data = cell / (SIZES * OPS) % CACHES;
            const unsigned size = cell / OPS % SIZES, op = cell % OPS;
            volatile struct sample *const s = &p->samples[visit][issuer][data][size][op];
            run_sample(s, issuer, data, lengths[size], op, origin);
            p->flags |= s->flags;
            ++p->complete;
        }
    p->after = observe_bus();

    if (!quiet(p->after))
        p->flags |= BAD_DEVICE;
    accu_exact(result, p->flags, 0);
    if (!p->flags) {
        grade_cached(p, result);
        cir_grade_legacy(p, result);
    }
}

ACCU_TEST_TABLE(accu_cache_index_tag_tests) = {
    {CST_ID, "cpu.cache-index-tag-by-issuer", test, .flags = ACCU_TEST_QUIET, .meta = &accu_meta_reciprocal_scope},
    {CIR_ID, "cpu.cache-index-tag-sp-fetch-recovery (CPU clocks)", cir_test,
     .flags = ACCU_TEST_QUIET, .meta = &accu_meta_4074},
    {CIR_PREDECESSOR_ID, "cpu.cache-tag-posted-predecessor (CPU clocks)", cir_predecessor_test,
     .flags = ACCU_TEST_QUIET, .meta = &accu_meta_4075},
    {CIR_CACHED_ID, "cpu.cache-index-tag-cached-fetch-recovery (CPU clocks)", cir_cached_test,
     .flags = ACCU_TEST_QUIET, .meta = &accu_meta_4076},
    {CIR_RAM_ID, "cpu.cache-index-tag-uncached-fetch-recovery (CPU clocks)", cir_ram_test,
     .flags = ACCU_TEST_QUIET, .meta = &accu_meta_4077},
    {0},
};
