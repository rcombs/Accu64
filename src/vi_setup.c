#include "refresh.h"
#include "refresh_hw.h"
#include "rdp_vi.h"

#include <malloc.h>

enum {
    VI_BASE = 0xa4400000u,
    CONTROL = 0, ORIGIN, WIDTH, INTR, CURRENT, BURST,
    V_TOTAL, H_TOTAL, LEAP, H_START, V_START, V_BURST, X_SCALE, Y_SCALE, VI_REGS,
    FIELD = 525, LINE = 3093, PIXELS_WIDE = 64, PIXELS_TALL = 64,
    H_WINDOW = 0x006c016c, V_WINDOW = 0x00080050,
    PASSIVE_SAMPLES = 8, BEAM_SAMPLES = 32, BEAM_PERIOD = 1021,
};
enum { BEFORE_PARK, ENTRY, VISIBLE, EMPTY_WINDOWS, DISABLED, PHASES };
enum { NOT_PARKED = 1, BAD_CONFIG = 2, BAD_VISIBLE = 4, BAD_EMPTY = 8, BAD_DISABLED = 16, BAD_RESTORE = 32 };

struct vi_point {
    uint32_t lo, hi, current;
};

struct vi_setup_phase {
    uint32_t reg[VI_REGS], samples;
    struct vi_point wrap_before, wrap_after;
    struct vi_point point[BEAM_SAMPLES];
};

struct vi_setup_trace {
    struct vi_setup_phase phase[PHASES];
    uint32_t restored[VI_REGS], failures, valid;
};
static struct vi_setup_trace vi_setup_trace
    __attribute__((aligned(16), section(".gnu.linkonce.b.accu64_vi_setup_trace")));
static uint16_t *scanout;
static bool claimed;

static uint32_t vi_read(unsigned reg)
{
    return refresh_read(VI_BASE + 4 * reg);
}

static void vi_write(unsigned reg, uint32_t word)
{
    refresh_write(VI_BASE + 4 * reg, word);
}

static void snapshot(uint32_t dst[VI_REGS])
{
    for (unsigned r = 0; r < VI_REGS; ++r)
        dst[r] = vi_read(r);
}

static struct vi_point current_sample(uint32_t epoch)
{
    struct vi_point s;
    s.lo = refresh_count() - epoch;
    s.current = vi_read(CURRENT);
    s.hi = refresh_count() - epoch;
    return s;
}

static void points(struct vi_setup_phase *p, unsigned count, unsigned cadence, uint32_t epoch)
{
    const uint32_t start = refresh_count() - epoch;
    for (unsigned i = 0; i < count; ++i) {
        while (refresh_count() - epoch < start + i * cadence) {}
        p->point[i] = current_sample(epoch);
    }
    p->samples = count;
}

static void passive(struct vi_setup_phase *p)
{
    const uint32_t epoch = refresh_count();
    snapshot(p->reg);
    points(p, PASSIVE_SAMPLES, 511, epoch);
}

/* This runs before the harness writes VI. The other passive record is
 * captured when the case is entered, after the ordinary park. */
__attribute__((noinline)) void accu_vi_setup_before_park(void)
{
    vi_setup_trace.valid = 0;
    passive(&vi_setup_trace.phase[BEFORE_PARK]);
}

static uint32_t line(uint32_t current)
{
    return current & 0x3feu;
}

static bool wait_wrap(struct vi_setup_phase *p, uint32_t epoch)
{
    struct vi_point prev = current_sample(epoch);
    do {
        const struct vi_point now = current_sample(epoch);
        if (line(prev.current) > FIELD / 2 && line(now.current) <= 2) {
            p->wrap_before = prev;
            p->wrap_after = now;
            return true;
        }
        prev = now;
    } while (prev.hi < TICKS_FROM_MS(42));
    return false;
}

static bool advancing(const struct vi_setup_phase *p, bool visible)
{
    unsigned steps = 0;
    bool in_window = false;
    for (unsigned i = 1; i < p->samples; ++i) {
        const uint32_t prev = line(p->point[i - 1].current);
        const uint32_t now = line(p->point[i].current);
        if (now == prev + 2)
            ++steps;
        in_window |= now >= (V_WINDOW >> 16) && now < (V_WINDOW & 0x3ffu);
    }
    return steps >= 4 && (!visible || in_window);
}

static bool stationary(const struct vi_setup_phase *p)
{
    for (unsigned i = 1; i < p->samples; ++i)
        if (p->point[i].current != p->point[0].current)
            return false;
    return true;
}

static void restore(void)
{
    if (!claimed)
        return;
    claimed = false;
    accu_vi_stop_scanout();
    const uint32_t *saved = vi_setup_trace.phase[ENTRY].reg;
    for (unsigned r = 1; r < VI_REGS; ++r)
        if (r != CURRENT)
            vi_write(r, saved[r]);
    vi_write(CONTROL, saved[CONTROL]);
}

