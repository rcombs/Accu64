#include "accu64.h"
#include "fault.h"
#include "ipl_watch_return_layout.h"
#include "probe_capture.h"
#include "probe_devices.h"
#include "refresh.h"
#include "rdram_fixtures.h"
#include "scratch_code.h"
#include "test_policy.h"

#include <rdk.h>
#include <string.h>

enum { SHAM, SKIP, REISSUE };
enum { LOAD, STORE, NOP, TRAIN8, TRAIN34 };
enum { REG, UNCACHED, CACHED };
enum { WATCH_W = 1, WATCH_R = 2, WRT_MAGIC = 0x49575231 };
enum { BAD_SETUP = 1, BAD_WATCH = 2, BAD_VALUE = 4, BAD_PUBLISH = 8, BAD_RESTORE = 16 };
enum { GRADE_ENTRY = 1, GRADE_TRAIN = 2 };

struct wrt_case { uint8_t operation, mode, close, entry_gap, return_gap; };
static const struct wrt_case cases[] = {
    {LOAD, SHAM, REG}, {STORE, SHAM, REG}, {NOP, SHAM, REG},
    {LOAD, SKIP, REG}, {LOAD, SKIP, UNCACHED}, {LOAD, SKIP, CACHED},
    {STORE, SKIP, REG}, {STORE, SKIP, UNCACHED}, {STORE, SKIP, CACHED},
    {LOAD, REISSUE, REG}, {LOAD, REISSUE, UNCACHED}, {LOAD, REISSUE, CACHED},
    {STORE, REISSUE, REG}, {STORE, REISSUE, UNCACHED}, {STORE, REISSUE, CACHED},
    {TRAIN8, SHAM, REG}, {TRAIN34, SHAM, REG},
    {TRAIN8, REISSUE, UNCACHED}, {TRAIN34, REISSUE, UNCACHED},
};

struct wrt_hit {
    uint32_t entry, cause, epc, status, word, reg, expected, previous_leave;
};

struct wrt_sample {
    uint32_t before, after, value, leave, cached, backing, hits, aborted;
    struct wrt_hit hit[2];
    uint32_t launch_first, launch_second, first_cached, first_backing;
};

struct wrt_config {
    uint32_t target, publish, sample, entry, watchlo, next_watchlo, operand, stagger;
};

struct wrt_row {
    uint32_t imem, operation, mode, close, edge_lo, edge_hi, ri_before, ri_after;
    uint32_t seed, word, guard, first_leave, settled, watchlo, failed;
    struct wrt_sample timed;
    uint32_t entry_gap, return_gap, graded, timing_miss, first_settled;
};

static const uint8_t return_gaps[] = {0, 2, 4, 8};
enum {
    CASES = sizeof cases / sizeof cases[0], ORIGINAL_ROWS = 2 * CASES,
    CLOSES = 3, RETURN_GAPS = sizeof return_gaps / sizeof return_gaps[0],
    RETURN_ROWS = 3 * CLOSES * RETURN_GAPS, ENTRY_ROWS = 2 * 4,
    SWEEP_ROWS = RETURN_ROWS + ENTRY_ROWS,
};
struct wrt_packet {
    uint32_t magic, version, id, origin, parameter, count, failed;
    struct wrt_row row[SWEEP_ROWS];
};

_Static_assert(sizeof(struct wrt_hit) == IWR_HIT_BYTES &&
               offsetof(struct wrt_hit, expected) == IWR_H_EXPECTED &&
               offsetof(struct wrt_sample, hit) == IWR_HIT0 &&
               offsetof(struct wrt_sample, aborted) == IWR_ABORTED &&
               offsetof(struct wrt_sample, launch_first) == IWR_LAUNCH_FIRST &&
               offsetof(struct wrt_hit, previous_leave) == IWR_H_PREVIOUS_LEAVE &&
               sizeof(struct wrt_config) == 32 &&
               IWR_RAM + IWR_IMAGE_BYTES < ACCU_SCRATCH_BASE + ACCU_semantic_trap_OFFSET &&
               sizeof(struct wrt_packet) <= ACCU_probe_packet_BYTES, "Watch bracket layout");

