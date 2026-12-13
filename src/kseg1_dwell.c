#include "kseg1_dwell.h"
#include "probe_capture.h"
#include "probe_devices.h"
#include "rdram_fixtures.h"
#include "refresh.h"

#include <libdragon.h>

enum {
    MAGIC = 0x5a584431,
    VISITS = 2, PAGES = 2, MODES = 2, WORDS_PER_LINE = 4,
    BAD_SETUP = 1, BAD_DATA = 2, BAD_CLOCK = 4, BAD_REFRESH = 8, BAD_DEVICE = 16, BAD_TIME = 32,
};
static const uint32_t dwells[] = {4096, 550000, 575000, 600000, 650000, 700000, 750000, 768000, 800000};
static const uint32_t tags[] = {0x71946a1d, 0x93af4705, 0x28c6539b};
enum { DWELLS = sizeof dwells / sizeof *dwells, ARMS = PAGES * MODES * DWELLS };
static volatile uint32_t *const vi = (void *)0xa4400000;
static volatile const uint32_t *const mi = (void *)0xa4300008;

struct sample {
    uint32_t pause, ri_before, prime_start, prime_end, prime_value, gate_start,
             adjacent, load_start, load_end, value, consumed, ri_during, gate_end, ri_after;
};
struct aperture {
    uint32_t before, current, after;
};
struct devices {
    uint32_t vi_control, h_start, v_start, status, mi, busy;
};
struct row {
    uint32_t sequence, requested, prime, errors;
    struct sample s;
    struct aperture before, after;
};
struct packet {
    uint32_t magic, version, ready, tv, completed, failed, target, same, other;
    struct devices before, after;
    struct row rows[VISITS][ARMS];
};
#define capture (*(struct packet *)ACCU_SCRATCH(probe_packet))

_Static_assert(sizeof(struct sample) == DWELL_SAMPLE_BYTES &&
               offsetof(struct sample, load_start) == DWELL_LOAD_START &&
               offsetof(struct sample, ri_after) == DWELL_RI_AFTER, "Dwell assembly layout");
_Static_assert(sizeof(struct row) == 96 && sizeof(struct packet) == 6996, "Dwell wire layout");
_Static_assert(sizeof(struct packet) <= ACCU_probe_packet_BYTES, "Dwell export fits scratch");
extern void accu_kseg1_dwell_warm(void);
extern void accu_kseg1_dwell_prime(const volatile uint32_t *, uint32_t, volatile struct sample *);
extern void accu_kseg1_dwell_sample(const volatile uint32_t *, volatile struct sample *);

static struct aperture aperture(void)
{
    const uint32_t before = TICKS_READ();
    const uint32_t current = vi[4];
    return (struct aperture){before, current, TICKS_READ()};
}

static struct devices devices(void)
{
    return (struct devices){vi[0], vi[9], vi[10], C0_STATUS(), *mi, accu_refresh_devices_busy()};
}

static bool quiet(struct devices state)
{
    return !state.vi_control && !state.h_start && state.v_start == 0x03ff0000 &&
           !(state.status & 1) && !state.busy;
}

static unsigned check(const volatile struct row *r, uint32_t prime)
{
    const volatile struct sample *const s = &r->s;
    unsigned errors = 0;
    const int32_t dwell_error = (int32_t)(s->load_start - s->prime_end - r->requested);
    const uint32_t pre_gate = s->load_start - s->gate_start;
    const uint32_t prime_time = s->prime_end - s->prime_start;
    const uint32_t load_time = s->load_end - s->load_start;
    const uint32_t gate_time = s->gate_end - s->gate_start;
    const uint32_t before = r->before.after - r->before.before;
    const uint32_t after = r->after.after - r->after.before;
    if (dwell_error < -1024 || dwell_error > 3072 ||
            pre_gate < TICKS_FROM_US(2) || pre_gate >= DWELL_OFF_MAX ||
            !prime_time || prime_time >= 512 || !load_time || load_time >= 512 ||
            s->load_start - s->adjacent > 1 || gate_time <= pre_gate || gate_time >= DWELL_OFF_MAX ||
            s->prime_start == r->before.after || s->prime_start - r->before.after >= 2048 ||
            r->after.before == s->gate_end || r->after.before - s->gate_end >= 2048 ||
            !before || before >= 512 || !after || after >= 512 ||
            r->before.current != r->after.current)
        errors |= BAD_CLOCK;
    if (!(s->ri_before & s->ri_after & DWELL_RI_ENABLE) ||
            !!(s->ri_during & DWELL_RI_ENABLE) == !!s->pause ||
            ((s->ri_before ^ s->ri_after) & ~DWELL_RI_BANK) ||
            ((s->ri_before ^ s->ri_during) & ~(DWELL_RI_BANK | DWELL_RI_ENABLE)))
        errors |= BAD_REFRESH;
    if (s->prime_value != prime || s->value != tags[0] || s->consumed != (tags[0] ^ 0x5e37))
        errors |= BAD_DATA;
    return errors;
}

