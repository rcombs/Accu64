#include "test_policy.h"
#include "contention/device_overlap.h"
#include "fault.h"
#include "memory/memory_map.h"
#include "probe_capture.h"
#include "probe_devices.h"
#include "rdram_fixtures.h"

#include <exception.h>
#include <rdk.h>

enum {
    VISITS = 2, VIDEO = 2, PHASES = 2, LAYOUTS = 2, SIZES = 3, STATES = 3, VIEWS = 2,
    VI_REGS = 14, VI_CONTROL = 0x13016, VISIBLE = 0x006c02ec, TLB_SLOT = 31,
    BEAM_DELAY = 512, PAGE_MASK = 0x1e000, LINE_BYTES = 16, MAX_BYTES = 2044,
    TARGET_OFFSET = 4, UNTOUCHED = 0xeb, VICTIM_OLD = 0x54, VICTIM_DIRTY = 0x96,
    LEADING = 0x39, TRAILING = 0xd2, SCALE_LATE_DELAY = 1024,
    COPY_LONG = 1, COPY_BOUNDARIES = 2, COPY_SCALE = 3, COPY_CROSSING = 4,
    COPY_MAGIC = 0x54424330, /* TBC0 plus version */
};
enum { SEPARATE, SHARED_INDEX };
enum { WARM_SOURCE, COLD_SOURCE, DIRTY_VICTIM };
enum { BAD_SETUP = 1, BAD_BEAM = 2, BAD_BACKING = 4, BAD_TAGS = 8, BAD_INTERVAL = 16, BAD_TIMING = 32, BAD_REFRESH = 64 };
#define MAPPED_PAGE UINT32_C(0x04000000)
static const unsigned lengths[SIZES] = {12, 1020, MAX_BYTES};
#define BOUNDARY_CODE __attribute__((noinline, section(".text.accu64.after_scopes.final.3.tlb_byte_copy")))
#define BOUNDARY_DATA __attribute__((section(".rodata.accu64.after_scopes.final.3.tlb_byte_copy")))
static const unsigned short_lengths[] BOUNDARY_DATA = {1, 2, 4, 8, 11, 12, 13, 16, 24, 27, 28, 29, 32};
enum { SHORT_SIZES = sizeof short_lengths / sizeof *short_lengths };
static const unsigned scale_lengths[] BOUNDARY_DATA = {12, 28, 44, 60, 76, 124, 252, 508, 1020, MAX_BYTES};
static const unsigned scale_delays[] BOUNDARY_DATA = {BEAM_DELAY, SCALE_LATE_DELAY};
enum {
    SCALE_SIZES = sizeof scale_lengths / sizeof *scale_lengths,
    SCALE_DELAYS = sizeof scale_delays / sizeof *scale_delays,
};
static const unsigned crossing_lengths[] BOUNDARY_DATA = {12, 28, 44, 60, 76, MAX_BYTES};
enum {
    CROSSING_SIZES = sizeof crossing_lengths / sizeof *crossing_lengths,
    CROSSING_SHORT = CROSSING_SIZES - 1, CROSSING_GATES = 4,
    CROSSING_PAIR = SCALE_DELAYS * STATES * LAYOUTS,
    CROSSING_FULL_ARMS = CROSSING_SIZES * CROSSING_PAIR,
    CROSSING_SHORT_ARMS = CROSSING_SHORT * CROSSING_PAIR,
    CROSSING_ARMS = CROSSING_FULL_ARMS + (CROSSING_GATES - 1) * CROSSING_SHORT_ARMS,
};
static const unsigned lines[PHASES] = {114, 192};
static const unsigned offsets[LAYOUTS] = {0x1004, 0x404};

