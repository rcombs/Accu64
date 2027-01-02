#include "ri_vertical_strobe_layout.h"

#include "accu64.h"
#include "cpu/count_phase.h"
#include "fault.h"
#include "probe_capture.h"
#include "probe_devices.h"
#include "rdp/rdp_vi.h"
#include "rdram_fixtures.h"
#include "refresh.h"
#include "refresh_hw.h"
#include "ri_bank_train.h"
#include "scratch_code.h"
#include "test_policy.h"

#include <stddef.h>

enum {
    ID = 4170, MAGIC = 0x52565331, /* RVS1 */
    BANK = 0x10000, ENABLE = 0x20000, RI = 0xa4700010u, VI = 0xa4400000u,
    RVS_MI_MASK = 0xa430000cu, VI_PENDING_MASK = 8, CLEAR_MASK = 0x555, SET_VI = 0x80,
    CONTROL = 0x13016, H_SYNC = 3093, V_SYNC = 525, LEAP = H_SYNC << 16 | H_SYNC,
    EMPTY = 0x03ff0000, PASSING = 0x002501ff, SINK = 0x601dc0, WORD = 0x748a5d21,
    FIRST_LINE = 128, LINE_STEP = 22, LINES = 13, LAST_LINE = FIRST_LINE + LINE_STEP * (LINES - 1),
    NEAR = 64, FAR_EARLY = -128, FAR_LATE = 144, FOLLOW_GAP = 27,
    BETWEEN_FIRST = 18, BETWEEN_LAST = 24,
    BAD_SETUP = 1, BAD_BEAM = 2, BAD_OPEN = 4, BAD_RETURN = 8, BAD_BANK = 16, BAD_CADENCE = 32,
    BAD_COLLISION = 64, BAD_SERVICE = 128,
};
enum { SHAM, READ, PAIR, RAM_ONLY, SHAM_RAM, READ_RAM, ARMS };
enum { REGISTER, REFRESH, RAM };
static const int8_t compact_cuts[ARMS] = {
    [SHAM] = 0, [READ] = 18, [PAIR] = -50, [RAM_ONLY] = 24, [SHAM_RAM] = -24, [READ_RAM] = 34,
};
static const uint8_t slots[ARMS][2] = {
    [SHAM] = {REGISTER, REGISTER}, [READ] = {REFRESH, REGISTER}, [PAIR] = {REFRESH, REFRESH},
    [RAM_ONLY] = {RAM, REGISTER}, [SHAM_RAM] = {REGISTER, RAM}, [READ_RAM] = {REFRESH, RAM},
};

#define COUNT(a) (sizeof(a) / sizeof *(a))
#define CODE ACCU_SCRATCH(grant_release_code)
#define WORK ((struct trace *)ACCU_SCRATCH(cache_pressure_live))
#define PACKET ((struct packet *)UncachedAddr(ACCU_SCRATCH(probe_packet)))

struct read { uint32_t lo, value, hi; };
struct edge { struct read old, next; };
struct slot { uint32_t stamp[6], value; };
struct trace {
    struct read beam_before;
    uint32_t compare[2];
    struct read beam_after;
    struct edge pre[3], post[2];
    struct read before, after, mid;
    struct slot shot[2];
    uint32_t target, line;
    int32_t cut;
    uint32_t bank, gap, prime, complete;
};
struct row {
    struct trace trace;
    uint32_t mode, arm, errors, clocks[2], phase[2];
};
struct packet {
    uint32_t magic, version, stride, profile, count, expected, errors, elapsed, origin, initial, final;
    uint32_t code, first, second, old_mask, mask, control, horizontal, vertical, leap, h_start, sink, window[2];
    struct row rows[];
};

extern const uint32_t rvs_image[], rvs_first[], rvs_second[], rvs_ri[], rvs_ram[];

