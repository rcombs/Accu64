#include "test_policy.h"
#include "vr4300_reuse.h"
#include "rdram_fixtures.h"
#include "refresh.h"
#include "probe_devices.h"
#include "refresh_hw.h"
#include "count_phase.h"
#include "probe_capture.h"
#include "rdp/rdp_test.h"

#include <inttypes.h>
#include <rdk.h>

enum {
    LINE = 16, CACHE_BYTES = 8192, DISTANT = 65536,
    SLOT_OFFSET = 0x110, REPEATS = 4, COUNT_LIMIT = 1 << 24,
};
enum { TWO_LINE, LOCAL, FAR };
static const uint32_t initial[] = {0x14352ac7u, 0x9a3146d2u};
#define reuse_ram ACCU_SCRATCH_ARRAY(reuse_ram, uint32_t)
ACCU_SCRATCH_CHECK(reuse_ram, ((DISTANT + CACHE_BYTES + SLOT_OFFSET + 2 * LINE) / 4) * sizeof(uint32_t), CACHE_BYTES);
static volatile uint32_t *const reuse_vi = (void *)0xa4400000;
static volatile uint32_t *const reuse_sp = (void *)0xa4040010;
static volatile uint32_t *const reuse_dpc = (void *)0xa410000c;
static volatile uint32_t *const reuse_ai = (void *)0xa4500004;
static volatile uint32_t *const reuse_pi = (void *)0xa4600010;
static volatile uint32_t *const reuse_si = (void *)0xa4800018;
static uint32_t saved_vi;
static struct refresh_vi_horizontal reuse_horizontal;

struct reuse_sample {
    uint32_t count, observed[4], backing[2], after_flush[2];
    uint32_t edge_lo, edge_hi, start;
};

struct reuse_prefix_sample {
    struct reuse_sample ring;
    uint32_t origin, counts[6], ri;
};

struct reuse_distance_sample {
    struct reuse_prefix_sample base;
    uint32_t ri_before, ri_end;
};

_Static_assert(offsetof(struct reuse_sample, backing) == 20 &&
               offsetof(struct reuse_sample, after_flush) == 28 &&
               offsetof(struct reuse_sample, edge_lo) == 36, "Reuse assembly record");
_Static_assert(offsetof(struct reuse_prefix_sample, origin) == REUSE_SHORT_ORIGIN &&
               offsetof(struct reuse_prefix_sample, counts) == REUSE_SHORT_COUNTS &&
               offsetof(struct reuse_prefix_sample, ri) == REUSE_SHORT_RI, "Reuse prefix assembly record");
_Static_assert(offsetof(struct reuse_distance_sample, ri_before) == REUSE_DISTANCE_RI_BEFORE &&
               offsetof(struct reuse_distance_sample, ri_end) == REUSE_DISTANCE_RI_END,
               "Reuse distance assembly record");
_Static_assert(SLOT_OFFSET % 64 == LINE, "Assembly clears the three adjacent ring indices");

struct reuse_arm {
    unsigned geometry, shift;
};

struct reuse_trace {
    unsigned count;
    uint32_t address[2][4];
    struct reuse_sample samples[REPEATS][2];
};

static struct reuse_trace traces[REUSE_LAST - REUSE_FIRST + 1] __attribute__((aligned(16)));
static struct reuse_trace cadence_trace __attribute__((aligned(16)));

static struct reuse_trace *reuse_trace(unsigned index)
{
    return accu_refresh_cadence_total ? &cadence_trace : &traces[index];
}

extern void accu_reuse_clean(uint32_t *, volatile struct reuse_sample *);
extern void accu_reuse_dirty(uint32_t *, volatile struct reuse_sample *);
typedef void reuse_phased_worker(uint32_t *, volatile struct reuse_sample *, unsigned, unsigned);
extern reuse_phased_worker accu_reuse_clean_prefix, accu_reuse_dirty_prefix;
extern reuse_phased_worker accu_reuse_clean_distance, accu_reuse_dirty_distance;

static void restore_vi(void)
{
    *reuse_vi = saved_vi;
}

static void restore_reuse_vi(void)
{
    refresh_vi_restore_horizontal(&reuse_horizontal);
    restore_vi();
}

static void write_word(uint32_t *address, uint32_t value)
{
    volatile uint32_t *ram = UncachedAddr(address);
    *ram = value;
}

static uint32_t read_word(const uint32_t *address)
{
    volatile const uint32_t *ram = UncachedAddr(address);
    return *ram;
}

static void flush_lines(uint32_t *const addr[4])
{
    for (unsigned i = 0; i < 4; ++i)
        data_cache_hit_writeback_invalidate((void *)((uintptr_t)addr[i] & ~(LINE - 1u)), LINE);
}

