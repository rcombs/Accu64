#include "device_overlap.h"
#include "fault.h"
#include "probe_capture.h"
#include "probe_devices.h"
#include "rdp_test.h"
#include "rdram_fixtures.h"

#include <libdragon.h>

enum {
    ID = ACCU_COUNT_WRITE_READ, MAGIC = 0x43575231, VISITS = 12,
    MODES = 7, READS = 4, SLIDES = 6, CASES = MODES * READS * SLIDES,
    FIRST_WORD = 0x13572468, NEXT_WORD = 0x89abcdef,
    BAD_DEVICE = 1, BAD_WORD = 2, BAD_COUNT = 4, BAD_COHORT = 8, TIMER_IRQ = 0x8000,
    COUNT_PHASES = 3, COUNT_HALVES = 2, SOURCE = 0x520000,
};

struct plan {
    const void *read, *gate;
    uint32_t mask, add, slide;
};
struct stamps {
    uint32_t early, open, close, tail, word, second;
};
struct sample {
    struct stamps reference[2];
    uint32_t pre, pre_next, written, restored;
    struct stamps target;
};
struct devices {
    uint32_t vi, h_start, v_start, ai_control, ai_len, ai_status;
    uint32_t sp, dp_current, dp_end, dp_status, mi, pi, si, refresh;
};
struct row {
    uint32_t visit, mode, read, slide;
    struct sample sample;
};
struct phase_report {
    uint32_t magic, version, ready, failed, completed, tv, address, prime_end;
    struct devices before, after;
    struct row rows[VISITS * CASES];
};
#define report (*(struct phase_report *)ACCU_SCRATCH(probe_packet))

extern const uint32_t accu_count_read_dependent[], accu_count_read_independent[];
extern const uint32_t accu_count_read_same[], accu_count_read_next[];
extern const uint32_t accu_count_read_write[], accu_count_read_nop[];
extern void accu_count_read_trial(const struct plan *, struct sample *);

_Static_assert(sizeof(struct plan) == 20 && offsetof(struct sample, pre) == 48 &&
               offsetof(struct sample, target) == 64 && sizeof(struct sample) == 88,
               "Count-write assembly offsets");
_Static_assert(sizeof(struct row) == 104 && offsetof(struct phase_report, rows) == 144 &&
               sizeof report <= ACCU_probe_packet_BYTES, "Count-write report bounds");

_Static_assert(SOURCE >= ACCU_EXPANSION_FIXTURE_BASE && SOURCE + 16 <= ACCU_EXPANSION_FIXTURE_END &&
               !(SOURCE & 15), "Count-write input fits the fixed Expansion Pak arena");
static volatile uint32_t *const source = (void *)(0xa0000000u | SOURCE);
static volatile const uint32_t *const vi = (void *)0xa4400000u, *const ai = (void *)0xa4500000u;
static volatile const uint32_t *const pi = (void *)0xa4600010u, *const si = (void *)0xa4800018u;
static volatile const uint32_t *const ri_refresh = (void *)0xa4700010u;

static void restore_devices(void)
{
    accu_rdp_restore();
    accu_overlap_ai_restore();
    accu_probe_restore_video();
}

static struct devices snapshot(void)
{
    return (struct devices){vi[0], vi[9], vi[10], ai[2], ai[1], ai[3], *sp_status,
                            dpc[DPC_CURRENT], dpc[DPC_END], dpc[DPC_STATUS],
                            *mi_interrupt, *pi, *si, *ri_refresh};
}

static bool quiet(const struct devices *d)
{
    return !(d->vi & 3) && !d->h_start && d->v_start == 0x03ff0000 &&
           !d->ai_control && !d->ai_len && !(d->ai_status & 0xc0000000) &&
           (d->sp & 0xd) == 1 && !(d->dp_status & (DPC_BUSY | 0x20 | 7)) &&
           d->dp_end == report.prime_end && d->dp_current == d->dp_end &&
           !(d->mi & 0x37) && !(d->pi & 3) && !(d->si & 3) && (d->refresh & 0xff);
}

