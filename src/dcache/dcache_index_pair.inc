#include "dcache_index_pair_layout.h"
#include "contention/device_overlap.h"
#include "fault.h"

enum {
    PAIR_MAGIC = 0x44495031, PAIR_BASES = 2, PAIR_PREPARATIONS = 2, PAIR_PHASES = 2,
    PAIR_LAYOUTS = 3, PAIR_OBSERVERS = 2, PAIR_VISITS = 2,
    PAIR_CELLS = PAIR_BASES * PAIR_PREPARATIONS * PAIR_PHASES * PAIR_LAYOUTS * PAIR_OBSERVERS,
    PAIR_LOW = 0x058000, PAIR_HIGH = 0x180000, PAIR_BACKUP_BYTES = CACHE_BYTES + 2 * GUARDS * 4,
    PAIR_BAD_RESTORE = 16,
};
enum { PAIR_CLEAN, PAIR_LEADING, PAIR_SPACED };

struct pair_trace {
    uint32_t edge_lo, edge_hi, previous, current, issue, issued, synced, post_lo, post_hi, post_beam;
    uint32_t neighbor_before[3], neighbor_after[3], writeback_errors, invalid_errors, guard_errors;
};
struct pair_trial {
    uint32_t sequence, failed, restored;
    struct pair_trace trace;
    struct devices before, after;
};
struct pair_packet {
    uint32_t magic, version, ready, failed, tv, complete, low, high, screen_bus;
    uint32_t vi[VI_REGS];
    struct pair_trial trials[PAIR_VISITS][PAIR_CELLS];
};
#define paired (*(struct pair_packet *)ACCU_SCRATCH(probe_packet))
#define pair_backup ((volatile uint32_t *)UncachedAddr(accu_scratch + 0x60000))
_Static_assert(offsetof(struct pair_trace, neighbor_before) == PAIR_NEIGHBOR_BEFORE &&
               offsetof(struct pair_trace, writeback_errors) == PAIR_WRITEBACK_ERRORS &&
               sizeof(struct pair_trace) == PAIR_TRACE_BYTES, "Paired assembly trace");
_Static_assert(sizeof paired <= ACCU_probe_packet_BYTES && sizeof(struct pair_trial) == 152,
               "Paired writeback wire format");
_Static_assert(0x60000 >= sizeof screen && 0x60000 + PAIR_BACKUP_BYTES < ACCU_PROBE_PACKET_OFFSET,
               "Paired writeback backup arena");

extern const char accu_writeback_rodata_start[], accu_writeback_rodata_end[];
extern const char accu_writeback_boot_start[], accu_writeback_boot_end[];
extern unsigned accu_dcache_index_pair_work(uint32_t base, volatile uint32_t *map,
                                             volatile struct pair_trace *trace, unsigned flags);
static uintptr_t borrowed;

static bool pair_range(unsigned base, const char *start, const char *end)
{
    const uintptr_t low = (0x80000000u | base) - GUARDS * 4;
    return (uintptr_t)start <= low && (uintptr_t)end >= low + PAIR_BACKUP_BYTES;
}

static bool restore_pair_range(void)
{
    if (!borrowed)
        return true;
    /* Discard diagnostic cache lines before restoring the original backing. */
    data_cache_hit_invalidate((void *)borrowed, PAIR_BACKUP_BYTES);
    volatile uint32_t *const ram = UncachedAddr((void *)borrowed);
    for (unsigned i = 0; i < PAIR_BACKUP_BYTES / 4; ++i)
        ram[i] = pair_backup[i];
    sync_bus();
    borrowed = 0;
    unsigned errors = 0;
    for (unsigned i = 0; i < PAIR_BACKUP_BYTES / 4; ++i)
        errors += ram[i] != pair_backup[i];
    return !errors;
}

static void restore_index_pair(void)
{
    restore_pair_range();
    accu_overlap_ai_restore();
    accu_probe_restore_video();
}

