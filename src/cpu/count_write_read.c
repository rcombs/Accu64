#include "test_policy.h"
#include "contention/device_overlap.h"
#include "fault.h"
#include "memory/memory_map.h"
#include "probe_capture.h"
#include "probe_devices.h"
#include "rdp/rdp_test.h"
#include "rdram_fixtures.h"

#include <rdk.h>

enum {
    ID = ACCU_COUNT_WRITE_READ, MAGIC = 0x43575231, VISITS = 12,
    MODES = 7, READS = 4, SLIDES = 6, CASES = MODES * READS * SLIDES,
    LEGACY_ROWS = VISITS * CASES, MAX_LEGACY_ROWS = LEGACY_ROWS + 2 * CASES,
    FIRST_WORD = 0x13572468, NEXT_WORD = 0x89abcdef,
    BAD_DEVICE = 1, BAD_WORD = 2, BAD_COUNT = 4, BAD_COHORT = 8, TIMER_IRQ = 0x8000,
    COUNT_PHASES = 3, COUNT_HALVES = 2, SOURCE = 0x520000,
    VISIBILITY_VISITS = 8, VISIBILITY_MODES = 4, VISIBILITY_GAPS = 6,
    VISIBILITY_CASES = SLIDES * VISIBILITY_MODES * VISIBILITY_GAPS,
    VISIBILITY_SLOTS = 10, BAD_VISIBILITY = 16, BAD_PHASE = 32,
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
struct visibility_sample {
    struct stamps before[2], after[2];
    uint32_t pre, pre_next, written, first, next, settled, settled_next, restored;
};
struct visibility_row {
    uint32_t visit, mode, gap, slide;
    struct visibility_sample sample;
};
struct phase_report {
    uint32_t magic, version, ready, failed, completed, tv, address, prime_end;
    struct devices before, after;
    union {
        struct row rows[MAX_LEGACY_ROWS];
        struct visibility_row visibility[VISIBILITY_VISITS * VISIBILITY_CASES];
    };
};
#define report (*(struct phase_report *)ACCU_SCRATCH(probe_packet))
#define live_visibility (*(struct visibility_sample *)(ACCU_SCRATCH(probe_packet) + sizeof report))

extern const uint32_t accu_count_read_dependent[], accu_count_read_independent[];
extern const uint32_t accu_count_read_same[], accu_count_read_next[];
extern const uint32_t accu_count_read_write[], accu_count_read_nop[];
extern void accu_count_read_trial(const struct plan *, struct sample *);
extern uint32_t accu_count_visibility_gate[], accu_count_visibility_slots[];
extern const uint32_t accu_count_visibility_settled[], accu_count_visibility_words[];
extern void accu_count_visibility_trial(unsigned slide, unsigned mode, struct visibility_sample *);

_Static_assert(sizeof(struct plan) == 20 && offsetof(struct sample, pre) == 48 &&
               offsetof(struct sample, target) == 64 && sizeof(struct sample) == 88,
               "Count-write assembly offsets");
_Static_assert(sizeof(struct row) == 104 && offsetof(struct phase_report, rows) == 144 &&
               sizeof report <= ACCU_probe_packet_BYTES, "Count-write report bounds");
_Static_assert(offsetof(struct visibility_sample, pre) == 96 &&
               offsetof(struct visibility_sample, restored) == 124 &&
               sizeof(struct visibility_row) == 144 &&
               sizeof report.visibility <= sizeof report.rows &&
               sizeof report + sizeof live_visibility <= ACCU_probe_packet_BYTES,
               "Count visibility assembly record and private live sample");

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
        (r->mode && (t->open - written != 5 || t->open - t->early != 3)) ||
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

static unsigned phase_at(const struct stamps ref[2], uint32_t count, unsigned half)
{
    const struct stamps *const a = &ref[0], *const b = &ref[1];
    const unsigned between = 2 * (b->open - a->open) + opening_half(b) - opening_half(a);
    const unsigned lead = 2 * (count - a->open) + half - opening_half(a);
    /* Subtract the forward distance for a witness taken after the sample.
     * Reducing a wrapped negative distance modulo three shifts the phase. */
    const unsigned offset = lead < 0x80000000u ? lead % COUNT_PHASES :
                            COUNT_PHASES - (0u - lead) % COUNT_PHASES;
    unsigned result = COUNT_PHASES;
    for (unsigned phase = 0; phase < COUNT_PHASES; ++phase) {
        if (cycles(a) != 35 + (phase != 0) ||
            cycles(b) != 35 + ((phase + between) % COUNT_PHASES != 0))
            continue;
        if (result < COUNT_PHASES)
            return COUNT_PHASES;
        result = (phase + offset) % COUNT_PHASES;
    }
    return result;
}

static unsigned pre_write_phase(const struct sample *s)
{
    return phase_at(s->reference, s->pre, s->pre_next - s->pre);
}

/* Returns false only for a sampled contradiction. Reacquisition may fill a
 * missing exact minimum or rollover label, while all earlier rows still
 * contribute to the same grade. */
__attribute__((cold, noinline)) static bool check_cohorts(unsigned needs[READS])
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
                    needs[read] |= 0x70; /* The three rollover-write modes. */
                for (unsigned mode = 0; mode < MODES; ++mode) {
                    const unsigned observed = minimum[read][phase][half][mode];
                    const unsigned expected = shortest[read] + (phase != (mode ? 2 : 0));
                    if (observed && observed < expected)
                        return false;
                    if (observed != expected)
                        needs[read] |= 1u << mode;
                }
            }
    return true;
}

