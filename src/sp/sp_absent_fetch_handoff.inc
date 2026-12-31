/* A single qualified SAM1 MODE write, with independently timed
 * straight-line and redirected fetch paths. */
#include <string.h>
#include "fault.h"

enum {
    FETCH_MAGIC = 0x53464831, /* SFH1 */
    FETCH_ISSUERS = 3, FETCH_PATHS = 2, FETCH_PHASES = 6, FETCH_ARMS = 4,
    FETCH_IMEM = 0xa4001a00, FETCH_DMEM_SINK = DMEM_PLAN + 0x60,
    FETCH_IMEM_SINK = IMEM_PLAN + 0x60, FETCH_AGE = 384,
    FETCH_LIVE_BASE = MIX_GATE_LAUNCH + MIX_FETCH_CALLER_BYTES,
};
enum { FETCH_NO_WRITE, FETCH_DMEM_WORD, FETCH_IMEM_WORD, FETCH_MODE };
enum { FETCH_CACHED = 2 };
static const uint8_t fetch_gaps[] MIX_DATA = {0, 1, 2, 4};
enum { FETCH_ROWS = FETCH_ISSUERS * FETCH_PATHS * sizeof fetch_gaps * FETCH_PHASES * FETCH_ARMS };

struct fetch_live {
    uint32_t target, command, set, clear, source, ra;
    uint32_t bank[3], stamps[6], body[2], ordered, load, returned, value;
};
struct fetch_row {
    uint32_t issuer, path, phase, gap, arm, flags, entry, target;
    uint32_t bank[3], stamps[6], body[2], ordered, load, returned, value, sinks[2], refresh;
};
struct fetch_report {
    struct header h;
    uint32_t origin, restore, mask[2];
    struct fetch_row rows[FETCH_ROWS];
    uint32_t backup[2][CODE_WORDS], words[2][3];
};
#define FETCH_REPORT (*(struct fetch_report *)ACCU_SCRATCH(probe_packet))
#define FETCH_LIVE (*(struct fetch_live *)FETCH_LIVE_BASE)

#include "sp_absent_fetch_handoff_grade.h"

_Static_assert(sizeof FETCH_REPORT + 64 <= ACCU_probe_packet_BYTES &&
               MIX_FETCH_CALLER_BYTES + sizeof FETCH_LIVE <= ACCU_semantic_code_BYTES &&
               offsetof(struct fetch_live, bank) == MIX_FETCH_EDGE &&
               offsetof(struct fetch_live, stamps) == MIX_FETCH_STAMP &&
               offsetof(struct fetch_live, ordered) == MIX_FETCH_ORDERED &&
               offsetof(struct fetch_live, value) == MIX_FETCH_VALUE &&
               offsetof(struct fetch_report, rows) == 344 && sizeof(struct fetch_row) == 104,
               "SFH1 fixed caller, live record and packet");

extern const uint32_t mix_fetch_caller[], mix_fetch_body[], mix_fetch_branch[], mix_fetch_store[];
extern const uint32_t mix_fetch_seq[], mix_fetch_jump[], mix_fetch_tail[], mix_fetch_end[], mix_fetch_sham[];
bool accu_rdp_entry_phase(uint32_t *origin);

static volatile uint32_t *const fetch_banks[] MIX_DATA = {(void *)DMEM_CODE, (void *)FETCH_IMEM};
static volatile uint32_t *const fetch_sinks[] MIX_DATA = {(void *)(FETCH_DMEM_SINK - 4), (void *)(FETCH_IMEM_SINK - 4)};

MIX_CODE static void fetch_restore(void)
{
    /* Quiesce the upper gate before any restoration writes. */
    mi[0] = (saved.mi & 0x7f) | MI_WMODE_CLR_UPPER;
    fence();
    struct fetch_report *const p = &FETCH_REPORT;
    for (unsigned b = 0; b < 2; ++b) {
        for (unsigned w = 0; w < CODE_WORDS; ++w)
            (fetch_banks[b] - 1)[w] = p->backup[b][w];
        for (unsigned w = 0; w < 3; ++w)
            fetch_sinks[b][w] = p->words[b][w];
    }
    fence();
    restore();
    for (unsigned b = 0; b < 2; ++b) {
        for (unsigned w = 0; w < CODE_WORDS; ++w)
            if ((fetch_banks[b] - 1)[w] != p->backup[b][w])
                p->restore |= BAD_GUARD;
        for (unsigned w = 0; w < 3; ++w)
            if (fetch_sinks[b][w] != p->words[b][w])
                p->restore |= BAD_GUARD;
    }
    for (unsigned w = 0; w < 5; ++w)
        if ((installed - 1)[w] != saved.words[w])
            p->restore |= BAD_GUARD;
}

