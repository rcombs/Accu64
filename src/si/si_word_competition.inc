/* SLP2's settled neutral word, with independently timed RSP activity.
 * Figure 42 of US6593929B2 motivates the two proxies. An END read and
 * an SP local data read witness visibility, rather than hardware latch
 * nodes. Neither proxy is treated as a pure bus transaction. */
enum {
    SLW_WITNESS_FORWARD = 0x20, SLW_WITNESS_REVERSE,
    SLW_COMMAND_FORWARD, SLW_COMMAND_REVERSE, SLW_DATA_FORWARD, SLW_DATA_REVERSE,
    SLW_IMEM_FORWARD, SLW_IMEM_REVERSE, SLW_LOCAL_FORWARD, SLW_LOCAL_REVERSE,
    SLW_MAGIC = 0x534c5731, /* SLW1 */
    SLW_ROWS = 420, SLW_DATA = SLW_RSP_DATA,
    SLW_OLD_END = 0x1bb400, SLW_NEW_END = SLW_OLD_END + 8,
    SLW_FREEZE = 2, SLW_SET_FREEZE = 8, SLW_CLEAR_FREEZE = 4,
    SLW_BAD_SP = 64, SLW_BAD_DP = 128, SLW_BAD_WITNESS = 256,
};
enum { SLW_IDLE, SLW_SHAM, SLW_END, SLW_DMA_HIT, SLW_DMA_MISS };
enum {
    SLW_CUT, SLW_REPLY, SLW_IO, SLW_IRQ, SLW_TAP_PC, SLW_END_READ, SLW_BUSY_READ, SLW_DATA_READ,
    SLW_LOCAL_DATA, SLW_LOCAL_BUSY,
};
#define SLW_GUARD UINT32_C(0x82c1ab57)
#define SLW_OLD UINT32_C(0x5eedab83)
#define SLW_NEW UINT32_C(0xa65cb972)
#define SLW_RAM ((volatile uint32_t *)UncachedAddr(ACCU_SCRATCH(dcr_source) + 8))

struct slw_plan {
    uint16_t runway;
    uint8_t launch, competitor;
    uint8_t arm, nops;
    uint16_t post;
};

struct slw_live {
    struct slr_trace time;
    uint32_t release[2], primer, command;
};

struct slw_row {
    struct slw_plan plan;
    struct slr_row si;
    uint32_t release[2], sp, sp_pc, sp_mem, sp_ram;
    uint32_t local[2], end, dpc_status, marker, finish[2], rsp_sample;
};

struct slw_packet {
    uint32_t magic, version, profile, expected, count, flags, stride, origin;
    uint32_t elapsed, tag, starting_status, offer_pc, probe_pc, rsp_offer, ram;
    uint32_t saved[WORDS];
    struct slw_row rows[SLW_ROWS];
};

#define SLW_PACKET (*(struct slw_packet *)ACCU_SCRATCH(probe_packet))
static volatile uint32_t *const slw_dmem = (void *)0xa4000000;
static volatile uint32_t *const slw_imem = (void *)0xa4001000;
static volatile uint32_t *const slw_pc = (void *)0xa4080000;
extern const uint32_t slw_rsp[], slw_rsp_argument[], slw_rsp_offer[], slw_rsp_break[], slw_rsp_end[];
extern const uint32_t slw_rsp_commands[], slw_witness_load[], slw_rsp_branch[], slw_rsp_tap[], slw_rsp_taps[], slw_rsp_marker[];
extern const uint32_t slw_save_gprs[], slw_restore_gprs[];

_Static_assert(sizeof(struct slw_plan) == 8 &&
               offsetof(struct slw_live, release) == SLW_RELEASE_LO &&
               offsetof(struct slw_live, primer) == SLW_PRIMER &&
               offsetof(struct slw_live, command) == SLW_COMMAND &&
               sizeof(struct slw_packet) <= SLR_CALLER - (ACCU_SCRATCH_BASE + ACCU_probe_packet_OFFSET) &&
               4 * (SLW_RSP_SLED + SLW_RSP_POST_SLED + 12) < SLW_RSP_SAVE_PC &&
               SLW_RSP_SAVE_PC + 5 * 4 <= (SLR_IMEM & 0xfff),
               "SLW1 packet and resident RSP image are separate from SLP2");

