#include "resident_bridge_layout.h"
#include "fault.h"
#include "probe_capture.h"
#include "probe_devices.h"
#include "rdram_fixtures.h"
#include "refresh.h"
#include "refresh_hw.h"
#include "scratch_code.h"
#include "test_policy.h"

#include <rdk.h>
#include <string.h>

enum {
    ID = 4005, PHASES = 6, MAX_TURNS = 4, TURN_COUNTS = 3, GAPS = 2, CONSUMERS = 2,
    TRANSFER_CLOCKS = 30,
};
enum { RI, MI, VI, DRAM, PORTS };
enum { ALU, LW, BASE, WAW, STANDARD, LD = STANDARD, LW_LD, LD_LD, ARMS };
enum { REPLACE_LD = 5, REPLACE_USE };
enum {
    ENABLE = 1u << 17, BANK = 1u << 16,
    PRIMER = 0x68abf321, PAYLOAD_HI = 0x95274e18u, PAYLOAD_LO = 0x3c76bd09,
    GUARD = 0x68cce729,
    BAD_SETUP = 1, BAD_PHASE = 2, BAD_VALUE = 4, BAD_TAG = 8, BAD_WINDOW = 16,
    COMPACT_ROWS = PORTS * STANDARD * PHASES,
    FULL_ROWS = (PORTS * STANDARD + ARMS - STANDARD) * GAPS * CONSUMERS * TURN_COUNTS * PHASES,
};

static const uintptr_t ports[] = {0xa4700010, 0xa4300004, 0xa4400010, RBI_DRAM};

struct live {
    uint64_t expected;
    uint32_t use, base, origin, turns, epoch, prime, d_tag[2], i_tag[2];
    uint64_t stamp[MAX_TURNS], value, pointer, mismatch;
    uint32_t consumed, final_base;
};

struct row {
    uint32_t port, arm, gap, independent, phase, flags, ri_before, ri_after,
             edge_lo, edge_hi, window, resident_word;
    struct live live;
};

struct packet {
    uint32_t magic, version, stride, parameter, count, flags, origin, entry, bridge, source,
             ri_initial, ri_final, vi_current, mi_version, busy_before, busy_after, elapsed,
             tag_lo, tag_hi, branch_count;
    struct row row[FULL_ROWS];
};

enum {
    ACCU_rbi_code_OFFSET = ACCU_refresh_device_code_OFFSET, ACCU_rbi_code_BYTES = RBI_CODE_BYTES,
    ACCU_rbi_packet_OFFSET = ACCU_probe_packet_OFFSET - ACCU_probe_packet_BYTES,
    ACCU_rbi_packet_BYTES = sizeof(struct packet),
    ACCU_rbi_ram_OFFSET = 0x1e100, ACCU_rbi_ram_BYTES = 0x50,
};

#define PACKET ((struct packet *)ACCU_SCRATCH(rbi_packet))
#define LIVE ((struct live *)ACCU_SCRATCH(cache_pressure_live))
#define ENTRY ACCU_SCRATCH(rbi_code)
#define RESIDENT ((volatile uint32_t *)UncachedAddr(ACCU_SCRATCH(cache_pressure_sink)))

extern const uint32_t rbi_image[], rbi_port[], rbi_ops[];
typedef void rbi_worker(struct live *, void *, uintptr_t, unsigned);

