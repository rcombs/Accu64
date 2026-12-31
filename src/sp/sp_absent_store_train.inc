/* A single close per visit preserves the instruction prefix. */
enum {
    TRAIN_MAGIC = 0x53544c31, /* STL1 */
    TRAIN_PATHS = 2, TRAIN_MODES = 3, TRAIN_ARMS = 4, TRAIN_SOURCES = 3,
    TRAIN_COHORT = TRAIN_ARMS * TRAIN_SOURCES,
    TRAIN_BASE = 0xa4000000 | (MIX_TRAIN_SEED - 4),
    TRAIN_WORDS = 7, TRAIN_MARKER = 0x5b9130e6,
};
enum { TRAIN_ADJACENT, TRAIN_SPLIT, TRAIN_DEPENDENT };
enum { TRAIN_STORE, TRAIN_READ, TRAIN_FIRST, TRAIN_SECOND, TRAIN_ALU, TRAIN_USE, TRAIN_CLOSE };
static const uint8_t train_cuts[] MIX_DATA = {2, 3, 4, 5, 7};
enum { TRAIN_ROWS = TRAIN_PATHS * TRAIN_MODES * sizeof train_cuts * FETCH_PHASES * TRAIN_COHORT };

struct train_case { unsigned path, schedule, cut, phase, stores, source; };
struct train_live {
    struct fetch_live fetch;
    uint32_t readback, alu;
};
struct train_row {
    uint32_t cell, flags, bank[3], stamps[6], body[2], ordered, load, returned;
    uint32_t readback, alu, late, stores[3], refresh;
};
struct train_report {
    struct header h;
    uint32_t origin, restored, mask[2];
    struct train_row rows[TRAIN_ROWS];
    uint32_t backup[TRAIN_WORDS];
};

#include "sp_absent_store_train_grade.h"

#define TRAIN_REPORT (*(struct train_report *)ACCU_SCRATCH(probe_packet))
#define TRAIN_LIVE (*(struct train_live *)FETCH_LIVE_BASE)
static volatile uint32_t *const train_words = (void *)TRAIN_BASE;
extern const uint32_t mix_train_caller[], mix_train_body[], mix_train_branch[];
extern const uint32_t mix_train_seq[], mix_train_jump[], mix_train_ops[];

_Static_assert(offsetof(struct train_report, rows) == 344 && sizeof(struct train_row) == 92 &&
               sizeof TRAIN_REPORT + 64 <= ACCU_probe_packet_BYTES &&
               MIX_FETCH_CALLER_BYTES + sizeof TRAIN_LIVE <= ACCU_semantic_code_BYTES &&
               offsetof(struct train_live, readback) == MIX_TRAIN_READBACK &&
               offsetof(struct train_live, alu) == MIX_TRAIN_ALU_RESULT,
               "STL1 fixed caller, live record and capture");
_Static_assert(MIX_TRAIN_FIRST == MIX_TRAIN_SEED + 4 && MIX_TRAIN_SECOND == MIX_TRAIN_SEED + 8 &&
               TRAIN_BASE + 4 * TRAIN_WORDS < DMEM_CODE - 4, "Disjoint STL1 data and code");

static inline struct train_case train_case(unsigned cell)
{
    struct train_case c;
    c.source = cell % TRAIN_SOURCES;
    cell /= TRAIN_SOURCES;
    c.stores = cell % TRAIN_ARMS;
    cell /= TRAIN_ARMS;
    c.phase = cell % FETCH_PHASES;
    cell /= FETCH_PHASES;
    c.cut = train_cuts[cell % sizeof train_cuts];
    cell /= sizeof train_cuts;
    c.schedule = cell % TRAIN_MODES;
    c.path = cell / TRAIN_MODES;
    return c;
}

static inline unsigned train_word(const uint32_t *site)
{
    return ((uintptr_t)site - (uintptr_t)mix_train_body) / sizeof *site;
}

MIX_CODE static void train_image(uint32_t image[MIX_GATE_CODE_BYTES / 4], struct train_case c)
{
    memcpy(image, mix_train_body, MIX_GATE_CODE_BYTES);
    if (!c.path)
        image[train_word(mix_train_branch)] = 0;
    uint32_t *const body = image + train_word(c.path ? mix_train_jump : mix_train_seq);
    const unsigned split = c.schedule != TRAIN_ADJACENT;
    body[0] = c.stores >= 1 ? mix_train_ops[TRAIN_STORE] : 0;
    body[1] = mix_train_ops[TRAIN_READ];
    body[2 + split] = c.stores >= 2 ? mix_train_ops[TRAIN_FIRST] : 0;
    body[3 + split] = c.stores >= 3 ? mix_train_ops[TRAIN_SECOND] : 0;
    body[split ? 2 : 4] = mix_train_ops[c.schedule == TRAIN_DEPENDENT ? TRAIN_USE : TRAIN_ALU];
    memcpy(body + c.cut, mix_train_ops + TRAIN_CLOSE, 3 * sizeof *body);
}