static bool slw_dma(unsigned competitor)
{
    return competitor == SLW_DMA_HIT || competitor == SLW_DMA_MISS;
}

static unsigned slw_rsp_offset(const uint32_t *pc)
{
    return 4 * (pc - slw_rsp);
}

static void slw_unfreeze(void)
{
    if (dpc[DPC_STATUS] & START_VALID)
        dpc[DPC_END] = dpc[DPC_START];
    dma_barrier();
    dpc[DPC_STATUS] = SLW_CLEAR_FREEZE;
    dma_barrier();
}

static bool slw_stage(const struct slw_plan *plan)
{
    owner.staged = true;
    slw_unfreeze();
    dpc[DPC_START] = SLW_OLD_END;
    dpc[DPC_END] = SLW_OLD_END;
    dma_barrier();
    if (dpc[DPC_CURRENT] != SLW_OLD_END || (dpc[DPC_STATUS] & DPC_BUSY))
        return false;
    dpc[DPC_STATUS] = SLW_SET_FREEZE;
    dpc[DPC_START] = SLW_NEW_END;
    dma_barrier();
    if ((dpc[DPC_STATUS] & (1 | SLW_FREEZE | DPC_BUSY)) != (SLW_FREEZE | START_VALID) ||
        dpc[DPC_END] != SLW_OLD_END || dpc[DPC_START] != SLW_NEW_END)
        return false;

    const bool dma = slw_dma(plan->competitor);
    *SP_DMA_SPADDR = SLW_DATA;
    *SP_DMA_RAMADDR = (uintptr_t)SLW_RAM & 0x1fffffffu;
    slw_dmem[SLW_DATA / 4 - 1] = slw_dmem[SLW_DATA / 4 + 2] = SLW_GUARD;
    slw_dmem[SLW_DATA / 4] = SLW_OLD;
    slw_dmem[SLW_DATA / 4 + 1] = ~SLW_OLD;
    slw_dmem[SLW_RSP_MARKER / 4] = 0;
    slw_dmem[SLW_RSP_SAMPLE / 4] = SLW_GUARD;
    slw_dmem[SLW_RSP_ARGUMENT / 4] = dma ? 7 : SLW_NEW_END;
    const unsigned opcode = dma ? 2 : plan->competitor == SLW_END;
    slw_imem[slw_rsp_offer - slw_rsp] = slw_rsp_commands[opcode];
    if (plan->arm >= SLW_LOCAL_DATA) {
        const unsigned displacement = slw_rsp_tap - slw_rsp_branch - 1 - plan->post;
        slw_imem[slw_rsp_branch - slw_rsp] = 0x10000000u | displacement;
        slw_imem[slw_rsp_tap - slw_rsp] = slw_rsp_taps[plan->arm == SLW_LOCAL_BUSY];
    } else {
        slw_imem[slw_rsp_branch - slw_rsp] = *slw_rsp_branch;
    }
    *slw_pc = slw_rsp_offset(slw_rsp_argument) - 4 * plan->runway;
    *SP_STATUS = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_BROKE | SP_WSTATUS_CLEAR_INTR |
                 SP_WSTATUS_CLEAR_INTR_BREAK | SP_WSTATUS_CLEAR_SSTEP;
    dma_barrier();
    return !(*SP_DMA_BUSY | *SP_DMA_FULL);
}

static bool slw_finish_sp(struct slw_row *r)
{
    r->finish[0] = TICKS_READ();
    do {
        r->sp = *SP_STATUS;
        if ((r->sp & SP_STATUS_HALTED) && !(*SP_DMA_BUSY | *SP_DMA_FULL)) {
            r->finish[1] = TICKS_READ();
            return true;
        }
    } while (TICKS_READ() - r->finish[0] < TICKS_FROM_MS(10));
    return false;
}

/* Preserve the three scalar registers independently of all measured
   launches. The SP/video claim already saves the displaced memory and PC. */
