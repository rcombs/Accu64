#include "test_policy.h"
#include "boot/boot_probe.h"
#include "fault.h"
#include "memory/memory_map.h"
#include "probe_capture.h"
#include "probe_devices.h"
#include "rdram_fixtures.h"
#include "rdram_mode_manual_layout.h"

#include <rdk.h>

enum {
    ID = ACCU_RDRAM_MODE_MANUAL, MAGIC = 0x524d4d32, SLOT = 2,
    MODE_ADDR = 0xa3f0100c, ANCHOR = 0x501040,
    NEAR = 0x501080, FAR = 0x501880, ROWS = 2, VISITS = 2, WORDS = 8,
    AUTO = 64, LOCAL = 0xa4000100, REFRESH_ENABLE = 0x20000, REFRESH_BANK = 0x10000,
    BAD_QUIET = 1, BAD_PROGRAM = 2, BAD_MODE = 4, BAD_GUARD = 8, BAD_CONTROL = 16,
    BAD_APERTURE = 32, MAX_TRACE_COUNT = 25000, MAX_WEAK_COUNT = 5000,
};
#define CURRENT_BITS UINT32_C(0x00c0c0c0)
#define ANCHOR_TAG UINT32_C(0xf1e20db4)

static const uint32_t addresses[ROWS] = {NEAR, FAR};
static const uint32_t patterns[][2] = {
    {0xaaaa5555, 0x5555aaaa}, {0xf0f00f0f, 0x0f0ff0f0}, {0xffffffff, 0x33cc33cc},
};
static const unsigned codes[] = {
    0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 24, AUTO,
};
enum { PATTERNS = sizeof patterns / sizeof *patterns, CODES = sizeof codes / sizeof *codes };

static volatile const uint32_t *const vi = (void *)0xa4400000, *const ai = (void *)0xa4500000;
static volatile const uint32_t *const sp = (void *)0xa4040000, *const dp = (void *)0xa410000c;
static volatile const uint32_t *const pi = (void *)0xa4600010, *const si = (void *)0xa4800018;
static volatile const uint32_t *const ri = (void *)0xa4700000;
static volatile uint32_t *const mi = (void *)0xa4300000;
static volatile uint32_t *const imem = (void *)0xa4001000;
extern const uint32_t manual_observer[], manual_recover[], manual_observer_end[];

struct interval { uint32_t lo, hi; };
struct sample { struct interval time; uint32_t raw; };
struct word_pair { struct interval time; uint32_t words[2]; };
struct manual_trace {
    uint32_t command, restore, pattern[2];
    struct interval mode_write;
    struct sample anchor;
    struct word_pair weak_preseed;
    struct interval data_write;
    struct word_pair weak_written;
    struct sample weak_mode;
    struct interval restore_write;
    struct sample restore_first, restore_second;
    struct word_pair restored_preseed, restored_written;
    struct sample restore_late;
};
struct device_state {
    uint32_t vi, h_start, beam, ai_len, ai_status, sp_status, sp_full, sp_busy;
    uint32_t dp_status, pi, si, ri_mode, ri_select, refresh, mi_mode, mi_intr;
};
struct row {
    uint32_t sequence, code, placement, pattern, address, fault, mi_before, mi_after, ri_before, ri_after;
    struct manual_trace trace;
    uint32_t guards[4], peer_before[WORDS], peer_after[WORDS], peer_restored[WORDS];
    uint32_t original[WORDS], restored[WORDS], anchor_original, anchor_restored, anchor_after;
};
struct manual_packet {
    uint32_t magic, version, ready, failed, tv, size, slot, mode_addr, type, restore, completed, active_mi;
    struct device_state before, after;
    struct row rows[VISITS][ROWS][PATTERNS][CODES];
};
#define packet (*(struct manual_packet *)ACCU_SCRATCH(probe_packet))
static volatile struct manual_trace *const local = (void *)LOCAL;
static volatile uint32_t *const anchor = (void *)MANUAL_ANCHOR_ADDR;
_Static_assert(sizeof(struct manual_trace) == MANUAL_TRACE_BYTES &&
               offsetof(struct manual_trace, weak_mode) == MANUAL_MODE_READ &&
               offsetof(struct manual_trace, restore_late) == MANUAL_RESTORE_LATE,
               "Manual MODE assembly layout");
_Static_assert(sizeof(struct row) == 392 && sizeof packet <= ACCU_probe_packet_BYTES,
               "Manual MODE packet layout");
