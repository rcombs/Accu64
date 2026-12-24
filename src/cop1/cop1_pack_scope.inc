#include "cop1_pack_scope.h"

enum {
    CPD_FORWARD = 1, CPD_REVERSE, CPD_COMPACT,
    CPD_MAGIC = 0x43504431, /* CPD1 */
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
               CPD_LIVE_BYTES <= ACCU_isolated_fill_live_BYTES &&
               sizeof(struct cpd_clock) == CPD_LIVE_BYTES &&
               offsetof(struct cpd_clock, stamp) == CPD_STAMPS &&
               offsetof(struct cpd_clock, before) == CPD_TAG_BEFORE &&
               offsetof(struct cpd_clock, after) == CPD_TAG_AFTER &&
               sizeof(struct cpd_row) == 156 && offsetof(struct cpd_packet, trials) == 68 &&
               sizeof(struct cpd_packet) + 64 <= ACCU_probe_packet_BYTES, "CPD1 worker and raw capture");

extern const uint32_t cpd_tight[], cpd_spaced[], cpd_tight_body[], cpd_spaced_body[];
typedef void cpd_worker(uintptr_t, unsigned, volatile struct cpd_clock *, unsigned);

static void cpd_restore(void)
{
    uint32_t *const target = pack_target();
    data_cache_hit_writeback_invalidate(target, SWEEP_BYTES);
    data_cache_hit_writeback_invalidate(target + COP1_WINDOW_ALIAS / sizeof(uint32_t), SWEEP_BYTES);
    accu_probe_restore_video();
    accu_cop1_restore_timing();
}

static bool cpd_quiet(struct cpd_packet *p, unsigned edge)
{
    p->busy[edge] = accu_refresh_devices_busy();
    p->ai[edge] = *(volatile const uint32_t *)0xa450000cu;
    return pack_quiet(p->busy[edge], p->ai[edge]);
}

static uint32_t cpd_tag(uint32_t address)
{
    return ((address & 0x1ffff000u) >> 4) | 0xc0u;
}

static void cpd_measure(struct cpd_row *row, uint32_t *target, uint32_t origin, unsigned rows,
                        unsigned lead)
{
    struct pack_trial *const s = &row->sample;
    pack_seed(target);
    volatile struct cpd_clock *const live = CPD_CLOCK;
    *live = (struct cpd_clock){.rows = rows, .origin = origin, .lead = lead};
    ((cpd_worker *)CPD_CODE)((uintptr_t)target, s->state, live, s->phase);
    row->bus = *live;
    const struct cpd_clock *const bus = &row->bus;
    if (!bus->done) {
        s->bad |= CPD_BAD_RI;
        return;
    }

    pack_read_clock(s, bus->stamp, origin, bus->fcsr);
    s->count = bus->stamp[3] - bus->stamp[2];
    const int32_t age_error = (int32_t)(bus->stamp[2] - bus->ri_hi) - (int32_t)lead;
    if (age_error < -8 || age_error > 8 || bus->ri_hi - bus->ri_lo > 96 ||
        (bus->ri_before & (CPD_REFRESH | CPD_BANK)) != (CPD_REFRESH | CPD_BANK) ||
        !(bus->ri_after & CPD_REFRESH) || bus->prime != donor_word(2 * PACK_WORDS - 1))
        s->bad |= CPD_BAD_RI;

    /* Index Load Tag samples the first and last measured input and
       output indices. Backing RAM is checked before the target flush.
       VR4300 UM §§4.9, 11.2.2 and 11.3.2 describe dirty replacement. */
    const unsigned offsets[] = {0, (rows - 1) * COP1_WINDOW_LINE,
                                CPD_PLANE_BYTES, CPD_PLANE_BYTES + (rows - 1) * COP1_WINDOW_LINE};
    const uint32_t prior = (uintptr_t)target + (s->state == PACK_HOT ? 0 : COP1_WINDOW_ALIAS);
    for (unsigned i = 0; i < 4; ++i) {
        const uint32_t mask = 0xffffffc0u;
        if ((bus->before[i] & mask) != cpd_tag(prior + offsets[i]) ||
            (bus->after[i] & mask) != cpd_tag((uintptr_t)target + offsets[i]))
            s->bad |= CPD_BAD_TAG;
    }
    pack_check(s, target, rows);
}

