#include "device_overlap.h"
#include "fault.h"
#include "probe_capture.h"
#include "probe_devices.h"
#include "rdram_fixtures.h"

#include <libdragon.h>

enum {
    VISITS = 2, VIDEO = 2, PHASES = 2, LAYOUTS = 2, SIZES = 3, STATES = 3, VIEWS = 2,
    VI_REGS = 14, VI_CONTROL = 0x13016, VISIBLE = 0x006c02ec, TLB_SLOT = 31,
    BEAM_DELAY = 512, PAGE_MASK = 0x1e000, LINE_BYTES = 16, MAX_BYTES = 2044,
    TARGET_OFFSET = 4, UNTOUCHED = 0xeb, VICTIM_OLD = 0x54, VICTIM_DIRTY = 0x96,
    LEADING = 0x39, TRAILING = 0xd2,
};
enum { SEPARATE, SHARED_INDEX };
enum { WARM_SOURCE, COLD_SOURCE, DIRTY_VICTIM };
#define MAPPED_PAGE UINT32_C(0x04000000)
static const unsigned lengths[SIZES] = {12, 1020, MAX_BYTES};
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
#include "../tests/dcache_zero_vi/quiet-vi.inc"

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
struct report {
    uint32_t magic, version, ready, errors, tv, memory, complete;
    uint32_t sources, offsets[LAYOUTS], destination, victims, scanout;
    uint32_t lengths[SIZES], lines[PHASES], h_start[VIDEO], vi[VI_REGS], tlb[4];
    struct devices before, after;
    struct row rows[VISITS][VIDEO][PHASES][LAYOUTS][SIZES][STATES][VIEWS];
};
#define storage (*(struct report *)ACCU_SCRATCH(probe_packet))
_Static_assert(sizeof(struct row) == 112 && sizeof storage == 32512, "Byte copy packet layout");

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
                     unsigned bytes, unsigned state, volatile struct row *row)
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
        const bool published = state == DIRTY_VICTIM && i < bytes && !(i % LINE_BYTES);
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
        row->errors |= 4;
}

static void run_row(volatile struct row *row, unsigned phase, unsigned layout,
                    unsigned bytes, unsigned state, unsigned view)
{
    const unsigned offset = offsets[layout];
    uint8_t *const source = sources_buffer + offset, *const dest = target + TARGET_OFFSET, *const victim = victims_buffer + offset;
    prepare(source, dest, victim, bytes, layout, state);
    row->resident_before[0] = resident(source, bytes);
    row->resident_before[1] = resident(dest, bytes);
    row->resident_before[2] = resident(victim, bytes);
    if (!anchor(lines[phase], &row->edge)) {
        row->errors |= 2;
        return;
    }

    row->clock.deadline = row->edge.hi + BEAM_DELAY;
    row->before_beam = vi[4];
    const uint8_t *const effective_source = view ? (void *)(uintptr_t)(MAPPED_PAGE + offset) : source;
    timed_copy(effective_source, dest, bytes, &row->clock);
    row->after_beam = vi[4];
    row->after_count = TICKS_READ();
    row->resident_after[0] = resident(source, bytes);
    row->resident_after[1] = resident(dest, bytes);
    row->resident_after[2] = resident(victim, bytes);
    readback(source, dest, victim, bytes, state, row);
}

void accu_tlb_byte_copy_cases(volatile struct report *r)
{
    const unsigned cells = PHASES * LAYOUTS * SIZES * STATES * VIEWS;
    for (unsigned visit = 0; visit < VISITS && !r->errors; ++visit)
        for (unsigned v = 0; v < VIDEO && !r->errors; ++v) {
            const unsigned video = v ^ visit;
            if (!select_window(video)) {
                r->errors = 2;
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
                run_row(row, phase, layout, lengths[size], state, view);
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
    memset(&storage, 0, sizeof storage);
    data_cache_hit_writeback_invalidate(&storage, sizeof storage);
    volatile struct report *const r = UncachedAddr(&storage);
    r->magic = 0x54424331;
    r->version = 1;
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
        r->errors = 1;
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
            r->errors = 1;
        }
        sample_devices(&r->after);
        if (!quiet(&r->after))
            r->errors |= 1;
    }
    r->ready = 1;
    fence();
    accu_probe_capture(ACCU_TLB_BYTE_COPY, &storage, sizeof storage);
    accu_exact(result, r->errors, 0);
}

ACCU_TEST_TABLE(accu_tlb_byte_copy_tests) = {
    ACCU_ON_DEMAND(ACCU_TLB_BYTE_COPY, "cpu.tlb-byte-copy", test),
    {0},
};
