#include "pi_domain_release_layout.h"

enum {
    PDR_FORWARD = 4, PDR_REVERSE = 5, PDR_MAGIC = 0x50445231, /* PDR1 */
    PDH_FORWARD = 6, PDH_REVERSE = 7,
    PQC_FORWARD = 8, PQC_REVERSE = 9,
    PDR_DOM2_RLS = DOM1_RLS + 4, PDR_BAD_TIMING = 64, PDR_GUARD = 0x76d8ae31,
};
enum { PDR_NONE, PDR_DOM1, PDR_DOM2, PDR_WRITES };
enum { PDR_CACHED, PDR_IMEM, PDR_RETURN, PDH_STRAIGHT_ARM, PDH_CACHED_SLOT, PDH_CACHED_TARGET,
       PDH_IMEM_SLOT, PDH_IMEM_TARGET, PDH_STRAIGHT_NEAR, PDH_END };
static const uint8_t pdr_tuples[] = {PST_STOCK, PST_LAT_ODD, PST_SLOW};
static const uint8_t pdr_gaps[] = {0, 1, 2, 3, 4, 5, 6, 8, 12, 0, 1, 2};
static const unsigned pdh_gaps[] = {0, 1, 2, 3, 4, 6, 8};
static const unsigned pqc_registers[] = {DOM1_RLS, DOM1_LAT, PDR_DOM2_RLS};
enum { PQC_DEPENDENT, PQC_INDEPENDENT, PQC_GAP, PQC_USES };
enum { PQC_CACHED, PQC_IMEM, PQC_SITES };
enum {
    PDR_CACHED_GAPS = 9, PDR_CELLS_PER_GAP = PRW_PHASES * PDR_WRITES * 2,
    PDR_LONG_CELLS = LEN(pdr_gaps) * PDR_CELLS_PER_GAP,
    PDR_CELLS_PER_TUPLE = PDR_LONG_CELLS + PRW_PHASES * PDR_WRITES,
    PDR_ROWS = LEN(pdr_tuples) * PDR_CELLS_PER_TUPLE,
    PDH_WRITES = 2, PDH_ARM_ROWS = LEN(pdh_gaps) * PRW_PHASES * PDH_WRITES,
    PDH_ROWS = (PDH_END - PDH_STRAIGHT_ARM) * PDH_ARM_ROWS,
    PQC_READS = 2, PQC_TAPS = 2, PQC_GROUP = PQC_USES * PQC_READS,
    PQC_SITE_ROWS = LEN(pqc_registers) * PQC_TAPS * PRW_PHASES * PQC_GROUP,
    PQC_ROWS = PQC_SITES * PQC_SITE_ROWS,
};

struct pdr_case { unsigned tuple, site, gap, phase, write; bool load; };
struct pqc_case { unsigned site, reg, phase, use; bool early, load; };
struct pdr_sample {
    uint32_t stamps[6], edge[2], bank[3], inner[6], word, used, write_value;
};
struct pdr_live { uint32_t before; struct pdr_sample sample; uint32_t after; };
struct pdr_row {
    uint32_t cell, flags, clocks, cached_body_clocks, domain_after, pi, sp, expected;
    struct pdr_sample sample;
};
struct pdr_packet {
    uint32_t magic, version, profile, stride, expected, complete, flags, origin;
    uint32_t gate, cached, imem, cart, word, qualified, restore_armed;
    struct accu_cart_identity identity;
    uint32_t saved[8], restored[8];
    uint32_t imem_saved[PDR_BODY_BYTES / 4], imem_restored[PDR_BODY_BYTES / 4];
    struct prw_state before, after;
    uint32_t observed[LEN(pdr_tuples)][4];
    struct pdr_row rows[PDR_ROWS];
};

