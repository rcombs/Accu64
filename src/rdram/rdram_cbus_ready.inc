/* RTC1's fixed RSP body under a mapped NOP incumbent. Use RTX1's warmed
   CPU gates and leave PI, SI and VI scanout idle. Instruction patches
   apply only to the copied caller. */
enum {
    CRB_ID = 4124, CRB_MAGIC = 0x43524231, /* CRB1 */
    CRB_CAPACITY = 1300, CRB_OWNER_AGE = 1090, CRB_FRONT = 1250,
    CRB_RETIRE = 2240, CRB_POST = 2360,
    CRB_CLEAR_DELAY = 40, CRB_WAIT_DELAY = 42, CRB_ISOLATED = 1312, CRB_DRAINED = 1600,
    CRB_COMPARE = 0xa440000cu, CRB_MI_VERSION = 0xa4300004u,
    CRB_VI_SEED = 0x3fe, CRB_VI_POST = 0x3ff, CRB_MI_WORD = 0x02020102,
    DLK_DMEM_OFFSET = 0xa00, DLK_DMEM_WORD = 0x164bc720, DLK_LATE_SLOT = 96,
    DLK_TRAIN_BREAK = 512, DLK_TRAIN_FRONT = 1390, DLK_TRAIN_NOP = 1456,
    DLK_TRAIN_PARKED_GATE = CRB_OWNER_AGE - 120,
};
enum crb_command { CRB_NOP, CRB_VI, CRB_MI, CRB_POST_VI, CRB_COMMANDS };
enum crb_observer { CRB_WORD, CRB_BUSY, CRB_CURSOR, CRB_OFFER };
enum { CGR_POST_SIGNAL = CRB_COMMANDS, CGR_SIGNAL_TAP = CRB_OFFER + 1 };
enum {
    DLK_DMEM = CGR_POST_SIGNAL + 1, DLK_QUIET = CGR_SIGNAL_TAP + 1, DLK_BEFORE,
    DLK_TRAIN_CURSOR, DLK_TRAIN_DRY,
};
enum { DLK_CAUSE = DLK_DMEM + 1 };
enum dlk_train_origin { DLK_TRAIN_CPU, DLK_TRAIN_CPU_LATE, DLK_TRAIN_SP, DLK_TRAIN_SP_EARLY };
struct dlk_train_phase { int16_t release_offset; uint8_t end_slot; };
static const struct dlk_train_phase dlk_train_phases[] = {
    [DLK_TRAIN_CPU] = {0, 0},
    [DLK_TRAIN_CPU_LATE] = {48, 0},
    [DLK_TRAIN_SP] = {-88, 16},
    [DLK_TRAIN_SP_EARLY] = {-100, 32},
};
struct dlk_train_patch {
    bool installed;
    unsigned end, tap, stop;
};
enum crb_owner { CRB_PARKED, CRB_SHORT, CRB_LONG, CRB_OWNERS };
struct crb_owner_window { unsigned bytes, age; };
static const struct crb_owner_window crb_windows[] = {
    {0, CRB_OWNER_AGE}, {1120, CRB_OWNER_AGE}, {1536, CRB_OWNER_AGE},
};
/* Active-minus-sham shifts of the dependent close bracket, in CPU
   clocks. The absolute close remains uncertain by one CPU clock. */
static const struct {
    uint16_t age;
    int8_t shift[CRB_OWNERS];
} crb_wait_edges[] = {
    {1364, {0, 0, 0}},
    {1374, {4, 4, 0}},
    {1377, {0, 0, 0}},
    {1380, {0, 0, 4}},
    {1390, {0, 0, -2}},
    {1395, {0, 0, 4}},
    {1410, {0, 0, -4}},
    {CRB_DRAINED, {0, 0, 0}},
};

