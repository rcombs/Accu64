#define ZERO_FIRST_STORE
#include "../../tests/dcache_zero_phase/layout.h"
#include "accu64.h"
#include "dcache/dcache_zero_load.h"
#include "dcache/dcache_zero_bank_layout.h"
#include "probe_capture.h"
#include "probe_devices.h"
#include "rdram_fixtures.h"
#include "contention/device_overlap.h"
#include "fault.h"
#include "memory/memory_map.h"
#include "scratch_code.h"
#include "vi_service_layout.h"

#define VI_SERVICE_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.3.vi_service")))

#define ACCU_QUIET_VI_CODE VI_SERVICE_CODE
#include "dcache/dcache_zero_bank_video.inc"
#include "dcache/dcache_zero_bank_data.inc"

enum { VISITS = 2, ORIGINS = 2 };
enum { BAD_DEVICE = 1, BAD_VIDEO = 2, BAD_APERTURE = 4, BAD_DATA = 8 };

enum {
    SERVICE_MAGIC = 0x5a564231, /* ZVB1 */
    SERVICE_STANDARD_MAGIC = 0x5a564232, /* ZVB2 */
    SERVICE_WINDOW_MAGIC = 0x5a564233, /* ZVB3 */
    SERVICE_PHASES = 17, SERVICE_FIRST_AGE = 1568, SERVICE_AGE_STEP = 8,
    SERVICE_SCALES = 2, SERVICE_GATES = 2, SERVICE_BODIES = 3,
    SERVICE_ARMS = ORIGINS * SERVICE_SCALES * SERVICE_GATES * SERVICE_BODIES * SERVICE_PHASES,
    SERVICE_ROWS = VISITS * SERVICE_ARMS,
    SERVICE_WINDOWS = 3, SERVICE_WINDOW_ARMS = SERVICE_PHASES * SERVICE_WINDOWS * SERVICE_BODIES,
    SERVICE_WINDOW_ROWS = VISITS * SERVICE_WINDOW_ARMS,
};
enum { SERVICE_SINGLE, SERVICE_TRAIN, SERVICE_REGISTERS };
enum {
    SERVICE_H_OPEN = 0x006c02ec, SERVICE_X_SLOW = 0x100, SERVICE_X_FAST = 0x1c0,
    SERVICE_H_SHIFTED = SERVICE_H_OPEN + 0x00200020,
    SERVICE_X_STANDARD = 0x200, SERVICE_SECOND_LINE = 400, SERVICE_ARM_LEAD = 4,
    SERVICE_MI_VI = 8, SERVICE_CLEAR_MASK = 0x555, SERVICE_SET_VI = 0x80,
    SERVICE_BAD_EDGE = 0x100, SERVICE_BAD_CADENCE = 0x200,
    SERVICE_BAD_MATCH = 0x400, SERVICE_BAD_PATTERN = 0x800,
};

struct service_cut { uint32_t issue, close; };
struct service_sample {
    uint32_t age, edge_lo, edge_hi, pointer;
    struct service_cut cuts[VI_SERVICE_MARKS];
};
struct service_row {
    uint32_t sequence, flags;
    uint32_t prime_start, prime_close, prime_edge_lo, prime_edge_hi, type_off, type_on;
    uint32_t arm_beam, mi_before, mi_asserted, mi_acked;
    uint32_t beam_lo, beam, beam_hi;
    struct video before, after;
    struct service_sample sample;
};
struct service_report {
    uint32_t magic, version, stride, total, complete, flags, target, near, far, code, load_pc;
    uint32_t halfline, first_age, step, period, saved_mask;
    union {
        struct service_row rows[VISITS][SERVICE_PHASES][ORIGINS][SERVICE_GATES][SERVICE_SCALES][SERVICE_BODIES];
        struct service_row windows[VISITS][SERVICE_PHASES][SERVICE_WINDOWS][SERVICE_BODIES];
    };
};
#define service_packet (*(struct service_report *)ACCU_SCRATCH(probe_packet))
#define service_live (*(struct service_sample *)ACCU_SCRATCH(vi_service_sample))

extern const uint32_t accu_vi_service_code[], accu_vi_service_code_end[], accu_vi_service_first_lw[];
typedef unsigned service_run(uint32_t *, struct service_sample *, unsigned);
_Static_assert(sizeof(struct service_sample) == VI_SERVICE_SAMPLE_BYTES &&
               offsetof(struct service_sample, cuts) == VI_SERVICE_CUTS &&
               offsetof(struct service_sample, pointer) == VI_SERVICE_POINTER &&
               sizeof(struct service_sample) <= ACCU_vi_service_sample_BYTES &&
               VI_SERVICE_CODE_BYTES == ACCU_vi_service_code_BYTES &&
               sizeof(struct service_row) == 236 && sizeof service_packet <= ACCU_probe_packet_BYTES,
               "VI bus observer and report layouts");

