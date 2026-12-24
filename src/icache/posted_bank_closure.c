#include "cpu/count_phase.h"
#include "fault.h"
#include "posted_bank_closure_layout.h"
#include "probe_capture.h"
#include "probe_devices.h"
#include "rdram_fixtures.h"
#include "refresh.h"
#include "refresh_hw.h"
#include "scratch_code.h"
#include "test_policy.h"

#include <rdk.h>
#include <string.h>

enum { ID = 2851, MAGIC = 0x50424331, PHASES = 6, VISITS = 2 };
enum { REFRESH_A, REFRESH_B, OPEN, CLEAN_TURN, DIRTY_TURN, REFRESH_DIRTY_A, REFRESH_DIRTY_B, STATES };
enum { WARM0, WARM1, WARM2, COLD0, COLD1, COLD2, READ_A, READ_B, ARMS };
enum { CELLS = STATES * PHASES * ARMS, ROWS = VISITS * CELLS };
enum { BAD_SETUP = 1, BAD_REFRESH = 2, BAD_TAG = 4, BAD_DATA = 8, BAD_STAMP = 16, BAD_STATUS = 32 };
enum { RI_REFRESH = 0xa4700010u, RI_BANK = 1u << 16, RI_ENABLE = 1u << 17, RI_OPTIMIZE = 1u << 18 };
enum { OPTIMIZE_OFF = 1, SINK_DIRTY = 0x100u << ((PBC_SINK >> 20) & 7) };

struct sample {
    uint32_t time[6], slot[2], edge[4], ri[2], tags[2], primes[3], witness, gate, done, bank_status[2];
    uint32_t pre_status;
};
struct row {
    struct sample sample;
    uint32_t state, arm, phase, visit, flags, whole, prefix, backing[3];
};
struct packet {
    uint32_t magic, version, id, count, flags, origin, code, opening, slots, redirect, target, sink, other;
    uint32_t parameter, initial_ri, restored_ri;
    struct row row[ROWS];
};

#define LIVE (*(struct sample *)PBC_LIVE)
#define PACKET (*(struct packet *)ACCU_SCRATCH(probe_packet))
#define PHYSICAL(x) ((x) & 0x1fffffffu)
static volatile const uint32_t *const vi = (void *)0xa4400000;
static uint32_t saved_taglo, saved_taghi, saved_ri;
static bool changed_optimization;
extern const uint32_t pbc_image[], pbc_open[], pbc_slots[], pbc_ops[], pbc_redirect[], pbc_target[];

_Static_assert(sizeof(struct sample) == 100 && offsetof(struct sample, slot) == PBC_SLOT &&
               offsetof(struct sample, edge) == PBC_EDGES &&
               offsetof(struct sample, primes) == PBC_PRIMES && offsetof(struct sample, gate) == PBC_GATE &&
               offsetof(struct sample, done) == PBC_DONE &&
               offsetof(struct sample, bank_status) == PBC_BANK_STATUS &&
               offsetof(struct sample, pre_status) == PBC_PRE_STATUS &&
               sizeof(struct row) == 140 && offsetof(struct packet, row) == 64 &&
               sizeof PACKET <= ACCU_probe_packet_BYTES, "PBC1 live and wire layout");
_Static_assert(PBC_CODE >= ACCU_SCRATCH_BASE && PBC_CODE + PBC_CODE_BYTES < PBC_LIVE &&
               PBC_LIVE + sizeof(struct sample) < ACCU_SCRATCH_BASE + ACCU_probe_packet_OFFSET &&
               (PBC_TARGET & 31) == 0 && (PBC_TARGET & 0x3fff) + 32 <= (PBC_CODE & 0x3fff) &&
               ((PBC_TARGET ^ PBC_TARGET_PRIME) & 0x1ffff800u) == 0 &&
               PHYSICAL(PBC_TARGET) < ACCU_BASE_RAM_BYTES && PHYSICAL(PBC_SINK) >= ACCU_BASE_RAM_BYTES &&
               ((PBC_SINK ^ PBC_OTHER) & 0x1ff00000u) == 0 && (PBC_SINK ^ PBC_OTHER) == 0x800 &&
               PHYSICAL(PBC_OTHER) + 64 < ACCU_EXPANSION_FIXTURE_END, "PBC1 disjoint code and sink devices");

