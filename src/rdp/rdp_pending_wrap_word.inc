/* The original RPW1 header, traces and warmup precede these word witnesses. */
extern const uint32_t accu_rdp_pending_wrap_word[], accu_rdp_pending_wrap_word_end[];

static unsigned word_index(unsigned target)
{
    return (target ? SECOND_MARK : FIRST_MARK) + MARK_OPERAND;
}

static unsigned marker_pixel(unsigned target)
{
    return GUARDS + WORD_Y * WIDTH + WORD_X + target * WORD_X_STEP;
}

WORD_CODE static bool prepare_word_scope(void)
{
    /* Insert legal scissor edits and isolated shaded/Z markers in NOPs
       after the first old triangle. Restore the normal scissor after each. */
    for (unsigned target = 0; target < WORD_TARGETS; ++target) {
        uint32_t *const marker = arena.upper + word_index(target) - MARK_OPERAND;
        marker[0] = 0xe7000000;
        marker[2] = 0xed000000;
        marker[MARK_OPERAND] = SCISSOR_FULL;
        draw(marker + 4, WORD_X + target * WORD_X_STEP, WORD_Y, WORD_W, WORD_H, target != 0, 0);
        marker[32] = 0xe7000000;
        marker[34] = 0xed000000;
        marker[35] = SCISSOR_FULL;
        data_cache_hit_writeback(marker, MARK_WORDS * sizeof *marker);
    }
    report.cleared_old = hash(arena.upper, OLD_WORDS);
    const size_t bytes = 4 * (accu_rdp_pending_wrap_word_end - accu_rdp_pending_wrap_word);
    if (bytes > ACCU_pending_wrap_word_code_BYTES)
        return false;
    accu_install_code(ACCU_SCRATCH(pending_wrap_word_code), accu_rdp_pending_wrap_word, bytes);
    return true;
}

WORD_CODE static void word_before_thaw(struct word_witness *word, uint32_t epoch)
{
    if (word->address) {
        void (*const write_word)(uint32_t, volatile uint32_t *, uint32_t, struct word_witness *) =
            (void *)ACCU_SCRATCH(pending_wrap_word_code);
        write_word(epoch, VirtualUncachedAddr(word->address), word->offered, word);
    } else {
        /* A separate no-write visit checks whether anything painted while
           the old command frontier was held. Edit visits make no such reads. */
        volatile const uint16_t *const color = UncachedAddr(arena.color);
        wait(epoch, RPW_EDIT_DEADLINE);
        const uint32_t lo = TICKS_READ() - epoch;
        const uint16_t early = color[marker_pixel(0)], late = color[marker_pixel(1)];
        const uint32_t hi = TICKS_READ() - epoch;
        word->held_read = (struct bracket){lo, hi};
        word->held_colors[0] = early;
        word->held_colors[1] = late;
    }
}

WORD_CODE static uint32_t changed_hash(unsigned index)
{
    uint32_t result = 2166136261u;
    for (unsigned i = 0; i < OLD_WORDS; ++i)
        result = (result ^ (i == index ? SCISSOR_SHORT : arena.upper[i])) * 16777619u;
    return result;
}

WORD_CODE static unsigned check_word(const struct word_witness *word, const struct trial *r, unsigned arm)
{
    unsigned failed = 0;
    const struct state *before = &r->state[POST_END], *after = &r->state[CUT];
    if (before->current != report.old_start + HELD_PREFETCH ||
        before->current != after->current || before->end != after->end ||
        ((before->status ^ after->status) & ~8u) || (before->mi & (MI_SP | MI_DP)))
        failed |= WORD_BAD_HOLD;

    if (arm == WORD_PARKED) {
        if (word->held_colors[0] != GREY || word->held_colors[1] != GREY ||
            word->held_read.lo < RPW_EDIT_DEADLINE || word->held_read.hi < word->held_read.lo ||
            word->held_read.hi >= after->count.lo)
            failed |= WORD_BAD_HOLD;
    } else {
        const unsigned index = word_index(arm >= WORD_LATE_SHAM);
        const uint32_t address = report.old_start + index * sizeof(uint32_t);
        if (word->address != address || (word->address + 4 <= after->current) != (arm <= WORD_EARLY_EDIT) ||
            word->issue.lo < RPW_EDIT_DEADLINE || word->issue.lo > RPW_EDIT_DEADLINE + 24 ||
            word->issue.hi < word->issue.lo ||
            word->ordered < word->issue.hi || word->ordered >= after->count.lo)
            failed |= WORD_BAD_EDIT;
    }

    if (word->backing_hash != word->expected_hash ||
        word->backing[0] != (arm == WORD_EARLY_EDIT ? SCISSOR_SHORT : SCISSOR_FULL) ||
        word->backing[1] != (arm == WORD_LATE_EDIT ? SCISSOR_SHORT : SCISSOR_FULL))
        failed |= WORD_BAD_BACKING;
    if (word->z[0] >= FAR || (arm == WORD_LATE_EDIT ? word->z[1] != FAR : word->z[1] >= FAR))
        failed |= WORD_BAD_DEPTH;
    return failed;
}

