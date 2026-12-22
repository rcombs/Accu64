#include "test_policy.h"
#include "contention/device_overlap.h"
#include "memory/memory_map.h"

#include "probe_capture.h"
#include "probe_devices.h"
#include "rdp_mapped_prefix.h"
#include "rdp_test.h"

#include <rdk.h>

enum {
    ID = ACCU_RDP_POSTED_PHASE, MAGIC = 0x50535731, SOURCE = 0x520000,
    LIST_BYTES = 0x4000, PAGE_OFFSET = 0x700, HIGH_DPC = 0x800000, VISITS = 6, SLIDES = 6, SEEDS = 3, ARMS = 2 * SLIDES * SEEDS,
    NO_WRITE = 0, EARLY_WRITE = 1, LATE_WRITE = 2, ANCHORS = 3, UNKNOWN_PHASE = 3,
    PREFIX_VISITS = 3, PREFIX_SHAPES = 6, PREFIX_PRIMARY = 4, BODY_WORDS = 15,
    FULL_PREFIX = 3, BACKING_READ = 4, DISTINCT_READ = 5, LIVE_SAMPLE_OFFSET = 0x30000,
    TIMER_IRQ = 0x8000, MTC0_S6_COUNT = 0x40964800, MTC0_T0_COUNT = 0x40884800,
    READ_WORD = 0x917ba427, STORE_WORD = 0x835c26a9, SENTINEL = 0x26a99e17,
    BAD_SETUP = 1, BAD_DP = 2, BAD_DATA = 4, BAD_DMA = 8, BAD_CLOCK = 16, BAD_PAIR = 32, BAD_PREFIX_TIMING = 64,
};
struct plan { uint32_t start, end, slide, restore_bias; };
struct anchor {
    uint32_t early, open, close, next, value;
};
struct sample {
    struct anchor anchors[ANCHORS];
    uint32_t submit, submit_next, submitted;
    uint32_t current_lo, current, status_lo, status, status_hi;
    uint32_t pre, pre_next, early, open, issue, issue_next, sync, sync_next;
    uint32_t post_status, post_status_hi, post_current, post_current_hi, restore, restored;
    uint32_t start_lo, start_hi;
};
struct tuple { uint32_t start, end, current, status; };
struct row {
    uint32_t visit, active, slide, seed, failed, phase, issue_cycles, sync_cycles;
    struct sample sample;
    struct tuple before, offered, drained, terminal;
    uint32_t mi_before_fullsync, mi_dp_lo, mi_dp_hi, mi_dp, mi_ack, readback;
};
struct packet {
    uint32_t magic, version, ready, failed, rows, start, prefix, final, prime_end, target;
    uint32_t pre_to_open, seed_pc, open_pc, pairs, odd_pairs, idle_pairs;
    struct row rows_data[PREFIX_VISITS * ARMS * PREFIX_SHAPES];
};

#define report (*(struct packet *)ACCU_SCRATCH(mapped_sp_packet))
#define prefix_sample ((struct sample *)(ACCU_SCRATCH(mapped_sp_packet) + LIVE_SAMPLE_OFFSET))
static const unsigned prefix_words[PREFIX_SHAPES] = {1, 2, 4, 7, 4, 4};
_Static_assert(sizeof(struct plan) == 16 && sizeof(struct sample) == 156 && offsetof(struct sample, pre) == 92 &&
               offsetof(struct sample, open) == 104 && offsetof(struct sample, restored) == 144,
               "Posted-store assembly record layout");
_Static_assert(sizeof(struct row) == 276 && sizeof report <= LIVE_SAMPLE_OFFSET &&
               LIVE_SAMPLE_OFFSET + sizeof(struct sample) <= ACCU_mapped_sp_packet_BYTES &&
               RDP_MAPPED_COMMANDS + PAGE_OFFSET + LIST_BYTES + 8 <= ACCU_opaque_workspace_BYTES,
               "Separate ordered packet, list, and prime");
_Static_assert(SOURCE - 4 >= ACCU_EXPANSION_FIXTURE_BASE && SOURCE + 68 <= ACCU_EXPANSION_FIXTURE_END,
               "Posted-store guarded target");

