#include "cop1_pack_scope.h"

enum {
    CPD_FORWARD = 1, CPD_REVERSE, CPD_COMPACT,
    CPD_SPLIT_FORWARD, CPD_SPLIT_REVERSE, CPD_SPLIT_COMPACT,
    CPN_FORWARD, CPN_REVERSE,
    CPD_MAGIC = 0x43504431, /* CPD1 */
    CPD_SPLIT_MAGIC = 0x43505331, /* CPS1 */
    CPD_BAD_RI = 64, CPD_BAD_TAG = 128, CPD_BAD_MATCH = 256,
    CPD_REFRESH = 0x20000, CPD_BANK = 0x10000,
};
static const struct {
    uint8_t rows[5];
    uint16_t leads[2];
} cpd_plan = {{1, 2, 4, 8, 64}, {192, 2760}};
enum { CPD_LENGTHS = sizeof cpd_plan.rows, CPD_AGES = 2,
       CPD_CELLS = CPD_LENGTHS * CPD_AGES * PACK_PHASES * PACK_ARMS,
       CPD_TRIALS = 2 * CPD_CELLS, CPD_SHORT_CELLS = 2 * PACK_PHASES * PACK_ARMS };

static const uint8_t cpd_split_states[] __attribute__((section(".rodata.cpd_split_states"))) = {
    PACK_CLEAN, CPD_INPUT_DIRTY, CPD_OUTPUT_DIRTY, PACK_DIRTY,
};
enum {
    CPD_SPLIT_STATES = sizeof cpd_split_states,
    CPD_SPLIT_CUTS = 4, CPD_SPLIT_SHORT_CUTS = 3,
    CPD_SPLIT_CELLS = CPD_SPLIT_CUTS * PACK_PHASES * PACK_SCHEDULES * CPD_SPLIT_STATES,
    CPD_SPLIT_SHORT_CELLS = CPD_SPLIT_SHORT_CUTS * PACK_SCHEDULES * CPD_SPLIT_STATES,
};

struct cpd_clock {
    uint32_t rows, origin, lead, done, ri_lo, ri_hi, ri_before, ri_after, prime, fcsr;
    uint32_t stamp[6], before[4], after[4];
};
struct cpd_row {
    struct pack_trial sample;
    uint32_t visit;
    struct cpd_clock bus;
};
struct cpd_packet {
    uint32_t magic, version, profile, expected, complete, flags, elapsed, origin;
    uint32_t target, donor, code, body[2], busy[2], ai[2];
    struct cpd_row trials[CPD_TRIALS];
};
#define CPD_CODE ACCU_SCRATCH(cache_pressure_code)
#define CPD_CLOCK ((volatile struct cpd_clock *)UncachedAddr(ACCU_SCRATCH(isolated_fill_live)))

_Static_assert(CPD_CODE_BYTES <= ACCU_cache_pressure_code_BYTES && !(CPD_CODE_BYTES & 31) &&
               CPD_CONVERTED + 4 * sizeof(uint32_t) <= ACCU_isolated_fill_live_BYTES &&
               2 * CPD_SPLIT_CELLS <= CPD_TRIALS &&
               sizeof(struct cpd_clock) == CPD_LIVE_BYTES &&
               offsetof(struct cpd_clock, stamp) == CPD_STAMPS &&
               offsetof(struct cpd_clock, before) == CPD_TAG_BEFORE &&
               offsetof(struct cpd_clock, after) == CPD_TAG_AFTER &&
               sizeof(struct cpd_row) == 156 && offsetof(struct cpd_packet, trials) == 68 &&
               sizeof(struct cpd_packet) + 64 <= ACCU_probe_packet_BYTES, "CPD1 worker and raw capture");

extern const uint32_t cpd_tight[], cpd_spaced[], cpd_tight_body[], cpd_spaced_body[];
extern const uint32_t cpd_tight_prestore[], cpd_spaced_prestore[];
typedef void cpd_worker(uintptr_t, unsigned, volatile struct cpd_clock *, unsigned);

static void cpd_restore(void)
{
    uint32_t *const target = pack_target();
    data_cache_hit_writeback_invalidate(target, SWEEP_BYTES);
    data_cache_hit_writeback_invalidate(target + COP1_WINDOW_ALIAS / sizeof(uint32_t), SWEEP_BYTES);
    accu_probe_restore_video();
    accu_cop1_restore_timing();
}

static bool cpd_quiet(uint32_t *busy, uint32_t *ai)
{
    *busy = accu_refresh_devices_busy();
    *ai = *(volatile const uint32_t *)0xa450000cu;
    return pack_quiet(*busy, *ai);
}

static uint32_t cpd_tag(uint32_t address)
{
    return ((address & 0x1ffff000u) >> 4) | 0xc0u;
}