static bool slw_registers(bool restore)
{
    struct slw_row wait;
    *SP_STATUS = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_INTR_BREAK |
                 SP_WSTATUS_CLEAR_BROKE | SP_WSTATUS_CLEAR_INTR | SP_WSTATUS_CLEAR_SSTEP;
    if (!slw_finish_sp(&wait))
        return false;
    const uint32_t *const code = restore ? slw_restore_gprs : slw_save_gprs;
    for (unsigned i = 0; i < 5; ++i)
        slw_imem[SLW_RSP_SAVE_PC / 4 + i] = code[i];
    *slw_pc = SLW_RSP_SAVE_PC;
    dma_barrier();
    *SP_STATUS = SP_WSTATUS_CLEAR_HALT;
    dma_barrier();
    if (!slw_finish_sp(&wait) || !(wait.sp & SP_STATUS_BROKE) || *slw_pc != SLW_RSP_SAVE_PC + 16)
        return false;
    owner.rsp_saved = !restore;
    return true;
}

static unsigned slw_check_rsp(struct slw_row *r)
{
    const bool dma = slw_dma(r->plan.competitor);
    const bool cmd = r->plan.competitor == SLW_END;
    const bool idle = r->plan.competitor == SLW_IDLE;
    const uint32_t data = dma ? SLW_NEW : SLW_OLD;
    const uint32_t expected_end = cmd ? SLW_NEW_END : SLW_OLD_END;
    const unsigned expected_rsp_pc = idle ? slw_rsp_offset(slw_rsp_argument) - 4 * r->plan.runway :
                                            slw_rsp_offset(slw_rsp_break) + 4;
    unsigned flags = 0;
    r->sp_pc = *slw_pc;
    r->sp_mem = *SP_DMA_SPADDR;
    r->sp_ram = *SP_DMA_RAMADDR;
    r->marker = slw_dmem[SLW_RSP_MARKER / 4];
    r->rsp_sample = slw_dmem[SLW_RSP_SAMPLE / 4];
    r->local[0] = slw_dmem[SLW_DATA / 4];
    r->local[1] = slw_dmem[SLW_DATA / 4 + 1];
    r->end = dpc[DPC_END];
    r->dpc_status = dpc[DPC_STATUS];
    if (r->marker != (idle ? 0 : SLW_RSP_TAG) || r->sp_pc != expected_rsp_pc ||
        !!(r->sp & SP_STATUS_BROKE) == idle || (*mi & 1u) ||
        (dma && (r->sp_mem != SLW_DATA + 8 || r->sp_ram != ((uintptr_t)SLW_RAM & 0x1fffffffu) + 8)) ||
        r->local[0] != data || r->local[1] != ~data ||
        slw_dmem[SLW_DATA / 4 - 1] != SLW_GUARD || slw_dmem[SLW_DATA / 4 + 2] != SLW_GUARD)
        flags |= SLW_BAD_SP;
    if (r->end != expected_end || dpc[DPC_START] != SLW_NEW_END || dpc[DPC_CURRENT] != expected_end ||
        (r->dpc_status & (1 | SLW_FREEZE | DPC_BUSY)) != (SLW_FREEZE | (cmd ? 0 : START_VALID)) ||
        (*mi & 0x20u))
        flags |= SLW_BAD_DP;
    if (SLW_RAM[-1] != SLW_GUARD || SLW_RAM[0] != SLW_NEW || SLW_RAM[1] != ~SLW_NEW ||
        SLW_RAM[2] != SLW_GUARD)
        flags |= BAD_WORD;
    if (r->plan.arm == SLW_LOCAL_DATA ? (r->rsp_sample != SLW_NEW && r->rsp_sample != SLW_OLD) :
        r->plan.arm == SLW_LOCAL_BUSY ? r->rsp_sample > 1 : r->rsp_sample != SLW_GUARD)
        flags |= SLW_BAD_WITNESS;
    if (r->plan.post == SLW_RSP_POST_SLED &&
        ((r->plan.arm == SLW_LOCAL_DATA && r->rsp_sample != SLW_NEW) ||
         (r->plan.arm == SLW_LOCAL_BUSY && r->rsp_sample != 0)))
        flags |= SLW_BAD_WITNESS;
    return flags;
}