extern uint32_t accu_rdp_posted_phase_seed[], accu_rdp_posted_phase_restore[];
extern const uint32_t accu_rdp_posted_phase_pre[], accu_rdp_posted_phase_open[];
extern uint32_t accu_rdp_posted_phase_body[], accu_rdp_posted_phase_body_end[];
extern const uint32_t accu_rdp_posted_prefix_templates[PREFIX_SHAPES][BODY_WORDS];
extern void accu_rdp_posted_phase_measure(struct sample *, const struct plan *);

static volatile uint32_t *const target = (void *)(0xa0000000u | SOURCE);
static volatile const uint32_t *const ai = (void *)0xa4500000u, *const vi = (void *)0xa4400000u;
static volatile const uint32_t *const pi = (void *)0xa4600010u, *const si = (void *)0xa4800018u;
static volatile const uint32_t *const refresh = (void *)0xa4700010u;
static uint32_t saved_status, saved_compare;
static bool saved_timer, inflight;

static void patch_seed(unsigned mode)
{
    accu_rdp_posted_phase_seed[0] = mode == EARLY_WRITE ? MTC0_S6_COUNT : 0;
    accu_rdp_posted_phase_seed[1] = mode == LATE_WRITE ? MTC0_S6_COUNT : 0;
    accu_rdp_posted_phase_restore[0] = mode ? MTC0_T0_COUNT : 0;
    data_cache_hit_writeback(accu_rdp_posted_phase_seed, 8);
    data_cache_hit_writeback(accu_rdp_posted_phase_restore, 4);
    inst_cache_hit_invalidate(accu_rdp_posted_phase_seed, 8);
    inst_cache_hit_invalidate(accu_rdp_posted_phase_restore, 4);
}

static void patch_body(unsigned shape)
{
    memcpy(accu_rdp_posted_phase_body, accu_rdp_posted_prefix_templates[shape],
           sizeof accu_rdp_posted_prefix_templates[0]);
    data_cache_hit_writeback(accu_rdp_posted_phase_body, BODY_WORDS * 4);
    inst_cache_hit_invalidate(accu_rdp_posted_phase_body, BODY_WORDS * 4);
}

static bool wait_range(uint32_t end);

static void cleanup(void)
{
    if (inflight) {
        if (dpc[DPC_END] == report.prefix)
            (void)wait_range(report.prefix);
        else
            (void)accu_rdp_wait_dp();
        inflight = false;
    }
    patch_seed(NO_WRITE);

    if (report.version == 4)
        patch_body(FULL_PREFIX);
    if (!saved_timer && (C0_CAUSE() & TIMER_IRQ))
        C0_WRITE_COMPARE(saved_compare);
    C0_WRITE_STATUS(saved_status);
}

static struct tuple dpc_tuple(void)
{
    return (struct tuple){dpc[DPC_START], dpc[DPC_END], dpc[DPC_CURRENT], dpc[DPC_STATUS]};
}

static bool quiet(void)
{
    return !(vi[0] & 3) && !vi[9] && vi[10] == 0x03ff0000 &&
           !ai[2] && !ai[1] && !(ai[3] & 0xc0000000) &&
           (*sp_status & 0xf) == 1 && !((*pi | *si) & 3) &&
           (*refresh & 0xff) && !(*mi_interrupt & 0x37);
}

static unsigned opening_half(uint32_t early, uint32_t open)
{
    return 3 - (open - early);
}

static int32_t clocks(uint32_t start, unsigned start_half, uint32_t end, unsigned end_half)
{
    return 2 * (int32_t)(end - start) + (int32_t)end_half - (int32_t)start_half;
}

/* The independent quiet read-return control (#1512) resolves CPU/RCP
 * residue from 35/36-clock returns. An ambiguous history is ineligible
 * for a phase-matched contrast, so retain the actual anchor samples. */
