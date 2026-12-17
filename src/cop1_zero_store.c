#include "cop1_zero_store_layout.h"
#include "cop1_pack.h"
#include "count_phase.h"
#include "probe_capture.h"
#include "probe_devices.h"
#include "rdram_fixtures.h"
#include "refresh.h"
#include "scratch_code.h"

#include <libdragon.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

enum { ID = 775, MAGIC = 0x5a535531, VISITS = 2, HALVES = 2, MODES = 4 };
enum { DENSE, IMMEDIATE, INDEPENDENT, SPACED };
enum { EMPTY, STORE_ONLY, MULTIPLY, ADD };
enum { NORMAL_MUL = 2, NORMAL_ADD = 24 };
enum {
    TRAIN_OPS = ZSU_REPEATS * ZSU_LANES,
    EMPTY_CLOCKS = ZSU_REPEATS * (4 * ZSU_LANES + 3) + 4,
};
enum { BAD_SETUP = 1, BAD_TAG = 2, BAD_DATA = 4, BAD_PHASE = 8, BAD_CODE = 16 };

#define POS_ZERO 0x00000000u
#define NEG_ZERO 0x80000000u
#define POS_ONE  0x3f800000u
#define NEG_ONE  0xbf800000u
#define ONE_HALF 0x3fc00000u
#define TWO_HALF 0x40200000u
#define PRODUCT  0x40700000u
#define SUM      0x40800000u

struct operands { uint32_t op, lhs, rhs, expected; };
#define BOTH(op, left, right, expected) {op, left, right, expected}, {op, right, left, expected}
static const struct operands inputs[] = {
    {EMPTY, ONE_HALF, TWO_HALF, PRODUCT},
    {STORE_ONLY, ONE_HALF, TWO_HALF, PRODUCT},
    [NORMAL_MUL] = {MULTIPLY, ONE_HALF, TWO_HALF, PRODUCT},
    {MULTIPLY, TWO_HALF, ONE_HALF, PRODUCT},
    BOTH(MULTIPLY, POS_ONE, TWO_HALF, TWO_HALF),
    BOTH(MULTIPLY, NEG_ONE, TWO_HALF, 0xc0200000u),
    BOTH(MULTIPLY, POS_ZERO, TWO_HALF, POS_ZERO),
    BOTH(MULTIPLY, NEG_ZERO, TWO_HALF, NEG_ZERO),
    {MULTIPLY, POS_ZERO, POS_ZERO, POS_ZERO},
    BOTH(MULTIPLY, POS_ZERO, NEG_ZERO, NEG_ZERO),
    {MULTIPLY, NEG_ZERO, NEG_ZERO, POS_ZERO},
    BOTH(MULTIPLY, POS_ZERO, POS_ONE, POS_ZERO),
    BOTH(MULTIPLY, POS_ZERO, NEG_ONE, NEG_ZERO),
    BOTH(MULTIPLY, NEG_ZERO, POS_ONE, NEG_ZERO),
    BOTH(MULTIPLY, NEG_ZERO, NEG_ONE, POS_ZERO),
    [NORMAL_ADD] = {ADD, ONE_HALF, TWO_HALF, SUM},
    {ADD, TWO_HALF, ONE_HALF, SUM},
    BOTH(ADD, POS_ZERO, TWO_HALF, TWO_HALF),
    BOTH(ADD, NEG_ZERO, TWO_HALF, TWO_HALF),
    {ADD, POS_ZERO, POS_ZERO, POS_ZERO},
    BOTH(ADD, POS_ZERO, NEG_ZERO, POS_ZERO),
    {ADD, NEG_ZERO, NEG_ZERO, NEG_ZERO},
};
#undef BOTH

enum { CASES = sizeof inputs / sizeof *inputs, ARMS = 2 + MODES * (CASES - 2), ROWS = VISITS * HALVES * ARMS };
enum { GUARD_WORD = 0x6d812be4 };

