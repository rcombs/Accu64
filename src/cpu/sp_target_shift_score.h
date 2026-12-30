#ifndef ACCU64_SP_TARGET_SHIFT_SCORE_H
#define ACCU64_SP_TARGET_SHIFT_SCORE_H

#include "sp_target_dependency_score.h"

enum {
    STS_FORWARD = 2, STS_REVERSE = 3, STS_PREFIX = 6, STS_XOR = STD_CONSUMERS,
    STS_PAIRS = 2 * 2 * CRF_CONSUMERS * CRF_PHASES, STS_ROWS = STS_PAIRS + CRF_PHASES,
};
enum { STS_MAGIC = 0x53545331, STS_OLD = 0x5ab46298, STS_GUARD = 0x7940e312 }; /* STS1 */

struct sts_row {
    struct crf_row raw;
    uint32_t post, distance, word, guards[2], status[2];
};

struct sts_packet {
    uint32_t magic, version, id, parameter, origin, count, failures, elapsed;
    uint32_t saved[3];
    struct sts_row rows[STS_ROWS];
};

/* Total CPU clocks and Count samples measured from the compensated
 * opening. An immediate consumer changes the two late words in phases
 * 0 and 1 without adding another enclosing cycle. */
static const struct crf_expected sts_posted[2][CRF_PHASES] = {
    {
        {188, 0, 32, 77}, {187, 0, 32, 77}, {189, 0, 33, 78},
        {188, 0, 33, 78}, {187, 0, 32, 77}, {189, 0, 33, 78},
    },
    {
        {188, 18, 33, 77}, {187, 18, 33, 77}, {189, 18, 33, 78},
        {188, 19, 33, 78}, {187, 18, 32, 77}, {189, 19, 33, 78},
    },
};

static uint32_t sts_reference(const struct sts_row *row)
{
    /* The six-slot prefix leaves the opening's Count half and CPU/RCP
     * residue in place. The unposted XOR enters directly at the JR. */
    return row->raw.timed.count[2] + (row->distance ? STS_PREFIX / 2 : 0);
}

static unsigned sts_score_visit(struct sts_row *row, uint32_t origin)
{
    struct crf_row *const r = &row->raw;
    const struct crf_live *const s = &r->timed;
    const bool xor = r->consumer == STS_XOR;
    const bool immediate = r->consumer == CRF_COPY_NOW || xor;
    const bool gap = r->consumer == CRF_COPY_GAP;
    const uint32_t opening = sts_reference(row);
    const unsigned prefix = row->distance ? STS_PREFIX : 0;
    unsigned failures = crf_check_aperture(r, origin, r->phase);
    if (s->phase != r->phase || s->cpu_origin != origin)
        failures |= CRF_BAD_OPEN;
    if (row->word != (row->post ? CRF_SENTINEL : STS_OLD) ||
        row->guards[0] != STS_GUARD || row->guards[1] != STS_GUARD ||
        (!immediate && s->first != CRF_SENTINEL) || (!gap && s->gap != CRF_SENTINEL))
        failures |= CRF_BAD_VALUE;
    if ((row->status[0] & 13) != 1 || (row->status[1] & 13) != 1)
        failures |= CRF_BAD_SETUP;
    if (failures)
        return failures;

    const struct crf_expected expected = row->post && r->target == CRF_IMEM ? sts_posted[immediate][r->phase] :
        crf_phase_results[0][r->target][immediate][r->phase];
    const uint32_t first = xor ? s->first ^ CRF_SENTINEL : s->first;
    if ((immediate && first - opening != expected.first) || (gap && s->gap - opening != expected.late))
        failures |= CRF_BAD_FORWARD;
    if (s->slot - opening != expected.late || s->late - opening != expected.late)
        failures |= CRF_BAD_LATE;
    if (s->target - opening != expected.target_clock)
        failures |= CRF_BAD_TARGET_CLOCK;
    if (r->cycles != expected.cycles + prefix)
        failures |= CRF_BAD_SPAN;
    return failures;
}

static unsigned sts_bank_match(const struct sts_packet *p)
{
    uint32_t lower[CRF_PHASES] = {0};
    uint32_t upper[CRF_PHASES];
    for (unsigned phase = 0; phase < CRF_PHASES; ++phase)
        upper[phase] = UINT32_MAX;
    for (unsigned i = 0; i < p->count; ++i) {
        const struct sts_row *const row = &p->rows[i];
        const struct crf_live *const s = &row->raw.timed;
        const unsigned phase = row->raw.phase;
        const uint32_t opening = sts_reference(row);
        const uint32_t lo = opening - s->edge_hi, hi = opening - s->edge_lo;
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
