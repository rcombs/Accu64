/* Offset-192 history on the same beam anchor and three observer paths. */
enum {
    AUDIO_CASES = PHASE_REPEATS * PHASE_LINES * VIDEO_MODES * 2 * 2 * PHASE_VISITS,
    AUDIO_OFFSET = 192, AUDIO_LEAD = 26, SHORT_DELAY = 864, AUDIO_DELAY = 256,
    AUDIO_BEAM_LIMIT = 42000,
    AUDIO_RATE = 0x5f0, AUDIO_BITS = 15, AUDIO_A = 1024, AUDIO_B = 1088,
    SHORT_BUFFER_OFFSET = 0x40000, PCM_OFFSET = 0x44000, PCM_STRIDE = 0x800,
    BAD_AUDIO = 256,
};
enum { FIFO_FIRST, FIFO_SECOND, FIFO_DONE, FIFO_SAMPLES };

struct fifo_sample {
    struct bracket time;
    uint32_t control, status_before, len, status_after, beam, mi;
};

struct audio_launch {
    struct phase_issue_record offer;
    struct bracket edge;
    struct fifo_sample fifo;
    uint32_t busy;
};

extern const uint32_t accu_pi_audio_launch[PIG_AUDIO_PHASE_BYTES / 4];
typedef bool (*audio_launch_fn)(unsigned, uint32_t, struct audio_launch *, uint32_t);
ACCU_SCRATCH_CHECK(pi_audio_phase_code, PIG_AUDIO_PHASE_BYTES, 32);
ACCU_SCRATCH_BEFORE(pi_grant_stack, pi_audio_phase_code);
_Static_assert(ACCU_SCRATCH_BASE + ACCU_pi_audio_phase_code_OFFSET == PIG_PHASE_ADDRESS &&
               sizeof(struct audio_launch) <= PIG_LIVE_BYTES &&
               offsetof(struct audio_launch, edge) == PIG_AUDIO_EDGE &&
               offsetof(struct audio_launch, fifo) == PIG_AUDIO_FIFO &&
               offsetof(struct audio_launch, busy) == PIG_AUDIO_BUSY, "PI audio launch ABI");

struct audio_trial {
    struct phase_trial phase;
    uint32_t sequence, queued, prior_last;
    struct bracket first_edge, offer[2];
    struct fifo_sample fifo[FIFO_SAMPLES];
};

struct pi_audio_report {
    uint32_t header[offsetof(struct pi_serial_report, trials) / sizeof(uint32_t)];
    uint32_t prior_dest, pcm, rate, lengths[2], lead, delay, audio_delay;
    struct audio_trial trials[PHASE_REPEATS][PHASE_LINES][VIDEO_MODES][2][2][PHASE_VISITS];
};
#define audio_report (*(struct pi_audio_report *)ACCU_SCRATCH(probe_packet))
#define short_buffer ((uint16_t *)(accu_scratch + SHORT_BUFFER_OFFSET))
#define pcm_buffer (accu_scratch + PCM_OFFSET)
_Static_assert(sizeof audio_report <= ACCU_probe_packet_BYTES, "PI audio packet scratch capacity");
_Static_assert(sizeof(struct audio_trial) == 306 * 4, "PI audio trial wire layout");
_Static_assert(sizeof destination + sizeof scanout + 512 <= ACCU_pi_audio_phase_code_OFFSET &&
               ACCU_pi_audio_phase_code_OFFSET + PIG_AUDIO_PHASE_BYTES <= SHORT_BUFFER_OFFSET &&
               SHORT_BUFFER_OFFSET + sizeof destination <= PCM_OFFSET &&
               PCM_OFFSET + PCM_STRIDE * 2 < ACCU_PROBE_PACKET_OFFSET, "PI audio buffer layout");
_Static_assert((PCM_OFFSET & 0x1fff) == 0 && AUDIO_A <= PCM_STRIDE && AUDIO_B <= PCM_STRIDE,
               "Both descriptors stay within their own PCM extent");

static void sample_fifo(struct fifo_sample *s)
{
    s->time.lo = elapsed();
    s->control = ai[2]; /* Raw readback is telemetry. LEN progress witnesses service. */
    s->status_before = ai[3];
    s->len = ai[1];
    s->status_after = ai[3];
    s->beam = vi[4];
    s->mi = *mi;
    s->time.hi = elapsed();
}

