enum {
    SIP_HALT_MODES = 2, SIP_HALT_VISITS = 2, SIP_HALT_PACKET = 0x48,
    SIP_HALT_GAP = 4096, SIP_HALT_PC = 0x520,
};

struct sip_halt_sample {
    struct sip_edge ticks;
    uint32_t sp, si, mi, word;
};
struct sip_halt_trial {
    struct sip_edge release, upload, read, irq, busy, drain, publication, complete;
    struct sip_halt_sample at_irq, at_drain, at_publication, at_complete;
    uint32_t destination, phase, failed, pc, sp, mi, owned[2], copied[2], backing[2];
};
struct sip_halt_trace {
    unsigned mask;
    uint32_t source, packet, latency;
    struct sip_halt_trial runs[SIP_HALT_VISITS][SIP_HALT_MODES][SIP_ARMS];
};
_Static_assert(sizeof(struct sip_halt_trace) + 0x1fff <= ACCU_si_sp_trace_BYTES,
               "The halted case shares the report space after the SP source");
static struct sip_halt_trace *sip_halt_trace;

static void sip_halt_prepare_rows(volatile uint32_t *source)
{
    _Static_assert(((SI_SP_ROWS - 1) * SI_SP_STRIDE + SIP_HALT_PACKET) % 64 == 0,
                   "The final-row SI packet is 64-byte aligned");
    const unsigned words = accu_si_sp_drain_end - accu_si_sp_drain_code;
    for (unsigned row = 0; row < SI_SP_ROWS; ++row)
        for (unsigned i = 0; i < words; ++i)
            source[(row * SI_SP_STRIDE + SIP_HALT_PC) / 4 + i] = accu_si_sp_drain_code[i];
    dma_barrier();
}

static struct sip_halt_sample sip_halt_observe(volatile const uint32_t *word, uint32_t origin)
{
    struct sip_halt_sample s;
    s.ticks.lo = TICKS_READ() - origin;
    s.word = *word;
    s.mi = *mi_interrupt;
    s.si = si_regs[6];
    s.sp = *sp_status;
    s.ticks.hi = TICKS_READ() - origin;
    return s;
}

/* HALT stops instruction execution but allows SP DMA to continue. The race can
 * therefore expose which source data was visible without the RSP executing a
 * store. */
static void sip_halt_observe_race(struct sip_halt_trial *r, volatile const uint32_t *word,
                                  const struct sip_halt_trace *trace, bool late)
{
    const int32_t lead = (int32_t)r->phase - (int32_t)trace->latency;
    const uint32_t sp_due = !late && lead < 0 ? (uint32_t)-lead : 0;
    const uint32_t si_due = !late && lead > 0 ? (uint32_t)lead : 0;
    uint32_t old_word = 0, old_busy = 0, old_sp = 0, old_si = 0;
    const uint32_t origin = TICKS_READ();
    do {
        const uint32_t now = TICKS_READ() - origin;

        const bool upload_due = late ? r->drain.hi && now >= r->drain.hi + SIP_HALT_GAP : now >= si_due;
        if (!r->read.hi && upload_due) {
            r->upload.lo = TICKS_READ() - origin;
            if (!accu_si_sp_stage_packet(trace->mask)) {
                r->failed |= SIP_SI;
                return;
            }
            r->upload.hi = TICKS_READ() - origin;
            si_regs[0] = r->destination;
            dma_barrier();
            r->read.lo = TICKS_READ() - origin;
            si_regs[1] = 0x1fc007c0;
            dma_barrier();
            r->read.hi = TICKS_READ() - origin;
        }

        if (!r->release.hi && now >= sp_due) {
            r->release.lo = TICKS_READ() - origin;
            *sp_status = SP_WSTATUS_CLEAR_HALT;
            dma_barrier();
            r->release.hi = TICKS_READ() - origin;
        }

        /* A cached Count clock, RDRAM word, raw MI and status only. */
        const struct sip_halt_sample s = sip_halt_observe(word, origin);
        if (!r->busy.hi && s.sp & SP_STATUS_DMA_BUSY)
            r->busy = (struct sip_edge){r->release.lo, s.ticks.hi};
        if (!r->drain.hi && r->busy.hi) {
            if (s.sp & SP_STATUS_DMA_BUSY) {
                old_busy = s.ticks.lo;
            } else {
                r->drain = (struct sip_edge){old_busy, s.ticks.hi};
                r->at_drain = s;
            }
        }

        if (!r->irq.hi) {
            if (s.mi & MI_SP) {
                r->irq = (struct sip_edge){old_sp, s.ticks.hi};
                r->at_irq = s;
            } else {
                old_sp = s.ticks.lo;
            }
        }
        if (!r->publication.hi) {
            if (s.word == SI_SP_ORI(SI_SP_NEW)) {
                r->publication = (struct sip_edge){old_word, s.ticks.hi};
                r->at_publication = s;
            } else if (s.word == SI_SP_ORI(SI_SP_OLD)) {
                old_word = s.ticks.lo;
            } else {
                r->failed |= SIP_PAYLOAD;
            }
        }

        if (!r->complete.hi) {
            if ((s.mi & MI_SI) && r->read.hi) {
                r->complete = (struct sip_edge){old_si, s.ticks.hi};
                r->at_complete = s;
            } else {
                old_si = s.ticks.lo;
            }
        }
        if (r->complete.hi && r->irq.hi && !(s.si & 3u) && !(s.sp & SP_STATUS_DMA_BUSY))
            return;
    } while (TICKS_READ() - origin < SIP_LIMIT);
}