struct crb_key {
    uint16_t age, slot;
    int8_t half;
    uint8_t owner, dma, command, observer, delay, owner_first, release_shift;
};
struct crb_row {
    struct crb_key key;
    struct tc_trace time;
    uint32_t local, sp_cursor, sp_status, dpc_end, pending, ack, compare, flags;
};
struct crb_packet {
    uint32_t magic, version, stride, profile, expected, count, flags, origin;
    uint32_t code, owner_pc, release_pc, cpu_pc, rsp_offer, rsp_tap, vi[3], ri, elapsed;
    struct crb_row rows[CRB_CAPACITY];
};
struct crb_scope {
    unsigned id, magic, last_profile;
    bool shift_rsp, owner_phase, dmem_operand, halt_sweep;
    const struct crb_owner_window *windows;
    void (*schedule)(struct crb_packet *);
    void (*report)(struct accu_result *, struct crb_packet *);
};
#define CRB_PACKET (*(struct crb_packet *)ACCU_SCRATCH(probe_packet))
_Static_assert(sizeof(struct crb_row) == 172 && sizeof CRB_PACKET <= ACCU_probe_packet_BYTES,
               "CRB1 wire packet and scratch allocation");

extern const uint32_t accu_tc_first_data[], accu_tc_start[], accu_tc_tap_half[], accu_tc_tap_data[];
extern const uint32_t accu_tc_retire_age[], accu_tc_retire_half[], accu_tc_probe_age[];
extern const uint32_t accu_tc_first_gate[], accu_tc_owner_gate[];
extern const uint32_t accu_tc_release_status[], accu_tc_release_gate[];

static void crb_opcode(const uint32_t *site, uint32_t word)
{
    *(volatile uint32_t *)UncachedAddr(CODE + (site - accu_tc_cpu)) = word;
}

static struct crb_key *crb_add(struct crb_packet *p, unsigned owner, unsigned dma, unsigned command,
                               unsigned observer, unsigned age, int half, unsigned slot, unsigned delay)
{
    if (p->expected == CRB_CAPACITY) {
        p->flags |= BAD_SETUP;
        return NULL;
    }
    struct crb_row *const row = &p->rows[p->expected++];
    *row = (struct crb_row){
        .key = {age, slot, half, owner, dma, command, observer, delay, 0, 0},
    };
    return &row->key;
}

static void crb_accesses(struct crb_packet *p, unsigned owner, unsigned dma, unsigned age,
                         unsigned slot, unsigned delay)
{
    for (int half = -1; half <= 0; ++half)
        for (unsigned command = 0; command < CRB_COMMANDS; ++command)
            crb_add(p, owner, dma, command, CRB_WORD, age, half, slot, delay);
}

static unsigned crb_edge_index(unsigned age)
{
    for (unsigned i = 0; i < COUNT(crb_wait_edges); ++i)
        if (crb_wait_edges[i].age == age)
            return i;
    return COUNT(crb_wait_edges);
}

static void crb_schedule(struct crb_packet *p)
{
    static const uint8_t slots[] = {1, 10, 12, 16, 20, 21, 24, 37, 225};
    static const uint16_t clear_ages[] = {1336, 1368, 1472};
    for (unsigned owner = 0; owner < COUNT(crb_windows); ++owner) {
        for (unsigned dma = 0; dma < 2; ++dma) {
            crb_add(p, owner, dma, CRB_NOP, CRB_OFFER, CRB_ISOLATED, 0, 1, CRB_WAIT_DELAY);
            for (unsigned i = 0; i < COUNT(slots); ++i) {
                if (!p->profile && slots[i] != 1 && slots[i] != 16 && slots[i] != 37)
                    continue;
                crb_add(p, owner, dma, CRB_NOP, CRB_WORD, CRB_ISOLATED, 0, slots[i], CRB_WAIT_DELAY);
                crb_add(p, owner, dma, CRB_NOP, CRB_BUSY, CRB_ISOLATED, 0, slots[i], CRB_WAIT_DELAY);
                if (p->profile)
                    crb_add(p, owner, dma, CRB_NOP, CRB_CURSOR, CRB_ISOLATED, 0, slots[i], CRB_WAIT_DELAY);
            }
            for (unsigned age = 1360; age <= 1411; ++age) {
                if (age == 1364 || age == 1372 || age == 1390 || age == 1408)
                    crb_accesses(p, owner, dma, age, 16, CRB_WAIT_DELAY);
                else if (p->profile || crb_edge_index(age) < COUNT(crb_wait_edges))
                    for (int half = -1; half <= 0; ++half)
                        crb_add(p, owner, dma, CRB_VI, CRB_WORD, age, half, 16, CRB_WAIT_DELAY);
            }
            crb_accesses(p, owner, dma, CRB_DRAINED, 16, CRB_WAIT_DELAY);
            if (owner == CRB_PARKED)
                for (unsigned i = 0; i < COUNT(clear_ages); ++i)
                    crb_accesses(p, owner, dma, clear_ages[i], 17, CRB_CLEAR_DELAY);
        }
    }
}

