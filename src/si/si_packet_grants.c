#include "si_packet_grants_layout.h"
#include "contention/device_overlap.h"
#include "fault.h"
#include "probe_capture.h"
#include "probe_devices.h"
#include "rdp/rdp_test.h"
#include "rdram_fixtures.h"
#include "refresh.h"
#include "scratch_code.h"
#include "test_policy.h"

#include <rdk.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

enum {
    ID = 4030, MAGIC = 0x53504731, SAMPLE_ID = 4047, SAMPLE_MAGIC = 0x53505831,
    WORDS = 16, MAX_PLANS = 156, MAX_ROWS = 2 * MAX_PLANS,
    PACKET_PA = 0x1b57c0, ADJACENT_PA = PACKET_PA + 0x800,
    SEED_PA = 0x1b5040, READBACK_PA = 0x1b60c0, BACKUP_PA = 0x1b6140,
    LOCAL = 0x180, SI_DRAM = 0, SI_READ = 1, SI_WRITE = 4, SI_STATUS = 6,
    SI_BUSY = 3, SI_INTERRUPT = 0x1000, MI_SI = 2, RI_ENABLE = 0x20000,
    RI_BANK = 0x10000, SP_DMA = 12,
    ACCU_spg_ram_OFFSET = SEED_PA - 16 - (ACCU_SCRATCH_BASE & 0x1fffffff),
    ACCU_spg_ram_BYTES = BACKUP_PA + 80 - SEED_PA + 16,
};
enum { INBOUND, OUTBOUND };
enum { PARKED, OVERLAP, ADJACENT, SAME_VALUE };
enum { NO_TAP, SI_STATE, SI_CURSOR, RDRAM_WORD, LOCAL_WORD, COUNT_ONLY, SP_STATE };
enum { RACE, EARLY, LATE, SP_ONLY, TERMINAL };
enum {
    /* The original cursor cuts straddled the advances of beats 3 and 7.
       Sample later, then retain a gap before the distinct SP writer. */
    SPX_MIDDLE_CURSOR = 1457, SPX_MIDDLE_WRITE = 1488,
    SPX_LAST_CURSOR = 2233, SPX_LAST_WRITE = 2264,
};
enum {
    BAD_SETUP = 1, BAD_OPEN = 2, BAD_SI = 4, BAD_SP = 8,
    BAD_DATA = 16, BAD_RESTORE = 32, BAD_RI = 64,
};
#define GUARD UINT32_C(0xb39254ac)
#define LOCAL_SEED UINT32_C(0x385ce601)

struct edge { uint32_t lo, hi; };
struct step {
    int32_t age;
    uint32_t op, address;
    struct edge stamp;
    uint32_t hi, lo, reserved;
};
struct clock {
    struct step step[SPG_MAX_STEPS];
    uint32_t origin, seed, packet, count, tail_age, tail_busy;
    struct edge ri;
    uint32_t ri_value, beam;
    struct edge seed_offer, seed_irq, seed_last;
    uint32_t anchor;
    struct edge tail_last, tail_first;
    uint32_t tail_value, done;
};
struct case_plan {
    uint32_t direction, place, beat, tap, busy, order;
    int32_t sp_age, tap_age;
};
struct row {
    struct case_plan plan;
    uint32_t reverse, flags, si_before, mi_before, ri_after, beam_after;
    uint32_t si_after, si_dram, mi_after, si_ack, mi_ack;
    uint32_t sp_after, sp_dram, sp_mem, sp_payload[2];
    uint32_t readback[WORDS];
    struct clock c;
};
struct report {
    uint32_t magic, version, profile, expected, count, flags, stride, elapsed;
    uint32_t origin, code, pcs[6], si_saved, saved_dram, saved_mask;
    uint32_t saved_vi[3], initial_ri, final_ri, restored_dram, restored_mask, restored_mi;
    uint32_t restored_vi[3], saved_packet[WORDS], restore_packet[WORDS];
    struct row row[MAX_ROWS];
};

#define CODE ACCU_SCRATCH(paced_wrap_code)
#define LIVE (*(struct clock *)ACCU_SCRATCH(paced_wrap_work))
#define PACKET (*(struct report *)ACCU_SCRATCH(probe_packet))
static volatile uint32_t *const si = (void *)0xa4800000u;
static volatile uint32_t *const sp = (void *)0xa4040000u;
static volatile uint32_t *const dmem = (void *)0xa4000000u;
static volatile const uint32_t *const ri = (void *)0xa4700010u;
static volatile const uint32_t *const vi = (void *)0xa4400000u;
static volatile const uint32_t *const mi_irq = (void *)0xa4300008u;
static volatile uint32_t *const mask = (void *)0xa430000cu;
extern const uint32_t spg_start[], spg_end[], spg_seed[], spg_si[], spg_sp[], spg_word[], spg_qword[], spg_terminal[];
extern const uint32_t spx_start[], spx_end[], spx_seed[], spx_si[], spx_sp[], spx_word[], spx_qword[], spx_terminal[], spx_write[];

