#ifndef ACCU64_SP_TARGET_DEPENDENCY_SCORE_H
#define ACCU64_SP_TARGET_DEPENDENCY_SCORE_H

#include "count_redirect_forward_score.h"
#include "sp_target_dependency_layout.h"

enum { STD_SWAP = CRF_CONSUMERS, STD_ADDIU, STD_WAW, STD_CONSUMERS };
enum { STD_PLACEMENTS = 2, STD_HISTORIES = 2, STD_PHASES = CRF_PHASES };
enum {
    STD_CACHED_ROWS = STD_PLACEMENTS * STD_HISTORIES * STD_CONSUMERS * STD_PHASES,
    STD_ROWS = STD_CACHED_ROWS + CRF_CONSUMERS * STD_PHASES,
};

struct std_row {
    struct crf_row raw;
    uint32_t offset, spacer;
};

struct std_packet {
    uint32_t magic, version, id, parameter, origin, count, failures, elapsed;
    uint32_t vi_control, hstart, vstart, busy_before, busy_after;
    struct std_row row[STD_ROWS];
};

static unsigned std_gate_phase(const struct std_row *row)
{
    return (row->raw.phase + STD_PHASES - row->spacer) % STD_PHASES;
}

/* Branches enter the same warmed cached JR at the same phase. Account
 * for the optional one-clock NOP when comparing Count from the opening. */
static uint32_t std_reference(const struct std_row *row)
{
    const struct crf_live *s = &row->raw.timed;
    const unsigned half = s->count[1] - s->count[0] - 1;
    return s->count[2] + (half + row->spacer) / 2;
}

static bool std_depends_now(unsigned consumer)
{
    return consumer == CRF_COPY_NOW || consumer == STD_SWAP || consumer == STD_ADDIU;
}

static unsigned std_score_visit(struct std_row *row, uint32_t origin)
{
    struct crf_row *r = &row->raw;
    const struct crf_live *s = &r->timed;
    const unsigned gate = std_gate_phase(row);
    unsigned failures = crf_check_aperture(r, origin, gate);
    const uint32_t open = std_reference(row);
    const uint32_t duration = s->count[3] - open;
    if (s->phase != gate || s->cpu_origin != origin || r->cycles <= row->spacer)
        failures |= CRF_BAD_OPEN;

    if (duration > 350 || s->target - open > duration || s->slot != s->late)
        failures |= CRF_BAD_VALUE;
    if (r->consumer == STD_WAW) {
        if (s->late != STD_OVERWRITE_WORD || s->gap != CRF_SENTINEL)
            failures |= CRF_BAD_VALUE;
    } else if (s->late - open > duration ||
               (std_depends_now(r->consumer) ? s->first - open > duration : s->first != CRF_SENTINEL) ||
               (r->consumer == CRF_COPY_GAP ? s->gap - open > duration : s->gap != CRF_SENTINEL)) {
        failures |= CRF_BAD_VALUE;
    }
    if (failures)
        return failures;

    /* Both offsets, OR operand orders and ADDIU resolve to the existing
     * CRF1 IMEM phase tuples once the optional cached NOP is accounted for.
     * WAW keeps the independent span and target stamp, with a fixed word. */
    const bool immediate = std_depends_now(r->consumer);
    const struct crf_expected expected = crf_phase_results[r->source][CRF_IMEM][immediate][r->phase];
    if ((immediate && s->first - open != expected.first) ||
        (r->consumer == CRF_COPY_GAP && s->gap - open != expected.late))
        failures |= CRF_BAD_FORWARD;
    if (r->consumer != STD_WAW && s->late - open != expected.late)
        failures |= CRF_BAD_LATE;
    if (r->cycles != expected.cycles + row->spacer)
        failures |= CRF_BAD_SPAN;
    if (s->target - open != expected.target_clock)
        failures |= CRF_BAD_TARGET_CLOCK;
    return failures;
}

static unsigned std_bank_match(const struct std_packet *p)
{
    uint32_t lower[STD_PHASES] = {0};
    uint32_t upper[STD_PHASES];
    for (unsigned i = 0; i < STD_PHASES; ++i)
        upper[i] = UINT32_MAX;
    for (unsigned i = 0; i < p->count; ++i) {
        const struct std_row *row = &p->row[i];
        const struct crf_live *s = &row->raw.timed;
        const uint32_t open = std_reference(row);
        const uint32_t lo = open - s->edge_hi, hi = open - s->edge_lo;
        const unsigned phase = row->raw.phase;
        if (lo > lower[phase])
            lower[phase] = lo;
        if (hi < upper[phase])
            upper[phase] = hi;
        if (lower[phase] > upper[phase])
            return CRF_BAD_BANK_MATCH;
    }
    return 0;
}

#endif
