#define PROBE_ID ACCU_IFETCH_UNCACHED
#include "device_overlap.h"
#include "fault.h"
#include "probe_devices.h"
#include "probe_capture.h"
#include "rdram_fixtures.h"

#include "../tests/ifetch_uncached/layout.h"

#include <exception.h>
#include <libdragon.h>
#include <stddef.h>

enum {
    MAGIC = 0x55494631, ORIGIN = 0x20fa80, TARGET = 0x80764000,
    WIDTH = 320, HEIGHT = 240, REGS = 14, DEVICES = 8,
    ORIGIN_SHIFT = 0x180, PIXEL_PAIR = 0x00010001,
    VI_CONTROL = 0x13016, H_VISIBLE = 0x006c02ec, V_PASS = 0x002501ff, V_EMPTY = 0x03ff0000,
    RI_ENABLE = 0x20000, PAUSE_MAX = 6000, GUARD = 0x146ad597, WORDS = 80,
    VISITS = 2, CROSS_VISITS = 3, ORIGIN_VISITS = 6, ORIGIN_AGES = 3, LINES = 2, AGES = 17, MODES = 2, BODIES = 4,
    BAD_SETUP = 1, BAD_DEVICE = 2, BAD_EDGE = 4, BAD_SAMPLE = 8, BAD_REFRESH = 16, BAD_CODE = 32,
};
enum { TIGHT, UNTAKEN, WARM, COUNT_ONLY, CROSS };
enum { SP, DPC, AI_LEN, AI_STATUS, PI, SI, MI, DPC_CURRENT };

static const unsigned lines[LINES] = {114, 192};
static const unsigned shifted_origins[LINES] = {ORIGIN + ORIGIN_SHIFT, ORIGIN - ORIGIN_SHIFT};
static const unsigned origin_ages[ORIGIN_AGES] = {200, 390, 510};
static const unsigned ages[AGES] = {
    128, 256, 384, 448, 480, 512, 544, 576, 608, 640, 672, 704, 736, 768, 800, 928, 1088,
};
/* Different deadlines let engines with different VI read service still
   overlap the measured opening brackets. All late arms cross one line. */
static const unsigned cross_ages[CROSS_VISITS][2] = {{256, 2292}, {352, 2340}, {448, 2388}};
static volatile uint32_t *const vi = (void *)0xa4400000u, *const ri = (void *)0xa4700010u;
static volatile uint32_t *const ai = (void *)0xa4500000u;
static volatile uint32_t armed_refresh;
static exception_handler_t previous_handler;
static volatile uint32_t *const pixels = (void *)(0xa0000000 | (ORIGIN - ORIGIN_SHIFT));

struct reading { uint32_t lo, line, hi; };
struct sample {
    uint32_t edge_lo, edge_hi, previous, current;
    struct reading open, close;
    uint32_t outer_start, outer_stop, inner_start, inner_stop, tag, remaining;
    uint32_t deadline, h_start, v_start, sequence, phase_count;
};
struct crossing {
    struct sample sample;
    uint32_t before, during, after, pause, resume;
};
struct origin_trial {
    struct sample sample;
    uint32_t origin;
};
_Static_assert(sizeof(struct sample) == 84 && offsetof(struct sample, open) == OPEN_LO &&
               offsetof(struct sample, remaining) == RETURN_COUNTER &&
               offsetof(struct sample, phase_count) == PHASE_COUNT, "assembly record layout");
struct ifetch_uncached_report {
    uint32_t magic, version, ready, failed, tv, ram, completed, cross_completed;
    uint32_t ri_initial, ri_final, origin, target, recovery, guard_errors;
    uint32_t vi[REGS], before[DEVICES], after[DEVICES], origin_completed, pixel_errors;
    struct sample rows[VISITS][MODES][LINES][AGES][BODIES];
    struct crossing cross[CROSS_VISITS][MODES][MODES][LINES][MODES];
    struct origin_trial origin_rows[ORIGIN_VISITS][MODES][LINES][ORIGIN_AGES][MODES];
};
#define report (*(struct ifetch_uncached_report *)ACCU_SCRATCH(probe_packet))
_Static_assert(sizeof report <= ACCU_probe_packet_BYTES, "Probe packet scratch capacity");
_Static_assert(sizeof report == 63544, "wire layout");

extern void measure_fetch(uint32_t *, uint32_t, struct sample *);
extern const uint32_t fetch_tight[], fetch_tight_end[], fetch_untaken[], fetch_untaken_end[];
extern const uint32_t fetch_count[], fetch_count_end[], fetch_cross[], fetch_cross_end[];