extern const uint32_t iwr_vector[], iwr_vector_end[], iwr_handler[], iwr_handler_end[];
extern const uint32_t iwr_close_op[], iwr_resume_op[], iwr_reg_close[], iwr_skip_resume[];
extern const uint32_t iwr_launch[], iwr_launch_end[], iwr_store[], iwr_nop[];
extern const uint32_t iwr_leaf[], iwr_site[], iwr_leaf_end[];
extern const uint32_t iwr_gap_leaf[], iwr_gap_slot[], iwr_gap_site[], iwr_gap_leaf_end[];
extern const uint32_t iwr_tail_slot[], iwr_tail[], iwr_tail_ops[], iwr_previous_slot[], iwr_save_previous[];
extern const uint32_t iwr_train_route[], iwr_rearm_slot[], iwr_keep_rearm[];
extern const uint32_t iwr_train_short[], iwr_train_short_store[], iwr_train_short_load[], iwr_train_short_end[];
extern const uint32_t iwr_train_long[], iwr_train_long_store[], iwr_train_long_load[], iwr_train_long_end[];

static const uint32_t original = 0x9e06ab34u, replacement = 0x13a78cdu, guard = 0xf21852b0u;
static const volatile uint32_t *const ri_refresh = (void *)0xa4700010;
static volatile uint32_t *const imem = (void *)IWR_IMEM;
static volatile uint32_t *const target = (void *)(IWR_TARGET + 0x20000000u);
static volatile uint32_t *const publication = (void *)(IWR_PUBLICATION + 0x20000000u);
static volatile struct wrt_sample *const sample = (void *)IWR_SAMPLE;
static volatile struct wrt_config *const config = (void *)0xa01a5200u;
struct wrt_saved {
    uint32_t vector[8], imem[IWR_IMAGE_BYTES / 4], status, epc, lo, hi;
    bool owned, restore_failed;
};
#define saved (*(struct wrt_saved *)IWR_SAVED)
_Static_assert(IWR_SAVED + sizeof(struct wrt_saved) <= ACCU_SCRATCH_BASE + ACCU_semantic_data_OFFSET,
               "Watch bracket restoration scratch");

static void write_watch(uint32_t lo, uint32_t hi)
{
    __asm__ volatile("mtc0 $0,$18; mtc0 %1,$19; mtc0 %0,$18; nop; nop; nop"
                     :: "r"(lo), "r"(hi) : "memory");
}

static void restore_fixture(void)
{
    if (!saved.owned)
        return;
    saved.owned = false;
    write_watch(0, 0);
    accu_install_code((void *)IWR_VECTOR, saved.vector, sizeof saved.vector);
    write_watch(saved.lo, saved.hi);
    __asm__ volatile("mtc0 %0,$14; nop; nop; nop" :: "r"(saved.epc) : "memory");
    data_cache_hit_writeback_invalidate((void *)IWR_TARGET, 16);
    data_cache_hit_writeback_invalidate((void *)IWR_PUBLICATION, 64);
    accu_probe_restore_sp_video();
    uint32_t hi, epc;
    __asm__ volatile("mfc0 %0,$19; mfc0 %1,$14" : "=r"(hi), "=r"(epc));
    saved.restore_failed = C0_WATCHLO() != saved.lo || hi != saved.hi || epc != saved.epc;
    C0_WRITE_STATUS(saved.status);
}

static unsigned image_words(const uint32_t *first, const uint32_t *last)
{
    return last - first;
}

