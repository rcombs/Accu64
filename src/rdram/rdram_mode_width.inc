#define WIDTH_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.3.rdram_width")))
#define WIDTH_CONST __attribute__((section(".rodata.accu64.after_scopes.final.3.rdram_width")))

enum width_kind { WIDTH_SHAM, WIDTH_LB, WIDTH_LBU, WIDTH_LH, WIDTH_LHU, WIDTH_LW, WIDTH_LD };
struct width_op { uint8_t kind, offset; };
static const struct width_op full_widths[] WIDTH_CONST = {
    {WIDTH_SHAM, 0},
    {WIDTH_LB, 0}, {WIDTH_LB, 1}, {WIDTH_LB, 2}, {WIDTH_LB, 3},
    {WIDTH_LB, 4}, {WIDTH_LB, 5}, {WIDTH_LB, 6}, {WIDTH_LB, 7},
    {WIDTH_LBU, 0}, {WIDTH_LBU, 1}, {WIDTH_LBU, 2}, {WIDTH_LBU, 3},
    {WIDTH_LBU, 4}, {WIDTH_LBU, 5}, {WIDTH_LBU, 6}, {WIDTH_LBU, 7},
    {WIDTH_LH, 0}, {WIDTH_LH, 2}, {WIDTH_LH, 4}, {WIDTH_LH, 6},
    {WIDTH_LHU, 0}, {WIDTH_LHU, 2}, {WIDTH_LHU, 4}, {WIDTH_LHU, 6},
    {WIDTH_LW, 0}, {WIDTH_LW, 4}, {WIDTH_LD, 0},
};
static const struct width_op peer_widths[] WIDTH_CONST = {
    {WIDTH_SHAM, 0}, {WIDTH_LB, 1}, {WIDTH_LBU, 1}, {WIDTH_LB, 5}, {WIDTH_LBU, 5},
    {WIDTH_LH, 0}, {WIDTH_LHU, 4}, {WIDTH_LW, 0}, {WIDTH_LW, 4}, {WIDTH_LD, 0},
};
static const uint8_t width_codes[] WIDTH_CONST = {8, 9, 10, 11, AUTO};
static const uint8_t peer_width_codes[] WIDTH_CONST = {8, 10, 11, AUTO};
static const uint8_t width_size[] WIDTH_CONST = {0, 1, 1, 2, 2, 4, 8};
static const uint8_t width_opcode[] WIDTH_CONST = {0, 0x20, 0x24, 0x21, 0x25, 0x23, 0x37};

enum {
    WIDTH_MAGIC = 0x524d5731, /* RMW1 */
    WIDTH_PRIMARY = sizeof width_codes * (sizeof full_widths / sizeof *full_widths) * 2,
    WIDTH_PEER = sizeof peer_width_codes * (sizeof peer_widths / sizeof *peer_widths),
    WIDTH_ARMS = WIDTH_PRIMARY + WIDTH_PEER,
    WIDTH_OR_SHAM = 0x00005825, /* or t3,zero,zero */
};

struct width_trace {
    uint32_t command, restore, pattern[2];
    struct interval mode_write, data_write, tap;
    uint32_t raw[2];
    struct sample weak;
    struct interval restore_write;
    struct word_pair preseed, written;
    struct sample late;
    struct word_pair preseed_repeat, written_repeat;
};
struct width_row {
    uint32_t sequence, visit, slot, code, kind, bank, offset, address, instruction, failed;
    uint32_t mi_before, mi_after, ri_before, ri_after, lane[2];
    struct width_trace trace;
    uint32_t guards[4], peer_changed;
};
struct width_packet {
    uint32_t magic, version, ready, failed, count, stride, completed, pc, delay_slots, settle, recovery;
    uint32_t address[2], mode[2], type[2], automatic[2];
    struct device_state before, after;
    struct width_row rows[VISITS][WIDTH_ARMS];
};
#define width_report (*(struct width_packet *)ACCU_SCRATCH(probe_packet))
static volatile struct width_trace *const width_local = (void *)LOCAL;
extern const uint32_t manual_width_observer[], manual_width_load[], manual_width_end[];

