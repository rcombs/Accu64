#include "hit_cache_maintenance_layout.h"
#include "fault.h"
#include "probe_capture.h"
#include "probe_devices.h"
#include "refresh.h"
#include "report.h"
#include "scratch_code.h"
#include "test_policy.h"

#include <rdk.h>

/* Score tables are read after sampling, while the test overlay is loaded. */
#define HCM_SCORE_DATA __attribute__((section(".rodata.accu64.after_timing.hit_cache_scores")))

enum {
    ID = 2508, MAGIC = 0x48434d31, /* HCM1 */
    HWI_MAGIC = 0x48574931, /* HWI1 */
    HWI_FORWARD = 6, HWI_REVERSE = 7, HWI_SHORT = 5, HWI_OPS = 3,
    VISITS = 2, PROFILES = 2, FULL = 1,
    INVALID = 0, MATCHED, MISMATCHED,
    BAD_SETUP = 1, BAD_PHASE = 2, BAD_TAG = 4, BAD_BACKING = 8, BAD_FETCH = 16, BAD_TIMING = 32,
    BANK = 0x10000, ENABLE = 0x20000, TAG_MASK = 0xffffffc0, I_VALID = 0x80, D_VALID = 0xc0,
};
enum {
    D_INVALID_ONE, D_CLEAN_ONE, D_MISS_ONE, D_DIRTY_ONE,
    D_INVALID_TRAIN, D_CLEAN_TRAIN, D_MISS_TRAIN, D_ONE_LATE, D_ADJACENT, D_SPACED,
    I_INVALID, I_MISMATCHED, I_MATCHED, SHAPES,
    D_INVALID_SHORT = SHAPES, D_CLEAN_SHORT, D_MISS_SHORT, ALL_SHAPES,
};
struct shape { uint32_t instruction, state, lines, dirty; };
static const struct shape shapes[ALL_SHAPES] = {
    [D_INVALID_ONE] = {0, INVALID, 1, 0},
    [D_CLEAN_ONE]   = {0, MATCHED, 1, 0},
    [D_MISS_ONE]    = {0, MISMATCHED, 1, 1},
    [D_DIRTY_ONE]   = {0, MATCHED, 1, 1},
    [D_INVALID_TRAIN] = {0, INVALID, HCM_D_LINES, 0},
    [D_CLEAN_TRAIN] = {0, MATCHED, HCM_D_LINES, 0},
    [D_MISS_TRAIN]  = {0, MISMATCHED, HCM_D_LINES, 0xfu << 21},
    [D_ONE_LATE]    = {0, MATCHED, HCM_D_LINES, 1u << 24},
    [D_ADJACENT]    = {0, MATCHED, HCM_D_LINES, 0xfu << 21},
    [D_SPACED]      = {0, MATCHED, HCM_D_LINES, 0x01010101u},
    [I_INVALID]    = {1, INVALID, HCM_I_LINES, 0},
    [I_MISMATCHED] = {1, MISMATCHED, HCM_I_LINES, 0},
    [I_MATCHED]    = {1, MATCHED, HCM_I_LINES, 0},
    [D_INVALID_SHORT] = {0, INVALID, HWI_SHORT, 0},
    [D_CLEAN_SHORT]   = {0, MATCHED, HWI_SHORT, 0},
    [D_MISS_SHORT]    = {0, MISMATCHED, HWI_SHORT, 0xf},
};
static const uint8_t compact[] = {D_INVALID_ONE, D_MISS_ONE, D_DIRTY_ONE, D_ADJACENT, D_SPACED, I_MISMATCHED, I_MATCHED};
static const uint8_t hwi_shapes[] = {
    D_INVALID_ONE, D_CLEAN_ONE, D_MISS_ONE, D_DIRTY_ONE,
    D_INVALID_SHORT, D_CLEAN_SHORT, D_MISS_SHORT,
    D_INVALID_TRAIN, D_CLEAN_TRAIN, D_MISS_TRAIN, D_ONE_LATE, D_ADJACENT, D_SPACED,
};
static const uint16_t leads[PROFILES] = {384, 1536};
enum { ROWS = VISITS * PROFILES * SHAPES * 2, GUARD_WORDS = 4 };

