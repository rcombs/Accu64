enum {
    SUPPLY_MAGIC = 0x4c435331, /* LCS1 */
    SUPPLY_ISSUERS = 4, SUPPLY_ARMS = 4, SUPPLY_PAIRS = 2,
    /* The uncached-RDRAM instruction prefix is longer than RIP1's SP prefix. */
    SUPPLY_SENTINEL = 0x47a68231, SUPPLY_MAX_AGE = 1024,
    ACCU_lw_supply_code_OFFSET = 0x2ab00,
    ACCU_lw_supply_code_BYTES = MIX_GATE_CODE_BYTES,
};
enum { SUPPLY_HOT, SUPPLY_UNCACHED, SUPPLY_SP, SUPPLY_COLD };
enum { SUPPLY_STORE, SUPPLY_OR, SUPPLY_OR_USE, SUPPLY_BRANCH, SUPPLY_BRANCH_USE, SUPPLY_CLOSE };
static const uint8_t supply_alu_cuts[] MIX_DATA = {0, 1, 2, 3, 5};
static const uint8_t supply_branch_cuts[] MIX_DATA = {3, 5};
enum {
    SUPPLY_ALU_ROWS = SUPPLY_ISSUERS * sizeof supply_alu_cuts * FETCH_PHASES * 4 * SUPPLY_ARMS,
    SUPPLY_ROWS = SUPPLY_ALU_ROWS + SUPPLY_ISSUERS * sizeof supply_branch_cuts * FETCH_PHASES * 4 * SUPPLY_PAIRS,
};

struct supply_case {
    unsigned issuer, cut, phase;
    bool mapped, store, gap, use, branch;
};
struct supply_live {
    struct rip_live base;
    uint32_t cold;
};
struct supply_row {
    uint32_t cell, flags, bank[3], stamps[6], body[2], ordered, load, returned;
    uint32_t fetched, consumed, prime, late, store, refresh, entry;
};
struct supply_report {
    struct header h;
    uint32_t origin, restored, mask[2];
    struct supply_row rows[SUPPLY_ROWS];
    uint32_t backup[2][RIP_WORDS], ram_code[CODE_WORDS];
};

#define SUPPLY_REPORT (*(struct supply_report *)ACCU_SCRATCH(probe_packet))
#define SUPPLY_LIVE (*(struct supply_live *)(MIX_GATE_LAUNCH + MIX_SUPPLY_CALLER_BYTES))
#define SUPPLY_CODE (ACCU_SCRATCH_BASE + ACCU_lw_supply_code_OFFSET)
static volatile uint32_t *const supply_ram_code = (void *)(SUPPLY_CODE | 0x20000000);
extern const uint32_t mix_supply_caller[], mix_supply_body[], mix_supply_ops[];

ACCU_SCRATCH_CHECK(lw_supply_code, MIX_GATE_CODE_BYTES, 32);
ACCU_SCRATCH_BEFORE(lw_supply_code, probe_packet);
_Static_assert(offsetof(struct supply_report, rows) == 344 && sizeof(struct supply_row) == 92 &&
               sizeof SUPPLY_REPORT + 64 <= ACCU_probe_packet_BYTES &&
               offsetof(struct supply_live, cold) == MIX_SUPPLY_COLD &&
               MIX_SUPPLY_CALLER_BYTES + sizeof SUPPLY_LIVE <= ACCU_semantic_code_BYTES,
               "LCS1 packet and caller live record");
_Static_assert((SUPPLY_CODE & 0x1ffff800) == (SRT_DATA & 0x1ffff800) &&
               ((SUPPLY_CODE + MIX_GATE_CODE_BYTES) & 0x1ffff800) == (SRT_DATA & 0x1ffff800) &&
               (SRT_DATA & 0x1fffffff) + RIP_WORDS * 4 < (SUPPLY_CODE & 0x1fffffff) - 4 &&
               ((SUPPLY_CODE & 0x3fff) >= (MIX_GATE_LAUNCH & 0x3fff) + MIX_SUPPLY_CALLER_BYTES) &&
               MIX_SUPPLY_LW_PC + 4 == MIX_SUPPLY_NEXT_LINE && MIX_SUPPLY_NEXT_LINE % 32 == 0,
               "Disjoint same-page code, data, and caller instruction lines");

static inline struct supply_case supply_case(unsigned cell)
{
    struct supply_case c = {.branch = cell >= SUPPLY_ALU_ROWS};
    if (c.branch)
        cell -= SUPPLY_ALU_ROWS;
    c.use = cell % 2;
    cell /= 2;
    if (!c.branch) {
        c.gap = cell % 2;
        cell /= 2;
    }
    c.store = cell % 2;
    cell /= 2;
    c.mapped = cell % 2;
    cell /= 2;
    c.phase = cell % FETCH_PHASES;
    cell /= FETCH_PHASES;
    const unsigned cuts = c.branch ? sizeof supply_branch_cuts : sizeof supply_alu_cuts;
    c.cut = c.branch ? supply_branch_cuts[cell % cuts] : supply_alu_cuts[cell % cuts];
    c.issuer = cell / cuts;
    return c;
}

