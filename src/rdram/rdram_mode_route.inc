enum {
    ROUTE_MAGIC = 0x524d5231, PEER_SLOT = 1, PEER_MODE_ADDR = 0xa3f0080c,
    PEER_LOWER = ACCU_EXPANSION_CPU_PAGE - 0x100000 + 0x80,
    PEER_UPPER = ACCU_EXPANSION_CPU_PAGE + 0x80,
    LOWER = NEAR - 0x100000, ROUTE_PC = 0x400, ROUTE_MODES = 2, ROUTE_PARTIAL_CODES = 2,
};
static const uint32_t route_addresses[] = {LOWER, NEAR, PEER_LOWER, PEER_UPPER};

struct route_trace {
    uint32_t command, restore, address[ROUTE_WINDOWS];
    struct interval offer;
    struct word_pair pairs[ROUTE_WINDOWS];
    struct sample weak;
    struct interval restored;
    struct sample late;
};
struct route_row {
    uint32_t visit, selected, failed;
    struct route_trace trace;
    uint32_t tagged[ROUTE_WINDOWS][WORDS], original[ROUTE_WINDOWS][WORDS];
    uint32_t observed[ROUTE_WINDOWS][WORDS], restored[ROUTE_WINDOWS][WORDS];
    uint32_t peer_mode;
};
struct route_packet {
    uint32_t magic, version, ready, failed, completed, partial_complete, type[ROUTE_MODES], restore[ROUTE_MODES];
    struct device_state before, after;
    struct route_row routing[VISITS][ROUTE_MODES];
    struct row partial[VISITS][ROWS][PATTERNS][ROUTE_PARTIAL_CODES];
};
struct route_recovery {
    uint32_t mode, restore;
    uint32_t words[ROUTE_WINDOWS][WORDS];
    bool active, weak;
};
#define route_saved (*(struct route_recovery *)ACCU_SCRATCH(manual_route_recovery))
#define route_report (*(struct route_packet *)ACCU_SCRATCH(probe_packet))
static volatile struct route_trace *const route_local = (void *)LOCAL;
extern const uint32_t manual_route_observer[], manual_route_end[];

_Static_assert(sizeof(struct route_trace) == ROUTE_TRACE_BYTES &&
               offsetof(struct route_trace, pairs) == ROUTE_PAIRS &&
               offsetof(struct route_trace, late) == ROUTE_LATE_MODE, "Routing assembly layout");
_Static_assert(sizeof(struct route_row) == 656 && sizeof(struct route_packet) == 12200 &&
               sizeof route_report <= ACCU_probe_packet_BYTES, "Routing packet layout");
_Static_assert(LOWER >= ACCU_EXPANSION_FIXTURE_BASE &&
               PEER_UPPER + WORDS * 4 <= ACCU_EXPANSION_CPU_PAGE + 0x2000 &&
               PEER_LOWER >= (ACCU_SCRATCH_BASE & 0x1fffffffu) &&
               PEER_LOWER + WORDS * 4 <= (ACCU_SCRATCH_BASE & 0x1fffffffu) + ACCU_PROBE_PACKET_OFFSET &&
               (PEER_LOWER >> 21) == PEER_SLOT && (PEER_UPPER >> 21) == PEER_SLOT,
               "The two peer windows fit the shared arena and the protected CPU page");
ACCU_SCRATCH_CHECK(manual_route_recovery, sizeof(struct route_recovery), 4);
ACCU_SCRATCH_BEFORE(manual_mode_recovery, manual_route_recovery);
_Static_assert(ACCU_SCRATCH_BASE + ACCU_manual_route_recovery_OFFSET +
               ACCU_manual_route_recovery_BYTES <= 0x80200000u,
               "Routing recovery remains readable with either chip weak");

static uint32_t *route_cell(unsigned i)
{
    return (void *)(uintptr_t)(0x80000000u | route_addresses[i]);
}

static void restore_route_words(void)
{
    if (!route_saved.active)
        return;
    if (route_saved.weak) {
        restore_current(route_saved.mode, route_saved.restore);
        route_saved.weak = false;
    }
    for (unsigned i = 0; i < ROUTE_WINDOWS; ++i) {
        volatile uint32_t *const cell = UncachedAddr(route_cell(i));
        for (unsigned word = 0; word < WORDS; ++word)
            cell[word] = route_saved.words[i][word];
    }
    fence();
}

static void cleanup_route(void)
{
    restore_route_words();
    route_saved.active = false;
    cleanup();
}

static uint32_t read_selected(uint32_t address)
{
    const unsigned length = saved.saved_mi & 0x7f;
    mi[0] = length | 0x2000;
    fence();
    const uint32_t value = *(volatile const uint32_t *)(uintptr_t)address;
    mi[0] = length | 0x1000;
    fence();
    return value;
}

