#include "probe_devices.h"
#include "probe_capture.h"
#include "rdram_fixtures.h"
#ifndef ACCU64_INDEX_ROWS
#include "memory/memory_map.h"
#endif

#include <rdk.h>
#include <stdint.h>
#include <stddef.h>

#include "../../tests/dcache_index_order/layout.h"

enum {
    MAGIC = 0x44494f31, VIDEO_MODES = 3, PHASES = 3, LAYOUTS = 4, POPULATIONS = 3,
    VISITS = 2, VARIANTS = 2, GUARDS = 4, VI_REGS = 14,
    VI_CONTROL = 0x13016, H_VISIBLE = 0x006c02ec,
    BAD_VIDEO = 1, BAD_DEVICE = 2, BAD_PHASE = 4, BAD_DATA = 8,
};
enum { OFF, BLANK, VISIBLE };
enum { LEADING, TRAILING, SPACED, SPLIT };
enum { SYNC, BACKING, DISTINCT };
enum { AI_LEN = 1, AI_CONTROL, AI_STATUS, AI_RATE };
#define GUARD UINT32_C(0x8f61124d)
#ifdef ACCU64_INDEX_ROWS
enum { VERSION = 2, PLAN_COUNT = 5, HIGH_BANK = 0x0e0000, REPORT_BYTES = 26020 };
enum { SAME_ROW = 2, SAME_BANK, OTHER_BANK, ROW_NEIGHBOR = INDICES - 1 - 128 };
#else
enum { VERSION = 1, PLAN_COUNT = LAYOUTS * POPULATIONS * 3, HIGH_BANK = 0x3e0000,
       REPORT_BYTES = 186724 };
enum { ORDERS = 3 };
#endif

static volatile uint32_t *const vi = (void *)0xa4400000, *const ai = (void *)0xa4500000;
static volatile const uint32_t *const sp = (void *)0xa4040010, *const dp = (void *)0xa410000c;
static volatile const uint32_t *const si = (void *)0xa4800018, *const pi = (void *)0xa4600010;
#ifdef ACCU64_INDEX_ROWS
/* Move launch in the opposite direction to the cached dwell. */
static const unsigned ages[PHASES] = {0, 64, 1024};
static const unsigned offsets[PHASES] = {1280, 1216, 256};
static const unsigned lines[PHASES] = {192, 192, 192};
#else
static const unsigned counts[POPULATIONS] = {1, 2, 16};
static const unsigned offsets[PHASES] = {256, 768, 1216};
static const unsigned lines[PHASES] = {192, 192, 416};
#endif

struct bank {
    uint32_t padding[CACHE_BYTES / 4 - GUARDS], before[GUARDS];
    uint32_t line[INDICES][4], after[GUARDS], distinct;
};
enum { LOW_BANK = 0x1e0000 };
#define bank_low (*(struct bank *)(uintptr_t)(0x80000000u | (LOW_BANK - CACHE_BYTES)))
#define bank_high (*(struct bank *)(uintptr_t)(0x80000000u | (HIGH_BANK - CACHE_BYTES)))
#define screen (*(uint16_t (*)[320 * 240])accu_scratch)
_Static_assert(offsetof(struct bank, line) == CACHE_BYTES, "Cache index alignment");
_Static_assert(LOW_BANK - CACHE_BYTES >= (ACCU_SCRATCH_BASE & 0x1fffffffu) + sizeof screen &&
               LOW_BANK - CACHE_BYTES + sizeof(struct bank) <
                   (ACCU_SCRATCH_BASE & 0x1fffffffu) + ACCU_PROBE_PACKET_OFFSET,
               "Local bank fits between scanout and RAW");
#ifdef ACCU64_INDEX_ROWS
_Static_assert(HIGH_BANK - CACHE_BYTES >= (ACCU_ORIGINAL_OPAQUE_BASE & 0x1fffffffu) &&
               HIGH_BANK - CACHE_BYTES + sizeof(struct bank) <=
                   (ACCU_ORIGINAL_OPAQUE_BASE & 0x1fffffffu) + ACCU_ORIGINAL_OPAQUE_BYTES,
               "Row comparison aliases the on-demand opaque arena");
#else
_Static_assert(HIGH_BANK - CACHE_BYTES >= ACCU_EXPANSION_FIXTURE_BASE &&
               HIGH_BANK - CACHE_BYTES + sizeof(struct bank) <= ACCU_BASE_RAM_BYTES - 0x10000,
               "Remote bank fits beyond the heap and below the base-RAM stack");
#endif
static uint32_t plan[INDICES];