static void crb_rsp(const struct crb_key *k, const struct crb_scope *scope)
{
    static const uint8_t observers[] = {
        TC_SP_WORD, TC_SP_STATUS, TC_DP_CURSOR, TC_DRY, [CGR_SIGNAL_TAP] = TC_SP_STATUS,
        [DLK_QUIET] = TC_DRY, [DLK_BEFORE] = TC_DRY,
    };
    const struct tc_row setup = {.key = {
        .mask = k->dma ? SP : 0, .slots = k->observer == DLK_BEFORE ? DLK_LATE_SLOT : k->slot,
        .observer = observers[k->observer],
    }};
    tc_rsp(&setup, PAGE_A + SP_WORD);
    dmem[RTC_DELAY / 4] = scope->shift_rsp ? CRB_WAIT_DELAY : k->delay;
    if (scope->shift_rsp) {
        /* The fixed delay loop ends at IMEM word 15. Jump inside its
           existing NOP runway to move RD_LEN by one clock at a time. */
        dmem[RTC_LOCAL_PEER / 4] = 4 * (18 + 7 - k->delay);
        imem[15] = rsp_load_word(18, RTC_LOCAL_PEER);
        imem[16] = 0x02400008;            /* JR s2, with a NOP delay slot. */
        imem[17] = 0;
    }
    /* Separate offer-side visit. The marker write follows RD_LEN at
       the next instruction and therefore bounds issue from above. */
    const unsigned after_offer = accu_rtc_rsp_offer - accu_rtc_rsp + 1;
    imem[after_offer] = k->observer == CRB_OFFER ? 0x408c2000 : accu_rtc_rsp[after_offer];
    if (scope->dmem_operand) {
        /* Each DLK visit owns these three NOPs. An independent early
           CURRENT uses one and retains its value until the late save. */
        for (unsigned offset = 8; offset <= 24; offset += 8)
            imem[after_offer - 1 - offset] =
                k->observer == DLK_BEFORE && k->slot == offset ? rsp_cop0(19, 10) : 0;
    }
    if (k->observer == CGR_SIGNAL_TAP || k->command == CGR_POST_SIGNAL)
        imem[accu_rtc_rsp_marker - accu_rtc_rsp - 1] = 0; /* CPU owns SIG2 in this arm. */
}

static bool dlk_train_observer(const struct crb_key *k)
{
    return k->observer == DLK_TRAIN_CURSOR || k->observer == DLK_TRAIN_DRY;
}

