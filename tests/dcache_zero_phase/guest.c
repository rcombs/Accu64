#include "layout.h"
#include <libdragon.h>
#include <stddef.h>
#include <usb.h>

enum {
    MAGIC = 0x5a505632, VISITS = 2, MODES = 4, STATES = 3, PHASES = 5, GUARDS = 4,
    VI_REGS = 14, VI_CONTROL = 0x13016,
    WARM = 0, DIRTY = 2,
    BAD_REGION = 1, BAD_DEVICE = 2, BAD_VIDEO = 4, BAD_EDGE = 8, BAD_DATA = 16,
};
/* The visible windows all span 640 VI dots and share VI_ORIGIN. */
static const uint32_t gate[MODES] = {0, 0x006c02ec, 0x002c02ac, 0x00ac032c};
static const uint32_t delays[PHASES] = {192, 512, 992, 1632, 2272};

static volatile uint32_t *const vi = (void *)0xa4400000u, *const ai = (void *)0xa4500000u;
static volatile const uint32_t *const dp = (void *)0xa4100000u, *const sp = (void *)0xa4040010u;
static volatile const uint32_t *const mi = (void *)0xa4300008u, *const pi = (void *)0xa4600010u;
static volatile const uint32_t *const si = (void *)0xa4800018u;
static _Alignas(64) uint16_t framebuffer[320 * 240];
static _Alignas(CACHE_BYTES) uint32_t victim[WINDOW_BYTES / 4];
static _Alignas(CACHE_BYTES) struct {
    uint32_t pad[CACHE_BYTES / 4 - GUARDS];
    uint32_t before[GUARDS], data[WINDOW_BYTES / 4], after[GUARDS];
} memory;

struct devices {
    uint32_t sp, dpc, start, end, current, clock, cmd_busy, pipe_busy, ai_len, ai_status, pi, si, mi;
};
#include "../dcache_zero_vi/quiet-vi.inc"

struct sample {
    uint32_t delay, edge_lo, edge_hi, previous, current, start, first_eight,
        end, end_beam, end_beam_count, alias_start, alias_end, target_start, target_end;
};
struct row {
    uint32_t failure, h_start, window, fill_errors, alias_errors, guard_errors, h_end, reserved;
    struct sample timing;
};
static _Alignas(16) struct {
    uint32_t magic, version, ready, failures, tv, complete, target, alias, screen, line;
    uint32_t vi[VI_REGS];
    struct row rows[VISITS][MODES][STATES][PHASES];
} storage;

_Static_assert(offsetof(typeof(memory), data) == CACHE_BYTES, "Cache index geometry");
_Static_assert(sizeof(struct sample) == SAMPLE_BYTES &&
               offsetof(struct sample, first_eight) == FIRST_EIGHT &&
               offsetof(struct sample, target_end) == TARGET_END, "Assembly report layout");
_Static_assert(sizeof storage == 10656, "USB packet layout");

extern unsigned zero_phase_work(uint32_t *, uint32_t *, volatile struct sample *, unsigned);

