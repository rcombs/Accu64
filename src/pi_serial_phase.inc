/* Phase-matched follow-up to the original serialized PI packet. */
enum {
    PHASE_REPEATS = 2, PHASE_LINES = 2, PHASE_OFFSETS = 3, PHASE_VISITS = 3,
    PHASE_CASES = PHASE_REPEATS * PHASE_LINES * PHASE_OFFSETS * VIDEO_MODES * 2 * PHASE_VISITS,
    PHASE_DELAY = PIG_ISSUE_DELAY, PRIOR_LEAD = 80, PRIOR_PREPARE = 24576, TAP_FIRST = 35200, TAP_STEP = 96, TAP_COUNT = 32,
    LAST_SENTINEL = 0x2d7e2d7e, BAD_TAP = 128,
};
enum { PHASE_SHAM, PHASE_TAP, PHASE_DELIVERY, CAUSE_SHAM, CAUSE_WORD };
enum { CAUSE_OPEN = 34800, CAUSE_LIMIT = 39200, CAUSE_SHAM_WIDTH = 16,
       BAD_CAUSE = 512, BAD_CAUSE_WIDTH = 1024 };

struct cause_witness {
    struct bracket edge;
    uint32_t cause_clear, cause_set, before_lo, before, read_lo, value, read_hi, after, after_hi;
};

struct cause_trial_sample {
    struct cause_witness witness;
    uint32_t delay, opened, mask_before, status_before, cause_before, mi_before, pi_before;
    uint32_t closed, mask_after, status_after;
};
_Static_assert(sizeof(struct cause_witness) == 44 && offsetof(struct cause_witness, after_hi) == 40,
               "Cause assembly witness layout");
extern void accu_pi_cause_poll(struct cause_witness *, uint32_t, uint32_t, const volatile uint32_t *);
extern const unsigned char accu_pi_cause_poll_end[];
extern const uint32_t accu_pi_phase_launch[];

struct phase_issue_record {
    uint32_t beam_open, before;
    struct bracket issue;
    uint32_t after, beam_close;
};
_Static_assert(sizeof(struct phase_issue_record) == 24 && sizeof(struct phase_issue_record) <= PIG_LIVE_BYTES,
               "Phase launch image and live layout");
ACCU_SCRATCH_CHECK(pi_phase_code, PIG_PHASE_BYTES, 32);
ACCU_SCRATCH_BEFORE(pi_grant_stack, pi_phase_code);

__attribute__((noipa, section(".text.accu64.after_scopes.final.127.pi_phase_issue")))
static void phase_install_issue(void)
{
    accu_install_code(ACCU_SCRATCH(pi_phase_code), accu_pi_phase_launch, PIG_PHASE_BYTES);
}

__attribute__((noipa, section(".text.accu64.after_scopes.final.127.pi_phase_issue")))
static void phase_warm_issue(void)
{
    for (unsigned offset = 0; offset < PIG_PHASE_BYTES; offset += 32)
        __asm__ volatile("cache 0x14,0(%0)" :: "r"(ACCU_SCRATCH(pi_phase_code) + offset) : "memory");
    sync_bus();
}

static const unsigned phase_lines[] = {208, 288};
static const unsigned phase_offsets[] = {0, 2, 192};

struct tap {
    struct bracket time;
    uint32_t value, mi_before, mi_after;
};
struct pi_device_state {
    uint32_t current, h_start, ai_len, ai_status, pi_dram, pi_cart, pi_status, mi, cause;
};
struct phase_trial {
    uint32_t failed, visible, prior, observer, line, offset, setup_beam;
    struct bracket edge, beam_issue;
    uint32_t beam_before, beam_after, irq_entry, irq_cause, irq_mi, irq_status, tap_count;
    uint32_t domain[4], sp, dp, si, dest_last_word;
    struct pi_device_state before, raw, after;
    struct transfer previous, block;
    struct tap taps[TAP_COUNT];
};

struct pi_phase_report {
    uint32_t header[offsetof(struct pi_serial_report, trials) / sizeof(uint32_t)];
    struct phase_trial trials[PHASE_REPEATS][PHASE_LINES][PHASE_OFFSETS][VIDEO_MODES][2][PHASE_VISITS];
};

