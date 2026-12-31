#include "cache_index_recovery_layout.h"

#define CIR_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.999.zz_cache_index_recovery")))
#define CIR_DATA __attribute__((section(".rodata.accu64.after_scopes.final.999.zz_cache_index_recovery")))

enum {
    CIR_ID = 4074, CIR_MAGIC = 0x43495231, /* CIR1 */
    CIR_PHASES = 6, CIR_TAGS = 6,
    CIR_BAD_BANK = 64, CIR_BAD_DATA = 128,
    CIR_UNWRITTEN = 0x97812304, CIR_GUARD = 0x72453412,
    ACCU_cir_body_OFFSET = CIR_BODY_OFFSET, ACCU_cir_body_BYTES = CIR_BODY_BYTES,
    ACCU_cir_runner_OFFSET = CIR_RUN_OFFSET, ACCU_cir_runner_BYTES = CIR_RUN_BYTES,
    ACCU_cir_guard_OFFSET = CIR_GUARD_OFFSET, ACCU_cir_guard_BYTES = 16,
};
ACCU_SCRATCH_CHECK(cir_body, CIR_BODY_BYTES, 32);
ACCU_SCRATCH_CHECK(cir_runner, CIR_RUN_BYTES, 32);
ACCU_SCRATCH_CHECK(cir_guard, 16, 16);
ACCU_SCRATCH_BEFORE(cir_body, cir_runner);
ACCU_SCRATCH_BEFORE(cir_runner, cir_guard);
ACCU_SCRATCH_BEFORE(cir_guard, probe_packet);
_Static_assert(((ACCU_SCRATCH_BASE + CIR_RUN_OFFSET) & 0x3fff) + CIR_RUN_BYTES <= CST_I_INDEX - 32,
               "Runner I-cache indices precede the tested tag and guards");

enum cir_issuer { CIR_DMEM, CIR_IMEM_ISSUER, CIR_KSEG1, CIR_CACHED };
enum cir_fill { CIR_HOT, CIR_COLD_NEXT, CIR_HOT_CURRENT, CIR_COLD_CURRENT };
enum { CIR_SPACED = 4, CIR_MIXED };
struct cir_group {
    uint8_t issuer, fill, slots, operation;
    bool alias, posted_store, compact;
    uint8_t added[CACHES];
};
static const struct cir_group cir_groups[] CIR_DATA = {
    /* I, D excess in exact CPU clocks over the corresponding sham. */
    {CIR_DMEM, CIR_HOT, 1, STORE, false, false, true, {6, 3}},
    {CIR_DMEM, CIR_HOT, 4, STORE, false, false, true, {24, 18}},
    {CIR_IMEM_ISSUER, CIR_HOT, 1, STORE, false, false, false, {6, 3}},
    {CIR_IMEM_ISSUER, CIR_HOT, 4, STORE, false, false, true, {24, 18}},
    {CIR_KSEG1, CIR_HOT, 1, STORE, false, false, true, {6, 6}},
    {CIR_KSEG1, CIR_HOT, 4, STORE, false, false, true, {24, 24}},
    {CIR_CACHED, CIR_HOT, 1, STORE, false, false, true, {6, 5}},
    {CIR_CACHED, CIR_HOT, 4, STORE, false, false, true, {24, 20}},
    {CIR_CACHED, CIR_COLD_NEXT, 1, STORE, false, false, true, {6, 5}},
    {CIR_CACHED, CIR_HOT_CURRENT, 1, STORE, false, false, true, {6, 5}},
    {CIR_CACHED, CIR_COLD_CURRENT, 1, STORE, false, false, true, {6, 5}},
    {CIR_CACHED, CIR_HOT, 1, INVALIDATE, false, false, true, {5, 4}},
    {CIR_CACHED, CIR_COLD_NEXT, 1, INVALIDATE, false, false, false, {5, 4}},
    {CIR_DMEM, CIR_HOT, 1, STORE, true, false, false, {6, 3}},
    {CIR_CACHED, CIR_HOT, 1, STORE, true, false, true, {6, 5}},
    {CIR_DMEM, CIR_HOT, 1, STORE, false, true, true, {0, 0}},
    {CIR_IMEM_ISSUER, CIR_HOT, 1, STORE, false, true, false, {0, 0}},
    {CIR_DMEM, CIR_HOT, 4, CIR_SPACED, false, false, true, {24, 12}},
    {CIR_CACHED, CIR_HOT, 4, CIR_SPACED, false, false, true, {24, 20}},
    {CIR_DMEM, CIR_HOT, 1, CIR_MIXED, false, false, true, {9, 9}},
};
enum { CIR_GROUPS = sizeof cir_groups / sizeof *cir_groups, CIR_ROWS = CIR_GROUPS * CACHES * CIR_PHASES * 2 };

