#include "sp_ram_turnaround_layout.h"

enum {
    RIP_MAGIC = 0x52495031, /* RIP1 */
    RIP_WORDS = 5, RIP_MAIN_ARMS = 25, RIP_USE_ARMS = 12, RIP_MAX_AGE = 896,
    RIP_LOCAL = 0xa4000180,
};
enum { RIP_SKIP_LEAD, RIP_LOCAL_LEAD, RIP_SAME_WORD, RIP_OTHER_HALF, RIP_OTHER_BEAT };
enum { RIP_SKIP_TAIL, RIP_LOCAL_FIRST, RIP_LOCAL_BOTH, RIP_RAM_FIRST, RIP_RAM_BOTH };
enum { RIP_STORE, RIP_READ, RIP_FIRST, RIP_SECOND, RIP_ALU, RIP_USE, RIP_CLOSE };
enum { RIP_INDEPENDENT, RIP_IMMEDIATE, RIP_ONE_INTERVENING, RIP_TWO_INTERVENING };
static const uint8_t rip_main_cuts[] MIX_DATA = {0, 1, 2, 3, 4, 5, 7};
static const uint8_t rip_use_cuts[] MIX_DATA = {2, 3, 4, 5, 6, 7, 9};
enum {
    RIP_MAIN_ROWS = sizeof rip_main_cuts * FETCH_PHASES * RIP_MAIN_ARMS,
    RIP_ROWS = RIP_MAIN_ROWS + sizeof rip_use_cuts * FETCH_PHASES * RIP_USE_ARMS,
};
static const uint32_t rip_seed[RIP_WORDS] MIX_DATA = SRT_DATA_SEED;
static const uintptr_t rip_leads[] MIX_DATA = {
    RIP_LOCAL + 4, RIP_LOCAL + 4, SRT_DATA + 4, SRT_DATA, SRT_DATA + 8,
};
static volatile uint32_t *const rip_targets[] MIX_DATA = {(void *)(RIP_LOCAL - 4), (void *)(SRT_DATA - 4)};
extern const uint32_t mix_ri_prefix_caller[], mix_ri_prefix_body[], mix_ri_prefix_slots[], mix_ri_prefix_ops[];

struct rip_case { unsigned cut, phase, lead, tail, consumer; bool use_grid; };
struct rip_live {
    struct train_live train;
    uint32_t prime, scratch_s0;
};
struct rip_row {
    uint32_t cell, flags, bank[3], stamps[6], body[2], ordered, load, returned;
    uint32_t readback, alu, prime, late, words[2][3], refresh;
};
struct rip_report {
    struct header h;
    uint32_t origin, restored, mask[2];
    struct rip_row rows[RIP_ROWS];
    uint32_t backup[2][RIP_WORDS];
};

#define RIP_REPORT (*(struct rip_report *)ACCU_SCRATCH(probe_packet))
#define RIP_LIVE (*(struct rip_live *)FETCH_LIVE_BASE)
_Static_assert(offsetof(struct rip_report, rows) == 344 && sizeof(struct rip_row) == 108 &&
               sizeof RIP_REPORT + 64 <= ACCU_probe_packet_BYTES &&
               MIX_FETCH_CALLER_BYTES + sizeof RIP_LIVE <= ACCU_semantic_code_BYTES &&
               offsetof(struct rip_live, prime) == MIX_RI_PREFIX_PRIME &&
               offsetof(struct rip_live, scratch_s0) == MIX_RI_PREFIX_SAVED,
               "RIP1 live record and packet");
_Static_assert(SRT_DATA % 8 == 0 && SRT_DATA % 0x800 >= 4 && SRT_DATA % 0x800 + 16 <= 0x800 &&
               SRT_DATA_OFFSET + 16 <= ACCU_probe_packet_OFFSET && (RIP_LOCAL + 16) < DMEM_CODE - 4,
               "SRT1 scratch row and disjoint SP data and code");

static inline struct rip_case rip_case(unsigned cell)
{
    struct rip_case c = {.consumer = RIP_INDEPENDENT, .use_grid = cell >= RIP_MAIN_ROWS};
    if (c.use_grid) {
        cell -= RIP_MAIN_ROWS;
        c.consumer = cell % 4;
        cell /= 4;
        c.lead = cell % 3;
        c.tail = RIP_RAM_BOTH;
        cell /= 3;
    } else {
        c.tail = cell % 5;
        cell /= 5;
        c.lead = cell % 5;
        cell /= 5;
    }
    c.phase = cell % FETCH_PHASES;
    c.cut = c.use_grid ? rip_use_cuts[cell / FETCH_PHASES] : rip_main_cuts[cell / FETCH_PHASES];
    return c;
}

static inline unsigned rip_first_slot(struct rip_case c)
{
    return c.use_grid ? 5 : 2;
}

