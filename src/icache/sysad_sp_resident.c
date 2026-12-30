#include "fault.h"
#include "probe_capture.h"
#include "probe_devices.h"
#include "rdram_fixtures.h"
#include "refresh.h"
#include "scope_mailbox.h"
#include "scratch_code.h"
#include "sysad_sp_resident_layout.h"
#include "test_policy.h"

#include <rdk.h>
#include <stddef.h>
#include <string.h>

enum { CACHED, IMEM, DMEM, PLACES };
enum { NO_READ, EARLY, LATE, BOTH, READS };
enum { UNTAPPED, STATUS_TAP, INTERRUPT_TAP, ISSUE_CUT, OFFER_CUT, TRANSLATED_REPLY, TRANSLATED_CUT,
       BRANCH_CUT, DELAY_CUT, TARGET_CUT, ROUTED_REPLY };
enum {
    ID = 4066, MAGIC = 0x53505331, /* SPS1 */
    FORWARD = 1, REVERSE, SERIAL_FORWARD, SERIAL_REVERSE, SERIAL_LATE,
    FLOOR_FORWARD, FLOOR_REVERSE, APERTURE_FORWARD, APERTURE_REVERSE,
    AFTER_IMEM_FORWARD, AFTER_IMEM_REVERSE, AFTER_CACHED_FORWARD, AFTER_CACHED_REVERSE,
    AFTER_STORE_FORWARD, AFTER_STORE_REVERSE,
    PHASES = 6, ARMS = 2,
    SINK = 0xa01b0a00, PRIME = SINK + 16,
    WORD = 0x913ad6ef, SEED = 0x994b50d2, PRIMER = 0x3ce8e12b,
    LEFT = 0x5ea1c031, RIGHT = 0x4cf85912,
    MI_VERSION_ADDR = 0xa4300004, MI_VERSION_WORD = 0x02020102,
    RI_BANK = 0x10000, RI_ON = 0x20000, LAST_QUIET_AGE = 1450,
    LAST_SERIAL_AGE = 3200, LATE_SERIAL_AGE = 256, LAST_LATE_AGE = 3456,
    SERIAL_RETURN_SLOT = 13, SP_POST_SERVICE = 32 * SPS_SERIAL_CYCLE,
    CACHED_POST_SERVICE = 35 * SPS_SERIAL_CYCLE,
    NEUTRAL = 0xfe000000, PIF_WORDS = 16,
    SI_BUSY = 3, SI_IRQ = 0x1000, MI_SI = 2,
    SI_IO_BUSY = 2, SI_STATUS_ADDR = 0xa4800018, MI_INTERRUPT_ADDR = 0xa4300008,
    BAD_SETUP = 1, BAD_OPEN = 2, BAD_CACHE = 4, BAD_DATA = 8, BAD_SERIAL = 16,
    MAX_ROWS = 2304,
};
static const uint8_t gaps[] = {0, 1, 2, 3, 4, 6, 12, 13, 14, 15, 16, 24};
/* SW and SYNC occupy successive slots before the first optional load. */
static const uint8_t serial_gaps[] = {9, 10, 11};
static const uint8_t floor_gaps[] = {9, 10, 11, 14, 15};
static const uint8_t cut_gaps[] = {10, 14, 15};
static const uint16_t probe_ages[] = {
    480, 960, 1440, 1536, 1632, 1728, 1760, 1792, 1824, 1856, 1888, 1920,
    1984, 2048, 2112, 2208, 2304, 2496, 2688, 2880, 3072, 3264,
};
static const uint32_t body_pc[] = {SPS_RUNNER + SPS_BODY_OFFSET, SPS_IMEM, SPS_DMEM};
enum {
    FLOOR_ROWS = 2 * ARMS * PHASES *
        (2 * (sizeof probe_ages / sizeof *probe_ages) + sizeof floor_gaps + sizeof cut_gaps)
};

struct live {
    uint32_t origin, phase, body, sink, data, read, prime;
    uint32_t bank[4], open[3], close[3], primed, values[2], marker, tags, done;
    uint32_t age, reference[3], followup[3], follow_word;
    uint32_t probe_delay, probe_resume, probe_stamp[3];
    uint32_t route_target, route_prefix;
};

struct probe_record {
    uint32_t delay, stamp[3];
};

struct row {
    uint8_t place, store;
    union { uint8_t sync, slot; };
    uint8_t reads, gap, phase, flags, mode;
    uint32_t bank[4], open[3], close[3], primed, values[2], marker, tags, done, settled[3];
    uint32_t reference[3], followup[3], si;
};

struct packet {
    uint32_t magic, version, profile, expected, count, flags, stride, origin;
    uint32_t runner, body[PLACES], store, age, elapsed, sp[2], video[2];
    uint32_t pif[PIF_WORDS];
    struct row rows[MAX_ROWS];
};

