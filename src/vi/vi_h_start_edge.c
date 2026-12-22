#include "accu64.h"
#include "memory/memory_map.h"
#include "probe_capture.h"
#include "probe_devices.h"
#include "rdram_fixtures.h"
#include "scratch_code.h"
#include "vi_h_start_edge_layout.h"
#include "../../tests/dcache_zero_phase/layout.h"

enum {
    EDGE_MAGIC = 0x56485331, /* VHS1 */
    FIELDS_MAGIC = 0x56485332, /* VHS2 */
    CLEAR_MAGIC = 0x56485333, /* VHS3 */
    VI_REGS = 14, VI_CONTROL = 0x13016, FRAME_WIDTH = 320, VI_HEIGHT = 240,
    H_VISIBLE = 0x006c02ec, V_VISIBLE = 0x002501ff, X_ADVANCE = 0x1c0,
    REFRESH_ENABLED = 0x20000, REFRESH_BANK = 0x10000, EDGE_GUARDS = 4, WORDS = WINDOW_BYTES / 4,
    EDGE_VISITS = 2, EDGE_LINES = 2, EDGE_WRITES = 3, EDGE_TAPS = 14, EDGE_MODES = 4,
    EDGE_ARMS = EDGE_LINES * EDGE_WRITES * EDGE_TAPS * EDGE_MODES, EDGE_ROWS = EDGE_VISITS * EDGE_ARMS,
    FIELD_HORIZONS = 3, FIELD_REWRITES = 2,
    FIELD_ARMS = EDGE_LINES * EDGE_WRITES * FIELD_HORIZONS * FIELD_REWRITES * EDGE_MODES,
    FIELD_ROWS = EDGE_VISITS * FIELD_ARMS,
    CLEAR_HORIZONS = 2, CLEAR_TREATMENTS = 2, CLEAR_MODES = 2,
    CLEAR_ARMS = EDGE_LINES * EDGE_WRITES * CLEAR_HORIZONS * CLEAR_TREATMENTS * CLEAR_MODES,
    CLEAR_ROWS = EDGE_VISITS * CLEAR_ARMS,
    FIELD_MIN = 740000, FIELD_MAX = 820000,
    EDGE_BAD_SETUP = 1, EDGE_BAD_DEVICE = 2, EDGE_BAD_APERTURE = 4,
    EDGE_BAD_ECHO = 8, EDGE_BAD_RING = 16, EDGE_BAD_FIELDS = 32, EDGE_BAD_CLEAR = 64,
};
static const uint32_t lines[EDGE_LINES] = {384, 400};
static const uint32_t ages[EDGE_WRITES] = {H_EDGE_EARLY, 800, 2420};
static const uint8_t horizons[FIELD_HORIZONS] = {1, 2, 4};
static const struct tap_plan { uint32_t age, kind; bool frozen_dpc; } taps[EDGE_TAPS] = {
    {32, 0}, {112, 0}, {224, 0}, {384, 0}, {608, 0}, {896, 0},
    {1280, 0}, {1952, 0}, {2688, 0}, {3200, 0}, {6144, 0},
    {896, H_EDGE_LONG}, {640, H_EDGE_FIELD}, {1632, H_EDGE_FIELD | H_EDGE_LONG},
};

static volatile uint32_t *const vi = (void *)0xa4400000u, *const ai = (void *)0xa4500000u;
static volatile const uint32_t *const dp = (void *)0xa4100000u, *const sp = (void *)0xa4040010u;
static volatile const uint32_t *const mi = (void *)0xa4300008u, *const pi = (void *)0xa4600010u;
static volatile const uint32_t *const si = (void *)0xa4800018u, *const ri = (void *)0xa4700010u;

#define framebuffer ((uint16_t *)ACCU_SCRATCH(zero_bank_scan))
#define target ((uint32_t *)ACCU_SCRATCH(zero_bank_target) + EDGE_GUARDS)
#define EDGE_CODE_ATTR __attribute__((noipa, section(".text.accu64.after_scopes.final.3.vi_h_start_edge")))