struct plan {
    uint32_t target, resident, lines, stride, dirty, instruction, age;
};
struct trace {
    uint32_t edge_lo, edge_hi, edge_ri, prior_ri, final_ri, gate, open, issue, sync, ordered, value;
    uint32_t next_lo, next_hi, next_value, next_tag;
    uint32_t pre[HCM_D_LINES], post[HCM_D_LINES];
};
struct row {
    uint32_t visit, lead, shape, active, flags, backing_errors;
    struct trace trace;
};
struct bus {
    uint32_t control, h_start, v_start, h_sync, v_sync, leap, ri, busy;
};
struct packet {
    uint32_t magic, version, profile, count, expected, stride, flags, elapsed;
    uint32_t code, slot, data, peer, text, alt;
    struct bus saved, before, after, restored;
    struct row rows[ROWS];
};

enum {
    ACCU_hcm_code_OFFSET = HCM_CODE_OFFSET, ACCU_hcm_code_BYTES = HCM_CODE_BYTES,
    ACCU_hcm_data_OFFSET = HCM_DATA_OFFSET - 16, ACCU_hcm_data_BYTES = HCM_D_LINES * 16 + 32,
    ACCU_hcm_peer_OFFSET = HCM_PEER_OFFSET - 16, ACCU_hcm_peer_BYTES = HCM_D_LINES * 16 + 32,
    ACCU_hcm_text_OFFSET = HCM_TEXT_OFFSET, ACCU_hcm_text_BYTES = HCM_I_LINES * 32,
    ACCU_hcm_alt_OFFSET = HCM_ALT_OFFSET, ACCU_hcm_alt_BYTES = HCM_I_LINES * 32,
};
ACCU_SCRATCH_CHECK(hcm_code, HCM_CODE_BYTES, 32);
ACCU_SCRATCH_CHECK(hcm_data, HCM_D_LINES * 16 + 32, 16);
ACCU_SCRATCH_CHECK(hcm_peer, HCM_D_LINES * 16 + 32, 16);
ACCU_SCRATCH_CHECK(hcm_text, HCM_I_LINES * 32, 32);
ACCU_SCRATCH_CHECK(hcm_alt, HCM_I_LINES * 32, 32);
ACCU_SCRATCH_BEFORE(hcm_code, hcm_data);
ACCU_SCRATCH_BEFORE(hcm_data, hcm_peer);
ACCU_SCRATCH_BEFORE(hcm_peer, hcm_text);
ACCU_SCRATCH_BEFORE(hcm_text, hcm_alt);
ACCU_SCRATCH_BEFORE(hcm_alt, probe_packet);
_Static_assert(HCM_PEER_OFFSET - HCM_DATA_OFFSET == 0x2000 &&
               HCM_ALT_OFFSET - HCM_TEXT_OFFSET == 0x4000 &&
               (HCM_TEXT_OFFSET & 0x3fff) + HCM_I_LINES * 32 <= (HCM_CODE_OFFSET & 0x3fff),
               "Congruent operands and disjoint warmed instruction indices");
_Static_assert(sizeof(struct plan) == 28 && offsetof(struct plan, age) == HCM_PLAN_AGE &&
               sizeof(struct trace) == HCM_TRACE_BYTES && offsetof(struct trace, pre) == HCM_PRE &&
               offsetof(struct trace, next_lo) == HCM_NEXT_LO &&
               sizeof(struct row) == 284 && offsetof(struct packet, rows) == 184 &&
               sizeof hwi_shapes * PROFILES * HWI_OPS <= ROWS &&
               sizeof(struct packet) <= ACCU_probe_packet_BYTES, "HCM1 sampler and packet layout");

#define PACKET (*(volatile struct packet *)UncachedAddr(ACCU_SCRATCH(probe_packet)))
extern const uint32_t hcm_image[], hcm_end[], hcm_ops[], hcm_text[], hcm_alt[];
extern const uint32_t hwi_image[], hwi_end[];
typedef void hcm_worker(volatile struct trace *, const struct plan *);
static volatile const uint32_t *const vi = (void *)0xa4400000u;
static volatile const uint32_t *const ri = (void *)0xa4700010u;

static struct bus snapshot(void)
{
    return (struct bus){vi[0], vi[9], vi[10], vi[7], vi[6], vi[8], *ri, accu_refresh_devices_busy()};
}