static void reuse_ring(struct reuse_arm arm, uint32_t *nodes[4], volatile uint32_t address[4])
{
    uint32_t *const slot = reuse_ram + SLOT_OFFSET / 4;
    uint32_t *const other = slot + CACHE_BYTES / 4;
    uint32_t *const a = slot + arm.shift / 4;
    unsigned third_offset = arm.geometry == FAR ? DISTANT : 0;
    uint32_t *const c = arm.geometry == TWO_LINE ? a + 1 : slot - LINE / 4 + third_offset / 4;
    uint32_t *const d = arm.geometry == TWO_LINE ? other + 1 : other - LINE / 4 + third_offset / 4;

    nodes[0] = a;
    nodes[1] = c;
    nodes[2] = other;
    nodes[3] = d;

    flush_lines(nodes);
    for (unsigned i = 0; i < 4; ++i) {
        address[i] = (uintptr_t)nodes[i];
        write_word(nodes[i], (uintptr_t)nodes[(i + 1) & 3]);
    }
    write_word(a + 2, initial[0]);
    write_word(other + 2, initial[1]);
}

static uint32_t sample(struct reuse_arm arm, bool dirty, volatile struct reuse_sample *out,
                       volatile uint32_t address[4], unsigned length, unsigned phase,
                       reuse_phased_worker *worker)
{
    uint32_t *nodes[4];
    reuse_ring(arm, nodes, address);
    uint32_t *const a = nodes[0], *const other = nodes[2];
    *out = (struct reuse_sample){0};
    __asm__ volatile("sync" ::: "memory");

    if (worker)
        worker(a, out, length, phase);
    else
        (dirty ? accu_reuse_dirty : accu_reuse_clean)(a, out);

    flush_lines(nodes);
    out->after_flush[0] = read_word(a + 2);
    out->after_flush[1] = read_word(other + 2);
    uint32_t failed = 0;
    for (unsigned i = 0; i < 4; ++i) {
        failed |= (uint32_t)(out->observed[i] != (uintptr_t)nodes[i]) << i;
        failed |= (uint32_t)(read_word(nodes[i]) != (uintptr_t)nodes[(i + 1) & 3]) << 4;
    }
    uint32_t backing_a = dirty && !arm.shift ? 1 : initial[0];
    /* The penultimate B stamp is visible here on the N64. The final B
     * stamp becomes visible after the explicit flush. */
    uint32_t backing_b = dirty && !arm.shift && length > 1 ? 0x8002 : initial[1];
    failed |= (uint32_t)(out->backing[0] != backing_a || out->backing[1] != backing_b) << 5;
    failed |= (uint32_t)(out->after_flush[0] != (dirty ? 1u : initial[0]) ||
                         out->after_flush[1] != (dirty ? 0x8001u : initial[1])) << 6;
    const uint32_t age = out->start - out->edge_hi;
    failed |= (uint32_t)(!out->count || out->count >= COUNT_LIMIT ||
                         out->edge_hi - out->edge_lo > 128 || age < 192 ||
                         age > (length == REUSE_ITERATIONS ? 200u : 256u)) << 7;
    return failed;
}

static inline __attribute__((always_inline)) bool claim_quiet_bus(struct accu_result *result)
{
    uint32_t sr;
    __asm__ volatile("mfc0 %0,$12" : "=r"(sr));
    __asm__ volatile("mtc0 %0,$12; nop; nop; nop" :: "r"(sr & ~1u) : "memory");
    if ((*reuse_sp & 0xfu) != 1 || (*reuse_dpc & 0x740u) ||
        *reuse_ai || (*reuse_pi & 3u) || (*reuse_si & 3u)) {
        accu_skip(result, 1);
        return false;
    }
    saved_vi = *reuse_vi;
    accu_on_cleanup(restore_vi);
    *reuse_vi = 0;
    __asm__ volatile("sync" ::: "memory");
    return true;
}

enum { REUSE_PREFIX = 1, PREFIX_ROWS = 2 * 2 * 6 * 4 };
struct reuse_prefix_row {
    uint32_t order, length, phase, arm, flags, cycles, address[4];
    struct reuse_prefix_sample sample;
};
struct reuse_prefix_packet {
    uint32_t magic, version, count, id;
    struct reuse_prefix_row rows[PREFIX_ROWS];
};
#define REUSE_PREFIX_PACKET (*(struct reuse_prefix_packet *)ACCU_SCRATCH(probe_packet))
_Static_assert(sizeof REUSE_PREFIX_PACKET <= ACCU_probe_packet_BYTES, "Reuse prefix capture");

static void restore_walk(void);

static void capture_prefix(struct accu_result *result)
{
    (void)result;
    const struct reuse_prefix_packet *p = &REUSE_PREFIX_PACKET;
    accu_probe_capture(p->id, p, offsetof(struct reuse_prefix_packet, rows) + p->count * sizeof p->rows[0]);
}

static unsigned reuse_prefix_cycles(bool dirty, unsigned arm, unsigned length, unsigned phase)
{
    const unsigned residue = phase % 3;
    const unsigned extra = length - 1;
    if (!dirty)
        return 90 - (residue == 1) + extra * (arm ? 93 : 10);
    /* The first dirty recurrence costs 123 clocks. The following
       recurrences include three more clocks with the conflicting ring. */
    return 96 - residue + (arm ? 126 * extra - 3 * (extra != 0) : 11 * extra);
}