MIX_CODE static void fetch_export(struct accu_result *result)
{
    struct fetch_report *const p = &FETCH_REPORT;
    p->h.flags |= p->restore;
    if (p->h.count != p->h.complete)
        p->h.flags |= BAD_SETUP;
    if (!p->h.flags) {
        for (unsigned i = 0; i < p->h.complete; i += FETCH_ARMS)
            if (!fetch_common_bank_age(&p->rows[i]))
                p->h.flags |= BAD_SETUP;
    }
    if (!p->h.flags) {
        for (unsigned i = 0; i < p->h.complete; ++i) {
            struct fetch_row *const r = &p->rows[i];
            if (!fetch_timing_matches(r)) {
                r->flags |= BAD_TIMING;
                p->h.flags |= BAD_TIMING;
            }
        }
    }
    const unsigned bytes = offsetof(struct fetch_report, rows) + p->h.complete * sizeof p->rows[0];
    data_cache_hit_writeback(p, bytes);
    accu_probe_capture(ACCU_SP_RDRAM_ABSENT_SPACING, p, bytes);
    if (result->kind != ACCU_FAULT)
        accu_exact_scored(result, p->h.flags, BAD_TIMING);
}

MIX_CODE static bool fetch_selectors(const struct preflight *opening, struct preflight *now)
{
    if (!snapshot_selectors(now) || now->mi != opening->mi)
        return false;
    for (unsigned i = 0; i <= INSTALLED_DEVICES + 1; ++i)
        if (opening->slots[i].type != now->slots[i].type ||
            ((opening->slots[i].mode ^ now->slots[i].mode) & ~(uint32_t)MODE_CURRENT))
            return false;
    return true;
}

static inline unsigned fetch_word_offset(const uint32_t *site)
{
    return ((uintptr_t)site - (uintptr_t)mix_fetch_body) / sizeof *site;
}

MIX_CODE static void fetch_image(uint32_t image[MIX_GATE_CODE_BYTES / 4], unsigned path, unsigned gap, bool sham)
{
    memcpy(image, mix_fetch_body, MIX_GATE_CODE_BYTES);
    if (!path)
        image[fetch_word_offset(mix_fetch_branch)] = 0;
    if (sham)
        image[fetch_word_offset(mix_fetch_store)] = *mix_fetch_sham;
    const unsigned suffix = fetch_word_offset(path ? mix_fetch_jump : mix_fetch_seq);
    const unsigned tail = fetch_word_offset(mix_fetch_tail);
    const unsigned pads = tail - fetch_word_offset(mix_fetch_seq);
    memset(image + suffix + pads, 0, gap * sizeof *image);
    memcpy(image + suffix + pads + gap, mix_fetch_tail, 3 * sizeof *image);
}

MIX_CODE static bool fetch_guarded(const uint32_t image[MIX_GATE_CODE_BYTES / 4], uintptr_t entry, bool cached)
{
    const volatile uint32_t *const code = UncachedAddr((const void *)entry);
    if (!cached && (code[-1] != CHECKED_WORD || code[MIX_GATE_CODE_BYTES / 4] != CHECKED_WORD))
        return false;
    for (unsigned i = 0; i < MIX_GATE_CODE_BYTES / 4; ++i)
        if (image[i] != code[i])
            return false;
    return true;
}

