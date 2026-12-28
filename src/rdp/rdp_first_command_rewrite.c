#include "probe_capture.h"
#include "probe_devices.h"
#include "rdp_first_command_rewrite_layout.h"
#include "rdp_test.h"
#include "scratch_code.h"
#include "test_policy.h"

#include <rdk.h>
#include <string.h>

enum { ID = 2491, MAGIC = 0x52464331, /* RFC1 */
       PHASES = 6, FULLSYNC = 0xe9000000u, FREEZE = 2, GUARD = 0x61f5b384,
       REFRESH_ENABLE = 0x20000, DRAIN_LIMIT = 8192 };
enum { ADJACENT, BEFORE_16, BEFORE_64, AFTER_16, AFTER_64 };

static const struct route { uint32_t initial, edit; uint8_t spacing, freeze; } routes[] = {
    {0, 0, ADJACENT, 1}, {FULLSYNC, FULLSYNC, ADJACENT, 1},
    {0, FULLSYNC, ADJACENT, 1}, {FULLSYNC, 0, ADJACENT, 1},
    {0, FULLSYNC, BEFORE_16, 1}, {0, FULLSYNC, BEFORE_64, 1},
    {0, FULLSYNC, AFTER_16, 1}, {0, FULLSYNC, AFTER_64, 1},
    {0, FULLSYNC, ADJACENT, 0}, {FULLSYNC, 0, ADJACENT, 0},
    {0, 0, ADJACENT, 0}, {FULLSYNC, FULLSYNC, ADJACENT, 0},
};
enum { ROUTES = sizeof routes / sizeof *routes, FULL_ROWS = 4 * PHASES * ROUTES, DEFAULT_ROWS = 4 * ROUTES };
enum { BAD_SETUP = 1, BAD_CLOCK = 2, BAD_SNAPSHOT = 4, BAD_DRAIN = 8, BAD_SOURCE = 16,
       BAD_IRQ = 32, BAD_SELECTION = 64 };

struct snapshot { uint32_t open, current, current_close, status, status_close, mi, mi_close; };
struct work {
    uint32_t anchor[4], stamp[4];
    struct snapshot early, held;
    uint32_t thaw[2], irq[4], done;
};
struct devices { uint32_t ri, beam, vi_control, hstart, sp, mi, ai_len, ai_status, pi, si; };
struct row {
    uint32_t pass, phase, bank, route, flags;
    struct devices before, after;
    struct work w;
    uint32_t entry[4], final[4], terminal[6], ack;
};
struct report {
    uint32_t magic, version, full, count, expected, stride, flags;
    uint32_t command, code, start_pc, edit_pc, freeze_pc, current_pc;
    struct row row[];
};

#define LIVE (*(struct work *)ACCU_SCRATCH(dcr_work))
#define REPORT (*(struct report *)ACCU_SCRATCH(probe_packet))
#define SOURCE ((volatile uint32_t *)(uintptr_t)RFC_WORD_BUS)
#define COMMAND_END (RFC_WORD_PHYS + 8u)
#define PRIME_ADDR (RFC_WORD_PHYS + 32u)
_Static_assert(offsetof(struct work, anchor) == RFC_ANCHOR && offsetof(struct work, stamp) == RFC_STAMPS &&
               offsetof(struct work, early) == RFC_EARLY && offsetof(struct work, held) == RFC_HELD &&
               offsetof(struct work, thaw) == RFC_THAW && offsetof(struct work, irq) == RFC_IRQ &&
               offsetof(struct work, done) == RFC_DONE && sizeof(struct work) <= ACCU_dcr_work_BYTES &&
               RFC_CODE == ACCU_SCRATCH_BASE + ACCU_refresh_field_code_OFFSET &&
               RFC_CODE_BYTES == ACCU_refresh_field_code_BYTES &&
               RFC_WORD_PHYS >= (ACCU_SCRATCH_BASE & 0x1fffffffu) + ACCU_dcr_work_OFFSET + ACCU_dcr_work_BYTES &&
               PRIME_ADDR + 16 < (ACCU_SCRATCH_BASE & 0x1fffffffu) + ACCU_PROBE_PACKET_OFFSET &&
               sizeof(struct row) == 276 && sizeof(struct report) == 52 &&
               sizeof(struct report) + FULL_ROWS * sizeof(struct row) <= ACCU_probe_packet_BYTES,
               "RFC1 fixed scratch views");

