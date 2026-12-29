#include "fault.h"
#include "probe_capture.h"
#include "probe_devices.h"
#include "rdram_fixtures.h"
#include "refresh.h"
#include "scratch_code.h"
#include "test_policy.h"
#include "cpu/count_phase.h"
#include "sp_cpu_timing_layout.h"
#include "sp_store_phase_layout.h"
#include "sp_word_read_train_layout.h"

#include <rdk.h>
#include <stddef.h>

/* Compare the first CPU read of halted SP memory with the increment of
   15 and 95 more reads. Opcode fetch and data access share SP only for
   the canonical, uncached IMEM issuer. */
enum {
    ID = 4012, MAGIC = 0x57525431, /* WRT1 */
    PHASES = 6, FORMS = 32, LENGTHS = 3, ROWS = PHASES * FORMS * LENGTHS,
    BAD_DEVICE = 1, BAD_PHASE = 2, BAD_WORDS = 4, BAD_SIGNATURE = 8,
    BAD_OBSERVER = 16, BAD_TIMING = 32,
    CACHED_OFFSET = 0x3000, IMEM_CODE = 0xa4001200, DMEM_WORDS = 0xa4000a00,
    RI_BANK = 0x10000, RI_ENABLE = 0x20000,
    SHORT_LINE = 3,
};

#define SEED UINT32_C(0x8d387a5c)
#define GUARD UINT32_C(0x735c609b)

enum wrt_form { LOAD = 1, OBSERVE = 2, THREE_SLOTS = 4, DEPENDENT = 8, SP_ISSUER = 16 };

/* The shared #4008 runner uses this plan, warms both instruction spans
   and gates from a fresh BANK bracket. STP reads HI/LO after the sampler
   has closed, yielding two Count-only stamps around the first LW. */
struct wrt_sample {
    uint32_t stamp[6], edge[2], signature, first_end, first_open, ri, end;
};
struct wrt_plan {
    uint32_t target, data, seed, origin, phase, span;
    struct wrt_sample *sample;
};
struct wrt_state { uint32_t status, pc, full, busy, interrupt, video, ri, dpc[4]; };
struct wrt_row {
    struct wrt_sample sample;
    uint32_t cell, flags, clocks, elapsed, first, terminal, refresh_edges;
    int32_t contrast, contrast_count, first_contrast, sustained, sustained_count;
    uint32_t words[4];
};
struct wrt_packet {
    uint32_t magic, version, profile, count, flags, origin, elapsed, runner;
    uint32_t horizontal, leap;
    struct wrt_state before, after;
    struct wrt_row rows[ROWS];
    uint32_t image[WRT_BODY_BYTES / 4];
};

extern const uint32_t sp_cpu_clock[];
extern const uint32_t wrt_body[], wrt_before[], wrt_group[], wrt_tail[], wrt_end[], wrt_patches[];
extern void wrt_call(const struct wrt_plan *, uintptr_t, uint32_t *terminal);

_Static_assert(offsetof(struct wrt_plan, target) == SCT_TARGET &&
               offsetof(struct wrt_plan, data) == SCT_DATA &&
               offsetof(struct wrt_plan, seed) == SCT_SEED &&
               offsetof(struct wrt_plan, origin) == SCT_ORIGIN &&
               offsetof(struct wrt_plan, phase) == SCT_PHASE &&
               offsetof(struct wrt_plan, span) == SCT_SPAN &&
               offsetof(struct wrt_plan, sample) == SCT_SAMPLE &&
               offsetof(struct wrt_sample, edge) == SCT_EDGE &&
               offsetof(struct wrt_sample, signature) == SCT_VALUE &&
               offsetof(struct wrt_sample, first_end) == STP_OBS_LO &&
               offsetof(struct wrt_sample, first_open) == STP_OBS_HI &&
               offsetof(struct wrt_sample, ri) == STP_OBS_RI &&
               offsetof(struct wrt_sample, end) == STP_OBS_END, "Shared phase sampler layout");
_Static_assert(offsetof(struct wrt_packet, rows) == 128 && sizeof(struct wrt_row) == 116 &&
               sizeof(struct wrt_packet) <= ACCU_probe_packet_BYTES, "WRT1 packet layout");
_Static_assert(SCT_CODE_OFFSET + SCT_RUNNER_BYTES <= CACHED_OFFSET &&
               CACHED_OFFSET + WRT_BODY_BYTES <= 0x4000 &&
               IMEM_CODE + WRT_BODY_BYTES <= 0xa4002000 &&
               !(WRT_BODY_BYTES & 31), "Disjoint I-cache spans and bounded IMEM span");

