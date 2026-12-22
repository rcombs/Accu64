enum { OWN_MAGIC = 0x53505731, OWN_DPC_MAGIC = 0x53505732, OWN_ADDRESS = SHORT_REMOTE + 0x40, OWN_LOCAL = 0x180 };
enum { OWN_CPU_LAST, OWN_SP_LAST, OWN_DPC_LAST, OWN_ORDERS };
enum { OWN_SHORT, OWN_SETTLED, OWN_GAPS };

struct own_event { uint32_t open, offer, last_busy, closed; };
struct own_plan {
    uint32_t source, first, last;
    struct own_event event[3];
    uint32_t middle;
};
struct own_row {
    struct rc_row race;
    uint32_t order, gap, tag0, tag1;
    struct own_event event[2];
};

struct own_dpc_row { struct own_row core; struct own_event middle; };

#define OWN_PLAN (*(struct own_plan *)((uint8_t *)&LIVE + sizeof LIVE))

extern const uint32_t accu_short_previous[], accu_short_previous_end[];

static const uint16_t own_cuts[] = {48, 88, 92, 94, 98, 140};
enum { OWN_CUTS = sizeof own_cuts / sizeof *own_cuts,
       OWN_TWO_ORDERS = 2, OWN_CROSSOVER_CUTS = 2 };
static const uint16_t own_dpc_cuts[] = {88, 92, 94, 98};

_Static_assert(sizeof LIVE == OWN_SOURCE &&
    sizeof LIVE + offsetof(struct own_plan, event) == OWN_STAMPS &&
    sizeof LIVE + offsetof(struct own_plan, middle) == OWN_MIDDLE &&
    sizeof LIVE + sizeof(struct own_plan) <= ACCU_cache_pressure_live_BYTES &&
    offsetof(struct packet, rows) + 2 * OWN_ORDERS * OWN_GAPS * (OWN_CUTS * 3 + 8) *
        sizeof(struct own_dpc_row) <= ACCU_probe_packet_BYTES &&
    OWN_LOCAL > PRIME_LOCAL + 8 && OWN_LOCAL + 8 < PCR_LOCAL - 4,
    "SPW1 scratch and evidence layout");

static unsigned own_arm(unsigned client, unsigned gap, unsigned lead)
{
    /* Low two bits select the client. The SP and DPC leads allow
       for observation of DMA_BUSY and terminal CURRENT. */
    const unsigned age = (gap == OWN_SHORT ? 48 : 224) + lead + 12 * (client == OWN_SP_LAST) +
                         12 * (client == OWN_DPC_LAST);
    return 4 * age + client;
}