static void install(const struct wrt_case *visit, bool use_imem, bool sweep_return, bool sweep_entry,
                    uint32_t *epc, uint32_t *second)
{
    const bool train = visit->operation >= TRAIN8;
    const bool long_train = visit->operation == TRAIN34;
    const uint32_t *image = iwr_leaf, *end = iwr_leaf_end, *site = iwr_site;
    if (train) {
        image = long_train ? iwr_train_long : iwr_train_short;
        end = long_train ? iwr_train_long_end : iwr_train_short_end;
        site = long_train ? iwr_train_long_store : iwr_train_short_store;
    } else if (sweep_entry) {
        image = iwr_gap_leaf;
        end = iwr_gap_leaf_end;
        site = iwr_gap_site;
    }
    const uint32_t *load = long_train ? iwr_train_long_load : iwr_train_short_load;
    const uintptr_t entry = use_imem ? IWR_IMEM : IWR_RAM;
    uint32_t body[IWR_IMAGE_BYTES / 4] = {0};
    uint32_t handler[(IWR_LAUNCH - IWR_HANDLER) / 4];
    unsigned bytes = 4 * image_words(image, end);
    unsigned handler_bytes = 4 * image_words(iwr_handler, iwr_handler_end);
    memcpy(body, image, bytes);
    memcpy(handler, iwr_handler, handler_bytes);
    if (visit->operation == STORE)
        body[iwr_site - iwr_leaf] = *iwr_store;
    if (visit->operation == NOP)
        body[iwr_site - iwr_leaf] = *iwr_nop;
    if (visit->close == REG)
        handler[iwr_close_op - iwr_handler] = *iwr_reg_close;
    if (sweep_entry) {
        uint32_t *stamp = body + (iwr_gap_slot - iwr_gap_leaf) + 3;
        const uint32_t count_read = *stamp;
        *stamp = *iwr_nop;
        stamp[-(int)visit->entry_gap] = count_read;
    }
    if (sweep_return) {
        uint32_t *tail = handler + (iwr_tail - iwr_handler) + IWR_RETURN_PAD - visit->return_gap;
        uint32_t *jump = handler + (iwr_tail_slot - iwr_handler);
        const uint32_t address = IWR_HANDLER + 4 * image_words(iwr_handler, train ? iwr_train_route : iwr_tail);
        jump[1] = jump[0]; /* The original SYNC executes in the delay slot. */
        jump[0] = 0x08000000u | ((address >> 2) & 0x03ffffffu);
        memcpy(tail, iwr_tail_ops, 4 * sizeof *tail);
        if (visit->close == REG)
            tail[3] = *iwr_nop;
        handler[iwr_previous_slot - iwr_handler] = *iwr_save_previous;
        if (train)
            handler[iwr_rearm_slot - iwr_handler] = *iwr_keep_rearm;
    }
    if (visit->mode == SKIP)
        handler[iwr_resume_op - iwr_handler] = *iwr_skip_resume;
    accu_install_code((void *)IWR_RAM, body, sizeof body);
    if (use_imem) {
        for (unsigned i = 0; i < sizeof body / sizeof *body; ++i)
            imem[i] = body[i];
        __asm__ volatile("sync" ::: "memory");
    }
    accu_install_code((void *)IWR_HANDLER, handler, handler_bytes);
    *epc = entry + 4 * image_words(image, site);
    *second = train ? entry + 4 * image_words(image, load) : 0;
}

