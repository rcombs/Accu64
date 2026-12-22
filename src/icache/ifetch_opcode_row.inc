#include "contention/device_overlap.h"
#include "fault.h"
#include "probe_devices.h"
#include "probe_capture.h"
#include "rdram_fixtures.h"

#include "../../tests/ifetch_uncached/row13.h"

#include <rdk.h>
#include <stddef.h>
#ifdef IFETCH_ROW13_LATE
#include <unistd.h>
#endif

enum {
#ifdef IFETCH_ROW13_LATE
    ORIGIN = 0x38fa80,
#else
    ORIGIN = 0x20fa80,
#endif
    TARGET = 0xa0764000, LINE = 114,
    WIDTH = 320, HEIGHT = 240, REGS = 14, DEVICES = 8,
    CONTROL = 0x13016, H_VISIBLE = 0x006c02ec, V_PASS = 0x002501ff,
    GUARD = 0x146ad597, PIXEL_PAIR = 0x00010001, RI_ENABLE = 0x20000,
    VISITS = 2, MODES = 2, AGES = PHASE_AGES, SEEDS = PHASE_SEEDS, PHASES = 6, WORDS = OPCODE_WORDS,
    BAD_SETUP = 1, BAD_DEVICE = 2, BAD_EDGE = 4, BAD_EXECUTION = 8, BAD_GUARD = 16, BAD_PHASE = 32, BAD_COVERAGE = 64,
};
#ifdef IFETCH_ROW13_LATE
_Static_assert(ORIGIN + WIDTH * HEIGHT * 2 <= ACCU_EXPANSION_FIXTURE_BASE,
               "Historical scanout plane fits below the reserved expansion fixtures");
#endif
enum { SP, DPC, AI_LEN, AI_STATUS, PI, SI, MI, DPC_CURRENT };
static volatile uint32_t *const vi = (void *)0xa4400000u;
static volatile const uint32_t *const ri = (void *)0xa4700010u;
static volatile uint32_t *const ai = (void *)0xa4500000u;
static volatile uint32_t *const pixels = (void *)(0xa0000000u | ORIGIN);
static volatile uint32_t *const code = (void *)TARGET;

struct reading { uint32_t lo, line, hi; };
struct timing {
    uint32_t deadline, target_cycle, open[3], close[3], inner_start, inner_elapsed, counter;
};
struct row {
    struct timing time;
    struct reading before_edge, after_edge, post;
    uint32_t h_start, sequence;
};
struct ifetch_opcode_row_report {
    uint32_t magic, version, ready, failed, completed, ram, tv, target, origin;
    uint32_t words, ri_before, ri_after, guard_errors, pixel_errors;
    uint32_t video[REGS], before[DEVICES], after[DEVICES], code[WORDS];
    struct row rows[VISITS][MODES][AGES][SEEDS][PHASES];
};
#define report (*(struct ifetch_opcode_row_report *)ACCU_SCRATCH(probe_packet))
_Static_assert(sizeof report <= ACCU_probe_packet_BYTES, "Probe packet scratch capacity");
_Static_assert(sizeof(struct row) == 88 && offsetof(struct timing, inner_start) == INNER_START, "Assembly record");
_Static_assert(sizeof report == PHASE_PACKET_SIZE, "Wire layout");

extern void measure_row13(volatile uint32_t *entry, struct timing *time);
extern const uint32_t opcode_row13[], opcode_row13_end[];
extern const char row13_hot[], row13_hot_end[];

