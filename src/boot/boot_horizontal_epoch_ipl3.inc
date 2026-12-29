/* Mode 2, after the final BCD1 BANK sample and before ELF entry.
   The reserved snapshot is mapped and all loader DMA has drained. */
#include "boot_horizontal_epoch.h"
#include "boot_count_phase.h"
#include "ifetch_sp_copy_layout.h"

extern const uint32_t bhe_runner[], bhe_reference[], bhe_bank[], bhe_body[];
typedef void (*bhe_call)(volatile struct bhe_tap *, unsigned, uintptr_t, unsigned);
typedef unsigned (*bhe_poll)(volatile uint32_t *);

static void bhe_snapshot(volatile struct bhe_state *s)
{
    const volatile uint32_t *const vi = (void *)0xa4400000;
    for (unsigned i = 0; i < 14; ++i)
        s->vi[i] = vi[i];
    s->ri = *(const volatile uint32_t *)0xa4700010;
    s->sp = *SP_STATUS;
    s->full = *SP_DMA_FULL;
    s->busy = *SP_DMA_BUSY;
    s->pi = *PI_STATUS;
    s->si = *(const volatile uint32_t *)0xa4800018;
    const volatile uint32_t *const dpc = (void *)0xa4100000;
    s->end = dpc[1];
    s->current = dpc[2];
    s->dpc = dpc[3];
    asm volatile ("mfc0 %0,$13" : "=r"(s->cause));
    asm volatile ("mfc0 %0,$12" : "=r"(s->status));
    s->compare = accu_ipl3_read_compare();
}

static bool bhe_idle(const volatile struct bhe_state *s)
{
    /* The cold DPC can retain PIPE_BUSY and a stale END. Require no
       command/TMEM/DMA activity or pending range, then check that
       CURRENT and END stayed fixed across the whole acquisition. */
    return !(s->vi[0] & 3) && s->vi[7] == 2047 && !s->vi[9] &&
           (s->ri & ACCU_IPL3_REFRESH_AUTO) && (s->sp & 1) && !s->full && !s->busy &&
           !(s->pi & 3) && !(s->si & 3) && !(s->dpc & 0x750) && !(s->status & 1);
}

static bool bhe_anchor(volatile uint32_t *out)
{
    bhe_poll poll = (bhe_poll)(BHE_CODE + 4 * (bhe_bank - bhe_runner));
    return poll(out) && out[1] - out[0] <= 128;
}

static uint32_t bhe_target(uint32_t center, unsigned physical, unsigned slot)
{
    const uint32_t base = 2 * (center + (physical + 3) * (BHE_STRIDE_LINES * BHE_PERIOD));
    if (slot < BHE_ACTIVE)
        return base - 474 + slot;
    const uint32_t quiet = base - 1500;
    return quiet + ((slot - BHE_ACTIVE + 6 - quiet % 6) % 6);
}

static bool bhe_check_stamp(const volatile struct bhe_tap *tap, uint32_t cpu, uint32_t *cycles)
{
    uint32_t s[6];
    for (unsigned i = 0; i < 3; ++i) {
        s[i] = tap->open[i];
        s[i + 3] = tap->close[i];
    }
    return (2 * s[2] + s[1] - s[0] - 1u) == cpu &&
           accu_count_phase_cycles(s, cycles);
}

