#include "probe_capture.h"
#include "probe_devices.h"
#include "rdp_external_freeze_layout.h"
#include "rdp_test.h"
#include "scratch_code.h"
#include "test_policy.h"

#include <rdk.h>
#include <string.h>

enum { ID = 2485, MAGIC = 0x46455031 }; /* FEP1 */
enum { COMPACT, EXTERNAL, PILOT, INSTALLED, SINGLE_EXTERNAL, SINGLE_INSTALLED };
enum { CURRENT_FIRST, START_FIRST, END_FIRST, ORDERS };
enum { PLACEMENTS = 2, OPENINGS = 2, VISITS = 2, PER_VISIT = PLACEMENTS * OPENINGS * 2 * 2 * ORDERS,
       ROWS = VISITS * PER_VISIT, COMPACT_ROWS = 4, FROZEN_READS = 5, FREEZE = 2, COMMAND_READY = 0x80 };
static const uint16_t cuts[] = {0, 16, 32, 48, 72, 104, 160, 2048, 0, 8, 16, 32, 64, 128};
enum { HELD_CUT = 7, THAW_CUT = 8, CUTS = sizeof cuts / sizeof *cuts,
       CUT_ROWS = 2 * 2 * 2 * CUTS, SHORT_LIST = 512 };
enum { BAD_SETUP = 1, BAD_PREFLIGHT = 2, BAD_GATE = 4, BAD_APERTURE = 8, BAD_REGISTER = 16,
       BAD_DRAIN = 32, BAD_GUARD = 64, BAD_PROGRESS = 128 };
enum {
    BASE = ACCU_SCRATCH_BASE & 0x1fffffffu,
    SINK = BASE + 0x7000, PRIME = BASE + 0x8000,
    LOW_ALIGNED = BASE + 0xb000, LOW_SEAM = LOW_ALIGNED - 160,
    HIGH_ALIGNED = 0x99b000, HIGH_SEAM = HIGH_ALIGNED - 160,
    LIST_BYTES = 4096, GROUP = 80, COLOR = BASE + 0x10000,
    WORK_OFFSET = 0x20000, RI_REFRESH_ENABLED = 0x20000,
    EXPECTED_MI_VERSION = 0x02020102, GUARD = 0x821cb965,
};

struct snapshot { uint32_t slot[11]; };
struct work {
    uint32_t start, end, target, first, third, fourth, sink;
    uint32_t offer[3], gate[5], freeze[4], thaw[3];
    struct snapshot sample[FEP_SAMPLES_COUNT];
    uint32_t posted;
};
struct tuple { uint32_t start, end, current, status, mi; };
struct pilot {
    uint32_t address, scanned, nonzero, first_nonzero;
    uint32_t open, close, clocks[3];
    struct tuple final;
};
struct devices { uint32_t vi, horizontal, vertical, sp, ai_len, ai_status, ri_mode, ri_refresh, mi_version; };
struct row {
    uint32_t visit, place, opening, freeze, posted, order, flags;
    struct tuple before, final;
    struct work work;
};
struct packet {
    uint32_t magic, profile, count, expected, stride, flags, ram, code, live;
    struct devices entry, exit;
    struct pilot pilot[PLACEMENTS];
    struct row row[CUT_ROWS];
};

#define LIVE (*(struct work *)(ACCU_SCRATCH(probe_packet) + WORK_OFFSET))
#define REPORT (*(struct packet *)ACCU_SCRATCH(probe_packet))

_Static_assert(sizeof LIVE == FEP_WORK_BYTES && sizeof(struct snapshot) == FEP_SAMPLE_BYTES &&
               offsetof(struct work, offer) == FEP_OFFER && offsetof(struct work, gate) == FEP_GATE &&
               offsetof(struct work, freeze) == FEP_FREEZE && offsetof(struct work, thaw) == FEP_THAW &&
               offsetof(struct work, sample) == FEP_SAMPLES &&
               offsetof(struct work, posted) == FEP_POSTED_PLAN, "FEP1 sampler layout");
