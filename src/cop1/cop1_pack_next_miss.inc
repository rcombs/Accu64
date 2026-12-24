/* Hold the allocating SW and following LWC1 at fixed copied addresses
   while the row-one branch chooses the independent integer runway. */
enum { CPN_MAGIC = 0x43504e31 }; /* CPN1 */
enum { CPN_BEFORE, CPN_LOAD, CPN_FULL, CPN_ORIGINAL };
static const uint8_t cpn_pads[] __attribute__((section(".rodata.cpn_pads"))) = {0, 3, 6, 9, 12, 18, CPN_MAX_PAD};
enum {
    CPN_STATES = 2, CPN_NEW_CUTS = 3,
    CPN_CELLS = (sizeof cpn_pads * CPN_NEW_CUTS + 1) * PACK_PHASES * PACK_SCHEDULES * CPN_STATES,
    CPN_VISITS = 2 * CPN_CELLS,
};

struct cpn_row {
    struct cpd_row prefix;
    uint32_t pad, cut, loaded;
};
struct cpn_packet {
    uint32_t magic, version, profile, expected, complete, flags, elapsed, origin;
    uint32_t target, donor, code, body[2], busy[2], ai[2], store[2], second[2];
    struct cpn_row trials[CPN_VISITS];
};

_Static_assert(CPN_CODE_BYTES <= ACCU_cache_pressure_code_BYTES && !(CPN_CODE_BYTES & 31) &&
               sizeof(struct cpn_row) == 168 && offsetof(struct cpn_packet, trials) == 84 &&
               sizeof(struct cpn_packet) + 64 <= ACCU_probe_packet_BYTES, "CPN1 worker and trace capacity");

extern const uint32_t cpn_worker[], cpn_worker_body[], cpn_worker_branch[], cpn_worker_second[], cpn_worker_store[];
extern const uint32_t cpn_spaced_inputs[], cpn_spaced_inputs_end[];
extern const uint32_t cpn_before[], cpn_before_end[], cpn_load[], cpn_load_end[];

static void cpn_install(unsigned schedule, unsigned cut, unsigned pad)
{
    if (cut == CPN_ORIGINAL) {
        accu_install_code(CPD_CODE, schedule == PACK_TIGHT ? cpd_tight : cpd_spaced, CPD_CODE_BYTES);
        return;
    }
    uint32_t *const worker = (void *)CPD_CODE;
    uint32_t *const second = worker + (cpn_worker_second - cpn_worker);
    accu_install_code(worker, cpn_worker, CPN_CODE_BYTES);
    const size_t inputs_bytes = (cpn_spaced_inputs_end - cpn_spaced_inputs) * sizeof *worker;
    if (schedule == PACK_SPACED)
        accu_install_code(worker + (cpn_worker_body - cpn_worker), cpn_spaced_inputs, inputs_bytes);
    if (cut == CPN_BEFORE)
        accu_install_code(second, cpn_before, (cpn_before_end - cpn_before) * sizeof *worker);
    else if (cut == CPN_LOAD)
        accu_install_code(second, cpn_load, (cpn_load_end - cpn_load) * sizeof *worker);
    else if (schedule == PACK_SPACED)
        accu_install_code(second, cpn_spaced_inputs, inputs_bytes);
    const uint32_t branch = (*cpn_worker_branch & 0xffff0000u) |
        ((cpn_worker_second - cpn_worker_branch - 1 - pad) & 0xffffu);
    accu_install_code(worker + (cpn_worker_branch - cpn_worker), &branch, sizeof branch);
}

static void cpn_measure(struct cpn_row *row, uint32_t *target, uint32_t origin)
{
    const bool before = row->cut == CPN_BEFORE, through = row->cut == CPN_LOAD;
    const unsigned done = before ? CPN_BEFORE_DONE : through ? CPN_LOAD_DONE : CPD_PACKED_DONE;
    if (!cpd_timing(&row->prefix, target, origin, 2, cpd_plan.leads[0], done))
        return;
    const unsigned output_rows = before || through ? 1 : 2;
    cpd_tags(&row->prefix, target, 2, before ? 1 : 2, output_rows);
    if (through) {
        const volatile uint32_t *const loaded = (const volatile void *)
            ((const volatile uint8_t *)CPD_CLOCK + CPD_CONVERTED);
        row->loaded = *loaded;
        if (row->loaded != input_word(1, 0))
            row->prefix.sample.bad |= BAD_INPUT;
    }
    pack_check(&row->prefix.sample, target, output_rows, false);
}

static bool cpn_pair(const struct cpn_row *a, const struct cpn_row *b)
{
    const uint32_t young_a = a->prefix.bus.stamp[2] - a->prefix.bus.ri_hi;
    const uint32_t old_a = a->prefix.bus.stamp[2] - a->prefix.bus.ri_lo;
    const uint32_t young_b = b->prefix.bus.stamp[2] - b->prefix.bus.ri_hi;
    const uint32_t old_b = b->prefix.bus.stamp[2] - b->prefix.bus.ri_lo;
    return young_a <= old_b && young_b <= old_a;
}