extern const uint32_t rfc_cpu[], rfc_cpu_end[], rfc_long[], rfc_short[];
extern const uint32_t rfc_start[], rfc_rewrite[], rfc_freeze[], rfc_current[];
static volatile const uint32_t *const ri = (void *)0xa4700010;
static volatile const uint32_t *const vi = (void *)0xa4400000, *const ai = (void *)0xa4500000;
static volatile const uint32_t *const pi = (void *)0xa4600010, *const si = (void *)0xa4800018;

static void sync_bus(void)
{
    __asm__ volatile("sync" ::: "memory");
}

static struct devices state(void)
{
    return (struct devices){*ri, vi[4], vi[0], vi[9], *sp_status, *mi_interrupt, ai[1], ai[3], *pi, *si};
}

static bool quiet(const struct devices *s)
{
    return (s->ri & REFRESH_ENABLE) && !s->vi_control && !s->hstart &&
           (s->sp & 13) == 1 && !s->ai_len && !(s->ai_status & 0xc0000000u) && !((s->pi | s->si) & 3);
}

static bool drain(uint32_t end)
{
    const uint32_t start = TICKS_READ();
    do {
        if (dpc[DPC_CURRENT] == end && !(dpc[DPC_STATUS] & DPC_BUSY))
            return true;
    } while (TICKS_READ() - start < DRAIN_LIMIT);
    return false;
}

static void recover_dpc(void)
{
    const unsigned status = dpc[DPC_STATUS];
    if (status & FREEZE) {
        dpc[DPC_STATUS] = 4;
        sync_bus();
    }
    if ((status & DPC_BUSY) && !drain(dpc[DPC_END])) {
        dpc[DPC_STATUS] = 0x20; /* Flush only on bounded recovery of a test-owned range. */
        sync_bus();
    }
}

static void restore(void)
{
    recover_dpc();
    accu_rdp_restore();
    accu_probe_restore_video();
}

static bool prime(void)
{
    SOURCE[8] = FULLSYNC;
    SOURCE[9] = 0;
    sync_bus();
    dpc[DPC_START] = PRIME_ADDR;
    sync_bus();
    dpc[DPC_END] = PRIME_ADDR + 8;
    sync_bus();

    if (!accu_rdp_wait_dp() || !drain(PRIME_ADDR + 8))
        return false;
    *mi_mode = 0x800;
    sync_bus();
    return !(*mi_interrupt & MI_DP);
}

static void install(const struct route *r, size_t bytes)
{
    uint32_t image[RFC_CODE_BYTES / 4];
    memcpy(image, rfc_cpu, bytes);
    uint32_t *const start = image + (rfc_start - rfc_cpu);
    uint32_t *const edit = image + (rfc_rewrite - rfc_cpu);
    const uint32_t *const plane = r->spacing == BEFORE_16 || r->spacing == AFTER_16 ? rfc_short : rfc_long;
    uint32_t *const earlier = image + (plane - rfc_cpu);
    if (r->spacing == BEFORE_16 || r->spacing == BEFORE_64) {
        earlier[0] = *edit;
        *edit = 0;
    }

    if (r->spacing == AFTER_16 || r->spacing == AFTER_64) {
        earlier[0] = start[0];
        earlier[1] = start[1];
        start[0] = start[1] = 0;
    }
    if (!r->freeze)
        image[rfc_freeze - rfc_cpu] = 0;
    accu_install_code((void *)(uintptr_t)RFC_CODE, image, bytes);
}

static bool clocks(const struct row *r, unsigned phase)
{
    const struct work *const w = &r->w;
    const unsigned half = w->stamp[1] - w->stamp[0] - 1;
    return w->done && w->anchor[1] - w->anchor[0] < 128 &&
           (w->anchor[2] ^ w->anchor[3]) == RFC_BANK && !!(w->anchor[3] & RFC_BANK) == r->bank &&
           !((w->anchor[3] ^ r->before.ri) & ~(uint32_t)RFC_BANK) &&
           !((r->after.ri ^ r->before.ri) & ~(uint32_t)RFC_BANK) &&
           w->stamp[2] - w->anchor[1] - RFC_BANK_AGE < 128 && half < 2 &&
           w->stamp[2] - w->stamp[0] == 4 && (2 * (w->stamp[2] % 3) + half) % PHASES == phase &&
           w->early.mi_close - w->stamp[3] < 256 && w->early.current_close - w->early.open < 128 &&
           w->held.open - w->early.mi_close - RFC_SETTLE < 32 &&
           w->irq[2] - w->thaw[1] < RFC_IRQ_WAIT + 64;
}