ACCU_SCRATCH_CHECK(rbi_code, RBI_CODE_BYTES, 32);
ACCU_SCRATCH_CHECK(rbi_packet, sizeof(struct packet), 16);
ACCU_SCRATCH_CHECK(rbi_ram, ACCU_rbi_ram_BYTES, 16);
ACCU_SCRATCH_BEFORE(rbi_ram, cache_pressure_live);
ACCU_SCRATCH_BEFORE(cache_pressure_live, cache_pressure_sink);
ACCU_SCRATCH_BEFORE(cache_pressure_sink, rbi_packet);
ACCU_SCRATCH_BEFORE(rbi_packet, probe_packet);
ACCU_SCRATCH_BEFORE(rbi_code, refresh_commands);
_Static_assert(ACCU_SCRATCH_BASE + ACCU_rbi_code_OFFSET + RBI_PORT_OFF == 0x802861d8 &&
               ACCU_SCRATCH_BASE + ACCU_cache_pressure_sink_OFFSET == RBI_RESIDENT &&
               ACCU_SCRATCH_BASE + ACCU_rbi_ram_OFFSET + 0x20000000 == RBI_PRIMER &&
               RBI_PRIMER / 2048 == RBI_DRAM / 2048 && RBI_DRAM % 8 == 0 &&
               RBI_STACK_TOP <= ACCU_cache_pressure_live_BYTES &&
               RBI_STACK_TOP - 80 >= RBI_LIVE_BYTES &&
               ((ACCU_cache_pressure_live_OFFSET + RBI_STACK_TOP) & 0x1fff) <
               (ACCU_cache_pressure_sink_OFFSET & 0x1fff),
               "RBI1 fixed instruction, resident line, frame and DRAM row");
_Static_assert(offsetof(struct live, use) == RBI_USE &&
               offsetof(struct live, origin) == RBI_ORIGIN &&
               offsetof(struct live, prime) == RBI_PRIME &&
               offsetof(struct live, i_tag) == RBI_I_TAGS &&
               offsetof(struct live, stamp) == RBI_STAMPS &&
               offsetof(struct live, value) == RBI_VALUE &&
               offsetof(struct live, consumed) == RBI_CONSUMED &&
               sizeof(struct live) == RBI_LIVE_BYTES && sizeof(struct row) == 160 &&
               offsetof(struct packet, row) == 80 && sizeof(struct packet) <= ACCU_probe_packet_BYTES,
               "RBI1 fixed worker and packet layout");

static void install(const struct row *r)
{
    uint32_t image[RBI_CODE_BYTES / 4];
    memcpy(image, rbi_image, sizeof image);
    uint32_t *const bridge = image + (rbi_port - rbi_image);
    const unsigned prior = r->arm == LD_LD ? LD : r->arm == LW_LD ? LW : r->arm;
    bridge[-2] = r->gap ? rbi_ops[prior] : 0;
    bridge[-1] = r->gap ? 0 : rbi_ops[prior];
    if (r->arm == LW_LD || r->arm == LD_LD)
        bridge[0] = rbi_ops[REPLACE_LD];
    if (r->independent)
        bridge[1] = rbi_ops[REPLACE_USE];
    accu_install_code(ENTRY, image, sizeof image);
}

static void set_arm(struct row *r, unsigned parameter, unsigned index)
{
    r->phase = index % PHASES;
    index /= PHASES;
    r->live.turns = 1;
    if (parameter) {
        r->live.turns <<= index % TURN_COUNTS;
        index /= TURN_COUNTS;
        r->independent = index % CONSUMERS;
        index /= CONSUMERS;
        r->gap = index % GAPS;
        index /= GAPS;
    }
    r->port = index / STANDARD;
    r->arm = index % STANDARD;
    if (r->port >= PORTS) {
        r->port = DRAM;
        r->arm = STANDARD + index - PORTS * STANDARD;
    }
}

static void set_resident(const struct row *r)
{
    data_cache_hit_writeback_invalidate((void *)(uintptr_t)RBI_RESIDENT, 16);
    const bool wide = r->arm == LD || r->arm == LD_LD;
    RESIDENT[0] = r->resident_word;
    RESIDENT[1] = wide ? RBI_RESIDENT : GUARD;
    RESIDENT[2] = RESIDENT[3] = GUARD;
    __asm__ volatile("sync" ::: "memory");
}

static uint64_t sign_word(uint32_t word)
{
    return (int64_t)(int32_t)word;
}

static bool tag_is(uint32_t tag, uintptr_t address, uint32_t state)
{
    return (tag & 0x0fffffc0u) == ((address & 0x1ffff000u) >> 4 | state);
}