struct devices {
    uint32_t sp, dpc, start, end, current, clock, cmd_busy, pipe_busy, ai_len, ai_status, pi, si, mi;
};
#include "../../tests/dcache_zero_vi/quiet-vi.inc"

struct beam_edge { uint32_t lo, hi, previous, line; };
struct bracket_read { uint32_t lo, value, hi; };
struct sample {
    uint32_t line, h_write, write_age, probe_age, kind, ring;
    struct beam_edge launch, next;
    struct bracket_read write_beam;
    uint32_t write_lo, write_hi, ordered;
    uint32_t start, first, eighth, end, pointers[3];
    struct bracket_read after_beam, echo;
};
struct trial {
    uint32_t visit, phase, tap, mode, flags, initial, last_h_start, ri_before, ri_after;
    struct sample s, preparation;
};
struct history {
    uint32_t fields, rewrite;
    struct beam_edge edge[H_EDGE_MAX_FIELDS];
    uint32_t early_lo, early_hi, early_ordered, early_beam, early_beam_hi;
};
struct field_trial {
    struct trial trial;
    struct history history;
};
struct control_event {
    uint32_t lo, hi, ordered, control, beam, h_start, read_hi, before_control;
};
struct clear_aperture {
    uint32_t toggle, original;
    struct control_event disable, restore;
    uint32_t original_beam, before_restore_beam;
};
struct clear_trial {
    struct field_trial field;
    struct clear_aperture clear;
};
struct header {
    uint32_t magic, stride, total, complete, failed, ring, origin, code, write_pc, load_pc, vi[VI_REGS];
};
#define live (*(struct sample *)ACCU_SCRATCH(h_start_edge_plan))
#define clear_live (*(struct clear_aperture *)ACCU_SCRATCH(h_start_clear_plan))
#define field_live (*(struct history *)(ACCU_SCRATCH(h_start_edge_plan) + H_EDGE_BYTES))

_Static_assert(sizeof(struct sample) == H_EDGE_BYTES &&
               offsetof(struct sample, launch) == H_EDGE_LAUNCH &&
               offsetof(struct sample, next) == H_EDGE_NEXT &&
               offsetof(struct sample, write_beam) == H_EDGE_WRITE_BEAM &&
               offsetof(struct sample, write_lo) == H_EDGE_WRITE &&
               offsetof(struct sample, start) == H_EDGE_START &&
               offsetof(struct sample, pointers) == H_EDGE_POINTERS &&
               offsetof(struct sample, after_beam) == H_EDGE_AFTER_BEAM &&
               offsetof(struct sample, echo) == H_EDGE_ECHO &&
               H_EDGE_BYTES + sizeof(struct history) <= ACCU_h_start_edge_plan_BYTES &&
               sizeof(struct history) == H_EDGE_HISTORY_BYTES &&
               H_EDGE_BYTES + offsetof(struct history, fields) == H_EDGE_HISTORY_FIELDS &&
               H_EDGE_BYTES + offsetof(struct history, rewrite) == H_EDGE_HISTORY_REWRITE &&
               H_EDGE_BYTES + offsetof(struct history, edge) == H_EDGE_HISTORY_FIRST &&
               H_EDGE_BYTES + offsetof(struct history, early_lo) == H_EDGE_HISTORY_WRITE,
               "H_START edge timing image layout");
_Static_assert(sizeof(struct trial) == 300 && sizeof(struct field_trial) == 392 &&
               sizeof(struct header) == 96 && FIELD_ROWS < EDGE_ROWS &&
               sizeof(struct header) + EDGE_ROWS * sizeof(struct trial) <= ACCU_probe_packet_BYTES &&
               sizeof(struct header) + FIELD_ROWS * sizeof(struct field_trial) <= ACCU_probe_packet_BYTES,
               "H_START edge RAW layout");