static void reuse_prefix_case(struct accu_result *result, unsigned id, bool dirty, const struct reuse_arm arms[2])
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    if (!claim_quiet_bus(result))
        return;
    accu_probe_save_video();
    accu_on_cleanup(restore_walk);
    uint32_t origin;
    if (!accu_probe_quiet_ntsc_video() || !accu_rdp_entry_phase(&origin)) {
        accu_exact(result, 1, 0);
        return;
    }

    struct reuse_prefix_packet *const p = &REUSE_PREFIX_PACKET;
    data_cache_hit_writeback_invalidate(p, sizeof *p);
    volatile struct reuse_prefix_packet *const out = UncachedAddr(p);
    out->magic = 0x52555031; /* RUP1 */
    out->version = 1;
    out->id = id;
    out->count = 0;
    accu_after_cleanup(capture_prefix);
    uint32_t flags = 0;
    accu_exact(result, 0, 0);
    for (unsigned order = 0; order < 2; ++order)
        for (unsigned i = 0; i < PREFIX_ROWS / 2; ++i) {
            const unsigned cell = order ? PREFIX_ROWS / 2 - 1 - i : i;
            const unsigned phase = cell / 2 % 6, arm = cell % 2, length = 1 + cell / 12;
            volatile struct reuse_prefix_row *const r = &out->rows[out->count++];
            r->order = order;
            r->length = length;
            r->phase = phase;
            r->arm = arm;
            r->sample.origin = origin;
            r->sample.ri = 0;
            r->flags = sample(arms[arm], dirty, &r->sample.ring, r->address, length, phase,
                              dirty ? accu_reuse_dirty_prefix : accu_reuse_clean_prefix);
            uint32_t cycles = 0;
            const volatile uint32_t *const stamp = r->sample.counts;
            const uint32_t half = stamp[1] - stamp[0] - 1;
            if (!accu_count_phase_cycles(stamp, &cycles) ||
                (2 * ((stamp[2] - origin) % 3) + half) % 6 != phase ||
                (r->sample.ri & 0x30000) != 0x30000 ||
                stamp[5] - r->sample.ring.edge_lo >= 1000)
                r->flags |= 0x100;
            r->cycles = r->flags & 0x100 ? 0 : cycles;
            flags |= r->flags;
            if (!r->flags) {
                const unsigned expected = reuse_prefix_cycles(dirty, arm, length, phase);
                accu_timing_check(result, cycles, expected, expected);
            }
        }
    if (flags)
        accu_exact(result, flags, 0);
}

#include "vr4300_reuse_distance.inc"
#include "vr4300_reuse_cut.inc"

static void reuse_case(struct accu_result *result, unsigned index)
{
    const bool locality = index >= 6;
    const bool dirty = locality ? index == 7 : index >= 3;
    const unsigned geometry = TWO_LINE + index % 3;
    const struct reuse_arm arms[] = {
        {locality ? LOCAL : geometry, locality ? 0 : LINE},
        {locality ? FAR : geometry, 0},
    };

    const unsigned profile = accu_test_argument();
    if (index == REUSE_LAST - REUSE_FIRST && (profile == RUC_FORWARD || profile == RUC_REVERSE)) {
        reuse_cut_case(result, profile);
        return;
    }
    if (profile == REUSE_PREFIX) {
        if (dirty && (locality || geometry != TWO_LINE))
            reuse_distance_case(result, REUSE_FIRST + index, arms);
        else
            reuse_prefix_case(result, REUSE_FIRST + index, dirty, arms);
        return;
    }

    struct reuse_trace *const buffer = reuse_trace(index);
    volatile struct reuse_trace *const trace = UncachedAddr(buffer);
    data_cache_hit_writeback_invalidate(buffer, sizeof *buffer);
    trace->count = 0;

    if (!claim_quiet_bus(result))
        return;
    accu_on_cleanup(restore_reuse_vi);
    refresh_vi_match_ntsc(&reuse_horizontal, accu_refresh_cadence_total);
    if (accu_refresh_cadence_total)
        accu_refresh_cadence_witness();

    int32_t paired[REPEATS];
    uint32_t failed = 0;
    for (unsigned n = 0; n < REPEATS; ++n) {
        for (unsigned i = 0; i < 2; ++i) {
            unsigned arm = i ^ (n & 1);
            failed |= sample(arms[arm], dirty, &trace->samples[n][arm],
                             trace->address[arm], REUSE_ITERATIONS, 0, NULL) << (arm * 8);
        }
        trace->count = n + 1;
        paired[n] = (int32_t)trace->samples[n][1].count - (int32_t)trace->samples[n][0].count;
    }

    if (failed)
        accu_exact(result, failed, 0);
    else {
        /* TAS-Mini paired centers, in Count before scaling. */
        static const int32_t center[] = {
            172032, 142848, 173888, 238432, 279744, 279744, 31040, 0,
        };
        int32_t margin = index == 7 ? 128 : 256;
        for (unsigned n = 0; n < REPEATS; ++n)
            accu_timing_check(result, 2 * paired[n], 2 * (center[index] - margin),
                              2 * (center[index] + margin));
    }
}