/* Keep the original 64 KiB page and D-cache index relationships. */
#define sources_buffer (*(uint8_t (*)[0x1900])(accu_scratch + 0x00000))
#define target (*(uint8_t (*)[0x900])(accu_scratch + 0x10400))
#define victims_buffer (*(uint8_t (*)[0x1900])(accu_scratch + 0x20000))
#define framebuffer (*(uint16_t (*)[320 * 240])(accu_scratch + 0x38000))
_Static_assert(ACCU_SCRATCH_BASE % 0x10000 == 0, "64 KiB TLB source alignment");
_Static_assert(0x38000 + sizeof framebuffer <= ACCU_PROBE_PACKET_OFFSET, "TLB copy fits before RAW");
static volatile uint32_t *const vi = (void *)0xa4400000u, *const ai = (void *)0xa4500000u;
static volatile uint32_t *const dp = (void *)0xa4100000u;
static volatile const uint32_t *const sp = (void *)0xa4040010u, *const mi = (void *)0xa4300008u;
static volatile const uint32_t *const pi = (void *)0xa4600010u, *const si = (void *)0xa4800018u;
struct devices {
    uint32_t sp, dpc, start, end, current, clock, busy, pipe, ai_len, ai_status, pi, si, mi;
};
#include "../../tests/dcache_zero_vi/quiet-vi.inc"

struct beam_edge { uint32_t lo, hi, previous, first; };
struct copy_clock { uint32_t deadline, start, end, sync, source_end, target_end, remaining, last; };
struct row {
    uint32_t sequence, errors;
    struct beam_edge edge;
    uint32_t before_beam, after_beam, after_count;
    struct copy_clock clock;
    uint32_t resident_before[3], resident_after[3], drain_start, drain_end;
    uint32_t source_hash, destination_hash, victim_hash;
};
struct short_row {
    struct row copy;
    uint32_t backing_before_flush[2], backing_after_flush[2];
};
struct short_results {
    uint32_t lengths[SHORT_SIZES];
    struct short_row rows[VISITS][SHORT_SIZES][STATES][VIEWS][LAYOUTS];
};
struct scale_results {
    uint32_t lengths[SCALE_SIZES], delays[SCALE_DELAYS];
    struct short_row rows[VISITS][SCALE_DELAYS][SCALE_SIZES][LAYOUTS];
};
struct crossing_row {
    struct short_row sample;
    uint32_t vertical, ri_before, ri_during, ri_after, gate_open, gate_close, recovery;
};
struct crossing_results {
    uint32_t lengths[CROSSING_SIZES], delays[SCALE_DELAYS];
    struct crossing_row rows[VISITS][CROSSING_ARMS];
};
struct report {
    uint32_t magic, version, ready, errors, tv, memory, complete;
    uint32_t sources, offsets[LAYOUTS], destination, victims, scanout;
    uint32_t lengths[SIZES], lines[PHASES], h_start[VIDEO], vi[VI_REGS], tlb[4];
    struct devices before, after;
    union {
        struct row rows[VISITS][VIDEO][PHASES][LAYOUTS][SIZES][STATES][VIEWS];
        struct short_results boundary;
        struct scale_results scale;
        struct crossing_results crossing;
    };
};
#define storage (*(struct report *)ACCU_SCRATCH(probe_packet))
#define LONG_PACKET_BYTES (offsetof(struct report, rows) + sizeof storage.rows)
#define SHORT_PACKET_BYTES (offsetof(struct report, boundary) + sizeof storage.boundary)
#define SCALE_PACKET_BYTES (offsetof(struct report, scale) + sizeof storage.scale)
#define CROSSING_PACKET_BYTES (offsetof(struct report, crossing) + sizeof storage.crossing)
_Static_assert(sizeof(struct row) == 112 && LONG_PACKET_BYTES == 32512, "Byte copy packet layout");
_Static_assert(sizeof(struct short_row) == 128 && SHORT_PACKET_BYTES <= ACCU_probe_packet_BYTES &&
               SCALE_PACKET_BYTES <= ACCU_probe_packet_BYTES && sizeof(struct crossing_row) == 156 &&
               CROSSING_PACKET_BYTES <= ACCU_probe_packet_BYTES, "Copy observation packet layout");

extern void timed_copy(const uint8_t *, uint8_t *, unsigned, volatile struct copy_clock *);