static bool cpd_timing(struct cpd_row *row, uint32_t *target, uint32_t origin, unsigned rows,
                       unsigned lead, unsigned done)
{
    struct pack_trial *const s = &row->sample;
    pack_seed(target);
    volatile struct cpd_clock *const live = CPD_CLOCK;
    *live = (struct cpd_clock){.rows = rows, .origin = origin, .lead = lead};
    ((cpd_worker *)CPD_CODE)((uintptr_t)target, s->state, live, s->phase);
    row->bus = *live;
    const struct cpd_clock *const bus = &row->bus;
    if (bus->done != done) {
        s->bad |= CPD_BAD_RI;
        return false;
    }

    pack_read_clock(s, bus->stamp, origin, bus->fcsr);
    s->count = bus->stamp[3] - bus->stamp[2];
    const int32_t age_error = (int32_t)(bus->stamp[2] - bus->ri_hi) - (int32_t)lead;
    if (age_error < -8 || age_error > 8 || bus->ri_hi - bus->ri_lo > 96 ||
        (bus->ri_before & (CPD_REFRESH | CPD_BANK)) != (CPD_REFRESH | CPD_BANK) ||
        !(bus->ri_after & CPD_REFRESH) || bus->prime != donor_word(2 * PACK_WORDS - 1))
        s->bad |= CPD_BAD_RI;
    return true;
}

static void cpd_tags(struct cpd_row *row, uint32_t *target, unsigned rows, unsigned input, unsigned output)
{
    struct pack_trial *const s = &row->sample;
    const struct cpd_clock *const bus = &row->bus;
    /* Index Load Tag samples the first and last measured input and
       output indices. Backing RAM is checked before the target flush.
       VR4300 UM §§4.9, 11.2.2 and 11.3.2 describe dirty replacement. */
    const unsigned offsets[] = {0, (rows - 1) * COP1_WINDOW_LINE,
                                CPD_PLANE_BYTES, CPD_PLANE_BYTES + (rows - 1) * COP1_WINDOW_LINE};
    const uint32_t prior = (uintptr_t)target + (s->state == PACK_HOT ? 0 : COP1_WINDOW_ALIAS);
    for (unsigned i = 0; i < 4; ++i) {
        const uint32_t mask = 0xffffffc0u;
        const unsigned last = (i & 1) ? rows - 1 : 0;
        const uint32_t after = last < (i < 2 ? input : output) ? (uintptr_t)target : prior;
        if ((bus->before[i] & mask) != cpd_tag(prior + offsets[i]) ||
            (bus->after[i] & mask) != cpd_tag(after + offsets[i]))
            s->bad |= CPD_BAD_TAG;
    }
}

static void cpd_measure(struct cpd_row *row, uint32_t *target, uint32_t origin, unsigned rows,
                        unsigned lead, bool prestore)
{
    if (!cpd_timing(row, target, origin, rows, lead, prestore ? CPD_PRESTORE_DONE : CPD_PACKED_DONE))
        return;
    struct pack_trial *const s = &row->sample;
    cpd_tags(row, target, rows, rows, prestore ? 0 : rows);
    if (prestore) {
        volatile const uint32_t *const converted = (const volatile void *)
            ((const volatile uint8_t *)CPD_CLOCK + CPD_CONVERTED);
        for (unsigned lane = 0; lane < WORDS_PER_ROW; ++lane)
            if (converted[lane] != (uint32_t)operands[operand_index(0, lane)].fixed)
                s->bad |= BAD_PACK;
    }
    pack_check(s, target, rows, prestore);
}

static bool cpd_match(const struct cpd_row *const group, unsigned states)
{
    uint32_t lo = 0, hi = UINT32_MAX;
    for (unsigned state = 0; state < states; ++state) {
        const struct cpd_row *const r = &group[state];
        const uint32_t half = r->sample.phase & 1;
        const uint32_t young = 2 * (r->bus.stamp[2] - r->bus.ri_hi) + half;
        const uint32_t old = 2 * (r->bus.stamp[2] - r->bus.ri_lo) + half + 1;
        if (young > lo)
            lo = young;
        if (old < hi)
            hi = old;
    }
    return lo <= hi;
}

static bool cpd_reversed(unsigned visit, unsigned profile)
{
    return (visit != 0) ^ (profile == CPD_REVERSE || profile == CPD_SPLIT_REVERSE);
}

static unsigned cpd_visits_per_order(unsigned profile)
{
    if (profile == CPD_COMPACT)
        return CPD_SHORT_CELLS;
    if (profile == CPD_SPLIT_COMPACT)
        return CPD_SPLIT_SHORT_CELLS;
    return profile < CPD_SPLIT_FORWARD ? CPD_CELLS : CPD_SPLIT_CELLS;
}

