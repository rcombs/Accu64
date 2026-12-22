enum {
    DMA_PAIR_PHASE_COUNT = 250000, DMA_PAIR_ADMISSION_ARMS = 2,
    DMA_PAIR_ADMISSION_SHORT_ID = 1576, DMA_PAIR_ADMISSION_SHORT_REPEATS = 2,
    DMA_PAIR_TIMEOUT_COUNT = 1440000,
};
enum { ADMIT_FIRST, ADMIT_ISSUE, ADMIT_ACTIVE, ADMIT_DRAIN, ADMIT_BREAK, ADMIT_EVENTS };

struct dma_pair_sample {
    struct overlap_sp_sample sp;
    uint32_t status_after, rd_len, wr_len, mi;
};

struct dma_pair_admission_trial {
    struct onset_edge event[ADMIT_EVENTS];
    struct dma_pair_sample accepted, drained, checkpoint;
    uint32_t release_hi, handshake_lo, handshake_hi, first_mem, first_dram;
    uint32_t final_status, final_pc, final_mi, ack, words[5], failed;
};

struct dma_pair_admission_capture {
    struct dma_pair_geometry geometry;
    struct dma_pair_admission_trial visits[OVERLAP_REPEATS][DMA_PAIR_ADMISSION_ARMS];
};

static struct dma_pair_admission_capture pair_admission, pair_admission_short;
ACCU_SCRATCH_CHECK(overlap_admission_short, sizeof(struct dma_pair_admission_capture), 8);
ACCU_SCRATCH_CHECK(overlap_admission, sizeof(struct dma_pair_admission_capture), 8);

/* Write directly into the visit slot. A structure return and the copy
 * into the slot can call libc while the SP transfer is still active. */
static __attribute__((noinline, aligned(32))) void pair_dma_sample(
    struct dma_pair_sample *sample, uint32_t start)
{
    sample->sp.lo = TICKS_READ() - start;
    sample->sp.status = *sp_status;
    sample->sp.pc = *sp_pc;
    sample->sp.dram_before = sp_regs[1];
    sample->sp.mem = sp_regs[0];
    sample->sp.dram_after = sp_regs[1];
    sample->rd_len = sp_regs[2];
    sample->wr_len = sp_regs[3];
    sample->status_after = *sp_status;
    sample->mi = *mi_interrupt;
    sample->sp.hi = TICKS_READ() - start;
}

static bool pair_admission_run(const struct dma_pair_geometry *g,
                               struct dma_pair_admission_trial *t, bool autonomous)
{
    const uint32_t initial_dp = dpc[DPC_CURRENT];
    accu_dma_pair_admission_stage(g, autonomous);
    uint32_t start = TICKS_READ();
    accu_rsp_yield_start(RSP_GFX_ENTRY, false);
    t->release_hi = TICKS_READ() - start;

    uint32_t previous = 0, last_unaccepted = 0, last_busy = 0, last_no_irq = 0;
    /* A runtime time conversion reloads RDK's console type on each pass.
     * Its cache line can alias the visit's live edge flags and repeatedly
     * refill from RDRAM during this otherwise resident completion poll. */
    while (TICKS_READ() - start < DMA_PAIR_TIMEOUT_COUNT) {
        uint32_t lo = TICKS_READ() - start;
        uint32_t status = *sp_status;
        uint32_t hi = TICKS_READ() - start;
        const bool first = status & SP_STATUS_SIG1, issued = status & SP_STATUS_SIG2;
        const bool busy = status & SP_STATUS_DMA_BUSY;
        if (first && !t->event[ADMIT_FIRST].hi) {
            t->event[ADMIT_FIRST] = (struct onset_edge){previous, hi, status};
            if (!autonomous) {
                t->first_mem = sp_regs[0];
                t->first_dram = sp_regs[1];
                t->handshake_lo = TICKS_READ() - start;
                *sp_status = SP_WSTATUS_SET_SIG0;
                dma_barrier();
                t->handshake_hi = TICKS_READ() - start;
            }
        }

        if (issued && !t->event[ADMIT_ISSUE].hi)
            t->event[ADMIT_ISSUE] = (struct onset_edge){previous, hi, status};
        if (first && busy) {
            last_busy = lo;
            if (!t->event[ADMIT_ACTIVE].hi) {
                t->event[ADMIT_ACTIVE] = (struct onset_edge){last_unaccepted, hi, status};
                pair_dma_sample(&t->accepted, start);
            }
        } else if (t->event[ADMIT_ACTIVE].hi && !t->event[ADMIT_DRAIN].hi) {
            t->event[ADMIT_DRAIN] = (struct onset_edge){last_busy, hi, status};
            pair_dma_sample(&t->drained, start);
        } else if (!issued) {
            last_unaccepted = lo;
        }

        if (hi >= DMA_PAIR_PHASE_COUNT && !t->checkpoint.sp.hi)
            pair_dma_sample(&t->checkpoint, start);
        if (first && (status & 0xfu) == 3u) {
            uint32_t irq_lo = TICKS_READ() - start;
            t->final_mi = *mi_interrupt;
            if (t->final_mi & MI_SP) {
                t->event[ADMIT_BREAK] = (struct onset_edge){last_no_irq, TICKS_READ() - start, status};
                break;
            }
            last_no_irq = irq_lo;
        } else {
            /* A fresh IRQ-on-BREAK cannot precede HALT/BROKE. */
            last_no_irq = lo;
        }
        previous = lo;
    }

