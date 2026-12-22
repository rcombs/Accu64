#include "probe_capture.h"
#include "probe_devices.h"
#include "rdp/rdp_vi.h"
#include "rdram_fixtures.h"
#include "refresh.h"
#include "refresh_hw.h"
#include "ri_vi_blank_layout.h"
#include "scratch_code.h"
#include "test_policy.h"

#include <stddef.h>

enum {
    ID = 2493, MAGIC = 0x52564231, BANK = 0x10000, ENABLE = 0x20000,
    EARLY = 360, MIDDLE = 1460, LATE = 2560,
    REENABLE = 4 * RVB_PERIOD + MIDDLE,
    ENABLE_EARLY = 4 * RVB_PERIOD + 540, ENABLE_LATE = 4 * RVB_PERIOD + 2340,
    BAD_SETUP = 1, BAD_TRACE = 2, BAD_SAMPLE = 4, BAD_GATE = 8, BAD_READBACK = 16,
    BAD_CADENCE = 32,
    V_EMPTY = 0x03ff0000, H_SYNC = 3093, V_SYNC = 525,
    LEAP = H_SYNC << 16 | H_SYNC, LONG_LEAP = (H_SYNC + 128) << 16 | (H_SYNC + 128),
};

struct bracket { uint32_t kind, value, lo, hi; };

struct visit {
    uint32_t start, anchor, blank_gate, enable_gate, blank_control, used, stage;
    struct bracket events[RVB_MAX_EVENTS];
    uint32_t readback, errors, blank_echo, enable_echo, leap;
};

struct packet {
    uint32_t magic, version, profile, count, errors, elapsed;
    uint32_t initial_ri, final_ri, control, h_start, v_start, h_sync, v_sync, leap, code;
    struct visit rows[];
};

struct phase { uint16_t blank, enable, anchor; bool change; };
static const struct phase phases[] = {
    {EARLY, REENABLE, 192, true}, {MIDDLE, REENABLE, 192, false},
    {MIDDLE, REENABLE, 192, true}, {LATE, REENABLE, 192, true},
};
static const struct phase edges[] = {
    {MIDDLE, ENABLE_EARLY, 192, true}, {MIDDLE, ENABLE_LATE, 192, true},
    {MIDDLE, REENABLE, 520, false}, {MIDDLE, REENABLE, 520, true},
};
enum { WRAP_VISITS = 2 };
#define ARRAY_COUNT(array) (sizeof(array) / sizeof *(array))
#define CODE ACCU_SCRATCH(grant_release_code)
#define CAPTURE ((struct packet *)ACCU_SCRATCH(probe_packet))
extern const uint32_t rvb_sampler[];

_Static_assert(offsetof(struct visit, events) == RVB_EVENTS &&
               offsetof(struct visit, stage) == RVB_STAGE &&
               offsetof(struct visit, blank_echo) == RVB_BLANK_ECHO &&
               offsetof(struct visit, enable_echo) == RVB_ENABLE_ECHO &&
               sizeof(struct visit) == 816 && offsetof(struct packet, rows) == 60,
               "RVB1 capture layout");
_Static_assert(RVB_CODE_BYTES <= ACCU_grant_release_code_BYTES &&
               !(ACCU_grant_release_code_OFFSET & 31) &&
               sizeof(struct packet) + (2 * ARRAY_COUNT(phases) + ARRAY_COUNT(edges) + WRAP_VISITS) *
                   sizeof(struct visit) <= ACCU_probe_packet_BYTES, "RVB1 scratch placement");

/* Follow bank phase across blanking. Blanking removes display activity but does
 * not by itself establish a particular refresh phase. */
static uint32_t grade(const volatile struct visit *v, uint32_t initial)
{
    if (v->stage != 3 || v->used < 2 || v->used >= RVB_MAX_EVENTS)
        return BAD_TRACE;
    uint32_t errors = 0, bank = initial, beam = 0, anchor = 0;
    unsigned blanks = 0, enables = 0, before = 0, during = 0, after = 0;
    bool anchored = false;
    struct bracket prior = {0}, resumed = {0};
    for (unsigned i = 0; i < v->used; ++i) {
        const struct bracket b = v->events[i];

        if (!((uint32_t)(b.hi - b.lo) > 0 && b.hi - b.lo <= 256))
            errors |= BAD_TRACE;
        switch (b.kind) {
        case RVB_VI_INITIAL:
            if (i || (b.value & 0x3fe) != v->start)
                errors |= BAD_TRACE;
            beam = b.value;
            break;
        case RVB_RI_INITIAL:
            if (i != 1 || ((b.value ^ initial) & ~(uint32_t)BANK))
                errors |= BAD_SAMPLE;
            bank = b.value;
            break;
        case RVB_RI_EDGE:
            if ((bank ^ b.value) != BANK)
                errors |= BAD_SAMPLE;
            bank = b.value;
            if (v->leap == LEAP && prior.kind) {
                if (!v->blank_control && enables && !after) {
                    if ((int32_t)(b.lo - resumed.hi) > 128 || (int32_t)(b.hi - resumed.lo) < 0)
                        errors |= BAD_CADENCE;
                } else if (b.lo - prior.hi > RVB_PERIOD + 2 || b.hi - prior.lo < RVB_PERIOD - 2) {
                    errors |= BAD_CADENCE;
                }
            }
            prior = b;
            if (enables)
                ++after;
            else if (blanks)
                ++during;
            else
                ++before;
            break;
        case RVB_VI_EDGE:
            if (!anchored && (b.value & 0x3fe) == v->anchor) {
                if ((beam & 0x3fe) != v->anchor - 2)
                    errors |= BAD_TRACE;
                anchored = true;
                anchor = b.hi;
            }
            beam = b.value;
            break;
        case RVB_BLANK_STORE:
            ++blanks;
            if (!anchored || b.value != v->blank_control || b.lo - anchor - v->blank_gate > 256)
                errors |= BAD_GATE;
            break;
        case RVB_ENABLE_STORE:
            ++enables;
            resumed = b;
            if (blanks != 1 || b.value != RVB_ACTIVE || b.lo - anchor - v->enable_gate > 256)
                errors |= BAD_GATE;
            break;
        default:
            errors |= BAD_TRACE;
        }
    }
    /* The nine-line capture allows room for an edge at either store
       and for the half-line around field rollover. No starting parity
       or exact phase is assumed by these progress checks. */
    if (blanks != 1 || enables != 1 || before < 2 || during < 2 || after < 2)
        errors |= BAD_TRACE;
    if (v->blank_echo != v->blank_control || v->enable_echo != RVB_ACTIVE || v->readback != RVB_ACTIVE)
        errors |= BAD_READBACK;
    return errors;
}

