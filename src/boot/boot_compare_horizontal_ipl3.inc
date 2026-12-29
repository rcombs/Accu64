/* Runs after the original continuous Count controls, before MODE or RI
   initialization. The MODE workspace is available until auto_prepare. */
#include "ifetch_sp_copy_layout.h"
#include "boot_thermal.h"

extern const uint32_t cch_runner[], cch_runner_end[], cch_witness[], cch_witness_end[];
extern const uint32_t btf_runner[], btf_runner_end[];
extern const uint32_t bht_train[], bht_train_end[];
extern const uint32_t bht_aim_image[], bht_aim_end[];
typedef void (*cch_call)(volatile uint32_t *, uint32_t, uintptr_t, unsigned);

__attribute__((section(".accu_boot_refresh")))
static bool cch_snapshot(volatile struct cch_state *s)
{
    const volatile uint32_t *const vi = (void *)0xa4400000;
    const volatile uint32_t *const ri = (void *)0xa4700000;
    const volatile uint32_t *const si = (void *)0xa4800018;
    s->select = ri[3];
    s->refresh = ri[4];
    s->control = vi[0];
    s->hsync = vi[7];
    s->vsync = vi[6];
    s->start = vi[9];
    s->sp = *SP_STATUS;
    return !(s->refresh & ACCU_IPL3_REFRESH_AUTO) && !(s->control & 3) &&
           s->hsync == 2047 && !s->start && (s->sp & 1) && !*SP_DMA_FULL && !*SP_DMA_BUSY &&
           !(*PI_STATUS & (PI_STATUS_DMA_BUSY | PI_STATUS_IO_BUSY)) && !(*si & 3);
}

__attribute__((section(".accu_boot_refresh")))
static void cch_install(uintptr_t destination, const uint32_t *start, const uint32_t *end)
{
    volatile uint32_t *const target = (void *)destination;
    for (unsigned i = 0; i < (unsigned)(end - start); ++i)
        target[i] = start[i];
    asm volatile ("sync" ::: "memory");
}

__attribute__((section(".accu_boot_refresh")))
static int cch_age(unsigned slot, bool witness)
{
    if (witness)
        return slot < CCH_TAPS - 2 ? -330 + 3 * (int)slot : slot == CCH_TAPS - 2 ? -760 : 420;
    return slot < 2 * CCH_SLOTS ? -290 + 5 * (int)(slot / 2) : slot < CCH_CUTS - 2 ? -760 : 420;
}

__attribute__((section(".accu_boot_refresh")))
static bool cch_pack(volatile uint32_t *row, const volatile uint32_t *w, uint32_t goal, bool witness)
{
    const uint32_t launch = w[0] - goal, entry = w[1] - w[0];
    if (launch > 255 || !entry || entry > 255)
        return false;
    uint32_t word = launch | entry << 8;
    if (witness) {
        const uint32_t a = w[2] - w[1] - 116, b = w[3] - w[2] - 116;
        const uint32_t c = w[4] - w[3] - 176, d = w[5] - w[4] - 146;
        if ((a | b | c | d) > 15 || w[6] != BHE_TAG)
            return false;
        word |= a << 16 | b << 20 | c << 24 | d << 28;
    } else {
        const uint32_t a = w[2] - w[1] - 12, b = w[3] - w[2], c = w[4] - w[3] - 12;
        if ((a | c) > 15 || !b || b > 63)
            return false;
        word |= a << 16 | b << 20 | c << 26;
    }
    *row = word;
    return true;
}

__attribute__((noipa, section(".accu_boot_refresh")))
static void boot_compare_horizontal_scan(unsigned profile)
{
    volatile struct cch_report *const p = (void *)CCH_TRACE;
    volatile struct cch_state *const a = &p->before, *const b = &p->after;
    volatile uint32_t *const work = (void *)CCH_WORK;
    volatile uint32_t *const code = (void *)ACCU_IPL3_DIVIDER_RESET;
    const unsigned write = bdl_reset_write - bdl_reset_image;
    const uint32_t prior = code[write];
    const unsigned rows = CCH_CUTS + CCH_TAPS;
    p->magic = CCH_MAGIC;
    p->profile = profile;
    p->flags = 0;
    p->count = 0;
    p->center = 0;
    p->opcode = *bdl_reset_write;
    p->begin = boot_budget_count();
    for (unsigned i = 0; i < rows; ++i)
        p->row[i] = UINT32_MAX;
    if (!cch_snapshot(a)) {
        p->flags = CCH_BAD_CONTEXT;
        cch_snapshot(b);
        p->end = boot_budget_count();
        return;
    }
    cch_install(CCH_WITNESS, cch_witness, cch_witness_end);
    cch_install(CCH_RUNNER, cch_runner, cch_runner_end);
    const uint32_t ready = boot_budget_count();
    const uint32_t from_center = ready > CCH_CENTER ? ready - CCH_CENTER : 0;
    p->center = CCH_CENTER + (from_center / ACCU_IPL3_DIVIDER_NOMINAL + CCH_STRIDE) * ACCU_IPL3_DIVIDER_NOMINAL;
    cch_call call = (cch_call)CCH_RUNNER;
    for (unsigned i = 0; i < rows; ++i) {
        const bool witness = i >= CCH_CUTS;
        const unsigned index = witness ? i - CCH_CUTS : i;
        const unsigned count = witness ? CCH_TAPS : CCH_CUTS;
        const unsigned slot = profile == CCH_REVERSE ? count - 1 - index : index;
        const uint32_t goal = p->center + i * (CCH_STRIDE * ACCU_IPL3_DIVIDER_NOMINAL) + cch_age(slot, witness);
        if (!witness) {
            const uint32_t opcode = slot & 1 ? 0 : p->opcode;
            code[write] = opcode;
            asm volatile ("sync" ::: "memory");
            if (code[write] != opcode)
                p->flags |= CCH_BAD_OPCODE;
        }
        call(work, goal, witness ? CCH_WITNESS : ACCU_IPL3_DIVIDER_RESET, witness);
        ++p->count;
        if (!cch_pack(&p->row[i], work, goal, witness)) {
            p->flags |= CCH_BAD_STAMP;
            /* A failed acquisition keeps its first uncompressed
               aperture in the tail of the otherwise compact ledger. */
            for (unsigned j = 0; j < 7; ++j)
                p->row[rows - 7 + j] = work[j];
            break;
        }
    }
    code[write] = prior;
    asm volatile ("sync" ::: "memory");
    if (code[write] != prior)
        p->flags |= CCH_BAD_OPCODE;
    if (!cch_snapshot(b) || a->select != b->select || (a->refresh ^ b->refresh) & ~ACCU_IPL3_REFRESH_BANK ||
        a->control != b->control || a->vsync != b->vsync || a->sp != b->sp)
        p->flags |= CCH_BAD_CONTEXT;
    p->end = boot_budget_count();
}