static bool edit_first(const struct route *route)
{
    return route->spacing == BEFORE_16 || route->spacing == BEFORE_64;
}

static unsigned check(struct row *r, const struct route *route)
{
    const struct work *const w = &r->w;
    const bool early = edit_first(route);
    const bool fullsync = (early ? route->edit : route->initial) == FULLSYNC;
    unsigned flags = 0;
    if (!quiet(&r->before) || !quiet(&r->after) || (r->before.mi & MI_DP) || r->before.sp != r->after.sp)
        flags |= BAD_SETUP;
    if (!clocks(r, r->phase))
        flags |= BAD_CLOCK;

    const unsigned held_bits = (route->freeze ? FREEZE : 0) | (early ? COMMAND_BUSY : 0);
    if (w->early.current != (early ? RFC_WORD_PHYS : COMMAND_END) || w->held.current != COMMAND_END ||
            ((w->early.status ^ held_bits) & (DPC_BUSY | 7)) || ((w->held.status ^ held_bits) & (DPC_BUSY | 7)))
        flags |= BAD_SNAPSHOT;
    if (r->terminal[1] != COMMAND_END || (r->terminal[2] & (DPC_BUSY | 7)) ||
            r->terminal[3] != RFC_WORD_PHYS || r->terminal[4] != COMMAND_END)
        flags |= BAD_DRAIN;
    if (r->entry[0] != GUARD || r->entry[1] != route->initial || r->entry[2] || r->entry[3] != ~GUARD ||
            r->final[0] != GUARD || r->final[1] != route->edit || r->final[2] || r->final[3] != ~GUARD)
        flags |= BAD_SOURCE;

    const bool dp = !!(r->after.mi & MI_DP);
    if (dp != fullsync)
        flags |= BAD_SELECTION;
    if ((r->ack & MI_DP) || (w->early.mi & MI_DP) ||
            !!(w->held.mi & MI_DP) != (!route->freeze && dp) || !!(w->irq[3] & MI_DP) != dp ||
            (!dp && w->irq[2] - w->thaw[1] < RFC_IRQ_WAIT))
        flags |= BAD_IRQ;
    return flags;
}

static void score(struct accu_result *result, const struct report *p)
{
    for (unsigned i = 0; i < p->count; ++i) {
        const struct row *const r = &p->row[i];
        const struct route *const route = &routes[r->route];
        if (!route->freeze || !(r->w.irq[3] & MI_DP))
            continue;
        const int lo = (int)(r->w.irq[0] - r->w.thaw[0]);
        const int hi = (int)(r->w.irq[2] - r->w.thaw[0]);

        const int expected = edit_first(route) ? 57 : 48;
        /* Compare the positive poll separately from command selection.
           The opening can be within one Count of the observed grid. */
        accu_timing_check(result, hi, expected - 1, expected + 1);
        accu_timing_check(result, hi - lo, 14, 16);
    }
}

static bool prepare_backing(struct row *r, uint32_t initial)
{
    data_cache_hit_writeback_invalidate((void *)(0x80000000u | (RFC_WORD_PHYS - 16)), 64);
    if (!prime())
        return false;

    SOURCE[-1] = GUARD;
    SOURCE[0] = initial;
    SOURCE[1] = 0;
    SOURCE[2] = ~GUARD;
    sync_bus();
    for (unsigned i = 0; i < 4; ++i)
        r->entry[i] = (SOURCE - 1)[i];
    return true;
}

static bool measure(struct row *r, uint32_t edit, unsigned phase)
{
    LIVE = (struct work){0};
    r->before = state();
    if (!quiet(&r->before) || (r->before.mi & MI_DP))
        return false;
    ((void (*)(struct work *, unsigned, uint32_t, unsigned))(uintptr_t)RFC_CODE)(
        &LIVE, r->bank * RFC_BANK, edit, phase);
    r->w = LIVE;
    return true;
}

static bool drain_mapped_range(uint32_t start, uint32_t end)
{
    const uint32_t origin = TICKS_READ();
    do {
        const uint32_t current = dpc[DPC_CURRENT];
        if (current < start || current > end)
            return false;
        if (current == end && !(dpc[DPC_STATUS] & DPC_BUSY))
            return true;
    } while (TICKS_READ() - origin < DRAIN_LIMIT);
    return false;
}