    if (!t->event[ADMIT_BREAK].hi) {
        t->failed |= 1;
        return false;
    }
    if (!t->checkpoint.sp.hi) {
        while (TICKS_READ() - start < DMA_PAIR_PHASE_COUNT) {}
        pair_dma_sample(&t->checkpoint, start);
    }
    t->final_status = *sp_status;
    t->final_pc = *sp_pc;
    *sp_status = SP_WSTATUS_CLEAR_INTR;
    dma_barrier();
    t->ack = *mi_interrupt;

    if (!autonomous && (t->first_mem || t->first_dram != g->dmem_end))
        t->failed |= 2;
    if (!t->event[ADMIT_FIRST].hi || !t->event[ADMIT_ISSUE].hi ||
        !t->event[ADMIT_ACTIVE].hi || !t->event[ADMIT_DRAIN].hi ||
        t->event[ADMIT_ACTIVE].hi >= t->event[ADMIT_DRAIN].lo)
        t->failed |= 4;
    if (t->event[ADMIT_ACTIVE].hi &&
        ((t->accepted.sp.mem & 0x1000u) == 0 ||
         (t->accepted.rd_len & 0xff800000u) != 0xff800000u ||
         !(t->accepted.status_after & SP_STATUS_DMA_BUSY)))
        t->failed |= 8;

    if (t->event[ADMIT_DRAIN].hi &&
        (t->drained.sp.mem != 0x13f0 || t->drained.sp.dram_before != g->imem_end ||
         t->drained.sp.dram_after != g->imem_end || t->drained.rd_len != 0xff800ff8u ||
         t->drained.wr_len != 0xff800ff8u))
        t->failed |= 16;
    if (!accu_dma_pair_payload(t->words) || t->final_pc != g->pc ||
        (t->final_status & 0x3cfu) != 0x343u ||
        sp_regs[0] != 0x13f0 || sp_regs[1] != g->imem_end ||
        sp_regs[2] != 0xff800ff8u || sp_regs[3] != 0xff800ff8u)
        t->failed |= 32;

    if ((t->final_mi & MI_DP) || (t->ack & (MI_DP | MI_SP)) ||
        dpc[DPC_CURRENT] != initial_dp || (dpc[DPC_STATUS] & DPC_BUSY))
        t->failed |= 64;
    return true;
}

/* Compare the wrapping read against the sequential case. The admission question
 * is whether the second request can enter while the first still owns the engine.
 * Final payload alone cannot distinguish queuing from serial issue. */
static void score_pair_admission(struct accu_result *result,
                                 const struct dma_pair_admission_capture *capture, unsigned repeats)
{
    if (result->kind != ACCU_EQUAL || get_tv_type() != TV_NTSC)
        return;
    for (unsigned n = 0; n < repeats; ++n) {
        const struct dma_pair_admission_trial *const cpu = &capture->visits[n][0];
        const struct dma_pair_admission_trial *const rsp = &capture->visits[n][1];
        const struct onset_edge *const host = cpu->event, *const autonomous = rsp->event;

        const int32_t accepted = autonomous[ADMIT_ACTIVE].lo - rsp->release_hi;
        const int32_t drained = autonomous[ADMIT_DRAIN].lo - rsp->release_hi;
        (void)accu_timing_overlaps(accepted, autonomous[ADMIT_ACTIVE].hi, 122660, 123060);
        (void)accu_timing_overlaps(drained, autonomous[ADMIT_DRAIN].hi, 245460, 245780);
        (void)accu_timing_overlaps(autonomous[ADMIT_DRAIN].lo - autonomous[ADMIT_ACTIVE].hi,
                                   autonomous[ADMIT_DRAIN].hi - autonomous[ADMIT_ACTIVE].lo, 122540, 122980);
        (void)accu_timing_overlaps(drained - (int32_t)host[ADMIT_DRAIN].hi,
                                  (int32_t)autonomous[ADMIT_DRAIN].hi -
                                      (int32_t)(host[ADMIT_DRAIN].lo - cpu->release_hi), -600, 85);
    }
}

