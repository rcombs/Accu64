#include "probe_capture.h"
#include "probe_devices.h"
#include "rdp/rdp_test.h"
#include "rdram_fixtures.h"
#include "refresh.h"
#include "refresh_hw.h"
#include "ri_bank_sp_handoff_layout.h"
#include "scratch_code.h"

#include <rdk.h>
#include <stddef.h>

enum {
    ID = 2427, MAGIC = 0x52425332, /* RBS2 */
    DEVICES = 2, DIRECTIONS = 2, TARGETS = 3, ARMS = 3, VISITS = 2,
    HANDOFF = 0, READ_ONLY, PARKED_SP,
    ROW = 0x800, BANK_DISTANCE = 0x100000, SCRUB = 0x1000,
    PRIMARY = ACCU_EXPANSION_CPU_PAGE - BANK_DISTANCE + 0x80, SECONDARY = 0x435080,
    LOCAL = 0x400, LENGTH = 8, GUARD = 0x7a42fc18, PARKED = 0x423d19b6,
    RI_BANK = 0x10000, RI_ENABLE = 0x20000, SLOT_VISITS = DEVICES * DIRECTIONS * TARGETS * ARMS,
    EDGE_VISITS = DEVICES * DIRECTIONS * 2 * 2, PER_VISIT = SLOT_VISITS + EDGE_VISITS, ROWS = PER_VISIT * VISITS,
    BAD_SETUP = 1, BAD_PHASE = 2, BAD_DATA = 4, BAD_SP = 8, BAD_STATUS = 16,
    ACCU_bank_sp_work_OFFSET = 0x7000, ACCU_bank_sp_work_BYTES = 216,
};

struct edge { uint32_t lo, before, after, hi; };
struct bracket { uint32_t lo, ri, status, hi; };
struct access { uint32_t lo, observation, hi, value; };
struct sample {
    struct edge edge;
    struct bracket before;
    struct access first;
    struct bracket between;
    struct access second;
    struct bracket after;
};
struct plan { uint32_t first, second, scrub, anchor, first_word, second_word, bank, edge; };
struct work { struct sample sample; struct plan plan; uint64_t saved[10]; uint32_t edge_poll_max; };
struct row {
    uint32_t visit, anchor, target, bank, direction, arm, edge_only, complete, flags;
    struct sample sample;
    uint32_t sp_status, sp_mem, sp_dram, sp_len, raw_mi;
    uint32_t local[2], local_guard, ram_guard;
    uint32_t edge_poll_max;
};
struct chip { uint32_t type, id, select, maker; };
struct packet {
    uint32_t magic, version, stride, count, complete, flags, elapsed;
    uint32_t code, first_pc, second_pc, ri_before, ri_after, mi_before, mi_after;
    uint32_t vi_before, vi_quiet, vi_after, h_sync, window, busy_before, busy_after;
    struct chip chip[DEVICES];
    struct row rows[ROWS];
};

#define WORK (*(struct work *)ACCU_SCRATCH(bank_sp_work))
#define REPORT (*(struct packet *)ACCU_SCRATCH(probe_packet))
#define WORK_PC(symbol) (RBSH_CODE + 4 * ((symbol) - rbsh_image))
#define UNSIGNED_DELTA(a, b) ((uint32_t)((a) - (b)))

extern const uint32_t rbsh_image[], rbsh_end[], rbsh_first[], rbsh_second[];
static volatile uint32_t *const sp = (void *)0xa4040000u;
static volatile uint32_t *const local = (void *)(0xa4000000u + LOCAL);
static volatile const uint32_t *const vi = (void *)0xa4400000u;
static volatile const uint32_t *const ri = (void *)0xa4700010u;
static volatile uint32_t *const mi = (void *)0xa4300000u;
static const uint32_t bases[] = {PRIMARY, SECONDARY};
static const uint32_t offsets[] = {0, ROW, BANK_DISTANCE};