__attribute__((noipa, section(".text.accu64.after_scopes.final.127.pi_phase_issue")))
static void phase_issue(struct phase_trial *t, struct transfer *block)
{
    struct phase_issue_record *const live = (void *)ACCU_SCRATCH(pi_grant_live);
    ((void (*)(uint32_t, uint32_t, struct phase_issue_record *))ACCU_SCRATCH(pi_phase_code))(
        epoch + block->target, block->bytes - 1, live);
    t->beam_issue = (struct bracket){live->beam_open - epoch, live->beam_close - epoch};
    t->beam_before = live->before;
    t->beam_after = live->after;
    block->beam = live->before;
    block->issue = (struct bracket){live->issue.lo - epoch, live->issue.hi - epoch};
}
#define phase_report (*(struct pi_phase_report *)ACCU_SCRATCH(probe_packet))
_Static_assert(sizeof phase_report <= ACCU_probe_packet_BYTES, "Phase packet scratch capacity");
_Static_assert(sizeof(struct phase_trial) == (26 + 27 + 60 + 5 * TAP_COUNT) * 4, "Phase trial wire layout");

static volatile uint32_t *const irq_vector = (void *)0x80000180;
_Alignas(16) volatile uint32_t accu_pi_irq_sample[4];
extern void inthandler(void), accu_pi_irq_entry(void);

/* Use the vector delay slot to sample Count. Preserve every application
 * register and pass through to libdragon for its usual ACK and callback. */
__asm__(
    ".pushsection .text.accu_pi_irq_entry,\"ax\",@progbits\n"
    ".set push\n"
    ".set noreorder\n"
    ".globl accu_pi_irq_entry\n"
    "accu_pi_irq_entry:\n"
    "lui $26,%hi(accu_pi_irq_sample)\n"
    "addiu $26,$26,%lo(accu_pi_irq_sample)\n"
    "sw $27,0($26)\n"
    "mfc0 $27,$13\n"
    "nop\n"
    "sw $27,4($26)\n"
    "lui $27,0xa430\n"
    "lw $27,8($27)\n"
    "nop\n"
    "sw $27,8($26)\n"
    "lui $27,0xa460\n"
    "lw $27,16($27)\n"
    "nop\n"
    "sw $27,12($26)\n"
    "j inthandler\n"
    "nop\n"
    ".set pop\n"
    ".popsection\n");

static uint32_t jump_to(void (*target)(void))
{
    return 0x08000000u | (((uintptr_t)target >> 2) & 0x03ffffffu);
}

static void phase_write_vector(uint32_t head, uint32_t slot)
{
    irq_vector[0] = head;
    irq_vector[1] = slot;
    data_cache_hit_writeback((void *)irq_vector, 8);
    inst_cache_hit_invalidate((void *)irq_vector, 8);
}

static bool phase_hook(void)
{
    saved.vector[0] = irq_vector[0];
    saved.vector[1] = irq_vector[1];
    if (saved.vector[0] != jump_to(inthandler) || saved.vector[1])
        return false;
    phase_write_vector(jump_to(accu_pi_irq_entry), 0x401b4800); /* mfc0 k1, Count */
    saved.vector_installed = true;
    return true;
}

static void pi_device_capture(struct pi_device_state *state)
{
    state->current = vi[4];
    state->h_start = vi[9];
    state->ai_len = ai[1];
    state->ai_status = ai[3];
    state->pi_dram = pi[REG_DRAM];
    state->pi_cart = pi[REG_CART];
    state->pi_status = pi[REG_STATUS];
    state->mi = *mi;
    state->cause = cpu_cause();
}

static bool phase_edge(unsigned line, struct bracket *edge)
{
    if (!wait_line(line - 2))
        return false;
    const uint32_t begin = elapsed();
    uint32_t last = begin;
    do {
        const uint32_t before = elapsed();
        if ((vi[4] & 0x3fe) == line) {
            *edge = (struct bracket){last, elapsed()};
            return true;
        }
        last = before;
    } while (last - begin < 4096);
    return false;
}

static unsigned phase_last_word(const struct transfer *block)
{
    const unsigned at = (block->cart - report.source + block->bytes - 4) / 2;
    const uint16_t hi = at * 0x9e37u ^ (at >> 3) ^ 0x4567u;
    const uint16_t lo = (at + 1) * 0x9e37u ^ ((at + 1) >> 3) ^ 0x4567u;
    return ((uint32_t)hi << 16) | lo;
}

