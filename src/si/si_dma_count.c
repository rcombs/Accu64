#include "si_dma_count_layout.h"
#include "contention/device_overlap.h"
#include "fault.h"
#include "probe_capture.h"
#include "probe_devices.h"
#include "rdp/rdp_test.h"
#include "refresh.h"
#include "scratch_code.h"
#include "test_policy.h"

#include <rdk.h>
#include <stddef.h>

enum {
    ID = 4072, MAGIC = 0x53444331, /* SDC1 */
    WR64 = 16, RD64 = 4, PIF_RAM = 0x1fc007c0,
    SI_BUSY = 3, SI_ERROR = 8, SI_IRQ = 0x1000, MI_SI = 2,
    CAUSE_IP2 = 0x0400, CAUSE_TIMER = 0x8000,
    RI_ENABLE = 0x20000, RI_BANK = 0x10000, DPC_MASK = 0xffffff,
    WORDS = 16, LANES = 4, PLACEMENTS = 6, MAX_ROWS = 2 * 2 * PLACEMENTS * LANES,
    DMA_SCRATCH = 0x10000, TIMER_MARGIN = 120000,
    BAD_SETUP = 1, BAD_OPEN = 2, BAD_EPOCH = 4, BAD_CUT = 8, BAD_IRQ = 16,
    BAD_DATA = 32, BAD_RESTORE = 64, BAD_SPAN = 128,
};

#define GUARD UINT32_C(0x8ca5b418)
#define EMPTY_WORD UINT32_C(0xb40ce521)
#define CODE ACCU_SCRATCH(paced_wrap_code)
#define LIVE (*(struct clock_sample *)ACCU_SCRATCH(paced_wrap_work))
#define PACKET (*(struct report *)ACCU_SCRATCH(probe_packet))

struct clock_sample {
    uint32_t delta, origin, phase, place, delay, command, word;
    uint32_t bank_lo, bank_hi, bank, open[3], open_clock, launch_clock, launch_count;
    uint32_t before_clock, before_count, seed, after_count, cursor, data, after_clock, status, after_cause;
    uint32_t irq_lo, irq_hi, irq_clock, irq_seen, before_cause, repair_count, final_clock, final_count, done;
    uint32_t data_clock, reserved;
};
struct row {
    uint32_t order, flags, generation, si_before, mi_before, compare, compare_after, cause, cause_after;
    uint32_t si_done, mi_done, cursor_done, si_ack, mi_ack, ri_after, guards;
    struct clock_sample sample;
    uint32_t words[WORDS];
};
struct report {
    uint32_t magic, version, profile, expected, count, flags, stride, ram, code, write_pc;
    uint32_t saved_dram, saved_mask, saved_status, saved_vi, saved_ri;
    uint32_t restored_dram, restored_mask, restored_status, restored_vi, restored_ri, has_packet;
    uint32_t saved_pif[WORDS], restored_pif[WORDS];
    struct row rows[MAX_ROWS];
};

_Static_assert(sizeof LIVE == SDC_LIVE_BYTES && sizeof LIVE <= ACCU_paced_wrap_work_BYTES &&
               offsetof(struct clock_sample, open) == SDC_OPEN &&
               offsetof(struct clock_sample, before_count) == SDC_BEFORE_COUNT &&
               offsetof(struct clock_sample, irq_clock) == SDC_IRQ_CLOCK &&
               offsetof(struct clock_sample, done) == SDC_DONE &&
               offsetof(struct clock_sample, data_clock) == SDC_DATA_CLOCK &&
               sizeof(struct row) == 272 && offsetof(struct report, rows) == 212 &&
               sizeof PACKET < DMA_SCRATCH && DMA_SCRATCH + 0x300 <= ACCU_probe_packet_BYTES,
               "SI Count-change scratch and packet layout");

