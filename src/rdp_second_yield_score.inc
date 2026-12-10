_Static_assert(OLD_WORDS * 4 == 3456 && NEXT_WORDS * 4 == 3464,
               "Qualified second-yield command lengths");
#ifdef ACCU64_VI_ORIGIN
_Static_assert(ARENA_BASE == 0x448000 &&
               offsetof(struct yield_arena, upper) == 0x1000 &&
               offsetof(struct yield_arena, scan) == 0x25800,
               "Qualified VI-origin command and scanout placement");
#endif

static bool scored_bracket(struct bracket b)
{
    return b.lo && b.lo <= b.hi;
}

#ifndef ACCU64_EVENT_SCHEDULER
static bool check_sp_schedule(const struct trial *r, bool two_yields)
{
    const unsigned *const deadlines = publication_arm(r->arm) ? publish_due :
                                      drain_arm(r->arm) ? drain_due : due;
    for (unsigned i = 0; i < CUTS; ++i) {
        const struct bracket count = r->cut[i].count;
        if (i == RELEASE3 && !two_yields) {
            if (count.lo || count.hi || r->cut[i].seen.count.lo < deadlines[i])
                return false;
        } else if (count.lo < deadlines[i] || count.hi < count.lo ||
                   count.hi > deadlines[i] + CUT_SLOP) {
            return false;
        }
    }
    const unsigned triggers[] = {REQUEST1, AUDIO1, REQUEST2, AUDIO2, two_yields ? RELEASE3 : RELEASE2};
    const uint32_t pcs[] = {report.yield_pc[0], report.audio_pc, report.yield_pc[1],
                            report.audio_pc, report.final_pc};
    const uint32_t signals[] = {SP_STATUS_SIG1, 0, SP_STATUS_SIG1, 0, SP_STATUS_SIG2};
    const uint32_t halted = SP_STATUS_HALTED | SP_STATUS_BROKE | SP_STATUS_INTERRUPT_ON_BREAK;
    const uint32_t mask = halted | SP_STATUS_DMA_BUSY | SP_STATUS_DMA_FULL | SP_STATUS_SIG1 | SP_STATUS_SIG2;
    for (unsigned i = YIELD1; i <= FINAL_SP; ++i) {
        if ((i == YIELD2 && !two_yields) || (i == AUDIO_END1 && sham_arm(r->arm)))
            continue;
        const struct interrupt *const irq = &r->irq[i];
        if (!scored_bracket(irq->raw) || irq->raw.hi < r->cut[triggers[i]].count.lo ||
            irq->pc != pcs[i] || (irq->seen.sp & mask) != (halted | signals[i]) ||
            !(irq->seen.mi_after & MI_SP) || (irq->after_ack & MI_SP) ||
            !scored_bracket(irq->ack) || irq->ack.lo < irq->seen.count.hi)
            return false;
    }
    const unsigned irqs[] = {YIELD1, AUDIO_END1, two_yields ? YIELD2 : FINAL_SP, AUDIO_END2};
    const unsigned next[] = {AUDIO1, RELEASE2, AUDIO2, RELEASE3};
    for (unsigned i = 0; i < sizeof next / sizeof *next; ++i) {
        const struct event *const cut = &r->cut[next[i]];
        if (r->irq[irqs[i]].ack.hi > (cut->count.hi ? cut->count.lo : cut->seen.count.lo))
            return false;
    }
    return !sham_arm(r->arm) ||
           (!r->irq[AUDIO_END1].raw.lo && !r->irq[AUDIO_END1].raw.hi &&
            (r->cut[AUDIO1].seen.sp & 0xdu) == SP_STATUS_HALTED);
}

#endif

static bool check_held_offer(const struct trial *r)
{
    const struct state *const first = &r->irq[YIELD1].seen;
    const struct state *const resume = &r->cut[RELEASE2].before;
    const struct state *const snapshots[] = {first, resume};
    if (!resume->count.hi || !first->count.hi || resume->count.lo <= first->count.hi ||
        resume->current < first->current || (resume->sp & 0xdu) != SP_STATUS_HALTED ||
        ((resume->mi_before | resume->mi_after) & MI_SP))
        return false;
    for (unsigned i = 0; i < sizeof snapshots / sizeof *snapshots; ++i) {
        const struct state *const s = snapshots[i];
        if (s->start != report.upper || s->end != r->want[0] ||
            s->current < report.upper || s->current > r->want[0] ||
            (s->current & 7u) || (s->status & (PENDING | FREEZE)) ||
            ((s->mi_before | s->mi_after) & MI_DP) ||
            s->offered[0] != r->want[0] || s->offered[1] || s->offered[2] || s->offered[3])
            return false;
    }
    const bool nop = r->arm == NOP_AUDIO || r->arm == NOP_SHAM;
    return !nop || (first->old_z == Z_CLEAR && resume->old_z == Z_CLEAR);
}

