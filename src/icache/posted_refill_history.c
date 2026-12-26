#include "cpu/count_phase.h"
#include "fault.h"
#include "posted_refill_history_layout.h"
#include "probe_capture.h"
#include "probe_devices.h"
#include "rdram_fixtures.h"
#include "refresh.h"
#include "scratch_code.h"
#include "test_policy.h"

#include <rdk.h>
#include <stddef.h>
#include <string.h>

enum {
    ID = 2530, SUCCESSOR_ID = 2543, FIRST_ID = 2852, MAGIC = 0x50504831, /* PPH1 */
    VISITS = 2, LEADS = 2, PHASES = 6, CELLS = 16, SPACINGS = 7, POST_COUNTS = 3,
    SWEEP_CELLS = PHASES * 2 * POST_COUNTS, ROWS = VISITS * LEADS * SPACINGS * SWEEP_CELLS,
    POST_GAP_MAX = 32, CODE_LIMIT = 0xc00, SUCCESSOR_CELLS = PHASES * 4, PRECURSOR_CHOICES = 3, GAP_CHOICES = 5,
    DIRTY_ADVANCE = 22, EMPTY = 0x03ff0000, SHORT_H = 2047,
    ENABLE = 1u << 17, BANK = 1u << 16,
    BAD_SETUP = 1, BAD_ANCHOR = 2, BAD_TAG = 4, BAD_DATA = 8, BAD_COUNT = 16, BAD_COHORT = 32,
    BAD_BANK = 64, SINK_DIRTY = 0x100u << ((PDF_SINK >> 20) & 7),
    FIRST_CELLS = PHASES * 2 * 2,
    RESIDUAL_MODES = 3, RESIDUAL_CELLS = RESIDUAL_MODES * FIRST_CELLS,
    RESIDUAL_SHORT = 2, RESIDUAL_LONG = 3, RESIDUAL_SPLIT = 6,
};

enum successor { ORIGINAL, COLD, RESIDENT, ADMISSION, FIRST_COLD, FIRST_RESIDENT, RESIDUAL_COLD };

struct pph_trace {
    uint32_t origin, counts[6], near, launch, slot, edge[2], gate, ri;
    uint32_t pre[5], post[5], primes[3], backing[4], marker, done, near_slot;
    union { uint32_t admission, sink_status; };
};
struct pph_row {
    uint32_t visit, lead, requested, replace, spacing, conflict, posts, flags;
    uint32_t cycles, prefix, phase, ri_before;
    struct pph_trace trace;
    union { uint32_t gap, hot_stores; };
    uint32_t successor;
};
struct pph_packet {
    uint32_t magic, version, argument, count, expected, stride, flags;
    uint32_t runner, settle, launch, slots, entry, follower, destination, stamp;
    uint32_t demand, victim, precursor, precursor_victim, sink, primes[4];
    uint32_t initial_ri, final_ri, control, hstart, vstart, hsync, vsync, leap, origin, elapsed;
    uint32_t test_id, copied_finish;
    struct pph_row rows[ROWS];
};

#define LIVE (*(struct pph_trace *)(uintptr_t)PDF_LIVE)
#define PACKET (*(struct pph_packet *)ACCU_SCRATCH(probe_packet))
#define PHYS(address) ((address) & 0x1fffffffu)

_Static_assert(sizeof(struct pph_trace) == PPH_LIVE_BYTES && offsetof(struct pph_trace, counts) == PPH_COUNTS &&
               offsetof(struct pph_trace, near) == PPH_NEAR && offsetof(struct pph_trace, post) == PPH_POST_TAGS &&
               offsetof(struct pph_trace, done) == PPH_DONE &&
               offsetof(struct pph_trace, near_slot) == PPH_NEAR_SLOT &&
               offsetof(struct pph_trace, admission) == PPH_ADMISSION && sizeof(struct pph_row) == 196 &&
               offsetof(struct pph_packet, rows) == 144 && sizeof(struct pph_packet) <= ACCU_probe_packet_BYTES,
               "PPH1 timed record and retained packet layout");
_Static_assert(PDF_FIRST + 64 <= PDF_DEMAND - 16 && PDF_CODE + CODE_LIMIT <= PDF_LIVE &&
               (PDF_CODE & 0x3fff) + CODE_LIMIT <= 0x4000 &&
               (PDF_FIRST & 0x3fff) + 64 <= (PDF_FINAL & 0x3fff) &&
               (PDF_FINAL & 0x3fff) + 32 <= (PDF_CODE & 0x3fff) &&
               ((PDF_DEMAND ^ PDF_VICTIM) & 0x1fff) == 0 &&
               ((PPH_LINE ^ PPH_VICTIM) & 0x1fff) == 0 &&
               (PPH_LINE & 0x1fff) >= (PDF_DEMAND & 0x1fff) + 32 &&
               (PPH_LINE & 0x1fff) + 32 <= (PDF_LIVE & 0x1fff) &&
               PPH_VICTIM + 32 < ACCU_SCRATCH_BASE + ACCU_SCRATCH_BYTES &&
               PHYS(PDF_SINK) - 16 >= ACCU_EXPANSION_FIXTURE_BASE &&
               PHYS(PPH_OTHER_PRIME) + 4 < ACCU_BASE_RAM_BYTES &&
               ((PDF_SINK ^ PDF_PRIME_POST) & 0x1ffff800) == 0 &&
               ((PDF_SINK ^ PPH_OTHER_PRIME) & 0x1ffff800) != 0 &&
               ((PDF_SINK ^ PPH_OTHER_PRIME) & 0x1ff00000) == 0,
               "PPH1 retains the PDF1 instruction and stack indices and isolates precursor and sink");

extern const uint32_t pph_runner[], pph_runner_end[], pph_settle[], pph_launch[], pph_post_slots[];
extern const uint32_t pph_first[], pph_final[], pph_jump_pair[], pph_posts[];
extern const uint32_t pph_dwell_branch[], pph_dwell_jump[];
extern const uint32_t pph_dwell_slot[], pph_launch_marker[];
extern const uint32_t pph_warm_bound[], pph_invalidate_entry[], pph_invalidate_final[];
extern const uint32_t pph_redirect_pair[], pph_finish[], pph_restore[], pph_admission_stamp[];
extern const uint32_t pph_single_first[], pph_single_slot[], pph_hot_stores[];
static volatile uint32_t *const vi = (void *)0xa4400000u;
static volatile const uint32_t *const refresh = (void *)0xa4700010u;
static const unsigned leads[LEADS] __attribute__((section(".rodata.pph_leads"))) = {384, 1024};
static const unsigned spacings[SPACINGS] = {0, 3, 6, 9, 12, 18, PPH_SETTLE};
static const unsigned successor_spacings[PRECURSOR_CHOICES] = {0, 12, PPH_SETTLE};
static const unsigned post_gaps[GAP_CHOICES] = {0, 4, 8, 16, POST_GAP_MAX};
static const unsigned default_gaps[] = {0, 8, POST_GAP_MAX};
static const struct { unsigned spacing, posts; } first_conditions[] = {
    {0, 0}, {0, 1}, {0, 2}, {12, 0}, {12, 1}, {PPH_SETTLE, 0}, {PPH_SETTLE, 1},
};
static const unsigned residual_dwells[] = {0, 1, 2, 3, 6, 8, 10, 12, 14, 16, 24};
static const unsigned residual_default[] __attribute__((section(".rodata.pph_residual_default"))) = {0, 12};
static const unsigned residual_stores[RESIDUAL_MODES] = {0, 1, 3};
#define ARRAY_LEN(a) (sizeof(a) / sizeof((a)[0]))
#define FIRST_VISIT (ARRAY_LEN(first_conditions) * 2 * FIRST_CELLS)
_Static_assert(VISITS * (FIRST_VISIT + ARRAY_LEN(residual_default) * RESIDUAL_CELLS) <= ROWS &&
               VISITS * RESIDUAL_SPLIT * RESIDUAL_CELLS <= ROWS &&
               VISITS * (ARRAY_LEN(residual_dwells) - RESIDUAL_SPLIT) * RESIDUAL_CELLS <= ROWS,
               "PPH1 residual profiles fit the retained packet");
