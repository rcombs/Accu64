#include "ri_bank_observer_layout.h"

#include "accu64.h"
#include "cpu/count_phase.h"
#include "fault.h"
#include "probe_capture.h"
#include "probe_devices.h"
#include "rdp/rdp_vi.h"
#include "rdram_fixtures.h"
#include "refresh.h"
#include "refresh_hw.h"
#include "scratch_code.h"
#include "test_policy.h"

#include <stddef.h>
#include <stdint.h>

enum {
    ID = 4007, MAGIC = 0x52424f31, /* RBO1 */
    BANK = 0x10000, ENABLE = 0x20000, RI_REFRESH = 0xa4700010u, VI = 0xa4400000u,
    H_SYNC = 3093, V_SYNC = 525, V_EMPTY = 0x03ff0000, LEAP = H_SYNC << 16 | H_SYNC,
    PHASES = 6, DIRECTIONS = 2, WORD = 0x748a5d21,
    BAD_SETUP = 1, BAD_GEOMETRY = 2, BAD_PHASE = 4, BAD_READ = 8, BAD_BANK = 16,
    BAD_TRAIN = 32, BAD_RESTART = 64, BAD_BEAM = 128,
    RAM_FIRST = -16, RAM_LAST = 16, RAM_CUTS = RAM_LAST - RAM_FIRST + 1,
};
enum { NONE, VIDEO, REFRESH, VIDEO_REFRESH, PAIR, SERIES, RAM, PAIR_RAM, ARMS };
enum { UNUSED, READ_RI, READ_VI };
static const int16_t cuts[] = {-160, -12, -5, -2, 0, 2, 5, 12, 160};

#define COUNT(array) (sizeof(array) / sizeof *(array))
#define CODE ACCU_SCRATCH(grant_release_code)
#define WORK ((struct trace *)ACCU_SCRATCH(cache_pressure_live))
#define PACKET ((struct packet *)UncachedAddr(ACCU_SCRATCH(probe_packet)))

struct read { uint32_t lo, value, hi; };
struct trace {
    struct read pre[3], post[2], before, after, vi_before, vi_after, blanked_vi, prefix[2];
    uint32_t stamps[6], value, blank[2], enable[2], target, gate, complete, phase, origin, want_bank;
    int32_t cut;
    uint32_t restart, adjacent, ram_enabled;
    uint32_t old[5];
    struct read mid;
    uint32_t ram_stamps[6], ram_value;
};
struct row { uint32_t arm, errors, clocks; struct trace t; };
struct packet {
    uint32_t magic, version, stride, profile, count, errors, elapsed, origin, initial, final;
    uint32_t control, h_start, h_sync, v_start, v_sync, leap, code, shot;
    struct row rows[];
};
struct arm { uint8_t first, second, shot; };
static const struct arm arms[ARMS] = {
    [NONE] = {0, 0, 0}, [VIDEO] = {0, READ_VI, 0},
    [REFRESH] = {0, 0, READ_RI}, [VIDEO_REFRESH] = {0, READ_VI, READ_RI},
    [PAIR] = {READ_RI, READ_VI, 0}, [SERIES] = {READ_RI, READ_VI, READ_RI},
    [RAM] = {READ_RI, READ_VI, 0}, [PAIR_RAM] = {READ_RI, READ_VI, READ_RI},
};

extern const uint32_t rbo_image[], rbo_first[], rbo_second[], rbo_shot[], rbo_adjacent[];
extern const uint32_t rbo_load[], rbo_store[], rbo_prefix_ri[], rbo_prefix_vi[];