_Static_assert(offsetof(struct trace, beam_before) == RVS_BEAM_BEFORE &&
               offsetof(struct trace, compare) == RVS_COMPARE &&
               offsetof(struct trace, beam_after) == RVS_BEAM_AFTER &&
               offsetof(struct trace, pre) == RVS_PRE && offsetof(struct trace, post) == RVS_POST &&
               offsetof(struct trace, before) == RVS_BEFORE && offsetof(struct trace, after) == RVS_AFTER &&
               offsetof(struct trace, mid) == RVS_MID && offsetof(struct trace, shot[0]) == RVS_FIRST &&
               offsetof(struct trace, shot[1]) == RVS_SECOND && offsetof(struct trace, target) == RVS_TARGET &&
               offsetof(struct trace, line) == RVS_LINE && offsetof(struct trace, cut) == RVS_CUT &&
               offsetof(struct trace, bank) == RVS_BANK && offsetof(struct trace, gap) == RVS_GAP &&
               offsetof(struct trace, prime) == RVS_PRIME && offsetof(struct trace, complete) == RVS_COMPLETE &&
               sizeof(struct trace) <= RVS_STACK &&
               RVS_STACK + 80 <= ACCU_cache_pressure_live_BYTES &&
               RVS_CODE_BYTES <= ACCU_grant_release_code_BYTES &&
               sizeof(struct packet) + (2 * NEAR + 3) * ARMS * sizeof(struct row) <= ACCU_probe_packet_BYTES,
               "RVS1 placement");

static bool valid(struct read r, uint32_t initial)
{
    return r.hi - r.lo > 0 && r.hi - r.lo <= 64 && !((r.value ^ initial) & ~(uint32_t)BANK);
}

static bool beam(const struct trace *t)
{
    const unsigned width = t->compare[1] - t->compare[0];
    const uint32_t center = t->compare[0] + width / 2;
    const unsigned offset = t->target - center == 4 * RVS_PERIOD ? 8 : 10;
    return width > 0 && width <= 12 && t->beam_before.value == t->line - 2 &&
           t->line >= FIRST_LINE && t->line <= LAST_LINE &&
           t->compare[0] - t->beam_before.hi < RVS_PERIOD + 64 &&
           (t->target - center == 4 * RVS_PERIOD || t->target - center == 5 * RVS_PERIOD) &&
           t->beam_after.value == t->line + offset &&
           t->beam_after.lo - t->target - RVS_PERIOD / 2 < 48 &&
           t->beam_before.hi - t->beam_before.lo <= 64 &&
           t->beam_after.hi - t->beam_after.lo <= 64;
}

static int32_t issue(const struct slot *s, uint32_t base)
{
    return 2 * (int32_t)(s->stamp[2] - base) + (int)(s->stamp[1] - s->stamp[0]);
}

static bool quiet_ri(unsigned clocks, unsigned phase)
{
    static const uint8_t allowed[] = {0x6, 0x3, 0x7};
    return clocks >= 25 && clocks <= 27 && (allowed[phase % 3] & (1u << (clocks - 25)));
}

static bool quiet_ram(unsigned clocks, unsigned phase)
{
    return clocks == 36 - (phase % 3 == 1);
}