static void dlk_train_rsp(const struct crb_key *k, unsigned end, struct dlk_train_patch *patch)
{
    const bool cursor = k->observer == DLK_TRAIN_CURSOR;
    const unsigned stop = cursor ? DLK_TRAIN_BREAK : k->slot;
    const unsigned offer = dlk_train_phases[k->delay].end_slot;
    sp[4] = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_INTR | SP_WSTATUS_CLEAR_BROKE |
            SP_WSTATUS_CLEAR_SSTEP | SP_WSTATUS_CLEAR_SIG0 | SP_WSTATUS_CLEAR_SIG1 | SP_WSTATUS_CLEAR_SIG2;
    *sp_pc = 0;
    if (!patch->installed) {
        for (unsigned slot = 0; slot <= DLK_TRAIN_BREAK; ++slot)
            imem[slot] = 0;
        imem[0] = rsp_load_word(8, RTC_LOCAL_PEER);
    } else {
        if (patch->end)
            imem[patch->end] = 0;
        if (patch->tap)
            imem[patch->tap] = 0;
        imem[patch->stop] = 0;
    }
    dmem[RTC_LOCAL_PEER / 4] = end;
    dmem[PGO_SP_RESULT / 4] = 0;
    for (int i = -1; i < 3; ++i)
        dmem[PGO_SP_OWNER_DEST / 4 + i] = GUARD;
    if (offer)
        imem[offer] = 0x40884800u; /* MTC0 t0, DPC_END, also for the equal-END sham. */
    if (cursor)
        imem[k->slot] = rsp_cop0(9, 10);
    /* The read result stays in a register. No RSP memory access occurs
       after END and before the one cursor sample or the dry BREAK. */
    imem[DLK_TRAIN_BREAK - 1] = cursor ? rsp_save(9, PGO_SP_RESULT) : 0;
    imem[stop] = 0x0000000du; /* BREAK delivers MI.SP through INTR_BREAK. */
    *patch = (struct dlk_train_patch){true, offer, cursor ? k->slot : 0, stop};
}

static unsigned crb_grade(const struct crb_row *r, unsigned end, bool legacy)
{
    const struct crb_key *const k = &r->key;
    const uint32_t compare = k->command == CRB_POST_VI ? CRB_VI_POST : CRB_VI_SEED;
    const uint32_t word[] = {
        0, CRB_VI_SEED, CRB_MI_WORD, CRB_VI_POST, [CGR_POST_SIGNAL] = SP_WSTATUS_SET_SIG2,
        [DLK_DMEM] = DLK_DMEM_WORD,
    };
    const uint32_t sp_data = k->dma ? SP_HIGH : GUARD;
    unsigned flags = 0;
    if ((k->command != DLK_CAUSE && r->time.cpu_word != word[k->command]) || r->compare != compare)
        flags |= BAD_WORD;
    if ((k->observer == CRB_WORD && r->local != GUARD && r->local != sp_data) ||
        ((k->observer == CRB_BUSY || k->observer == CGR_SIGNAL_TAP) &&
         (r->local & (SP_STATUS_HALTED | SP_STATUS_DMA_FULL))) ||
        ((k->observer == CRB_CURSOR || k->observer == DLK_BEFORE || k->observer == DLK_TRAIN_CURSOR) &&
         (r->local < OWNER_LIST || r->local > end || (r->local & 7))) ||
        ((k->observer == CRB_OFFER || k->observer == DLK_QUIET || k->observer == DLK_TRAIN_DRY) && r->local))
        flags |= BAD_WORD;
    if ((k->observer == CGR_SIGNAL_TAP || k->command == CGR_POST_SIGNAL) &&
        !!(r->sp_status & SP_STATUS_SIG2) != (k->command == CGR_POST_SIGNAL))
        flags |= BAD_WORD;
    if (legacy && k->age == CRB_ISOLATED && (k->slot == 1 || k->slot == 16 || k->slot == 37)) {
        /* The same interior slot lies on opposite sides of the SP
           publication and BUSY edges as the incumbent changes length. */
        const bool complete = k->slot == 37 || (k->slot == 16 && k->owner != CRB_LONG);
        if (k->observer == CRB_WORD && r->local != (complete ? sp_data : GUARD))
            flags |= BAD_WORD;
        if (k->observer == CRB_BUSY && !!(r->local & SP_STATUS_DMA_BUSY) != (k->dma && !complete))
            flags |= BAD_SP;
    }
    if (k->observer == CRB_CURSOR && k->slot == 225 && r->local != end)
        flags |= BAD_DP;
    if (r->time.state[1] != end || r->dpc_end != end || (r->time.state[2] & TLS_IDLE))
        flags |= BAD_DP;
    if ((r->time.state[0] & 15) != 3 || (r->sp_status & 15) != 3 || !(r->pending & MI_SP) ||
        (r->pending & (MI_DP | TC_PI_IRQ)) || (r->ack & (MI_SP | MI_DP | TC_PI_IRQ)))
        flags |= BAD_SP;
    return flags;
}