static bool cold(unsigned arm)
{
    return arm >= COLD0 && arm <= COLD2;
}

static unsigned posts(unsigned arm)
{
    return arm >= READ_A ? 0 : arm % 3;
}

static const unsigned setups[STATES] = {
    [REFRESH_A] = 0, [REFRESH_B] = 1, [OPEN] = PBC_CONTROL,
    [CLEAN_TURN] = PBC_CONTROL | 1, [DIRTY_TURN] = PBC_CONTROL | PBC_WRITE_OTHER | 1,
    [REFRESH_DIRTY_A] = PBC_PRE_DIRTY, [REFRESH_DIRTY_B] = PBC_PRE_DIRTY | 1,
};

static uint32_t refresh_configuration(const struct packet *p)
{
    return (p->initial_ri & ~RI_BANK) & ~(p->parameter == OPTIMIZE_OFF ? RI_OPTIMIZE : 0);
}

static uint32_t seed(uintptr_t address)
{
    return 0x1541e769u ^ (PHYSICAL(address) << 2);
}

static volatile uint32_t *ram(uintptr_t address)
{
    return (void *)address;
}

static void prepare(uintptr_t address)
{
    data_cache_hit_writeback_invalidate((void *)((address & ~0x20000000u) - 16), 64);
    for (int i = -4; i < 12; ++i)
        ram(address)[i] = seed(address + 4 * i);
    __asm__ volatile("sync" ::: "memory");
}

static void install(unsigned arm)
{
    const unsigned op = arm < READ_A ? posts(arm) : 3 + arm - READ_A;
    uint32_t image[PBC_CODE_BYTES / 4];
    memcpy(image, pbc_image, sizeof image);
    memcpy(image + (pbc_slots - pbc_image), pbc_ops + op * 2, 2 * sizeof(uint32_t));
    accu_install_code((void *)PBC_CODE, image, sizeof image);
}

static uint32_t pc(const uint32_t *label)
{
    return PBC_CODE + 4 * (label - pbc_image);
}

