#include "accu64.h"
#include "probe_capture.h"
#include "probe_devices.h"
#include "rdk_sp_write_service_layout.h"
#include "rdp/rdp_test.h"
#include "rdram_fixtures.h"
#include "refresh.h"
#include "scratch_code.h"
#include "sp_long_read_layout.h"

#include <mi.h>
#include <stddef.h>
#include <string.h>

enum {
    ID = 2536, MAGIC = 0x52535731, /* RSW1 */
    LOCAL = 0x1000, RI_AUTO = 0x20000, PAGE = 0x800, GUARD_BYTES = 16,
    REGION_A = 0x400000, REGION_B = 0x3e7000, OFFSET_LOW = 8, OFFSET_HIGH = 0x408,
    PLACEMENTS = 4, PHASES = 6, SPACED = 48,
    BAD_SETUP = 1, BAD_PHASE = 2, BAD_STATE = 4, BAD_DATA = 8,
    BAD_OBSERVATION = 16, BAD_TIMING = 32,
};

enum schedule { QUEUE_TIGHT, QUEUE_SPACED, SINGLE_TIGHT, SINGLE_SPACED, SINGLE_QUIET, SCHEDULES };
struct shape { uint16_t width, rows; };
static const struct shape long_shapes[] = {{4096, 256}, {4096, 64}, {2048, 128}, {1024, 256}};
static const struct shape short_shapes[] = {{512, 1}, {1024, 1}, {512, 2}};
enum {
    LONG_ARMS = SCHEDULES * sizeof long_shapes / sizeof *long_shapes,
    SHORT_ARMS = sizeof short_shapes / sizeof *short_shapes,
    ARMS = LONG_ARMS + SHORT_ARMS, VISITS = PLACEMENTS * ARMS * PHASES,
};

/* Nominal single-write service in Count ticks for offset 0x008 / 0x408.
   These also set the register-only dwell in the quiet control. */
static const int32_t solo_count[][2] = {
    {115650, 116825}, {28915, 29190}, {29090, 29720}, {29090, 29115},
};

struct span { uint32_t lo, hi; };
struct work {
    uint32_t dest, command, bytes, dwell, delay, descriptors, phase, primer_word;
    struct span bank, opening, primer, offer[3], first_poll;
    struct span full_last[2], full_free[2], busy_last, busy_free;
    uint32_t remaining[3], done, phase_stamp;
};
struct state {
    uint32_t ri, current, status, mi, vi, sp_status, full, busy;
};
struct row {
    uint32_t cell, schedule, flags, hash;
    struct work clock;
    struct state before, after;
    uint32_t mem_addr, dram_addr, bad_address, bad_value;
};
struct packet {
    uint32_t magic, version, profile, stride, count, flags, elapsed;
    uint32_t origin[PLACEMENTS], vi[3];
    struct row rows[VISITS];
};

#define RAW (*(struct packet *)ACCU_SCRATCH(probe_packet))
#define WORK (*(struct work *)(uintptr_t)RSW_WORK)
#define CODE ((void *)(uintptr_t)RSW_CODE)

static volatile const uint32_t *const ri = (void *)0xa4700010u;
static volatile const uint32_t *const mi = (void *)0xa4300008u;
static volatile const uint32_t *const vi = (void *)0xa4400000u;
static volatile uint32_t *const sp = (void *)0xa4040000u;
static volatile uint32_t *const imem = (void *)0xa4001000u;
extern const uint32_t rsw_image[], rsw_image_end[];

_Static_assert(sizeof(struct work) == RSW_WORK_BYTES && offsetof(struct work, phase) == RSW_PHASE &&
               offsetof(struct work, primer_word) == RSW_PRIMER_WORD && offsetof(struct work, bank) == RSW_BANK &&
               offsetof(struct work, offer) == RSW_OFFER && offsetof(struct work, full_last) == RSW_FULL_LAST &&
               offsetof(struct work, busy_free) == RSW_BUSY_FREE && offsetof(struct work, done) == RSW_DONE &&
               offsetof(struct work, phase_stamp) == RSW_PHASE_STAMP,
               "RSW1 sampler layout");