void accu_kseg1_dwell(struct accu_result *result, uint32_t *target, uint32_t *same, uint32_t *other)
{
    const uint32_t address = PhysicalAddr(target);
    volatile uint32_t *const words[] = {UncachedAddr(target), UncachedAddr(same), UncachedAddr(other)};
    if (get_tv_type() != TV_NTSC || (address & 0x7ff) ||
            PhysicalAddr(same) != address + 64 || PhysicalAddr(other) != address - 0x800 + 64 ||
            (PhysicalAddr(other) ^ address) >= 0x100000) {
        accu_exact(result, BAD_SETUP, 0);
        return;
    }
    if (!accu_probe_claim_ai_video(result))
        return;
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    if (!accu_probe_quiet_ntsc_video()) {
        accu_exact(result, BAD_SETUP, 0);
        return;
    }
    if (!accu_refresh_begin(result))
        return;
    volatile const uint32_t *const ri = (void *)0xa4700010;

    memset(&capture, 0, sizeof capture);
    data_cache_hit_writeback_invalidate(&capture, sizeof capture);
    accu_probe_capture(ACCU_DCACHE_ZERO_FIRST_STORE, &capture, sizeof capture);
    volatile struct packet *const p = UncachedAddr(&capture);
    p->ready = 0;
    p->magic = MAGIC;
    p->version = 1;
    p->tv = get_tv_type();
    p->target = address;
    p->same = PhysicalAddr(same);
    p->other = PhysicalAddr(other);
    p->completed = 0;
    p->failed = 0;
    p->before = devices();
    if (!quiet(p->before)) {
        p->failed = BAD_DEVICE;
        goto finished;
    }
    for (unsigned line = 0; line < sizeof words / sizeof *words; ++line) {
        data_cache_hit_writeback_invalidate(CachedAddr(words[line]), WORDS_PER_LINE * sizeof(uint32_t));
        for (unsigned i = 0; i < WORDS_PER_LINE; ++i)
            words[line][i] = tags[line] ^ i;
    }
    __asm__ volatile("sync" ::: "memory");

    for (unsigned visit = 0; visit < VISITS; ++visit)
        for (unsigned step = 0; step < ARMS; ++step) {
            const unsigned arm = visit ? ARMS - step - 1 : step;
            const unsigned page = arm / MODES % PAGES;
            volatile struct row *const r = &p->rows[visit][arm];
            r->sequence = visit * ARMS + step + 1;
            r->requested = dwells[arm / (PAGES * MODES)];
            r->prime = PhysicalAddr(words[page + 1]);
            r->s.pause = arm % MODES;
            r->before = aperture();
            accu_kseg1_dwell_warm();
            /* Leave room for the common refresh-edge aperture at issue. */
            accu_kseg1_dwell_prime(words[page + 1], r->requested - 1024, &r->s);
            r->s.ri_before = *ri;
            if (!accu_refresh_dwell_window(result, !r->s.pause)) {
                accu_refresh_fault();
                p->failed |= BAD_REFRESH;
                goto finished;
            }
            const uint32_t gate_start = accu_refresh_window_start();
            accu_kseg1_dwell_sample(words[0], &r->s);
            const uint32_t during = *ri;
            const bool restored = accu_refresh_resume(result);
            r->s.gate_end = TICKS_READ();
            r->s.gate_start = gate_start;
            r->s.ri_during = during;
            r->s.ri_after = *ri;
            if (!restored) {
                p->failed |= BAD_REFRESH;
                goto finished;
            }
            r->after = aperture();
            unsigned errors = check(r, tags[page + 1]);
            for (unsigned line = 0; line < sizeof words / sizeof *words; ++line)
                for (unsigned i = 0; i < WORDS_PER_LINE; ++i)
                    if (words[line][i] != (tags[line] ^ i))
                        errors |= BAD_DATA;
            p->completed += !errors;
            const uint32_t duration = r->s.load_end - r->s.load_start;
            /* Cold direct-SC64 reciprocal visits bound both refresh modes. */
            const uint32_t minimum = page ? 21 : 17;
            const uint32_t maximum = page ? 22 : 18;
            const unsigned timing = !accu_timing_in_range(duration, minimum, maximum) ? BAD_TIME : 0;
            r->errors = errors | timing;
            p->failed |= r->errors;
            if (errors)
                goto finished;
        }
finished:
    p->after = devices();
    if (!quiet(p->after) || p->before.mi != p->after.mi)
        p->failed |= BAD_DEVICE;
    p->ready = 1;
    __asm__ volatile("sync" ::: "memory");
    accu_exact_scored(result, p->failed, BAD_TIME);
}
