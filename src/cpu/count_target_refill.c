#include "count_phase.h"
#include "count_target_refill_layout.h"
#include "probe_capture.h"
#include "probe_devices.h"
#include "rdp/rdp_test.h"
#include "rdram_fixtures.h"
#include "refresh.h"
#include "refresh_pause.h"
#include "scratch_code.h"
#include "test_policy.h"

#include <exception.h>
#include <rdk.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

enum {
    TEST_ID = 1556, GUARD_ID = 1557, MAGIC = 0x43545231, /* CTR1 */
    VISITS = 2, PATHS = 4, CONSUMERS = 2, HALVES = 2, ARMS = 11 * CONSUMERS * HALVES,
    ROWS = VISITS * ARMS, RI_ENABLE = 1u << 17, RI_BANK = 1u << 16,
    EMPTY_CONTROL = 0x13016, EMPTY_VSTART = 0x03ff0000, PAUSE_MAX = 6000,
};
enum { JUMP_FIRST, JUMP_MID, NEXT_LINE, SAME_LINE };
enum { WARM, SHAM, DISPLACED };
enum { COPY, HOT_STORE };
enum { BAD_SETUP = 1, BAD_REFRESH = 2, BAD_TAG = 4, BAD_PHASE = 8, BAD_SAMPLE = 16, BAD_CODE = 32 };

struct live {
    uint32_t store, pre_tags[5], post_tags[5], taglo, taghi, source;
    uint32_t stamps[6], copy, hot_store, delayed, done;
    uint32_t edge_lo, edge_hi, anchor_valid, reserved;
};

struct row {
    uint32_t visit, path, consumer, half, state, errors, target, route, peer;
    uint32_t refresh_before, refresh_during, refresh_after, pause_written, probe_ready;
    uint32_t window_open, window_close, resume, recovery, cycles;
    struct live time;
};

struct packet {
    uint32_t magic, version, count, completed, errors, stride, arms, paths, consumers, halves;
    uint32_t runner, jump, jump_delay, target, middle, landing_tail, alias, sham, live;
    uint32_t devices_busy, pause_limit, recovery_min, vi_control, vi_hstart, vi_vstart;
    uint32_t initial_ri, final_ri, body_count;
    struct row rows[ROWS];
};

struct pause_state {
    volatile uint32_t armed_ri;
    exception_handler_t previous;
    uint32_t started, id;
};

#define GUARD (*(struct pause_state *)ACCU_SCRATCH(count_target_guard))
#define LIVE (*(struct live *)ACCU_SCRATCH(count_target_live))
#define PACKET (*(struct packet *)ACCU_SCRATCH(probe_packet))

extern const uint32_t accu_ctr_runner[], accu_ctr_runner_end[], accu_ctr_jump_pre[], accu_ctr_jump[];
extern const uint32_t accu_ctr_finish[], accu_ctr_body_first[], accu_ctr_body_middle[], accu_ctr_hot_store[];

static volatile uint32_t *const vi = (void *)0xa4400000u, *const ri = (void *)0xa4700010u;

ACCU_SCRATCH_CHECK(count_target_runner, CTR_RUNNER_BYTES, 32);
ACCU_SCRATCH_CHECK(count_target_body, CTR_BODY_BYTES, 32);
ACCU_SCRATCH_CHECK(count_target_live, CTR_LIVE_BYTES, 16);
ACCU_SCRATCH_CHECK(count_target_guard, sizeof(struct pause_state), 16);
ACCU_SCRATCH_BEFORE(count_target_body, count_target_runner);
ACCU_SCRATCH_BEFORE(count_target_runner, count_target_alias);
ACCU_SCRATCH_BEFORE(count_target_alias, count_target_sham);
ACCU_SCRATCH_BEFORE(count_target_sham, count_target_live);
ACCU_SCRATCH_BEFORE(count_target_live, count_target_guard);
_Static_assert(CTR_RUNNER == ACCU_SCRATCH_BASE + ACCU_count_target_runner_OFFSET &&
               CTR_TARGET == ACCU_SCRATCH_BASE + ACCU_count_target_body_OFFSET + CTR_BODY_PREFIX &&
               CTR_LIVE == ACCU_SCRATCH_BASE + ACCU_count_target_live_OFFSET &&
               (CTR_TARGET & 0x3fff) == (ACCU_count_target_alias_OFFSET & 0x3fff) &&
               (CTR_TARGET & 0x3fff) + 64 <= (ACCU_count_target_sham_OFFSET & 0x3fff) &&
               (ACCU_count_target_sham_OFFSET & 0x3fff) + 32 <= (CTR_RUNNER & 0x3fff),
               "CTR only replaces the first landing line");