static volatile uint32_t *const service_mi_mask = (void *)0xa430000cu;

VI_SERVICE_CODE static void service_restore(void)
{
    vi[4] = 0;
    uint32_t command = 0;
    for (unsigned source = 0; source < 6; ++source)
        command |= (service_packet.saved_mask & (1u << source) ? 2u : 1u) << (2 * source);
    *service_mi_mask = command;
    fence();
    accu_overlap_ai_restore();
    accu_probe_restore_video();
}

VI_SERVICE_CODE static bool service_video_matches(const struct video *v, unsigned origin, unsigned h, unsigned x)
{
    return v->control == VI_CONTROL && v->origin == origin && v->width == FRAME_WIDTH && v->v_sync == 525 &&
           v->h_sync == 3093 && v->leap == 0x0c150c15 && v->h_start == h && v->v_start == V_PASS &&
           v->x_scale == x && v->y_scale == Y_SCALE && (v->refresh & REFRESH_ENABLED);
}

VI_SERVICE_CODE static bool service_prime_at_line(struct service_row *r, uint32_t *target, unsigned line)
{
    service_live = (struct service_sample){.age = SERVICE_FIRST_AGE};
    if (!wait_line(line - SERVICE_ARM_LEAD))
        return false;
    vi[3] = line;
    vi[4] = 0;
    fence();
    const uint32_t before = *mi;
    service_run *const run = (void *)ACCU_SCRATCH(vi_service_code);
    const unsigned error = run(target + PRIME_INDEX, &service_live, SERVICE_SINGLE);
    const uint32_t beam = vi[4], asserted = *mi;
    vi[4] = 0;
    vi[3] = 1023;
    fence();
    r->prime_start = service_live.cuts[0].issue;
    r->prime_close = service_live.cuts[0].close;
    r->prime_edge_lo = service_live.edge_lo;
    r->prime_edge_hi = service_live.edge_hi;
    const uint32_t age = r->prime_start - r->prime_edge_hi;
    return !error && (beam & 0x3fe) == line && !(before & SERVICE_MI_VI) &&
           (asserted & SERVICE_MI_VI) && !(*mi & SERVICE_MI_VI) &&
           age >= SERVICE_FIRST_AGE && age <= SERVICE_FIRST_AGE + 16 &&
           r->prime_edge_hi - r->prime_edge_lo <= 32 &&
           r->prime_close - r->prime_start > 0 && r->prime_close - r->prime_start <= 128 &&
           service_live.pointer == PRIME_VALUE;
}