static unsigned check_row(const struct wrt_case *visit, const struct wrt_row *row,
                          unsigned hits, uint32_t epc, uint32_t second)
{
    const struct wrt_sample *t = &row->timed;
    const bool train = visit->operation >= TRAIN8;
    const bool store = visit->operation == STORE || train;
    const bool writes = store && visit->mode != SKIP;
    const bool loads = (visit->operation == LOAD || train) && visit->mode != SKIP;
    const uint32_t word = writes ? replacement : original;
    unsigned bad = 0;
    if (t->hits != hits || t->aborted || row->watchlo ||
        t->after - t->before >= TICKS_FROM_MS(1))
        bad |= BAD_WATCH;
    if (t->value != (loads ? word : IWR_REGISTER_SEED) || row->word != word || row->guard != guard)
        bad |= BAD_VALUE;
    for (unsigned i = 0; i < hits; ++i) {
        const struct wrt_hit *h = &t->hit[i];
        const uint32_t leave = i + 1 == hits ? t->leave : row->first_leave;
        const uint32_t next = i + 1 == hits ? t->after : t->hit[i + 1].entry;
        if (h->epc != (i ? second : epc) || (h->cause & 0x8000007cu) != 0x5cu ||
            (h->status & 0x00400006u) != 2 ||
            h->entry - t->before >= leave - t->before ||
            leave - t->before >= next - t->before || next - t->before > t->after - t->before)
            bad |= BAD_WATCH;
        if (h->reg != IWR_REGISTER_SEED || h->word != (i ? replacement : original))
            bad |= BAD_VALUE;
    }
    const unsigned final_close = hits == 2 ? UNCACHED : visit->close;
    if (t->backing != (hits && final_close == UNCACHED ? t->leave : row->seed) ||
        t->cached != (hits && final_close == CACHED ? t->leave : row->seed) ||
        row->settled != (hits && final_close != REG ? t->leave : row->seed))
        bad |= BAD_PUBLISH;
    if (hits == 2 &&
        (t->first_backing != (visit->close == UNCACHED ? row->first_leave : row->seed) ||
         t->first_cached != (visit->close == CACHED ? row->first_leave : row->seed) ||
         row->first_settled != (visit->close == REG ? row->seed : row->first_leave)))
        bad |= BAD_PUBLISH;
    return bad;
}

static bool run_visit(struct accu_result *result, struct wrt_row *r, const struct wrt_case *visit,
                      bool use_imem, unsigned stagger, bool sweep_return, bool sweep_entry)
{
    uint32_t epc, second;
    install(visit, use_imem, sweep_return, sweep_entry, &epc, &second);
    const unsigned hits = visit->mode == SHAM ? 0 : second ? 2 : 1;
    const uint32_t address = IWR_TARGET & 0x1fffffffu;
    const bool store = visit->operation == STORE || second;
    const uint32_t seed = C0_COUNT() ^ 0x40000000u;
    *r = (struct wrt_row){.imem = use_imem, .operation = visit->operation, .mode = visit->mode,
                          .close = visit->close, .seed = seed,
                          .entry_gap = visit->entry_gap, .return_gap = visit->return_gap};
    data_cache_hit_writeback_invalidate((void *)IWR_TARGET, 16);
    data_cache_hit_writeback_invalidate((void *)IWR_PUBLICATION, 64);
    target[0] = original;
    target[1] = guard;
    publication[0] = seed;
    publication[8] = seed;
    *sample = (struct wrt_sample){.hit = {{.expected = epc}, {.expected = second}}};
    *config = (struct wrt_config){
        .target = IWR_TARGET, .publish = visit->close == UNCACHED ? (uintptr_t)publication : IWR_PUBLICATION,
        .sample = IWR_SAMPLE, .entry = use_imem ? IWR_IMEM : IWR_RAM,
        .watchlo = hits ? address | (store ? WATCH_W : WATCH_R) : 0,
        .next_watchlo = hits == 2 ? address | WATCH_R : 0,
        .operand = replacement, .stagger = stagger,
    };
    __asm__ volatile("sync" ::: "memory");

    struct accu_refresh_edge edge;
    if (!accu_refresh_rising_window(result, true, &edge))
        return false;
    r->edge_lo = edge.lower;
    r->edge_hi = edge.upper;
    r->ri_before = *ri_refresh;
    ((void (*)(volatile struct wrt_config *))IWR_LAUNCH)(config);
    r->ri_after = *ri_refresh;
    r->watchlo = C0_WATCHLO();
    const bool resumed = accu_refresh_resume(result);
    write_watch(0, 0);

    r->timed = *sample;
    r->word = *(volatile uint32_t *)IWR_TARGET;
    r->guard = target[1];
    if (hits == 2)
        r->first_leave = sweep_return ? r->timed.hit[1].previous_leave : r->timed.first_backing;
    data_cache_hit_writeback_invalidate((void *)IWR_PUBLICATION, 64);
    r->settled = publication[hits == 2 ? 8 : 0];
    if (hits == 2)
        r->first_settled = publication[0];
    r->failed = check_row(visit, r, hits, epc, second);
    return resumed;
}