_Static_assert(sizeof(struct live) == CTR_LIVE_BYTES && offsetof(struct live, pre_tags) == CTR_PRE_TAGS &&
               offsetof(struct live, stamps) == CTR_STAMPS && offsetof(struct live, done) == CTR_DONE &&
               offsetof(struct live, edge_lo) == CTR_EDGE_LO && offsetof(struct live, edge_hi) == CTR_EDGE_HI &&
               offsetof(struct live, anchor_valid) == CTR_ANCHOR_VALID && sizeof(struct row) == 188 && offsetof(struct packet, rows) == 112 &&
               sizeof PACKET + 64 <= ACCU_probe_packet_BYTES, "CTR assembly and packet layout");

static void sync_bus(void)
{
    __asm__ volatile("sync" ::: "memory");
}

static void settle(uint32_t ticks)
{
    const uint32_t begin = TICKS_READ();
    while (TICKS_READ() - begin < ticks) {}
}

static void resume_refresh(void)
{
    if (GUARD.armed_ri & RI_ENABLE) {
        *ri = GUARD.armed_ri;
        sync_bus();
        GUARD.armed_ri = 0;
    }
}

static void fault(exception_t *exception)
{
    resume_refresh();
    if (GUARD.previous)
        GUARD.previous(exception);
}

static void restore(void)
{
    resume_refresh();
    register_exception_handler(GUARD.previous);
    accu_probe_restore_video();
}

static bool tagged(uint32_t tag, uint32_t address, uint32_t valid)
{
    return (tag & 0x0fffffc0) == (((address & 0x1ffff000) >> 4) | valid);
}

static void plan(struct row *r, unsigned visit, unsigned slot)
{
    const unsigned path_slots = 3 * CONSUMERS * HALVES;
    const unsigned path = slot / path_slots;
    const unsigned cell = slot % path_slots;
    const unsigned states = path == SAME_LINE ? 2 : 3;
    r->visit = visit;
    r->path = path;
    r->consumer = cell / states / HALVES;
    r->half = cell / states % HALVES;
    r->state = cell % states;
    r->target = CTR_TARGET + ((path == JUMP_MID || path == SAME_LINE) ? CTR_MIDDLE : 0);
    r->route = path <= JUMP_MID ? CTR_RUNNER + CTR_JUMP_PRE_OFF : r->target - 44;
    r->peer = r->state == DISPLACED ? (uintptr_t)ACCU_SCRATCH(count_target_alias) :
        r->state == SHAM ? (uintptr_t)ACCU_SCRATCH(count_target_sham) : CTR_TARGET;
}