MIX_CODE static void train_restore(void)
{
    struct train_report *const p = &TRAIN_REPORT;
    for (unsigned i = 0; i < TRAIN_WORDS; ++i)
        train_words[i] = p->backup[i];
    fence();
    restore();
    for (unsigned i = 0; i < TRAIN_WORDS; ++i)
        if (train_words[i] != p->backup[i])
            p->restored |= BAD_GUARD;
    for (unsigned i = 0; i < CODE_WORDS; ++i)
        if ((sp_code - 1)[i] != saved.code[i])
            p->restored |= BAD_GUARD;
    for (unsigned i = 0; i < 5; ++i)
        if ((installed - 1)[i] != saved.words[i])
            p->restored |= BAD_GUARD;
}

MIX_CODE static void train_export(struct accu_result *result)
{
    struct train_report *const p = &TRAIN_REPORT;
    p->h.flags |= p->restored;
    if (p->h.count != p->h.complete)
        p->h.flags |= BAD_SETUP;
    if (!p->h.flags) {
        for (unsigned i = 0; i < p->h.complete; i += TRAIN_COHORT) {
            unsigned latest = 0, earliest = UINT32_MAX;
            for (unsigned j = i; j < i + TRAIN_COHORT; ++j) {
                const struct train_row *const r = &p->rows[j];
                const unsigned lo = r->stamps[0] - r->bank[1], hi = r->stamps[0] - r->bank[0];
                if (lo > latest)
                    latest = lo;
                if (hi < earliest)
                    earliest = hi;
            }
            if (latest > earliest)
                p->h.flags |= BAD_SETUP;
        }
    }
    if (!p->h.flags) {
        for (unsigned i = 0; i < p->h.complete; ++i) {
            struct train_row *const r = &p->rows[i];
            if (!train_timing_matches(r, train_case(r->cell))) {
                r->flags |= BAD_TIMING;
                p->h.flags |= BAD_TIMING;
            }
        }
    }
    const unsigned bytes = offsetof(struct train_report, rows) + p->h.complete * sizeof p->rows[0];
    data_cache_hit_writeback(p, bytes);
    accu_probe_capture(ACCU_SP_RDRAM_ABSENT_SPACING, p, bytes);
    if (result->kind != ACCU_FAULT)
        accu_exact_scored(result, p->h.flags, BAD_TIMING);
}

static inline uint32_t train_initial(unsigned i)
{
    return i == 5 ? (CHECKED_WORD ^ 1) : LOCAL_WORD ^ i;
}