struct trace {
    uint32_t edge_lo, edge_hi, previous_line, current_line;
    uint32_t issue_start, issue_end, order_start, order_end, final_sync, read_value;
    uint32_t pre_cache_errors, pre_back_errors, writeback_errors, invalid_errors;
};
struct config {
    uint32_t base, read;
    unsigned delay;
    int line;
#ifdef ACCU64_INDEX_ROWS
    unsigned age;
#endif
};
static _Alignas(16) struct config config;
_Static_assert(sizeof(struct trace) == TRACE_BYTES, "Assembly trace size");
_Static_assert(offsetof(struct trace, final_sync) == AT_FINAL_SYNC &&
               offsetof(struct config, line) == CONF_LINE, "Assembly layout");

struct devices { uint32_t sp, dp, ai_len, ai_status, pi, si, control, horizontal; };
struct trial {
    struct trace trace;
    struct devices before, after;
    uint32_t sequence, failed, dirty, guard_errors, read_address, expected_read;
};
struct dcache_index_order_report {
    uint32_t magic, version, ready, failed, tv, complete, stride, low, high, distinct, screen_bus;
    uint32_t vi[VI_REGS];
    struct trial trials[VISITS][VIDEO_MODES][PHASES][PLAN_COUNT][VARIANTS];
};
#define report (*(struct dcache_index_order_report *)ACCU_SCRATCH(probe_packet))
_Static_assert(sizeof report <= ACCU_probe_packet_BYTES, "Probe packet scratch capacity");
_Static_assert(sizeof(struct trial) == 144 && sizeof report == REPORT_BYTES, "USB report layout");

extern unsigned index_order_work(volatile uint32_t *, volatile struct trace *,
                                 volatile struct config *);
#ifndef ACCU64_INDEX_ROWS
extern unsigned accu_dcache_index_order_phase_work(volatile uint32_t *, volatile struct trace *,
                                                   volatile struct config *, unsigned);
#endif

static void sync_bus(void)
{
    __asm__ volatile("sync" ::: "memory");
}

static bool wait_line(unsigned line)
{
    const uint32_t start = TICKS_READ();
    do {
        if ((vi[4] & 0x3fe) == line)
            return true;
    } while (TICKS_READ() - start < TICKS_FROM_MS(40));
    return false;
}

static bool drain_empty_ai(void)
{
    if (ai[AI_LEN] || (ai[AI_STATUS] & 0x80000000u))
        return false;
    ai[AI_RATE] = 1520;
    ai[AI_CONTROL] = 1;
    const uint32_t start = TICKS_READ();
    uint32_t idle = start;
    do {
        const uint32_t status = ai[AI_STATUS], len = ai[AI_LEN], now = TICKS_READ();

        if ((status & 0xc0000000u) || len)
            idle = now;
        else if (now - idle >= TICKS_FROM_MS(1)) {
            ai[AI_CONTROL] = 0;
            ai[AI_STATUS] = 0;
            return true;
        }
    } while (TICKS_READ() - start < TICKS_FROM_MS(10));
    ai[AI_CONTROL] = 0;
    return false;
}

static bool configure_video(volatile uint32_t *trace, unsigned mode)
{
    if ((vi[0] & 3) && vi[9] && !wait_line(522))
        return false;
    vi[0] = 0;
    const uint32_t defaults[VI_REGS] = {
        VI_CONTROL, PhysicalAddr(screen), 320, 1023, 0, 0x03e52239,
        525, 3093, 0x0c150c15, 0, 0x03ff0000, 0x000e0204, 512, 1024,
    };

    for (unsigned i = 1; i < VI_REGS; ++i)
        if (i != 4)
            vi[i] = defaults[i];
    if (mode != OFF) {
        vi[0] = VI_CONTROL;
        sync_bus();
        if (!wait_line(0) || !wait_line(522))
            return false;
        vi[9] = mode == VISIBLE ? H_VISIBLE : 0;
        vi[10] = 0x002501ff;
        sync_bus();

        if (!wait_line(0) || !wait_line(522))
            return false;
        for (unsigned i = 0; i < VI_REGS; ++i)
            trace[i] = vi[i];
    }
    return true;
}

static struct devices devices(void)
{
    return (struct devices){*sp, *dp, ai[AI_LEN], ai[AI_STATUS], *pi, *si, vi[0], vi[9]};
}