_Static_assert(RSW_CODE >= ACCU_SCRATCH_BASE && RSW_CODE + RSW_CODE_BYTES <= RSW_WORK &&
               RSW_WORK + sizeof(WORK) <= ACCU_SCRATCH_BASE + ACCU_PROBE_PACKET_OFFSET &&
               sizeof(RAW) <= ACCU_probe_packet_BYTES && offsetof(struct packet, rows) == 56 &&
               sizeof(struct row) == 252, "RSW1 disjoint storage and packet layout");
_Static_assert(REGION_B + OFFSET_LOW - GUARD_BYTES >= ACCU_EXPANSION_FIXTURE_BASE &&
               REGION_A + OFFSET_HIGH + 3 * (1 << 20) + GUARD_BYTES <= ACCU_EXPANSION_FIXTURE_END &&
               (REGION_A | REGION_B) % PAGE == 0 && OFFSET_HIGH < PAGE, "RSW1 guarded physical destinations");

static struct state snapshot(void)
{
    return (struct state){*ri, dpc[2], dpc[3], *mi, vi[0], sp[4], sp[5], sp[6]};
}

static bool quiet(struct state s)
{
    return (s.ri & RI_AUTO) && !s.vi && (s.sp_status & 0xd) == 1 && !s.full && !s.busy;
}

static uint32_t source_word(unsigned offset)
{
    return 0x5cb93d68u ^ ((offset & 0xfff) << 9);
}

static uint32_t seed_word(uint32_t address)
{
    return 0xf4a62b91u ^ (address / 4);
}

static struct work plan(unsigned which, unsigned phase, uint32_t *schedule)
{
    const unsigned placement = which / ARMS;
    const unsigned arm = which % ARMS;
    const bool full = arm < LONG_ARMS;
    const struct shape s = full ? long_shapes[arm / SCHEDULES] : short_shapes[arm - LONG_ARMS];
    const unsigned observer = full ? arm % SCHEDULES : SINGLE_TIGHT;
    const uint32_t base = placement / 2 ? REGION_B : REGION_A;
    const uint32_t offset = placement % 2 ? OFFSET_HIGH : OFFSET_LOW;
    const uint32_t bytes = (uint32_t)s.width * s.rows;
    *schedule = observer;
    return (struct work){
        .dest = base + offset, .command = ((s.rows - 1u) << 12) | (s.width - 1u), .bytes = bytes,
        .dwell = observer == QUEUE_SPACED || observer == SINGLE_SPACED ? SPACED : 0,
        .delay = observer == SINGLE_QUIET ? solo_count[arm / SCHEDULES][placement % 2] - 512 : 0,
        .descriptors = observer <= QUEUE_SPACED ? 3 : 1, .phase = phase,
    };
}

static bool before(struct span a, struct span b)
{
    return (int32_t)(b.lo - a.hi) >= 0;
}

static bool observed(struct span a)
{
    return a.hi - a.lo > 0 && a.hi - a.lo <= 128;
}

static bool brackets(struct span offer, struct span last, struct span clear)
{
    return observed(offer) && observed(last) && observed(clear) &&
           before(offer, last) && before(last, clear);
}

static void grade_opening(struct row *r, const struct work *w, uint32_t origin)
{
    const uint32_t half = w->opening.hi - w->opening.lo;
    const uint32_t relative = w->phase_stamp - origin;
    const uint32_t age = w->offer[0].lo - w->bank.hi;
    if (half < 1 || half > 2 || w->phase_stamp - w->opening.lo != 4 ||
        relative >= 0x80000000u || 2 * (relative % 3) + half - 1 != w->phase ||
        !observed(w->bank) || !observed(w->primer) || !before(w->opening, w->primer) ||
        !before(w->primer, w->offer[0]) || age < 190 || age > 330)
        r->flags |= BAD_PHASE;
}