struct cir_sample {
    uint32_t origin, phase, entry, index, cold, edge[2], found;
    uint32_t timed[6], inner[2], pre_code[3], post_code[3], marker;
    uint32_t group, data, active, flags, clocks, before[CIR_TAGS], after[CIR_TAGS], store[3];
    uint32_t mixed_before[3], mixed_after[3];
};
struct cir_packet {
    uint32_t magic, version, bytes, complete, flags, selector, runner;
    uint32_t saved_tag[2];
    struct bus before, after;
    uint32_t saved_local[2][CIR_BODY_BYTES / 4];
    struct cir_sample samples[CIR_ROWS];
};
_Static_assert(offsetof(struct cir_sample, origin) == CIR_ORIGIN &&
               offsetof(struct cir_sample, phase) == CIR_PHASE &&
               offsetof(struct cir_sample, entry) == CIR_ENTRY &&
               offsetof(struct cir_sample, index) == CIR_INDEX &&
               offsetof(struct cir_sample, cold) == CIR_COLD &&
               offsetof(struct cir_sample, edge) == CIR_BANK &&
               offsetof(struct cir_sample, found) == CIR_FOUND &&
               offsetof(struct cir_sample, timed) == CIR_TIMED &&
               offsetof(struct cir_sample, inner) == CIR_INNER &&
               offsetof(struct cir_sample, pre_code) == CIR_PRE_CODE &&
               offsetof(struct cir_sample, post_code) == CIR_POST_CODE &&
               offsetof(struct cir_sample, marker) == CIR_RETURN &&
               sizeof(struct cir_packet) <= ACCU_probe_packet_BYTES,
               "CIR1 fixed sampler and capture layout");
extern const uint32_t cir_body[], cir_runner[], cir_store[], cir_mixed[CACHES];

#define CIR_REPORT ((volatile struct cir_packet *)UncachedAddr(ACCU_SCRATCH(probe_packet)))
#define CIR_DATA_WORDS ((volatile uint32_t *)UncachedAddr(ACCU_SCRATCH(cir_guard)))
#define CIR_LOCAL(index) ((volatile uint32_t *)(uintptr_t)((index) ? CIR_IMEM : CST_DMEM))

static CIR_CODE void cir_restore(void)
{
    volatile const struct cir_packet *const p = CIR_REPORT;
    for (unsigned local = 0; local < 2; ++local)
        for (unsigned i = 0; i < CIR_BODY_BYTES / 4; ++i)
            CIR_LOCAL(local)[i] = p->saved_local[local][i];
    __asm__ volatile("sync" ::: "memory");
    accu_probe_restore_video();
    set_cop0_tag(p->saved_tag[0], p->saved_tag[1]);
}

