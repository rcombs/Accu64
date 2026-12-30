#ifndef ACCU64_SP_TARGET_SHIFT_SCORE_H
#define ACCU64_SP_TARGET_SHIFT_SCORE_H

#include "sp_target_dependency_score.h"

enum {
    STS_FORWARD = 2, STS_REVERSE = 3, STS_PREFIX = 6, STS_XOR = STD_CONSUMERS,
    STS_PAIRS = 2 * 2 * CRF_CONSUMERS * CRF_PHASES, STS_ROWS = STS_PAIRS + CRF_PHASES,
    STS_DISTANCE_FORWARD = 4, STS_DISTANCE_REVERSE = 5,
    STS_TAIL_FORWARD = 6, STS_TAIL_REVERSE = 7, STS_TAIL_PREFIX = 12,
    STS_DISTANCE_ARMS = 1 + 2 * STS_PREFIX,
    STS_DISTANCE_ROWS = 2 * STS_DISTANCE_ARMS * 2 * CRF_PHASES,
    STS_TAIL_DISTANCES = STS_TAIL_PREFIX - STS_PREFIX + 1,
    STS_TAIL_ROWS = (1 + 2 * STS_TAIL_DISTANCES) * 2 * CRF_PHASES,
    STS_COMPACT_ROWS = 7 * 2 * CRF_PHASES,
};
enum { STS_POST_NONE, STS_POST_DMEM, STS_POST_IMEM };
enum { STS_MAGIC = 0x53545331, STS_OLD = 0x5ab46298, STS_GUARD = 0x7940e312 }; /* STS1 */

struct sts_row {
    struct crf_row raw;
    uint32_t post, distance, word, guards[2], status[2];
};

struct sts_packet {
    uint32_t magic, version, id, parameter, origin, count, failures, elapsed;
    uint32_t saved[3];
    struct sts_row rows[STS_DISTANCE_ROWS];
};

/* Both code banks give the same joint response in each reciprocal
 * matrix. The span and third target stamp agree between the independent
 * and immediate arms. The copy and phase mask retain the OR dependency. */
struct sts_response {
    struct crf_expected phase[CRF_PHASES];
    uint8_t immediate_late;
};

static const struct sts_response sts_dmem_posted[] = {
    { /* distance 1 */
        { {188, 18, 32, 77}, {187, 18, 32, 77}, {189, 18, 33, 78},
          {188, 19, 33, 78}, {187, 18, 32, 77}, {189, 19, 33, 78} },
        0x03,
    },
    { /* distance 2 */
        { {188, 18, 32, 77}, {187, 18, 32, 77}, {186, 17, 31, 76},
          {188, 18, 33, 78}, {187, 18, 32, 77}, {186, 18, 32, 77} },
        0x06,
    },
    { /* distance 3 */
        { {185, 17, 31, 76}, {187, 18, 32, 77}, {186, 17, 31, 76},
          {185, 17, 31, 76}, {187, 17, 32, 77}, {186, 18, 32, 77} },
        0x0c,
    },
    { /* distance 4 */
        { {185, 17, 31, 76}, {184, 17, 31, 76}, {186, 17, 31, 76},
          {185, 17, 31, 76}, {184, 16, 30, 75}, {186, 17, 32, 77} },
        0x18,
    },
    { /* distance 5 */
        { {185, 16, 31, 76}, {184, 17, 31, 76}, {183, 16, 30, 75},
          {185, 17, 31, 76}, {184, 16, 30, 75}, {183, 16, 30, 75} },
        0x30,
    },
};
static const struct sts_response sts_imem_posted[] = {
    { /* distance 1 */
        { {194, 21, 35, 80}, {193, 21, 35, 80}, {192, 20, 34, 79},
          {194, 21, 36, 81}, {193, 20, 35, 80}, {192, 21, 35, 80} },
        0x04,
    },
    { /* distance 2 */
        { {191, 20, 34, 79}, {193, 21, 35, 80}, {192, 20, 34, 79},
          {191, 20, 34, 79}, {193, 20, 35, 80}, {192, 20, 35, 80} },
        0x08,
    },
    { /* distance 3 */
        { {191, 19, 34, 79}, {190, 20, 34, 79}, {192, 20, 34, 79},
          {191, 20, 34, 79}, {190, 19, 33, 78}, {192, 20, 35, 80} },
        0x10,
    },
    { /* distance 4 */
        { {191, 19, 34, 79}, {190, 19, 34, 79}, {189, 19, 33, 78},
          {191, 20, 34, 79}, {190, 19, 33, 78}, {189, 19, 33, 78} },
        0x20,
    },
    { /* distance 5 */
        { {188, 18, 32, 77}, {190, 19, 34, 79}, {189, 18, 33, 78},
          {188, 19, 33, 78}, {190, 19, 33, 78}, {189, 19, 33, 78} },
        0x01,
    },
    { /* distance 6 */
        { {188, 18, 32, 77}, {187, 18, 32, 77}, {189, 18, 33, 78},
          {188, 18, 33, 78}, {187, 18, 32, 77}, {189, 19, 33, 78} },
        0x02,
    },
    { /* distance 7 */
        { {188, 18, 32, 77}, {187, 18, 32, 77}, {186, 17, 31, 76},
          {188, 18, 33, 78}, {187, 17, 32, 77}, {186, 18, 32, 77} },
        0x04,
    },
    { /* distance 8 */
        { {185, 17, 31, 76}, {187, 18, 32, 77}, {186, 17, 31, 76},
          {185, 17, 31, 76}, {187, 17, 32, 77}, {186, 17, 32, 77} },
        0x08,
    },
    { /* distance 9 */
        { {185, 16, 31, 76}, {184, 17, 31, 76}, {186, 17, 31, 76},
          {185, 17, 31, 76}, {184, 16, 30, 75}, {186, 17, 32, 77} },
        0x10,
    },
};

