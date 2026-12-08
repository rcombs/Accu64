/* Use the short-pair and PCM schedule from the audio profile. */
enum {
    CAUSE_DELAYS = 3, CAUSE_VISITS = 2 * CAUSE_DELAYS,
    CAUSE_CASES = PHASE_REPEATS * PHASE_LINES * VIDEO_MODES * 2 * 2 * CAUSE_VISITS,
};
static const unsigned cause_delays[CAUSE_DELAYS] = {36542, 36582, 36676};

struct cause_trial {
    struct audio_trial audio;
    struct cause_trial_sample sample;
};

struct pi_cause_report {
    uint32_t header[offsetof(struct pi_audio_report, trials) / sizeof(uint32_t)];
    struct cause_trial trials[PHASE_REPEATS][PHASE_LINES][VIDEO_MODES][2][2][CAUSE_VISITS];
};
#define cause_report (*(struct pi_cause_report *)ACCU_SCRATCH(probe_packet))
_Static_assert(sizeof cause_report <= ACCU_probe_packet_BYTES, "PI Cause packet scratch capacity");
_Static_assert(sizeof(struct cause_trial) == 327 * 4, "PI Cause trial wire layout");

static void run_cause(void)
{
    if (!prepare_audio())
        return;
    unsigned sequence = 0;
    bool complete = true;
    for (unsigned n = 0; n < PHASE_REPEATS && complete; ++n)
        for (unsigned l = 0; l < PHASE_LINES && complete; ++l)
            for (unsigned v = 0; v < VIDEO_MODES && complete; ++v)
                for (unsigned a = 0; a < 2 && complete; ++a)
                    for (unsigned h = 0; h < 2 && complete; ++h)
                        for (unsigned m = 0; m < CAUSE_VISITS && complete; ++m) {
                            const unsigned line = l ^ n, visible = v ^ n, queued = a ^ n, prior = h ^ n;
                            const unsigned arm = n ? CAUSE_VISITS - 1 - m : m;
                            struct cause_trial *t = &cause_report.trials[n][line][visible][queued][prior][arm];
                            t->audio.sequence = ++sequence;
                            t->sample.delay = cause_delays[arm / 2];
                            complete = audio_measure(&t->audio, phase_lines[line], visible, queued, prior,
                                                     arm & 1 ? CAUSE_WORD : CAUSE_SHAM, &t->sample);
                            if (!finish_owned_audio())
                                t->audio.phase.failed |= BAD_AUDIO;
                            report.failed |= t->audio.phase.failed | t->audio.phase.block.failed;
                            report.completed += complete;
                            complete &= !report.failed;
                        }
}