static bool cpd_match(const struct cpd_row *const rows[PACK_STATES])
{
    uint32_t lo = 0, hi = UINT32_MAX;
    for (unsigned state = 0; state < PACK_STATES; ++state) {
        const struct cpd_row *const r = rows[state];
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

static void cpd_grade(struct accu_result *result, struct cpd_packet *p, unsigned per_visit)
{
    for (unsigned i = 0; i < p->complete; i += PACK_STATES) {
        const bool reverse = (i / per_visit != 0) ^ (p->profile == CPD_REVERSE);
        const struct cpd_row *const group = &p->trials[i];
        const struct cpd_row *const rows[PACK_STATES] = {
            group + (reverse ? 2 : 0), group + 1, group + (reverse ? 0 : 2),
        };
        if (!cpd_match(rows)) {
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

static void cpd_run(struct accu_result *result, unsigned profile, bool from_default)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    const uint32_t start = TICKS_READ();
    struct cpd_packet *const p = UncachedAddr(ACCU_SCRATCH(probe_packet));
    memset(p, 0, offsetof(struct cpd_packet, trials));
    p->magic = CPD_MAGIC;
    p->version = 1;
    p->profile = profile;
    const bool compact = profile == CPD_COMPACT;
    const unsigned per_visit = compact ? CPD_SHORT_CELLS : CPD_CELLS;
    p->expected = compact ? per_visit : CPD_TRIALS;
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
    if (!cpd_quiet(p, 0) || !accu_probe_quiet_ntsc_video() || !accu_rdp_entry_phase(&origin)) {
        p->flags = BAD_IDLE;
        accu_exact(result, p->flags, 0);
        if (!from_default)
            accu_probe_capture(COP1_PACK_ID, p, offsetof(struct cpd_packet, trials));
        return;
    }
    p->origin = origin;
    unsigned loaded = PACK_SCHEDULES;
    for (unsigned i = 0; i < p->expected; ++i) {
        const unsigned visit = i / per_visit, step = i % per_visit;
        const bool reverse = (visit != 0) ^ (profile == CPD_REVERSE);
        unsigned cell = reverse ? per_visit - 1 - step : step;
        const unsigned state = PACK_HOT + cell % PACK_STATES;
        cell /= PACK_STATES;
        const unsigned schedule = cell % PACK_SCHEDULES;
        cell /= PACK_SCHEDULES;
        const unsigned phase = cell % PACK_PHASES;
        cell /= PACK_PHASES;
        const unsigned rows = cpd_plan.rows[compact ? 3 * cell : cell % CPD_LENGTHS];
        const unsigned lead = cpd_plan.leads[compact ? 0 : cell / CPD_LENGTHS];
        struct cpd_row *const row = &p->trials[p->complete++];
        *row = (struct cpd_row){.sample = {.state = state, .schedule = schedule, .phase = phase},
                                .visit = visit};
        if (schedule != loaded) {
            accu_install_code(CPD_CODE, schedule == PACK_TIGHT ? cpd_tight : cpd_spaced, CPD_CODE_BYTES);
            loaded = schedule;
        }
        cpd_measure(row, target, origin, rows, lead);
        p->flags |= row->sample.bad;
    }
    if (!cpd_quiet(p, 1))
        p->flags |= BAD_IDLE;
    if (!from_default || p->flags)
        accu_exact(result, p->flags, 0);
    if (!p->flags)
        cpd_grade(result, p, per_visit);
    if (p->flags)
        accu_exact(result, p->flags, 0);
    p->elapsed = TICKS_READ() - start;
    if (!from_default)
        accu_probe_capture(COP1_PACK_ID, p, offsetof(struct cpd_packet, trials) + p->complete * sizeof *p->trials);
}

static const struct accu_parameter_range cpd_ranges[] = {
    {CPD_FORWARD, CPD_COMPACT, 1, "Refresh-gated packing prefixes"},
};
static const struct accu_parameters cpd_parameters = {
    .ranges = cpd_ranges, .range_count = sizeof cpd_ranges / sizeof *cpd_ranges,
};
const struct accu_test_meta accu_meta_796 = {.parameters = &cpd_parameters};
