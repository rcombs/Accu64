#define PLACE_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.4.rdram_placement")))
#define PLACE_CONST __attribute__((section(".rodata.accu64.after_scopes.final.4.rdram_placement")))

enum {
    PLACE_MAGIC = 0x524d5031, /* RMP1 */
    PLACE_GATE_PHASES = 2, PLACE_SEED_CASES = 2 * PATTERNS + 1,
    PLACE_VARIANTS = 4, PLACE_TARGETS = ROWS * 2 * 2,
    PLACE_ARMS = PLACE_GATE_PHASES * PLACE_SEED_CASES * PLACE_VARIANTS * PLACE_TARGETS,
    PLACE_SHAM_T3 = 0x00005825, PLACE_SHAM_T4 = 0x00006025, PLACE_SHAM_T9 = 0x0000c825,
};

struct place_trace {
    struct width_trace times;
    uint32_t setup_gate, store_gate, tap_gate;
    struct interval setup;
    uint32_t setup_value[3];
};
struct place_row {
    uint32_t sequence, visit, code, pattern, area, offset, address, history, store, phase, failed;
    uint32_t mi_before, mi_after, ri_before, ri_after;
    struct place_trace trace;
    uint32_t guard[4], peer_changed, anchor_after, restored_mask;
};
struct place_packet {
    uint32_t magic, version, ready, failed, count, stride, completed, pc, entry, mode, type, automatic;
    uint32_t base[ROWS], anchor;
    struct device_state before, after;
    struct place_row rows[VISITS][PLACE_ARMS];
};

#define place_report (*(struct place_packet *)ACCU_SCRATCH(probe_packet))
struct place_recovery { struct width_recovery words; uint32_t anchor; };
#define place_saved (*(struct place_recovery *)ACCU_SCRATCH(manual_route_recovery))
static volatile struct place_trace *const place_local = (void *)LOCAL;
static const uint32_t place_gates[PLACE_GATE_PHASES][3] PLACE_CONST = {
    {96, 448, 736}, {512, 912, 1184},
};
extern const uint32_t manual_place_observer[], manual_place_end[], manual_place_load[];
extern const uint32_t manual_place_anchor[], manual_place_seed_a[], manual_place_seed_b[];
extern const uint32_t manual_place_store_a[], manual_place_store_b[];
extern const uint32_t manual_place_setup_skip[], manual_place_store_skip[];

_Static_assert(sizeof(struct place_recovery) <= ACCU_manual_route_recovery_BYTES &&
               sizeof(struct place_trace) == MANUAL_PLACE_TRACE_BYTES &&
               offsetof(struct place_trace, setup) == MANUAL_PLACE_SETUP &&
               offsetof(struct place_trace, setup_gate) == MANUAL_PLACE_SETUP_GATE &&
               offsetof(struct place_trace, store_gate) == MANUAL_PLACE_STORE_GATE &&
               offsetof(struct place_trace, tap_gate) == MANUAL_PLACE_TAP_GATE &&
               sizeof(struct place_row) == 264 && offsetof(struct place_packet, rows) == 188 &&
               sizeof place_report <= ACCU_probe_packet_BYTES,
               "Placement scope assembly, mailbox and recovery layouts");

static PLACE_CODE void place_restore(void)
{
    if (!width_saved.active)
        return;
    width_restore();
    *anchor = place_saved.anchor;
    fence();
}

static PLACE_CODE void place_cleanup(void)
{
    place_restore();
    width_saved.active = false;
    cleanup();
}