static void grade(struct accu_result *result, struct wrt_row *row, unsigned check,
                  int32_t measured, int32_t lower, int32_t upper)
{
    row->graded |= check;
    if (measured < lower || measured > upper)
        row->timing_miss |= check;
    accu_timing_check(result, measured, lower, upper);
}

static void score(struct accu_result *result, struct wrt_packet *p)
{
    for (unsigned i = 0; i < p->count; ++i) {
        struct wrt_row *r = &p->row[i];
        if (r->failed || r->mode == SHAM)
            continue;
        /* VR4300 UM §6.3.3. A cached NOP takes one CPU clock, so the
         * inclusive endpoints account for both halves of a Count tick.
         * Each uncached IMEM slot takes 15 Count in the settled fixture. */
        const int32_t entry_lower = 3 + (r->imem ? r->entry_gap * 15 : r->entry_gap / 2);
        const int32_t entry_upper = entry_lower + (!r->imem && (r->entry_gap & 1u));
        grade(result, r, GRADE_ENTRY, r->timed.hit[0].entry - r->timed.before, entry_lower, entry_upper);
        if (p->parameter < 2 && r->timed.hits == 2) {
            const bool long_train = r->operation == TRAIN34;
            const int32_t lower = r->imem ? (long_train ? 549 : 159) : (long_train ? 23 : 10);
            const int32_t upper = lower + r->imem;
            grade(result, r, GRADE_TRAIN, r->timed.hit[1].entry - r->first_leave, lower, upper);
        }
    }
}

