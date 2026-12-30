#include "ifetch_sp_cart_pipeline_layout.h"

/* Halted IMEM instruction supply around a posted DMEM store and the
   next cartridge word. Instrumented prefixes are separate launches. */
enum {
    CPD_FORWARD = 0x150, CPD_REVERSE,
    CPD_MAGIC = 0x43504431, /* CPD1 */
    CPD_STUB = SCR_IMEM - 32, CPD_SECOND_DEST = SCS_DEST + 512,
    CPD_TOTAL = 4095, CPD_PERIOD = 3944, CPD_QUIET_AGE = 96, CPD_BANK_MARGIN = 48,
    CPD_FIRST = 1, CPD_SECOND = 12, CPD_TRIP = 6,
    CPD_TAIL = CPD_FIRST + CPD_TRIP * SCS_WORDS + 2,
    CPD_IMAGE = CPD_TAIL + 3, CPD_STUB_WORDS = 4,
    CPD_WORD_COUNTS = 5, CPD_GAPS = 3, CPD_LAYOUTS = 2,
};
enum { CPD_REG, CPD_CART, CPD_STORE, CPD_INDEPENDENT, CPD_COPY, CPD_ALU, CPD_ARMS };
enum { CPD_WHOLE, CPD_FETCH, CPD_LOAD, CPD_AFTER, CPD_CUTS };
enum { CPD_LOOP, CPD_STRAIGHT };
enum { CPD_SWEEP_ARMS = 3, CPD_SWEEP_AGES = 7 };
enum {
    CPD_GRID = CPD_LAYOUTS * CPD_GAPS * CPD_ARMS * SCR_PHASES * CPD_WORD_COUNTS,
    CPD_PREFIXES = CPD_LAYOUTS * CPD_GAPS * CPD_SWEEP_ARMS * SCR_PHASES * (CPD_CUTS - 1),
    CPD_PAIRS = CPD_LAYOUTS * CPD_GAPS * SCR_PHASES * 2,
    CPD_HOLDOUTS = CPD_LAYOUTS * SCR_PHASES * 2,
    CPD_BOUNDARIES = CPD_LAYOUTS * CPD_SWEEP_ARMS * CPD_SWEEP_AGES * SCR_PHASES,
    CPD_ROWS = CPD_GRID + CPD_PREFIXES + 2 * CPD_PAIRS + CPD_HOLDOUTS + CPD_BOUNDARIES,
};
enum {
    CPD_OP_ENTRY, CPD_OP_LOAD, CPD_OP_PRIME, CPD_OP_SOURCE, CPD_OP_DEST, CPD_OP_DECREMENT,
    CPD_OP_LOOP, CPD_OP_STORE_DATA, CPD_OP_STORE_PRIME, CPD_OP_ALU, CPD_OP_BRANCH,
    CPD_OP_CUT, CPD_OP_STUB = CPD_OP_CUT + 3,
};

struct cpd_sample {
    uint32_t open[3], close[3], edge[2], ri[2], entry, terminal, drain[2];
    uint32_t data, source, dest, done;
};
struct cpd_live {
    struct cpd_sample sample;
    uint64_t saved[8];
};
struct cpd_visit {
    uint16_t age;
    uint8_t layout, gap, arm, words, cut, phase, repeated, stub;
    uint16_t cut_slot;
};
struct cpd_row {
    struct cpd_visit visit;
    uint32_t flags, actual_phase, coverage, sp, pi, first, last;
    struct cpd_sample s;
};
struct cpd_packet {
    struct spa_header header;
    struct scs_cart_timing pi;
    struct accu_cart_identity identity;
    uint32_t origin, count, expected, qualified_cart, row_bytes, horizontal[2];
    struct cpd_row rows[CPD_ROWS];
};

#define CPD_PACKET (*(struct cpd_packet *)ACCU_SCRATCH(probe_packet))
#define CPD_LIVE (*(struct cpd_live *)ACCU_SCRATCH(scr_live))
extern const uint32_t cpd_runner[], cpd_ops[];