static const uint32_t data_lines[] = {PDF_DEMAND, PDF_VICTIM, PPH_LINE, PPH_VICTIM, PDF_SINK};
static const uint32_t primes[] = {PDF_PRIME_FIRST, PDF_PRIME_FINAL, PDF_PRIME_POST, PPH_OTHER_PRIME};
static const uint32_t nops[] __attribute__((section(".rodata.pph_nops"))) = {0, 0};
static const uint32_t alu[] __attribute__((section(".rodata.pph_alu"))) = {0x00000021u, 0x00000021u}; /* addu zero,zero,zero */

static bool first_fetch(const struct pph_row *r)
{
    return r->successor >= FIRST_COLD;
}

static uint32_t pc(const uint32_t *label)
{
    return PDF_CODE + ((uintptr_t)label - (uintptr_t)pph_runner);
}

static uint32_t seed(uintptr_t address)
{
    return 0x79e43a16u ^ (PHYS(address) * 17u);
}

static volatile uint32_t *word(uintptr_t address)
{
    return (void *)(address | 0x20000000u);
}

static void seed_lines(void)
{
    for (unsigned i = 0; i < sizeof data_lines / sizeof *data_lines; ++i) {
        const uintptr_t first = data_lines[i] - 16;
        data_cache_hit_writeback_invalidate((void *)first, 48);
        for (unsigned j = 0; j < 12; ++j)
            *word(first + 4 * j) = seed(first + 4 * j);
    }
    __asm__ volatile("sync" ::: "memory");
}

static uint32_t tag(uintptr_t address, unsigned state)
{
    return ((PHYS(address) & ~0xfffu) >> 4) | state;
}

static bool tags_valid(const struct pph_row *r)
{
    const uint32_t mask = 0xffffffc0u;
    const uint32_t code[] = {PDF_FIRST, PDF_FIRST + 32, PDF_FINAL};
    const struct pph_trace *const t = &r->trace;
    for (unsigned i = 0; i < 3; ++i) {
        const bool cold = r->successor < RESIDENT ||
                          ((r->successor == FIRST_COLD || r->successor == RESIDUAL_COLD) && !i);
        const bool pre_ok = cold ? (t->pre[i] & 0xc0) == 0 : (t->pre[i] & mask) == tag(code[i], 0x80);
        if (!pre_ok || (t->post[i] & mask) != tag(code[i], 0x80))
            return false;
    }
    return (t->pre[3] & mask) == tag(PDF_VICTIM, 0xc0) &&
           (t->post[3] & mask) == tag(first_fetch(r) ? PDF_VICTIM : PDF_DEMAND, 0xc0) &&
           (t->pre[4] & mask) == tag(r->replace ? PPH_VICTIM : PPH_LINE, 0xc0) &&
           (t->post[4] & mask) == tag(PPH_LINE, 0xc0);
}

static bool data_valid(const struct pph_row *r)
{
    const struct pph_trace *const t = &r->trace;
    const uint32_t precursor_old = r->replace ? PPH_OLD : seed(PPH_VICTIM);
    const uint32_t stack_backing = first_fetch(r) ? seed(PDF_VICTIM) : PDF_DIRTY;
    const unsigned precursor_words = r->successor == RESIDUAL_COLD ? 1 + r->hot_stores : 4;
    if (t->marker != 8 || t->primes[0] != seed(primes[0]) || t->primes[1] != seed(primes[1]) ||
        t->primes[2] != seed(primes[2 + r->conflict]) || t->backing[0] != seed(PDF_DEMAND) ||
        t->backing[1] != stack_backing || t->backing[2] != seed(PPH_LINE) || t->backing[3] != precursor_old)
        return false;
    for (unsigned i = 0; i < sizeof data_lines / sizeof *data_lines; ++i) {
        const uintptr_t first = data_lines[i] - 16;
        for (unsigned j = 0; j < 12; ++j) {
            const uintptr_t address = first + 4 * j;
            uint32_t expected = seed(address);
            if ((i == 0 && j == 4 && !first_fetch(r)) || (i == 2 && j >= 4 && j < 4 + precursor_words) ||
                (i == 4 && j >= 5 && j < 5 + r->posts))
                expected = PDF_STORED;
            if (i == 1 && j == 4)
                expected = PDF_DIRTY;
            if (i == 3 && j == 4)
                expected = precursor_old;
            if (*word(address) != expected)
                return false;
        }
    }
    return true;
}

static unsigned check(struct pph_row *r, unsigned lead, bool sweep)
{
    const struct pph_trace *const t = &r->trace;
    if (!t->done)
        return BAD_ANCHOR;
    unsigned flags = 0;
    const uint32_t start = t->counts[2], finish = t->counts[3];
    const uint32_t age = start - t->edge[1];
    if (!(t->edge[1] - t->edge[0]) || t->edge[1] - t->edge[0] > 96 ||
        t->gate != t->edge[1] + lead || age < lead || age > lead + 64 ||
        (t->ri & (ENABLE | BANK)) != (ENABLE | BANK) || ((r->ri_before ^ t->ri) & ~BANK) ||
        t->counts[5] - t->edge[0] >= 1600)
        flags |= BAD_ANCHOR;
    uint32_t whole;
    const uint32_t prefix_half = t->counts[1] - t->counts[0] - 1;
    const unsigned near_to_launch = 5 + r->spacing;
    const uint32_t near_delta = t->near_slot - t->near;
    /* The sweep stamps the branch slot three clocks after near, so
       it can recover the half even when the total spacing is even. */
    const uint32_t opening_half = sweep ? (near_delta - 1 + near_to_launch) & 1
                                        : 1 + near_to_launch / 2 - (t->launch - t->near);
    if (!accu_count_phase_cycles(t->counts, &whole) || opening_half > 1 ||
        (sweep && (near_delta < 1 || near_delta > 2 ||
                   t->launch - t->near != (near_delta - 1 + near_to_launch) / 2)) ||
        (2 * ((start - t->origin) % 3) + prefix_half) % 6 != r->requested ||
        t->slot - t->launch > finish - t->launch || finish - t->launch > 256) {
        flags |= BAD_COUNT;
    } else {
        r->prefix = 2 * (t->launch - start) + opening_half - prefix_half;
        r->phase = (2 * ((t->launch - t->origin) % 3) + opening_half) % 6;
        if (r->prefix >= whole)
            flags |= BAD_COUNT;
        else
            r->cycles = whole - r->prefix;
    }
    if (!tags_valid(r))
        flags |= BAD_TAG;
    if (r->successor == ADMISSION && t->admission - t->launch > t->slot - t->launch)
        flags |= BAD_COUNT;
    if (first_fetch(r) && (t->sink_status & SINK_DIRTY))
        flags |= BAD_BANK;
    if (!data_valid(r))
        flags |= BAD_DATA;
    return flags;
}