static unsigned check(struct row *r, uint32_t origin, uint32_t expected_ri)
{
    const struct sample *const s = &r->sample;
    unsigned flags = 0;
    const unsigned half = s->time[1] - s->time[0] - 1;
    const uint32_t pair = s->slot[1] - s->slot[0];
    if (!accu_count_phase_cycles(s->time, &r->whole) || pair < 1 || pair > 2 ||
        2 * ((s->time[2] - origin) % 3) + half != r->phase)
        flags |= BAD_STAMP;
    else {
        /* The delay slot can observe the cold target stall. Its companion
           stamp is the third clock after it, inside the target line. */
        r->prefix = 2 * (s->slot[0] - s->time[2]) + pair - 1 - half;
        if (r->whole - r->prefix != 1)
            flags |= BAD_STAMP;
    }
    const uint32_t spacing = s->edge[3] - s->edge[1];
    const uint32_t start = s->time[2] - s->gate;
    if (s->done != PBC_MARKER ||
        !(s->ri[0] & RI_BANK) || (s->ri[0] & ~RI_BANK) != expected_ri ||
        s->ri[0] != s->ri[1] ||
        !(s->edge[1] - s->edge[0]) || s->edge[1] - s->edge[0] > 96 ||
        !(s->edge[3] - s->edge[2]) || s->edge[3] - s->edge[2] > 96 ||
        spacing < 1000 || spacing > 16000 || s->gate != s->edge[3] + PBC_AGE ||
        start < 32 || start > 40 || s->time[5] - s->edge[2] >= 1000)
        flags |= BAD_REFRESH;

    const uint32_t itag = ((PHYSICAL(PBC_TARGET) & ~0xfffu) >> 4) | 0x80;
    if ((cold(r->arm) ? (s->tags[0] & 0xc0) != 0 : (s->tags[0] & 0xffffffc0u) != itag) ||
        (s->tags[1] & 0xffffffc0u) != itag)
        flags |= BAD_TAG;

    const unsigned setup = setups[r->state];
    const uintptr_t prime = setup & 1 ? PBC_OTHER : PBC_SINK;
    const uint32_t fresh = !(setup & PBC_CONTROL) ? 0 : r->state == DIRTY_TURN ? PBC_DIRTY : seed(prime);
    const uint32_t wanted = r->arm < READ_A ? PBC_RESULT
        : seed((r->arm == READ_A ? PBC_SINK : PBC_OTHER) + 32u);
    if (s->primes[0] != seed(prime) || s->primes[1] != seed(PBC_TARGET_PRIME) ||
        s->primes[2] != fresh || s->witness != wanted)
        flags |= BAD_DATA;

    r->backing[0] = ram(PBC_SINK)[0];
    r->backing[1] = ram(PBC_SINK)[2];
    r->backing[2] = ram(PBC_OTHER)[0];
    const unsigned written = posts(r->arm);
    const bool initial_dirty = setup & PBC_PRE_DIRTY;
    const bool opening_dirty = r->state == DIRTY_TURN || (initial_dirty && !(expected_ri & RI_OPTIMIZE));
    const unsigned displaced = setup & 1 ? READ_A : READ_B;
    const bool closing_dirty = written || (opening_dirty && r->arm != displaced);
    if (!!(s->pre_status & SINK_DIRTY) != initial_dirty ||
        !!(s->bank_status[0] & SINK_DIRTY) != opening_dirty ||
        !!(s->bank_status[1] & SINK_DIRTY) != closing_dirty)
        flags |= BAD_STATUS;

    for (int i = -4; i < 12; ++i) {
        const uint32_t sink = (i == 0 && written) || (i == 2 && written == 2)
            ? PBC_STORED : seed(PBC_SINK + 4 * i);
        const uint32_t other = i == 0 && r->state == DIRTY_TURN ? PBC_DIRTY : seed(PBC_OTHER + 4 * i);
        if (ram(PBC_SINK)[i] != sink || ram(PBC_OTHER)[i] != other)
            flags |= BAD_DATA;
    }
    return flags;
}

static bool set_optimization(uint32_t optimization)
{
    const uint32_t initial = refresh_read(RI_REFRESH);
    if ((initial & RI_OPTIMIZE) == optimization)
        return true;
    const uint32_t start = refresh_count();
    /* As in #1231, let a witnessed edge settle before changing OPT.
       Writing back a stale BANK bit can stall the controller. */
    do {
        if ((refresh_read(RI_REFRESH) ^ initial) & RI_BANK) {
            const uint32_t edge = refresh_count();
            while (refresh_count() - edge < TICKS_FROM_US(2)) {}
            const uint32_t ri = refresh_read(RI_REFRESH);
            refresh_write(RI_REFRESH, (ri & ~RI_OPTIMIZE) | optimization);
            return (refresh_read(RI_REFRESH) & RI_OPTIMIZE) == optimization;
        }
    } while (refresh_count() - start < TICKS_FROM_US(250));
    return false;
}

static void restore(void)
{
    if (changed_optimization && !set_optimization(saved_ri & RI_OPTIMIZE))
        PACKET.flags |= BAD_REFRESH;
    PACKET.restored_ri = refresh_read(RI_REFRESH);
    __asm__ volatile("mtc0 %0,$28; mtc0 %1,$29; nop; nop; nop"
                     :: "r"(saved_taglo), "r"(saved_taghi) : "memory");
    accu_probe_restore_video();
}

static const struct row *visit_row(const struct packet *p, unsigned visit, unsigned state,
                                   unsigned arm, unsigned phase)
{
    const unsigned cell = (state * ARMS + arm) * PHASES + phase;
    return &p->row[visit ? ROWS - 1 - cell : cell];
}