static unsigned own_trial(struct own_row *row, struct own_event *middle)
{
    struct rc_row *const r = &row->race;
    struct row *const b = &r->base;
    b->mode = r->role == RC_CPU ? DRY : READ8;
    b->tag = CLEAN;
    rc_worker(r->tap);
    const uint32_t instruction = r->role == RC_SP ? 0x02203025u : *accu_short_packet_load;
    accu_install_code((void *)CPU_PC(accu_short_packet_load), &instruction, sizeof instruction);
    if (middle) {
        dpc[0] = COMMAND;
        dpc[1] = COMMAND;
        dma_barrier();
        const uint32_t start = TICKS_READ();
        while (!parked() && TICKS_READ() - start < TICKS_FROM_MS(2)) {}
    }
    if (!stage(b->mode, SHORT_REMOTE, true))
        return BAD_SETUP;
    dmem[OWN_LOCAL / 4] = dmem[OWN_LOCAL / 4 + 1] = GUARD;
    sp[0] = OWN_LOCAL;
    sp[1] = OWN_ADDRESS;
    if (middle)
        dpc[0] = OWN_ADDRESS;
    dma_barrier();
    LIVE = (struct live){.clock = {
        .address = (uintptr_t)cached(SHORT_DEMAND), .seed = (uintptr_t)cached(SHORT_ALIAS),
        .entry = CPU_PC(accu_short_packet_sled_end) - 4 * b->slots,
        .release_word = SP_WSTATUS_CLEAR_HALT, .expect_irq = 1,
    }, .release_pc = CPU_PC(accu_short_packet_release), .timeout_pc = CPU_PC(accu_short_packet_timeout)};
    const unsigned first = middle ? (row->order + 1 + b->visit) % OWN_ORDERS : row->order ^ 1;
    const unsigned second = (row->order + 2 - b->visit) % OWN_ORDERS;
    OWN_PLAN = (struct own_plan){.source = (uintptr_t)ram(OWN_ADDRESS),
        .first = own_arm(first, row->gap, middle ? 192 : 140),
        .middle = middle ? own_arm(second, row->gap, 96) : 0,
        .last = own_arm(row->order, row->gap, 0)};
    b->before = sp_state();
    b->ri_before = *ri;
    unsigned (*const sampler)(struct pcr_clock *, void *) = CODE;
    const unsigned error = sampler(&LIVE.clock, CODE);
    b->clock = LIVE.clock;
    b->prime = LIVE.prime;
    r->bank_lo = LIVE.bank_lo;
    r->bank_hi = LIVE.bank_hi;
    r->ri_lo = LIVE.ri_lo;
    r->ri_hi = LIVE.ri_hi;
    row->event[0] = OWN_PLAN.event[0];
    row->event[1] = OWN_PLAN.event[middle ? 2 : 1];
    if (middle)
        *middle = OWN_PLAN.event[1];
    if (error || !(b->clock.cause & 0x400))
        return BAD_PHASE | BAD_IRQ;

    b->mi_lo = TICKS_READ();
    b->pending = *mi_interrupt;
    b->mi_hi = TICKS_READ();
    b->ri_after = *ri;
    b->after = sp_state();
    row->tag0 = dmem[OWN_LOCAL / 4];
    row->tag1 = dmem[OWN_LOCAL / 4 + 1];
    if (r->tap)
        r->word = dmem[PCR_RSP_POLL_COUNT / 4];
    else
        b->polls = dmem[PCR_RSP_POLL_COUNT / 4];
    for (unsigned i = 0; i < 4; ++i)
        b->dpc[i] = dpc[i];
    *sp_status = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_BROKE | SP_WSTATUS_CLEAR_INTR;
    dma_barrier();
    b->ack = *mi_interrupt;

    const struct pcr_clock *const c = &b->clock;
    unsigned flags = 0;
    if ((r->ri_lo & BANK) || !(r->ri_hi & BANK) || !(r->ri_hi & b->ri_after & RI_ENABLE) ||
        r->bank_hi - r->bank_lo >= 112 || c->release_lo - r->bank_hi < ROW_RELEASE_AGE ||
        c->release_lo - r->bank_hi > ROW_RELEASE_AGE + 16 ||
        row->event[1].open - row->event[0].closed >= ROW_RELEASE_AGE ||
        (middle && (middle->open - row->event[0].closed >= ROW_RELEASE_AGE ||
                    row->event[1].open - middle->closed >= ROW_RELEASE_AGE)) ||
        c->release_lo - row->event[1].closed >= ROW_RELEASE_AGE ||
        c->load_lo - c->release_hi < b->slots / 2 ||
        c->load_lo - c->release_hi > b->slots / 2 + 24)
        flags |= BAD_PHASE;
    if ((b->before.status & 15) != 1 || (b->after.status & 15) != 3 ||
        b->after.pc != RSP_PC(accu_short_packet_rsp_break) + 4 ||
        (b->mode == READ8 && (b->after.mem != PCR_LOCAL + 8 || b->after.dram != SHORT_REMOTE + 8)))
        flags |= BAD_SP;
    if ((b->pending & (MI_DP | MI_SP)) != MI_SP || b->ack & (MI_DP | MI_SP))
        flags |= BAD_IRQ;
    const bool cpu = r->role != RC_SP;
    if ((c->tag_before & 0xffffffc0u) != tag(SHORT_ALIAS) ||
        (c->tag_after & 0xffffffc0u) != tag(cpu ? SHORT_DEMAND : SHORT_ALIAS))
        flags |= BAD_CACHE;
    if (c->value != (cpu ? CPU_WORD ^ SHORT_DEMAND : (uintptr_t)cached(SHORT_DEMAND)) ||
        b->prime.source != ~PRIME_WORD || b->prime.demand != (CPU_WORD ^ SHORT_DEMAND) ||
        row->tag0 != (middle ? 0 : PRIME_WORD) || row->tag1 != ~PRIME_WORD ||
        (r->tap && r->word != local_word(0) && r->word != source_word(0)) ||
        (!r->tap && !b->mode && b->polls) || !data_ok(b->mode, SHORT_REMOTE))
        flags |= BAD_DATA;
    if (middle ? (b->dpc[0] != OWN_ADDRESS || b->dpc[1] != OWN_ADDRESS + 8 ||
                  b->dpc[2] != OWN_ADDRESS + 8 || (b->dpc[3] & DP_ACTIVE)) : !parked())
        flags |= BAD_DP;
    return flags;
}