static unsigned measure_pair(volatile struct pair_trial *r, unsigned base, unsigned flags, unsigned layout)
{
    volatile uint32_t *const map = UncachedAddr(plan);
    for (unsigned i = 0; i < INDICES; ++i)
        map[i] = layout == PAIR_LEADING ? i < 16 : layout == PAIR_SPACED && i % 32 == 0;
    r->before = devices();
    if (!quiet(r->before, BLANK))
        return BAD_DEVICE;

    /* Borrow only from the proven resident data sections. The assembly
     * runs without calling into the resident program until bytes are back. */
    const uintptr_t low = (0x80000000u | base) - GUARDS * 4;
    data_cache_hit_writeback_invalidate((void *)low, PAIR_BACKUP_BYTES);
    const volatile uint32_t *const previous = UncachedAddr((void *)low);
    for (unsigned i = 0; i < PAIR_BACKUP_BYTES / 4; ++i)
        pair_backup[i] = previous[i];
    sync_bus();
    borrowed = low;
    const unsigned timeout = accu_dcache_index_pair_work(0x80000000u | base, map, &r->trace, flags);
    r->restored = restore_pair_range();
    r->after = devices();

    return (timeout ? BAD_PHASE : 0) | (!r->restored ? PAIR_BAD_RESTORE : 0) |
           (!quiet(r->after, BLANK) ? BAD_DEVICE : 0) |
           (r->trace.writeback_errors || r->trace.invalid_errors || r->trace.guard_errors ? BAD_DATA : 0);
}

static void test_index_pair(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC ||
        !pair_range(PAIR_LOW, accu_writeback_rodata_start, accu_writeback_rodata_end) ||
        !pair_range(PAIR_HIGH, accu_writeback_boot_start, accu_writeback_boot_end)) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_ai_video(result))
        return;
    borrowed = 0;
    accu_on_cleanup(restore_index_pair);
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    memset(&paired, 0, sizeof paired);
    data_cache_hit_writeback_invalidate(&paired, sizeof paired);
    volatile struct pair_packet *const p = UncachedAddr(&paired);
    p->magic = PAIR_MAGIC;
    p->version = 1;
    p->tv = get_tv_type();
    p->low = PAIR_LOW;
    p->high = PAIR_HIGH;
    p->screen_bus = PhysicalAddr(screen);
    if (!drain_empty_ai()) {
        p->failed = BAD_DEVICE;
    } else if (!configure_video(p->vi, BLANK)) {
        p->failed = BAD_VIDEO;
    } else {
        unsigned sequence = 0;
        for (unsigned visit = 0; visit < PAIR_VISITS && !p->failed; ++visit) {
            for (unsigned i = 0; i < PAIR_CELLS && !p->failed; ++i) {
                const unsigned cell = visit ? PAIR_CELLS - 1 - i : i;
                unsigned key = cell;
                const unsigned layout = key % PAIR_LAYOUTS;
                key /= PAIR_LAYOUTS;
                const unsigned observer = key % PAIR_OBSERVERS;
                key /= PAIR_OBSERVERS;
                const unsigned preparation = key % PAIR_PREPARATIONS;
                key /= PAIR_PREPARATIONS;
                const unsigned phase = key % PAIR_PHASES;
                const unsigned base = key / PAIR_PHASES ? PAIR_HIGH : PAIR_LOW;
                const unsigned flags = (observer ? PAIR_NEIGHBOR_MARK : 0) |
                    (preparation ? PAIR_FOUR_STORES : 0) | (phase ? PAIR_LATE : 0);
                volatile struct pair_trial *const r = &p->trials[visit][cell];
                r->sequence = ++sequence;
                r->failed = measure_pair(r, base, flags, layout);
                p->failed |= r->failed;
                p->complete += !r->failed;
            }
        }
    }
    p->ready = 1;
    sync_bus();
    accu_probe_capture(PROBE_ID, &paired, sizeof paired);
    accu_exact(result, p->failed, 0);
}