struct width_recovery {
    uint32_t mode, restore;
    volatile uint32_t *cell, *peer;
    uint32_t cell_words[WORDS], peer_words[WORDS];
    bool active, weak;
};
/* Routing and width scopes are mutually exclusive and use the same base-RAM slot. */
#define width_saved (*(struct width_recovery *)ACCU_SCRATCH(manual_route_recovery))
_Static_assert(sizeof(struct width_recovery) <= ACCU_manual_route_recovery_BYTES &&
               sizeof(struct width_trace) == MANUAL_WIDTH_TRACE_BYTES &&
               offsetof(struct width_trace, tap) == MANUAL_WIDTH_TAP &&
               offsetof(struct width_trace, raw) == MANUAL_WIDTH_VALUE &&
               offsetof(struct width_trace, late) == MANUAL_WIDTH_LATE &&
               offsetof(struct width_trace, preseed_repeat) == MANUAL_WIDTH_PRESEED_REPEAT &&
               offsetof(struct width_trace, written_repeat) == MANUAL_WIDTH_WRITTEN_REPEAT &&
               sizeof(struct width_row) == 228 && offsetof(struct width_packet, rows) == 204 &&
               sizeof width_report <= ACCU_probe_packet_BYTES,
               "Width scope assembly, wire and recovery layouts");
_Static_assert(NEAR % 16 == 0 && PEER_UPPER % 16 == 0 &&
               PEER_UPPER + WORDS * 4 <= ACCU_EXPANSION_CPU_PAGE + 0x2000,
               "Aligned width pairs fit their protected RAM extents");

static WIDTH_CODE void width_restore(void)
{
    if (!width_saved.active)
        return;
    if (width_saved.weak) {
        restore_current(width_saved.mode, width_saved.restore);
        width_saved.weak = false;
    }
    for (unsigned i = 0; i < WORDS; ++i) {
        width_saved.cell[i] = width_saved.cell_words[i];
        if (width_saved.peer[i] != width_saved.peer_words[i])
            width_saved.peer[i] = width_saved.peer_words[i];
    }
    fence();
}

static WIDTH_CODE void width_cleanup(void)
{
    width_restore();
    width_saved.active = false;
    cleanup();
}

static WIDTH_CODE bool width_apertures(const volatile struct width_trace *t)
{
    const volatile struct interval *const order[] = {
        &t->mode_write, &t->data_write, &t->tap, &t->weak.time, &t->restore_write,
        &t->preseed.time, &t->written.time, &t->late.time,
        &t->preseed_repeat.time, &t->written_repeat.time,
    };
    const uint32_t start = t->mode_write.lo;
    uint32_t previous = 0;
    for (unsigned i = 0; i < sizeof order / sizeof *order; ++i) {
        const uint32_t lo = order[i]->lo - start, hi = order[i]->hi - start;
        if (lo < previous || hi < lo || hi >= MAX_TRACE_COUNT)
            return false;
        previous = hi;
    }
    const uint32_t age = t->tap.lo - t->data_write.hi;
    return age >= MANUAL_WIDTH_MIN_AGE && age <= MANUAL_WIDTH_MAX_AGE &&
           t->data_write.lo - t->mode_write.hi >= MANUAL_SETTLE &&
           t->preseed.time.lo - t->restore_write.hi >= MANUAL_RECOVERY &&
           t->preseed_repeat.time.lo - t->late.time.hi >= MANUAL_RECOVERY &&
           t->restore_write.hi - start < MAX_WEAK_COUNT;
}

static WIDTH_CODE unsigned width_value(volatile struct width_row *r)
{
    const unsigned bytes = width_size[r->kind];
    const uint32_t hi = r->trace.raw[0], lo = r->trace.raw[1];
    if (r->kind == WIDTH_SHAM)
        return (hi || lo) ? BAD_CONTROL : 0;
    if (bytes == 8) {
        r->lane[0] = hi;
        r->lane[1] = lo;
        if (r->code == AUTO && (hi != patterns[0][0] || lo != patterns[0][1]))
            return BAD_CONTROL;
        return 0;
    }
    const unsigned bits = 8 * bytes;
    const uint32_t mask = UINT32_MAX >> (32 - bits);
    const uint32_t value = lo & mask;
    r->lane[1] = value;
    const bool signed_load = r->kind == WIDTH_LB || r->kind == WIDTH_LH || r->kind == WIDTH_LW;
    const bool negative = signed_load && (value & (UINT32_C(1) << (bits - 1)));
    if (hi != (negative ? UINT32_MAX : 0) || lo != (negative ? value | ~mask : value))
        return BAD_CONTROL;
    const unsigned shift = 8 * (4 - bytes - (r->offset & 3));
    if (r->code == AUTO && value != ((patterns[0][r->offset / 4] >> shift) & mask))
        return BAD_CONTROL;
    return 0;
}