static unsigned slw_measure(struct slw_packet *p, struct slw_row *r, bool cached, unsigned bytes)
{
    const struct slw_plan *const plan = &r->plan;
    const bool witness = plan->arm >= SLW_END_READ && plan->arm <= SLW_DATA_READ;
    struct slr_row *const si = &r->si;
    si->place = !cached;
    si->history = SLP_SETTLED;
    si->launch = plan->launch;
    si->nops = plan->nops;
    si->arm = plan->arm == SLW_REPLY ? SLP_COUNTED : plan->arm == SLW_IO ? SLP_STATUS_TAP :
              plan->arm == SLW_IRQ ? SLP_MI_TAP : plan->arm == SLW_TAP_PC ? SLP_TAP_CUT : SLP_OFFER;
    slp_install(si->arm, cached, bytes, witness ? *slw_witness_load : 0);
    if (!slw_stage(plan))
        return BAD_SETUP;

    struct slw_live live = {
        .time = {
            .worker = cached ? SLR_CACHED : SLR_IMEM,
            .train = SLR_IMEM + slp_offset(slp_reply) - 4 * si->nops,
            .age = si->history + si->launch / 2 - (cached ? SLP_CACHED_LEAD : SLP_IMEM_LEAD),
            .stagger = si->launch % 2,
            .tag = p->tag,
            .old = plan->arm == SLW_END_READ ? (uintptr_t)&dpc[DPC_END] :
                   plan->arm == SLW_DATA_READ ? (uintptr_t)&slw_dmem[SLW_DATA / 4] :
                   plan->arm == SLW_BUSY_READ ? (uintptr_t)SP_DMA_BUSY : (uintptr_t)mi,
        },
        /* DBR1's same-row and adjacent-row uncached addresses. */
        .primer = (uintptr_t)(SLW_RAM + 0x80 / 4 + (plan->competitor == SLW_DMA_MISS ? 0x800 / 4 : 0)),
        .command = plan->competitor == SLW_IDLE ? SP_WSTATUS_SET_HALT : SP_WSTATUS_CLEAR_HALT,
    };
    si->status_before = *si_status;
    si->mi_before = *mi;
    si->ri_before = *ri;
    if ((si->status_before & (DMA_BUSY | IO_BUSY | SI_IRQ)) || (si->mi_before & MI_SI))
        return BAD_SETUP;
    owner.changed = slp_store_arm(si->arm);
    const unsigned error = ((unsigned (*)(struct slw_live *))SLR_CALLER)(&live);
    si->time = live.time;
    memcpy(r->release, live.release, sizeof r->release);
    if (error || !slw_finish_sp(r))
        return BAD_SETUP;
    si->ri_after = *ri;
    if (!drain())
        return BAD_SETUP;
    unsigned flags = slp_check_row(si, p->tag, p->starting_status, p->saved, true);
    flags |= slw_check_rsp(r);
    /* The IMEM entry includes a different fetch delay after the gate.
       Qualify the RSP command against its own gate before that fetch. */
    const struct slr_trace *const t = &live.time;
    const uint32_t half = t->reference[1] - t->reference[0] - 1;
    const uint32_t release_gate = t->reference[0] + t->age + (half + t->stagger) / 2 - SLW_RELEASE_LEAD;
    const uint32_t span = live.release[1] - live.release[0];
    if (live.release[0] - release_gate > 2 || !span || span > 16)
        flags |= BAD_PHASE;

    const uint32_t value = live.time.value;
    if ((plan->arm == SLW_END_READ && value != SLW_OLD_END && value != SLW_NEW_END) ||
        (plan->arm == SLW_BUSY_READ && value > 1) ||
        (plan->arm == SLW_DATA_READ && value != SLW_OLD && value != SLW_NEW))
        flags |= SLW_BAD_WITNESS;
    if (plan->runway == 92 && plan->competitor >= SLW_END && ((plan->arm == SLW_END_READ && value != SLW_NEW_END) ||
                             (plan->arm == SLW_DATA_READ && value != SLW_NEW)))
        flags |= SLW_BAD_WITNESS;
    if (plan->runway == 275 && ((plan->arm == SLW_END_READ && value != SLW_OLD_END) ||
                              (plan->arm == SLW_DATA_READ && value != SLW_OLD)))
        flags |= SLW_BAD_WITNESS;
    return flags;
}