ACCU_SCRATCH_CHECK(spg_ram, ACCU_spg_ram_BYTES, 16);
ACCU_SCRATCH_BEFORE(paced_wrap_code, spg_ram);
ACCU_SCRATCH_BEFORE(spg_ram, paced_wrap_work);
_Static_assert(sizeof(struct step) == SPG_STEP_BYTES && offsetof(struct clock, origin) == SPG_ORIGIN &&
               offsetof(struct clock, seed_offer) == SPG_SEED_OPEN && offsetof(struct clock, done) == SPG_DONE &&
               sizeof LIVE == SPG_CLOCK_BYTES && sizeof LIVE <= ACCU_paced_wrap_work_BYTES &&
               sizeof(struct row) == 348 && sizeof PACKET <= ACCU_probe_packet_BYTES,
               "SPG1 installed clock and packet");

static volatile uint32_t *ram(unsigned physical)
{
    return (void *)(uintptr_t)(0xa0000000u | physical);
}

/* FE terminates before the tags. The final control byte is zero in
   both generations. No wire command is offered by a timed visit. */
static uint32_t tag_word(unsigned word, uint32_t prefix)
{
    if (word == 0)
        return 0xfe000000u | (prefix >> 8);
    return prefix | word << 8;
}

static uint32_t tag(unsigned word, bool fresh)
{
    return tag_word(word, fresh ? 0x711f0000u : 0x43a60000u);
}

static uint32_t precursor_word(unsigned word)
{
    return tag_word(word, 0x95240000u);
}

static uint32_t adjacent(unsigned word)
{
    return 0x5ed9bd20u ^ word * 0x171u;
}

static void prepare_packet(unsigned address, bool fresh)
{
    volatile uint32_t *const words = ram(address);
    words[-1] = words[WORDS] = GUARD;
    for (unsigned i = 0; i < WORDS; ++i)
        words[i] = tag(i, fresh);
}

static bool wait_si(bool irq)
{
    const uint32_t start = TICKS_READ();
    do {
        if (!(si[SI_STATUS] & SI_BUSY) && (!irq || (*mi_irq & MI_SI)))
            return true;
    } while (TICKS_READ() - start < TICKS_FROM_MS(8));
    return false;
}

static void ack(void)
{
    si[SI_STATUS] = 0;
    dma_barrier();
}

static bool wait_sp(void)
{
    const uint32_t start = TICKS_READ();
    do {
        if (!(sp[4] & SP_DMA))
            return true;
    } while (TICKS_READ() - start < TICKS_FROM_MS(1));
    return false;
}

static bool read_packet(unsigned address)
{
    si[SI_DRAM] = address;
    dma_barrier();
    si[SI_READ] = SPG_PIF;
    dma_barrier();
    if (!wait_si(true))
        return false;
    const bool cursor = si[SI_DRAM] == address + 56;
    ack();
    return cursor && !(*mi_irq & MI_SI);
}

static void restore(void)
{
    struct report *const p = &PACKET;
    if (p->si_saved) {
        if (wait_si(false)) {
            ack();
            if (p->si_saved == 2) {
                if (accu_si_restore_idle_packet(p->saved_packet) && read_packet(BACKUP_PA)) {
                    for (unsigned i = 0; i < WORDS; ++i) {
                        p->restore_packet[i] = ram(BACKUP_PA)[i];
                        if (p->restore_packet[i] != p->saved_packet[i])
                            p->flags |= BAD_RESTORE;
                    }
                } else {
                    p->flags |= BAD_RESTORE;
                }
            }
            si[SI_DRAM] = p->saved_dram;
            dma_barrier();
            *mask = p->saved_mask & MI_SI ? 8 : 4;
        } else {
            p->flags |= BAD_RESTORE;
        }
        p->restored_dram = si[SI_DRAM];
        p->restored_mask = *mask;
        p->restored_mi = *mi_irq;
        if (p->restored_dram != p->saved_dram || ((p->saved_mask ^ p->restored_mask) & MI_SI) ||
            (p->restored_mi & MI_SI))
            p->flags |= BAD_RESTORE;
    }
    accu_probe_restore_sp_video();
    p->restored_vi[0] = vi[0];
    p->restored_vi[1] = vi[9];
    p->restored_vi[2] = vi[10];
    p->final_ri = ri[0];
    if (memcmp(p->saved_vi, p->restored_vi, sizeof p->saved_vi) ||
        ((p->initial_ri ^ p->final_ri) & ~RI_BANK))
        p->flags |= BAD_RESTORE;
}

static void capture(struct accu_result *result)
{
    struct report *const p = &PACKET;
    p->elapsed = TICKS_READ() - p->elapsed;
    if (result->kind != ACCU_FAULT && result->kind != ACCU_SKIPPED)
        accu_exact(result, p->flags, 0);
    accu_probe_capture(p->magic == SAMPLE_MAGIC ? SAMPLE_ID : ID, p,
                       offsetof(struct report, row) + p->count * sizeof *p->row);
}

