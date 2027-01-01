#include "pi_busy_opcode_layout.h"

#include "cpu/count_phase.h"
#include "cpu/semantic.h"
#include "fault.h"
#include "probe_capture.h"
#include "probe_devices.h"
#include "rdram_fixtures.h"
#include "refresh.h"
#include "scratch_code.h"
#include "test_overlay.h"
#include "test_policy.h"

#include <rdk.h>
#include <stddef.h>

enum { IO_ID = 4145, DMA_ID = 4146, MAGIC = 0x50424131 }; /* PBA1 */
enum { HOT, DATA, EXEC, REDIRECT };
enum {
    PHASES = 6, DMA_BYTES = 64, PI_BUSY = 3, PI_ERROR = 4, PI_IRQ = 8, MI_PI = 16,
    BAD_SETUP = 1, BAD_PHASE = 2, BAD_WORD = 4, BAD_DMA = 8, BAD_RESTORE = 16, BAD_GRADE = 32,
    SLOT = 31, GUARD = 0xb37e6c52, SHAM = 0x801ac100,
};
static const uint16_t delays[] = {1, 8, 24, 48, 96, 160, 256, 384, 392, 408, 512};
enum { CUTS = sizeof delays / sizeof *delays, ROWS = PHASES * CUTS * 2 * 4 };

struct sample {
    uint32_t target, offer, phase, delay, origin, source;
    uint32_t bank[3], open[3], jump, close[3], value, status, cursor, irq, tap[2], done;
};
struct row {
    uint32_t arm, active, clocks, flags, settled, settled_cursor, settled_irq, settle_lo, settle_hi;
    struct sample w;
    uint32_t guards[2], wrong_words;
};
struct packet {
    uint32_t magic, version, id, profile, expected, complete, stride, flags;
    uint32_t origin, cart, dma_source, dram, saved_cart, saved_dram, timing[4], elapsed;
    struct row rows[ROWS];
};
#define PACKET (*(struct packet *)ACCU_SCRATCH(probe_packet))
#define LIVE (*(struct sample *)ACCU_SCRATCH(cop1_zero_live))

static volatile uint32_t *const pi = (void *)0xa4600000;
static volatile const uint32_t *const mi = (void *)0xa4300008;
static volatile const uint32_t *const rom_header = (void *)0xb0000000;
static volatile uint32_t *const sink = (void *)PBA_SINK;
static struct semantic_tlb_entry saved_slot, saved_regs;
extern const uint32_t pba_runner[], pba_end[], pba_branch[], pba_redirect[], pba_hot[], pba_load[];
extern const uint32_t pba_rom[], pba_rom_end[];

_Static_assert(sizeof LIVE == PBA_BYTES && offsetof(struct sample, open) == PBA_OPEN &&
               offsetof(struct sample, done) == PBA_DONE && offsetof(struct sample, tap) == PBA_SAMPLE &&
               sizeof PACKET <= ACCU_probe_packet_BYTES, "PI opcode sampler and packet layout");
_Static_assert((PBA_BRANCH & 0xfff) == 0xff8 && (PBA_HOT & 0xfff) == 0 &&
               ((PBA_BRANCH ^ PBA_ENTRY) & 0x3fff) == 0 &&
               ((PBA_HOT ^ (PBA_VPN + 0x1000)) & 0x3fff) == 0,
               "Mapped delay slot crosses the page with congruent cache indices");

static bool wait_idle(uint32_t *status, uint32_t *lo, uint32_t *hi)
{
    const uint32_t start = TICKS_READ();
    do {
        *lo = TICKS_READ();
        *status = pi[4];
        *hi = TICKS_READ();
        if (!(*status & PI_BUSY))
            return true;
    } while (*hi - start < TICKS_FROM_MS(20));
    return false;
}

static bool claim_alias(void)
{
    __asm__ volatile("dmfc0 %0,$10; mfc0 %1,$2; mfc0 %2,$3; mfc0 %3,$5; mfc0 %4,$0"
                     : "=r"(saved_regs.hi), "=r"(saved_regs.lo0), "=r"(saved_regs.lo1),
                       "=r"(saved_regs.mask), "=r"(saved_regs.index));
    if (C0_WIRED() > SLOT)
        return false;
    for (unsigned i = 0; i < SLOT; ++i) {
        const struct semantic_tlb_entry e = semantic_tlb_read(i);
        const uint64_t mask = ~((uint64_t)e.mask | 0x1fffu);
        if ((e.hi & mask) == (PBA_VPN & mask)) {
            semantic_tlb_regs(saved_regs);
            return false;
        }
    }
    saved_slot = semantic_tlb_read(SLOT);
    semantic_tlb_regs(saved_regs);
    return true;
}