_Static_assert(ANCHOR >= ACCU_EXPANSION_FIXTURE_BASE && FAR + WORDS * 4 < ACCU_EXPANSION_FIXTURE_END &&
               (NEAR ^ FAR) == 0x800 && ANCHOR + 16 <= NEAR && (ANCHOR >> 21) == SLOT &&
               ((MANUAL_ANCHOR_ADDR & 0x1fffffffu) == ANCHOR), "Private same-device scratch extent");

/* Kept in base RAM. The selected Expansion Pak device can be weak during
 * the exception path, so retain everything needed to recover here. */
struct manual_recovery {
    uint32_t saved_mi, restore, original[WORDS], peer_original[WORDS], anchor;
    volatile uint32_t *scratch, *peer;
    bool owns_mi, weak;
};
#define saved (*(struct manual_recovery *)ACCU_SCRATCH(manual_mode_recovery))
ACCU_SCRATCH_CHECK(manual_mode_recovery, sizeof(struct manual_recovery), 4);

static void fence(void)
{
    __asm__ volatile("sync" ::: "memory");
}

static struct device_state devices(void)
{
    return (struct device_state){vi[0], vi[9], vi[4], ai[1], ai[3], sp[4], sp[5], sp[6],
                                 *dp, *pi, *si, ri[0], ri[3], ri[4], mi[0], mi[2]};
}

static bool quiet(struct device_state d)
{
    return !d.vi && !d.h_start && !d.ai_len && !(d.ai_status & 0xc0000000u) &&
           (d.sp_status & 0xd) == 1 && !d.sp_full && !d.sp_busy && !(d.dp_status & 0x742) &&
           !((d.pi | d.si) & 3) && (d.refresh & REFRESH_ENABLE) && !(d.mi_mode & 0x300);
}

static uint32_t manual_command(uint32_t automatic, unsigned code)
{
    if (code == AUTO)
        return automatic;
    const unsigned c = code ^ 63;
    return (automatic & ~(0x80000000u | CURRENT_BITS)) |
           (c & 1) << 6 | (c & 2) << 13 | (c & 4) << 20 |
           (c & 8) << 4 | (c & 16) << 11 | (c & 32) << 18;
}

static void restore_current(uint32_t mode, uint32_t automatic)
{
    typedef void (*recovery)(uint32_t, uint32_t, uint32_t);
    const uintptr_t address = (uintptr_t)imem + (manual_recover - manual_observer) * 4;
    ((recovery)address)(mode, automatic, saved.saved_mi & 0x7f);
}

static void recover_mode(void)
{
    if (!saved.weak)
        return;
    restore_current(MODE_ADDR, saved.restore);
    saved.weak = false;
}

static void restore_words(void)
{
    if (!saved.scratch)
        return;
    for (unsigned i = 0; i < WORDS; ++i) {
        saved.scratch[i] = saved.original[i];
        if (saved.peer[i] != saved.peer_original[i])
            saved.peer[i] = saved.peer_original[i];
    }
    *anchor = saved.anchor;
    fence();
}

static void restore_mi(void)
{
    if (!saved.owns_mi)
        return;
    mi[0] = (saved.saved_mi & 0x7f) | ((saved.saved_mi & 0x80) ? 0x100 : 0x80);
    fence();
    saved.owns_mi = false;
}

static void cleanup(void)
{
    recover_mode();
    restore_words();
    saved.scratch = NULL;
    restore_mi();
    accu_probe_restore_sp_video();
}

static uint32_t tag(unsigned index)
{
    return 0x195dce32u ^ index * 0x1721f6d5u;
}

/* Skip the four test words at indices 2 through 5 when checking the surrounding
 * guards. */
static unsigned guard_index(unsigned i)
{
    return i < 2 ? i : i + 4;
}

static bool valid_apertures(const volatile struct manual_trace *trace)
{
    const volatile struct interval *const intervals[] = {
        &trace->mode_write, &trace->anchor.time, &trace->weak_preseed.time, &trace->data_write,
        &trace->weak_written.time, &trace->weak_mode.time, &trace->restore_write,
        &trace->restore_first.time, &trace->restore_second.time, &trace->restored_preseed.time,
        &trace->restored_written.time, &trace->restore_late.time,
    };
    /* Unsigned Count deltas also cover a trace that straddles rollover. */
    const uint32_t start = trace->mode_write.lo;
    uint32_t previous = 0;
    for (unsigned i = 0; i < sizeof intervals / sizeof *intervals; ++i) {
        const uint32_t lo = intervals[i]->lo - start;
        const uint32_t hi = intervals[i]->hi - start;
        if (lo < previous || hi < lo || hi >= MAX_TRACE_COUNT)
            return false;
        previous = hi;
    }
    return trace->weak_preseed.time.lo - trace->mode_write.hi >= MANUAL_SETTLE &&
           trace->restored_preseed.time.lo - trace->restore_write.hi >= MANUAL_RECOVERY &&
           trace->restore_write.hi - start < MAX_WEAK_COUNT;
}