static void plan_step(struct clock *c, int age, unsigned op, unsigned address)
{
    unsigned i = c->count++;
    while (i && c->step[i - 1].age > age) {
        c->step[i] = c->step[i - 1];
        --i;
    }
    c->step[i] = (struct step){.age = age, .op = op, .address = address};
}

static unsigned source(const struct case_plan *plan)
{
    return (plan->place == ADJACENT ? ADJACENT_PA : PACKET_PA) + plan->beat * 8;
}

static void prepare(struct row *r, bool sample)
{
    const struct case_plan *const plan = &r->plan;
    const bool inbound = plan->direction == INBOUND;
    prepare_packet(SEED_PA, sample || inbound);
    /* A retained precursor word must fail either allowed outbound
       selection, including when only one half of the qword transfers. */
    if (sample && !inbound)
        for (unsigned i = 0; i < WORDS; ++i)
            ram(SEED_PA)[i] = precursor_word(i);
    prepare_packet(PACKET_PA, !sample && !inbound);
    prepare_packet(READBACK_PA, false);
    volatile uint32_t *const other = ram(ADJACENT_PA);
    other[-1] = other[WORDS] = GUARD;
    for (unsigned i = 0; i < WORDS; ++i)
        other[i] = adjacent(i);
    dmem[LOCAL / 4 - 1] = dmem[LOCAL / 4 + 2] = GUARD;
    dmem[LOCAL / 4] = dmem[LOCAL / 4 + 1] = LOCAL_SEED;
    if (sample && !inbound && plan->place != PARKED)
        for (unsigned i = 0; i < 2; ++i)
            dmem[LOCAL / 4 + i] = tag(plan->beat * 2 + i, plan->place != SAME_VALUE);
    sp[0] = LOCAL;
    sp[1] = source(plan);
    dma_barrier();
    r->si_before = si[SI_STATUS];
    r->mi_before = *mi_irq;
}

static struct clock clock_plan(const struct case_plan *plan, uint32_t origin, bool sample)
{
    const bool inbound = plan->direction == INBOUND;
    const bool si_live = plan->order != SP_ONLY;
    struct clock c = {.origin = origin, .seed = SEED_PA, .packet = PACKET_PA,
                      .tail_age = si_live && inbound ? 6100 : 112, .tail_busy = !si_live || plan->busy};
    if (sample) {
        /* Only dedicated drain visitors poll during the transaction.
           The data and one-shot observer visitors wait in registers. */
        c.tail_age = plan->order == TERMINAL ? (inbound ? 6760 : 2410) : (inbound ? 7500 : 3020);
    }
    plan_step(&c, 0, si_live ? SPG_SI : SPG_SI_SHAM, (uintptr_t)&si[inbound ? SI_READ : SI_WRITE]);
    if (plan->place != PARKED) {
        const bool writer = sample && !inbound;
        const bool fast_status = writer && plan->tap == SP_STATE && plan->tap_age == plan->sp_age;
        const unsigned op = writer ? (fast_status ? SPG_WRITE_STATUS : SPG_WRITE) : SPG_SP;
        plan_step(&c, plan->sp_age, op, writer ? source(plan) : 0);
    }
    switch (plan->tap) {
    case SI_STATE:
    case SI_CURSOR:
        plan_step(&c, plan->tap_age, SPG_WORD, (uintptr_t)&si[plan->tap == SI_STATE ? SI_STATUS : SI_DRAM]);
        break;
    case RDRAM_WORD:
        plan_step(&c, plan->tap_age, SPG_QWORD, (uintptr_t)ram(PACKET_PA + plan->beat * 8));
        break;
    case LOCAL_WORD:
        plan_step(&c, plan->tap_age, SPG_WORD, (uintptr_t)&dmem[LOCAL / 4]);
        break;
    case SP_STATE:
        plan_step(&c, plan->tap_age, SPG_WORD, (uintptr_t)&sp[4]);
        break;
    case COUNT_ONLY:
        plan_step(&c, plan->tap_age, SPG_SHAM, 0);
        break;
    }
    return c;
}

static void check_step(struct row *r, const struct step *s, bool sample)
{
    const struct case_plan *const plan = &r->plan;
    const int32_t age = s->stamp.lo - r->c.anchor;
    if (age < s->age || age > s->age + 100 || s->stamp.hi - s->stamp.lo > 160)
        r->flags |= BAD_OPEN;
    if (s->op == SPG_QWORD &&
        ((s->hi != tag(plan->beat * 2, false) && s->hi != tag(plan->beat * 2, true)) ||
         (s->lo != tag(plan->beat * 2 + 1, false) && s->lo != tag(plan->beat * 2 + 1, true))))
        r->flags |= BAD_DATA;
    if (s->op == SPG_QWORD && (plan->order == EARLY || plan->order == LATE)) {
        const bool fresh = plan->direction == INBOUND ? plan->order == LATE : plan->order == EARLY;
        if (s->hi != tag(plan->beat * 2, fresh) || s->lo != tag(plan->beat * 2 + 1, fresh))
            r->flags |= BAD_DATA;
    }
    if (s->address == (uintptr_t)&dmem[LOCAL / 4] && s->lo != LOCAL_SEED &&
        s->lo != (plan->place == ADJACENT ? adjacent(plan->beat * 2) : tag(plan->beat * 2, false)) &&
        s->lo != tag(plan->beat * 2, true))
        r->flags |= BAD_DATA;
    if (s->address == (uintptr_t)&si[SI_DRAM] &&
        (s->lo - PACKET_PA > 56 || (s->lo & 7)))
        r->flags |= BAD_SI;
    if (sample && plan->direction == OUTBOUND && plan->place == PARKED &&
        s->address == (uintptr_t)&si[SI_DRAM] && s->age == 800 &&
        (s->lo != PACKET_PA + 8 || age > 820))
        r->flags |= BAD_SI;
    if (sample && s->address == (uintptr_t)&sp[4] &&
        ((s->lo & 9) != 1 || ((plan->order == EARLY || plan->order == LATE) && (s->lo & 4))))
        r->flags |= BAD_SP;
}