static void restore(void)
{
    struct packet *const p = &PACKET;
    semantic_tlb_write(saved_slot);
    const struct semantic_tlb_entry got = semantic_tlb_read(SLOT);
    if (got.hi != (saved_slot.hi & ~(uint64_t)saved_slot.mask) || got.mask != saved_slot.mask ||
        got.lo0 != saved_slot.lo0 || got.lo1 != saved_slot.lo1)
        p->flags |= BAD_RESTORE;
    semantic_tlb_regs(saved_regs);

    uint32_t status, lo, hi;
    if (!wait_idle(&status, &lo, &hi)) {
        pi[4] = 1;
        p->flags |= BAD_RESTORE;
    } else if (status & PI_ERROR) {
        pi[4] = 1;
    }
    pi[4] = 2;
    pi[0] = p->saved_dram;
    pi[1] = p->saved_cart;
    for (unsigned i = 0; i < 4; ++i)
        pi[5 + i] = p->timing[i];
    __asm__ volatile("sync" ::: "memory");
    if ((pi[4] & 15) || (*mi & MI_PI) || pi[0] != p->saved_dram || pi[1] != p->saved_cart)
        p->flags |= BAD_RESTORE;
    for (unsigned i = 0; i < 4; ++i)
        if (pi[5 + i] != p->timing[i])
            p->flags |= BAD_RESTORE;
    accu_probe_restore_video();
}

static void map_arm(const struct packet *p, unsigned arm)
{
    const bool cached = arm < EXEC;
    accu_install_code((void *)PBA_BRANCH, arm == REDIRECT ? pba_redirect : pba_branch, 8);
    accu_install_code((void *)PBA_HOT, arm == DATA ? pba_load : pba_hot, 4);
    /* VR4300 UM §6.3.8. Cacheable even page, read-only odd page.
       JR at even+0xffc can retire just one word from the odd page.
       The earlier JR has its delay slot entirely in the even page. */
    const struct semantic_tlb_entry map = {
        .hi = PBA_VPN, .lo0 = (((PBA_BRANCH & 0x1ffff000) >> 6) | 0x1b),
        .lo1 = cached ? ((PhysicalAddr((void *)PBA_HOT) >> 6) | 0x1b) : ((p->cart >> 6) | 0x13),
        .index = SLOT,
    };
    semantic_tlb_write(map);
    semantic_tlb_regs(saved_regs);
    if (cached)
        __asm__ volatile("cache 0x14,0(%0)" :: "r"((uintptr_t)(PBA_VPN + 0x1000)) : "memory");
}

static bool safe_word(uint32_t word)
{
    return word == PBA_ROM_WORD || word == PBA_LATCH_WORD;
}