enum { PARSE, WALK, WALK_PHASES, WALK_ARMS = 4 };
struct walk_sample { uint32_t count, signature, end, start, edge_lo, edge_hi; };
_Static_assert(sizeof(struct walk_sample) == 24, "walk sampler output");
struct walk_trace {
    uint32_t base[2][2];
    struct walk_sample phase[WALK_PHASES][REPEATS][WALK_ARMS];
    unsigned runs;
};
static struct walk_trace cpu_walk_trace
    __attribute__((section(".gnu.linkonce.b.accu64_cpu_walk")));

extern void accu_cpu_walk_parse(uint32_t *, uint32_t *, struct walk_sample *);
extern const char accu_cpu_walk_parse_end[];
extern void accu_cpu_parse_gate(uint32_t *, uint32_t *, struct walk_sample *, unsigned);
extern void accu_cpu_weighted_gate(uint32_t *, struct walk_sample *, unsigned, unsigned);

extern void accu_cpu_weighted_walk(uint32_t *, struct walk_sample *);

static void restore_walk(void)
{
    accu_probe_restore_video();
    restore_vi();
}

static unsigned link_next(unsigned node, bool grouped)
{
    if (!grouped)
        return (node + 1) & (CPU_WALK_NODES - 1);
    return node < CPU_WALK_NODES - 2 ? node + 2 : (node ^ 1) & 1;
}

static uint32_t *walk_node(uint32_t *const banks[2], unsigned i)
{
    return banks[i & 1] + (i / 2) * (2 * LINE / 4);
}

static uint32_t walk_weight(unsigned i)
{
    return 0x78a25931u ^ (0x5193u * i);
}

static uint32_t walk_tag(unsigned i)
{
    return 0xc01d0000u + i * 0x1247u;
}

static uint32_t stage_walk(uint32_t *const banks[2], bool grouped, bool parser)
{
    uint32_t expected[CPU_WALK_NODES];
    uint32_t sum = 0;
    for (unsigned i = 0; i < CPU_WALK_NODES; ++i) {
        uint32_t *const node = walk_node(banks, i);
        const uint32_t op = (i * 13 + 3) & 7, weight = walk_weight(i);
        const uint32_t tag = walk_tag(i);
        data_cache_hit_writeback_invalidate(node, LINE);
        write_word(node, (uintptr_t)walk_node(banks, link_next(i, grouped)));
        write_word(node + 1, op);
        write_word(node + 2, weight);
        write_word(node + 3, tag);
        expected[i] = (weight << op) ^ tag;
        sum += expected[i];
    }
    __asm__ volatile("sync" ::: "memory");

    if (parser)
        return sum;
    uint32_t sequence = 0;
    for (unsigned n = 0, i = 0; n < CPU_WALK_STEPS; ++n, i = link_next(i, grouped))
        sequence = ((sequence << 3) | (sequence >> 29)) + expected[i];
    return sequence;
}

enum { WALK_PREFIX = 1 };
static const uint8_t walk_checkpoints[] = {1, 2, 3, 63, 64, 65, 66};
enum { WALK_PARSER_GROUPS = 2, WALK_ISSUE_PHASES = 6,
       WALK_PARSER_CELLS = WALK_PARSER_GROUPS * 2,
       WALK_PREFIX_CELLS = WALK_PARSER_CELLS + WALK_ARMS * sizeof walk_checkpoints,
       WALK_PREFIX_ROWS = 2 * WALK_ISSUE_PHASES * WALK_PREFIX_CELLS };

struct walk_prefix_sample {
    uint32_t origin, length, count[6], edge[2], trained, signature, end, ri;
};
struct walk_prefix_work {
    struct walk_prefix_sample sample;
    uint64_t saved[9];
};
struct walk_prefix_row {
    uint32_t order, kind, arm, phase, flags, cycles;
    struct walk_prefix_sample sample;
};
struct walk_prefix_packet {
    uint32_t magic, version, complete, expected;
    struct walk_prefix_row rows[WALK_PREFIX_ROWS];
};
#define WALK_PREFIX_PACKET (*(struct walk_prefix_packet *)ACCU_SCRATCH(probe_packet))
_Static_assert(sizeof(struct walk_prefix_sample) == 56 &&
               offsetof(struct walk_prefix_sample, count) == 8 &&
               offsetof(struct walk_prefix_sample, edge) == 32 &&
               offsetof(struct walk_prefix_sample, ri) == 52 &&
               sizeof(struct walk_prefix_work) == 128 &&
               sizeof WALK_PREFIX_PACKET <= ACCU_probe_packet_BYTES, "Traversal prefix ABI");