static unsigned crb_close(const struct crb_row *r)
{
    const unsigned half = r->time.half_tap[3] - r->time.cpu.lo - 1;
    return 2 * (r->time.cpu.hi - r->time.cpu.lo) - half - 4;
}

static void crb_score(struct accu_result *result, const struct crb_row *r)
{
    const struct crb_key *const k = &r->key;
    const unsigned clocks = crb_close(r);
    const bool first = k->half < 0;
    /* Grade the lower endpoint of the returned Count interval. The
       close stamp leaves one CPU clock of absolute uncertainty. */
    unsigned expected;
    if (k->command == CRB_NOP || k->command == CRB_POST_VI || k->command == CGR_POST_SIGNAL)
        expected = first ? 2 : 1;
    else if (k->command == CRB_MI)
        expected = first ? (k->age % 3 == 2 ? 12 : 14) : 13;
    else if (k->delay == CRB_CLEAR_DELAY) {
        expected = (first ? 24 : k->age % 3 == 1 ? 25 : 23) +
                   (k->dma && k->age == 1368 ? 4 : 0);
    } else
        return;
    accu_timing_check(result, clocks, expected, expected);
}

static __attribute__((noinline)) void crb_report(struct accu_result *result, struct crb_packet *p)
{
    if (result->kind == ACCU_FAULT)
        return;
    accu_exact(result, p->flags, 0);
    if (p->flags)
        return;

    int32_t reply[CRB_OWNERS][COUNT(crb_wait_edges)][2][2] = {0};
    for (unsigned i = 0; i < p->expected; ++i) {
        const struct crb_row *const r = &p->rows[i];
        const struct crb_key *const k = &r->key;
        crb_score(result, r);
        if (k->delay != CRB_WAIT_DELAY || k->command != CRB_VI)
            continue;
        const unsigned edge = crb_edge_index(k->age);
        if (edge < COUNT(crb_wait_edges))
            reply[k->owner][edge][1 + k->half][k->dma] = crb_close(r);
    }
    for (unsigned owner = 0; owner < CRB_OWNERS; ++owner)
        for (unsigned edge = 0; edge < COUNT(crb_wait_edges); ++edge)
            for (unsigned half = 0; half < 2; ++half) {
                const int32_t *const pair = reply[owner][edge][half];
                const int32_t expected = crb_wait_edges[edge].shift[owner];
                accu_timing_check(result, pair[1] - pair[0], expected, expected);
            }
}