static uint32_t phase_tap(const volatile uint32_t *word, bool read)
{
    uint32_t value;
    if (read)
        __asm__ volatile("lw %0,0(%1)" : "=r"(value) : "r"(word) : "memory");
    else
        __asm__ volatile("or %0,%1,$zero" : "=r"(value) : "r"(0) : "memory");
    return value;
}

static void phase_watch(struct phase_trial *t, const volatile uint32_t *last_word)
{
    struct transfer *block = &t->block;
    uint32_t last_clear = block->issue.lo;
    uint32_t next = block->issue.hi + TAP_FIRST;
    do {
        const uint32_t before = elapsed();
        const uint32_t pending = *mi;
        if (pending & MI_PI) {
            block->raw = (struct bracket){last_clear, elapsed()};
            block->raw_mi = pending;
            block->raw_status = pi[REG_STATUS];
            block->raw_cause = cpu_cause();
            pi_device_capture(&t->raw);
            return;
        }
        last_clear = before;
        if (before >= next && t->tap_count < TAP_COUNT) {
            const uint32_t lo = elapsed();
            const uint32_t value = phase_tap(last_word, t->observer == PHASE_TAP);
            const uint32_t hi = elapsed();
            const uint32_t after = *mi;
            t->taps[t->tap_count++] = (struct tap){{lo, hi}, value, pending, after};
            if (t->observer == PHASE_TAP && value != LAST_SENTINEL &&
                value != t->dest_last_word)
                t->failed |= BAD_TAP;
            next += TAP_STEP;
        }
    } while (last_clear - block->issue.lo < LIMIT);
    block->failed |= BAD_IRQ;
}

static void phase_watch_cause(struct phase_trial *t, struct cause_trial_sample *s,
                              const volatile uint32_t *last_word)
{
    struct transfer *const b = &t->block;
    struct cause_witness *const w = &s->witness;
    s->mask_before = *mi_mask;
    s->status_before = cpu_status();
    s->mi_before = *mi;
    s->pi_before = pi[REG_STATUS];
    s->cause_before = cpu_cause();
    for (uintptr_t pc = (uintptr_t)accu_pi_cause_poll; pc < (uintptr_t)accu_pi_cause_poll_end; pc += 32)
        __asm__ volatile("cache 0x14,0(%0)" :: "r"(pc) : "memory");
    while (elapsed() < b->issue.hi + CAUSE_OPEN) {}
    s->opened = elapsed();
    accu_pi_cause_poll(w, epoch + b->issue.hi + s->delay, epoch + b->issue.hi + CAUSE_LIMIT,
                       t->observer == CAUSE_WORD ? last_word : NULL);
    s->closed = elapsed();
    s->status_after = cpu_status();
    s->mask_after = *mi_mask;
    pi_device_capture(&t->raw);
    w->edge.lo -= epoch;
    if (w->cause_set & CAUSE_IP2)
        w->edge.hi -= epoch;
    w->before_lo -= epoch;
    w->read_lo -= epoch;
    w->read_hi -= epoch;
    w->after_hi -= epoch;
    if (t->observer == CAUSE_SHAM && w->edge.hi - w->edge.lo > CAUSE_SHAM_WIDTH)
        t->failed |= BAD_CAUSE_WIDTH;
    if (s->mask_before != MI_PI || s->mask_after != MI_PI ||
        (s->status_before & 0xff07) != CAUSE_IP2 || (s->status_after & 0xff07) != CAUSE_IP2 ||
        ((s->mi_before & MI_PI) | (s->cause_before & CAUSE_IP2)) || (s->pi_before & 15) != DMA_BUSY ||
        !(t->raw.mi & MI_PI) || (t->raw.pi_status & 15) != PI_IRQ || !(t->raw.cause & CAUSE_IP2) ||
        t->raw.pi_dram != report.dest + b->bytes || t->raw.pi_cart != b->cart + b->bytes ||
        t->raw.h_start != (t->visible ? VI_VISIBLE : 0) ||
        b->callbacks || accu_pi_irq_sample[0] || (w->cause_clear & CAUSE_IP2) ||
        !(w->cause_set & CAUSE_IP2) || w->edge.lo < s->opened || w->edge.hi < w->edge.lo ||
        w->edge.hi > s->closed || w->before_lo < b->issue.hi + s->delay ||
        w->before_lo > w->read_lo || w->read_lo > w->read_hi || w->read_hi > w->after_hi ||
        w->after_hi > s->closed ||
        (t->observer == CAUSE_WORD ? w->value != LAST_SENTINEL && w->value != t->dest_last_word : w->value != 0))
        t->failed |= BAD_CAUSE;
}