static bool finish_range(struct row *r, uint32_t start, uint32_t end)
{
    /* A completed NOP is a drained exact range with MI.DP clear at
       the full poll horizon. Pending data at the deadline is a failure. */
    r->terminal[0] = TICKS_READ();
    const bool drained = start ? drain_mapped_range(start, end) : drain(end);
    r->terminal[1] = dpc[DPC_CURRENT];
    r->terminal[2] = dpc[DPC_STATUS];
    r->terminal[3] = dpc[DPC_START];
    r->terminal[4] = dpc[DPC_END];
    r->terminal[5] = TICKS_READ();
    r->after = state();
    for (unsigned i = 0; i < 4; ++i)
        r->final[i] = (SOURCE - 1)[i];
    *mi_mode = 0x800;
    sync_bus();
    r->ack = *mi_interrupt;
    return drained;
}

static bool finish(struct row *r, uint32_t end)
{
    return finish_range(r, 0, end);
}

/* Rewrite the first command while the engine is frozen. Which version takes
 * effect reveals whether the original was already fetched before the rewrite. */
static void visit(struct row *r, size_t bytes)
{
    const struct route *const route = &routes[r->route];
    if (!prepare_backing(r, route->initial)) {
        r->flags = BAD_SETUP;
        return;
    }
    install(route, bytes);
    if (!measure(r, route->edit, r->phase)) {
        r->flags = BAD_SETUP;
        return;
    }

    const bool drained = finish(r, COMMAND_END);
    r->flags = check(r, route) | (drained ? 0 : BAD_DRAIN);
}

static void test(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    if (!accu_probe_claim_rdp_video(result))
        return;
    accu_on_cleanup(restore);

    C0_WRITE_STATUS(C0_STATUS() & ~1u);

    const bool full = accu_test_argument() != 0;
    const size_t bytes = 4 * (rfc_cpu_end - rfc_cpu);
    struct report *const p = &REPORT;
    *p = (struct report){.magic = MAGIC, .version = 1, .full = full,
                         .expected = full ? FULL_ROWS : DEFAULT_ROWS, .stride = sizeof(struct row),
                         .command = RFC_WORD_PHYS, .code = RFC_CODE,
                         .start_pc = RFC_CODE + 4 * (rfc_start - rfc_cpu),
                         .edit_pc = RFC_CODE + 4 * (rfc_rewrite - rfc_cpu),
                         .freeze_pc = RFC_CODE + 4 * (rfc_freeze - rfc_cpu),
                         .current_pc = RFC_CODE + 4 * (rfc_current - rfc_cpu) + 4};

    if (!accu_probe_quiet_ntsc_video() || bytes > RFC_CODE_BYTES) {
        p->flags = BAD_SETUP;
        goto done;
    }
    const unsigned phases = full ? PHASES : 2, passes = full ? 2 : 1;
    const unsigned per_pass = 2 * phases * ROUTES;
    for (unsigned i = 0; i < per_pass * passes; ++i) {
        const unsigned pass = i / per_pass;
        const unsigned cell = pass ? p->expected - i - 1 : i;

        struct row *const r = &p->row[p->count++];
        *r = (struct row){.pass = pass, .phase = (cell / (2 * ROUTES)) * (full ? 1 : 3),
                          .bank = (cell & 1) ^ ((cell / 2) & 1), .route = (cell / 2) % ROUTES};
        visit(r, bytes);
        p->flags |= r->flags;
        if (r->flags & (BAD_SETUP | BAD_DRAIN))
            break;
    }
done:
    if (p->count != p->expected)
        p->flags |= BAD_SETUP;

    accu_exact(result, p->flags, 0);
    if (!p->flags)
        score(result, p);
    accu_probe_capture(ID, p, sizeof(*p) + p->count * sizeof(struct row));
}

static const struct accu_parameter_range ranges[] = {{1, 1, 1, "Six phases with reciprocal visits"}};
static const struct accu_parameters parameters = {.ranges = ranges, .range_count = 1};
const struct accu_test_meta accu_meta_2491 = {.parameters = &parameters};

#include "rdp_ordered_read_drain.inc"
ACCU_TEST_TABLE(accu_rdp_first_command_rewrite_tests) = {
    {ID, "rdp.first-command-rewrite-freeze (Count)", test, .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI,
     .meta = &accu_meta_2491},
    {DRO_ID, "rdp.posted-command-first-read (Count)", ordered_read_drain,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_2492},
    {0},
};