__attribute__((cold)) static void dma_pair_admission(struct accu_result *result,
                                                       struct dma_pair_admission_capture *report,
                                                       struct dma_pair_admission_capture *capture, unsigned repeats)
{
    memset(report, 0, sizeof *report);
    memset(capture, 0, sizeof *capture);
    owned_si = owned_dp = owned_sp = owned_vi = owned_ai = dp_inflight = false;
    if ((dpc[DPC_STATUS] & DPC_BUSY) || (*mi_interrupt & MI_DP) || *ai || (ai[2] & AI_FIFO)) {
        accu_skip(result, 2);
        return;
    }

    if (!accu_overlap_sp_claim(result))
        return;
    owned_sp = true;
    accu_on_cleanup(restore_dma_pair_overlap);
    if (!accu_dma_pair_admission_prepare(&capture->geometry)) {
        accu_exact(result, 1, 0);
        return;
    }
    uint32_t sr;
    __asm__ volatile("mfc0 %0,$12" : "=r"(sr));
    __asm__ volatile("mtc0 %0,$12; nop; nop; nop" :: "r"(sr & ~1u) : "memory");
    configure_vi();
    vi[10] = 0;
    dma_barrier();

    if (!wait_line(PHASE) || !wait_line(2)) {
        accu_exact(result, 1, 0);
        return;
    }
    vi[0] = 0;
    dma_barrier();

    uint32_t failed = 0;
    for (unsigned n = 0; n < repeats; ++n) {
        for (unsigned i = 0; i < DMA_PAIR_ADMISSION_ARMS; ++i) {
            unsigned arm = i ^ (n & 1);
            struct dma_pair_admission_trial *t = &capture->visits[n][arm];
            const bool complete = pair_admission_run(&capture->geometry, t, arm != 0);
            failed |= t->failed << (arm * 8);
            if (!complete)
                goto done;
        }
    }
done:
    accu_exact(result, failed, 0);
    score_pair_admission(result, capture, repeats);
    *report = *capture;
}

static void dma_pair_admission_case(struct accu_result *result)
{
    dma_pair_admission(result, &pair_admission,
                       (void *)ACCU_SCRATCH(overlap_admission), OVERLAP_REPEATS);
}

static void dma_pair_admission_short(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    /* Preserve the qualified D-cache indices while polling both DMA legs. */
    dma_pair_admission(result, &pair_admission_short,
                       (void *)ACCU_SCRATCH(overlap_admission_short), DMA_PAIR_ADMISSION_SHORT_REPEATS);
}

void accu_pair_admission_report(unsigned id, const struct accu_result *result,
                                struct text_chunk *chunk, overlap_text_line emit)
{
    if (result->kind == ACCU_SKIPPED || result->kind == ACCU_PENDING)
        return;
    const struct dma_pair_admission_capture *const capture =
        id == DMA_PAIR_ADMISSION_SHORT_ID ? &pair_admission_short : &pair_admission;
    for (unsigned n = 0; n < OVERLAP_REPEATS; ++n) {
        for (unsigned arm = 0; arm < DMA_PAIR_ADMISSION_ARMS; ++arm) {
            const struct dma_pair_admission_trial *t = &capture->visits[n][arm];
            if (!t->release_hi && !t->failed)
                continue;
            emit(chunk, "ACCU64/1 DMACHAIN %u %u %u %02x %06x %06x %06x %u %u %u %04x %06x %03x %03x %02x %02x\n",
                 id, n, arm, t->failed, capture->geometry.source,
                 capture->geometry.dmem_end, capture->geometry.imem_end, t->release_hi,
                 t->handshake_lo, t->handshake_hi, t->first_mem, t->first_dram,
                 t->final_status, t->final_pc, t->final_mi, t->ack);
            emit(chunk, "ACCU64/1 DMACHAINWORDS %u %u %u %08x %08x %08x %08x %08x\n",
                 id, n, arm, t->words[0], t->words[1], t->words[2], t->words[3], t->words[4]);
            for (unsigned i = 0; i < ADMIT_EVENTS; ++i) {
                const struct onset_edge *e = &t->event[i];
                if (e->hi)
                    emit(chunk, "ACCU64/1 DMACHAINEDGE %u %u %u %u %u %u %03x\n",
                         id, n, arm, i, e->lo, e->hi, e->status);
            }
            const struct dma_pair_sample *const samples[] = {&t->accepted, &t->drained, &t->checkpoint};
            for (unsigned i = 0; i < sizeof samples / sizeof *samples; ++i) {
                const struct dma_pair_sample *s = samples[i];
                if (!s->sp.hi)
                    continue;
                emit_sp(id, n, arm, i, &s->sp, chunk, emit);
                emit(chunk, "ACCU64/1 DMACHAINSTATE %u %u %u %u %03x %08x %08x %02x\n",
                     id, n, arm, i, s->status_after, s->rd_len, s->wr_len, s->mi);
            }
        }
    }
}