#define LIVE (*(struct live *)ACCU_SCRATCH(cop1_zero_live))
#define PACKET (*(struct packet *)ACCU_SCRATCH(probe_packet))

_Static_assert(SPS_RUNNER == ACCU_SCRATCH_BASE + ACCU_refresh_field_code_OFFSET &&
               SPS_BODY_OFFSET + SPS_BODY_BYTES <= ACCU_refresh_field_code_BYTES &&
               sizeof LIVE <= ACCU_cop1_zero_live_BYTES && sizeof PACKET <= ACCU_probe_packet_BYTES &&
               offsetof(struct live, bank) == SPS_BANK && offsetof(struct live, open) == SPS_OPEN &&
               offsetof(struct live, close) == SPS_CLOSE && offsetof(struct live, done) == SPS_DONE &&
               offsetof(struct live, reference) == SPS_REFERENCE &&
               offsetof(struct live, follow_word) == SPS_FOLLOW_WORD &&
               offsetof(struct live, probe_delay) == SPS_PROBE_DELAY &&
               offsetof(struct live, probe_resume) == SPS_PROBE_RESUME &&
               offsetof(struct live, probe_stamp) == SPS_PROBE_STAMP &&
               offsetof(struct live, route_target) == SPS_ROUTE_TARGET &&
               offsetof(struct live, route_prefix) == SPS_ROUTE_PREFIX &&
               sizeof(struct row) == 112 && offsetof(struct packet, rows) == 140,
               "SPS1 image, live record and packet layouts");
_Static_assert(SPS_PROBE_CODE == ACCU_SCRATCH_BASE + ACCU_mult_div_code_OFFSET &&
               SPS_PROBE_BYTES <= ACCU_mult_div_code_BYTES &&
               offsetof(struct packet, rows) + FLOOR_ROWS * (sizeof(struct row) + sizeof(struct probe_record)) <=
                   ACCU_probe_packet_BYTES,
               "SPS1 probe image and version 3 packet capacity");
_Static_assert((SPS_DMEM & 0xfff) == SPS_BODY_OFFSET && (SPS_IMEM & 0xfff) == SPS_BODY_OFFSET &&
               (SINK & 0x7ff) + 16 < 0x800, "Matched bodies and open-row sink");

extern const uint32_t sps_runner[], sps_body[], sps_end[], sps_store[], sps_sync[];
extern const uint32_t sps_early[], sps_late[], sps_return[2], sps_ops[5];
extern const uint32_t sps_prepare[], sps_serial_reference[], sps_phase_offset[], sps_serial_offset[];
extern const uint32_t sps_probe_image[], sps_probe_patch[2], sps_probe_jump[2];
extern const uint32_t sps_delay_loop[4], sps_issue_cut[];

static volatile uint32_t *const sink = (void *)SINK;
static volatile uint32_t *const prime = (void *)PRIME;
static volatile const uint32_t *const sp_status = (void *)0xa4040010u;
static volatile const uint32_t *const video = (void *)0xa4400000u;
static volatile const uint32_t *const pif = (void *)SPS_PIF_DATA;
static volatile uint32_t *const si_status = (void *)SI_STATUS_ADDR;
static volatile const uint32_t *const mi_interrupt = (void *)MI_INTERRUPT_ADDR;
static bool neutral_pending;

static bool serial_idle(void)
{
    return !(*si_status & (SI_BUSY | SI_IRQ)) && !(*mi_interrupt & MI_SI);
}

static bool drain_neutral(bool expect_interrupt)
{
    /* Like SNC1, acknowledge only our unchanged data-word offer. The
       command word and the controller packet are never written. */
    const uint32_t start = TICKS_READ();
    while (TICKS_READ() - start < 32768) {
        const uint32_t status = *si_status;
        if (!(status & SI_BUSY) && (!expect_interrupt || (status & SI_IRQ))) {
            if (status & SI_IRQ) {
                *si_status = 0;
                __asm__ volatile("sync" ::: "memory");
            }
            return serial_idle();
        }
    }
    return false;
}

static void cleanup_serial(void)
{
    if (neutral_pending)
        drain_neutral(true);
    accu_probe_restore_sp_video();
}

static unsigned half(const uint32_t stamp[3])
{
    return stamp[1] - stamp[0] - 1;
}

static int clocks(const struct row *r)
{
    return (int)(2 * (r->close[0] - r->open[2]) + half(r->close) - half(r->open));
}

static struct probe_record *probe_records(struct packet *p)
{
    return (void *)&p->rows[p->expected];
}

static bool register_tap(unsigned mode)
{
    return mode == STATUS_TAP || mode == INTERRUPT_TAP;
}

static bool gated_observer(unsigned mode)
{
    return register_tap(mode) || mode == ROUTED_REPLY;
}

static bool translated(unsigned mode)
{
    return mode == TRANSLATED_REPLY || mode == TRANSLATED_CUT;
}

