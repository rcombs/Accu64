/* Keep the original SCE1 prefix and vary only the issued instructions.
   VR4300 User's Manual §§6.3.3–4 and ch. 19 describe Count's half-rate
   clock, Compare, and the general MTC0/MFC0 exclusion interval. */
enum {
    SCE_LINE_BODY = SCR_BODY + 28,
    SCE_BANK_BODY = 0x8020a800,
    SCE_PUBLICATION_SLOT = 11,
    SCE_COPY_SLOT = SCR_MAX_GAP + 6,
    ACCU_sce_sweep_bank_OFFSET = SCE_BANK_BODY - ACCU_SCRATCH_BASE,
    ACCU_sce_sweep_bank_BYTES = SCR_PRIME - SCR_BODY + sizeof(uint32_t),
};
ACCU_SCRATCH_CHECK(sce_sweep_bank, ACCU_sce_sweep_bank_BYTES, 32);
ACCU_SCRATCH_BEFORE(sce_live, sce_sweep_bank);
_Static_assert((SCE_LINE_BODY & 31) == 28 &&
               SCE_LINE_BODY + SCR_BODY_BYTES <= SCR_PRIME &&
               ((SCE_BANK_BODY ^ SCR_BODY) & 0x100000) &&
               !((SCE_BANK_BODY ^ SCR_BODY) & 0x7ff),
               "SCE1 two uncached placements and cached alias");

static const uint8_t sce_sweep_gaps[SCE_SWEEP_GAPS][2] = {
    {0, 0}, {1, 0}, {2, 0}, {4, 0}, {1, 1}, {1, 2}, {1, 4},
};
_Static_assert(SCE_PUBLICATION_SLOT > 2 + 1 + 4 && SCE_COPY_SLOT > SCE_PUBLICATION_SLOT,
               "Keep the fixed publication tap clear of the tested consumer");

static void sce_sweep_coordinates(struct sce_sweep_row *r, unsigned ordinal, unsigned target)
{
    struct sce_row *const row = &r->witness;
    struct scr_row *const w = &row->scr;
    w->visit = ordinal / (SCE_SWEEP_ROWS / SCE_PADS);
    w->target = target;
    w->mode = ordinal % SCE_OPERATIONS;
    ordinal /= SCE_OPERATIONS;
    row->consumer = ordinal % SCT_CONSUMERS;
    ordinal /= SCT_CONSUMERS;
    w->phase = ordinal % SCR_PHASES;
    ordinal /= SCR_PHASES;
    r->destination = (ordinal % SCE_SWEEP_DESTS) ? 6 : 2;
    ordinal /= SCE_SWEEP_DESTS;
    w->gap = sce_sweep_gaps[ordinal][0];
    r->after_read = sce_sweep_gaps[ordinal][1];
}

static void sce_sweep_check_consumer(struct sce_row *row)
{
    struct scr_row *const w = &row->scr;
    const struct scr_sample *const s = &w->s;
    const unsigned consumer = row->consumer;
    const uint32_t stored = consumer == SCT_INDEPENDENT ? SCR_PRIME_WORD : SCR_SENTINEL;
    if (s->marker != SCR_TAG || s->late != s->gpr ||
        (consumer == SCT_DEPENDENT ? s->early == SCR_SENTINEL : s->early != stored))
        w->flags |= SCR_BAD_WORD;
}

static void sce_sweep_measure(struct sce_sweep_row *r, uintptr_t target, uintptr_t primer)
{
    struct sce_row *const row = &r->witness;
    struct scr_row *const w = &row->scr;
    const unsigned dest = r->destination;
    const unsigned consumer = row->consumer;
    const uint32_t copy = scr_body_ops[2 + SCT_COPY];
    uint32_t code[SCR_BODY_BYTES / sizeof(uint32_t)];
    memcpy(code, scr_body, sizeof code);
    code[0] = w->mode == SCE_COUNT ? scr_body_ops[0] :
              w->mode == SCE_COMPARE ? ccr_ops[CCR_COMPARE_OP] : 0;
    code[1 + w->gap] = (scr_body_ops[1] & ~(31u << 16)) | (dest << 16);
    uint32_t use = scr_body_ops[2 + consumer];
    if (consumer == SCT_DEPENDENT)
        use = (use & ~(31u << 16)) | (dest << 16);
    if (consumer == SCT_COPY)
        use = (use & ~(31u << 21)) | (dest << 21);
    code[2 + w->gap + r->after_read] = use;
    code[SCE_PUBLICATION_SLOT] = ccr_ops[CCR_LATE];
    if (dest != 2)
        code[SCE_COPY_SLOT] = (copy & ~((31u << 21) | (31u << 11))) | (dest << 21) | (2u << 11);
    accu_install_code((void *)(target & ~0x20000000u), code, sizeof code);
    *(volatile uint32_t *)primer = SCR_PRIME_WORD;
    scr_ledger[-1] = SCR_GUARD;
    scr_ledger[0] = SCR_SENTINEL;
    scr_ledger[1] = ~SCR_GUARD;
    __asm__ volatile("sync" ::: "memory");

    sce_observe(row, target);
    if (!w->s.done)
        return;
    r->publication = SCE_LIVE.repeat_late;
    sce_sweep_check_consumer(row);
    sce_check_image(w, target, code);
}

