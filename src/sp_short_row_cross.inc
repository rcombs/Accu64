enum { RC_MAGIC = 0x53524331 }; /* SRC1 */
enum { RC_WARM, RC_SP_COLD, RC_CPU_COLD, RC_HISTORIES,
};
enum { RC_CPU, RC_SP, RC_JOINT, RC_ROLES, RC_MARK = RC_ROLES };
static const uint16_t rc_slots[] = {40, 88, 92, 94, 98, 140};
static const uint16_t rc_marker_slots[] = {64, 72, 76, 84};
static const uint8_t rc_word_slots[] = {16, 22};
enum {
    RC_SOURCE = SHORT_REMOTE,
    RC_PHASES = sizeof rc_slots / sizeof *rc_slots,
    RC_MARKS = sizeof rc_marker_slots / sizeof *rc_marker_slots,
    RC_WORDS = sizeof rc_word_slots / sizeof *rc_word_slots,
    RC_PRIMARY = RC_PHASES * RC_HISTORIES * RC_ROLES,
    RC_WORD_ROWS = 2 * RC_HISTORIES * RC_WORDS * 2,
    RC_VISIT = RC_PRIMARY + RC_MARKS + RC_WORD_ROWS,
};

struct rc_row {
    struct row base;
    uint32_t history, role, tap, word;
    uint32_t bank_lo, bank_hi, ri_lo, ri_hi, sp_prime_hi, sp_prime_lo, cpu_prime_lo;
};

#define RC_ROWS ((struct rc_row *)REPORT.rows)

extern const uint32_t accu_short_packet_original_primer[], accu_short_packet_warm_limit[], accu_short_packet_timeout[];
extern const uint32_t accu_short_row_primer[], accu_short_row_primer_end[];

_Static_assert(offsetof(struct live, sp_first) == ROW_SP_FIRST &&
    offsetof(struct live, timeout_pc) == ROW_TIMEOUT_PC &&
    offsetof(struct live, bank_lo) == ROW_EDGE_LO &&
    offsetof(struct live, sp_prime_hi) == ROW_SP_PRIME_HI &&
    offsetof(struct live, cpu_neutral) == ROW_CPU_NEUTRAL &&
    offsetof(struct packet, rows) + 2 * RC_VISIT * sizeof(struct rc_row) + 64 <= ACCU_probe_packet_BYTES,
    "SRC1 row primer and trace layout");

static bool install_row_primer(void)
{
    const size_t length = 4 * (accu_short_row_primer_end - accu_short_row_primer);
    const unsigned offset = 4 * (accu_short_packet_original_primer - accu_short_packet_cpu);
    if (offset + length > ACCU_cache_pressure_code_BYTES)
        return false;

    /* Keep the SPC2 release, opening LW and dependent consumer at their
       existing PCs. Extend the original cache-fill loop to the new primer. */
    const uint32_t warm = 0x24a80000u | ACCU_cache_pressure_code_BYTES; /* ADDIU t0,a1,size. */
    accu_install_code((uint8_t *)CODE + offset, accu_short_row_primer, length);
    accu_install_code((void *)CPU_PC(accu_short_packet_warm_limit), &warm, sizeof warm);
    return true;
}

static void rc_worker(unsigned tap)
{
    const unsigned offer = accu_short_packet_rsp_offer - accu_short_packet_rsp;
    volatile uint32_t *const code = imem + RSP_PC(accu_short_packet_rsp_offer) / 4;
    for (unsigned instruction = 1; instruction <= 6; ++instruction)
        code[instruction] = tap ? 0 : accu_short_packet_rsp[offer + instruction];
    for (unsigned i = 0; i < RC_WORDS; ++i) {
        const unsigned slot = rc_word_slots[i];
        code[slot] = slot == tap ? 0x8c040000u | PCR_LOCAL : 0; /* LW r4,DMEM. */
        code[slot + 1] = slot == tap ? 0xac040000u | PCR_RSP_POLL_COUNT : 0;
    }
}