MIX_CODE static unsigned train_visit(struct train_report *p, struct train_row *r, struct train_case c)
{
    struct preflight before;
    if (!fetch_selectors(&p->h.before, &before)) {
        p->h.after = before;
        return BAD_ABSENT;
    }
    uint32_t image[MIX_GATE_CODE_BYTES / 4];
    train_image(image, c);
    sp_code[-1] = sp_code[MIX_GATE_CODE_BYTES / 4] = CHECKED_WORD;
    for (unsigned i = 0; i < MIX_GATE_CODE_BYTES / 4; ++i)
        sp_code[i] = image[i];
    for (unsigned i = 0; i < TRAIN_WORDS; ++i)
        train_words[i] = train_initial(i);
    fence();

    const uintptr_t addresses[] = {TRAIN_BASE + 20, (uintptr_t)installed, (uintptr_t)absent};
    const uint32_t expected = c.source == 2 ? 0 : train_initial(5);
    TRAIN_LIVE = (struct train_live){.fetch = {
        .target = addresses[c.source], .command = TRAIN_MARKER, .set = expected,
        .clear = ~TRAIN_MARKER, .source = TRAIN_BASE + 4,
    }};
    ((void (*)(struct train_live *, uintptr_t, uint32_t, unsigned))MIX_GATE_LAUNCH)
        (&TRAIN_LIVE, DMEM_CODE, p->origin, c.phase);

    const struct fetch_live *const live = &TRAIN_LIVE.fetch;
    memcpy(r->bank, live->bank, sizeof r->bank);
    memcpy(r->stamps, live->stamps, sizeof r->stamps);
    memcpy(r->body, live->body, sizeof r->body);
    r->ordered = live->ordered;
    r->load = live->load;
    r->returned = live->returned;
    r->readback = TRAIN_LIVE.readback;
    r->alu = TRAIN_LIVE.alu;
    r->late = live->value;
    r->refresh = ri[4];

    unsigned flags = 0;
    const uint32_t *const s = r->stamps;
    const unsigned phase_half = s[1] - s[0] - 1, finish_half = s[4] - s[3] - 1;
    if (phase_half > 1 || finish_half > 1 || s[2] - s[0] != 3 || s[5] - s[3] != 3 ||
        (2 * ((s[0] - p->origin) % 3) + phase_half) % FETCH_PHASES != c.phase ||
        r->bank[1] - r->bank[0] > 96 || s[0] - r->bank[1] < FETCH_AGE ||
        r->returned - r->bank[0] > 768 || !(r->bank[2] & REFRESH_BANK) || r->refresh != r->bank[2] ||
        (r->refresh & ~REFRESH_BANK) != (p->h.opening.refresh & ~REFRESH_BANK))
        flags |= BAD_SETUP;
    const unsigned span = r->returned - s[0];
    if (!span || r->body[0] - s[0] >= r->body[1] - s[0] ||
        r->body[1] - s[0] >= s[3] - s[0] ||
        s[5] - s[0] >= r->ordered - s[0] || r->ordered - s[0] >= r->load - s[0] ||
        r->load - s[0] >= span)
        flags |= BAD_EXECUTION;

    const unsigned split = c.schedule != TRAIN_ADJACENT;
    const unsigned slots[] = {0, 2 + split, 3 + split};
    for (unsigned i = 0; i < TRAIN_WORDS; ++i) {
        const uint32_t word = train_words[i];
        uint32_t want = train_initial(i);
        if (i >= 1 && i <= 3) {
            r->stores[i - 1] = word;
            if (c.stores >= i && c.cut > slots[i - 1])
                want = TRAIN_MARKER;
        }
        if (word != want)
            flags |= BAD_GUARD;
    }
    const uint32_t alu = c.cut > (split ? 2u : 4u) ? expected ^ TRAIN_MARKER : ~TRAIN_MARKER;
    if (r->readback != expected || r->alu != alu || r->late != r->stores[0] ||
        !fetch_guarded(image, DMEM_CODE, false))
        flags |= BAD_GUARD;
    for (unsigned i = 0; i < 5; ++i)
        if ((installed - 1)[i] != (CHECKED_WORD ^ i))
            flags |= BAD_GUARD;
    if (!fetch_selectors(&p->h.before, &p->h.after))
        flags |= BAD_ABSENT;
    const struct state after = devices();
    if (!same_setup(&p->h.opening, &after) || p->h.opening.sp != after.sp || p->mask[0] != mi[3])
        flags |= BAD_DEVICE;
    return flags;
}

MIX_CODE static void sp_store_train(struct accu_result *result, unsigned profile)
{
    if (!claim_fixture(result))
        return;
    struct train_report *const p = &TRAIN_REPORT;
    memset(p, 0, sizeof *p);
    p->h = (struct header){.magic = TRAIN_MAGIC, .version = 1, .profile = profile,
                          .count = TRAIN_ROWS, .code_bytes = MIX_GATE_CODE_BYTES};
    p->h.flags = begin_fixture(&p->h, 0, true);
    if (p->h.flags || !accu_rdp_entry_phase(&p->origin)) {
        p->h.flags |= BAD_SETUP;
        train_export(result);
        return;
    }
    p->mask[0] = mi[3];
    for (unsigned i = 0; i < TRAIN_WORDS; ++i)
        p->backup[i] = train_words[i];
    accu_on_cleanup(train_restore);
    accu_after_cleanup(train_export);
    accu_install_code((void *)MIX_GATE_LAUNCH, mix_train_caller, MIX_FETCH_CALLER_BYTES);
    for (unsigned i = 0; i < TRAIN_ROWS; ++i) {
        struct train_row *const r = &p->rows[i];
        r->cell = profile == MIX_TRAIN_REVERSE ? TRAIN_ROWS - 1 - i : i;
        r->flags = train_visit(p, r, train_case(r->cell));
        ++p->h.complete;
        p->h.flags |= r->flags;
        if (r->flags)
            break;
    }
    p->mask[1] = mi[3];
    finish_fixture(&p->h);
    if (p->mask[0] != p->mask[1])
        p->h.flags |= BAD_DEVICE;
}