static unsigned bhe_collect(volatile struct bhe_group *g, uint32_t goal, bool reverse)
{
    while ((int32_t)(boot_budget_count() - goal) < 0) {}
    if (!bhe_anchor(g->anchor))
        return BHE_BAD_ANCHOR;
    const uint32_t center = g->anchor[0] + (g->anchor[1] - g->anchor[0]) / 2;
    g->before = boot_budget_count();
    bhe_call ref = (bhe_call)(BHE_CODE + 4 * (bhe_reference - bhe_runner));
    bhe_call run = (bhe_call)BHE_CODE;
    unsigned slow = 0, flags = 0;
    const uint32_t dpc = *(const volatile uint32_t *)0xa410000c;
    for (unsigned phase = 0; phase < BHE_PHASES; ++phase) {
        const uint32_t cpu = bhe_target(center, phase, BHE_ACTIVE + phase);
        volatile struct bhe_tap *const tap = &g->reference[phase];
        ref(tap, cpu / 2, 0xa410000cu, phase);
        uint32_t clocks;
        if (!bhe_check_stamp(tap, cpu, &clocks) || tap->drain != dpc ||
            (clocks != 27 && clocks != 28))
            flags |= BHE_BAD_REFERENCE;
        else if (clocks == 28) {
            slow |= 1u << phase;
            if (!(phase & 1))
                g->origin = tap->open[2];
        }
    }
    if (slow != 0x09 && slow != 0x12 && slow != 0x24)
        flags |= BHE_BAD_REFERENCE;

    for (unsigned i = 0; i < BHE_ROWS; ++i) {
        const unsigned slot = reverse ? BHE_ROWS - 1 - i : i;
        const uint32_t cpu = bhe_target(center, i + BHE_PHASES, slot);
        volatile struct bhe_tap *const tap = &g->row[slot];
        run(tap, cpu / 2, BHE_IMEM, cpu % 6);
        ++g->count;
        uint32_t clocks;
        if (!bhe_check_stamp(tap, cpu, &clocks) || tap->tag != BHE_TAG ||
            !(tap->entry < tap->first && tap->first < tap->second &&
              tap->second < tap->terminal && tap->terminal < tap->drain)) {
            flags |= BHE_BAD_STAMP;
            continue;
        }
        if (!(flags & BHE_BAD_REFERENCE)) {
            const unsigned bias[] = {0, 2, 1};
            const unsigned half = cpu & 1;
            const unsigned phase = 2 * ((tap->open[2] + 3 - g->origin % 3) % 3) + half;
            const unsigned start = 89 + bias[phase % 3] + half;
            const unsigned quiet = 392 + 30 * SPA_TERMINAL_SLOT + bias[phase % 3];
            /* In a resolved quiet arm the whole path has the SPA1
               duration. In a crossing the inside taps localize excess. */
            if (tap->entry - tap->open[2] != start / 2 ||
                tap->first - tap->entry != 15 * SPA_TAP_FIRST ||
                tap->terminal - tap->second != 15 * (SPA_TERMINAL_SLOT - SPA_TAP_SECOND) ||
                tap->drain - tap->terminal != 150 ||
                (slot >= BHE_ACTIVE && clocks != quiet))
                flags |= BHE_BAD_TIMING;
        }
    }
    g->after = boot_budget_count();
    return flags;
}

__attribute__((noipa))
static void boot_horizontal_capture(unsigned profile)
{
    volatile struct bhe_report *const p = (void *)BHE_SAVED;
    volatile uint32_t *const clear = (void *)p;
    for (unsigned i = 0; i < sizeof *p / 4; ++i)
        clear[i] = 0;
    p->profile = profile;
    p->version = 1;
    p->runner = BHE_CODE;
    p->pc = BHE_IMEM;
    bhe_snapshot(&p->before);
    p->start = boot_budget_count();
    if (!bhe_idle(&p->before)) {
        p->flags = BHE_BAD_CONTEXT;
        p->end = boot_budget_count();
        p->magic = BHE_MAGIC;
        return;
    }
    volatile uint32_t *const ram = (void *)(BHE_CODE | 0x20000000u);
    volatile uint32_t *const imem = (void *)BHE_IMEM;
    volatile uint32_t *const original = (void *)((BHE_CODE | 0x20000000u) + BHE_CODE_BYTES);
    for (unsigned i = 0; i < BHE_CODE_BYTES / 4; ++i)
        ram[i] = bhe_runner[i];
    for (unsigned i = 0; i < SPA_WORDS; ++i) {
        original[i] = imem[i];
        imem[i] = bhe_body[i];
    }
    asm volatile ("sync" ::: "memory");

    const uint32_t ready = boot_budget_count();
    const unsigned delay[BHE_GROUPS] = {0, 16000000, 40000000};
    for (unsigned i = 0; i < BHE_GROUPS; ++i) {
        volatile struct bhe_group *const g = &p->group[i];
        g->goal = ready + delay[i];
        g->bad = bhe_collect(g, g->goal, profile == BHE_REVERSE);
        p->flags |= g->bad;
    }
    for (unsigned i = 0; i < SPA_WORDS; ++i) {
        if (imem[i] != bhe_body[i])
            p->flags |= BHE_BAD_CODE;
        imem[i] = original[i];
    }
    asm volatile ("sync" ::: "memory");
    for (unsigned i = 0; i < SPA_WORDS; ++i)
        if (imem[i] != original[i])
            p->flags |= BHE_BAD_CODE;
    bhe_snapshot(&p->after);
    if (!bhe_idle(&p->after) || (p->before.ri ^ p->after.ri) & ~ACCU_IPL3_REFRESH_BANK ||
        p->before.sp != p->after.sp || p->before.pi != p->after.pi || p->before.si != p->after.si ||
        p->before.dpc != p->after.dpc || p->before.end != p->after.end ||
        p->before.current != p->after.current || p->before.status != p->after.status ||
        p->before.compare != p->after.compare)
        p->flags |= BHE_BAD_CONTEXT;
    for (unsigned i = 0; i < 14; ++i)
        if (i != 4 && p->before.vi[i] != p->after.vi[i])
            p->flags |= BHE_BAD_CONTEXT;
    p->end = boot_budget_count();
    p->magic = BHE_MAGIC;
}
