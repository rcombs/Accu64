#define IDL_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.101.icache_demand_locality")))
#define IDL_DATA __attribute__((section(".rodata.accu64.after_scopes.final.101.icache_demand_locality")))

enum {
    IDL_STOPPED, IDL_EMPTY, IDL_VISIBLE, IDL_VIDEOS,
};

enum {
    IDL_MAGIC = 0x49444c31, /* IDL1 */
    IDL_PLACEMENTS = 4, IDL_MAIN_PLACEMENTS = 2, IDL_LENGTHS = 5, IDL_PHASES = 12,
    IDL_NOPRIME = 0, IDL_PRIME_A, IDL_PRIME_B, IDL_PRIME_REMOTE,
    IDL_STOP_CELLS = IDL_PLACEMENTS * IDL_LENGTHS + IDL_MAIN_PLACEMENTS * 3,
    IDL_BEAM_CELLS = IDL_MAIN_PLACEMENTS * IDL_PHASES * 2,
    IDL_ROWS = VISITS * PLACEMENTS * (IDL_STOP_CELLS + 2 * IDL_BEAM_CELLS),
    IDL_BAD_PRIME = 16,
};

struct idl_placement {
    unsigned a, b, relocated, prime_b;
};
static const struct idl_placement idl_addresses[] IDL_DATA = {
    {ACCU_idr_a_OFFSET, ACCU_idr_near_OFFSET, ACCU_idr_near_warm_OFFSET, ACCU_idl_prime_near_OFFSET},
    {ACCU_idr_a_OFFSET, ACCU_idr_far_OFFSET, ACCU_idr_far_warm_OFFSET, ACCU_idl_prime_far_OFFSET},
    {ACCU_idr_a_OFFSET, ACCU_idl_short_OFFSET, ACCU_idl_short_warm_OFFSET, 0},
    {ACCU_idl_cross_a_OFFSET, ACCU_idl_cross_b_OFFSET, ACCU_idl_cross_warm_OFFSET, 0},
};
static const unsigned idl_pairs[] IDL_DATA = {1, 2, 4, 8, 16};
static const unsigned idl_ages[] IDL_DATA = {0, 8, 16, 24, 32, 40, 48, 80, 112, 144, IDR_LAUNCH, 768};

struct idl_sample {
    struct cut cut;
    uint32_t age, prime_address, prime_open, prime_close, prime_word;
};

struct idl_row {
    uint32_t visit, mode, placement, pairs, prime, collide, flags, a_pc, b_pc;
    struct idl_sample sample;
};

struct idl_report {
    uint32_t magic, version, complete, flags, stride, runner, open, pair, close, scan, tv, line;
    uint32_t h_start, v_start, x_scale, y_scale;
    struct devices state[VISITS][IDL_VIDEOS][2];
    struct idl_row row[IDL_ROWS];
};

_Static_assert(sizeof(struct idl_sample) == IDL_SAMPLE_BYTES &&
               offsetof(struct idl_sample, prime_close) == IDL_PRIME_CLOSE &&
               sizeof(struct idl_row) == 96 && offsetof(struct idl_report, row) == 1024 &&
               sizeof(struct idl_report) <= ACCU_probe_packet_BYTES, "Locality packet and runner ABI");

