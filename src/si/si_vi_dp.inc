enum { VIC_VI = 8, VIC_BITS = MI_DP | MI_SI | VIC_VI, VIC_ARM_LINE = 192,
       VIC_LINE = 2, VIC_DRAINED = 1, VIC_AWAY = 2, VIC_ARMS = 4,
       VIC_NEAR_SI = 1300, VIC_EARLY_SI = 24000, VIC_NEAR_DP = 1850, VIC_EARLY_DP = 32000 };
enum {
    VIC_SETUP = 1, VIC_VI_STATE = 2, VIC_SI_STATE = 4, VIC_DP_STATE = 8,
    VIC_MAILBOX = 16, VIC_ORDER = 32, VIC_PHASE = 64,
};
struct vic_span { uint32_t lo, hi; };
struct vic_notice {
    struct vic_span irq, ack;
    uint32_t mi, after_ack, status, cursor;
};
struct vic_vi {
    struct vic_notice notice;
    uint32_t beam, before, posted, dropped;
};
struct vic_trial {
    struct vic_span read, end, receive[2];
    struct vic_notice si, dp;
    struct vic_vi vi[3];
    uint32_t count, slot, token[2], connected, entry_beam;
    uint32_t predicted, si_due, dp_due, dp_end, vi2_dpc, vi2_current;
    uint32_t reply[4], guard, paint, failed;
};
struct vic_trace {
    struct vic_span period[2], anchor_read;
    struct vic_notice anchor_si;
    uint32_t field, latency;
    unsigned connected;
    struct vic_trial run[OVERLAP_REPEATS][VIC_ARMS];
};
static struct vic_trace *vic_trace
    __attribute__((section(".gnu.linkonce.b.accu64_si_vi_dp")));
static uint32_t vic_saved_mask;

static void vic_restore(void)
{
    vi[4] = 0;
    dma_barrier();
    restore_overlap();
    *(volatile uint32_t *)0xa430000c = vic_saved_mask & VIC_VI ? 0x80 : 0x40;
}

static struct vic_span vic_wait_irq(uint32_t epoch, unsigned bit)
{
    const uint32_t start = TICKS_READ();
    uint32_t clear = start - epoch;
    do {
        const uint32_t lo = TICKS_READ() - epoch;
        if (*mi_interrupt & bit)
            return (struct vic_span){clear, TICKS_READ() - epoch};
        clear = lo;
    } while (TICKS_READ() - start < TICKS_FROM_MS(25));
    return (struct vic_span){0};
}

static struct vic_span vic_read(uint32_t epoch)
{
    const uint32_t lo = TICKS_READ() - epoch;
    si_regs[1] = 0x1fc007c0;
    dma_barrier();
    return (struct vic_span){lo, TICKS_READ() - epoch};
}

static void vic_ack_si(struct vic_notice *s, uint32_t epoch)
{
    s->status = si_regs[6];
    s->cursor = si_regs[0];
    s->ack.lo = TICKS_READ() - epoch;
    si_regs[6] = 0;
    dma_barrier();
    s->after_ack = *mi_interrupt;
    s->ack.hi = TICKS_READ() - epoch;
}

static bool vic_calibrate(struct vic_trace *trace)
{
    vi[4] = 0;
    dma_barrier();
    uint32_t epoch = TICKS_READ();
    for (unsigned i = 0; i < 2; ++i) {
        trace->period[i] = vic_wait_irq(epoch, VIC_VI);
        vi[4] = 0;
        dma_barrier();

        if (!trace->period[i].hi)
            return false;
    }
    trace->field = (trace->period[1].lo + trace->period[1].hi -
                    trace->period[0].lo - trace->period[0].hi) / 2;
    if (trace->field < TICKS_FROM_MS(15) || trace->field > TICKS_FROM_MS(18) ||
        !accu_overlap_si_stage() || !wait_line(480) || !wait_line(486))
        return false;

    uint32_t reply[4];
    epoch = TICKS_READ();
    trace->anchor_read = vic_read(epoch);
    struct vic_notice *s = &trace->anchor_si;
    s->irq = vic_wait_irq(epoch, MI_SI);
    if (!s->irq.hi)
        return false;
    s->mi = *mi_interrupt;
    vic_ack_si(s, epoch);
    trace->latency = (s->irq.lo + s->irq.hi - trace->anchor_read.lo - trace->anchor_read.hi) / 2;
    return trace->latency && trace->latency < TICKS_FROM_MS(3) &&
           (s->status & 0x1003u) == 0x1000u &&
           !accu_overlap_si_reply(trace->connected, reply);
}