static inline bool rip_store_executes(struct rip_case c, unsigned which)
{
    if (!which)
        return c.lead != RIP_SKIP_LEAD && c.cut > 0;
    if (c.tail == RIP_SKIP_TAIL || c.cut <= rip_first_slot(c) + which - 1)
        return false;
    return which == 1 || c.tail == RIP_LOCAL_BOTH || c.tail == RIP_RAM_BOTH;
}

#include "sp_absent_ri_prefix_grade.h"

MIX_CODE static void rip_image(uint32_t image[MIX_GATE_CODE_BYTES / 4], struct rip_case c)
{
    memcpy(image, mix_ri_prefix_body, MIX_GATE_CODE_BYTES);
    const unsigned entry = ((uintptr_t)mix_ri_prefix_slots - (uintptr_t)mix_ri_prefix_body) / sizeof *image;
    uint32_t *const slots = image + entry;
    slots[0] = c.lead != RIP_SKIP_LEAD ? mix_ri_prefix_ops[RIP_STORE] : 0;
    slots[1] = mix_ri_prefix_ops[RIP_READ];
    if (c.use_grid) {
        for (unsigned i = 0; i < 3; ++i)
            slots[2 + i] = mix_ri_prefix_ops[c.consumer == i + 1 ? RIP_USE : RIP_ALU];
    }
    slots[rip_first_slot(c)] = c.tail != RIP_SKIP_TAIL ? mix_ri_prefix_ops[RIP_FIRST] : 0;
    slots[rip_first_slot(c) + 1] = c.tail == RIP_LOCAL_BOTH || c.tail == RIP_RAM_BOTH ? mix_ri_prefix_ops[RIP_SECOND] : 0;
    memcpy(slots + c.cut, mix_ri_prefix_ops + RIP_CLOSE, 3 * sizeof *slots);
}

MIX_CODE static void rip_restore(void)
{
    struct rip_report *const p = &RIP_REPORT;
    for (unsigned space = 0; space < 2; ++space)
        for (unsigned i = 0; i < RIP_WORDS; ++i)
            rip_targets[space][i] = p->backup[space][i];
    fence();
    restore();
    for (unsigned space = 0; space < 2; ++space)
        for (unsigned i = 0; i < RIP_WORDS; ++i)
            if (rip_targets[space][i] != p->backup[space][i])
                p->restored |= BAD_GUARD;
    for (unsigned i = 0; i < CODE_WORDS; ++i)
        if ((sp_code - 1)[i] != saved.code[i])
            p->restored |= BAD_GUARD;
    for (unsigned i = 0; i < 5; ++i)
        if ((installed - 1)[i] != saved.words[i])
            p->restored |= BAD_GUARD;
}

MIX_CODE static void rip_export(struct accu_result *result)
{
    struct rip_report *const p = &RIP_REPORT;
    p->h.flags |= p->restored;
    if (p->h.count != p->h.complete)
        p->h.flags |= BAD_SETUP;
    if (!p->h.flags) {
        for (unsigned i = 0; i < p->h.complete;) {
            const unsigned group = p->rows[i].cell < RIP_MAIN_ROWS ? RIP_MAIN_ARMS : RIP_USE_ARMS;
            unsigned latest = 0, earliest = UINT32_MAX;
            for (unsigned j = i; j < i + group; ++j) {
                const struct rip_row *const r = &p->rows[j];
                const unsigned lo = r->stamps[0] - r->bank[1], hi = r->stamps[0] - r->bank[0];
                if (lo > latest)
                    latest = lo;
                if (hi < earliest)
                    earliest = hi;
            }
            if (latest > earliest)
                p->h.flags |= BAD_SETUP;
            i += group;
        }
    }
    if (!p->h.flags) {
        for (unsigned i = 0; i < p->h.complete; ++i) {
            struct rip_row *const r = &p->rows[i];
            if (!rip_timing_matches(r, rip_case(r->cell))) {
                r->flags |= BAD_TIMING;
                p->h.flags |= BAD_TIMING;
            }
        }
    }
    const unsigned bytes = offsetof(struct rip_report, rows) + p->h.complete * sizeof p->rows[0];
    data_cache_hit_writeback(p, bytes);
    accu_probe_capture(ACCU_SP_RDRAM_ABSENT_SPACING, p, bytes);
    if (result->kind != ACCU_FAULT)
        accu_exact_scored(result, p->h.flags, BAD_TIMING);
}