static volatile uint32_t *const code = (void *)(TARGET | 0x20000000u);
static const struct body {
    const uint32_t *begin, *end;
    uint32_t tag, remaining;
} bodies[] = {
    [TIGHT] = {fetch_tight, fetch_tight_end, TIGHT_TAG, 0},
    [UNTAKEN] = {fetch_untaken, fetch_untaken_end, UNTAKEN_TAG, 0},
    [WARM] = {fetch_tight, fetch_tight_end, TIGHT_TAG, 0},
    [COUNT_ONLY] = {fetch_count, fetch_count_end, COUNT_TAG, 4},
    [CROSS] = {fetch_cross, fetch_cross_end, CROSS_TAG, 4},
};

static void fence(void)
{
    __asm__ volatile("sync" ::: "memory");
}

static void wait_for(uint32_t ticks)
{
    const uint32_t start = TICKS_READ();
    while (TICKS_READ() - start < ticks) {}
}

static void restore_refresh(void)
{
    if (armed_refresh) {
        *ri = armed_refresh;
        fence();
        armed_refresh = 0;
    }
}

static void fault(exception_t *exception)
{
    restore_refresh();
    if (previous_handler)
        previous_handler(exception);
}

static void restore(void)
{
    restore_refresh();
    register_exception_handler(previous_handler);
    accu_overlap_ai_restore();
    accu_probe_restore_video();
}


static void devices(uint32_t snapshot[DEVICES])
{
    static volatile const uint32_t *const regs[DEVICES] = {
        (void *)0xa4040010u, (void *)0xa410000cu, (void *)0xa4500004u, (void *)0xa450000cu,
        (void *)0xa4600010u, (void *)0xa4800018u, (void *)0xa4300008u, (void *)0xa4100008u,
    };
    for (unsigned i = 0; i < DEVICES; ++i)
        snapshot[i] = *regs[i];
}

static bool quiet(const uint32_t *s)
{
    return (s[SP] & 0xd) == 1 && !(s[DPC] & 0x742) && !s[AI_LEN] &&
           !(s[AI_STATUS] & 0xc0000000) && !((s[PI] | s[SI]) & 3) && !(s[MI] & 0x37);
}

static bool drain_empty_audio(void)
{
    if (ai[1] || (ai[3] & 0x80000000))
        return false;
    ai[4] = 1520;
    ai[2] = 1;
    const uint32_t start = TICKS_READ();
    do {
        if (!ai[1] && !(ai[3] & 0xc0000000)) {
            ai[2] = 0;
            ai[3] = 0;
            fence();
            return true;
        }
    } while (TICKS_READ() - start < TICKS_FROM_MS(10));
    ai[2] = 0;
    return false;
}

static void program_video(const uint32_t mode[REGS])
{
    vi[0] = 0;
    for (unsigned i = 1; i < REGS; ++i)
        if (i != 4)
            vi[i] = mode[i];
    vi[0] = mode[0];
    fence();
}

static struct reading read_line(void)
{
    struct reading r;
    r.lo = TICKS_READ();
    r.line = vi[4];
    r.hi = TICKS_READ();
    return r;
}

static unsigned halfline(uint32_t value)
{
    return value & 0x3fe;
}

static bool select_windows(unsigned h, unsigned v, unsigned origin)
{
    const uint32_t start = TICKS_READ();
    do {
        if (halfline(vi[4]) == 522) {
            vi[1] = origin;
            vi[9] = h;
            vi[10] = v;
            fence();
            /* One complete field in the new mode before sampling. */
            wait_for(TICKS_FROM_MS(18));
            return vi[1] == origin && vi[9] == h && vi[10] == v;
        }
    } while (TICKS_READ() - start < TICKS_FROM_MS(40));
    return false;
}

static bool anchor(struct sample *s, unsigned line)
{
    struct reading old = read_line();
    const uint32_t start = old.lo;
    do {
        const struct reading next = read_line();
        if (halfline(old.line) == line - 2 && halfline(next.line) == line) {
            s->edge_lo = old.lo;
            s->edge_hi = next.hi;
            s->previous = old.line;
            s->current = next.line;
            return true;
        }
        old = next;
    } while (TICKS_READ() - start < TICKS_FROM_MS(40));
    return false;
}

static uint32_t *install(unsigned kind)
{
    const struct body *const body = &bodies[kind];
    const unsigned words = body->end - body->begin;
    code[-1] = GUARD;
    for (unsigned i = 0; i < WORDS; ++i)
        code[i] = i < words ? body->begin[i] : GUARD;
    fence();
    inst_cache_hit_invalidate((void *)TARGET, WORDS * sizeof(uint32_t));
    if (kind == WARM) {
        for (unsigned offset = 0; offset < words * 4; offset += 32) {
            const void *line = (void *)(TARGET + offset);
            __asm__ volatile("cache 0x14,0(%0)" :: "r"(line) : "memory");
        }
        fence();
        return (void *)TARGET;
    }
    return (void *)code;
}