static bool offer_cut(unsigned mode)
{
    return mode == OFFER_CUT || mode == TRANSLATED_CUT;
}

static unsigned inspect(const struct packet *p, const struct row *r)
{
    unsigned flags = 0;
    const bool serial = p->profile >= SERIAL_FORWARD;
    const bool late = p->profile == SERIAL_LATE;
    const uint32_t *const bank = r->bank;
    const unsigned phase = (2 * ((r->open[2] - p->origin) % 3) + half(r->open)) % PHASES;
    /* The short RDRAM visits must remain entirely within the
       quiet BANK interval. The slow PIF pair can reach the next
       falling edge. Its tail touches only SP and cached memory,
       and the endpoint audit permits a BANK flip on that path. */
    const uint32_t allowed_ri_change = serial ? RI_BANK : 0;
    const unsigned last_age = (late || p->profile >= FLOOR_FORWARD) ?
                              LAST_LATE_AGE : serial ? LAST_SERIAL_AGE : LAST_QUIET_AGE;
    if (!r->done || half(r->open) > 1 || half(r->close) > 1 ||
        r->open[2] - r->open[0] != 4 || r->close[2] - r->close[0] != 3 ||
        phase != r->phase || bank[1] - bank[0] > 96 ||
        (bank[2] & (RI_BANK | RI_ON)) != (RI_BANK | RI_ON) ||
        ((bank[2] ^ bank[3]) & ~allowed_ri_change) ||
        r->open[0] - bank[1] < p->age ||
        r->close[2] - bank[0] > last_age ||
        (late && r->store && bank[2] == bank[3]))
        flags |= BAD_OPEN;
    if (r->tags)
        flags |= BAD_CACHE;
    const uint32_t value = serial ? p->pif[0] : MI_VERSION_WORD;
    if (r->primed != (serial ? p->pif[0] : PRIMER) || r->marker != SPS_MARK ||
        ((r->mode == UNTAPPED || r->mode == TRANSLATED_REPLY || r->mode == ROUTED_REPLY) && r->values[0] != ((r->reads & EARLY) ? value : 0)) ||
        r->values[1] != ((r->reads & LATE) ? value : 0))
        flags |= BAD_DATA;
    if (serial) {
        const unsigned residue = (2 * (r->open[2] - r->reference[0]) +
                                  half(r->open) - half(r->reference)) % SPS_SERIAL_CYCLE;
        const unsigned slot = p->profile >= APERTURE_FORWARD ? r->slot : SPS_SERIAL_SLOT;
        if (r->settled[1] != p->pif[0] || half(r->reference) > 1 || half(r->followup) > 1 ||
            r->reference[2] - r->reference[0] != 3 || r->followup[2] - r->followup[0] != 3 ||
            bank[1] - r->reference[2] > 32768 || r->followup[0] - r->close[2] > 4096 ||
            (p->profile >= AFTER_IMEM_FORWARD && r->open[0] - r->reference[0] < SPS_ROUTE_QUIET) ||
            (SPS_SERIAL_CYCLE + residue - slot) % SPS_SERIAL_CYCLE >= PHASES ||
            (r->si & (SI_BUSY | SI_IRQ)) != (r->store ? SI_IRQ : 0))
            flags |= BAD_SERIAL;
    } else if (r->settled[0] != LEFT || r->settled[1] != (r->store ? WORD : SEED) || r->settled[2] != RIGHT) {
        flags |= BAD_DATA;
    }
    return flags;
}

static bool install(unsigned place, unsigned gap, bool store, bool sync, unsigned reads, bool serial, unsigned mode)
{
    enum { SW, SYNC, LOAD_EARLY, CONSUME_EARLY, LOAD_LATE };
    uint32_t body[SPS_BODY_BYTES / sizeof(uint32_t)];
    memcpy(body, sps_body, sizeof body);
    if (store)
        body[sps_store - sps_body] = sps_ops[SW];
    if (sync)
        body[sps_sync - sps_body] = sps_ops[SYNC];
    uint32_t *const slots = body + (sps_early - sps_body);
    const bool delayed = serial && !register_tap(mode) && gap >= 14;
    uint32_t *const first = slots + (delayed ? 10 : gap);
    if (reads & EARLY)
        first[0] = sps_ops[LOAD_EARLY];
    first[1] = sps_ops[CONSUME_EARLY];
    if (reads & LATE)
        body[sps_late - sps_body] = sps_ops[LOAD_LATE];
    if (serial) {
        /* Return at the same PC in every serial arm, just beyond the
           last load and its consumer. This keeps the full slow serial
           pair in one BANK interval. The RDRAM body keeps its late LW. */
        uint32_t *const tail = body + (sps_early - sps_body) + SERIAL_RETURN_SLOT;
        memcpy(tail, sps_return, sizeof sps_return);
    }
    if (mode == ISSUE_CUT)
        first[0] = *sps_issue_cut;
    if (offer_cut(mode))
        body[sps_store - sps_body] = *sps_issue_cut;
    if (register_tap(mode))
        memcpy(slots, sps_probe_jump, sizeof sps_probe_jump);
    if (delayed) {
        /* Three instructions per taken iteration, including the
           delay slot. Keep the PIF LW at the 12-word control PC. */
        memcpy(slots, sps_delay_loop, sizeof sps_delay_loop);
        const unsigned trips = gap == 14 ? 24 : 36;
        slots[0] |= (place == CACHED ? 30 : 1) * trips;
    }

    if (place == CACHED) {
        accu_install_code((void *)(uintptr_t)body_pc[place], body, sizeof body);
        return true;
    }
    volatile uint32_t *const dest = (void *)(uintptr_t)body_pc[place];
    for (unsigned i = 0; i < sizeof body / sizeof *body; ++i)
        dest[i] = body[i];
    __asm__ volatile("sync" ::: "memory");
    for (unsigned i = 0; i < sizeof body / sizeof *body; ++i)
        if (dest[i] != body[i])
            return false;
    return true;
}