struct tlb_state { uint64_t hi; uint32_t index, mask, even, odd; };

static struct tlb_state tlb_read(void)
{
    struct tlb_state s;
    __asm__ volatile("dmfc0 %0,$10" : "=r"(s.hi));
    s.index = C0_INDEX();
    s.mask = C0_PAGEMASK();
    s.even = C0_ENTRYLO0();
    s.odd = C0_ENTRYLO1();
    return s;
}

static void tlb_write(struct tlb_state s)
{
    __asm__ volatile("dmtc0 %0,$10; nop; nop; nop" :: "r"(s.hi) : "memory");
    C0_WRITE_INDEX(s.index);
    C0_WRITE_PAGEMASK(s.mask);
    C0_WRITE_ENTRYLO0(s.even);
    C0_WRITE_ENTRYLO1(s.odd);
}

static struct tlb_state saved_tlb, old_slot;
static bool installed;

static void restore(void)
{
    if (installed) {
        tlb_write(old_slot);
        C0_TLBWI();
        installed = false;
    }
    tlb_write(saved_tlb);
    accu_overlap_ai_restore();
    accu_probe_restore_video();
}

static bool map_source(volatile struct report *r, struct tlb_state caller, struct tlb_state *old)
{
    if (C0_WIRED() > TLB_SLOT)
        return false;
    const struct tlb_state map = {
        .hi = MAPPED_PAGE | (caller.hi & 0xff), .index = TLB_SLOT, .mask = PAGE_MASK,
        .even = ((PhysicalAddr(sources_buffer) >> 12) << 6) | (3 << 3) | 2,
    };
    tlb_write(map);
    C0_TLBP();

    if (!(C0_INDEX() & C0_INDEX_PROBE_FAILED))
        return false;
    C0_WRITE_INDEX(TLB_SLOT);
    C0_TLBR();
    *old = tlb_read();
    tlb_write(map);
    C0_TLBWI();
    C0_TLBR();
    const struct tlb_state actual = tlb_read();
    r->tlb[0] = actual.hi;
    r->tlb[1] = actual.mask;
    r->tlb[2] = actual.even;
    r->tlb[3] = actual.odd;
    return true;
}

static bool select_window(unsigned video)
{
    if (!wait_line(522))
        return false;
    vi[9] = video ? VISIBLE : 0;
    fence();
    return wait_line(0) && wait_line(522);
}

static bool anchor(unsigned line, volatile struct beam_edge *edge)
{
    const uint32_t start = TICKS_READ();
    uint32_t lo = start, previous = vi[4];
    do {
        const uint32_t before = TICKS_READ(), current = vi[4];
        if ((previous & 0x3fe) == line - 2 && (current & 0x3fe) == line) {
            *edge = (struct beam_edge){lo, TICKS_READ(), previous, current};
            return true;
        }
        lo = before;
        previous = current;
    } while (TICKS_READ() - start < TICKS_FROM_MS(40));
    return false;
}

static uint8_t pattern(unsigned i)
{
    return i * 73 + (i >> 3) + 0x37;
}

static unsigned resident(const uint8_t *p, unsigned bytes)
{
    unsigned count = 0;
    for (unsigned i = 0; i < bytes; i += LINE_BYTES) {
        const uint8_t *const address = p + i;
        uint32_t value;
        __asm__ volatile("cache 0x05,0(%1); nop; nop; nop; mfc0 %0,$28; nop"
                         : "=r"(value) : "r"(address) : "memory");
        const uint32_t expected = ((PhysicalAddr(address) & 0x1ffff000) >> 4) | 0x80;
        count += (value & 0xffffff80) == expected;
    }
    return count;
}