static void ipl_watch_return(struct accu_result *result)
{
    struct wrt_packet *p = (void *)ACCU_SCRATCH(probe_packet);
    unsigned parameter = accu_test_argument();
    *p = (struct wrt_packet){.magic = WRT_MAGIC, .version = 2, .id = IWR_ID, .parameter = parameter};
    p->failed = BAD_SETUP;
    saved = (struct wrt_saved){.status = C0_STATUS()};
    saved.lo = C0_WATCHLO();
    __asm__ volatile("mfc0 %0,$19; mfc0 %1,$14" : "=r"(saved.hi), "=r"(saved.epc));
    if (parameter > 7 || (saved.status & 0x0040001eu) || (saved.lo & 3u) ||
        !accu_guard_rcp_origin(&p->origin) || !accu_probe_claim_sp_video(result)) {
        accu_exact(result, p->failed, 0);
        return;
    }
    const volatile uint32_t *vector = UncachedAddr((void *)IWR_VECTOR);
    for (unsigned i = 0; i < sizeof saved.vector / sizeof *saved.vector; ++i)
        saved.vector[i] = vector[i];
    for (unsigned i = 0; i < sizeof saved.imem / sizeof *saved.imem; ++i)
        saved.imem[i] = imem[i];
    saved.owned = true;
    saved.restore_failed = false;
    accu_on_cleanup(restore_fixture);
    C0_WRITE_STATUS(saved.status & ~0xff01u);
    if (!accu_probe_quiet_ntsc_video() || !accu_refresh_begin(result) ||
        image_words(iwr_vector, iwr_vector_end) > 8 ||
        image_words(iwr_handler, iwr_handler_end) > 96 ||
        image_words(iwr_train_long, iwr_train_long_end) * 4 > IWR_IMAGE_BYTES ||
        image_words(iwr_launch, iwr_launch_end) * 4 > IWR_RAM - IWR_LAUNCH) {
        accu_refresh_cleanup(result);
        restore_fixture();
        if (result->kind != ACCU_DIFFERENT)
            accu_exact(result, p->failed, 0);
        return;
    }
    write_watch(0, 0);
    accu_install_code((void *)IWR_VECTOR, iwr_vector, 4 * image_words(iwr_vector, iwr_vector_end));
    accu_install_code((void *)IWR_LAUNCH, iwr_launch, 4 * image_words(iwr_launch, iwr_launch_end));
    p->failed = 0;
    const bool sweep = parameter >= 2;
    const unsigned rows = sweep ? SWEEP_ROWS : ORIGINAL_ROWS;
    const unsigned stagger = sweep ? parameter - 2 : parameter;
    for (unsigned visit = 0; visit < rows; ++visit) {
        const unsigned i = parameter & 1u ? rows - 1 - visit : visit;
        const bool sweep_return = sweep && i < RETURN_ROWS;
        const bool sweep_entry = sweep && !sweep_return;
        struct wrt_case arm;
        bool use_imem;
        if (sweep_return) {
            const unsigned family = i / (CLOSES * RETURN_GAPS);
            arm = (struct wrt_case){.operation = family == 0 ? TRAIN8 : family == 1 ? TRAIN34 : LOAD,
                                    .mode = family == 2 ? SKIP : REISSUE,
                                    .close = (i / RETURN_GAPS) % CLOSES,
                                    .return_gap = return_gaps[i % RETURN_GAPS]};
            use_imem = true;
        } else if (sweep_entry) {
            const unsigned entry = i - RETURN_ROWS;
            arm = (struct wrt_case){.operation = LOAD, .mode = SKIP, .close = REG, .entry_gap = entry % 4};
            use_imem = entry >= 4;
        } else {
            arm = cases[i % CASES];
            use_imem = i >= CASES;
        }
        struct wrt_row *r = &p->row[p->count++];
        if (!run_visit(result, r, &arm, use_imem, stagger, sweep_return, sweep_entry)) {
            p->failed |= BAD_SETUP;
            break;
        }
        p->failed |= r->failed;
    }
    /* Finish the refresh guard's fast sweep before restoring the VI clock.
     * Fault cleanup runs the same two steps in this order. */
    accu_refresh_cleanup(result);
    if (result->kind == ACCU_DIFFERENT)
        p->failed |= BAD_SETUP;
    restore_fixture();
    if (saved.restore_failed || C0_STATUS() != saved.status)
        p->failed |= BAD_RESTORE;
    for (unsigned i = 0; i < sizeof saved.vector / sizeof *saved.vector; ++i)
        if (saved.vector[i] != vector[i])
            p->failed |= BAD_RESTORE;
    for (unsigned i = 0; i < sizeof saved.imem / sizeof *saved.imem; ++i)
        if (saved.imem[i] != imem[i])
            p->failed |= BAD_RESTORE;
    if (result->kind != ACCU_DIFFERENT)
        accu_exact(result, p->failed, 0);
    score(result, p);
    accu_probe_capture(IWR_ID, p, offsetof(struct wrt_packet, row) + p->count * sizeof p->row[0]);
}

static const struct accu_parameter_range ranges[] = {
    {0, 1, 1, "Original matrix in forward and reciprocal order"},
    {2, 7, 1, "Entry and return gap sweeps at six launch staggers"},
};
static const struct accu_parameters parameters = {.ranges = ranges, .range_count = sizeof ranges / sizeof ranges[0]};
const struct accu_test_meta accu_meta_4058 = {.parameters = &parameters};

ACCU_TEST_TABLE(accu_ipl_watch_return_tests) = {
    ACCU_ON_DEMAND(IWR_ID, "cpu.imem-watch-return-brackets (Count)", ipl_watch_return,
                   .flags = ACCU_TEST_QUIET | ACCU_TEST_RCP_PHASE_ENTRY, .meta = &accu_meta_4058),
    {0},
};