_Static_assert(ACCU_h_start_clear_plan_OFFSET - ACCU_h_start_edge_plan_OFFSET == H_CLEAR_PLAN &&
               sizeof(struct control_event) == H_CLEAR_EVENT_BYTES &&
               sizeof(struct clear_aperture) <= ACCU_h_start_clear_plan_BYTES &&
               sizeof(struct clear_trial) == 472 &&
               offsetof(struct clear_aperture, toggle) == H_CLEAR_INPUT &&
               offsetof(struct clear_aperture, original) == H_CLEAR_ORIGINAL &&
               offsetof(struct clear_aperture, disable) == H_CLEAR_DISABLE &&
               offsetof(struct clear_aperture, restore) == H_CLEAR_RESTORE &&
               offsetof(struct clear_aperture, original_beam) == H_CLEAR_ORIGINAL_BEAM &&
               sizeof(struct header) + CLEAR_ROWS * sizeof(struct clear_trial) <= ACCU_probe_packet_BYTES,
               "H_START clear timing and packet layout");

extern const uint32_t accu_h_start_edge_code[], accu_h_start_edge_code_end[];
extern const uint32_t accu_h_start_edge_write[], accu_h_start_edge_load[], accu_h_start_edge_dispatch[];
extern const uint32_t accu_h_start_edge_tap[], accu_h_start_edge_return[];
extern const uint32_t accu_h_start_fields_code[], accu_h_start_fields_code_end[];
extern const uint32_t accu_h_start_fields_resume[], accu_h_start_fields_abort[];

extern const uint32_t accu_h_start_fields_hook[], accu_h_start_fields_recorded[], accu_h_start_fields_poll[];
extern const uint32_t accu_h_start_fields_prepare[], accu_h_start_fields_prepared[];
extern const uint32_t accu_h_start_clear_code[], accu_h_start_clear_code_end[];
extern const uint32_t accu_h_start_clear_resume[], accu_h_start_clear_resync[];
extern const uint32_t accu_h_start_clear_warm[], accu_h_start_clear_warmed[];

static uint32_t jump(uintptr_t address)
{
    return 0x08000000 | ((address >> 2) & 0x03ffffff);
}

EDGE_CODE_ATTR static bool install_observer(bool fields, bool clear, uintptr_t alternate_tap, uintptr_t plan_warm)
{
    const size_t code_bytes = 4 * (accu_h_start_edge_code_end - accu_h_start_edge_code);
    if (code_bytes > ACCU_h_start_edge_code_BYTES)
        return false;
    uint8_t *const code = ACCU_SCRATCH(h_start_edge_code);
    if (!fields) {
        accu_install_code(code, accu_h_start_edge_code, code_bytes);
        return true;
    }

    const size_t field_bytes = 4 * (accu_h_start_fields_code_end - accu_h_start_fields_code);
    if (field_bytes > ACCU_h_start_fields_code_BYTES)
        return false;
    uint32_t field_image[ACCU_h_start_fields_code_BYTES / 4];
    memcpy(field_image, accu_h_start_fields_code, field_bytes);
    field_image[accu_h_start_fields_resume - accu_h_start_fields_code] =
        jump(alternate_tap ? alternate_tap :
             (uintptr_t)code + 4 * (accu_h_start_edge_tap - accu_h_start_edge_code));
    field_image[accu_h_start_fields_abort - accu_h_start_fields_code] =
        jump((uintptr_t)code + 4 * (accu_h_start_edge_return - accu_h_start_edge_code));
    uint8_t *const continuation = ACCU_SCRATCH(h_start_fields_code);
    if (clear) {
        const size_t clear_bytes = 4 * (accu_h_start_clear_code_end - accu_h_start_clear_code);
        if (clear_bytes > ACCU_h_start_clear_code_BYTES)
            return false;
        uint8_t *const extension = ACCU_SCRATCH(h_start_clear_code);
        uint32_t clear_image[ACCU_h_start_clear_code_BYTES / 4];
        memcpy(clear_image, accu_h_start_clear_code, clear_bytes);
        clear_image[accu_h_start_clear_resume - accu_h_start_clear_code] =
            jump((uintptr_t)continuation + 4 * (accu_h_start_fields_recorded - accu_h_start_fields_code));
        clear_image[accu_h_start_clear_resync - accu_h_start_clear_code] =
            jump((uintptr_t)continuation + 4 * (accu_h_start_fields_poll - accu_h_start_fields_code));
        clear_image[accu_h_start_clear_warmed - accu_h_start_clear_code] =
            jump((uintptr_t)continuation + 4 * (accu_h_start_fields_prepared - accu_h_start_fields_code));
        plan_warm = (uintptr_t)extension + 4 * (accu_h_start_clear_warm - accu_h_start_clear_code);
        const size_t hook = accu_h_start_fields_hook - accu_h_start_fields_code;
        field_image[hook + 1] = field_image[hook];
        field_image[hook] = jump((uintptr_t)extension);
        accu_install_code(extension, clear_image, clear_bytes);
    }
    if (plan_warm) {
        const size_t prepare = accu_h_start_fields_prepare - accu_h_start_fields_code;
        field_image[prepare + 1] = field_image[prepare];
        field_image[prepare] = jump(plan_warm);
    }
    accu_install_code(continuation, field_image, field_bytes);

    /* Patch the dispatch after the primary SW/SYNC. The original test
       and the timed write and dependent-load PCs keep their exact bytes. */
    uint32_t image[ACCU_h_start_edge_code_BYTES / 4];
    memcpy(image, accu_h_start_edge_code, code_bytes);
    const size_t slot = accu_h_start_edge_dispatch - accu_h_start_edge_code;
    image[slot + 1] = image[slot]; /* ANDI in the jump delay slot. */
    image[slot] = jump((uintptr_t)continuation);
    accu_install_code(code, image, code_bytes);
    return true;
}