static unsigned inspect(const struct row *r, bool pause)
{
    const struct live *const s = &r->time;
    unsigned errors = 0;
    const unsigned pre[] = {r->route, r->route + 40, r->state == DISPLACED ? r->peer : CTR_TARGET,
                            CTR_TARGET + 32, CTR_LIVE};
    const unsigned post[] = {r->route, r->route + 40, CTR_TARGET, CTR_TARGET + 32, CTR_LIVE};
    for (unsigned i = 0; i < sizeof pre / sizeof pre[0]; ++i) {
        const uint32_t valid = i == 4 ? 0xc0 : 0x80;

        if (!tagged(s->pre_tags[i], pre[i], valid) || !tagged(s->post_tags[i], post[i], valid))
            errors |= BAD_TAG;
    }

    const uint32_t a = s->stamps[2], b = s->stamps[3];
    const uint32_t immediate = r->consumer == COPY ? s->copy : s->hot_store;
    const uint32_t unused = r->consumer == COPY ? s->hot_store : s->copy;
    if (!s->done || s->source != r->route + 40 || unused !=
        (r->consumer == COPY ? CTR_STORE_SENTINEL : CTR_COPY_SENTINEL) ||
        b - a > 1024 || s->delayed - a > b - a || immediate - (a - 1) > b - a + 2)
        errors |= BAD_SAMPLE;
    if (s->stamps[1] - s->stamps[0] != 1 + r->half)
        errors |= BAD_PHASE;

    if (!pause && (!s->anchor_valid || s->edge_hi == s->edge_lo || s->edge_hi - s->edge_lo >= 64 ||
                   a - s->edge_hi - CTR_ANCHOR_AGE >= 32))
        errors |= BAD_REFRESH;
    if (pause && (s->anchor_valid || s->edge_hi == s->edge_lo ||
                  r->window_open - s->edge_hi < TICKS_FROM_US(2) ||
                  r->pause_written - s->edge_lo >= 512))
        errors |= BAD_REFRESH;
    const uint32_t expected = pause ? r->refresh_before & ~RI_ENABLE : r->refresh_before;
    if (!(r->refresh_before & RI_ENABLE) ||
        ((r->refresh_before ^ r->refresh_after) & ~RI_BANK) ||
        ((expected ^ r->refresh_during) & ~RI_BANK) ||
        (pause && (r->probe_ready - r->pause_written < TICKS_FROM_US(2) ||
                   r->resume - r->window_open >= PAUSE_MAX || r->recovery < TICKS_FROM_MS(45))) ||
        a - r->probe_ready > r->window_close - r->probe_ready ||
        b - r->probe_ready > r->window_close - r->probe_ready)
        errors |= BAD_REFRESH;
    return errors;
}

static bool measure(struct row *r, bool pause)
{
    uint32_t image[CTR_BODY_BYTES / 4];
    const uint32_t *const body = r->target == CTR_TARGET ? accu_ctr_body_first : accu_ctr_body_middle;
    memcpy(image, body, sizeof image);
    if (r->consumer == HOT_STORE)
        image[(r->target - (CTR_TARGET - CTR_BODY_PREFIX)) / 4] = accu_ctr_hot_store[0];

    accu_install_code(ACCU_SCRATCH(count_target_body), image, sizeof image);
    void *const jump_word = (void *)(CTR_RUNNER + CTR_JUMP_PRE_OFF + 36);
    const uint32_t jump = 0x08000000u | ((r->target >> 2) & 0x03ffffffu);
    *(volatile uint32_t *)UncachedAddr(jump_word) = jump;
    sync_bus();
    inst_cache_hit_invalidate(jump_word, 4);
    LIVE = (struct live){.store = CTR_STORE_SENTINEL, .source = r->route + 40};

    if (pause) {
        vi[0] = 0;
        sync_bus();
    }
    const uint32_t stopped = vi[0];
    r->refresh_before = *ri;
    if (stopped || !(r->refresh_before & RI_ENABLE)) {
        r->errors = stopped ? BAD_SETUP : BAD_REFRESH;
        return false;
    }

    struct refresh_pause gate = {.opened = TICKS_READ()};
    if (pause) {
        if (!refresh_pause_interior(&GUARD.armed_ri, &gate)) {
            r->errors = BAD_REFRESH;
            return false;
        }
        r->refresh_before = GUARD.armed_ri;
        settle(TICKS_FROM_US(2));
    }

    const uint32_t during = *ri;
    const uint32_t ready = TICKS_READ();
    const bool refresh_on = during & RI_ENABLE;
    if (refresh_on != pause)
        ((void (*)(struct live *, uint32_t, uint32_t, unsigned))CTR_RUNNER)(
            &LIVE, r->route, r->peer, r->half | (pause ? 0 : CTR_ANCHOR_FLAG));
    const uint32_t closed = TICKS_READ();

    uint32_t resume = 0;
    if (pause) {
        resume_refresh();
        resume = TICKS_READ();
    }
    const uint32_t after = *ri;
    if (pause) {
        vi[0] = EMPTY_CONTROL;
        sync_bus();
        settle(TICKS_FROM_MS(45));
    }

    r->refresh_during = during;
    r->refresh_after = after;
    r->pause_written = gate.written;
    r->probe_ready = ready;
    r->window_open = gate.opened;
    r->window_close = closed;
    r->resume = resume;
    r->recovery = pause ? TICKS_READ() - resume : 0;
    r->time = LIVE;
    if (pause) {
        /* In the guarded profile the edge times the disable only.
         * Leave anchor_valid clear. It means the jump itself was gated
         * to live refresh and must match its sham in score_order. */
        r->time.edge_lo = gate.lower;
        r->time.edge_hi = gate.upper;
    }
    r->errors = inspect(r, pause);

    if (!accu_count_phase_cycles(r->time.stamps, &r->cycles))
        r->errors |= BAD_PHASE;
    if (memcmp(UncachedAddr(ACCU_SCRATCH(count_target_body)), image, sizeof image) ||
        *(volatile const uint32_t *)UncachedAddr(jump_word) != jump)
        r->errors |= BAD_CODE;
    return (r->errors & BAD_REFRESH) == 0;
}