static unsigned opening_phase(const struct sample *s)
{
    const struct anchor *const first = &s->anchors[0];
    const unsigned first_half = opening_half(first->early, first->open);
    if (first_half > 1 || s->pre_next - s->pre > 1)
        return UNKNOWN_PHASE;
    unsigned candidates = 7;
    for (unsigned i = 0; i < ANCHORS; ++i) {
        const struct anchor *const a = &s->anchors[i];

        const unsigned half = opening_half(a->early, a->open);
        const unsigned tail = a->next - a->close;
        if (half > 1 || tail > 1)
            return UNKNOWN_PHASE;
        const int32_t delta = clocks(first->open, first_half, a->open, half);
        const int32_t span = clocks(a->open, half, a->close, tail);
        for (unsigned phase = 0; phase < 3; ++phase)
            if (span != 35 + ((phase + delta) % 3 != 0))
                candidates &= ~(1u << phase);
    }

    if (!candidates || (candidates & (candidates - 1)))
        return UNKNOWN_PHASE;
    return (__builtin_ctz(candidates) + clocks(first->open, first_half, s->pre, s->pre_next - s->pre) +
            report.pre_to_open) % 3;
}

static unsigned check_sample(struct row *r, unsigned shape)
{
    const struct sample *const s = &r->sample;
    const unsigned half = opening_half(s->early, s->open);
    const bool reader = shape >= PREFIX_PRIMARY;
    const uint32_t sync = reader ? s->sync_next : s->sync;
    const unsigned issue_half = s->issue_next - s->issue;
    const unsigned sync_half = reader ? s->post_status_hi - sync : s->sync_next - sync;
    if (half > 1 || issue_half > 1 || sync_half > 1 || s->submit_next - s->submit > 1 ||
        s->pre_next - s->pre > 1 || s->pre - s->submit > 1000 ||
        s->issue - s->open > 200 || sync - s->issue > 200 ||
        s->post_current_hi - sync > 300 || s->start_hi - s->start_lo > 32 ||
        s->submit - s->start_hi > 16 || s->submitted - s->submit > 32 ||
        s->status_lo - s->current_lo > 64 || s->status_hi - s->status_lo > 64 ||
        (r->seed == NO_WRITE &&
         clocks(s->pre, s->pre_next - s->pre, s->open, half) != (int32_t)report.pre_to_open))
        return BAD_CLOCK;

    r->issue_cycles = clocks(s->open, half, s->issue, issue_half);
    r->sync_cycles = clocks(s->open, half, sync, sync_half);
    if (reader && (s->post_status != (shape == BACKING_READ ? STORE_WORD : READ_WORD) ||
                   s->sync - s->issue > 200 || sync - s->sync > 200))
        return BAD_DATA;
    const uint32_t post_status = reader ? r->offered.status : s->post_status;
    r->phase = opening_phase(s);
    const bool live = r->active;
    if (live) {
        if (s->current < report.start || s->current > s->post_current || s->post_current >= report.prefix ||
            ((s->current | s->post_current) & 7u) || !(s->status & DMA_BUSY) ||
            !(post_status & DMA_BUSY))
            return BAD_DMA;
    } else if (s->current != report.prime_end || s->post_current != report.prime_end ||
               ((s->status | post_status) & DPC_BUSY)) {
        return BAD_DMA;
    }

    for (unsigned i = 0; i < ANCHORS; ++i)
        if (s->anchors[i].value != READ_WORD)
            return BAD_DATA;
    if (report.version == 4 && !reader) {
        const unsigned instruction_clocks = prefix_words[shape] + 1;
        if ((!accu_timing_in_range(r->sync_cycles - r->issue_cycles, 3, 3) ||
             (shape == FULL_PREFIX ? !accu_timing_at_least(r->issue_cycles, (instruction_clocks) + 1)
                                   : !accu_timing_in_range(r->issue_cycles, instruction_clocks, instruction_clocks))))
            return BAD_PREFIX_TIMING;
    }
    return 0;
}

static bool wait_range(uint32_t end)
{
    const uint32_t start = TICKS_READ();
    do {
        if (dpc[DPC_CURRENT] == end && !(dpc[DPC_STATUS] & DPC_BUSY))
            return true;
    } while (TICKS_READ() - start < TICKS_FROM_MS(20));
    return false;
}

static bool submit_prime(void)
{
    dpc[DPC_START] = report.prime_end - 8;
    dpc[DPC_END] = report.prime_end;
    dma_barrier();
    if (!accu_rdp_wait_dp() || dpc[DPC_CURRENT] != report.prime_end)
        return false;
    *mi_mode = 0x800;
    dma_barrier();
    return quiet();
}