static void prepare(uint8_t *source, uint8_t *dest, uint8_t *victim, unsigned bytes,
                    unsigned layout, unsigned state)
{
    data_cache_hit_writeback_invalidate(source - 1, MAX_BYTES + 2);
    data_cache_hit_writeback_invalidate(dest - 1, MAX_BYTES + 2);
    data_cache_hit_writeback_invalidate(victim - 1, MAX_BYTES + 2);
    volatile uint8_t *const src_ram = UncachedAddr(source);
    volatile uint8_t *const dst_ram = UncachedAddr(dest);
    volatile uint8_t *const old_ram = UncachedAddr(victim);
    src_ram[-1] = dst_ram[-1] = old_ram[-1] = LEADING;
    src_ram[MAX_BYTES] = dst_ram[MAX_BYTES] = old_ram[MAX_BYTES] = TRAILING;

    for (unsigned i = 0; i < MAX_BYTES; ++i) {
        src_ram[i] = pattern(i);
        dst_ram[i] = UNTOUCHED;
        old_ram[i] = VICTIM_OLD;
    }
    fence();
    if (layout == SEPARATE || state == COLD_SOURCE)
        for (unsigned i = 0; i < bytes; i += LINE_BYTES)
            (void)((volatile uint8_t *)dest)[i];

    if (state == WARM_SOURCE)
        for (unsigned i = 0; i < bytes; i += LINE_BYTES)
            (void)((volatile uint8_t *)source)[i];
    if (state == DIRTY_VICTIM)
        for (unsigned i = 0; i < bytes; i += LINE_BYTES)
            ((volatile uint8_t *)victim)[i] = VICTIM_DIRTY;
    fence();
}

static void readback(const uint8_t *source, uint8_t *dest, const uint8_t *victim,
                     unsigned bytes, unsigned victim_bytes, unsigned state, volatile struct row *row)
{
    row->drain_start = TICKS_READ();
    data_cache_hit_writeback_invalidate(dest, bytes);
    fence();
    row->drain_end = TICKS_READ();

    volatile const uint8_t *const src_ram = UncachedAddr(source);
    volatile const uint8_t *const dst_ram = UncachedAddr(dest);
    volatile const uint8_t *const old_ram = UncachedAddr(victim);
    unsigned errors = (src_ram[-1] != LEADING) + (dst_ram[-1] != LEADING) + (old_ram[-1] != LEADING) +
        (src_ram[MAX_BYTES] != TRAILING) + (dst_ram[MAX_BYTES] != TRAILING) + (old_ram[MAX_BYTES] != TRAILING);
    uint32_t sha = 2166136261u, dha = sha, vha = sha;
    for (unsigned i = 0; i < MAX_BYTES; ++i) {
        const uint8_t s = src_ram[i], d = dst_ram[i], v = old_ram[i];
        const uint8_t expect = pattern(i);

        const bool published = state == DIRTY_VICTIM && i < victim_bytes && !(i % LINE_BYTES);
        errors += (s != expect) + (d != (i < bytes ? expect : UNTOUCHED)) +
                  (v != (published ? VICTIM_DIRTY : VICTIM_OLD));
        sha = (sha ^ s) * 16777619u;
        dha = (dha ^ d) * 16777619u;
        vha = (vha ^ v) * 16777619u;
    }
    row->source_hash = sha;
    row->destination_hash = dha;
    row->victim_hash = vha;

    if (errors)
        row->errors |= BAD_BACKING;
}

static void run_row(volatile struct row *row, unsigned phase, unsigned layout,
                    unsigned bytes, unsigned state, unsigned view, unsigned launch_delay,
                    volatile struct short_row *observed)
{
    const unsigned offset = offsets[layout];
    uint8_t *const source = sources_buffer + offset, *const dest = target + TARGET_OFFSET, *const victim = victims_buffer + offset;
    /* The short sweep can cross a line before reaching a multiple of 16 bytes. */
    const unsigned span = observed ? bytes + TARGET_OFFSET : bytes;
    prepare(source, dest, victim, span, layout, state);
    row->resident_before[0] = resident(source, span);
    row->resident_before[1] = resident(dest, span);
    row->resident_before[2] = resident(victim, span);
    if (!anchor(lines[phase], &row->edge)) {
        row->errors |= BAD_BEAM;
        return;
    }

    row->clock.deadline = row->edge.hi + launch_delay;
    row->before_beam = vi[4];
    const uint8_t *const effective_source = view ? (void *)(uintptr_t)(MAPPED_PAGE + offset) : source;
    timed_copy(effective_source, dest, bytes, &row->clock);
    row->after_beam = vi[4];
    row->after_count = TICKS_READ();
    row->resident_after[0] = resident(source, span);
    row->resident_after[1] = resident(dest, span);
    row->resident_after[2] = resident(victim, span);

    volatile const uint32_t *const backing = UncachedAddr(dest);
    const unsigned last_word = (bytes - 1) / sizeof(uint32_t);
    if (observed) {
        observed->backing_before_flush[0] = backing[0];
        observed->backing_before_flush[1] = backing[last_word];
    }
    readback(source, dest, victim, bytes, span, state, row);
    if (observed) {
        observed->backing_after_flush[0] = backing[0];
        observed->backing_after_flush[1] = backing[last_word];
    }
}

