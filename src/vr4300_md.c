#include "vr4300_md_layout.h"
#include "cop1_pack.h"
#include "count_phase.h"
#include "probe_capture.h"
#include "probe_devices.h"
#include "refresh.h"
#include "scratch_code.h"

#include <libdragon.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

enum { ID = 777, MAGIC = 0x4d445531, VISITS = 2 };
enum { DENSE, IMMEDIATE_LO, IMMEDIATE_HI, SPACED_LO, SPACED_HI, OVERLAP, MODES };
enum { LO, HI };
enum { BAD_SETUP = 1, BAD_STAMP = 2, BAD_FINAL = 4, BAD_CONSUMER = 8,
       BAD_FPR = 16, BAD_FCSR = 32, BAD_WORK = 64 };
static const uint8_t integer_functions[] __attribute__((section(".rodata.accu_md_opcodes"))) = {0x18, 0x19, 0x1c, 0x1d, 0x1a, 0x1b, 0x1e, 0x1f};
enum { FIRST_FLOAT = sizeof integer_functions, OPCODES = FIRST_FLOAT + 4 };

struct operand {
    uint64_t a, b, lo, hi;
    uint32_t fcsr, op;
};
#include "vr4300_md_vectors.inc"

enum { CASES = sizeof inputs / sizeof *inputs, STRIDE = CASES + OPCODES };
struct timing_band { uint16_t low, high; int16_t delta_low, delta_high; };
#include "vr4300_md_bounds.inc"
struct live {
    uint64_t a, b, expected_lo, seed_lo, seed_hi;
    uint32_t stamp[6], drain, fcsr;
    uint64_t lo, hi, consumed[MD_LANES], fpr[8];
    uint32_t work;
};
struct row {
    uint32_t stamp[6];
    uint16_t clocks;
    uint8_t drain, flags;
    uint32_t fcsr;
    uint64_t lo, hi;
};
struct packet {
    uint32_t magic, version, cases, modes, visits, count, flags, repeats, code, body, live, elapsed;
    struct operand operands[CASES];
    struct row rows[VISITS][MODES][STRIDE];
};

#define LIVE (*(struct live *)ACCU_SCRATCH(mult_div_live))
#define PACKET (*(struct packet *)ACCU_SCRATCH(probe_packet))

ACCU_SCRATCH_CHECK(mult_div_code, MD_CODE_BYTES, 32);
ACCU_SCRATCH_CHECK(mult_div_live, MD_LIVE_BYTES, 16);
ACCU_SCRATCH_BEFORE(mult_div_code, mult_div_live);
ACCU_SCRATCH_BEFORE(mult_div_live, probe_packet);
_Static_assert(MD_CODE == ACCU_SCRATCH_BASE + ACCU_mult_div_code_OFFSET &&
               MD_LIVE == ACCU_SCRATCH_BASE + ACCU_mult_div_live_OFFSET &&
               sizeof(struct live) == MD_LIVE_BYTES && offsetof(struct live, stamp) == MD_STAMPS &&
               offsetof(struct live, fpr) == MD_FPRS && offsetof(struct live, work) == MD_WORK &&
               sizeof(struct operand) == 40 && sizeof(struct row) == 48 &&
               offsetof(struct packet, operands) == 48 &&
               sizeof PACKET + 64 <= ACCU_probe_packet_BYTES, "Multiply/divide aperture and wire layout");

extern const uint32_t accu_md_image[], accu_md_body[], accu_md_drain[], accu_md_end[];
static volatile const uint32_t *const vi = (void *)0xa4400000u;

static bool floating(unsigned op) { return op >= FIRST_FLOAT; }
static bool double_precision(unsigned op) { return (op & 1) != 0; }

static uint32_t arithmetic_word(unsigned op, unsigned lane)
{
    if (!floating(op))
        return 8u << 21 | 9u << 16 | integer_functions[op];
    return 0x46020000u | (double_precision(op) ? 1u << 21 : 0) |
           (4 + lane) << 6 | (op >= FIRST_FLOAT + 2 ? 3u : 2u);
}