static bool code_intact(unsigned kind)
{
    const struct body *const body = &bodies[kind];
    unsigned differences = code[-1] != GUARD;
    const unsigned words = body->end - body->begin;
    for (unsigned i = 0; i < WORDS; ++i)
        differences += code[i] != (i < words ? body->begin[i] : GUARD);
    report.guard_errors += differences;
    return !differences;
}

static unsigned prepare_sample(struct sample *s, unsigned line, unsigned age)
{
    s->h_start = vi[9];
    s->v_start = vi[10];
    if (!anchor(s, line))
        return BAD_EDGE;
    s->deadline = s->edge_hi + age;
    return 0;
}

static bool valid(const struct sample *s, unsigned line, unsigned kind, bool crosses)
{
    const struct body *const body = &bodies[kind];
    return s->tag == body->tag && s->remaining == body->remaining &&
           halfline(s->open.line) == line && halfline(s->close.line) == line + (crosses ? 2 : 0) &&
           s->outer_stop - s->outer_start < 2000 && s->inner_stop - s->inner_start > 0;
}

static unsigned within_line(struct sample *s, unsigned line, unsigned age, unsigned kind)
{
    uint32_t *const entry = install(kind);
    unsigned failed = prepare_sample(s, line, age);
    if (failed)
        return failed;
    measure_fetch(entry, s->deadline, s);
    if (!valid(s, line, kind, false))
        return BAD_SAMPLE;
    return code_intact(kind) ? 0 : BAD_CODE;
}

static unsigned inner_sweep(unsigned visit, unsigned visible)
{
    if (!select_windows(visible ? H_VISIBLE : 0, V_PASS, ORIGIN))
        return BAD_EDGE;
    if (!visit && !visible) {
        /* Prime the setup and call path ahead of the first short deadline. */
        struct sample warmup;
        const unsigned failed = within_line(&warmup, lines[0], ages[0], TIGHT);
        if (failed)
            return failed;
    }
    for (unsigned l = 0; l < LINES; ++l) {
        const unsigned line = l ^ visit;
        for (unsigned a = 0; a < AGES; ++a) {
            const unsigned age = visit ? AGES - 1 - a : a;
            for (unsigned b = 0; b < BODIES; ++b) {
                const unsigned kind = (age + line + visit) & 1 ? BODIES - 1 - b : b;
                struct sample *const s = &report.rows[visit][visible][line][age][kind];
                const unsigned failed = within_line(s, lines[line], ages[age], kind);
                if (failed)
                    return failed;
                s->sequence = ++report.completed;
            }
        }
    }
    return 0;
}

static unsigned crossing_sample(struct crossing *r, unsigned line, unsigned age, bool late, bool pause)
{
    uint32_t *const entry = install(CROSS);
    struct sample *const s = &r->sample;
    unsigned failed = prepare_sample(s, line, age);
    if (failed)
        return failed;
    r->before = *ri;
    if (!(r->before & RI_ENABLE))
        return BAD_REFRESH;
    if (pause)
        armed_refresh = r->before;
    r->pause = TICKS_READ();
    if (pause) {
        *ri = r->before & ~RI_ENABLE;
        fence();
    }
    wait_for(TICKS_FROM_US(2));
    r->during = *ri;
    const bool gate = !!(r->during & RI_ENABLE) == !pause;
    if (gate)
        measure_fetch(entry, s->deadline, s);
    restore_refresh();
    r->resume = TICKS_READ();
    r->after = *ri;
    if (pause) {
        wait_for(TICKS_FROM_MS(45));
        ++report.recovery;
    }
    if (!gate || !(r->after & RI_ENABLE) || r->resume - r->pause >= PAUSE_MAX)
        return BAD_REFRESH;
    if (!valid(s, line, CROSS, late))
        return BAD_SAMPLE;
    if (!code_intact(CROSS))
        return BAD_CODE;
    return 0;
}

static unsigned crossing_sweep(unsigned visit)
{
    for (unsigned i = 0; i < MODES; ++i) {
        const unsigned v = i ^ (visit & 1);
        if (!select_windows(0, v ? V_PASS : V_EMPTY, ORIGIN))
            return BAD_EDGE;
        if (!visit && !v) {
            struct crossing warmup;
            const unsigned failed = crossing_sample(&warmup, lines[0], cross_ages[0][0], false, false);
            if (failed)
                return failed;
        }
        for (unsigned l = 0; l < LINES; ++l) {
            const unsigned line = l ^ (visit & 1);
            for (unsigned a = 0; a < MODES; ++a) {
                const unsigned late = a ^ (visit & 1);
                for (unsigned r = 0; r < MODES; ++r) {
                    const unsigned pause = r ^ ((visit + v + line + late) & 1);
                    struct crossing *const r = &report.cross[visit][v][pause][line][late];
                    const unsigned failed = crossing_sample(r, lines[line], cross_ages[visit][late], late, pause);
                    if (failed)
                        return failed;
                    r->sample.sequence = ++report.cross_completed;
                }
            }
        }
    }
    return 0;
}