_Static_assert(0x1000 >= SLOT_OFFSET + CPU_WALK_NODES / 2 * (2 * LINE) + LINE,
               "Prefix output avoids both sets of node indices");
extern void accu_cpu_parser_prefix(uint32_t *, uint32_t *, struct walk_prefix_work *, unsigned);
extern void accu_cpu_weighted_prefix(uint32_t *, uint32_t *, struct walk_prefix_work *, unsigned);

static uint32_t walk_prefix_signature(unsigned steps, bool parser, bool grouped, unsigned *next)
{
    uint32_t signature = 0;
    unsigned i = 0;
    for (unsigned n = 0; n < steps; ++n) {
        const uint32_t value = (walk_weight(i) << ((i * 13 + 3) & 7)) ^ walk_tag(i);
        if (!parser)
            signature = (signature << 3) | (signature >> 29);
        signature += value;
        i = link_next(i, grouped);
    }
    *next = i;
    return signature;
}

static void capture_walk_prefix(struct accu_result *result)
{
    (void)result;
    struct walk_prefix_packet *const p = &WALK_PREFIX_PACKET;
    accu_probe_capture(CPU_WALK_ID, p, offsetof(struct walk_prefix_packet, rows) + p->complete * sizeof p->rows[0]);
}

static unsigned walk_prefix_clocks(const struct walk_prefix_row *r)
{
    const unsigned length = r->sample.length, residue = r->phase % 3;
    if (r->kind == PARSE) {
        static const uint16_t conflict[WALK_PARSER_GROUPS][3] = {{817, 816, 816}, {1637, 1636, 1635}};
        return r->arm ? conflict[length - 1][residue] : 4 + 116 * length;
    }
    if (!(r->arm & 1))
        return 3 + 14 * length;
    if (length == 1)
        return 54 - (residue != 0);
    if (!(r->arm & 2))
        return 57 * length - 2 - residue;
    /* The 65th step enters the other bank. These are the individual
       checked cuts, including the final link load in the branch slot. */
    static const uint16_t grouped[] = {54, 105, 156, 3222, 3273, 3331, 3381};
    for (unsigned i = 1; i < sizeof walk_checkpoints; ++i)
        if (length == walk_checkpoints[i])
            return grouped[i] - residue;
    return 0;
}

static void walk_prefix_case(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    uint32_t origin;
    if (!accu_rdp_entry_phase(&origin)) {
        accu_exact(result, 1, 0);
        return;
    }

    struct walk_prefix_packet *const p = &WALK_PREFIX_PACKET;
    p->magic = 0x57505231; /* WPR1 */
    p->version = 2;
    p->complete = 0;
    p->expected = WALK_PREFIX_ROWS;
    accu_after_cleanup(capture_walk_prefix);
    uint32_t failed = 0;
    uint32_t *const home = reuse_ram + SLOT_OFFSET / 4;
    struct walk_prefix_work *const work = (void *)(reuse_ram + 0x1000 / 4);
    for (unsigned order = 0; order < 2; ++order)
        for (unsigned i = 0; i < WALK_PREFIX_ROWS / 2; ++i) {
            const unsigned step = order ? WALK_PREFIX_ROWS / 2 - 1 - i : i;
            const unsigned phase = step % WALK_ISSUE_PHASES;
            const unsigned cell = step / WALK_ISSUE_PHASES;
            const bool parser = cell < WALK_PARSER_CELLS;
            const unsigned arm = cell % (parser ? 2 : WALK_ARMS);
            const bool grouped = arm & 2;
            const unsigned length = parser ? 1 + cell / 2 : walk_checkpoints[(cell - WALK_PARSER_CELLS) / WALK_ARMS];
            uint32_t *const banks[] = {home, home + (CACHE_BYTES + ((arm & 1) ? 0 : LINE)) / 4};
            const uint32_t trained = stage_walk(banks, grouped, parser);
            unsigned next;
            const uint32_t expected = walk_prefix_signature(parser ? length * 16 : length, parser, grouped, &next);
            const uintptr_t end = (uintptr_t)(parser ? banks[0] + length * 256 / 4 : walk_node(banks, next));
            work->sample = (struct walk_prefix_sample){.origin = origin, .length = length};
            (parser ? accu_cpu_parser_prefix : accu_cpu_weighted_prefix)(banks[0], banks[1], work, phase);
            struct walk_prefix_row *const r = &p->rows[p->complete++];
            *r = (struct walk_prefix_row){.order = order, .kind = parser ? PARSE : WALK,
                                          .arm = arm, .phase = phase, .sample = work->sample};
            const uint32_t *const stamp = r->sample.count;
            const unsigned half = stamp[1] - stamp[0] - 1;
            const uint32_t age = stamp[2] - r->sample.edge[1];
            if (!accu_count_phase_cycles(stamp, &r->cycles) ||
                (2 * ((stamp[2] - origin) % 3) + half) % WALK_ISSUE_PHASES != phase ||
                !r->sample.edge[1] || r->sample.edge[1] - r->sample.edge[0] > 128 ||
                age < 192 || age > 256 || stamp[5] - r->sample.edge[0] >= 2600 ||
                (r->sample.ri & 0x30000) != 0x30000)
                r->flags |= 1;
            if (r->sample.trained != trained || r->sample.signature != expected || r->sample.end != end)
                r->flags |= 2;
            failed |= r->flags;
        }
    accu_exact(result, failed, 0);
    if (!failed)
        for (unsigned i = 0; i < p->complete; ++i) {
            const struct walk_prefix_row *const r = &p->rows[i];
            const unsigned expected = walk_prefix_clocks(r);
            accu_timing_check(result, r->cycles, expected, expected);
        }
}