#define PDR_PACKET (*(struct pdr_packet *)ACCU_SCRATCH(probe_packet))
#define PDR_LIVE (*(struct pdr_live *)ACCU_SCRATCH(isolated_fill_live))
extern const uint32_t pdr_gate[], pdr_body[], pdr_short[], pdr_writes[], pdr_load[];
extern const uint32_t pdh_body[], pdh_imem_target[], pdh_tap[];
extern const uint32_t pqc_body[], pqc_loads[], pqc_independent[], pqc_keep_seed[];
typedef void pdr_worker(struct pdr_sample *, uintptr_t, uint32_t, unsigned);

_Static_assert(PST_CODE == ACCU_SCRATCH_BASE + ACCU_cache_pressure_code_OFFSET &&
               PST_BODY_OFFSET + PDR_BODY_BYTES <= ACCU_cache_pressure_code_BYTES &&
               !(PDR_BODY_BYTES & 31) && sizeof PDR_LIVE <= ACCU_isolated_fill_live_BYTES &&
               offsetof(struct pdr_sample, stamps[3]) == PST_CLOSE &&
               offsetof(struct pdr_sample, edge) == PST_EDGE && offsetof(struct pdr_sample, bank) == PST_BANK &&
               offsetof(struct pdr_sample, inner) == PDR_INNER && offsetof(struct pdr_sample, word) == PDR_WORD &&
               offsetof(struct pdr_sample, used) == PDR_USED &&
               offsetof(struct pdr_sample, write_value) == PDR_WRITE_VALUE &&
               sizeof(struct pdr_row) == 112 && offsetof(struct pdr_packet, rows) == 600 &&
               PDH_ROWS <= PDR_ROWS && PQC_ROWS <= PDR_ROWS &&
               sizeof PDR_PACKET <= ACCU_probe_packet_BYTES, "PDR1 scratch and capture layout");

static struct pdr_case pdr_describe(unsigned cell, bool horizon)
{
    if (horizon) {
        const unsigned within = cell % PDH_ARM_ROWS;
        return (struct pdr_case){
            0, PDH_STRAIGHT_ARM + cell / PDH_ARM_ROWS, pdh_gaps[within / (PRW_PHASES * PDH_WRITES)],
            within / PDH_WRITES % PRW_PHASES, within % PDH_WRITES, false,
        };
    }
    const unsigned tuple = cell / PDR_CELLS_PER_TUPLE;
    const unsigned within = cell % PDR_CELLS_PER_TUPLE;
    if (within >= PDR_LONG_CELLS) {
        const unsigned short_cell = within - PDR_LONG_CELLS;
        return (struct pdr_case){tuple, PDR_RETURN, 0, short_cell / PDR_WRITES, short_cell % PDR_WRITES, false};
    }
    const unsigned gap_index = within / PDR_CELLS_PER_GAP;
    return (struct pdr_case){
        tuple, gap_index < PDR_CACHED_GAPS ? PDR_CACHED : PDR_IMEM, pdr_gaps[gap_index],
        within / (PDR_WRITES * 2) % PRW_PHASES, within / 2 % PDR_WRITES, within & 1,
    };
}

static bool pdr_profile(unsigned profile)
{
    return profile >= PDR_FORWARD && profile <= PQC_REVERSE;
}

static struct pqc_case pqc_describe(unsigned cell)
{
    const unsigned site = cell / PQC_SITE_ROWS;
    const unsigned within = cell % PQC_SITE_ROWS;
    const unsigned phase = within / PQC_GROUP % PRW_PHASES;
    const unsigned aperture = within / (PQC_GROUP * PRW_PHASES);
    return (struct pqc_case){site, aperture / PQC_TAPS, phase, within / PQC_READS % PQC_USES,
                             aperture & 1, within & 1};
}

static void pdr_restore(void)
{
    struct pdr_packet *const p = &PDR_PACKET;
    if (p->profile < PQC_FORWARD)
        for (unsigned i = 0; i < LEN(p->saved); ++i)
            pi[DOM1_LAT + i] = p->saved[i];
    prw_timing(p->restored);
    accu_probe_restore_sp_video();
}

