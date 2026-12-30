#include "fault.h"
#include "contention/device_overlap.h"
#include "probe_capture.h"
#include "probe_devices.h"
#include "rdp/rdp_vi.h"
#include "rdram_fixtures.h"
#include "refresh.h"
#include "scratch_code.h"
#include "sysad_width_read_layout.h"
#include "test_policy.h"

#include <rdk.h>

enum {
    ID = 4061, MAGIC = 0x53575231, /* SWR1 */
    FORWARD = 1, REVERSE = 2, PHASES = 6,
    IMEM_FORWARD = 3, IMEM_REVERSE = 4, STATUS_FORWARD = 5, STATUS_REVERSE = 6,
    RAM = 0xa01b0a00, DMEM = 0xa4000a00, MI_VERSION_ADDR = 0xa4300004, PEER = 0xa0201a00,
    IMEM = 0xa4001180, STATUS_ADDR = 0xa4040010,
    ROW_DISTANCE = 0x800, RAM_SEED = 0x128a4fc3, PEER_SEED = 0x97c26815, OTHER_SEED = 0x7d5936ab,
    VERSION_WORD = 0x02020102, RI_BANK = 0x10000, RI_ENABLE = 0x20000, LAST_QUIET_AGE = 672,
    BAD_SETUP = 1, BAD_OPEN = 2, BAD_CACHE = 4, BAD_WORD = 8, BAD_RESTORE = 16, BAD_MATCH = 32,
};
enum { TO_SP, TO_RAM, SINKS };
enum { NOP, SW, SD, WIDTHS };
enum { ALU, MI, OPEN_RAM, CLOSED_RAM, SP_IMEM_READ, SP_STATUS_READ, MI_INDEPENDENT, IMEM_INDEPENDENT,
       STATUS_INDEPENDENT, SUCCESSORS };

enum { GAPS = SWR_SLOTS - 1, FULL_CLOSED = 4, COMPACT_CLOSED = 3,
       ROWS = PHASES * (SINKS * GAPS * WIDTHS * CLOSED_RAM + FULL_CLOSED),
       ALU_CLOCKS = 8 + SWR_SLOTS };
static const uint8_t compact_sp[] = {0, 5, 6, 8, 9};
static const uint8_t compact_ram[] = {0, 11, 12, 13, 14, 15, 16};
enum { COMPACT_GAPS = sizeof compact_sp + sizeof compact_ram,
       COMPACT_SP_PORT_GAPS = 4,
       COMPACT_ROWS = PHASES * ((COMPACT_GAPS * CLOSED_RAM + COMPACT_SP_PORT_GAPS * 2) * WIDTHS +
                                COMPACT_CLOSED) };

struct live {
    uint32_t origin, phase, sink, successor, prime[2], bank[4], stamp[6], value, seeds[2], tags[SWR_TAG_LINES];
};
struct row {
    uint32_t sink, gap, width, successor, flags;
    struct live live;
    uint32_t settled[6];
};
struct packet {
    uint32_t magic, version, stride, expected, count, flags, profile, origin;
    uint32_t code, store, slots, elapsed, pending_before, pending_after;
    uint32_t saved_dmem[6], saved_vi[14];
    struct row rows[ROWS];
};

struct sp_witness {
    uint32_t status, final_status, saved[3], seeded[3], restored[3];
};
static const uint32_t imem_pattern[] = {0xed2a5f17, 0x36ac914b, 0xc452e086};

#define CODE ((void *)SWR_CODE)
#define LIVE (*(struct live *)ACCU_SCRATCH(cop1_zero_live))
#define PACKET (*(struct packet *)ACCU_SCRATCH(probe_packet))
#define SP_WITNESS_OFFSET 128
#define SP_WITNESS (*(struct sp_witness *)(ACCU_SCRATCH(cop1_zero_live) + SP_WITNESS_OFFSET))

_Static_assert(SWR_CODE == ACCU_SCRATCH_BASE + ACCU_cop1_zero_code_OFFSET &&
               sizeof LIVE <= SP_WITNESS_OFFSET &&
               SP_WITNESS_OFFSET + sizeof SP_WITNESS <= ACCU_cop1_zero_live_BYTES &&
               sizeof PACKET + sizeof SP_WITNESS + 64 <= ACCU_probe_packet_BYTES &&
               offsetof(struct live, prime) == SWR_PRIME && offsetof(struct live, bank) == SWR_BANK &&
               offsetof(struct live, stamp) == SWR_STAMP && offsetof(struct live, value) == SWR_VALUE &&
               offsetof(struct live, seeds) == SWR_SEEDS && offsetof(struct live, tags) == SWR_TAGS &&
               sizeof(struct row) == 140 && offsetof(struct packet, rows) == 136,
               "SWR1 scratch and packet layout");