struct live {
    uint32_t lead[4], output[ZSU_LANES], tail[4], expected, stamps[6], drain, fcsr;
    uint32_t result[ZSU_LANES], source[2], i_pre[ZSU_I_LINES], i_post[ZSU_I_LINES];
    uint32_t d_pre[2], d_post[2], padding[3];
};

struct row {
    uint32_t visit, half, operand, mode, errors, cycles;
    struct live sample;
};

struct packet {
    uint32_t magic, version, expected, completed, stride, errors, cases, arms, repeats;
    uint32_t code, open, body, close, live, vi_control, vi_h, vi_v, busy;
    uint32_t initial_fcsr, body_count;
    struct operands operands[CASES];
    struct row rows[ROWS];
};

#define LIVE (*(struct live *)ACCU_SCRATCH(cop1_zero_live))
#define PACKET (*(struct packet *)ACCU_SCRATCH(probe_packet))

extern const uint32_t accu_zsu_image[], accu_zsu_open[], accu_zsu_body[], accu_zsu_close[], accu_zsu_end[];
static volatile const uint32_t *const vi = (void *)0xa4400000u;

ACCU_SCRATCH_CHECK(cop1_zero_code, ZSU_CODE_BYTES, 32);
ACCU_SCRATCH_CHECK(cop1_zero_live, ZSU_LIVE_BYTES, 16);
ACCU_SCRATCH_BEFORE(cop1_zero_code, cop1_zero_live);
_Static_assert(ZSU_CODE == ACCU_SCRATCH_BASE + ACCU_cop1_zero_code_OFFSET &&
               ZSU_LIVE == ACCU_SCRATCH_BASE + ACCU_cop1_zero_live_OFFSET &&
               ZSU_CLOSE_OFF + 7 * 4 <= ZSU_FIRST_I_OFF + 32 * ZSU_I_LINES &&
               sizeof(struct live) == ZSU_LIVE_BYTES && offsetof(struct live, stamps) == ZSU_STAMPS &&
               offsetof(struct live, result) == ZSU_RESULT && offsetof(struct live, d_post) == ZSU_DPOST &&
               sizeof(struct row) == 264 && offsetof(struct packet, operands) == 80 &&
               sizeof PACKET + 64 <= ACCU_probe_packet_BYTES, "Fixed COP1 timing and packet placement");

static void restore(void)
{
    C0_WRITE_STATUS((C0_STATUS() | 0x24000000u) & ~1u);
    const uint32_t fcsr = PACKET.initial_fcsr;
    __asm__ volatile("ctc1 %0,$31; nop; nop; nop" :: "r"(fcsr) : "memory");
    accu_probe_restore_video();
}

static void capture_after_cleanup(struct accu_result *result)
{
    (void)result;
    struct packet *const p = &PACKET;
    p->body_count = TICKS_READ() - p->body_count;
    accu_probe_capture(ID, p, offsetof(struct packet, rows) + p->completed * sizeof(struct row));
}

static void install(uint32_t image[ZSU_CODE_BYTES / 4], const struct operands *op, unsigned mode)
{
    memcpy(image, accu_zsu_image, ZSU_CODE_BYTES);
    uint32_t *const body = image + ZSU_BODY_OFF / 4;
    for (unsigned lane = 0; lane < ZSU_LANES; ++lane) {
        const unsigned dest = lane + 4;
        const unsigned arithmetic_slot = mode == DENSE ? lane : 4 * lane;
        if (op->op >= MULTIPLY)
            body[arithmetic_slot] = 0x46020000u | (dest << 6) | (op->op == MULTIPLY ? 2 : 0);
        if (mode != DENSE) {
            const unsigned reg = mode == INDEPENDENT ? 12 : dest;
            const unsigned slot = 4 * lane + (mode == SPACED ? 3 : 1);
            body[slot] = 0xe4800000u | (reg << 16) | (ZSU_OUT + 4 * lane);
        }
    }
    accu_install_code((void *)ZSU_CODE, image, ZSU_CODE_BYTES);
}

static bool tag_matches(uint32_t tag, uintptr_t address, uint32_t state)
{
    return (tag & 0x0fffffc0) == (((address & 0x1ffff000) >> 4) | state);
}