static bool phase_fifo_matches(const struct pi_device_state *state, bool queued)
{
    const unsigned flags = state->ai_status & 0xc0000000u;
    return queued ? flags == 0xc0000000u && state->ai_len && !(state->ai_len & 7)
                  : !flags && !state->ai_len;
}

static bool phase_prepare(struct phase_trial *t)
{
    struct transfer *block = &t->block;
    block->bytes = MAX_BYTES;
    block->cart = report.source_base + t->offset;
    t->dest_last_word = phase_last_word(block);

    for (unsigned i = 0; i < 4; ++i)
        t->domain[i] = pi[DOM1_LAT + i];
    t->sp = *sp_status;
    t->dp = *dp_status;
    t->si = *si_status;
    if ((t->sp & 0xd) != 1 || (t->dp & 0x742) || (t->si & 3) ||
        *mi_mask != MI_PI || memcmp(t->domain, domain, sizeof domain)) {
        t->failed |= BAD_SETUP;
        return false;
    }
    return true;
}

static bool phase_stage(struct phase_trial *t, bool queued)
{
    struct transfer *block = &t->block;
    pi[REG_DRAM] = report.dest;
    pi[REG_CART] = block->cart;
    sync_bus();
    pi_device_capture(&t->before);
    block->start_status = t->before.pi_status;
    block->start_mi = t->before.mi;
    if ((block->start_status & 15) || (block->start_mi & MI_PI) ||
        !phase_fifo_matches(&t->before, queued)) {
        t->failed |= BAD_SETUP;
        return false;
    }
    return true;
}

static void phase_arm(struct phase_trial *t)
{
    active = &t->block;
    for (unsigned i = 0; i < 4; ++i)
        accu_pi_irq_sample[i] = 0;
    if (t->observer == PHASE_DELIVERY)
        enable_delivery(&t->block);
}

static bool phase_complete(struct phase_trial *t, bool queued, struct cause_trial_sample *cause)
{
    struct transfer *block = &t->block;
    const unsigned observer = t->observer, line = t->line, visible = t->visible;
    const volatile uint32_t *const last_word =
        UncachedAddr(destination + GUARD_WORDS + DEST_WORDS - 2);
    if ((block->busy_status & 15) != DMA_BUSY)
        block->failed |= BAD_ISSUE;
    if ((t->beam_before & 0x3fe) != line || (t->beam_after & 0x3fe) != line ||
        block->issue.lo - t->edge.hi < PHASE_DELAY || block->issue.hi - t->edge.lo > 768)
        t->failed |= BAD_BEAM;
    if (observer != PHASE_DELIVERY) {
        if (cause)
            phase_watch_cause(t, cause, last_word);
        else
            phase_watch(t, last_word);
        enable_delivery(block);
    }
    const volatile struct transfer *const token = block;
    do {
        if (token->posted) {
            block->receive = elapsed();
            break;
        }
    } while (elapsed() - block->issue.lo < LIMIT);
    set_cpu_status(masked_sr);
    active = NULL;
    t->irq_entry = accu_pi_irq_sample[0] - epoch;
    t->irq_cause = accu_pi_irq_sample[1];
    t->irq_mi = accu_pi_irq_sample[2];
    t->irq_status = accu_pi_irq_sample[3];
    pi_device_capture(&t->after);
    block->finish_status = t->after.pi_status;
    block->finish_mi = t->after.mi;
    block->finish_cause = t->after.cause;
    block->terminal_dram = t->after.pi_dram;
    block->terminal_cart = t->after.pi_cart;
    if (!block->receive || block->callbacks != 1 || (block->callback_status & 15) ||
        (block->callback_mi & MI_PI) || (block->finish_status & 15) ||
        (block->finish_mi & MI_PI) || (block->finish_cause & CAUSE_IP2) ||
        t->irq_entry < block->issue.lo || t->irq_entry > block->callback ||
        (t->irq_cause & (CAUSE_IP2 | 0x7c)) != CAUSE_IP2 ||
        !(t->irq_mi & MI_PI) || (t->irq_status & 15) != PI_IRQ)
        block->failed |= BAD_DELIVERY;
    if (observer != PHASE_DELIVERY && !cause &&
        (!block->raw.hi || (block->raw_status & 15) != PI_IRQ ||
         !(block->raw_cause & CAUSE_IP2) || !t->tap_count))
        block->failed |= BAD_IRQ;
    if (!phase_fifo_matches(&t->after, queued) || (cause && !phase_fifo_matches(&t->raw, queued)) ||
        t->after.h_start != (visible ? VI_VISIBLE : 0))
        t->failed |= BAD_SETUP;
    if (block->receive && !(block->finish_status & (DMA_BUSY | IO_BUSY)))
        verify_data(block);
    else
        return false;
    if (block->terminal_dram != report.dest + block->bytes ||
        block->terminal_cart != block->cart + block->bytes || *last_word != t->dest_last_word)
        block->failed |= BAD_DATA;
    return true;
}