static unsigned measure(volatile struct row *r)
{
    volatile uint32_t *const cell = UncachedAddr((void *)(uintptr_t)(0x80000000 | r->address));
    volatile uint32_t *const peer =
        UncachedAddr((void *)(uintptr_t)(0x80000000 | addresses[r->placement ^ 1]));
    struct manual_trace plan = {.command = manual_command(saved.restore, r->code), .restore = saved.restore};
    for (unsigned i = 0; i < 2; ++i)
        plan.pattern[i] = patterns[r->pattern][i];
    for (unsigned i = 0; i < WORDS; ++i) {
        r->original[i] = saved.original[i] = cell[i];
        r->peer_before[i] = saved.peer_original[i] = peer[i];
    }
    r->anchor_original = saved.anchor = *anchor;
    saved.peer = peer;
    saved.scratch = cell;

    for (unsigned i = 0; i < 4; ++i)
        cell[guard_index(i)] = tag(i);
    for (unsigned i = 0; i < 2; ++i) {
        cell[2 + i] = plan.pattern[i];
        cell[4 + i] = ~plan.pattern[i];
    }
    *anchor = ANCHOR_TAG;
    *local = plan;
    fence();
    r->mi_before = mi[0];
    r->ri_before = ri[4];

    const unsigned length = saved.saved_mi & 0x7f;
    typedef void (*kernel)(uint32_t, volatile struct manual_trace *, volatile uint32_t *, uint32_t);
    saved.weak = true;
    ((kernel)(uintptr_t)imem)(MODE_ADDR, local, cell, length);
    r->trace = *local;
    const bool restored_mode = r->trace.restore_late.raw & 0x02000000u;
    if (restored_mode)
        saved.weak = false;
    recover_mode();
    r->mi_after = mi[0];
    r->ri_after = ri[4];

    unsigned errors = !restored_mode || r->trace.command != plan.command ||
                      r->trace.restore != plan.restore ? BAD_MODE : 0;
    if (r->mi_before != length || r->mi_after != length ||
        ((r->ri_before ^ r->ri_after) & ~REFRESH_BANK) || !(r->ri_after & REFRESH_ENABLE))
        errors |= BAD_QUIET;
    r->anchor_after = *anchor;
    for (unsigned i = 0; i < 4; ++i) {
        r->guards[i] = cell[guard_index(i)];
        if (r->guards[i] != tag(i))
            errors |= BAD_GUARD;
    }

    for (unsigned i = 0; i < WORDS; ++i) {
        r->peer_after[i] = peer[i];
        if (r->peer_after[i] != r->peer_before[i])
            errors |= BAD_GUARD;
    }
    if (r->anchor_after != ANCHOR_TAG)
        errors |= BAD_GUARD;
    if (r->code == AUTO) {
        if (r->trace.anchor.raw != ANCHOR_TAG)
            errors |= BAD_CONTROL;

        for (unsigned i = 0; i < 2; ++i)
            if (r->trace.weak_preseed.words[i] != plan.pattern[i] ||
                r->trace.weak_written.words[i] != plan.pattern[i] ||
                r->trace.restored_preseed.words[i] != plan.pattern[i] ||
                r->trace.restored_written.words[i] != plan.pattern[i])
                errors |= BAD_CONTROL;
    }
    restore_words();
    for (unsigned i = 0; i < WORDS; ++i) {
        r->restored[i] = cell[i];
        r->peer_restored[i] = peer[i];

        if (r->restored[i] != r->original[i] || r->peer_restored[i] != r->peer_before[i])
            errors |= BAD_GUARD;
    }
    r->anchor_restored = *anchor;
    if (r->anchor_restored != r->anchor_original)
        errors |= BAD_GUARD;
    if (!(errors & BAD_GUARD))
        saved.scratch = NULL;
    if (r->trace.pattern[0] != plan.pattern[0] || r->trace.pattern[1] != plan.pattern[1])
        errors |= BAD_PROGRAM;

    if (!valid_apertures(&r->trace))
        errors |= BAD_APERTURE;
    return errors;
}