static void sip_halt_check_bank(struct sip_halt_trial *r, volatile const uint32_t *last,
                                 const uint32_t old[16], bool expect_new)
{
    const unsigned first = SIP_HALT_PACKET / 4;
    for (unsigned i = 0; i < SI_SP_WIDTH / 4; ++i) {
        const bool in_packet = i >= first && i < first + 16;
        const uint32_t expected = in_packet && !expect_new ? old[i - first] : last[i];
        if (sip_imem[i] != expected) {
            r->failed |= SIP_PAYLOAD;
            break;
        }
    }
    r->copied[0] = sip_imem[first + 1];
    r->copied[1] = sip_imem[first + SI_SP_TAG_OFFSET / 4];
}

static bool sip_halt_measure(struct sip_halt_trial *r, volatile uint32_t *source,
                              const struct sip_halt_trace *trace, unsigned arm, bool halted, uint32_t phase)
{
    volatile uint32_t *const last = source + ((SI_SP_ROWS - 1) * SI_SP_STRIDE) / 4;
    volatile uint32_t *const target = last + SIP_HALT_PACKET / 4;
    volatile uint32_t *const packet = arm == SIP_DISJOINT ? source + SI_SP_DISJOINT / 4 : target;
    const unsigned words = accu_si_sp_drain_end - accu_si_sp_drain_code;
    const unsigned slot = accu_si_sp_drain_slot - accu_si_sp_drain_code;
    const bool late = arm == SIP_LATE;

    uint32_t old[16];

    r->destination = physical((const void *)packet);
    r->phase = phase;
    sip_prefill(target);
    if (packet != target)
        sip_prefill(packet);
    for (unsigned i = 0; i < 16; ++i)
        old[i] = target[i];
    r->owned[0] = old[1];
    r->owned[1] = old[SI_SP_TAG_OFFSET / 4];
    accu_si_sp_stage(trace->source, 0, true);

    for (unsigned i = 0; i < words; ++i)
        sip_imem[SIP_HALT_PC / 4 + i] = accu_si_sp_drain_code[i];
    if (halted)
        sip_imem[SIP_HALT_PC / 4 + slot] = 0x0000000d; /* BREAK. */
    dma_barrier();

    sip_halt_observe_race(r, packet + SI_SP_TAG_OFFSET / 4, trace, late);
    r->sp = *sp_status;
    r->mi = *mi_interrupt;
    if (!r->complete.hi || !r->irq.hi || (si_regs[6] & 3u) || (r->sp & 15u) != 3) {
        r->failed |= SIP_SP | SIP_SI;
        return false;
    }
    r->pc = *sp_pc;
    if (r->pc != SIP_HALT_PC + 4 * (halted ? slot + 1 : words) || (r->mi & 3u) != 3u)
        r->failed |= SIP_SP;

    if (!sip_packet_ok(packet, trace->mask))
        r->failed |= SIP_SI;
    r->backing[0] = target[1];
    r->backing[1] = target[SI_SP_TAG_OFFSET / 4];
    sip_halt_check_bank(r, last, old, arm == SIP_EARLY);
    if (arm == SIP_DISJOINT && (r->backing[0] != old[1] || r->backing[1] != old[SI_SP_TAG_OFFSET / 4]))
        r->failed |= SIP_PAYLOAD;

    const unsigned active_halted = SP_STATUS_DMA_BUSY | SP_STATUS_HALTED | SP_STATUS_BROKE;
    const unsigned active_run = SP_STATUS_DMA_BUSY;
    if (!r->publication.hi || !r->busy.hi || !r->drain.lo || !r->drain.hi)
        r->failed |= SIP_CURSOR;
    if ((r->at_irq.sp & 15u) != (halted ? active_halted : 3u) ||
        (halted && r->irq.hi >= r->drain.lo))
        r->failed |= SIP_SP;
    if (late) {
        if (r->drain.hi >= r->upload.lo || r->upload.hi > r->read.lo || r->read.hi >= r->publication.lo)
            r->failed |= SIP_ORDER;
    } else {
        const unsigned expected = halted ? active_halted : active_run;

        if ((r->at_publication.sp & 15u) != expected || (r->at_complete.sp & 15u) != expected ||
            r->publication.hi >= r->drain.lo || r->complete.hi >= r->drain.lo ||
            (halted && r->irq.hi >= r->publication.lo))
            r->failed |= SIP_ORDER;
    }
    si_regs[6] = 0;
    *sp_status = SP_WSTATUS_CLEAR_INTR | SP_WSTATUS_CLEAR_BROKE;
    dma_barrier();
    if (*mi_interrupt & 3u)
        r->failed |= SIP_SI | SIP_SP;
    return true;
}