static void measure(struct pph_row *r, bool sweep)
{
    const uint32_t slots[] = {r->posts ? pph_posts[0] : nops[0],
                              r->successor == ADMISSION ? pph_admission_stamp[0] :
                              r->posts == 2 ? pph_posts[1] : nops[1]};
    accu_install_code((void *)(uintptr_t)PACKET.slots, slots, sizeof slots);
    seed_lines();
    uint32_t sink_status = 0;
    if (first_fetch(r)) {
        /* The uncached seeds can leave the sink dirty. Displace that
           row before either late primer so both open states are clean. */
        (void)*word(PPH_OTHER_PRIME);
        sink_status = *(volatile const uint32_t *)0xa470001cu;
    }
    LIVE = (struct pph_trace){.origin = PACKET.origin};
    r->ri_before = *refresh;
    const unsigned advance = r->spacing / 2 + r->replace * DIRTY_ADVANCE;
    const unsigned mode = r->replace * PPH_REPLACE | r->conflict * PPH_CONFLICT;
    typedef void (*runner)(struct pph_trace *, unsigned, unsigned, unsigned);
    ((runner)PDF_CODE)(&LIVE, mode, r->lead - advance, r->requested);
    r->trace = LIVE;
    if (first_fetch(r)) {
        r->trace.sink_status = sink_status;
        /* The single fetch leaves the old stack line in the cache.
           Publish its dirty data only after the worker captured tags. */
        data_cache_hit_writeback_invalidate((void *)PDF_VICTIM, 16);
    }
    r->flags = check(r, r->lead - advance, sweep);
}

static void capture(struct accu_result *result)
{
    (void)result;
    struct pph_packet *const p = &PACKET;
    p->elapsed = TICKS_READ() - p->elapsed;
    accu_probe_capture(p->test_id, p, offsetof(struct pph_packet, rows) + p->count * sizeof p->rows[0]);
}

static const struct pph_row *arm(const struct pph_row *cohort, unsigned requested, unsigned cell)
{
    const unsigned i = requested * CELLS + cell;
    return &cohort[cohort->visit ? PHASES * CELLS - 1 - i : i];
}

static bool matched(const struct pph_row *const rows[], unsigned count)
{
    uint32_t youngest = 0, oldest = UINT32_MAX;
    for (unsigned i = 0; i < count; ++i) {
        const struct pph_row *const r = rows[i];
        if (r->phase != rows[0]->phase)
            return false;
        const uint32_t lo = r->trace.launch - r->trace.edge[1];
        const uint32_t hi = r->trace.launch - r->trace.edge[0];
        if (lo > youngest)
            youngest = lo;
        if (hi < oldest)
            oldest = hi;
    }
    return youngest <= oldest;
}

static void score_pair_contrast(struct accu_result *result, unsigned axis, unsigned cell,
                                const struct pph_row *const rows[4])
{
    const int base_change = (int)rows[2]->cycles - (int)rows[0]->cycles;
    const int post_change = (int)rows[3]->cycles - (int)rows[1]->cycles;
    const int interaction = post_change - base_change;
    if (axis == 1 && !(cell & 2)) {
        accu_timing_check(result, base_change, 9, 10);
        accu_timing_check(result, interaction, 6, 8);
    } else if (axis == 1) {
        accu_timing_check(result, base_change, 3, 3);
        accu_timing_check(result, interaction, 0, 0);
    } else if (axis == 2 && (cell & 1)) {
        const int residual = cell & 4 ? -7 : -8;
        accu_timing_check(result, base_change, -6, -6);
        accu_timing_check(result, interaction, residual, residual);
    } else if (axis == 2) {
        accu_timing_check(result, base_change, 0, 0);
        accu_timing_check(result, interaction, 0, 0);
    } else {
        accu_timing_check(result, base_change, 0, 0);
        accu_timing_check(result, interaction, 7, 8);
    }
}

static void score_cohort(struct accu_result *result, struct pph_packet *p, const struct pph_row *cohort)
{
    for (unsigned axis = 1; axis <= 4; axis *= 2)
        for (unsigned cell = 0; cell < CELLS / 2; ++cell) {
            if (cell & axis)
                continue;
            const unsigned other = cell | axis;
            unsigned halves = 0;
            for (unsigned a = 0; a < PHASES; ++a)
                for (unsigned b = 0; b < PHASES; ++b) {
                    const struct pph_row *const rows[] = {
                        arm(cohort, a, cell), arm(cohort, a, cell | 8),
                        arm(cohort, b, other), arm(cohort, b, other | 8),
                    };
                    if (matched(rows, sizeof rows / sizeof *rows)) {
                        halves |= 1u << (rows[0]->phase & 1);
                        score_pair_contrast(result, axis, cell, rows);
                    }
                }
            /* Reach both Count halves with real intersecting BANK
               brackets. Duplicate realized phases still score each visit. */
            if (halves != 3)
                p->flags |= BAD_COHORT;
        }
}

static void score_legacy(struct accu_result *result, struct pph_packet *p, unsigned rows)
{
    /* Whole post-stamp intervals from the tag-controlled physical
       scout. The hot precursor agrees in the two dwell lengths. */
    static const uint16_t bands[3][2][2][2] = {
        {{{225, 226}, {251, 252}}, {{225, 226}, {258, 259}}},
        {{{235, 235}, {268, 268}}, {{235, 235}, {275, 276}}},
        {{{228, 229}, {254, 254}}, {{228, 229}, {261, 262}}},
    };
    for (unsigned i = 0; i < rows; ++i) {
        const struct pph_row *const r = &p->rows[i];
        const unsigned state = r->replace ? 1 + (r->spacing != 0) : 0;
        const uint16_t *const range = bands[state][r->conflict][r->posts / 2];
        const unsigned prefix = (r->replace ? 55 : 11) + r->spacing;
        accu_timing_check(result, r->prefix, prefix, prefix + r->replace);
        accu_timing_check(result, r->cycles, range[0], range[1]);
        accu_timing_check(result, r->trace.counts[3] - r->trace.slot, 1, 1);
    }
    for (unsigned i = 0; i < rows; i += PHASES * CELLS)
        score_cohort(result, p, &p->rows[i]);
}

static const struct pph_row *sweep_arm(const struct pph_row *cohort, unsigned phase, unsigned posts, bool dirty)
{
    const unsigned i = (phase * POST_COUNTS + posts) * 2 + dirty;
    return &cohort[cohort->visit ? SWEEP_CELLS - 1 - i : i];
}