extern const uint32_t sdc_worker[], sdc_worker_end[], sdc_count_write[];
static volatile uint32_t *const si = (void *)0xa4800000u;
static volatile uint32_t *const mi_mask = (void *)0xa430000cu;
static const volatile uint32_t *const vi = (void *)0xa4400000u;
static const volatile uint32_t *const ri = (void *)0xa4700010u;

static volatile uint32_t *buffer(unsigned slot)
{
    /* Leave a complete guard line at each end. The primer at +128 and
       the DMA bytes are in the same open RDRAM row. */
    return UncachedAddr(ACCU_SCRATCH(probe_packet) + DMA_SCRATCH + (slot << 8) + 0x40);
}

static uint32_t tag(unsigned i, unsigned generation)
{
    /* FE ends the PIF list. The trailing control byte remains zero. */
    return (i ? 0x69ac0000u : 0xfe000000u) | generation << 8 | (i == WORDS - 1 ? 0 : i);
}

static void stage(volatile uint32_t *words, unsigned generation)
{
    words[-1] = words[WORDS] = words[32] = GUARD;
    for (unsigned i = 0; i < WORDS; ++i)
        words[i] = generation ? tag(i, generation) : EMPTY_WORD;
    dma_barrier();
}

static bool wait_idle(bool irq)
{
    const uint32_t start = TICKS_READ();
    for (unsigned i = 0; i < 65536 && TICKS_READ() - start < TICKS_FROM_MS(8); ++i)
        if (!(si[6] & SI_BUSY) && (!irq || (*mi_interrupt & MI_SI)))
            return true;
    return false;
}

static void ack(void)
{
    si[6] = 0;
    dma_barrier();
}

static bool transfer(unsigned command, volatile uint32_t *words)
{
    const unsigned address = PhysicalAddr(words);
    si[0] = address;
    dma_barrier();
    si[command / 4] = PIF_RAM;
    dma_barrier();
    if (!wait_idle(true))
        return false;
    const bool done = (si[6] & SI_IRQ) && si[0] == address + 56;
    ack();
    return done && !(si[6] & (SI_BUSY | SI_IRQ)) && !(*mi_interrupt & MI_SI);
}

static void restore(void)
{
    struct report *const p = &PACKET;
    if (wait_idle(false)) {
        ack();
        volatile uint32_t *const saved = buffer(2);
        if (p->has_packet) {
            for (unsigned i = 0; i < WORDS; ++i)
                saved[i] = p->saved_pif[i];
            if (accu_si_restore_idle_packet(saved) && transfer(RD64, saved)) {
                for (unsigned i = 0; i < WORDS; ++i) {
                    p->restored_pif[i] = saved[i];
                    if (p->restored_pif[i] != p->saved_pif[i])
                        p->flags |= BAD_RESTORE;
                }
            } else {
                p->flags |= BAD_RESTORE;
            }
        }
        si[0] = p->saved_dram;
        uint32_t mask = 0;
        for (unsigned i = 0; i < 6; ++i)
            mask |= (p->saved_mask & (1u << i) ? 2u : 1u) << (2 * i);
        *mi_mask = mask;
    } else {
        p->flags |= BAD_RESTORE;
    }
    accu_probe_restore_video();
    dma_barrier();
    p->restored_dram = si[0];
    p->restored_mask = *mi_mask;
    p->restored_status = si[6];
    p->restored_vi = vi[0];
    p->restored_ri = ri[0] & ~RI_BANK;
    if (p->restored_dram != p->saved_dram || p->restored_mask != p->saved_mask ||
        p->restored_status != p->saved_status || p->restored_vi != p->saved_vi ||
        p->restored_ri != p->saved_ri || (*mi_interrupt & MI_SI))
        p->flags |= BAD_RESTORE;
}

static void capture(struct accu_result *result)
{
    struct report *const p = &PACKET;
    if (result->kind != ACCU_FAULT && (p->flags || result->kind != ACCU_SKIPPED))
        accu_exact(result, p->flags, 0);
    accu_probe_capture(ID, p, offsetof(struct report, rows) + p->count * sizeof *p->rows);
}