static void vic_post(struct vic_trial *t, uint32_t epoch, struct vic_span edge, uint32_t mi)
{
    const unsigned token = ++t->count;
    struct vic_vi *v = &t->vi[token - 1];
    v->notice.irq = edge;
    v->notice.mi = mi;
    v->beam = vi[4];
    if (token == 2) {
        t->vi2_dpc = dpc[DPC_STATUS];
        t->vi2_current = dpc[DPC_CURRENT];
    }
    v->notice.ack.lo = TICKS_READ() - epoch;
    vi[4] = 0;
    dma_barrier();
    v->before = t->slot;

    if (t->slot)
        v->dropped = token;
    else
        t->slot = v->posted = token;
    v->notice.after_ack = *mi_interrupt;
    v->notice.ack.hi = TICKS_READ() - epoch;
}

static void vic_take(struct vic_trial *t, uint32_t epoch, unsigned index)
{
    t->receive[index].lo = TICKS_READ() - epoch;
    t->token[index] = t->slot;
    t->slot = 0;
    t->receive[index].hi = TICKS_READ() - epoch;
}

/* Record pending sources around service. A VI retrace or a DP completion can
 * already be pending when SI signals, changing which event the CPU handles first. */
static void vic_service(struct vic_trial *t, uint32_t epoch, uint32_t clear[3])
{
    const uint32_t lo = TICKS_READ() - epoch;
    const uint32_t mi = *mi_interrupt;
    const uint32_t hi = TICKS_READ() - epoch;
    /* All three raw edge brackets use this same sample before any handler. */
    if (!(mi & VIC_VI))
        clear[0] = lo;
    else if (t->count < 3)
        vic_post(t, epoch, (struct vic_span){clear[0], hi}, mi);
    if (!(mi & MI_SI))
        clear[1] = lo;
    else if (t->read.hi && !t->si.irq.hi) {
        t->si.irq = (struct vic_span){clear[1], hi};
        t->si.mi = mi;
        vic_ack_si(&t->si, epoch);
    }

    if (!(mi & MI_DP))
        clear[2] = lo;
    else if (t->end.hi && !t->dp.irq.hi) {
        t->dp.irq = (struct vic_span){clear[2], hi};
        t->dp.mi = mi;
        t->dp.status = dpc[DPC_STATUS];
        t->dp.cursor = dpc[DPC_CURRENT];
        t->dp.ack.lo = TICKS_READ() - epoch;
        ack_dp();
        t->dp.after_ack = *mi_interrupt;
        t->dp.ack.hi = TICKS_READ() - epoch;
    }
}