static uint32_t ring_value(unsigned word)
{
    const uint32_t base = (uintptr_t)UncachedAddr(target);
    return word % (LINE_BYTES / 4) ? OLD_FILL : base + ((word * 4 + LINE_BYTES) % WINDOW_BYTES);
}

EDGE_CODE_ATTR static void seed(void)
{
    volatile uint32_t *const data = UncachedAddr(target);
    data_cache_hit_writeback_invalidate(target - EDGE_GUARDS, ACCU_zero_bank_target_BYTES);
    for (unsigned i = 0; i < WORDS; ++i)
        data[i] = ring_value(i);
    for (unsigned i = 0; i < EDGE_GUARDS; ++i) {
        data[(int)i - EDGE_GUARDS] = 0x523d6ac0u + i;
        data[WORDS + i] = 0x4105f8b0u + i;
    }
    for (unsigned i = 0; i < FRAME_WIDTH * VI_HEIGHT; ++i)
        framebuffer[i] = (i / FRAME_WIDTH & 16) ? 0x5295 : 0x318d;
    data_cache_hit_writeback(framebuffer, FRAME_WIDTH * VI_HEIGHT * sizeof *framebuffer);
    fence();
}

static bool ring_ok(const struct sample *s)
{
    const volatile uint32_t *const data = UncachedAddr(target);
    const uint32_t base = (uintptr_t)data;
    const bool long_run = (s->kind & H_EDGE_LONG) != 0;
    if (s->pointers[0] != base + LINE_BYTES || s->pointers[1] != base + PREFIX_LINES * LINE_BYTES ||
        s->pointers[2] != (long_run ? base : s->pointers[1]))
        return false;
    for (unsigned i = 0; i < WORDS; ++i)
        if (data[i] != ring_value(i))
            return false;
    for (unsigned i = 0; i < EDGE_GUARDS; ++i)
        if (data[(int)i - EDGE_GUARDS] != 0x523d6ac0u + i || data[WORDS + i] != 0x4105f8b0u + i)
            return false;
    return true;
}