static void sweep(volatile struct manual_packet *p)
{
    const unsigned arms = ROWS * PATTERNS * CODES;
    for (unsigned v = 0; v < VISITS && !p->failed; ++v)
        for (unsigned i = 0; i < arms && !p->failed; ++i) {
            const unsigned cell = v ? arms - 1 - i : i;
            const unsigned placement = cell / (PATTERNS * CODES);
            const unsigned pattern = cell / CODES % PATTERNS;
            volatile struct row *const r = &p->rows[v][placement][pattern][cell % CODES];
            r->sequence = v * arms + i + 1;
            r->address = addresses[placement];
            r->placement = placement;
            r->pattern = pattern;
            r->code = codes[cell % CODES];
            r->fault = measure(r);
            p->failed |= r->fault;
            p->completed += !r->fault;
        }
}

#include "rdram_mode_route.inc"
#include "rdram_mode_width.inc"
#include "rdram_mode_placement.inc"

static void test(struct accu_result *result)
{
    if (accu_test_argument() == ACCU_RDRAM_MODE_ROUTE ||
        accu_test_argument() == ACCU_RDRAM_MODE_ROUTE_SHAM) {
        test_routing(result, accu_test_argument() == ACCU_RDRAM_MODE_ROUTE_SHAM);
        return;
    }
    if (accu_test_argument() == ACCU_RDRAM_MODE_WIDTH) {
        test_widths(result);
        return;
    }

    if (accu_test_argument() == ACCU_RDRAM_MODE_PLACEMENT) {
        test_placement(result);
        return;
    }
    const uint32_t automatic = accu_boot_mode_restore(SLOT);
    void *const area = accu_expansion_workspace(ANCHOR, FAR + WORDS * 4 - ANCHOR);
    if (!area || !automatic || get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }

    if (!accu_probe_claim_sp_video(result))
        return;
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    saved = (typeof(saved)){.restore = automatic};
    accu_on_cleanup(cleanup);
    memset(&packet, 0, sizeof packet);
    data_cache_hit_writeback_invalidate(&packet, sizeof packet);
    volatile struct manual_packet *const p = UncachedAddr(&packet);
    p->magic = MAGIC;
    p->version = 3;
    p->tv = get_tv_type();
    p->size = get_memory_size();
    p->slot = SLOT;
    p->mode_addr = MODE_ADDR;
    p->restore = automatic;

    const bool parked = accu_probe_quiet_ntsc_video();
    p->before = devices();
    if (!parked || !quiet(p->before)) {
        p->failed = BAD_QUIET;
    } else {
        const unsigned words = manual_observer_end - manual_observer;
        for (unsigned i = 0; i < words; ++i)
            imem[i] = manual_observer[i];
        fence();

        for (unsigned i = 0; i < words; ++i)
            if (imem[i] != manual_observer[i])
                p->failed |= BAD_PROGRAM;
        data_cache_hit_writeback_invalidate(area, FAR + WORDS * 4 - ANCHOR);
        saved.saved_mi = p->before.mi_mode;
        const uint32_t length = saved.saved_mi & 0x7f;
        saved.owns_mi = true;
        mi[0] = length | 0x80;
        fence();
        p->active_mi = mi[0];
        mi[0] = length | 0x2000;
        fence();
        p->type = *(volatile const uint32_t *)(MODE_ADDR - 12);
        mi[0] = length | 0x1000;
        fence();

        if (p->active_mi != length || !p->type)
            p->failed |= BAD_MODE;
        if (!p->failed)
            sweep(p);
        restore_mi();
    }
    p->after = devices();
    if (!quiet(p->after) || p->after.mi_mode != p->before.mi_mode ||
        p->after.mi_intr != p->before.mi_intr || p->after.ri_mode != p->before.ri_mode ||
        p->after.ri_select != p->before.ri_select || ((p->after.refresh ^ p->before.refresh) & ~REFRESH_BANK))
        p->failed |= BAD_QUIET;
    p->ready = 1;
    fence();

    accu_probe_capture(ID, &packet, sizeof packet);
    accu_exact(result, p->failed, 0);
}

static const struct accu_parameter_range ranges_1504[] = {
    {0x4, 0x6, 1, "RDRAM mode"},
    {0x7, 0x7, 1, "Reciprocal routing, automatic-current sham"},
};

static const struct accu_parameters parameters_1504 = {
    .ranges = ranges_1504,
    .range_count = sizeof ranges_1504 / sizeof *ranges_1504
};

const struct accu_test_meta accu_meta_1504 = {
    .parameters = &parameters_1504
};

ACCU_TEST_TABLE(accu_rdram_mode_manual_tests) = {
    ACCU_ON_DEMAND(ID, "memory.rdram-mode-manual", test, .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_1504),
    {0},
};