static bool valid_fifo(const struct fifo_sample *s, bool queued)
{
    const uint32_t flags = 0xc0000000u;
    const uint32_t wanted = queued ? flags : 0;
    return (s->status_before & flags) == wanted && (s->status_after & flags) == wanted &&
           (queued ? s->len && s->len <= AUDIO_A && !(s->len & 7) : !s->len);
}

static void offer_audio(struct audio_trial *t)
{
    const unsigned lengths[] = {AUDIO_A, AUDIO_B};
    saved.ai_owned = true;
    ai[4] = AUDIO_RATE;
    ai[5] = AUDIO_BITS;
    ai[2] = 1;
    for (unsigned i = 0; i < 2; ++i) {
        ai[0] = audio_report.pcm + i * PCM_STRIDE;
        sync_bus();
        t->offer[i].lo = elapsed();
        ai[1] = lengths[i];
        sync_bus();
        t->offer[i].hi = elapsed();
    }
}

/* The leading descriptor uses its own guarded buffer. Keep full-buffer
 * verification out of the short interval between the two WR_LEN writes. */
static bool short_prime(struct transfer *b)
{
    while (elapsed() < b->target) {}
    b->beam = vi[4];
    b->issue.lo = elapsed();
    pi[REG_WR_LEN] = b->bytes - 1;
    sync_bus();
    b->issue.hi = elapsed();
    b->busy_status = pi[REG_STATUS];
    watch_raw(b);
    b->terminal_dram = pi[REG_DRAM];
    b->terminal_cart = pi[REG_CART];
    pi[REG_STATUS] = PI_ACK;
    sync_bus();
    b->finish_status = pi[REG_STATUS];
    b->finish_mi = *mi;
    b->finish_cause = cpu_cause();
    if ((b->busy_status & 15) != DMA_BUSY || !b->raw.hi || !(b->raw_mi & MI_PI) ||
        !(b->raw_cause & CAUSE_IP2) || (b->finish_status & 15) ||
        (b->finish_mi & MI_PI) || (b->finish_cause & CAUSE_IP2) ||
        b->terminal_dram != audio_report.prior_dest + MAX_BYTES ||
        b->terminal_cart != b->cart + MAX_BYTES)
        b->failed |= BAD_IRQ;
    return !b->failed;
}

static bool audio_issue(struct audio_trial *t, unsigned line)
{
    struct audio_launch *const live = (void *)ACCU_SCRATCH(pi_grant_live);
    struct phase_trial *const p = &t->phase;
    struct transfer *const b = &p->block;
    const uint32_t deadline = epoch + t->first_edge.hi + AUDIO_BEAM_LIMIT;
    phase_arm(p);
    if (!((audio_launch_fn)ACCU_SCRATCH(pi_audio_phase_code))(line, b->bytes - 1, live, deadline)) {
        set_cpu_status(masked_sr);
        active = NULL;
        p->failed |= BAD_BEAM;
        return false;
    }
    p->edge = (struct bracket){live->edge.lo - epoch, live->edge.hi - epoch};
    p->beam_issue = (struct bracket){live->offer.beam_open - epoch, live->offer.beam_close - epoch};
    p->beam_before = b->beam = live->offer.before;
    p->beam_after = live->offer.after;
    b->issue = (struct bracket){live->offer.issue.lo - epoch, live->offer.issue.hi - epoch};
    b->target = p->edge.hi + PHASE_DELAY;
    b->busy_status = live->busy;
    struct fifo_sample *const second = &t->fifo[FIFO_SECOND];
    *second = live->fifo;
    second->time.lo -= epoch;
    second->time.hi -= epoch;
    if ((second->beam & 0x3fe) != line || second->time.lo < p->edge.hi || second->time.hi >= b->issue.lo)
        p->failed |= BAD_BEAM;
    return true;
}