static void visit_body(struct packet *p, struct row r, unsigned tap_delay,
                       uint32_t body, uint32_t target, uint32_t prefix)
{
    const bool serial = p->profile >= SERIAL_FORWARD;
    if (serial) {
        if (!serial_idle()) {
            p->flags |= BAD_SERIAL;
            return;
        }
        neutral_pending = r.store;
    } else {
        sink[0] = SEED;
    }
    LIVE = (struct live){
        .origin = p->origin, .phase = r.phase,
        .body = body, .route_target = target, .route_prefix = prefix,
        .sink = serial ? SPS_PIF_DATA : SINK, .data = serial ? p->pif[0] : WORD,
        .read = r.mode == STATUS_TAP ? SI_STATUS_ADDR :
                r.mode == INTERRUPT_TAP ? MI_INTERRUPT_ADDR : serial ? SPS_PIF_DATA : MI_VERSION_ADDR,
        .prime = serial ? SPS_PIF_DATA : PRIME,
        .age = p->age,
    };
    if (target || gated_observer(r.mode)) {
        LIVE.probe_delay = tap_delay;
        LIVE.probe_resume = SPS_RUNNER + (sps_serial_reference - sps_runner) * 4;
    }
    ((void (*)(struct live *))SPS_RUNNER)(&LIVE);
    memcpy(r.bank, LIVE.bank, sizeof r.bank);
    memcpy(r.open, LIVE.open, sizeof r.open);
    memcpy(r.close, LIVE.close, sizeof r.close);
    r.primed = LIVE.primed;
    memcpy(r.values, LIVE.values, sizeof r.values);
    r.marker = LIVE.marker;
    r.tags = LIVE.tags;
    r.done = LIVE.done;
    memcpy(r.reference, LIVE.reference, sizeof r.reference);
    if (serial) {
        memcpy(r.followup, LIVE.followup, sizeof r.followup);
        r.settled[1] = LIVE.follow_word;
        r.si = *si_status;
    } else {
        for (int i = -1; i <= 1; ++i)
            r.settled[i + 1] = sink[i];
    }
    r.flags = inspect(p, &r);
    if (p->profile >= FLOOR_FORWARD) {
        struct probe_record *const probe = &probe_records(p)[p->count];
        probe->delay = LIVE.probe_delay;
        memcpy(probe->stamp, LIVE.probe_stamp, sizeof probe->stamp);
        if (gated_observer(r.mode) &&
            (half(probe->stamp) > 1 || probe->stamp[2] - probe->stamp[0] != 3 ||
             2 * (probe->stamp[0] - r.open[2]) + half(probe->stamp) - half(r.open) != probe->delay))
            r.flags |= BAD_OPEN;
    }
    if (neutral_pending) {
        if ((!r.done && serial_idle()) || drain_neutral(true))
            neutral_pending = false;
        else
            r.flags |= BAD_SERIAL;
    }
    p->flags |= r.flags;
    p->rows[p->count++] = r;
}

static void visit_at(struct packet *p, struct row r, unsigned tap_delay)
{
    const unsigned offset = p->profile >= SERIAL_FORWARD ? (sps_store - sps_body) * 4 : 0;
    visit_body(p, r, tap_delay, body_pc[r.place] + offset - (translated(r.mode) ? 4 : 0), 0, 0);
}

static void visit(struct packet *p, struct row r)
{
    visit_at(p, r, register_tap(r.mode) ? probe_ages[r.gap] : 0);
}

static unsigned ordered(unsigned i, unsigned count, bool reverse)
{
    return reverse ? count - 1 - i : i;
}