_Static_assert((RAM & 7) == 0 && (DMEM & 7) == 0 && (RAM ^ PEER) & 0x100000 &&
               (RAM & 0x7ff) == (PEER & 0x7ff) &&
               (RAM & 0x9fffffffu) > ACCU_SCRATCH_BASE + 16 &&
               (PEER & 0x9fffffffu) + ROW_DISTANCE + 16 < ACCU_SCRATCH_BASE + ACCU_SCRATCH_BYTES,
               "SWR1 aligned sink and two scratch banks");

extern const uint32_t accu_swr_image[], accu_swr_end[], accu_swr_store[], accu_swr_slots[], accu_swr_ops[];

static volatile uint32_t *const vi = (void *)0xa4400000u;
static volatile uint32_t *const mi_pending = (void *)0xa4300008u;
static volatile uint32_t *const ri = (void *)0xa4700010u;

static volatile uint32_t *word(unsigned address)
{
    return (void *)(uintptr_t)address;
}

static unsigned half(const uint32_t *stamps)
{
    return stamps[1] - stamps[0] - 1;
}

static int clocks(const struct row *r)
{
    const uint32_t *s = r->live.stamp;
    return (int)(2 * (s[3] - s[0]) + half(s + 3) - half(s));
}

static bool independent(unsigned successor)
{
    return successor >= MI_INDEPENDENT;
}

static unsigned read_port(unsigned successor)
{
    static const uint8_t reads[] = {MI, SP_IMEM_READ, SP_STATUS_READ};
    return independent(successor) ? reads[successor - MI_INDEPENDENT] : successor;
}

static unsigned ports(unsigned profile, unsigned sink, unsigned gap)
{
    const unsigned references = (1 << ALU) | (1 << MI);
    if (profile >= STATUS_FORWARD)
        return references | (1 << SP_STATUS_READ) | (1 << MI_INDEPENDENT) | (1 << STATUS_INDEPENDENT);
    if (profile >= IMEM_FORWARD)
        return references | (1 << SP_IMEM_READ) | (1 << MI_INDEPENDENT) | (1 << IMEM_INDEPENDENT);
    const unsigned original = references | (1 << OPEN_RAM) | (1 << CLOSED_RAM);
    if (!profile && (gap == 0 || gap == (sink == TO_SP ? 5 : 13)))
        return original | (1 << SP_IMEM_READ) | (1 << SP_STATUS_READ);
    return original;
}

static void install(unsigned gap, unsigned width, unsigned successor, unsigned bytes)
{
    uint32_t image[ACCU_cop1_zero_code_BYTES / 4];
    memcpy(image, accu_swr_image, bytes);
    image[accu_swr_store - accu_swr_image] = accu_swr_ops[width];
    uint32_t *slots = image + (accu_swr_slots - accu_swr_image);
    slots[gap] = accu_swr_ops[WIDTHS + (successor != ALU)];
    if (!independent(successor))
        slots[gap + 1] = accu_swr_ops[WIDTHS + 2];
    accu_install_code(CODE, image, bytes);
}

static uint32_t initial_word(unsigned index)
{
    return 0xba91083eu ^ (index * 0x01020304u);
}

