enum { SIP_DISJOINT, SIP_EARLY, SIP_LATE, SIP_ARMS };
enum {
    SIP_VISITS = 2, SIP_BANKS = 2, SIP_LIMIT = 450000,
    SIP_SI = 1, SIP_SP = 2, SIP_CURSOR = 4, SIP_ORDER = 8, SIP_PAYLOAD = 16, SIP_FETCH = 32,
    SIP_PACKET_GUARD = 0x5ab1973c,
};
struct sip_edge { uint32_t lo, hi; };
struct sip_sample {
    struct sip_edge ticks;
    uint32_t dram[2], mem, status, si, mi, word;
};
struct sip_trial {
    uint32_t failed, source, target, destination, phase, rsp[6], final[5], pif[2], ack;
    struct sip_edge release, upload, trigger, publication, si_irq, crossing, sp_irq;
    struct sip_sample at_publication, at_si, at_crossing;
};
struct sip_trace {
    unsigned mask, count;
    uint32_t latency[SIP_BANKS];
    struct sip_trial runs[SIP_BANKS][SIP_VISITS][SIP_ARMS];
};
enum { ACCU_si_sp_trace_OFFSET = 0xf0000, ACCU_si_sp_trace_BYTES = 0x4000 };
ACCU_SCRATCH_CHECK(si_sp_trace, 0x4000, 0x2000);
ACCU_SCRATCH_BEFORE(rsp_progress_source, si_sp_trace);
_Static_assert(sizeof(struct sip_trace) + 0x1fff <= ACCU_si_sp_trace_BYTES,
               "Preserve the report cache index after the SP source");

static inline void *sip_trace_workspace(const void *layout)
{
    return ACCU_SCRATCH(si_sp_trace) + ((uintptr_t)layout & 0x1fffu);
}

static struct sip_trace *sip_trace;
static bool sip_si_owned, sip_sp_owned;
static volatile uint32_t *const sip_dmem = (void *)0xa4000000;
static volatile uint32_t *const sip_imem = (void *)0xa4001000;

static void sip_restore(void)
{
    if (sip_sp_owned)
        accu_overlap_sp_restore();
    if (sip_si_owned)
        accu_overlap_si_restore();
}

static uint32_t sip_sentinel(unsigned word)
{
    return 0x6d324913u ^ (word * 0x01010101u);
}

static void sip_prefill(volatile uint32_t *packet)
{
    packet[-1] = packet[16] = SIP_PACKET_GUARD;
    for (unsigned i = 0; i < 16; ++i)
        packet[i] = sip_sentinel(i);
    packet[SI_SP_TAG_OFFSET / 4] = SI_SP_ORI(SI_SP_OLD);
    packet[SI_SP_TAG_OFFSET / 4 + 1] = 0x03e00008;
    packet[SI_SP_TAG_OFFSET / 4 + 2] = 0;
    dma_barrier();
}

static bool sip_packet_ok(volatile const uint32_t *packet, unsigned mask)
{
    return packet[-1] == SIP_PACKET_GUARD && packet[16] == SIP_PACKET_GUARD &&
           si_regs[0] == physical((const void *)packet) + 56 &&
           !(si_regs[6] & 3u) && !accu_si_sp_check_packet(packet, mask);
}

static uint32_t sip_calibrate(volatile uint32_t *packet, unsigned mask)
{
    sip_prefill(packet);
    const uint32_t start = TICKS_READ();
    if (!accu_si_sp_stage_packet(mask))
        return 0;
    si_regs[0] = physical((const void *)packet);
    dma_barrier();
    si_regs[1] = 0x1fc007c0;
    dma_barrier();
    do {
        if ((*mi_interrupt & MI_SI) && !(si_regs[6] & 3u)) {
            const uint32_t latency = TICKS_READ() - start;
            si_regs[6] = 0;
            dma_barrier();
            return sip_packet_ok(packet, mask) && !(*mi_interrupt & MI_SI) ? latency : 0;
        }
    } while (TICKS_READ() - start < SIP_LIMIT);
    return 0;
}