static unsigned origin_sweep(unsigned visit)
{
    const unsigned reverse = visit & 1;
    for (unsigned m = 0; m < MODES; ++m) {
        const unsigned visible = m ^ reverse;
        for (unsigned l = 0; l < LINES; ++l) {
            const unsigned line = l ^ reverse;
            for (unsigned a = 0; a < ORIGIN_AGES; ++a) {
                const unsigned age = reverse ? ORIGIN_AGES - 1 - a : a;
                for (unsigned o = 0; o < MODES; ++o) {
                    const unsigned shifted = o ^ ((visit + visible + line + age) & 1);
                    const unsigned origin = shifted ? shifted_origins[line] : ORIGIN;
                    struct origin_trial *const r = &report.origin_rows[visit][visible][line][age][shifted];
                    if (!select_windows(visible ? H_VISIBLE : 0, V_PASS, origin))
                        return BAD_EDGE;
                    const unsigned failed = within_line(&r->sample, lines[line], origin_ages[age], TIGHT);
                    if (failed)
                        return failed;
                    r->origin = vi[1];
                    if (r->origin != origin)
                        return BAD_SAMPLE;
                    r->sample.sequence = ++report.origin_completed;
                }
            }
        }
    }
    return 0;
}

static void test(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (get_memory_size() != 0x800000u) {
        accu_skip(result, ACCU_SKIP_EXPANSION);
        return;
    }
    if (!accu_probe_claim_ai_video(result))
        return;
    memset(&report, 0, sizeof report);
    report.magic = MAGIC;
    report.version = 2;
    report.tv = get_tv_type();
    report.ram = get_memory_size();
    report.origin = ORIGIN;
    report.target = TARGET;
    report.ri_initial = *ri;
    if (report.tv != TV_NTSC || report.ram != 0x800000 || !(report.ri_initial & RI_ENABLE)) {
        report.failed = BAD_SETUP;
    } else {
        C0_WRITE_STATUS(C0_STATUS() & ~1u);
        previous_handler = register_exception_handler(fault);
        accu_on_cleanup(restore);
        uint32_t saved[REGS];
        for (unsigned i = 0; i < REGS; ++i)
            saved[i] = vi[i];
        vi[0] = 0;
        /* All three overlapping origins show the same opaque RGBA16 pixels. */
        const unsigned pixel_words = WIDTH * HEIGHT / 2 + (2 * ORIGIN_SHIFT) / sizeof(uint32_t);
        for (unsigned i = 0; i < pixel_words; ++i)
            pixels[i] = PIXEL_PAIR;
        const uint32_t mode[REGS] = {
            VI_CONTROL, ORIGIN, WIDTH, 1023, 0, 0x03e52239, 525, 3093, 0x0c150c15,
            0, V_PASS, 0x000e0204, 512, 1024,
        };
        const bool audio_ok = drain_empty_audio();
        devices(report.before);
        if (!audio_ok || !quiet(report.before)) {
            report.failed = BAD_DEVICE;
        } else {
            program_video(mode);
            wait_for(TICKS_FROM_MS(18));
            for (unsigned i = 0; i < REGS; ++i)
                report.vi[i] = vi[i];
            for (unsigned visit = 0; visit < VISITS && !report.failed; ++visit)
                for (unsigned m = 0; m < MODES && !report.failed; ++m)
                    report.failed = inner_sweep(visit, m ^ visit);
            for (unsigned visit = 0; visit < CROSS_VISITS && !report.failed; ++visit)
                report.failed = crossing_sweep(visit);
            for (unsigned visit = 0; visit < ORIGIN_VISITS && !report.failed; ++visit)
                report.failed = origin_sweep(visit);
            for (unsigned i = 0; i < pixel_words; ++i)
                report.pixel_errors += pixels[i] != PIXEL_PAIR;
            if (report.pixel_errors)
                report.failed |= BAD_CODE;
            devices(report.after);
            if (!quiet(report.after) || report.before[DPC_CURRENT] != report.after[DPC_CURRENT])
                report.failed |= BAD_DEVICE;
        }
        restore_refresh();
        program_video(saved);
    }
    report.ri_final = *ri;
    report.ready = 1;
    data_cache_hit_writeback(&report, sizeof report);
    accu_probe_capture(PROBE_ID, &report, sizeof report);
    accu_exact(result, report.failed, 0);
}

ACCU_TEST_TABLE(accu_ifetch_uncached_tests) = {
    ACCU_ON_DEMAND(ACCU_IFETCH_UNCACHED, "cpu.ifetch-uncached", test),
    {0},
};