static inline __attribute__((always_inline)) void measure_read(unsigned visit, unsigned seq)
{
    static const void *const reads[] = {
        accu_count_read_dependent, accu_count_read_independent, accu_count_read_same, accu_count_read_next,
    };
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

__attribute__((cold, noinline)) static bool complete_cohorts(void)
{
    for (unsigned visit = VISITS; !report.failed; ++visit) {
        unsigned needs[READS] = {0};
        if (!check_cohorts(needs))
            return false;
        if (!(needs[0] | needs[1] | needs[2] | needs[3]))
            return true;
        if (report.completed == MAX_LEGACY_ROWS)
            return false;

        /* The original-console predecessor replay left only a 69-clock
         * return in one dependent-read cohort scored at 37 clocks. Keep
         * that row and revisit deficient read/mode pairs at all six slides. */
        for (unsigned seq = 0; seq < CASES && report.completed < MAX_LEGACY_ROWS; ++seq) {
            const unsigned k = visit & 1 ? CASES - 1 - seq : seq;
            if (needs[k / (SLIDES * MODES)] & (1u << (k % MODES)))
                measure_read(visit, seq);
        }
    }
    return false;
}

static unsigned label_clocks(uint32_t start, unsigned half, uint32_t end, uint32_t next)
{
    return 2 * (end - start) + (next - end) - half;
}

static unsigned check_visibility(const struct visibility_row *r)
{
    const struct visibility_sample *const s = &r->sample;
    const unsigned half = s->pre_next - s->pre;
    const unsigned settled_half = s->settled_next - s->settled;
    if (half > 1 || settled_half > 1 || s->restored - s->pre > 800 ||
        s->written != (s->pre ^ 0x40000000u) + (r->mode ? r->mode - 1 : 0))
        return BAD_COUNT;
    for (unsigned i = 0; i < 2; ++i) {
        const struct stamps *const anchors[2] = {&s->before[i], &s->after[i]};

        for (unsigned j = 0; j < 2; ++j) {
            const struct stamps *const a = anchors[j];
            if (a->word != FIRST_WORD)
                return BAD_WORD;
            if (opening_half(a) > 1 || closing_half(a) > 1 || cycles(a) > 200)
                return BAD_COUNT;
        }
    }
    if (r->mode) {
        const unsigned age = r->gap - (r->gap != 0);

        if (s->first - s->written != age / 2 || s->next - s->written != (age + 1) / 2 ||
            s->settled - s->written != 4 || settled_half != 1)
            return BAD_VISIBILITY;
        return 0;
    }
    if (s->next - s->first > 1 || label_clocks(s->pre, half, s->first, s->next) != 6 + r->gap ||
        label_clocks(s->pre, half, s->settled, s->settled_next) != 16)
        return BAD_VISIBILITY;
    return 0;
}

static void patch_visibility(bool write, unsigned gap)
{
    accu_count_visibility_gate[0] = write ? accu_count_visibility_words[0] : 0;
    for (unsigned i = 0; i < VISIBILITY_SLOTS; ++i)
        accu_count_visibility_slots[i] = 0;
    accu_count_visibility_slots[gap] = accu_count_visibility_words[1];
    accu_count_visibility_slots[gap + 1] = accu_count_visibility_words[2];
    const size_t bytes = (VISIBILITY_SLOTS + 1) * sizeof(uint32_t);
    data_cache_hit_writeback(accu_count_visibility_gate, bytes);
    inst_cache_hit_invalidate(accu_count_visibility_gate, bytes);
}

static const unsigned visibility_gaps[VISIBILITY_GAPS] = {0, 1, 2, 3, 5, 8};

__attribute__((noinline, section(".text.accu64.after_timing.score_count_visibility")))

/* Move the read relative to the Count write. The old and newly programmed counter
 * values identify which side of the write the read observed. */
static void score_visibility(void)
{
    unsigned phases[VISIBILITY_SLOTS - 1][2] = {{0}};
    for (unsigned i = 0; i < report.completed; ++i) {
        const struct visibility_row *const r = &report.visibility[i];
        const unsigned errors = check_visibility(r);
        report.failed |= errors;
        if (errors & (BAD_COUNT | BAD_WORD))
            continue;

        const struct visibility_sample *const s = &r->sample;
        const unsigned pre_half = s->pre_next - s->pre;
        const unsigned pre = phase_at(s->before, s->pre, pre_half);
        const unsigned post = phase_at(s->after, s->settled, s->settled_next - s->settled);
        if (pre < COUNT_PHASES && post < COUNT_PHASES) {
            const bool write = r->mode != 0;
            phases[r->gap][write] |= 1 << (2 * pre + pre_half);
            if ((post + COUNT_PHASES - pre) % COUNT_PHASES != (16 + write) % COUNT_PHASES)
                report.failed |= BAD_PHASE;
        }
    }

    const unsigned all = (1 << (COUNT_PHASES * COUNT_HALVES)) - 1;
    for (unsigned gap = 0; gap < VISIBILITY_GAPS; ++gap) {
        const unsigned *const covered = phases[visibility_gaps[gap]];
        if ((covered[0] & covered[1]) != all)
            report.failed |= BAD_PHASE;
    }
}

__attribute__((noinline, section(".text.accu64.after_timing.measure_count_visibility")))
static void measure_visibility(void)
{
    if ((uintptr_t)accu_count_visibility_settled - (uintptr_t)accu_count_visibility_gate !=
        (VISIBILITY_SLOTS + 1) * sizeof(uint32_t)) {
        report.failed |= BAD_DEVICE;
        return;
    }
    memset(&live_visibility, 0, sizeof live_visibility);

    for (unsigned visit = 0; visit < VISIBILITY_VISITS; ++visit) {
        for (unsigned seq = 0; seq < VISIBILITY_CASES; ++seq) {
            const unsigned k = visit & 1 ? VISIBILITY_CASES - 1 - seq : seq;
            const unsigned gap = k / (SLIDES * VISIBILITY_MODES);
            struct visibility_row *const r = &report.visibility[report.completed++];
            r->visit = visit;
            r->mode = k % VISIBILITY_MODES;
            r->slide = k / VISIBILITY_MODES % SLIDES;
            r->gap = visibility_gaps[gap];
            patch_visibility(r->mode != 0, r->gap);
            accu_count_visibility_trial(r->slide, r->mode, &live_visibility);
            r->sample = live_visibility;
        }
    }
    patch_visibility(true, 0);
}

static void test(struct accu_result *result)
{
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
    const bool visibility = accu_test_argument() == ACCU_COUNT_WRITE_VISIBILITY;
    report.version = visibility ? 2 : 1;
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
    if (visibility)
        measure_visibility();
    for (unsigned visit = 0; !visibility && visit < VISITS; ++visit)
        for (unsigned seq = 0; seq < CASES; ++seq)
            measure_read(visit, seq);
    if (!visibility && !report.failed && !complete_cohorts())
        report.failed |= BAD_COHORT;

    if (!timer_pending && (C0_CAUSE() & TIMER_IRQ))
        C0_WRITE_COMPARE(compare);
    C0_WRITE_STATUS(status);

    report.after = snapshot();
    if (visibility && report.completed)
        score_visibility();
    if (!quiet(&report.after) || (report.before.refresh ^ report.after.refresh) & ~0x10000u)
        report.failed |= BAD_DEVICE;
    if (source[0] != FIRST_WORD || source[1] != NEXT_WORD ||
        source[2] != 0xb82715ac || source[3] != 0xda61f530)
        report.failed |= BAD_WORD;
finish:
    report.ready = 1;

    const unsigned legacy_rows = report.completed < LEGACY_ROWS ? LEGACY_ROWS : report.completed;
    const size_t size = visibility ? offsetof(struct phase_report, visibility) +
                        report.completed * sizeof(struct visibility_row) :
                        offsetof(struct phase_report, rows) + legacy_rows * sizeof(struct row);
    data_cache_hit_writeback(&report, size);
    accu_probe_capture(ID, &report, size);
    accu_exact(result, report.failed, 0);
}

static const struct accu_parameter_range ranges_1512[] = {
    {0xc, 0xc, 4, "Scope"},
};

static const struct accu_parameters parameters_1512 = {
    .ranges = ranges_1512,
    .range_count = 1
};

const struct accu_test_meta accu_meta_1512 = {
    .parameters = &parameters_1512
};

ACCU_TEST_TABLE(accu_count_write_read_tests) = {
    ACCU_EXPANSION_TEST(ACCU_COUNT_WRITE_READ, "cpu.kseg1-read-count-write", test, .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_1512),
    {0},
};