static WIDTH_CODE unsigned width_measure(volatile struct width_row *r, unsigned role, uint32_t automatic)
{
    const uint32_t base = role ? PEER_UPPER : NEAR, other = role ? NEAR : FAR;
    volatile uint32_t *const cell = (void *)(uintptr_t)(0xa0000000u | base);
    volatile uint32_t *const peer = (void *)(uintptr_t)(0xa0000000u | other);
    const unsigned offset = 8 + 8 * r->bank + r->offset;
    const uint32_t instruction = r->kind == WIDTH_SHAM ? WIDTH_OR_SHAM :
                                 (uint32_t)width_opcode[r->kind] << 26 | 6u << 21 | 11u << 16 | offset;
    volatile uint32_t *const patch = imem + MANUAL_WIDTH_PC / 4 + (manual_width_load - manual_width_observer);
    *patch = instruction;
    fence();
    if (*patch != instruction)
        return BAD_PROGRAM;
    r->address = base + offset;
    r->instruction = instruction;

    width_saved.cell = cell;
    width_saved.peer = peer;
    width_saved.mode = role ? PEER_MODE_ADDR : MODE_ADDR;
    width_saved.restore = automatic;
    for (unsigned i = 0; i < WORDS; ++i) {
        width_saved.cell_words[i] = cell[i];
        width_saved.peer_words[i] = peer[i];
    }
    width_saved.active = true;
    for (unsigned i = 0; i < 4; ++i)
        cell[guard_index(i)] = tag(i);
    for (unsigned i = 0; i < 2; ++i) {
        cell[2 + i] = patterns[0][i];
        cell[4 + i] = ~patterns[0][i];
    }
    const struct width_trace plan = {.command = manual_command(automatic, r->code), .restore = automatic,
                                     .pattern = {patterns[0][0], patterns[0][1]}};
    *width_local = plan;
    fence();
    r->mi_before = mi[0];
    r->ri_before = ri[4];
    typedef void (*kernel)(uint32_t, volatile struct width_trace *, volatile uint32_t *, uint32_t);
    width_saved.weak = true;
    ((kernel)((uintptr_t)imem + MANUAL_WIDTH_PC))(width_saved.mode, width_local, cell, saved.saved_mi & 0x7f);
    r->trace = *width_local;
    const bool automatic_mode = r->trace.late.raw & 0x02000000u;
    if (!automatic_mode)
        restore_current(width_saved.mode, automatic);
    width_saved.weak = false;
    r->mi_after = mi[0];
    r->ri_after = ri[4];
    unsigned errors = 0;
    if (!automatic_mode || (r->code == AUTO && !(r->trace.weak.raw & 0x02000000u)))
        errors |= BAD_MODE;
    if (r->trace.command != plan.command || r->trace.restore != plan.restore ||
        r->trace.pattern[0] != plan.pattern[0] || r->trace.pattern[1] != plan.pattern[1])
        errors |= BAD_PROGRAM;
    if (r->mi_before != (saved.saved_mi & 0x7f) || r->mi_after != r->mi_before ||
        ((r->ri_before ^ r->ri_after) & ~REFRESH_BANK) || !(r->ri_after & REFRESH_ENABLE))
        errors |= BAD_QUIET;
    if (!width_apertures(&r->trace))
        errors |= BAD_APERTURE;
    errors |= width_value(r);
    for (unsigned i = 0; i < 2; ++i) {
        if (r->trace.preseed_repeat.words[i] != plan.pattern[i] ||
            r->trace.written_repeat.words[i] != plan.pattern[i])
            errors |= BAD_GUARD;
        if (r->code == AUTO && (r->trace.preseed.words[i] != plan.pattern[i] ||
                               r->trace.written.words[i] != plan.pattern[i]))
            errors |= BAD_GUARD;
    }
    for (unsigned i = 0; i < 4; ++i) {
        r->guards[i] = cell[guard_index(i)];
        if (r->guards[i] != tag(i))
            errors |= BAD_GUARD;
    }
    for (unsigned i = 0; i < WORDS; ++i)
        r->peer_changed |= (peer[i] != width_saved.peer_words[i]) << i;
    if (r->peer_changed)
        errors |= BAD_GUARD;
    width_restore();
    for (unsigned i = 0; i < WORDS; ++i)
        if (cell[i] != width_saved.cell_words[i] || peer[i] != width_saved.peer_words[i])
            return errors | BAD_GUARD;
    width_saved.active = false;
    return errors;
}