static unsigned read_mask(bool compact, unsigned gap)
{
    if (!compact)
        return (gap == 0 || gap == 3 || gap == 6 || gap == 12 || gap == 24) ?
               (1u << READS) - 1 : 1u << EARLY;
    if (!gap)
        return (1u << NO_READ) | (1u << EARLY) | (1u << LATE);
    if (gap == 24)
        return (1u << NO_READ) | (1u << EARLY);
    return 0;
}

/* The cached MI read's issue residue rotates with the gap. The
   occupied duration drops one clock per independent cached slot,
   stopping at the isolated-read cost. In either SP bank the SW adds
   nine clocks even to the no-read arm, and each MI read adds twelve. */
static int rdram_clocks(const struct row *r)
{
    static const uint16_t sp_alu[] = {1172, 1171, 1173};
    static const uint8_t clean_early[] = {12, 11, 12};
    static const uint8_t occupied[] = {26, 25, 25};
    static const uint8_t clean_late[] = {11, 12, 12};
    const unsigned phase = r->phase % 3;
    if (r->place != CACHED)
        return sp_alu[phase] + 9 * r->store + 12 * __builtin_popcount(r->reads);
    int early = 0;
    if (r->reads & EARLY) {
        early = clean_early[(phase + r->gap) % 3];
        const int busy = (int)occupied[phase] - r->gap;
        if (r->store && busy > early)
            early = busy;
    }
    const int late = (r->reads & LATE) ? clean_late[(phase + early) % 3] : 0;
    return 42 + early + late;
}

static void grade_rdram(struct accu_result *result, const struct packet *p)
{
    unsigned i = 0;
    while (i < p->count) {
        const unsigned gap = p->rows[i].gap;
        const struct row *rows[PLACES][ARMS][ARMS][PHASES][READS] = {0};
        do {
            const struct row *const r = &p->rows[i++];
            const int expect = rdram_clocks(r);
            accu_timing_check(result, clocks(r), expect, expect);
            rows[r->place][r->sync][r->store][r->phase][r->reads] = r;
        } while (i < p->count && p->rows[i].gap == gap);

        const unsigned mask = read_mask(!p->profile, gap);
        for (unsigned x = 0; x < PLACES; ++x)
            for (unsigned y = 0; y < ARMS; ++y)
                for (unsigned phase = 0; phase < PHASES; ++phase) {
                    const struct row *const *const sham = rows[x][y][0][phase];
                    const struct row *const *const post = rows[x][y][1][phase];
                    for (unsigned read = 0; read < READS; ++read) {
                        if (!(mask & (1u << read)))
                            continue;
                        const int shift = clocks(post[read]) - clocks(sham[read]);
                        const int expected = rdram_clocks(post[read]) - rdram_clocks(sham[read]);
                        if (read && (mask & (1u << NO_READ))) {
                            const int excess = shift - (clocks(post[NO_READ]) - clocks(sham[NO_READ]));
                            const int expected_excess = expected -
                                (rdram_clocks(post[NO_READ]) - rdram_clocks(sham[NO_READ]));
                            accu_timing_check(result, excess, expected_excess, expected_excess);
                        } else {
                            accu_timing_check(result, shift, expected, expected);
                        }
                    }
                }
    }
}

static unsigned serial_opening(const struct row *r)
{
    return 2 * (r->open[2] - r->reference[0]) + half(r->open) - half(r->reference);
}

static int serial_close(const struct row *r)
{
    return (int)(serial_opening(r) % SPS_SERIAL_CYCLE) + clocks(r);
}

static unsigned serial_follow(const struct row *r)
{
    return (2 * (r->followup[0] - r->reference[0]) +
            half(r->followup) - half(r->reference)) % SPS_SERIAL_CYCLE;
}

static int serial_floor(const struct row *r)
{
    /* The SP return's RCP phase fixes its slot in the measured
       serial epoch. The long arms share the 12-word LW address. */
    const int shift = (serial_opening(r) + PHASES - r->phase) % 3;
    if (r->place == CACHED) {
        if (r->gap == 14)
            return r->store ? 5475 : 4227;
        if (r->gap == 15)
            return r->store ? 5475 : 5379;
        return 2115 + 10 - r->gap + (r->store ? CACHED_POST_SERVICE : 0);
    }
    if (r->gap == 14)
        return (r->store ? 5657 : 4697) + shift;
    if (r->gap == 15)
        return 5753 + shift;
    return 2585 + 30 * (10 - r->gap) + shift + (r->store ? SP_POST_SERVICE : 0);
}

static void grade_minimum(struct accu_result *result, int observed, int floor)
{
    const int difference = observed - floor;
    accu_timing_check(result, difference < 0 ? difference : 0, 0, 0);
}