_Static_assert(offsetof(struct trace, post) == RBO_POST &&
               offsetof(struct trace, before) == RBO_BEFORE &&
               offsetof(struct trace, after) == RBO_AFTER &&
               offsetof(struct trace, vi_before) == RBO_FRAME_BEFORE &&
               offsetof(struct trace, vi_after) == RBO_FRAME_AFTER &&
               offsetof(struct trace, blanked_vi) == RBO_BLANKED_VI &&
               offsetof(struct trace, prefix) == RBO_PREFIX &&
               offsetof(struct trace, stamps) == RBO_OPEN &&
               offsetof(struct trace, value) == RBO_WORD &&
               offsetof(struct trace, blank) == RBO_BLANK &&
               offsetof(struct trace, enable) == RBO_ENABLE &&
               offsetof(struct trace, complete) == RBO_STATUS &&
               offsetof(struct trace, ram_enabled) == RBO_RAM_ENABLED &&
               offsetof(struct trace, old) == RBO_OLD && offsetof(struct trace, mid) == RBO_MID &&
               offsetof(struct trace, ram_stamps) == RBO_RAM &&
               sizeof(struct trace) == 288 && sizeof(struct row) == 300 &&
               offsetof(struct packet, rows) == 72 &&
               sizeof(struct trace) <= RBO_STACK &&
               RBO_STACK + 80 <= ACCU_cache_pressure_live_BYTES &&
               RBO_CODE_BYTES <= ACCU_grant_release_code_BYTES &&
               sizeof(struct packet) + COUNT(cuts) * DIRECTIONS * PHASES * ARMS * sizeof(struct row)
                   <= ACCU_probe_packet_BYTES &&
               sizeof(struct packet) + RAM_CUTS * DIRECTIONS * PHASES * 2 * sizeof(struct row)
                   <= ACCU_probe_packet_BYTES, "RBO1 worker and packet placement");

/* For each epoch, all L[i] <= epoch + slot[i]*period <= U[i]
 * must hold for one period. Comparing every lower and upper line
 * eliminates the epoch without rounding the feasible period. */
struct fraction { int32_t n, d; };
struct period_fit { struct fraction lo, hi; };
struct observation { int32_t slot, lo, hi; };

static bool less(struct fraction a, struct fraction b)
{
    return (int64_t)a.n * b.d < (int64_t)b.n * a.d;
}

static bool fit(struct period_fit *p, const struct observation *o, unsigned count)
{
    for (unsigned i = 0; i < count; ++i) {
        if (o[i].lo > o[i].hi)
            return false;
        for (unsigned j = i + 1; j < count; ++j) {
            const int32_t slots = o[j].slot - o[i].slot;
            if (slots <= 0)
                return false;
            const struct fraction lo = {o[j].lo - o[i].hi, slots};
            const struct fraction hi = {o[j].hi - o[i].lo, slots};
            if (less(p->lo, lo))
                p->lo = lo;
            if (less(hi, p->hi))
                p->hi = hi;
        }
    }
    return !less(p->hi, p->lo);
}

static struct observation sample(struct read r, int32_t slot, uint32_t base)
{
    return (struct observation){slot, r.lo - base, r.hi - base};
}

static bool train(const struct trace *t, bool inhibit)
{
    const uint32_t base = t->pre[0].lo;
    const int32_t first = t->before.lo - base;
    const int32_t last = t->after.hi - base;
    struct observation pre[] = {
        sample(t->pre[0], -3, base), sample(t->pre[1], -2, base), sample(t->pre[2], -1, base),
        {0, first, last}, sample(t->post[0], 1, base), sample(t->post[1], 2, base),
    };
    if (inhibit) {
        const int32_t open = t->stamps[2] - base;
        const int32_t close = t->stamps[3] - base;
        pre[3].lo = open > first ? open : first;
        pre[3].hi = close < last ? close : last;
    }
    struct period_fit period = {{RBO_PERIOD - 2, 1}, {RBO_PERIOD + 2, 1}};
    if (!fit(&period, pre, t->restart ? 3 : COUNT(pre)))
        return false;
    if (t->restart) {
        const int32_t lo = (int32_t)(t->enable[0] - base);
        const int32_t hi = (int32_t)(t->enable[1] - base) + 128;
        const struct observation post[] = {
            {0, lo > first ? lo : first, hi < last ? hi : last},
            sample(t->post[0], 1, base), sample(t->post[1], 2, base),
        };
        if (!fit(&period, post, COUNT(post)))
            return false;
    } else {
        const unsigned a = (t->vi_before.value & 0x3fe) / 2;
        const unsigned b = (t->vi_after.value & 0x3fe) / 2;
        const struct observation beam[] = {sample(t->vi_before, a, base), sample(t->vi_after, b, base)};
        if (!fit(&period, beam, COUNT(beam)))
            return false;
    }
    return true;
}