_Static_assert(sizeof REPORT <= WORK_OFFSET && WORK_OFFSET + sizeof LIVE <= ACCU_probe_packet_BYTES &&
               FEP_CODE_BYTES == ACCU_refresh_field_code_BYTES && SINK >= BASE + ACCU_refresh_field_code_OFFSET + FEP_CODE_BYTES &&
               SINK + 64 <= PRIME && PRIME + 32 <= LOW_SEAM && LOW_ALIGNED + LIST_BYTES <= COLOR &&
               COLOR + 64 < BASE + ACCU_PROBE_PACKET_OFFSET, "FEP1 disjoint scratch views");
_Static_assert(HIGH_SEAM >= 0x800000 && HIGH_ALIGNED + LIST_BYTES < 0x1000000 &&
               HIGH_ALIGNED % 2048 == 0 && HIGH_SEAM % 8 == 0, "FEP1 bounded high sources");

extern const uint32_t accu_external_freeze_sampler[FEP_CODE_BYTES / 4];
extern const uint32_t accu_external_freeze_cut[];
static volatile const uint32_t *const vi = (void *)0xa4400000u, *const ai = (void *)0xa4500000u;
static volatile const uint32_t *const pi = (void *)0xa4600010u, *const ri = (void *)0xa4700000u;
static volatile const uint32_t *const si = (void *)0xa4800018u, *const mi = (void *)0xa4300000u;

static uint32_t *ram(uint32_t physical)
{
    return (void *)(uintptr_t)(0x80000000u | physical);
}

static struct devices state(void)
{
    return (struct devices){vi[0], vi[9], vi[10], *sp_status, ai[1], ai[3], ri[0], ri[4], mi[1]};
}

static struct tuple tuple(void)
{
    return (struct tuple){dpc[DPC_START], dpc[DPC_END], dpc[DPC_CURRENT], dpc[DPC_STATUS], *mi_interrupt};
}

static bool drain(uint32_t end)
{
    const uint32_t start = TICKS_READ();
    do {
        if (dpc[DPC_CURRENT] == end && !(dpc[DPC_STATUS] & (DPC_BUSY | 7)))
            return true;
    } while (TICKS_READ() - start < FEP_GATE_TIMEOUT);
    return false;
}

static void offer(uint32_t start, uint32_t end)
{
    dpc[DPC_START] = start;
    dma_barrier();
    dpc[DPC_END] = end;
    dma_barrier();
}

static bool prime(void)
{
    offer(PRIME, PRIME + 24);
    bool good = accu_rdp_wait_dp() && drain(PRIME + 24);
    *mi_mode = 0x800;
    dma_barrier();
    return good && !(*mi_interrupt & MI_DP);
}

static uint32_t guard(unsigned i)
{
    return GUARD ^ (0x01010101u * i);
}

static bool surface_intact(void)
{
    const volatile uint32_t *const color = UncachedAddr(ram(COLOR));
    for (unsigned i = 0; i < 16; ++i)
        if (color[i] != guard(i))
            return false;
    return true;
}

static void prepare(void)
{
    uint32_t *const commands = ram(PRIME);
    /* A known color target and an empty scissor contain the NOP control.
       Never use this as a substitute for the external source preflight. */
    commands[0] = 0xff100003u;
    commands[1] = COLOR;
    commands[2] = 0xed000000u;
    commands[3] = 0;
    commands[4] = 0xe9000000u;
    commands[5] = 0;
    data_cache_hit_writeback(commands, 32);
    memset(ram(LOW_ALIGNED - 2048), 0, LIST_BYTES + 2048);
    data_cache_hit_writeback_invalidate(ram(LOW_ALIGNED - 2048), LIST_BYTES + 2048);

    uint32_t *const color = ram(COLOR);
    for (unsigned i = 0; i < 16; ++i)
        color[i] = guard(i);
    data_cache_hit_writeback_invalidate(color, 64);
}

