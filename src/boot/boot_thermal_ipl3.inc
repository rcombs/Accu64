/* Mode 2 only. Each window gets a fresh BANK aim and six quiet DPC
   observations. The phase reference is local to the actual LW/IMEM
   path, independent of the scheduler's nominal horizontal period. */
#include "boot_thermal.h"

extern const uint32_t bhe_wait[];

static void btf_bank_cut(volatile struct btf_bank *out, volatile struct blh_bank *work, unsigned *bad)
{
    blh_bank_cut(work);
    out->begin = work->begin;
    out->count = work->count;
    for (unsigned i = 0; i < 4; ++i)
        out->anchor[i] = work->anchor[i];
    const uint32_t mask = ACCU_IPL3_REFRESH_BANK;
    out->ri = work->row[0][1] & ~mask;
    if (!blh_bank_valid(work)) {
        *bad |= BLH_BAD_BANK;
        return;
    }
    for (unsigned i = 0; i < ACCU_IPL3_DIVIDER_MARKS; ++i) {
        const volatile uint32_t *const w = work->row[i];
        const unsigned before = w[2] - w[0], after = w[7] - w[2], close = w[5] - w[2];
        if (before > 1023 || after > 1023 || close > 31 || (w[1] & ~mask) != out->ri) {
            *bad |= BLH_BAD_BANK;
            return;
        }
        /* The opening is losslessly reconstructed from the retained
           aim. Keep both Count halves and all three raw BANK states. */
        out->row[i] = before | after << 10 | close << 20 | (w[6] - w[5] - 1) << 25 |
                      (w[1] & mask) << 10 | (w[4] & mask) << 11 | (w[8] & mask) << 12;
    }
}

static bool btf_pack_tap(volatile struct btf_tap *dest, const volatile struct bhe_tap *t, bool reference)
{
    const uint32_t s[] = {t->open[0], t->open[1], t->open[2], t->entry, t->first, t->second,
                          t->terminal, t->drain, t->close[0], t->close[1], t->close[2]};
    dest->start = s[0];
    unsigned prev = 0;
    for (unsigned i = 1; i < sizeof s / sizeof *s; ++i) {
        if (reference && i >= 3 && i <= 7) {
            dest->gap[i - 1] = 0;
            continue;
        }
        const uint32_t diff = s[i] - s[prev];
        if (diff > 255)
            return false;
        dest->gap[i - 1] = diff;
        prev = i;
    }
    const unsigned data = reference ? t->drain : t->tag;
    dest->data = data;
    return data <= UINT16_MAX;
}

static unsigned btf_window_capture(volatile struct btf_window *w, uint32_t goal,
                                   bool reverse, bool timing_grade)
{
    volatile struct bhe_group *const sp = (void *)BTF_WORK;
    volatile struct blh_bank *const bank = (void *)(BTF_WORK + sizeof *sp);
    const uintptr_t wait = BHE_CODE + 4 * (bhe_wait - bhe_runner);
    asm volatile ("cache 0x14,0(%0)\nsync" :: "r"(wait) : "memory");
    ((void (*)(uint32_t))wait)(goal);
    w->goal = goal;
    w->vi = *(const volatile uint32_t *)0xa4400010;
    w->ri = *(const volatile uint32_t *)0xa4700010;
    unsigned bad = 0;
    btf_bank_cut(&w->leading, bank, &bad);
    const unsigned sp_bad = bhe_collect(sp, boot_budget_count(), reverse, BLH_PITCH);
    bad |= sp_bad;
    btf_bank_cut(&w->trailing, bank, &bad);
    if (!sp_bad) {
        if (!timing_grade)
            sp->origin = 0;
        const unsigned phase_checks = bhe_grade(sp, reverse, BLH_PITCH);
        if (timing_grade)
            bad |= phase_checks;
        else {
            /* Keep the six reference reads and their resolved origin
               when available. Check the transport and witness tags
               independently of the phase/response model. */
            const uint32_t dpc = *(const volatile uint32_t *)0xa410000c;
            for (unsigned i = 0; i < BHE_PHASES; ++i)
                if (sp->reference[i].drain != dpc ||
                    sp->reference[i].close[2] <= sp->reference[i].open[0])
                    bad |= BHE_BAD_STAMP;
            for (unsigned i = 0; i < BHE_ROWS; ++i) {
                const volatile struct bhe_tap *const t = &sp->row[i];
                if (t->tag != BHE_TAG ||
                    !(t->open[2] < t->entry && t->entry < t->first && t->first < t->second &&
                      t->second < t->terminal && t->terminal < t->drain && t->drain < t->close[2]))
                    bad |= BHE_BAD_STAMP;
            }
        }
        w->before = sp->before;
        w->after = sp->after;
        w->origin = sp->origin;
        w->aim[0] = sp->anchor[0];
        w->aim[1] = sp->anchor[1];
        for (unsigned i = 0; i < BHE_PHASES; ++i)
            if (!btf_pack_tap(&w->reference[i], &sp->reference[i], true))
                bad |= BHE_BAD_STAMP;
        for (unsigned i = 0; i < BHE_ROWS; ++i)
            if (!btf_pack_tap(&w->tap[i], &sp->row[i], false))
                bad |= BHE_BAD_STAMP;
    }
    return w->flags = bad;
}