static bool check_offer_ledger(const struct trial *r)
{
    const bool linear = linear_arm(r->arm);
    const uint32_t successor = linear ? report.upper + report.old_bytes : report.lower;
    const uint32_t expected[OFFERS] = {
        report.upper + (drain_arm(r->arm) ? DRAIN_PREFIX * GROUP_WORDS * 4 : report.old_bytes / 2),
        report.upper + old_words(r->arm) * 4,
        successor + report.old_bytes / 2,
        successor + report.next_bytes,
    };
    if (r->successor != successor || r->final.starts[0] != report.upper ||
        r->final.starts[1] != (linear ? 0 : report.lower))
        return false;
    for (unsigned i = 0; i < OFFERS; ++i) {
        const struct event *const offered = &r->offer[i], *const accepted = &r->accepted[i];
        if (r->want[i] != expected[i] || r->final.offered[i] != expected[i] ||
            !scored_bracket(offered->count) || offered->seen.offered[i] != expected[i])
            return false;
        if (accepted->count.hi &&
            (accepted->seen.end != expected[i] || (accepted->seen.status & PENDING)))
            return false;
    }
    return !drain_arm(r->arm) || check_held_offer(r);
}

static bool check_dp_completion(const struct trial *r)
{
    const struct interrupt *const irq = &r->irq[DP_EDGE];
    const struct state *const final = &r->final;
    return scored_bracket(irq->raw) && scored_bracket(irq->ack) &&
           (irq->seen.mi_after & MI_DP) && !(irq->after_ack & MI_DP) &&
           final->start == (linear_arm(r->arm) ? report.upper : report.lower) &&
           final->end == r->want[3] && final->current == r->want[3] &&
           !(final->status & (BUSY | 3)) && !(final->mi_after & (MI_DP | MI_SP)) &&
           r->milestone[SUCCESSOR].count.hi && r->milestone[TERMINAL].count.hi;
}

#ifndef ACCU64_EVENT_SCHEDULER
static bool check_yield_layout(const struct trial *r)
{
#ifdef ACCU64_VI_ORIGIN
    const bool scan_high = publication_arm(r->arm) &&
                           (((r->arm - ORIGINAL_ARMS) / PUBLICATION_MODES) & 1u);
    const uint32_t expected_origin = report.scan + (scan_high ? 0x200000u : 0);
    const uint32_t beam_span = r->beam.hi - r->beam.lo;
    if (r->beam.hi != r->epoch || !beam_span || beam_span >= 1024 ||
        r->origin_before != expected_origin || r->origin_after != expected_origin)
        return false;
#endif
    if (!publication_arm(r->arm))
        return true;
    const unsigned mode = (r->arm - ORIGINAL_ARMS) % PUBLICATION_MODES;
    return r->color == BANK_BASE + 2 * GUARDS + ((mode & 1) ? 0x200000u : 0) &&
           r->depth == BANK_BASE + offsetof(struct surfaces_bank, depth) + 2 * GUARDS +
                       ((mode & 2) ? 0x200000u : 0) &&
           r->h_start == ((mode & 4) ? H_VISIBLE : 0) && r->z_write == !(mode & 8);
}

#endif