static bool quiet(struct devices d, unsigned video)
{
    return (d.sp & 0xd) == 1 && !(d.dp & 0x742) && !d.ai_len &&
           !(d.ai_status & 0xc0000000u) && !((d.pi | d.si) & 3) &&
           d.control == (video == OFF ? 0 : VI_CONTROL) && d.horizontal == (video == VISIBLE ? H_VISIBLE : 0);
}

static unsigned index_of(unsigned layout, unsigned count, unsigned rank)
{
    if (layout == TRAILING)
        return INDICES - count + rank;
    if (layout == SPACED)
        return rank * (INDICES / count);
    return rank;
}

static uint32_t neighbor(unsigned bank, unsigned index, unsigned word)
{
    return 0x1c38e502u ^ (bank << 28) ^ (index << 5) ^ word;
}

static void seed_bank(volatile struct bank *b, unsigned bank)
{
    for (unsigned i = 0; i < INDICES; ++i) {
        b->line[i][0] = INITIAL_WORD;
        for (unsigned word = 1; word < 4; ++word)
            b->line[i][word] = neighbor(bank, i, word);
    }
    for (unsigned i = 0; i < GUARDS; ++i) {
        b->before[i] = GUARD ^ i;
        b->after[i] = GUARD ^ (8 + i);
    }
    b->distinct = OTHER_WORD;
}

/* Check which lines reached memory after the indexed operations. Timing alone
 * cannot distinguish writing the intended slots from writing the same number of
 * neighbors. */
static unsigned verify_bank(volatile const struct bank *b, unsigned bank, unsigned layout, unsigned count)
{
    unsigned errors = b->distinct != OTHER_WORD;
    for (unsigned i = 0; i < GUARDS; ++i) {
        errors += b->before[i] != (GUARD ^ i);
        errors += b->after[i] != (GUARD ^ (8 + i));
    }
    for (unsigned i = 0; i < INDICES; ++i) {
        const bool high = layout == SPLIT && i < count && (i & 1);
        errors += b->line[i][0] != (high == bank ? REFILL_TAG ^ i : INITIAL_WORD);

        for (unsigned word = 1; word < 4; ++word)
            errors += b->line[i][word] != neighbor(bank, i, word);
    }
    return errors;
}

static unsigned measure(volatile struct trial *r, unsigned video, unsigned phase,
                        unsigned layout, unsigned count, unsigned order, bool dirty, int shift)
{
    /* Clear the previous visit's cached refill lines before injecting new backing data. */
    data_cache_hit_writeback_invalidate(bank_low.line, CACHE_BYTES);
    data_cache_hit_writeback_invalidate(bank_high.line, CACHE_BYTES);
    volatile struct bank *const low = UncachedAddr(&bank_low), *const high = UncachedAddr(&bank_high);
    seed_bank(low, 0);
    seed_bank(high, 1);
    volatile uint32_t *const p = UncachedAddr(plan);
    for (unsigned i = 0; i < INDICES; ++i) {
        const bool upper = layout == SPLIT && i < count && (i & 1);
        p[i] = (uintptr_t)(upper ? bank_high.line[i] : bank_low.line[i]);
    }

    if (dirty)
        for (unsigned n = 0; n < count; ++n)
            p[index_of(layout, count, n)] |= 1;
    const unsigned last = index_of(layout, count, count - 1);
    const uint32_t backing = (p[last] & ~1u) | 0x20000000;
    volatile struct config *const c = UncachedAddr(&config);
#ifdef ACCU64_INDEX_ROWS
    (void)shift;
    *c = (struct config){.base = (uintptr_t)bank_low.line, .delay = offsets[phase],
                         .line = video == OFF ? -1 : lines[phase]};
    c->age = ages[phase];

    if (order == BACKING)
        c->read = backing;
    r->expected_read = order == BACKING ? (dirty ? DIRTY_TAG : BACKING_TAG) ^ last : 0;
    if (order >= SAME_ROW) {
        const unsigned index = order == SAME_BANK ? ROW_NEIGHBOR : last;
        const bool alternate = order == OTHER_BANK;
        c->read = (uintptr_t)&(alternate ? high : low)->line[index][2];
        r->expected_read = neighbor(alternate, index, 2);
    }
    r->dirty = dirty ? count : 0;
    r->read_address = c->read;
#else
    *c = (struct config){(uintptr_t)bank_low.line, 0, offsets[phase], video == OFF ? -1 : lines[phase]};

    if (shift >= 0)
        c->delay -= INDEX_ORDER_PHASE_RESERVE;
    if (order == BACKING)
        c->read = backing;
    else if (order == DISTINCT)
        c->read = (uintptr_t)&high->distinct;
    r->dirty = dirty ? count : 0;
    r->read_address = c->read;
    r->expected_read = order == SYNC ? 0 : (order == DISTINCT ? OTHER_WORD :
                                           (dirty ? DIRTY_TAG : BACKING_TAG) ^ last);
#endif
    sync_bus();
    r->before = devices();

    if (!quiet(r->before, video))
        return BAD_DEVICE;
    const unsigned error =
#ifndef ACCU64_INDEX_ROWS
        shift >= 0 ? accu_dcache_index_order_phase_work(p, &r->trace, c, shift) :
#endif
        index_order_work(p, &r->trace, c);
    if (error)
        return BAD_PHASE;
    r->after = devices();
    r->guard_errors = verify_bank(low, 0, layout, count) + verify_bank(high, 1, layout, count);
    return (!quiet(r->after, video) ? BAD_DEVICE : 0) |
        ((r->trace.pre_cache_errors || r->trace.pre_back_errors || r->trace.writeback_errors ||
          r->trace.invalid_errors || r->guard_errors) ? BAD_DATA : 0);
}