static volatile const uint32_t *const sp = (void *)0xa4040000u;
static volatile const uint32_t *const pc = (void *)0xa4080000u;
static volatile const uint32_t *const mi = (void *)0xa4300008u;
static volatile uint32_t *const vi = (void *)0xa4400000u;
static volatile const uint32_t *const ri = (void *)0xa4700010u;
static volatile const uint32_t *const dpc = (void *)0xa4100000u;
static volatile uint32_t *const words = (void *)(DMEM_WORDS - 4);

/* Both issuers read the same two words. Only bit 2 feeds the next
   address, while every full returned word feeds the rolling signature. */
static const uint32_t input[4] = {GUARD, SEED, SEED ^ 4, GUARD ^ 1};
static const unsigned lengths[LENGTHS] = {1, 16, WRT_GROUPS};

static struct wrt_state state(void)
{
    return (struct wrt_state){sp[4], *pc, sp[5], sp[6], *mi & 0x21u, vi[0], *ri,
                              {dpc[0], dpc[1], dpc[2], dpc[3]}};
}

static bool quiet(struct wrt_state s)
{
    return (s.status & 0xdu) == 1 && !s.full && !s.busy && !s.interrupt &&
           !(s.video & 3) && (s.ri & RI_ENABLE) && !accu_refresh_devices_busy();
}

static unsigned make_image(uint32_t *image, unsigned groups, unsigned form)
{
    const unsigned prefix = wrt_group - wrt_body;
    const unsigned used = prefix + groups * WRT_GROUP_WORDS;
    const unsigned tail = wrt_end - wrt_tail;
    const unsigned span = (4 * (used + tail) + 31) & ~31u;
    memcpy(image, wrt_body, 4 * used);
    memcpy(image + used, wrt_tail, 4 * tail);
    memset(image + used + tail, 0, span - 4 * (used + tail));
    if (form & OBSERVE) {
        image[wrt_before - wrt_body] = wrt_patches[3];
        image[prefix + 6] = wrt_patches[4];
        image[used + 2] = wrt_patches[5];
    }
    uint32_t *slot = image + prefix;
    for (unsigned group = 0; group < groups; ++group, slot += WRT_GROUP_WORDS) {
        if (form & DEPENDENT) {
            slot[0] = wrt_patches[0];
            slot[1] = wrt_patches[1];
        }
        if (form & LOAD)
            slot[1] = wrt_patches[2];
        /* VR4300 UM §4.6.5 describes load-use interlocks. Moving the
           consumer holds instruction count and the next address PC fixed. */
        if (form & THREE_SLOTS) {
            slot[5] = slot[4];
            slot[4] = 0;
        }
    }
    return span;
}

static uint32_t signature(unsigned groups, unsigned form)
{
    uint32_t sig = 0, offset = 0;
    for (unsigned group = 0; group < groups; ++group) {
        const uint32_t value = SEED ^ offset;
        sig = (sig << 1) ^ value;
        if (form & DEPENDENT)
            offset = value & 4;
    }
    return sig;
}

static void visit(struct wrt_packet *p, unsigned groups, unsigned form,
                  uintptr_t target, unsigned span, unsigned cell)
{
    struct wrt_row *const row = &p->rows[p->count++];
    const unsigned phase = cell % PHASES;
    row->cell = cell;
    const struct wrt_plan plan = {
        .target = target, .data = DMEM_WORDS, .seed = SEED,
        .origin = p->origin, .phase = phase, .span = form & SP_ISSUER ? 0 : span,
        .sample = &row->sample,
    };
    wrt_call(&plan, p->runner, &row->terminal);
    const struct wrt_sample *const s = &row->sample;

    /* The outer triplets resolve both Count halves (VR4300 UM §6.3.3).
       No code, packet or SDK data loads inside the stamps except the
       selected issuer and demand. Long IMEM trains cross BANK edges
       with no RI reads between opening and close. */
    const uint32_t age = s->stamp[2] - s->edge[1];
    const unsigned half = s->stamp[1] - s->stamp[0] - 1;
    row->elapsed = s->stamp[3] - s->stamp[2];
    if (!accu_count_phase_cycles(s->stamp, &row->clocks) || row->clocks > 32000 ||
        s->edge[1] - s->edge[0] > 128 || age < SCT_RI_AGE || age > SCT_RI_AGE + 64 ||
        2 * ((s->stamp[2] - p->origin) % 3u) + half != phase ||
        ((s->ri ^ p->before.ri) & ~RI_BANK) || s->end - s->stamp[5] > 1024)
        row->flags |= BAD_PHASE;
    /* Conservative lower periods from the RFH1 BANK brackets at these
       geometries. Count every following opportunity the outer window
       can reach from the leading edge of the launch bracket. */
    if (!(row->flags & BAD_PHASE))
        row->refresh_edges = (s->stamp[3] - s->edge[0]) / (p->horizontal == 2047 ? 1949 : 2957);
    if (s->signature != signature(groups, form))
        row->flags |= BAD_SIGNATURE;
    if (form & OBSERVE) {
        row->first = s->first_end - s->first_open;
        if (s->first_open - s->stamp[2] > row->elapsed || !row->first ||
            s->first_end - s->stamp[2] >= row->elapsed ||
            row->terminal - s->stamp[2] >= row->elapsed ||
            row->terminal - s->first_end >= row->elapsed)
            row->flags |= BAD_OBSERVER;
    } else if (s->first_open || s->first_end || row->terminal) {
        row->flags |= BAD_OBSERVER;
    }
    for (unsigned i = 0; i < 4; ++i) {
        row->words[i] = words[i];
        if (row->words[i] != input[i])
            row->flags |= BAD_WORDS;
    }
    p->flags |= row->flags;
}