static bool quiet(const volatile struct bus *b)
{
    return !b->control && !b->h_start && b->v_start == 0x03ff0000 &&
           b->h_sync == 3093 && b->v_sync == 525 && b->leap == 0x0c150c15 &&
           (b->ri & ENABLE) && !b->busy;
}

static uint32_t seed(uintptr_t addr)
{
    return 0xc32d8597u ^ ((uint32_t)addr << 1);
}

static void fill(uint32_t *base)
{
    volatile uint32_t *const ram = UncachedAddr(base - GUARD_WORDS);
    for (unsigned i = 0; i < ACCU_hcm_data_BYTES / 4; ++i)
        ram[i] = seed((uintptr_t)(base - GUARD_WORDS + i));
}

static unsigned backing_errors(const uint32_t *base, uint32_t written)
{
    volatile const uint32_t *const ram = UncachedAddr(base - GUARD_WORDS);
    unsigned errors = 0;
    for (unsigned i = 0; i < ACCU_hcm_data_BYTES / 4; ++i) {
        const unsigned line = i / 4;
        const bool changed = i % 4 == 0 && line >= 1 && (written & (1u << (line - 1)));
        errors += ram[i] != (changed ? HCM_DIRTY_WORD : seed((uintptr_t)(base - GUARD_WORDS + i)));
    }
    return errors;
}

static uint32_t tag(uint32_t addr, unsigned state)
{
    return ((addr & 0x1ffff000u) >> 4) | state;
}

static bool hwi_profile(unsigned profile)
{
    return profile == HWI_FORWARD || profile == HWI_REVERSE;
}

static bool count_pair(uint32_t diff)
{
    return diff == 1 || diff == 2;
}

static void measure(volatile struct row *r, bool halves)
{
    const struct shape *const s = &shapes[r->shape];
    const uint32_t primary = ACCU_SCRATCH_BASE + (s->instruction ? HCM_TEXT_OFFSET : HCM_DATA_OFFSET);
    const uint32_t alias = ACCU_SCRATCH_BASE + (s->instruction ? HCM_ALT_OFFSET : HCM_PEER_OFFSET);
    uint32_t *const data = (void *)(uintptr_t)(ACCU_SCRATCH_BASE + HCM_DATA_OFFSET);
    uint32_t *const peer = (void *)(uintptr_t)(ACCU_SCRATCH_BASE + HCM_PEER_OFFSET);
    const struct plan plan = {
        primary, s->state == INVALID ? 0 : s->state == MATCHED ? primary : alias,
        s->lines, s->instruction ? 32 : 16, s->dirty, s->instruction, r->lead,
    };

    const unsigned opcode = r->active == 2 ? 3 : !r->active ? 0 : s->instruction ? 2 : 1;
    if (!s->instruction) {
        fill(data);
        fill(peer);
    }
    accu_install_code(ACCU_SCRATCH(hcm_code) + HCM_SLOT, hcm_ops + opcode, sizeof(uint32_t));
    ((hcm_worker *)ACCU_SCRATCH(hcm_code))(&r->trace, &plan);

    const volatile struct trace *t = &r->trace;
    if (!(t->edge_ri & BANK) || (t->edge_ri ^ t->prior_ri) != BANK ||
        ((t->edge_ri ^ PACKET.before.ri) & ~BANK) || t->final_ri != t->edge_ri ||
        !((t->edge_hi - t->edge_lo) && t->edge_hi - t->edge_lo <= 80) ||
        t->gate != t->edge_hi + plan.age || t->open - t->gate > 12 ||
        t->issue - t->open > 512 || t->sync - t->issue > 8 || t->ordered - t->sync > 160)
        r->flags |= BAD_PHASE;
    if (halves && (!count_pair(t->open - t->next_lo) || !count_pair(t->sync - t->issue) ||
                   !count_pair(t->next_hi - t->ordered)))
        r->flags |= BAD_PHASE;

    for (unsigned i = 0; i < s->lines; ++i) {
        const uint32_t pre = t->pre[i] & TAG_MASK, post = t->post[i] & TAG_MASK;
        const unsigned valid = s->instruction ? I_VALID : D_VALID;
        const bool invalidated = (s->instruction || r->active == 2) && r->active && s->state == MATCHED;
        if (s->state == INVALID ? (pre & D_VALID) || pre != post :
            pre != tag(plan.resident + plan.stride * i, valid) || post != (invalidated ? pre & ~valid : pre))
            r->flags |= BAD_TAG;
    }
    const uint32_t last = primary + plan.stride * (s->lines - 1);

    if (s->instruction) {
        if (t->value != hcm_text[0] || t->next_value != HCM_MARKER ||
            (t->next_tag & TAG_MASK) != tag(last, I_VALID))
            r->flags |= BAD_FETCH;
    } else {
        const uint32_t written = r->active && s->state == MATCHED ? s->dirty : 0;
        r->backing_errors = backing_errors(data, written) + backing_errors(peer, 0);
        const uint32_t expected = (written & (1u << (s->lines - 1))) ? HCM_DIRTY_WORD : seed(last);
        if (r->backing_errors || t->value != expected)
            r->flags |= BAD_BACKING;
    }
}