/* Compare walks at the same reuse distance. Revisiting a line after a conflicting
 * access can cost both a refill and a writeback if the displaced line was dirty. */
static void walk_deltas(const struct walk_sample s[WALK_ARMS], int32_t delta[WALK_ARMS])
{
    delta[0] = (int32_t)s[1].count - (int32_t)s[0].count;
    delta[1] = (int32_t)s[3].count - (int32_t)s[2].count;
    delta[2] = (int32_t)s[2].count - (int32_t)s[0].count;
    delta[3] = (int32_t)s[3].count - (int32_t)s[1].count;
}

static void walk_case(struct accu_result *result)
{
    memset(&cpu_walk_trace, 0, sizeof cpu_walk_trace);
    if (!claim_quiet_bus(result))
        return;
    accu_probe_save_video();
    accu_on_cleanup(restore_walk);
    if (!(get_tv_type() == TV_NTSC ? accu_probe_quiet_ntsc_video() : accu_probe_quiet_video())) {
        accu_exact(result, 1, 0);
        return;
    }
    if (accu_test_argument() == WALK_PREFIX) {
        walk_prefix_case(result);
        return;
    }

    uint32_t failed = 0;
    uint32_t *const home = reuse_ram + SLOT_OFFSET / 4;
    for (unsigned n = 0; n < REPEATS; ++n) {
        const unsigned delay = n == 1 || n == 2 ? 800 : 160;
        for (unsigned phase = PARSE; phase < WALK_PHASES; ++phase) {
            for (unsigned i = 0; i < WALK_ARMS; ++i) {
                const unsigned arm = (n + i) % WALK_ARMS;
                const bool conflict = arm & 1, cold_or_grouped = arm & 2;
                uint32_t *const banks[] = {home, home + (CACHE_BYTES + (conflict ? 0 : LINE)) / 4};
                cpu_walk_trace.base[conflict][0] = (uintptr_t)banks[0];
                cpu_walk_trace.base[conflict][1] = (uintptr_t)banks[1];
                const uint32_t expected = stage_walk(banks, phase == WALK && cold_or_grouped, phase == PARSE);
                /* Spare cache lines outside the 0x110..0x91f node indices. */
                struct walk_sample *const warm = (void *)(reuse_ram + 0x1000 / 4);
                struct walk_sample *const measured = warm + 1;
                uintptr_t expected_end = (uintptr_t)home;
                if (phase == PARSE) {
                    accu_cpu_walk_parse(banks[0], banks[1], warm);
                    if (cold_or_grouped) {
                        const uintptr_t code = (uintptr_t)accu_cpu_walk_parse;
                        inst_cache_hit_invalidate((void *)code, (uintptr_t)accu_cpu_walk_parse_end - code);
                    }
                    accu_cpu_parse_gate(banks[0], banks[1], measured, delay);
                    expected_end += CPU_WALK_NODES / 2 * (2 * LINE);
                } else {
                    accu_cpu_weighted_walk(home, warm);
                    accu_cpu_weighted_gate(home, measured, 0, delay);
                }
                cpu_walk_trace.phase[phase][n][arm] = *measured;
                const unsigned width = measured->edge_hi - measured->edge_lo;
                const unsigned age = measured->start - measured->edge_hi;
                if (!width || width > 64 || age < delay || age > delay + (cold_or_grouped && phase == PARSE ? 96 : 24))
                    failed |= 1u << 16;
                if (!measured->count || warm->signature != expected || measured->signature != expected ||
                    measured->end != expected_end || warm->end != expected_end)
                    failed |= 1u << (phase * WALK_ARMS + arm);
            }
        }
        /* Count windows for the paired effects on the authored schedules. */
        static const int32_t minimum[WALK_PHASES][WALK_ARMS] = {
            {2820, 2810, 316, 285}, {89165, 77265, -2, -11970},
        };
        static const int32_t maximum[WALK_PHASES][WALK_ARMS] = {
            {2898, 2890, 330, 365}, {89270, 77440, 2, -11760},
        };
        for (unsigned phase = PARSE; phase < WALK_PHASES; ++phase) {
            int32_t delta[WALK_ARMS];
            walk_deltas(cpu_walk_trace.phase[phase][n], delta);
            for (unsigned i = 0; i < WALK_ARMS; ++i)
                if (!accu_timing_in_range(delta[i], minimum[phase][i], maximum[phase][i]))
                    failed |= 1u << (8 + phase * WALK_ARMS + i);
        }
        cpu_walk_trace.runs = n + 1;
    }

    data_cache_hit_writeback(&cpu_walk_trace, sizeof cpu_walk_trace);
    accu_exact_scored(result, failed, UINT32_C(0xff00));
}