WORD_CODE static void word_trials(struct trial *work)
{
    const uint32_t edited_hash[WORD_TARGETS] = {changed_hash(word_index(0)), changed_hash(word_index(1))};
    volatile uint32_t *const backing = UncachedAddr(arena.upper);
    volatile const uint16_t *const color = UncachedAddr(arena.color), *const depth = UncachedAddr(arena.depth);
    for (unsigned i = 0; i < VISITS * WORD_ARMS; ++i) {
        const bool reverse = i >= VISITS * WORD_ARMS / 2;
        const unsigned key = reverse ? VISITS * WORD_ARMS - i - 1 : i;
        const unsigned group = reverse * 2 + key / WORD_ARMS;
        const unsigned arm = key % WORD_ARMS;
        const unsigned mode = group % 2 ? HELD_LINEAR : HELD_WRAP;
        struct word_witness *const word = &word_samples[group * WORD_ARMS + arm];
        const unsigned index = word_index(arm >= WORD_LATE_SHAM);
        const bool changes = arm == WORD_EARLY_EDIT || arm == WORD_LATE_EDIT;
        word->expected_hash = changes ? edited_hash[arm >= WORD_LATE_SHAM] : report.cleared_old;
        if (arm != WORD_PARKED) {
            word->address = report.old_start + index * sizeof(uint32_t);
            word->offered = changes ? SCISSOR_SHORT : SCISSOR_FULL;
        }
        memset(work, 0, sizeof *work);
        work->sequence = ++report.attempts;
        const unsigned first = first_poll(false, mode, group);
        struct poll_witness *const poll = &report.poll[group][arm];
        run(work, mode, first, poll, word);
        word->backing_hash = hash(backing, OLD_WORDS);
        for (unsigned target = 0; target < WORD_TARGETS; ++target) {
            word->backing[target] = backing[word_index(target)];
            word->colors[target] = color[marker_pixel(target)];
            word->z[target] = depth[marker_pixel(target)];
        }
        word->failed = check_word(word, work, arm);
        if (!valid_trial(work, poll, first, false) ||
            !valid_timing(work, (const struct signed_window[EVENTS + 2]){0}))
            word->failed |= WORD_BAD_TRIAL;
        report.trial[group][arm] = *work;
        if (!work->completed)
            break;
        if (arm != WORD_PARKED) {
            backing[index] = SCISSOR_FULL;
            sync_bus();
        }
    }
}

WORD_CODE static void word_export(struct accu_result *result)
{
    unsigned failed = report.setup || report.attempts != VISITS * WORD_ARMS;
    if (!failed) {
        /* Compare the complete surfaces when the buffered early operand
           is expected to retain the same effect as the no-write control. */
        for (unsigned group = 0; group < VISITS; ++group) {
            const struct trial *const control = &report.trial[group][WORD_PARKED];
            for (unsigned arm = 0; arm < WORD_ARMS; ++arm) {
                struct word_witness *const word = &word_samples[group * WORD_ARMS + arm];
                const struct trial *const trial = &report.trial[group][arm];
                if (arm != WORD_LATE_EDIT && (trial->color_hash != control->color_hash ||
                                             trial->depth_hash != control->depth_hash))
                    word->failed |= WORD_BAD_TRIAL;
                failed += word->failed != 0;
            }
        }
    }
    uint8_t *const out = ACCU_SCRATCH(probe_packet);
    memcpy(out + sizeof report, word_samples, sizeof word_samples);
    const size_t bytes = sizeof report + sizeof word_samples;
    data_cache_hit_writeback(out, bytes);
    accu_probe_capture(ACCU_RDP_PENDING_WRAP, out, bytes);
    accu_exact(result, failed, 0);
}