/* The delay-slot Count read and the first target read bracket the redirect.
 * Compare their separation across target states to locate the refill cost. */
static void score_order(struct accu_result *result, const struct packet *p)
{
    for (unsigned i = 0; i < p->completed; ++i) {
        const struct row *const r = &p->rows[i];
        const uint32_t *const s = r->time.stamps;
        const uint32_t entry = r->consumer == COPY ? r->time.copy : r->time.hot_store;
        const uint32_t final = r->time.delayed;
        const bool cold = r->state == DISPLACED;

        accu_timing_check(result, (int32_t)(s[3] - final), 1, 1);
        accu_timing_check(result, (int32_t)(entry - final), -1, 0);
        if (!cold) {
            accu_timing_check(result, (int32_t)(entry - s[2]), 1, 1);
            accu_timing_check(result, (int32_t)(s[3] - s[2]), 2 + r->half, 2 + r->half);
        }

        if (r->state == SHAM)
            continue;
        const bool follows_sham = cold != (r->visit != 0);
        const struct row *const sham = follows_sham ? r - 1 : r + 1;
        const uint32_t *const control = sham->time.stamps;
        if (r->time.anchor_valid &&
            (s[2] - r->time.edge_hi > control[2] - sham->time.edge_lo ||
             control[2] - sham->time.edge_hi > s[2] - r->time.edge_lo)) {
            accu_exact(result, BAD_REFRESH, 0);
            return;
        }

        const uint32_t sham_entry = sham->consumer == COPY ? sham->time.copy : sham->time.hot_store;
        const int32_t change = (int32_t)((s[3] - s[2]) - (control[3] - control[2]));
        const int32_t entry_change = (int32_t)((entry - s[2]) - (sham_entry - control[2]));
        const int32_t uncharged = change - entry_change;
        accu_timing_check(result, uncharged, cold ? -1 : 0, cold ? 1 : 0);
        if (cold) {
            /* Both quiet VI profiles agree on the cold line cost. */
            accu_timing_check(result, change, 25, 26);
        } else {
            accu_timing_check(result, change, 0, 0);
        }
    }
}

static void capture_after_cleanup(struct accu_result *result)
{
    (void)result;
    struct packet *const p = &PACKET;
    p->body_count = TICKS_READ() - GUARD.started;
    accu_probe_capture(GUARD.id, p, offsetof(struct packet, rows) + p->completed * sizeof(struct row));
}

