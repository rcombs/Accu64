#define STREAM_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.3.si_read_stream")))

enum {
    STREAM_MAGIC = 0x53535431, /* SST1 */
    STREAM_ITERATIONS = 500, STREAM_PREFIX = 16, STREAM_MASKS = 3,
    STREAM_ARMS = STREAM_MASKS * 2 + 1, STREAM_TRIALS = 2 * STREAM_ARMS,
    STREAM_STICKY = 0, STREAM_ACK, STREAM_QUIET,
    STREAM_SETUP = 1, STREAM_TIMEOUT = 2, STREAM_REPLY = 4, STREAM_IRQ = 8,
    STREAM_CURSOR = 16, STREAM_PUBLICATION = 32, STREAM_MODE = 64,
};

struct stream_count { uint32_t lo, hi; };
struct stream_loop {
    struct stream_count first, previous, last, drain, consume;
    uint32_t early_status, idle_status, word, iterations, mismatch, end;
};
struct stream_read {
    struct stream_count prefix_last, offer, next;
    struct si_bus_sample before, first, busy, irq, idle, after_ack;
    uint32_t last_busy, last_clear_mi, cursor, seen;
    struct si_burst_edge endpoint[2];
    uint32_t endpoint_words[4];
};
struct stream_trial {
    uint32_t visit, selected, mode, flags;
    struct si_bus_sample before, after;
    struct stream_loop loop;
    uint32_t reply[WORDS];
    struct stream_read state, publication;
};
struct stream_report {
    uint32_t magic, stride, trials, completed, failed, connected, unsupported, single;
    uint32_t iterations, prefix, address, publication_address, code, issue_pc, consume_pc, code_bytes;
    uint32_t cp0_status, masked_status, mi_mask, vi_control;
    struct stream_trial runs[STREAM_TRIALS];
};
#define stream_packet (*(struct stream_report *)ACCU_SCRATCH(probe_packet))
_Static_assert(sizeof(struct stream_loop) == 64 &&
               sizeof(struct stream_read) == 224 &&
               sizeof(struct stream_trial) == 632 &&
               offsetof(struct stream_report, runs) == 80 &&
               sizeof stream_packet <= ACCU_probe_packet_BYTES, "Streaming SI packet ABI");
ACCU_SCRATCH_CHECK(si_stream_code, 0x400, 32);
ACCU_SCRATCH_BEFORE(si_scratch, si_stream_code);
ACCU_SCRATCH_BEFORE(si_stream_code, probe_packet);

extern const uint32_t accu_si_stream[], accu_si_stream_end[];
extern const uint32_t accu_si_stream_address[], accu_si_stream_issue[], accu_si_stream_status[];
extern const uint32_t accu_si_stream_poll[], accu_si_stream_consume[], accu_si_stream_ack[];
extern const uint32_t accu_si_stream_ack_word[], accu_si_stream_idle_word[];
typedef void (*stream_runner)(volatile const uint32_t *, struct stream_loop *, unsigned, uint32_t);

static const uint32_t stream_nop __attribute__((section(".rodata.accu64.after_scopes.final.3.si_read_stream")));

STREAM_CODE static bool install_stream(unsigned mode)
{
    const size_t bytes = (accu_si_stream_end - accu_si_stream) * sizeof(uint32_t);
    uint32_t *const code = (void *)ACCU_SCRATCH(si_stream_code);
    if (bytes > ACCU_si_stream_code_BYTES)
        return false;
    accu_install_code(code, accu_si_stream, bytes);
    if (mode == STREAM_ACK)
        accu_install_code(code + (accu_si_stream_ack - accu_si_stream), accu_si_stream_ack_word, 4);
    if (mode == STREAM_QUIET) {
        accu_install_code(code + (accu_si_stream_address - accu_si_stream), &stream_nop, 4);
        accu_install_code(code + (accu_si_stream_issue - accu_si_stream), &stream_nop, 4);
        accu_install_code(code + (accu_si_stream_status - accu_si_stream), accu_si_stream_idle_word, 4);
        accu_install_code(code + (accu_si_stream_poll - accu_si_stream), accu_si_stream_idle_word, 4);
    }
    return true;
}

STREAM_CODE static uint32_t stream_prime(unsigned selected, unsigned connected, bool ack,
                                         volatile const uint32_t *backing)
{
    if (!wait_idle())
        return STREAM_TIMEOUT;
    acknowledge();
    if (!stage_controller_read(selected, JOYBUS_READ))
        return STREAM_SETUP;
    start_dma(SI_READ, physical(backing), true);
    if (!wait_completion())
        return STREAM_TIMEOUT;
    if (check_buttons(backing, selected, connected, true))
        return STREAM_REPLY;
    if (ack)
        acknowledge();
    return 0;
}