static void emit_cpu_walk(struct text_chunk *chunk, reuse_text_line emit)
{
    const struct walk_trace *t = &cpu_walk_trace;
    if (!t->runs)
        return;
    for (unsigned i = 0; i < 2; ++i)
        emit(chunk, "ACCU64/1 CPUWALKADDR 1018 %u %08x %08x\n", i, t->base[i][0], t->base[i][1]);
    for (unsigned phase = PARSE; phase < WALK_PHASES; ++phase)
        for (unsigned n = 0; n < t->runs; ++n) {
            const struct walk_sample *s = t->phase[phase][n];
            for (unsigned arm = 0; arm < WALK_ARMS; ++arm)
                emit(chunk, "ACCU64/1 CPUWALKROW 1018 %u %u %u %u %08x %08x\n",
                     phase, n, arm, s[arm].count, s[arm].signature, s[arm].end);
            int32_t delta[WALK_ARMS];
            for (unsigned arm = 0; arm < WALK_ARMS; ++arm)
                emit(chunk, "ACCU64/1 CPUWALKOPEN 1018 %u %u %u %08x %08x %08x\n",
                     phase, n, arm, s[arm].edge_lo, s[arm].edge_hi, s[arm].start);
            walk_deltas(s, delta);
            emit(chunk, "ACCU64/1 CPUWALKDELTA 1018 %u %u %+d %+d %+d %+d\n", phase, n,
                 delta[0], delta[1], delta[2], delta[3]);
        }
}

void accu_reuse_emit(unsigned id, struct text_chunk *chunk, reuse_text_line emit)
{
    if (id == CPU_WALK_ID) {
        emit_cpu_walk(chunk, emit);
        return;
    }
    if (id < REUSE_FIRST || id > REUSE_LAST)
        return;
    volatile const struct reuse_trace *const trace = UncachedAddr(reuse_trace(id - REUSE_FIRST));

    if (!trace->count)
        return;
    for (unsigned arm = 0; arm < 2; ++arm) {
        volatile const uint32_t *a = trace->address[arm];
        emit(chunk, "ACCU64/1 REUSEADDR %u %u %08" PRIx32 " %08" PRIx32 " %08" PRIx32
                    " %08" PRIx32 "\n", id, arm, a[0], a[1], a[2], a[3]);
    }
    for (unsigned n = 0; n < trace->count; ++n) {
        for (unsigned arm = 0; arm < 2; ++arm) {
            volatile const struct reuse_sample *s = &trace->samples[n][arm];
            emit(chunk, "ACCU64/1 REUSEEDGE %u %u %u %" PRIu32 " %" PRIu32 " %" PRIu32 "\n", id, n, arm,
                 s->edge_lo, s->edge_hi, s->start);
            emit(chunk, "ACCU64/1 REUSEROW %u %u %u %" PRIu32
                        " %08" PRIx32 " %08" PRIx32 " %08" PRIx32 " %08" PRIx32
                        " %08" PRIx32 " %08" PRIx32 " %08" PRIx32 " %08" PRIx32 "\n",
                 id, n, arm, s->count, s->observed[0], s->observed[1], s->observed[2], s->observed[3],
                 s->backing[0], s->backing[1], s->after_flush[0], s->after_flush[1]);
        }
        emit(chunk, "ACCU64/1 REUSEDELTA %u %u %+" PRId32 "\n", id, n,
             (int32_t)trace->samples[n][1].count - (int32_t)trace->samples[n][0].count);
    }
}

#define REUSE_CASES(X) \
    X(0, "clean.pair") X(1, "clean.local") X(2, "clean.distant") \
    X(3, "dirty.pair") X(4, "dirty.local") X(5, "dirty.distant") \
    X(6, "clean.distance") X(7, "dirty.distance")
#define DEFINE(n, name) static void reuse_##n(struct accu_result *r) { reuse_case(r, n); }
REUSE_CASES(DEFINE)
#undef DEFINE

void accu_vr4300_reuse_report(unsigned, const struct accu_result *, struct text_chunk *, accu_text_line);

static uint32_t accu_cpu_traversal_enabled = 0;

static const struct accu_catalog_setting setting_1018 = {"CPU traversal", "CPU_TRAVERSAL", (uint32_t *)&accu_cpu_traversal_enabled, 1};

extern const struct accu_trace_action accu_refresh_cadence_action;