static void visit(const struct packet *p, struct row *r, unsigned phase, unsigned delay)
{
    const bool dma = p->id == DMA_ID;
    const bool transfer = dma && r->active;
    map_arm(p, r->arm);
    /* Start each DMA visit with the same distinct PIO data latch. */
    if (dma && *rom_header != PBA_SEED_WORD) {
        r->flags |= BAD_SETUP;
        return;
    }
    /* Both ends of the private DMA buffer stay outside the descriptor. */
    data_cache_hit_writeback_invalidate((void *)((PBA_SINK - 16) & ~0x20000000u), DMA_BYTES + 32);
    sink[-1] = GUARD;
    for (unsigned i = 0; i <= DMA_BYTES / 4; ++i)
        sink[i] = GUARD;
    pi[0] = p->dram;
    pi[1] = dma ? p->dma_source : p->cart + 0x100;
    const unsigned target = !r->active ? SHAM : dma ? 0xa460000c : PBA_HOLE;
    LIVE = (struct sample){
        .target = target, .offer = dma ? DMA_BYTES - 1 : PBA_LATCH_WORD,
        .phase = phase, .delay = delay, .origin = p->origin, .source = p->cart | 0xa0000000,
    };
    __asm__ volatile("sync" ::: "memory");
    if (!r->active)
        (void)*(volatile uint32_t *)SHAM;
    ((void (*)(struct sample *))PBA_CODE)(&LIVE);
    r->w = LIVE;
    if (!wait_idle(&r->settled, &r->settle_lo, &r->settle_hi))
        r->flags |= BAD_DMA;
    r->settled_cursor = pi[1];
    r->settled_irq = *mi;
    if (!(r->settled & PI_BUSY)) {
        if (r->settled & PI_ERROR)
            pi[4] = 1;
        if (transfer)
            pi[4] = 2;
    }

    const struct sample *const w = &r->w;
    const uint32_t stamps[] = {w->open[0], w->open[1], w->open[2], w->close[0], w->close[1], w->close[2]};
    const unsigned half = w->open[1] - w->open[0] - 1;
    const uint32_t age = w->open[2] - w->bank[1];
    if (!w->done || !accu_count_phase_cycles(stamps, &r->clocks) ||
        w->bank[1] - w->bank[0] > 128 || !(w->bank[2] & 0x10000) || age < PBA_AGE || age > PBA_AGE + 128 ||
        2 * ((w->open[2] - p->origin) % 3) + half != phase ||
        w->jump - w->open[2] > 4096 || w->close[0] - w->jump > 8192)
        r->flags |= BAD_PHASE;
    if ((r->arm == HOT && w->value != PBA_ROM_TAG) || (r->arm == REDIRECT && w->value != PBA_SENTINEL) ||
        (r->arm == EXEC && w->value != PBA_ROM_TAG && w->value != PBA_LATCH_TAG) ||
        (r->arm == DATA && !r->active && w->value != PBA_ROM_WORD))
        r->flags |= BAD_WORD;
    r->guards[0] = sink[-1];
    r->guards[1] = sink[DMA_BYTES / 4];
    for (unsigned i = 0; i < DMA_BYTES / 4; ++i)
        if (sink[i] != (transfer ? PBA_DMA_WORD : GUARD))
            r->wrong_words |= 1u << i;
    if (!!(r->settled & PI_IRQ) != transfer || !!(r->settled_irq & MI_PI) != transfer ||
        r->guards[0] != GUARD || r->guards[1] != GUARD || r->wrong_words)
        r->flags |= BAD_DMA;
}

static bool grade_io(const struct packet *p, const struct row *r)
{
    const struct sample *const w = &r->w;
    const unsigned phase = w->phase % 3;
    const bool read = r->arm == DATA || r->arm == EXEC;
    const bool latch = r->active && read &&
                       (w->delay <= 384 || (w->delay == 392 && r->arm == EXEC && phase == 1));
    const unsigned hot_clocks = 3 * w->delay + 15;
    unsigned clocks = r->arm == REDIRECT ? hot_clocks - 4 : hot_clocks;
    uint32_t word = r->arm == REDIRECT ? PBA_SENTINEL : PBA_ROM_TAG;
    const uint32_t hole = PBA_HOLE & 0x1fffffffu;
    uint32_t cursor = r->active ? hole + (w->delay < 256 ? 0 : w->delay == 256 ? 2 : 4) : p->cart + 0x100;
    uint32_t settled_cursor = r->active ? hole + 4 : cursor;
    uint32_t status = r->active && w->delay <= 384 ? 2 : 0;
    if (read) {
        /* The occupied reply reaches its closing stamp at the posted
           word's drain. At the release cut the data port has already
           crossed to ordinary service in all phases. */
        if (latch)
            clocks = 1213 + (phase == 1) + 2 * (r->arm == EXEC);
        else
            clocks += r->arm == DATA ? 1210 + (phase != 0) : 1212 - (phase == 1);
        cursor = settled_cursor = latch ? hole + 4 : p->cart + 4;
        status = latch ? PI_ERROR : 0;
        word = r->arm == DATA ? (latch ? PBA_LATCH_WORD : PBA_ROM_WORD) : (latch ? PBA_LATCH_TAG : PBA_ROM_TAG);
    }
    return r->clocks == clocks && w->value == word && w->status == status &&
           w->cursor == cursor && r->settled_cursor == settled_cursor &&
           r->settled == (latch ? PI_ERROR : 0) && !((w->irq | r->settled_irq) & MI_PI);
}