static void crb_visit(const struct crb_packet *p, struct crb_row *r, const struct crb_scope *scope,
                      struct dlk_train_patch *patch)
{
    const struct crb_key *const k = &r->key;
    const struct crb_owner_window *const window = &scope->windows[k->owner];
    const uint32_t end = OWNER_LIST + window->bytes;
    const bool train = dlk_train_observer(k);
    const bool rsp_end = train && dlk_train_phases[k->delay].end_slot;
    const int release_clock = (int8_t)k->release_shift;
    const unsigned release_first = scope->halt_sweep ? (unsigned)release_clock & 1 : 0;
    const int release_offset = scope->halt_sweep ? (release_clock + (int)release_first) / 2 :
                               train ? dlk_train_phases[k->delay].release_offset : k->release_shift;
    const unsigned release_age = TC_SP_RELEASE + release_offset;
    const unsigned owner_age = rsp_end ? DLK_TRAIN_PARKED_GATE : window->age;
    const bool cause_sample = k->command == DLK_CAUSE;
    const unsigned front_age = cause_sample ? release_age + 40 : train ? DLK_TRAIN_FRONT : CRB_FRONT;
    const uint32_t source = PAGE_A + SP_WORD;
    const bool post = k->command == CRB_POST_VI || k->command == CGR_POST_SIGNAL;
    const unsigned data = k->command == CGR_POST_SIGNAL ? SP_WSTATUS_SET_SIG2 : CRB_VI_POST;
    const uintptr_t address = k->command == CRB_MI ? CRB_MI_VERSION :
                              k->command == DLK_DMEM ? 0xa4000000u + DLK_DMEM_OFFSET :
                              k->command == CGR_POST_SIGNAL ? (uintptr_t)&sp[4] : CRB_COMPARE;
    if (!tc_idle()) {
        r->flags = BAD_SETUP;
        return;
    }
    vi[3] = CRB_VI_SEED;
    if (train)
        dlk_train_rsp(k, end, patch);
    else
        crb_rsp(k, scope);
    if (scope->dmem_operand) {
        const uint32_t status = *accu_tc_release_status;
        crb_opcode(accu_tc_pi, rsp_end ? 0 : 0xae830004u);
        crb_opcode(accu_tc_release_status, train ?
                   (status & ~SP_WSTATUS_CLEAR_INTR_BREAK) | SP_WSTATUS_SET_INTR_BREAK : status);
    }
    dp[0] = OWNER_LIST;
    dma_barrier();
    dp[1] = OWNER_LIST;
    dma_barrier();
    if (!wait_current(OWNER_LIST)) {
        r->flags = BAD_DP;
        return;
    }
    dp[0] = OWNER_LIST;
    dma_barrier();
    const uint32_t sp_before = sp[1];
    TC_LIVE = (struct tc_live){.plan = {
        .origin = p->origin, .prime = (uintptr_t)ram(PRIME), .probe = (uintptr_t)ram(PRIME),
        .observe = address, .pi_age = owner_age, .sp_age = release_age, .dp_age = front_age,
        .tap_age = k->age, .owner_end = end,
    }};
    crb_opcode(accu_tc_tap_half, k->half ? 0x2404ffffu : *accu_tc_tap_half);
    if (scope->owner_phase)
        crb_opcode(accu_tc_first_gate, k->owner_first ? 0x2404ffffu : *accu_tc_first_gate);
    if (scope->halt_sweep)
        crb_opcode(accu_tc_release_gate, release_first ? 0x2404ffffu : *accu_tc_release_gate);
    crb_opcode(accu_tc_tap_data, post ? 0x34020000u | data : *accu_tc_tap_data);
    crb_opcode(accu_tc_read, cause_sample ? 0x40026800u : /* MFC0 v0, Cause. */
               k->command == CRB_NOP ? 0 : post ? 0xac620000u : *accu_tc_read);
    dma_barrier();
    inst_cache_hit_invalidate(CODE, (accu_tc_cpu_end - accu_tc_cpu) * 4);
    typedef void (*worker)(const struct tc_plan *, struct tc_trace *, const void *);
    ((worker)(uintptr_t)CODE)(&TC_LIVE.plan, &TC_LIVE.trace, CODE);
    r->time = TC_LIVE.trace;
    r->local = dmem[(k->observer == DLK_BEFORE ? RTC_LOCAL_STATUS_BEFORE : PGO_SP_RESULT) / 4];
    r->compare = vi[3];
    r->sp_cursor = sp[1];
    r->sp_status = sp[4];
    r->dpc_end = dp[1];
    r->pending = *mi;