static bool same_mode(const uint32_t a[VI_REGS], const uint32_t b[VI_REGS])
{
    for (unsigned r = 0; r < VI_REGS; ++r)
        if (r != CURRENT && a[r] != b[r])
            return false;
    return true;
}

void accu_vi_setup_witness(struct accu_result *result)
{
    struct vi_setup_trace *const t = &vi_setup_trace;
    memset(&t->phase[ENTRY], 0, (PHASES - ENTRY) * sizeof t->phase[0]);
    t->failures = 0;
    t->valid = 1;
    passive(&t->phase[ENTRY]);
    if (t->phase[ENTRY].reg[CONTROL] & 3u) {
        t->failures = NOT_PARKED;
        accu_exact(result, t->failures, 0);
        return;
    }
    if (!scanout)
        scanout = memalign(64, PIXELS_WIDE * PIXELS_TALL * sizeof *scanout);
    if (!scanout) {
        accu_skip(result, 2);
        return;
    }
    for (unsigned p = 0; p < PIXELS_WIDE * PIXELS_TALL; ++p)
        scanout[p] = 0x0021;
    data_cache_hit_writeback(scanout, PIXELS_WIDE * PIXELS_TALL * sizeof *scanout);

    claimed = true;
    accu_on_cleanup(restore);
    uint32_t mode[VI_REGS] = {
        0, (uintptr_t)scanout & 0x007fffffu, PIXELS_WIDE, 1023, 0, 0x03e52239,
        FIELD, LINE, (LINE << 16) | LINE, 0, 0, 0x000e0204, 0x100, 0x400,
    };
    for (unsigned r = 0; r < VI_REGS; ++r)
        if (r != CURRENT)
            vi_write(r, mode[r]);

    for (unsigned arm = VISIBLE; arm < PHASES; ++arm) {
        struct vi_setup_phase *const p = &t->phase[arm];
        const bool visible = arm == VISIBLE;
        const bool enabled = arm != DISABLED;
        accu_vi_stop_scanout();
        mode[H_START] = visible ? H_WINDOW : 0;
        mode[V_START] = visible ? V_WINDOW : 0;
        mode[CONTROL] = enabled ? 2 : 0;
        vi_write(H_START, mode[H_START]);
        vi_write(V_START, mode[V_START]);
        const uint32_t epoch = refresh_count();
        vi_write(CONTROL, mode[CONTROL]);
        snapshot(p->reg);
        if (!same_mode(mode, p->reg))
            t->failures |= BAD_CONFIG;
        if (enabled && !wait_wrap(p, epoch))
            t->failures |= visible ? BAD_VISIBLE : BAD_EMPTY;
        if (!enabled)
            while (refresh_count() - epoch < 4096) {}
        points(p, BEAM_SAMPLES, BEAM_PERIOD, epoch);
        if (enabled && !advancing(p, visible))
            t->failures |= visible ? BAD_VISIBLE : BAD_EMPTY;
        if (!enabled && !stationary(p))
            t->failures |= BAD_DISABLED;
    }

    restore();
    snapshot(t->restored);
    if (!same_mode(t->phase[ENTRY].reg, t->restored))
        t->failures |= BAD_RESTORE;
    data_cache_hit_writeback(t, sizeof *t);
    accu_exact(result, t->failures, 0);
}

static void emit_regs(struct text_chunk *chunk, void (*emit)(struct text_chunk *, const char *, ...),
                      unsigned phase, const uint32_t reg[VI_REGS])
{
    emit(chunk, "ACCU64/1 VISETUP %u %u %08x %06x %u %u %u %08x %08x %08x %08x %08x %08x\n",
         VI_SETUP_WITNESS, phase, reg[CONTROL], reg[ORIGIN], reg[WIDTH], reg[INTR], reg[V_TOTAL],
         reg[H_TOTAL], reg[LEAP], reg[H_START], reg[V_START], reg[X_SCALE], reg[Y_SCALE]);
}

__attribute__((cold)) void accu_vi_setup_emit(struct text_chunk *chunk,
                         void (*emit)(struct text_chunk *, const char *, ...))
{
    const struct vi_setup_trace *const t = &vi_setup_trace;
    if (!t->valid)
        return;
    for (unsigned i = 0; i < PHASES; ++i) {
        const struct vi_setup_phase *p = &t->phase[i];
        if (!p->samples)
            continue;
        emit_regs(chunk, emit, i, p->reg);
        if (p->wrap_after.hi)
            emit(chunk, "ACCU64/1 VIWRAP %u %u %u %u %03x %03x\n", VI_SETUP_WITNESS, i,
                 p->wrap_before.lo, p->wrap_after.hi, p->wrap_before.current, p->wrap_after.current);
        for (unsigned j = 0; j < p->samples; ++j) {
            const struct vi_point *s = &p->point[j];
            emit(chunk, "ACCU64/1 VIBEAM %u %u %u %u %u %03x\n", VI_SETUP_WITNESS, i, j,
                 s->lo, s->hi, s->current);
        }
    }
    if (t->phase[DISABLED].samples)
        emit_regs(chunk, emit, PHASES, t->restored);
}