static unsigned responses(const struct row *r, struct observation *target, uint32_t base)
{
    const struct trace *const t = &r->trace;
    const bool omitted = t->before.value == t->mid.value;
    unsigned errors = 0;
    const int32_t inhibit_lo = r->mode ? 20 : -24;
    const int32_t inhibit_hi = r->mode ? 56 : 16;
    const int32_t late = r->mode ? 62 : BETWEEN_FIRST;
    bool collision = false;
    for (unsigned i = 0; i < 2; ++i) {
        const struct slot *const s = &t->shot[i];
        const int32_t open = issue(s, t->target);
        const unsigned clocks = r->clocks[i];
        if (slots[r->arm][i] == RAM) {
            if (omitted || open <= -32 || open >= 140) {
                if (!quiet_ram(clocks, r->phase[i]))
                    errors |= BAD_SERVICE;
            } else if (open >= 18 && open <= 62) {
                const int32_t completion = open + (int32_t)clocks;
                const int32_t low = r->mode ? 139 : 100;
                const int32_t high = r->mode ? 180 : 129;
                if (completion < low || completion > high || clocks <= 36)
                    errors |= BAD_SERVICE;
            }
            continue;
        }
        if (slots[r->arm][i] != REFRESH)
            continue;
        const bool quiet = quiet_ri(clocks, r->phase[i]);
        const bool long_reply = quiet_ri(clocks - 3, r->phase[i]);
        const bool old = s->value == t->before.value;
        if ((!quiet && !long_reply) ||
            (open <= -32 && (!quiet || !old)) ||
            (open >= late && (!quiet || s->value != t->mid.value)) ||
            (r->mode && open >= BETWEEN_FIRST && open <= BETWEEN_LAST && !old) ||
            (omitted && !old))
            errors |= BAD_COLLISION;

        /* A long reply alone is not a missing toggle. Only an old
           reply inside the aperture can explain an observed omission. */
        if (long_reply && old && open >= inhibit_lo && open <= inhibit_hi) {
            collision = true;
            if (omitted) {
                const int32_t lo = s->stamp[2] - base;
                const int32_t hi = s->stamp[3] - base;
                if (lo > target->lo)
                    target->lo = lo;
                if (hi < target->hi)
                    target->hi = hi;
            }
        }
    }
    if ((omitted && !collision) ||
        (r->arm == PAIR && t->shot[0].value != t->before.value && t->shot[1].value == t->before.value))
        errors |= BAD_COLLISION;
    return errors;
}

static unsigned grade(struct row *r, uint32_t initial, uint32_t origin)
{
    const struct trace *const t = &r->trace;
    if (t->complete != 1)
        return BAD_SETUP;
    unsigned errors = beam(t) ? 0 : BAD_BEAM;
    for (unsigned i = 0; i < 2; ++i) {
        const struct slot *const s = &t->shot[i];
        const unsigned kind = slots[r->arm][i];
        if (!accu_count_phase_cycles(s->stamp, &r->clocks[i]))
            errors |= BAD_OPEN;
        r->phase[i] = accu_count_phase_elapsed(s->stamp[2], origin, s->stamp[1] - s->stamp[0] - 1);
        if (kind == REGISTER ? s->value || r->clocks[i] != 3 :
            kind == RAM ? s->value != WORD : ((s->value ^ initial) & ~(uint32_t)BANK) != 0)
            errors |= BAD_RETURN;
    }
    const int32_t open = issue(&t->shot[0], t->target);
    const unsigned separation = issue(&t->shot[1], t->shot[0].stamp[2]) -
                                (t->shot[0].stamp[1] - t->shot[0].stamp[0]);
    const unsigned deadline_hi = 2 * FOLLOW_GAP + 18;
    const unsigned return_hi = r->clocks[0] + 38;
    if (t->gap != FOLLOW_GAP || open != t->cut + 2 || separation < 2 * FOLLOW_GAP + 12 ||
        separation < r->clocks[0] + 32 || separation > (deadline_hi > return_hi ? deadline_hi : return_hi) ||
        t->shot[1].stamp[5] - t->before.hi >= t->after.lo - t->before.hi)
        errors |= BAD_OPEN;
    if (t->prime != WORD)
        errors |= BAD_RETURN;

    const uint32_t base = t->pre[0].old.lo;
    struct observation observations[6];
    uint32_t bank = t->bank ^ BANK;
    const bool omitted = t->before.value == t->mid.value;
    for (unsigned i = 0; i < COUNT(observations); ++i) {
        if (i == 3) {
            observations[i] = (struct observation){0, t->before.lo - base, t->after.hi - base};
            if (!valid(t->before, initial) || !valid(t->after, initial) || !valid(t->mid, initial) ||
                (t->before.value & BANK) != bank || t->after.value != t->mid.value ||
                t->before.lo - (t->target - 256) > 16 || t->after.lo - (t->target + 256) > 16 ||
                t->mid.lo - (t->target + RVS_PERIOD / 2) > 16)
                errors |= BAD_BANK;
            if (!omitted)
                bank ^= BANK;
            continue;
        }
        const struct edge *const e = i < 3 ? &t->pre[i] : &t->post[i - 4];
        observations[i] = (struct observation){(int)i - 3, e->old.lo - base, e->next.hi - base};
        if (!valid(e->old, initial) || !valid(e->next, initial) ||
            (e->old.value & BANK) != bank || (e->old.value ^ e->next.value) != BANK ||
            e->next.hi - e->old.lo > 176)
            errors |= BAD_BANK;
        bank ^= BANK;
    }
    errors |= responses(r, &observations[3], base);
    struct period_fit period = {{RVS_PERIOD - 2, 1}, {RVS_PERIOD + 2, 1}};
    if (!fit(&period, observations, COUNT(observations)))
        errors |= BAD_CADENCE;
    return errors;
}