static unsigned inspect(struct row *r, const struct operands *op)
{
    const struct live *const s = &r->sample;
    unsigned errors = 0;
    for (unsigned i = 0; i < ZSU_I_LINES; ++i) {
        const uintptr_t address = ZSU_CODE + ZSU_FIRST_I_OFF + 32 * i;
        if (!tag_matches(s->i_pre[i], address, 0x80) || !tag_matches(s->i_post[i], address, 0x80))
            errors |= BAD_TAG;
    }
    for (unsigned i = 0; i < 2; ++i) {
        const uintptr_t address = ZSU_LIVE + ZSU_OUT + 16 * i;
        if (!tag_matches(s->d_pre[i], address, 0xc0) || !tag_matches(s->d_post[i], address, 0xc0))
            errors |= BAD_TAG;
    }
    const uint32_t expected_result = op->op >= MULTIPLY ? op->expected : ZSU_POISON;
    const uint32_t expected_output = r->mode == DENSE ? ZSU_STORE_SEED : op->expected;
    for (unsigned i = 0; i < ZSU_LANES; ++i)
        if (s->result[i] != expected_result || s->output[i] != expected_output)
            errors |= BAD_DATA;
    for (unsigned i = 0; i < 4; ++i)
        if (s->lead[i] != (GUARD_WORD ^ i) || s->tail[i] != ~(GUARD_WORD ^ i))
            errors |= BAD_DATA;
    if (s->source[0] != op->lhs || s->source[1] != op->rhs || s->expected != op->expected || s->fcsr)
        errors |= BAD_DATA;
    if (!accu_count_phase_cycles(s->stamps, &r->cycles) ||
        s->stamps[1] - s->stamps[0] != 1 + r->half || s->drain - s->stamps[5] > 1024)
        errors |= BAD_PHASE;
    return errors;
}

static void measure(struct row *r, unsigned visit, unsigned slot, uint32_t image[ZSU_CODE_BYTES / 4])
{
    const unsigned cell = slot / HALVES;
    r->visit = visit;
    r->half = slot % HALVES;
    r->operand = cell < 2 ? cell : 2 + (cell - 2) / MODES;
    r->mode = cell < 2 ? (cell == EMPTY ? DENSE : INDEPENDENT) : (cell - 2) % MODES;
    const struct operands *const op = &inputs[r->operand];
    const bool first_half = r->half == visit;
    if (first_half)
        install(image, op, r->mode);
    LIVE.expected = op->expected;
    for (unsigned i = 0; i < 4; ++i) {
        LIVE.lead[i] = GUARD_WORD ^ i;
        LIVE.tail[i] = ~(GUARD_WORD ^ i);
    }
    ((void (*)(struct live *, uint32_t, uint32_t, unsigned))ZSU_CODE)(&LIVE, op->lhs, op->rhs, r->half);
    r->sample = LIVE;
    r->errors = inspect(r, op);
    if (!first_half && memcmp(UncachedAddr((void *)ZSU_CODE), image, ZSU_CODE_BYTES))
        r->errors |= BAD_CODE;
}

static int32_t arithmetic_clocks(const struct operands *op)
{
    const uint32_t lhs = op->lhs & 0x7fffffffu;
    const uint32_t rhs = op->rhs & 0x7fffffffu;
    const bool zero = !lhs || !rhs;
    if (op->op == MULTIPLY)
        return zero || lhs == POS_ONE || rhs == POS_ONE ? 1 : 4;
    if (op->op == ADD)
        return zero ? 1 : 2;
    return 0;
}

static int32_t matching_cycles(const struct packet *p, const struct row *r, unsigned operand, unsigned mode)
{
    const unsigned cell = operand < 2 ? operand : 2 + (operand - 2) * MODES + mode;
    const unsigned slot = HALVES * cell + r->half;
    const unsigned ordinal = r->visit ? HALVES * ARMS - 1 - slot : slot;
    return p->rows[r->visit * HALVES * ARMS + ordinal].cycles;
}