_Static_assert(offsetof(struct cpd_sample, close) == CPD_CLOSE &&
               offsetof(struct cpd_sample, entry) == CPD_ENTRY &&
               offsetof(struct cpd_sample, drain) == CPD_DRAIN &&
               offsetof(struct cpd_sample, done) == CPD_DONE &&
               offsetof(struct cpd_live, saved) == CPD_SAVED &&
               sizeof CPD_LIVE <= sizeof SCR_LIVE &&
               sizeof(struct cpd_row) == 112 && offsetof(struct cpd_packet, rows) == 176 &&
               sizeof CPD_PACKET <= ACCU_probe_packet_BYTES - 64 &&
               SCR_IMEM + CPD_IMAGE * 4 <= 0xa4002000 &&
               CPD_STUB + CPD_STUB_WORDS * 4 <= SCR_IMEM &&
               SCS_DEST + (SCS_WORDS + 1) * 4 < CPD_SECOND_DEST - 4 &&
               CPD_SECOND_DEST + (SCS_WORDS + 1) * 4 < SCR_DMEM,
               "CPD1 uses separate IMEM and guarded DMEM ranges and fixed wire offsets");

static bool cpd_loads(unsigned arm)
{
    return arm == CPD_CART || arm == CPD_INDEPENDENT || arm == CPD_COPY || arm == CPD_ALU;
}

static bool cpd_stores(unsigned arm)
{
    return arm == CPD_STORE || arm == CPD_INDEPENDENT || arm == CPD_COPY;
}

#include "ifetch_sp_cart_pipeline_timing.h"

static uint32_t cpd_branch(unsigned op, unsigned from, unsigned to)
{
    return (cpd_ops[op] & 0xffff0000u) | (uint16_t)(to - from - 1);
}

static unsigned cpd_trip(uint32_t *code, unsigned slot, const struct cpd_visit *visit)
{
    const unsigned arm = visit->arm;
    code[slot] = cpd_ops[cpd_loads(arm) ? CPD_OP_LOAD : CPD_OP_PRIME];
    code[slot + 1] = cpd_ops[CPD_OP_SOURCE];
    code[slot + 2] = cpd_ops[CPD_OP_DEST];
    unsigned store = slot + CPD_TRIP - 1;
    if (visit->layout == CPD_LOOP) {
        code[slot + 3] = cpd_ops[CPD_OP_DECREMENT];
        code[slot + 4] = cpd_branch(CPD_OP_LOOP, slot + 4, CPD_SECOND - visit->gap);
        code[slot + 6] = cpd_branch(CPD_OP_BRANCH, slot + 6, CPD_TAIL);
    } else {
        store -= visit->gap;
    }
    if (cpd_stores(arm))
        code[store] = cpd_ops[arm == CPD_COPY ? CPD_OP_STORE_DATA : CPD_OP_STORE_PRIME];
    else if (arm == CPD_ALU)
        code[store] = cpd_ops[CPD_OP_ALU];
    return store;
}

static void cpd_stage(uint32_t code[CPD_IMAGE], struct cpd_visit *visit, bool pair)
{
    memset(code, 0, CPD_IMAGE * sizeof *code);
    code[0] = cpd_ops[CPD_OP_ENTRY];
    const unsigned store = cpd_trip(code, CPD_FIRST, visit);
    unsigned second = CPD_SECOND, cut = CPD_TAIL;
    if (visit->layout == CPD_LOOP) {
        cpd_trip(code, CPD_SECOND, visit);
    } else {
        second = CPD_FIRST + CPD_TRIP;
        for (unsigned i = 1; i < visit->words; ++i)
            cpd_trip(code, CPD_FIRST + CPD_TRIP * i, visit);
        const unsigned exit = CPD_FIRST + CPD_TRIP * visit->words;
        /* Both layouts and all lengths return through the same tail PC. */
        code[exit] = cpd_branch(CPD_OP_BRANCH, exit, CPD_TAIL);
    }
    switch (visit->cut) {
    case CPD_FETCH:
        cut = visit->layout == CPD_LOOP ? second - visit->gap : store + 1;
        break;
    case CPD_LOAD:
        cut = second;
        break;
    case CPD_AFTER:
        cut = second + 1;
        break;
    }
    visit->cut_slot = cut;
    memcpy(code + cut, cpd_ops + CPD_OP_CUT, 3 * sizeof *code);

    volatile uint32_t *const imem = (void *)SCR_IMEM;
    for (unsigned i = 0; i < CPD_IMAGE; ++i)
        imem[i] = code[i];
    volatile uint32_t *const stub = (void *)CPD_STUB;
    for (unsigned i = 0; i < CPD_STUB_WORDS; ++i)
        stub[i] = cpd_ops[CPD_OP_STUB + i];
    for (int i = -1; i <= SCS_WORDS; ++i) {
        scs_dest[i] = ~scs_word(i + 1);
        if (pair)
            ((volatile uint32_t *)CPD_SECOND_DEST)[i] = ~scs_word(i + 1);
    }
    __asm__ volatile("sync" ::: "memory");
}