static void score_spacing(struct accu_result *result, struct pph_packet *p, const struct pph_row *cohort)
{
    /* Stopped NTSC scanout, rising BANK edge and the primed sink page.
       Limits cover the measured outcomes across six prefix phase gates. */
    static const int16_t hot[POST_COUNTS][2] = {{225, 226}, {234, 235}, {251, 252}};
    static const struct {
        int16_t dirty[POST_COUNTS][2];
        int16_t interaction[3][2]; /* 0 to 1, 0 to 2 and 1 to 2 posted stores. */
    } bands[SPACINGS] = {
        {{{235, 235}, {251, 252}, {268, 268}}, {{7, 7}, {6, 8}, {-1, 1}}},
        {{{232, 232}, {248, 249}, {265, 265}}, {{7, 7}, {6, 8}, {-1, 1}}},
        {{{229, 229}, {245, 246}, {262, 262}}, {{7, 7}, {6, 8}, {-1, 1}}},
        {{{228, 229}, {242, 243}, {259, 259}}, {{4, 5}, {4, 5}, {-1, 1}}},
        {{{228, 229}, {239, 240}, {256, 256}}, {{1, 2}, {1, 2}, {-1, 1}}},
        {{{228, 229}, {238, 238}, {254, 255}}, {{0, 0}, {0, 0}, {0, 0}}},
        {{{228, 229}, {237, 238}, {254, 254}}, {{0, 0}, {0, 0}, {0, 0}}},
    };
    unsigned index = 0;
    while (spacings[index] != cohort->spacing)
        ++index;
    for (unsigned i = 0; i < SWEEP_CELLS; ++i) {
        const struct pph_row *const r = &cohort[i];
        const int16_t *const range = r->replace ? bands[index].dirty[r->posts] : hot[r->posts];
        const unsigned prefix = (r->replace ? 55 : 11) + r->spacing;
        accu_timing_check(result, r->prefix, prefix, prefix + r->replace);
        accu_timing_check(result, r->cycles, range[0], range[1]);
        accu_timing_check(result, r->trace.counts[3] - r->trace.slot, 1, 1);
    }

    unsigned coverage[3] = {0};
    for (unsigned a = 0; a < PHASES; ++a)
        for (unsigned b = 0; b < PHASES; ++b)
            for (unsigned first = 0; first < POST_COUNTS; ++first)
                for (unsigned last = first + 1; last < POST_COUNTS; ++last) {
                    const struct pph_row *const rows[] = {
                        sweep_arm(cohort, a, first, false), sweep_arm(cohort, a, last, false),
                        sweep_arm(cohort, b, first, true), sweep_arm(cohort, b, last, true),
                    };
                    if (matched(rows, sizeof rows / sizeof *rows)) {
                        const unsigned pair = first + last - 1;
                        const int hot_cost = (int)rows[1]->cycles - (int)rows[0]->cycles;
                        const int dirty_cost = (int)rows[3]->cycles - (int)rows[2]->cycles;
                        const int16_t *const range = bands[index].interaction[pair];
                        accu_timing_check(result, dirty_cost - hot_cost, range[0], range[1]);
                        coverage[pair] |= 1u << (rows[0]->phase & 1);
                    }
                }
    for (unsigned pair = 0; pair < sizeof coverage / sizeof *coverage; ++pair)
        if (coverage[pair] != 3)
            p->flags |= BAD_COHORT;
}

static bool collect_legacy(struct pph_packet *p, unsigned argument, unsigned cells)
{
    for (unsigned pass = 0; pass < VISITS; ++pass) {
        const unsigned visit = pass ^ (argument == 2);
        for (unsigned i = 0; i < cells; ++i) {
            const unsigned cell = visit ? cells - 1 - i : i;
            const unsigned lead = cell / (CELLS * PHASES);
            struct pph_row *const r = &p->rows[p->count++];
            *r = (struct pph_row){.visit = visit, .lead = leads[lead], .requested = cell / CELLS % PHASES,
                                  .replace = cell & 1, .spacing = (cell & 2) ? PPH_SETTLE : 0,
                                  .conflict = cell >> 2 & 1, .posts = (cell >> 3 & 1) * 2};
            accu_install_code((void *)(uintptr_t)p->settle, r->spacing ? alu : pph_jump_pair, sizeof alu);
            measure(r, false);
            p->flags |= r->flags;
            if (r->flags & BAD_ANCHOR)
                return false;
        }
    }
    return true;
}

static void enable_dwell(const struct pph_packet *p)
{
    accu_install_code((void *)(uintptr_t)p->settle, alu, sizeof alu);
    accu_install_code((void *)(uintptr_t)(pc(pph_dwell_branch) + 4), pph_dwell_slot, sizeof(uint32_t));
    accu_install_code((void *)(uintptr_t)p->launch, pph_launch_marker, sizeof(uint32_t));
}

static void set_dwell(unsigned spacing)
{
    const uint32_t branch_pc = pc(pph_dwell_branch);
    /* The hot branch target varies while its stamp and the posting slots
       retain their PCs. Dirty and uncached stores share the write buffer
       (VR4300 UM §4.9). */
    const uint32_t target = pc(pph_dwell_jump) - 4 * spacing;
    const uint32_t branch = 0x10000000u | (((target - (branch_pc + 4)) / 4) & 0xffffu);
    accu_install_code((void *)(uintptr_t)branch_pc, &branch, sizeof branch);
}

static bool collect_sweep(struct pph_packet *p, unsigned argument, unsigned cells)
{
    unsigned prior_spacing = UINT32_MAX;
    enable_dwell(p);
    for (unsigned pass = 0; pass < VISITS; ++pass) {
        const unsigned visit = pass ^ (argument == 4);
        for (unsigned i = 0; i < cells; ++i) {
            const unsigned cell = visit ? cells - 1 - i : i;
            const unsigned cohort = cell / SWEEP_CELLS;
            const unsigned spacing = spacings[cohort % SPACINGS];
            if (spacing != prior_spacing) {
                set_dwell(spacing);
                prior_spacing = spacing;
            }
            struct pph_row *const r = &p->rows[p->count++];
            *r = (struct pph_row){.visit = visit, .lead = leads[cohort / SPACINGS],
                                  .requested = cell / (2 * POST_COUNTS) % PHASES,
                                  .replace = cell % 2, .spacing = spacing, .posts = cell / 2 % POST_COUNTS};
            measure(r, true);
            p->flags |= r->flags;
            if (r->flags & BAD_ANCHOR)
                return false;
        }
    }
    return true;
}

static bool install_successor_image(struct pph_packet *p)
{
    const uint32_t relocated = pc(pph_runner_end);
    const size_t finish_bytes = relocated - pc(pph_finish);
    const uint32_t warmed_bytes = relocated - PDF_CODE + finish_bytes;
    if (warmed_bytes > CODE_LIMIT ||
        pc(pph_redirect_pair) + (POST_GAP_MAX + 2) * sizeof(uint32_t) > pc(pph_restore))
        return false;
    /* Only untimed publication and return move. Warm both the padded
       redirect and the copied finish before the BANK phase gate. */
    accu_install_code((void *)(uintptr_t)relocated, pph_finish, finish_bytes);
    const uint32_t bound = (*pph_warm_bound & 0xffff0000u) | warmed_bytes;
    accu_install_code((void *)(uintptr_t)pc(pph_warm_bound), &bound, sizeof bound);
    const uint32_t jump = 0x08000000u | ((relocated >> 2) & 0x03ffffffu);
    accu_install_code((void *)(PDF_FINAL + 24), &jump, sizeof jump);
    p->copied_finish = relocated;
    enable_dwell(p);
    return true;
}