STREAM_CODE static uint32_t stream_loop(volatile const uint32_t *backing, unsigned iterations,
                                        struct stream_loop *r)
{
    const uint32_t word = backing[7];
    ((stream_runner)ACCU_SCRATCH(si_stream_code))(backing, r, iterations, word);
    if (r->iterations != iterations)
        return STREAM_TIMEOUT;
    return r->mismatch ? STREAM_REPLY : 0;
}

STREAM_CODE static struct stream_count stream_offer(volatile const uint32_t *backing)
{
    si[SI_DRAM] = physical(backing);
    const uint32_t lo = count_now();
    si[SI_READ] = PIF_DMA;
    return (struct stream_count){lo, count_now()};
}

STREAM_CODE static bool stream_watch_state(struct stream_read *r)
{
    bool busy = false, irq = false, first = true;
    do {
        const struct si_bus_sample s = sample_si_bus(0);
        if (first) {
            r->first = s;
            first = false;
        }
        if (s.status & SI_BUSY) {
            r->last_busy = s.begin;
            if (!busy) {
                r->busy = s;
                busy = true;
            }
        }
        if (s.mi & MI_SI) {
            if (!irq) {
                r->irq = s;
                irq = true;
            }
        } else {
            r->last_clear_mi = s.begin;
        }
        if (!(s.status & SI_BUSY) && irq) {
            r->idle = s;
            return true;
        }
    } while (count_now() - r->offer.lo < WINDOW_COUNT);
    return false;
}

STREAM_CODE static bool stream_watch_data(struct stream_read *r, volatile const uint32_t *backing)
{
    const uint64_t before_first = burst_sentinel_pair(0), before_last = burst_sentinel_pair(7);
    uint32_t seen = 0;
    do {
        const int32_t first_lo = count_now();
        const uint64_t first = read_burst(backing, 0);
        const int32_t last_lo = count_now();
        const uint64_t last = read_burst(backing, 7);
        const int32_t last_hi = count_now();
        if (!(seen & 1)) {
            if (first == before_first)
                r->endpoint[0].old = first_lo;
            else {
                struct si_burst_edge *const e = &r->endpoint[0];
                e->begin = first_lo;
                e->end = last_lo;
                e->value = first;
                seen |= 1;
            }
        }
        if (!(seen & 2)) {
            if (last == before_last)
                r->endpoint[1].old = last_lo;
            else {
                struct si_burst_edge *const e = &r->endpoint[1];
                e->begin = last_lo;
                e->end = last_hi;
                e->value = last;
                seen |= 2;
            }
        }
        if (seen == 3)
            break;
    } while (count_now() - r->offer.lo < WINDOW_COUNT);
    r->seen = seen;
    if (!wait_completion())
        return false;
    r->idle = sample_si_bus(0);
    return true;
}

STREAM_CODE static uint32_t stream_probe(struct stream_read *r, unsigned mask, unsigned connected,
                                         bool ack, bool publication)
{
    volatile struct si_scratch *const work = uncached_scratch();
    volatile uint32_t *const target = publication ? work->right : work->left;
    if (publication) {
        for (unsigned i = 0; i < WORDS; ++i)
            target[i] = burst_sentinel(i);
        for (unsigned i = WORDS; i < ZONE_WORDS; ++i)
            target[i] = guard_word(0, i);
        fence();
    }
    uint32_t failed = stream_prime(mask, connected, ack, work->left);
    if (failed)
        return failed;
    struct stream_loop prefix = {0};
    failed = stream_loop(work->left, STREAM_PREFIX, &prefix);
    if (failed)
        return failed;
    r->prefix_last = prefix.last;
    r->before = sample_si_bus(0);
    r->offer = stream_offer(target);
    if (!(publication ? stream_watch_data(r, target) : stream_watch_state(r)))
        return STREAM_TIMEOUT;
    if (ack)
        acknowledge();
    r->after_ack = sample_si_bus(0);
    r->next = stream_offer(target);
    if (!wait_completion())
        return STREAM_TIMEOUT;
    r->cursor = si[SI_DRAM];
    acknowledge();

    const uint32_t expected_irq = ack ? 0 : MI_SI;
    if ((r->before.mi & MI_SI) != expected_irq || (r->after_ack.mi & MI_SI) != expected_irq ||
        !(r->idle.mi & MI_SI) || !(r->idle.status & SI_INTERRUPT) || (r->idle.status & SI_BUSY))
        failed |= STREAM_IRQ;
    const uint32_t expected_cursor = physical(target) + 56;
    if (r->cursor != expected_cursor || r->idle.cursor != expected_cursor)
        failed |= STREAM_CURSOR;
    if (check_buttons(target, mask, connected, true))
        failed |= STREAM_REPLY;
    if (publication) {
        const uint64_t first = read_burst(target, 0), last = read_burst(target, 7);
        r->endpoint_words[0] = first >> 32;
        r->endpoint_words[1] = first;
        r->endpoint_words[2] = last >> 32;
        r->endpoint_words[3] = last;
        if (r->seen != 3 || r->endpoint[0].value != first || r->endpoint[1].value != last)
            failed |= STREAM_PUBLICATION;
    }
    return failed;
}