static bool phase_measure(struct phase_trial *t, unsigned line, unsigned offset,
                          unsigned visible, unsigned prior, unsigned observer)
{
    t->line = line;
    t->offset = offset;
    t->visible = visible;
    t->prior = prior;
    t->observer = observer;
    struct trial settle = {.video = visible};
    if (!settle_video(&settle)) {
        t->failed |= BAD_BEAM;
        return false;
    }
    t->setup_beam = settle.setup_beam;
    if (!wait_line(2)) {
        t->failed |= BAD_BEAM;
        return false;
    }
    /* Prime in the same field, early enough for payload verification and
     * sentinel preparation before the target line. */
    if (prior) {
        prepare_buffer(destination);
        struct bracket edge;
        if (!phase_edge(line - PRIOR_LEAD, &edge)) {
            t->failed |= BAD_BEAM;
            return false;
        }
        t->previous.bytes = MAX_BYTES;
        t->previous.cart = report.source_base + offset + MAX_BYTES;
        t->previous.target = edge.hi + PRIOR_PREPARE;
        if (!transfer(&t->previous, true) || t->previous.failed) {
            t->failed |= BAD_SETUP;
            return false;
        }
    }

    prepare_buffer(destination);
    if (!phase_prepare(t) || !phase_stage(t, false))
        return false;
    phase_warm_issue();
    if (!phase_edge(line, &t->edge)) {
        t->failed |= BAD_BEAM;
        return false;
    }

    phase_arm(t);
    t->block.target = t->edge.hi + PHASE_DELAY;
    phase_issue(t, &t->block);
    t->block.busy_status = pi[REG_STATUS];
    return phase_complete(t, false, NULL);
}

static void run_phase(void)
{
    if (!phase_hook()) {
        report.failed |= BAD_SETUP;
        return;
    }
    phase_install_issue();
    bool complete = true;
    for (unsigned n = 0; n < PHASE_REPEATS && complete; ++n)
        for (unsigned l = 0; l < PHASE_LINES && complete; ++l)
            for (unsigned a = 0; a < PHASE_OFFSETS && complete; ++a)
                for (unsigned v = 0; v < VIDEO_MODES && complete; ++v)
                    for (unsigned p = 0; p < 2 && complete; ++p)
                        for (unsigned m = 0; m < PHASE_VISITS && complete; ++m) {
                            const unsigned line = l ^ n;
                            const unsigned align = n ? PHASE_OFFSETS - 1 - a : a;
                            const unsigned visible = v ^ ((n + a) & 1);
                            const unsigned prior = p ^ n;
                            const unsigned observer = n ? PHASE_VISITS - 1 - m : m;
                            struct phase_trial *t = &phase_report.trials[n][line][align][visible][prior][observer];
                            memset(t, 0, sizeof *t);
                            complete = phase_measure(t, phase_lines[line], phase_offsets[align], visible, prior,
                                                     observer);
                            report.failed |= t->failed | t->block.failed;
                            report.completed += complete;
                        }
}