static void prepare_successor(unsigned spacing, unsigned gap, enum successor successor)
{
    set_dwell(spacing);
    /* The entry, follower and final target retain the same physical tags.
       Skipping their invalidations removes only instruction refills.
       The dirty stack victim still enforces its SW miss (VR4300 UM §11.3). */
    accu_install_code((void *)(uintptr_t)pc(pph_invalidate_entry),
                      successor == COLD ? pph_invalidate_entry : nops, sizeof nops);
    accu_install_code((void *)(uintptr_t)pc(pph_invalidate_final),
                      successor == COLD ? pph_invalidate_final : nops, sizeof(uint32_t));
    uint32_t redirect[POST_GAP_MAX + 2];
    for (unsigned i = 0; i < gap; ++i)
        redirect[i] = alu[0];
    redirect[gap] = pph_redirect_pair[0];
    redirect[gap + 1] = pph_redirect_pair[1];
    accu_install_code((void *)(uintptr_t)pc(pph_redirect_pair), redirect, (gap + 2) * sizeof(uint32_t));
}

static void collect_successors(struct pph_packet *p, unsigned cells, bool compact)
{
    const unsigned *const gaps = compact ? default_gaps : post_gaps;
    const unsigned gap_count = compact ? sizeof default_gaps / sizeof *default_gaps : sizeof post_gaps / sizeof *post_gaps;
    const unsigned choices = 2 * gap_count + 1;
    const unsigned visit = p->argument == 6;
    for (unsigned i = 0; i < cells; ++i) {
        const unsigned cell = visit ? cells - 1 - i : i;
        const unsigned cohort = cell / SUCCESSOR_CELLS;
        const unsigned kind = cohort % choices;
        const unsigned spacing = successor_spacings[cohort / choices];
        const unsigned gap = kind == 2 * gap_count ? 0 : gaps[kind / 2];
        const enum successor successor = kind == 2 * gap_count ? ADMISSION : COLD + (kind & 1);
        if (!(i % SUCCESSOR_CELLS))
            prepare_successor(spacing, gap, successor);
        struct pph_row *const r = &p->rows[p->count++];
        *r = (struct pph_row){.visit = visit, .lead = leads[0], .requested = cell / 4 % PHASES,
                              .replace = cell & 1, .spacing = spacing, .posts = cell >> 1 & 1,
                              .gap = gap, .successor = successor};
        measure(r, true);
        p->flags |= r->flags;
        if (r->flags & BAD_ANCHOR)
            return;
    }
}

static void install_first(const struct pph_packet *p)
{
    /* Leave the branch and both posting PCs in the original runner.
       Only the first target line is allowed to change I-cache state. */
    enable_dwell(p);
    accu_install_code((void *)PDF_FIRST, pph_single_first, 64);
    accu_install_code((void *)(uintptr_t)(pc(pph_redirect_pair) + 4), pph_single_slot, sizeof(uint32_t));
    accu_install_code((void *)(uintptr_t)pc(pph_invalidate_final), nops, sizeof(uint32_t));
}

static void set_first_entry(bool resident)
{
    const uint32_t invalidate[] = {resident ? 0 : pph_invalidate_entry[0], 0};
    accu_install_code((void *)(uintptr_t)pc(pph_invalidate_entry), invalidate, sizeof invalidate);
}

static bool collect_first(struct pph_packet *p, unsigned cells)
{
    for (unsigned pass = 0; pass < VISITS; ++pass) {
        const unsigned visit = pass ^ !p->argument;
        for (unsigned i = 0; i < cells; ++i) {
            const unsigned cell = visit ? cells - 1 - i : i;
            const unsigned group = cell / FIRST_CELLS;
            const unsigned spacing = first_conditions[group / 2].spacing;
            const bool resident = group & 1;
            if (i % FIRST_CELLS == 0) {
                set_dwell(spacing);
                set_first_entry(resident);
            }
            struct pph_row *const r = &p->rows[p->count++];
            *r = (struct pph_row){.visit = visit, .lead = leads[0], .requested = cell / 4 % PHASES,
                                  .replace = cell & 1, .conflict = cell >> 1 & 1, .spacing = spacing,
                                  .posts = first_conditions[group / 2].posts,
                                  .successor = resident ? FIRST_RESIDENT : FIRST_COLD};
            measure(r, true);
            p->flags |= r->flags;
            if (r->flags & BAD_ANCHOR)
                return false;
        }
    }
    return true;
}

static void set_hot_stores(unsigned stores)
{
    /* The first allocating SW is outside this copy. Keep the near Count
       read between the second and third hot-store slots at its exact PC.
       The dirty-victim buffer is shared with uncached SWs (VR4300 UM §4.9). */
    const uint32_t slots[] = {stores ? pph_hot_stores[0] : alu[0],
                              stores == 3 ? pph_hot_stores[1] : alu[0],
                              pph_hot_stores[2],
                              stores == 3 ? pph_hot_stores[3] : alu[0]};
    accu_install_code((void *)(uintptr_t)pc(pph_hot_stores), slots, sizeof slots);
}

static bool collect_residual(struct pph_packet *p, const unsigned dwells[], unsigned count)
{
    const unsigned cells = count * RESIDUAL_CELLS;
    set_first_entry(false);
    for (unsigned pass = 0; pass < VISITS; ++pass) {
        const unsigned visit = pass ^ (p->argument != RESIDUAL_SHORT);
        for (unsigned i = 0; i < cells; ++i) {
            const unsigned cell = visit ? cells - 1 - i : i;
            const unsigned dwell = dwells[cell / RESIDUAL_CELLS];
            const unsigned stores = residual_stores[cell / FIRST_CELLS % RESIDUAL_MODES];
            if (i % RESIDUAL_CELLS == 0)
                set_dwell(dwell);
            if (i % FIRST_CELLS == 0)
                set_hot_stores(stores);
            struct pph_row *const r = &p->rows[p->count++];
            *r = (struct pph_row){.visit = visit, .lead = leads[0], .requested = cell / 4 % PHASES,
                                  .replace = cell & 1, .spacing = dwell, .posts = cell >> 1 & 1,
                                  .successor = RESIDUAL_COLD, .hot_stores = stores};
            measure(r, true);
            p->flags |= r->flags;
            if (r->flags & BAD_ANCHOR)
                return false;
        }
    }
    return true;
}

static int first_hot_fetch(unsigned posts, unsigned conflict, unsigned phase)
{
    static const uint8_t cold_hot[POST_COUNTS][2][3] = {
        {{58, 58, 57}, {58, 58, 57}},
        {{67, 67, 68}, {74, 75, 75}},
        {{83, 84, 84}, {91, 91, 92}},
    };
    return cold_hot[posts][conflict][phase % 3];
}