static bool pilot(struct pilot *p, uint32_t start, unsigned bytes)
{
    const volatile uint32_t *const seed = UncachedAddr(ram(COLOR));
    p->address = start;
    p->scanned = bytes;
    for (unsigned i = 0; i < bytes / 4; ++i) {
        const uint32_t addr = start + i * 4;
        const volatile uint32_t *const absent = UncachedAddr(ram(addr));
        uint32_t prior, val;
        /* Use the established installed-to-absent CPU read sequence.
           Alternate nonzero seeds to distinguish retaining bus data. */
        __asm__ volatile("lw %0,0(%2)\n\tlw %1,0(%3)"
                         : "=&r"(prior), "=r"(val) : "r"(seed + (i & 1)), "r"(absent) : "memory");
        p->nonzero |= val;
        if (val && !p->first_nonzero)
            p->first_nonzero = addr;
    }
    if (p->nonzero || !prime())
        return false;
    /* The CPU reads alone cannot establish the RDP data response. Start
       with just one finite group and check DPC, IRQ and canary after it. */
    p->open = TICKS_READ();
    offer(start, start + GROUP);
    const bool finished = drain(start + GROUP);
    p->close = TICKS_READ();
    p->final = tuple();
    for (unsigned i = 0; i < 3; ++i)
        p->clocks[i] = dpc[5 + i];
    return finished && p->final.start == start && p->final.end == start + GROUP &&
           !(p->final.mi & MI_DP) && !(p->final.status & 0x10) && surface_intact();
}

static unsigned current_slot(unsigned order)
{
    return order == CURRENT_FIRST ? 1 : 5;
}

static unsigned end_slot(unsigned order)
{
    return order == END_FIRST ? 1 : 7;
}

static unsigned start_slot(unsigned order)
{
    return order == START_FIRST ? 1 : order == END_FIRST ? 7 : 5;
}

static uint32_t score_samples(const struct row *r)
{
    static const unsigned age[2][FEP_SAMPLES_COUNT] = {
        {0, 64, 150, 500, 2048, 0, 128}, {0, 150, 256, 500, 2048, 0, 128},
    };
    const struct work *const w = &r->work;
    const unsigned current = current_slot(r->order);
    unsigned flags = 0;
    if (w->gate[1] < w->target || w->gate[1] >= w->end || (w->gate[1] & 7) ||
        !(w->gate[3] & DMA_BUSY) || (w->gate[3] & (7 | START_VALID | END_VALID)))
        flags |= BAD_GATE;

    if (w->freeze[1] - w->freeze[0] > 128 || w->freeze[3] - w->freeze[1] > 128 ||
        w->thaw[2] - w->thaw[0] > 128)
        flags |= BAD_APERTURE;
    uint32_t previous = w->gate[1];
    for (unsigned i = 0; i < FEP_SAMPLES_COUNT; ++i) {
        const uint32_t *const s = w->sample[i].slot;
        const uint32_t origin = i < FROZEN_READS ? w->freeze[3] : w->thaw[2];
        if (s[0] - origin - age[r->posted][i] > 96 || s[10] - s[0] > 192)
            flags |= BAD_APERTURE;

        const unsigned want = r->freeze && i < FROZEN_READS ? FREEZE : 0;
        if (s[start_slot(r->order)] != w->start || s[end_slot(r->order)] != w->end ||
            (s[3] & 7) != want || (s[9] & MI_DP) ||
            s[current] < previous || s[current] > w->end || (s[current] & 7))
            flags |= BAD_REGISTER;
        previous = s[current];
    }
    if (r->freeze) {
        const struct snapshot *const first = &w->sample[0];

        const struct snapshot *const held = &w->sample[FROZEN_READS - 1];
        const struct snapshot *const earlier = &w->sample[FROZEN_READS - 2];
        const unsigned held_bits = DMA_BUSY | COMMAND_BUSY;
        /* DMA_BUSY can stay set when CURRENT holds. The early CURRENT
           visitor sees fetch publication before the buffer stops accepting. */
        if (held->slot[current] == w->end || held->slot[current] != earlier->slot[current] ||
            (held->slot[3] & (held_bits | COMMAND_READY)) != held_bits ||
            (r->order == CURRENT_FIRST && held->slot[current] <= first->slot[current]) ||
            w->sample[FEP_SAMPLES_COUNT - 1].slot[current] <= held->slot[current])
            flags |= BAD_PROGRESS;
    } else if (w->sample[FROZEN_READS - 1].slot[current] <= w->gate[1]) {
        flags |= BAD_PROGRESS;
    }
    return flags;
}