struct timing {
    unsigned phase, duration, opening, closing;
};

static struct timing timing(uint32_t epoch, uint32_t origin, uint64_t packed)
{
    const unsigned open = packed >> 48, open_next = packed >> 32 & 0xffff;
    const unsigned close = packed >> 16 & 0xffff, close_next = packed & 0xffff;
    const unsigned open_delta = open_next - open, close_delta = close_next - close;
    if (open_delta < 1 || open_delta > 2 || close_delta < 1 || close_delta > 2 || close <= open)
        return (struct timing){.phase = PHASES};
    const unsigned opening = 2 * open + open_delta - 1;
    const unsigned closing = 2 * close + close_delta - 1;
    return (struct timing){2 * ((epoch + open - origin) % 3u) + open_delta - 1,
                           closing - opening, opening, closing};
}

static void check(struct packet *p, struct row *r)
{
    const struct live *const w = &r->live;
    const bool wide = r->arm == LD || r->arm == LD_LD;
    if (w->value != w->expected || w->consumed != w->use || w->mismatch || w->prime != PRIMER ||
        w->pointer != sign_word(RBI_RESIDENT) || w->final_base != w->base ||
        RESIDENT[0] != r->resident_word || RESIDENT[1] != (wide ? RBI_RESIDENT : GUARD) ||
        RESIDENT[2] != GUARD || RESIDENT[3] != GUARD)
        r->flags |= BAD_VALUE;
    for (unsigned i = 0; i < 2; ++i)
        if (!tag_is(w->d_tag[i], p->source, 0xc0) || !tag_is(w->i_tag[i], p->bridge, 0x80))
            r->flags |= BAD_TAG;
    if (r->ri_before & ENABLE || r->ri_before != r->ri_after ||
        (r->ri_before ^ p->ri_initial) & ~(ENABLE | BANK) || r->window > TICKS_FROM_US(100))
        r->flags |= BAD_WINDOW;
    for (unsigned i = 0; i < w->turns; ++i) {
        const struct timing t = timing(w->epoch, w->origin, w->stamp[i]);
        if (t.phase >= PHASES || (!i && t.phase != r->phase))
            r->flags |= BAD_PHASE;
    }
    p->flags |= r->flags;
}

static unsigned turn_clocks(const struct row *r, unsigned phase)
{
    /* Count-opening phases relative to the guarded DPC reference. The
       fixed issue offset is included in the table. A true base use or
       same-register write stalls one clock before the bridge issue. */
    static const uint8_t independent[][3] = {
        [RI] = {30, 31, 30}, [MI] = {20, 20, 19},
        [VI] = {30, 31, 30}, [DRAM] = {41, 41, 40},
        [PORTS] = {42, 43, 42}, /* Aligned RDRAM LD. */
    };
    const unsigned interlock = !r->gap && (r->arm == BASE || r->arm == WAW);
    const unsigned port = r->arm == LW_LD || r->arm == LD_LD ? PORTS : r->port;
    return interlock + independent[port][(phase + interlock) % 3] + !r->independent;
}

static void score(struct accu_result *result, const struct row *r)
{
    const struct live *const w = &r->live;
    unsigned start = 0, close = 0, total = 0;
    for (unsigned i = 0; i < w->turns; ++i) {
        const struct timing t = timing(w->epoch, w->origin, w->stamp[i]);
        const unsigned expected = turn_clocks(r, t.phase);
        accu_timing_check(result, t.duration, expected, expected);
        if (!i) {
            start = t.opening;
        } else {
            /* In-register stamp packing, value checks and return/call
               instructions determine the next opening without a gate. */
            accu_timing_check(result, (int32_t)t.opening - (int32_t)close,
                              TRANSFER_CLOCKS, TRANSFER_CLOCKS);
            total += TRANSFER_CLOCKS;
        }
        close = t.closing;
        total += expected;
    }
    if (w->turns > 1)
        accu_timing_check(result, (int32_t)close - (int32_t)start, total, total);
}