static void cpd_verify(struct cpd_row *row, const uint32_t code[CPD_IMAGE],
                       const struct scs_cart_timing *pi, uint32_t dest)
{
    const struct cpd_visit *const v = &row->visit;
    const struct cpd_sample *const s = &row->s;
    const unsigned written = v->cut == CPD_WHOLE ? v->words : 1;
    const unsigned inputs = written + (v->cut == CPD_AFTER);
    const uint32_t first = SCS_CART_FIRST + pi->first * SCS_CART_STEP;
    const uint32_t last = cpd_loads(v->arm) ? first + (inputs - 1) * SCS_CART_STEP : SCR_PRIME_WORD;
    if (s->data != last || s->source != pi->cart + 4 * written || s->dest != dest + 4 * written)
        row->flags |= SCR_BAD_WORD;
    volatile const uint32_t *const output = (void *)(uintptr_t)dest;
    row->first = output[0];
    row->last = output[written - 1];
    for (int i = -1; i <= SCS_WORDS; ++i) {
        uint32_t expected = ~scs_word(i + 1);
        if (cpd_stores(v->arm) && i >= 0 && i < (int)written)
            expected = v->arm == CPD_COPY ? first + i * SCS_CART_STEP : SCR_PRIME_WORD;
        if (output[i] != expected)
            row->flags |= SCR_BAD_WORD;
    }
    volatile const uint32_t *const imem = (void *)SCR_IMEM;
    for (unsigned i = 0; i < CPD_IMAGE; ++i)
        if (imem[i] != code[i])
            row->flags |= SCR_BAD_CODE;
    volatile const uint32_t *const stub = (void *)CPD_STUB;
    for (unsigned i = 0; i < CPD_STUB_WORDS; ++i)
        if (stub[i] != cpd_ops[CPD_OP_STUB + i])
            row->flags |= SCR_BAD_CODE;
}

static void cpd_measure(struct cpd_packet *p, struct cpd_row *row, uint32_t dest)
{
    const struct cpd_visit *const v = &row->visit;
    CPD_LIVE.sample = (struct cpd_sample){
        .data = v->words, .source = p->pi.cart, .dest = dest, .drain = {v->age},
    };
    ((void (*)(struct cpd_live *, uintptr_t, uint32_t, unsigned))SCR_RUNNER)
        (&CPD_LIVE, v->stub ? CPD_STUB : SCR_IMEM, p->origin, v->phase);
    row->s = CPD_LIVE.sample;
    const struct cpd_sample *const s = &row->s;
    row->sp = *cbi_sp_status;
    row->pi = *PI_STATUS;
    if (!cbi_halted(row->sp) || (row->pi & 15))
        row->flags |= SCR_BAD_SETUP;
    if (!s->done || !(s->ri[0] & RI_BANK) || !(s->ri[0] & RI_ENABLE) ||
        ((s->ri[0] ^ s->ri[1]) & ~RI_BANK) || s->edge[1] - s->edge[0] > 128) {
        row->flags |= SCR_BAD_EDGE;
        return;
    }
    const unsigned half = s->open[1] - s->open[0] - 1;
    const unsigned close_half = s->close[1] - s->close[0] - 1;
    row->actual_phase = 2 * ((s->open[2] - p->origin) % 3) + half;
    if (half > 1 || s->open[2] - s->open[0] != 4 || row->actual_phase != v->phase)
        row->flags |= SCR_BAD_PHASE;
    const uint32_t entry = s->entry - s->open[2];
    const uint32_t terminal = s->terminal - s->open[2];
    const uint32_t returned = s->close[0] - s->open[2];
    const uint32_t drain = s->drain[1] - s->open[2];
    if (!entry || entry >= terminal || terminal >= returned || returned >= drain ||
        close_half > 1 || s->close[2] - s->close[0] != 3 || drain >= 30000 ||
        s->open[0] - s->edge[1] < v->age)
        row->flags |= CBI_BAD_TIMING;
    if (s->open[0] - s->edge[1] >= CPD_BANK_MARGIN &&
        s->drain[1] - s->edge[0] < CPD_PERIOD - CPD_BANK_MARGIN)
        row->coverage |= CPD_QUIET;
    cpd_grade_duration(row, p->qualified_cart);
}

