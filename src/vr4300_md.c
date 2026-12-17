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
enum { SINGLE_INT = 1, SINGLE_FP = 5, SINGLE_CASES = FIRST_FLOAT * SINGLE_INT + 4 * SINGLE_FP,
       SINGLE_STRIDE = SINGLE_CASES + OPCODES };
static const uint8_t single_fp_offsets[] __attribute__((section(".rodata.accu_md_opcodes"))) =
    {0, 1, 4, 6, 11};
_Static_assert(sizeof single_fp_offsets == SINGLE_FP, "Single-operation operand selection");
struct timing_band { uint16_t low, high; int16_t delta_low, delta_high; };
/* NEC VR4300 User's Manual U10504EJ7V0UM00, Table 3-12 specifies the
 * integer pipeline stalls. Section 7.5.6 and Table 7-14 specify the COP1
 * early exits, maximum issue costs, and immediate result-use interlock.
 * The tables below use console brackets for these particular bodies. */
#include "vr4300_md_bounds.inc"
#include "vr4300_md_single_bounds.inc"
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
    uint32_t single_count, reserved;
    struct row singles[VISITS][MODES][SINGLE_STRIDE];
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
extern const uint32_t accu_md_drain_stamp[], accu_md_close[], accu_md_save[], accu_md_return[];
extern const uint32_t accu_md_warm_limit[];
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

static void install_single(uint32_t *body, unsigned op, unsigned mode, bool control)
{
    const bool fp = floating(op);
    const unsigned gap = mode >= SPACED_LO ? 4 : 0;
    const unsigned offset = 1 + gap;
    if (!control)
        body[0] = arithmetic_word(op, 0);
    if (mode != DENSE) {
        const bool second = mode == IMMEDIATE_HI || mode == SPACED_HI;
        const unsigned source = fp ? (second ? 12 : 4) : (second ? HI : LO);
        if (mode == OVERLAP)
            for (unsigned slot = 1; slot < offset; ++slot)
                body[slot] = 0x24c60001; /* Independent ADDIU $6,$6,1. */
        body[offset] = consume_word(op, 12, source);
        body[offset + 1] = 0x01806025; /* Read the consumer's result into itself. */
    }
    /* The issue-only and immediate paths close at the same PC. The final
     * architectural result reads are after the bracket and before export. */
    uint32_t *cursor = body + offset + 2;
    const unsigned stamps = accu_md_save - accu_md_close;
    memcpy(cursor, accu_md_close, stamps * sizeof *cursor);
    cursor += stamps;
    *cursor++ = fp ? consume_word(op, 2, 4) : accu_md_drain[0];
    *cursor++ = fp ? consume_word(op, 3, 4) : accu_md_drain[1];
    *cursor++ = accu_md_drain_stamp[0]; /* Stamp after the final result reads. */
    memcpy(cursor, accu_md_save, (accu_md_return - accu_md_save) * sizeof *cursor);
}