static bool valid_route_apertures(const volatile struct route_trace *t)
{
    const volatile struct interval *const intervals[] = {
        &t->offer, &t->pairs[0].time, &t->pairs[1].time, &t->pairs[2].time, &t->pairs[3].time,
        &t->weak.time, &t->restored, &t->late.time,
    };
    const uint32_t start = t->offer.lo;
    uint32_t previous = 0;
    for (unsigned i = 0; i < sizeof intervals / sizeof *intervals; ++i) {
        const uint32_t lo = intervals[i]->lo - start;
        const uint32_t hi = intervals[i]->hi - start;
        if (lo < previous || hi < lo || hi >= MAX_TRACE_COUNT)
            return false;
        previous = hi;
    }
    return t->pairs[0].time.lo - t->offer.hi >= MANUAL_SETTLE &&
           t->late.time.lo - t->restored.hi >= MANUAL_RECOVERY &&
           t->restored.hi - start < MAX_WEAK_COUNT;
}

static unsigned route_measure(volatile struct route_row *r, unsigned visit, unsigned role,
                              uint32_t automatic, bool sham)
{
    const unsigned selected = role ? PEER_SLOT : SLOT;
    const uint32_t mode = (role ? PEER_MODE_ADDR : MODE_ADDR);
    /* The same slot, observer and restoration execute in the sham. The
     * offered value is the calibrated automatic word used for recovery. */
    struct route_trace plan = {.command = sham ? automatic : manual_command(automatic, 0),
                               .restore = automatic};
    r->visit = visit;
    r->selected = selected;
    route_saved.mode = mode;
    route_saved.restore = automatic;
    for (unsigned i = 0; i < ROUTE_WINDOWS; ++i) {
        const unsigned window = visit ? ROUTE_WINDOWS - 1 - i : i;
        plan.address[i] = (uintptr_t)UncachedAddr(route_cell(window));
        data_cache_hit_writeback_invalidate(route_cell(i), WORDS * sizeof(uint32_t));
        volatile const uint32_t *const cell = UncachedAddr(route_cell(i));
        for (unsigned word = 0; word < WORDS; ++word)
            route_saved.words[i][word] = r->original[i][word] = cell[word];
    }
    route_saved.active = true;
    for (unsigned i = 0; i < ROUTE_WINDOWS; ++i) {
        volatile uint32_t *const cell = UncachedAddr(route_cell(i));
        for (unsigned word = 0; word < WORDS; ++word)
            cell[word] = r->tagged[i][word] = tag(i * WORDS + word);
    }
    *route_local = plan;
    fence();
    typedef void (*kernel)(uint32_t, volatile struct route_trace *, uint32_t, uint32_t);
    route_saved.weak = true;
    ((kernel)((uintptr_t)imem + ROUTE_PC))(mode, route_local, 0, saved.saved_mi & 0x7f);
    r->trace = *route_local;
    if (r->trace.late.raw & 0x02000000u)
        route_saved.weak = false;
    unsigned errors = route_saved.weak ? BAD_MODE : 0;
    if (route_saved.weak) {
        restore_current(mode, automatic);
        route_saved.weak = false;
    }
    r->peer_mode = read_selected(role ? MODE_ADDR : PEER_MODE_ADDR);
    if (!(r->peer_mode & 0x02000000u) || r->trace.command != plan.command ||
        r->trace.restore != plan.restore)
        errors |= BAD_MODE;
    if (!valid_route_apertures(&r->trace))
        errors |= BAD_APERTURE;
    for (unsigned i = 0; i < ROUTE_WINDOWS; ++i) {
        volatile const uint32_t *const cell = UncachedAddr(route_cell(i));
        const unsigned sample = visit ? ROUTE_WINDOWS - 1 - i : i;
        const bool weak_window = !sham && route_addresses[i] >> 21 == selected;
        if (r->trace.address[sample] != plan.address[sample])
            errors |= BAD_PROGRAM;
        for (unsigned word = 0; word < WORDS; ++word) {
            r->observed[i][word] = cell[word];
            if (r->observed[i][word] != r->tagged[i][word])
                errors |= BAD_GUARD;
        }
        for (unsigned word = 0; word < 2; ++word)
            if (r->trace.pairs[sample].words[word] != (weak_window ? 0 : r->tagged[i][word + 2]))
                errors |= BAD_CONTROL;
    }
    restore_route_words();
    for (unsigned i = 0; i < ROUTE_WINDOWS; ++i) {
        volatile const uint32_t *const cell = UncachedAddr(route_cell(i));
        for (unsigned word = 0; word < WORDS; ++word)
            if ((r->restored[i][word] = cell[word]) != r->original[i][word])
                errors |= BAD_GUARD;
    }
    if (!(errors & BAD_GUARD))
        route_saved.active = false;
    return errors;
}