static void pdr_capture(struct accu_result *result)
{
    struct pdr_packet *const p = &PDR_PACKET;
    if (p->restore_armed) {
        const volatile uint32_t *const imem = (void *)PST_IMEM;
        for (unsigned i = 0; i < LEN(p->imem_restored); ++i)
            p->imem_restored[i] = imem[i];
        if (memcmp(p->saved, p->restored, sizeof p->saved) || (pi[REG_STATUS] & 15) ||
            memcmp(p->imem_saved, p->imem_restored, sizeof p->imem_saved))
            p->flags |= BAD_SETUP;
    }
    if (p->flags && result->kind != ACCU_FAULT)
        accu_exact_scored(result, p->flags, PDR_BAD_TIMING);
    accu_probe_capture(PRW_ID, p, offsetof(struct pdr_packet, rows) + p->complete * sizeof p->rows[0]);
}

static void pdh_program(uint32_t body[PDR_BODY_BYTES / 4], struct pdr_case c)
{
    memcpy(body, pdh_body, PDR_BODY_BYTES);
    if (c.site == PDH_STRAIGHT_ARM || c.site >= PDH_IMEM_SLOT) {
        body[1] = pdh_imem_target[0];
        body[2] = pdh_imem_target[1];
    }
    if (c.site == PDH_STRAIGHT_ARM)
        body[PDH_JUMP / 4] = 0;
    if (c.site == PDH_STRAIGHT_NEAR) {
        body[PDH_JUMP / 4] = *pdh_tap;
        body[PDH_STRAIGHT / 4] = 0;
    }
    if (c.site == PDH_CACHED_SLOT || c.site == PDH_IMEM_SLOT) {
        body[PDH_JUMP / 4 + 1] = *pdh_tap;
        body[PDH_TARGET / 4] = 0;
    }
    if (c.write)
        body[PDH_JUMP / 4 - 1 - c.gap] = pdr_writes[PDR_DOM1 - 1];
}

static void pdr_measure(const struct pdr_packet *p, struct pdr_row *r, const uint32_t body[PDR_BODY_BYTES / 4],
                        uintptr_t entry, unsigned reg, uint32_t operand, unsigned phase, unsigned last)
{
    if (entry == p->cached) {
        accu_install_code((void *)entry, body, PDR_BODY_BYTES);
    } else {
        volatile uint32_t *const target = (void *)entry;
        for (unsigned i = 0; i < PDR_BODY_BYTES / 4; ++i)
            target[i] = body[i];
        __asm__ volatile("sync" ::: "memory");
    }
    struct pdr_live *const live = &PDR_LIVE;
    live->before = PDR_GUARD;
    live->after = ~PDR_GUARD;
    live->sample.write_value = operand;
    ((pdr_worker *)CODE)(&live->sample, entry, p->origin, phase);
    r->sample = live->sample;
    r->pi = pi[REG_STATUS];
    r->sp = *sp;
    r->domain_after = pi[reg];
    if (last == 3) {
        r->sample.inner[4] = r->sample.inner[5] = 0;
        r->sample.used = 0;
    }

    const struct pdr_sample *const s = &r->sample;
    const unsigned half = s->stamps[1] - s->stamps[0] - 1;
    const uint32_t age = s->stamps[2] - s->edge[1];
    const uint32_t window = s->stamps[3] - s->stamps[2];
    if (!accu_count_phase_cycles(s->stamps, &r->clocks) ||
        2 * ((s->stamps[2] - p->origin) % 3) + half != phase ||
        (s->bank[0] ^ s->bank[1]) != RI_BANK || s->bank[1] != s->bank[2] ||
        (s->bank[1] & (RI_BANK | RI_ENABLE)) != (RI_BANK | RI_ENABLE) ||
        ((s->bank[1] ^ p->before.ri) & ~RI_BANK) ||
        !((s->edge[1] - s->edge[0]) && s->edge[1] - s->edge[0] <= 80) ||
        age < PST_LEAD || age > PST_LEAD + 64 || s->stamps[5] - s->edge[0] > PDR_BANK_LIMIT ||
        s->inner[last] - s->stamps[2] > window)
        r->flags |= BAD_PHASE;
    for (unsigned i = 1; i <= last; ++i)
        if (s->inner[i - 1] - s->stamps[2] > s->inner[i] - s->stamps[2])
            r->flags |= BAD_PHASE;
    if (live->before != PDR_GUARD || live->after != ~PDR_GUARD || s->write_value != operand)
        r->flags |= BAD_DATA;
    const volatile uint32_t *const checked = (void *)(entry | 0x20000000u);
    for (unsigned i = 0; i < PDR_BODY_BYTES / 4; ++i)
        if (checked[i] != body[i])
            r->flags |= BAD_DATA;
    if ((r->pi & 15) || r->sp != p->before.sp || (*mi & MI_PI) || r->domain_after != operand)
        r->flags |= BAD_SETUP;
}

