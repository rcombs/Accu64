#include "cop1_mixed_result_layout.h"
#include "cpu/count_phase.h"
#include "probe_capture.h"
#include "probe_devices.h"
#include "rdram_fixtures.h"
#include "refresh.h"
#include "scratch_code.h"

#include <rdk.h>

enum { ID = 1578, MAGIC = 0x434d5231, VISITS = 2, HALVES = 2, LENGTHS = 2 };
enum { INDEPENDENT, IMMEDIATE, SPACED, MODES };
enum { NONE, USE_FS, USE_FT, STORE, TO_GPR, BANK, BRANCH_T, BRANCH_F, DOUBLE = 0x10 };
enum { BAD_SETUP = 1, BAD_TAG = 2, BAD_DATA = 4, BAD_PHASE = 8 };
enum { FCSR_CONDITION = 0x800000, FCSR_INEXACT = 0x1004 };

#define FP(fmt, fn, fd, fs, ft) (0x44000000u | ((fmt) << 21) | ((ft) << 16) | ((fs) << 11) | ((fd) << 6) | (fn))
#define ALU_S(fn) FP(16, fn, 4, 8, 10)
#define ALU_D(fn) FP(17, fn, 4, 8, 10)
#define UNARY_S(fn) FP(16, fn, 4, 8, 0)
#define UNARY_D(fn) FP(17, fn, 4, 8, 0)
#define ADD_FS FP(16, 0, 6, 4, 14)
#define ADD_FT FP(16, 0, 6, 14, 4)
#define MUL_FS FP(16, 2, 6, 4, 14)
#define MUL_FT FP(16, 2, 6, 14, 4)
#define MOV_FROM_S FP(16, 6, 6, 4, 0)
#define MOV_FROM_D FP(17, 6, 6, 4, 0)
#define D(hex) UINT64_C(0x##hex##000000000000)
#define POISON UINT64_C(0x401d00003f012345)
#define GUARD UINT64_C(0xa57be02916f0c43d)

struct vector {
    char name[24];
    uint32_t producer, consumer, kind, fcsr;
    int32_t producer_clocks, consumer_clocks, interlock, reserved;
    uint64_t input[4], output;
};
#define V(name, p, c, kind, rate, use, interlock, fcsr, a, b, ref, other, out) \
    {name, p, c, kind, fcsr, rate, use, interlock, 0, {a, b, ref, other}, out}
#define CVTW(name, input, integer, flags) \
    V(name, UNARY_S(36), 0x440f2000u, TO_GPR, 5, 1, 1, flags, input, 0, integer, 0, integer)
#define CVTS(name, input, output, rate) \
    V(name, FP(20, 32, 4, 8, 0), MOV_FROM_S, USE_FS, rate, 1, 1, 0, input, 0, output, 0, output)