static WIDTH_CODE void test_widths(struct accu_result *result)
{
    const uint32_t automatic[2] = {accu_boot_mode_restore(SLOT), accu_boot_mode_restore(PEER_SLOT)};
    if (get_tv_type() != TV_NTSC || get_memory_size() != 0x800000u || !automatic[0] ||
        !automatic[1] || !accu_expansion_workspace(NEAR, FAR + WORDS * 4 - NEAR)) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_sp_video(result))
        return;
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    saved = (typeof(saved)){0};
    width_saved = (struct width_recovery){0};
    accu_on_cleanup(width_cleanup);
    memset(&width_report, 0, sizeof width_report);
    data_cache_hit_writeback_invalidate(&width_report, sizeof width_report);
    volatile struct width_packet *const p = UncachedAddr(&width_report);
    p->magic = WIDTH_MAGIC;
    p->version = 3;
    p->count = VISITS * WIDTH_ARMS;
    p->stride = sizeof(struct width_row);
    p->pc = (uintptr_t)imem + MANUAL_WIDTH_PC + 4 * (manual_width_load - manual_width_observer);
    p->delay_slots = MANUAL_WIDTH_DELAY_SLOTS;
    p->settle = MANUAL_SETTLE;
    p->recovery = MANUAL_RECOVERY;
    p->address[0] = NEAR;
    p->address[1] = PEER_UPPER;
    p->mode[0] = MODE_ADDR;
    p->mode[1] = PEER_MODE_ADDR;
    const bool parked = accu_probe_quiet_ntsc_video();
    p->before = devices();
    if (!parked || !quiet(p->before)) {
        p->failed = BAD_QUIET;
        goto finish;
    }
    const unsigned original = manual_observer_end - manual_observer;
    if (4 * original > MANUAL_WIDTH_PC || !copy_manual_program(manual_observer, original, 0) ||
        !copy_manual_program(manual_width_observer, manual_width_end - manual_width_observer, MANUAL_WIDTH_PC)) {
        p->failed = BAD_PROGRAM;
        goto finish;
    }
    data_cache_hit_writeback_invalidate((void *)(0x80000000u | NEAR), FAR + WORDS * 4 - NEAR);
    data_cache_hit_writeback_invalidate((void *)(0x80000000u | PEER_UPPER), WORDS * 4);
    saved.saved_mi = p->before.mi_mode;
    saved.owns_mi = true;
    mi[0] = (saved.saved_mi & 0x7f) | 0x80;
    fence();
    for (unsigned role = 0; role < 2; ++role) {
        p->automatic[role] = automatic[role];
        p->type[role] = read_selected(p->mode[role] - 12);
        if ((automatic[role] & ~CURRENT_BITS) != 0xc6000000u ||
            (p->type[role] & ~0x01000000u) != 0xb4190010u)
            p->failed |= BAD_MODE;
    }
    const unsigned stop = BAD_QUIET | BAD_PROGRAM | BAD_MODE | BAD_GUARD;
    for (unsigned v = 0; v < VISITS && !(p->failed & stop); ++v)
        for (unsigned step = 0; step < WIDTH_ARMS && !(p->failed & stop); ++step) {
            const unsigned index = v ? WIDTH_ARMS - 1 - step : step;
            const unsigned role = index >= WIDTH_PRIMARY;
            const unsigned op_count = role ? sizeof peer_widths / sizeof *peer_widths :
                                            sizeof full_widths / sizeof *full_widths;
            const unsigned code_count = role ? sizeof peer_width_codes : sizeof width_codes;
            const unsigned i = role ? index - WIDTH_PRIMARY : index;
            const struct width_op *const op = (role ? peer_widths : full_widths) + i % op_count;
            volatile struct width_row *const r = &p->rows[v][index];
            r->sequence = v * WIDTH_ARMS + step + 1;
            r->visit = v;
            r->slot = role ? PEER_SLOT : SLOT;
            r->code = (role ? peer_width_codes : width_codes)[i / op_count % code_count];
            r->kind = op->kind;
            r->bank = i / (op_count * code_count);
            r->offset = op->offset;
            r->failed = width_measure(r, role, automatic[role]);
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
    accu_probe_capture(ID, &width_report, sizeof width_report);
    accu_exact(result, p->failed, 0);
}