static uint32_t consume_word(unsigned op, unsigned target, unsigned source)
{
    if (!floating(op))
        return target << 11 | (source == HI ? 0x10u : 0x12u);
    return 0x44000000u | (double_precision(op) ? 1u << 21 : 0) |
           target << 16 | source << 11;
}

static void install(uint32_t image[MD_CODE_BYTES / 4], unsigned op, unsigned mode, bool control)
{
    memcpy(image, accu_md_image, MD_CODE_BYTES);
    uint32_t *const body = image + (accu_md_body - accu_md_image);
    const bool fp = floating(op);
    const bool hi = mode == IMMEDIATE_HI || mode == SPACED_HI;
    const unsigned offset = mode < SPACED_LO ? 1 : 5;

    if (mode == DENSE) {
        if (!control)
            for (unsigned slot = 0; slot < MD_SLOTS; ++slot)
                body[slot] = arithmetic_word(op, slot % 8);
    } else {
        for (unsigned lane = 0; lane < MD_LANES; ++lane) {
            uint32_t *const group = body + (MD_SLOTS / MD_LANES) * lane;
            if (!control)
                group[0] = arithmetic_word(op, lane);
            if (mode == OVERLAP)
                for (unsigned slot = 1; slot < offset; ++slot)
                    group[slot] = 0x24c60001; /* Independent ADDIU $6,$6,1. */
            const unsigned source = fp ? (hi ? 12 : 4 + lane) : (hi ? HI : LO);
            group[offset] = consume_word(op, 12 + lane, source);
        }
    }
    if (fp) {
        uint32_t *const drain = image + (accu_md_drain - accu_md_image);
        drain[0] = consume_word(op, 2, mode == DENSE ? 11 : 4 + MD_LANES - 1);
        drain[1] = consume_word(op, 3, 4);
    }
    accu_install_code((void *)MD_CODE, image, MD_CODE_BYTES);
}

static void restore(void)
{
    accu_probe_restore_video();
    accu_cop1_restore_timing();
}

static void capture_after_cleanup(struct accu_result *result)
{
    (void)result;
    struct packet *const p = &PACKET;
    p->elapsed = TICKS_READ() - p->elapsed;
    accu_probe_capture(ID, p, sizeof *p);
}

static void measure(struct row *r, const struct operand *input, unsigned mode, bool control)
{
    const unsigned op = input->op;
    const bool hi = !floating(op) && (mode == IMMEDIATE_HI || mode == SPACED_HI);
    const uint64_t consumed = hi ? input->hi : input->lo;
    const uint64_t poison = UINT64_C(0x52e7d0c45e7912b3);
    const uint64_t seed = control ? input->lo : poison;
    LIVE.a = input->a;
    LIVE.b = input->b;
    LIVE.expected_lo = input->lo;
    LIVE.seed_lo = seed;
    LIVE.seed_hi = control ? input->hi : ~poison;
    ((void (*)(struct live *))MD_CODE)(&LIVE);

    unsigned flags = 0;
    uint32_t clocks = 0;
    const uint32_t drain = LIVE.stamp[3] - LIVE.drain;
    const unsigned expected_work = mode == OVERLAP ? MD_REPEATS * MD_LANES * 4 : 0;
    if (!accu_count_phase_cycles(LIVE.stamp, &clocks) || clocks > UINT16_MAX || drain > UINT8_MAX)
        flags |= BAD_STAMP;
    if (LIVE.lo != input->lo || LIVE.hi != input->hi)
        flags |= BAD_FINAL;
    if (mode != DENSE)
        for (unsigned lane = 0; lane < MD_LANES; ++lane)
            if (LIVE.consumed[lane] != consumed)
                flags |= BAD_CONSUMER;
    if (floating(op)) {
        const uint64_t mask = double_precision(op) ? UINT64_MAX : UINT32_MAX;
        for (unsigned lane = 0; lane < 8; ++lane) {
            const uint64_t expected = mode == DENSE || lane < MD_LANES ? input->lo : seed;
            if ((LIVE.fpr[lane] ^ expected) & mask)
                flags |= BAD_FPR;
        }
    }
    if (LIVE.fcsr != (control ? 0 : input->fcsr))
        flags |= BAD_FCSR;
    if (LIVE.work != expected_work)
        flags |= BAD_WORK;
    *r = (struct row){
        .clocks = clocks, .drain = drain, .fcsr = LIVE.fcsr, .flags = flags,
        .lo = LIVE.lo, .hi = LIVE.hi,
    };
    memcpy(r->stamp, LIVE.stamp, sizeof r->stamp);
    PACKET.flags |= flags;
    ++PACKET.count;
}