static uint32_t score_yield_surfaces(const struct trial *r)
{
    const bool textured = textured_arm(r->arm), drain = drain_arm(r->arm);
    const bool z_write = !publication_arm(r->arm) || !((r->arm - ORIGINAL_ARMS) & 8);
#ifdef ACCU64_EVENT_SCHEDULER
    const uint32_t upper = nop_prefix(r->arm) ? 0x9be4a0e5u : 0xb588ab05u;
#else
    const uint32_t upper = textured ? 0x424f4385u : !drain ? 0xa088ab05u :
                           r->arm == NOP_AUDIO || r->arm == NOP_SHAM ? 0x5deebfe5u : 0x924f4385u;
#endif
    uint32_t errors = 0;
    if (r->guard_errors || r->upper_hash != upper ||
        r->lower_hash != (textured ? 0xf3a7fd8du : 0x89a7fd8du) ||
        r->color_hash != (textured ? 0x5ce14b15u : 0x6a08d715u) ||
        r->depth_hash != (!z_write ? 0xf2fe5bd5u : drain ? 0x6b6b46b5u : 0xf162b2b5u) ||
        r->old_pixel != (textured ? 0xb801u : 0xf001u) ||
        r->next_pixel != (textured ? 0x053fu : 0x067fu) ||
        r->old_z != (!z_write ? Z_CLEAR : drain ? 0x1500u : 0x2a00u) ||
        r->next_z != (z_write ? 0x2a00u : Z_CLEAR))
        errors |= BAD_RENDER;
#ifdef ACCU64_TEXTURED_PLACEMENT
    if (r->texture_hash != 0xef692c3du)
        errors |= BAD_RENDER;
#endif
    if (!publication_arm(r->arm))
        return errors;
    for (unsigned i = 0; i < sizeof depth_offsets / sizeof *depth_offsets; ++i) {
        const struct depth_sample *const s = &r->depth_samples[i];
        const unsigned offset = textured && i == 0 ? 640 : depth_offsets[i];
        if (!scored_bracket(s->count) || s->target != report.upper + offset ||
            s->end != r->want[0] || s->current_before < s->target ||
            s->current_after < s->current_before || ((s->mi_before | s->mi_after) & MI_DP) ||
            s->guard != GUARD)
            errors |= BAD_DP;
        if (!z_write && (s->early != Z_CLEAR || s->original != Z_CLEAR || s->late != Z_CLEAR))
            errors |= BAD_RENDER;
    }
    return errors;
}

#ifdef ACCU64_EVENT_SCHEDULER
#include "rdp_second_yield_events_score.inc"
#else
/* Score the stored witnesses after the last timed visit. */
__attribute__((cold, noinline)) static void check_second_yield_report(void)
{
    if (report.completed != VISITS * ARMS || report.old_bytes != OLD_WORDS * 4 ||
        report.next_bytes != NEXT_WORDS * 4 || report.lower >= report.upper ||
        ((report.lower | report.upper | report.scan) & 2047u)) {
        report.setup |= BAD_SETUP;
        return;
    }
    for (unsigned i = 0; i < report.completed; ++i) {
        const unsigned visit = i / ARMS, seq = i % ARMS, logical_arm = visit ? ARMS - 1 - seq : seq;
#ifdef ACCU64_TEXTURED_Z_MODE
        struct z_mode_trial *const mode = &report.rows[i];
        struct trial *const r = &mode->trace;
        const unsigned arm = z_mode_arm(logical_arm);
        if (mode->modes_lo != z_mode_words[logical_arm / PUBLICATION_MODES])
            r->errors |= BAD_SETUP;
        if (mode->color.guard != GUARD)
            r->errors |= BAD_RENDER;
#else
        struct trial *const r = &report.rows[i];
        const unsigned arm = logical_arm;
#endif
        const bool two_yields = r->irq[YIELD2].raw.hi != 0;
        if (r->visit != visit || r->sequence != seq || r->arm != arm ||
            (r->previous_line & 0x3fe) != LINE - 2 || (r->new_line & 0x3fe) != LINE ||
            !check_yield_layout(r))
            r->errors |= BAD_SETUP;
        if (!check_sp_schedule(r, two_yields))
            r->errors |= BAD_SP;
        if (!check_offer_ledger(r))
            r->errors |= BAD_OFFERS;
        if (!check_dp_completion(r))
            r->errors |= BAD_DP;
#ifdef ACCU64_TEXTURED_Z_MODE
        const struct state *const third = &r->cut[RELEASE3].before;
        const struct state *const promoted = &r->milestone[SUCCESSOR].seen;
        if (!two_yields || third->current < report.upper || third->current >= r->want[1] ||
            third->start != report.lower || third->end != r->want[2] ||
            (third->status & PENDING) != PENDING || (promoted->status & PENDING) ||
            ((third->mi_before | third->mi_after | promoted->mi_before | promoted->mi_after) & MI_DP))
            r->errors |= BAD_OFFERS;
#endif
        r->errors |= score_yield_surfaces(r);
        report.setup |= r->errors;
    }
}
#endif