static struct sip_sample sip_observe(volatile const uint32_t *word, uint32_t start)
{
    struct sip_sample s;
    s.ticks.lo = TICKS_READ() - start;
    s.status = *sp_status;
    s.dram[0] = sp_regs[1];
    s.word = *word;
    s.mi = *mi_interrupt;
    s.si = si_regs[6];
    s.mem = sp_regs[0];
    s.dram[1] = sp_regs[1];
    s.ticks.hi = TICKS_READ() - start;
    return s;
}

static int32_t sip_position(uint32_t source, uint32_t dram)
{
    const uint32_t offset = dram - source;
    const unsigned parcel = offset % SI_SP_STRIDE;
    if (offset >= SI_SP_SPAN || parcel > SI_SP_WIDTH || (dram & 7u))
        return -1;
    return offset / SI_SP_STRIDE * SI_SP_WIDTH + parcel;
}

static bool sip_active_sample(const struct sip_sample *s, uint32_t source, bool imem)
{
    const int32_t a = sip_position(source, s->dram[0]), b = sip_position(source, s->dram[1]);
    const uint32_t flags = (SP_STATUS_DMA_BUSY | SP_STATUS_DMA_FULL);
    return (s->status & flags) == SP_STATUS_DMA_BUSY && !!(s->mem & 0x1000u) == imem &&
           a >= 0 && b >= a && ((s->mem - (uint32_t)a) & 0xfffu) <= (uint32_t)(b - a);
}

/* The competing operations can see different versions of a source row. Use the
 * transferred data to identify which version was visible at the time of the read. */
static void sip_observe_race(struct sip_trial *r, volatile const uint32_t *word, unsigned mask, uint32_t latency)
{
    const int32_t lead = (int32_t)r->phase - (int32_t)latency;
    const uint32_t sp_due = lead < 0 ? (uint32_t)-lead : 0;
    const uint32_t si_due = lead > 0 ? (uint32_t)lead : 0;
    uint32_t old_word = 0, old_si = 0, old_sp = 0, old_cursor = 0;
    const uint32_t start = TICKS_READ();
    do {
        const uint32_t now = TICKS_READ() - start;

        if (!r->trigger.hi && now >= si_due) {
            /* WR64B may already start PIF work. Schedule the whole
               transaction so a delayed RD64B retains a late offer. */
            r->upload.lo = TICKS_READ() - start;
            if (!accu_si_sp_stage_packet(mask)) {
                r->failed |= SIP_SI;
                return;
            }
            r->upload.hi = TICKS_READ() - start;
            si_regs[0] = r->destination;
            dma_barrier();
            r->trigger.lo = TICKS_READ() - start;
            si_regs[1] = 0x1fc007c0;
            dma_barrier();
            r->trigger.hi = TICKS_READ() - start;
        }

        if (!r->release.hi && now >= sp_due) {
            r->release.lo = TICKS_READ() - start;
            *sp_status = SP_WSTATUS_CLEAR_HALT;
            dma_barrier();
            r->release.hi = TICKS_READ() - start;
        }
        const struct sip_sample s = sip_observe(word, start);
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

        if (!r->crossing.hi && r->release.hi && (s.status & SP_STATUS_DMA_BUSY)) {
            if (s.dram[1] <= r->target)
                old_cursor = s.ticks.lo;
            if (s.dram[0] >= r->target + 8) {
                r->crossing = (struct sip_edge){old_cursor, s.ticks.hi};
                r->at_crossing = s;
            }
        }
        if (!r->si_irq.hi) {
            if (s.mi & MI_SI) {
                r->si_irq = (struct sip_edge){old_si, s.ticks.hi};
                r->at_si = s;
            } else {
                old_si = s.ticks.lo;
            }
        }

        if (!r->sp_irq.hi) {
            if (s.mi & MI_SP)
                r->sp_irq = (struct sip_edge){old_sp, s.ticks.hi};
            else
                old_sp = s.ticks.lo;
        }
        if (r->si_irq.hi && r->sp_irq.hi && !(s.si & 3u) && !(s.status & SP_STATUS_DMA_BUSY))
            return;
    } while (TICKS_READ() - start < SIP_LIMIT);
}