static bool valid(struct read r, uint32_t initial, unsigned limit)
{
    return r.hi - r.lo > 0 && r.hi - r.lo <= limit && !((r.value ^ initial) & ~(uint32_t)BANK);
}

static bool returned(unsigned kind, uint32_t value, uint32_t initial)
{
    switch (kind) {
    case UNUSED: return !value;
    case READ_VI: return (value & ~1u) <= V_SYNC;
    case READ_RI: return !((value ^ initial) & ~(uint32_t)BANK);
    default: return false;
    }
}

static unsigned quiet_ri(unsigned phase)
{
    static const uint8_t clocks[] __attribute__((section(".rodata.rbo_quiet_clocks"))) = {26, 25, 25};
    return clocks[phase % 3];
}

static bool inhibited(const struct row *r)
{
    const struct trace *const t = &r->t;
    return !t->restart && arms[r->arm].shot == READ_RI &&
           t->value == t->before.value && r->clocks == quiet_ri(t->phase) + 3;
}

static unsigned grade(struct row *r, uint32_t initial)
{
    const struct trace *const t = &r->t;
    const struct arm *const arm = &arms[r->arm];
    if (!t->complete)
        return BAD_SETUP;
    unsigned errors = 0;
    const uint32_t half = t->stamps[1] - t->stamps[0] - 1;
    const unsigned phase = (2 * ((t->stamps[2] - t->origin) % 3) + half) % PHASES;
    if (!accu_count_phase_cycles(t->stamps, &r->clocks) || phase != t->phase ||
        t->stamps[2] - t->gate + 24 > 166 ||
        t->stamps[0] - t->before.hi >= t->after.lo - t->before.hi ||
        t->stamps[5] - t->before.hi >= t->after.lo - t->before.hi)
        errors |= BAD_PHASE;

    if (!returned(arm->first, t->prefix[0].value, initial) ||
        !returned(arm->second, t->prefix[1].value, initial) ||
        !returned(arm->shot, t->value, initial) ||
        t->prefix[0].hi - t->prefix[0].lo > 48 || t->prefix[1].hi - t->prefix[1].lo > 48 ||
        t->prefix[1].lo - t->prefix[0].lo > 180 ||
        t->stamps[0] - t->prefix[1].hi > 144u + (t->cut > 0 ? t->cut : 0))
        errors |= BAD_READ;
    if (t->ram_enabled) {
        uint32_t clocks;
        if (t->ram_value != WORD || !accu_count_phase_cycles(t->ram_stamps, &clocks) ||
            t->ram_stamps[5] - t->before.hi >= t->after.lo - t->before.hi)
            errors |= BAD_READ;
    }

    for (unsigned i = 0; i < COUNT(t->pre); ++i) {
        if (!valid(t->pre[i], initial, 170) || (t->pre[i].value ^ t->old[i]) != BANK ||
            (i && t->old[i] != t->pre[i - 1].value))
            errors |= BAD_BANK;
    }
    /* A running RI read with the old bit and the measured three-clock
       interlock replaces exactly this toggle. The two later toggles
       still have to fit their original indices and common period. */
    const bool inhibit = inhibited(r);
    const uint32_t after_gate = (t->restart ? t->enable[0] : t->target) + 320;
    if ((t->pre[0].value & BANK) != t->want_bank ||
        !valid(t->before, initial, 48) || !valid(t->after, initial, 48) || !valid(t->mid, initial, 48) ||
        !valid(t->post[0], initial, 170) || !valid(t->post[1], initial, 170) ||
        (t->pre[2].value ^ t->before.value) != (t->restart ? BANK : 0) ||
        (t->before.value ^ t->after.value) != (inhibit ? 0 : BANK) ||
        t->after.value != t->mid.value || t->mid.value != t->old[3] ||
        (t->post[0].value ^ t->old[3]) != BANK ||
        t->post[0].value != t->old[4] || (t->post[1].value ^ t->old[4]) != BANK ||
        t->before.lo - t->target + 320 > 24 || t->after.lo - after_gate > 24)
        errors |= BAD_BANK;
    if (!train(t, inhibit))
        errors |= BAD_TRAIN;
    if (t->restart && (t->blank[1] - t->blank[0] > 24 ||
                      t->enable[1] - t->enable[0] > 160 ||
                      t->enable[0] - t->blank[1] < 4 * RBO_PERIOD ||
                      (t->blanked_vi.value & 0x3fe) ||
                      ((t->cut < 0) && t->enable[0] - t->stamps[5] > 240)))
        errors |= BAD_RESTART;
    const unsigned beam_before = t->vi_before.value & 0x3fe, beam_after = t->vi_after.value & 0x3fe;
    if (beam_before < 10 || beam_before > 474 ||
        (t->restart ? beam_after < 2 || beam_after > 12 : beam_after <= beam_before || beam_after > 520) ||
        t->vi_before.hi - t->vi_before.lo > 160 || t->vi_after.hi - t->vi_after.lo > 160)
        errors |= BAD_BEAM;
    return errors;
}