static void score_first(struct accu_result *result, struct pph_packet *p)
{
    /* Phase bins use the actual launch, after any precursor stall.
       Only bins 1/2 for immediate and 12 slots, or 0/1 for 128 slots,
       are reachable with the dirty precursor at this fixed launch. */
    static const uint8_t dirty_excess[][2][3] = {
        {{0, 6, 8},   {0, 6, 8}},   /* immediate, no post */
        {{0, 14, 13}, {0, 13, 14}}, /* immediate, one post */
        {{0, 13, 14}, {0, 14, 13}}, /* immediate, two posts */
        {{0, 0, 0},   {0, 0, 0}},   /* 12 slots, no post */
        {{0, 2, 1},   {0, 1, 2}},   /* 12 slots, one post */
        {{0, 0, 0},   {0, 0, 0}},   /* drained, no post */
        {{0, 0, 0},   {0, 0, 0}},   /* drained, one post */
    };
    const unsigned cells = sizeof first_conditions / sizeof *first_conditions * 2 * FIRST_CELLS;
    _Static_assert(sizeof dirty_excess / sizeof *dirty_excess == sizeof first_conditions / sizeof *first_conditions,
                   "one grade for each first-fetch condition");
    for (unsigned i = 0; i < VISITS * cells; ++i) {
        const struct pph_row *const r = &p->rows[i];
        const unsigned hot_prefix = 11 + r->spacing;
        const unsigned prefix = r->replace ? 56 - (r->requested % 3 == 1) + r->spacing : hot_prefix;
        accu_timing_check(result, r->prefix, prefix, prefix);
        const unsigned cell = r->visit ? cells - 1 - i % cells : i % cells;
        const unsigned condition = cell / (2 * FIRST_CELLS);
        const unsigned bin = r->phase % 3;
        const bool cold = r->successor == FIRST_COLD;
        const int excess = cold ? dirty_excess[condition][r->conflict][bin] : 0;
        const int baseline = cold ? first_hot_fetch(r->posts, r->conflict, r->phase) : 7;
        const int expected = baseline + (r->replace ? excess : 0);
        accu_timing_check(result, r->cycles, expected, expected);
        if (r->replace) {
            const unsigned hot_requested = (r->phase + 6 - hot_prefix % 6) % 6;
            const unsigned hot_arm = hot_requested * 4 + r->conflict * 2;
            const unsigned base = i / FIRST_CELLS * FIRST_CELLS;
            const struct pph_row *const hot = &p->rows[base + (r->visit ? FIRST_CELLS - 1 - hot_arm : hot_arm)];
            const struct pph_row *const pair[] = {hot, r};
            if (matched(pair, 2))
                accu_timing_check(result, (int)r->cycles - (int)hot->cycles, excess, excess);
            else
                p->flags |= BAD_COHORT;
        }
    }
}

static const struct pph_row *residual_arm(const struct pph_row *visit_rows, unsigned cells, unsigned visit,
                                          unsigned dwell, unsigned mode, unsigned requested, unsigned posts,
                                          bool dirty)
{
    const unsigned cell = dwell * RESIDUAL_CELLS + mode * FIRST_CELLS + requested * 4 + posts * 2 + dirty;
    return &visit_rows[visit ? cells - 1 - cell : cell];
}

static void score_residual(struct accu_result *result, struct pph_packet *p, unsigned start,
                           const unsigned dwells[], unsigned count)
{
    const unsigned cells = count * RESIDUAL_CELLS;
    for (unsigned pass = 0; pass < VISITS; ++pass) {
        const struct pph_row *const visit_rows = &p->rows[start + pass * cells];
        for (unsigned i = 0; i < cells; ++i) {
            const struct pph_row *const r = &visit_rows[i];
            const unsigned cell = r->visit ? cells - 1 - i : i;
            const unsigned dwell = cell / RESIDUAL_CELLS;
            const unsigned mode = cell / FIRST_CELLS % RESIDUAL_MODES;
            /* The trailing SW stream costs 0, 1 or 2 clocks in the
               prefix for 0, 1 or 3 hits, even without a victim.
               Compare at the resulting launch time, holding the
               phase of the allocating SW fixed. */
            const unsigned lead = r->spacing + mode;
            const unsigned hot_prefix = 9 + lead;
            const unsigned prefix = r->replace ? 54 - (r->requested % 3 == 1) + lead : hot_prefix;
            const unsigned phase = (r->requested + prefix) % PHASES;
            const int baseline = first_hot_fetch(r->posts, r->conflict, phase);
            const int tail = (r->posts ? 83 : 67 - (r->requested % 3 == 2)) - (int)lead;
            const int expected = r->replace && tail > baseline ? tail : baseline;
            /* The first target stamp follows the redirect slot by one
               CPU clock. Grade the slot's Count separately using the
               independently checked launch half. */
            const int slot = (int)(((phase & 1) + expected - 1) / 2);
            const int observed = (int)(r->trace.slot - r->trace.launch);
            accu_timing_check(result, r->prefix, prefix, prefix);
            accu_timing_check(result, r->cycles, expected, expected);
            accu_timing_check(result, 2 * observed, 2 * slot, 2 * slot);
            if (r->replace) {
                const unsigned hot_request = (phase + PHASES - hot_prefix % PHASES) % PHASES;
                const struct pph_row *const hot = residual_arm(visit_rows, cells, r->visit, dwell, mode,
                                                               hot_request, r->posts, false);
                const struct pph_row *const pair[] = {hot, r};
                if (matched(pair, 2))
                    accu_timing_check(result, (int)r->cycles - (int)hot->cycles,
                                      expected - baseline, expected - baseline);
                else
                    p->flags |= BAD_COHORT;
            }
            /* Where independent dwell cuts land on the same launch,
               compare the slots and target with each shorter SW stream. */
            for (unsigned other = 0; other < mode; ++other) {
                for (unsigned d = dwell + 1; d < count && dwells[d] <= lead - other; ++d) {
                    if (dwells[d] != lead - other)
                        continue;
                    const struct pph_row *const control = residual_arm(visit_rows, cells, r->visit, d, other,
                                                                       r->requested, r->posts, r->replace);
                    const struct pph_row *const pair[] = {control, r};
                    if (matched(pair, 2)) {
                        accu_timing_check(result, (int)r->cycles - (int)control->cycles, 0, 0);
                        accu_timing_check(result, 2 * (observed - (int)(control->trace.slot - control->trace.launch)),
                                          0, 0);
                    } else {
                        p->flags |= BAD_COHORT;
                    }
                }
            }
        }
    }
}

struct successor_grade {
    uint8_t dirty[2][2][2]; /* Successor, posted word, endpoints. */
    int8_t interaction[2][2];
    int8_t slot_interaction[2][2];
    int8_t crossover[2];
};

struct successor_quartet {
    const struct pph_row *rows[4];
    int cycles, slot_count;
};

static const struct pph_row *successor_arm(const struct pph_row *cohort, unsigned phase, unsigned posts, bool dirty)
{
    const unsigned i = phase * 4 + posts * 2 + dirty;
    return &cohort[cohort->visit ? SUCCESSOR_CELLS - 1 - i : i];
}

static unsigned successor_matches(const struct pph_row *cohort, struct successor_quartet quartets[PHASES * PHASES])
{
    unsigned count = 0;
    for (unsigned hot = 0; hot < PHASES; ++hot)
        for (unsigned dirty = 0; dirty < PHASES; ++dirty) {
            const struct pph_row *const rows[] = {
                successor_arm(cohort, hot, 0, false), successor_arm(cohort, hot, 1, false),
                successor_arm(cohort, dirty, 0, true), successor_arm(cohort, dirty, 1, true),
            };
            if (!matched(rows, sizeof rows / sizeof *rows))
                continue;
            struct successor_quartet *const q = &quartets[count++];
            int slots[4];
            for (unsigned i = 0; i < 4; ++i) {
                q->rows[i] = rows[i];
                slots[i] = (int)(rows[i]->trace.slot - rows[i]->trace.launch);
            }
            q->cycles = (int)rows[3]->cycles - (int)rows[2]->cycles - (int)rows[1]->cycles + (int)rows[0]->cycles;
            q->slot_count = slots[3] - slots[2] - slots[1] + slots[0];
        }
    return count;
}