/* A register read can itself take time to return. Account for that delay when
 * locating the effect of FREEZE on prefetch. */
static void score_read_return(const struct row *r)
{
    const uint32_t *const s = r->work.sample[0].slot;
    /* The three-store control can delay the initial reply itself. Keep
       its full first interval in the packet and score the shared tail. */
    if (!r->posted)
        accu_timing_in_range((int32_t)(s[2] - s[0]), 8, 24);
    accu_timing_in_range((int32_t)(s[10] - s[2]), 32, 80);
}

static unsigned inspect_cut(const struct row *r, bool external)
{
    const struct work *const w = &r->work;
    const unsigned cut = r->order;
    const uint32_t *const stamp = w->sample[0].slot;
    const uint32_t origin = cut >= THAW_CUT ? w->thaw[2] : w->freeze[3];
    unsigned flags = 0;
    if (w->gate[1] < w->target || w->gate[1] >= w->end ||
        !(w->gate[3] & DMA_BUSY) || (w->gate[3] & (7 | START_VALID | END_VALID)))
        flags |= BAD_GATE;
    if (stamp[0] - origin - cuts[cut] > 96 || stamp[2] - stamp[0] > 128 ||
        stamp[1] < w->gate[1] || stamp[1] > w->end || (stamp[1] & 7) ||
        w->freeze[3] - w->freeze[1] > 128 || w->thaw[2] - w->thaw[0] > 128)
        flags |= BAD_APERTURE;

    /* The exact frozen frontier needs a matched admission history.
       An unusually late gate or an extra clock to the FREEZE write
       can leave one more group visible in the settled cursor. */
    const unsigned from_offer = w->freeze[1] - w->offer[2];
    const unsigned from_gate = w->freeze[1] - w->gate[2];
    const bool nominal = w->gate[1] == w->target && (external
        ? from_offer >= 54 && from_offer <= 56 && from_gate >= 21 && from_gate <= 22
        : from_offer >= 71 && from_offer <= 72 && from_gate == 23);
    const unsigned frontier = r->posted ? 640 : external ? 400 : 480;
    const uint32_t held = frontier < w->end - w->start ? w->start + frontier : w->end;
    if (nominal && ((cut == 0 && stamp[1] >= held) ||
                    (cut == HELD_CUT && stamp[1] != held) ||
                    (cut == CUTS - 1 && (held == w->end ? stamp[1] != held : stamp[1] <= held))))
        flags |= BAD_PROGRESS;
    if (cut == HELD_CUT && (stamp[1] == w->gate[1] ||
                           (stamp[1] != w->end && (stamp[1] - w->start) % GROUP) ||
                           (r->place && stamp[1] == w->end)))
        flags |= BAD_PROGRESS;
    return flags;
}