__attribute__((cold)) static void si_sp_halted_case(struct accu_result *result)
{
    sip_si_owned = sip_sp_owned = false;
    static __typeof__(*sip_halt_trace) layout ACCU_TRACE_LAYOUT;
    sip_halt_trace = sip_trace_workspace(&layout);
    *sip_halt_trace = (struct sip_halt_trace){0};
    if ((vi[0] & 3u) || ai[0] || (ai[2] & 0x80000000u) || (dpc[DPC_STATUS] & DPC_BUSY)) {
        accu_skip(result, 1);
        return;
    }

    struct sip_halt_trace *const trace = sip_halt_trace;
    if (!accu_overlap_si_claim(result, &trace->mask))
        return;
    sip_si_owned = true;
    accu_on_cleanup(sip_restore);
    if (!accu_overlap_sp_claim(result))
        return;
    sip_sp_owned = true;
    accu_on_cleanup(sip_restore);

    volatile uint32_t *const source = accu_si_sp_prepare(true);
    if (!source) {
        accu_skip(result, 3);
        return;
    }
    trace->source = physical((const void *)source);
    trace->packet = trace->source + (SI_SP_ROWS - 1) * SI_SP_STRIDE + SIP_HALT_PACKET;
    sip_halt_prepare_rows(source);
    trace->latency = sip_calibrate(source + SI_SP_DISJOINT / 4, trace->mask);

    if (!trace->latency) {
        accu_exact(result, SIP_SI, 0);
        return;
    }

    uint32_t failed = 0;
    for (unsigned v = 0; v < SIP_HALT_VISITS; ++v) {
        struct sip_halt_trial (*const pair)[SIP_ARMS] = trace->runs[v];
        uint32_t early = UINT32_MAX;
        for (unsigned i = 0; i < SIP_HALT_MODES; ++i) {
            const unsigned mode = i ^ v;
            struct sip_halt_trial *const r = &pair[mode][SIP_DISJOINT];
            const bool valid = sip_halt_measure(r, source, trace, SIP_DISJOINT, mode, 8192);
            failed |= r->failed << (mode * 8);
            if (!valid || !r->drain.lo) {
                failed |= SIP_CURSOR;
                goto done;
            }
            const uint32_t candidate = (r->drain.lo - r->release.hi) / 2;
            if (candidate < early)
                early = candidate;
        }

        for (unsigned i = 0; i < 2; ++i) {
            const unsigned arm = v ? SIP_LATE - i : SIP_EARLY + i;
            for (unsigned j = 0; j < SIP_HALT_MODES; ++j) {
                const unsigned mode = j ^ v;
                struct sip_halt_trial *const r = &pair[mode][arm];
                const bool valid = sip_halt_measure(r, source, trace, arm, mode, arm == SIP_EARLY ? early : 0);
                failed |= r->failed << (16 + mode * 8);
                if (!valid)
                    goto done;
            }
        }
    }
done:
    accu_exact(result, failed, 0);
}