ACCU_SCRATCH_CHECK(idl_short, IDR_HELPER_BYTES, IDR_LINE);
ACCU_SCRATCH_CHECK(idl_short_warm, IDR_HELPER_BYTES, IDR_LINE);
ACCU_SCRATCH_CHECK(idl_cross_a, IDR_HELPER_BYTES, IDR_LINE);
ACCU_SCRATCH_CHECK(idl_cross_b, IDR_HELPER_BYTES, IDR_LINE);
ACCU_SCRATCH_CHECK(idl_cross_warm, IDR_HELPER_BYTES, IDR_LINE);
ACCU_SCRATCH_CHECK(idl_prime_a, 16, 16);
ACCU_SCRATCH_CHECK(idl_prime_near, 16, 16);
ACCU_SCRATCH_CHECK(idl_prime_far, 16, 16);
ACCU_SCRATCH_CHECK(idl_prime_remote, 16, 16);
ACCU_SCRATCH_BEFORE(idr_a, idl_prime_a);
ACCU_SCRATCH_BEFORE(idl_prime_a, idl_prime_remote);
ACCU_SCRATCH_BEFORE(idl_prime_remote, idr_runner);
ACCU_SCRATCH_BEFORE(idr_runner, idl_short);
ACCU_SCRATCH_BEFORE(idl_short, idl_short_warm);
ACCU_SCRATCH_BEFORE(idl_short_warm, idr_near);
ACCU_SCRATCH_BEFORE(idr_near, idl_prime_near);
ACCU_SCRATCH_BEFORE(idl_prime_near, idr_near_warm);
ACCU_SCRATCH_BEFORE(timed_scanout, idl_cross_a);
ACCU_SCRATCH_BEFORE(idl_cross_a, idl_cross_b);
ACCU_SCRATCH_BEFORE(idl_cross_b, idl_cross_warm);
ACCU_SCRATCH_BEFORE(idl_cross_warm, idr_far);
ACCU_SCRATCH_BEFORE(idr_far, idl_prime_far);
ACCU_SCRATCH_BEFORE(idl_prime_far, idr_far_warm);
_Static_assert(IC_INDEX(idl_short) == IC_INDEX(idr_a) &&
               IC_INDEX(idl_cross_a) == IC_INDEX(idr_a) && IC_INDEX(idl_cross_b) == IC_INDEX(idr_a) &&
               IC_INDEX(idl_short_warm) == IC_INDEX(idr_near_warm) &&
               IC_INDEX(idl_cross_warm) == IC_INDEX(idr_near_warm),
               "Equal separations have matching demand and relocated indices");

_Static_assert((ACCU_idl_prime_remote_OFFSET & 0x7ff) == (ACCU_idl_prime_a_OFFSET & 0x7ff) &&
               (ACCU_idl_prime_a_OFFSET >> 11) == (ACCU_idr_a_OFFSET >> 11) &&
               (ACCU_idl_prime_near_OFFSET >> 11) == (ACCU_idr_near_OFFSET >> 11) &&
               (ACCU_idl_prime_far_OFFSET >> 11) == (ACCU_idr_far_OFFSET >> 11),
               "The primes use matching offsets in explicitly chosen physical pages");

extern const uint32_t idl_runner[], idl_open[], idl_pair[], idl_close[];
typedef unsigned (*idl_run)(uintptr_t, uintptr_t, unsigned, struct idl_sample *);

static const unsigned idl_prime_slots[] IDL_DATA = {
    ACCU_idl_prime_a_OFFSET, ACCU_idl_prime_near_OFFSET,
    ACCU_idl_prime_far_OFFSET, ACCU_idl_prime_remote_OFFSET,
};

static inline uint32_t idl_seed(unsigned offset)
{
    return 0x975a831fu ^ offset;
}

static IDL_CODE bool idl_programs(bool install)
{
    static const unsigned a_slots[] IDL_DATA = {ACCU_idr_a_OFFSET, ACCU_idl_cross_a_OFFSET};
    bool intact = true;
    for (unsigned i = 0; i < sizeof a_slots / sizeof *a_slots; ++i) {
        void *const dest = accu_scratch + a_slots[i];
        if (install)
            accu_install_code(dest, idr_a0, IDR_HELPER_BYTES);
        else
            intact &= code_intact(dest, idr_a0, IDR_HELPER_BYTES);
    }
    for (unsigned i = 0; i < IDL_PLACEMENTS; ++i) {
        const struct idl_placement *const p = &idl_addresses[i];
        void *const b = accu_scratch + p->b;
        void *const warm = accu_scratch + p->relocated;
        if (install) {
            accu_install_code(b, idr_b0, IDR_HELPER_BYTES);
            accu_install_code(warm, idr_b0, IDR_HELPER_BYTES);
        } else {
            intact &= code_intact(b, idr_b0, IDR_HELPER_BYTES);
            intact &= code_intact(warm, idr_b0, IDR_HELPER_BYTES);
        }
    }
    for (unsigned i = 0; i < sizeof idl_prime_slots / sizeof *idl_prime_slots; ++i) {
        const unsigned slot = idl_prime_slots[i];
        void *const dest = accu_scratch + slot;
        volatile uint32_t *const ram = UncachedAddr(dest);
        if (install)
            data_cache_hit_writeback_invalidate(dest, 16);
        for (unsigned w = 0; w < 4; ++w) {
            const uint32_t value = idl_seed(slot + w * 4);
            if (install)
                ram[w] = value;
            else
                intact &= ram[w] == value;
        }
    }
    __asm__ volatile("sync" ::: "memory");
    return intact;
}