#ifndef ACCU64_INDEX_ROWS
#include "dcache_index_pair.inc"
#include "dcache_index_rsp.inc"
#include "dcache_index_rsp_cuts.inc"
#include "dcache_index_order_phase.inc"
#endif

static void test(struct accu_result *result)
{
#ifndef ACCU64_INDEX_ROWS
    if (accu_index_writeback_rsp) {
        test_index_rsp(result);
        return;
    }
    if (accu_index_writeback_paired) {
        test_index_pair(result);
        return;
    }

    if (accu_test_argument() == ACCU_INDEX_ORDER_PHASE) {
        test_index_order_phase(result);
        return;
    }
    if (accu_test_argument() == ACCU_INDEX_RSP_CUTS) {
        test_index_rsp_cuts(result);
        return;
    }
#endif
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }

    if (!accu_probe_claim_ai_video(result))
        return;
    memset(&report, 0, sizeof report);
    data_cache_hit_writeback_invalidate(&report, sizeof report);
    volatile typeof(report) *const r = UncachedAddr(&report);
    r->magic = MAGIC;
    r->version = VERSION;
    r->tv = get_tv_type();
    r->stride = sizeof(struct trial);
    r->low = PhysicalAddr(bank_low.line);
    r->high = PhysicalAddr(bank_high.line);
    r->distinct = PhysicalAddr(&bank_high.distinct);
    r->screen_bus = PhysicalAddr(screen);

    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    if (r->tv != TV_NTSC || r->low != LOW_BANK || r->high != HIGH_BANK || !drain_empty_ai()) {
        r->failed = BAD_DEVICE;
    } else {
        volatile uint16_t *const scan = UncachedAddr(screen);
        for (unsigned i = 0; i < 320 * 240; ++i)
            scan[i] = i / 320 & 8 ? 0x2a53 : 0xf52b;
        sync_bus();
        unsigned sequence = 0;

        for (unsigned visit = 0; visit < VISITS && !r->failed; ++visit)
            for (unsigned v = 0; v < VIDEO_MODES && !r->failed; ++v) {
                const unsigned video = visit & 1 ? VIDEO_MODES - 1 - v : v;
                if (!configure_video(r->vi, video)) {
                    r->failed = BAD_VIDEO;
                    break;
                }
                for (unsigned phase = 0; phase < PHASES && !r->failed; ++phase)
                    for (unsigned slot = 0; slot < PLAN_COUNT && !r->failed; ++slot) {
                        const unsigned cell = visit & 1 ? PLAN_COUNT - 1 - slot : slot;
#ifdef ACCU64_INDEX_ROWS
                        const unsigned layout = TRAILING, order = cell, count = 1;
#else
                        const unsigned layout = cell / (POPULATIONS * ORDERS);
                        const unsigned order = cell % ORDERS;
                        const unsigned count = counts[cell / ORDERS % POPULATIONS];
#endif
                        for (unsigned a = 0; a < VARIANTS; ++a) {
                            const bool dirty = (a ^ (visit & 1));
                            volatile struct trial *const t = &r->trials[visit][video][phase][cell][dirty];
                            t->sequence = ++sequence;
                            t->failed = measure(t, video, phase, layout, count, order, dirty, -1);
                            r->failed |= t->failed;
                            r->complete += !t->failed;
                        }
                    }
            }
    }
    vi[9] = 0;
    vi[0] = 0;
    r->ready = 1;
    sync_bus();

    accu_probe_capture(PROBE_ID, &report, sizeof report);
    accu_exact(result, r->failed, 0);
}