static void pdr_visit(const struct pdr_packet *p, struct pdr_row *r, struct pdr_case c)
{
    const uintptr_t entry = c.site == PDR_CACHED ? p->cached : p->imem;
    const unsigned reg = c.write == PDR_DOM2 ? PDR_DOM2_RLS : DOM1_RLS;
    const uint32_t release = c.write == PDR_DOM2 ? p->saved[7] : pst_tuple[pdr_tuples[c.tuple]][3];
    uint32_t body[PDR_BODY_BYTES / 4];
    if (c.site >= PDH_STRAIGHT_ARM)
        pdh_program(body, c);
    else {
        memcpy(body, c.site == PDR_RETURN ? pdr_short : pdr_body, sizeof body);
        if (c.write) {
            const unsigned slot = c.site == PDR_RETURN ? PDR_SHORT_OFFER / 4 : PDR_LOAD_SLOT / 4 - c.gap - 1;
            body[slot] = pdr_writes[c.write - 1];
        }
        if (c.load)
            body[PDR_LOAD_SLOT / 4] = *pdr_load;
    }
    pdr_measure(p, r, body, entry, reg, release, c.phase, c.site == PDR_RETURN ? 3 : 5);
    if (c.site == PDR_CACHED && !accu_count_phase_cycles(r->sample.inner, &r->cached_body_clocks))
        r->flags |= BAD_PHASE;
    const uint32_t word = c.load ? p->word : PST_SEED;
    const uint32_t used = word ^ PST_SALT ^ (c.site >= PDH_STRAIGHT_ARM ? release : 0);
    if (r->sample.word != word || (c.site != PDR_RETURN && r->sample.used != used))
        r->flags |= BAD_DATA;
}

static void pqc_visit(const struct pdr_packet *p, struct pdr_row *r, struct pqc_case c)
{
    const uintptr_t entry = c.site == PQC_IMEM ? p->imem : p->cached;
    const unsigned reg = pqc_registers[c.reg];
    const uint32_t operand = p->saved[reg - DOM1_LAT];
    uint32_t body[PDR_BODY_BYTES / 4];
    memcpy(body, pqc_body, sizeof body);
    if (c.early) {
        body[PQC_EARLY / 4] = *pdh_tap;
        body[PQC_NEAR / 4] = 0;
    }
    if (c.load) {
        body[1] = *pqc_keep_seed;
        body[PQC_LOAD / 4] = pqc_loads[c.reg];
    }
    if (c.use == PQC_INDEPENDENT)
        body[PQC_LOAD / 4 + 1] = *pqc_independent;
    if (c.use == PQC_GAP) {
        body[PQC_LOAD / 4 + 2] = body[PQC_LOAD / 4 + 1];
        body[PQC_LOAD / 4 + 1] = 0;
    }
    pdr_measure(p, r, body, entry, reg, operand, c.phase, 5);
    if (r->sample.word != operand || r->sample.used != (operand ^ PST_SALT))
        r->flags |= BAD_DATA;
}

static bool pdr_reverse(unsigned profile)
{
    return profile == PDR_REVERSE || profile == PDH_REVERSE || profile == PQC_REVERSE;
}

