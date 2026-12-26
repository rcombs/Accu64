#include "accu64.h"
#include "cpu/count_phase.h"
#include "probe_capture.h"
#include "probe_devices.h"
#include "rdp/rdp_test.h"
#include "rdp/rdp_vi.h"
#include "rdram_fixtures.h"
#include "refresh.h"
#include "refresh_hw.h"
#include "ri_collision_layout.h"
#include "ri_strobe_admission_layout.h"
#include "ri_strobe_drift.h"
#include "scratch_code.h"

#include <stddef.h>

#define RSA_TEXT __attribute__((noipa, section(".text.accu64.after_scopes.final.5.ri_strobe_admission")))
#define RSA_DATA __attribute__((section(".rodata.accu64.after_scopes.final.5.ri_strobe_admission")))
#define ARRAY_COUNT(array) (sizeof(array) / sizeof *(array))

enum {
    ID = 2497, MAGIC = 0x52534131, /* RSA1 */
    RI = 0xa4700010u, RI_SELECT = 0xa470000cu, BANK = 0x10000, ENABLE = 0x20000,
    VI = 0xa4400000u, CONTROL = 0x13016, H_TOTAL = 2047, V_TOTAL = 525, EMPTY = 0x03ff0000,
    PERIOD = 2 * RSA_LINE_PERIOD, ANCHORS = 4, START_LINES = 5, LINE_STEP = 3,
    WITNESS_WIDTH = 96,
    EDGES = 2, BANK_START = -68, BANK_END = 68, BANK_SHOTS = BANK_END - BANK_START + 1,
    BANK_TRAIN = 0, BANK_CHECK, SHAM, SAME, DISPLACED, REMOTE, ARMS,
    RAM_ARMS = ARMS - SHAM,
    FULL_EARLY = 81, FULL_LATE = 65, FULL_AGES = 4 + FULL_EARLY + 5 + FULL_LATE + 4,
    ROWS = EDGES * (BANK_SHOTS + FULL_AGES * RAM_ARMS),
    DATA = RCS_DATA | 0x20000000u, OTHER_DEVICE = 0xa0435080u,
    DATA_WORD = 0x3119ac47, PRIME_WORD = RSA_PRIME_WORD,
    BAD_SETUP = 1, BAD_ANCHOR = 2, BAD_OPENING = 4, BAD_DATA = 8, BAD_RESTORE = 16,
    BAD_FIT = 32, BAD_PREDICTION = 64, BAD_LATENCY = 128, BAD_COVERAGE = 256,
    SCALE = RSA_DRIFT_SCALE, RESIDUES = 3,
    ANCHOR_PAD = 2, TRAIN_PAD = 3, HOLDOUT_PAD = 2,
    QUIET_EARLY = -24, HELD_START = 12, HELD_END = 52, QUIET_LATE = 94,
    RELEASE_MIN = 62, RELEASE_MAX = 86,
};
static const uintptr_t words[] RSA_DATA = {DATA, RCD_SAME_PRIME, RCD_OTHER_PRIME, OTHER_DEVICE};
/* The compact schedule needs an interior visit when the warm BANK fit
 * puts the +14 offer just beyond the held window. The six-clock steps
 * move the offer earlier at the same CPU/RCP residue. Keep the original
 * visits and grade all their independently witnessed timing windows. */
static const int16_t short_ages[] RSA_DATA = {
    -180, -76, -28, -8, -4, 2, 8, 14, 20, 28, 46, 66, 86, 104, 128, 180, 228,
};
static const int16_t sparse_ages[] RSA_DATA = {-180, -132, -96, -72, 28, 34, 40, 46, 52, 128, 144, 180, 228};

struct sample { uint32_t lo, hi, word; };
struct anchor { struct sample old, next; };
struct row {
    uint32_t line, arm, bank;
    int32_t offset;
    uint32_t goal, half, stamps[6], value, prime, prime_lo, prime_hi;
    struct sample before, after;
};
struct packet {
    uint32_t magic, version, stride, profile, expected, count, flags, elapsed;
    uint32_t code, pc, origin, ri, ri_after, select, control, horizontal, vertical, window;
    uint32_t before_data[4], data_live;
    struct anchor before[ANCHORS], after[ANCHORS];
    struct row rows[ROWS];
    struct anchor warmup[EDGES];
};
struct interval { int32_t lo, hi; };
struct model { int32_t drift; struct interval bank[EDGES][RESIDUES]; };
struct calibration {
    int32_t offer;
    uint16_t line;
    uint8_t bank, phase;
    bool next;
};
struct cursor { unsigned lower, upper; };
struct workspace {
    struct packet capture;
    struct model models[RSA_FIT_CAPACITY];
    struct calibration training[EDGES * BANK_SHOTS];
};