static PLACE_CODE bool place_apertures(const volatile struct place_trace *t)
{
    const volatile struct width_trace *const w = &t->times;
    const volatile struct interval *const order[] = {
        &w->mode_write, &t->setup, &w->data_write, &w->tap, &w->weak.time, &w->restore_write,
        &w->preseed.time, &w->written.time, &w->late.time, &w->preseed_repeat.time, &w->written_repeat.time,
    };
    const uint32_t start = w->mode_write.lo;
    uint32_t previous = 0;
    for (unsigned i = 0; i < sizeof order / sizeof *order; ++i) {
        const uint32_t lo = order[i]->lo - start, hi = order[i]->hi - start;
        if (lo < previous || hi < lo || hi >= MAX_TRACE_COUNT)
            return false;
        previous = hi;
    }
    return t->setup.lo - w->mode_write.hi >= t->setup_gate &&
           w->data_write.lo - w->mode_write.hi >= t->store_gate &&
           w->tap.lo - w->mode_write.hi >= t->tap_gate &&
           w->preseed.time.lo - w->restore_write.hi >= MANUAL_RECOVERY &&
           w->preseed_repeat.time.lo - w->late.time.hi >= MANUAL_RECOVERY &&
           w->restore_write.hi - start < MAX_WEAK_COUNT;
}

static PLACE_CODE bool place_program(unsigned entry, const volatile struct place_row *r)
{
    const unsigned pair = r->offset & ~7u;
    const struct { const uint32_t *site; uint32_t word; } changes[] = {
        {manual_place_anchor, r->history ? *manual_place_anchor : PLACE_SHAM_T3},
        {manual_place_seed_a, r->history ? *manual_place_seed_a : PLACE_SHAM_T4},
        {manual_place_seed_b, r->history ? *manual_place_seed_b : PLACE_SHAM_T9},
        {manual_place_setup_skip, r->history ? *manual_place_setup_skip : 0},
        {manual_place_store_skip, r->store ? *manual_place_store_skip : 0},
        {manual_place_store_a, r->store ? (*manual_place_store_a & 0xffff0000u) | pair : 0x00401025},
        {manual_place_store_b, r->store ? (*manual_place_store_b & 0xffff0000u) | (pair + 4) : 0x00601825},
        {manual_place_load, (*manual_place_load & 0xffff0000u) | r->offset},
    };
    for (unsigned i = 0; i < sizeof changes / sizeof *changes; ++i)
        imem[entry / 4 + (changes[i].site - manual_place_observer)] = changes[i].word;
    fence();
    for (unsigned i = 0; i < sizeof changes / sizeof *changes; ++i)
        if (imem[entry / 4 + (changes[i].site - manual_place_observer)] != changes[i].word)
            return false;
    return true;
}