static struct pdr_row *pdr_cell(struct pdr_packet *p, unsigned cell)
{
    return &p->rows[pdr_reverse(p->profile) ? p->expected - 1 - cell : cell];
}

struct pdr_window { unsigned entry, before, body, after, tail; };

static unsigned pdr_imem_entry(unsigned phase)
{
    static const unsigned clocks[] = {89, 88, 90};
    return clocks[phase % LEN(clocks)];
}

static struct pdr_window pdr_reference(struct pdr_case c)
{
    /* These are the six-phase direct SC64 results after keeping the LW
       and consumer PCs fixed. Phase modulo three determines the RCP
       residue. The separate Count half determines raw tap rounding. */
    static const uint8_t cached_release[2][6][3] = {
        {{4, 6, 6}, {4, 4, 5}, {3, 4, 3}, {1, 3, 3}, {1, 1, 2}, {0, 1, 0}},
        {{5, 6, 6}, {5, 5, 4}, {3, 5, 3}, {2, 3, 3}, {2, 2, 1}, {0, 2, 0}},
    };
    static const uint16_t cached_read[][3] = {{215, 214, 214}, {216, 215, 216}, {1212, 1211, 1212}};
    static const uint16_t imem_read[] = {213, 216, 1212};
    const unsigned phase = c.phase % 3;
    const bool stock = pdr_tuples[c.tuple] == PST_STOCK;
    if (c.site == PDR_CACHED) {
        unsigned middle = 16;
        if (c.load) {
            middle += cached_read[c.tuple][phase];
            if (c.write && c.gap < 6)
                middle += cached_release[!stock][c.gap][phase];
        }
        return (struct pdr_window){3, 8, middle, 6, 3};
    }
    if (c.site == PDR_RETURN)
        return (struct pdr_window){pdr_imem_entry(c.phase), 240, 32, 0, 1};

    unsigned middle = 480;
    if (c.write)
        middle += 3;
    if (c.load) {
        middle += imem_read[c.tuple];
        if (c.write && (c.gap == 0 || (c.gap == 1 && stock)))
            middle += 3;
    }
    return (struct pdr_window){pdr_imem_entry(c.phase), 240, middle, 180, 3};
}

static void pdr_grade_row(struct pdr_row *r, struct pdr_case c, bool qualified)
{
    const struct pdr_window w = pdr_reference(c);
    const unsigned early = w.entry + w.before, late = early + w.body;
    const unsigned offsets[] = {
        w.entry, w.entry + (c.site == PDR_CACHED ? 3 : 90), early,
        late, late + (c.site == PDR_CACHED ? 3 : 90), late + w.after,
    };
    const bool score_body = !c.load || qualified;
    const unsigned taps = score_body ? (c.site == PDR_RETURN ? 4 : 6) : 3;
    r->expected = late + w.after + w.tail;
    if (score_body && !accu_timing_in_range(r->clocks, r->expected, r->expected))
        r->flags |= PDR_BAD_TIMING;
    if (score_body && c.site == PDR_CACHED &&
        !accu_timing_in_range(r->cached_body_clocks, w.body, w.body))
        r->flags |= PDR_BAD_TIMING;
    for (unsigned i = 0; i < taps; ++i) {
        const uint32_t observed = r->sample.inner[i] - r->sample.stamps[2];
        const unsigned expected = (offsets[i] + (c.phase & 1)) / 2;
        if (!accu_timing_in_range(observed, expected, expected))
            r->flags |= PDR_BAD_TIMING;
    }
}