static unsigned measure(struct row *r, struct sample *sample, unsigned shape)
{
    target[-1] = SENTINEL;
    for (unsigned i = 0; i < 8; ++i)
        target[i] = SENTINEL;
    target[8] = SENTINEL;
    target[16] = READ_WORD;
    dma_barrier();
    if (!submit_prime())
        return BAD_SETUP;

    patch_seed(r->seed);
    if (report.version == 4)
        patch_body(shape);
    r->before = dpc_tuple();
    const struct plan plan = {
        r->active ? report.start : report.prime_end, r->active ? report.prefix : report.prime_end,
        r->slide, r->seed == EARLY_WRITE ? 2 : 3,
    };
    inflight = r->active;
    accu_rdp_posted_phase_measure(sample, &plan);
    r->sample = *sample;
    r->offered = dpc_tuple();
    r->mi_before_fullsync = *mi_interrupt;

    if (r->active) {
        if (!wait_range(report.prefix))
            return BAD_DP;
        r->drained = dpc_tuple();
        r->mi_before_fullsync |= *mi_interrupt;
        const uint32_t start = TICKS_READ();
        r->mi_dp_lo = start;
        dpc[DPC_START] = report.prime_end - 8;
        dpc[DPC_END] = report.prime_end;
        dma_barrier();

        uint32_t now;
        do {
            now = TICKS_READ();
            r->mi_dp = *mi_interrupt;
            if (r->mi_dp & MI_DP)
                break;
            r->mi_dp_lo = now;
        } while (now - start < TICKS_FROM_MS(10));
        r->mi_dp_hi = TICKS_READ();
    }
    r->terminal = dpc_tuple();
    *mi_mode = 0x800;
    dma_barrier();
    r->mi_ack = *mi_interrupt;

    if ((!r->active || (r->mi_dp & MI_DP)) && !(r->terminal.status & DPC_BUSY))
        inflight = false;
    const uint32_t end = report.prime_end;
    if ((r->mi_before_fullsync | r->mi_ack) & MI_DP || (r->active && !(r->mi_dp & MI_DP)) ||
        r->terminal.end != end || r->terminal.current != end || (r->terminal.status & DPC_BUSY))
        return BAD_DP;

    for (unsigned i = 0; i <= 8; ++i)
        r->readback |= (target[i] == ((i == 0 || i > prefix_words[shape]) ? SENTINEL : STORE_WORD)) << i;
    if (r->readback != 0x1ff || target[-1] != SENTINEL || target[16] != READ_WORD)
        return BAD_DATA;
    if (r->offered.start != (r->active ? report.start : report.prime_end) ||
        r->offered.end != (r->active ? report.prefix : report.prime_end))
        return BAD_DMA;
    return check_sample(r, shape);
}

static unsigned submit_to_open(const struct sample *s)
{
    return clocks(s->submit, s->submit_next - s->submit, s->pre, s->pre_next - s->pre) + report.pre_to_open;
}

/* A Count observation spans two CPU clocks. Use its tick aperture
 * when comparing the two launches and the individual register samples. */
static bool stamp_matches(uint32_t a, uint32_t a_base, uint32_t b, uint32_t b_base)
{
    const int32_t difference = (int32_t)((a - a_base) - (b - b_base));
    return difference >= -1 && difference <= 1;
}

static bool same_launch(const struct row *a, const struct row *b)
{
    const struct sample *const x = &a->sample, *const y = &b->sample;
    return a->active == b->active && a->slide == b->slide &&
           a->phase < UNKNOWN_PHASE && a->phase == b->phase &&
           submit_to_open(x) == submit_to_open(y) &&
           stamp_matches(x->start_lo, x->submit, y->start_lo, y->submit) &&
           stamp_matches(x->start_hi, x->submit, y->start_hi, y->submit) &&
           stamp_matches(x->submitted, x->submit, y->submitted, y->submit) &&
           stamp_matches(x->current_lo, x->submit, y->current_lo, y->submit) &&
           stamp_matches(x->status_lo, x->submit, y->status_lo, y->submit) &&
           stamp_matches(x->status_hi, x->submit, y->status_hi, y->submit) &&
           x->current == y->current && x->status == y->status;
}