static struct cpd_visit cpd_case(unsigned index, bool *pair)
{
    static const uint8_t ages[] = {0, 6, 12, 24, 48, 96, 192};
    static const uint8_t arms[] = {CPD_CART, CPD_INDEPENDENT, CPD_COPY};
    struct cpd_visit v = {.age = CPD_QUIET_AGE, .phase = index % SCR_PHASES, .words = 2};
    index /= SCR_PHASES;
    if (index < CPD_GRID / SCR_PHASES) {
        v.arm = index % CPD_ARMS;
        index /= CPD_ARMS;
        v.words = 1u << (index % CPD_WORD_COUNTS);
        index /= CPD_WORD_COUNTS;
        v.gap = index % CPD_GAPS;
        v.layout = index / CPD_GAPS;
        return v;
    }
    index -= CPD_GRID / SCR_PHASES;
    if (index < CPD_PREFIXES / SCR_PHASES) {
        v.cut = 1 + index % (CPD_CUTS - 1);
        index /= CPD_CUTS - 1;
        v.arm = arms[index % CPD_SWEEP_ARMS];
        index /= CPD_SWEEP_ARMS;
        v.gap = index % CPD_GAPS;
        v.layout = index / CPD_GAPS;
        return v;
    }
    index -= CPD_PREFIXES / SCR_PHASES;
    if (index < CPD_PAIRS / SCR_PHASES) {
        *pair = true;
        v.arm = CPD_COPY;
        v.words = index % 2 ? 16 : 2;
        index /= 2;
        v.gap = index % CPD_GAPS;
        v.layout = index / CPD_GAPS;
        return v;
    }
    index -= CPD_PAIRS / SCR_PHASES;
    if (index < CPD_HOLDOUTS / SCR_PHASES) {
        v.arm = CPD_COPY;
        v.words = SCS_WORDS;
        v.stub = index % 2;
        v.layout = index / 2;
        return v;
    }
    index -= CPD_HOLDOUTS / SCR_PHASES;
    v.age = CPD_PERIOD - 360 - ages[index % CPD_SWEEP_AGES];
    index /= CPD_SWEEP_AGES;
    v.arm = arms[index % CPD_SWEEP_ARMS];
    v.layout = index / CPD_SWEEP_ARMS;
    return v;
}

static struct refresh_vi_horizontal cpd_horizontal;

static void cpd_cleanup(void)
{
    scs_restore_pi(&CPD_PACKET.pi);
    refresh_vi_restore_horizontal(&cpd_horizontal);
    spa_cleanup();
}

static void cpd_capture(struct accu_result *result)
{
    struct cpd_packet *const p = &CPD_PACKET;
    if (p->count != p->expected)
        p->header.flags |= SCR_BAD_SETUP;
    if (!scs_check_pi_restore(&p->pi))
        p->header.flags |= SCR_BAD_RESTORE;
    spa_finish(&p->header, result);
    accu_probe_capture(PROBE_ID, p, offsetof(struct cpd_packet, rows) + p->count * sizeof p->rows[0]);
}