#define CODE ACCU_SCRATCH(grant_release_code)
#define WORK (*(struct workspace *)ACCU_SCRATCH(probe_packet))
#define PACKET WORK.capture

extern const uint32_t rsa_image[], rsa_end[], rsa_op[], rsa_sham[];
typedef unsigned sampler(volatile struct row *, uintptr_t, uintptr_t, uintptr_t);

_Static_assert(sizeof(struct row) == RSA_ROW_BYTES &&
               offsetof(struct row, line) == RSA_LINE &&
               offsetof(struct row, bank) == RSA_BANK &&
               offsetof(struct row, offset) == RSA_OFFSET &&
               offsetof(struct row, goal) == RSA_GOAL && offsetof(struct row, half) == RSA_HALF &&
               offsetof(struct row, stamps) == RSA_STAMPS && offsetof(struct row, value) == RSA_VALUE &&
               offsetof(struct row, prime) == RSA_PRIME && offsetof(struct row, prime_lo) == RSA_PRIME_LO &&
               offsetof(struct row, prime_hi) == RSA_PRIME_HI &&
               offsetof(struct row, before.lo) == RSA_BEFORE_LO &&
               offsetof(struct row, before.hi) == RSA_BEFORE_HI &&
               offsetof(struct row, before.word) == RSA_BEFORE_RI &&
               offsetof(struct row, after.lo) == RSA_AFTER_LO &&
               offsetof(struct row, after.hi) == RSA_AFTER_HI &&
               offsetof(struct row, after.word) == RSA_AFTER_RI &&
               sizeof(WORK) <= ACCU_probe_packet_BYTES, "RSA1 packet and post-capture fit");
_Static_assert(START_LINES + LINE_STEP * ROWS < UINT16_MAX, "RSA1 calibration line index");
_Static_assert((DATA & ~0x7ffu) == (RCD_SAME_PRIME & ~0x7ffu) &&
               (DATA & ~0x7ffu) + 0x800 == (RCD_OTHER_PRIME & ~0x7ffu) &&
               (OTHER_DEVICE & 0x1fffffffu) >= ACCU_EXPANSION_BASE,
               "RSA1 row and expansion prime addresses");
ACCU_SCRATCH_BEFORE(grant_release_code, probe_packet);

static uint32_t config(uint32_t ri)
{
    return ri & ~BANK;
}

static RSA_TEXT bool beam(volatile struct packet *p)
{
    volatile uint32_t *const vi = (void *)VI;
    accu_probe_park_ntsc_video();
    vi[7] = H_TOTAL;
    vi[8] = H_TOTAL << 16 | H_TOTAL;
    if (!accu_vi_start_scanout(CONTROL, 0, EMPTY))
        return false;
    p->control = vi[0];
    p->horizontal = vi[7];
    p->vertical = vi[6];
    p->window = vi[10];
    return p->control == CONTROL && p->horizontal == H_TOTAL && p->vertical == V_TOTAL &&
           vi[8] == (H_TOTAL << 16 | H_TOTAL) && !vi[9] && p->window == EMPTY;
}

static RSA_TEXT bool anchors(volatile struct anchor *out, volatile struct anchor *warmup, uint32_t ri)
{
    struct sample previous = {0};
    uint32_t start = TICKS_READ();
    /* Run the same poll through one full transition before using an edge
       in the fit. Keep its timestamps as a cold-to-primed comparison. */
    for (unsigned i = 0; i <= ANCHORS;) {
        struct sample s;
        s.lo = TICKS_READ();
        s.word = refresh_read(RI);
        s.hi = TICKS_READ();
        if (config(s.word) != config(ri) || s.hi - start > 20000)
            return false;
        if (previous.word && ((previous.word ^ s.word) & BANK)) {
            volatile struct anchor *const edge = i ? out + i - 1 : warmup;
            edge->old = previous;
            edge->next = s;
            if (!i)
                start = s.hi;
            ++i;
        }
        previous = s;
        __asm__ volatile(".rept 32\n\tnop\n\t.endr" ::: "memory");
    }
    return true;
}

