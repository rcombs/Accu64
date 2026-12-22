#include "probe_capture.h"
#include "rdram_fixtures.h"
#include "refresh.h"
#include "refresh_hw.h"
#include "refresh_progress_layout.h"
#include "scratch_code.h"

enum {
#define BOOT_WORD(slot, name, operation, address) boot_word_##name = slot,
#include "boot/boot_fields.inc"
#undef BOOT_WORD
};

enum {
    ID = 2418, MAGIC = 0x52565a31, /* RVZ1 */
    VISITS = 2, CELLS = 4, EDGES = 17, FAST = 1023, NORMAL_V = 525,
    ENABLE = 1u << 17, BANK = 1u << 16, RI_REFRESH = 0xa4700010u,
    BAD_ENTRY = 1, BAD_CONFIG = 2, BAD_PROGRESS = 4, BAD_TRACE = 8, BAD_RESTORE = 16,
};
enum { CONTROL, V_TOTAL, H_TOTAL, LEAP, H_START, V_START, INTR, VI_REGS };

struct arm {
    uint32_t horizontal, vertical, flags;
    uint32_t before[VI_REGS], after[VI_REGS];
    uint32_t start, elapsed, count, stop, initial, last;
    struct count_bracket shortest;
    struct edge edges[EDGES];
};
struct packet {
    uint32_t magic, version, flags, complete, tv, boot_stamp, boot_vertical;
    uint32_t busy_before, busy_after, initial_ri, final_ri, no_edge, timeout, restore_pending;
    uint32_t saved[VI_REGS], restored[VI_REGS];
    struct arm arms[VISITS * CELLS];
};

static const uintptr_t regs[VI_REGS] = {
    0xa4400000u, 0xa4400018u, 0xa440001cu, 0xa4400020u, 0xa4400024u, 0xa4400028u, 0xa440000cu,
};
extern volatile uint32_t accu_boot_entry_words[];
extern const uint32_t accu_refresh_vertical_poll[RP_CODE_BYTES / 4];
typedef void poll_runner(struct observer *, unsigned, uint32_t, uint32_t);

#define PACKET (*(struct packet *)ACCU_SCRATCH(probe_packet))
ACCU_SCRATCH_CHECK(refresh_progress_work, sizeof(struct observer), 32);
ACCU_SCRATCH_CHECK(refresh_progress_code, RP_CODE_BYTES, 32);
ACCU_SCRATCH_BEFORE(refresh_progress_work, refresh_progress_code);
_Static_assert(sizeof(PACKET) <= ACCU_refresh_progress_work_OFFSET - ACCU_probe_packet_OFFSET &&
               offsetof(struct observer, edges) == RP_EDGES && sizeof(struct edge) == RP_EDGE_BYTES &&
               EDGES <= RP_MAX_EDGES, "RVZ1 disjoint packet and shared observer");
_Static_assert(sizeof(struct arm) == 304 && offsetof(struct packet, arms) == 112,
               "RVZ1 packet layout");

static void restore(void)
{
    if (!PACKET.restore_pending)
        return;
    for (unsigned i = 1; i < VI_REGS; ++i)
        refresh_write(regs[i], PACKET.saved[i]);
    PACKET.restore_pending = 0;
}

/* A zero vertical total is the condition under test. Verify the VI configuration
 * before attributing changes in refresh behavior to that setting. */
static bool video_matches(const uint32_t words[VI_REGS], const struct arm *arm)
{
    return words[CONTROL] == 0 && words[V_TOTAL] == arm->vertical &&
           words[H_TOTAL] == arm->horizontal && words[LEAP] == (arm->horizontal << 16 | arm->horizontal) &&
           words[H_START] == 0 && words[V_START] == 0x03ff0000 && words[INTR] == 1023;
}