static unsigned sts_prefix(unsigned version, unsigned distance)
{
    return version == 4 || distance > STS_PREFIX ? STS_TAIL_PREFIX : STS_PREFIX;
}

static uint32_t sts_reference(const struct sts_row *row, unsigned prefix)
{
    /* Each prefix preserves the opening's Count half and CPU/RCP
       residue. The unposted XOR enters directly at the JR. */
    return row->raw.timed.count[2] + (row->distance ? prefix / 2 : 0);
}

static struct crf_expected sts_expected(const struct sts_row *row, bool immediate)
{
    const struct crf_row *const r = &row->raw;
    const unsigned target = r->target == CRF_DMEM ? CRF_IMEM : r->target;
    if (target == CRF_IMEM && row->post && row->distance) {
        const unsigned distance = row->distance - 1;
        const bool imem = row->post == STS_POST_IMEM;
        const struct sts_response *const table = imem ? sts_imem_posted : sts_dmem_posted;
        const unsigned count = imem ? sizeof sts_imem_posted / sizeof *sts_imem_posted :
                                      sizeof sts_dmem_posted / sizeof *sts_dmem_posted;
        if (distance < count) {
            struct crf_expected expected = table[distance].phase[r->phase];
            if (immediate)
                expected.late += (table[distance].immediate_late >> r->phase) & 1;
            return expected;
        }
    }
    return crf_phase_results[0][target][immediate][r->phase];
}

static unsigned sts_score_visit(struct sts_row *row, uint32_t origin, unsigned prefix)
{
    struct crf_row *const r = &row->raw;
    const struct crf_live *const s = &r->timed;
    const bool xor = r->consumer == STS_XOR;
    const bool immediate = r->consumer == CRF_COPY_NOW || xor;
    const bool gap = r->consumer == CRF_COPY_GAP;
    const uint32_t opening = sts_reference(row, prefix);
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

    const struct crf_expected expected = sts_expected(row, immediate);
    const uint32_t first = xor ? s->first ^ CRF_SENTINEL : s->first;
    if ((immediate && first - opening != expected.first) || (gap && s->gap - opening != expected.late))
        failures |= CRF_BAD_FORWARD;
    if (s->slot - opening != expected.late || s->late - opening != expected.late)
        failures |= CRF_BAD_LATE;
    if (s->target - opening != expected.target_clock)
        failures |= CRF_BAD_TARGET_CLOCK;
    if (r->cycles != expected.cycles + (row->distance ? prefix : 0))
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
        const uint32_t opening = sts_reference(row, sts_prefix(p->version, row->distance));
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