static unsigned rc_check(const struct rc_row *r)
{
    const struct row *const b = &r->base;
    const struct pcr_clock *const c = &b->clock;
    const bool cpu = r->role != RC_SP;
    const bool dma = b->mode == READ8;
    unsigned flags = 0;
    if (!(r->ri_lo & r->ri_hi & b->ri_after & RI_ENABLE) || (r->ri_lo & BANK) || !(r->ri_hi & BANK) ||
        ((r->ri_lo ^ r->ri_hi) | (r->ri_hi ^ b->ri_after)) & ~BANK)
        flags |= BAD_SETUP;
    if (r->bank_hi - r->bank_lo >= 112 || c->release_lo - r->bank_hi < ROW_RELEASE_AGE ||
        c->release_lo - r->bank_hi > ROW_RELEASE_AGE + 24 || c->release_hi - c->release_lo >= 16 ||
        c->release_lo - b->prime.hi > ROW_CPU_LEAD ||
        c->release_lo - r->sp_prime_lo < ROW_SP_LEAD - 8 || c->release_lo - r->sp_prime_lo > ROW_SP_LEAD + 8 ||
        c->release_lo - r->cpu_prime_lo < ROW_CPU_LEAD - 8 || c->release_lo - r->cpu_prime_lo > ROW_CPU_LEAD + 8 ||
        c->load_lo - c->release_hi < b->slots / 2 || c->load_lo - c->release_hi > b->slots / 2 + 24 ||
        c->load_hi - c->load_lo >= 256)
        flags |= BAD_PHASE;
    if ((b->before.status & 15) != 1 || (b->after.status & 15) != 3 ||
        b->after.pc != RSP_PC(accu_short_packet_rsp_break) + 4 ||
        (dma && (b->after.mem != PCR_LOCAL + 8 || b->after.dram != RC_SOURCE + 8)) ||
        (!!(b->after.status & SP_STATUS_SIG0) != (r->role == RC_MARK)))
        flags |= BAD_SP;
    if ((b->pending & (MI_DP | MI_SP)) != MI_SP || b->ack & (MI_DP | MI_SP) ||
        !(c->cause & 0x400) || c->positive_hi - c->release_hi >= PCR_IRQ_LIMIT)
        flags |= BAD_IRQ;
    if ((c->tag_before & 0xffffffc0u) != tag(SHORT_ALIAS) ||
        (c->tag_after & 0xffffffc0u) != tag(cpu && r->role != RC_MARK ? SHORT_DEMAND : SHORT_ALIAS))
        flags |= BAD_CACHE;
    const uint32_t want = cpu ? CPU_WORD ^ SHORT_DEMAND : (uintptr_t)cached(SHORT_DEMAND);
    if ((r->role != RC_MARK && c->value != want) ||
        (r->history == RC_SP_COLD ? GUARD : source_word(0)) != b->prime.source ||
        (r->history == RC_CPU_COLD ? GUARD : CPU_WORD ^ SHORT_DEMAND) != b->prime.demand ||
        (r->tap && r->word != local_word(0) && r->word != source_word(0)) ||
        (!r->tap && !dma && b->polls) || !data_ok(b->mode, RC_SOURCE))
        flags |= BAD_DATA;
    if (!parked())
        flags |= BAD_DP;
    return flags;
}

static void rc_visit(struct rc_row *r)
{
    struct row *const b = &r->base;
    b->mode = r->role == RC_MARK ? MARK : r->role == RC_CPU ? DRY : READ8;
    b->tag = CLEAN;
    rc_worker(r->tap);
    const uint32_t load = r->role == RC_SP ? 0x02203025u : *accu_short_packet_load; /* OR a2,s1,zero. */
    accu_install_code((void *)CPU_PC(accu_short_packet_load), &load, sizeof load);
    if (!stage(b->mode, RC_SOURCE, true)) {
        b->flags = BAD_SETUP;
        return;
    }

    const unsigned sp_offset = r->history == RC_SP_COLD ? SHORT_ROW_BYTES : 0;
    const unsigned cpu_offset = r->history == RC_CPU_COLD ? SHORT_ROW_BYTES : 0;
    /* NEC µPD488170L pp. 298–299 distinguishes a clean row change.
       Visit both rows with clean reads in the same order and change
       only which row the last load for that device leaves open. */
    LIVE = (struct live){.clock = {
        .address = r->role == RC_MARK ? 0xa4040010u : (uintptr_t)cached(SHORT_DEMAND),
        .seed = (uintptr_t)cached(SHORT_ALIAS),
        .entry = CPU_PC(accu_short_packet_sled_end) - 4 * b->slots,
        .release_word = SP_WSTATUS_CLEAR_HALT, .expect_irq = 1,
    }, .sp_first = (uintptr_t)ram(RC_SOURCE + SHORT_ROW_BYTES - sp_offset),
       .sp_last = (uintptr_t)ram(RC_SOURCE + sp_offset),
       .cpu_first = (uintptr_t)ram(SHORT_DEMAND + SHORT_ROW_BYTES - cpu_offset),
       .cpu_last = (uintptr_t)ram(SHORT_DEMAND + cpu_offset),
       .release_pc = CPU_PC(accu_short_packet_release), .timeout_pc = CPU_PC(accu_short_packet_timeout),
       .sp_neutral = (uintptr_t)ram(RC_SOURCE + 2 * SHORT_ROW_BYTES),
       .cpu_neutral = (uintptr_t)ram(SHORT_DEMAND + 2 * SHORT_ROW_BYTES)};

    b->before = sp_state();
    b->ri_before = *ri;
    typedef unsigned (*sampler)(struct pcr_clock *, void *);
    const unsigned error = ((sampler)(uintptr_t)CODE)(&LIVE.clock, CODE);
    b->clock = LIVE.clock;
    b->prime = LIVE.prime;
    r->bank_lo = LIVE.bank_lo;
    r->bank_hi = LIVE.bank_hi;
    r->ri_lo = LIVE.ri_lo;
    r->ri_hi = LIVE.ri_hi;
    r->sp_prime_hi = LIVE.sp_prime_hi;
    r->sp_prime_lo = LIVE.sp_prime_lo;
    r->cpu_prime_lo = LIVE.cpu_prime_lo;
    if (error || !(b->clock.cause & 0x400)) {
        b->flags = BAD_PHASE | BAD_IRQ;
        return;
    }
    b->mi_lo = TICKS_READ();
    b->pending = *mi_interrupt;
    b->mi_hi = TICKS_READ();
    b->ri_after = *ri;
    b->after = sp_state();
    if (r->tap)
        r->word = dmem[PCR_RSP_POLL_COUNT / 4];
    else
        b->polls = dmem[PCR_RSP_POLL_COUNT / 4];
    for (unsigned i = 0; i < 4; ++i)
        b->dpc[i] = dpc[i];
    *sp_status = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_BROKE | SP_WSTATUS_CLEAR_INTR;
    dma_barrier();
    b->ack = *mi_interrupt;
    b->flags = rc_check(r);
}