static bool cpn_reverse(unsigned profile, unsigned visit)
{
    return (visit != 0) ^ (profile == CPN_REVERSE);
}

static void cpn_grade(struct accu_result *result, struct cpn_packet *p)
{
    /* Count-half rounding repeats every three DPC phases. All padding
       lengths preserve that phase. The original and unrolled ends agree. */
    static const uint16_t clean_clocks[PACK_SCHEDULES][CPN_NEW_CUTS][3] = {
        {{158, 157, 157}, {202, 201, 202}, {312, 311, 311}},
        {{150, 149, 150}, {195, 194, 194}, {297, 296, 296}},
    };
    for (unsigned i = 0; i < CPN_VISITS; i += CPN_STATES) {
        const bool reverse = cpn_reverse(p->profile, i / CPN_CELLS);
        const struct cpn_row *const clean = &p->trials[i + reverse];
        const struct cpn_row *const dirty = &p->trials[i + !reverse];
        if (!cpn_pair(clean, dirty)) {
            p->flags |= CPD_BAD_MATCH;
            continue;
        }
        const struct pack_trial *const s = &clean->prefix.sample;
        const unsigned cut = clean->cut == CPN_ORIGINAL ? CPN_FULL : clean->cut;
        const int32_t expected = clean_clocks[s->schedule][cut][s->phase % 3] + clean->pad;
        /* At most six extra slots hide the part above the three-clock floor. */
        const int32_t hidden = clean->pad < 6 ? clean->pad : 6;
        const int32_t delta = cut == CPN_BEFORE ? 0 : 9 - hidden;
        accu_timing_check(result, s->clocks, expected, expected);
        accu_timing_check(result, (int32_t)dirty->prefix.sample.clocks - (int32_t)s->clocks, delta, delta);
    }
}

static void cpn_run(struct accu_result *result, unsigned profile)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    const uint32_t start = TICKS_READ();
    struct cpn_packet *const p = UncachedAddr(ACCU_SCRATCH(probe_packet));
    uint32_t *const target = pack_target();
    memset(p, 0, offsetof(struct cpn_packet, trials));
    p->magic = CPN_MAGIC;
    p->version = 2;
    p->profile = profile;
    p->expected = CPN_VISITS;
    p->target = (uintptr_t)target;
    p->donor = p->target + COP1_WINDOW_ALIAS;
    p->code = (uintptr_t)CPD_CODE;
    p->body[PACK_TIGHT] = p->code + (cpd_tight_body - cpd_tight) * sizeof(uint32_t);
    p->body[PACK_SPACED] = p->code + (cpd_spaced_body - cpd_spaced) * sizeof(uint32_t);
    p->store[PACK_TIGHT] = p->store[PACK_SPACED] =
        p->code + (cpn_worker_store - cpn_worker) * sizeof(uint32_t);
    p->second[PACK_TIGHT] = p->second[PACK_SPACED] =
        p->code + (cpn_worker_second - cpn_worker) * sizeof(uint32_t);

    accu_probe_save_video();
    accu_cop1_begin_timing();
    accu_on_cleanup(cpd_restore);
    uint32_t origin;
    if (!cpd_quiet(&p->busy[0], &p->ai[0]) || !accu_probe_quiet_ntsc_video() || !accu_rdp_entry_phase(&origin)) {
        p->flags = BAD_IDLE;
        goto done;
    }
    p->origin = origin;
    for (unsigned i = 0; i < CPN_VISITS; ++i) {
        const unsigned visit = i / CPN_CELLS, step = i % CPN_CELLS;
        unsigned cell = cpn_reverse(profile, visit) ? CPN_CELLS - 1 - step : step;
        const unsigned state = cell % CPN_STATES ? CPD_OUTPUT_DIRTY : PACK_CLEAN;
        cell /= CPN_STATES;
        const unsigned schedule = cell % PACK_SCHEDULES;
        cell /= PACK_SCHEDULES;
        const unsigned phase = cell % PACK_PHASES;
        cell /= PACK_PHASES;
        const bool original = cell == sizeof cpn_pads * CPN_NEW_CUTS;
        const unsigned cut = original ? CPN_ORIGINAL : cell % CPN_NEW_CUTS;
        const unsigned pad = original ? 0 : cpn_pads[cell / CPN_NEW_CUTS];
        if (!(step % CPN_STATES))
            cpn_install(schedule, cut, pad);
        struct cpn_row *const row = &p->trials[p->complete++];
        *row = (struct cpn_row){.prefix = {.sample = {.state = state, .schedule = schedule, .phase = phase},
                                         .visit = visit}, .pad = pad, .cut = cut};
        cpn_measure(row, target, origin);
        p->flags |= row->prefix.sample.bad;
    }
    if (!cpd_quiet(&p->busy[1], &p->ai[1]))
        p->flags |= BAD_IDLE;
    if (!p->flags) {
        accu_exact(result, 0, 0);
        cpn_grade(result, p);
    }
done:
    if (p->flags)
        accu_exact(result, p->flags, 0);
    p->elapsed = TICKS_READ() - start;
    accu_probe_capture(COP1_PACK_ID, p, offsetof(struct cpn_packet, trials) + p->complete * sizeof *p->trials);
}