static void sip_check_sp(struct sip_trial *r, volatile const uint32_t *source, bool imem, bool changed)
{
    const uint32_t end = r->source + SI_SP_SPAN;
    r->final[0] = *sp_status;
    r->final[1] = sp_regs[0];
    r->final[2] = sp_regs[1];
    r->final[3] = sp_regs[2];
    r->final[4] = *sp_pc;
    const unsigned words = accu_si_sp_code_end - accu_si_sp_code;

    if ((r->final[0] & 0xf) != 3 || r->final[1] != (imem ? 0x1000u : 0u) || r->final[2] != end ||
        r->final[3] != ((SI_SP_SKIP << 20) | 0xff8u) || r->final[4] != 0x520 + words * 4) {
        r->failed |= SIP_SP;
        return;
    }
    for (unsigned i = 0; i < 6; ++i)
        r->rsp[i] = sip_dmem[SI_SP_WITNESS / 4 + i];
    const uint32_t expect = changed ? SI_SP_NEW : SI_SP_OLD;
    const uint32_t resident = imem ? SI_SP_RESIDENT : SI_SP_ORI(SI_SP_RESIDENT);

    if (r->rsp[0] != resident || r->rsp[2] != (imem ? expect : SI_SP_ORI(expect)))
        r->failed |= SIP_FETCH;
    if (!imem && r->rsp[5] != (changed ? r->pif[0] : sip_sentinel(1)))
        r->failed |= SIP_PAYLOAD;
    if (r->rsp[1] < r->target + SI_SP_SAMPLE_ADVANCE || r->rsp[3] < r->rsp[1] ||
        r->rsp[3] >= r->target + SI_SP_STRIDE || r->rsp[4] != 1)
        r->failed |= SIP_CURSOR;
    volatile const uint32_t *const bank = imem ? sip_imem : sip_dmem;
    const volatile uint32_t *const last = source + (SI_SP_ROWS - 1) * SI_SP_STRIDE / 4;

    for (unsigned i = 0; i < SI_SP_WIDTH / 4; ++i)
        if ((imem || i < SI_SP_WITNESS / 4 || i >= SI_SP_WITNESS / 4 + 6) && bank[i] != last[i]) {
            r->failed |= SIP_PAYLOAD;
            break;
        }
}