static void grade_sequence(struct row *r, const struct work *w)
{
    const bool queue = w->descriptors == 3;
    const struct span final = w->offer[w->descriptors - 1];
    const uint32_t first_poll = w->first_poll.lo - w->offer[0].hi;
    if (!observed(w->first_poll) || first_poll < w->delay || first_poll - w->delay > 256 ||
        !brackets(final, w->busy_last, w->busy_free) || !w->remaining[2])
        r->flags |= BAD_OBSERVATION;
    if (queue && (!before(w->offer[0], w->offer[1]) || !before(w->offer[1], w->first_poll) ||
                  !brackets(w->offer[1], w->full_last[0], w->full_free[0]) ||
                  !before(w->full_free[0], w->offer[2]) ||
                  !brackets(w->offer[2], w->full_last[1], w->full_free[1]) ||
                  !before(w->full_free[1], w->busy_last) ||
                  !w->remaining[0] || !w->remaining[1]))
        r->flags |= BAD_OBSERVATION;
}

struct count_band { int32_t lo, hi; };

static struct count_band interval(struct span from, struct span to)
{
    return (struct count_band){(int32_t)(to.lo - from.hi), (int32_t)(to.hi - from.lo)};
}

static struct count_band difference(struct count_band high, struct count_band low)
{
    return (struct count_band){high.lo - low.hi, high.hi - low.lo};
}

static bool overlaps(struct count_band actual, int32_t center, int32_t radius)
{
    return actual.lo <= center + radius && actual.hi >= center - radius;
}

static struct span retirement(struct span last_set, struct span first_clear)
{
    return (struct span){last_set.lo, first_clear.hi};
}

static struct count_band first_service(const struct row *r)
{
    const struct work *w = &r->clock;
    const struct span end = w->descriptors == 3 ? retirement(w->full_last[0], w->full_free[0]) :
                                               retirement(w->busy_last, w->busy_free);
    return interval(w->offer[0], end);
}

static void grade_rate(struct row *r)
{
    const struct work *w = &r->clock;
    const unsigned arm = r->cell / PHASES % ARMS;
    if (arm >= LONG_ARMS) {
        /* The tight sampler brackets the short BUSY fall across roughly
           48 Count. These grades discriminate the byte lengths. The
           isolated page and row contrasts within a length are diagnostic. */
        const int32_t center = w->bytes == 512 ? 90 : 126;
        if (!overlaps(first_service(r), center, 12))
            r->flags |= BAD_TIMING;
        return;
    }

    const unsigned shape = arm / SCHEDULES;
    const unsigned high = (w->dest & (PAGE - 1)) == OFFSET_HIGH;
    const int32_t nominal = solo_count[shape][high];
    /* Keep the launch offset in the grade. The quiet control avoids
       nearly all CPU probes. Queue retirement with tightly spaced FULL
       reads has a distinct first interval at the longer row widths. */
    int32_t first = nominal;
    if (r->schedule == QUEUE_TIGHT)
        first += high && shape == 0 ? 160 : high && shape == 2 ? 80 : 0;
    const int32_t margin = shape == 0 ? 130 : 90;
    if (!overlaps(first_service(r), first, margin))
        r->flags |= BAD_TIMING;
    if (w->descriptors == 3) {
        const struct span release0 = retirement(w->full_last[0], w->full_free[0]);
        const struct span release1 = retirement(w->full_last[1], w->full_free[1]);
        const struct span idle = retirement(w->busy_last, w->busy_free);
        const int32_t later = nominal + (high ? 0 : shape == 0 ? 70 : 45);
        if (!overlaps(interval(release0, release1), later, margin) ||
            !overlaps(interval(release1, idle), later, margin) ||
            !overlaps(interval(w->full_free[0], w->offer[2]), 14, 12))
            r->flags |= BAD_TIMING;
    }
}

static struct row *at(unsigned cell, bool reverse)
{
    return &RAW.rows[reverse ? VISITS - 1 - cell : cell];
}

