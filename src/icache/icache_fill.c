#include "icache_fill_layout.h"
#include "probe_capture.h"
#include "probe_devices.h"
#include "rdram_fixtures.h"
#include "scratch_code.h"

#include <stddef.h>

enum {
    VISITS = 2, STATES = 3, OPS = 2, RESIDENT = 1, CONFLICT = 2,
    BAD_DEVICE = 1, BAD_TAG = 2, BAD_VALUE = 4, BAD_APERTURE = 8, BAD_BACKING = 16,
    BAD_TIMING = 32,
    CACHE_FILL = 0xbc940000, /* CACHE 0x14,0(a0) */
};
static const struct schedule {
    unsigned count, stride;
} schedules[] = {{1, 0}, {2, 0}, {4, 0}, {8, 0}, {2, 32}, {4, 32}, {8, 32}};
enum { SCHEDULES = sizeof schedules / sizeof schedules[0] };

struct arm {
    uint32_t start, end, launch, cursor, state, phase;
    uint32_t before[ICF_LINES + 1], after[ICF_LINES + 1], values[ICF_LINES], errors;
};
struct devices {
    uint32_t vi, beam, horizontal, vertical, h_sync, ai_status, ai_len;
    uint32_t sp_status, dp_status, pi_status, si_status, mi, refresh;
};
struct packet {
    uint32_t magic, version, failed, complete, body, wrapper, target, alias;
    struct devices before, after;
    struct arm arms[VISITS][STATES][SCHEDULES][ICF_PHASES][OPS];
};

_Static_assert(offsetof(struct arm, launch) == ICF_LAUNCH_COUNT &&
               offsetof(struct arm, before) == ICF_BEFORE &&
               offsetof(struct arm, after) == ICF_AFTER &&
               offsetof(struct arm, values) == ICF_VALUES &&
               sizeof(struct packet) <= ACCU_probe_packet_BYTES, "ICF1 packet layout");
_Static_assert(ICF_CODE == ACCU_SCRATCH_BASE + ICF_CODE_OFFSET &&
               ICF_TARGET == ACCU_SCRATCH_BASE + ICF_TARGET_OFFSET &&
               ICF_ALIAS == ACCU_SCRATCH_BASE + ICF_ALIAS_OFFSET, "Fixed cached addresses");
_Static_assert((ICF_TARGET & 0x3fff) == (ICF_ALIAS & 0x3fff) &&
               (ICF_CODE & 0x3fff) + ICF_WRAPPER <= (ICF_TARGET & 0x3fff) &&
               (ICF_TARGET & 0x3fff) + ICF_LINES * ICF_LINE_BYTES <= 0x4000,
               "Conflict only at the target indices");
ACCU_SCRATCH_CHECK(ic_fill_code, ICF_CODE_BYTES, ICF_LINE_BYTES);
ACCU_SCRATCH_CHECK(ic_fill_target, ICF_LINES * ICF_LINE_BYTES, ICF_LINE_BYTES);
ACCU_SCRATCH_CHECK(ic_fill_alias, ICF_LINES * ICF_LINE_BYTES, ICF_LINE_BYTES);
ACCU_SCRATCH_BEFORE(ic_fill_code, ic_fill_target);
ACCU_SCRATCH_BEFORE(ic_fill_target, ic_fill_alias);
ACCU_SCRATCH_BEFORE(ic_fill_alias, probe_packet);

extern const uint32_t icache_fill_program[], icache_fill_program_end[];

static struct devices snapshot(void)
{
    volatile const uint32_t *const vi = (void *)0xa4400000u, *const ai = (void *)0xa4500000u;
    volatile const uint32_t *const sp = (void *)0xa4040000u, *const dp = (void *)0xa4100000u;
    volatile const uint32_t *const pi = (void *)0xa4600000u, *const si = (void *)0xa4800000u;
    return (struct devices){vi[0], vi[4], vi[9], vi[10], vi[7], ai[3], ai[1],
                            sp[4], dp[3], pi[4], si[6], io_read(0xa4300008), io_read(0xa4700010)};
}

static bool quiet(struct devices d)
{
    return !d.vi && !d.horizontal && d.vertical == 0x03ff0000 && d.h_sync == 3093 &&
           !(d.ai_status & 0xc0000000u) && !d.ai_len && (d.sp_status & 0xd) == 1 &&
           !(d.dp_status & 0x742) && !((d.pi_status | d.si_status) & 3) &&
           !(d.mi & 0x27) && (d.refresh & 0xff);
}