static CIR_CODE void cir_arm(volatile struct cir_sample *s, uint32_t origin, unsigned group,
                             unsigned phase, bool data, bool active)
{
    const struct cir_group g = cir_groups[group];
    const bool local = g.issuer <= CIR_IMEM_ISSUER;
    const bool cached = g.issuer == CIR_CACHED;
    const bool current = g.fill >= CIR_HOT_CURRENT;
    const bool mixed = g.operation == CIR_MIXED;
    const unsigned step = data ? 16 : 32;
    const uintptr_t index = (g.alias ? 0xa0000000u : 0x80000000u) + (data ? CST_D_INDEX : CST_I_INDEX);
    const unsigned opposite_step = data ? 32 : 16;
    const uintptr_t opposite = 0x80000000u + (data ? CST_I_INDEX : CST_D_INDEX);
    const uint32_t seed = g.operation == INVALIDATE && !data ? SEED_TAG | 0x80 : SEED_TAG;
    uint32_t image[CIR_BODY_BYTES / 4];
    uint32_t flags = 0;
    memcpy(image, cir_body, sizeof image);
    if (g.posted_store)
        image[CIR_STORE_PC / 4] = cir_store[0];
    if (active) {
        uint32_t *const ops = image + (current ? CIR_FIRST_PC : CIR_LAST_PC) / 4;
        if (g.slots == 4) {
            const unsigned spacing = g.operation == CIR_SPACED ? 2 : 1;
            for (unsigned i = 0; i < g.slots; ++i)
                ops[i * spacing] = cst_train_ops[data][i];
        } else {
            *ops = cst_operations[data][g.operation == INVALIDATE ? INVALIDATE : STORE];
            if (mixed)
                ops[1] = cir_mixed[data];
        }
    }
    if (local) {
        for (unsigned i = 0; i < CIR_BODY_BYTES / 4; ++i)
            CIR_LOCAL(g.issuer)[i] = image[i];
    } else {
        accu_install_code(ACCU_SCRATCH(cir_body), image, sizeof image);
    }
    s->origin = origin;
    s->phase = phase;
    s->entry = local ? (uintptr_t)CIR_LOCAL(g.issuer) : cached ? (uintptr_t)ACCU_SCRATCH(cir_body) :
                    (uintptr_t)UncachedAddr(ACCU_SCRATCH(cir_body));
    s->index = index;
    s->cold = g.fill == CIR_COLD_NEXT || g.fill == CIR_COLD_CURRENT;
    s->group = group;
    s->data = data;
    s->active = active;
    s->clocks = 0;
    for (unsigned i = 0; i < 3; ++i)
        s->pre_code[i] = s->post_code[i] = 0;
    CIR_DATA_WORDS[0] = CIR_GUARD;
    CIR_DATA_WORDS[1] = CIR_UNWRITTEN;
    CIR_DATA_WORDS[2] = CIR_GUARD;
    for (unsigned i = 0; i < CIR_TAGS; ++i) {
        const uint32_t tag = i == 0 || i > g.slots ? GUARD_TAG : seed;
        seed_tag(index - step + i * step, tag, data);
    }
    for (unsigned i = 0; i < CIR_TAGS; ++i) {
        const uint32_t tag = i == 0 || i > g.slots ? GUARD_TAG : seed;
        s->before[i] = read_tag(index - step + i * step, data);
        if ((s->before[i] & TAG_MASK) != tag)
            flags |= BAD_INITIAL;
    }
    if (mixed) {
        for (unsigned i = 0; i < 3; ++i) {
            const uintptr_t address = opposite - opposite_step + i * opposite_step;
            const uint32_t tag = i == 1 ? SEED_TAG : GUARD_TAG;
            seed_tag(address, tag, !data);
            s->mixed_before[i] = read_tag(address, !data);
            if ((s->mixed_before[i] & TAG_MASK) != tag)
                flags |= BAD_INITIAL;
        }
    } else {
        for (unsigned i = 0; i < 3; ++i)
            s->mixed_before[i] = s->mixed_after[i] = 0;
    }
    __asm__ volatile("sync" ::: "memory");
    void (*const run)(volatile struct cir_sample *) = (void *)UncachedAddr(ACCU_SCRATCH(cir_runner));
    run(s);

    /* These checks are outside both Count windows. The code tags were
       read in the runner so C can't fill a line before our observation. */
    for (unsigned i = 0; i < CIR_TAGS; ++i) {
        const bool guard = i == 0 || i > g.slots;
        const uint32_t want = guard ? GUARD_TAG : active && g.operation != INVALIDATE ? STORE_TAG : seed;
        const bool invalidated = !guard && active && g.operation == INVALIDATE;
        s->after[i] = read_tag(index - step + i * step, data);
        if (invalidated ? (s->after[i] & TAG_STATE) != 0 : (s->after[i] & TAG_MASK) != want)
            flags |= BAD_TAG;
    }
    if (mixed)
        for (unsigned i = 0; i < 3; ++i) {
            const uint32_t tag = i == 1 ? (active ? STORE_TAG : SEED_TAG) : GUARD_TAG;
            s->mixed_after[i] = read_tag(opposite - opposite_step + i * opposite_step, !data);
            if ((s->mixed_after[i] & TAG_MASK) != tag)
                flags |= BAD_TAG;
        }
    if (cached) {
        const uint32_t tag = ((s->entry & 0x1fffffff) >> 4 & 0x0fffff00u) | 0x80;
        if ((s->pre_code[0] & TAG_MASK) != tag ||
            (s->cold ? (s->pre_code[1] & 0x80) != 0 : (s->pre_code[1] & TAG_MASK) != tag) ||
            (s->post_code[0] & TAG_MASK) != tag || (s->post_code[1] & TAG_MASK) != tag ||
            (s->pre_code[2] & TAG_MASK) != tag || (s->post_code[2] & TAG_MASK) != tag)
            flags |= BAD_CACHE;
    }
    volatile const uint32_t *const installed = UncachedAddr((void *)s->entry);
    for (unsigned i = 0; i < CIR_BODY_BYTES / 4; ++i)
        if (installed[i] != image[i])
            flags |= BAD_BODY;
    if (s->marker != CIR_MARKER)
        flags |= BAD_BODY;
    for (unsigned i = 0; i < 3; ++i)
        s->store[i] = CIR_DATA_WORDS[i];
    if (s->store[0] != CIR_GUARD || s->store[2] != CIR_GUARD ||
        s->store[1] != (g.posted_store ? CIR_WRITTEN : CIR_UNWRITTEN))
        flags |= CIR_BAD_DATA;
    uint32_t clocks;
    const volatile uint32_t *const t = s->timed;
    if (!accu_count_phase_cycles(t, &clocks) ||
        2 * ((t[2] - origin) % 3) + t[1] - t[0] - 1 != phase ||
        t[3] - t[2] <= s->inner[1] - t[2] ||
        s->inner[1] - t[2] <= s->inner[0] - t[2]) {
        flags |= BAD_TIMING;
    } else {
        s->clocks = clocks;
    }
    if (!s->found || s->edge[1] - s->edge[0] > 96 ||
        t[2] - s->edge[1] < 192 || t[2] - s->edge[0] > 320 ||
        t[5] - s->edge[0] > 1600)
        flags |= CIR_BAD_BANK;
    s->flags = flags;
}