static bool grade_dma(const struct packet *p, const struct row *r)
{
    const struct sample *const w = &r->w;
    const unsigned phase = w->phase % 3;
    const bool read = r->arm == DATA;
    const bool held = r->active && read && w->delay <= 408;
    const bool released = r->active && w->delay == 512;
    const bool irq = r->active && (w->delay >= 408 || (read && w->delay == 392));
    const unsigned hot_clocks = 3 * w->delay + 15;
    unsigned clocks = r->arm == REDIRECT ? hot_clocks - 4 : hot_clocks;
    unsigned status = released ? PI_IRQ : r->active ? 1 : 0;
    uint32_t word = r->arm == REDIRECT ? PBA_SENTINEL : PBA_ROM_TAG;
    uint32_t settled_cursor = p->dma_source + (r->active ? DMA_BYTES : 0);
    bool cursor_ok = w->cursor == settled_cursor;
    if (r->active && !released) {
        /* The cursor observation follows the status read. Preserve the
           individual halfword when it is stable. The live RDRAM wait
           at the 96 cut can put the data visit on either beat. */
        static const uint8_t hot[CUTS - 1] = {0, 0, 0, 4, 12, 22, 40, 62, 64, 64};
        static const uint8_t data[CUTS - 1] = {0, 0, 0, 0, 0, 2, 0, 2, 0, 0};
        unsigned cut = 0;
        while (cut < CUTS - 1 && delays[cut] != w->delay)
            ++cut;
        if (cut == CUTS - 1)
            return false;
        const unsigned offset = hot[cut] + (read ? data[cut] : 0);
        const uint32_t advance = w->cursor - p->dma_source;
        cursor_ok = advance == offset ||
                    (read && w->delay == 96 && advance == offset + 2) ||
                    (r->arm == REDIRECT && (w->delay == 48 || w->delay == 392) && advance == offset - 2);
    }
    if (read) {
        word = held ? PBA_SEED_WORD : PBA_ROM_WORD;
        if (held) {
            clocks += w->delay == 408 ? 27 - (phase == 2) : 24 + (phase == 2);
            status = PI_ERROR | (w->delay == 408 ? PI_IRQ : 1);
        } else {
            clocks += 213 + (phase == 2);
            settled_cursor = p->cart + 4;
            cursor_ok = w->cursor == settled_cursor;
        }
    }
    return r->clocks == clocks && w->value == word && w->status == status && cursor_ok &&
           r->settled_cursor == settled_cursor && r->settled == ((r->active ? PI_IRQ : 0) | (held ? PI_ERROR : 0)) &&
           !!(w->irq & MI_PI) == irq && !!(r->settled_irq & MI_PI) == r->active;
}

static void grade(struct packet *p)
{
    /* Each cut is compared with its same-phase sham and released
       control through exact whole-window timings and joint witnesses. */
    for (unsigned i = 0; i < p->complete; ++i) {
        struct row *const r = &p->rows[i];
        if (!(p->id == DMA_ID ? grade_dma(p, r) : grade_io(p, r)) ||
            r->guards[0] != GUARD || r->guards[1] != GUARD || r->wrong_words)
            r->flags |= BAD_GRADE;
        p->flags |= r->flags;
    }
}

static void capture(struct accu_result *result)
{
    struct packet *const p = &PACKET;
    p->elapsed = TICKS_READ() - p->elapsed;
    if (result->kind != ACCU_FAULT) {
        if (!p->flags && p->complete == p->expected)
            grade(p);
        accu_exact(result, p->flags, 0);
        if (!p->flags)
            accu_exact(result, p->complete, p->expected);
    }
    accu_probe_capture(p->id, p, offsetof(struct packet, rows) + p->complete * sizeof *p->rows);
}

