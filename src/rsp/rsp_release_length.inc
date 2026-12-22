enum { LENGTH_BREAK, LENGTH_SHORT, LENGTH_LONG, LENGTH_PROGRAMS };
enum { LENGTH_CONTRAST = 128 };
static const uint16_t branch_lengths[LENGTH_PROGRAMS] = {0, 1024, BRANCH_ITERS};
static struct phase_trial (*length_trace)[PHASE_OFFSETS][LENGTH_PROGRAMS]
    __attribute__((section(".gnu.linkonce.b.accu64_rsp_length_trace")));

static bool measure_release_length(struct phase_trial *r, unsigned offset, unsigned program)
{
    const unsigned loops = branch_lengths[program];
    if (loops) {
        stage_branch_program(3, 0);
        sp_imem[PROGRAM_OFFSET / 4] = 0x34040000u | loops; /* ORI r4, zero, loop count. */
    } else {
        sp_dmem[OBSERVATION_OFFSET / 4] = UINT32_MAX;
        const uint32_t instruction = 13; /* BREAK is the first and only executed instruction. */
        write_program(&instruction, 1);
        *sp_pc = PROGRAM_OFFSET;
    }
    sync_access();
    return observe_release_phase(r, offset, PHASE_CAUSE, loops ? BRANCH_WORDS : 1,
                                 loops ? 5 * loops : UINT32_MAX);
}

static int32_t edge_lower(const struct phase_ticks *t)
{
    return (t->clear_lo || t->clear_hi) ? (int32_t)(t->clear_lo - t->release_lo) : 0;
}

static int32_t edge_upper(const struct phase_ticks *t)
{
    return (int32_t)(t->terminal_hi - t->release_lo);
}

/* Vary the amount of work before release and use both edges of the observed
 * interval. A polling delay can move the first positive observation past the
 * actual release. */
static uint32_t score_release_length(struct phase_trial (*sweep)[LENGTH_PROGRAMS])
{
    /* Initial console edge brackets were 3..14, 9997..10006 and
     * 19981..19990. Allow poll and release sampling variation. */
    static const int16_t band[LENGTH_PROGRAMS][2] = {
        {0, 24}, {9985, 10018}, {19969, 20002},
    };
    uint32_t failed = 0;
    for (unsigned offset = 0; offset < PHASE_OFFSETS; ++offset)
        for (unsigned program = 0; program < LENGTH_PROGRAMS; ++program) {
            struct phase_trial *const r = &sweep[offset][program];
            const struct phase_ticks *const t = &r->ticks, *base = &sweep[0][program].ticks;
            const uint32_t offset_seen = t->release_lo - t->anchor;
            const int32_t lo = edge_lower(t), hi = edge_upper(t);
            if ((!accu_timing_at_least(lo, band[program][0]) || !accu_timing_at_most(hi, band[program][1]) ||
                 !accu_timing_at_least(offset_seen, release_offsets[offset]) ||
                 !accu_timing_at_most(offset_seen, release_offsets[offset] + 4u)))
                r->failed |= PHASE_TIMING;
            if (!accu_timing_at_least(lo - edge_upper(base), -20) || !accu_timing_at_most(hi - edge_lower(base), 20))
                r->failed |= PHASE_SPREAD;
            if (program) {
                const struct phase_ticks *const shorter = &sweep[offset][program - 1].ticks;
                if (!accu_timing_at_least(lo - edge_upper(shorter), 9970) ||
                    !accu_timing_at_most(hi - edge_lower(shorter), 10016))
                    r->failed |= LENGTH_CONTRAST;
            }
            failed |= r->failed;
        }
    return failed;
}

__attribute__((cold)) static void rsp_release_length(struct accu_result *result)
{
    static __typeof__(*length_trace) layout[PHASE_PASSES] ACCU_TRACE_LAYOUT;
    length_trace = accu_trace_work(&layout, sizeof layout);
    memset(length_trace, 0, PHASE_PASSES * sizeof *length_trace);
    if (!prepare_release_phase(result))
        return;
    uint32_t failed = 0;
    for (unsigned pass = 0; pass < PHASE_PASSES; ++pass) {
        for (unsigned o = 0; o < PHASE_OFFSETS; ++o)
            for (unsigned p = 0; p < LENGTH_PROGRAMS; ++p) {
                const unsigned offset = pass ? PHASE_OFFSETS - 1 - o : o;
                const unsigned program = (p + o + pass) % LENGTH_PROGRAMS;
                struct phase_trial *const r = &length_trace[pass][offset][program];
                const bool complete = measure_release_length(r, offset, program);
                failed |= r->failed;
                if (!complete)
                    goto done;
            }
        failed |= score_release_length(length_trace[pass]);
    }
done:
    data_cache_hit_writeback(length_trace, PHASE_PASSES * sizeof *length_trace);

    data_cache_hit_writeback(&length_trace, sizeof length_trace);
    accu_exact_scored(result, failed, PHASE_TIMING | PHASE_SPREAD | LENGTH_CONTRAST);
}

__attribute__((cold)) static void emit_release_length(struct text_chunk *chunk, rsp_timing_text_line emit)
{
    if (!length_trace)
        return;
    for (unsigned pass = 0; pass < PHASE_PASSES; ++pass)
        for (unsigned offset = 0; offset < PHASE_OFFSETS; ++offset)
            for (unsigned program = 0; program < LENGTH_PROGRAMS; ++program) {
                const struct phase_trial *const r = &length_trace[pass][offset][program];
                const struct phase_ticks *const t = &r->ticks;
                if (!r->entered && !r->failed)
                    continue;
                emit_phase_trial(RSP_RELEASE_LENGTH_ID, pass, offset, program, PHASE_CAUSE, r, chunk, emit);
                emit(chunk, "ACCU64/1 SPPHASELENGTH %u %u %u %u %u\n",
                     RSP_RELEASE_LENGTH_ID, pass, offset, program, branch_lengths[program]);
                if (program && t->observed) {
                    const struct phase_ticks *const base = &length_trace[pass][offset][program - 1].ticks;
                    if (base->observed)
                        emit(chunk, "ACCU64/1 SPPHASELENGTHDELTA %u %u %u %u %+d %+d\n",
                             RSP_RELEASE_LENGTH_ID, pass, offset, program,
                             edge_lower(t) - edge_upper(base), edge_upper(t) - edge_lower(base));
                }
            }
}