    const struct tc_trace *const t = &r->time;
    const uint32_t open = t->open[2];
    if (t->open[1] - t->open[0] != 1 || open - t->open[0] != 4 || (open - p->origin) % 3 ||
        t->bank[1] - t->bank[0] > 128 || open - t->bank[1] < TC_BANK_AGE ||
        open - t->bank[1] > TC_BANK_AGE + 128 ||
        (t->bank[2] & (RI_ENABLE | RI_BANK)) != (RI_ENABLE | RI_BANK) ||
        t->ri_end != t->bank[2] || t->row.hi - t->bank[0] >= 2910 ||
        t->pi.lo - open != owner_age || t->sp.lo - open != release_age ||
        t->dp.lo - open != front_age || t->cpu.lo - open != k->age ||
        t->half_tap[0] - t->pi.lo != 2u - k->owner_first || t->half_tap[1] - t->sp.lo != 2u - release_first ||
        t->half_tap[3] - t->cpu.lo != (unsigned)(2 + k->half) ||
        t->retire.lo - open != CRB_RETIRE || t->row.lo - open != CRB_POST ||
        !t->marker.hi || t->prime_word != PRIME_TAG || t->row_word != PRIME_TAG)
        r->flags |= BAD_PHASE;
    if (r->sp_cursor != (k->dma ? source + 8 : sp_before) ||
        dmem[PGO_SP_OWNER_DEST / 4] != (k->dma ? SP_HIGH : GUARD) ||
        dmem[PGO_SP_OWNER_DEST / 4 + 1] != (k->dma ? SP_LOW : GUARD) ||
        dmem[PGO_SP_OWNER_DEST / 4 - 1] != GUARD || dmem[PGO_SP_OWNER_DEST / 4 + 2] != GUARD ||
        ram(source)[0] != SP_HIGH || ram(source)[1] != SP_LOW ||
        ram(source)[-1] != GUARD || ram(source)[2] != GUARD ||
        ram(OWNER_LIST)[-1] != GUARD || ram(OWNER_LIST)[0] || ram(OWNER_LIST)[TRAIN_BYTES / 4] != GUARD)
        r->flags |= BAD_WORD;
    if (scope->dmem_operand && (dmem[DLK_DMEM_OFFSET / 4] != DLK_DMEM_WORD ||
        dmem[DLK_DMEM_OFFSET / 4 - 1] != GUARD || dmem[DLK_DMEM_OFFSET / 4 + 1] != ~GUARD))
        r->flags |= BAD_WORD;
    if (!(t->state[2] & TLS_IDLE) && t->state[1] == end) {
        dp[0] = AUDIT;
        dma_barrier();
        dp[1] = AUDIT + 8;
        dma_barrier();
        const uint32_t start = TICKS_READ();
        while (!(*mi & MI_DP) && TICKS_READ() - start < LIMIT) {}
        if (!(*mi & MI_DP) || dp[2] != AUDIT + 8 || ram(AUDIT)[-1] != GUARD || ram(AUDIT)[2] != GUARD)
            r->flags |= BAD_DP;
    }
    sp[4] = SP_WSTATUS_CLEAR_INTR | SP_WSTATUS_CLEAR_BROKE;
    *mode = 0x800;
    dma_barrier();
    r->ack = *mi;
    r->flags |= crb_grade(r, end, !scope->shift_rsp);
}