ACCU_SCRATCH_CHECK(bank_sp_work, sizeof(struct work), 16);
_Static_assert(RBSH_CODE >= ACCU_SCRATCH_BASE &&
               RBSH_CODE + RBSH_CODE_BYTES <= ACCU_SCRATCH_BASE + ACCU_bank_sp_work_OFFSET &&
               ACCU_SCRATCH_BASE + ACCU_bank_sp_work_OFFSET + sizeof WORK < 0x80000000u + PRIMARY - 4 &&
               0x80000000u + PRIMARY + SCRUB + 16 < ACCU_SCRATCH_BASE + ACCU_PROBE_PACKET_OFFSET &&
               PRIMARY + BANK_DISTANCE - 4 >= ACCU_EXPANSION_CPU_PAGE &&
               PRIMARY + BANK_DISTANCE + SCRUB + 16 <= ACCU_EXPANSION_CPU_PAGE_END &&
               SECONDARY >= ACCU_EXPANSION_BASE &&
               SECONDARY + BANK_DISTANCE + SCRUB + 16 < ACCU_EXPANSION_FIXTURE_END &&
               (PRIMARY & 7) == 0 && (SECONDARY & 7) == 0 &&
               offsetof(struct sample, before) == RBSH_BEFORE && offsetof(struct sample, first) == RBSH_FIRST &&
               offsetof(struct sample, between) == RBSH_BETWEEN && offsetof(struct sample, second) == RBSH_SECOND &&
               offsetof(struct sample, after) == RBSH_AFTER && offsetof(struct work, plan) == RBSH_PLAN &&
               offsetof(struct work, saved) == RBSH_SAVED &&
               offsetof(struct work, edge_poll_max) == RBSH_EDGE_POLL_MAX &&
               sizeof REPORT + 64 <= ACCU_probe_packet_BYTES,
               "RBS2 sampler, packet and owned addresses");

static uint32_t read_mi_mode(void)
{
    return mi[0] & 0x27f;
}

static uint32_t mi_restore_word(void)
{
    return (REPORT.mi_before & 0x7fu) | (REPORT.mi_before & 0x200u ? 0x2000u : 0x1000u);
}

static void restore(void)
{
    mi[0] = mi_restore_word();
    accu_probe_restore_sp_video();
    REPORT.vi_after = vi[0];
    REPORT.mi_after = read_mi_mode();
    REPORT.ri_after = *ri;
    REPORT.busy_after = accu_refresh_devices_busy();
}

static struct chip read_chip(unsigned selector)
{
    struct chip chip;
    const unsigned address = 0xa3f00000u + selector * 0x800;
    /* RBS1 unicast MI read mode, used only outside the sampled window. */
    __asm__ volatile(".set push\n\t.set noreorder\n\tsw %[read],0(%[mi])\n\tsync\n\t"
                     "lw %[type],0(%[chip])\n\tlw %[id],4(%[chip])\n\t"
                     "lw %[select],32(%[chip])\n\tlw %[maker],36(%[chip])\n\t"
                     "sw %[restore],0(%[mi])\n\tsync\n\t.set pop"
                     : [type] "=&r"(chip.type), [id] "=&r"(chip.id),
                       [select] "=&r"(chip.select), [maker] "=&r"(chip.maker)
                     : [mi] "r"(mi), [chip] "r"(address),
                       [read] "r"((REPORT.mi_before & 0x7fu) | 0x2000u),
                       [restore] "r"(mi_restore_word()) : "memory");
    return chip;
}

static volatile uint32_t *ram(unsigned physical)
{
    return (void *)(uintptr_t)(0xa0000000u | physical);
}

static uint32_t word(unsigned physical)
{
    return 0xb726e35cu ^ (physical * 0x9e3779b9u);
}

static void seed_line(unsigned address)
{
    data_cache_hit_writeback_invalidate((void *)(uintptr_t)(0x80000000u | (address - 4)), 20);
    *ram(address - 4) = GUARD;
    for (unsigned i = 0; i < 16; i += 4)
        *ram(address + i) = word(address + i);
}

static uint32_t check_line(unsigned address)
{
    uint32_t mismatch = *ram(address - 4) ^ GUARD;
    for (unsigned i = 0; i < 16; i += 4)
        mismatch |= *ram(address + i) ^ word(address + i);
    return mismatch;
}