__attribute__((cold)) static void emit_si_sp_halted(struct text_chunk *chunk, overlap_text_line emit)
{
    if (!sip_halt_trace || !sip_halt_trace->source)
        return;
    const struct sip_halt_trace *const trace = sip_halt_trace;
    emit(chunk, "ACCU64/1 SIPHALTENV %u %u %u %06x %06x %u %u\n",
         SI_SP_HALTED_ID, trace->mask, trace->latency, trace->source, trace->packet, SI_SP_ROWS, SI_SP_STRIDE);
    for (unsigned v = 0; v < SIP_HALT_VISITS; ++v)
        for (unsigned m = 0; m < SIP_HALT_MODES; ++m)
            for (unsigned a = 0; a < SIP_ARMS; ++a) {
                const struct sip_halt_trial *const r = &trace->runs[v][m][a];
                if (!r->destination)
                    continue;
                emit(chunk, "ACCU64/1 SIPHALT %u %u %u %u %06x %02x %03x %03x %02x\n",
                     v, m, a, r->phase, r->destination, r->failed, r->pc, r->sp, r->mi);
                const struct sip_edge edges[] = {r->release, r->upload, r->read, r->irq, r->busy,
                                                 r->drain, r->publication, r->complete};
                for (unsigned i = 0; i < sizeof edges / sizeof *edges; ++i)
                    emit(chunk, "ACCU64/1 SIPHALTEDGE %u %u %u %u %u %u\n", v, m, a, i, edges[i].lo, edges[i].hi);
                const struct sip_halt_sample *const landmarks[] = {&r->at_irq, &r->at_drain,
                                                                   &r->at_publication, &r->at_complete};
                for (unsigned i = 0; i < sizeof landmarks / sizeof *landmarks; ++i) {
                    const struct sip_halt_sample *const s = landmarks[i];
                    emit(chunk, "ACCU64/1 SIPHALTSTATE %u %u %u %u %u %u %03x %04x %02x %08x\n",
                         v, m, a, i, s->ticks.lo, s->ticks.hi, s->sp, s->si, s->mi, s->word);
                }
                emit(chunk, "ACCU64/1 SIPHALTWORDS %u %u %u %08x %08x %08x %08x %08x %08x\n",
                     v, m, a, r->owned[0], r->owned[1], r->copied[0], r->copied[1], r->backing[0], r->backing[1]);
                if (r->drain.hi && r->publication.hi && r->irq.hi)
                    emit(chunk, "ACCU64/1 SIPHALTDELTA %u %u %u %+d %+d %+d %+d\n", v, m, a,
                         (int32_t)(r->drain.lo - r->irq.hi), (int32_t)(r->drain.hi - r->irq.lo),
                         (int32_t)(r->publication.lo - r->drain.hi), (int32_t)(r->publication.hi - r->drain.lo));
            }
}