static bool sip_measure(struct sip_trial *r, volatile uint32_t *source, bool imem, unsigned arm,
                        uint32_t phase, const struct sip_trace *trace)
{
    volatile uint32_t *const row = source + (SI_SP_ROW * SI_SP_STRIDE + SI_SP_PACKET) / 4;
    volatile uint32_t *const packet = arm == SIP_DISJOINT ? source + SI_SP_DISJOINT / 4 : row;
    r->source = physical((const void *)source);
    r->target = physical((const void *)row) + SI_SP_TAG_OFFSET;
    r->destination = physical((const void *)packet);
    r->phase = phase;
    sip_prefill(row);

    if (packet != row)
        sip_prefill(packet);
    accu_si_sp_stage(r->source, r->target + SI_SP_SAMPLE_ADVANCE, imem);
    sip_observe_race(r, packet + SI_SP_TAG_OFFSET / 4, trace->mask, trace->latency[imem]);
    const bool done = r->si_irq.hi && r->sp_irq.hi && !(si_regs[6] & 3u) &&
        (*sp_status & (SP_STATUS_HALTED | SP_STATUS_DMA_BUSY)) == SP_STATUS_HALTED;
    if (!done) {
        r->failed |= SIP_SI | SIP_SP;
        return false;
    }

    if (!sip_packet_ok(packet, trace->mask))
        r->failed |= SIP_SI;
    r->pif[0] = packet[1];
    r->pif[1] = packet[SI_SP_TAG_OFFSET / 4];
    if (packet != row && (row[1] != sip_sentinel(1) || row[SI_SP_TAG_OFFSET / 4] != SI_SP_ORI(SI_SP_OLD)))
        r->failed |= SIP_PAYLOAD;
    sip_check_sp(r, source, imem, arm == SIP_EARLY);
    si_regs[6] = 0;
    *sp_status = SP_WSTATUS_CLEAR_INTR | SP_WSTATUS_CLEAR_BROKE;
    dma_barrier();
    r->ack = *mi_interrupt;

    if (r->ack & (MI_SP | MI_SI))
        r->failed |= SIP_SI | SIP_SP;

    if (!r->crossing.lo || !r->crossing.hi ||
        !sip_active_sample(&r->at_crossing, r->source, imem) ||
        !sip_active_sample(&r->at_si, r->source, imem) ||
        !sip_active_sample(&r->at_publication, r->source, imem))
        r->failed |= SIP_CURSOR;
    if (!r->publication.hi || !(r->at_publication.status & SP_STATUS_DMA_BUSY) ||
        !(r->at_si.status & SP_STATUS_DMA_BUSY) ||
        (arm == SIP_LATE ? r->crossing.hi >= r->publication.lo || r->crossing.hi >= r->si_irq.lo :
                          r->publication.hi >= r->crossing.lo || r->si_irq.hi >= r->crossing.lo))
        r->failed |= SIP_ORDER;
    return true;
}

__attribute__((cold)) static void si_sp_publication_case(struct accu_result *result)
{
    sip_si_owned = sip_sp_owned = false;
    static __typeof__(*sip_trace) layout ACCU_TRACE_LAYOUT;
    sip_trace = sip_trace_workspace(&layout);
    *sip_trace = (struct sip_trace){0};
    if ((vi[0] & 3u) || ai[0] || (ai[2] & 0x80000000u) || (dpc[DPC_STATUS] & DPC_BUSY)) {
        accu_skip(result, 1);
        return;
    }

    struct sip_trace *const trace = sip_trace;
    if (!accu_overlap_si_claim(result, &trace->mask))
        return;
    sip_si_owned = true;
    accu_on_cleanup(sip_restore);
    uint32_t failed = 0;
    for (unsigned imem = 0; imem < SIP_BANKS; ++imem) {
        if (!accu_overlap_sp_claim(result))
            return;
        sip_sp_owned = true;
        accu_on_cleanup(sip_restore);

        volatile uint32_t *const source = accu_si_sp_prepare(imem);
        if (!source) {
            accu_skip(result, 3);
            return;
        }
        trace->latency[imem] = sip_calibrate(source + SI_SP_DISJOINT / 4, trace->mask);
        if (!trace->latency[imem]) {
            failed |= SIP_SI;
            break;
        }

        for (unsigned visit = 0; visit < SIP_VISITS; ++visit) {
            struct sip_trial *const row = trace->runs[imem][visit];
            ++trace->count;
            if (!sip_measure(&row[SIP_DISJOINT], source, imem, SIP_DISJOINT, 8192, trace) ||
                !row[SIP_DISJOINT].crossing.lo) {
                failed |= row[SIP_DISJOINT].failed | SIP_CURSOR;
                goto done;
            }
            failed |= row[SIP_DISJOINT].failed << (imem * 8);
            const uint32_t crossing = row[SIP_DISJOINT].crossing.lo - row[SIP_DISJOINT].release.hi;
            const uint32_t finish = row[SIP_DISJOINT].sp_irq.lo - row[SIP_DISJOINT].release.hi;
            const uint32_t phases[SIP_ARMS] = {0, crossing / 2, (crossing + finish) / 2};
            for (unsigned i = 0; i < 2; ++i) {
                const unsigned arm = visit ? SIP_LATE - i : SIP_EARLY + i;
                const bool valid = sip_measure(&row[arm], source, imem, arm, phases[arm], trace);
                failed |= row[arm].failed << (imem * 8 + 16);
                if (!valid)
                    goto done;
            }
        }
        accu_overlap_sp_restore();
        sip_sp_owned = false;
    }
done:
    accu_exact(result, failed, 0);
}