static void measure(struct wrt_packet *p, bool reverse)
{
    const unsigned cases = LENGTHS * FORMS;
    for (unsigned i = 0; i < 4; ++i)
        words[i] = input[i];
    __asm__ volatile("sync" ::: "memory");
    for (unsigned i = 0; i < cases; ++i) {
        const unsigned which = reverse ? cases - 1 - i : i;
        const unsigned groups = lengths[which / FORMS];
        const unsigned form = which % FORMS;
        const unsigned span = make_image(p->image, groups, form);
        const uintptr_t target = form & SP_ISSUER ? IMEM_CODE : (uintptr_t)accu_scratch + CACHED_OFFSET;
        if (form & SP_ISSUER) {
            volatile uint32_t *const code = (void *)target;
            for (unsigned word = 0; word < span / 4; ++word)
                code[word] = p->image[word];
            __asm__ volatile("sync" ::: "memory");
        } else {
            accu_install_code((void *)target, p->image, span);
        }
        for (unsigned k = 0; k < PHASES; ++k) {
            const unsigned phase = reverse ? PHASES - 1 - k : k;
            visit(p, groups, form, target, span, which * PHASES + phase);
        }
    }
}

static const struct wrt_row *lookup(const struct wrt_packet *p, unsigned cell, bool reverse)
{
    return &p->rows[reverse ? p->count - 1 - cell : cell];
}

static void score(struct accu_result *result, struct wrt_row *row, int32_t measured, int32_t lo, int32_t hi)
{
    accu_timing_check(result, measured, lo, hi);
    if (measured < lo || measured > hi)
        row->flags |= BAD_TIMING;
}

static void grade(struct accu_result *result, struct wrt_packet *p, bool reverse)
{
    /* The first-load contrast uses the same two stamps in the register
       control. A second subtraction removes the phase-matched one-read
       contrast from each train. Count and unrounded CPU clocks are kept. */
    for (unsigned i = 0; i < p->count; ++i) {
        struct wrt_row *const row = &p->rows[i];
        if ((row->cell / PHASES) & LOAD) {
            const struct wrt_row *const sham = lookup(p, row->cell - PHASES, reverse);
            row->contrast = (int32_t)row->clocks - (int32_t)sham->clocks;
            row->contrast_count = (int32_t)row->elapsed - (int32_t)sham->elapsed;
            row->first_contrast = (int32_t)row->first - (int32_t)sham->first;
        }
    }
    for (unsigned i = 0; i < p->count; ++i) {
        struct wrt_row *const row = &p->rows[i];
        const unsigned phase = row->cell % PHASES;
        const unsigned form = row->cell / PHASES % FORMS;
        const unsigned groups = lengths[row->cell / (PHASES * FORMS)];
        const bool imem = form & SP_ISSUER;
        const bool load = form & LOAD;
        const int32_t basis = imem ? 575 - phase % 3 + 270 * (groups - 1) : 24 + 9 * (groups - 1);
        const int32_t excess = load ? 27 * groups + (!imem && phase % 3 == 2) : 0;
        int32_t expected = basis + excess;
        const int32_t budget = imem ? 3 * row->refresh_edges : 0;

        /* The first crossed opportunity at short geometry isolated one
           three-clock increment with or without data LW. Multiple
           opportunities can add multiple increments. Grade the discrete
           clock outcomes and retain the closing half and residue. */
        const int32_t residual = (int32_t)row->clocks - expected;
        const int32_t rounded = residual > 0 ? (residual + 1) / 3 * 3 : 0;
        expected += rounded <= budget ? rounded : budget;
        score(result, row, row->clocks, expected, expected);

        if (form & OBSERVE) {
            static const unsigned cached_first[2][PHASES] = {
                {4, 3, 4, 3, 4, 3}, {17, 17, 18, 17, 17, 17},
            };
            const unsigned first = imem ? (load ? 118 + (phase >= 3) : 105) : cached_first[load][phase];
            /* A single Count tap rounds by the selected half. Convert
               both exact Count comparisons to the result row's CPU unit. */
            score(result, row, 2 * row->first, 2 * first, 2 * first);
        }
        if (load) {
            const struct wrt_row *const single = lookup(p, row->cell % (FORMS * PHASES), reverse);
            const struct wrt_row *const sham = lookup(p, row->cell - PHASES, reverse);
            row->sustained = row->contrast - single->contrast;
            row->sustained_count = row->contrast_count - single->contrast_count;
            const int32_t sham_budget = imem ? 3 * sham->refresh_edges : 0;
            const int32_t tail = 27 * (groups - 1);
            score(result, row, row->contrast, excess - sham_budget, excess + budget);
            score(result, row, row->sustained, tail - sham_budget, tail + budget);
        }
        p->flags |= row->flags;
    }
}