static void cpd_grade_pairs(struct cpd_packet *p)
{
    struct cpd_row *pairs[CPD_LAYOUTS][CPD_GAPS][SCR_PHASES][2] = {0};
    for (unsigned i = 1; i < p->count; ++i) {
        struct cpd_row *const r = &p->rows[i];
        const struct cpd_visit *const v = &r->visit;
        if (!v->repeated)
            continue;
        cpd_grade_difference(r - 1, r, 0, CPD_REPEAT);
        p->header.flags |= r->flags;
        struct cpd_row **const lengths = pairs[v->layout][v->gap][v->phase];
        lengths[v->words == 16] = r;
        if (lengths[0] && lengths[1]) {
            const unsigned extra = (lengths[1]->visit.words - lengths[0]->visit.words) * cpd_word_clocks(v);
            /* Check the increment at each repetition independently.
               Array order of these two lengths can run either way. */
            cpd_grade_difference(lengths[0] - 1, lengths[1] - 1, extra, CPD_SLOPE);
            cpd_grade_difference(lengths[0], lengths[1], extra, CPD_SLOPE);
            p->header.flags |= lengths[1][-1].flags | lengths[1]->flags;
        }
    }
}

static void cpd_run(struct accu_result *result, unsigned profile)
{
    if (!spa_selected(profile)) {
        accu_skip(result, ACCU_SKIP_BOOT_FIXTURE);
        return;
    }
    struct cpd_packet *const p = &CPD_PACKET;
    accu_probe_clear_buffers(p, sizeof *p);
    p->header = (struct spa_header){.magic = CPD_MAGIC, .version = 1, .profile = profile, .groups = 1};
    p->expected = CPD_ROWS;
    p->row_bytes = sizeof p->rows[0];
    if (!spa_prepare(result, &p->header, cpd_capture))
        return;

    refresh_vi_match_ntsc(&cpd_horizontal, CPD_TOTAL);
    accu_on_cleanup(cpd_cleanup);
    p->pi.page = SCS_PI_PAGE;
    p->identity = *accu_boot_cart_identity();
    p->qualified_cart = scs_known_cart(p->identity);
    if (!scs_prepare_cart(&p->pi) ||
        !accu_overlay_rom_span(scs_cart_words, SCS_CART_SWEEP_WORDS * sizeof *scs_cart_words) ||
        !accu_rdp_entry_phase(&p->origin)) {
        p->header.flags |= SCR_BAD_SETUP;
        return;
    }
    p->horizontal[0] = refresh_read(0xa440001cu);
    p->horizontal[1] = refresh_read(0xa4400020u);
    if (p->horizontal[0] != CPD_TOTAL || p->horizontal[1] != (CPD_TOTAL << 16 | CPD_TOTAL)) {
        p->header.flags |= SCR_BAD_SETUP;
        return;
    }

    accu_install_code((void *)SCR_RUNNER, cpd_runner, SCR_RUN_BYTES);
    uint32_t code[CPD_IMAGE];
    for (unsigned i = 0; i < CPD_ROWS - CPD_PAIRS; ++i) {
        const unsigned index = profile == CPD_REVERSE ? CPD_ROWS - CPD_PAIRS - 1 - i : i;
        bool pair = false;
        struct cpd_row *const first = &p->rows[p->count++];
        first->visit = cpd_case(index, &pair);
        cpd_stage(code, &first->visit, pair);
        cpd_measure(p, first, SCS_DEST);
        if (pair) {
            /* A new BANK alignment, with the same PI configuration and
               worker image. No cartridge accesses between calls. */
            struct cpd_row *const again = &p->rows[p->count++];
            again->visit = first->visit;
            again->visit.repeated = 1;
            cpd_measure(p, again, CPD_SECOND_DEST);
            if (again->s.done)
                cpd_verify(again, code, &p->pi, CPD_SECOND_DEST);
            p->header.flags |= again->flags;
        }
        if (first->s.done)
            cpd_verify(first, code, &p->pi, SCS_DEST);
        p->header.flags |= first->flags;
        if (p->header.flags & (SCR_BAD_SETUP | SCR_BAD_EDGE | SCR_BAD_CODE))
            break;
    }
    cpd_grade_pairs(p);
}