__attribute__((cold, noinline)) static bool vic_trial(struct vic_trial *t, unsigned arm)
{
    const uint32_t base = physical(commands);
    volatile uint32_t *const pixels = UncachedAddr(draw);
    const unsigned last = sizeof draw / sizeof *draw - 1;
    t->connected = vic_trace->connected;
    t->dp_end = base + sizeof commands;
    pixels[0] = pixels[last] = ~FILL;
    dma_barrier();

    if (!accu_overlap_si_stage() || !wait_line(VIC_ARM_LINE - 2) || !wait_line(VIC_ARM_LINE))
        goto timeout;
    t->entry_beam = vi[4];
    vi[4] = 0;
    dma_barrier();
    const uint32_t epoch = TICKS_READ();
    uint32_t clear[3] = {0};
    do {
        vic_service(t, epoch, clear);

        if (TICKS_READ() - epoch >= TICKS_FROM_MS(25))
            goto timeout;
    } while (!t->count);

    const struct vic_span first = t->vi[0].notice.irq;
    t->predicted = (first.lo + first.hi) / 2 + vic_trace->field;
    t->si_due = t->predicted - vic_trace->latency - (arm & VIC_AWAY ? VIC_EARLY_SI : VIC_NEAR_SI);
    t->dp_due = t->predicted - (arm & VIC_DRAINED ? VIC_EARLY_DP : VIC_NEAR_DP);

    do {
        vic_service(t, epoch, clear);
        const uint32_t now = TICKS_READ() - epoch;
        if (!t->read.hi && now >= t->si_due)
            t->read = vic_read(epoch);
        if (!t->end.hi && now >= t->dp_due) {
            dpc[DPC_START] = base;
            dma_barrier();
            t->end.lo = TICKS_READ() - epoch;
            dp_inflight = true;
            dpc[DPC_END] = t->dp_end;
            dma_barrier();
            t->end.hi = TICKS_READ() - epoch;
        }

        if (t->slot && t->si.ack.hi && t->dp.ack.hi) {
            if (!t->token[0])
                vic_take(t, epoch, 0);
            else
                vic_take(t, epoch, 1);
        }
        if (now >= TICKS_FROM_MS(65))
            goto timeout;
    } while (!t->token[1]);

    t->guard = accu_overlap_si_reply(t->connected, t->reply);
    t->paint = pixels[0];
    const struct vic_vi *a = &t->vi[0], *b = &t->vi[1], *c = &t->vi[2];
    if ((t->entry_beam & 0x3feu) != VIC_ARM_LINE || t->count < 2 ||
        (a->beam & 0x3feu) != VIC_LINE || (b->beam & 0x3feu) != VIC_LINE ||
        (a->notice.after_ack | b->notice.after_ack | c->notice.after_ack) & VIC_VI)
        t->failed |= VIC_VI_STATE;
    if (t->guard || (t->si.status & 0x1003u) != 0x1000u || (t->si.after_ack & MI_SI))
        t->failed |= VIC_SI_STATE;

    if (t->dp.cursor != t->dp_end || (t->dp.status & DPC_BUSY) || (t->dp.after_ack & MI_DP) ||
        t->paint != FILL || pixels[last] != FILL)
        t->failed |= VIC_DP_STATE;
    if (a->posted != 1 || t->token[0] != 1 ||
        t->receive[0].lo < t->si.ack.hi || t->receive[0].lo < t->dp.ack.hi ||
        (b->dropped ? (b->before != 1 || b->dropped != 2 || b->posted || c->posted != 3 ||
                       t->token[1] != 3 || b->notice.ack.hi > t->receive[0].lo)
                    : (b->posted != 2 || t->token[1] != 2 || t->receive[0].hi > b->notice.ack.lo)))
        t->failed |= VIC_MAILBOX;

    /* On silicon the accepted short draw is still retiring at VI 2
     * in the outstanding arms. The drained arms post token 2. */
    const struct vic_span vi2 = b->notice.irq;
    const bool drained = (arm & VIC_DRAINED) != 0;
    if ((b->notice.mi & MI_DP) ||
        (drained ? (t->dp.ack.hi >= vi2.lo || (t->vi2_dpc & DPC_BUSY) || t->token[1] != 2)
                 : (t->dp.irq.lo <= vi2.hi || !(t->vi2_dpc & COMMAND_BUSY) || t->token[1] != 3)))
        t->failed |= VIC_ORDER;

    /* Separate the two SI schedules while allowing sampling and Joybus
     * variation. The score keeps order and delivery independent of an
     * engine's absolute SI latency. */
    const int32_t si_first = (int32_t)vi2.lo - (int32_t)t->si.irq.hi;
    const int32_t si_last = (int32_t)vi2.hi - (int32_t)t->si.irq.lo;
    const bool away = (arm & VIC_AWAY) != 0;
    if (t->si.ack.hi >= vi2.lo || (away ? si_first < 16000 || si_last > 32000
                                      : si_first <= 0 || si_last > 4000) ||
        (!away && !drained && t->end.hi >= t->si.irq.lo))
        t->failed |= VIC_PHASE;
    return true;

timeout:
    t->failed |= VIC_SETUP;
    return false;
}