static void score(struct accu_result *result, const struct packet *p)
{
    static const int32_t cold_zero[] = {52, 51, 51};
    static const int32_t same_row_cost[][3] = {{6, 7, 6}, {22, 24, 23}};
    static const int32_t clean_turn_cost[][3] = {{7, 8, 8}, {8, 7, 7}};
    static const int32_t read_hit[] = {41, 40, 41}, read_clean[] = {49, 48, 48};
    static const int32_t read_dirty[] = {52, 51, 51};
    static const unsigned refresh_states[] = {REFRESH_A, REFRESH_B, REFRESH_DIRTY_A, REFRESH_DIRTY_B};
    const bool optimize = refresh_configuration(p) & RI_OPTIMIZE;
    for (unsigned visit = 0; visit < VISITS; ++visit) {
        for (unsigned phase = 0; phase < PHASES; ++phase) {
            const unsigned bin = phase % 3;
            int32_t posting[STATES][2], reads[STATES][2];
            for (unsigned state = 0; state < STATES; ++state) {
                const int32_t cold_base = visit_row(p, visit, state, COLD0, phase)->whole;
                const int32_t warm_base = visit_row(p, visit, state, WARM0, phase)->whole;
                accu_timing_check(result, cold_base, cold_zero[bin], cold_zero[bin]);
                for (unsigned n = 0; n < 3; ++n) {
                    const int32_t warm = visit_row(p, visit, state, WARM0 + n, phase)->whole;
                    accu_timing_check(result, warm, 8, 8);
                    if (n) {
                        const int32_t miss = visit_row(p, visit, state, COLD0 + n, phase)->whole;
                        posting[state][n - 1] = (miss - warm) - (cold_base - warm_base);
                    }
                }
                reads[state][0] = visit_row(p, visit, state, READ_A, phase)->whole;
                reads[state][1] = visit_row(p, visit, state, READ_B, phase)->whole;
            }
            for (unsigned n = 0; n < 2; ++n) {
                accu_timing_check(result, posting[OPEN][n], same_row_cost[n][bin], same_row_cost[n][bin]);
                accu_timing_check(result, posting[CLEAN_TURN][n] - posting[OPEN][n],
                                  clean_turn_cost[n][bin], clean_turn_cost[n][bin]);
                accu_timing_check(result, posting[DIRTY_TURN][n] - posting[CLEAN_TURN][n], 3, 3);
            }
            accu_timing_check(result, reads[OPEN][0], read_hit[bin], read_hit[bin]);
            accu_timing_check(result, reads[OPEN][1], read_clean[bin], read_clean[bin]);
            accu_timing_check(result, reads[CLEAN_TURN][0], read_clean[bin], read_clean[bin]);
            accu_timing_check(result, reads[CLEAN_TURN][1], read_hit[bin], read_hit[bin]);
            accu_timing_check(result, reads[DIRTY_TURN][0], read_dirty[bin], read_dirty[bin]);
            accu_timing_check(result, reads[DIRTY_TURN][1], read_hit[bin], read_hit[bin]);
            for (unsigned i = 0; i < sizeof refresh_states / sizeof *refresh_states; ++i) {
                const unsigned state = refresh_states[i];
                const unsigned control = state == REFRESH_DIRTY_B && !optimize ? DIRTY_TURN
                    : setups[state] & 1 ? CLEAN_TURN : OPEN;
                for (unsigned n = 0; n < 2; ++n) {
                    const int32_t dirty_read = state == REFRESH_DIRTY_A && !optimize && n == 1 ? 3 : 0;
                    accu_timing_check(result, reads[state][n] - reads[control][n], dirty_read, dirty_read);
                    accu_timing_check(result, posting[state][n] - posting[control][n], 0, 0);
                }
            }
        }
    }
}