static bool prime(void)
{
    /* Use a fresh acknowledged FullSync before the quiet apertures. */
    uint32_t *const cmd = accu_copy_commands;
    cmd[0] = 0xe9000000;
    cmd[1] = 0;
    data_cache_hit_writeback(cmd, 8);
    const uint32_t start = (uintptr_t)cmd & 0x1fffffff;
    report.prime_end = start + 8;
    dpc[DPC_START] = start;
    dpc[DPC_END] = report.prime_end;
    if (!accu_rdp_wait_dp())
        return false;
    *mi_mode = 0x800;
    return true;
}

static unsigned check_row(const struct row *r)
{
    const struct sample *const s = &r->sample;
    const struct stamps *const t = &s->target;
    const uint32_t expected = r->read == 2 ? FIRST_WORD : r->read == 3 ? NEXT_WORD : 0;
    const uint32_t delta = r->mode ? (r->mode - 1) % 3 : 0;
    const uint32_t written = r->mode >= 4 ? 0xfffffff0u + delta : s->pre + 3 + delta;
    unsigned bad = 0;
    if (s->reference[0].word != FIRST_WORD || s->reference[1].word != FIRST_WORD ||
        t->word != FIRST_WORD || t->second != expected)
        bad |= BAD_WORD;
    if (s->written != written || t->open - written > 32 ||
        s->pre_next - s->pre > 1 || s->restored - s->pre > 256 ||
        (r->mode >= 4 && (t->open < s->written || t->close >= t->open)))
        bad |= BAD_COUNT;
    for (unsigned i = 0; i < 3; ++i) {
        const struct stamps *const a = i == 2 ? t : &s->reference[i];
        if (a->open - a->early < 2 || a->open - a->early > 3 ||
            a->tail - a->close > 1 || a->close - a->open > 200)
            bad |= BAD_COUNT;
    }
    return bad;
}

static unsigned opening_half(const struct stamps *s)
{
    return 3 - (s->open - s->early);
}

static unsigned closing_half(const struct stamps *s)
{
    return s->tail - s->close;
}

static unsigned cycles(const struct stamps *s)
{
    return 2 * (s->close - s->open) + closing_half(s) - opening_half(s);
}

static unsigned pre_write_phase(const struct sample *s)
{
    const struct stamps *const a = &s->reference[0], *const b = &s->reference[1];
    const unsigned between = 2 * (b->open - a->open) + opening_half(b) - opening_half(a);
    const unsigned lead = 2 * (s->pre - a->open) + (s->pre_next - s->pre) - opening_half(a);
    unsigned result = COUNT_PHASES;
    for (unsigned phase = 0; phase < COUNT_PHASES; ++phase) {
        if (cycles(a) != 35 + (phase != 0) ||
            cycles(b) != 35 + ((phase + between) % COUNT_PHASES != 0))
            continue;
        if (result < COUNT_PHASES)
            return COUNT_PHASES;
        result = (phase + lead) % COUNT_PHASES;
    }
    return result;
}

__attribute__((cold, noinline)) static bool check_cohorts(void)
{
    static const unsigned shortest[READS] = {36, 35, 67, 67};
    uint16_t minimum[READS][COUNT_PHASES][COUNT_HALVES][MODES] = {0};
    uint8_t rollover_labels[READS][COUNT_PHASES][COUNT_HALVES] = {0};
    for (unsigned i = 0; i < report.completed; ++i) {
        const struct row *const r = &report.rows[i];
        const struct sample *const s = &r->sample;
        const unsigned phase = pre_write_phase(s);
        if (phase == COUNT_PHASES)
            continue;
        const unsigned half = s->pre_next - s->pre;
        const struct stamps *const target = &s->target;
        const unsigned target_half = opening_half(target);
        if (target_half != (r->mode ? 0 : half))
            return false;
        const unsigned lead = 2 * (target->open - s->pre) + target_half - half;
        if (!r->mode && lead % COUNT_PHASES)
            return false;
        const unsigned time = cycles(target);
        uint16_t *const min = &minimum[r->read][phase][half][r->mode];
        if (!*min || time < *min)
            *min = time;
        if (r->mode >= 4) {
            const unsigned label = (2u * (target->open % COUNT_PHASES) + target_half) % COUNT_PHASES;
            rollover_labels[r->read][phase][half] |= 1u << label;
        }
    }
    for (unsigned read = 0; read < READS; ++read)
        for (unsigned phase = 0; phase < COUNT_PHASES; ++phase)
            for (unsigned half = 0; half < COUNT_HALVES; ++half) {
                if (rollover_labels[read][phase][half] != (1u << COUNT_PHASES) - 1)
                    return false;
                for (unsigned mode = 0; mode < MODES; ++mode)
                    if (minimum[read][phase][half][mode] != shortest[read] + (phase != (mode ? 2 : 0)))
                        return false;
            }
    return true;
}