static uint32_t expected_word(unsigned first_byte, unsigned published)
{
    uint32_t word = 0;
    for (unsigned i = first_byte; i < first_byte + sizeof word; ++i)
        word = (word << 8) | (i < published ? pattern(i) : UNTOUCHED);
    return word;
}

static void score_observed_row(volatile struct short_row *sample, unsigned bytes,
                               unsigned layout, unsigned state, uint32_t source, bool short_body)
{
    volatile struct row *const row = &sample->copy;
    const unsigned tag_count = (TARGET_OFFSET + bytes + LINE_BYTES - 1) / LINE_BYTES;
    const struct copy_clock clock = row->clock;
    if (row->resident_before[0] != (state == WARM_SOURCE ? tag_count : 0) ||
        row->resident_before[1] != (layout == SEPARATE || state == COLD_SOURCE ? tag_count : 0) ||
        row->resident_before[2] != (state == DIRTY_VICTIM ? tag_count : 0) ||
        row->resident_after[0] != (layout == SEPARATE ? tag_count : 0) ||
        row->resident_after[1] != tag_count || row->resident_after[2] ||
        clock.source_end != source + bytes || clock.target_end != (uintptr_t)(target + TARGET_OFFSET) + bytes ||
        clock.remaining || clock.last != pattern(bytes - 1))
        row->errors |= BAD_TAGS;
    /* Every subsequent LBU evicts the previous byte's dirty destination
       line in the shared-index arm. Its final store stays resident. */
    const unsigned before_flush = layout == SHARED_INDEX ? bytes - 1 : 0;
    const unsigned last_word = (bytes - 1) & ~3u;
    if (sample->backing_before_flush[0] != expected_word(0, before_flush) ||
        sample->backing_before_flush[1] != expected_word(last_word, before_flush) ||
        sample->backing_after_flush[0] != expected_word(0, bytes) ||
        sample->backing_after_flush[1] != expected_word(last_word, bytes))
        row->errors |= BAD_BACKING;
    if ((row->edge.previous & 0x3fe) != lines[0] - 2 ||
        (row->edge.first & 0x3fe) != lines[0] ||
        (row->before_beam & 0x3fe) != lines[0] ||
        (short_body && (row->after_beam & 0x3fe) != lines[0]) ||
        row->edge.hi - row->edge.lo - 1 >= 255 || clock.start - clock.deadline > 64 ||
        clock.end - clock.start - 1 >= (short_body ? 4095u : 499999u) ||
        (int32_t)(clock.sync - clock.end) < 0 || (int32_t)(row->after_count - clock.sync) < 0 ||
        (int32_t)(row->drain_start - row->after_count) < 0 || (int32_t)(row->drain_end - row->drain_start) < 0)
        row->errors |= BAD_INTERVAL;
}