static void score(struct accu_result *result, const struct packet *p)
{
    for (unsigned v = 0; v < VISITS; ++v)
        for (unsigned m = 0; m < MODES; ++m)
            for (unsigned i = 0; i < STRIDE; ++i) {
                const struct timing_band *const band = &timing_profiles[timing_index[i][m]];
                const struct row *const rows = p->rows[v][m];
                const unsigned op = i < CASES ? inputs[i].op : i - CASES;
                const int32_t delta = (int32_t)rows[i].clocks - rows[CASES + op].clocks;
                /* Legacy #777 has already recorded a timing result. In-range
                 * samples cannot replace it in the worst-miss accumulator. */
                if (rows[i].clocks < band->low || rows[i].clocks > band->high)
                    accu_timing_check(result, rows[i].clocks, band->low, band->high);
                if (delta < band->delta_low || delta > band->delta_high)
                    accu_timing_check(result, delta, band->delta_low, band->delta_high);
            }
}

void accu_vr4300_mult_div(struct accu_result *result)
{
    struct packet *const p = &PACKET;
    /* Legacy #777 already saved the entry FCSR and established FR=1. */
    const uint32_t started = TICKS_READ();
    accu_probe_save_video();
    accu_on_cleanup(restore);
    p->magic = MAGIC;
    p->version = 2;
    p->cases = CASES;
    p->modes = MODES;
    p->visits = VISITS;
    p->count = p->flags = 0;
    p->repeats = MD_REPEATS;
    p->code = MD_CODE;
    p->body = MD_CODE + 4 * (accu_md_body - accu_md_image);
    p->live = MD_LIVE;
    p->elapsed = started;
    memcpy(p->operands, inputs, sizeof inputs);
    accu_after_cleanup(capture_after_cleanup);
    if (!accu_probe_quiet_ntsc_video() || vi[0] || vi[9] || vi[10] != 0x03ff0000 ||
        accu_refresh_devices_busy() || (accu_md_end - accu_md_image) * 4 != MD_CODE_BYTES) {
        p->flags = BAD_SETUP;
        accu_exact(result, p->flags, 0);
        return;
    }

    unsigned first[OPCODES + 1];
    first[0] = 0;
    for (unsigned op = 0; op < OPCODES; ++op) {
        unsigned next = first[op];
        while (next < CASES && inputs[next].op == op)
            ++next;
        first[op + 1] = next;
    }
    uint32_t image[MD_CODE_BYTES / 4];
    for (unsigned visit = 0; visit < VISITS; ++visit) {
        for (unsigned i = 0; i < OPCODES; ++i) {
            const unsigned op = visit ? OPCODES - 1 - i : i;
            const unsigned start = first[op], end = first[op + 1];
            for (unsigned j = 0; j < MODES; ++j) {
                const unsigned mode = visit ? MODES - 1 - j : j;
                struct row *const rows = p->rows[visit][mode];
                if (!visit) {
                    install(image, op, mode, true);
                    measure(&rows[CASES + op], &inputs[start], mode, true);
                }
                install(image, op, mode, false);
                for (unsigned k = start; k < end; ++k) {
                    const unsigned arm = visit ? end - 1 - (k - start) : k;
                    measure(&rows[arm], &inputs[arm], mode, false);
                }
                if (visit) {
                    install(image, op, mode, true);
                    measure(&rows[CASES + op], &inputs[start], mode, true);
                }
            }
        }
    }
    if (p->flags || p->count != VISITS * MODES * STRIDE)
        accu_exact(result, p->flags ? p->flags : BAD_SETUP, 0);
    else
        score(result, p);
}