static void rc_seed_source(void)
{
    volatile uint32_t *const src = ram(RC_SOURCE);
    *ram(RC_SOURCE + 2 * SHORT_ROW_BYTES) = GUARD;
    *ram(SHORT_DEMAND + 2 * SHORT_ROW_BYTES) = GUARD;
    src[-1] = src[WORDS] = GUARD;
    for (unsigned i = 0; i < WORDS; ++i)
        src[i] = source_word(i);
    dma_barrier();
}

static void run_row_cross(struct accu_result *result)
{
    /* Both addressed NEC registers return the same DeviceId echo on
       the qualified console. Use the separate physical bank witnesses
       established by SPC2 and keep the raw device register values. */
    const bool identified = (REPORT.mapping & 3) == 3 || (REPORT.mapping & 0x301) == 0x301;
    if (!identified || REPORT.chips[1].type != REPORT.chips[0].type ||
        REPORT.chips[1].address_select != 0 || !install_row_primer()) {
        REPORT.flags = BAD_SETUP;
        accu_exact(result, REPORT.flags, 0);
        return;
    }
    rc_seed_source();

    for (unsigned visit = 0; visit < 2; ++visit)
        for (unsigned i = 0; i < RC_VISIT; ++i) {
            const unsigned index = visit ? RC_VISIT - 1 - i : i;
            struct rc_row *const r = &RC_ROWS[REPORT.complete++];
            *r = (struct rc_row){.base.visit = visit, .base.place = 1};
            if (index < RC_PRIMARY) {
                r->base.phase = index / (RC_HISTORIES * RC_ROLES);
                r->base.slots = rc_slots[r->base.phase];
                r->history = index / RC_ROLES % RC_HISTORIES;
                r->role = index % RC_ROLES;
            } else if (index < RC_PRIMARY + RC_MARKS) {
                r->role = RC_MARK;
                r->base.slots = rc_marker_slots[index - RC_PRIMARY];
            } else {
                const unsigned word = index - RC_PRIMARY - RC_MARKS;
                r->role = (word & 1) ? RC_JOINT : RC_SP;
                r->history = (word / 2) % RC_HISTORIES;
                r->tap = rc_word_slots[word / (2 * RC_HISTORIES) % RC_WORDS];
                r->base.slots = 92 + 2 * (word / (2 * RC_HISTORIES * RC_WORDS));
            }
            rc_visit(r);
            REPORT.flags |= r->base.flags;
            if (r->base.flags & (BAD_SETUP | BAD_SP | BAD_IRQ | BAD_DP))
                goto done;
        }
done:
    accu_exact(result, REPORT.flags, 0);
    if (!REPORT.flags)
        accu_exact(result, REPORT.complete, REPORT.expected);
}