static void score(struct accu_result *result, const struct packet *p)
{
    for (unsigned i = 0; i < p->completed; ++i) {
        const struct row *const r = &p->rows[i];
        const struct operands *const op = &inputs[r->operand];
        /* The baseline includes each arithmetic slot's first issue clock.
           The immediate SWC1 adds a separate dependent-use clock. */
        const int32_t arithmetic = arithmetic_clocks(op);
        const int32_t use = r->mode == IMMEDIATE;
        const int32_t expected = EMPTY_CLOCKS + TRAIN_OPS * (arithmetic + use);
        accu_timing_check(result, r->cycles, expected, expected);

        const int32_t drain = 2 * (int32_t)(r->sample.drain - r->sample.stamps[3]);
        accu_timing_check(result, drain, 8, 8);

        if (op->op == STORE_ONLY) {
            const int32_t delta = (int32_t)r->cycles - matching_cycles(p, r, EMPTY, DENSE);
            accu_timing_check(result, delta, 0, 0);
        }
        if (op->op < MULTIPLY)
            continue;

        const unsigned ordinary = op->op == MULTIPLY ? NORMAL_MUL : NORMAL_ADD;
        const int32_t operand_delta = (int32_t)r->cycles - matching_cycles(p, r, ordinary, r->mode);
        const int32_t expected_delta = TRAIN_OPS * (arithmetic - arithmetic_clocks(&inputs[ordinary]));
        accu_timing_check(result, operand_delta, expected_delta, expected_delta);

        if (r->mode != INDEPENDENT) {
            const int32_t store_delta = (int32_t)r->cycles - matching_cycles(p, r, r->operand, INDEPENDENT);
            accu_timing_check(result, store_delta, TRAIN_OPS * use, TRAIN_OPS * use);
        }
    }
}

void accu_cop1_zero_store(struct accu_result *result)
{
    const uint32_t started = TICKS_READ();
    struct packet *const p = &PACKET;
    *p = (struct packet){
        .magic = MAGIC, .version = 1, .expected = ROWS, .stride = sizeof(struct row),
        .cases = CASES, .arms = ARMS, .repeats = ZSU_REPEATS, .body_count = started,
        .code = ZSU_CODE, .open = ZSU_CODE + ZSU_OPEN_OFF, .body = ZSU_CODE + ZSU_BODY_OFF,
        .close = ZSU_CODE + ZSU_CLOSE_OFF, .live = ZSU_LIVE,
    };
    memcpy(p->operands, inputs, sizeof inputs);
    C0_WRITE_STATUS((C0_STATUS() | 0x24000000u) & ~1u);
    __asm__ volatile("cfc1 %0,$31; nop; nop" : "=r"(p->initial_fcsr));
    accu_probe_save_video();
    accu_on_cleanup(restore);
    accu_after_cleanup(capture_after_cleanup);
    const bool quiet = accu_probe_quiet_ntsc_video();
    p->vi_control = vi[0];
    p->vi_h = vi[9];
    p->vi_v = vi[10];
    p->busy = accu_refresh_devices_busy();
    if (!quiet || p->vi_control || p->vi_h || p->vi_v != 0x03ff0000 ||
        p->busy || 4 * (accu_zsu_end - accu_zsu_image) != ZSU_CODE_BYTES ||
        4 * (accu_zsu_open - accu_zsu_image) != ZSU_OPEN_OFF ||
        4 * (accu_zsu_body - accu_zsu_image) != ZSU_BODY_OFF ||
        4 * (accu_zsu_close - accu_zsu_image) != ZSU_CLOSE_OFF) {
        p->errors = BAD_SETUP;
    } else {
        uint32_t image[ZSU_CODE_BYTES / 4];
        for (unsigned visit = 0; visit < VISITS; ++visit)
            for (unsigned i = 0; i < HALVES * ARMS; ++i) {
                struct row *const r = &p->rows[p->completed++];
                measure(r, visit, visit ? HALVES * ARMS - 1 - i : i, image);
                p->errors |= r->errors;
            }
    }
    if (p->errors)
        accu_exact(result, p->errors, 0);
    else
        score(result, p);
}
