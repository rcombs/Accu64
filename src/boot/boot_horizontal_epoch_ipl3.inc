/* Mode 2 diagnostic. BHE1 runs during the Stage 3 handoff. BLH1 also
   runs after calibration, before the preclear sampler. Each call owns
   the mapped snapshot and requires idle DMA before acquisition. */
#include "boot_horizontal_epoch.h"
#include "boot_count_phase.h"
#include "ifetch_sp_copy_layout.h"

extern const uint32_t bhe_runner[], bhe_reference[], bhe_bank[], bhe_body[];
extern const uint32_t bhe_runner_hot[], bhe_reference_hot[];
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

static uint32_t bhe_target(uint32_t center, unsigned physical, unsigned slot, unsigned pitch)
{
    const uint32_t base = 2 * (center + (physical + 3) * (pitch * BHE_PERIOD));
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

static unsigned bhe_collect(volatile struct bhe_group *g, uint32_t goal, bool reverse, unsigned pitch)
{
    while ((int32_t)(boot_budget_count() - goal) < 0) {}
    if (!bhe_anchor(g->anchor))
        return BHE_BAD_ANCHOR;
    const uint32_t center = g->anchor[0] + (g->anchor[1] - g->anchor[0]) / 2;
    g->before = boot_budget_count();
    /* The local BANK aim already warmed every launcher line. From
       there the controller executes from cart ROM, with an uncached
       stack, until it enters these two addresses. Neither the
       resulting tap stores nor the IMEM body can evict those lines. */
    const bool local = pitch == BLH_PITCH;
    bhe_call ref = (bhe_call)(BHE_CODE + 4 * ((local ? bhe_reference_hot : bhe_reference) - bhe_runner));
    bhe_call run = (bhe_call)(BHE_CODE + (local ? 4 * (bhe_runner_hot - bhe_runner) : 0));
    for (unsigned phase = 0; phase < BHE_PHASES; ++phase) {
        const uint32_t cpu = bhe_target(center, phase, BHE_ACTIVE + phase, pitch);
        ref(&g->reference[phase], cpu / 2, 0xa410000cu, phase);
    }
    for (unsigned i = 0; i < BHE_ROWS; ++i) {
        const unsigned slot = reverse ? BHE_ROWS - 1 - i : i;
        const uint32_t cpu = bhe_target(center, i + BHE_PHASES, slot, pitch);
        run(&g->row[slot], cpu / 2, BHE_IMEM, cpu % 6);
    }
    g->after = boot_budget_count();
    g->count = BHE_ROWS;
    return 0;
}

static unsigned bhe_grade(volatile struct bhe_group *g, bool reverse, unsigned pitch)
{
    if (g->count != BHE_ROWS)
        return BHE_BAD_STAMP;
    const uint32_t center = g->anchor[0] + (g->anchor[1] - g->anchor[0]) / 2;
    unsigned slow = 0, flags = 0;
    const uint32_t dpc = *(const volatile uint32_t *)0xa410000c;
    for (unsigned phase = 0; phase < BHE_PHASES; ++phase) {
        const uint32_t cpu = bhe_target(center, phase, BHE_ACTIVE + phase, pitch);
        volatile struct bhe_tap *const tap = &g->reference[phase];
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
        const uint32_t cpu = bhe_target(center, i + BHE_PHASES, slot, pitch);
        volatile struct bhe_tap *const tap = &g->row[slot];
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
    return flags;
}

static void bhe_install(void)
{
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
}

static unsigned bhe_restore(void)
{
    volatile uint32_t *const imem = (void *)BHE_IMEM;
    const volatile uint32_t *const original = (void *)((BHE_CODE | 0x20000000u) + BHE_CODE_BYTES);
    unsigned flags = 0;
    for (unsigned i = 0; i < SPA_WORDS; ++i) {
        if (imem[i] != bhe_body[i])
            flags |= BHE_BAD_CODE;
        imem[i] = original[i];
    }
    asm volatile ("sync" ::: "memory");
    for (unsigned i = 0; i < SPA_WORDS; ++i)
        if (imem[i] != original[i])
            flags |= BHE_BAD_CODE;
    return flags;
}

static bool bhe_same_context(const volatile struct bhe_state *before, const volatile struct bhe_state *after)
{
    if (!bhe_idle(after) || (before->ri ^ after->ri) & ~ACCU_IPL3_REFRESH_BANK ||
        before->sp != after->sp || before->pi != after->pi || before->si != after->si ||
        before->dpc != after->dpc || before->end != after->end ||
        before->current != after->current || before->status != after->status ||
        before->compare != after->compare)
        return false;
    for (unsigned i = 0; i < 14; ++i)
        if (i != 4 && before->vi[i] != after->vi[i])
            return false;
    return true;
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
    bhe_install();
    const uint32_t ready = boot_budget_count();
    const unsigned delay[BHE_GROUPS] = {0, 16000000, 40000000};
    for (unsigned i = 0; i < BHE_GROUPS; ++i) {
        volatile struct bhe_group *const g = &p->group[i];
        g->goal = ready + delay[i];
        g->bad = bhe_collect(g, g->goal, profile == BHE_REVERSE, BHE_STRIDE_LINES);
        if (!g->bad)
            g->bad = bhe_grade(g, profile == BHE_REVERSE, BHE_STRIDE_LINES);
        p->flags |= g->bad;
    }
    p->flags |= bhe_restore();
    bhe_snapshot(&p->after);
    if (!bhe_same_context(&p->before, &p->after))
        p->flags |= BHE_BAD_CONTEXT;
    p->end = boot_budget_count();
    p->magic = BHE_MAGIC;
}

extern const uint32_t blh_bank_image[], blh_bank_end[];
typedef unsigned (*blh_call)(volatile uint32_t *, volatile uint32_t *);

static void blh_bank_cut(volatile struct blh_bank *c)
{
    const unsigned bytes = (blh_bank_end - blh_bank_image) * sizeof(uint32_t);
    for (unsigned i = 0; i < bytes; i += 32)
        asm volatile ("cache 0x14,0(%0)" :: "r"(ACCU_IPL3_PRECLEAR_CODE + i) : "memory");
    blh_call sample = (blh_call)ACCU_IPL3_PRECLEAR_CODE;
    c->begin = boot_budget_count();
    c->count = sample(c->row[0], c->anchor);
}

static bool blh_bank_valid(const volatile struct blh_bank *c)
{
    if (c->count != ACCU_IPL3_DIVIDER_MARKS || c->anchor[1] - c->anchor[0] > 128)
        return false;
    const uint32_t mid = c->anchor[0] + (c->anchor[1] - c->anchor[0]) / 2;
    for (unsigned i = 0; i < ACCU_IPL3_DIVIDER_MARKS; ++i) {
        const volatile uint32_t *const w = c->row[i];
        const int age = i < 3 ? (int)i - 98 : 4 * (int)i - 44 +
                        (i == 3 ? -8 : i == ACCU_IPL3_DIVIDER_MARKS - 1 ? 8 : 0);
        const uint32_t tick = mid + (i + 1) * BHE_PERIOD + age;
        if (!(c->begin < w[0] && w[0] < w[2] && w[2] < w[5] &&
              w[5] < w[7] && w[7] < c->anchor[3]) || w[2] != tick || w[3] != tick + 1 ||
            (w[6] - w[5] != 1 && w[6] - w[5] != 2) ||
            ((w[1] ^ w[8]) & ~ACCU_IPL3_REFRESH_BANK) ||
            ((w[4] ^ w[1]) & ~ACCU_IPL3_REFRESH_BANK))
            return false;
    }
    return true;
}

static unsigned blh_capture(volatile struct blh_stage *s, bool reverse)
{
    s->start = boot_budget_count();
    bhe_snapshot(&s->before);
    if (!bhe_idle(&s->before)) {
        s->end = boot_budget_count();
        return s->bad = BHE_BAD_CONTEXT;
    }
    volatile uint32_t *const bank = (void *)(ACCU_IPL3_PRECLEAR_CODE | 0x20000000u);
    for (unsigned i = 0; i < (unsigned)(blh_bank_end - blh_bank_image); ++i)
        bank[i] = blh_bank_image[i];
    bhe_install();
    blh_bank_cut(&s->leading);
    s->sp.goal = boot_budget_count();
    s->sp.bad = bhe_collect(&s->sp, s->sp.goal, reverse, BLH_PITCH);
    blh_bank_cut(&s->trailing);
    unsigned bad = blh_bank_valid(&s->leading) && blh_bank_valid(&s->trailing) ? 0 : BLH_BAD_BANK;
    if (!s->sp.bad)
        s->sp.bad = bhe_grade(&s->sp, reverse, BLH_PITCH);
    bad |= s->sp.bad;
    bad |= bhe_restore();
    bhe_snapshot(&s->after);
    if (!bhe_same_context(&s->before, &s->after))
        bad |= BHE_BAD_CONTEXT;
    s->end = boot_budget_count();
    return s->bad = bad;
}

#include "boot_thermal_ipl3.inc"

__attribute__((far, noipa))
void boot_local_horizontal_capture(unsigned profile, unsigned stage)
{
    if (boot_reset_transfer_profile(profile) && stage == 2) {
        brt_launch_capture(profile);
        return;
    }
    if (boot_thermal_profile(profile) || boot_pretrain_profile(profile)) {
        btf_capture(profile, stage);
        return;
    }
    volatile struct blh_report *const p = (void *)BHE_SAVED;
    if (!stage) {
        volatile uint32_t *const clear = (void *)p;
        for (unsigned i = 0; i < sizeof *p / 4; ++i)
            clear[i] = 0;
        p->version = 1;
        p->profile = profile;
        p->pc = BHE_IMEM;
        p->runner = BHE_CODE;
        p->pitch = BLH_PITCH;
        p->bank_code = ACCU_IPL3_PRECLEAR_CODE;
        p->magic = BLH_MAGIC;
    }
    if (p->magic == BLH_MAGIC && p->profile == profile)
        p->flags |= blh_capture(&p->stage[stage], profile == BLH_REVERSE);
}