extern const uint32_t bht_train[], bht_train_end[], bht_aim_image[], bht_aim_end[];

static void bhc_snapshot(volatile struct cch_state *s)
{
    const volatile uint32_t *const vi = (void *)0xa4400000;
    const volatile uint32_t *const ri = (void *)0xa4700000;
    s->select = ri[3];
    s->refresh = ri[4];
    s->control = vi[0];
    s->hsync = vi[7];
    s->vsync = vi[6];
    s->start = vi[9];
    s->sp = *SP_STATUS;
}

static void bhc_replay(volatile struct bhc_replay *p, unsigned profile)
{
    volatile uint32_t *const imem = (void *)CCH_WORK;
    volatile uint32_t *const saved = (void *)BTF_WORK;
    volatile struct blh_bank *const bank = (void *)(BTF_WORK + BHC_IMEM_BYTES);
    volatile struct cch_report *const train = (void *)CCH_TRACE;
    volatile uint32_t *const body = (void *)BHT_TRAIN;
    volatile uint32_t *const aim = (void *)BHT_AIM_CODE;
    unsigned bad = 0;

    /* Save the application IMEM, then use the original BHT1 stack ABI,
       runner, launch loop, both tap PCs and the original IMEM ledger. */
    for (unsigned i = 0; i < BHC_IMEM_BYTES / 4; ++i)
        saved[i] = imem[i];
    for (unsigned i = 0; i < (unsigned)(bht_train_end - bht_train); ++i)
        body[i] = bht_train[i];
    for (unsigned i = 0; i < (unsigned)(bht_aim_end - bht_aim_image); ++i)
        aim[i] = bht_aim_image[i];
    asm volatile ("sync" ::: "memory");
    train->magic = BHT_TRACE_MAGIC;
    train->profile = profile;
    train->flags = 0;
    train->count = 0;
    train->opcode = 0x80000000u;
    train->center = 0;
    bhc_snapshot(&train->before);
    btf_bank_cut(&p->bank[0], bank, &bad);
    train->begin = boot_budget_count();
    void (*const run)(volatile struct cch_report *, unsigned) = (void *)BHT_TRAIN;
    run(train, boot_pretrain_reverse(profile));
    train->end = boot_budget_count();
    btf_bank_cut(&p->bank[1], bank, &bad);
    bhc_snapshot(&train->after);
    train->flags |= bad;
    const volatile uint32_t *const source = (const void *)train;
    volatile uint32_t *const target = (void *)&p->train;
    for (unsigned i = 0; i < sizeof *train / 4; ++i)
        target[i] = source[i];
    for (unsigned i = 0; i < BHC_IMEM_BYTES / 4; ++i)
        imem[i] = saved[i];
    asm volatile ("sync" ::: "memory");
    for (unsigned i = 0; i < BHC_IMEM_BYTES / 4; ++i)
        if (imem[i] != saved[i])
            p->train.flags |= BHE_BAD_CODE;
}

extern const uint32_t brt_sample[], brt_sample_end[], brt_bank[], brt_alloc[], brt_load[];

static void brt_warm(void)
{
    for (unsigned i = 0; i < (brt_sample_end - brt_sample) * 4u; i += 32)
        asm volatile ("cache 0x10,0(%0)\ncache 0x14,0(%0)" :: "r"(BRT_CODE + i) : "memory");
    asm volatile ("sync" ::: "memory");
}