static bool tag(uint32_t raw, uint32_t address)
{
    return address ? (raw & 0x0fffffc0) == (((address & 0x1ffff000) >> 4) | 0x80) :
                     !(raw & 0xc0);
}

/* Compare the resulting tag with the line selected for the fill. A cache hit on
 * subsequent execution alone would not identify when the line became resident. */
static unsigned check_arm(volatile const struct arm *r, struct schedule s, bool fill)
{
    unsigned errors = 0;
    if (r->cursor != ICF_TARGET + s.count * s.stride ||
            r->start - r->launch < 190 || r->start - r->launch > 225 ||
            r->end - r->start > 2048)
        errors |= BAD_APERTURE;
    if (!tag(r->before[0], ICF_CODE) || !tag(r->after[0], ICF_CODE))
        errors |= BAD_TAG;

    for (unsigned i = 0; i < ICF_LINES; ++i) {
        const unsigned offset = i * ICF_LINE_BYTES;
        const uint32_t prepared = r->state == RESIDENT ? ICF_TARGET + offset :
                                  r->state == CONFLICT ? ICF_ALIAS + offset : 0;
        const bool fetched = fill && (s.stride ? i < s.count : !i);
        const uint32_t expected_tag = fetched ? ICF_TARGET + offset : prepared;
        const uint32_t expected_value = ((r->state == RESIDENT && !fetched) ? 0x1200 : 0x3400) + i;
        if (!tag(r->before[i + 1], prepared) || !tag(r->after[i + 1], expected_tag))
            errors |= BAD_TAG;

        if (r->values[i] != expected_value)
            errors |= BAD_VALUE;
    }
    return errors;
}

static void score_timing(volatile struct packet *p)
{
    for (unsigned visit = 0; visit < VISITS; ++visit)
        for (unsigned state = 0; state < STATES; ++state)
            for (unsigned schedule = 0; schedule < SCHEDULES; ++schedule) {
                const unsigned count = schedules[schedule].count;
                const unsigned sham_min = 2 * count;
                const unsigned fill_min = 24 * count + 4;
                bool in_band = false;
                uint32_t minimum_fill = UINT32_MAX;
                /* Keep long visits. With refresh active, grade the fast
                   service plateau across the six openings of each cohort. */
                for (unsigned phase = 0; phase < ICF_PHASES; ++phase) {
                    volatile struct arm *const row = p->arms[visit][state][schedule][phase];
                    const uint32_t sham = row[0].end - row[0].start;
                    const uint32_t fill = row[1].end - row[1].start;
                    if (!accu_timing_in_range(sham, sham_min, sham_min + 1))
                        row[0].errors |= BAD_TIMING;
                    if (!accu_timing_at_least(fill, fill_min))
                        row[1].errors |= BAD_TIMING;
                    in_band |= fill == fill_min || fill == fill_min + 1;
                    if (fill < minimum_fill)
                        minimum_fill = fill;
                    p->failed |= row[0].errors | row[1].errors;
                }
                if (!in_band)
                    p->failed |= BAD_TIMING;
                accu_timing_in_range(minimum_fill, fill_min, fill_min + 1);
            }
}