static bool aperture(const struct sample *s, unsigned fields, bool restarted)
{
    const bool field = (s->kind & H_EDGE_FIELD) != 0;
    const struct beam_edge *const anchor = field ? &s->next : &s->launch;
    const uint32_t launched = s->start - anchor->hi;
    const uint32_t wrote = s->write_lo - s->launch.hi;
    const uint32_t beam = s->after_beam.value & 0x3fe;
    if ((s->launch.previous & 0x3fe) != s->line - 2 || (s->launch.line & 0x3fe) != s->line ||
        (s->write_beam.value & 0x3fe) != s->line ||
        (anchor->previous & 0x3fe) != s->line - 2 || (anchor->line & 0x3fe) != s->line ||
        (field && (s->next.hi - s->launch.hi < (fields - restarted) * FIELD_MIN + restarted * H_CLEAR_RESTART_WAIT ||
                   s->next.hi - s->launch.hi > fields * FIELD_MAX)) ||
        s->launch.hi - s->launch.lo > 128 || anchor->hi - anchor->lo > 128 ||
        wrote < s->write_age || wrote > s->write_age + 16 ||
        s->write_beam.hi - s->write_beam.lo > 128 || s->write_lo - s->write_beam.hi > H_EDGE_WRITE_LEAD + 16 ||
        s->write_hi - s->write_lo > 128 || s->ordered - s->write_hi > 128 ||
        launched < s->probe_age || launched > s->probe_age + 32 || s->start - s->ordered > (fields ? fields : 1) * 900000 ||
        s->first - s->start > 128 || s->eighth - s->first > 1000 || s->end - s->eighth > 4000 ||
        beam < s->line || beam > s->line + (field ? 2 : 10) || s->after_beam.lo - s->end > 64 ||
        s->after_beam.hi - s->after_beam.lo > 128 || s->echo.hi - s->echo.lo > 128)
        return false;
    return s->first != s->start && s->eighth != s->first &&
           ((s->kind & H_EDGE_LONG) ? s->end != s->eighth : s->end == s->eighth);
}

static bool field_apertures(const struct sample *s, const struct history *h, bool restarted)
{
    if (!h->fields || h->fields > H_EDGE_MAX_FIELDS || h->rewrite >= FIELD_REWRITES)
        return false;
    const struct beam_edge *previous = &s->launch;
    for (unsigned i = 0; i < h->fields; ++i) {
        const struct beam_edge *const edge = &h->edge[i];
        if ((edge->previous & 0x3fe) != s->line - 2 || (edge->line & 0x3fe) != s->line ||
            edge->hi - edge->lo > 128 ||
            edge->hi - previous->hi < (restarted && i == 1 ? H_CLEAR_RESTART_WAIT : FIELD_MIN) ||
            edge->hi - previous->hi > FIELD_MAX)
            return false;
        previous = edge;
    }
    return memcmp(previous, &s->next, sizeof s->next) == 0 &&
           h->early_lo - h->edge[0].hi >= H_EDGE_EARLY &&
           h->early_lo - h->edge[0].hi <= H_EDGE_EARLY + 16 &&
           h->early_hi - h->early_lo <= 128 && h->early_ordered - h->early_hi <= 128 &&
           (h->early_beam & 0x3fe) == s->line && h->early_beam_hi - h->early_ordered <= 128;
}

static bool control_event_ok(const struct control_event *e, uint32_t edge, uint32_t age, uint32_t control)
{
    return e->lo - edge >= age && e->lo - edge <= age + 16 &&
           e->hi - e->lo <= 128 && e->ordered - e->hi <= 128 &&
           e->read_hi - e->ordered <= 256 && e->control == control && e->h_start == 0;
}

static bool clear_apertures(const struct clear_aperture *c, const struct history *h)
{
    const uint32_t edge = h->edge[0].hi;
    const uint32_t disabled = c->toggle ? VI_CONTROL & ~3u : VI_CONTROL;
    return c->original == VI_CONTROL && c->restore.before_control == disabled &&
           control_event_ok(&c->disable, edge, H_CLEAR_AGE, disabled) &&
           control_event_ok(&c->restore, edge, H_CLEAR_AGE + H_CLEAR_HOLD, VI_CONTROL) &&
           c->restore.lo - c->disable.ordered >= 6000;
}

static bool edge_quiet(struct devices d, bool frozen_dpc)
{
    if (frozen_dpc && (d.dpc & 2) && d.current < d.end)
        d.dpc = 0; /* Range and status are checked by the DPC scope. */
    return quiet(&d);
}