static void brt_launch_capture(unsigned profile)
{
    volatile struct brt_launch *const w = (void *)BRT_LAUNCH;
    volatile uint32_t *const code = (void *)(BRT_CODE | 0x20000000u);
    const volatile struct accu_ipl3_divider *const divider = (void *)ACCU_IPL3_REFRESH_ADDRESS;
    const volatile uint32_t *const beam = (void *)0xa4400010u;
    for (unsigned i = 0; i < (unsigned)(brt_sample_end - brt_sample); ++i)
        code[i] = brt_sample[i];
    asm volatile ("sync" ::: "memory");
    brt_warm();
    w->target = BRT_LAUNCH_AGE + ((profile & BRT_KEEP_COUNT) ? divider->reset[2] : 0);
    w->ready = boot_budget_count();
    w->goal = (int32_t)(w->target - w->ready) > 256 ? w->target : w->ready + 256;
    w->vi = *beam;
    unsigned (*const bank)(volatile struct brt_bank_cut *, uint32_t) =
        (void *)(BRT_CODE + (brt_bank - brt_sample) * 4);
    w->flags = bank(&w->initial, w->goal) ? 0 : BHE_BAD_ANCHOR;

    void (*const alloc)(volatile struct brt_alloc *, uint32_t, uintptr_t) =
        (void *)(BRT_CODE + (brt_alloc - brt_sample) * 4);
    const unsigned load = brt_load - brt_sample;
    for (unsigned i = 0; i < 2; ++i) {
        const bool active = i ^ !!(profile & BRT_WORK_BEFORE);
        volatile struct brt_alloc *const a = &w->alloc[active];
        code[load] = active ? brt_sample[load] : 0;
        volatile uint32_t *const data = (void *)(BRT_DATA | 0x20000000u);
        for (unsigned j = 0; j < 8; ++j) {
            data[4 * j] = 0x19 + j;
            asm volatile ("cache 0x11,0(%0)" :: "r"(BRT_DATA + 16 * j) : "memory");
        }
        asm volatile ("sync" ::: "memory");
        brt_warm();
        a->vi = *beam;
        /* A separate visit keeps the preceding BANK reads outside the
           allocation window. The request age is set without the fit. */
        a->goal = w->goal + (5 + i) * ACCU_IPL3_DIVIDER_NOMINAL;
        alloc(a, a->goal, BRT_DATA);
    }
}

static void btf_capture(unsigned profile, unsigned stage)
{
    volatile struct btf_report *const p = (void *)BTF_SAVED;
    if (!stage) {
        /* The pre-enable packet has just been preserved from IMEM. */
        p->start = boot_budget_count();
        p->magic = BTF_MAGIC;
        p->profile = profile;
        p->count = 0;
        p->flags = 0;
        p->end = 0;
        const volatile struct accu_ipl3_divider *const divider = (void *)ACCU_IPL3_REFRESH_ADDRESS;
        p->first = divider->first;
        p->runner = BHE_CODE;
        p->pc = BHE_IMEM;
        bhe_snapshot(&p->before);
    }
    const bool calibration = boot_train_calibration_profile(profile);
    if (calibration && stage) {
        /* Stage 2 clears the boot SI latch on its normal path. Bracket
           the replay and both reference windows in the same stage. */
        p->start = boot_budget_count();
        bhe_snapshot(&p->before);
    }
    if (p->magic != BTF_MAGIC || p->profile != profile || !bhe_idle(&p->before)) {
        p->flags |= BHE_BAD_CONTEXT;
        return;
    }
    if (calibration && !stage)
        return;
    if (stage && boot_reset_transfer_profile(profile))
        brt_launch_capture(profile);
    volatile uint32_t *const bank = (void *)(ACCU_IPL3_PRECLEAR_CODE | 0x20000000u);
    for (unsigned i = 0; i < (unsigned)(blh_bank_end - blh_bank_image); ++i)
        bank[i] = blh_bank_image[i];
    bhe_install();
    /* Cover the bootstrap cuts immediately. The later goals are
       elapsed Count since the first retained IPL3 stamp, not a guessed
       oscillator epoch or a fit to the clock drift. */
    const bool train = boot_pretrain_profile(profile);
    const bool reverse = profile == BTF_REVERSE || boot_pretrain_reverse(profile);
    static const uint32_t delay[] = {0, 0, 28125000, 46875000, 93750000, 187500000, 328125000, 468750000};
    for (unsigned i = calibration ? 0 : stage; i < (stage ? (train ? 2 : BTF_WINDOWS) : 1); ++i) {
        if (calibration && i == 1) {
            p->flags |= bhe_restore();
            volatile struct bhc_replay *const replay = (void *)(BTF_SAVED + BHC_OFFSET);
            bhc_replay(replay, profile);
            p->flags |= replay->train.flags;
            bhe_install();
        }
        const uint32_t goal = delay[i] ? p->first + delay[i] : boot_budget_count();
        p->flags |= btf_window_capture(&p->window[i], goal, reverse, !train);
        ++p->count;
    }
    p->flags |= bhe_restore();
    if (stage) {
        bhe_snapshot(&p->after);
        if (!bhe_idle(&p->after) || (calibration && !bhe_same_context(&p->before, &p->after)))
            p->flags |= BHE_BAD_CONTEXT;
        for (unsigned i = 0; i < 14; ++i)
            if (i != 4 && p->before.vi[i] != p->after.vi[i])
                p->flags |= BHE_BAD_CONTEXT;
        p->end = boot_budget_count();
    }
}