static void verify_outbound_sample(struct row *r)
{
    const struct case_plan *const plan = &r->plan;
    for (unsigned i = 0; i < WORDS; ++i) {
        const bool target = i / 2 == plan->beat;
        const bool changed = target && plan->place == OVERLAP;
        const uint32_t value = ram(READBACK_PA)[i];
        r->readback[i] = value;
        const bool early = changed && plan->order == EARLY;
        const bool race = changed && plan->order == RACE;
        if ((value != tag(i, early) && !(race && value == tag(i, true))) ||
            ram(PACKET_PA)[i] != tag(i, changed) || ram(SEED_PA)[i] != precursor_word(i) ||
            ram(ADJACENT_PA)[i] != (target && plan->place == ADJACENT ? tag(i, true) : adjacent(i)))
            r->flags |= BAD_DATA;
    }
    for (unsigned i = 0; i < 2; ++i) {
        r->sp_payload[i] = dmem[LOCAL / 4 + i];
        const uint32_t expected = plan->place == PARKED ? LOCAL_SEED :
                                  tag(plan->beat * 2 + i, plan->place != SAME_VALUE);
        if (r->sp_payload[i] != expected)
            r->flags |= BAD_DATA;
    }
}

static void verify(struct row *r, bool sample)
{
    const struct case_plan *const plan = &r->plan;
    const bool inbound = plan->direction == INBOUND;
    const bool active = plan->place != PARKED;
    const bool si_live = plan->order != SP_ONLY;
    r->si_after = si[SI_STATUS];
    r->mi_after = *mi_irq;
    r->si_dram = si[SI_DRAM];
    r->sp_after = sp[4];
    r->sp_dram = sp[1];
    r->sp_mem = sp[0];
    if ((r->si_before & (SI_BUSY | SI_INTERRUPT)) || (r->mi_before & MI_SI) ||
        (r->si_after & (SI_BUSY | SI_INTERRUPT)) != (si_live ? SI_INTERRUPT : 0) ||
        (r->mi_after & MI_SI) != (si_live ? MI_SI : 0) || r->si_dram != PACKET_PA + (si_live ? 56 : 0))
        r->flags |= BAD_SI;
    ack();
    r->si_ack = si[SI_STATUS];
    r->mi_ack = *mi_irq;
    if ((r->si_ack & (SI_BUSY | SI_INTERRUPT)) || (r->mi_ack & MI_SI))
        r->flags |= BAD_SI;
    if ((r->sp_after & (SP_DMA | 1)) != 1 ||
        (active && (r->sp_dram != source(plan) + 8 || r->sp_mem != LOCAL + 8)))
        r->flags |= BAD_SP;

    /* Use the ordinary RD64B transport only after the timed transaction
       drains. Every PIF byte has a guard or one of the two allowed tags. */
    if (!inbound && !read_packet(READBACK_PA))
        r->flags |= BAD_SI;
    if (sample && !inbound) {
        verify_outbound_sample(r);
    } else {
        for (unsigned i = 0; i < WORDS; ++i) {
            r->readback[i] = ram(inbound ? PACKET_PA : READBACK_PA)[i];
            if (r->readback[i] != tag(i, si_live) || ram(PACKET_PA)[i] != tag(i, !inbound || si_live) ||
                ram(SEED_PA)[i] != tag(i, inbound) || ram(ADJACENT_PA)[i] != adjacent(i))
                r->flags |= BAD_DATA;
        }
        for (unsigned i = 0; i < 2; ++i) {
            const unsigned word = plan->beat * 2 + i;
            r->sp_payload[i] = dmem[LOCAL / 4 + i];
            const uint32_t actual = r->sp_payload[i];
            const bool fresh = !inbound || (si_live && plan->order != EARLY);
            const bool optional = inbound && plan->place == OVERLAP && plan->order == RACE;
            const uint32_t expected = !active ? LOCAL_SEED :
                                      plan->place == ADJACENT ? adjacent(word) : tag(word, fresh);
            if (actual != expected && !(optional && actual == tag(word, false)))
                r->flags |= BAD_DATA;
        }
    }
    static const unsigned guards[] = {PACKET_PA, ADJACENT_PA, SEED_PA, READBACK_PA, BACKUP_PA};
    for (unsigned i = 0; i < sizeof guards / sizeof *guards; ++i)
        if (ram(guards[i])[-1] != GUARD || ram(guards[i])[WORDS] != GUARD)
            r->flags |= BAD_DATA;
    if (dmem[LOCAL / 4 - 1] != GUARD || dmem[LOCAL / 4 + 2] != GUARD)
        r->flags |= BAD_DATA;
}