static unsigned own_count(bool mapped)
{
    const unsigned cuts = mapped ? sizeof own_dpc_cuts / sizeof *own_dpc_cuts : OWN_CUTS;
    return 2 * (mapped ? OWN_ORDERS : OWN_TWO_ORDERS) * OWN_GAPS * (cuts * RC_ROLES + 2 * OWN_CROSSOVER_CUTS);
}

static void run_previous(struct accu_result *result, bool mapped)
{
    const unsigned offset = 4 * (accu_short_packet_original_primer - accu_short_packet_cpu);
    const size_t bytes = 4 * (accu_short_previous_end - accu_short_previous);
    if (offset + bytes > ACCU_cache_pressure_code_BYTES) {
        REPORT.flags = BAD_SETUP;
        goto done;
    }
    const uint32_t warm = 0x24a80000u | ACCU_cache_pressure_code_BYTES;
    accu_install_code((uint8_t *)CODE + offset, accu_short_previous, bytes);
    accu_install_code((void *)CPU_PC(accu_short_packet_warm_limit), &warm, sizeof warm);
    rc_seed_source();
    /* A mapped predecessor reads a single NOP qword. All three
       clients access that same qword, including its ignored low word. */
    ram(OWN_ADDRESS)[0] = mapped ? 0 : PRIME_WORD;
    ram(OWN_ADDRESS)[1] = ~PRIME_WORD;
    dma_barrier();

    const unsigned orders = mapped ? OWN_ORDERS : OWN_TWO_ORDERS;
    const uint16_t *const cuts = mapped ? own_dpc_cuts : own_cuts;
    const unsigned per_visit = own_count(mapped) / 2;
    const unsigned primary = per_visit - orders * OWN_GAPS * 2 * OWN_CROSSOVER_CUTS;
    for (unsigned visit = 0; visit < 2; ++visit)
        for (unsigned i = 0; i < per_visit; ++i) {
            const unsigned index = visit ? per_visit - 1 - i : i;
            uint8_t *const bytes = (uint8_t *)REPORT.rows + REPORT.stride * REPORT.complete++;
            struct own_row *const row = (void *)bytes;
            struct own_event *const middle = mapped ? &((struct own_dpc_row *)bytes)->middle : NULL;
            const bool word = index >= primary;
            const unsigned variant = word ? (index - primary) / 2 : index / RC_ROLES;
            const unsigned cut = variant / (orders * OWN_GAPS);
            *row = (struct own_row){
                .race.base = {.visit = visit, .place = 1, .phase = cut,
                              .slots = word ? 92 + 2 * cut : cuts[cut]},
                .race.role = word ? RC_SP + (index & 1) : index % RC_ROLES,
                .race.tap = word ? 22 : 0,
                .order = variant % orders, .gap = variant / orders % OWN_GAPS,
            };
            if (middle)
                *middle = (struct own_event){0};
            row->race.base.flags = own_trial(row, middle);
            REPORT.flags |= row->race.base.flags;
            if (row->race.base.flags & (BAD_SETUP | BAD_SP | BAD_IRQ | BAD_DP))
                goto done;
        }
done:
    accu_exact(result, REPORT.flags, 0);
    if (!REPORT.flags)
        accu_exact(result, REPORT.complete, REPORT.expected);
}