#define SQRT(name, format, input, output, rate, kind) \
    V(name, UNARY_##format(4), MOV_FROM_##format, kind, rate, 1, 1, 0, input, 0, output, 0, output)
#define SUB(name, format, a, b, output, rate, kind) \
    V(name, ALU_##format(1), MOV_FROM_##format, kind, rate, 1, 1, 0, a, b, output, 0, output)
static const struct vector vectors[] = {
    V("empty", 0, 0, NONE, 1, 1, 0, 0, 0, 0, 0, 0, POISON),
    V("add.s-mul.s-fs", ALU_S(0), MUL_FS, USE_FS, 3, 5, 1, 0,
      0x3fa00000, 0x3fc00000, 0x40300000, 0x3fc00000, 0x40840000),
    V("add.s-mul.s-ft", ALU_S(0), MUL_FT, USE_FT, 3, 5, 1, 0,
      0x3fa00000, 0x3fc00000, 0x40300000, 0x3fc00000, 0x40840000),
    V("mul.s-add.s-fs", ALU_S(2), ADD_FS, USE_FS, 5, 3, 1, 0,
      0x3fa00000, 0x3fc00000, 0x3ff00000, 0x3fc00000, 0x40580000),
    V("mul.s-add.s-ft", ALU_S(2), ADD_FT, USE_FT, 5, 3, 1, 0,
      0x3fa00000, 0x3fc00000, 0x3ff00000, 0x3fc00000, 0x40580000),
    V("sub.d-sdc1-ft", ALU_D(1), 0xf4840000u | CMR_STORE, STORE | DOUBLE, 3, 1, 1, 0,
      D(400c), D(3ff4), D(4002), 0, D(4002)),
    V("mov.s-add.s", UNARY_S(6), ADD_FS, USE_FS, 1, 3, 1, 0,
      0x3fa00000, 0, 0x3fa00000, 0x3fc00000, 0x40300000),
    V("add.s-gpr4", ALU_S(0), 0x00807821u, BANK, 3, 1, 0, 0,
      0x3fa00000, 0x3fc00000, 0x40300000, 0, CMR_LIVE),
    V("c.eq.s-bc1t", ALU_S(50), 0x45010002u, BRANCH_T, 1, 1, 0, FCSR_CONDITION,
      0x3fa00000, 0x3fa00000, 0, 0, POISON),
    V("c.eq.s-bc1f", ALU_S(50), 0x45000002u, BRANCH_F, 1, 1, 0, 0,
      0x3fa00000, 0x3fc00000, 0, 0, POISON),
    CVTW("cvt.w.s-mfc1-+0", 0, 0, 0),
    CVTW("cvt.w.s-mfc1--0", 0x80000000u, 0, 0),
    CVTW("cvt.w.s-mfc1-1", 0x3f800000, 1, 0),
    CVTW("cvt.w.s-mfc1-12345", 0x4640e400, 12345, 0),
    CVTW("cvt.w.s-mfc1-37.625", 0x42168000, 38, FCSR_INEXACT),
    CVTS("cvt.s.w-mov.s-0", 0, 0, 2),
    CVTS("cvt.s.w-mov.s-1", 1, 0x3f800000, 5),
    CVTS("cvt.s.w-mov.s-12345", 12345, 0x4640e400, 5),
    SQRT("sqrt.s-2.25", S, 0x40100000, 0x3fc00000, 29, USE_FS),
    SQRT("sqrt.s-+0", S, 0, 0, 2, USE_FS),
    SQRT("sqrt.s--0", S, 0x80000000u, 0x80000000u, 2, USE_FS),
    SQRT("sqrt.d-2.25", D, D(4002), D(3ff8), 58, USE_FS | DOUBLE),
    SQRT("sqrt.d-+0", D, 0, 0, 2, USE_FS | DOUBLE),
    SQRT("sqrt.d--0", D, D(8000), D(8000), 2, USE_FS | DOUBLE),
    SUB("sub.s-zero-ft", S, 0x3fc00000, 0, 0x3fc00000, 2, USE_FS),
    SUB("sub.s-zero-fs", S, 0, 0x3fc00000, 0xbfc00000u, 2, USE_FS),
    SUB("sub.s-cancel", S, 0x3fc00000, 0x3fc00000, 0, 3, USE_FS),
    SUB("sub.d-zero-ft", D, D(3ff8), 0, D(3ff8), 2, USE_FS | DOUBLE),
    SUB("sub.d-zero-fs", D, 0, D(3ff8), D(bff8), 2, USE_FS | DOUBLE),
    SUB("sub.d-cancel", D, D(3ff8), D(3ff8), 0, 3, USE_FS | DOUBLE),
};
#undef SUB
#undef SQRT
#undef CVTS
#undef CVTW
#undef V

enum { CASES = sizeof vectors / sizeof *vectors, CELLS = CASES * MODES * LENGTHS * HALVES, ROWS = VISITS * CELLS };
struct live {
    uint64_t guard, store, guard_after, pad, input[4], output[6];
    uint32_t stamps[6], drain, fcsr, gpr, delay, fall;
    uint32_t i_pre[CMR_I_LINES], i_post[CMR_I_LINES], d_pre, d_post, repeats, initial_fcsr, padding;
};
struct row {
    uint32_t visit, test, mode, half, repeats, clocks, flags, pad;
    struct live live;
};
struct packet {
    uint32_t magic, version, cases, stride, expected, complete, flags, elapsed;
    uint32_t code, body, scratch, fcsr, vi_control, vi_h, vi_v, busy;
    struct vector vectors[CASES];
    struct row rows[ROWS];
};
#define LIVE (*(struct live *)ACCU_SCRATCH(cop1_zero_live))
#define PACKET (*(struct packet *)ACCU_SCRATCH(probe_packet))
ACCU_SCRATCH_BEFORE(cop1_zero_code, cop1_zero_live);
_Static_assert(CMR_CODE == ACCU_SCRATCH_BASE + ACCU_cop1_zero_code_OFFSET &&
               CMR_LIVE == ACCU_SCRATCH_BASE + ACCU_cop1_zero_live_OFFSET &&
               (CMR_CODE & 31) == 0 && CMR_CODE_BYTES <= ACCU_cop1_zero_code_BYTES &&
               (CMR_LIVE & 15) == 0 && CMR_LIVE_BYTES <= ACCU_cop1_zero_live_BYTES &&
               CMR_CLOSE_OFF + 9 * 4 <= CMR_FIRST_LINE + 32 * CMR_I_LINES &&
               offsetof(struct live, input) == CMR_INPUTS && offsetof(struct live, output) == CMR_OUTPUTS &&
               offsetof(struct live, stamps) == CMR_STAMPS && offsetof(struct live, i_pre) == CMR_IPRE &&
               offsetof(struct live, initial_fcsr) == CMR_INITIAL && sizeof(struct live) == CMR_LIVE_BYTES &&
               sizeof(struct vector) == 96 && sizeof(struct row) == 248 &&
               offsetof(struct packet, vectors) == 64 && sizeof PACKET <= ACCU_probe_packet_BYTES,
               "COP1 result interlock scratch and wire layout");

extern const uint32_t cmr_image[];
static volatile const uint32_t *const vi = (void *)0xa4400000u;

static bool branch(const struct vector *test)
{
    return test->kind == BRANCH_T || test->kind == BRANCH_F;
}

static void install_pair(const struct vector *test, unsigned mode)
{
    uint32_t slots[5] = {0};
    if (branch(test)) {
        if (mode != INDEPENDENT)
            slots[mode == IMMEDIATE ? 1 : 0] = test->producer & ~(31u << 6); /* Compare has no fd. */
        slots[2] = test->consumer;
        slots[3] = 0x24420001u; /* ADDIU v0,v0,1 in the delay slot. */
        slots[4] = 0x24630001u; /* ADDIU v1,v1,1 on fall-through only. */
    } else {
        slots[0] = test->producer;
        uint32_t consumer = test->consumer;
        if (mode == INDEPENDENT) {
            switch (test->kind & ~DOUBLE) {
            case USE_FS: consumer ^= (4u ^ 12u) << 11; break;
            case USE_FT: case STORE: consumer ^= (4u ^ 12u) << 16; break;
            case TO_GPR: consumer ^= (4u ^ 12u) << 11; break;
            case BANK: consumer ^= (4u ^ 5u) << 21; break;
            }
        }
        slots[mode == SPACED ? 2 : 1] = consumer;
    }

    uint32_t *const body = (void *)(CMR_CODE + CMR_BODY_OFF);
    volatile uint32_t *const out = UncachedAddr(body);
    for (unsigned i = 0; i < sizeof slots / sizeof *slots; ++i)
        out[i] = slots[i];
    __asm__ volatile("sync" ::: "memory");
    inst_cache_hit_invalidate(body, 32);
}

static bool tag_is(uint32_t tag, uintptr_t address, uint32_t state)
{
    return (tag & 0x0fffffc0) == (((address & 0x1ffff000) >> 4) | state);
}

static bool fp_is(uint64_t observed, uint64_t expected, bool wide)
{
    return wide ? observed == expected : (uint32_t)observed == (uint32_t)expected;
}

static uint32_t inspect(struct row *r, const struct vector *test)
{
    const struct live *const s = &r->live;
    const bool wide = test->kind & DOUBLE;
    const unsigned kind = test->kind & ~DOUBLE;
    const uint64_t producer = test->producer && !branch(test) ? test->input[2] : POISON;
    const uint64_t consumer = kind == USE_FS || kind == USE_FT ? test->output : POISON;
    const uint32_t integer = kind == BANK || kind == TO_GPR ? test->output : CMR_POISON_LO;
    const uint32_t branches = branch(test) ? r->repeats : 0;

    uint32_t error = 0;
    for (unsigned i = 0; i < CMR_I_LINES; ++i) {
        const uintptr_t address = CMR_CODE + CMR_FIRST_LINE + i * 32;
        if (!tag_is(s->i_pre[i], address, 0x80) || !tag_is(s->i_post[i], address, 0x80))
            error |= BAD_TAG;
    }
    if (!tag_is(s->d_pre, CMR_LIVE + CMR_STORE, 0xc0) ||
        !tag_is(s->d_post, CMR_LIVE + CMR_STORE, 0xc0))
        error |= BAD_TAG;

    if (s->guard != GUARD || s->guard_after != ~GUARD || s->gpr != integer ||
        s->delay != branches || s->fall || s->fcsr != test->fcsr ||
        s->store != (kind == STORE ? test->output : POISON) ||
        !fp_is(s->output[0], producer, wide) || !fp_is(s->output[1], consumer, wide) ||
        memcmp(s->output + 2, test->input, sizeof test->input))
        error |= BAD_DATA;
    if (!accu_count_phase_cycles(s->stamps, &r->clocks) ||
        s->stamps[1] - s->stamps[0] != 1 + r->half || s->drain - s->stamps[5] > 32)
        error |= BAD_PHASE;
    return error;
}

static void restore(void)
{
    C0_WRITE_STATUS((C0_STATUS() | 0x24000000u) & ~1u);
    __asm__ volatile("ctc1 %0,$31\n\tnop\n\tnop\n\tnop" :: "r"(PACKET.fcsr) : "memory");
    accu_probe_restore_video();
}

static void capture(struct accu_result *result)
{
    (void)result;
    PACKET.elapsed = TICKS_READ() - PACKET.elapsed;
    accu_probe_capture(ID, &PACKET, offsetof(struct packet, rows) + PACKET.complete * sizeof(struct row));
}

static unsigned position(unsigned test, unsigned mode, unsigned density, unsigned half)
{
    return ((test * MODES + mode) * LENGTHS + density) * HALVES + half;
}

static void measure(struct row *r, unsigned visit, unsigned cell)
{
    r->test = cell / (MODES * LENGTHS * HALVES);
    r->mode = cell / (LENGTHS * HALVES) % MODES;
    const unsigned density = cell / HALVES % LENGTHS;
    r->half = cell % HALVES;
    r->visit = visit;
    r->repeats = density ? CMR_REPEATS : 1;
    r->clocks = r->pad = 0;

    const struct vector *const test = &vectors[r->test];
    if (cell % (HALVES * LENGTHS) == (visit ? HALVES * LENGTHS - 1 : 0))
        install_pair(test, r->mode);
    LIVE.guard = GUARD;
    LIVE.guard_after = ~GUARD;
    LIVE.pad = 0;
    LIVE.padding = 0;
    memcpy(LIVE.input, test->input, sizeof test->input);
    LIVE.repeats = r->repeats;
    LIVE.initial_fcsr = branch(test) ? (test->fcsr ^ (r->mode == INDEPENDENT ? 0 : FCSR_CONDITION)) : 0;
    ((void (*)(struct live *, unsigned, unsigned, unsigned))CMR_CODE)(&LIVE, 0, 0, r->half);
    r->live = LIVE;
    r->flags = inspect(r, test);
}

/* Vary where the consumer reads the result. Compare with the matched independent
 * path to separate an operand interlock from the cost of issuing the
 * instructions. */
static void score(struct accu_result *result)
{
    for (unsigned visit = 0; visit < VISITS; ++visit) {
        const struct row *const rows = &PACKET.rows[visit * CELLS];
        for (unsigned i = 0; i < CELLS; ++i) {
            const struct row *const r = &rows[i];
            const struct vector *const test = &vectors[r->test];
            const unsigned index = position(r->test, INDEPENDENT, r->repeats == CMR_REPEATS, r->half);
            const struct row *const control = &rows[visit ? CELLS - 1 - index : index];
            const int32_t delta = (int32_t)r->clocks - (int32_t)control->clocks;
            const int32_t interlock = r->mode == IMMEDIATE ? test->interlock : 0;
            /* U10504EJ7V0UM00 §7.5.6, Figure 7-9 and Tables 7-13/14.
             * Count includes two opening clocks and all issued slots.
             * Each multicycle op occupies its issue slot for its full rate.
             * Hardware resolves the transfer, MOV.S, FCC and conversion
             * shortcut boundaries recorded in vectors. Every BC1 is taken
             * and retires the delay slot, omitting the fall-through witness. */
            const int32_t extra = interlock * (int32_t)r->repeats;
            const int32_t expected = 2 + (int32_t)r->repeats *
                (CMR_SLOTS - 2 - branch(test) + test->producer_clocks + test->consumer_clocks) + extra;
            accu_timing_check(result, r->clocks, expected, expected);
            accu_timing_check(result, delta, extra, extra);
        }
    }
}

static void test(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    const uint32_t start = TICKS_READ();
    memset(&PACKET, 0, offsetof(struct packet, vectors));
    PACKET.magic = MAGIC;
    PACKET.version = 1;
    PACKET.cases = CASES;
    PACKET.stride = sizeof(struct row);
    PACKET.expected = ROWS;
    PACKET.elapsed = start;
    PACKET.code = CMR_CODE;
    PACKET.body = CMR_CODE + CMR_BODY_OFF;
    PACKET.scratch = CMR_LIVE;

    memcpy(PACKET.vectors, vectors, sizeof vectors);
    C0_WRITE_STATUS((C0_STATUS() | 0x24000000u) & ~1u);
    __asm__ volatile("cfc1 %0,$31\n\tnop\n\tnop" : "=r"(PACKET.fcsr));
    accu_probe_save_video();
    accu_on_cleanup(restore);
    accu_after_cleanup(capture);
    const bool quiet = accu_probe_quiet_ntsc_video();
    PACKET.vi_control = vi[0];
    PACKET.vi_h = vi[9];
    PACKET.vi_v = vi[10];
    PACKET.busy = accu_refresh_devices_busy();

    if (!quiet || PACKET.vi_control || PACKET.vi_h || PACKET.vi_v != 0x03ff0000 || PACKET.busy) {
        PACKET.flags = BAD_SETUP;
    } else {
        accu_install_code((void *)CMR_CODE, cmr_image, CMR_CODE_BYTES);
        for (unsigned visit = 0; visit < VISITS; ++visit) {
            for (unsigned i = 0; i < CELLS; ++i) {
                struct row *const r = &PACKET.rows[PACKET.complete++];
                measure(r, visit, visit ? CELLS - 1 - i : i);
                PACKET.flags |= r->flags;
            }
        }
    }

    accu_exact(result, PACKET.flags, 0);
    if (!PACKET.flags)
        score(result);
}

ACCU_TEST_TABLE(accu_cop1_mixed_result_tests) = {
    {ID, "cpu.cop1-mixed-result-interlocks (CPU clocks)", test, .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI},
    {0},
};