static void grade_timings(bool reverse)
{
    for (unsigned i = 0; i < VISITS; ++i)
        if (!RAW.rows[i].flags)
            grade_rate(&RAW.rows[i]);

    /* Compare same-phase tight queues within one physical region. The
       0x408 placement separates the wide and medium rows from the 1 KiB
       rows. Subtract full Count brackets to carry both poll uncertainties. */
    static const int32_t offset_count[] = {1370, 345, 710, 0};
    for (unsigned region = 0; region < PLACEMENTS; region += 2)
        for (unsigned shape = 0; shape < sizeof long_shapes / sizeof *long_shapes; ++shape)
            for (unsigned phase = 0; phase < PHASES; ++phase) {
                const unsigned cell = (region * ARMS + shape * SCHEDULES + QUEUE_TIGHT) * PHASES + phase;
                struct row *const low = at(cell, reverse);
                struct row *const high = at(cell + ARMS * PHASES, reverse);
                const unsigned setup_flags = ~BAD_TIMING;
                if (!((high->flags | low->flags) & setup_flags) &&
                    !overlaps(difference(first_service(high), first_service(low)), offset_count[shape], 90))
                    high->flags |= BAD_TIMING;
            }

    for (unsigned i = 0; i < VISITS; ++i)
        RAW.flags |= RAW.rows[i].flags;
}

static bool verify_word(struct row *r, uint32_t address, uint32_t actual, uint32_t expected)
{
    if (actual == expected)
        return true;
    r->flags |= BAD_DATA;
    r->bad_address = address;
    r->bad_value = actual;
    return false;
}

static void verify(struct row *r, const uint32_t *ram, unsigned local)
{
    const struct work *w = &r->clock;
    const unsigned total = w->bytes * w->descriptors;
    const unsigned width = (w->command & 0xfffu) + 1;
    const unsigned skip = w->command >> 20;
    const unsigned rows = ((w->command >> 12) & 0xffu) + 1;
    const uint32_t *const payload = ram + GUARD_BYTES / 4;
    const uint32_t *const end = payload + total / 4;
    for (unsigned i = 0; i < GUARD_BYTES; i += 4) {
        const uint32_t left = w->dest - GUARD_BYTES + i;
        const uint32_t right = w->dest + total + i;
        if (!verify_word(r, left, ram[i / 4], seed_word(left)) ||
            !verify_word(r, right, end[i / 4], seed_word(right)))
            return;
    }

    uint32_t signature = 0x216146b3u;
    unsigned offset = 0;
    for (unsigned descriptor = 0; descriptor < w->descriptors; ++descriptor) {
        for (unsigned row = 0; row < rows; ++row) {
            for (unsigned i = 0; i < width; i += 4, offset += 4) {
                const uint32_t actual = payload[offset / 4];
                if (!verify_word(r, w->dest + offset, actual, source_word(row * width + i)))
                    return;
                signature = (signature >> 1 | signature << 31) ^ actual;
            }
            for (unsigned i = 0; i < skip; i += 4, offset += 4) {
                const uint32_t address = w->dest + offset;
                if (!verify_word(r, address, payload[offset / 4], seed_word(address)))
                    return;
            }
        }
    }
    r->hash = signature;
    const volatile uint32_t *const bank = (void *)(uintptr_t)(0xa4000000u | local);
    for (unsigned i = 0; i < LOCAL; i += 4)
        if (!verify_word(r, (uintptr_t)&bank[i / 4], bank[i / 4], source_word(i)))
            return;
}

static void measure_plan(struct row *r, uint32_t origin, unsigned local, uint32_t primer)
{
    const uint32_t seed_start = WORK.dest - GUARD_BYTES;
    const uint32_t seed_bytes = WORK.bytes * WORK.descriptors + 2 * GUARD_BYTES;
    uint32_t *const ram = accu_expansion_workspace(seed_start, seed_bytes);
    r->before = snapshot();
    if (!ram || !quiet(r->before)) {
        r->flags = BAD_SETUP;
        return;
    }
    for (unsigned i = 0; i < seed_bytes; i += 4)
        ram[i / 4] = seed_word(seed_start + i);
    data_cache_hit_writeback_invalidate(ram, seed_bytes);
    if (primer < seed_start || primer - seed_start >= seed_bytes)
        *(volatile uint32_t *)(uintptr_t)(0xa0000000u | primer) = seed_word(primer);

    ((void (*)(struct work *, uint32_t))CODE)(&WORK, origin);
    r->after = snapshot();
    r->mem_addr = sp[0];
    r->dram_addr = sp[1];
    r->clock = WORK;
    const struct work *w = &r->clock;
    if (!w->done || !quiet(r->after)) {
        r->flags = BAD_STATE;
        return;
    }
    grade_opening(r, w, origin);
    grade_sequence(r, w);
    /* RSP Programmer's Guide pp. 83–84 supplies the width, repeat
       count and DRAM skip fields. Local addresses wrap within their
       bank, and the settled DRAM address excludes the last skip. */
    const unsigned skip = w->command >> 20;
    const unsigned rows = ((w->command >> 12) & 0xffu) + 1;
    const unsigned final_local = local | ((w->bytes - rows * skip) & 0xfff);
    if (r->after.current != r->before.current || r->after.status != r->before.status ||
        ((r->after.mi ^ r->before.mi) & ~MI_INTERRUPT_VI) || (r->mem_addr & 0x1ff8) != final_local ||
        r->dram_addr != w->dest + w->bytes * w->descriptors - skip)
        r->flags |= BAD_STATE;
    if (w->primer_word != seed_word(primer))
        r->flags |= BAD_DATA;
    verify(r, ram, local);
}