__attribute__((cold)) static void emit_sip_sample(struct text_chunk *chunk, overlap_text_line emit,
                                                unsigned i, unsigned v, unsigned a, unsigned n,
                                                const struct sip_sample *s)
{
    if (s->ticks.hi)
        emit(chunk, "ACCU64/1 SIPUBSAMPLE %u %u %u %u %u %u %06x %06x %04x %03x %04x %02x %08x\n",
             i, v, a, n, s->ticks.lo, s->ticks.hi, s->dram[0], s->dram[1], s->mem, s->status, s->si, s->mi, s->word);
}

__attribute__((cold)) static void emit_si_sp_publication(struct text_chunk *chunk, overlap_text_line emit)
{
    if (!sip_trace || !sip_trace->count)
        return;
    emit(chunk, "ACCU64/1 SIPUBENV %u %u %u %u %u %u %u\n",
         SI_SP_PUBLICATION_ID, sip_trace->mask, sip_trace->latency[0], sip_trace->latency[1], SI_SP_ROW, SI_SP_STRIDE, SI_SP_ROWS);
    for (unsigned i = 0; i < SIP_BANKS; ++i)
        for (unsigned v = 0; v < SIP_VISITS; ++v)
            for (unsigned a = 0; a < SIP_ARMS; ++a) {
                const struct sip_trial *const r = &sip_trace->runs[i][v][a];
                if (!r->source)
                    continue;
                emit(chunk, "ACCU64/1 SIPUB %u %u %u %u %06x %06x %06x %02x\n",
                     i, v, a, r->phase, r->source, r->target, r->destination, r->failed);
                const struct sip_edge edges[] = {r->release, r->trigger, r->publication, r->si_irq, r->crossing, r->sp_irq, r->upload};
                for (unsigned n = 0; n < sizeof edges / sizeof *edges; ++n)
                    emit(chunk, "ACCU64/1 SIPUBEDGE %u %u %u %u %u %u\n", i, v, a, n, edges[n].lo, edges[n].hi);
                emit_sip_sample(chunk, emit, i, v, a, 0, &r->at_publication);
                emit_sip_sample(chunk, emit, i, v, a, 1, &r->at_si);
                emit_sip_sample(chunk, emit, i, v, a, 2, &r->at_crossing);
                emit(chunk, "ACCU64/1 SIPUBRSP %u %u %u %08x %06x %08x %06x %u %08x\n",
                     i, v, a, r->rsp[0], r->rsp[1], r->rsp[2], r->rsp[3], r->rsp[4], r->rsp[5]);
                emit(chunk, "ACCU64/1 SIPUBEND %u %u %u %03x %04x %06x %08x %03x %08x %08x %02x\n",
                     i, v, a, r->final[0], r->final[1], r->final[2], r->final[3], r->final[4], r->pif[0], r->pif[1], r->ack);
                if (r->publication.hi && r->crossing.hi && r->si_irq.hi)
                    emit(chunk, "ACCU64/1 SIPUBDELTA %u %u %u %+d %+d %+d %+d\n", i, v, a,
                         (int32_t)(r->publication.lo - r->crossing.hi), (int32_t)(r->publication.hi - r->crossing.lo),
                         (int32_t)(r->si_irq.lo - r->crossing.hi), (int32_t)(r->si_irq.hi - r->crossing.lo));
            }
}