MIX_CODE static unsigned rip_valid(const struct rip_report *p, const struct rip_row *r, unsigned phase)
{
    unsigned flags = 0;
    const uint32_t *const s = r->stamps;
    const unsigned half = s[1] - s[0] - 1, finish_half = s[4] - s[3] - 1;
    if (half > 1 || finish_half > 1 || s[2] - s[0] != 3 || s[5] - s[3] != 3 ||
        (2 * ((s[0] - p->origin) % 3) + half) % FETCH_PHASES != phase ||
        r->bank[1] - r->bank[0] > 96 || s[0] - r->bank[1] < FETCH_AGE ||
        r->returned - r->bank[0] > RIP_MAX_AGE || !(r->bank[2] & REFRESH_BANK) || r->refresh != r->bank[2] ||
        (r->refresh & ~REFRESH_BANK) != (p->h.opening.refresh & ~REFRESH_BANK))
        flags |= BAD_SETUP;
    const unsigned span = r->returned - s[0];
    if (!span || r->body[0] - s[0] >= r->body[1] - s[0] ||
        r->body[1] - s[0] >= s[3] - s[0] ||
        s[5] - s[0] >= r->ordered - s[0] || r->ordered - s[0] >= r->load - s[0] ||
        r->load - s[0] >= span)
        flags |= BAD_EXECUTION;
    return flags;
}

MIX_CODE static unsigned rip_visit(struct rip_report *p, struct rip_row *r, struct rip_case c)
{
    struct preflight before;
    if (!fetch_selectors(&p->h.before, &before)) {
        p->h.after = before;
        return BAD_ABSENT;
    }
    uint32_t image[MIX_GATE_CODE_BYTES / 4];
    rip_image(image, c);
    sp_code[-1] = sp_code[MIX_GATE_CODE_BYTES / 4] = CHECKED_WORD;
    for (unsigned i = 0; i < MIX_GATE_CODE_BYTES / 4; ++i)
        sp_code[i] = image[i];
    for (unsigned space = 0; space < 2; ++space)
        for (unsigned i = 0; i < RIP_WORDS; ++i)
            rip_targets[space][i] = rip_seed[i];
    fence();

    RIP_LIVE = (struct rip_live){.train.fetch = {
        .target = SRT_DATA + 4, .command = SRT_START_WORD, .set = c.tail >= RIP_RAM_FIRST ? SRT_DATA : RIP_LOCAL,
        .clear = rip_leads[c.lead], .source = SRT_DATA,
    }};
    ((void (*)(struct rip_live *, uintptr_t, uint32_t, unsigned))MIX_GATE_LAUNCH)
        (&RIP_LIVE, DMEM_CODE, p->origin, c.phase);

    const struct fetch_live *const live = &RIP_LIVE.train.fetch;
    memcpy(r->bank, live->bank, sizeof r->bank);
    memcpy(r->stamps, live->stamps, sizeof r->stamps);
    memcpy(r->body, live->body, sizeof r->body);
    r->ordered = live->ordered;
    r->load = live->load;
    r->returned = live->returned;
    r->readback = RIP_LIVE.train.readback;
    r->alu = RIP_LIVE.train.alu;
    r->late = live->value;
    r->prime = RIP_LIVE.prime;
    r->refresh = ri[4];

    unsigned flags = rip_valid(p, r, c.phase);
    for (unsigned space = 0; space < 2; ++space) {
        for (unsigned i = 0; i < 3; ++i)
            r->words[space][i] = rip_targets[space][i + 1];
        if (rip_targets[space][0] != rip_seed[0] || rip_targets[space][4] != rip_seed[4])
            flags |= BAD_GUARD;
    }
    if (!rip_values_match(r, c) || !fetch_guarded(image, DMEM_CODE, false))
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

MIX_CODE static void sp_ri_prefix(struct accu_result *result, unsigned profile)
{
    if (!claim_fixture(result))
        return;
    struct rip_report *const p = &RIP_REPORT;
    memset(p, 0, sizeof *p);
    p->h = (struct header){.magic = RIP_MAGIC, .version = 1, .profile = profile,
                          .count = RIP_ROWS, .code_bytes = MIX_GATE_CODE_BYTES};
    p->h.flags = begin_fixture(&p->h, 0, true);
    if (p->h.flags || !accu_rdp_entry_phase(&p->origin)) {
        p->h.flags |= BAD_SETUP;
        rip_export(result);
        return;
    }
    p->mask[0] = mi[3];
    for (unsigned space = 0; space < 2; ++space)
        for (unsigned i = 0; i < RIP_WORDS; ++i)
            p->backup[space][i] = rip_targets[space][i];
    accu_on_cleanup(rip_restore);
    accu_after_cleanup(rip_export);
    accu_install_code((void *)MIX_GATE_LAUNCH, mix_ri_prefix_caller, MIX_FETCH_CALLER_BYTES);
    for (unsigned i = 0; i < RIP_ROWS; ++i) {
        struct rip_row *const r = &p->rows[i];
        r->cell = profile == MIX_RI_PREFIX_REVERSE ? RIP_ROWS - 1 - i : i;
        r->flags = rip_visit(p, r, rip_case(r->cell));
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