static PLACE_CODE unsigned place_measure(volatile struct place_row *r, unsigned entry, uint32_t automatic)
{
    if (!place_program(entry, r))
        return BAD_PROGRAM;
    volatile uint32_t *const cell = (void *)(uintptr_t)(0xa0000000u | addresses[r->area]);
    volatile uint32_t *const peer = (void *)(uintptr_t)(0xa0000000u | addresses[r->area ^ 1]);
    const uint32_t *const seed = patterns[r->pattern];
    width_saved.cell = cell;
    width_saved.peer = peer;
    width_saved.mode = MODE_ADDR;
    width_saved.restore = automatic;
    for (unsigned i = 0; i < WORDS; ++i) {
        width_saved.cell_words[i] = cell[i];
        width_saved.peer_words[i] = peer[i];
    }
    place_saved.anchor = *anchor;
    width_saved.active = true;
    for (unsigned i = 0; i < 4; ++i)
        cell[guard_index(i)] = tag(i);
    for (unsigned i = 0; i < 2; ++i)
        cell[2 + i] = cell[4 + i] = seed[i];
    *anchor = ANCHOR_TAG;
    const uint32_t *const gates = place_gates[r->phase];
    const struct place_trace plan = {
        .times = {.command = manual_command(automatic, r->code), .restore = automatic, .pattern = {seed[0], seed[1]}},
        .setup_gate = gates[0], .store_gate = gates[1], .tap_gate = gates[2],
    };
    *place_local = plan;
    fence();
    r->mi_before = mi[0];
    r->ri_before = ri[4];
    typedef void (*kernel)(uint32_t, volatile struct place_trace *, volatile uint32_t *, uint32_t);
    width_saved.weak = true;
    ((kernel)((uintptr_t)imem + entry))(MODE_ADDR, place_local, cell, saved.saved_mi & 0x7f);
    r->trace = *place_local;
    const volatile struct place_trace *const t = &r->trace;
    const volatile struct width_trace *const w = &t->times;
    const bool automatic_mode = w->late.raw & 0x02000000u;
    if (!automatic_mode)
        restore_current(MODE_ADDR, automatic);
    width_saved.weak = false;

    r->mi_after = mi[0];
    r->ri_after = ri[4];
    unsigned errors = 0;
    if (!automatic_mode || (r->code == AUTO && !(w->weak.raw & 0x02000000u)))
        errors |= BAD_MODE;
    if (w->command != plan.times.command || w->restore != automatic ||
        w->pattern[0] != seed[0] || w->pattern[1] != seed[1] ||
        t->setup_gate != gates[0] || t->store_gate != gates[1] || t->tap_gate != gates[2])
        errors |= BAD_PROGRAM;
    if (r->mi_before != (saved.saved_mi & 0x7f) || r->mi_after != r->mi_before ||
        ((r->ri_before ^ r->ri_after) & ~REFRESH_BANK) || !(r->ri_after & REFRESH_ENABLE))
        errors |= BAD_QUIET;
    if (!place_apertures(t))
        errors |= BAD_APERTURE;
    if (w->raw[0] != (w->raw[1] & 0x80000000u ? UINT32_MAX : 0) ||
        (!r->history && (t->setup_value[0] || t->setup_value[1] || t->setup_value[2])))
        errors |= BAD_CONTROL;
    if (r->code == AUTO &&
        (w->raw[1] != seed[r->offset / 4 & 1] ||
         (r->history && (t->setup_value[0] != ANCHOR_TAG ||
                        t->setup_value[1] != seed[0] || t->setup_value[2] != seed[1]))))
        errors |= BAD_CONTROL;
    for (unsigned i = 0; i < 2; ++i) {
        if ((!r->store || r->offset >= 16 || r->code == AUTO) && w->preseed_repeat.words[i] != seed[i])
            errors |= BAD_GUARD;
        if ((!r->store || r->offset < 16 || r->code == AUTO) && w->written_repeat.words[i] != seed[i])
            errors |= BAD_GUARD;
    }
    for (unsigned i = 0; i < 4; ++i) {
        r->guard[i] = cell[guard_index(i)];
        if (r->guard[i] != tag(i))
            errors |= BAD_GUARD;
    }
    for (unsigned i = 0; i < WORDS; ++i)
        r->peer_changed |= (peer[i] != width_saved.peer_words[i]) << i;
    r->anchor_after = *anchor;
    if (r->peer_changed || r->anchor_after != ANCHOR_TAG)
        errors |= BAD_GUARD;
    place_restore();
    for (unsigned i = 0; i < WORDS; ++i) {
        r->restored_mask |= (cell[i] != width_saved.cell_words[i]) << i;
        r->restored_mask |= (peer[i] != width_saved.peer_words[i]) << (WORDS + i);
    }
    r->restored_mask |= (*anchor != place_saved.anchor) << (2 * WORDS);
    if (r->restored_mask)
        return errors | BAD_GUARD;
    width_saved.active = false;
    return errors;
}