static void routing_partial(volatile struct route_packet *p)
{
    const unsigned cells = ROWS * PATTERNS * ROUTE_PARTIAL_CODES;
    for (unsigned visit = 0; visit < VISITS; ++visit)
        for (unsigned step = 0; step < cells; ++step) {
            const unsigned i = visit ? cells - step - 1 : step;
            const unsigned half = i / (PATTERNS * ROUTE_PARTIAL_CODES);
            const unsigned pattern = i / ROUTE_PARTIAL_CODES % PATTERNS;
            const unsigned code = i % ROUTE_PARTIAL_CODES;
            volatile struct row *const r = &p->partial[visit][half][pattern][code];
            r->sequence = visit * cells + step + 1;
            r->address = route_addresses[half];
            r->pattern = pattern;
            r->code = 9 + code;
            /* Keep the original upper-MiB anchor and far guard in both visits. */
            r->placement = 0;
            r->fault = measure(r);
            p->partial_complete += !r->fault;
            if (r->fault) {
                p->failed |= r->fault;
                return;
            }
        }
}

static bool copy_manual_program(const uint32_t *code, unsigned words, unsigned offset)
{
    if (words > (0x1000 - offset) / 4)
        return false;
    for (unsigned i = 0; i < words; ++i)
        imem[offset / 4 + i] = code[i];
    fence();
    for (unsigned i = 0; i < words; ++i)
        if (imem[offset / 4 + i] != code[i])
            return false;
    return true;
}

static void test_routing(struct accu_result *result, bool sham)
{
    const uint32_t automatic[] = {accu_boot_mode_restore(SLOT), accu_boot_mode_restore(PEER_SLOT)};
    if (get_tv_type() != TV_NTSC || get_memory_size() != 0x800000u || !automatic[0] || !automatic[1]) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_sp_video(result))
        return;
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    saved = (typeof(saved)){.restore = automatic[0]};
    route_saved = (struct route_recovery){0};
    accu_on_cleanup(cleanup_route);
    memset(&route_report, 0, sizeof route_report);
    data_cache_hit_writeback_invalidate(&route_report, sizeof route_report);
    volatile struct route_packet *const p = UncachedAddr(&route_report);
    p->magic = ROUTE_MAGIC;
    p->version = sham ? 3 : 2;
    const bool parked = accu_probe_quiet_ntsc_video();
    p->before = devices();
    if (!parked || !quiet(p->before)) {
        p->failed = BAD_QUIET;
        goto finish;
    }
    const unsigned original_words = manual_observer_end - manual_observer;
    if (original_words * 4 > ROUTE_PC || !copy_manual_program(manual_observer, original_words, 0) ||
            !copy_manual_program(manual_route_observer, manual_route_end - manual_route_observer, ROUTE_PC)) {
        p->failed = BAD_PROGRAM;
        goto finish;
    }
    saved.saved_mi = p->before.mi_mode;
    saved.owns_mi = true;
    mi[0] = (saved.saved_mi & 0x7f) | 0x80;
    fence();
    for (unsigned role = 0; role < ROUTE_MODES; ++role) {
        p->restore[role] = automatic[role];
        p->type[role] = read_selected((role ? PEER_MODE_ADDR : MODE_ADDR) - 12);
        if ((automatic[role] & ~CURRENT_BITS) != 0xc6000000u)
            p->failed |= BAD_MODE;
    }
    /* Retain the TYPE discrepancy in the packet without gating out the
       reference that differs in bit 24 on this same register topology. */
    if ((p->type[0] & ~0x01000000u) != 0xb4190010u ||
            (p->type[1] & ~0x01000000u) != 0xb4190010u) {
        restore_mi();
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    for (unsigned visit = 0; visit < VISITS && !(p->failed & ~BAD_CONTROL); ++visit)
        for (unsigned step = 0; step < ROUTE_MODES && !(p->failed & ~BAD_CONTROL); ++step) {
            const unsigned role = visit ? ROUTE_MODES - step - 1 : step;
            volatile struct route_row *const r = &p->routing[visit][role];
            r->failed = route_measure(r, visit, role, automatic[role], sham);
            p->failed |= r->failed;
            ++p->completed;
        }
    if (!sham && !(p->failed & ~BAD_CONTROL)) {
        data_cache_hit_writeback_invalidate(CachedAddr(anchor), 4);
        data_cache_hit_writeback_invalidate((void *)(0x80000000u | FAR), WORDS * 4);
        routing_partial(p);
    }
    restore_mi();
finish:
    p->after = devices();
    if (!quiet(p->after) || p->after.mi_mode != p->before.mi_mode ||
            p->after.mi_intr != p->before.mi_intr || p->after.ri_mode != p->before.ri_mode ||
            p->after.ri_select != p->before.ri_select || ((p->after.refresh ^ p->before.refresh) & ~REFRESH_BANK))
        p->failed |= BAD_QUIET;
    p->ready = 1;
    fence();
    accu_probe_capture(ID, &route_report, sizeof route_report);
    accu_exact(result, p->failed, 0);
}