static void hwi_score(struct accu_result *result, const volatile struct packet *p)
{
    for (unsigned i = 0; i < p->count; ++i) {
        const volatile struct row *const row = &p->rows[i];
        const volatile struct trace *const t = &row->trace;
        const struct shape *const s = &shapes[row->shape];
        const int open_half = 2 - (int)(t->open - t->next_lo);
        const int issue_half = (int)(t->sync - t->issue) - 1;
        const int ordered_half = (int)(t->next_hi - t->ordered) - 1;
        const int issue = 2 * (int)(t->issue - t->open) + issue_half - open_half;
        const int read = 2 * (int)(t->ordered - t->sync) + ordered_half - (1 - issue_half);
        const int dirty = row->active && s->state == MATCHED ? __builtin_popcount(s->dirty) : 0;
        const int clean_invalidate = row->active == 2 && s->state == MATCHED ? (int)s->lines - dirty : 0;
        /* CACHE adds a four-clock lookup to each trip. Dirty hits pay
           six more clocks. A clean 0x15 hit adds two clocks for invalidation. */
        const int clocks = 1 + (int)s->lines * (row->active ? 8 : 4) + 6 * dirty + 2 * clean_invalidate;
        accu_timing_check(result, issue, clocks, clocks);
        if (row->active && row->shape == D_ADJACENT)
            accu_timing_check(result, read, 60, 80);
        else
            accu_timing_check(result, read, 34, 56);
    }
}

static int32_t loop_count(const volatile struct trace *t)
{
    return (int32_t)(t->issue - t->open);
}

/* Measure the interval after SYNC through the ordered access. This isolates work
 * still visible to the CPU after the synchronization point. */
static int32_t ordered_tail(const volatile struct trace *t)
{
    return (int32_t)(t->ordered - t->sync);
}