static CIR_CODE void cir_grade(volatile struct cir_packet *p, struct accu_result *result)
{
    static const uint16_t sp_sham[] CIR_DATA = {572, 571, 573};
    static const uint16_t uncached_sham[] CIR_DATA = {630, 632, 631};
    /* Require the sham's service at each physical residue as well as
       the active excess. A common timing shift cannot cancel here. */
    for (unsigned i = 0; i < p->complete; ++i) {
        volatile struct cir_sample *const s = &p->samples[i];
        const struct cir_group g = cir_groups[s->group];
        const unsigned residue = s->phase % 3;
        unsigned sham;
        if (g.issuer == CIR_CACHED)
            sham = s->cold ? 65 + (residue == 0) : 22;
        else if (g.issuer == CIR_KSEG1)
            sham = uncached_sham[residue];
        else
            sham = sp_sham[residue] + (g.posted_store ? 18 : 0);
        const unsigned expected = sham + (s->active ? g.added[s->data] : 0);
        accu_timing_check(result, (int32_t)s->clocks, expected, expected);
        if (s->clocks != expected) {
            s->flags |= BAD_TIMING;
            p->flags |= BAD_TIMING;
        }
    }
}

static CIR_CODE void cir_grade_legacy(volatile struct packet *p, struct accu_result *result)
{
    /* CST1 selector 0 isolates each CACHE with loop control. Its DMEM
       taps do not resolve a Count half or exclude refresh over the long
       train. Score the short brackets and their matched shams. */
    static const unsigned added[CACHES][OPS] CIR_DATA = {{0, 6, 3}, {0, 3, 3}};
    for (unsigned visit = 0; visit < VISITS; ++visit)
        for (unsigned data = 0; data < CACHES; ++data)
            for (unsigned size = 0; size < 2; ++size) {
                volatile struct sample *const samples = p->samples[visit][0][data][size];
                const int32_t sham = samples[SHAM].close - samples[SHAM].open;
                for (unsigned op = 0; op < OPS; ++op) {
                    volatile struct sample *const s = &samples[op];
                    const int32_t span = s->close - s->open;
                    const int32_t clocks = op == SHAM ? 30 + 90 * lengths[size] : added[data][op] * lengths[size];
                    const int32_t value = op == SHAM ? span : span - sham;
                    const int32_t lo = clocks / 2 - 2, hi = (clocks + 1) / 2 + 2;
                    accu_timing_check(result, value, lo, hi);
                    if (!accu_timing_in_range(value, lo, hi)) {
                        s->flags |= BAD_TIMING;
                        p->flags |= BAD_TIMING;
                    }
                }
            }
}

