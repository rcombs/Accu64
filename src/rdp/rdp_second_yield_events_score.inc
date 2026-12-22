static bool edge_valid(const struct interrupt *edge, unsigned bit)
{
    return scored_bracket(edge->raw) && scored_bracket(edge->ack) &&
           edge->raw.hi <= edge->ack.lo &&
           ((edge->seen.mi_before | edge->seen.mi_after) & bit) && !(edge->after_ack & bit);
}

static bool check_event_sp(const struct trial *r, bool second_yield)
{
    const unsigned triggers[] = {REQUEST1, AUDIO1, REQUEST2, AUDIO2, second_yield ? RELEASE3 : RELEASE2};
    const unsigned pc_expected[] = {report.yield_pc[0], report.audio_pc, report.yield_pc[1],
                                    report.audio_pc, report.final_pc};
    const unsigned signal[] = {SP_STATUS_SIG1, 0, SP_STATUS_SIG1, 0, SP_STATUS_SIG2};
    const unsigned halted = SP_STATUS_HALTED | SP_STATUS_BROKE | SP_STATUS_INTERRUPT_ON_BREAK;
    const unsigned mask = halted | SP_STATUS_DMA_BUSY | SP_STATUS_DMA_FULL | SP_STATUS_SIG1 | SP_STATUS_SIG2;
    for (unsigned i = YIELD1; i <= FINAL_SP; ++i) {
        const struct interrupt *const edge = &r->irq[i];
        if (i == YIELD2 && !second_yield) {
            if (edge->raw.hi || r->cut[REQUEST2].count.hi || r->cut[RELEASE3].count.hi)
                return false;
            continue;
        }
        const struct bracket start = r->cut[triggers[i]].count;
        if (!scored_bracket(start) || !edge_valid(edge, MI_SP) || edge->raw.hi < start.lo ||
            edge->pc != pc_expected[i] || (edge->seen.sp & mask) != (halted | signal[i]))
            return false;
    }
    return r->irq[YIELD1].ack.hi <= r->cut[AUDIO1].count.lo &&
           r->irq[AUDIO_END1].ack.hi <= r->cut[RELEASE2].count.lo &&
           r->irq[second_yield ? YIELD2 : FINAL_SP].ack.hi <= r->cut[AUDIO2].count.lo &&
           (!second_yield || r->irq[AUDIO_END2].ack.hi <= r->cut[RELEASE3].count.lo);
}

static bool check_event_slots(const struct trial *r, const struct scheduler_trace *trace, bool second_yield)
{
    for (unsigned i = 0; i < 2; ++i) {
        const struct interrupt *const slot = &trace->vi_slot[i];
        const unsigned beam = slot->seen.beam & 0x3fe;
        if (!edge_valid(slot, MI_VI) || beam + 2 < slot_lines[i] || beam > slot_lines[i] + 2)
            return false;
    }
    const struct interrupt *const vi1 = &trace->vi_slot[0], *const vi2 = &trace->vi_slot[1];
    const struct interrupt *const dp = &trace->prefix_dp;
    const struct bracket selected = trace->eligible.count;
    if (!edge_valid(dp, MI_DP) || !scored_bracket(selected) ||
        !scored_bracket(r->cut[RELEASE1].count) || vi1->raw.hi <= r->cut[RELEASE1].count.lo ||
        vi1->ack.hi > r->cut[REQUEST1].count.lo || vi2->ack.hi > selected.lo ||
        (dp_gate(r->arm) && dp->ack.hi > selected.lo) ||
        dp->ack.hi >= r->irq[DP_EDGE].raw.hi)
        return false;
    if (nop_prefix(r->arm) ? dp->raw.hi >= vi2->raw.lo : dp->raw.lo <= vi2->raw.hi)
        return false;
    if (trace->prefix_restart.hi) {
        if (!scored_bracket(trace->prefix_restart) || trace->prefix_restart.lo < dp->ack.hi ||
            trace->restart_current < r->want[0] || trace->restart_current >= trace->restarted_end ||
            trace->restarted_end > r->want[3] || trace->restart_current % 8 || trace->restarted_end % 8)
            return false;
    } else if (trace->restart_current || trace->restarted_end) {
        return false;
    }
    if (second_yield)
        return !(trace->eligible.sp & SP_STATUS_HALTED) &&
               selected.hi <= r->cut[REQUEST2].count.lo;
    return (trace->eligible.sp & SP_STATUS_HALTED) &&
           r->irq[FINAL_SP].ack.hi <= selected.lo && selected.hi <= r->cut[AUDIO2].count.lo;
}

__attribute__((cold, noinline)) static void check_second_yield_report(void)
{
    if (report.completed != VISITS * ARMS) {
        report.setup |= BAD_SETUP;
        return;
    }
    for (unsigned i = 0; i < report.completed; ++i) {
        struct scheduler_trial *const row = &report.rows[i];
        struct trial *const r = &row->trace;
        const bool second_yield = !short_producer(r->arm) && (!dp_gate(r->arm) || nop_prefix(r->arm));
        const unsigned visit = i / ARMS, sequence = i % ARMS;
        if (r->visit != visit || r->sequence != sequence || r->arm != (visit ? ARMS - 1 - sequence : sequence) ||
            (r->previous_line & 0x3fe) != LINE - 2 || (r->new_line & 0x3fe) != LINE ||
            r->h_start != H_VISIBLE || (r->final.mi_after & MI_VI))
            r->errors |= BAD_SETUP;
        if (!check_event_sp(r, second_yield))
            r->errors |= BAD_SP;
        if (!check_event_slots(r, &row->scheduler, second_yield))
            r->errors |= BAD_TIME | BAD_SETUP;
        if (!check_offer_ledger(r))
            r->errors |= BAD_OFFERS;
        if (!check_dp_completion(r))
            r->errors |= BAD_DP;
        r->errors |= score_yield_surfaces(r);
        report.setup |= r->errors;
    }
}