__attribute__((cold)) static void vic_case(struct accu_result *result)
{
    static __typeof__(*vic_trace) layout ACCU_TRACE_LAYOUT;
    vic_trace = accu_trace_work(&layout, sizeof layout);
    memset(vic_trace, 0, sizeof *vic_trace);
    owned_si = owned_dp = owned_sp = owned_vi = owned_ai = dp_inflight = false;
    if (!accu_overlap_si_claim(result, &vic_trace->connected))
        return;
    owned_si = true;
    accu_on_cleanup(restore_overlap);

    if (!accu_rdp_claim(result))
        return;
    owned_dp = true;
    accu_on_cleanup(restore_overlap);
    if ((*sp_status & 0xfu) != 1 || *ai) {
        accu_skip(result, 2);
        return;
    }

    uint32_t sr;
    __asm__ volatile("mfc0 %0,$12" : "=r"(sr));
    __asm__ volatile("mtc0 %0,$12; nop; nop; nop" :: "r"(sr & ~1u) : "memory");
    volatile uint32_t *const mask = (void *)0xa430000c;
    vic_saved_mask = *mask;
    *mask = 0x40;
    configure_vi();
    accu_on_cleanup(vic_restore);
    vi[3] = VIC_LINE;
    prepare_fill_commands(commands);

    data_cache_hit_writeback_invalidate(draw, sizeof draw);
    uint32_t failed = VIC_SETUP;
    if (!vic_calibrate(vic_trace))
        goto done;
    failed = 0;
    for (unsigned n = 0; n < OVERLAP_REPEATS; ++n)
        for (unsigned i = 0; i < VIC_ARMS; ++i) {
            const unsigned arm = (i + n) % VIC_ARMS;
            struct vic_trial *t = &vic_trace->run[n][arm];
            const bool complete = vic_trial(t, arm);
            failed |= t->failed << (8 * arm);
            if (!complete)
                goto done;
        }
done:
    data_cache_hit_writeback(vic_trace, sizeof *vic_trace);

    data_cache_hit_writeback(&vic_trace, sizeof vic_trace);
    accu_exact(result, failed, 0);
}

static void emit_vic_notice(unsigned n, unsigned arm, unsigned kind, const struct vic_notice *s,
                            struct text_chunk *chunk, overlap_text_line emit)
{
    if (s->irq.hi)
        emit(chunk, "ACCU64/1 SIRACEIRQ %u %u %u %u %u %u %u %u %02x %02x %04x %06x\n",
             SI_DP_VI_ID, n, arm, kind, s->irq.lo, s->irq.hi, s->ack.lo, s->ack.hi,
             s->mi, s->after_ack, s->status, s->cursor);
}

__attribute__((cold)) static void emit_vic(struct text_chunk *chunk, overlap_text_line emit)
{
    if (!vic_trace || !vic_trace->period[0].hi)
        return;
    const struct vic_trace *r = vic_trace;
    emit(chunk, "ACCU64/1 SIRACECAL %u %x %u %u %u %u %u %u %u %u\n",
         SI_DP_VI_ID, r->connected, r->period[0].lo, r->period[0].hi, r->period[1].lo, r->period[1].hi,
         r->anchor_read.lo, r->anchor_read.hi, r->field, r->latency);
    emit_vic_notice(0, VIC_ARMS, 0, &r->anchor_si, chunk, emit);

    for (unsigned n = 0; n < OVERLAP_REPEATS; ++n)
        for (unsigned a = 0; a < VIC_ARMS; ++a) {
            const struct vic_trial *t = &r->run[n][a];
            if (!t->dp_end)
                continue;
            emit(chunk, "ACCU64/1 SIRACE %u %u %u %02x %u %u %u %u %u %u %u %u %06x %06x %03x %08x\n",
                 SI_DP_VI_ID, n, a, t->failed, t->entry_beam, t->predicted, t->si_due, t->dp_due, t->read.lo,
                 t->read.hi, t->end.lo, t->end.hi, t->dp_end, t->vi2_current, t->vi2_dpc, t->paint);
            emit(chunk, "ACCU64/1 SIRACECONSUME %u %u %u %u %u %u %u %u %u %x %08x %08x %08x %08x\n",
                 SI_DP_VI_ID,n,a,t->receive[0].lo,t->receive[0].hi,t->token[0],t->receive[1].lo,t->receive[1].hi,t->token[1],
                 t->guard,t->reply[0],t->reply[1],t->reply[2],t->reply[3]);
            emit_vic_notice(n, a, 0, &t->si, chunk, emit);
            emit_vic_notice(n, a, 1, &t->dp, chunk, emit);
            for (unsigned v = 0; v < t->count; ++v) {
                const struct vic_vi *s = &t->vi[v];
                emit_vic_notice(n, a, 2 + v, &s->notice, chunk, emit);
                emit(chunk, "ACCU64/1 SIRACEVI %u %u %u %u %u %u %u %u\n",
                     SI_DP_VI_ID,n,a,v+1,s->beam,s->before,s->posted,s->dropped);
            }
        }
}