static void visit(const struct case_plan *plan, unsigned reverse, bool sample)
{
    struct report *const p = &PACKET;
    struct row *const r = &p->row[p->count++];
    *r = (struct row){.plan = *plan, .reverse = reverse};
    prepare(r, sample);
    LIVE = clock_plan(plan, p->origin, sample);
    if (sample)
        for (unsigned i = 0; i < LIVE.count; ++i)
            if (LIVE.step[i].op == SPG_WRITE || LIVE.step[i].op == SPG_WRITE_STATUS)
                LIVE.step[i].reserved = SPG_CODE + 4 * (spx_write - spx_start);
    ((void (*)(struct clock *))CODE)(&LIVE);
    r->c = LIVE;
    r->ri_after = ri[0];
    r->beam_after = vi[4];
    const struct clock *const c = &r->c;
    if (!c->done || c->seed_offer.lo - c->ri.hi < 192 || c->seed_offer.lo - c->ri.hi > 265 ||
        c->seed_irq.hi - c->seed_last.lo > 120 || c->anchor - c->seed_irq.hi != 512)
        r->flags |= BAD_OPEN;
    if (c->ri.hi - c->ri.lo > 120 || !(c->ri_value & RI_BANK) || !(c->ri_value & RI_ENABLE) ||
        ((c->ri_value ^ r->ri_after) & ~RI_BANK))
        r->flags |= BAD_RI;
    for (unsigned i = 0; i < c->count && c->done; ++i)
        check_step(r, &c->step[i], sample);
    /* In these directed visits the cursor reaches the target before
       the tag can exist. A fresh drained word proves later sampling. */
    if (sample && plan->direction == OUTBOUND && plan->tap == SI_CURSOR && plan->order == EARLY &&
        (c->step[1].lo != source(plan) || (int32_t)(c->step[2].stamp.lo - c->step[1].stamp.hi) <= 0))
        r->flags |= BAD_SI;
    if (!c->done || !wait_si(plan->order != SP_ONLY))
        r->flags |= BAD_SI;
    else if (!wait_sp())
        r->flags |= BAD_SP;
    else
        verify(r, sample);
    p->flags |= r->flags;
}

static unsigned cases(struct case_plan *plan)
{
    static const unsigned beats[] = {0, 3, 7};
    static const unsigned read_taps[][6] = {
        {5510, 5544, 5564, 5584, 5604, 5640},
        {6080, 6128, 6148, 6168, 6188, 6320},
        {6840, 6880, 6910, 6930, 6960, 7050},
    };
    static const unsigned download_bus[] = {5510, 5560, 5650, 6090, 6180, 6500, 6880, 7050};
    static const unsigned upload_bus[] = {4, 26, 48, 106, 800, 1160, 1400, 1580, 1820, 2140, 2450};
    static const int centers[][3] = {{5572, 6148, 6918}, {24, 1500, 2390}};
    static const int spread[][5] = {{-52, -16, 0, 16, 56}, {-80, -26, 0, 26, 80}};
    unsigned n = 0;
    for (unsigned i = 0; i < sizeof beats / sizeof *beats; ++i) {
        for (unsigned j = 0; j < 6; ++j) {
            const unsigned order = j == 0 ? EARLY : j == 5 ? LATE : RACE;
            plan[n++] = (struct case_plan){INBOUND, PARKED, beats[i], RDRAM_WORD, 0, order, 0, read_taps[i][j]};
        }
    }
    for (unsigned tap = SI_STATE; tap <= SI_CURSOR; ++tap) {
        for (unsigned j = 0; j < sizeof upload_bus / sizeof *upload_bus; ++j)
            plan[n++] = (struct case_plan){OUTBOUND, PARKED, 0, tap, 0, RACE, 0, upload_bus[j]};
        for (unsigned j = 0; j < sizeof download_bus / sizeof *download_bus; ++j)
            plan[n++] = (struct case_plan){INBOUND, PARKED, 0, tap, 0, RACE, 0, download_bus[j]};
    }
    for (unsigned dir = INBOUND; dir <= OUTBOUND; ++dir) {
        const int early = dir == INBOUND ? 300 : -128;
        const int late = dir == INBOUND ? 9000 : 4400;
        const int head = centers[dir][0];
        for (unsigned busy = 0; busy < 2; ++busy)
            plan[n++] = (struct case_plan){dir, PARKED, 0, COUNT_ONLY, busy, RACE, 0, head + 15};
        for (unsigned place = OVERLAP; place <= ADJACENT; ++place) {
            plan[n++] = (struct case_plan){dir, place, 3, NO_TAP, 0, EARLY, early, 0};
            plan[n++] = (struct case_plan){dir, place, 3, NO_TAP, 1, LATE, late, 0};
            plan[n++] = (struct case_plan){dir, place, 0, COUNT_ONLY, 0, RACE, head, head + 15};
            plan[n++] = (struct case_plan){dir, place, 0, SI_CURSOR, 0, RACE, head, head + 15};
            plan[n++] = (struct case_plan){dir, place, 0, NO_TAP, 1, RACE, head, 0};
            for (unsigned i = 0; i < sizeof beats / sizeof *beats; ++i) {
                const int center = centers[dir][i];
                plan[n++] = (struct case_plan){dir, place, beats[i], LOCAL_WORD, 1, SP_ONLY, center, center + 15};
                for (unsigned j = 0; j < 5; ++j) {
                    const int age = center + spread[dir][j];
                    plan[n++] = (struct case_plan){dir, place, beats[i], LOCAL_WORD, j & 1, RACE, age, age + 15};
                }
            }
        }
    }
    return n;
}