VI_SERVICE_CODE static unsigned service_measure(struct service_row *r, unsigned origin, unsigned h, unsigned x,
                                                unsigned age, unsigned body, unsigned line)
{
    seed_ring();
    uint32_t *const target = UncachedAddr(target_ptr);
    const uint32_t pointer = (uintptr_t)target;
    target[0] = pointer;
    fence();
    if (!wait_line(514))
        return BAD_VIDEO;
    /* Disable pixel fetch across several lines in prior vblank. This also
       resets the effective horizontal window before a closed control. */
    vi[0] = VI_CONTROL & ~3u;
    vi[1] = origin;
    vi[9] = h;
    vi[10] = V_PASS;
    vi[12] = x;
    vi[3] = 1023;
    fence();
    r->type_off = TICKS_READ();
    while (TICKS_READ() - r->type_off < 10000) {}
    vi[0] = VI_CONTROL;
    fence();
    r->type_on = TICKS_READ();
    if (!wait_line(0))
        return BAD_VIDEO;
    r->before = read_video();

    struct devices before, after;
    sample_devices(&before);
    if (!service_video_matches(&r->before, origin, h, x))
        return BAD_VIDEO;
    if (!quiet(&before))
        return BAD_DEVICE;

    if (x == SERVICE_X_STANDARD) {
        /* Prime in the preceding field at the same measured halfline
           as the demand, so the two line visits have the same dwell. */
        if (!service_prime_at_line(r, target, line))
            return BAD_APERTURE;
    } else {
        struct sample prime = {.delay = SERVICE_FIRST_AGE};
        if (accu_dcache_zero_scale_load(target_ptr + PRIME_INDEX, alias_ptr, &prime))
            return BAD_APERTURE;
        r->prime_start = prime.start;
        r->prime_close = prime.end;
        r->prime_edge_lo = prime.edge_lo;
        r->prime_edge_hi = prime.edge_hi;
        if (!aperture(&prime, SERVICE_FIRST_AGE, true) || prime.alias_start != PRIME_VALUE ||
            prime.alias_end != (PRIME_VALUE ^ 0x5e37))
            return BAD_APERTURE;
    }

    service_live = (struct service_sample){.age = age};
    if (!wait_line(line - SERVICE_ARM_LEAD))
        return BAD_APERTURE;
    vi[3] = line;
    vi[4] = 0;
    fence();
    r->arm_beam = vi[4];
    r->mi_before = *mi;
    service_run *const run = (void *)ACCU_SCRATCH(vi_service_code);
    const unsigned error = run(target, &service_live, body);
    const uint32_t beam_lo = TICKS_READ();
    const uint32_t beam = vi[4];
    const uint32_t beam_hi = TICKS_READ();
    r->mi_asserted = *mi;
    vi[4] = 0;
    vi[3] = 1023;
    fence();
    r->mi_acked = *mi;
    r->sample = service_live;
    r->beam_lo = beam_lo;
    r->beam = beam;
    r->beam_hi = beam_hi;

    r->after = read_video();
    sample_devices(&after);
    unsigned flags = 0;
    if (!service_video_matches(&r->after, origin, h, x))
        flags |= BAD_VIDEO;
    if (!quiet(&after) || before.start != after.start || before.end != after.end || before.current != after.current)
        flags |= BAD_DEVICE;

    const struct service_sample *const s = &r->sample;
    const unsigned count = body == SERVICE_SINGLE ? 1 : VI_SERVICE_MARKS;
    const uint32_t dwell = s->cuts[0].issue - r->prime_close;
    const uint32_t first = s->cuts[0].issue - s->edge_hi;
    if (error || (r->arm_beam & 0x3fe) != line - SERVICE_ARM_LEAD || (beam & 0x3fe) != line ||
        (r->mi_before & SERVICE_MI_VI) || !(r->mi_asserted & SERVICE_MI_VI) || (r->mi_acked & SERVICE_MI_VI) ||
        !s->edge_hi || s->edge_hi - s->edge_lo > 32 ||
        first < age || first > age + 16 || dwell < DWELL_MIN || dwell > DWELL_MAX ||
        beam_hi - beam_lo > 128 || beam_lo - s->cuts[count - 1].close > 128)
        flags |= SERVICE_BAD_EDGE;
    for (unsigned i = 0; i < count; ++i) {
        const uint32_t elapsed = s->cuts[i].close - s->cuts[i].issue;
        const uint32_t offset = s->cuts[i].issue - s->edge_hi;
        const unsigned planned = age + i * VI_SERVICE_PERIOD;
        if (offset < planned || offset > planned + 128 || !elapsed || elapsed > 128 ||
            (i && (int32_t)(s->cuts[i].issue - s->cuts[i - 1].close) < 0) ||
            (body == SERVICE_REGISTERS && elapsed > 3))
            flags |= SERVICE_BAD_CADENCE;
    }
    if (s->pointer != pointer || target[0] != pointer)
        flags |= BAD_DATA;
    const volatile uint32_t *const alias = UncachedAddr(alias_ptr);
    for (unsigned i = 0; i < WORDS; ++i)
        if ((i && target[i] != ring_value(i)) || alias[i] != OLD_VICTIM)
            flags |= BAD_DATA;
    for (unsigned i = 0; i < GUARDS; ++i)
        if (target[(int)i - GUARDS] != 0x523d6ac0u + i || target[WORDS + i] != 0x4105f8b0u + i)
            flags |= BAD_DATA;
    return flags;
}