static int32_t paired_copy_count(volatile const struct short_row pair[LAYOUTS],
                                uint32_t *lo, uint32_t *hi)
{
    for (unsigned l = 0; l < LAYOUTS; ++l) {
        volatile const struct row *const r = &pair[l].copy;
        const uint32_t first = r->clock.start - r->edge.hi;
        const uint32_t last = r->clock.start - r->edge.lo;
        if (*lo < first)
            *lo = first;

        if (*hi > last)
            *hi = last;
    }
    const int32_t alias = pair[SHARED_INDEX].copy.clock.end - pair[SHARED_INDEX].copy.clock.start;
    const int32_t control = pair[SEPARATE].copy.clock.end - pair[SEPARATE].copy.clock.start;
    return alias - control;
}

static bool score_short_timing(volatile struct report *out)
{
    volatile const struct short_results *const r = &out->boundary;
    enum { FIRST_END = 5, SECOND_END = 10 };
    static const uint8_t boundaries[] BOUNDARY_DATA = {FIRST_END, SECOND_END};
    for (unsigned visit = 0; visit < VISITS; ++visit)
        for (unsigned state = 0; state < STATES; ++state)
            for (unsigned view = 0; view < VIEWS; ++view) {
                for (unsigned size = 0; size < SHORT_SIZES; ++size) {
                    uint32_t lo = 0, hi = UINT32_MAX;
                    const int32_t delta = paired_copy_count(r->rows[visit][size][state][view], &lo, &hi);
                    if (lo > hi) {
                        out->errors |= BAD_BEAM;
                        return false;
                    }
                    if ((!accu_timing_at_least(delta, (0) + 1)))
                        return false;
                }
                for (unsigned b = 0; b < sizeof boundaries; ++b) {
                    const unsigned n = boundaries[b];
                    uint32_t lo = 0, hi = UINT32_MAX;
                    const int32_t before = paired_copy_count(r->rows[visit][n - 1][state][view], &lo, &hi);
                    const int32_t at = paired_copy_count(r->rows[visit][n][state][view], &lo, &hi);
                    const int32_t after = paired_copy_count(r->rows[visit][n + 1][state][view], &lo, &hi);
                    /* Compare the signed cost of another byte in the same
                       line with the step that touches a new line. */
                    if (lo > hi) {
                        out->errors |= BAD_BEAM;
                        return false;
                    }
                    if ((!accu_timing_at_least(after, (at) + 1) || !accu_timing_at_most(after - at, (at - before) - 1)))
                        return false;
                }
            }
    return true;
}

static bool prepare_closed_copy(volatile struct report *r)
{
    if (!select_window(0)) {
        r->errors = BAD_BEAM;
        return false;
    }
    r->h_start[0] = vi[9];
    if (r->h_start[0]) {
        r->errors = BAD_SETUP;
        return false;
    }
    return true;
}

static BOUNDARY_CODE void run_short(volatile struct report *r)
{
    volatile struct short_results *const result = &r->boundary;
    if (!prepare_closed_copy(r))
        return;
    for (unsigned size = 0; size < SHORT_SIZES; ++size)
        result->lengths[size] = short_lengths[size];
    const unsigned cells = SHORT_SIZES * STATES * VIEWS * LAYOUTS;
    for (unsigned visit = 0; visit < VISITS; ++visit)
        for (unsigned i = 0; i < cells; ++i) {
            unsigned axis = visit ? cells - i - 1 : i;
            const unsigned layout = axis % LAYOUTS;
            axis /= LAYOUTS;
            const unsigned view = axis % VIEWS;
            axis /= VIEWS;
            const unsigned state = axis % STATES, size = axis / STATES;
            const unsigned bytes = short_lengths[size];
            volatile struct short_row *const row = &result->rows[visit][size][state][view][layout];
            row->copy.sequence = ++r->complete;
            run_row(&row->copy, 0, layout, bytes, state, view, BEAM_DELAY, row);
            const uint32_t source = (view ? MAPPED_PAGE : (uintptr_t)sources_buffer) + offsets[layout];
            if (!(row->copy.errors & BAD_BEAM))
                score_observed_row(row, bytes, layout, state, source, true);
            r->errors |= row->copy.errors;
        }

    if ((!r->errors && !score_short_timing(r)))
        r->errors |= BAD_TIMING;
}

/* The short copy includes the cost of entering and leaving the loop. Compare
 * different lengths to expose the extra cost paid per byte. */
