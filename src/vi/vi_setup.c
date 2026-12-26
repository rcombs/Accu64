#include "refresh.h"
#include "rdram_fixtures.h"
#include "refresh_hw.h"
#include "rdp/rdp_vi.h"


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
#define scanout ACCU_SCRATCH_ARRAY(vi_setup_scanout, uint16_t)
ACCU_SCRATCH_CHECK(vi_setup_scanout, PIXELS_WIDE * PIXELS_TALL * sizeof(uint16_t), 64);
static const uint32_t *saved_mode;

static uint32_t vi_read_index(unsigned reg)
{
    return refresh_read(VI_BASE + 4 * reg);
}

static void vi_write_index(unsigned reg, uint32_t word)
{
    refresh_write(VI_BASE + 4 * reg, word);
}

static void snapshot(uint32_t dst[VI_REGS])
{
    for (unsigned r = 0; r < VI_REGS; ++r)
        dst[r] = vi_read_index(r);
}

static struct vi_point current_sample(uint32_t epoch)
{
    struct vi_point s;
    s.lo = refresh_count() - epoch;
    s.current = vi_read_index(CURRENT);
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
    const uint32_t *saved = saved_mode;
    if (!saved)
        return;
    saved_mode = NULL;
    accu_vi_stop_scanout();
    for (unsigned r = 1; r < VI_REGS; ++r)
        if (r != CURRENT)
            vi_write_index(r, saved[r]);
    vi_write_index(CONTROL, saved[CONTROL]);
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
    for (unsigned p = 0; p < PIXELS_WIDE * PIXELS_TALL; ++p)
        scanout[p] = 0x0021;
    data_cache_hit_writeback(scanout, PIXELS_WIDE * PIXELS_TALL * sizeof *scanout);

    saved_mode = t->phase[ENTRY].reg;
    accu_on_cleanup(restore);
    uint32_t mode[VI_REGS] = {
        0, (uintptr_t)scanout & 0x007fffffu, PIXELS_WIDE, 1023, 0, 0x03e52239,
        FIELD, LINE, (LINE << 16) | LINE, 0, 0, 0x000e0204, 0x100, 0x400,
    };
    for (unsigned r = 0; r < VI_REGS; ++r)
        if (r != CURRENT)
            vi_write_index(r, mode[r]);

