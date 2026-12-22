#include "dcache_tlb_alias_layout.h"
#include "fault.h"
#include "probe_capture.h"
#include "probe_devices.h"
#include "rdram_fixtures.h"
#include "scratch_code.h"

#include <rdk.h>
#include <string.h>

enum {
    MAGIC = 0x44424131, /* DBA1 */
    VISITS = 2, PAGES = 2, PAIRS = 4, ORDERS = 2, MODES = 3,
    ARMS = VISITS * PAGES * PAIRS * ORDERS * MODES,
    TLB_SLOT = 31, CACHEABLE_RW = (3 << 3) | C0_ENTRYLO_VALID | C0_ENTRYLO_DIRTY,
    PAGE_BIT = 0x1000, MAPPED_BASE = 0x04600000, LINE_OFFSET = 0xb40,
    BAD_SETUP = 1, BAD_RESTORE = 2, BAD_VIDEO = 4, BAD_TLB = 8, BAD_DEVICE = 16,
    BAD_RESIDENCY = 32, BAD_VALUE = 64, BAD_WRITEBACK = 128,
};

struct sample { uint32_t open, close, byte; };
struct row {
    uint32_t first, peer, backing, guard, mode, stack;
    struct sample cold, warm, demand;
    uint32_t empty[2], before_load[2], after_load[2], after_wb[2];
    uint32_t ram_before[2][4], ram_after[2][4], peer_after, cleanup_tags[2];
};
struct tlb_state { uint64_t hi; uint32_t index, mask, even, odd; };
struct devices { uint32_t vi_control, vi_h_start, sp, dpc, ai, pi, si, mi, dpc_current, dpc_end; };
struct packet {
    uint32_t magic, version, complete, flags, stride, code, stage;
    uint32_t direct[PAGES], mapped, visits, pages, pairs, orders, modes, status;
    struct devices before, after;
    struct tlb_state caller, caller_after, old, restored, maps[PAGES];
    uint32_t ram_saved[PAGES][4], ram_restored[PAGES][4];
    struct row rows[VISITS][PAGES][PAIRS][ORDERS][MODES];
};
#define report (*(struct packet *)ACCU_SCRATCH(probe_packet))
#define SAMPLE_ROW (*(struct row *)ACCU_SCRATCH(tlb_alias_stage))

_Static_assert(sizeof(struct row) == ALIAS_STAGE_BYTES &&
               offsetof(struct row, first) == ALIAS_FIRST &&
               offsetof(struct row, peer) == ALIAS_PEER &&
               offsetof(struct row, backing) == ALIAS_BACKING &&
               offsetof(struct row, guard) == ALIAS_GUARD &&
               offsetof(struct row, mode) == ALIAS_MODE &&
               offsetof(struct row, stack) == ALIAS_STACK &&
               offsetof(struct row, cold) == ALIAS_COLD &&
               offsetof(struct row, warm) == ALIAS_WARM &&
               offsetof(struct row, demand) == ALIAS_DEMAND &&
               offsetof(struct row, empty) == ALIAS_EMPTY &&
               offsetof(struct row, before_load) == ALIAS_BEFORE_LOAD &&
               offsetof(struct row, after_load) == ALIAS_AFTER_LOAD &&
               offsetof(struct row, after_wb) == ALIAS_AFTER_WB &&
               offsetof(struct row, ram_before) == ALIAS_RAM_BEFORE &&
               offsetof(struct row, ram_after) == ALIAS_RAM_AFTER &&
               offsetof(struct row, peer_after) == ALIAS_PEER_AFTER &&
               offsetof(struct row, cleanup_tags) == ALIAS_CLEANUP_TAGS &&
               offsetof(struct packet, rows) == 352 &&
               sizeof report <= ACCU_probe_packet_BYTES, "Alias packet layout");

_Static_assert((ACCU_tlb_alias_line_OFFSET & (PAGE_BIT - 1)) == LINE_OFFSET &&
               !(ACCU_tlb_alias_line_OFFSET & PAGE_BIT) &&
               ACCU_tlb_alias_guard_OFFSET == ACCU_tlb_alias_line_OFFSET + PAGE_BIT,
               "Physical and virtual offsets");