static void measure(struct row *r)
{
    const unsigned which = r->cell / PHASES;
    WORK = plan(which, r->cell % PHASES, &r->schedule);
    measure_plan(r, RAW.origin[which / ARMS], LOCAL, WORK.dest - 8);
}

static void capture(struct accu_result *result)
{
    (void)result;
    RAW.elapsed = TICKS_READ() - RAW.elapsed;
    accu_probe_capture(ID, &RAW, offsetof(struct packet, rows) + RAW.count * sizeof *RAW.rows);
}

void accu_rdk_sp_write_service(struct accu_result *result, unsigned arg)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }

    const bool reverse = arg == LRP_RDK_WRITE_REVERSE;
    const size_t code_bytes = (uintptr_t)rsw_image_end - (uintptr_t)rsw_image;
    accu_probe_clear_buffers(&RAW, sizeof RAW);
    RAW.magic = MAGIC;
    RAW.version = 3;
    RAW.profile = arg;
    RAW.stride = sizeof *RAW.rows;
    RAW.elapsed = TICKS_READ();
    accu_after_cleanup(capture);

    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    if (code_bytes > RSW_CODE_BYTES || !(*ri & RI_AUTO) || accu_refresh_devices_busy()) {
        RAW.flags = BAD_SETUP;
        goto finished;
    }
    if (!accu_probe_claim_rdp_sp_video(result)) {
        RAW.flags = BAD_SETUP;
        return;
    }
    if (!accu_probe_quiet_ntsc_video()) {
        RAW.flags = BAD_SETUP;
        goto finished;
    }
    RAW.vi[0] = vi[0];
    RAW.vi[1] = vi[9];
    RAW.vi[2] = vi[10];
    if (RAW.vi[0] || RAW.vi[1] || RAW.vi[2] != 0x03ff0000) {
        RAW.flags = BAD_SETUP;
        goto finished;
    }

    for (unsigned i = 0; i < LOCAL; i += 4)
        imem[i / 4] = source_word(i);
    for (unsigned i = 0; i < VISITS; ++i) {
        const unsigned cell = reverse ? VISITS - 1 - i : i;
        /* Keep each reference within one placement block. The sampler
           reacquires BANK after the seed and code warm for every visit. */
        if (i % (ARMS * PHASES) == 0) {
            if (!accu_rdp_entry_phase(&RAW.origin[cell / (ARMS * PHASES)]))
                break;
            accu_install_code(CODE, rsw_image, code_bytes);
        }
        struct row *const r = &RAW.rows[RAW.count++];
        r->cell = cell;
        measure(r);
        RAW.flags |= r->flags;
        if (!r->clock.done || r->after.full || r->after.busy)
            break;
    }
finished:
    if (RAW.count != VISITS)
        RAW.flags |= BAD_SETUP;
    else
        grade_timings(reverse);
    accu_exact_scored(result, RAW.flags, BAD_TIMING);
}

#include "rdk_sp_write_boundary.inc"
#include "rdk_sp_tail_rearm.inc"
#include "rdk_sp_rearm_stride.inc"
#include "rdk_sp_full_cadence.inc"
#include "rdk_sp_launch_reply.inc"