static void score(struct accu_result *result, const struct row *r)
{
    const struct trace *const t = &r->t;
    const bool far = t->cut <= -160 || t->cut >= 160;
    if (!arms[r->arm].shot) {
        accu_timing_check(result, r->clocks, 3, 3);
    } else if (t->restart || far) {
        static const uint8_t adjacent[] __attribute__((section(".rodata.rbo_adjacent"))) = {30, 29, 30};
        const unsigned expected = t->adjacent ? adjacent[t->phase % 3] : quiet_ri(t->phase);
        accu_timing_check(result, r->clocks, expected, expected);
    }
    if (t->ram_enabled && (far || inhibited(r))) {
        uint32_t clocks;
        const uint32_t *const s = t->ram_stamps;
        if (!accu_count_phase_cycles(s, &clocks))
            return;
        const unsigned residue = (2 * ((s[2] - t->origin) % 3) + s[1] - s[0] - 1) % 3;
        static const uint8_t ram[] __attribute__((section(".rodata.rbo_ram_clocks"))) = {36, 35, 36};
        accu_timing_check(result, clocks, ram[residue], ram[residue]);
    }
}

static uint32_t prefix(unsigned kind)
{
    return kind == READ_RI ? *rbo_prefix_ri : kind == READ_VI ? *rbo_prefix_vi : 0;
}

static void run(struct packet *p, unsigned restart, unsigned direction, unsigned phase, unsigned arm, int cut)
{
    struct row *const r = &p->rows[p->count++];
    const struct arm *const a = &arms[arm];
    const bool adjacent = restart && !cut;
    volatile uint32_t *const code = UncachedAddr(CODE);
    code[rbo_first - rbo_image] = prefix(a->first);
    code[rbo_second - rbo_image] = prefix(a->second);
    code[rbo_adjacent - rbo_image] = adjacent ? *rbo_store : 0;
    code[rbo_shot - rbo_image] = a->shot ? *rbo_load : 0;
    __asm__ volatile("sync" ::: "memory");
    inst_cache_hit_invalidate(CODE, RBO_CODE_BYTES);

    *WORK = (struct trace){.phase = phase, .origin = p->origin, .want_bank = direction * BANK,
                           .cut = cut, .restart = restart, .adjacent = adjacent,
                           .ram_enabled = arm == RAM || arm == PAIR_RAM};
    ((void (*)(struct trace *, void *))CODE)(WORK, CODE);
    *r = (struct row){.arm = arm, .t = *WORK};
    r->errors = grade(r, p->initial);
    p->errors |= r->errors;
}