_Static_assert((ACCU_tlb_alias_stage_OFFSET & (PAGE_BIT - 1)) + ALIAS_STAGE_BYTES <= LINE_OFFSET,
               "The sampler and both targets must use different D-cache indices");

extern const uint32_t accu_alias_image[ALIAS_CODE_BYTES / 4];
typedef void (*alias_fn)(struct row *, const void *);

static bool saved, installed, buffers_saved, video_saved, active;
static uint32_t previous_taglo, previous_taghi;
static const uint32_t seeds[PAGES][4] = {
    {0x924cc75a, 0x185d7fa1, 0x44d61993, 0xc170b258},
    {0x31a6d8e4, 0x65eb2347, 0xb5f4c139, 0x2d7a905e},
};

static void fence(void)
{
    __asm__ volatile("sync" ::: "memory");
}

static uint32_t read_register(uintptr_t address)
{
    return *(volatile const uint32_t *)address;
}

static struct devices sample_devices(void)
{
    return (struct devices){
        read_register(0xa4400000), read_register(0xa4400024),
        read_register(0xa4040010), read_register(0xa410000c),
        read_register(0xa450000c), read_register(0xa4600010),
        read_register(0xa4800018), read_register(0xa4300008),
        read_register(0xa4100008), read_register(0xa4100004),
    };
}

static bool quiet(struct devices d)
{
    /* The drained startup state can retain DPC PIPE_BUSY in status.
       Use the range endpoints and mapped DMA flag as separate witnesses. */
    return !(d.vi_control & 3) && (d.sp & 0xd) == 1 &&
           !(d.dpc & 0x100) && d.dpc_current == d.dpc_end &&
           !(d.ai & 0xc0000000) && !(d.pi & 3) && !(d.si & 3);
}

static struct tlb_state read_tlb(void)
{
    uint64_t hi;
    __asm__ volatile("dmfc0 %0,$10" : "=r"(hi));
    return (struct tlb_state){hi, C0_INDEX(), C0_PAGEMASK(), C0_ENTRYLO0(), C0_ENTRYLO1()};
}

static void write_tlb(struct tlb_state s)
{
    __asm__ volatile("dmtc0 %0,$10; nop; nop; nop" :: "r"(s.hi) : "memory");
    C0_WRITE_INDEX(s.index);
    C0_WRITE_PAGEMASK(s.mask);
    C0_WRITE_ENTRYLO0(s.even);
    C0_WRITE_ENTRYLO1(s.odd);
}

static bool same_entry(struct tlb_state a, struct tlb_state b)
{
    return a.hi == b.hi && a.index == b.index && a.mask == b.mask &&
           a.even == b.even && a.odd == b.odd;
}

static bool select_page(unsigned page)
{
    const uint32_t lo = ((PhysicalAddr((void *)(uintptr_t)report.direct[page]) >> 12) << 6) | CACHEABLE_RW;
    const struct tlb_state entry = {
        .hi = MAPPED_BASE | (report.caller.hi & 0xff), .index = TLB_SLOT,
        .even = lo, .odd = lo,
    };
    write_tlb(entry);
    C0_TLBWI();
    C0_TLBR();
    report.maps[page] = read_tlb();
    return same_entry(entry, report.maps[page]);
}

static volatile uint32_t *backing(unsigned page)
{
    return UncachedAddr((void *)(uintptr_t)report.direct[page]);
}

static void cleanup(void)
{
    if (active) {
        const uint32_t mapped = report.mapped;
        /* On a fault discard only the actual test tags. */
        __asm__ volatile("cache 0x11,0(%0); cache 0x11,0(%1); cache 0x11,0(%2); cache 0x11,0(%3)"
                         :: "r"(mapped), "r"(mapped + PAGE_BIT),
                            "r"(report.direct[0]), "r"(report.direct[1]) : "memory");
        active = false;
    }
    if (buffers_saved) {
        for (unsigned p = 0; p < PAGES; ++p)
            for (unsigned w = 0; w < 4; ++w)
                backing(p)[w] = report.ram_saved[p][w];
        fence();

        for (unsigned p = 0; p < PAGES; ++p)
            for (unsigned w = 0; w < 4; ++w)
                report.ram_restored[p][w] = backing(p)[w];
        buffers_saved = false;
    }
    if (installed) {
        write_tlb(report.old);
        C0_TLBWI();
        C0_TLBR();
        report.restored = read_tlb();

        struct tlb_state normalized = report.old;
        /* TLBWI clears any cold power-on VPN2 bits covered by PageMask. */
        normalized.hi &= ~(uint64_t)normalized.mask;
        if (!same_entry(report.old, report.restored) && !same_entry(normalized, report.restored))
            report.flags |= BAD_RESTORE;
        installed = false;
    }
    if (saved) {
        write_tlb(report.caller);
        report.caller_after = read_tlb();
        __asm__ volatile("mtc0 %0,$28; mtc0 %1,$29; nop; nop; nop"
                         :: "r"(previous_taglo), "r"(previous_taghi) : "memory");
        saved = false;
    }

    if (video_saved) {
        accu_probe_restore_video();
        video_saved = false;
    }
}