static inline uintptr_t supply_entry(unsigned issuer)
{
    return issuer == SUPPLY_SP ? DMEM_CODE : issuer == SUPPLY_UNCACHED ? SUPPLY_CODE | 0x20000000 : SUPPLY_CODE;
}

#include "sp_absent_lw_supply_grade.h"

MIX_CODE static void supply_image(uint32_t image[MIX_GATE_CODE_BYTES / 4], struct supply_case c)
{
    memcpy(image, mix_supply_body, MIX_GATE_CODE_BYTES);
    uint32_t *const lw = image + MIX_SUPPLY_LW_PC / 4;
    if (c.store)
        lw[-1] = mix_supply_ops[SUPPLY_STORE];
    if (c.branch) {
        lw[1] = mix_supply_ops[c.use ? SUPPLY_BRANCH_USE : SUPPLY_BRANCH];
        lw[2] = mix_supply_ops[SUPPLY_OR];
    } else {
        lw[1 + c.gap] = mix_supply_ops[c.use ? SUPPLY_OR_USE : SUPPLY_OR];
    }
    memcpy(lw + c.cut, mix_supply_ops + SUPPLY_CLOSE, 3 * sizeof *lw);
}

MIX_CODE static void supply_restore(void)
{
    struct supply_report *const p = &SUPPLY_REPORT;
    for (unsigned space = 0; space < 2; ++space)
        for (unsigned i = 0; i < RIP_WORDS; ++i)
            rip_targets[space][i] = p->backup[space][i];
    accu_install_code((void *)SUPPLY_CODE, p->ram_code + 1, MIX_GATE_CODE_BYTES);
    supply_ram_code[-1] = p->ram_code[0];
    supply_ram_code[MIX_GATE_CODE_BYTES / 4] = p->ram_code[CODE_WORDS - 1];
    fence();
    restore();
    for (unsigned space = 0; space < 2; ++space)
        for (unsigned i = 0; i < RIP_WORDS; ++i)
            if (rip_targets[space][i] != p->backup[space][i])
                p->restored |= BAD_GUARD;
    for (unsigned i = 0; i < CODE_WORDS; ++i)
        if ((sp_code - 1)[i] != saved.code[i] || (supply_ram_code - 1)[i] != p->ram_code[i])
            p->restored |= BAD_GUARD;
    for (unsigned i = 0; i < 5; ++i)
        if ((installed - 1)[i] != saved.words[i])
            p->restored |= BAD_GUARD;
}

MIX_CODE static void supply_export(struct accu_result *result)
{
    struct supply_report *const p = &SUPPLY_REPORT;
    p->h.flags |= p->restored;
    if (p->h.count != p->h.complete)
        p->h.flags |= BAD_SETUP;
    if (!p->h.flags) {
        for (unsigned i = 0; i < p->h.complete; i += SUPPLY_PAIRS) {
            const struct supply_row *const a = &p->rows[i], *const b = a + 1;
            if (a->stamps[0] - a->bank[1] > b->stamps[0] - b->bank[0] ||
                b->stamps[0] - b->bank[1] > a->stamps[0] - a->bank[0])
                p->h.flags |= BAD_SETUP;
        }
    }
    if (!p->h.flags) {
        for (unsigned i = 0; i < p->h.complete; ++i) {
            struct supply_row *const r = &p->rows[i];
            if (!supply_timing_matches(r, supply_case(r->cell))) {
                r->flags |= BAD_TIMING;
                p->h.flags |= BAD_TIMING;
            }
        }
    }
    const unsigned bytes = offsetof(struct supply_report, rows) + p->h.complete * sizeof p->rows[0];
    data_cache_hit_writeback(p, bytes);
    accu_probe_capture(ACCU_SP_RDRAM_ABSENT_SPACING, p, bytes);
    if (result->kind != ACCU_FAULT)
        accu_exact_scored(result, p->h.flags, BAD_TIMING);
}