static void install(uint32_t image[MD_CODE_BYTES / 4], unsigned op, unsigned mode,
                    bool control, bool single)
{
    memcpy(image, accu_md_image, MD_CODE_BYTES);
    uint32_t *const body = image + (accu_md_body - accu_md_image);
    const bool fp = floating(op);
    const bool hi = mode == IMMEDIATE_HI || mode == SPACED_HI;
    const unsigned offset = mode < SPACED_LO ? 1 : 5;

    if (single) {
        uint32_t *const limit = image + (accu_md_warm_limit - accu_md_image);
        *limit = (*limit & 0xffff0000u) | (MD_SINGLE_WARM_END - MD_WARM_FIRST);
        install_single(body, op, mode, control);
        accu_install_code((void *)MD_CODE, image, MD_CODE_BYTES);
        return;
    }
    if (mode == DENSE) {
        if (!control)
            for (unsigned slot = 0; slot < MD_SLOTS; ++slot)
                body[slot] = arithmetic_word(op, slot % 8);
    } else {
        for (unsigned lane = 0; lane < MD_LANES; ++lane) {
            /* Chapter 16, MFHI/MFLO, requires two intervening instructions
             * before the next HI/LO writer. The group leaves at least two. */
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

static void measure(struct row *r, const struct operand *input, unsigned mode,
                    bool control, bool single)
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
    const uint32_t drain = single ? LIVE.drain - LIVE.stamp[5] : LIVE.stamp[3] - LIVE.drain;
    const unsigned lanes = single ? 1 : MD_LANES;
    const unsigned expected_work = mode == OVERLAP ? (single ? 4 : MD_REPEATS * MD_LANES * 4) : 0;
    if (!accu_count_phase_cycles(LIVE.stamp, &clocks) || clocks > UINT16_MAX || drain > UINT8_MAX)
        flags |= BAD_STAMP;
    if (LIVE.lo != input->lo || LIVE.hi != input->hi)
        flags |= BAD_FINAL;
    if (mode != DENSE)
        for (unsigned lane = 0; lane < lanes; ++lane)
            if (LIVE.consumed[lane] != consumed)
                flags |= BAD_CONSUMER;
    if (floating(op)) {
        const uint64_t mask = double_precision(op) ? UINT64_MAX : UINT32_MAX;
        for (unsigned lane = 0; lane < 8; ++lane) {
            const bool written = lane < lanes || (!single && mode == DENSE);
            const uint64_t expected = written ? input->lo : seed;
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
}

static void score_row(struct accu_result *result, const struct row *row, int32_t delta,
                      const struct timing_band *band, bool single)
{
    /* Legacy #777 has already recorded a timing result. In-range
     * samples cannot replace it in the worst-miss accumulator. */
    if (row->clocks < band->low || row->clocks > band->high)
        accu_timing_check(result, row->clocks, band->low, band->high);
    if (delta < band->delta_low || delta > band->delta_high)
        accu_timing_check(result, delta, band->delta_low, band->delta_high);
    const int32_t close_spacing = row->stamp[4] - row->stamp[3];
    const int32_t drain_clocks = 2 * row->drain + (single ? 3 - 2 * close_spacing
                                                        : 2 * close_spacing - 3);
    if (drain_clocks != 3)
        accu_timing_check(result, drain_clocks, 3, 3);
}

static void score(struct accu_result *result, const struct packet *p)
{
    for (unsigned v = 0; v < VISITS; ++v) {
        for (unsigned m = 0; m < MODES; ++m) {
            const struct row *const rows = p->rows[v][m];
            for (unsigned i = 0; i < STRIDE; ++i) {
                const struct timing_band *const band = &timing_profiles[timing_index[i][m]];
                const unsigned op = i < CASES ? inputs[i].op : i - CASES;
                score_row(result, &rows[i], (int32_t)rows[i].clocks - rows[CASES + op].clocks, band, false);
            }
            const struct row *const singles = p->singles[v][m];
            unsigned i = 0;
            for (unsigned op = 0; op < OPCODES; ++op) {
                const unsigned end = i + (floating(op) ? SINGLE_FP : SINGLE_INT);
                for (; i < end; ++i) {
                    const struct timing_band *const band =
                        &single_timing_profiles[single_timing_index[i][m]];
                    score_row(result, &singles[i],
                              (int32_t)singles[i].clocks - singles[SINGLE_CASES + op].clocks, band, true);
                }
                const unsigned control = SINGLE_CASES + op;
                const struct timing_band *const band =
                    &single_timing_profiles[single_timing_index[control][m]];
                score_row(result, &singles[control], 0, band, true);
            }
        }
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
    p->version = 3;
    p->cases = CASES;
    p->modes = MODES;
    p->visits = VISITS;
    p->count = p->flags = p->single_count = p->reserved = 0;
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

    unsigned first[OPCODES + 1], single_first[OPCODES + 1];
    first[0] = 0;
    single_first[0] = 0;
    for (unsigned op = 0; op < OPCODES; ++op) {
        unsigned next = first[op];
        while (next < CASES && inputs[next].op == op)
            ++next;
        first[op + 1] = next;
        single_first[op + 1] = single_first[op] + (floating(op) ? SINGLE_FP : SINGLE_INT);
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
                    install(image, op, mode, true, false);
                    measure(&rows[CASES + op], &inputs[start], mode, true, false);
                    ++p->count;
                }
                install(image, op, mode, false, false);
                for (unsigned k = start; k < end; ++k) {
                    const unsigned arm = visit ? end - 1 - (k - start) : k;
                    measure(&rows[arm], &inputs[arm], mode, false, false);
                    ++p->count;
                }
                if (visit) {
                    install(image, op, mode, true, false);
                    measure(&rows[CASES + op], &inputs[start], mode, true, false);
                    ++p->count;
                }

                /* Each short body has the same PCs for every operand and its
                 * no-operation control. Reverse controls and operands together. */
                struct row *const singles = p->singles[visit][mode];
                const unsigned begin = single_first[op];
                const unsigned count = single_first[op + 1] - begin;
                if (!visit) {
                    install(image, op, mode, true, true);
                    measure(&singles[SINGLE_CASES + op], &inputs[start], mode, true, true);
                    ++p->single_count;
                }
                install(image, op, mode, false, true);
                for (unsigned k = 0; k < count; ++k) {
                    const unsigned arm = visit ? count - 1 - k : k;
                    const unsigned offset = floating(op) ? single_fp_offsets[arm] : 6;
                    measure(&singles[begin + arm], &inputs[start + offset], mode, false, true);
                    ++p->single_count;
                }
                if (visit) {
                    install(image, op, mode, true, true);
                    measure(&singles[SINGLE_CASES + op], &inputs[start], mode, true, true);
                    ++p->single_count;
                }
            }
        }
    }
    if (p->flags || p->count != VISITS * MODES * STRIDE ||
        p->single_count != VISITS * MODES * SINGLE_STRIDE)
        accu_exact(result, p->flags ? p->flags : BAD_SETUP, 0);
    else
        score(result, p);
}