static bool run(struct row *r, bool high, bool single)
{
    static const uint32_t addr[2][PLACEMENTS] = {{LOW_ALIGNED, LOW_SEAM}, {HIGH_ALIGNED, HIGH_SEAM}};
    static const uint32_t ports[ORDERS][3] = {
        {0xa4100008u, 0xa4100000u, 0xa4100004u},
        {0xa4100000u, 0xa4100008u, 0xa4100004u},
        {0xa4100004u, 0xa4100008u, 0xa4100000u},
    };
    static const uint32_t nops[3];

    const uint32_t start = addr[high][single ? 0 : r->place];
    const uint32_t end = start + (single && !r->place ? SHORT_LIST : LIST_BYTES);
    const uint32_t *const reads = ports[single ? CURRENT_FIRST : r->order];
    uint8_t *const code = ACCU_SCRATCH(refresh_field_code);
    uint32_t *const sink = ram(SINK);
    for (unsigned i = 0; i < 16; ++i)
        sink[i] = guard(i);
    data_cache_hit_writeback_invalidate(sink, 64);
    if (!prime()) {
        r->flags = BAD_SETUP;
        return false;
    }
    accu_install_code(code, accu_external_freeze_sampler, FEP_CODE_BYTES);

    if (!r->posted)
        accu_install_code(code + FEP_PRE_WRITES, nops, 3 * 4);
    if (!r->freeze) {
        accu_install_code(code + FEP_FREEZE_WRITE, nops, 4);
        accu_install_code(code + FEP_THAW_WRITE, nops, 4);
    }
    if (single) {
        const ptrdiff_t target = accu_external_freeze_cut - accu_external_freeze_sampler;
        const unsigned offset = target - FEP_FIRST_READ_CALL / 4 - 1;
        const uint32_t branch = 0x10000000u | (offset & 0xffffu);
        accu_install_code(code + FEP_FIRST_READ_CALL, &branch, sizeof branch);
    }
    LIVE = (struct work){.start = start, .end = end, .target = start + (single ? 1 : r->opening + 1) * GROUP,
                         .first = reads[0], .third = single ? cuts[r->order] : reads[1],
                         .fourth = single ? r->order >= THAW_CUT : reads[2],
                         .sink = 0xa0000000u | SINK, .posted = r->posted};
    r->before = tuple();
    int (*const sample)(struct work *) = (void *)code;

    const int error = sample(&LIVE);
    r->work = LIVE;
    const bool finished = drain(end);
    r->final = tuple();
    r->flags = error ? BAD_GATE : single ? inspect_cut(r, high) : score_samples(r);
    if (!finished || r->final.start != start || r->final.end != end || (r->final.mi & MI_DP))
        r->flags |= BAD_DRAIN;
    const volatile uint32_t *const backing = UncachedAddr(sink);
    for (unsigned i = 0; i < 16; ++i) {
        const bool written = r->posted && i <= 8 && !(i % 4);

        if (backing[i] != (written ? FEP_STORE_WORD : guard(i)))
            r->flags |= BAD_GUARD;
    }
    if (!surface_intact())
        r->flags |= BAD_GUARD;
    return finished && !(r->flags & BAD_DRAIN);
}

static void restore(void)
{
    const uint32_t status = dpc[DPC_STATUS];
    if (status & FREEZE) {
        dpc[DPC_STATUS] = 4;
        dma_barrier();
    }
    if ((status & DPC_BUSY) && !drain(dpc[DPC_END])) {
        dpc[DPC_STATUS] = 0x20;
        dma_barrier();

        const uint32_t start = TICKS_READ();
        while ((dpc[DPC_STATUS] & DPC_BUSY) && TICKS_READ() - start < FEP_GATE_TIMEOUT) {}
    }
    accu_rdp_restore();
    accu_probe_restore_video();
}