MIX_CODE static unsigned fetch_visit(struct fetch_report *p, struct fetch_row *r)
{
    struct preflight before;
    if (!fetch_selectors(&p->h.before, &before)) {
        p->h.after = before;
        return BAD_ABSENT;
    }

    const bool cached = r->issuer == FETCH_CACHED;
    const uintptr_t entry = cached ? (uintptr_t)ACCU_SCRATCH(sp_absent_mix_code) : (uintptr_t)fetch_banks[r->issuer];
    uint32_t image[MIX_GATE_CODE_BYTES / 4];
    fetch_image(image, r->path, r->gap, r->arm == FETCH_NO_WRITE);
    if (cached) {
        accu_install_code((void *)entry, image, sizeof image);
    } else {
        volatile uint32_t *const code = (void *)entry;
        code[-1] = code[MIX_GATE_CODE_BYTES / 4] = CHECKED_WORD;
        for (unsigned w = 0; w < MIX_GATE_CODE_BYTES / 4; ++w)
            code[w] = image[w];
    }
    for (unsigned b = 0; b < 2; ++b) {
        fetch_sinks[b][0] = CHECKED_WORD;
        fetch_sinks[b][1] = LOCAL_WORD;
        fetch_sinks[b][2] = ~CHECKED_WORD;
    }
    fence();
    const uint32_t targets[] = {FETCH_DMEM_SINK, FETCH_DMEM_SINK, FETCH_IMEM_SINK, MODE};
    FETCH_LIVE = (struct fetch_live){
        .target = targets[r->arm], .command = MODE_WORD,
        .set = (saved.mi & 0x7f) | MI_WMODE_SET_UPPER, .clear = (saved.mi & 0x7f) | MI_WMODE_CLR_UPPER,
        .source = FETCH_DMEM_SINK,
    };
    r->entry = entry;
    r->target = FETCH_LIVE.target;
    ((void (*)(struct fetch_live *, uintptr_t, uint32_t, unsigned))MIX_GATE_LAUNCH)
        (&FETCH_LIVE, entry, p->origin, r->phase);
    memcpy(r->bank, FETCH_LIVE.bank, sizeof r->bank);
    memcpy(r->stamps, FETCH_LIVE.stamps, sizeof r->stamps);
    memcpy(r->body, FETCH_LIVE.body, sizeof r->body);
    r->ordered = FETCH_LIVE.ordered;
    r->load = FETCH_LIVE.load;
    r->returned = FETCH_LIVE.returned;
    r->value = FETCH_LIVE.value;
    r->refresh = ri[4];

    unsigned flags = 0;
    const uint32_t *const s = r->stamps;
    const unsigned phase_half = s[1] - s[0] - 1, finish_half = s[4] - s[3] - 1;
    if (phase_half > 1 || finish_half > 1 || s[2] - s[0] != 3 || s[5] - s[3] != 3 ||
        (2 * ((s[0] - p->origin) % 3) + phase_half) % FETCH_PHASES != r->phase ||
        r->bank[1] - r->bank[0] > 96 || s[0] - r->bank[1] < FETCH_AGE ||
        r->returned - r->bank[0] > 768 || !(r->bank[2] & REFRESH_BANK) || r->refresh != r->bank[2] ||
        (r->refresh & ~REFRESH_BANK) != (p->h.opening.refresh & ~REFRESH_BANK))
        flags |= BAD_SETUP;
    const unsigned elapsed = r->returned - s[0];
    if (!elapsed || r->body[0] - s[0] >= r->body[1] - s[0] ||
        r->body[1] - s[0] >= s[3] - s[0] ||
        s[5] - s[0] >= r->ordered - s[0] || r->ordered - s[0] >= r->load - s[0] ||
        r->load - s[0] >= elapsed)
        flags |= BAD_EXECUTION;
    for (unsigned b = 0; b < 2; ++b) {
        r->sinks[b] = fetch_sinks[b][1];
        const uint32_t expected = r->arm == FETCH_DMEM_WORD + b ? MODE_WORD : LOCAL_WORD;
        if (r->sinks[b] != expected || fetch_sinks[b][0] != CHECKED_WORD || fetch_sinks[b][2] != ~CHECKED_WORD)
            flags |= BAD_GUARD;
    }
    if (r->value != r->sinks[0] || !fetch_guarded(image, entry, cached))
        flags |= BAD_GUARD;
    for (unsigned w = 0; w < 5; ++w)
        if ((installed - 1)[w] != (CHECKED_WORD ^ w))
            flags |= BAD_GUARD;
    if (!fetch_selectors(&p->h.before, &p->h.after))
        flags |= BAD_ABSENT;
    const struct state after = devices();
    if (!same_setup(&p->h.opening, &after) || p->h.opening.sp != after.sp || p->mask[0] != mi[3])
        flags |= BAD_DEVICE;
    return flags;
}

MIX_CODE static void sp_fetch_handoff(struct accu_result *result, unsigned profile)
{
    if (!claim_fixture(result))
        return;
    struct fetch_report *const p = &FETCH_REPORT;
    memset(p, 0, sizeof *p);
    p->h = (struct header){.magic = FETCH_MAGIC, .version = 1, .profile = profile,
                          .count = FETCH_ROWS, .code_bytes = MIX_GATE_CODE_BYTES};
    p->h.flags = begin_fixture(&p->h, 0, false);
    if (p->h.flags || !accu_rdp_entry_phase(&p->origin)) {
        p->h.flags |= BAD_SETUP;
        fetch_export(result);
        return;
    }
    p->mask[0] = mi[3];
    for (unsigned b = 0; b < 2; ++b) {
        for (unsigned w = 0; w < CODE_WORDS; ++w)
            p->backup[b][w] = (fetch_banks[b] - 1)[w];
        for (unsigned w = 0; w < 3; ++w)
            p->words[b][w] = fetch_sinks[b][w];
    }
    accu_on_cleanup(fetch_restore);
    accu_after_cleanup(fetch_export);
    accu_install_code((void *)MIX_GATE_LAUNCH, mix_fetch_caller, MIX_FETCH_CALLER_BYTES);
    for (unsigned i = 0; i < FETCH_ROWS; ++i) {
        unsigned cell = profile == MIX_FETCH_REVERSE ? FETCH_ROWS - 1 - i : i;
        struct fetch_row *const r = &p->rows[i];
        r->arm = cell % FETCH_ARMS;
        cell /= FETCH_ARMS;
        r->phase = cell % FETCH_PHASES;
        cell /= FETCH_PHASES;
        r->gap = fetch_gaps[cell % sizeof fetch_gaps];
        cell /= sizeof fetch_gaps;
        r->path = cell % FETCH_PATHS;
        r->issuer = cell / FETCH_PATHS;
        r->flags = fetch_visit(p, r);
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
