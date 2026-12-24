#include "count_phase.h"
#include "count_warm_redirect_layout.h"
#include "rdp/rdp_test.h"
#include "test_policy.h"

enum { UWR_ID = 2516, UWR_MAGIC = 0x55575231 }; /* UWR1 */
enum { UWR_NOP, UWR_GAP0, UWR_GAP1, UWR_GAP2, UWR_GAP3, UWR_SLOT_COUNT, UWR_SLOT_MARK, UWR_ARMS };
enum { UWR_CACHED, UWR_UNCACHED, UWR_ALIASES, UWR_ROWS = VISITS * UWR_ALIASES * UWR_ARMS * ICF_PHASES };
enum { UWR_PREDECESSOR = 2, UWR_FIXED_WORK = 3, UWR_HISTORY_ARMS = 8, UWR_HISTORY_REPEATS = 18,
       UWR_HISTORY_ROWS = VISITS * UWR_HISTORY_ARMS * UWR_HISTORY_REPEATS };

struct uwr_work {
    uint32_t entry, target, count[6], inner, late, opening, link, delay, destination, route, target_mark;
    uint32_t ri[4], before[3], after[3], done;
};
struct uwr_row {
    uint32_t visit, alias, arm, phase, errors, cycles;
    struct uwr_work w;
};
struct uwr_packet {
    uint32_t magic, version, stride, expected, complete, flags, profile, elapsed;
    uint32_t runner, source, target, open_pc, close_pc, age, source_size, target_size;
    struct devices before, after;
    uint32_t origin;
    struct uwr_row rows[UWR_HISTORY_ROWS];
};
#define UWR_PACKET (*(struct uwr_packet *)ACCU_SCRATCH(probe_packet))
#define UWR_PC(symbol) (UWR_RUNNER + 4 * ((symbol) - uwr_runner))

extern const uint32_t uwr_runner[], uwr_source[], uwr_target[], uwr_outer_open[], uwr_outer_close[],
    uwr_stamp_opcode[], uwr_slot_opcode[];

_Static_assert(UWR_RUNNER_BYTES <= ACCU_ic_fill_code_BYTES &&
               UWR_SOURCE - ICF_ALIAS + UWR_BODY_BYTES <= ACCU_ic_fill_alias_BYTES &&
               UWR_TARGET - ICF_TARGET + UWR_TARGET_BYTES <= ACCU_ic_fill_target_BYTES &&
               (UWR_RUNNER & 0x3fff) + UWR_RUNNER_BYTES <= (UWR_TARGET & 0x3fff) &&
               (UWR_TARGET & 0x3fff) + UWR_TARGET_BYTES <= (UWR_SOURCE & 0x3fff),
               "Warm redirect images occupy disjoint I-cache lines");
_Static_assert(sizeof(struct uwr_work) == UWR_WORK_BYTES &&
               sizeof(struct uwr_work) <= ACCU_fill_end_work_BYTES &&
               offsetof(struct uwr_work, count) == UWR_COUNT &&
               offsetof(struct uwr_work, inner) == UWR_INNER &&
               offsetof(struct uwr_work, target_mark) == UWR_TARGET_VALUE &&
               offsetof(struct uwr_work, ri) == UWR_RI && offsetof(struct uwr_work, before) == UWR_BEFORE &&
               offsetof(struct uwr_work, after) == UWR_AFTER && offsetof(struct uwr_work, done) == UWR_DONE &&
               sizeof(struct uwr_row) == 132 && offsetof(struct uwr_packet, rows) == 172 &&
               sizeof UWR_PACKET <= ACCU_probe_packet_BYTES, "Warm redirect work and export layout");

static bool uwr_backing(uintptr_t destination, const uint32_t *image, unsigned bytes)
{
    const volatile uint32_t *const backing = UncachedAddr((const void *)destination);
    for (unsigned i = 0; i < bytes / sizeof *image; ++i)
        if (backing[i] != image[i])
            return false;
    return true;
}