static unsigned measure(volatile struct row *r, unsigned mode, unsigned state, uint32_t delay)
{
    volatile uint32_t *const target = UncachedAddr(memory.data), *const alias = UncachedAddr(victim);
    volatile uint32_t *const before = UncachedAddr(memory.before), *const after = UncachedAddr(memory.after);
    data_cache_hit_writeback_invalidate(memory.data, sizeof memory.data);
    data_cache_hit_writeback_invalidate(victim, sizeof victim);
    for (unsigned i = 0; i < WINDOW_BYTES / 4; ++i) {
        target[i] = OLD_FILL;
        alias[i] = OLD_VICTIM;
    }
    for (unsigned i = 0; i < GUARDS; ++i) {
        before[i] = 0x523d6ac0u + i;
        after[i] = 0x4105f8b0u + i;
    }

    /* Set the horizontal gate at the same line in either arm and let it
     * pass a field boundary before anchoring the measured launch. */
    if (!wait_line(522))
        return BAD_VIDEO;
    const uint32_t h = gate[mode];
    vi[9] = h;
    fence();
    if (!wait_line(0))
        return BAD_VIDEO;
    r->h_start = vi[9];
    r->window = vi[10];
    if (r->h_start != h || r->window != 0x002501ff)
        return BAD_VIDEO;
    struct devices prior, later;
    sample_devices(&prior);
    if (!quiet(&prior))
        return BAD_DEVICE;

    r->timing.delay = delay;
    if (zero_phase_work(memory.data, victim, &r->timing, state))
        return BAD_EDGE;
    sample_devices(&later);
    r->h_end = vi[9];
    if (!quiet(&later) || prior.start != later.start || prior.end != later.end ||
            prior.current != later.current)
        return BAD_DEVICE;
    if (r->h_end != h)
        return BAD_VIDEO;

    /* The alias stores become visible in either cold arm after
     * replacement. The warmed target uses the same setup and timing
     * instructions but leaves the untargeted alias entirely untouched. */
    unsigned fill_errors = 0, alias_errors = 0, guards = 0;
    for (unsigned i = 0; i < WINDOW_BYTES / 4; ++i) {
        fill_errors += target[i] != 0;
        const uint32_t expected = state && i % (LINE_BYTES / 4) == 0 ? VICTIM_TAG : OLD_VICTIM;
        alias_errors += alias[i] != expected;
    }
    for (unsigned i = 0; i < GUARDS; ++i)
        guards += (before[i] != 0x523d6ac0u + i) + (after[i] != 0x4105f8b0u + i);
    r->fill_errors = fill_errors;
    r->alias_errors = alias_errors;
    r->guard_errors = guards;
    const uint32_t initial_alias = state == DIRTY ? OLD_VICTIM : VICTIM_TAG;
    const uint32_t initial_target = state == WARM ? VICTIM_TAG : OLD_FILL;
    return fill_errors || alias_errors || guards ||
        r->timing.alias_start != initial_alias || r->timing.alias_end != initial_alias ||
        r->timing.target_start != initial_target || r->timing.target_end != initial_target ? BAD_DATA : 0;
}

int main(void)
{
    data_cache_hit_writeback_invalidate(&storage, sizeof storage);
    volatile typeof(storage) *const r = UncachedAddr(&storage);
    r->magic = MAGIC;
    r->version = 1;
    r->tv = get_tv_type();
    r->target = PhysicalAddr(memory.data);
    r->alias = PhysicalAddr(victim);
    r->screen = PhysicalAddr(framebuffer);
    r->line = HALF_LINE;
    if (r->tv == TV_NTSC) {
        disable_interrupts();
        uint32_t saved[VI_REGS];
        for (unsigned i = 0; i < VI_REGS; ++i)
            saved[i] = vi[i];
        volatile uint16_t *const pixels = UncachedAddr(framebuffer);
        for (unsigned i = 0; i < 320 * 240; ++i)
            pixels[i] = i / 320 & 16 ? 0x2151 : 0x39ad;
        fence();
        if (!drain_empty_ai())
            r->failures = BAD_DEVICE;
        else if (!configure_vi(r->vi))
            r->failures = BAD_VIDEO;
        else
            for (unsigned visit = 0; visit < VISITS; ++visit)
                for (unsigned m = 0; m < MODES; ++m)
                    for (unsigned p = 0; p < PHASES; ++p)
                        for (unsigned s = 0; s < STATES; ++s) {
                            const unsigned mode = visit ? MODES - 1 - m : m;
                            const unsigned phase = visit ? PHASES - 1 - p : p;
                            const unsigned state = (s + visit + mode) % STATES;
                            volatile struct row *const row = &r->rows[visit][mode][state][phase];
                            row->failure = measure(row, mode, state, delays[phase]);
                            r->failures |= row->failure;
                            r->complete += !row->failure;
                        }
        if ((vi[0] & 3) && vi[9])
            (void)wait_line(2);
        vi[0] = 0;
        for (unsigned i = 1; i < VI_REGS; ++i)
            if (i != 4)
                vi[i] = saved[i];
        vi[0] = saved[0];
        fence();
        enable_interrupts();
    } else {
        r->failures = BAD_REGION;
    }
    r->ready = 1;
    fence();
    if (usb_initialize())
        usb_write(DATATYPE_RAWBINARY, &storage, sizeof storage);
    for (;;) {}
}