static void measure(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    struct packet *const p = PACKET;
    const uint32_t start = TICKS_READ();
    const unsigned profile = accu_test_argument();
    uint32_t origin;
    if (accu_refresh_devices_busy() || !accu_guard_rcp_origin(&origin)) {
        accu_exact(result, BAD_SETUP, 0);
        return;
    }
    accu_probe_save_video();
    accu_on_cleanup(accu_probe_restore_video);
    *p = (struct packet){.magic = MAGIC, .version = 1, .stride = sizeof(struct row), .profile = profile,
                         .origin = origin, .initial = refresh_read(RI_REFRESH), .code = (uintptr_t)CODE,
                         .shot = (uintptr_t)CODE + (rbo_shot - rbo_image) * 4};
    refresh_write(RBO_DATA, WORD);
    refresh_write(RBO_PRIMER, WORD);
    accu_install_code(CODE, rbo_image, RBO_CODE_BYTES);

    volatile uint32_t *const vi = (void *)VI;
    vi[0] = 0;
    vi[1] = 0;
    vi[2] = 320;
    vi[3] = 1023;
    vi[5] = 0x03e52239;
    vi[6] = V_SYNC;
    vi[7] = H_SYNC;
    vi[8] = LEAP;
    vi[11] = 0x000e0204;
    vi[12] = 512;
    vi[13] = 1024;
    if (!(p->initial & ENABLE) || !accu_vi_start_scanout(RBO_CONTROL, 0, V_EMPTY)) {
        p->errors = BAD_SETUP;
    } else {
        const bool dense_ram = profile >= 6;
        const unsigned variants = dense_ram ? 2 : ARMS;
        const unsigned offsets = dense_ram ? RAM_CUTS : profile > 1 ? COUNT(cuts) : 1;
        const unsigned width = variants * offsets * PHASES * DIRECTIONS;
        const unsigned count = (profile > 1 ? 1 : 2) * width;
        for (unsigned i = 0; i < count; ++i) {
            const unsigned j = profile & 1 ? count - 1 - i : i;
            const unsigned mode = profile > 1 ? profile == 4 || profile == 5 : j / width;
            const unsigned arm = (dense_ram ? RAM : 0) + j / PHASES % variants;
            const unsigned direction = j / (PHASES * variants) % DIRECTIONS;
            const unsigned offset = j / (PHASES * variants * DIRECTIONS);
            const int cut = dense_ram ? (int)offset + RAM_FIRST : profile > 1 ? cuts[offset] : 0;
            run(p, mode, direction, j % PHASES, arm, cut);
            if (p->errors & BAD_SETUP)
                break;
        }
    }

    p->control = vi[0];
    p->h_start = vi[9];
    p->h_sync = vi[7];
    p->v_start = vi[10];
    p->v_sync = vi[6];
    p->leap = vi[8];
    p->final = refresh_read(RI_REFRESH);
    if (p->control != RBO_CONTROL || p->h_start || p->v_start != V_EMPTY ||
        p->h_sync != H_SYNC || p->v_sync != V_SYNC || p->leap != LEAP ||
        ((p->initial ^ p->final) & ~(uint32_t)BANK) || accu_refresh_devices_busy())
        p->errors |= BAD_GEOMETRY;
    accu_exact(result, p->errors, 0);
    if (!p->errors) {
        for (unsigned i = 0; i < p->count; ++i)
            score(result, &p->rows[i]);
    }
    p->elapsed = TICKS_READ() - start;
    accu_probe_capture(ID, p, sizeof(*p) + p->count * sizeof(p->rows[0]));
}

static const struct accu_parameter_range ranges[] = {
    {1, 1, 1, "Compact reverse"}, {2, 3, 1, "Running edge forward/reverse"},
    {4, 5, 1, "Restart edge forward/reverse"},
    {6, 7, 1, "Matched RAM admission forward/reverse"},
};
static const struct accu_parameters parameters = {.ranges = ranges, .range_count = COUNT(ranges)};
const struct accu_test_meta accu_meta_4007 = {.parameters = &parameters};

ACCU_TEST_TABLE(accu_ri_bank_observer_tests) = {
    {ID, "ri.bank-observer-inhibition", measure, .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI |
     ACCU_TEST_RCP_PHASE_ENTRY, .meta = &accu_meta_4007},
    {0},
};