static void uwr_visit(const struct uwr_packet *p, struct uwr_row *r)
{
    struct uwr_work *const w = p->profile == UWR_FIXED_WORK ? (void *)ACCU_SCRATCH(fill_end_work) : &r->w;
    const uint32_t entry = UWR_SOURCE | (r->alias ? 0x20000000u : 0);
    const uint32_t target = UWR_TARGET + UWR_MARK_PC - 4 * r->phase;
    *w = (struct uwr_work){.entry = entry, .target = target};
    ((void (*)(struct uwr_work *))UWR_RUNNER)(w);
    if (w != &r->w)
        r->w = *w;
    if (!w->done) {
        r->errors |= BAD_APERTURE;
        return;
    }

    const uint32_t span = w->count[3] - w->count[2];
    const uint32_t opening = w->opening - w->count[2];
    const uint32_t age = w->count[2] - w->ri[1];
    if (!accu_count_phase_cycles(w->count, &r->cycles) || span > 1024 || opening > span ||
        (w->ri[2] & 0x30000) != 0x30000 || w->ri[3] != w->ri[2] ||
        w->ri[1] - w->ri[0] > 128 || age < p->age || age > p->age + 32)
        r->errors |= BAD_APERTURE;
    if (w->delay != (r->arm == UWR_SLOT_MARK ? UWR_SLOT : UWR_SEED) || w->route != UWR_SEED ||
        w->target_mark != UWR_TARGET_MARK || w->destination != target || w->link != entry + UWR_DELAY + 4 ||
        w->inner != w->late || (r->arm == UWR_NOP ? w->inner != UWR_SEED : w->inner - w->count[2] > opening))
        r->errors |= BAD_VALUE;

    const uint32_t addresses[] = {UWR_SOURCE, UWR_TARGET, UWR_TARGET + ICF_LINE_BYTES};
    for (unsigned i = 0; i < 3; ++i)
        if (!tag(w->before[i], addresses[i]) || !tag(w->after[i], addresses[i]))
            r->errors |= BAD_TAG;
}

static bool uwr_matched(const struct uwr_row *a, const struct uwr_row *b)
{
    const struct uwr_work *const x = &a->w, *const y = &b->w;
    return x->ri[2] == y->ri[2] && x->count[2] - x->ri[1] <= y->count[2] - y->ri[0] &&
           y->count[2] - y->ri[1] <= x->count[2] - x->ri[0];
}

/* The destination is warm. Use the matched paths to separate the redirect into
 * cached code from the cost of fetching the uncached instructions leading up to
 * it. */
static void uwr_grade(struct accu_result *result, struct uwr_packet *p)
{
    /* The warmed tail of gap zero costs three CPU clocks on both
       aliases. Earlier positions add one clock per cached opcode
       or 33 clocks per uncached opcode. Removing the target runway
       leaves one CPU clock of independent Count rounding. */
    static const uint8_t tail[UWR_ALIASES][UWR_ARMS] = {
        {0, 3, 4, 5, 6, 1, 3},
        {0, 3, 36, 69, 102, 1, 3},
    };
    const struct uwr_row *cached[VISITS][UWR_ARMS][ICF_PHASES] = {0};
    for (unsigned i = 0; i < p->complete; ++i) {
        const struct uwr_row *const r = &p->rows[i];
        if (!r->alias)
            cached[r->visit][r->arm][r->phase] = r;

        if (!r->alias)
            accu_timing_check(result, (int32_t)r->cycles - r->phase, 14, 14);
        accu_timing_check(result, r->w.count[3] - r->w.opening, 2, 3);
        if (r->arm != UWR_NOP) {
            const int32_t ticks = 2 * (int32_t)(r->w.opening - r->w.inner) - r->phase;
            accu_timing_check(result, ticks, tail[r->alias][r->arm] - 1, tail[r->alias][r->arm] + 1);
        }
    }
    for (unsigned i = 0; i < p->complete; ++i) {
        struct uwr_row *const r = &p->rows[i];

        if (!r->alias)
            continue;
        const struct uwr_row *const base = cached[r->visit][r->arm][r->phase];
        if (!base || !uwr_matched(r, base)) {
            r->errors |= BAD_APERTURE;
            p->flags |= BAD_APERTURE;
            continue;
        }
        /* Outer service can move before the timestamp without
           changing this retained tail. Compare the late spans. */
        if (r->arm != UWR_NOP) {
            const int32_t observed = (int32_t)(r->w.opening - r->w.inner) -
                                     (int32_t)(base->w.opening - base->w.inner);
            const int32_t want = (tail[UWR_UNCACHED][r->arm] - tail[UWR_CACHED][r->arm]) / 2;
            accu_timing_check(result, observed, want - 1, want + 1);
        }
    }
    if (p->flags)
        accu_exact(result, p->flags, 0);
}