static CIR_CODE void cir_test(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    volatile struct cir_packet *const p = CIR_REPORT;
    data_cache_hit_writeback_invalidate(ACCU_SCRATCH(probe_packet), sizeof *p);
    memset((void *)p, 0, offsetof(struct cir_packet, samples));
    p->magic = CIR_MAGIC;
    p->version = 1;
    p->bytes = sizeof(struct cir_sample);
    p->selector = accu_test_argument();
    p->runner = (uintptr_t)ACCU_SCRATCH(cir_runner);
    if ((sp[4] & 0xd) != 1 || sp[5] || sp[6]) {
        p->flags = BAD_DEVICE;
    } else {
        uint32_t lo, hi, origin;
        __asm__ volatile("mfc0 %0,$28; mfc0 %1,$29; nop; nop" : "=r"(lo), "=r"(hi));
        p->saved_tag[0] = lo;
        p->saved_tag[1] = hi;
        for (unsigned local = 0; local < 2; ++local)
            for (unsigned i = 0; i < CIR_BODY_BYTES / 4; ++i)
                p->saved_local[local][i] = CIR_LOCAL(local)[i];
        accu_probe_save_video();
        accu_on_cleanup(cir_restore);
        if (!accu_probe_quiet_ntsc_video() || !accu_rdp_entry_phase(&origin)) {
            p->flags = BAD_DEVICE;
        } else {
            p->before = observe_bus();
            if (!quiet(p->before) || (p->before.ri & ~TRAIN_RI_BANK) != TRAIN_RI_PROGRAM) {
                p->flags = BAD_DEVICE;
            } else {
                C0_WRITE_STATUS(C0_STATUS() & ~1u);
                data_cache_hit_writeback_invalidate(ACCU_SCRATCH(cir_guard), 16);
                accu_install_code(ACCU_SCRATCH(cir_runner), cir_runner, CIR_RUN_BYTES);
                const bool reverse = p->selector == ACCU_RECIPROCAL_REVERSE;
                const bool compact = p->selector == 0 || p->selector == ACCU_RECIPROCAL_COMPACT;
                for (unsigned i = 0; i < CIR_ROWS; ++i) {
                    const unsigned cell = reverse ? CIR_ROWS - 1 - i : i;
                    const unsigned group = cell / (2 * CIR_PHASES * CACHES);
                    const unsigned phase = cell / 2 % CIR_PHASES;
                    const bool data = cell / (2 * CIR_PHASES) % CACHES;
                    if (compact && (!cir_groups[group].compact || phase % 3))
                        continue;
                    volatile struct cir_sample *const s = &p->samples[p->complete];
                    cir_arm(s, origin, group, phase, data, cell % 2);
                    p->flags |= s->flags;
                    ++p->complete;
                }
                p->after = observe_bus();
                if (!quiet(p->after) || ((p->before.ri ^ p->after.ri) & ~TRAIN_RI_BANK))
                    p->flags |= BAD_DEVICE;
            }
        }
    }
    accu_exact(result, p->flags, 0);
    if (!p->flags)
        cir_grade(p, result);
    accu_probe_capture(CIR_ID, (const void *)p, offsetof(struct cir_packet, samples) + p->complete * p->bytes);
}