static void grade_serial(struct accu_result *result, const struct packet *p)
{
    /* Independent store-only taps locate SP completion one period
       after cached completion. Grade the projected SP reply floor.
       The landed ROM reproduced a no-store reply two periods late
       at the same residue. Grade that residue and retain the number
       of late periods in the packet. */
    for (unsigned i = 0; i < p->count; ++i) {
        const struct row *const r = &p->rows[i];
        const int close = serial_close(r);
        const int expected = serial_floor(r);
        if (r->place == CACHED)
            accu_timing_check(result, close, expected, expected + SPS_SERIAL_CYCLE);
        else
            grade_minimum(result, close, expected);
        if (!r->store || r->place == CACHED)
            accu_timing_check(result, (close - expected) % SPS_SERIAL_CYCLE, 0, 0);
        accu_timing_check(result, serial_follow(r), 0, 0);
    }
}

static void collect_serial(struct packet *p)
{
    const bool reverse = p->profile == SERIAL_REVERSE;
    const bool late = p->profile == SERIAL_LATE;
    for (unsigned g = 0; g < sizeof serial_gaps; ++g) {
        const unsigned gap = serial_gaps[ordered(g, sizeof serial_gaps, reverse)];
        for (unsigned x = 0; x < PLACES; ++x) {
            const unsigned place = ordered(x, PLACES, reverse);
            if ((place == CACHED && (gap != 10 || late)) || (late && gap != 10))
                continue;
            for (unsigned w = 0; w < ARMS; ++w)
                for (unsigned y = 0; y < ARMS; ++y) {
                    const unsigned store = ordered(w, ARMS, reverse);
                    const unsigned sync = ordered(y, ARMS, reverse);
                    if (!install(place, gap, store, sync, EARLY, true, UNTAPPED)) {
                        p->flags |= BAD_DATA;
                        return;
                    }
                    for (unsigned f = 0; f < PHASES; ++f) {
                        const unsigned count = p->count;
                        visit(p, (struct row){.place = place, .store = store,
                              .sync = sync, .reads = EARLY, .gap = gap,
                              .phase = ordered(f, PHASES, reverse)});
                        if (neutral_pending || p->count == count)
                            return;
                    }
                }
        }
    }
}

static void collect_floor(struct packet *p)
{
    static const uint8_t modes[] = {UNTAPPED, ISSUE_CUT, STATUS_TAP, INTERRUPT_TAP};
    const bool reverse = p->profile == FLOOR_REVERSE;
    const unsigned age_count = sizeof probe_ages / sizeof *probe_ages;
    for (unsigned m = 0; m < sizeof modes; ++m) {
        const unsigned kind = modes[m];
        const bool tap = register_tap(kind);
        const unsigned positions = tap ? age_count : kind == ISSUE_CUT ? sizeof cut_gaps : sizeof floor_gaps;
        if (kind == STATUS_TAP) {
            uint32_t image[(SPS_BODY_OFFSET + SPS_BODY_BYTES) / 4];
            memcpy(image, sps_runner, sizeof image);
            memcpy(image + (sps_prepare - sps_runner), sps_probe_patch, sizeof sps_probe_patch);
            accu_install_code((void *)SPS_PROBE_CODE, sps_probe_image, SPS_PROBE_BYTES);
            accu_install_code((void *)SPS_RUNNER, image, sizeof image);
        }
        for (unsigned x = 0; x < 2; ++x)
            for (unsigned g = 0; g < positions; ++g)
                for (unsigned w = 0; w < ARMS; ++w) {
                    const unsigned place = ordered(x, 2, reverse);
                    const unsigned position = ordered(g, positions, reverse);
                    const unsigned gap = tap ? position :
                                         kind == ISSUE_CUT ? cut_gaps[position] : floor_gaps[position];
                    const unsigned store = ordered(w, ARMS, reverse);
                    const unsigned reads = tap ? NO_READ : EARLY;
                    if (!install(place, tap ? 10 : gap, store, false, reads, true, kind)) {
                        p->flags |= BAD_DATA;
                        return;
                    }
                    for (unsigned f = 0; f < PHASES; ++f) {
                        const unsigned count = p->count;
                        visit(p, (struct row){.place = place, .store = store, .reads = reads,
                              .gap = gap, .phase = ordered(f, PHASES, reverse), .mode = kind});
                        if (neutral_pending || p->count == count)
                            return;
                    }
                }
    }
}