struct sce_sweep_timing {
    int duration, epoch, forwarded, held, publication;
};

static struct sce_sweep_timing sce_sweep_expected(const struct sce_sweep_row *r)
{
    const struct sce_row *const row = &r->witness;
    const struct scr_row *const w = &row->scr;
    const int gap = w->gap;
    const int half = w->phase & 1;
    const bool reset = w->mode == SCE_COUNT;
    const bool write = w->mode != SCE_NOP;
    const bool adjacent = !r->after_read && (row->consumer == SCT_DEPENDENT || row->consumer == SCT_COPY);
    struct sce_sweep_timing want;
    int remaining;
    if (w->target == SCR_WARM) {
        want.duration = 23 + adjacent + write;
        want.epoch = 7 + (!gap && adjacent);
        if (reset) {
            want.forwarded = (gap ? gap - 1 : 0) / 2;
            want.held = ((gap ? gap - 1 : 0) + adjacent) / 2;
        } else {
            const int first = 5 + gap + write;
            want.forwarded = (first + half) / 2;
            want.held = (first + adjacent + half) / 2;
        }
        remaining = 8;
    } else {
        const int bias = w->phase % 3;
        want.duration = (row->consumer < SCT_COPY ? 642 : 636) - bias;
        /* Uncached slots are 33 CPU clocks in this quiet window.
           The control write and immediate dependent use each add
           three clocks at the longer write-to-read gaps. At the
           two short gaps they have one shared elapsed cost. */
        want.duration += 3 * ((write && adjacent && gap >= 2) - (!write && !adjacent));
        want.epoch = 138 - bias + (!gap && adjacent);
        if (reset) {
            want.forwarded = ((gap ? gap - 1 : 0) * 33 + 1) / 2;
            want.held = gap * 33 / 2 + (adjacent && gap >= 2);
        } else {
            int first = 103 + 33 * gap - bias;
            int hold = 32 + 2 * adjacent;
            if (w->mode == SCE_COMPARE) {
                first += gap < 2 ? gap + 1 : 3;
                if (gap < 2)
                    hold += !adjacent - (adjacent && gap == 1);
            }
            want.forwarded = (first + half) / 2;
            want.held = (first + hold + half) / 2;
        }
        remaining = 168;
    }
    if (!adjacent)
        want.forwarded = want.held;
    /* The publication MFC0 is far from both consumers and its return.
       Its aperture precedes the closing Count triplet by five
       uncached fetch slots plus three clocks, or eight cached clocks. */
    want.publication = (want.duration - remaining - (reset ? want.epoch : -half)) / 2;
    return want;
}

static void sce_sweep_score(struct accu_result *result, const struct sce_sweep_row *r)
{
    const struct sce_row *const row = &r->witness;
    const struct scr_sample *const s = &row->scr.s;
    const struct sce_sweep_timing want = sce_sweep_expected(r);
    const bool reset = row->scr.mode == SCE_COUNT;
    const uint32_t base = reset ? s->seed : s->open[2];
    sce_exact_clocks(result, row->elapsed, want.duration);
    if (reset)
        sce_exact_clocks(result, row->epoch_at, want.epoch);
    else
        sce_exact_clocks(result, sce_close(row), want.duration);
    if (row->consumer == SCT_DEPENDENT || row->consumer == SCT_COPY) {
        const uint32_t early = row->consumer == SCT_DEPENDENT ? s->early : row->copy;
        sce_exact_clocks(result, sce_cpu_clocks(early - base, 0), 2 * want.forwarded);
    }
    sce_exact_clocks(result, sce_cpu_clocks(s->gpr - base, 0), 2 * want.held);
    sce_exact_clocks(result, sce_cpu_clocks(r->publication - base, 0), 2 * want.publication);
}