static RSA_TEXT void restore(void)
{
    volatile struct packet *const p = UncachedAddr(&PACKET);
    if (p->data_live) {
        for (unsigned i = 0; i < ARRAY_COUNT(words); ++i)
            refresh_write(words[i], p->before_data[i]);
        p->data_live = 0;
    }
    accu_probe_restore_video();
}

static int ram_offset(unsigned index)
{
    if (index < 4)
        return sparse_ages[index];
    index -= 4;
    if (index < FULL_EARLY)
        return (int)index - 56;
    index -= FULL_EARLY;
    if (index < 5)
        return sparse_ages[4 + index];
    index -= 5;
    if (index < FULL_LATE)
        return (int)index + 56;
    return sparse_ages[9 + index - FULL_LATE];
}

static RSA_TEXT unsigned shot(volatile struct row *r, uint32_t ri)
{
    const bool bank = r->arm <= BANK_CHECK;
    const bool sham = r->arm == SHAM;
    const uintptr_t prime = r->arm == DISPLACED ? RCD_OTHER_PRIME :
                            r->arm == REMOTE ? OTHER_DEVICE : RCD_SAME_PRIME;
    uint32_t *const op = (uint32_t *)CODE + (rsa_op - rsa_image);
    *(volatile uint32_t *)UncachedAddr(op) = sham ? *rsa_sham : *rsa_op;
    __asm__ volatile("sync" ::: "memory");
    inst_cache_hit_invalidate((void *)((uintptr_t)op & ~31u), 32);
    const unsigned error = ((sampler *)CODE)(r, bank ? RI : DATA, prime, RCD_OTHER_PRIME);
    if (error)
        return error == 2 ? BAD_DATA : BAD_OPENING;
    uint32_t elapsed;
    const volatile uint32_t *const s = r->stamps;
    if (!accu_count_phase_cycles(s, &elapsed) || elapsed > 256 ||
        s[0] != r->goal || s[1] - s[0] - 1 != r->half ||
        r->prime_lo - (r->goal - RSA_PRIME_LEAD) > 1 ||
        r->prime_hi - r->prime_lo > 128 || s[0] - r->prime_hi < 200)
        return BAD_OPENING;
    if (r->prime != PRIME_WORD ||
        (bank ? config(r->value) != config(ri) : r->value != (sham ? PRIME_WORD : DATA_WORD)))
        return BAD_DATA;
    return 0;
}

static RSA_TEXT void collect(volatile struct packet *p, bool compact, bool reverse)
{
    const unsigned ages = compact ? ARRAY_COUNT(short_ages) : FULL_AGES;
    const unsigned pairs = BANK_SHOTS + ages * RAM_ARMS;
    const unsigned count = EDGES * pairs;
    p->expected = count;
    if (!anchors(p->before, &p->warmup[0], p->ri)) {
        p->flags |= BAD_ANCHOR;
        return;
    }
    const volatile struct anchor *const a = &p->before[ANCHORS - 1];
    const uint32_t origin = a->old.lo + (a->next.hi - a->old.lo) / 2;
    for (unsigned i = 0; i < count; ++i) {
        volatile struct row *const r = &p->rows[p->count++];
        const unsigned cell = reverse ? count - 1 - i : i;
        const unsigned phase = cell % EDGES;
        const unsigned pair = cell / EDGES;
        const unsigned bank_index = pair * BANK_SHOTS / pairs;
        if ((pair + 1) * BANK_SHOTS / pairs != bank_index) {
            /* Sample each offset once per polarity, with training and
               holdouts distributed over the span of the RAM visits. */
            const unsigned bank_age = bank_index * 53 % BANK_SHOTS;
            r->offset = BANK_START + (int)bank_age;
            r->arm = bank_age % 5 == 2 ? BANK_CHECK : BANK_TRAIN;
        } else {
            const unsigned index = pair - bank_index;
            const unsigned age = index / RAM_ARMS;
            r->offset = compact ? short_ages[age] : ram_offset(age);
            r->arm = SHAM + index % RAM_ARMS;
        }
        const unsigned line = START_LINES + LINE_STEP * i;
        const unsigned earliest = i ? p->rows[i - 1].line + 2 : line;
        r->line = line < earliest ? earliest : line;
        r->bank = phase;
        const int32_t stamp = r->offset - RSA_ISSUE_SLOT;
        r->goal = origin + r->line * RSA_LINE_PERIOD + (stamp >> 1);
        r->half = stamp & 1;
        p->flags |= shot(r, p->ri);
        if (p->flags)
            break;
        const uint32_t opening = r->goal - (stamp >> 1);
        if (r->line > UINT16_MAX ||
            r->before.hi - (opening - RSA_WITNESS_LEAD) > WITNESS_WIDTH ||
            config(r->before.word) != config(p->ri)) {
            p->flags |= BAD_ANCHOR;
            break;
        }
        if (r->after.hi - (opening + RSA_WITNESS_LAG) > WITNESS_WIDTH ||
            config(r->after.word) != config(p->ri)) {
            p->flags |= BAD_ANCHOR;
            break;
        }
    }
    if (!anchors(p->after, &p->warmup[1], p->ri))
        p->flags |= BAD_ANCHOR;
}

