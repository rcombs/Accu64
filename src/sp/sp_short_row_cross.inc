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

static const struct rc_row *rc_at(unsigned visit, unsigned index)
{
    return &RC_ROWS[visit * RC_VISIT + (visit ? RC_VISIT - 1 - index : index)];
}

static bool rc_match(const struct rc_row *a, const struct rc_row *b)
{
    const struct pcr_clock *const x = &a->base.clock, *const y = &b->base.clock;
    return a->ri_lo == b->ri_lo && a->ri_hi == b->ri_hi &&
        !((a->base.ri_after ^ b->base.ri_after) & BANK) &&
        overlap(x->release_lo - a->bank_hi, x->release_hi - a->bank_lo,
                y->release_lo - b->bank_hi, y->release_hi - b->bank_lo) &&
        overlap(x->load_lo - x->release_hi, x->load_lo - x->release_lo,
                y->load_lo - y->release_hi, y->load_lo - y->release_lo) &&
        overlap(x->release_lo - a->sp_prime_hi, x->release_hi - a->sp_prime_hi,
                y->release_lo - b->sp_prime_hi, y->release_hi - b->sp_prime_hi) &&
        overlap(x->release_lo - a->base.prime.hi, x->release_hi - a->base.prime.hi,
                y->release_lo - b->base.prime.hi, y->release_hi - b->base.prime.hi);
}

static bool rc_score_cut(unsigned visit, unsigned phase)
{
    const unsigned first = phase * RC_HISTORIES * RC_ROLES;
    const struct rc_row *const warm_cpu = rc_at(visit, first + RC_CPU);
    const struct rc_row *const warm_sp = rc_at(visit, first + RC_SP);
    const struct rc_row *const displaced_cpu = rc_at(visit, first + RC_CPU_COLD * RC_ROLES + RC_CPU);
    const struct rc_row *const displaced_sp = rc_at(visit, first + RC_SP_COLD * RC_ROLES + RC_SP);
    const int cpu_miss = load_delta(&displaced_cpu->base, &warm_cpu->base);
    if (!rc_match(warm_cpu, displaced_cpu) || !rc_match(warm_sp, displaced_sp) ||
        cpu_miss < 3 || cpu_miss > 5 || displaced_sp->base.polls != warm_sp->base.polls + 1)
        return false;

    const unsigned slots = rc_slots[phase];
    if (slots == 88 || slots == 98)
        return true;
    int cpu_delta[RC_HISTORIES];
    int sp_delta[RC_HISTORIES];
    for (unsigned history = 0; history < RC_HISTORIES; ++history) {
        const unsigned base = first + history * RC_ROLES;
        const struct rc_row *const cpu = rc_at(visit, base + RC_CPU);
        const struct rc_row *const sp_only = rc_at(visit, base + RC_SP);
        const struct rc_row *const joint = rc_at(visit, base + RC_JOINT);
        if (!rc_match(cpu, joint) || !rc_match(sp_only, joint))
            return false;
        cpu_delta[history] = load_delta(&joint->base, &cpu->base);
        sp_delta[history] = (int)joint->base.polls - (int)sp_only->base.polls;
    }
    /* The SPC2 Count stamps cover whole Count ticks. The clean solo
       apertures span adjacent values even at matched openings. Score
       the two service classes with that quantization, separately
       from the RSP's exact local BUSY poll contrast. */
    if (slots == 92) {
        for (unsigned history = 0; history < RC_HISTORIES; ++history)
            if (cpu_delta[history] < -1 || cpu_delta[history] > 1)
                return false;
        return sp_delta[RC_WARM] == 2 && sp_delta[RC_SP_COLD] == 2 && sp_delta[RC_CPU_COLD] == 3;
    }
    if (slots == 94) {
        const int follower = cpu_delta[RC_SP_COLD] - cpu_delta[RC_WARM];
        return cpu_delta[RC_WARM] >= 6 && cpu_delta[RC_WARM] <= 9 && follower >= 2 && follower <= 5 &&
            cpu_delta[RC_CPU_COLD] >= 7 && cpu_delta[RC_CPU_COLD] <= 9 && sp_delta[RC_WARM] == 0 &&
            sp_delta[RC_SP_COLD] == 0 && sp_delta[RC_CPU_COLD] == 0;
    }
    for (unsigned history = 0; history < RC_HISTORIES; ++history)
        if (cpu_delta[history] < -1 || cpu_delta[history] > 1 || sp_delta[history])
            return false;
    return true;
}

static bool rc_score_words(unsigned visit)
{
    const unsigned offer = (accu_short_packet_rsp_offer - accu_short_packet_rsp);
    for (unsigned i = RC_PRIMARY + RC_MARKS; i < RC_VISIT; i += 2) {
        const struct rc_row *const solo = rc_at(visit, i), *const joint = rc_at(visit, i + 1);
        const bool during = joint->base.slots == 92;
        const uint32_t solo_word = joint->tap == 16 ? local_word(0) : source_word(0);
        const uint32_t joint_word = during ? local_word(0) : solo_word;
        if (!rc_match(solo, joint) || solo->word != solo_word || joint->word != joint_word)
            return false;
        if (during && joint->tap == 22 &&
            joint->base.clock.load_lo - joint->base.clock.release_lo + 2 >= (offer + joint->tap) * 3 / 4)
            return false;
    }
    return true;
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
    for (unsigned visit = 0; visit < 2; ++visit) {
        for (unsigned phase = 0; phase < RC_PHASES; ++phase)
            if (!rc_score_cut(visit, phase))
                REPORT.flags |= BAD_CROSSOVER;
        if (!rc_score_words(visit))
            REPORT.flags |= BAD_CROSSOVER;
    }
done:
    accu_exact(result, REPORT.flags, 0);
    if (!REPORT.flags)
        accu_exact(result, REPORT.complete, REPORT.expected);
}