static bool matched(const struct row *a, const struct row *b)
{
    const struct sample *const x = &a->sample, *const y = &b->sample;
    return same_launch(a, b) &&
           stamp_matches(x->post_status_hi, x->open, y->post_status_hi, y->open) &&
           stamp_matches(x->post_current_hi, x->open, y->post_current_hi, y->open) &&
           x->post_current == y->post_current && x->post_status == y->post_status;
}

static unsigned score_pairs(void)
{
    unsigned halves[SEEDS] = {0};
    for (unsigned i = 0; i < report.rows; ++i) {
        const struct row *const r = &report.rows_data[i];
        if (!r->failed)
            halves[r->seed] |= 1u << opening_half(r->sample.early, r->sample.open);
    }
    for (unsigned i = 0; i < report.rows; ++i) {
        const struct row *const a = &report.rows_data[i];

        if (a->failed || a->seed != EARLY_WRITE)
            continue;
        for (unsigned j = 0; j < report.rows; ++j) {
            const struct row *const b = &report.rows_data[j];
            if (b->failed || b->seed != LATE_WRITE || !matched(a, b))
                continue;
            if (opening_half(a->sample.early, a->sample.open) ==
                opening_half(b->sample.early, b->sample.open))
                continue;
            const bool same_service = a->issue_cycles == b->issue_cycles && a->sync_cycles == b->sync_cycles;
            if (a->active) {
                ++report.pairs;
                if (same_service && (a->sync_cycles & 1))
                    ++report.odd_pairs;
            } else if (same_service) {
                ++report.idle_pairs;
            }
        }
    }
    return halves[NO_WRITE] == 3 && (halves[EARLY_WRITE] ^ halves[LATE_WRITE]) == 3 &&
           halves[EARLY_WRITE] && halves[LATE_WRITE] && report.odd_pairs && report.idle_pairs
               ? 0 : BAD_PAIR;
}

/* Check the sequence leading up to the measured store. Earlier posted writes can
 * change how much work is still outstanding at the probe. */
static unsigned prefix_shape(unsigned index)
{
    const unsigned total = ARMS * PREFIX_SHAPES;
    const unsigned within = index % total;
    return (index / total & 1 ? total - 1 - within : within) % PREFIX_SHAPES;
}

static unsigned score_prefix(void)
{
    for (unsigned i = 0; i < report.rows; ++i) {
        const struct row *const one = &report.rows_data[i];
        if ((one->failed & ~BAD_PREFIX_TIMING) || prefix_shape(i) != 0)
            continue;
        for (unsigned j = 0; j < report.rows; ++j) {
            const struct row *const seven = &report.rows_data[j];
            /* The closing DPC state is an outcome of the burst size. */
            if ((seven->failed & ~BAD_PREFIX_TIMING) || prefix_shape(j) != FULL_PREFIX ||
                !same_launch(one, seven) ||
                opening_half(one->sample.early, one->sample.open) != opening_half(seven->sample.early, seven->sample.open))
                continue;
            if (one->active)
                ++report.pairs;
            else
                ++report.idle_pairs;
        }
    }
    return report.pairs && report.idle_pairs ? 0 : BAD_PAIR;
}