static void restore(void)
{
    volatile uint32_t *const mask = (void *)RVS_MI_MASK;
    *mask = CLEAR_MASK;
    accu_probe_restore_video();
    uint32_t command = 0;
    const unsigned saved = PACKET->old_mask;
    for (unsigned i = 0; i < 6; ++i)
        if (saved & (1u << i))
            command |= 2u << (2 * i);
    *mask = command;
    __asm__ volatile("sync" ::: "memory");
}

static bool set_window(volatile uint32_t *vi, uint32_t vertical)
{
    /* Only this register changes between measured runs. Settle until
       the next field starts, away from the central timing apertures. */
    vi[10] = vertical;
    __asm__ volatile("sync" ::: "memory");
    const uint32_t start = TICKS_READ();
    unsigned last = vi[4];
    while (TICKS_READ() - start < 1650000) {
        const unsigned now = vi[4];
        if (now < last)
            return vi[10] == vertical;
        last = now;
    }
    return false;
}

static uint32_t opcode(unsigned slot)
{
    return slot == REFRESH ? *rvs_ri : slot == RAM ? *rvs_ram : 0;
}

static void visit(struct packet *p, volatile uint32_t *vi, unsigned line, unsigned mode,
                  unsigned arm, unsigned dir, int cut)
{
    struct row *const r = &p->rows[p->count++];
    volatile uint32_t *const code = UncachedAddr(CODE);
    code[rvs_first - rvs_image] = opcode(slots[arm][0]);
    code[rvs_second - rvs_image] = opcode(slots[arm][1]);
    __asm__ volatile("sync" ::: "memory");
    inst_cache_hit_invalidate(CODE, RVS_CODE_BYTES);
    vi[3] = line;
    vi[4] = 0; /* Acknowledge the previous line compare. */
    __asm__ volatile("sync" ::: "memory");
    *WORK = (struct trace){.line = line, .cut = cut, .bank = dir * BANK, .gap = FOLLOW_GAP};
    ((void (*)(struct trace *, void *))CODE)(WORK, CODE);
    *r = (struct row){.trace = *WORK, .mode = mode, .arm = arm};
    r->errors = grade(r, p->initial, p->origin);
    p->errors |= r->errors;
}