static void score_crossover(struct accu_result *result, struct pph_packet *p, const struct pph_row *resident,
                            const struct successor_quartet cold[], unsigned cold_count, const int8_t band[2])
{
    struct successor_quartet warm[PHASES * PHASES];
    const unsigned warm_count = successor_matches(resident, warm);
    unsigned halves = 0;
    for (unsigned i = 0; i < cold_count; ++i)
        for (unsigned j = 0; j < warm_count; ++j) {
            const struct pph_row *const rows[] = {
                cold[i].rows[0], cold[i].rows[1], cold[i].rows[2], cold[i].rows[3],
                warm[j].rows[0], warm[j].rows[1], warm[j].rows[2], warm[j].rows[3],
            };
            if (matched(rows, sizeof rows / sizeof *rows)) {
                accu_timing_check(result, cold[i].cycles - warm[j].cycles, band[0], band[1]);
                halves |= 1u << (rows[0]->phase & 1);
            }
        }
    if (halves != 3)
        p->flags |= BAD_COHORT;
}

static void score_successors(struct accu_result *result, struct pph_packet *p)
{
    /* Whole clocks exclude the programmed extra ALU slots. Slot contrasts
       remain in Count because an individual slot read has half-count uncertainty. */
    static const uint8_t hot[GAP_CHOICES][2][2][2] = {
        {{{225, 226}, {234, 235}}, {{56, 57}, {64, 65}}},
        {{{225, 226}, {230, 231}}, {{56, 57}, {60, 61}}},
        {{{225, 226}, {226, 227}}, {{56, 57}, {56, 57}}},
        {{{225, 226}, {225, 226}}, {{56, 57}, {56, 57}}},
        {{{225, 226}, {225, 226}}, {{56, 57}, {56, 57}}},
    };
    static const struct successor_grade bands[PRECURSOR_CHOICES][GAP_CHOICES] = {
        { /* 0 precursor slots */
            {{{{235, 235}, {251, 252}}, {{61, 62}, {78, 78}}}, {{7, 7}, {8, 10}}, {{3, 4}, {4, 5}}, {-3, -1}},
            {{{{231, 231}, {247, 248}}, {{57, 58}, {74, 74}}}, {{10, 11}, {11, 14}}, {{5, 6}, {5, 7}}, {-4, 0}},
            {{{{228, 229}, {243, 244}}, {{56, 57}, {70, 70}}}, {{13, 14}, {13, 14}}, {{6, 8}, {6, 7}}, {-1, 1}},
            {{{{228, 228}, {235, 236}}, {{56, 57}, {62, 62}}}, {{7, 8}, {5, 6}}, {{3, 4}, {2, 3}}, {2, 2}},
            {{{{228, 229}, {228, 229}}, {{56, 57}, {56, 57}}}, {{0, 0}, {0, 0}}, {{0, 0}, {0, 0}}, {0, 0}},
        },
        { /* 12 precursor slots */
            {{{{228, 229}, {239, 240}}, {{57, 57}, {66, 66}}}, {{1, 2}, {1, 2}}, {{0, 1}, {0, 1}}, {-1, 1}},
            {{{{228, 228}, {235, 236}}, {{56, 57}, {62, 62}}}, {{1, 2}, {1, 2}}, {{0, 1}, {0, 1}}, {-1, 1}},
            {{{{228, 229}, {231, 232}}, {{56, 57}, {58, 58}}}, {{1, 2}, {1, 2}}, {{0, 2}, {0, 1}}, {-1, 1}},
            {{{{228, 228}, {228, 228}}, {{56, 57}, {56, 57}}}, {{0, 0}, {0, 0}}, {{0, 0}, {0, 0}}, {0, 0}},
            {{{{228, 229}, {228, 229}}, {{56, 57}, {56, 57}}}, {{0, 0}, {0, 0}}, {{0, 0}, {0, 0}}, {0, 0}},
        },
        { /* 128 precursor slots */
            {{{{228, 229}, {237, 238}}, {{56, 57}, {64, 64}}}, {{0, 0}, {0, 0}}, {{-1, 1}, {0, 0}}, {0, 0}},
            {{{{228, 229}, {233, 234}}, {{57, 57}, {60, 60}}}, {{0, 0}, {0, 0}}, {{0, 0}, {0, 0}}, {0, 0}},
            {{{{228, 228}, {229, 230}}, {{56, 57}, {56, 57}}}, {{0, 0}, {0, 0}}, {{-1, 1}, {0, 0}}, {0, 0}},
            {{{{228, 229}, {228, 229}}, {{57, 57}, {57, 57}}}, {{0, 0}, {0, 0}}, {{0, 0}, {0, 0}}, {0, 0}},
            {{{{228, 228}, {228, 228}}, {{56, 57}, {56, 57}}}, {{0, 0}, {0, 0}}, {{0, 0}, {0, 0}}, {0, 0}},
        },
    };
    for (unsigned i = 0; i < p->count; i += SUCCESSOR_CELLS) {
        const struct pph_row *const cohort = &p->rows[i];
        unsigned spacing = 0, gap = 0;
        while (successor_spacings[spacing] != cohort->spacing)
            ++spacing;
        while (post_gaps[gap] != cohort->gap)
            ++gap;
        const bool warm = cohort->successor >= RESIDENT;
        const struct successor_grade *const grade = &bands[spacing][gap];
        for (unsigned j = 0; j < SUCCESSOR_CELLS; ++j) {
            const struct pph_row *const r = &cohort[j];
            const uint8_t *const band = r->replace ? grade->dirty[warm][r->posts] : hot[gap][warm][r->posts];
            const unsigned prefix = (r->replace ? 55 : 11) + r->spacing;
            accu_timing_check(result, r->prefix, prefix, prefix + r->replace);
            accu_timing_check(result, (int)r->cycles - (int)r->gap, band[0], band[1]);
            accu_timing_check(result, r->trace.counts[3] - r->trace.slot, 1, 1);
            if (r->successor == ADMISSION)
                accu_timing_check(result, r->trace.admission - r->trace.launch, 2, 2);
        }
        struct successor_quartet quartets[PHASES * PHASES];
        const unsigned count = successor_matches(cohort, quartets);
        unsigned halves = 0;
        for (unsigned j = 0; j < count; ++j) {
            const struct successor_quartet *const q = &quartets[j];
            const int8_t *const cycles = grade->interaction[warm];
            const int8_t *const slots = grade->slot_interaction[warm];
            accu_timing_check(result, q->cycles, cycles[0], cycles[1]);
            accu_timing_check(result, q->slot_count, slots[0], slots[1]);
            halves |= 1u << (q->rows[0]->phase & 1);
        }
        if (halves != 3)
            p->flags |= BAD_COHORT;
        if (cohort->successor == COLD) {
            const struct pph_row *const resident = cohort + (cohort->visit ? -SUCCESSOR_CELLS : SUCCESSOR_CELLS);
            score_crossover(result, p, resident, quartets, count, grade->crossover);
        }
    }
}