/* SP offers are relative to the same precursor IRQ anchor as quiet
   cursor taps. These sweeps leave the precise data edge observational. */
static unsigned sample_cases(struct case_plan *plan)
{
    static const unsigned beats[] = {0, 3, 7};
    static const int margins[][15] = {
        {-32, -24, -20, -16, -14, -12, -10, -8, -6, -4, -2, 0, 12, 24, 48},
        {1410, 1470, 1500, 1530, 1538, 1542, 1546, 1550, 1554, 1558, 1562, 1566, 1570, 1590, 1620},
        {2120, 2200, 2240, 2260, 2270, 2280, 2290, 2300, 2310, 2320, 2330, 2340, 2350, 2370, 2420},
    };
    static const int probes[] = {-12, 1550, 2300};
    static const int known_new[] = {-64, 1470, 2240}, known_old[] = {80, 1620, 2420};
    static const int cursor_before_write[] = {0, SPX_MIDDLE_CURSOR, SPX_LAST_CURSOR};
    static const int write_after_cursor[] = {0, SPX_MIDDLE_WRITE, SPX_LAST_WRITE};
    static const unsigned cursor[] = {
        4, 26, 48, 106, 800, 1160, 1320, 1400, 1470, 1510, 1545, 1580, 1620, 1820, 2100, 2140, 2200, 2300, 2450,
    };
    static const unsigned inbound_centers[] = {5578, 6926};
    static const int phases[] = {-16, -8, -4, 0, 4, 8, 16};
    unsigned n = 0;
    for (unsigned i = 0; i < sizeof beats / sizeof *beats; ++i) {
        const unsigned beat = beats[i];
        const int focus = probes[i];
        plan[n++] = (struct case_plan){OUTBOUND, OVERLAP, beat, NO_TAP, 0, EARLY, -144, 0};
        plan[n++] = (struct case_plan){OUTBOUND, OVERLAP, beat, NO_TAP, 0, LATE, 4400, 0};
        plan[n++] = (struct case_plan){OUTBOUND, OVERLAP, beat, NO_TAP, 0, EARLY, known_new[i], 0};
        plan[n++] = (struct case_plan){OUTBOUND, OVERLAP, beat, NO_TAP, 0, LATE, known_old[i], 0};
        if (beat) {
            const int write = write_after_cursor[i];
            plan[n++] = (struct case_plan){OUTBOUND, OVERLAP, beat, NO_TAP, 0, EARLY, write, 0};
            plan[n++] = (struct case_plan){OUTBOUND, OVERLAP, beat, SI_CURSOR, 0, EARLY,
                                          write, cursor_before_write[i]};
        }
        if (beat == 7)
            plan[n++] = (struct case_plan){OUTBOUND, OVERLAP, beat, SI_CURSOR, 0, RACE, 2200, 2140};
        plan[n++] = (struct case_plan){OUTBOUND, PARKED, beat, COUNT_ONLY, 0, RACE, 0, focus};
        plan[n++] = (struct case_plan){OUTBOUND, SAME_VALUE, beat, NO_TAP, 0, RACE, focus, 0};
        plan[n++] = (struct case_plan){OUTBOUND, ADJACENT, beat, NO_TAP, 0, RACE, focus, 0};
        for (unsigned j = 0; j < sizeof margins[i] / sizeof *margins[i]; ++j)
            if (margins[i][j] != known_old[i])
                plan[n++] = (struct case_plan){OUTBOUND, OVERLAP, beat, NO_TAP, 0, RACE, margins[i][j], 0};
        plan[n++] = (struct case_plan){OUTBOUND, OVERLAP, beat, RDRAM_WORD, 0, EARLY, -144, -56};
        plan[n++] = (struct case_plan){OUTBOUND, OVERLAP, beat, RDRAM_WORD, 0, LATE, 4400, focus};
        plan[n++] = (struct case_plan){OUTBOUND, OVERLAP, beat, RDRAM_WORD, 0, RACE, focus, focus - 90};
        plan[n++] = (struct case_plan){OUTBOUND, OVERLAP, beat, RDRAM_WORD, 0, RACE, focus, focus};
        plan[n++] = (struct case_plan){OUTBOUND, OVERLAP, beat, RDRAM_WORD, 0, RACE, focus, focus + 36};
        plan[n++] = (struct case_plan){OUTBOUND, OVERLAP, beat, NO_TAP, 0, RACE, known_old[i], 0};
        plan[n++] = (struct case_plan){OUTBOUND, OVERLAP, beat, RDRAM_WORD, 0, RACE, known_old[i], known_old[i] + 36};
        plan[n++] = (struct case_plan){OUTBOUND, OVERLAP, beat, SP_STATE, 0, RACE, focus, focus};
        plan[n++] = (struct case_plan){OUTBOUND, OVERLAP, beat, SP_STATE, 0, RACE, focus, focus + 52};
    }
    for (unsigned i = 0; i < sizeof cursor / sizeof *cursor; ++i)
        plan[n++] = (struct case_plan){OUTBOUND, PARKED, 0, SI_CURSOR, 0, RACE, 0, cursor[i]};
    for (unsigned i = 0; i < sizeof inbound_centers / sizeof *inbound_centers; ++i) {
        const unsigned beat = i ? 7 : 0;
        const int focus = inbound_centers[i];
        plan[n++] = (struct case_plan){INBOUND, OVERLAP, beat, NO_TAP, 0, EARLY, 300, 0};
        plan[n++] = (struct case_plan){INBOUND, OVERLAP, beat, NO_TAP, 0, LATE, 9000, 0};
        for (unsigned j = 0; j < sizeof phases / sizeof *phases; ++j)
            plan[n++] = (struct case_plan){INBOUND, OVERLAP, beat, NO_TAP, 0, RACE, focus + phases[j], 0};
        plan[n++] = (struct case_plan){INBOUND, OVERLAP, beat, LOCAL_WORD, 0, RACE, focus, focus + 15};
        plan[n++] = (struct case_plan){INBOUND, PARKED, beat, SI_CURSOR, 0, RACE, 0, focus - 25};
        plan[n++] = (struct case_plan){INBOUND, PARKED, beat, SI_CURSOR, 0, RACE, 0, focus + 25};
    }
    for (unsigned dir = INBOUND; dir <= OUTBOUND; ++dir)
        for (unsigned busy = 0; busy < 2; ++busy)
            plan[n++] = (struct case_plan){dir, PARKED, 0, NO_TAP, busy, TERMINAL, 0, 0};
    return n;
}