static IDL_CODE unsigned idl_plan(struct idl_row *r, unsigned cell)
{
    unsigned offset = 0;
    r->collide = cell % PLACEMENTS;
    cell /= PLACEMENTS;
    if (r->mode != IDL_STOPPED) {
        r->placement = cell / (2 * IDL_PHASES);
        r->pairs = cell & 1 ? 16 : 1;
        r->sample.age = idl_ages[cell / 2 % IDL_PHASES];
    } else {
        const unsigned slope = IDL_PLACEMENTS * IDL_LENGTHS;
        r->sample.age = IDR_LAUNCH;
        if (cell < slope) {
            r->placement = cell / IDL_LENGTHS;
            r->pairs = idl_pairs[cell % IDL_LENGTHS];
        } else {
            r->placement = (cell - slope) / 3;
            r->prime = 1 + (cell - slope) % 3;
            r->pairs = 1;
        }
    }
    const struct idl_placement *const p = &idl_addresses[r->placement];
    r->a_pc = (uintptr_t)accu_scratch + p->a;
    r->b_pc = (uintptr_t)accu_scratch + (r->collide ? p->b : p->relocated);
    if (r->prime == IDL_PRIME_A)
        offset = ACCU_idl_prime_a_OFFSET;
    else if (r->prime == IDL_PRIME_B)
        offset = p->prime_b;
    else if (r->prime == IDL_PRIME_REMOTE)
        offset = ACCU_idl_prime_remote_OFFSET;
    if (offset)
        r->sample.prime_address = (uintptr_t)UncachedAddr(accu_scratch + offset);
    return offset;
}

static IDL_CODE void idl_measure(struct idl_row *r, unsigned cell, idl_run run)
{
    const unsigned offset = idl_plan(r, cell);
    struct idl_sample *const s = &r->sample;
    const bool enabled = r->mode != IDL_STOPPED;
    if (run(r->a_pc, r->b_pc, r->pairs | (enabled << 8), s)) {
        r->flags = BAD_PHASE;
        return;
    }
    const struct cut *const c = &s->cut;
    const uint32_t age = s->prime_open - c->beam_hi, tail = c->open - s->prime_close;
    if (c->a != r->pairs || c->b != r->pairs)
        r->flags |= BAD_RETURN;
    if (s->prime_word != (offset ? idl_seed(offset) : 0))
        r->flags |= IDL_BAD_PRIME;
    if (age < s->age || age > s->age + 12 || tail > 16 ||
        s->prime_close - s->prime_open > 160 || c->beam_hi - c->beam_lo > 128 ||
        c->after_count - c->close > 128 || c->close == c->open ||
        (enabled && (c->previous != IDR_BEAM - 2 || c->beam != IDR_BEAM || c->after != IDR_BEAM)))
        r->flags |= BAD_PHASE;
}

static IDL_CODE bool idl_video(unsigned mode, uint32_t scan)
{
    if (!video(mode == IDL_VISIBLE, scan))
        return false;
    return mode != IDL_EMPTY || accu_vi_start_scanout(VISIBLE, WINDOW_H, EMPTY_V);
}

static IDL_CODE void idl_score(struct accu_result *result, const struct idl_report *p)
{
    /* The stopped minima use the two reciprocal observations. These
       ranges include cold and interactive hardware calibration and one
       Count of rounding margin. Retain the individual longer visits. */
    static const struct { int32_t lo, hi; } bands[IDL_PLACEMENTS][IDL_LENGTHS] IDL_DATA = {
        {{49, 52}, {99, 102}, {199, 202}, {399, 402}, {799, 802}},
        {{46, 48}, {89, 92}, {178, 181}, {353, 357}, {706, 709}},
        {{49, 52}, {99, 102}, {199, 202}, {400, 440}, {799, 844}},
        {{46, 48}, {89, 93}, {178, 181}, {354, 396}, {703, 741}},
    };
    int32_t fastest[IDL_PLACEMENTS][IDL_LENGTHS];
    for (unsigned j = 0; j < IDL_PLACEMENTS; ++j)
        for (unsigned k = 0; k < IDL_LENGTHS; ++k)
            fastest[j][k] = INT32_MAX;

    for (unsigned i = 0; i < p->complete; i += PLACEMENTS) {
        const struct idl_row *const first = &p->row[i];
        const struct cut *const warm = &p->row[i + first->collide].sample.cut;
        const struct cut *const cold = &p->row[i + 1 - first->collide].sample.cut;
        const int32_t control = (int32_t)(warm->close - warm->open);
        const unsigned clocks = 11 * first->pairs + 3;
        accu_timing_check(result, control, clocks / 2, (clocks + 1) / 2);
        if (first->mode == IDL_STOPPED && first->prime == IDL_NOPRIME) {
            const int32_t excess = (int32_t)(cold->close - cold->open) - control;
            int32_t *const cell = &fastest[first->placement][__builtin_ctz(first->pairs)];
            if (excess < *cell)
                *cell = excess;
        }
    }
    for (unsigned j = 0; j < IDL_PLACEMENTS; ++j)
        for (unsigned k = 0; k < IDL_LENGTHS; ++k)
            accu_timing_check(result, fastest[j][k], bands[j][k].lo, bands[j][k].hi);
}