static bool measure(struct accu_result *result, struct packet *p, struct row *r)
{
    struct live *const w = &r->live;
    w->base = ports[r->port] - 16;
    w->origin = p->origin;
    const bool wide = r->arm == LD || r->arm == LD_LD;
    r->resident_word = wide ? UINT32_MAX : r->arm == BASE ? w->base : RBI_RESIDENT;
    set_resident(r);
    struct accu_refresh_edge edge;
    if (!accu_refresh_window(result, false, &edge))
        return false;
    const uint32_t start = TICKS_READ();
    r->ri_before = refresh_read(ports[RI]);
    const uint32_t word = r->port == RI ? r->ri_before : r->port == MI ? p->mi_version :
                          r->port == VI ? p->vi_current : PAYLOAD_HI;
    w->expected = r->arm == LW_LD || r->arm == LD_LD ? (uint64_t)word << 32 | PAYLOAD_LO : sign_word(word);
    w->use = r->independent ? RBI_ALU : (uint32_t)w->expected >> 16;
    *LIVE = *w;
    ((rbi_worker *)ENTRY)(LIVE, ENTRY, RBI_PRIMER, r->phase);
    r->ri_after = refresh_read(ports[RI]);
    r->window = TICKS_READ() - start;
    if (!accu_refresh_resume(result))
        return false;
    r->edge_lo = edge.lower;
    r->edge_hi = edge.upper;
    *w = *LIVE;
    for (unsigned i = w->turns; i < MAX_TURNS; ++i)
        w->stamp[i] = 0;
    check(p, r);
    return true;
}

#include "return_branch.inc"
#include "rcp_read_class.inc"

static void restore(void)
{
    __asm__ volatile("mtc0 %0,$28; mtc0 %1,$29; nop; nop; nop"
                     :: "r"(PACKET->tag_lo), "r"(PACKET->tag_hi) : "memory");
    accu_probe_restore_video();
}

static void finish(struct accu_result *result)
{
    struct packet *const p = PACKET;
    p->elapsed = TICKS_READ() - p->elapsed;
    if (result->kind != ACCU_FAULT && result->kind != ACCU_DIFFERENT) {
        const unsigned expected = p->parameter >= RBB_FORWARD ? 0 : p->parameter ? FULL_ROWS : COMPACT_ROWS;
        const unsigned branch_expected = p->parameter >= RBB_FORWARD ? RBB_FULL_ROWS :
                                         !p->parameter ? RBB_COMPACT_ROWS : 0;
        if (p->flags)
            accu_exact(result, p->flags, 0);
        else if (p->count != expected)
            accu_exact(result, p->count, expected);
        else
            accu_exact(result, p->branch_count, branch_expected);
        if (result->kind == ACCU_EQUAL) {
            for (unsigned i = 0; i < p->count; ++i)
                score(result, &p->row[i]);
            const struct rbb_row *const branches = rbb_rows(p);
            for (unsigned i = 0; i < p->branch_count; ++i)
                rbb_score(result, &branches[i]);
        }
    }
    accu_probe_capture(ID, p, offsetof(struct packet, row) + p->count * sizeof(struct row) +
                       p->branch_count * sizeof(struct rbb_row));
}

/* Compare the instruction before RHC1's KSEG1 LW while holding its PC
   and the timing bracket fixed. The ring keeps the same bracket at each
   turn and carries the realized phase forward without another gate. */