static bool cpd_compact(unsigned profile)
{
    return profile == CPD_COMPACT || profile == CPD_SPLIT_COMPACT;
}

static void cpd_grade(struct accu_result *result, struct cpd_packet *p, unsigned per_visit)
{
    for (unsigned i = 0; i < p->complete; i += PACK_STATES) {
        const bool reverse = cpd_reversed(i / per_visit, p->profile);
        const struct cpd_row *const group = &p->trials[i];
        const struct cpd_row *const rows[PACK_STATES] = {
            group + (reverse ? 2 : 0), group + 1, group + (reverse ? 0 : 2),
        };
        if (!cpd_match(group, PACK_STATES)) {
            p->flags |= CPD_BAD_MATCH;
            continue;
        }
        const struct cpd_row *const hot = rows[PACK_HOT - 1];
        const struct pack_trial *const clean = &rows[PACK_CLEAN - 1]->sample;
        const struct pack_trial *const dirty = &rows[PACK_DIRTY - 1]->sample;
        const unsigned n = hot->bus.rows, phase = hot->sample.phase % 3;
        const bool tight = hot->sample.schedule == PACK_TIGHT;
        const int32_t hot_expected = n * (tight ? 68 : 57) + 5;
        accu_timing_check(result, hot->sample.clocks, hot_expected, hot_expected);

        /* At the early RI gate, the short prefixes end before the next
           refresh aperture. One and two rows also fit the later gate.
           The fixed first-row/drain cost and each extra pair of misses
           come from the matched console cuts, in CPU clocks. */
        if ((hot->bus.lead == cpd_plan.leads[0] && n < PACK_ROWS) || n <= 2) {
            const int32_t clean_expected = tight ? 153 * n + 5 + (phase == 0) :
                291 * n / 2 + 5 + (phase == 0 || (n == 1 && phase == 2));
            const int32_t extra = 12 * n - 9;
            accu_timing_check(result, clean->clocks, clean_expected, clean_expected);
            accu_timing_check(result, (int32_t)dirty->clocks - (int32_t)clean->clocks, extra, extra);
        }
    }
}

static void cpd_grade_split(struct accu_result *result, struct cpd_packet *p, unsigned per_visit)
{
    for (unsigned i = 0; i < p->complete; i += CPD_SPLIT_STATES) {
        const struct cpd_row *const group = &p->trials[i];
        if (!cpd_match(group, CPD_SPLIT_STATES)) {
            p->flags |= CPD_BAD_MATCH;
            continue;
        }
        const bool reverse = cpd_reversed(i / per_visit, p->profile);
        const struct cpd_row *const clean = &group[reverse ? 3 : 0];
        const int32_t clocks = clean->sample.clocks;
        const int32_t input = group[reverse ? 2 : 1].sample.clocks - clocks;
        const int32_t output = group[reverse ? 1 : 2].sample.clocks - clocks;
        const int32_t both = group[reverse ? 0 : 3].sample.clocks - clocks;
        const unsigned n = clean->bus.rows, phase = clean->sample.phase % 3;
        const bool tight = clean->sample.schedule == PACK_TIGHT;
        if (clean->bus.done == CPD_PRESTORE_DONE) {
            /* All four converted words are available before the first SW
               with the same interval for each donor preparation. */
            const int32_t expected = (tight ? 96 : 88) - (phase == 1);
            accu_timing_check(result, clocks, expected, expected);
            accu_timing_check(result, input, 0, 0);
            accu_timing_check(result, output, 0, 0);
            accu_timing_check(result, both, 0, 0);
        } else {
            /* The matched early console cuts give three clocks per row
               for the input victim and nine per intervening row boundary
               for the output victim. Their sum is the CPD1 holdout. */
            const int32_t expected = tight ? 153 * n + 5 + (phase == 0) :
                291 * n / 2 + 5 + (phase == 0 || (n == 1 && phase == 2));
            const int32_t input_extra = 3 * n, output_extra = 9 * (n - 1);
            accu_timing_check(result, clocks, expected, expected);
            accu_timing_check(result, input, input_extra, input_extra);
            accu_timing_check(result, output, output_extra, output_extra);
            accu_timing_check(result, both, input_extra + output_extra, input_extra + output_extra);
        }
    }
}