static unsigned inspect(const struct row *r)
{
    const struct live *w = &r->live;
    const uint32_t *s = w->stamp, *b = w->bank;
    unsigned flags = 0;
    if (half(s) > 1 || half(s + 3) > 1 || s[2] - s[0] != 3 || s[5] - s[3] != 3 ||
        (2 * ((s[0] - w->origin) % 3) + half(s)) % PHASES != w->phase ||
        b[1] - b[0] > 96 || (b[2] & (RI_BANK | RI_ENABLE)) != (RI_BANK | RI_ENABLE) ||
        b[2] != b[3] || s[0] - b[1] < SWR_AGE || s[5] - b[0] > LAST_QUIET_AGE ||
        s[3] - s[0] > 128)
        flags |= BAD_OPEN;
    const uint32_t code_tag = ((SWR_CODE & 0x1ffff000) >> 4) | 0x80;
    for (unsigned i = 0; i < SWR_TAG_LINES; ++i)
        if ((w->tags[i] & 0x0fffff80u) != code_tag)
            flags |= BAD_CACHE;

    const uint32_t loaded[] = {0, VERSION_WORD, PEER_SEED, PEER_SEED, imem_pattern[1]};
    const unsigned port = read_port(r->successor);
    const uint32_t expected_value = port == SP_STATUS_READ ? SP_WITNESS.status : loaded[port];
    if (w->value != expected_value || w->seeds[1] != RAM_SEED ||
        w->seeds[0] != (r->successor == CLOSED_RAM ? OTHER_SEED : PEER_SEED))
        flags |= BAD_WORD;
    if (port == SP_IMEM_READ)
        for (unsigned i = 0; i < sizeof imem_pattern / sizeof *imem_pattern; ++i)
            if ((word(IMEM) - 1)[i] != imem_pattern[i])
                flags |= BAD_WORD;
    for (unsigned i = 0; i < 6; ++i) {
        uint32_t expected = initial_word(i);
        if (i == 2 && r->width != NOP)
            expected = r->width == SW ? SWR_LOW : SWR_HIGH;
        if (i == 3 && r->width == SD && r->sink == TO_RAM)
            expected = SWR_LOW;
        if (r->settled[i] != expected)
            flags |= BAD_WORD;
    }
    return flags;
}

static void visit(struct packet *p, unsigned sink, unsigned gap, unsigned width, unsigned successor, unsigned phase)
{
    const unsigned address = sink == TO_SP ? DMEM : RAM;
    static const uint32_t addresses[] = {PEER, MI_VERSION_ADDR, PEER, PEER, IMEM, STATUS_ADDR};
    const unsigned read = addresses[read_port(successor)];
    volatile uint32_t *const words = word(address) - 2;
    for (unsigned i = 0; i < 6; ++i)
        words[i] = initial_word(i);
    LIVE = (struct live){.origin = p->origin, .phase = phase, .sink = address, .successor = read,
        .prime = {PEER + (successor == CLOSED_RAM ? ROW_DISTANCE : 0), RAM + 16}};
    ((void (*)(struct live *))CODE)(&LIVE);

    struct row *r = &p->rows[p->count++];
    *r = (struct row){.sink = sink, .gap = gap, .width = width, .successor = successor, .live = LIVE};
    for (unsigned i = 0; i < 6; ++i)
        r->settled[i] = words[i];
    r->flags = inspect(r);
    p->flags |= r->flags;
}

/* The read-only cost follows the successor's slot phase. During the
 * occupied part, the cost follows the original store phase and the
 * intervening ALU slots overlap that delay one clock for one clock. */
static int swr_read_cost(unsigned port, unsigned slot_phase)
{
    static const uint8_t isolated_by_slot[][3] = {
        [MI] = {11, 12, 12}, [OPEN_RAM] = {32, 33, 33},
        [SP_STATUS_READ] = {22, 22, 23},
    };
    return isolated_by_slot[port][slot_phase];
}

static int swr_store_read_floor(unsigned sink, unsigned width, unsigned port, unsigned phase)
{
    static const uint8_t dmem_busy[] = {20, 21, 20};
    static const uint8_t rdram_busy[][3] = {{26, 27, 26}, {28, 28, 27}};
    /* DMEM SW/SD, RDRAM SW, then RDRAM SD. */
    static const uint8_t sp_read_busy[][3] = {{28, 28, 27}, {34, 34, 33}, {35, 36, 35}};
    if (port == SP_STATUS_READ)
        return sp_read_busy[sink == TO_SP ? 0 : width][phase];
    return sink == TO_SP ? dmem_busy[phase] : rdram_busy[width - SW][phase];
}

static int expected_clocks(const struct row *r)
{
    static const uint8_t closed[] = {40, 40, 41};
    const unsigned phase = r->live.phase % 3;
    if (r->successor == ALU)
        return ALU_CLOCKS;
    if (r->successor == CLOSED_RAM)
        return ALU_CLOCKS + closed[phase];

    const unsigned port = read_port(r->successor);
    /* IMEM adds six clocks through both parts of the SP_STATUS curve. */
    const bool sp_read = port == SP_IMEM_READ || port == SP_STATUS_READ;
    const int imem_delay = port == SP_IMEM_READ ? 6 : 0;
    const unsigned slot_phase = (phase + r->gap) % 3;
    const unsigned timing_port = sp_read ? SP_STATUS_READ : port;
    const int isolated = swr_read_cost(timing_port, slot_phase) + imem_delay;
    if (r->width == NOP)
        return ALU_CLOCKS + isolated - independent(r->successor);
    const int floor = swr_store_read_floor(r->sink, r->width, timing_port, phase) + imem_delay;
    const int busy = floor - (int)r->gap + (port == OPEN_RAM ? 18 : 0);
    return ALU_CLOCKS + (busy > isolated ? busy : isolated);
}