static void finish(struct accu_result *result)
{
    if (report.complete != ARMS || !quiet(report.before) || !quiet(report.after))
        report.flags |= BAD_SETUP;
    if (report.status != C0_STATUS() || !same_entry(report.caller, report.caller_after) ||
        memcmp(report.ram_saved, report.ram_restored, sizeof report.ram_saved))
        report.flags |= BAD_RESTORE;
    data_cache_hit_writeback(&report, sizeof report);
    accu_probe_capture(ACCU_DCACHE_TLB_ALIAS, &report, sizeof report);

    if (result->kind != ACCU_FAULT)
        accu_exact(result, report.flags, 0);
}

static bool tag_matches(uint32_t raw, bool resident, uint32_t tag)
{
    /* Invalid slots can retain their previous physical tag. */
    return resident ? (raw & 0xffffffc0u) == tag : !(raw & 0xc0u);
}

/* The two translations can name the same physical data with different virtual
 * index bit 12. Inspect the cache state to distinguish sharing a line from
 * retaining two copies. */
static unsigned grade_row(const struct row *row, unsigned page)
{
    const unsigned source_slot = !!((row->first ^ row->backing) & PAGE_BIT);
    const unsigned peer_slot = !!((row->peer ^ row->backing) & PAGE_BIT);
    const bool dirty = row->mode != ALIAS_CLEAN;
    const uint32_t tag = ((row->backing & 0x1ffff000) >> 4) | 0xc0;
    unsigned flags = 0;
    for (unsigned slot = 0; slot < 2; ++slot) {
        const bool source = slot == source_slot;

        const bool peer = slot == peer_slot;
        if (!tag_matches(row->empty[slot], false, tag) ||
            !tag_matches(row->before_load[slot], source || (peer && row->mode == ALIAS_DIRTY_PRIMED), tag) ||
            !tag_matches(row->after_load[slot], source || peer, tag) ||
            !tag_matches(row->after_wb[slot], source || peer, tag))
            flags |= BAD_RESIDENCY;
        if (!tag_matches(row->cleanup_tags[slot], false, tag))
            flags |= BAD_RESTORE;
    }

    const uint32_t seed = seeds[page][0] >> 24;
    const uint32_t peer = dirty && source_slot == peer_slot ? ALIAS_DIRTY_BYTE : seed;
    if (row->cold.byte != seed || row->warm.byte != seed ||
        row->demand.byte != peer || row->peer_after != peer)
        flags |= BAD_VALUE;

    for (unsigned slot = 0; slot < 2; ++slot)
        for (unsigned word = 0; word < 4; ++word) {
            const uint32_t old = seeds[page ^ slot][word];
            const uint32_t expected = dirty && !slot && !word ?
                (old & 0xffffff) | ((uint32_t)ALIAS_DIRTY_BYTE << 24) : old;
            if (row->ram_before[slot][word] != old || row->ram_after[slot][word] != expected)
                flags |= BAD_WRITEBACK;
        }
    return flags;
}