static void crb_run(struct accu_result *result, const struct crb_scope *scope)
{
    if (get_tv_type() != TV_NTSC || get_memory_size() != 0x800000) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_rdp_sp_video(result))
        return;
    const uint32_t state = C0_STATUS(), start = TICKS_READ();
    C0_WRITE_STATUS(state & ~1u);
    *mask = 0x554;
    *mask = 2;
    struct crb_packet *const p = &CRB_PACKET;
    memset(p, 0, offsetof(struct crb_packet, rows));
    p->magic = scope->magic;
    p->version = 3;
    p->stride = sizeof p->rows[0];
    p->profile = accu_test_argument();
    p->code = (uintptr_t)CODE;
    p->owner_pc = p->code + 4 * (accu_tc_pi - accu_tc_cpu);
    p->release_pc = p->code + 4 * (accu_tc_sp - accu_tc_cpu);
    p->cpu_pc = p->code + 4 * (accu_tc_read - accu_tc_cpu);
    p->rsp_offer = 4 * (accu_rtc_rsp_offer - accu_rtc_rsp);
    p->rsp_tap = 4 * (accu_rtc_rsp_read - accu_rtc_rsp);
    const size_t bytes = (accu_tc_cpu_end - accu_tc_cpu) * 4;
    if (p->profile > scope->last_profile || bytes > ACCU_grant_inc_code_BYTES || !accu_guard_rcp_origin(&p->origin) ||
        !accu_probe_quiet_ntsc_video() || !tc_idle() || !(*ri & RI_ENABLE) ||
        *ram(0x04500004) || (*ram(0x0450000c) & 0xc0000000u) ||
        ((*ram(0x04600010) | *ram(0x04800018)) & 3u)) {
        p->flags = BAD_SETUP;
        goto capture;
    }
    p->vi[0] = vi[0];
    p->vi[1] = vi[9];
    p->vi[2] = vi[10];
    p->ri = *ri;
    dp[3] = 0x15;
    prepare_pages();
    if (scope->dmem_operand) {
        dmem[DLK_DMEM_OFFSET / 4] = DLK_DMEM_WORD;
        dmem[DLK_DMEM_OFFSET / 4 - 1] = GUARD;
        dmem[DLK_DMEM_OFFSET / 4 + 1] = ~GUARD;
    }
    for (unsigned i = 0; i < (unsigned)(accu_rtc_rsp_end - accu_rtc_rsp); ++i)
        imem[i] = accu_rtc_rsp[i];
    dma_barrier();
    accu_install_code(CODE, accu_tc_cpu, bytes);
    crb_opcode(accu_tc_first_data, 0x8e030028u); /* LW v1, TC_OWNER_END(s0). */
    crb_opcode(accu_tc_pi, 0xae830004u);       /* SW v1, 4(s4), DPC_END. */
    crb_opcode(accu_tc_owner, 0);
    if (scope->owner_phase)
        crb_opcode(accu_tc_owner_gate, 0x00002025u); /* Clear the END half before the SP gate. */
    crb_opcode(accu_tc_start, 0);
    crb_opcode(accu_tc_dp, 0);
    crb_opcode(accu_tc_retire_age, (*accu_tc_retire_age & 0xffff0000u) | CRB_RETIRE);
    crb_opcode(accu_tc_retire_half, *accu_tc_tap_half);
    crb_opcode(accu_tc_probe_age, (*accu_tc_probe_age & 0xffff0000u) | CRB_POST);
    scope->schedule(p);
    struct dlk_train_patch patch = {0};
    for (unsigned i = 0; i < p->expected && !(p->flags & (BAD_SETUP | BAD_SP | BAD_DP)); ++i) {
        struct crb_row *const r = &p->rows[order(i, p->expected, p->profile && !(p->profile & 1))];
        crb_visit(p, r, scope, &patch);
        p->flags |= r->flags;
        ++p->count;
    }
capture:
    if (!p->count || p->count != p->expected || vi[0] & 3 || vi[9] || vi[10] != 0x03ff0000)
        p->flags |= BAD_SETUP;
    p->elapsed = TICKS_READ() - start;
    C0_WRITE_STATUS(state);
    scope->report(result, p);
    const size_t size = offsetof(struct crb_packet, rows) + p->expected * sizeof p->rows[0];
    data_cache_hit_writeback(p, size);
    accu_probe_capture(scope->id, p, size);
}

static void cbus_ready(struct accu_result *result)
{
    static const struct crb_scope scope = {
        .id = CRB_ID, .magic = CRB_MAGIC, .last_profile = 2,
        .windows = crb_windows, .schedule = crb_schedule, .report = crb_report,
    };
    crb_run(result, &scope);
}

static const struct accu_parameter_range crb_ranges[] = {
    {1, 2, 1, "External register and waiting SP sweep forward and reverse"},
};
static const struct accu_parameters crb_parameters = {.ranges = crb_ranges, .range_count = COUNT(crb_ranges)};
const struct accu_test_meta accu_meta_4124 = {.parameters = &crb_parameters};