MIX_CODE static unsigned supply_visit(struct supply_report *p, struct supply_row *r, struct supply_case c)
{
    struct preflight before;
    if (!fetch_selectors(&p->h.before, &before)) {
        p->h.after = before;
        return BAD_ABSENT;
    }
    uint32_t image[MIX_GATE_CODE_BYTES / 4];
    supply_image(image, c);
    const uintptr_t entry = supply_entry(c.issuer);
    volatile uint32_t *const code = c.issuer == SUPPLY_SP ? sp_code : supply_ram_code;
    *(volatile uint32_t *)((uintptr_t)code - 4) = code[MIX_GATE_CODE_BYTES / 4] = CHECKED_WORD;
    if (c.issuer == SUPPLY_SP) {
        for (unsigned i = 0; i < MIX_GATE_CODE_BYTES / 4; ++i)
            code[i] = image[i];
    } else {
        accu_install_code((void *)SUPPLY_CODE, image, sizeof image);
    }
    for (unsigned space = 0; space < 2; ++space)
        for (unsigned i = 0; i < RIP_WORDS; ++i)
            rip_targets[space][i] = rip_seed[i];
    fence();
    const uintptr_t demand = c.mapped ? SRT_DATA + 4 : RIP_LOCAL + 4;
    SUPPLY_LIVE = (struct supply_live){.base.train.fetch = {
        .target = demand, .command = SRT_START_WORD, .set = rip_seed[2], .clear = SUPPLY_SENTINEL, .source = SRT_DATA,
    }, .cold = c.issuer == SUPPLY_COLD};
    ((void (*)(struct supply_live *, uintptr_t, uint32_t, unsigned))MIX_GATE_LAUNCH)
        (&SUPPLY_LIVE, entry, p->origin, c.phase);

    const struct fetch_live *const live = &SUPPLY_LIVE.base.train.fetch;
    memcpy(r->bank, live->bank, sizeof r->bank);
    memcpy(r->stamps, live->stamps, sizeof r->stamps);
    memcpy(r->body, live->body, sizeof r->body);
    r->ordered = live->ordered;
    r->load = live->load;
    r->returned = live->returned;
    r->fetched = SUPPLY_LIVE.base.train.readback;
    r->consumed = SUPPLY_LIVE.base.train.alu;
    r->prime = SUPPLY_LIVE.base.prime;
    r->late = live->value;
    r->refresh = ri[4];
    r->entry = entry;

    unsigned flags = 0;
    const uint32_t *const s = r->stamps;
    const unsigned half = s[1] - s[0] - 1, end_half = s[4] - s[3] - 1;
    if (half > 1 || end_half > 1 || s[2] - s[0] != 3 || s[5] - s[3] != 3 ||
        (2 * ((s[0] - p->origin) % 3) + half) % FETCH_PHASES != c.phase ||
        r->bank[1] - r->bank[0] > 96 || s[0] - r->bank[1] < FETCH_AGE ||
        r->returned - r->bank[0] > SUPPLY_MAX_AGE || !(r->bank[2] & REFRESH_BANK) || r->refresh != r->bank[2] ||
        (r->refresh & ~REFRESH_BANK) != (p->h.opening.refresh & ~REFRESH_BANK))
        flags |= BAD_SETUP;
    if (r->body[1] - s[0] <= r->body[0] - s[0] || r->body[1] - s[0] > s[3] - s[0] ||
        s[5] - s[0] >= r->ordered - s[0] || r->ordered - s[0] >= r->load - s[0] ||
        r->load - s[0] >= r->returned - s[0])
        flags |= BAD_EXECUTION;

    const uint32_t wanted_store = c.store ? SRT_START_WORD : rip_seed[1];
    for (unsigned space = 0; space < 2; ++space) {
        for (unsigned i = 0; i < RIP_WORDS; ++i) {
            const uint32_t word = rip_targets[space][i];
            const bool written = space == 1 && i == 1;
            if (written)
                r->store = word;
            if (word != (written ? wanted_store : rip_seed[i]))
                flags |= BAD_GUARD;
        }
    }
    if (!supply_values_match(r, c) || !fetch_guarded(image, entry, false))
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

MIX_CODE static void sp_lw_supply(struct accu_result *result, unsigned profile)
{
    if (!claim_fixture(result))
        return;
    struct supply_report *const p = &SUPPLY_REPORT;
    memset(p, 0, sizeof *p);
    p->h = (struct header){.magic = SUPPLY_MAGIC, .version = 1, .profile = profile,
                          .count = SUPPLY_ROWS, .code_bytes = MIX_GATE_CODE_BYTES};
    p->h.flags = begin_fixture(&p->h, 0, true);
    if (p->h.flags || !accu_rdp_entry_phase(&p->origin)) {
        p->h.flags |= BAD_SETUP;
        supply_export(result);
        return;
    }
    p->mask[0] = mi[3];
    data_cache_hit_writeback_invalidate((void *)(SUPPLY_CODE - 4), CODE_WORDS * 4);
    data_cache_hit_writeback_invalidate((void *)((SRT_DATA - 4) & ~0x20000000u), sizeof rip_seed);
    for (unsigned i = 0; i < CODE_WORDS; ++i)
        p->ram_code[i] = (supply_ram_code - 1)[i];
    for (unsigned space = 0; space < 2; ++space)
        for (unsigned i = 0; i < RIP_WORDS; ++i)
            p->backup[space][i] = rip_targets[space][i];
    accu_on_cleanup(supply_restore);
    accu_after_cleanup(supply_export);
    accu_install_code((void *)MIX_GATE_LAUNCH, mix_supply_caller, MIX_SUPPLY_CALLER_BYTES);
    for (unsigned i = 0; i < SUPPLY_ROWS; ++i) {
        struct supply_row *const r = &p->rows[i];
        r->cell = profile == MIX_SUPPLY_REVERSE ? SUPPLY_ROWS - 1 - i : i;
        r->flags = supply_visit(p, r, supply_case(r->cell));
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