EDGE_CODE_ATTR static void measure(struct trial *r, unsigned line, struct history *history,
                                   struct clear_aperture *clear, const struct tap_plan *alternate_tap)
{
    const uint32_t previous = r->mode < 2 ? H_VISIBLE : 0;
    const uint32_t written = r->mode == 0 || r->mode == 3 ? H_VISIBLE : 0;
    const struct tap_plan *const tap = alternate_tap ? alternate_tap : &taps[history ? EDGE_TAPS - 1 : r->tap];
    const uint32_t requested = ages[r->phase];
    unsigned (*const run)(struct sample *) = (void *)ACCU_SCRATCH(h_start_edge_code);
    if (!wait_line(522)) {
        r->flags = EDGE_BAD_SETUP;
        return;
    }
    vi[9] = H_VISIBLE;
    fence();
    /* Establish the initial gate with the early aperture in the preceding
       field. A zero echo after an unbracketed write at field wrap can leave
       scanout contention sensitive to the preceding visit. */
    live = (struct sample){ .line = line, .h_write = previous, .write_age = ages[0],
        .probe_age = ages[0] + taps[2].age, .ring = (uintptr_t)UncachedAddr(target) };
    unsigned error = run(&live);
    r->preparation = live;
    if (error || !aperture(&r->preparation, 0, false) || r->preparation.echo.value != previous ||
        !wait_line(522)) {
        r->flags = EDGE_BAD_SETUP;
        return;
    }
    r->initial = vi[9];
    r->ri_before = *ri;
    struct devices before, after;
    sample_devices(&before);
    if (r->initial != previous || !(r->ri_before & REFRESH_ENABLED) || !edge_quiet(before, tap->frozen_dpc) ||
        (before.mi & 0x21)) {
        r->flags = EDGE_BAD_SETUP;
        return;
    }
    live = (struct sample){ .line = line, .h_write = written, .write_age = requested,
        .probe_age = tap->age + ((tap->kind & H_EDGE_FIELD) ? 0 : requested),
        .kind = tap->kind, .ring = (uintptr_t)UncachedAddr(target) };
    if (history) {
        field_live = *history;
        /* Warm the continuation before the timed call. Its first cold fill
           can otherwise slip the early rewrite aperture on the first visit. */
        const uintptr_t code = (uintptr_t)ACCU_SCRATCH(h_start_fields_code);
        const size_t bytes = 4 * (accu_h_start_fields_code_end - accu_h_start_fields_code);
        for (uintptr_t pc = code; pc < code + bytes; pc += 32)
            __asm__ volatile("cache 0x14,0(%0)" :: "r"(pc) : "memory");
        if (clear) {
            clear_live = *clear;
            const uintptr_t extension = (uintptr_t)ACCU_SCRATCH(h_start_clear_code);
            const size_t length = 4 * (accu_h_start_clear_code_end - accu_h_start_clear_code);
            for (uintptr_t pc = extension; pc < extension + length; pc += 32)
                __asm__ volatile("cache 0x14,0(%0)" :: "r"(pc) : "memory");
        }
        fence();
    }
    error = run(&live);
    r->s = live;
    bool restarted = false;
    if (clear) {
        *clear = clear_live;
        restarted = clear->toggle && (clear->restore.beam & 0x3fe) < line;
    }
    if (history) {
        *history = field_live;
        if (error || !field_apertures(&r->s, history, restarted))
            r->flags |= EDGE_BAD_FIELDS;
    }
    if (clear && (error || !clear_apertures(clear, history) || vi[0] != VI_CONTROL))
        r->flags |= EDGE_BAD_CLEAR;
    r->last_h_start = vi[9];
    r->ri_after = *ri;
    sample_devices(&after);
    if (!edge_quiet(after, tap->frozen_dpc) || (after.mi & 0x21) || before.start != after.start ||
        before.end != after.end || before.current != after.current ||
        ((r->ri_before ^ r->ri_after) & ~REFRESH_BANK))
        r->flags |= EDGE_BAD_DEVICE;
    if (error || !aperture(&r->s, history ? history->fields : 1, restarted))
        r->flags |= EDGE_BAD_APERTURE;
    if (r->s.echo.value != written || r->last_h_start != written)
        r->flags |= EDGE_BAD_ECHO;
    if (!error && !ring_ok(&r->s))
        r->flags |= EDGE_BAD_RING;
}