static unsigned clock_span(uint32_t later, uint32_t earlier)
{
    return (later - earlier) & DPC_MASK;
}

static unsigned check(const struct row *r, const struct report *p)
{
    const struct clock_sample *const c = &r->sample;
    const bool writing = c->command == WR64;
    const bool before = c->place == SDC_BEFORE, after = c->place == SDC_AFTER;
    const unsigned half = c->open[1] - c->open[0] - 1;
    const unsigned aperture = clock_span(c->after_clock, c->before_clock);
    const unsigned cut_age = clock_span(c->after_clock, c->launch_clock);
    const unsigned irq_age = clock_span(c->irq_clock, c->launch_clock);
    const unsigned restored_span = c->final_count - c->open[0];
    const unsigned physical_span = 3 * clock_span(c->final_clock, c->open_clock) / 4;
    unsigned flags = 0;
    if (!c->done || (c->bank & (RI_ENABLE | RI_BANK)) != (RI_ENABLE | RI_BANK) ||
        c->bank_hi - c->bank_lo > 96 || c->open[0] - c->bank_hi < 128 || c->open[0] - c->bank_hi > 256 ||
        ((c->bank ^ r->ri_after) & ~RI_BANK) || half > 1 || c->open[2] - c->open[0] != 4 ||
        2 * ((c->open[2] - c->origin) % 3) + half != c->phase)
        flags |= BAD_OPEN;

    if (c->seed != c->before_count + c->delta || c->after_count - c->seed > 16 ||
        !aperture || aperture > 256 || restored_span + 40 < physical_span || restored_span > physical_span + 40 ||
        r->compare != r->compare_after || ((r->cause ^ r->cause_after) & CAUSE_TIMER))
        flags |= BAD_EPOCH;

    const unsigned cursor = c->cursor - p->ram;
    if ((r->si_before & (SI_BUSY | SI_IRQ)) || (r->mi_before & MI_SI) || (c->status & SI_ERROR) != (p->saved_status & SI_ERROR) ||
        cursor > 56 || (cursor & 7) || (before && (cursor || (c->status & (SI_BUSY | SI_IRQ)) || (c->after_cause & CAUSE_IP2))) ||
        (after && (cursor != 56 || (c->status & (SI_BUSY | SI_IRQ)) != SI_IRQ || !(c->before_cause & CAUSE_IP2))))
        flags |= BAD_CUT;
    if (before) {
        const unsigned lead = clock_span(c->launch_clock, c->after_clock);
        if (!lead || lead > 256 || c->launch_count - c->after_count > 256)
            flags |= BAD_CUT;
    } else if (after) {
        if (clock_span(c->before_clock, c->irq_clock) > 128)
            flags |= BAD_CUT;
    } else if (c->before_count - c->launch_count > 8192 || cut_age >= irq_age ||
               !(c->status & SI_BUSY) || (c->status & SI_IRQ) ||
               ((c->before_cause | c->after_cause) & CAUSE_IP2)) {
        flags |= BAD_CUT;
    }
    /* The two measured cuts straddle one WR64 RDRAM pickup. RD64
       is still waiting for its first publication at the same cuts. */
    if ((c->place == SDC_EARLY && (cursor || cut_age < 35 || cut_age > 64)) ||
        (c->place == SDC_PICKUP && (cursor != (writing ? 8u : 0u) || cut_age < 78 || cut_age > 126)) ||
        (c->place == SDC_LATE && writing && cursor != 56))
        flags |= BAD_CUT;

    const uint32_t tag0 = tag(0, r->generation);
    if ((writing && c->data != tag0) ||
        (!writing && ((c->place <= SDC_PICKUP && c->data != EMPTY_WORD) ||
                      (c->place == SDC_TRANSFER && c->data != EMPTY_WORD && c->data != tag0) ||
                      (c->place >= SDC_LATE && c->data != tag0))))
        flags |= BAD_DATA;
    if (r->guards)
        flags |= BAD_DATA;
    for (unsigned i = 0; i < WORDS; ++i)
        if (r->words[i] != tag(i, r->generation))
            flags |= BAD_DATA;

    if (c->irq_seen != CAUSE_IP2 || (r->si_done & (SI_BUSY | SI_IRQ | SI_ERROR)) != (SI_IRQ | (p->saved_status & SI_ERROR)) ||
        !(r->mi_done & MI_SI) || r->cursor_done != p->ram + 56 || (r->si_ack & (SI_BUSY | SI_IRQ | SI_ERROR)) != (p->saved_status & SI_ERROR) ||
        (r->mi_ack & MI_SI))
        flags |= BAD_IRQ;
    if ((writing && (irq_age < 3000 || irq_age > 3312)) ||
        (!writing && (irq_age < 8720 || irq_age > 9136)))
        flags |= BAD_SPAN;
    return flags;
}