static unsigned slw_schedule(struct slw_plan *plan, unsigned parameter)
{
    static const uint16_t runway[] = {
        92, 185, 190, 195, 200, 205, 210, 214, 216, 218, 220, 222, 224, 225, 226, 227, 228, 229, 230, 235, 275,
    };
    static const uint8_t launches[] = {25, 39, 40, 43, 44, 46, 47, 61};
    static const uint8_t imem_launches[] = {25, 38, 42, 46, 64};
    static const uint8_t taps[][2] = {
        {SLW_CUT, 22}, {SLW_REPLY, 22}, {SLW_IO, 47}, {SLW_IO, 52}, {SLW_IO, 54},
        {SLW_IO, 55}, {SLW_IO, 62}, {SLW_IRQ, 47}, {SLW_IRQ, 55}, {SLW_IRQ, 62},
    };
    static const struct { uint16_t runway; uint8_t competitor; } controls[][5] = {
        {{228, SLW_IDLE}, {228, SLW_SHAM}, {219, SLW_END}, {228, SLW_END}, {231, SLW_END}},
        {{228, SLW_IDLE}, {218, SLW_DMA_HIT}, {228, SLW_DMA_HIT}, {228, SLW_DMA_MISS}, {232, SLW_DMA_HIT}},
        {{264, SLW_IDLE}, {264, SLW_END}, {264, SLW_DMA_HIT}, {264, SLW_DMA_MISS}, {268, SLW_DMA_HIT}},
    };
    _Static_assert((sizeof runway / sizeof *runway) * 12 <= SLW_ROWS &&
                   sizeof launches * ((sizeof controls[0] / sizeof *controls[0]) *
                                      (sizeof taps / sizeof *taps) + 2) <= SLW_ROWS &&
                   sizeof imem_launches <= sizeof launches, "SLW1 visit capacity");
    unsigned n = 0;
    if (parameter <= SLW_WITNESS_REVERSE) {
        for (unsigned i = 0; i < sizeof runway / sizeof *runway; ++i) {
            for (unsigned mode = SLW_IDLE; mode <= SLW_DMA_MISS; ++mode) {
                plan[n++] = (struct slw_plan){runway[i], 44, mode, SLW_CUT, 22, 0};
                if (mode == SLW_END || mode == SLW_IDLE || mode == SLW_SHAM)
                    plan[n++] = (struct slw_plan){runway[i], 44, mode, SLW_END_READ, 22, 0};
                if (slw_dma(mode)) {
                    plan[n++] = (struct slw_plan){runway[i], 44, mode, SLW_BUSY_READ, 22, 0};
                    plan[n++] = (struct slw_plan){runway[i], 44, mode, SLW_DATA_READ, 22, 0};
                }
            }
        }
    } else if (parameter >= SLW_LOCAL_FORWARD) {
        static const uint16_t candidates[] = {189, 195, 205, 218, 225};
        static const uint8_t post[] = {0, 2, 4, 6, 8, 10, 12, 13, 14, 15, 16, 17, 18, 19, 20, 24, 32, 64};
        _Static_assert((sizeof candidates / sizeof *candidates) * sizeof post * 4 <= SLW_ROWS,
                       "SLW1 local visit capacity");
        for (unsigned j = 0; j < sizeof candidates / sizeof *candidates; ++j)
            for (unsigned mode = SLW_DMA_HIT; mode <= SLW_DMA_MISS; ++mode)
                for (unsigned i = 0; i < sizeof post; ++i) {
                    plan[n++] = (struct slw_plan){candidates[j], 44, mode, SLW_LOCAL_DATA, 22, post[i]};
                    plan[n++] = (struct slw_plan){candidates[j], 44, mode, SLW_LOCAL_BUSY, 22, post[i]};
                }
    } else {
        const unsigned family = (parameter - SLW_COMMAND_FORWARD) / 2;
        const uint8_t *const ages = family == 2 ? imem_launches : launches;
        const unsigned count = family == 2 ? sizeof imem_launches : sizeof launches;
        for (unsigned a = 0; a < count; ++a) {
            for (unsigned mode = 0; mode < sizeof controls[0] / sizeof *controls[0]; ++mode)
                for (unsigned tap = 0; tap < sizeof taps / sizeof *taps; ++tap)
                    plan[n++] = (struct slw_plan){controls[family][mode].runway, ages[a], controls[family][mode].competitor,
                                                 taps[tap][0], taps[tap][1], 0};
            plan[n++] = (struct slw_plan){controls[family][0].runway, ages[a], SLW_IDLE, SLW_TAP_PC, 54, 0};
            plan[n++] = (struct slw_plan){controls[family][0].runway, ages[a], SLW_IDLE, SLW_TAP_PC, 55, 0};
            if (family == 2) {
                plan[n++] = (struct slw_plan){264, ages[a], SLW_END, SLW_END_READ, 22, 0};
                plan[n++] = (struct slw_plan){264, ages[a], SLW_DMA_HIT, SLW_DATA_READ, 22, 0};
                plan[n++] = (struct slw_plan){264, ages[a], SLW_DMA_MISS, SLW_DATA_READ, 22, 0};
            }
        }
    }
    return n;
}