static void test(struct accu_result *result)
{
    const unsigned profile = accu_test_argument();
    const bool high = profile == EXTERNAL || profile == PILOT || profile == SINGLE_EXTERNAL;
    const bool single = profile == SINGLE_EXTERNAL || profile == SINGLE_INSTALLED;
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    const unsigned memory = get_memory_size();

    if (high && memory != 0x800000) {
        accu_skip(result, ACCU_SKIP_EXPANSION);
        return;
    }
    if (!accu_probe_claim_rdp_video(result))
        return;
    accu_on_cleanup(restore);
    C0_WRITE_STATUS(C0_STATUS() & ~1u);

    struct packet *const p = UncachedAddr(&REPORT);
    const bool full = profile == EXTERNAL || profile == INSTALLED;
    const unsigned expected = single ? CUT_ROWS : full ? ROWS : profile == PILOT ? 0 : COMPACT_ROWS;
    data_cache_hit_writeback_invalidate(&REPORT, offsetof(struct packet, row) + expected * sizeof(struct row));
    memset(p, 0, offsetof(struct packet, row));
    p->magic = MAGIC;
    p->profile = profile;
    p->expected = expected;
    p->stride = sizeof(struct row);
    p->ram = memory;
    p->code = PhysicalAddr(ACCU_SCRATCH(refresh_field_code));
    p->live = PhysicalAddr(&LIVE);

    const bool parked = accu_probe_quiet_ntsc_video();
    p->entry = state();
    if (!parked || (p->entry.sp & 13) != 1 || p->entry.vi || p->entry.ai_len ||
        (p->entry.ai_status & 0xc0000000u) || ((*pi | *si) & 3u) ||
        !(p->entry.ri_refresh & RI_REFRESH_ENABLED) || (high && p->entry.mi_version != EXPECTED_MI_VERSION)) {
        p->flags = BAD_SETUP;
    } else {
        prepare();
        const unsigned bytes = profile == PILOT ? GROUP : LIST_BYTES;

        if (high && (!pilot(&p->pilot[0], HIGH_ALIGNED, bytes) || !pilot(&p->pilot[1], HIGH_SEAM, bytes)))
            p->flags = BAD_PREFLIGHT;
        for (unsigned i = 0; i < expected && !(p->flags & BAD_PREFLIGHT); ++i) {
            struct row *const r = &p->row[p->count++];
            *r = (struct row){0};
            if (single) {
                r->visit = i / (CUT_ROWS / 2);
                const unsigned arm = r->visit ? CUT_ROWS - 1 - i : i;
                r->order = arm % CUTS;
                r->posted = arm / CUTS % 2;
                r->place = arm / (2 * CUTS) % 2;
                r->freeze = 1;
            } else if (full) {
                r->visit = i / PER_VISIT;
                const unsigned arm = r->visit ? ROWS - 1 - i : i;
                r->order = arm % ORDERS;
                r->posted = arm / ORDERS % 2;
                r->freeze = arm / (ORDERS * 2) % 2;
                r->opening = arm / (ORDERS * 4) % OPENINGS;
                r->place = arm / (ORDERS * 4 * OPENINGS);
            } else {
                r->freeze = !(i & 1);
                r->opening = i / 2;
            }
            const bool finished = run(r, high, single);
            p->flags |= r->flags;
            if (!finished)
                break;
        }
    }
    p->exit = state();

    if (p->count != p->expected || p->entry.sp != p->exit.sp || p->exit.vi ||
        (!(p->exit.ri_refresh & RI_REFRESH_ENABLED)))
        p->flags |= BAD_SETUP;
    accu_exact(result, p->flags, 0);
    if (!p->flags && !single)
        for (unsigned i = 0; i < p->count; ++i)
            score_read_return(&p->row[i]);
    dma_barrier();
    accu_probe_capture(ID, p, offsetof(struct packet, row) + p->count * sizeof(struct row));
}

static const struct accu_parameter_range ranges[] = {
    {EXTERNAL, EXTERNAL, 1, "External RAM reciprocal sweep"},
    {PILOT, PILOT, 1, "External RAM single-group pilot"},
    {INSTALLED, INSTALLED, 1, "Installed RAM reciprocal sweep"},
    {SINGLE_EXTERNAL, SINGLE_EXTERNAL, 1, "External RAM single cursor cut"},
    {SINGLE_INSTALLED, SINGLE_INSTALLED, 1, "Installed RAM single cursor cut"},
};
static const struct accu_parameters parameters = {.ranges = ranges, .range_count = sizeof ranges / sizeof *ranges};
const struct accu_test_meta accu_meta_2485 = {.parameters = &parameters};
ACCU_TEST_TABLE(accu_external_freeze_tests) = {
    {ID, "rdp.freeze-command-prefetch (Count)", test, .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI,
     .meta = &accu_meta_2485},
    {0},
};