static void uwr_grade_history(struct accu_result *result, const struct uwr_packet *p)
{
    for (unsigned i = 0; i < p->complete; ++i) {
        const struct uwr_row *const r = &p->rows[i];
        /* The 102-clock gap-three tail, five runway slots and five
           cached return clocks place the two stamps 112 clocks apart. */
        const unsigned clocks = 2 * (r->w.count[3] - r->w.inner);
        accu_timing_check(result, clocks, 112, 112);
    }
}

static void uwr_capture(struct accu_result *result)
{
    struct uwr_packet *const p = &UWR_PACKET;
    p->elapsed = TICKS_READ() - p->elapsed;
    if (result->kind != ACCU_FAULT) {
        accu_exact(result, p->flags, 0);
        accu_exact(result, p->complete, p->expected);
        if (!p->flags && p->complete == p->expected) {
            if (p->profile >= UWR_PREDECESSOR)
                uwr_grade_history(result, p);
            else
                uwr_grade(result, p);
        }
    }

    accu_probe_capture(UWR_ID, p, offsetof(struct uwr_packet, rows) + p->complete * sizeof(struct uwr_row));
}

static void uwr_install(unsigned arm, uint32_t image[UWR_BODY_BYTES / 4])
{
    memcpy(image, uwr_source, UWR_BODY_BYTES);
    if (arm != UWR_NOP) {
        const unsigned slot = arm == UWR_SLOT_COUNT ? UWR_DELAY :
            UWR_JALR - 4 * (arm == UWR_SLOT_MARK ? 1 : arm - UWR_GAP0 + 1);
        image[slot / 4] = *uwr_stamp_opcode;
    }
    if (arm == UWR_SLOT_MARK)
        image[UWR_DELAY / 4] = *uwr_slot_opcode;
    accu_install_code((void *)UWR_SOURCE, image, UWR_BODY_BYTES);
}

static void uwr_history(struct uwr_packet *p)
{
    /* The target call always uses the same uncached image and runway.
       Vary the last call's mirror and runway, and whether the images
       were reinstalled between the two calls. */
    uint32_t image[UWR_BODY_BYTES / 4];
    uwr_install(UWR_GAP3, image);
    for (unsigned visit = 0; visit < VISITS; ++visit)
        for (unsigned n = 0; n < UWR_HISTORY_REPEATS; ++n)
            for (unsigned i = 0; i < UWR_HISTORY_ARMS; ++i) {
                const unsigned arm = visit ? UWR_HISTORY_ARMS - 1 - i : i;
                struct uwr_row *const r = &p->rows[p->complete++];
                *r = (struct uwr_row){.arm = UWR_GAP3, .phase = (arm & 2) ? ICF_PHASES - 1 : 0,
                                      .alias = arm & 1};
                uwr_visit(p, r);
                const unsigned errors = r->errors;
                if (arm & 4)
                    accu_install_code((void *)UWR_SOURCE, image, sizeof image);
                *r = (struct uwr_row){.visit = visit, .arm = UWR_GAP3, .phase = ICF_PHASES - 1,
                                     .alias = UWR_UNCACHED};
                uwr_visit(p, r);
                r->errors |= errors;
                p->flags |= r->errors;
            }
    if (!uwr_backing(UWR_SOURCE, image, sizeof image))
        p->flags |= BAD_BACKING;
}