static void score(struct accu_result *result, const volatile struct packet *p)
{
    /* Measure each operation against a NOP at its own PC. These
       windows include CP0 Count rounding at both loop endpoints. */
    static const uint8_t issue_delta[SHAPES][2] = {
        [D_INVALID_ONE] = {1, 4}, [D_CLEAN_ONE] = {1, 4}, [D_MISS_ONE] = {1, 4}, [D_DIRTY_ONE] = {4, 7},
        [D_INVALID_TRAIN] = {47, 53}, [D_CLEAN_TRAIN] = {47, 53}, [D_MISS_TRAIN] = {47, 53},
        [D_ONE_LATE] = {51, 56}, [D_ADJACENT] = {59, 65}, [D_SPACED] = {59, 65},
        [I_INVALID] = {30, 35}, [I_MISMATCHED] = {30, 35}, [I_MATCHED] = {43, 48},
    };
    const unsigned cohorts = VISITS * (p->profile == FULL ? PROFILES : 1);
    const unsigned cells = p->count / cohorts;
    for (unsigned cohort = 0; cohort < cohorts; ++cohort) {
        const volatile struct trace *adjacent = NULL, *spaced = NULL;

        for (unsigned i = 0; i < cells; i += 2) {
            const volatile struct row *r = &p->rows[cohort * cells + i];
            const volatile struct row *active = r->active ? r : r + 1;
            const volatile struct row *sham = r->active ? r + 1 : r;
            const volatile struct trace *const a = &active->trace, *const n = &sham->trace;
            const unsigned shape = active->shape;
            const int32_t nominal = 2 * (int32_t)shapes[shape].lines;
            accu_timing_check(result, loop_count(n), nominal, nominal + 1);
            accu_timing_check(result, loop_count(a) - loop_count(n), issue_delta[shape][0], issue_delta[shape][1]);
            accu_timing_check(result, a->sync - a->issue, 1, 1);
            accu_timing_check(result, n->sync - n->issue, 1, 1);
            accu_timing_check(result, ordered_tail(n), 18, 26);
            if (shape == D_ADJACENT) {
                adjacent = a;
                accu_timing_check(result, ordered_tail(a), 32, 40);
            } else if (shape == D_SPACED) {
                spaced = a;
                accu_timing_check(result, ordered_tail(a), 18, 24);
            } else {
                accu_timing_check(result, ordered_tail(a), 18, 28);
            }
            if (shape == D_DIRTY_ONE || shape == D_ONE_LATE)
                accu_timing_check(result, ordered_tail(a) - ordered_tail(n), 0, 7);
            if (shapes[shape].instruction) {
                const int32_t next_a = a->next_hi - a->next_lo;
                const int32_t next_n = n->next_hi - n->next_lo;
                accu_timing_check(result, next_a, 23, 28);
                if (shape == I_MATCHED)
                    accu_timing_check(result, next_n, 2, 3);
                else {
                    accu_timing_check(result, next_n, 23, 28);
                    accu_timing_check(result, next_a - next_n, -3, 3);
                }
            }
        }

        accu_timing_check(result, loop_count(adjacent) - loop_count(spaced), -3, 3);
        accu_timing_check(result, ordered_tail(adjacent) - ordered_tail(spaced), 10, 21);
    }
}

static void capture(struct accu_result *result)
{
    volatile struct packet *const p = &PACKET;
    p->elapsed = TICKS_READ() - p->elapsed;
    p->restored = snapshot();
    if (p->count != p->expected ||
        p->saved.control != p->restored.control || p->saved.h_start != p->restored.h_start ||
        p->saved.v_start != p->restored.v_start || p->saved.h_sync != p->restored.h_sync ||
        p->saved.v_sync != p->restored.v_sync || p->saved.leap != p->restored.leap ||
        ((p->saved.ri ^ p->restored.ri) & ~BANK) || p->restored.busy)
        p->flags |= BAD_SETUP;

    if (p->flags && result->kind != ACCU_FAULT)
        accu_exact(result, p->flags, 0);
    if (!p->flags && result->kind != ACCU_FAULT) {
        if (hwi_profile(p->profile))
            hwi_score(result, p);
        else
            score(result, p);
        if (accu_has_timing(result) && accu_outside(result))
            p->flags |= BAD_TIMING;
    }
    accu_probe_capture(ID, ACCU_SCRATCH(probe_packet),
                       offsetof(struct packet, rows) + p->count * sizeof(struct row));
}

#include "hit_writeback_prior_page.inc"
#include "hit_writeback_fetch.inc"
#include "hit_writeback_cold_loop.inc"
#include "hit_writeback_mi.inc"
#include "dirty_victim_retry.inc"
#include "hit_writeback_return.inc"