static void capture(struct accu_result *result)
{
    struct packet *const p = &PACKET;
    if ((p->initial_ri ^ p->restored_ri) & ~RI_BANK)
        p->flags |= BAD_REFRESH;
    if (p->count != ROWS)
        p->flags |= BAD_SETUP;
    if (result->kind != ACCU_FAULT) {
        accu_exact(result, p->flags, 0);
        if (!p->flags)
            score(result, p);
    }
    accu_probe_capture(ID, p, offsetof(struct packet, row) + p->count * sizeof(struct row));
}

/* Changes only the sink's last access relative to two BANK edges.
   A separately prepared first LW witnesses either row without touching
   the sink in the paired posted-store and refill visit. */
static void posted_bank_closure(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    if (!accu_expansion_workspace(PHYSICAL(PBC_SINK) - 16, PBC_OTHER - PBC_SINK + 64)) {
        accu_skip(result, ACCU_SKIP_EXPANSION);
        return;
    }
    struct packet *const p = &PACKET;
    *p = (struct packet){.magic = MAGIC, .version = 3, .id = ID, .code = PBC_CODE,
                         .opening = pc(pbc_open), .slots = pc(pbc_slots), .redirect = pc(pbc_redirect),
                         .target = PBC_TARGET, .sink = PBC_SINK, .other = PBC_OTHER,
                         .parameter = accu_test_argument()};
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    __asm__ volatile("mfc0 %0,$28; mfc0 %1,$29" : "=r"(saved_taglo), "=r"(saved_taghi));
    p->initial_ri = saved_ri = refresh_read(RI_REFRESH);
    changed_optimization = false;
    accu_probe_save_video();
    accu_on_cleanup(restore);
    accu_after_cleanup(capture);
    if (!accu_guard_rcp_origin(&p->origin) || !accu_probe_quiet_ntsc_video() || vi[0] ||
        accu_refresh_devices_busy() || !(saved_ri & RI_ENABLE)) {
        p->flags = BAD_SETUP;
        goto done;
    }

    if (p->parameter == OPTIMIZE_OFF && (saved_ri & RI_OPTIMIZE)) {
        changed_optimization = true;
        if (!set_optimization(0)) {
            p->flags = BAD_REFRESH;
            goto done;
        }
    }
    const uint32_t expected_ri = refresh_configuration(p);
    *(volatile uint32_t *)PBC_TARGET_PRIME = seed(PBC_TARGET_PRIME);
    accu_install_code((void *)PBC_TARGET, pbc_target, 32);
    for (unsigned visit = 0; visit < VISITS; ++visit) {
        for (unsigned i = 0; i < CELLS; ++i) {
            const unsigned cell = visit ? CELLS - 1 - i : i;
            struct row *r = &p->row[p->count++];
            *r = (struct row){.state = cell / (ARMS * PHASES), .phase = cell % PHASES,
                              .arm = cell / PHASES % ARMS, .visit = visit};
            if (i % PHASES == 0)
                install(r->arm);
            prepare(PBC_SINK);
            prepare(PBC_OTHER);
            LIVE = (struct sample){0};
            const unsigned state = setups[r->state];
            ((void (*)(struct sample *, uint32_t, unsigned, unsigned))PBC_CODE)(
                &LIVE, p->origin, state | (cold(r->arm) ? PBC_COLD : 0), r->phase);
            r->sample = LIVE;
            r->flags = check(r, p->origin, expected_ri);
            p->flags |= r->flags;
        }
    }
    if (accu_refresh_devices_busy())
        p->flags |= BAD_SETUP;
done:
    return;
}

static const struct accu_parameter_range ranges[] = {
    {OPTIMIZE_OFF, OPTIMIZE_OFF, 1, "Refresh optimization disabled"},
};
static const struct accu_parameters parameters = {.ranges = ranges, .range_count = 1};
const struct accu_test_meta accu_meta_2851 = {.parameters = &parameters};

ACCU_TEST_TABLE(accu_posted_bank_closure_tests) = {
    {ID, "cpu.posted-word-after-bank-refresh (CPU clocks)", posted_bank_closure, .expansion = true,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI | ACCU_TEST_RCP_PHASE_ENTRY, .meta = &accu_meta_2851},
    {0},
};