static const struct case_plan sample_compact[] = {
    {OUTBOUND, OVERLAP, 0, RDRAM_WORD, 0, EARLY, -144, -56},
    {OUTBOUND, OVERLAP, 0, NO_TAP, 0, LATE, 80, 0},
    {OUTBOUND, OVERLAP, 3, NO_TAP, 0, EARLY, 1470, 0},
    {OUTBOUND, OVERLAP, 3, NO_TAP, 0, EARLY, SPX_MIDDLE_WRITE, 0},
    {OUTBOUND, OVERLAP, 3, SI_CURSOR, 0, EARLY, SPX_MIDDLE_WRITE, SPX_MIDDLE_CURSOR},
    {OUTBOUND, OVERLAP, 3, NO_TAP, 0, LATE, 1620, 0},
    {OUTBOUND, OVERLAP, 7, NO_TAP, 0, EARLY, 2240, 0},
    {OUTBOUND, OVERLAP, 7, NO_TAP, 0, EARLY, SPX_LAST_WRITE, 0},
    {OUTBOUND, OVERLAP, 7, SI_CURSOR, 0, EARLY, SPX_LAST_WRITE, SPX_LAST_CURSOR},
    {OUTBOUND, OVERLAP, 7, RDRAM_WORD, 0, LATE, 4400, 2120},
    {OUTBOUND, SAME_VALUE, 3, NO_TAP, 0, RACE, 1410, 0},
    {OUTBOUND, ADJACENT, 3, NO_TAP, 0, RACE, 1410, 0},
    {OUTBOUND, PARKED, 0, SI_CURSOR, 0, RACE, 0, 800},
    {OUTBOUND, PARKED, 0, NO_TAP, 0, TERMINAL, 0, 0},
    {INBOUND, OVERLAP, 0, NO_TAP, 0, EARLY, 300, 0},
    {INBOUND, OVERLAP, 0, NO_TAP, 0, LATE, 9000, 0},
};