static void measure(struct arm *arm, unsigned cell)
{
    arm->horizontal = cell & 2 ? REFRESH_NTSC_TOTAL : FAST;
    arm->vertical = cell & 1 ? NORMAL_V : 0;
    /* The RCP defines V_SYNC, H_SYNC and LEAP as separate registers.
     * Hold CONTROL at zero and keep both LEAP values at the H_SYNC setting. */
    refresh_write(regs[H_TOTAL], arm->horizontal);
    refresh_write(regs[LEAP], arm->horizontal << 16 | arm->horizontal);
    refresh_write(regs[V_TOTAL], arm->vertical);
    for (unsigned i = 0; i < VI_REGS; ++i)
        arm->before[i] = refresh_read(regs[i]);
    if (!video_matches(arm->before, arm)) {
        arm->flags = BAD_CONFIG;
        return;
    }

    struct observer *const work = (void *)ACCU_SCRATCH(refresh_progress_work);
    poll_runner *const poll = (void *)ACCU_SCRATCH(refresh_progress_code);
    memset(work, 0, sizeof *work);
    work->start = refresh_count();
    for (unsigned i = 0; i < RP_CODE_BYTES; i += 32)
        __asm__ volatile("cache 0x14,0(%0)" :: "r"((uint8_t *)ACCU_SCRATCH(refresh_progress_code) + i) : "memory");
    /* At 3093, a missed opportunity costs about three times as much
     * Count as at 1023. The 200 us guard is the cache-timing control. */
    const uint32_t no_edge = arm->horizontal == FAST ? PACKET.no_edge : 2 * PACKET.no_edge;
    poll(work, EDGES, PACKET.timeout, no_edge);

    arm->start = work->start;
    arm->elapsed = work->elapsed;
    arm->count = work->count;
    arm->stop = work->stop;
    arm->initial = work->initial;
    arm->last = work->last;
    for (unsigned i = 0; i < VI_REGS; ++i)
        arm->after[i] = refresh_read(regs[i]);
    if (!video_matches(arm->after, arm))
        arm->flags |= BAD_CONFIG;

    if (arm->count != EDGES || arm->stop)
        arm->flags |= BAD_PROGRESS;
    if (!(arm->initial & ENABLE) || (arm->initial ^ PACKET.initial_ri) & ~BANK ||
        (arm->last ^ arm->initial) & ~BANK)
        arm->flags |= BAD_TRACE;

    uint32_t prior = arm->initial, previous_hi = 0;
    arm->shortest = (struct count_bracket){UINT32_MAX, UINT32_MAX};
    for (unsigned i = 0; i < arm->count && i < EDGES; ++i) {
        const struct edge *const edge = &work->edges[i];
        arm->edges[i] = *edge;
        if ((prior ^ edge->ri) != BANK || edge->count.lo < previous_hi ||
            edge->count.hi <= edge->count.lo || edge->count.hi > arm->elapsed)
            arm->flags |= BAD_TRACE;
        if (i && edge->count.lo >= previous_hi) {
            const uint32_t lo = edge->count.lo - previous_hi;
            const uint32_t hi = edge->count.hi - work->edges[i - 1].count.lo;
            if (lo < arm->shortest.lo)
                arm->shortest.lo = lo;
            if (hi < arm->shortest.hi)
                arm->shortest.hi = hi;
        }
        prior = edge->ri;
        previous_hi = edge->count.hi;
    }
}

static void test(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    memset(&PACKET, 0, sizeof PACKET);
    PACKET.magic = MAGIC;
    PACKET.version = 2;
    PACKET.tv = get_tv_type();
    PACKET.no_edge = TICKS_FROM_US(200);
    PACKET.timeout = TICKS_FROM_MS(5);

    const volatile uint32_t *const boot = UncachedAddr(accu_boot_entry_words);
    PACKET.boot_stamp = boot[ACCU_BOOT_ENTRY_WORDS];
    PACKET.boot_vertical = boot[boot_word_vi_v_sync];
    PACKET.initial_ri = refresh_read(RI_REFRESH);
    PACKET.busy_before = accu_refresh_devices_busy();
    for (unsigned i = 0; i < VI_REGS; ++i)
        PACKET.saved[i] = refresh_read(regs[i]);
    if (PACKET.busy_before || PACKET.saved[CONTROL] || !(PACKET.initial_ri & ENABLE) ||
        PACKET.boot_stamp != ACCU_BOOT_ENTRY_STAMP) {
        PACKET.flags = BAD_ENTRY;
    } else {
        PACKET.restore_pending = 1;
        accu_on_cleanup(restore);
        refresh_write(regs[H_START], 0);
        refresh_write(regs[V_START], 0x03ff0000);
        refresh_write(regs[INTR], 1023);
        accu_install_code(ACCU_SCRATCH(refresh_progress_code), accu_refresh_vertical_poll, RP_CODE_BYTES);

        for (unsigned visit = 0; visit < VISITS; ++visit)
            for (unsigned i = 0; i < CELLS; ++i) {
                struct arm *const arm = &PACKET.arms[visit * CELLS + i];
                measure(arm, visit ? CELLS - 1 - i : i);
                PACKET.flags |= arm->flags;
                PACKET.complete += arm->flags == 0;
            }
        restore();
    }

    for (unsigned i = 0; i < VI_REGS; ++i) {
        PACKET.restored[i] = refresh_read(regs[i]);
        if (PACKET.restored[i] != PACKET.saved[i])
            PACKET.flags |= BAD_RESTORE;
    }
    PACKET.busy_after = accu_refresh_devices_busy();
    PACKET.final_ri = refresh_read(RI_REFRESH);
    if (PACKET.busy_after != PACKET.busy_before || (PACKET.final_ri ^ PACKET.initial_ri) & ~BANK)
        PACKET.flags |= BAD_RESTORE;

    accu_exact(result, PACKET.flags, 0);
    if (!PACKET.flags)
        for (unsigned i = 0; i < VISITS * CELLS; ++i) {
            const struct arm *const arm = &PACKET.arms[i];
            /* One line is about 986 or 2,979 Count at NTSC VI clock.
             * Score the shortest witnessed gap. Polling may miss a line. */
            const int32_t target = arm->horizontal == FAST ? 986 : 2979;
            (void)accu_timing_overlaps(arm->shortest.lo, arm->shortest.hi, target - 16, target + 16);
        }
    data_cache_hit_writeback(&PACKET, sizeof PACKET);
    accu_probe_capture(ID, &PACKET, sizeof PACKET);
}

#include "ri_refresh_field.inc"
#include "vi/vi_off_store_cadence.inc"

ACCU_TEST_TABLE(accu_ri_refresh_vertical_tests) = {
    {ID, "ri.refresh-with-zero-vertical-total (Count)", test, .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI},
    ACCU_ON_DEMAND(RFH_ID, "ri.refresh-before-first-field (Count)", refresh_field_test,
                   .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI, .meta = &accu_rfh_meta),
    {0},
};