static unsigned residue(const struct packet *p, const struct row *r)
{
    return (2u * (r->stamps[0] - p->origin) + r->half + RSA_ISSUE_SLOT) % RESIDUES;
}

static bool witnessed_edge(const struct row *r)
{
    return (r->before.word ^ r->after.word) & BANK;
}

static bool observed_new(const struct row *r)
{
    return !!(r->value & BANK) == r->bank;
}

static RSA_TEXT unsigned fit(const struct packet *p)
{
    const uint32_t center = p->before[ANCHORS - 1].old.lo +
        (p->before[ANCHORS - 1].next.hi - p->before[ANCHORS - 1].old.lo) / 2;
    struct rsa_clock_anchor a[2 * ANCHORS];
    for (unsigned i = 0; i < 2 * ANCHORS; ++i) {
        const struct anchor *const sample = i < ANCHORS ? &p->before[i] : &p->after[i - ANCHORS];
        const int64_t since = (int32_t)(sample->next.hi - center);
        const int32_t line = (2 * since + (since < 0 ? -PERIOD / 2 : PERIOD / 2)) / PERIOD;
        if ((i && line <= a[i - 1].line) ||
            (i == ANCHORS && line <= (int)p->rows[p->count - 1].line) ||
            !((sample->old.word ^ sample->next.word) & BANK))
            return 0;
        const int64_t nominal = (int64_t)PERIOD * line;
        const int64_t lo = SCALE * (2LL * (int32_t)(sample->old.lo - center) - nominal - ANCHOR_PAD);
        const int64_t hi = SCALE * (2 * since - nominal + ANCHOR_PAD);
        if (lo < INT32_MIN || hi > INT32_MAX || lo > hi)
            return 0;
        a[i] = (struct rsa_clock_anchor){line, lo, hi};
    }
    int32_t low, high;
    if (!rsa_drift_bounds(a, ARRAY_COUNT(a), &low, &high))
        return 0;

    unsigned training = 0;
    for (unsigned i = 0; i < p->count; ++i) {
        const struct row *const r = &p->rows[i];
        if (r->arm == BANK_TRAIN && witnessed_edge(r))
            WORK.training[training++] = (struct calibration){
                r->offset * SCALE, r->line, r->bank, residue(p, r), observed_new(r)
            };
    }

    unsigned complete = 0;
    for (int drift = low; drift <= high; ++drift) {
        int64_t epoch_lo = INT64_MIN, epoch_hi = INT64_MAX;
        for (unsigned i = 0; i < 2 * ANCHORS; ++i) {
            const int64_t shift = (int64_t)a[i].line * drift;
            if (a[i].lo - shift > epoch_lo)
                epoch_lo = a[i].lo - shift;
            if (a[i].hi - shift < epoch_hi)
                epoch_hi = a[i].hi - shift;
        }
        if (epoch_lo > epoch_hi)
            continue;
        struct model *const m = &WORK.models[complete];
        m->drift = drift;
        for (unsigned bank = 0; bank < EDGES; ++bank)
            for (unsigned phase = 0; phase < RESIDUES; ++phase)
                m->bank[bank][phase] = (struct interval){INT32_MIN, INT32_MAX};
        for (unsigned i = 0; i < training; ++i) {
            const struct calibration *const read = &WORK.training[i];
            struct interval *const cut = &m->bank[read->bank][read->phase];
            const int32_t offer = read->offer - read->line * drift;
            if (read->next) {
                if (offer + TRAIN_PAD * SCALE < cut->hi)
                    cut->hi = offer + TRAIN_PAD * SCALE;
            } else if (offer - TRAIN_PAD * SCALE > cut->lo) {
                cut->lo = offer - TRAIN_PAD * SCALE;
            }
        }
        bool valid = true;
        for (unsigned bank = 0; bank < EDGES; ++bank)
            for (unsigned phase = 0; phase < RESIDUES; ++phase) {
                struct interval *const cut = &m->bank[bank][phase];
                valid &= cut->lo != INT32_MIN && cut->hi != INT32_MAX;
                /* A lone RI load samples after its issue slot. The anchor
                   timestamps bracket the external change at a different PC. */
                const int64_t lo = epoch_lo - 24 * SCALE, hi = epoch_hi + 24 * SCALE;
                if (lo > cut->hi || hi < cut->lo) {
                    valid = false;
                    continue;
                }
                if (lo > cut->lo)
                    cut->lo = lo;
                if (hi < cut->hi)
                    cut->hi = hi;
                valid &= cut->lo <= cut->hi;
            }
        complete += valid;
    }
    return complete;
}