static void install(unsigned address, uint32_t instruction)
{
    *(volatile uint32_t *)(uintptr_t)(address | 0x20000000u) = instruction;
    dma_barrier();
    inst_cache_hit_invalidate((void *)(uintptr_t)address, 4);
}

static unsigned check_phase(const struct row *r)
{
    const struct sample *s = &r->sample;
    const bool ordered = UNSIGNED_DELTA(s->between.lo, s->first.hi) < 2048 &&
        UNSIGNED_DELTA(s->after.lo, s->second.hi) < 2048;
    if (UNSIGNED_DELTA(s->edge.hi, s->edge.lo) > 120 || (s->edge.before ^ s->edge.after) != RI_BANK ||
        !!(s->edge.after & RI_BANK) != r->bank || !(s->edge.after & RI_ENABLE) ||
        s->before.ri != s->edge.after || s->between.ri != s->edge.after || !ordered ||
        UNSIGNED_DELTA(s->first.lo, s->edge.hi) < RBSH_FIRST_AGE ||
        UNSIGNED_DELTA(s->first.lo, s->edge.hi) > RBSH_FIRST_AGE + 24 ||
        UNSIGNED_DELTA(s->first.hi, s->first.lo) > RBSH_BUSY_LIMIT ||
        UNSIGNED_DELTA(s->before.hi, s->before.lo) > 160 ||
        UNSIGNED_DELTA(s->between.hi, s->between.lo) > 160 ||
        UNSIGNED_DELTA(s->after.hi, s->after.lo) > 160)
        return BAD_PHASE;

    if (r->edge_only) {
        /* A line can pass without a BANK change. Bound the actual gaps
           between polls so two changes cannot hide in an unobserved span. */
        if ((s->second.value ^ s->second.observation) != RI_BANK ||
            s->second.value != s->between.ri || s->second.observation != s->after.ri ||
            UNSIGNED_DELTA(s->second.hi, s->second.lo) > 120 ||
            UNSIGNED_DELTA(s->after.lo, s->second.hi) < RBSH_SETTLE_AGE ||
            UNSIGNED_DELTA(s->after.lo, s->second.hi) > RBSH_SETTLE_AGE + 24 ||
            !r->edge_poll_max || r->edge_poll_max > 120)
            return BAD_PHASE;
    } else if (s->after.ri != s->edge.after ||
               UNSIGNED_DELTA(s->second.lo, s->edge.hi) < RBSH_SECOND_AGE ||
               UNSIGNED_DELTA(s->second.lo, s->edge.hi) > RBSH_SECOND_AGE + 24 ||
               UNSIGNED_DELTA(s->second.hi, s->second.lo) > RBSH_BUSY_LIMIT ||
               UNSIGNED_DELTA(s->after.hi, s->edge.lo) >= 2048) {
        return BAD_PHASE;
    }
    return 0;
}