VI_SERVICE_CODE static unsigned service_grade(const struct service_report *p)
{
    unsigned flags = 0;
    for (unsigned visit = 0; visit < VISITS; ++visit)
        for (unsigned origin = 0; origin < ORIGINS; ++origin)
            for (unsigned scale = 0; scale < SERVICE_SCALES; ++scale) {
                bool matched = false, quiet_slot = false, delayed_slot = false;
                int32_t nearest = INT32_MAX, largest = INT32_MIN;
                for (unsigned phase = 0; phase < SERVICE_PHASES; ++phase) {
                    const struct service_row *const closed = &p->rows[visit][phase][origin][0][scale][SERVICE_TRAIN];
                    const struct service_row *const opened = &p->rows[visit][phase][origin][1][scale][SERVICE_TRAIN];
                    const struct service_sample *const a = &closed->sample, *const b = &opened->sample;
                    const uint32_t age_a = a->cuts[0].issue - closed->prime_close;
                    const uint32_t age_b = b->cuts[0].issue - opened->prime_close;
                    if (age_a > b->cuts[0].issue - opened->prime_start ||
                        age_b > a->cuts[0].issue - closed->prime_start)
                        continue;
                    for (unsigned i = 0; i < VI_SERVICE_MARKS; ++i) {
                        const struct service_cut x = a->cuts[i], y = b->cuts[i];
                        if (x.issue - a->edge_hi > y.issue - b->edge_lo ||
                            y.issue - b->edge_hi > x.issue - a->edge_lo)
                            continue;
                        matched = true;
                        const int32_t extra = (y.close - y.issue) - (x.close - x.issue);
                        quiet_slot |= extra >= -2 && extra <= 2;
                        if ((int64_t)extra * extra < (int64_t)nearest * nearest)
                            nearest = extra;
                        if (extra > largest)
                            largest = extra;
                        delayed_slot |= extra >= 8;
                    }
                }
                if (!matched)
                    flags |= SERVICE_BAD_MATCH;
                else {
                    (void)accu_timing_in_range(nearest, -2, 2);
                    (void)accu_timing_at_least(largest, 8);
                    if (!quiet_slot || !delayed_slot)
                        flags |= SERVICE_BAD_PATTERN;
                }
            }
    return flags;
}

VI_SERVICE_CODE static void service_window_visits(struct service_report *p)
{
    /* Nintendo PR/rcp.h defines the H_START endpoints in screen
       pixels. Move both by 32 horizontal units. Width, scale,
       source and requested pixel count are identical in the two
       open windows. Measure the resulting phases independently. */
    static const uint32_t h_start[] = {0, SERVICE_H_OPEN, SERVICE_H_SHIFTED};
    for (unsigned visit = 0; visit < VISITS; ++visit)
        for (unsigned step = 0; step < SERVICE_WINDOW_ARMS; ++step) {
            const unsigned arm = visit ? SERVICE_WINDOW_ARMS - 1 - step : step;
            const unsigned body = arm % SERVICE_BODIES;
            const unsigned window = arm / SERVICE_BODIES % SERVICE_WINDOWS;
            const unsigned phase = arm / (SERVICE_BODIES * SERVICE_WINDOWS);
            struct service_row *const r = &p->windows[visit][phase][window][body];
            r->sequence = visit * SERVICE_WINDOW_ARMS + step + 1;
            r->flags = service_measure(r, p->near, h_start[window], SERVICE_X_STANDARD,
                                       SERVICE_FIRST_AGE + phase * SERVICE_AGE_STEP, body, HALF_LINE);
            p->flags |= r->flags;
            p->complete += !r->flags;
        }
}

VI_SERVICE_CODE static unsigned service_window_grade(const struct service_report *p)
{
    unsigned flags = 0;
    for (unsigned visit = 0; visit < VISITS; ++visit)
        for (unsigned window = 1; window < SERVICE_WINDOWS; ++window) {
            int32_t largest = INT32_MIN;
            for (unsigned phase = 0; phase < SERVICE_PHASES; ++phase) {
                const struct service_row *const closed = &p->windows[visit][phase][0][SERVICE_TRAIN];
                const struct service_row *const opened = &p->windows[visit][phase][window][SERVICE_TRAIN];
                const struct service_sample *const a = &closed->sample, *const b = &opened->sample;
                if (a->cuts[0].issue - closed->prime_close > b->cuts[0].issue - opened->prime_start ||
                    b->cuts[0].issue - opened->prime_close > a->cuts[0].issue - closed->prime_start)
                    continue;
                for (unsigned i = 0; i < VI_SERVICE_MARKS; ++i) {
                    const struct service_cut x = a->cuts[i], y = b->cuts[i];
                    if (x.issue - a->edge_hi <= y.issue - b->edge_lo &&
                        y.issue - b->edge_hi <= x.issue - a->edge_lo) {
                        const int32_t added = (y.close - y.issue) - (x.close - x.issue);
                        if (added > largest)
                            largest = added;
                    }
                }
            }
            /* Both windows retain a delayed CPU slot. The position
               and size of a shift between open windows stay raw. */
            if (largest == INT32_MIN)
                flags |= SERVICE_BAD_MATCH;
            else if (!accu_timing_at_least(largest, 8))
                flags |= SERVICE_BAD_PATTERN;
        }
    return flags;
}