static void slw_sweep(struct accu_result *result, unsigned parameter)
{
    struct slw_packet *const p = &SLW_PACKET;
    accu_probe_clear_buffers(p, sizeof *p);
    p->magic = SLW_MAGIC;
    p->version = 2;
    p->profile = parameter;
    p->stride = sizeof p->rows[0];
    struct slw_plan plan[SLW_ROWS];
    p->expected = slw_schedule(plan, parameter);
    const unsigned bytes = slp_offset(slp_worker_end);
    if (!slr_prepare(result, &p->origin, &p->starting_status, p->saved, bytes, true))
        return;
    const bool cached = parameter != SLW_IMEM_FORWARD && parameter != SLW_IMEM_REVERSE;
    p->tag = p->saved[1] ^ SI_POSTED_TAG;
    p->offer_pc = cached ? SLR_CACHED + 4 * (slp_cached_store - slp_cached) : SLR_IMEM + slp_offset(slp_store);
    p->probe_pc = SLR_IMEM + slp_offset(slp_read);
    p->rsp_offer = slw_rsp_offset(slw_rsp_offer);
    p->ram = (uintptr_t)SLW_RAM & 0x1fffffffu;
    if (!slw_registers(false)) {
        accu_exact(result, SLW_BAD_SP, 0);
        return;
    }
    for (unsigned i = 0; i < (unsigned)(slw_rsp_end - slw_rsp); ++i)
        slw_imem[i] = slw_rsp[i];
    SLW_RAM[-1] = SLW_RAM[2] = SLW_GUARD;
    SLW_RAM[0] = SLW_NEW;
    SLW_RAM[1] = ~SLW_NEW;
    dma_barrier();

    const uint32_t start = TICKS_READ();
    for (unsigned i = 0; i < p->expected; ++i) {
        struct slw_row *const r = &p->rows[p->count++];
        r->plan = plan[parameter & 1 ? p->expected - 1 - i : i];
        r->si.failed = slw_measure(p, r, cached, bytes);
        p->flags |= r->si.failed;
        if (r->si.failed & (BAD_SETUP | BAD_RESTORE))
            break;
    }
    if (!slw_registers(true))
        p->flags |= BAD_RESTORE;
    p->flags |= slr_restore(p->saved, bytes);
    p->elapsed = TICKS_READ() - start;
    accu_exact(result, p->flags, 0);
    accu_probe_capture(SLR_ID, p, offsetof(struct slw_packet, rows) + p->count * sizeof p->rows[0]);
}