static bool matched(const struct row *const rows[], unsigned count)
{
    uint32_t low = 0, high = UINT32_MAX;
    const uint32_t bank = rows[0]->live.bank[2];
    for (unsigned i = 0; i < count; ++i) {
        if (!rows[i] || rows[i]->live.bank[2] != bank)
            return false;
        const struct live *w = &rows[i]->live;
        const uint32_t age_low = w->stamp[0] - w->bank[1];
        const uint32_t age_high = w->stamp[0] - w->bank[0];
        if (age_low > low)
            low = age_low;
        if (age_high < high)
            high = age_high;
    }
    return low <= high;
}

static void score(struct accu_result *result, struct packet *p)
{
    unsigned i = 0;
    while (i < p->count) {
        const struct row *const first = &p->rows[i];
        const unsigned selected = ports(p->profile, first->sink, first->gap);
        const struct row *cells[PHASES][WIDTHS][SUCCESSORS] = {0};
        do {
            const struct row *r = &p->rows[i++];
            const int expected = expected_clocks(r);
            accu_timing_check(result, clocks(r), expected, expected);
            cells[r->live.phase][r->width][r->successor] = r;
        } while (i < p->count && p->rows[i].sink == first->sink && p->rows[i].gap == first->gap);

        for (unsigned phase = 0; phase < PHASES; ++phase) {
            if (!cells[phase][NOP][ALU]) {
                p->flags |= BAD_MATCH;
                continue;
            }
            for (unsigned port = MI; port <= SP_STATUS_READ; ++port) {
                if (port == CLOSED_RAM || !(selected & (1 << port)))
                    continue;
                for (unsigned width = SW; width <= SD; ++width) {
                    const struct row *const quartet[] = {
                        cells[phase][NOP][ALU], cells[phase][width][ALU],
                        cells[phase][NOP][port], cells[phase][width][port],
                    };
                    if (!matched(quartet, 4)) {
                        p->flags |= BAD_MATCH;
                        continue;
                    }
                    const int interaction = clocks(quartet[3]) - clocks(quartet[1]) -
                                            clocks(quartet[2]) + clocks(quartet[0]);
                    const int expected = expected_clocks(quartet[3]) - expected_clocks(quartet[2]);
                    accu_timing_check(result, interaction, expected, expected);
                }
            }
            if (first->gap == GAPS - 1)
                for (unsigned arm = MI_INDEPENDENT; arm < SUCCESSORS; ++arm) {
                    if (!(selected & (1 << arm)))
                        continue;
                    const struct row *const controls[] = {
                        cells[phase][NOP][ALU], cells[phase][NOP][read_port(arm)], cells[phase][NOP][arm],
                    };
                    if (!matched(controls, 3)) {
                        p->flags |= BAD_MATCH;
                        continue;
                    }
                    accu_timing_check(result, clocks(controls[1]) - clocks(controls[2]), 1, 1);
                }
            const struct row *closed = cells[phase][NOP][CLOSED_RAM];
            if (closed) {
                const struct row *const pair[] = {closed, cells[phase][NOP][OPEN_RAM]};
                if (!matched(pair, 2)) {
                    p->flags |= BAD_MATCH;
                    continue;
                }
                const int delta = clocks(pair[0]) - clocks(pair[1]);
                const int expected = expected_clocks(pair[0]) - expected_clocks(pair[1]);
                accu_timing_check(result, delta, expected, expected);
            }
        }
    }
    if (p->flags)
        accu_exact(result, p->flags, 0);
}

static void restore(void)
{
    const struct packet *p = &PACKET;
    for (unsigned i = 0; i < 6; ++i)
        (word(DMEM) - 2)[i] = p->saved_dmem[i];
    if (p->version == 3)
        for (unsigned i = 0; i < sizeof imem_pattern / sizeof *imem_pattern; ++i)
            (word(IMEM) - 1)[i] = SP_WITNESS.saved[i];
    accu_vi_stop_scanout();
    for (unsigned i = 1; i < 14; ++i)
        if (i != 4 && vi[i] != p->saved_vi[i])
            vi[i] = p->saved_vi[i];
    vi[0] = p->saved_vi[0];
}