static PLACE_CODE void test_placement(struct accu_result *result)
{
    const uint32_t automatic = accu_boot_mode_restore(SLOT);
    void *const area = accu_expansion_workspace(ANCHOR, FAR + WORDS * 4 - ANCHOR);
    if (!area || !automatic || get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_sp_video(result))
        return;
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    saved = (typeof(saved)){0};
    place_saved = (struct place_recovery){0};
    accu_on_cleanup(place_cleanup);
    memset(&place_report, 0, sizeof place_report);
    data_cache_hit_writeback_invalidate(&place_report, sizeof place_report);
    volatile struct place_packet *const p = UncachedAddr(&place_report);
    p->magic = PLACE_MAGIC;
    p->version = 1;
    p->count = VISITS * PLACE_ARMS;
    p->stride = sizeof(struct place_row);
    p->mode = MODE_ADDR;
    p->automatic = automatic;
    p->base[0] = NEAR;
    p->base[1] = FAR;
    p->anchor = ANCHOR;
    p->pc = (uintptr_t)imem + MANUAL_PLACE_LOAD_PC;
    const bool parked = accu_probe_quiet_ntsc_video();
    p->before = devices();
    if (!parked || !quiet(p->before)) {
        p->failed = BAD_QUIET;
        goto finish;
    }
    const unsigned original = manual_observer_end - manual_observer;
    const unsigned body = manual_place_end - manual_place_observer;
    const unsigned entry = MANUAL_PLACE_LOAD_PC - (manual_place_load - manual_place_observer) * 4;
    p->entry = (uintptr_t)imem + entry;
    if (entry < 4 * original || entry + 4 * body > 0x1000 ||
        !copy_manual_program(manual_observer, original, 0) ||
        !copy_manual_program(manual_place_observer, body, entry)) {
        p->failed = BAD_PROGRAM;
        goto finish;
    }
    data_cache_hit_writeback_invalidate(area, FAR + WORDS * 4 - ANCHOR);
    saved.saved_mi = p->before.mi_mode;
    saved.owns_mi = true;
    mi[0] = (saved.saved_mi & 0x7f) | 0x80;
    fence();
    p->type = read_selected(MODE_ADDR - 12);
    if ((automatic & ~CURRENT_BITS) != 0xc6000000u || (p->type & ~0x01000000u) != 0xb4190010u)
        p->failed = BAD_MODE;

    const unsigned stop = BAD_QUIET | BAD_PROGRAM | BAD_MODE | BAD_GUARD;
    for (unsigned v = 0; v < VISITS && !(p->failed & stop); ++v)
        for (unsigned step = 0; step < PLACE_ARMS && !(p->failed & stop); ++step) {
            const unsigned index = v ? PLACE_ARMS - 1 - step : step;
            const unsigned seed_case = index / (PLACE_VARIANTS * PLACE_TARGETS) % PLACE_SEED_CASES;
            const unsigned target = index / PLACE_VARIANTS % PLACE_TARGETS;
            volatile struct place_row *const r = &p->rows[v][index];
            r->sequence = v * PLACE_ARMS + step + 1;
            r->visit = v;
            r->phase = index / (PLACE_SEED_CASES * PLACE_VARIANTS * PLACE_TARGETS);
            r->code = seed_case == 2 * PATTERNS ? AUTO : 9 + seed_case / PATTERNS;
            r->pattern = seed_case == 2 * PATTERNS ? 0 : seed_case % PATTERNS;
            r->area = target / 4;
            r->offset = 8 + (target % 4) * 4;
            r->address = addresses[r->area] + r->offset;
            r->history = index >> 1 & 1;
            r->store = index & 1;
            r->failed = place_measure(r, entry, automatic);
            p->failed |= r->failed;
            ++p->completed;
        }
    restore_mi();
finish:
    p->after = devices();
    if (!quiet(p->after) || p->after.mi_mode != p->before.mi_mode || p->after.mi_intr != p->before.mi_intr ||
        p->after.ri_mode != p->before.ri_mode || p->after.ri_select != p->before.ri_select ||
        ((p->after.refresh ^ p->before.refresh) & ~REFRESH_BANK))
        p->failed |= BAD_QUIET;
    p->ready = 1;
    fence();
    accu_probe_capture(ID, &place_report, sizeof place_report);
    accu_exact(result, p->failed, 0);
}