static void observe(struct row *r)
{
    const bool reverse = r->direction != 0;
    const bool dma = r->arm != PARKED_SP && (reverse || !r->edge_only);
    const bool write = reverse && r->arm == HANDOFF;
    const unsigned dma_address = reverse ? r->anchor : r->target;
    const uint32_t dma_port = write ? 0xa404000cu : 0xa4040008u;
    const uint32_t first_op = reverse ? (dma ? 0xae140000u : 0) :
        (r->arm == READ_ONLY ? 0x8e140000u : 0xae140000u);

    const uint32_t second_op = r->edge_only ? 0 :
        reverse ? 0x8e350000u : dma ? 0xae350000u : 0;
    install(REPORT.first_pc, first_op);
    install(REPORT.second_pc, second_op);
    local[-1] = local[2] = local[3] = GUARD;
    for (unsigned i = 0; i < 2; ++i)
        local[i] = write ? word(dma_address + i * 4) : PARKED;
    sp[0] = LOCAL;
    sp[1] = dma_address;
    WORK.plan = (struct plan){
        .first = reverse ? dma_port : (uintptr_t)ram(r->anchor),
        .second = reverse ? (uintptr_t)ram(r->target) : dma_port,
        .scrub = (uintptr_t)ram(r->anchor + SCRUB), .anchor = (uintptr_t)ram(r->anchor),
        .first_word = reverse ? LENGTH - 1 : word(r->anchor),
        .second_word = reverse ? PARKED : LENGTH - 1,
        .bank = r->bank * RI_BANK, .edge = r->edge_only,
    };
    dma_barrier();
    r->complete = ((unsigned (*)(struct work *))RBSH_CODE)(&WORK);

    if (r->complete == 1) {
        r->sample = WORK.sample;
        r->edge_poll_max = WORK.edge_poll_max;
        r->flags = check_phase(r);
        if (r->sample.first.value != (reverse ? LENGTH - 1 : word(r->anchor)) ||
            (!r->edge_only && r->sample.second.value != (reverse ? word(r->target) : LENGTH - 1)))
            r->flags |= BAD_DATA;
    } else {
        r->flags |= r->complete == 2 ? BAD_SP : BAD_PHASE;
        return;
    }
    r->sp_status = sp[4];
    r->sp_mem = sp[0];
    r->sp_dram = sp[1];
    r->sp_len = sp[write ? 3 : 2];
    r->raw_mi = mi[2];
    r->local_guard = (local[-1] ^ GUARD) | (local[2] ^ GUARD) | (local[3] ^ GUARD);
    r->ram_guard = check_line(r->anchor) | check_line(r->target) | check_line(r->anchor + SCRUB);

    for (unsigned i = 0; i < 2; ++i) {
        r->local[i] = local[i];
        const uint32_t expected = dma ? word(dma_address + i * 4) : PARKED;
        r->local_guard |= r->local[i] ^ expected;
    }
    if (r->local_guard || r->ram_guard)
        r->flags |= BAD_DATA;
    /* Address programming in the parked control can echo the previous
       terminal cursor. Its unchanged DMEM and IRQ are the dry witnesses. */
    if ((r->sp_status & 0xd) != 1 || (r->raw_mi & 1) ||
        (dma && (r->sp_dram != dma_address + LENGTH ||
                 r->sp_mem != LOCAL + LENGTH || r->sp_len != 0xff8)))
        r->flags |= BAD_SP;
}

static struct row plan(unsigned visit, unsigned position)
{
    struct row r = {.visit = visit};
    if (position < SLOT_VISITS) {
        r.arm = position % ARMS;
        r.target = offsets[position / ARMS % TARGETS];
        r.direction = position / (ARMS * TARGETS) % DIRECTIONS;
        r.anchor = bases[position / (ARMS * TARGETS * DIRECTIONS)];
        r.bank = visit;
    } else {
        position -= SLOT_VISITS;
        r.edge_only = 1;
        r.bank = position & 1;
        r.direction = position / 2 % DIRECTIONS;
        r.anchor = bases[position / (4 * DIRECTIONS)] + (position / (2 * DIRECTIONS) % 2) * BANK_DISTANCE;
    }
    r.target += r.anchor;
    return r;
}

static bool known_device(const struct chip *chip)
{
    return chip->type == 0xb4190010u && chip->maker == 0x500 && chip->select == 0;
}

/* Read RI outside the SP completion loop. The bank values bracket the transfer
 * and reveal parity only, since two transitions return the bit to its starting
 * value. */
static void score_status(void)
{
    if (!known_device(&REPORT.chip[0]) || !known_device(&REPORT.chip[1]) ||
        REPORT.chip[0].id == REPORT.chip[1].id || (REPORT.ri_before & ~RI_BANK) != 0x7e3634u)
        return;

    unsigned covered = 0;
    for (unsigned i = 0; i < REPORT.complete; ++i) {
        struct row *r = &REPORT.rows[i];
        if (r->flags)
            continue;
        const struct sample *s = &r->sample;
        const unsigned bank = r->anchor >> 20, bit = 0x100u << bank;
        const bool writer = r->arm == HANDOFF || (r->arm == PARKED_SP && r->direction == 0);
        if ((s->before.status & bit) || !!(s->between.status & bit) != writer)
            r->flags |= BAD_STATUS;

        if (!r->edge_only) {
            const bool displaced = (r->arm != PARKED_SP || r->direction) && r->target == r->anchor + ROW;
            if (!!(s->after.status & bit) != (writer && !displaced))
                r->flags |= BAD_STATUS;
        } else {
            /* The observed flip closes a continuously polled BANK span. */
            const unsigned new_bank = !!(s->after.ri & RI_BANK);
            covered |= 1u << (2 * (bank - (PRIMARY >> 20)) + new_bank);
            if (!!(s->after.status & bit) != (new_bank == (bank & 1)))
                r->flags |= BAD_STATUS;
        }
        REPORT.flags |= r->flags;
    }
    if (covered != 0xff)
        REPORT.flags |= BAD_PHASE;
}