static void run_grants(struct accu_result *result, bool sample)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    if ((si[SI_STATUS] & (SI_BUSY | SI_INTERRUPT)) || (*mi_irq & MI_SI)) {
        accu_skip(result, 1);
        return;
    }
    if (!accu_probe_claim_sp_video(result))
        return;
    struct report *const p = &PACKET;
    memset(p, 0, offsetof(struct report, row));
    p->elapsed = TICKS_READ();
    p->magic = sample ? SAMPLE_MAGIC : MAGIC;
    p->version = 1;
    p->profile = accu_test_argument();
    p->stride = sizeof *p->row;
    p->code = (uintptr_t)CODE;
    const uint32_t *const parent_sites[] = {spg_seed, spg_si, spg_sp, spg_word, spg_qword, spg_terminal};
    const uint32_t *const sample_sites[] = {spx_seed, spx_si, spx_sp, spx_word, spx_qword, spx_terminal};
    const uint32_t *const *const sites = sample ? sample_sites : parent_sites;
    const uint32_t *const start = sample ? spx_start : spg_start;
    for (unsigned i = 0; i < sizeof p->pcs / sizeof *p->pcs; ++i)
        p->pcs[i] = p->code + 4 * (sites[i] - start);
    p->saved_dram = si[SI_DRAM];
    p->saved_mask = *mask;
    p->saved_vi[0] = vi[0];
    p->saved_vi[1] = vi[9];
    p->saved_vi[2] = vi[10];
    p->initial_ri = ri[0];
    accu_on_cleanup(restore);
    accu_after_cleanup(capture);

    const unsigned bytes = ((sample ? spx_end : spg_end) - start) * 4;
    if (p->code != SPG_CODE || bytes > ACCU_paced_wrap_code_BYTES || !(p->initial_ri & RI_ENABLE) ||
        !accu_guard_rcp_origin(&p->origin) || accu_refresh_devices_busy() || !accu_probe_quiet_ntsc_video()) {
        p->flags |= BAD_SETUP;
        return;
    }
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    p->si_saved = 1;
    *mask = 4;
    dma_barrier();
    data_cache_hit_writeback_invalidate((void *)(0x80000000u | (SEED_PA - 16)), ACCU_spg_ram_BYTES);
    prepare_packet(BACKUP_PA, false);
    if (!read_packet(BACKUP_PA)) {
        p->flags |= BAD_SETUP;
        return;
    }
    for (unsigned i = 0; i < WORDS; ++i)
        p->saved_packet[i] = ram(BACKUP_PA)[i];
    if (p->saved_packet[WORDS - 1] & 0xffu) {
        accu_skip(result, 0x200u | (p->saved_packet[WORDS - 1] & 0xffu));
        return;
    }
    p->si_saved = 2;
    /* Set the saved parser to an empty, terminated list outside timing. */
    prepare_packet(SEED_PA, false);
    if (!accu_si_restore_idle_packet(ram(SEED_PA))) {
        p->flags |= BAD_SETUP;
        return;
    }
    accu_install_code(CODE, start, bytes);

    if (p->profile == ACCU_RECIPROCAL_FORWARD || p->profile == ACCU_RECIPROCAL_REVERSE) {
        struct case_plan plan[MAX_PLANS];
        const unsigned n = sample ? sample_cases(plan) : cases(plan);
        const unsigned passes = sample ? 1 : 2;
        p->expected = passes * n;
        for (unsigned pass = 0; pass < passes && !(p->flags & BAD_OPEN); ++pass) {
            const unsigned reverse = pass ^ (p->profile == ACCU_RECIPROCAL_REVERSE);
            for (unsigned i = 0; i < n && !(p->flags & BAD_OPEN); ++i)
                visit(&plan[reverse ? n - 1 - i : i], reverse, sample);
        }
    } else if (sample) {
        p->expected = sizeof sample_compact / sizeof *sample_compact;
        for (unsigned i = 0; i < p->expected && !(p->flags & BAD_OPEN); ++i)
            visit(&sample_compact[i], 0, true);
    } else {
        static const struct case_plan compact[] = {
            {INBOUND, OVERLAP, 3, NO_TAP, 0, EARLY, 300, 0},
            {INBOUND, OVERLAP, 3, NO_TAP, 1, LATE, 9000, 0},
            {INBOUND, ADJACENT, 7, COUNT_ONLY, 0, RACE, 5380, 5415},
            {OUTBOUND, PARKED, 0, SI_CURSOR, 0, RACE, 0, 36},
            {OUTBOUND, OVERLAP, 0, LOCAL_WORD, 1, EARLY, -128, -80},
            {OUTBOUND, ADJACENT, 7, LOCAL_WORD, 0, LATE, 4400, 4435},
        };
        p->expected = sizeof compact / sizeof *compact;
        for (unsigned i = 0; i < p->expected && !(p->flags & BAD_OPEN); ++i)
            visit(&compact[i], 0, false);
    }
    if (p->count != p->expected)
        p->flags |= BAD_OPEN;
}

static void si_packet_grants(struct accu_result *result)
{
    run_grants(result, false);
}

static void si_packet_source(struct accu_result *result)
{
    run_grants(result, true);
}

ACCU_TEST_TABLE(accu_si_packet_grants_tests) = {
    {ID, "si.packet-service-grants", si_packet_grants, .flags = ACCU_TEST_RCP_PHASE_ENTRY | ACCU_TEST_QUIET,
     .meta = &accu_meta_reciprocal_scope},
    {SAMPLE_ID, "si.packet-source-sample", si_packet_source, .flags = ACCU_TEST_RCP_PHASE_ENTRY | ACCU_TEST_QUIET,
     .meta = &accu_meta_reciprocal_scope},
    {0},
};