static void finish(struct accu_result *result)
{
    struct packet *p = &PACKET;
    p->elapsed = TICKS_READ() - p->elapsed;
    for (unsigned i = 0; i < 6; ++i)
        if ((word(DMEM) - 2)[i] != p->saved_dmem[i])
            p->flags |= BAD_RESTORE;
    for (unsigned i = 0; i < 14; ++i)
        if (i != 4 && vi[i] != p->saved_vi[i])
            p->flags |= BAD_RESTORE;
    if (p->count != p->expected)
        p->flags |= BAD_SETUP;

    size_t bytes = offsetof(struct packet, rows) + p->count * sizeof(struct row);
    if (p->version == 3) {
        SP_WITNESS.final_status = *word(STATUS_ADDR);
        if (SP_WITNESS.final_status != SP_WITNESS.status)
            p->flags |= BAD_RESTORE;
        for (unsigned i = 0; i < sizeof imem_pattern / sizeof *imem_pattern; ++i) {
            SP_WITNESS.restored[i] = (word(IMEM) - 1)[i];
            if (SP_WITNESS.restored[i] != SP_WITNESS.saved[i])
                p->flags |= BAD_RESTORE;
        }
        memcpy((uint8_t *)p + bytes, &SP_WITNESS, sizeof SP_WITNESS);
        bytes += sizeof SP_WITNESS;
    }
    if (result->kind != ACCU_FAULT) {
        accu_exact(result, p->flags, 0);
        if (!p->flags)
            score(result, p);
    }
    accu_probe_capture(ID, p, bytes);
}

static unsigned ordered(unsigned i, unsigned count, bool reverse)
{
    return reverse ? count - 1 - i : i;
}

/* All phase rotation and mode selection takes place before the installed
   cached caller. Only the patch slots differ within a paired visit. */
static void sweep(struct packet *p, unsigned bytes)
{
    const bool reverse = p->profile && !(p->profile & 1);
    for (unsigned s = 0; s < SINKS; ++s)
        for (unsigned g = 0; g < GAPS; ++g) {
            const unsigned sink = ordered(s, SINKS, reverse);
            const unsigned gap = ordered(g, GAPS, reverse);
            if (!p->profile) {
                const uint8_t *compact = sink == TO_SP ? compact_sp : compact_ram;
                const size_t count = sink == TO_SP ? sizeof compact_sp : sizeof compact_ram;
                if (!memchr(compact, gap, count))
                    continue;
            }
            const unsigned selected = ports(p->profile, sink, gap);
            for (unsigned w = 0; w < WIDTHS; ++w)
                for (unsigned t = 0; t < SUCCESSORS; ++t) {
                    const unsigned width = ordered(w, WIDTHS, reverse);
                    const unsigned successor = ordered(t, SUCCESSORS, reverse);
                    if (!(selected & (1 << successor)))
                        continue;
                    if (successor == CLOSED_RAM && (width != NOP || (gap != 0 && gap != 12)))
                        continue;
                    if (independent(successor) && (width != NOP || gap != GAPS - 1))
                        continue;
                    install(gap, width, successor, bytes);
                    for (unsigned phase = 0; phase < PHASES; ++phase)
                        visit(p, sink, gap, width, successor, ordered(phase, PHASES, reverse));
                }
        }
}

#include "sysad_paired_store.inc"
#include "sysad_store_capacity.inc"
#include "sysad_endpoint_crossing.inc"