static void test(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    if (!accu_probe_claim_sp_video(result))
        return;
    struct wrt_packet *const p = (void *)ACCU_SCRATCH(probe_packet);
    accu_probe_clear_buffers(p, offsetof(struct wrt_packet, image));
    p->magic = MAGIC;
    p->version = 3;
    p->profile = accu_test_argument();
    p->runner = (uintptr_t)accu_scratch + SCT_CODE_OFFSET;
    p->elapsed = TICKS_READ();
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    if (!accu_probe_quiet_ntsc_video())
        p->flags |= BAD_DEVICE;
    const bool short_line = p->profile == SHORT_LINE;
    if (short_line) {
        vi[7] = 2047;
        vi[8] = 0x07ff07ff;
        __asm__ volatile("sync" ::: "memory");
    }
    p->before = state();
    p->horizontal = vi[7];
    p->leap = vi[8];
    if (!quiet(p->before) || p->horizontal != (short_line ? 2047 : 3093) ||
        p->leap != (short_line ? 0x07ff07ff : 0x0c150c15))
        p->flags |= BAD_DEVICE;
    if (!accu_guard_rcp_origin(&p->origin))
        p->flags |= BAD_PHASE;
    const bool reverse = p->profile == ACCU_RECIPROCAL_REVERSE;
    if (!p->flags) {
        accu_install_code((void *)(uintptr_t)p->runner, sp_cpu_clock, SCT_RUNNER_BYTES);
        measure(p, reverse);
    }
    p->after = state();
    if (!quiet(p->after) || p->before.status != p->after.status || p->before.pc != p->after.pc ||
        ((p->before.ri ^ p->after.ri) & ~RI_BANK) || memcmp(p->before.dpc, p->after.dpc, sizeof p->after.dpc) ||
        p->horizontal != vi[7] || p->leap != vi[8])
        p->flags |= BAD_DEVICE;
    accu_exact(result, p->flags, 0);
    if (!p->flags)
        grade(result, p, reverse);
    p->elapsed = TICKS_READ() - p->elapsed;
    accu_probe_capture(ID, p, offsetof(struct wrt_packet, rows) + p->count * sizeof *p->rows);
}

static const struct accu_parameter_range ranges[] = {
    {ACCU_RECIPROCAL_FORWARD, ACCU_RECIPROCAL_REVERSE, 1, "SP read trains at all six phases in reciprocal order"},
    {SHORT_LINE, SHORT_LINE, 1, "SP read trains with a shorter refresh period"},
};
static const struct accu_parameters parameters = {.ranges = ranges, .range_count = sizeof ranges / sizeof *ranges};
const struct accu_test_meta accu_meta_4012 = {.parameters = &parameters};

ACCU_TEST_TABLE(accu_sp_word_read_train_tests) = {
    {ID, "sp.cpu-word-read-train (CPU clocks)", test,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI | ACCU_TEST_RCP_PHASE_ENTRY,
     .meta = &accu_meta_4012},
    {0},
};