static bool score_scale_timing(volatile struct report *out)
{
    volatile const struct scale_results *const r = &out->scale;
    for (unsigned visit = 0; visit < VISITS; ++visit)
        for (unsigned age = 0; age < SCALE_DELAYS; ++age) {
            uint32_t lo = 0, hi = UINT32_MAX;
            int32_t signed_count[SCALE_SIZES];
            for (unsigned size = 0; size < SCALE_SIZES; ++size) {
                signed_count[size] = paired_copy_count(r->rows[visit][age][size], &lo, &hi);
                if (!accu_timing_at_least(signed_count[size], ((size ? signed_count[size - 1] : 0)) + 1))
                    return false;
            }
            const int32_t early_per_line = signed_count[1] - signed_count[0];
            const int32_t late = signed_count[SCALE_SIZES - 1] - signed_count[SCALE_SIZES - 2];
            const unsigned late_lines = (scale_lengths[SCALE_SIZES - 1] - scale_lengths[SCALE_SIZES - 2]) / LINE_BYTES;
            /* The sustained warm same-index cost grows faster than its
               first full-line increment at the same measured opening. */
            if (lo > hi) {
                out->errors |= BAD_BEAM;
                return false;
            }
            if ((!accu_timing_at_least(late, (early_per_line * (int32_t)late_lines) + 1)))
                return false;
        }
    return true;
}

static BOUNDARY_CODE void run_scale(volatile struct report *r)
{
    volatile struct scale_results *const result = &r->scale;
    if (!prepare_closed_copy(r))
        return;
    for (unsigned size = 0; size < SCALE_SIZES; ++size)
        result->lengths[size] = scale_lengths[size];
    for (unsigned age = 0; age < SCALE_DELAYS; ++age)
        result->delays[age] = scale_delays[age];

    const unsigned cells = SCALE_DELAYS * SCALE_SIZES * LAYOUTS;
    for (unsigned visit = 0; visit < VISITS; ++visit)
        for (unsigned i = 0; i < cells; ++i) {
            const unsigned axis = visit ? cells - i - 1 : i;
            const unsigned layout = axis % LAYOUTS;
            const unsigned size = axis / LAYOUTS % SCALE_SIZES;
            const unsigned age = axis / (LAYOUTS * SCALE_SIZES);
            const unsigned bytes = scale_lengths[size];
            volatile struct short_row *const row = &result->rows[visit][age][size][layout];
            row->copy.sequence = ++r->complete;
            run_row(&row->copy, 0, layout, bytes, WARM_SOURCE, 0, scale_delays[age], row);
            if (!(row->copy.errors & BAD_BEAM))
                score_observed_row(row, bytes, layout, WARM_SOURCE,
                                   (uintptr_t)sources_buffer + offsets[layout], false);
            r->errors |= row->copy.errors;
        }

    if ((!r->errors && !score_scale_timing(r)))
        r->errors |= BAD_TIMING;
}

#include "tlb_byte_copy_crossing.inc"

void accu_tlb_byte_copy_cases(volatile struct report *r)
{
    if (r->version == COPY_CROSSING) {
        run_crossing(r);
        return;
    }
    if (r->version == COPY_SCALE) {
        run_scale(r);
        return;
    }

    if (r->version == COPY_BOUNDARIES) {
        run_short(r);
        return;
    }
    const unsigned cells = PHASES * LAYOUTS * SIZES * STATES * VIEWS;
    for (unsigned visit = 0; visit < VISITS && !r->errors; ++visit)
        for (unsigned v = 0; v < VIDEO && !r->errors; ++v) {
            const unsigned video = v ^ visit;
            if (!select_window(video)) {
                r->errors = BAD_BEAM;
                return;
            }
            r->h_start[video] = vi[9];
            for (unsigned i = 0; i < cells && !r->errors; ++i) {
                unsigned axis = visit ? cells - i - 1 : i;
                const unsigned view = axis % VIEWS;
                axis /= VIEWS;
                const unsigned state = axis % STATES;
                axis /= STATES;
                const unsigned size = axis % SIZES;
                axis /= SIZES;
                const unsigned layout = axis % LAYOUTS, phase = axis / LAYOUTS;
                volatile struct row *const row = &r->rows[visit][video][phase][layout][size][state][view];
                row->sequence = ++r->complete;
                run_row(row, phase, layout, lengths[size], state, view, BEAM_DELAY, NULL);
                r->errors |= row->errors;
            }
        }
}