static void sysad_width_read(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    C0_WRITE_STATUS(C0_STATUS() & ~0xff01u);
    const unsigned profile = accu_test_argument();
    if (profile == ENDPOINT_FORWARD || profile == ENDPOINT_REVERSE) {
        endpoint_test(result, profile);
        return;
    }
    if (profile >= CAP_DMEM_FORWARD) {
        cap_test(result, profile);
        return;
    }
    if (profile >= PAIR_SAME_FORWARD) {
        pair_test(result, profile);
        return;
    }
    struct packet *p = &PACKET;
    const unsigned bytes = 4 * (accu_swr_end - accu_swr_image);
    *p = (struct packet){.magic = MAGIC, .version = !profile || profile >= IMEM_FORWARD ? 3 : 2,
        .stride = sizeof(struct row), .profile = profile,
        .expected = profile ? ROWS : COMPACT_ROWS, .elapsed = TICKS_READ(),
        .code = SWR_CODE, .store = SWR_CODE + 4 * (accu_swr_store - accu_swr_image),
        .slots = SWR_CODE + 4 * (accu_swr_slots - accu_swr_image)};

    if (bytes > ACCU_cop1_zero_code_BYTES || !accu_guard_rcp_origin(&p->origin) ||
        !(*ri & RI_ENABLE) || accu_refresh_devices_busy()) {
        p->flags = BAD_SETUP;
        accu_exact(result, p->flags, 0);
        accu_probe_capture(ID, p, offsetof(struct packet, rows));
        return;
    }
    for (unsigned i = 0; i < 14; ++i)
        p->saved_vi[i] = vi[i];
    for (unsigned i = 0; i < 6; ++i)
        p->saved_dmem[i] = (word(DMEM) - 2)[i];
    if (p->version == 3) {
        SP_WITNESS = (struct sp_witness){.status = *word(STATUS_ADDR)};
        for (unsigned i = 0; i < sizeof imem_pattern / sizeof *imem_pattern; ++i)
            SP_WITNESS.saved[i] = (word(IMEM) - 1)[i];
    }
    accu_on_cleanup(restore);
    accu_after_cleanup(finish);
    if (p->version == 3)
        for (unsigned i = 0; i < sizeof imem_pattern / sizeof *imem_pattern; ++i) {
            (word(IMEM) - 1)[i] = imem_pattern[i];
            SP_WITNESS.seeded[i] = (word(IMEM) - 1)[i];
            if (SP_WITNESS.seeded[i] != imem_pattern[i])
                p->flags |= BAD_WORD;
        }
    if (!accu_probe_quiet_ntsc_video()) {
        p->flags = BAD_SETUP;
        return;
    }
    p->pending_before = *mi_pending;
    data_cache_hit_writeback_invalidate((void *)((RAM & 0x9fffffffu) - 16), 64);
    data_cache_hit_writeback_invalidate((void *)((PEER & 0x9fffffffu) - 16), 64);
    data_cache_hit_writeback_invalidate((void *)((PEER & 0x9fffffffu) + ROW_DISTANCE), 16);
    *word(RAM + 16) = RAM_SEED;
    *word(PEER) = PEER_SEED;
    *word(PEER + ROW_DISTANCE) = OTHER_SEED;
    sweep(p, bytes);
    p->pending_after = *mi_pending;
    if (accu_refresh_devices_busy() || p->pending_after != p->pending_before || vi[0])
        p->flags |= BAD_SETUP;
}

static const struct accu_parameter_range ranges[] = {
    {FORWARD, REVERSE, 1, "SWR1 full sweep in forward or reverse order"},
    {IMEM_FORWARD, IMEM_REVERSE, 1, "Halted IMEM successor, reciprocal orders"},
    {STATUS_FORWARD, STATUS_REVERSE, 1, "SP_STATUS successor, reciprocal orders"},
    {PAIR_SAME_FORWARD, PAIR_SAME_REVERSE, 1, "Paired SWs to the same sink, reciprocal orders"},
    {PAIR_MIXED_FORWARD, PAIR_MIXED_REVERSE, 1, "Paired SWs to mixed sinks, reciprocal orders"},
    {CAP_DMEM_FORWARD, CAP_DMEM_REVERSE, 1, "SW train to DMEM, reciprocal orders"},
    {CAP_RAM_FORWARD, CAP_RAM_REVERSE, 1, "SW train to a primed RDRAM row, reciprocal orders"},
    {ENDPOINT_FORWARD, ENDPOINT_REVERSE, 1, "Posted word and independent endpoint crossing, reciprocal orders"},
};
static const struct accu_parameters parameters = {.ranges = ranges, .range_count = sizeof ranges / sizeof *ranges};
const struct accu_test_meta accu_meta_4061 = {.parameters = &parameters};

#include "sysad_successor_width.inc"

ACCU_TEST_TABLE(accu_sysad_width_read_tests) = {
    {ID, "cpu.store-width-to-read (CPU clocks)", sysad_width_read,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_RCP_PHASE_ENTRY, .meta = &accu_meta_4061},
    {SRD_ID, "cpu.posted-store-to-read-width (CPU clocks)", sysad_successor_width,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_RCP_PHASE_ENTRY, .meta = &accu_meta_4067},
    {0},
};