static void test(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    if (get_memory_size() != 0x800000) {
        accu_skip(result, ACCU_SKIP_EXPANSION);
        return;
    }
    const uint32_t start = TICKS_READ();
    const unsigned profile = accu_test_argument();
    volatile uint32_t *const vi = (void *)VI;
    volatile uint32_t *const mask = (void *)RVS_MI_MASK;
    struct packet *const p = PACKET;
    uint32_t origin;
    if (accu_refresh_devices_busy() || !accu_guard_rcp_origin(&origin)) {
        accu_exact(result, BAD_SETUP, 0);
        return;
    }
    const bool compact = profile < 2;
    const unsigned cuts = compact ? 3 : 2 * NEAR + 3;
    *p = (struct packet){.magic = MAGIC, .version = 1, .stride = sizeof(struct row), .profile = profile,
                         .expected = cuts * ARMS * (compact ? 4 : 1), .origin = origin,
                         .initial = refresh_read(RI), .old_mask = *mask, .code = (uintptr_t)CODE,
                         .first = (uintptr_t)CODE + 4 * (rvs_first - rvs_image),
                         .second = (uintptr_t)CODE + 4 * (rvs_second - rvs_image)};
    accu_probe_save_video();
    accu_on_cleanup(restore);
    accu_probe_park_ntsc_video();
    vi[1] = SINK;
    vi[2] = 320;
    vi[3] = 1023;
    vi[11] = 0x000e0204;
    vi[12] = 512;
    vi[13] = 1024;
    /* Leave VI pending visible to Cause.IP2, with delivery masked. */
    C0_WRITE_STATUS(C0_STATUS() & ~0xff01u);
    *mask = CLEAR_MASK;
    *mask = SET_VI;
    p->mask = *mask;
    refresh_write(RVS_DATA, WORD);
    accu_install_code(CODE, rvs_image, RVS_CODE_BYTES);
    if (p->mask != VI_PENDING_MASK || !(p->initial & ENABLE) ||
        !accu_vi_start_scanout(CONTROL, 0, EMPTY))
        p->errors = BAD_SETUP;
    const unsigned groups = compact ? 2 : 1;
    for (unsigned g = 0; g < groups && !(p->errors & BAD_SETUP); ++g) {
        const unsigned mode = compact ? g ^ (profile & 1) : (profile - 2) / 4;
        if (!set_window(vi, mode ? PASSING : EMPTY)) {
            p->errors |= BAD_SETUP;
            break;
        }
        p->window[mode] = vi[10];
        const unsigned width = p->expected / groups;
        for (unsigned k = 0; k < width; ++k) {
            const unsigned i = profile & 1 ? width - 1 - k : k;
            const unsigned index = i / ARMS % cuts;
            const unsigned arm = i % ARMS;
            const int cut = !index ? FAR_EARLY : index == cuts - 1 ? FAR_LATE :
                            compact ? compact_cuts[arm] : (int)index - NEAR - 1;
            const unsigned dir = compact ? i / (ARMS * cuts) : (profile - 2) / 2 % 2;
            /* Both windows use the same sequence of central compare lines. */
            visit(p, vi, FIRST_LINE + k % LINES * LINE_STEP, mode, arm, dir, cut);
            if (p->errors & BAD_SETUP)
                break;
        }
    }
    p->control = vi[0];
    p->horizontal = vi[7];
    p->vertical = vi[6];
    p->leap = vi[8];
    p->h_start = vi[9];
    p->sink = vi[1];
    p->final = refresh_read(RI);
    if (p->count != p->expected || p->control != CONTROL || p->horizontal != H_SYNC ||
        p->vertical != V_SYNC || p->leap != LEAP || p->h_start || p->sink != SINK || vi[2] != 320 ||
        ((p->final ^ p->initial) & ~(uint32_t)BANK) || accu_refresh_devices_busy())
        p->errors |= BAD_SETUP;
    p->elapsed = TICKS_READ() - start;
    accu_exact(result, p->errors, 0);
    accu_probe_capture(ID, p, sizeof(*p) + p->count * sizeof(p->rows[0]));
}

static const struct accu_parameter_range ranges[] = {
    {1, 1, 1, "Compact reverse"},
    {2, 5, 1, "Empty window, both BANK directions and orders"},
    {6, 9, 1, "Passing window, both BANK directions and orders"},
};
static const struct accu_parameters parameters = {.ranges = ranges, .range_count = COUNT(ranges)};
const struct accu_test_meta accu_meta_4170 = {.parameters = &parameters};

ACCU_TEST_TABLE(accu_ri_vertical_strobe_tests) = {
    {ID, "ri.vertical-strobe-collision", test, .expansion = true, .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI |
     ACCU_TEST_RCP_PHASE_ENTRY, .meta = &accu_meta_4170},
    {0},
};