static bool timer_gap(void)
{
    const uint32_t compare = C0_COMPARE(), now = C0_COUNT();
    if (compare - now >= TIMER_MARGIN && now - compare >= 1024)
        return true;
    /* If a natural Compare match is nearby, let it happen in the
       original epoch. Leave the timer register and pending bit alone. */
    for (unsigned i = 0; i < TIMER_MARGIN; ++i)
        if ((int32_t)(C0_COUNT() - (compare + 1024)) >= 0)
            return true;
    return false;
}

static bool visit(struct row *r, unsigned direction, unsigned place, unsigned lane, unsigned phase)
{
    static const int32_t deltas[LANES] = {0, -96, 97, 98};
    static const uint16_t delays[2][PLACEMENTS] = {{0, 0, 24, 96, 1350, 0}, {0, 0, 24, 3520, 4040, 0}};
    struct report *const p = &PACKET;
    volatile uint32_t *const words = buffer(0), *const extra = buffer(1);
    const unsigned command = direction ? RD64 : WR64;
    r->generation = p->count;
    stage(words, direction ? 0 : r->generation);
    stage(extra, direction ? r->generation : 0);
    if (direction && !transfer(WR64, extra))
        return false;

    uint32_t origin;
    if (!timer_gap() || !accu_rdp_entry_phase(&origin))
        return false;
    LIVE = (struct clock_sample){.delta = deltas[lane], .origin = origin, .phase = phase,
                                 .place = place, .delay = delays[direction][place],
                                 .command = command, .word = (uintptr_t)words};
    const uint32_t nop = 0;
    accu_install_code(CODE + (sdc_count_write - sdc_worker) * 4, lane ? sdc_count_write : &nop, 4);
    si[0] = p->ram;
    dma_barrier();
    r->si_before = si[6];
    r->mi_before = *mi_interrupt;
    r->compare = C0_COMPARE();
    r->cause = C0_CAUSE();
    ((void (*)(struct clock_sample *))CODE)(&LIVE);
    r->sample = LIVE;
    r->compare_after = C0_COMPARE();
    r->cause_after = C0_CAUSE();
    r->si_done = si[6];
    r->mi_done = *mi_interrupt;
    r->cursor_done = si[0];
    r->ri_after = ri[0];
    if (!wait_idle(false)) {
        r->flags |= BAD_IRQ;
        return false;
    }
    ack();
    r->si_ack = si[6];
    r->mi_ack = *mi_interrupt;
    if (!direction && !transfer(RD64, extra)) {
        r->flags |= BAD_DATA;
        return false;
    }

    volatile const uint32_t *const result = direction ? words : extra;
    for (unsigned i = 0; i < WORDS; ++i)
        r->words[i] = result[i];
    r->guards = (words[-1] != GUARD) + (words[WORDS] != GUARD) + (words[32] != GUARD) +
                (extra[-1] != GUARD) + (extra[WORDS] != GUARD) + (extra[32] != GUARD);
    r->flags = check(r, p);
    return true;
}