void accu_tlb_byte_copy_sweep(volatile struct report *);

static void test(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (get_memory_size() != 0x800000u) {
        accu_skip(result, ACCU_SKIP_EXPANSION);
        return;
    }

    if (!accu_probe_claim_ai_video(result))
        return;
    const unsigned profile = accu_test_argument();
    const unsigned version = profile == ACCU_TLB_BYTE_COPY_CROSSING ? COPY_CROSSING :
        profile == ACCU_TLB_BYTE_COPY_SCALE ? COPY_SCALE :
        profile == ACCU_TLB_BYTE_COPY_BOUNDARIES ? COPY_BOUNDARIES : COPY_LONG;
    const size_t packet_bytes = version == COPY_CROSSING ? CROSSING_PACKET_BYTES :
        version == COPY_SCALE ? SCALE_PACKET_BYTES :
        version == COPY_BOUNDARIES ? SHORT_PACKET_BYTES : LONG_PACKET_BYTES;

    memset(&storage, 0, packet_bytes);
    data_cache_hit_writeback_invalidate(&storage, packet_bytes);
    volatile struct report *const r = UncachedAddr(&storage);
    r->magic = COPY_MAGIC + version;
    r->version = version;
    r->tv = get_tv_type();
    r->memory = get_memory_size();
    r->sources = PhysicalAddr(sources_buffer);
    r->destination = PhysicalAddr(target + TARGET_OFFSET);
    r->victims = PhysicalAddr(victims_buffer);
    r->scanout = PhysicalAddr(framebuffer);

    for (unsigned i = 0; i < LAYOUTS; ++i)
        r->offsets[i] = offsets[i];
    for (unsigned i = 0; i < SIZES; ++i)
        r->lengths[i] = lengths[i];
    for (unsigned i = 0; i < PHASES; ++i)
        r->lines[i] = lines[i];

    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    saved_tlb = tlb_read();
    accu_on_cleanup(restore);
    if (!drain_empty_ai() || !configure_vi(r->vi)) {
        r->errors = BAD_SETUP;
    } else {
        sample_devices(&r->before);
        if (quiet(&r->before))
            installed = map_source(r, saved_tlb, &old_slot);

        if (installed) {
            volatile uint16_t *const scan = UncachedAddr(framebuffer);
            for (unsigned i = 0; i < 320 * 240; ++i)
                scan[i] = (i / 320 & 32) ? 0x4211 : 0x7bdf;
            fence();
            accu_tlb_byte_copy_sweep(r);
        } else {
            r->errors = BAD_SETUP;
        }
        sample_devices(&r->after);

        if (!quiet(&r->after))
            r->errors |= BAD_SETUP;
    }
    r->ready = 1;
    fence();
    accu_probe_capture(ACCU_TLB_BYTE_COPY, &storage, packet_bytes);
    accu_exact_scored(result, r->errors, BAD_TIMING);
}

static const struct accu_parameter_range ranges_1450[] = {
    {0x4, 0x4, 4, "Scope"},
    {0x8, 0x8, 4, "Scope"},
    {0x10, 0x10, 4, "Scope"},
};

static const struct accu_parameters parameters_1450 = {
    .ranges = ranges_1450,
    .range_count = 3
};

const struct accu_test_meta accu_meta_1450 = {
    .parameters = &parameters_1450
};

ACCU_TEST_TABLE(accu_tlb_byte_copy_tests) = {
    ACCU_ON_DEMAND(ACCU_TLB_BYTE_COPY, "cpu.tlb-byte-copy", test, .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_1450),
    {0},
};