static void run(struct accu_result *result, bool pause)
{
    const uint32_t started = TICKS_READ();
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    struct packet *const p = &PACKET;
    *p = (struct packet){
        .magic = MAGIC, .version = 2, .count = ROWS, .stride = sizeof(struct row),
        .arms = ARMS, .paths = PATHS, .consumers = CONSUMERS, .halves = HALVES,
        .runner = CTR_RUNNER, .jump = CTR_RUNNER + 4 * (accu_ctr_jump - accu_ctr_runner),
        .jump_delay = CTR_RUNNER + 4 * (accu_ctr_jump - accu_ctr_runner) + 4,
        .target = CTR_TARGET, .middle = CTR_TARGET + CTR_MIDDLE,
        .landing_tail = CTR_RUNNER + 4 * (accu_ctr_finish - accu_ctr_runner),
        .alias = (uintptr_t)ACCU_SCRATCH(count_target_alias),
        .sham = (uintptr_t)ACCU_SCRATCH(count_target_sham), .live = CTR_LIVE,
    };

    const unsigned runner_bytes = 4 * (accu_ctr_runner_end - accu_ctr_runner);
    const uint32_t saved = C0_STATUS();
    C0_WRITE_STATUS(saved & ~1u);
    accu_probe_save_video();
    GUARD = (struct pause_state){.started = started, .id = pause ? GUARD_ID : TEST_ID};
    GUARD.previous = register_exception_handler(fault);
    accu_on_cleanup(restore);
    accu_after_cleanup(capture_after_cleanup);
    const bool quiet = accu_probe_quiet_ntsc_video();
    p->vi_control = vi[0];
    p->vi_hstart = vi[9];
    p->vi_vstart = vi[10];
    p->initial_ri = *ri;

    if (!quiet || p->vi_control || p->vi_hstart || p->vi_vstart != EMPTY_VSTART ||
        runner_bytes > CTR_RUNNER_BYTES ||
        4 * (accu_ctr_jump_pre - accu_ctr_runner) != CTR_JUMP_PRE_OFF || p->landing_tail != CTR_RUNNER + CTR_FINISH_OFF) {
        p->errors = BAD_SETUP;
        goto done;
    }
    p->devices_busy = accu_refresh_devices_busy();
    p->pause_limit = pause ? PAUSE_MAX : 0;
    p->recovery_min = pause ? TICKS_FROM_MS(45) : 0;

    if (p->devices_busy || !(p->initial_ri & RI_ENABLE)) {
        p->errors = BAD_REFRESH;
        goto done;
    }
    vi[3] = 1023;
    static const uint32_t inert[8] = {0};
    accu_install_code(ACCU_SCRATCH(count_target_runner), accu_ctr_runner, runner_bytes);
    accu_install_code(ACCU_SCRATCH(count_target_alias), inert, sizeof inert);
    accu_install_code(ACCU_SCRATCH(count_target_sham), inert, sizeof inert);

    bool ready = true;
    for (unsigned visit = 0; visit < VISITS && ready; ++visit)
        for (unsigned slot = 0; slot < ARMS && ready; ++slot) {
            struct row *const r = &p->rows[p->completed++];
            plan(r, visit, visit ? ARMS - 1 - slot : slot);
            ready = measure(r, pause);
            p->errors |= r->errors;
        }
done:
    p->final_ri = *ri;

    if ((p->initial_ri ^ p->final_ri) & ~RI_BANK)
        p->errors |= BAD_REFRESH;
    C0_WRITE_STATUS(saved);
    accu_exact(result, p->errors, 0);
    if (!p->errors) {
        accu_exact(result, p->completed, p->count);
        score_order(result, p);
    }
}

static void count_target_refill(struct accu_result *result)
{
    run(result, false);
}

static void count_target_guarded(struct accu_result *result)
{
    run(result, true);
}

#include "count_target_successor.inc"
#include "icache/posted_irefill.inc"

ACCU_TEST_TABLE(accu_count_target_refill_tests) = {
    {TEST_ID, "cpu.count-delay-slot-target-refill", count_target_refill, .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI},
    ACCU_ON_DEMAND(GUARD_ID, "cpu.count-delay-slot-target-refill-guarded", count_target_guarded,
                   .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI),
    {CTS_ID, "cpu.count-delay-slot-successor (Count)", count_target_successor,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI, .meta = &accu_cts_meta},
    {PWI_ID, "cpu.posted-word-before-icache-refill (CPU clocks)", posted_irefill,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI},
    {0},
};