static void resident_bridge(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    const unsigned parameter = accu_test_argument();
    if (parameter >= RCR_FORWARD) {
        rcr_run(result, parameter);
        return;
    }
    struct packet *const p = PACKET;
    *p = (struct packet){
        .magic = 0x52424931, .version = parameter == 1 || parameter == 2 ? 1 : 2, .stride = sizeof(struct row),
        .parameter = parameter, .entry = (uintptr_t)ENTRY,
        .bridge = (uintptr_t)ENTRY + RBI_PORT_OFF, .source = RBI_RESIDENT, .elapsed = TICKS_READ(),
    };
    accu_after_cleanup(finish);
    if (!accu_guard_rcp_origin(&p->origin)) {
        p->flags |= BAD_SETUP;
        return;
    }
    __asm__ volatile("mfc0 %0,$28; mfc0 %1,$29; mtc0 %2,$12; nop; nop; nop"
                     : "=&r"(p->tag_lo), "=&r"(p->tag_hi) : "r"(C0_STATUS() & ~1u) : "memory");
    accu_probe_save_video();
    accu_on_cleanup(restore);
    p->busy_before = accu_refresh_devices_busy();
    p->ri_initial = refresh_read(ports[RI]);
    /* Keep the normal period through both legacy paths, with fast recovery
       between groups. The fast probe period can add a three-clock stall. */
    if (p->busy_before || !accu_probe_quiet_ntsc_video() ||
        !accu_refresh_begin_horizontal(result, REFRESH_NTSC_TOTAL)) {
        p->flags |= BAD_SETUP;
        return;
    }
    p->vi_current = refresh_read(ports[VI]);
    p->mi_version = refresh_read(ports[MI]);
    data_cache_hit_writeback_invalidate(ACCU_SCRATCH(rbi_ram), ACCU_rbi_ram_BYTES);
    refresh_write(RBI_PRIMER, PRIMER);
    refresh_write(RBI_DRAM, PAYLOAD_HI);
    refresh_write(RBI_DRAM + 4, PAYLOAD_LO);
    const unsigned count = parameter >= RBB_FORWARD ? 0 : parameter ? FULL_ROWS : COMPACT_ROWS;
    for (unsigned i = 0; i < count; ++i) {
        struct row *const r = &p->row[p->count++];
        *r = (struct row){0};
        const unsigned index = p->parameter == 2 ? count - 1 - i : i;
        set_arm(r, p->parameter, index);
        if (!i || index % (PHASES * (p->parameter ? TURN_COUNTS : 1)) ==
                  (p->parameter == 2 ? PHASES * TURN_COUNTS - 1 : 0))
            install(r);
        if (!measure(result, p, r)) {
            p->flags |= BAD_SETUP;
            break;
        }
    }
    if (!p->flags && (!parameter || parameter >= RBB_FORWARD))
        rbb_run(result, p);
    accu_refresh_cleanup(result);
    p->ri_final = refresh_read(ports[RI]);
    p->busy_after = accu_refresh_devices_busy();
    if (p->busy_after || (p->ri_initial ^ p->ri_final) & ~BANK ||
        refresh_read(0xa4400000) || refresh_read(ports[VI]) != p->vi_current ||
        refresh_read(ports[MI]) != p->mi_version || refresh_read(RBI_PRIMER) != PRIMER ||
        refresh_read(RBI_DRAM) != PAYLOAD_HI || refresh_read(RBI_DRAM + 4) != PAYLOAD_LO)
        p->flags |= BAD_SETUP;
}

static const struct accu_parameter_range ranges[] = {
    {1, 2, 1, "Forward or reverse full resident/bridge sweep"},
    {RBB_FORWARD, RBB_REVERSE, 1, "RI, MI, VI and RDRAM return branch sweep"},
    {RBB_OTHER_FORWARD, RBB_OTHER_REVERSE, 1, "PI, SI, SP and DPC return branch sweep"},
    {RCR_FORWARD, RCR_COMPACT, 1, "RCP read classes, forward, reverse or compact"},
};
static const struct accu_parameters parameters = {.ranges = ranges, .range_count = sizeof ranges / sizeof *ranges};
const struct accu_test_meta accu_meta_4005 = {.parameters = &parameters};

ACCU_TEST_TABLE(accu_resident_bridge_tests) = {
    {ID, "cpu.load.resident-to-bridge-interlock (CPU clocks)", resident_bridge,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_RCP_PHASE_ENTRY, .meta = &accu_meta_4005},
    {0},
};