static void si_dma_count(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    if ((si[6] & (SI_BUSY | SI_IRQ)) || (*mi_interrupt & MI_SI)) {
        accu_skip(result, 1);
        return;
    }
    struct report *const p = &PACKET;
    memset(p, 0, offsetof(struct report, rows));
    p->magic = MAGIC;
    p->version = 1;
    p->profile = accu_test_argument();
    p->stride = sizeof(struct row);
    p->ram = PhysicalAddr(buffer(0));
    p->code = (uintptr_t)CODE;
    p->write_pc = p->code + 4 * (sdc_count_write - sdc_worker);
    p->saved_dram = si[0];
    p->saved_status = si[6];
    p->saved_mask = *mi_mask;
    p->saved_vi = vi[0];
    p->saved_ri = ri[0] & ~RI_BANK;

    accu_probe_save_video();
    accu_on_cleanup(restore);
    accu_after_cleanup(capture);
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    if (accu_refresh_devices_busy() || !(p->saved_ri & RI_ENABLE) || !accu_probe_quiet_ntsc_video() || vi[0] ||
        (sdc_worker_end - sdc_worker) * 4 > ACCU_paced_wrap_code_BYTES) {
        p->flags |= BAD_SETUP;
        return;
    }
    /* Only the test-owned SI IRQ reaches IP2 during the cached poll. */
    *mi_mask = 0x559;
    dma_barrier();
    data_cache_hit_writeback_invalidate(ACCU_SCRATCH(probe_packet) + DMA_SCRATCH, 0x300);
    if (!transfer(RD64, buffer(2))) {
        p->flags |= BAD_SETUP;
        return;
    }
    for (unsigned i = 0; i < WORDS; ++i)
        p->saved_pif[i] = buffer(2)[i];
    if (p->saved_pif[WORDS - 1] & 0xffu) {
        accu_skip(result, 0x200u | (p->saved_pif[WORDS - 1] & 0xffu));
        return;
    }
    p->has_packet = 1;
    stage(buffer(2), 0x44);
    if (!accu_si_restore_idle_packet(buffer(2))) {
        p->flags |= BAD_SETUP;
        return;
    }
    accu_install_code(CODE, sdc_worker, (sdc_worker_end - sdc_worker) * 4);

    const bool expanded = p->profile == ACCU_RECIPROCAL_FORWARD || p->profile == ACCU_RECIPROCAL_REVERSE;
    static const unsigned compact[] = {SDC_BEFORE, SDC_EARLY, SDC_PICKUP, SDC_LATE, SDC_AFTER};
    const unsigned places = expanded ? PLACEMENTS : sizeof compact / sizeof *compact;
    const unsigned cells = 2 * places * LANES;
    p->expected = cells * 2;
    for (unsigned order = 0; order < 2; ++order) {
        const bool reverse = (order != 0) != (p->profile == ACCU_RECIPROCAL_REVERSE);
        for (unsigned i = 0; i < cells; ++i) {
            const unsigned cell = reverse ? cells - 1 - i : i;
            const unsigned direction = cell / (LANES * places), cut = (cell / LANES) % places;
            const unsigned place = expanded ? cut : compact[cut];
            struct row *const r = &p->rows[p->count++];
            *r = (struct row){.order = order};
            if (!visit(r, direction, place, cell % LANES, order * 3)) {
                p->flags |= r->flags | BAD_SETUP;
                return;
            }
            p->flags |= r->flags;
        }
    }
}

ACCU_TEST_TABLE(accu_si_dma_count_tests) = {
    {ID, "si.dma-across-count-change", si_dma_count,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_reciprocal_scope},
    {0},
};