static void test(struct accu_result *result)
{
    if (get_memory_size() != 0x800000 || get_tv_type() != TV_NTSC) {
        accu_skip(result, get_memory_size() != 0x800000 ? ACCU_SKIP_EXPANSION : ACCU_SKIP_TARGETED);
        return;
    }
    /* The combined RDP/AI claim lives in the paced LoadBlock overlay.
     * Its placement leaves that fixture's timed I-cache lines stable. */
    if (!accu_rdp_claim(result) || !accu_probe_claim_ai_video(result) || !accu_overlap_sp_claim(result))
        return;
    saved_status = C0_STATUS();
    saved_compare = C0_COMPARE();
    saved_timer = C0_CAUSE() & TIMER_IRQ;
    accu_on_cleanup(cleanup);
    C0_WRITE_STATUS(saved_status & ~1u);

    const bool prefix = accu_test_argument() == ACCU_POSTED_PREFIX;
    uint32_t *const list = (void *)(ACCU_SCRATCH(opaque_workspace) + RDP_MAPPED_COMMANDS + PAGE_OFFSET);
    const size_t capacity = prefix ? sizeof report :
                            offsetof(struct packet, rows_data) + VISITS * ARMS * sizeof(struct row);
    accu_probe_clear_buffers(&report, capacity);
    accu_probe_clear_buffers(list, LIST_BYTES + 8);
    report.magic = MAGIC;
    report.version = prefix ? 4 : 3;
    report.target = (uintptr_t)target;
    /* The high-aperture control keeps the original command-fetch path.
     * The independent FullSync is offered in the mapped low range. */
    report.start = PhysicalAddr(list) | HIGH_DPC;
    report.prefix = report.start + LIST_BYTES;
    report.prime_end = PhysicalAddr(list) + LIST_BYTES + 8;
    report.final = report.prime_end;
    report.pre_to_open = ((uintptr_t)accu_rdp_posted_phase_open -
                          (uintptr_t)accu_rdp_posted_phase_pre) / sizeof(uint32_t);
    report.seed_pc = (uintptr_t)accu_rdp_posted_phase_seed;
    report.open_pc = (uintptr_t)accu_rdp_posted_phase_open;
    list[LIST_BYTES / 4] = 0xe9000000;

    data_cache_hit_writeback(list, LIST_BYTES + 8);
    data_cache_hit_writeback_invalidate(CachedAddr(target - 1), 72);
    accu_overlap_ai_start(false);
    if ((uintptr_t)accu_rdp_posted_phase_body_end - (uintptr_t)accu_rdp_posted_phase_body != BODY_WORDS * 4 ||
        !accu_probe_quiet_ntsc_video() || !quiet()) {
        report.failed = BAD_SETUP;
        goto done;
    }

    struct sample sample = {0};
    data_cache_hit_writeback(&sample, sizeof sample);
    const unsigned shapes = prefix ? PREFIX_SHAPES : 1, arms = ARMS * shapes;
    for (unsigned visit = 0; visit < (prefix ? PREFIX_VISITS : VISITS); ++visit) {
        for (unsigned i = 0; i < arms; ++i) {
            const unsigned visit_arm = visit & 1 ? arms - 1 - i : i;
            const unsigned shape = prefix ? visit_arm % shapes : FULL_PREFIX;
            const unsigned arm = visit_arm / shapes;
            struct row *const r = &report.rows_data[report.rows++];
            r->visit = visit;
            r->seed = arm % SEEDS;
            r->slide = arm / SEEDS % SLIDES;
            r->active = arm / (SEEDS * SLIDES);
            r->failed = measure(r, prefix ? prefix_sample : &sample, shape);
            report.failed |= r->failed;
            if (r->failed & (BAD_SETUP | BAD_DP))
                goto done;
        }
    }
    report.failed |= prefix ? score_prefix() : score_pairs();
done:
    for (unsigned i = 0; i < LIST_BYTES / 4 + 2; ++i) {
        const uint32_t want = i == LIST_BYTES / 4 ? 0xe9000000 : 0;

        if (((volatile const uint32_t *)UncachedAddr(list))[i] != want)
            report.failed |= BAD_DATA;
    }
    report.ready = 1;
    const size_t bytes = offsetof(struct packet, rows_data) + report.rows * sizeof report.rows_data[0];
    data_cache_hit_writeback(&report, bytes);
    accu_probe_capture(ID, &report, bytes);
    accu_exact_scored(result, report.failed, BAD_PREFIX_TIMING);
}

static const struct accu_parameter_range ranges_1514[] = {
    {0x8, 0x8, 4, "Scope"},
};

static const struct accu_parameters parameters_1514 = {
    .ranges = ranges_1514,
    .range_count = 1
};

const struct accu_test_meta accu_meta_1514 = {
    .parameters = &parameters_1514
};

ACCU_TEST_TABLE(accu_rdp_posted_phase_tests) = {
    ACCU_EXPANSION_TEST(ID, "cpu.rdp-posted-store-phase", test, .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_1514),
    {0},
};