EDGE_CODE_ATTR void accu_vi_h_start_edge(struct accu_result *result)
{
    if (!accu_probe_claim_ai_video(result))
        return;
    const uint32_t scope = accu_test_argument();
    const bool clear = scope == ACCU_VI_H_START_CLEAR;
    const bool fields = scope == ACCU_VI_H_START_FIELDS || clear;
    const unsigned arms = clear ? CLEAR_ARMS : fields ? FIELD_ARMS : EDGE_ARMS;
    const unsigned rows = EDGE_VISITS * arms;
    const size_t stride = clear ? sizeof(struct clear_trial) :
                          fields ? sizeof(struct field_trial) : sizeof(struct trial);
    const size_t bytes = sizeof(struct header) + rows * stride;
    uint8_t *const packet = ACCU_SCRATCH(probe_packet);
    struct header *const h = (void *)packet;
    memset(packet, 0, bytes);
    h->magic = clear ? CLEAR_MAGIC : fields ? FIELDS_MAGIC : EDGE_MAGIC;
    h->stride = stride;
    h->total = rows;
    h->ring = PhysicalAddr(target);
    h->origin = PhysicalAddr(framebuffer);
    h->code = (uintptr_t)ACCU_SCRATCH(h_start_edge_code);
    h->write_pc = h->code + 4 * (accu_h_start_edge_write - accu_h_start_edge_code);
    h->load_pc = h->code + 4 * (accu_h_start_edge_load - accu_h_start_edge_code) + 4;

    if (!install_observer(fields, clear, 0, 0)) {
        h->failed = EDGE_BAD_SETUP;
        goto done;
    }
    seed();
    disable_interrupts();
    if (!drain_empty_ai() || !configure_vi(h->vi) || !wait_line(522)) {
        h->failed = EDGE_BAD_SETUP;
    } else {
        vi[12] = X_ADVANCE;
        fence();
        h->vi[12] = vi[12];
        for (unsigned i = 0; i < rows; ++i) {
            struct trial *const r = (void *)(packet + sizeof *h + i * stride);
            struct history *const history = fields ? &((struct field_trial *)r)->history : NULL;
            r->visit = i / arms;
            unsigned key = r->visit ? rows - 1 - i : i;
            struct clear_aperture *const c = clear ? &((struct clear_trial *)r)->clear : NULL;
            if (c) {
                r->mode = 1 + key % CLEAR_MODES; /* close, held closed */
                key /= CLEAR_MODES;
                c->toggle = key % CLEAR_TREATMENTS;
                key /= CLEAR_TREATMENTS;
                r->tap = 1 + key % CLEAR_HORIZONS;
                key /= CLEAR_HORIZONS;
                history->fields = horizons[r->tap];
                history->rewrite = 1;
            } else {
                r->mode = key % EDGE_MODES;
                key /= EDGE_MODES;
            }
            if (history && !c) {
                history->rewrite = key % FIELD_REWRITES;
                key /= FIELD_REWRITES;
                r->tap = key % FIELD_HORIZONS;
                key /= FIELD_HORIZONS;
                history->fields = horizons[r->tap];
            } else if (!c) {
                r->tap = key % EDGE_TAPS;
                key /= EDGE_TAPS;
            }
            r->phase = key % EDGE_WRITES;
            measure(r, lines[key / EDGE_WRITES], history, c, NULL);
            h->failed |= r->flags;
            ++h->complete;
        }
    }
    enable_interrupts();
done:
    data_cache_hit_writeback(packet, bytes);
    accu_probe_capture(ACCU_DCACHE_ZERO_FIRST_STORE, packet, bytes);
    accu_exact(result, h->failed, 0);
}

#include "vi_h_start_cadence.inc"

#include "vi_h_start_dpc.inc"