static inline int32_t lower_age(const struct model *m, unsigned bank, unsigned phase, int line)
{
    return -(line * m->drift) - m->bank[bank][phase].hi;
}

static inline int32_t upper_age(const struct model *m, unsigned bank, unsigned phase, int line)
{
    return -(line * m->drift) - m->bank[bank][phase].lo;
}

static RSA_TEXT struct interval age(const struct row *r, unsigned phase,
                                   struct cursor *cursor, unsigned count)
{
    const struct model *const models = WORK.models;
    const unsigned bank = r->bank;
    const int line = r->line;
    /* The upper cutoff is a minimum of affine constraints, so lower age
       is convex in drift. Upper age is concave by the same construction.
       Visits increase in line order within each group. Their minimizing
       drift can only increase and their maximizing drift only decrease. */
    unsigned lo = cursor->lower, hi = cursor->upper;
    while (lo + 1 < count &&
           lower_age(&models[lo + 1], bank, phase, line) <= lower_age(&models[lo], bank, phase, line))
        ++lo;
    while (hi && upper_age(&models[hi - 1], bank, phase, line) >= upper_age(&models[hi], bank, phase, line))
        --hi;
    *cursor = (struct cursor){lo, hi};
    const int32_t offer = r->offset * SCALE;
    return (struct interval){offer + lower_age(&models[lo], bank, phase, line),
                             offer + upper_age(&models[hi], bank, phase, line)};
}

static RSA_TEXT unsigned score(const struct packet *p)
{
    const unsigned n = fit(p);
    if (!n)
        return BAD_FIT;

    unsigned failures = 0, predicted[EDGES] = {0};
    unsigned witnessed[EDGES][RAM_ARMS] = {{0}};
    struct cursor cursors[EDGES][RESIDUES];
    for (unsigned bank = 0; bank < EDGES; ++bank)
        for (unsigned phase = 0; phase < RESIDUES; ++phase)
            cursors[bank][phase] = (struct cursor){0, n - 1};
    for (unsigned i = 0; i < p->count; ++i) {
        const struct row *const r = &p->rows[i];
        const bool edge = witnessed_edge(r);
        if (r->arm <= BANK_CHECK && !edge) {
            if (observed_new(r))
                failures |= BAD_PREDICTION;
            continue;
        }
        if (r->arm == BANK_TRAIN)
            continue;
        const unsigned phase = residue(p, r);
        const struct interval when = age(r, phase, &cursors[r->bank][phase], n);
        if (r->arm == BANK_CHECK) {
            if (when.lo > SCALE * HOLDOUT_PAD || when.hi < -SCALE * HOLDOUT_PAD) {
                const bool next = when.lo > SCALE * HOLDOUT_PAD;
                predicted[r->bank] |= 1u << next;
                if (observed_new(r) != next)
                    failures |= BAD_PREDICTION;
            }
            continue;
        }

        uint32_t clocks;
        if (!accu_count_phase_cycles(r->stamps, &clocks))
            return BAD_OPENING;
        unsigned *const seen = &witnessed[r->bank][r->arm - SHAM];
        const bool early = when.hi <= QUIET_EARLY * SCALE;
        const bool late = when.lo >= QUIET_LATE * SCALE;
        const bool held = edge && when.lo >= HELD_START * SCALE && when.hi <= HELD_END * SCALE;
        if (edge)
            *seen |= (unsigned)early | (unsigned)held << 1 | (unsigned)late << 2;
        if (r->arm == SHAM) {
            if (clocks != 3)
                failures |= BAD_LATENCY;
            continue;
        }
        /* The same-slot bypass takes 35 or 36 clocks. Opening a different
           page costs 43 or 44 clocks at the same three CPU/RCP residues. */
        const int quiet = r->arm == DISPLACED || r->arm == REMOTE ?
            43 + (phase == 1) : 36 - (phase == 2);
        const int excess = (int)clocks - quiet;
        if ((early || late) && excess)
            failures |= BAD_LATENCY;
        if (held && (excess <= 0 || when.lo + excess * SCALE > RELEASE_MAX * SCALE ||
                     when.hi + excess * SCALE < RELEASE_MIN * SCALE))
            failures |= BAD_LATENCY;
    }
    for (unsigned bank = 0; bank < EDGES; ++bank) {
        if (predicted[bank] != 3)
            failures |= BAD_COVERAGE;
        for (unsigned arm = 0; arm < RAM_ARMS; ++arm)
            if (witnessed[bank][arm] != 7)
                failures |= BAD_COVERAGE;
    }
    return failures;
}