static void test(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    accu_probe_save_video();
    accu_on_cleanup(accu_probe_restore_video);

    struct packet *const data = (void *)ACCU_SCRATCH(probe_packet);
    memset(data, 0, sizeof *data);
    data_cache_hit_writeback_invalidate(data, sizeof *data);
    volatile struct packet *const p = UncachedAddr(data);
    p->magic = 0x49434631;
    p->version = 1;
    p->body = ICF_CODE;
    p->wrapper = ICF_CODE + ICF_WRAPPER + 0x20000000;
    p->target = ICF_TARGET;
    p->alias = ICF_ALIAS;

    if (!accu_probe_quiet_ntsc_video()) {
        p->failed |= BAD_DEVICE;
        goto report;
    }

    p->before = snapshot();
    if (!quiet(p->before)) {
        p->failed |= BAD_DEVICE;
        goto report;
    }

    void *const code = ACCU_SCRATCH(ic_fill_code);
    void *const target = ACCU_SCRATCH(ic_fill_target);
    void *const alias = ACCU_SCRATCH(ic_fill_alias);
    const unsigned bytes = (icache_fill_program_end - icache_fill_program) * sizeof(uint32_t);
    accu_install_code(code, icache_fill_program, bytes);
    data_cache_hit_writeback_invalidate(target, ACCU_ic_fill_target_BYTES);
    data_cache_hit_writeback_invalidate(alias, ACCU_ic_fill_alias_BYTES);
    volatile uint32_t *const code_bus = UncachedAddr(code);
    volatile uint32_t *const target_bus = UncachedAddr(target);

    volatile uint32_t *const alias_bus = UncachedAddr(alias);
    for (unsigned i = 0; i < ICF_LINES * ICF_LINE_BYTES / 4; ++i) {
        target_bus[i] = 0;
        alias_bus[i] = 0;
    }
    for (unsigned i = 0; i < ICF_LINES; ++i) {
        target_bus[i * 8] = ICF_JR_RA;
        alias_bus[i * 8] = ICF_JR_RA;
        alias_bus[i * 8 + 1] = ICF_OLD_INSN + i;
    }

    typedef void (*runner)(volatile struct arm *, unsigned, unsigned);
    const runner run = (void *)(uintptr_t)p->wrapper;
    const uint32_t status = C0_STATUS();
    C0_WRITE_STATUS(status & ~1u);
    uint32_t tag_lo, tag_hi;
    __asm__ volatile("mfc0 %0,$28; mfc0 %1,$29" : "=r"(tag_lo), "=r"(tag_hi));
    const unsigned arms = STATES * SCHEDULES * ICF_PHASES * OPS;
    for (unsigned visit = 0; visit < VISITS; ++visit)
        for (unsigned ordinal = 0; ordinal < arms; ++ordinal) {
            unsigned cell = visit ? arms - 1 - ordinal : ordinal;
            const bool fill = cell % OPS;
            cell /= OPS;
            const unsigned phase = cell % ICF_PHASES;
            cell /= ICF_PHASES;
            const unsigned schedule = cell % SCHEDULES;
            const unsigned state = cell / SCHEDULES;
            const struct schedule s = schedules[schedule];
            volatile struct arm *const r = &p->arms[visit][state][schedule][phase][fill];
            r->state = state;
            r->phase = phase;
            for (unsigned i = 0; i < ICF_LINES; ++i)
                target_bus[i * 8 + 1] = ICF_OLD_INSN + i;
            code_bus[ICF_OPCODE / 4] = fill ? CACHE_FILL : 0;
            __asm__ volatile("sync" ::: "memory");
            run(r, s.count, s.stride);
            r->errors = check_arm(r, s, fill);
            p->failed |= r->errors;
            ++p->complete;
        }
    __asm__ volatile("mtc0 %0,$28; mtc0 %1,$29; nop; nop; nop" :: "r"(tag_lo), "r"(tag_hi) : "memory");

    C0_WRITE_STATUS(status);
    for (unsigned i = 0; i < ICF_LINES * ICF_LINE_BYTES / 4; ++i) {
        const unsigned slot = i % 8, line = i / 8;
        const uint32_t base = slot == 0 ? ICF_JR_RA : 0;
        if (target_bus[i] != (slot == 1 ? ICF_NEW_INSN + line : base) ||
                alias_bus[i] != (slot == 1 ? ICF_OLD_INSN + line : base))
            p->failed |= BAD_BACKING;
    }
    for (unsigned i = 0; i < bytes / 4; ++i)
        if (code_bus[i] != (i == ICF_OPCODE / 4 ? 0 : icache_fill_program[i]))
            p->failed |= BAD_BACKING;
    p->after = snapshot();

    if (!quiet(p->after) || ((p->before.refresh ^ p->after.refresh) & ~0x10000u))
        p->failed |= BAD_DEVICE;
    score_timing(p);

report:
    __asm__ volatile("sync" ::: "memory");
    accu_probe_capture(ACCU_ICACHE_FILL, data, sizeof *data);
    accu_exact_scored(result, p->failed, BAD_TIMING);
}

#include "cpu/count_warm_redirect.inc"

ACCU_TEST_TABLE(accu_icache_fill_tests) = {
    ACCU_ON_DEMAND(ACCU_ICACHE_FILL, "cpu.icache-fill", test, .flags = ACCU_TEST_QUIET),
    {UWR_ID, "cpu.uncached-count-warm-redirect (Count)", uwr_test,
     .flags = ACCU_TEST_QUIET, .meta = &accu_meta_2516},
    {0},
};