static void run(struct accu_result *result, unsigned id)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    static const uint32_t domain[] = {0x40, 0x12, 7, 3};
    for (unsigned i = 0; i < 4; ++i) {
        if (pi[5 + i] != domain[i]) {
            accu_skip(result, ACCU_SKIP_RUNTIME_CONFIG);
            return;
        }
    }
    const bool dma = id == DMA_ID;
    const unsigned profile = accu_test_argument();
    const unsigned cuts = profile ? CUTS : 4;
    const unsigned arms = dma ? 3 : 4;
    const uint32_t physical = accu_overlay_rom_span(pba_rom, 4 * (pba_rom_end - pba_rom));
    struct packet *const p = &PACKET;
    *p = (struct packet){.magic = MAGIC, .version = 2, .id = id, .profile = profile,
        .expected = PHASES * cuts * 2 * arms, .stride = sizeof(struct row), .elapsed = TICKS_READ(),
        .cart = (physical + 0xfff) & ~0xfffu, .dram = PhysicalAddr((void *)PBA_SINK)};
    p->dma_source = p->cart + 0x2000;
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    uint32_t status, lo, hi;
    accu_after_cleanup(capture);
    if (!physical || !wait_idle(&status, &lo, &hi) || (status & 15) ||
        (*mi & MI_PI) || !claim_alias()) {
        p->flags |= BAD_SETUP;
        return;
    }
    p->saved_dram = pi[0];
    p->saved_cart = pi[1];
    for (unsigned i = 0; i < 4; ++i)
        p->timing[i] = pi[5 + i];
    accu_probe_save_video();
    accu_on_cleanup(restore);
    if (!accu_probe_quiet_ntsc_video() ||
        !accu_guard_rcp_origin(&p->origin) || accu_refresh_devices_busy()) {
        p->flags |= BAD_SETUP;
        return;
    }

    const volatile uint32_t *const target = (void *)(uintptr_t)(p->cart | 0xa0000000);
    const volatile uint32_t *const dma_words = (void *)(uintptr_t)(p->dma_source | 0xa0000000);
    if (*target != PBA_ROM_WORD) {
        p->flags |= BAD_SETUP;
        return;
    }
    for (unsigned i = 0; i < DMA_BYTES / 4; ++i)
        if (dma_words[i] != PBA_DMA_WORD) {
            p->flags |= BAD_SETUP;
            return;
        }
    if (!dma) {
        pi[5] = 0xff;
        pi[6] = 0xff;
    }
    accu_install_code((void *)PBA_CODE, pba_runner, 4 * (pba_end - pba_runner));

    static const uint16_t compact[][4] = {{1, 384, 392, 408}, {1, 256, 408, 512}};
    for (unsigned n = 0; n < PHASES * cuts * 2; ++n) {
        const unsigned cell = profile == 2 ? PHASES * cuts * 2 - 1 - n : n;
        const unsigned phase = cell / (2 * cuts), index = cell / 2 % cuts;
        const bool active = cell & 1;
        const unsigned delay = profile ? delays[index] : compact[dma][index];
        const struct row *data = NULL;
        for (unsigned arm = 0; arm < arms; ++arm) {
            struct row *const row = &p->rows[p->complete++];
            *row = (struct row){.arm = dma && arm == EXEC ? REDIRECT : arm, .active = active};
            /* Probe the identical cartridge word through LW first.
               The live opcode can only be the verified ROM or known
               latch. The DMA control never executes the odd page. */
            if (row->arm == EXEC && (data->flags || !safe_word(data->w.value))) {
                row->flags |= BAD_WORD;
            } else {
                visit(p, row, phase, delay);
            }
            if (row->arm == DATA)
                data = row;
            p->flags |= row->flags;
            if (row->flags & BAD_DMA)
                return;
        }
    }
}

static void io_busy(struct accu_result *r) { run(r, IO_ID); }
static void dma_busy_test(struct accu_result *r) { run(r, DMA_ID); }
static const struct accu_parameter_range ranges[] = {{1, 2, 1, "Expanded busy window sweep in reciprocal order"}};
static const struct accu_parameters parameters = {.ranges = ranges, .range_count = 1};
const struct accu_test_meta accu_pba_meta = {.parameters = &parameters};

ACCU_TEST_TABLE(accu_pi_busy_opcode_tests) = {
    {IO_ID, "pi.posted-busy-opcode", io_busy, .flags = ACCU_TEST_RCP_PHASE_ENTRY | ACCU_TEST_CLEAR_PI, .meta = &accu_pba_meta},
    {DMA_ID, "pi.dma-busy-cart-reads", dma_busy_test, .flags = ACCU_TEST_RCP_PHASE_ENTRY | ACCU_TEST_CLEAR_PI, .meta = &accu_pba_meta},
    {0},
};