static void grade_floor(struct accu_result *result, const struct packet *p)
{
    const struct row *middle[ARMS][PHASES] = {0};
    unsigned unexpected = 0;
    for (unsigned i = 0; i < p->count; ++i) {
        const struct row *const r = &p->rows[i];
        if (!register_tap(r->mode))
            continue;
        const unsigned delay = probe_ages[r->gap];
        const unsigned early = r->place == CACHED ? 1760 : 1856;
        const unsigned late = r->place == CACHED ? 1888 : 1984;
        const unsigned mask = r->mode == STATUS_TAP ? (SI_IO_BUSY | SI_IRQ) : MI_SI;
        unsigned expected = 0;
        if (r->store) {
            if (delay <= early)
                expected = r->mode == STATUS_TAP ? SI_IO_BUSY : 0;
            else if (delay >= late)
                expected = r->mode == STATUS_TAP ? SI_IRQ : MI_SI;
            else
                continue; /* Individual visits can rejoin the next serial slot. */
        }
        unexpected |= (r->values[0] ^ expected) & mask;
    }
    accu_exact(result, unexpected, 0);
    for (unsigned i = 0; i < p->count; ++i) {
        const struct row *const r = &p->rows[i];
        if (r->mode == ISSUE_CUT) {
            /* The cut replaces the LW at its PC. A single Count tap
               bounds issue to two CPU clocks. The middle and drained
               cuts must start after the last settled status witness. */
            const int issue = (int)(2 * (r->values[0] - r->open[2]) - half(r->open));
            const int lower = r->gap == 10 ? 0 : r->gap == 14 ? 2048 : 3072;
            const int upper = r->gap == 10 ? 480 : r->gap == 14 ? 2600 : 3700;
            accu_timing_check(result, issue, lower, upper);
        } else if (r->mode == UNTAPPED) {
            accu_timing_check(result, serial_follow(r), 0, 0);
            grade_minimum(result, serial_close(r), serial_floor(r));
            if (r->gap == 14 && r->place == IMEM)
                middle[r->store][r->phase] = r;
        }
    }
    for (unsigned phase = 0; phase < PHASES; ++phase) {
        const int displaced = serial_close(middle[1][phase]) - serial_close(middle[0][phase]);
        grade_minimum(result, displaced, SPS_SERIAL_CYCLE);
    }
}

#include "sysad_sp_serial_aperture.inc"
#include "sysad_sp_after_offer.inc"

static void collect(struct packet *p)
{
    const bool reverse = p->profile == REVERSE;
    for (unsigned g = 0; g < sizeof gaps; ++g) {
        const unsigned gap = gaps[ordered(g, sizeof gaps, reverse)];
        const unsigned mask = read_mask(!p->profile, gap);
        for (unsigned x = 0; x < PLACES; ++x)
            for (unsigned w = 0; w < ARMS; ++w)
                for (unsigned y = 0; y < ARMS; ++y)
                    for (unsigned a = 0; a < READS; ++a) {
                        const unsigned reads = ordered(a, READS, reverse);
                        if (!(mask & (1u << reads)))
                            continue;
                        const unsigned place = ordered(x, PLACES, reverse);
                        const unsigned store = ordered(w, ARMS, reverse);
                        const unsigned sync = ordered(y, ARMS, reverse);
                        if (!install(place, gap, store, sync, reads, false, UNTAPPED)) {
                            p->flags |= BAD_DATA;
                            return;
                        }
                        for (unsigned f = 0; f < PHASES; ++f)
                            visit(p, (struct row){.place = place, .store = store,
                                  .sync = sync, .reads = reads, .gap = gap,
                                  .phase = ordered(f, PHASES, reverse)});
                    }
    }
}

/* Does the posted SW steal any of the instruction service already in
   progress, or does it only delay a later data read? Keep the store,
   fixed SYNC slot and both possible reads within one ordinary call.
   The ALU-only and late-read arms distinguish those two outcomes. */