static void finish(struct accu_result *result)
{
    REPORT.elapsed = TICKS_READ() - REPORT.elapsed;
    if (REPORT.vi_before != REPORT.vi_after || REPORT.mi_before != REPORT.mi_after ||
        ((REPORT.ri_before ^ REPORT.ri_after) & ~RI_BANK) || REPORT.busy_after)
        REPORT.flags |= BAD_SETUP;
    if (result->kind != ACCU_FAULT) {
        accu_exact(result, REPORT.flags, 0);
        if (!REPORT.flags)
            accu_exact(result, REPORT.complete, REPORT.count);
    }

    accu_probe_capture(ID, &REPORT, offsetof(struct packet, rows) + REPORT.complete * sizeof(struct row));
}

static void bank_sp_handoff(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    const uint32_t start = TICKS_READ(), busy = accu_refresh_devices_busy();
    if (busy || (mi[2] & 1) || !(*ri & RI_ENABLE)) {
        accu_exact(result, BAD_SETUP, 0);
        return;
    }

    if (!accu_probe_claim_sp_video(result))
        return;
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    REPORT = (struct packet){
        .magic = MAGIC, .version = 2, .stride = sizeof(struct row), .count = ROWS, .elapsed = start,
        .code = RBSH_CODE, .first_pc = WORK_PC(rbsh_first), .second_pc = WORK_PC(rbsh_second),
        .ri_before = *ri, .mi_before = read_mi_mode(), .vi_before = vi[0], .busy_before = busy,
    };
    accu_on_cleanup(restore);
    accu_after_cleanup(finish);

    if (!accu_probe_quiet_ntsc_video() || 4 * (rbsh_end - rbsh_image) != RBSH_CODE_BYTES ||
        !accu_expansion_workspace(PRIMARY + BANK_DISTANCE - 4, SCRUB + 20) ||
        !accu_expansion_workspace(SECONDARY - 4, BANK_DISTANCE + SCRUB + 20)) {
        REPORT.flags |= BAD_SETUP;
        return;
    }
    REPORT.vi_quiet = vi[0];
    REPORT.h_sync = vi[7];
    REPORT.window = vi[10];

    if (REPORT.vi_quiet || vi[9] || REPORT.h_sync != REFRESH_NTSC_TOTAL || REPORT.window != 0x03ff0000u) {
        REPORT.flags |= BAD_SETUP;
        return;
    }
    for (unsigned d = 0; d < DEVICES; ++d) {
        REPORT.chip[d] = read_chip(d + 1);
        for (unsigned bank = 0; bank < 2; ++bank) {
            const unsigned address = bases[d] + bank * BANK_DISTANCE;
            seed_line(address);
            seed_line(address + ROW);
            seed_line(address + SCRUB);
        }
    }
    accu_install_code((void *)RBSH_CODE, rbsh_image, RBSH_CODE_BYTES);

    for (unsigned visit = 0; visit < VISITS; ++visit)
        for (unsigned i = 0; i < PER_VISIT; ++i) {
            struct row *r = &REPORT.rows[REPORT.complete++];
            *r = plan(visit, visit ? PER_VISIT - 1 - i : i);
            observe(r);
            REPORT.flags |= r->flags;
            if (r->complete == 2 || (r->complete == 1 && (r->sp_status & 0xdu) != 1))
                return;
        }
    score_status();
}

ACCU_TEST_TABLE(accu_ri_bank_sp_handoff_tests) = {
    ACCU_EXPANSION_TEST(ID, "ri.bank-status-sp-handoff", bank_sp_handoff,
                       .flags = ACCU_TEST_REFRESH_GROUP_ENTRY | ACCU_TEST_CLEAR_PI),
    {0},
};