void IDL_CODE accu_icache_demand_locality(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    accu_probe_save_video();
    accu_on_cleanup(accu_probe_restore_video);

    struct idl_report *const p = (void *)ACCU_SCRATCH(probe_packet);
    void *const code = ACCU_SCRATCH(idr_runner);
    void *const plane = ACCU_SCRATCH(timed_scanout);
    memset(p, 0, sizeof *p);
    p->magic = IDL_MAGIC;
    p->version = 1;
    p->stride = sizeof(struct idl_row);
    p->runner = (uintptr_t)code;
    p->open = p->runner + ((uintptr_t)idl_open - (uintptr_t)idl_runner);
    p->pair = p->runner + ((uintptr_t)idl_pair - (uintptr_t)idl_runner);
    p->close = p->runner + ((uintptr_t)idl_close - (uintptr_t)idl_runner);
    p->scan = PhysicalAddr(plane);
    p->tv = get_tv_type();
    p->line = IDR_BEAM;
    p->h_start = WINDOW_H;
    p->v_start = WINDOW_V;
    p->x_scale = 0x200;
    p->y_scale = 0x400;

    accu_install_code(code, idl_runner, IDR_RUNNER_BYTES);
    idl_programs(true);
    data_cache_hit_writeback_invalidate(plane, ACCU_timed_scanout_BYTES);
    volatile uint32_t *const pixels = UncachedAddr(plane);
    for (unsigned i = 0; i < ACCU_timed_scanout_BYTES / sizeof *pixels; ++i)
        pixels[i] = SCAN_WORD;
    __asm__ volatile("sync" ::: "memory");

    for (unsigned visit = 0; visit < VISITS; ++visit) {
        for (unsigned i = 0; i < IDL_VIDEOS; ++i) {
            const unsigned mode = visit ? IDL_VIDEOS - 1 - i : i;
            const bool enabled = mode != IDL_STOPPED;
            const unsigned vertical = mode == IDL_VISIBLE ? WINDOW_V : EMPTY_V;
            struct devices *const state = p->state[visit][mode];
            if (!idl_video(mode, p->scan)) {
                p->flags |= BAD_DEVICE;
                goto finish;
            }
            snapshot(&state[0]);
            if (!device_window_ok(&state[0], enabled, p->scan, vertical)) {
                p->flags |= BAD_DEVICE;
                goto finish;
            }

            const unsigned rows = PLACEMENTS * (enabled ? IDL_BEAM_CELLS : IDL_STOP_CELLS);
            const uint32_t status = C0_STATUS();
            C0_WRITE_STATUS(status & ~1u);
            for (unsigned j = 0; j < rows; ++j) {
                struct idl_row *const row = &p->row[p->complete++];
                row->visit = visit;
                row->mode = mode;
                idl_measure(row, visit ? rows - 1 - j : j, (idl_run)code);
                p->flags |= row->flags;
            }
            C0_WRITE_STATUS(status);

            snapshot(&state[1]);
            if (!device_window_ok(&state[1], enabled, p->scan, vertical) ||
                ((state[0].refresh ^ state[1].refresh) & ~0x10000u))
                p->flags |= BAD_DEVICE;
        }
    }

    if (!idl_programs(false) || !code_intact(code, idl_runner, IDR_RUNNER_BYTES))
        p->flags |= BAD_CODE;
    for (unsigned i = 0; i < ACCU_timed_scanout_BYTES / sizeof *pixels; ++i)
        if (pixels[i] != SCAN_WORD) {
            p->flags |= BAD_CODE;
            break;
        }

finish:
    const size_t bytes = offsetof(struct idl_report, row) + p->complete * sizeof(struct idl_row);
    data_cache_hit_writeback(p, bytes);
    accu_probe_capture(ACCU_ICACHE_REDIRECT_COLLISION, p, bytes);
    accu_exact(result, p->flags, 0);
    if (!p->flags && p->complete == IDL_ROWS)
        idl_score(result, p);
}

#undef IDL_DATA
#undef IDL_CODE