STREAM_CODE static unsigned stream_trial(struct stream_trial *r, unsigned connected)
{
    volatile const uint32_t *const backing = uncached_scratch()->left;
    const bool ack = r->mode != STREAM_STICKY, quiet = r->mode == STREAM_QUIET;
    uint32_t failed = stream_prime(r->selected, connected, ack, backing);
    if (failed || !install_stream(r->mode))
        return failed | STREAM_SETUP;
    r->before = sample_si_bus(0);
    failed |= stream_loop(backing, STREAM_ITERATIONS, &r->loop);
    if (!wait_idle())
        return failed | STREAM_TIMEOUT;
    r->after = sample_si_bus(0);
    for (unsigned i = 0; i < WORDS; ++i)
        r->reply[i] = backing[i];
    if ((r->before.mi & MI_SI) != (ack ? 0 : MI_SI) ||
        (r->after.mi & MI_SI) != (ack ? 0 : MI_SI) ||
        !!(r->after.status & SI_INTERRUPT) != !ack ||
        (r->before.status & SI_BUSY) || (r->after.status & SI_BUSY) ||
        (r->after.status & SI_ERROR) != (r->before.status & SI_ERROR))
        failed |= STREAM_IRQ;
    if (r->after.cursor != physical(backing) + 56)
        failed |= STREAM_CURSOR;
    if (check_buttons(backing, r->selected, connected, true))
        failed |= STREAM_REPLY;
    acknowledge();
    if (!quiet && !failed) {
        failed |= stream_probe(&r->state, r->selected, connected, ack, false);
        if (!failed)
            failed |= stream_probe(&r->publication, r->selected, connected, ack, true);
    }
    return failed;
}

STREAM_CODE static void si_read_stream(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!claim_si(result))
        return;

    struct stream_report *const report = &stream_packet;
    memset(report, 0, sizeof *report);
    report->magic = STREAM_MAGIC;
    report->stride = sizeof(struct stream_trial);
    report->trials = STREAM_TRIALS;
    report->iterations = STREAM_ITERATIONS;
    report->prefix = STREAM_PREFIX;
    report->address = physical(uncached_scratch()->left);
    report->publication_address = physical(uncached_scratch()->right);
    report->code = (uintptr_t)ACCU_SCRATCH(si_stream_code);
    report->issue_pc = report->code + sizeof(uint32_t) * (accu_si_stream_issue - accu_si_stream);
    report->consume_pc = report->code + sizeof(uint32_t) * (accu_si_stream_consume - accu_si_stream);
    report->code_bytes = sizeof(uint32_t) * (accu_si_stream_end - accu_si_stream);

    accu_probe_save_video();
    accu_on_cleanup(release_si_and_restore_video);
    uint32_t sr;
    __asm__ volatile("mfc0 %0,$12" : "=r"(sr));
    __asm__ volatile("mtc0 %0,$12; nop; nop; nop" :: "r"(sr & ~1u) : "memory");
    report->cp0_status = sr;
    __asm__ volatile("mfc0 %0,$12" : "=r"(report->masked_status));
    report->mi_mask = *mi_mask;

    struct joybus_info info;
    struct accu_si_poll_window count;
    if (!accu_probe_quiet_ntsc_video() || detect_controllers(ALL_PORTS, &info, &count)) {
        report->failed = STREAM_SETUP;
        goto done;
    }
    report->vi_control = *(volatile const uint32_t *)0xa4400000u;
    report->connected = info.connected;
    report->unsupported = info.unsupported;
    if (info.unsupported) {
        report->failed = STREAM_MODE;
        goto done;
    }

    /* Prefer P4 so the same consumed word is live in both wire cases.
       With no responders, issue the P4 command as an absent-port control. */
    const unsigned single = (info.connected & 8) || !info.connected ? 8 : info.connected & -info.connected;
    report->single = single;
    const unsigned masks[STREAM_MASKS] = {0, single, ALL_PORTS};
    for (unsigned i = 0; i < STREAM_TRIALS; ++i) {
        struct stream_trial *const r = &report->runs[i];
        r->visit = i / STREAM_ARMS;
        const unsigned step = i % STREAM_ARMS;
        const unsigned arm = r->visit ? STREAM_ARMS - 1 - step : step;
        if (arm == STREAM_ARMS - 1) {
            r->mode = STREAM_QUIET;
        } else {
            r->selected = masks[arm / 2];
            r->mode = arm % 2;
        }
        r->flags = stream_trial(r, info.connected);
        ++report->completed;
        report->failed |= r->flags;
        if (r->flags & (STREAM_SETUP | STREAM_TIMEOUT))
            break;
    }
done:
    __asm__ volatile("mtc0 %0,$12; nop; nop; nop" :: "r"(sr) : "memory");
    data_cache_hit_writeback(report, sizeof *report);
    accu_probe_capture(SI_RAPID_BATCH, report, sizeof *report);
    accu_exact(result, report->failed, 0);
}