static void cpd_collect(struct accu_result *result, struct cpd_packet *p, unsigned profile,
                        uint32_t origin)
{
    const bool split = profile >= CPD_SPLIT_FORWARD;
    const bool compact = cpd_compact(profile);
    const unsigned per_visit = cpd_visits_per_order(profile);
    const unsigned states = split ? CPD_SPLIT_STATES : PACK_STATES;
    const unsigned phases = profile == CPD_SPLIT_COMPACT ? 1 : PACK_PHASES;
    const uint32_t *const images[] = {cpd_tight, cpd_spaced, cpd_tight_prestore, cpd_spaced_prestore};
    uint32_t *const target = pack_target();
    p->magic = split ? CPD_SPLIT_MAGIC : CPD_MAGIC;
    p->profile = profile;
    p->expected = compact ? per_visit : 2 * per_visit;
    p->complete = 0;
    p->flags = 0;
    unsigned loaded = 2 * PACK_SCHEDULES;
    for (unsigned i = 0; i < p->expected; ++i) {
        const unsigned visit = i / per_visit, step = i % per_visit;
        unsigned cell = cpd_reversed(visit, profile) ? per_visit - 1 - step : step;
        const unsigned state = split ? cpd_split_states[cell % states] : PACK_HOT + cell % states;
        cell /= states;
        const unsigned schedule = cell % PACK_SCHEDULES;
        cell /= PACK_SCHEDULES;
        const unsigned phase = cell % phases;
        cell /= phases;
        const bool prestore = split && cell == (compact ? CPD_SPLIT_SHORT_CUTS : CPD_SPLIT_CUTS) - 1;
        const unsigned rows = prestore ? 1 : split ? 1u << (compact ? 2 * cell : cell) :
                                                     cpd_plan.rows[compact ? 3 * cell : cell % CPD_LENGTHS];
        const unsigned lead = cpd_plan.leads[split || compact ? 0 : cell / CPD_LENGTHS];
        const unsigned image = schedule + prestore * PACK_SCHEDULES;
        struct cpd_row *const row = &p->trials[p->complete++];
        *row = (struct cpd_row){.sample = {.state = state, .schedule = schedule, .phase = phase},
                               .visit = visit};
        if (image != loaded) {
            accu_install_code(CPD_CODE, images[image], CPD_CODE_BYTES);
            loaded = image;
        }
        cpd_measure(row, target, origin, rows, lead, prestore);
        p->flags |= row->sample.bad;
    }
    if (!cpd_quiet(&p->busy[1], &p->ai[1]))
        p->flags |= BAD_IDLE;
    if (!p->flags) {
        if (split)
            cpd_grade_split(result, p, per_visit);
        else
            cpd_grade(result, p, per_visit);
    }
}

static void cpd_run(struct accu_result *result, unsigned profile, bool from_default)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    const uint32_t start = TICKS_READ();
    struct cpd_packet *const p = UncachedAddr(ACCU_SCRATCH(probe_packet));
    memset(p, 0, offsetof(struct cpd_packet, trials));
    p->magic = profile >= CPD_SPLIT_FORWARD ? CPD_SPLIT_MAGIC : CPD_MAGIC;
    p->version = 1;
    p->profile = profile;
    p->expected = cpd_visits_per_order(profile) * (cpd_compact(profile) ? 1 : 2);
    uint32_t *const target = pack_target();
    p->target = (uintptr_t)target;
    p->donor = p->target + COP1_WINDOW_ALIAS;
    p->code = (uintptr_t)CPD_CODE;
    p->body[PACK_TIGHT] = p->code + (cpd_tight_body - cpd_tight) * sizeof *cpd_tight;
    p->body[PACK_SPACED] = p->code + (cpd_spaced_body - cpd_spaced) * sizeof *cpd_spaced;

    accu_probe_save_video();
    if (!from_default)
        accu_cop1_begin_timing();
    accu_on_cleanup(cpd_restore);
    uint32_t origin;
    if (!cpd_quiet(&p->busy[0], &p->ai[0]) || !accu_probe_quiet_ntsc_video() || !accu_rdp_entry_phase(&origin)) {
        p->flags = BAD_IDLE;
        accu_exact(result, p->flags, 0);
        if (!from_default)
            accu_probe_capture(COP1_PACK_ID, p, offsetof(struct cpd_packet, trials));
        return;
    }
    p->origin = origin;
    if (!from_default)
        accu_exact(result, 0, 0);
    cpd_collect(result, p, profile, origin);
    if (from_default && !p->flags)
        cpd_collect(result, p, CPD_SPLIT_COMPACT, origin);
    if (p->flags)
        accu_exact(result, p->flags, 0);
    p->elapsed = TICKS_READ() - start;
    if (!from_default)
        accu_probe_capture(COP1_PACK_ID, p, offsetof(struct cpd_packet, trials) + p->complete * sizeof *p->trials);
}

#include "cop1_pack_next_miss.inc"

static const struct accu_parameter_range cpd_ranges[] = {
    {CPD_FORWARD, CPN_REVERSE, 1, "Packing prefixes and next-miss cuts"},
};
static const struct accu_parameters cpd_parameters = {
    .ranges = cpd_ranges, .range_count = sizeof cpd_ranges / sizeof *cpd_ranges,
};
const struct accu_test_meta accu_meta_796 = {.parameters = &cpd_parameters};