static void pdh_grade_row(struct pdr_row *r, struct pdr_case c)
{
    /* Direct SC64 CPU-clock distances from the first IMEM tap.
       Keep the fetch horizon separate from the RLS readback cost. */
    static const struct { uint16_t first, before_read, after_read; } dry[] = {
        [PDH_STRAIGHT_ARM - PDH_STRAIGHT_ARM]  = {720, 780, 891},
        [PDH_CACHED_SLOT - PDH_STRAIGHT_ARM]   = {634, 636, 661},
        [PDH_CACHED_TARGET - PDH_STRAIGHT_ARM] = {633, 635, 660},
        [PDH_IMEM_SLOT - PDH_STRAIGHT_ARM]     = {690, 780, 891},
        [PDH_IMEM_TARGET - PDH_STRAIGHT_ARM]   = {720, 780, 891},
        [PDH_STRAIGHT_NEAR - PDH_STRAIGHT_ARM] = {660, 780, 891},
    };
    const bool cached = c.site == PDH_CACHED_SLOT || c.site == PDH_CACHED_TARGET;
    unsigned fetch = 0, first_extra = 0, read_extra = 0;
    if (c.write) {
        fetch = cached && c.gap <= 1 ? 4 * c.gap : 3;
        first_extra = c.site == PDH_STRAIGHT_NEAR && c.gap == 0;
        read_extra = (c.site == PDH_CACHED_TARGET && c.gap == 0) ||
                     (c.site == PDH_CACHED_SLOT && c.gap == 1);
    }
    const unsigned entry = pdr_imem_entry(c.phase);
    const unsigned site = c.site - PDH_STRAIGHT_ARM;
    const unsigned after_read = entry + fetch + read_extra + dry[site].after_read;
    const unsigned offsets[] = {
        entry, entry + 90, entry + 240,
        entry + fetch + first_extra + dry[site].first,
        entry + fetch + dry[site].before_read, after_read,
    };
    r->expected = after_read + 3;
    if (!accu_timing_in_range(r->clocks, r->expected, r->expected))
        r->flags |= PDR_BAD_TIMING;
    for (unsigned i = 0; i < LEN(offsets); ++i) {
        const unsigned count = (offsets[i] + (c.phase & 1)) / 2;
        if (!accu_timing_in_range(r->sample.inner[i] - r->sample.stamps[2], count, count))
            r->flags |= PDR_BAD_TIMING;
    }
}

static void pqc_grade_row(struct pdr_row *r, struct pqc_case c)
{
    const bool cached = c.site == PQC_CACHED;
    const unsigned entry = cached ? 3 : pdr_imem_entry(c.phase);
    const unsigned instruction = cached ? 1 : 30;
    const unsigned pre = (c.early ? PQC_EARLY : PQC_NEAR) / 4;
    /* All three timing registers have the same return cost. The
       cached immediate use adds one clock. The straight IMEM path
       shows no extra consumer clock at either observed tap spacing. */
    unsigned extra = 0;
    if (c.load)
        extra = 21 + (cached && c.phase % 3 == 1) + (cached && c.use == PQC_DEPENDENT);
    const unsigned post = entry + (PQC_LOAD / 4 + 3) * instruction + extra;
    const unsigned settled = post + 3 * instruction;
    const unsigned offsets[] = {entry, entry + 3 * instruction, entry + 8 * instruction,
                                entry + pre * instruction, post, settled};
    r->expected = settled + 3;
    if (!accu_timing_in_range(r->clocks, r->expected, r->expected))
        r->flags |= PDR_BAD_TIMING;
    for (unsigned i = 0; i < LEN(offsets); ++i) {
        const unsigned count = (offsets[i] + (c.phase & 1)) / 2;
        if (!accu_timing_in_range(r->sample.inner[i] - r->sample.stamps[2], count, count))
            r->flags |= PDR_BAD_TIMING;
    }
}

static void pdr_grade(struct pdr_packet *p, bool horizon, bool consumer)
{
    for (unsigned cell = 0; cell < p->expected;) {
        const unsigned members = consumer ? PQC_GROUP : horizon ? PDH_WRITES :
                                 pdr_describe(cell, false).site == PDR_RETURN ? PDR_WRITES : PDR_WRITES * 2;
        uint32_t lo = 0, hi = UINT32_MAX;
        for (unsigned j = 0; j < members; ++j) {
            struct pdr_row *const r = pdr_cell(p, cell + j);
            const struct pdr_sample *const s = &r->sample;
            const uint32_t a = s->stamps[2] - s->edge[1], b = s->stamps[2] - s->edge[0];
            if (a > lo)
                lo = a;
            if (b < hi)
                hi = b;
            if (consumer) {
                pqc_grade_row(r, pqc_describe(cell + j));
            } else {
                const struct pdr_case visit = pdr_describe(cell + j, horizon);
                if (horizon)
                    pdh_grade_row(r, visit);
                else
                    pdr_grade_row(r, visit, p->qualified);
            }
            p->flags |= r->flags;
        }
        if (lo > hi)
            p->flags |= BAD_PHASE;
        cell += members;
    }
}