static bool audio_measure(struct audio_trial *t, unsigned line, unsigned visible,
                          bool queued, bool prior, unsigned observer, struct cause_trial_sample *cause)
{
    struct phase_trial *p = &t->phase;
    p->line = line;
    p->offset = AUDIO_OFFSET;
    p->visible = visible;
    p->prior = prior;
    p->observer = observer;
    t->queued = queued;
    struct trial settle = {.video = visible};
    if (!settle_video(&settle) || !wait_line(2)) {
        p->failed |= BAD_BEAM;
        return false;
    }
    p->setup_beam = settle.setup_beam;
    prepare_buffer(destination);
    prepare_buffer(short_buffer);
    if (!phase_prepare(p))
        return false;

    struct transfer *b = &p->previous;
    if (prior) {
        b->bytes = MAX_BYTES;
        b->cart = p->block.cart + MAX_BYTES;
        b->start_status = pi[REG_STATUS];
        b->start_mi = *mi;
        if ((b->start_status & 15) || (b->start_mi & MI_PI)) {
            p->failed |= BAD_SETUP;
            return false;
        }
        pi[REG_DRAM] = audio_report.prior_dest;
        pi[REG_CART] = b->cart;
        sync_bus();
    }

    if (!phase_edge(line - AUDIO_LEAD, &t->first_edge)) {
        p->failed |= BAD_BEAM;
        return false;
    }
    const uint32_t audio_target = t->first_edge.hi + AUDIO_DELAY;
    while (elapsed() < audio_target) {}
    if (queued)
        offer_audio(t);
    sample_fifo(&t->fifo[FIFO_FIRST]);
    if (prior) {
        b->target = t->first_edge.hi + SHORT_DELAY;
        if (!short_prime(b)) {
            p->failed |= BAD_SETUP;
            return false;
        }
    }
    if (!phase_stage(p, queued) || !audio_issue(t, line))
        return false;
    if (!phase_complete(p, queued, cause))
        return false;
    sample_fifo(&t->fifo[FIFO_DONE]);
    for (unsigned i = 0; i < FIFO_SAMPLES; ++i)
        if (!valid_fifo(&t->fifo[i], queued))
            p->failed |= BAD_AUDIO;
    if (queued && (t->fifo[FIFO_FIRST].len <= t->fifo[FIFO_SECOND].len ||
                   t->fifo[FIFO_SECOND].len <= t->fifo[FIFO_DONE].len))
        p->failed |= BAD_AUDIO;
    if (prior) {
        verify_buffer(b, short_buffer);
        t->prior_last = *(const volatile uint32_t *)UncachedAddr(short_buffer + GUARD_WORDS + DEST_WORDS - 2);
        const uint32_t gap = p->block.issue.lo - b->issue.lo;
        if ((b->beam & 0x3fe) != line - AUDIO_LEAD || gap < 38000 || gap > 38500)
            p->failed |= BAD_BEAM;
        if (b->failed || t->prior_last != phase_last_word(b))
            p->failed |= BAD_DATA;
    }
    return true;
}

static bool prepare_audio(void)
{
    if ((*mi & 4) || !phase_hook()) {
        report.failed |= BAD_SETUP;
        return false;
    }
    accu_install_code(ACCU_SCRATCH(pi_audio_phase_code), accu_pi_audio_launch, sizeof accu_pi_audio_launch);
    audio_report.prior_dest = PhysicalAddr(short_buffer + GUARD_WORDS);
    audio_report.pcm = PhysicalAddr(pcm_buffer);
    audio_report.rate = AUDIO_RATE;
    audio_report.lengths[0] = AUDIO_A;
    audio_report.lengths[1] = AUDIO_B;
    audio_report.lead = AUDIO_LEAD;
    audio_report.delay = SHORT_DELAY;
    audio_report.audio_delay = AUDIO_DELAY;
    memset(pcm_buffer, 0, PCM_STRIDE * 2);
    data_cache_hit_writeback(pcm_buffer, PCM_STRIDE * 2);
    return true;
}

static void run_audio(void)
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
                        for (unsigned m = 0; m < PHASE_VISITS && complete; ++m) {
                            const unsigned line = l ^ n, visible = v ^ n, queued = a ^ n, prior = h ^ n;
                            const unsigned observer = n ? PHASE_VISITS - 1 - m : m;
                            struct audio_trial *t = &audio_report.trials[n][line][visible][queued][prior][observer];
                            t->sequence = ++sequence;
                            complete = audio_measure(t, phase_lines[line], visible, queued, prior, observer, NULL);
                            if (!finish_owned_audio())
                                t->phase.failed |= BAD_AUDIO;
                            report.failed |= t->phase.failed | t->phase.block.failed;
                            report.completed += complete;
                            complete &= t->phase.failed == 0 && t->phase.block.failed == 0;
                        }
}