    for (unsigned arm = VISIBLE; arm < PHASES; ++arm) {
        struct vi_setup_phase *const p = &t->phase[arm];
        const bool visible = arm == VISIBLE;
        const bool enabled = arm != DISABLED;
        accu_vi_stop_scanout();
        mode[H_START] = visible ? H_WINDOW : 0;
        mode[V_START] = visible ? V_WINDOW : 0;
        mode[CONTROL] = enabled ? 2 : 0;
        vi_write_index(H_START, mode[H_START]);
        vi_write_index(V_START, mode[V_START]);

        const uint32_t epoch = refresh_count();
        vi_write_index(CONTROL, mode[CONTROL]);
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
                      unsigned id, unsigned phase, const uint32_t reg[VI_REGS])
{
    emit(chunk, "ACCU64/1 VISETUP %u %u %08x %06x %u %u %u %08x %08x %08x %08x %08x %08x\n",
         id, phase, reg[CONTROL], reg[ORIGIN], reg[WIDTH], reg[INTR], reg[V_TOTAL],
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
        emit_regs(chunk, emit, VI_SETUP_WITNESS, i, p->reg);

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
        emit_regs(chunk, emit, VI_SETUP_WITNESS, PHASES, t->restored);
}

enum { RESTART_LINE = 128, RESTART_REPEATS = 4, RESTART_EDGES = 2, LONG_OFF_COUNT = 4096 };
static const uint32_t off_delays[] = {0, 64, 256, 768, 1536, 2752, LONG_OFF_COUNT};
enum { RESTART_ARMS = sizeof off_delays / sizeof off_delays[0] };
enum {
    RESTART_NO_START = 1, RESTART_NO_EDGES = 4, RESTART_NO_WRAP = 8,
    RESTART_WRONG_LATCH = 16,
};

struct vi_transition {
    struct vi_point before, after;
};

struct vi_restart_trial {
    uint32_t failed, off_write, on_write;
    struct vi_point off, on;
    struct vi_transition start, edge[RESTART_EDGES], wrap;
};

struct vi_restart_trace {
    uint32_t saved[VI_REGS], armed[VI_REGS], restored[VI_REGS];
    uint32_t trials, failed;
    struct vi_restart_trial trial[RESTART_REPEATS][RESTART_ARMS];
};

static struct vi_restart_trace *vi_restart_trace;

static bool wait_restart_line(struct vi_transition *start, uint32_t epoch, unsigned target)
{
    struct vi_point prev = current_sample(epoch);
    do {
        struct vi_point now = current_sample(epoch);
        if (line(prev.current) == target - 2 && line(now.current) == target) {
            *start = (struct vi_transition){prev, now};
            return true;
        }
        prev = now;
    } while (prev.hi < TICKS_FROM_MS(42));
    return false;
}

/* Follow the beam after reprogramming VI. Reading the configuration back cannot
 * establish that scanning has restarted. */
static void measure_restart(struct vi_restart_trial *t, uint32_t delay)
{
    const uint32_t epoch = refresh_count();
    if (!wait_restart_line(&t->start, epoch, RESTART_LINE)) {
        t->failed = RESTART_NO_START;
        return;
    }

    const uint32_t off_write = refresh_count() - epoch;
    vi_write_index(CONTROL, 0);
    const struct vi_point off = current_sample(epoch);
    while (refresh_count() - epoch < off_write + delay) {}
    const uint32_t on_write = refresh_count() - epoch;
    vi_write_index(CONTROL, 2);
    const struct vi_point on = current_sample(epoch);
    t->off_write = off_write;
    t->on_write = on_write;
    t->off = off;
    t->on = on;

    const bool short_hold = delay != LONG_OFF_COUNT;
    const uint32_t first_read = line(on.current);
    if (first_read && !(short_hold && first_read == RESTART_LINE))
        t->failed |= RESTART_WRONG_LATCH;

    struct vi_point prev = on;
    unsigned edges = 0;
    do {
        struct vi_point now = current_sample(epoch);
        const uint32_t old_line = line(prev.current), new_line = line(now.current);
        if (old_line != new_line && edges < RESTART_EDGES)
            t->edge[edges++] = (struct vi_transition){prev, now};
        if (old_line > FIELD / 2 && new_line <= 2) {
            t->wrap = (struct vi_transition){prev, now};
            break;
        }
        prev = now;
    } while (prev.hi - on_write < TICKS_FROM_MS(42));
    /* A short stop can leave the old CURRENT readable at enable. The first
     * change can show zero or arrive on the first line advance to two. */
    const uint32_t first = line(t->edge[0].after.current);
    const uint32_t second = line(t->edge[1].after.current);
    if (edges != RESTART_EDGES || (first != 2 && !(short_hold && first == 0)) ||
        second != first + 2)
        t->failed |= RESTART_NO_EDGES;
    if (!t->wrap.after.hi || line(t->wrap.before.current) != FIELD - 1 ||
        line(t->wrap.after.current))
        t->failed |= RESTART_NO_WRAP;
}

void accu_vi_restart_witness(struct accu_result *result)
{
    static __typeof__(*vi_restart_trace) layout ACCU_TRACE_LAYOUT;
    vi_restart_trace = accu_trace_work(&layout, sizeof layout);
    struct vi_restart_trace *const t = vi_restart_trace;
    memset(t, 0, sizeof *t);
    snapshot(t->saved);
    if (t->saved[CONTROL] & 3u) {
        accu_exact(result, NOT_PARKED, 0);
        return;
    }
    saved_mode = t->saved;
    accu_on_cleanup(restore);

    /* Empty windows keep the VI clock running without fetching a framebuffer.
     * Only CONTROL changes once the matched raster mode is installed. */
    const uint32_t mode[VI_REGS] = {
        2, t->saved[ORIGIN], PIXELS_WIDE, 1023, 0, 0x03e52239,
        FIELD, LINE, (LINE << 16) | LINE, 0, 0, 0x000e0204, 0x100, 0x400,
    };
    for (unsigned r = 1; r < VI_REGS; ++r)
        if (r != CURRENT)
            vi_write_index(r, mode[r]);
    vi_write_index(CONTROL, mode[CONTROL]);
    snapshot(t->armed);

    if (!same_mode(mode, t->armed))
        t->failed |= BAD_CONFIG;
    for (unsigned repeat = 0; repeat < RESTART_REPEATS; ++repeat) {
        for (unsigned arm = 0; arm < RESTART_ARMS; ++arm) {
            struct vi_restart_trial *const trial = &t->trial[repeat][arm];
            measure_restart(trial, off_delays[arm]);
            ++t->trials;
            t->failed |= trial->failed;
            if (trial->failed & (RESTART_NO_START | RESTART_NO_WRAP))
                goto done;
        }
    }
done:
    restore();
    snapshot(t->restored);

    if (!same_mode(t->saved, t->restored))
        t->failed |= BAD_RESTORE;
    data_cache_hit_writeback(t, sizeof *t);
    data_cache_hit_writeback(&vi_restart_trace, sizeof vi_restart_trace);
    accu_exact(result, t->failed, 0);
}

__attribute__((cold)) void accu_vi_restart_emit(struct text_chunk *chunk,
                         void (*emit)(struct text_chunk *, const char *, ...))
{
    const struct vi_restart_trace *const t = vi_restart_trace;
    if (!t || !t->trials)
        return;
    emit_regs(chunk, emit, VI_RESTART_WITNESS, 0, t->saved);
    emit_regs(chunk, emit, VI_RESTART_WITNESS, 1, t->armed);
    emit_regs(chunk, emit, VI_RESTART_WITNESS, 2, t->restored);

    for (unsigned i = 0; i < t->trials; ++i) {
        const unsigned repeat = i / RESTART_ARMS, arm = i % RESTART_ARMS;
        const struct vi_restart_trial *const s = &t->trial[repeat][arm];
        emit(chunk, "ACCU64/1 VIRST %u %u %u %u %02x %u %u %u %u %03x %u %u %03x\n",
             VI_RESTART_WITNESS, repeat, arm, off_delays[arm], s->failed,
             s->off_write, s->on_write, s->off.lo, s->off.hi, s->off.current,
             s->on.lo, s->on.hi, s->on.current);
        const struct vi_transition *const edges[] = {&s->start, &s->edge[0], &s->edge[1], &s->wrap};
        for (unsigned e = 0; e < sizeof edges / sizeof edges[0]; ++e) {
            const struct vi_transition *const edge = edges[e];
            emit(chunk, "ACCU64/1 VIRSTEDGE %u %u %u %u %u %u %03x %u %u %03x\n",
                 VI_RESTART_WITNESS, repeat, arm, e, edge->before.lo, edge->before.hi,
                 edge->before.current, edge->after.lo, edge->after.hi, edge->after.current);
        }
    }
}

enum { PUB_LINE = 2047, PUB_START = 56, PUB_REPEATS = 4, PUB_MODES = 2 };
enum { PUB_START_EDGE, PUB_OFF_ZERO, PUB_ON_ZERO, PUB_FIRST, PUB_SECOND, PUB_WRAP, PUB_EDGES };
enum { PUB_OFF, PUB_LAST_OFF, PUB_ON, PUB_POINTS };
enum { PUB_OFF_LATCH = 64 };
static const uint32_t pub_delays[] = {0, 64, 112, 144, 256, 1024, 1824, 2304, LONG_OFF_COUNT};
enum { PUB_ARMS = sizeof pub_delays / sizeof pub_delays[0] };

#include "vi_publication.inc"
#include "vi_reenable.inc"
#include "vi_restart_strobe.inc"

struct vi_pub_trial {
    uint32_t failed, off_write, on_write;
    struct vi_point point[PUB_POINTS];
    struct vi_transition edge[PUB_EDGES];
    struct vps_live timing;
};

struct vi_pub_trace {
    struct vps_run_header h;
    struct vi_pub_trial trial[PUB_MODES][PUB_REPEATS][PUB_ARMS];
    struct vps_compact_restart rapid[PUB_MODES];
};

static struct vi_pub_trace *vi_pub_trace
    __attribute__((section(".gnu.linkonce.b.accu64_vi_pub_trace")));

/* Bracket the moment the programmed event becomes observable. The compare
 * position and the time the CPU sees the interrupt need not coincide. */
static void measure_publication(struct vi_pub_trial *t, uint32_t delay, uint32_t origin, unsigned phase)
{
    const uint32_t epoch = refresh_count();
    t->timing = (struct vps_live){.origin = origin, .phase = phase, .age = VPS_EARLY_AGE,
                                  .ports = {VPS_REG(CURRENT), 0}};
    if (!vps_run(&t->timing, NULL, 0, NULL)) {
        t->failed = RESTART_NO_START;
        return;
    }
    t->failed = vps_check_open(&t->timing);
    const struct vi_transition *const beam = &t->timing.edge;
    t->edge[PUB_START_EDGE] = (struct vi_transition){
        {beam->before.lo - epoch, beam->before.hi - epoch, beam->before.current},
        {beam->after.lo - epoch, beam->after.hi - epoch, beam->after.current},
    };

    struct vi_transition off_zero = {0};
    const uint32_t off_write = t->timing.write.stamp[2] - epoch;
    const struct vi_point off = vps_point(&t->timing.read[0], epoch);
    if (t->timing.read[0].stamp[3] - beam->before.lo >= 256)
        t->failed |= VPS_BAD_PHASE;
    else if (off.current != beam->after.current)
        t->failed |= PUB_OFF_LATCH;
    struct vi_point last = off;
    while (refresh_count() - epoch < off_write + delay) {
        const struct vi_point now = current_sample(epoch);
        if (!off_zero.after.hi && line(last.current) && !line(now.current))
            off_zero = (struct vi_transition){last, now};
        last = now;
    }

    const uint32_t on_write = refresh_count() - epoch;
    vi_write_index(CONTROL, 2);
    const struct vi_point on = current_sample(epoch);

    struct vi_transition on_zero = {0}, changes[RESTART_EDGES] = {0}, wrap = {0};
    if (line(last.current) == PUB_START && !line(on.current))
        on_zero = (struct vi_transition){last, on};
    struct vi_point prev = on;
    unsigned edges = 0;
    do {
        const struct vi_point now = current_sample(epoch);
        const uint32_t old_line = line(prev.current), new_line = line(now.current);
        if (old_line != new_line && edges < RESTART_EDGES) {
            changes[edges++] = (struct vi_transition){prev, now};
            if (old_line == PUB_START && !new_line && !on_zero.after.hi)
                on_zero = (struct vi_transition){prev, now};
        }

        if (old_line > FIELD / 2 && new_line <= 2) {
            wrap = (struct vi_transition){prev, now};
            break;
        }
        prev = now;
    } while (prev.hi - on_write < TICKS_FROM_MS(42));

    t->off_write = off_write;
    t->on_write = on_write;
    t->point[PUB_OFF] = off;
    t->point[PUB_LAST_OFF] = last;
    t->point[PUB_ON] = on;
    /* An immediate zero can only be bounded by the last pre-write read. */
    t->edge[PUB_OFF_ZERO] = line(off.current) ? off_zero :
        (struct vi_transition){t->edge[PUB_START_EDGE].after, off};
    t->edge[PUB_ON_ZERO] = on_zero;
    t->edge[PUB_FIRST] = changes[0];
    t->edge[PUB_SECOND] = changes[1];
    t->edge[PUB_WRAP] = wrap;
    const uint32_t off_line = line(off.current), on_line = line(on.current);
    if ((off_line && off_line != PUB_START) || (on_line && on_line != PUB_START))
        t->failed |= RESTART_WRONG_LATCH;

    const uint32_t first = line(changes[0].after.current);
    if (edges != RESTART_EDGES || (first != 2 && !(on_line == PUB_START && !first)) ||
        line(changes[1].after.current) != first + 2)
        t->failed |= RESTART_NO_EDGES;
    if (!wrap.after.hi || line(wrap.before.current) != FIELD - 1 || line(wrap.after.current))
        t->failed |= RESTART_NO_WRAP;
}

void accu_vi_publication_witness(struct accu_result *result)
{
    vi_pub_trace = NULL;
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    const unsigned profile = accu_test_argument();
    if (profile >= VRS_2047_FORWARD) {
        vrs_experiment(result, profile);
        return;
    }
    if (profile >= VRQ_2047_FORWARD) {
        vrq_experiment(result, profile);
        return;
    }
    if (profile) {
        vps_experiment(result, profile);
        return;
    }
    static __typeof__(*vi_pub_trace) layout ACCU_TRACE_LAYOUT;
    vi_pub_trace = accu_trace_work(&layout, sizeof layout);
    struct vi_pub_trace *const t = vi_pub_trace;
    struct vps_run_header *const h = &t->h;
    *h = (struct vps_run_header){
        .magic = VPD_MAGIC, .version = VPS_VERSION, .stride = sizeof(struct vi_pub_trial),
        .elapsed = TICKS_READ(),
    };
    if (!vps_install(h, profile)) {
        h->flags = BAD_CONFIG;
        goto done;
    }
    for (unsigned win = 0; win < PUB_MODES; ++win) {
        vps_video(h, win);
        for (unsigned repeat = 0; repeat < PUB_REPEATS; ++repeat) {
            for (unsigned arm = 0; arm < PUB_ARMS; ++arm) {
                struct vi_pub_trial *const trial = &t->trial[win][repeat][arm];
                measure_publication(trial, pub_delays[arm], h->origin, h->count % 6);
                ++h->count;
                h->flags |= trial->failed;
                if (trial->failed & (RESTART_NO_START | RESTART_NO_WRAP))
                    goto done;
            }
        }
        /* The longest hold observes the old-to-zero edge before any
           reenable. Use its beam-relative bracket for the rapid visit. */
        const struct vi_pub_trial *const stopped = &t->trial[win][0][PUB_ARMS - 1];
        const struct vi_transition *const start = &stopped->edge[PUB_START_EDGE];
        const struct vi_transition *const expiry = &stopped->edge[PUB_OFF_ZERO];
        const int32_t old = (int32_t)(expiry->before.lo - start->after.hi);
        const int32_t zero = (int32_t)(expiry->after.hi - start->before.lo);
        h->flags |= vps_compact_check(h, win, old, zero, &t->rapid[win]);
    }
done:
    restore();
    snapshot(h->restored);
    if (!same_mode(h->saved, h->restored))
        h->flags |= BAD_RESTORE;
    h->elapsed = TICKS_READ() - h->elapsed;
    data_cache_hit_writeback(t, sizeof *t);
    const size_t footer = h->count == PUB_MODES * PUB_REPEATS * PUB_ARMS ? sizeof t->rapid : 0;
    accu_probe_capture(VI_PUBLICATION_WITNESS, t, sizeof *h + h->count * sizeof(struct vi_pub_trial) + footer);
    data_cache_hit_writeback(&vi_pub_trace, sizeof vi_pub_trace);
    accu_exact(result, h->flags, 0);
}

__attribute__((cold)) void accu_vi_publication_emit(struct text_chunk *chunk,
                         void (*emit)(struct text_chunk *, const char *, ...))
{
    const struct vi_pub_trace *const t = vi_pub_trace;
    if (!t || !t->h.count)
        return;
    const unsigned id = VI_PUBLICATION_WITNESS;
    emit_regs(chunk, emit, id, 0, t->h.saved);
    for (unsigned win = 0; win < PUB_MODES; ++win)
        if (t->h.armed[win][CONTROL])
            emit_regs(chunk, emit, id, 1 + win, t->h.armed[win]);
    emit_regs(chunk, emit, id, 3, t->h.restored);

    for (unsigned i = 0; i < t->h.count; ++i) {
        const unsigned win = i / (PUB_REPEATS * PUB_ARMS);
        const unsigned repeat = i / PUB_ARMS % PUB_REPEATS, arm = i % PUB_ARMS;
        const struct vi_pub_trial *const s = &t->trial[win][repeat][arm];
        emit(chunk, "ACCU64/1 VIPUB %u %u %u %u %u %02x %u %u\n",
             id, win, repeat, arm, pub_delays[arm], s->failed, s->off_write, s->on_write);
        for (unsigned k = 0; k < PUB_POINTS; ++k) {
            const struct vi_point *p = &s->point[k];
            emit(chunk, "ACCU64/1 VIPUBPOINT %u %u %u %u %u %u %u %03x\n",
                 id, win, repeat, arm, k, p->lo, p->hi, p->current);
        }

        for (unsigned k = 0; k < PUB_EDGES; ++k) {
            const struct vi_transition *e = &s->edge[k];
            if (e->after.hi)
                emit(chunk, "ACCU64/1 VIPUBEDGE %u %u %u %u %u %u %u %03x %u %u %03x\n",
                     id, win, repeat, arm, k, e->before.lo, e->before.hi, e->before.current,
                     e->after.lo, e->after.hi, e->after.current);
        }
    }
}