static void run(struct accu_result *result, unsigned test_id)
{
    if (get_tv_type() != TV_NTSC || !accu_expansion_workspace(PHYS(PDF_SINK) - 16,
                                                               PHYS(PPH_OTHER_PRIME) - PHYS(PDF_SINK) + 20)) {
        accu_skip(result, get_tv_type() != TV_NTSC ? ACCU_SKIP_TV_REGION : ACCU_SKIP_EXPANSION);
        return;
    }
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    accu_probe_save_video();
    accu_on_cleanup(accu_probe_restore_video);
    accu_after_cleanup(capture);
    const unsigned argument = accu_test_argument();
    const bool compact = test_id == SUCCESSOR_ID;
    const bool first = test_id == FIRST_ID;
    const bool successors = !first && (compact || argument >= 5);
    const unsigned legacy = !first && !successors && argument <= 2 ? (argument ? LEADS : 1) * PHASES * CELLS : 0;
    const unsigned sweep = first || successors ? 0 : (argument > 2 ? LEADS : argument == 0) * SPACINGS * SWEEP_CELLS;
    const unsigned gap_count = compact ? sizeof default_gaps / sizeof *default_gaps : sizeof post_gaps / sizeof *post_gaps;
    const unsigned successor_rows = successors ? PRECURSOR_CHOICES * (2 * gap_count + 1) * SUCCESSOR_CELLS : 0;
    const unsigned first_cells = first && argument < RESIDUAL_SHORT ? FIRST_VISIT : 0;
    const unsigned *dwells = !argument ? residual_default : residual_dwells;
    unsigned dwell_count = 0;
    if (first) {
        if (!argument)
            dwell_count = ARRAY_LEN(residual_default);
        if (argument == RESIDUAL_SHORT)
            dwell_count = RESIDUAL_SPLIT;
        if (argument == RESIDUAL_LONG) {
            dwells += RESIDUAL_SPLIT;
            dwell_count = ARRAY_LEN(residual_dwells) - RESIDUAL_SPLIT;
        }
    }
    struct pph_packet *const p = &PACKET;
    memset(p, 0, offsetof(struct pph_packet, rows));
    p->magic = MAGIC;
    p->version = 3;
    p->argument = argument;
    p->stride = sizeof(struct pph_row);
    p->expected = VISITS * (legacy + sweep + first_cells + dwell_count * RESIDUAL_CELLS) + successor_rows;
    p->test_id = test_id;
    p->runner = PDF_CODE;
    p->settle = pc(pph_settle);
    p->launch = pc(pph_launch);
    p->slots = pc(pph_post_slots);
    p->entry = PDF_FIRST + 24;
    p->follower = PDF_FIRST + 32;
    p->destination = first ? p->entry : PDF_FINAL;
    p->stamp = first ? p->entry : PDF_FINAL + 4;
    p->demand = PDF_DEMAND;
    p->victim = PDF_VICTIM;
    p->precursor = PPH_LINE;
    p->precursor_victim = PPH_VICTIM;
    p->sink = PDF_SINK + 4;
    memcpy(p->primes, primes, sizeof primes);
    p->initial_ri = *refresh;
    p->origin = TICKS_READ();
    p->elapsed = p->origin;
    if (accu_refresh_devices_busy() || !(p->initial_ri & ENABLE) || (first && !accu_guard_rcp_origin(&p->origin))) {
        p->flags = BAD_SETUP;
        goto done;
    }
    vi[0] = 0;
    vi[5] = 0x03e52239;
    vi[6] = 525;
    vi[7] = SHORT_H;
    vi[8] = 0x0c150c15;
    if (!accu_probe_quiet_video()) {
        p->flags = BAD_SETUP;
        goto done;
    }
    p->control = vi[0];
    p->hstart = vi[9];
    p->vstart = vi[10];
    p->hsync = vi[7];
    p->vsync = vi[6];
    p->leap = vi[8];
    const size_t bytes = (uintptr_t)pph_runner_end - (uintptr_t)pph_runner;
    if (bytes > PDF_LIMIT || p->control || p->hstart || p->vstart != EMPTY || p->hsync != SHORT_H) {
        p->flags = BAD_SETUP;
        goto done;
    }
    accu_install_code((void *)PDF_CODE, pph_runner, bytes);
    accu_install_code((void *)PDF_FIRST, pph_first, 64);
    accu_install_code((void *)PDF_FINAL, pph_final, 32);
    for (unsigned i = 0; i < sizeof primes / sizeof *primes; ++i) {
        data_cache_hit_writeback_invalidate(CachedAddr((void *)(uintptr_t)primes[i]), 4);
        *word(primes[i]) = seed(primes[i]);
    }
    if ((legacy && !collect_legacy(p, argument, legacy)) || (sweep && !collect_sweep(p, argument, sweep)))
        goto done;
    if (first) {
        install_first(p);
        if ((first_cells && !collect_first(p, first_cells)) ||
            (dwell_count && !collect_residual(p, dwells, dwell_count)))
            goto done;
    }
    if (successors) {
        if (!install_successor_image(p)) {
            p->flags |= BAD_SETUP;
            goto done;
        }
        collect_successors(p, successor_rows, compact);
    }
done:
    p->final_ri = *refresh;
    if (p->count != p->expected || ((p->initial_ri ^ p->final_ri) & ~BANK) || accu_refresh_devices_busy())
        p->flags |= BAD_SETUP;
    accu_exact(result, p->flags, 0);
    if (!p->flags) {
        if (first_cells)
            score_first(result, p);
        if (dwell_count)
            score_residual(result, p, VISITS * first_cells, dwells, dwell_count);
        if (successors)
            score_successors(result, p);
        score_legacy(result, p, VISITS * legacy);
        for (unsigned i = VISITS * legacy; i < VISITS * (legacy + sweep); i += SWEEP_CELLS)
            score_spacing(result, p, &p->rows[i]);
    }
    if (p->flags)
        accu_exact(result, p->flags, 0);
}

static void test(struct accu_result *result) { run(result, ID); }
static void successor_test(struct accu_result *result) { run(result, SUCCESSOR_ID); }
static void first_fetch_test(struct accu_result *result) { run(result, FIRST_ID); }

static const struct accu_parameter_range ranges[] = {
    {1, 1, 1, "Two BANK ages"},
    {2, 2, 1, "Two BANK ages, reverse first"},
    {3, 3, 1, "Precursor spacing at two BANK ages"},
    {4, 4, 1, "Precursor spacing at two BANK ages, reverse first"},
    {5, 5, 1, "Cold and resident successors after a posted store"},
    {6, 6, 1, "Cold and resident successors after a posted store, reverse"},
};
static const struct accu_parameters parameters = {.ranges = ranges, .range_count = sizeof ranges / sizeof *ranges};
const struct accu_test_meta accu_meta_2530 = {.parameters = &parameters};

static const struct accu_parameter_range first_ranges[] = {
    {1, 1, 1, "Original matrix"},
    {RESIDUAL_SHORT, RESIDUAL_LONG, 1, "Dwell sweep"},
};
static const struct accu_parameters first_parameters = {.ranges = first_ranges, .range_count = ARRAY_LEN(first_ranges)};
const struct accu_test_meta accu_meta_2852 = {.parameters = &first_parameters};

ACCU_TEST_TABLE(accu_posted_refill_history_tests) = {
    {ID, "cpu.precursor-before-posted-refill (CPU clocks)", test, .expansion = true,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_2530},
    {SUCCESSOR_ID, "cpu.posted-before-cold-or-resident-successor (CPU clocks)", successor_test, .expansion = true,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI},
    {FIRST_ID, "cpu.precursor-before-first-posted-fetch (CPU clocks)", first_fetch_test, .expansion = true,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI | ACCU_TEST_RCP_PHASE_ENTRY, .meta = &accu_meta_2852},
    {0},
};