static void run(struct accu_result *result)
{
    const unsigned profile = accu_test_argument();
    if (profile == HCL_FORWARD || profile == HCL_REVERSE) {
        hcl_run(result, profile);
        return;
    }
    if (profile == HWP_SCOPE) {
        hwp_run(result);
        return;
    }
    if (profile == HWF_SCOPE) {
        hwf_run(result, true);
        return;
    }
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }

    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    const bool full = profile == FULL;
    const bool halves = hwi_profile(profile);
    const unsigned shape_count = halves ? sizeof hwi_shapes : full ? SHAPES : sizeof compact;
    const unsigned modes = halves ? HWI_OPS : 2;
    const unsigned cells = shape_count * (full || halves ? PROFILES : 1) * modes;
    const unsigned visits = halves ? 1 : VISITS;
    data_cache_hit_writeback_invalidate(ACCU_SCRATCH(probe_packet), sizeof PACKET);
    volatile struct packet *const p = &PACKET;
    *p = (struct packet){
        .magic = halves ? HWI_MAGIC : MAGIC, .version = 1, .profile = halves ? profile : full,
        .expected = visits * cells, .stride = sizeof(struct row),
        .elapsed = TICKS_READ(), .code = HCM_CODE, .slot = HCM_CODE + HCM_SLOT,
        .data = ACCU_SCRATCH_BASE + HCM_DATA_OFFSET, .peer = ACCU_SCRATCH_BASE + HCM_PEER_OFFSET,
        .text = ACCU_SCRATCH_BASE + HCM_TEXT_OFFSET, .alt = ACCU_SCRATCH_BASE + HCM_ALT_OFFSET,
        .saved = snapshot(),
    };

    accu_probe_save_video();
    accu_on_cleanup(accu_probe_restore_video);
    accu_after_cleanup(capture);
    const uint32_t *const image = halves ? hwi_image : hcm_image;
    const uint32_t *const end = halves ? hwi_end : hcm_end;
    const unsigned bytes = (end - image) * sizeof(uint32_t);
    if (p->saved.busy || bytes > HCM_CODE_BYTES || !accu_probe_quiet_ntsc_video()) {
        p->flags = BAD_SETUP;
        return;
    }
    p->before = snapshot();

    if (!quiet(&p->before) || ((p->before.ri ^ p->saved.ri) & ~BANK)) {
        p->flags = BAD_SETUP;
        return;
    }

    data_cache_hit_writeback_invalidate(ACCU_SCRATCH(hcm_data), ACCU_hcm_data_BYTES);
    data_cache_hit_writeback_invalidate(ACCU_SCRATCH(hcm_peer), ACCU_hcm_peer_BYTES);
    if (!halves) {
        accu_install_code(ACCU_SCRATCH(hcm_text), hcm_text, ACCU_hcm_text_BYTES);
        accu_install_code(ACCU_SCRATCH(hcm_alt), hcm_alt, ACCU_hcm_alt_BYTES);
    }
    accu_install_code(ACCU_SCRATCH(hcm_code), image, bytes);

    for (unsigned pass = 0; pass < visits; ++pass) {
        const unsigned visit = pass ^ (profile == HWI_REVERSE);
        for (unsigned slot = 0; slot < cells; ++slot) {
            const unsigned n = visit ? cells - 1 - slot : slot;
            const unsigned index = n / modes % shape_count;
            volatile struct row *const r = &p->rows[p->count++];
            *r = (struct row){.visit = visit, .lead = leads[n / (modes * shape_count)],
                              .shape = halves ? hwi_shapes[index] : full ? index : compact[index],
                              .active = n % modes};
            measure(r, halves);
            p->flags |= r->flags;
        }
    }
    p->after = snapshot();

    if (!quiet(&p->after) || ((p->after.ri ^ p->before.ri) & ~BANK))
        p->flags |= BAD_SETUP;
    accu_exact(result, p->flags, 0);
}

static const struct accu_parameter_range ranges[] = {
    {FULL, FULL, 1, "Full hit-cache cadence"},
    {HWP_SCOPE, HWP_SCOPE, 1, "Prior-page writeback and read timing"},
    {HWF_SCOPE, HCL_REVERSE, 1, "Hit writeback and sequential I-cache refill"},
    {HWI_FORWARD, HWI_REVERSE, 1, "Hit writeback-invalidate lookup and cadence"},
};
static const struct accu_parameters parameters = {.ranges = ranges, .range_count = sizeof ranges / sizeof *ranges};
const struct accu_test_meta accu_hcm_meta = {.parameters = &parameters};

ACCU_TEST_TABLE(accu_hit_cache_maintenance_tests) = {
    {ID, "cpu.hit-cache-maintenance-cadence", run,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI, .meta = &accu_hcm_meta},
    {HWF_ID, "cpu.hit-writeback-sequential-refill (CPU clocks)", hwf_compact,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI},
    {MWB_ID, "cpu.mi-after-writeback (Count)", mwb_run,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI | ACCU_TEST_RCP_PHASE_ENTRY, .meta = &accu_mwb_meta},
    {0},
};