static void test(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    const unsigned profile = accu_test_argument();
    const bool serial = profile >= SERIAL_FORWARD;
    const bool floor = profile >= FLOOR_FORWARD;
    const bool aperture = profile >= APERTURE_FORWARD;
    const bool after = profile >= AFTER_IMEM_FORWARD;
    if (serial) {
        struct accu_scope_selection selection;
        if (!accu_scope_read_selection(&selection) || selection.version != ACCU_SCOPE_CONFIG_VERSION ||
            selection.id != ID || selection.parameter != profile || sys_reset_type() != RESET_COLD) {
            accu_skip(result, ACCU_SKIP_BOOT_FIXTURE);
            return;
        }
    }
    const uint32_t start = TICKS_READ();
    if (!accu_probe_claim_sp_video(result))
        return;

    struct packet *const p = &PACKET;
    memset(p, 0, offsetof(struct packet, rows));
    p->magic = MAGIC;
    p->version = after ? 6 : aperture ? 5 : floor ? 4 : 2;
    p->profile = profile;
    p->stride = sizeof(struct row);
    p->runner = SPS_RUNNER;
    for (unsigned i = 0; i < PLACES; ++i)
        p->body[i] = body_pc[i] + (after ? SPS_ROUTE_BRANCH : serial ? (sps_store - sps_body) * 4 : 0);
    p->store = serial ? SPS_PIF_DATA : SINK;
    p->age = profile == SERIAL_LATE ? LATE_SERIAL_AGE : serial ? SPS_SERIAL_AGE : SPS_BANK_AGE;
    if (after) {
        p->expected = after_rows(profile);
    } else if (aperture) {
        p->expected = aperture_rows();
    } else if (floor) {
        p->expected = FLOOR_ROWS;
    } else if (serial) {
        const unsigned bodies = profile == SERIAL_LATE ? 2 : 2 * sizeof serial_gaps + 1;
        p->expected = bodies * ARMS * ARMS * PHASES;
    } else {
        for (unsigned g = 0; g < sizeof gaps; ++g)
            p->expected += __builtin_popcount(read_mask(!profile, gaps[g])) * PLACES * ARMS * ARMS * PHASES;
    }
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    if (p->expected > MAX_ROWS ||
        (floor && offsetof(struct packet, rows) + p->expected * (sizeof(struct row) + sizeof(struct probe_record)) >
                  ACCU_probe_packet_BYTES) ||
        !accu_probe_quiet_ntsc_video() || !accu_guard_rcp_origin(&p->origin) ||
        (*sp_status & 13) != SP_STATUS_HALTED || accu_refresh_devices_busy()) {
        p->flags = BAD_SETUP;
    } else {
        p->sp[0] = *sp_status;
        p->video[0] = *video;
        accu_install_code((void *)SPS_RUNNER, sps_runner, (size_t)(sps_end - sps_runner) * 4);
        if (serial) {
            neutral_pending = false;
            accu_on_cleanup(cleanup_serial);
            for (unsigned i = 0; i < PIF_WORDS; ++i)
                p->pif[i] = pif[i];
            if (!serial_idle() || p->pif[0] != NEUTRAL || (p->pif[PIF_WORDS - 1] & 0xff)) {
                p->flags |= BAD_SETUP;
            } else if (after) {
                collect_after(p);
            } else if (aperture) {
                collect_aperture(p);
            } else if (floor) {
                collect_floor(p);
            } else {
                collect_serial(p);
            }
            for (unsigned i = 0; i < PIF_WORDS; ++i)
                if (p->pif[i] != pif[i])
                    p->flags |= BAD_SERIAL;
        } else {
            sink[-1] = LEFT;
            sink[1] = RIGHT;
            *prime = PRIMER;
            collect(p);
        }
        p->sp[1] = *sp_status;
        p->video[1] = *video;
        if (p->sp[0] != p->sp[1] || p->video[0] || p->video[1] || accu_refresh_devices_busy())
            p->flags |= BAD_SETUP;
    }
    p->elapsed = TICKS_READ() - start;
    if (p->count != p->expected)
        accu_exact(result, p->count, p->expected);
    else
        accu_exact(result, p->flags, 0);
    if (!p->flags && p->count == p->expected) {
        if (after)
            grade_after(result, p);
        else if (aperture)
            grade_aperture(result, p);
        else if (floor)
            grade_floor(result, p);
        else if (serial)
            grade_serial(result, p);
        else
            grade_rdram(result, p);
    }
    size_t bytes = offsetof(struct packet, rows) + p->count * sizeof *p->rows;
    if (floor) {
        const size_t records = p->count * sizeof(struct probe_record);
        memmove(&p->rows[p->count], probe_records(p), records);
        bytes += records;
    }
    accu_probe_capture(ID, p, bytes);
}

static const struct accu_parameter_range ranges[] = {
    {FORWARD, REVERSE, 1, "RDRAM store sweep in reciprocal order"},
    {SERIAL_FORWARD, SERIAL_REVERSE, 1, "Cold neutral serial-word holdout in reciprocal order"},
    {SERIAL_LATE, SERIAL_LATE, 1, "Cold neutral serial-word holdout across falling BANK"},
    {FLOOR_FORWARD, FLOOR_REVERSE, 1, "Cold neutral store completion and untapped replies, reciprocal orders"},
    {APERTURE_FORWARD, APERTURE_REVERSE, 1, "Cold neutral PIF write across serial phases, reciprocal orders"},
    {AFTER_IMEM_FORWARD, AFTER_IMEM_REVERSE, 1, "Cold neutral PIF write from an IMEM delay slot"},
    {AFTER_CACHED_FORWARD, AFTER_CACHED_REVERSE, 1, "Cold neutral PIF write from a cached delay slot"},
    {AFTER_STORE_FORWARD, AFTER_STORE_REVERSE, 1, "Cold neutral IMEM PIF write before a branch"},
};
static const struct accu_parameters parameters = {
    .ranges = ranges, .range_count = sizeof ranges / sizeof *ranges,
};
const struct accu_test_meta accu_meta_4066 = {.parameters = &parameters};

ACCU_TEST_TABLE(accu_sysad_sp_resident_tests) = {
    {ID, "cpu.sp-resident-store-read (CPU clocks)", test,
     .flags = ACCU_TEST_RCP_PHASE_ENTRY | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_4066},
    {0},
};