static const struct accu_parameter_range prefix_ranges[] = {{REUSE_PREFIX, REUSE_PREFIX, 1, "Quiet ring prefixes"}};
static const struct accu_parameters prefix_parameters = {.ranges = prefix_ranges, .range_count = 1};
static const struct accu_parameter_range distance_ranges[] = {{REUSE_PREFIX, REUSE_PREFIX, 1, "Phased clean and dirty distance prefixes"}};
static const struct accu_parameters distance_parameters = {.ranges = distance_ranges, .range_count = 1};
static const struct accu_parameter_range cut_ranges[] = {
    {REUSE_PREFIX, RUC_REVERSE, 1, "Phased clean and dirty distance prefixes"},
};
static const struct accu_parameters cut_parameters = {.ranges = cut_ranges, .range_count = 1};

const struct accu_test_meta accu_meta_1010 = {
    .trace = &accu_refresh_cadence_action, .parameters = &prefix_parameters
};

const struct accu_test_meta accu_meta_1011 = {
    .trace = &accu_refresh_cadence_action
};

const struct accu_test_meta accu_meta_1012 = {
    .trace = &accu_refresh_cadence_action
};

const struct accu_test_meta accu_meta_1013 = {
    .trace = &accu_refresh_cadence_action, .parameters = &prefix_parameters
};

const struct accu_test_meta accu_meta_1014 = {
    .trace = &accu_refresh_cadence_action, .parameters = &distance_parameters
};

const struct accu_test_meta accu_meta_1015 = {
    .trace = &accu_refresh_cadence_action, .parameters = &distance_parameters
};

const struct accu_test_meta accu_meta_1016 = {
    .trace = &accu_refresh_cadence_action
};

const struct accu_test_meta accu_meta_1017 = {
    .trace = &accu_refresh_cadence_action, .parameters = &cut_parameters
};

static const struct accu_parameter_range walk_ranges[] = {{WALK_PREFIX, WALK_PREFIX, 1, "Quiet traversal checkpoints"}};
static const struct accu_parameters walk_parameters = {.ranges = walk_ranges, .range_count = 1};
const struct accu_test_meta accu_meta_1018 = {
    .catalog = &setting_1018,
    .catalog_modes = 2,
    .parameters = &walk_parameters,
};

ACCU_TEST_TABLE(accu_reuse_tests) = {
    {REUSE_FIRST + 0, "dcache.reuse." "clean.pair", reuse_0, .emit = accu_vr4300_reuse_report, .flags = ACCU_TEST_QUIET | ACCU_TEST_CADENCE_TRACE, .meta = &accu_meta_1010},
    {REUSE_FIRST + 1, "dcache.reuse." "clean.local", reuse_1, .emit = accu_vr4300_reuse_report, .flags = ACCU_TEST_QUIET | ACCU_TEST_CADENCE_TRACE, .meta = &accu_meta_1011},
    {REUSE_FIRST + 2, "dcache.reuse." "clean.distant", reuse_2, .emit = accu_vr4300_reuse_report, .flags = ACCU_TEST_QUIET | ACCU_TEST_CADENCE_TRACE, .meta = &accu_meta_1012},
    {REUSE_FIRST + 3, "dcache.reuse." "dirty.pair", reuse_3, .emit = accu_vr4300_reuse_report, .flags = ACCU_TEST_QUIET | ACCU_TEST_CADENCE_TRACE, .meta = &accu_meta_1013},
    {REUSE_FIRST + 4, "dcache.reuse." "dirty.local", reuse_4, .emit = accu_vr4300_reuse_report, .flags = ACCU_TEST_QUIET | ACCU_TEST_CADENCE_TRACE, .meta = &accu_meta_1014},
    {REUSE_FIRST + 5, "dcache.reuse." "dirty.distant", reuse_5, .emit = accu_vr4300_reuse_report, .flags = ACCU_TEST_QUIET | ACCU_TEST_CADENCE_TRACE, .meta = &accu_meta_1015},
    {REUSE_FIRST + 6, "dcache.reuse." "clean.distance", reuse_6, .emit = accu_vr4300_reuse_report, .flags = ACCU_TEST_QUIET | ACCU_TEST_CADENCE_TRACE, .meta = &accu_meta_1016},
    {REUSE_FIRST + 7, "dcache.reuse." "dirty.distance", reuse_7, .emit = accu_vr4300_reuse_report, .flags = ACCU_TEST_QUIET | ACCU_TEST_CADENCE_TRACE, .meta = &accu_meta_1017},
    {CPU_WALK_ID, "cpu.parser-and-weighted-traversal", walk_case, .emit = accu_vr4300_reuse_report, .flags = ACCU_TEST_QUIET, .meta = &accu_meta_1018},
    {0},
};

void accu_vr4300_reuse_report(unsigned id, const struct accu_result *r, struct text_chunk *chunk, accu_text_line line)
{
    if (r->kind == ACCU_SKIPPED || r->kind == ACCU_PENDING)
        return;
    accu_reuse_emit(id, chunk, line);
}