static void visit(volatile struct packet *p, struct phase phase, uint32_t leap)
{
    volatile struct visit *const v = &p->rows[p->count++];
    v->start = phase.anchor - 8;
    v->anchor = phase.anchor;
    v->blank_gate = phase.blank;
    v->enable_gate = phase.enable;
    v->leap = leap;
    v->blank_control = phase.change ? 0 : RVB_ACTIVE;
    ((void (*)(volatile struct visit *, void *))CODE)(v, CODE);
    v->readback = refresh_read(0xa4400000);
    v->errors = grade(v, p->initial_ri);
    p->errors |= v->errors;
}

static void ri_vi_blank(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (accu_refresh_devices_busy()) {
        accu_exact(result, BAD_SETUP, 0);
        return;
    }
    accu_probe_save_video();
    accu_on_cleanup(accu_probe_restore_video);

    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    const uint32_t start = TICKS_READ();
    const unsigned profile = accu_test_argument();
    const unsigned count = ARRAY_COUNT(phases) * (profile ? 2 : 1) +
                           (profile ? ARRAY_COUNT(edges) + WRAP_VISITS : 0);
    accu_probe_clear_buffers(CAPTURE, sizeof(*CAPTURE) + count * sizeof(struct visit));
    volatile struct packet *const p = UncachedAddr(CAPTURE);
    p->magic = MAGIC;
    p->version = 2;
    p->profile = profile;
    p->code = (uintptr_t)CODE;
    p->initial_ri = refresh_read(0xa4700010);

    volatile uint32_t *const vi = (void *)0xa4400000u;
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

    if (!(p->initial_ri & ENABLE) || !accu_vi_start_scanout(RVB_ACTIVE, 0, V_EMPTY)) {
        p->errors = BAD_SETUP;
        goto finished;
    }
    p->control = vi[0];
    p->h_start = vi[9];
    p->v_start = vi[10];
    p->h_sync = vi[7];
    p->v_sync = vi[6];
    p->leap = vi[8];

    accu_install_code(CODE, rvb_sampler, RVB_CODE_BYTES);
    for (unsigned i = 0; i < ARRAY_COUNT(phases); ++i)
        visit(p, phases[i], LEAP);
    if (profile) {
        for (unsigned i = 0; i < ARRAY_COUNT(phases); ++i)
            visit(p, phases[ARRAY_COUNT(phases) - 1 - i], LEAP);
        for (unsigned i = 0; i < ARRAY_COUNT(edges); ++i)
            visit(p, edges[i], LEAP);
        refresh_write(0xa4400020, LONG_LEAP);

        for (unsigned i = ARRAY_COUNT(edges) - WRAP_VISITS; i < ARRAY_COUNT(edges); ++i)
            visit(p, edges[i], LONG_LEAP);
        if (vi[8] != LONG_LEAP)
            p->errors |= BAD_READBACK;
        refresh_write(0xa4400020, LEAP);
    }
    if (p->control != RVB_ACTIVE || vi[0] != p->control || p->h_start || vi[9] ||
            p->v_start != V_EMPTY || vi[10] != p->v_start ||
            p->h_sync != H_SYNC || vi[7] != p->h_sync || p->v_sync != V_SYNC || vi[6] != p->v_sync ||
            p->leap != LEAP || vi[8] != p->leap || accu_refresh_devices_busy())
        p->errors |= BAD_READBACK;
finished:
    p->final_ri = refresh_read(0xa4700010);

    if ((p->final_ri ^ p->initial_ri) & ~(uint32_t)BANK)
        p->errors |= BAD_SETUP;
    p->elapsed = TICKS_READ() - start;
    accu_probe_capture(ID, (const void *)p, sizeof(*p) + p->count * sizeof(struct visit));
    accu_exact(result, p->errors, 0);
}

static const struct accu_parameter_range ranges[] = {{1, 1, 1, "Repeated phase sweep, re-enable cuts and field rollover"}};
static const struct accu_parameters parameters = {.ranges = ranges, .range_count = ARRAY_COUNT(ranges)};
const struct accu_test_meta accu_meta_2493 = {.parameters = &parameters};

ACCU_TEST_TABLE(accu_ri_vi_blank_tests) = {
    {ID, "ri.bank-phase-through-vi-blank", ri_vi_blank,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_2493},
    {0},
};