VI_SERVICE_CODE void accu_vi_service_test(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    uint16_t *const far = accu_expansion_workspace(FAR_ORIGIN, FRAME_WIDTH * VI_HEIGHT * 2);
    if (!far) {
        accu_skip(result, ACCU_SKIP_EXPANSION);
        return;
    }
    if (!accu_probe_claim_ai_video(result))
        return;
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    struct service_report *const p = &service_packet;
    accu_probe_clear_buffers(p, sizeof *p);
    p->saved_mask = *service_mi_mask;
    accu_on_cleanup(service_restore);
    *service_mi_mask = SERVICE_CLEAR_MASK;
    *service_mi_mask = SERVICE_SET_VI;
    const unsigned scope = accu_test_argument();
    const bool standard = scope == ACCU_VI_SERVICE_STANDARD_SCALE;
    const bool window = scope == ACCU_VI_SERVICE_SHIFTED_WINDOW;
    p->magic = window ? SERVICE_WINDOW_MAGIC : standard ? SERVICE_STANDARD_MAGIC : SERVICE_MAGIC;
    p->version = window ? 3 : standard ? 2 : 1;
    p->stride = sizeof(struct service_row);
    p->total = window ? SERVICE_WINDOW_ROWS : SERVICE_ROWS;
    p->target = PhysicalAddr(target_ptr);
    p->near = PhysicalAddr(framebuffer);
    p->far = PhysicalAddr(far);
    p->code = (uintptr_t)ACCU_SCRATCH(vi_service_code);
    p->load_pc = p->code + (accu_vi_service_first_lw - accu_vi_service_code) * sizeof(uint32_t);
    p->halfline = HALF_LINE;
    p->first_age = SERVICE_FIRST_AGE;
    p->step = SERVICE_AGE_STEP;
    p->period = VI_SERVICE_PERIOD;
    const size_t code_bytes = (accu_vi_service_code_end - accu_vi_service_code) * sizeof(uint32_t);
    uint32_t trace[VI_REGS];
    if (code_bytes > VI_SERVICE_CODE_BYTES || !drain_empty_ai() || !configure_vi_at(trace, p->near)) {
        p->flags = BAD_DEVICE;
    } else {
        accu_install_code(ACCU_SCRATCH(vi_service_code), accu_vi_service_code, code_bytes);
        volatile uint16_t *const near_pixels = UncachedAddr(framebuffer), *const far_pixels = UncachedAddr(far);
        for (unsigned i = 0; i < FRAME_WIDTH * VI_HEIGHT; ++i)
            near_pixels[i] = far_pixels[i] = i / FRAME_WIDTH & 16 ? 0x2151 : 0x39ad;
        fence();
        if (window)
            service_window_visits(p);
        for (unsigned visit = 0; !window && visit < VISITS; ++visit)
            for (unsigned step = 0; step < SERVICE_ARMS; ++step) {
                unsigned arm = visit ? SERVICE_ARMS - 1 - step : step;
                const unsigned body = arm % SERVICE_BODIES;
                arm /= SERVICE_BODIES;
                /* This axis compares scales in ZVB1 and halflines in ZVB2. */
                const unsigned axis = arm % SERVICE_SCALES;
                arm /= SERVICE_SCALES;
                const unsigned gate = arm % SERVICE_GATES;
                arm /= SERVICE_GATES;
                const unsigned origin = arm % ORIGINS, phase = arm / ORIGINS;
                struct service_row *const r = &p->rows[visit][phase][origin][gate][axis][body];
                r->sequence = visit * SERVICE_ARMS + step + 1;
                r->flags = service_measure(r, origin ? p->far : p->near, gate ? SERVICE_H_OPEN : 0,
                                           standard ? SERVICE_X_STANDARD : axis ? SERVICE_X_FAST : SERVICE_X_SLOW,
                                           SERVICE_FIRST_AGE + phase * SERVICE_AGE_STEP, body,
                                           standard && axis ? SERVICE_SECOND_LINE : HALF_LINE);
                p->flags |= r->flags;
                p->complete += !r->flags;
            }
    }
    if (p->complete == p->total)
        p->flags |= window ? service_window_grade(p) : service_grade(p);
    const size_t bytes = offsetof(struct service_report, rows) + p->total * sizeof(struct service_row);
    data_cache_hit_writeback(p, bytes);
    accu_probe_capture(ACCU_DCACHE_ZERO_BANK, p, bytes);
    accu_exact_scored(result, p->flags, SERVICE_BAD_PATTERN);
}