static void fence(void)
{
    __asm__ volatile("sync" ::: "memory");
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

static unsigned halfline(uint32_t field)
{
    return field & 0x3fe;
}

static bool select_window(unsigned h)
{
    const uint32_t start = TICKS_READ();
    do {
        if (halfline(vi[4]) == 522) {
            vi[9] = h;
            fence();
            const uint32_t changed = TICKS_READ();
            while (TICKS_READ() - changed < TICKS_FROM_MS(18)) {}
            return vi[9] == h;
        }
    } while (TICKS_READ() - start < TICKS_FROM_MS(40));
    return false;
}

static bool anchor(struct row *r)
{
    struct reading previous = read_line();
    const uint32_t first = previous.lo;
    do {
        const struct reading current = read_line();
        if (halfline(previous.line) == LINE - 2 && halfline(current.line) == LINE) {
            r->before_edge = previous;
            r->after_edge = current;
            return true;
        }
        previous = current;
    } while (TICKS_READ() - first < TICKS_FROM_MS(40));
    return false;
}

static unsigned measure(struct row *r, unsigned delay, unsigned phase)
{
    r->h_start = vi[9];
    for (const char *pc = row13_hot; pc < row13_hot_end; pc += 32)
        __asm__ volatile("cache 0x14,0(%0)" :: "r"(pc) : "memory");
    fence();
    if (!anchor(r))
        return BAD_EDGE;
    const uint32_t bound = r->after_edge.hi + delay;

    const uint32_t deadline = bound + (phase / 2 + 3 - bound % 3) % 3;
    r->time.deadline = deadline;
    r->time.target_cycle = 2 * deadline + (phase & 1);
    measure_row13(code, &r->time);
    r->post = read_line();
    if (halfline(r->post.line) != LINE || r->time.counter || !r->time.inner_elapsed ||
            r->time.close[0] - r->time.open[2] >= 2000)
        return BAD_EXECUTION;
    return 0;
}

/* The fetched opcode is itself a memory access. Move the probe relative to the
 * row boundary to see where that access changes cost. */
static void sweep(void)
{
    for (unsigned visit = 0; visit < VISITS && !report.failed; ++visit)
        for (unsigned m = 0; m < MODES && !report.failed; ++m) {
            const unsigned visible = m ^ visit;
            if (!select_window(visible ? H_VISIBLE : 0)) {
                report.failed = BAD_EDGE;
                break;
            }
            struct row warmup;
            report.failed = measure(&warmup, FIRST_DELAY, 0);
            for (unsigned a = 0; a < AGES && !report.failed; ++a)
                for (unsigned s = 0; s < SEEDS && !report.failed; ++s)
                    for (unsigned p = 0; p < PHASES && !report.failed; ++p) {
#ifdef IFETCH_ROW13_LATE
                        const unsigned age = visit ? AGES - 1 - a : a;
#else
                        const unsigned age = a ^ visit;
#endif
                        const unsigned seed = visit ? SEEDS - 1 - s : s;
                        const unsigned phase = visit ? PHASES - 1 - p : p;
                        struct row *const r = &report.rows[visit][visible][age][seed][phase];
#ifdef IFETCH_ROW13_LATE
                        const unsigned delay = age == AGES - 1 ? LATE_DELAY : FIRST_DELAY + AGE_SPACING * age;
                        report.failed = measure(r, delay + SEED_SPACING * seed, phase);
#else
                        report.failed = measure(r, FIRST_DELAY + AGE_SPACING * age + SEED_SPACING * seed, phase);
#endif
                        if (!report.failed)
                            r->sequence = ++report.completed;
                    }
        }
}

#ifdef IFETCH_ROW13_LATE
/* Keep coverage scoring out of the measured path. The edge bounds use
   the same half-Count uncertainty as the original offline comparison. */
static __attribute__((noipa, section(".text.accu64.after_scopes.row13_score"))) unsigned score_phases(void)
{
    static const int target_x4[AGES] = {2384, 2666, 2996};
    unsigned failed = 0;
    for (unsigned v = 0; v < VISITS; ++v)
        for (unsigned m = 0; m < MODES; ++m)
            for (unsigned a = 0; a < AGES; ++a)
                for (unsigned p = 0; p < PHASES; ++p) {
                    bool covered = false;
                    for (unsigned s = 0; s < SEEDS; ++s) {
                        const struct row *const r = &report.rows[v][m][a][s][p];
                        const struct timing *const t = &r->time;
                        const uint32_t open_step = t->open[1] - t->open[0];
                        const uint32_t close_step = t->close[1] - t->close[0];
                        if (open_step < 1 || open_step > 2 || t->open[2] - t->open[0] != 4 ||
                            close_step < 1 || close_step > 2 || t->close[2] - t->close[0] != 3 ||
                            2 * t->open[2] + open_step - 1 != t->target_cycle) {
                            failed |= BAD_PHASE;
                            continue;
                        }
                        const int lo = 4 * (int32_t)(t->inner_start - r->after_edge.hi) - 2;
                        const int hi = 4 * (int32_t)(t->inner_start - r->before_edge.lo) + 2;
                        covered |= lo <= target_x4[a] && target_x4[a] <= hi;
                    }
                    if (!covered)
                        failed |= BAD_COVERAGE;
                }
    return failed;
}
#endif

#ifdef IFETCH_ROW13_LATE
void accu_ifetch_row13_late(struct accu_result *result)
#else
#ifndef ROW13_LEGACY_LINKAGE
#define ROW13_LEGACY_LINKAGE static
#endif
ROW13_LEGACY_LINKAGE void test(struct accu_result *result)
#endif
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
    report.magic = PHASE_MAGIC;
    report.version = PHASE_VERSION;
    report.ram = get_memory_size();
    report.tv = get_tv_type();
    report.origin = ORIGIN;
    report.target = TARGET;
    report.words = opcode_row13_end - opcode_row13;
    report.ri_before = *ri;

    if (report.ram != 0x800000 || report.tv != TV_NTSC || report.words != WORDS || !(report.ri_before & RI_ENABLE)) {
        report.failed = BAD_SETUP;
    } else {
        C0_WRITE_STATUS(C0_STATUS() & ~1u);
        uint32_t saved[REGS];
        for (unsigned i = 0; i < REGS; ++i)
            saved[i] = vi[i];
        const uint32_t mode[REGS] = {
            CONTROL, ORIGIN, WIDTH, 1023, 0, 0x03e52239, 525, 3093, 0x0c150c15,
            0, V_PASS, 0x000e0204, 512, 1024,
        };
#ifdef IFETCH_ROW13_LATE
        /* The historical scanout plane sits in the upper heap extent.
           This guarded test does not allocate while borrowing free RAM. */
        const uintptr_t top = (uintptr_t)sbrk(0);
        if (top < 0x80000000u || top > (0x80000000u | ORIGIN)) {
            report.failed = BAD_SETUP;
            goto finish;
        }
#endif
        vi[0] = 0;
        for (unsigned i = 0; i < WIDTH * HEIGHT / 2; ++i)
            pixels[i] = PIXEL_PAIR;
        code[-1] = code[WORDS] = GUARD;

        for (unsigned i = 0; i < WORDS; ++i)
            code[i] = opcode_row13[i];
        fence();
        inst_cache_hit_invalidate(CachedAddr(code), WORDS * sizeof *code);
        const bool audio_ok = drain_empty_audio();
        devices(report.before);
        if (!audio_ok || !quiet(report.before)) {
            report.failed = BAD_DEVICE;
        } else {
            program_video(mode);
            for (unsigned i = 0; i < REGS; ++i)
                report.video[i] = vi[i];
            sweep();
            devices(report.after);
            if (!quiet(report.after) || report.before[DPC_CURRENT] != report.after[DPC_CURRENT])
                report.failed |= BAD_DEVICE;
        }

        for (unsigned i = 0; i < WORDS; ++i) {
            report.code[i] = code[i];
            report.guard_errors += report.code[i] != opcode_row13[i];
        }
        report.guard_errors += (code[-1] != GUARD) + (code[WORDS] != GUARD);
        for (unsigned i = 0; i < WIDTH * HEIGHT / 2; ++i)
            report.pixel_errors += pixels[i] != PIXEL_PAIR;
        if (report.guard_errors || report.pixel_errors)
            report.failed |= BAD_GUARD;
        program_video(saved);
    }
#ifdef IFETCH_ROW13_LATE
    if (!report.failed)
        report.failed = score_phases();
finish:
#endif
    report.ri_after = *ri;
    report.ready = 1;

    data_cache_hit_writeback(&report, sizeof report);
    accu_probe_capture(PROBE_ID, &report, sizeof report);
    accu_exact(result, report.failed, 0);
}
