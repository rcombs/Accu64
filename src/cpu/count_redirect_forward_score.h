#ifndef ACCU64_COUNT_REDIRECT_FORWARD_SCORE_H
#define ACCU64_COUNT_REDIRECT_FORWARD_SCORE_H

#include "count_phase.h"
#include "count_redirect_forward_layout.h"

enum { CRF_HOT, CRF_COLD_NEXT, CRF_IMEM, CRF_DMEM, CRF_TARGETS };
enum { CRF_FIRST_ALU, CRF_COPY_NOW, CRF_COPY_GAP, CRF_CONSUMERS };
enum { CRF_PHASES = 6, CRF_ORIGINS = 2, CRF_ROWS = CRF_ORIGINS * CRF_TARGETS * CRF_CONSUMERS * CRF_PHASES };
enum { CRF_BAD_SETUP = 1, CRF_BAD_TAG = 2, CRF_BAD_OPEN = 4, CRF_BAD_VALUE = 8,
       CRF_BAD_FORWARD = 16, CRF_BAD_LATE = 32, CRF_BAD_SPAN = 64, CRF_BAD_TARGET_CLOCK = 128,
       CRF_BAD_BANK_MATCH = 256 };

struct crf_live {
    uint32_t count[6], slot, first, gap, late, target;
    uint32_t edge_lo, edge_hi, edge_valid, pre_tag[2], post_tag[2], taglo, taghi;
    uint32_t cpu_origin, phase, fill, done;
};

struct crf_row {
    uint32_t source, target, consumer, phase, cycles, ri_before, ri_after, failures;
    struct crf_live timed;
};

struct crf_packet {
    uint32_t magic, version, id, parameter, origin, count, failures, elapsed;
    uint32_t vi_control, hstart, vstart, busy_before, busy_after;
    struct crf_row row[CRF_ROWS];
};

/* Joint NTSC observations at the realized opening phases, in order 0..5.
 * The span is in CPU clocks. The other fields are Count from opening.
 * IMEM and DMEM have the same joint values at these fixed placements.
 * The one-gap copy sees the late value and shares the independent span. */
struct crf_expected {
    uint16_t cycles;
    uint8_t first, late, target_clock;
};

static const struct crf_expected crf_phase_results[2][3][2][6] = {
    { /* cached origin */
        { /* warm cached target */
            { /* independent first ALU and one-gap copy */
                {11, 0, 2, 3}, {11, 0, 2, 4}, {11, 0, 2, 3},
                {11, 0, 2, 4}, {11, 0, 2, 3}, {11, 0, 2, 4},
            },
            { /* immediate copy */
                {12, 2, 2, 4}, {12, 2, 3, 4}, {12, 2, 2, 4},
                {12, 2, 3, 4}, {12, 2, 2, 4}, {12, 2, 3, 4},
            },
        },
        { /* displaced successor target */
            { /* independent first ALU and one-gap copy */
                {61, 0, 27, 28}, {62, 0, 28, 29}, {62, 0, 27, 29},
                {61, 0, 27, 29}, {62, 0, 27, 29}, {62, 0, 28, 29},
            },
            { /* immediate copy */
                {63, 2, 28, 29}, {63, 2, 28, 30}, {62, 2, 27, 29},
                {63, 2, 28, 30}, {63, 2, 28, 29}, {62, 2, 28, 29},
            },
        },
        { /* SP IMEM or DMEM target */
            { /* independent first ALU and one-gap copy */
                {185, 0, 31, 76}, {184, 0, 31, 76}, {183, 0, 30, 75},
                {185, 0, 31, 76}, {184, 0, 30, 75}, {183, 0, 30, 75},
            },
            { /* immediate copy */
                {185, 16, 31, 76}, {184, 16, 31, 76}, {183, 16, 30, 75},
                {185, 17, 31, 76}, {184, 16, 30, 75}, {183, 16, 31, 75},
            },
        },
    },
    { /* IMEM origin */
        { /* warm cached target */
            { /* independent first ALU and one-gap copy */
                {68, 0, 30, 32}, {67, 0, 30, 32}, {69, 0, 31, 32},
                {68, 0, 31, 32}, {67, 0, 30, 31}, {69, 0, 31, 33},
            },
            { /* immediate copy */
                {69, 30, 31, 32}, {68, 30, 31, 32}, {70, 31, 31, 33},
                {69, 31, 31, 33}, {68, 30, 30, 32}, {70, 31, 32, 33},
            },
        },
        { /* displaced successor target */
            { /* independent first ALU and one-gap copy */
                {118, 0, 55, 57}, {117, 0, 55, 57}, {119, 0, 56, 57},
                {118, 0, 56, 57}, {117, 0, 55, 56}, {119, 0, 56, 58},
            },
            { /* immediate copy */
                {120, 30, 56, 58}, {119, 30, 56, 58}, {121, 31, 57, 58},
                {120, 31, 57, 58}, {119, 30, 56, 57}, {121, 31, 57, 59},
            },
        },
        { /* SP IMEM or DMEM target */
            { /* independent first ALU and one-gap copy */
                {242, 0, 59, 104}, {241, 0, 59, 104}, {243, 0, 60, 105},
                {242, 0, 60, 105}, {241, 0, 59, 104}, {243, 0, 60, 105},
            },
            { /* immediate copy */
                {242, 45, 59, 104}, {241, 45, 59, 104}, {243, 45, 60, 105},
                {242, 45, 60, 105}, {241, 44, 59, 104}, {243, 46, 60, 105},
            },
        },
    },
};