/* Before RDRAM is ready there is no BANK edge to aim at. Scan a whole
   nominal line first. Use an observed inside stall to center the fine
   pass. The quiet shots sit well outside the fine scan on either side. */
__attribute__((noipa, section(".accu_boot_refresh")))
static void boot_thermal_cold(unsigned profile)
{
    volatile struct cch_report *const p = (void *)CCH_TRACE;
    const bool reverse = profile == BTF_REVERSE;
    p->magic = BTF_MAGIC;
    p->profile = profile;
    p->begin = boot_budget_count();
    p->flags = 0;
    p->count = 0;
    p->opcode = 0;
    p->center = 0;
    if (!cch_snapshot(&p->before)) {
        p->flags = CCH_BAD_CONTEXT;
        p->end = boot_budget_count();
        return;
    }
    cch_install(CCH_WITNESS, cch_witness, cch_witness_end);
    cch_install(CCH_RUNNER, cch_runner, btf_runner_end);
    void (*const run)(volatile struct cch_report *, unsigned) =
        (void *)(CCH_RUNNER + 4 * (btf_runner - cch_runner));
    run(p, reverse);
    if (!cch_snapshot(&p->after) || p->before.select != p->after.select ||
        (p->before.refresh ^ p->after.refresh) & ~ACCU_IPL3_REFRESH_BANK ||
        p->before.vsync != p->after.vsync || p->before.sp != p->after.sp)
        p->flags |= CCH_BAD_CONTEXT;
    p->end = boot_budget_count();
}

__attribute__((noipa, section(".accu_boot_refresh")))
static void boot_pretrain_cold(unsigned profile)
{
    volatile struct cch_report *const p = (void *)CCH_TRACE;
    p->magic = BHT_TRACE_MAGIC;
    p->profile = profile;
    p->begin = boot_budget_count();
    p->flags = 0;
    p->count = 0;
    p->opcode = 0x80000000u;          /* No observed edge to refine. */
    p->center = 0;
    if (!cch_snapshot(&p->before)) {
        p->flags = CCH_BAD_CONTEXT;
        cch_snapshot(&p->after);
        p->end = boot_budget_count();
        return;
    }
    /* The exclusive train extends into the timer image after the
       last Compare control. Preserve the actual leaf word for word
       before it is needed again for RI enable and the budget copy. */
    volatile uint32_t *const timer = (void *)ACCU_IPL3_DIVIDER_RESET;
    volatile uint32_t *const saved = (void *)BHT_TIMER_COPY;
    const unsigned words = (ACCU_IPL3_DIVIDER_MANUAL_IMEM - ACCU_IPL3_DIVIDER_RESET) / 4;
    for (unsigned i = 0; i < words; ++i)
        saved[i] = timer[i];
    cch_install(BHT_AIM_CODE, bht_aim_image, bht_aim_end);
    cch_install(BHT_TRAIN, bht_train, bht_train_end);
    void (*const run)(volatile struct cch_report *, unsigned) = (void *)BHT_TRAIN;
    run(p, boot_pretrain_reverse(profile));
    for (unsigned i = 0; i < words; ++i)
        timer[i] = saved[i];
    asm volatile ("sync" ::: "memory");
    for (unsigned i = 0; i < words; ++i)
        if (timer[i] != saved[i])
            p->flags |= CCH_BAD_OPCODE;
    if (!cch_snapshot(&p->after) || p->before.select != p->after.select ||
        (p->before.refresh ^ p->after.refresh) & ~ACCU_IPL3_REFRESH_BANK ||
        p->before.vsync != p->after.vsync || p->before.sp != p->after.sp)
        p->flags |= CCH_BAD_CONTEXT;
    p->end = boot_budget_count();
}