static void run_row(struct row *out, unsigned page, unsigned pair, unsigned order, unsigned mode)
{
    const uint32_t direct = report.direct[page];
    const uint32_t same = report.mapped + page * PAGE_BIT;
    const uint32_t flipped = same ^ PAGE_BIT;
    const uint32_t views[PAIRS][2] = {
        {direct, direct}, {direct, same}, {direct, flipped}, {same, flipped},
    };
    SAMPLE_ROW = (struct row){
        .first = views[pair][order], .peer = views[pair][order ^ 1],
        .backing = (uintptr_t)backing(page), .guard = (uintptr_t)backing(page ^ 1), .mode = mode,
    };

    for (unsigned p = 0; p < PAGES; ++p)
        for (unsigned w = 0; w < 4; ++w)
            backing(p)[w] = seeds[p][w];
    fence();
    void *const code = ACCU_SCRATCH(tlb_alias_code);
    active = true;
    ((alias_fn)code)(&SAMPLE_ROW, code);
    active = false;
    *out = SAMPLE_ROW;
    report.flags |= grade_row(out, page);
    ++report.complete;
}

static void alias_test(struct accu_result *result)
{
    (void)result;
    memset(&report, 0, sizeof report);
    report.magic = MAGIC;
    report.version = 3;
    report.stride = sizeof(struct row);
    report.code = (uintptr_t)ACCU_SCRATCH(tlb_alias_code);
    report.stage = (uintptr_t)ACCU_SCRATCH(tlb_alias_stage);
    report.direct[0] = (uintptr_t)ACCU_SCRATCH(tlb_alias_line);
    report.direct[1] = (uintptr_t)ACCU_SCRATCH(tlb_alias_guard);
    report.mapped = MAPPED_BASE + LINE_OFFSET;
    report.visits = VISITS;
    report.pages = PAGES;
    report.pairs = PAIRS;
    report.orders = ORDERS;
    report.modes = MODES;
    report.status = C0_STATUS();
    accu_on_cleanup(cleanup);
    accu_after_cleanup(finish);

    accu_probe_save_video();
    video_saved = true;
    if (!accu_probe_quiet_ntsc_video()) {
        report.flags |= BAD_VIDEO;
        return;
    }
    const uint32_t masked = report.status & ~C0_STATUS_IE;
    __asm__ volatile("mtc0 %0,$12; nop; nop; nop" :: "r"(masked) : "memory");
    report.caller = read_tlb();
    __asm__ volatile("mfc0 %0,$28; mfc0 %1,$29" : "=r"(previous_taglo), "=r"(previous_taghi));
    saved = true;

    if (C0_WIRED() > TLB_SLOT) {
        report.flags |= BAD_TLB;
        return;
    }
    write_tlb((struct tlb_state){.hi = MAPPED_BASE | (report.caller.hi & 0xff), .index = TLB_SLOT});
    C0_TLBP();
    if (!(C0_INDEX() & C0_INDEX_PROBE_FAILED)) {
        report.flags |= BAD_TLB;
        return;
    }

    C0_WRITE_INDEX(TLB_SLOT);
    C0_TLBR();
    report.old = read_tlb();
    installed = true;

    report.before = sample_devices();
    if (!quiet(report.before)) {
        report.flags |= BAD_DEVICE;
        return;
    }
    accu_install_code(ACCU_SCRATCH(tlb_alias_code), accu_alias_image, ALIAS_CODE_BYTES);
    __asm__ volatile("cache 0x01,0(%0); cache 0x01,0(%1)"
                     :: "r"(report.direct[0]), "r"(report.direct[1]) : "memory");
    fence();

    for (unsigned p = 0; p < PAGES; ++p)
        for (unsigned w = 0; w < 4; ++w)
            report.ram_saved[p][w] = backing(p)[w];
    buffers_saved = true;

    for (unsigned visit = 0; visit < VISITS; ++visit) {
        for (unsigned position = 0; position < PAGES; ++position) {
            const unsigned page = position ^ visit;
            if (!select_page(page)) {
                report.flags |= BAD_TLB;
                return;
            }
            for (unsigned pair = 0; pair < PAIRS; ++pair)
                for (unsigned turn = 0; turn < ORDERS; ++turn)
                    for (unsigned mode = 0; mode < MODES; ++mode) {
                        const unsigned order = turn ^ visit;
                        run_row(&report.rows[visit][page][pair][order][mode], page, pair, order, mode);
                    }
        }
    }
    report.after = sample_devices();
}

ACCU_TEST_TABLE(accu_dcache_tlb_alias_tests) = {
    ACCU_ON_DEMAND(ACCU_DCACHE_TLB_ALIAS, "cpu.dcache-tlb-bit12-alias", alias_test),
    {0},
};