RSA_TEXT bool accu_ri_strobe_admission(struct accu_result *result, unsigned profile)
{
    const uint32_t start = TICKS_READ();
    volatile struct packet *const p = UncachedAddr(&PACKET);
    accu_probe_clear_buffers(&PACKET, sizeof PACKET);
    p->magic = MAGIC;
    p->version = 3;
    p->stride = sizeof p->rows[0];
    p->profile = profile;
    p->code = (uintptr_t)CODE;
    p->pc = p->code + 4 * (rsa_op - rsa_image);
    p->ri = refresh_read(RI);
    p->select = refresh_read(RI_SELECT);
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    accu_probe_save_video();
    accu_on_cleanup(restore);
    const size_t bytes = (const char *)rsa_end - (const char *)rsa_image;
    uint32_t origin;
    if (!(p->ri & ENABLE) || bytes > ACCU_grant_release_code_BYTES ||
        accu_refresh_devices_busy() || !accu_probe_quiet_ntsc_video() ||
        !accu_rdp_entry_phase(&origin) || !beam(p)) {
        p->flags = BAD_SETUP;
        goto done;
    }
    p->origin = origin;
    for (unsigned i = 0; i < ARRAY_COUNT(words); ++i) {
        data_cache_hit_writeback_invalidate(CachedAddr((void *)(words[i] & ~15u)), 16);
        p->before_data[i] = refresh_read(words[i]);
    }
    p->data_live = 1;
    for (unsigned i = 0; i < ARRAY_COUNT(words); ++i)
        refresh_write(words[i], i ? PRIME_WORD : DATA_WORD);
    accu_install_code(CODE, rsa_image, bytes);
    collect(p, !p->profile || p->profile == RSA_COMPACT, p->profile == RSA_REVERSE);
    for (unsigned i = 0; i < ARRAY_COUNT(words); ++i)
        if (refresh_read(words[i]) != (i ? PRIME_WORD : DATA_WORD))
            p->flags |= BAD_DATA;
done:
    p->ri_after = refresh_read(RI);
    if (p->count != p->expected || config(p->ri) != config(p->ri_after) ||
        p->select != refresh_read(RI_SELECT) || accu_refresh_devices_busy())
        p->flags |= BAD_SETUP;
    restore();
    if (p->count)
        for (unsigned i = 0; i < ARRAY_COUNT(words); ++i)
            if (refresh_read(words[i]) != p->before_data[i])
                p->flags |= BAD_RESTORE;
    if (!p->flags)
        p->flags = score(&PACKET);
    p->elapsed = TICKS_READ() - start;
    if (profile || p->flags) {
        /* Append both diagnostic edges after the last live row. The
           captured row offsets and the installed sampler stay fixed. */
        const size_t body = offsetof(struct packet, rows) + p->count * sizeof p->rows[0];
        volatile struct anchor *const footer = (volatile void *)((volatile char *)p + body);
        for (unsigned i = 0; i < EDGES; ++i)
            footer[i] = p->warmup[i];
        accu_probe_capture(ID, (const void *)p, body + sizeof p->warmup);
    }
    accu_exact(result, p->flags, 0);
    return !p->flags;
}