static void uwr_test(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    struct uwr_packet *const p = &UWR_PACKET;
    const unsigned profile = accu_test_argument();
    *p = (struct uwr_packet){
        .magic = UWR_MAGIC, .version = 2, .stride = sizeof(struct uwr_row),
        .expected = profile >= UWR_PREDECESSOR ? UWR_HISTORY_ROWS : UWR_ROWS,
        .profile = profile, .elapsed = TICKS_READ(), .runner = UWR_RUNNER, .source = UWR_SOURCE, .target = UWR_TARGET,
        .open_pc = UWR_PC(uwr_outer_open), .close_pc = UWR_PC(uwr_outer_close), .age = UWR_AGE,
        .source_size = UWR_BODY_BYTES, .target_size = UWR_TARGET_BYTES,
    };
    accu_after_cleanup(uwr_capture);
    accu_probe_save_video();
    accu_on_cleanup(accu_probe_restore_video);

    if (!accu_probe_quiet_ntsc_video() ||
        (profile >= UWR_PREDECESSOR && !accu_rdp_entry_phase(&p->origin))) {
        p->flags |= BAD_DEVICE;
        return;
    }
    p->before = snapshot();
    if (!quiet(p->before) || !(p->before.refresh & 0x20000)) {
        p->flags |= BAD_DEVICE;
        return;
    }
    accu_install_code((void *)UWR_RUNNER, uwr_runner, UWR_RUNNER_BYTES);
    accu_install_code((void *)UWR_TARGET, uwr_target, UWR_TARGET_BYTES);

    const uint32_t status = C0_STATUS();
    C0_WRITE_STATUS(status & ~1u);
    uint32_t tag_lo, tag_hi;
    __asm__ volatile("mfc0 %0,$28; mfc0 %1,$29" : "=r"(tag_lo), "=r"(tag_hi));
    if (profile >= UWR_PREDECESSOR)
        uwr_history(p);
    else for (unsigned visit = 0; visit < VISITS; ++visit) {
        const bool reverse = visit ^ p->profile;
        for (unsigned i = 0; i < UWR_ARMS; ++i) {
            const unsigned arm = reverse ? UWR_ARMS - 1 - i : i;
            uint32_t image[UWR_BODY_BYTES / 4];
            uwr_install(arm, image);
            for (unsigned j = 0; j < ICF_PHASES * UWR_ALIASES; ++j) {
                const unsigned cell = reverse ? ICF_PHASES * UWR_ALIASES - 1 - j : j;
                struct uwr_row *const r = &p->rows[p->complete++];
                *r = (struct uwr_row){.visit = visit, .alias = cell % UWR_ALIASES, .arm = arm,
                                      .phase = cell / UWR_ALIASES};
                uwr_visit(p, r);
                p->flags |= r->errors;
            }
            if (!uwr_backing(UWR_SOURCE, image, sizeof image))
                p->flags |= BAD_BACKING;
        }
    }
    __asm__ volatile("mtc0 %0,$28; mtc0 %1,$29; nop; nop; nop" :: "r"(tag_lo), "r"(tag_hi) : "memory");

    C0_WRITE_STATUS(status);
    if (!uwr_backing(UWR_RUNNER, uwr_runner, UWR_RUNNER_BYTES) ||
        !uwr_backing(UWR_TARGET, uwr_target, UWR_TARGET_BYTES))
        p->flags |= BAD_BACKING;
    p->after = snapshot();
    if (!quiet(p->after) || ((p->before.refresh ^ p->after.refresh) & ~0x10000u))
        p->flags |= BAD_DEVICE;

}

static const struct accu_parameter_range uwr_ranges[] = {
    {1, 1, 1, "Reverse-first reciprocal sweep"},
    {UWR_PREDECESSOR, UWR_PREDECESSOR, 1, "Matched previous-call history"},
    {UWR_FIXED_WORK, UWR_FIXED_WORK, 1, "Matched previous-call history with fixed work record"},
};
static const struct accu_parameters uwr_parameters = {.ranges = uwr_ranges, .range_count = sizeof uwr_ranges / sizeof *uwr_ranges};
const struct accu_test_meta accu_meta_2516 = {.parameters = &uwr_parameters};