static void pdr_test(struct accu_result *result, unsigned profile)
{
    const bool horizon = profile >= PDH_FORWARD;
    const bool consumer = profile >= PQC_FORWARD;
    const bool reverse = pdr_reverse(profile);
    struct pdr_packet *const p = &PDR_PACKET;
    accu_probe_clear_buffers(p, sizeof *p);
    p->magic = PDR_MAGIC;
    p->version = consumer ? 8 : horizon ? 6 : 2;
    p->profile = profile;
    p->stride = sizeof p->rows[0];
    p->expected = consumer ? PQC_ROWS : horizon ? PDH_ROWS : PDR_ROWS;
    p->gate = PST_CODE;
    p->cached = PST_CODE + PST_BODY_OFFSET;
    p->imem = PST_IMEM;
    p->cart = horizon ? 0 : PRW_ROM;
    p->word = horizon ? 0 : PST_ROM_WORD;
    p->identity = *accu_boot_cart_identity();
    p->qualified = p->identity.signature == 0x53437632u && p->identity.firmware_version == 0x00020014u &&
                   p->identity.firmware_revision == 2;
    status_write(C0_STATUS() & ~0xff01u);
    accu_after_cleanup(pdr_capture);
    if (!accu_probe_claim_sp_video(result) || !accu_probe_quiet_ntsc_video()) {
        p->flags |= BAD_SETUP;
        goto done;
    }
    p->before = prw_state();
    if (!prw_quiet(&p->before) || !accu_rdp_entry_phase(&p->origin)) {
        p->flags |= BAD_SETUP;
        goto done;
    }
    prw_timing(p->saved);
    const volatile uint32_t *const imem = (void *)PST_IMEM;
    for (unsigned i = 0; i < LEN(p->imem_saved); ++i)
        p->imem_saved[i] = imem[i];
    p->restore_armed = 1;
    accu_on_cleanup(pdr_restore);
    if (!horizon && *(const volatile uint32_t *)(uintptr_t)p->cart != p->word) {
        p->flags |= BAD_DATA;
        goto done;
    }
    accu_install_code(CODE, pdr_gate, PST_BODY_OFFSET);
    accu_install_code(CODE + PST_BODY_OFFSET, consumer ? pqc_body : horizon ? pdh_body : pdr_body, PDR_BODY_BYTES);
    unsigned current = LEN(pdr_tuples);
    for (unsigned i = 0; i < p->expected; ++i) {
        const unsigned cell = reverse ? p->expected - 1 - i : i;
        struct pdr_row *const r = &p->rows[p->complete];
        r->cell = cell;
        if (consumer) {
            ++p->complete;
            pqc_visit(p, r, pqc_describe(cell));
        } else {
            const struct pdr_case c = pdr_describe(cell, horizon);
            if (current != c.tuple && !pst_apply_tuple(pdr_tuples[c.tuple], p->observed[c.tuple])) {
                p->flags |= BAD_SETUP;
                goto done;
            }
            current = c.tuple;
            ++p->complete;
            pdr_visit(p, r, c);
        }
        p->flags |= r->flags;
    }
    p->after = prw_state();
    if (!prw_quiet(&p->after) || p->before.sp != p->after.sp || (p->before.ri ^ p->after.ri) & ~RI_BANK)
        p->flags |= BAD_SETUP;
done:
    if (!p->flags && p->complete == p->expected)
        pdr_grade(p, horizon, consumer);
    accu_exact_scored(result, p->flags, PDR_BAD_TIMING);
}