static bool code_tag(uint32_t tag, uint32_t address)
{
    return (tag & 0x0fffffc0) == (((address & 0x1ffff000) >> 4) | 0x80u);
}

static unsigned crf_check_aperture(struct crf_row *r, uint32_t origin, unsigned gate_phase)
{
    const struct crf_live *s = &r->timed;
    const uint32_t opening = s->count[2];
    const uint32_t half = s->count[1] - s->count[0] - 1;
    const uint32_t age = opening - s->edge_hi;
    unsigned failures = 0;
    if (!s->done || !s->edge_valid || s->edge_hi - s->edge_lo >= 64 ||
        age < CRF_BANK_AGE || age >= CRF_BANK_AGE + 64 ||
        !(r->ri_before & 0x20000) || (r->ri_after & 0x30000) != 0x30000 ||
        ((r->ri_before ^ r->ri_after) & ~0x10000u))
        failures |= CRF_BAD_SETUP;
    if (half > 1 || (2 * ((opening - origin) % 3) + half) % 6 != gate_phase ||
        !accu_count_phase_cycles(s->count, &r->cycles))
        failures |= CRF_BAD_OPEN;
    if (!code_tag(s->pre_tag[0], CRF_TARGET) || !code_tag(s->post_tag[0], CRF_TARGET) ||
        !code_tag(s->pre_tag[1], (r->target == CRF_COLD_NEXT ? CRF_ALIAS : CRF_TARGET) + 32) ||
        !code_tag(s->post_tag[1], CRF_TARGET + 32))
        failures |= CRF_BAD_TAG;
    return failures;
}

static unsigned crf_score_visit(struct crf_row *r, uint32_t origin)
{
    const struct crf_live *s = &r->timed;
    const uint32_t opening = s->count[2];
    const uint32_t duration = s->count[3] - opening;
    unsigned failures = crf_check_aperture(r, origin, r->phase);
    if (duration > 350 || s->slot != s->late || s->late - opening > duration ||
        s->target - opening > duration ||
        (r->consumer == CRF_COPY_NOW ? s->first - opening > duration : s->first != CRF_SENTINEL) ||
        (r->consumer == CRF_COPY_GAP ? s->gap - opening > duration : s->gap != CRF_SENTINEL))
        failures |= CRF_BAD_VALUE;
    if (failures)
        return failures;

    const bool copy_now = r->consumer == CRF_COPY_NOW;
    const unsigned family = r->target == CRF_DMEM ? CRF_IMEM : r->target;
    const struct crf_expected expected = crf_phase_results[r->source][family][copy_now][r->phase];
    if ((copy_now && s->first - opening != expected.first) ||
        (r->consumer == CRF_COPY_GAP && s->gap - opening != expected.late))
        failures |= CRF_BAD_FORWARD;
    if (s->late - opening != expected.late)
        failures |= CRF_BAD_LATE;
    if (r->cycles != expected.cycles)
        failures |= CRF_BAD_SPAN;
    if (s->target - opening != expected.target_clock)
        failures |= CRF_BAD_TARGET_CLOCK;
    return failures;
}

/* All three consumer visits must admit a common BANK opening for
 * each fixed source, target and CPU/RCP phase. */
static unsigned crf_bank_match(const struct crf_packet *p)
{
    const unsigned cohort = CRF_CONSUMERS * CRF_PHASES;
    for (unsigned start = 0; start < p->count; start += cohort) {
        for (unsigned phase = 0; phase < CRF_PHASES; ++phase) {
            uint32_t lower = 0, upper = UINT32_MAX;
            for (unsigned arm = 0; arm < CRF_CONSUMERS; ++arm) {
                const struct crf_live *s = &p->row[start + arm * CRF_PHASES + phase].timed;
                const uint32_t age_lo = s->count[2] - s->edge_hi;
                const uint32_t age_hi = s->count[2] - s->edge_lo;
                if (age_lo > lower)
                    lower = age_lo;
                if (age_hi < upper)
                    upper = age_hi;
            }
            if (lower > upper)
                return CRF_BAD_BANK_MATCH;
        }
    }
    return 0;
}

#endif