static void test(struct accu_result *result)
{
    static const void *const reads[] = {
        accu_count_read_dependent, accu_count_read_independent, accu_count_read_same, accu_count_read_next,
    };
    if (get_memory_size() != 0x800000) {
        accu_skip(result, ACCU_SKIP_EXPANSION);
        return;
    }
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_rdp_claim(result) || !accu_overlap_ai_claim(result))
        return;
    accu_probe_save_video();
    accu_on_cleanup(restore_devices);

    memset(&report, 0, sizeof report);
    report.magic = MAGIC;
    report.version = 1;
    report.tv = get_tv_type();
    report.address = (uintptr_t)source;
    accu_overlap_ai_start(false);
    if (!accu_probe_quiet_ntsc_video() || !prime()) {
        report.failed = BAD_DEVICE;
        goto finish;
    }
    data_cache_hit_writeback_invalidate(CachedAddr(source), 16);
    source[0] = FIRST_WORD;
    source[1] = NEXT_WORD;
    source[2] = 0xb82715ac;
    source[3] = 0xda61f530;
    report.before = snapshot();
    if (!quiet(&report.before)) {
        report.failed = BAD_DEVICE;
        goto finish;
    }

    const uint32_t status = C0_STATUS(), compare = C0_COMPARE();
    C0_WRITE_STATUS(status & ~1u);
    const bool timer_pending = C0_CAUSE() & TIMER_IRQ;
    for (unsigned visit = 0; visit < VISITS; ++visit) {
        for (unsigned seq = 0; seq < CASES; ++seq) {
            const unsigned k = visit & 1 ? CASES - 1 - seq : seq;
            struct row *const r = &report.rows[report.completed++];
            r->visit = visit;
            r->read = k / (SLIDES * MODES);
            r->slide = k / MODES % SLIDES;
            r->mode = k % MODES;
            const bool wrap = r->mode >= 4;
            const uint32_t delta = r->mode ? (r->mode - 1) % 3 : 0;
            const struct plan plan = {reads[r->read], r->mode ? accu_count_read_write : accu_count_read_nop,
                                      wrap ? 0 : UINT32_MAX, (wrap ? 0xfffffff0u : 3) + delta, r->slide};
            accu_count_read_trial(&plan, &r->sample);
            report.failed |= check_row(r);
        }
    }
    if (!timer_pending && (C0_CAUSE() & TIMER_IRQ))
        C0_WRITE_COMPARE(compare);
    C0_WRITE_STATUS(status);

    report.after = snapshot();
    if (!report.failed && !check_cohorts())
        report.failed |= BAD_COHORT;
    if (!quiet(&report.after) || (report.before.refresh ^ report.after.refresh) & ~0x10000u)
        report.failed |= BAD_DEVICE;
    if (source[0] != FIRST_WORD || source[1] != NEXT_WORD ||
        source[2] != 0xb82715ac || source[3] != 0xda61f530)
        report.failed |= BAD_WORD;
finish:
    report.ready = 1;
    data_cache_hit_writeback(&report, sizeof report);
    accu_probe_capture(ID, &report, sizeof report);
    accu_exact(result, report.failed, 0);
}

ACCU_TEST_TABLE(accu_count_write_read_tests) = {
    ACCU_ON_DEMAND(ACCU_COUNT_WRITE_READ, "cpu.kseg1-read-count-write", test),
    {0},
};
