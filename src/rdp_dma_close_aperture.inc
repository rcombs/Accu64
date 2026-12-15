#define CLOSE_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.96.serial_vi_close")))
#define CLOSE_DATA __attribute__((section(".rodata.accu64.after_scopes.final.96.serial_vi_close")))

/* The original window is [108, 748). Both endpoints move by 32. */
enum { CLOSE_SHIFTED_H = SUFFIX_VISIBLE_H + 0x00200020 };
static const struct suffix_close_plan suffix_close_plans[SUFFIX_CLOSE_STATES] CLOSE_DATA = {
    {0, 0, SUFFIX_CLOSE_AGE, CLOSE_REWRITE},
    {SUFFIX_VISIBLE_H, SUFFIX_VISIBLE_H, SUFFIX_CLOSE_AGE, CLOSE_REWRITE},
    {SUFFIX_VISIBLE_H, 0, 64, CLOSE_REWRITE},
    {SUFFIX_VISIBLE_H, 0, 128, CLOSE_REWRITE},
    {SUFFIX_VISIBLE_H, 0, 256, CLOSE_REWRITE},
    {SUFFIX_VISIBLE_H, 0, 320, CLOSE_REWRITE},
    {SUFFIX_VISIBLE_H, 0, 384, CLOSE_REWRITE},
    {SUFFIX_VISIBLE_H, 0, 448, CLOSE_REWRITE},
    {SUFFIX_VISIBLE_H, 0, 512, CLOSE_REWRITE},
    {SUFFIX_VISIBLE_H, 0, 800, CLOSE_REWRITE},
    {SUFFIX_VISIBLE_H, 0, SUFFIX_CLOSE_AGE, CLOSE_REWRITE},
    {SUFFIX_VISIBLE_H, 0, SUFFIX_CLOSE_AGE, CLOSE_RESET},
    {SUFFIX_VISIBLE_H, 0, SUFFIX_CLOSE_AGE, CLOSE_NO_REWRITE},
    {CLOSE_SHIFTED_H, CLOSE_SHIFTED_H, SUFFIX_CLOSE_AGE, CLOSE_REWRITE},
    {CLOSE_SHIFTED_H, 0, 320, CLOSE_REWRITE},
    {CLOSE_SHIFTED_H, 0, 384, CLOSE_REWRITE},
    {CLOSE_SHIFTED_H, 0, 448, CLOSE_REWRITE},
    {CLOSE_SHIFTED_H, 0, SUFFIX_CLOSE_AGE, CLOSE_REWRITE},
};

static CLOSE_CODE bool suffix_close_prepare(struct suffix_retained_trial *r,
                                             const struct suffix_close_plan *plan)
{
    if (!suffix_video_prepare(SUFFIX_CLOSED))
        return false;
    vi[9] = plan->before;
    sync_bus();
    r->initial_h_start = vi[9];
    if (!accu_suffix_vi_edge(vi, plan->after, plan->age, &r->close))
        return false;
    suffix_history_echo(&r->close.write, 9);

    /* One field later, wait for a fresh edge at line 402. The extra age
       leaves time to warm the write helper after the C beam observer. */
    uint32_t lo, hi;
    if (!wait_beam(522, &lo, &hi) ||
        !wait_beam(SUFFIX_CLOSE_REWRITE_LINE, &r->rewrite.edge.lo, &r->rewrite.edge.hi))
        return false;
    const uint32_t next = r->rewrite.edge.hi;
    const uint32_t rewrite = next + SUFFIX_CLOSE_REWRITE_AGE;
    const uint32_t disable = next + SUFFIX_TOGGLE_AGE, restore = disable + SUFFIX_TOGGLE_HOLD;
    const bool reset = plan->control == CLOSE_RESET;
    const uint32_t disabled = reset ? VI_CONTROL & ~3u : VI_CONTROL;
    accu_suffix_vi_write(vi + 9, plan->control == CLOSE_NO_REWRITE ? UINT32_MAX : plan->after,
                        rewrite, &r->rewrite.write);
    suffix_history_echo(&r->rewrite.write, 9);
    accu_suffix_vi_write(vi, reset ? disabled : UINT32_MAX, disable, &r->disable);
    suffix_history_echo(&r->disable, 0);
    accu_suffix_vi_write(vi, reset ? VI_CONTROL : UINT32_MAX, restore, &r->restore);
    suffix_history_echo(&r->restore, 0);

    if (r->initial_h_start != plan->before || r->close.edge.hi - r->close.edge.lo > 128 ||
        r->rewrite.edge.hi - r->rewrite.edge.lo > 128 || next - r->close.edge.hi < 740000 ||
        next - r->close.edge.hi > 820000 || (r->close.write.beam & 0x3fe) != SUFFIX_CLOSE_LINE ||
        (r->rewrite.write.beam & 0x3fe) != SUFFIX_CLOSE_REWRITE_LINE ||
        !suffix_history_event(&r->close.write, r->close.edge.hi + plan->age, plan->after, plan->after) ||
        !suffix_history_event(&r->rewrite.write, rewrite, plan->after, plan->after) ||
        !suffix_history_event(&r->disable, disable, disabled, plan->after) ||
        !suffix_history_event(&r->restore, restore, VI_CONTROL, plan->after) ||
        r->restore.lo - r->disable.ordered < 6000)
        r->video.trial.flags |= SUFFIX_BAD_HISTORY;
    return true;
}

/* All histories for one observer must share a measured release phase.
 * Only the control setup and event availability are scored here. */
static CLOSE_CODE unsigned suffix_close_apertures(const struct suffix_retained_trial *trials)
{
    for (unsigned visit = 0; visit < SUFFIX_VISITS; ++visit)
        for (unsigned observer = SUFFIX_SP; observer <= SUFFIX_END; ++observer) {
            int32_t earliest = 0, latest = INT32_MAX;
            for (unsigned mode = 0; mode < SUFFIX_CLOSE_STATES; ++mode) {
                const unsigned key = observer * SUFFIX_CLOSE_STATES + mode;
                const unsigned slot = visit ? SUFFIX_CLOSE_TOTAL - key - 1 : key;
                const struct suffix_trial *const r = &trials[slot].video.trial;
                const int32_t lo = r->trace.release.lo - r->edge.hi, hi = r->trace.release.hi - r->edge.lo;
                if (lo > earliest)
                    earliest = lo;
                if (hi < latest)
                    latest = hi;
            }
            if (earliest > latest)
                return BAD_BEAM;
        }
    return 0;
}

#undef CLOSE_CODE
#undef CLOSE_DATA
