#define THIRD_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.28.medium_third")))
#define THIRD_DATA __attribute__((section(".rodata.accu64.after_scopes.final.28.medium_third")))
#define THIRD_SEED_RAM UINT32_C(0x8d6ab90f)
#define THIRD_SEED_LOCAL UINT32_C(0x2a90e125)

enum {
    THIRD_MAGIC = 0x4d525133, /* MRQ3 */
    THIRD_BYTES = 32,
    THIRD_SOURCE = 0xce0,
    THIRD_INPUT_PC = MEDIUM_RSP_ENTRY + 40, /* First free slot in the MRQ1 prologue. */
    THIRD_MIN_SLOT = QUEUE_MIN_LATE_SLOT + 6,
};
enum { THIRD_SHAM, THIRD_ADDRESS_ONLY, THIRD_OFFER, THIRD_TAIL_FIRST, THIRD_TREATMENTS };
enum { THIRD_UNTOUCHED, THIRD_SECOND_PREFIX, THIRD_OWN_TARGET };
static const uint8_t third_slots_72[] THIRD_DATA = {
    11, 12, 13, 14, 15, 16, 18, 20, 24, 32, 34, 35, 36, 40, 64, 160,
};
static const uint8_t third_slots_200[] THIRD_DATA = {
    27, 28, 29, 30, 31, 32, 33, 34, 35, 36, 38, 40, 42, 48, 51, 53, 55, 56, 60, 80, 160,
};
enum {
    THIRD_200_ROWS = THIRD_TREATMENTS * sizeof third_slots_200,
    THIRD_VISIT_ROWS = THIRD_200_ROWS + THIRD_TREATMENTS * sizeof third_slots_72,
    THIRD_ROWS = VISITS * THIRD_VISIT_ROWS,
};

struct third_taps {
    uint32_t full_before, dram_before, tail_before, full_after, dram_after, tail_after, timeout;
};
struct third_row {
    struct queue_row dma;
    uint32_t source, copied, ram_hash, local_hash, route;
    struct third_taps taps;
    uint32_t second_words[MAX_BYTES / 4 + 2], third_words[THIRD_BYTES / 4 + 2];
};

extern const uint32_t accu_medium_third_inputs[], accu_medium_third_inputs_end[];
extern const uint32_t accu_medium_third_rsp[], accu_medium_third_writes[], accu_medium_third_offer[];
extern const uint32_t accu_medium_third_tail_before[], accu_medium_third_tail_after[], accu_medium_third_end[];

_Static_assert(QUEUE_SOURCE + MAX_BYTES + 4 < THIRD_SOURCE &&
               THIRD_SOURCE + THIRD_BYTES + 4 < ACCU_medium_rows_BYTES &&
               MEDIUM_QUEUE_LOCAL + MAX_BYTES + 4 < MEDIUM_THIRD_LOCAL &&
               MEDIUM_THIRD_LOCAL + THIRD_BYTES + 4 < 4096, "Disjoint third source and destination");
_Static_assert(sizeof(struct third_row) == 448 &&
               sizeof report + THIRD_ROWS * sizeof(struct third_row) <= ACCU_probe_packet_BYTES,
               "MRQ3 wire record and capacity");
_Static_assert(MEDIUM_THIRD_RESULT + sizeof(struct third_taps) < MEDIUM_LOCAL - 4,
               "Results are separate from the first DMA guard");

static THIRD_CODE unsigned third_data(struct third_row *r, bool seed)
{
    volatile uint32_t *const ram = (void *)(uintptr_t)(0xa0000000u | r->source);
    volatile uint32_t *const local = dmem + MEDIUM_THIRD_LOCAL / 4;
    uint32_t a = 2166136261u, b = a;
    bool backing_ok = true, all_old = true, all_new = true;
    for (int i = -1; i <= THIRD_BYTES / 4; ++i) {
        const uint32_t old = tag(THIRD_SEED_LOCAL, i), next = tag(THIRD_SEED_RAM, i);
        if (seed) {
            ram[i] = next;
            local[i] = old;
        } else {
            const uint32_t ram_word = ram[i], local_word = local[i];
            r->third_words[i + 1] = local_word;
            const bool guard = i < 0 || i == THIRD_BYTES / 4;
            backing_ok &= ram_word == next;
            all_old &= local_word == old;
            all_new &= local_word == (guard ? old : next);
            a = (a ^ ram_word) * 16777619u;
            b = (b ^ local_word) * 16777619u;
        }
    }
    if (seed)
        return 0;
    r->ram_hash = a;
    r->local_hash = b;
    if (backing_ok && all_new) {
        r->copied |= 4;
        r->route = THIRD_OWN_TARGET;
    }
    return backing_ok && (all_old || all_new) ? 0 : BAD_PAYLOAD;
}

static THIRD_CODE unsigned third_second_data(struct third_row *r, unsigned second_bytes)
{
    struct queue_row *const q = &r->dma;
    volatile uint32_t *const ram = (void *)(uintptr_t)(0xa0000000u | q->source[1]);
    volatile uint32_t *const local = dmem + MEDIUM_QUEUE_LOCAL / 4;
    uint32_t a = 2166136261u, b = a;
    bool backing_ok = true, intact = true, replaced_prefix = true;
    for (int i = -1; i <= MAX_BYTES / 4; ++i) {
        const uint32_t ram_word = ram[i], local_word = local[i];
        const bool copied = i >= 0 && i < second_bytes / 4;
        const uint32_t expected = tag(copied ? QUEUE_SEED_RAM : QUEUE_SEED_LOCAL, i);
        backing_ok &= ram_word == tag(QUEUE_SEED_RAM, i);
        intact &= local_word == expected;
        replaced_prefix &= local_word == ((i >= 0 && i < THIRD_BYTES / 4) ? tag(THIRD_SEED_RAM, i) : expected);
        r->second_words[i + 1] = local_word;
        a = (a ^ ram_word) * 16777619u;
        b = (b ^ local_word) * 16777619u;
    }
    q->ram_hash[1] = a;
    q->local_hash[1] = b;
    if (backing_ok && intact)
        r->copied |= 2;
    if (backing_ok && replaced_prefix && r->route == THIRD_UNTOUCHED && q->kind >= THIRD_OFFER) {
        r->route = THIRD_SECOND_PREFIX;
        return 0;
    }
    return backing_ok && intact ? 0 : BAD_PAYLOAD;
}

static THIRD_CODE void third_inputs(const struct queue_row *q, unsigned second_bytes, uint32_t source,
                                    unsigned third_bytes)
{
    dmem[MEDIUM_INPUT / 4] = q->source[0];
    dmem[MEDIUM_INPUT / 4 + 1] = q->first_bytes - 1;
    dmem[MEDIUM_INPUT / 4 + 2] = queue_rsp_pc(accu_medium_queue_ready);
    dmem[MEDIUM_INPUT / 4 + 3] = q->source[1];
    dmem[MEDIUM_INPUT / 4 + 4] = second_bytes - 1;
    dmem[MEDIUM_INPUT / 4 + 5] = queue_rsp_pc(accu_medium_queue_probe) - 4 * (q->slot - THIRD_MIN_SLOT);
    dmem[MEDIUM_THIRD_INPUT / 4] = MEDIUM_THIRD_LOCAL;
    dmem[MEDIUM_THIRD_INPUT / 4 + 1] = source;
    dmem[MEDIUM_THIRD_INPUT / 4 + 2] = third_bytes - 1;
    for (unsigned i = 0; i < sizeof(struct third_taps) / 4; ++i)
        dmem[MEDIUM_THIRD_RESULT / 4 + i] = UINT32_MAX;
}

static THIRD_CODE void third_stage(const struct third_row *r, unsigned second_bytes)
{
    const struct queue_row *const q = &r->dma;
    const unsigned probe = accu_medium_queue_probe - accu_medium_queue_rsp;
    const unsigned writes = accu_medium_third_writes - accu_medium_third_rsp;
    const unsigned offer = accu_medium_third_offer - accu_medium_third_rsp;
    const unsigned tail_before = accu_medium_third_tail_before - accu_medium_third_rsp;
    const unsigned tail_after = accu_medium_third_tail_after - accu_medium_third_rsp;
    const unsigned tail = MEDIUM_LOCAL + q->first_bytes - 4;
    third_inputs(q, second_bytes, r->source, THIRD_BYTES);
    imem[probe + tail_before] = (accu_medium_third_rsp[tail_before] & 0xffff0000u) | tail;
    const uint32_t after = (accu_medium_third_rsp[tail_after] & 0xffff0000u) | tail;
    const uint32_t full = accu_medium_third_rsp[offer + 1], dram = accu_medium_third_rsp[offer + 2];
    const bool tail_first = q->kind == THIRD_TAIL_FIRST;
    imem[probe + offer + 1] = tail_first ? after : full;
    imem[probe + offer + 2] = tail_first ? full : dram;
    imem[probe + offer + 3] = tail_first ? dram : after;
    imem[probe + writes] = q->kind == THIRD_SHAM ? 0 : accu_medium_third_rsp[writes];
    imem[probe + writes + 1] = q->kind == THIRD_SHAM ? 0 : accu_medium_third_rsp[writes + 1];
    imem[probe + offer] = q->kind >= THIRD_OFFER ? accu_medium_third_rsp[offer] : 0;
    *sp_pc = MEDIUM_RSP_ENTRY;
    fence();
}

static THIRD_CODE bool third_cursor(const struct third_row *r, unsigned second_bytes, uint32_t cursor)
{
    return !(cursor & 7) && (cursor - r->dma.source[0] <= r->dma.first_bytes ||
                            cursor - r->dma.source[1] <= second_bytes || cursor - r->source <= THIRD_BYTES);
}

static THIRD_CODE bool third_prepare(struct queue_row *q, unsigned second_bytes)
{
    const uint32_t base = PhysicalAddr(ACCU_SCRATCH(medium_rows));
    q->source[0] = base + SEAM;
    q->source[1] = base + QUEUE_SOURCE;
    struct medium_row setup = {.source = q->source[0]};
    if (!prime(&setup))
        return false;
    q->before_status = setup.before_status;
    queue_data(q, 0, q->first_bytes, true);
    queue_data(q, 1, second_bytes, true);
    return true;
}

static THIRD_CODE bool third_quiet(struct queue_row *q)
{
    q->vi_control = vi[0];
    q->vi_h = vi[9];
    q->vi_v = vi[10];
    q->vi_beam = vi[4];
    q->ri_before = reg(RI_REFRESH);
    return !(q->vi_control & 3) && !q->vi_h && q->vi_v == 0x03ff0000u &&
           !reg(0xa4500004u) && !(reg(0xa450000cu) & 0xc0000000u) &&
           !((reg(0xa4600010u) | reg(0xa4800018u)) & 3) && *mask == MI_SP;
}

static THIRD_CODE unsigned third_observe(struct queue_row *q, struct third_taps *results)
{
    q->clock = work.clock;
    unsigned failure = 0;
    if (q->clock.release.hi - q->clock.release.lo >= 128 ||
        q->clock.tap.hi - q->clock.tap.lo >= 128 ||
        !(q->clock.value & CPU_SP_IP2) || !q->clock.negative.hi ||
        q->clock.tap.hi - q->clock.release.lo >= MEDIUM_CAUSE_TIMEOUT)
        failure |= BAD_APERTURE;

    q->raw_sp = *mi;
    q->sp_status = sp[4];
    q->sp_pc = *sp_pc;
    q->sp_mem = sp[0];
    q->sp_dram = sp[1];
    q->sp_rd = sp[2];
    q->sp_wr = sp[3];
    const volatile uint32_t *const taps = dmem + MEDIUM_THIRD_RESULT / 4;
    *results = (struct third_taps){taps[0], taps[1], taps[2], taps[3], taps[4], taps[5], taps[6]};
    const unsigned end = queue_rsp_pc(accu_medium_queue_probe) + 4 * (accu_medium_third_end - accu_medium_third_rsp);
    if ((q->sp_status & 15u) != 3 || q->sp_pc != end || results->timeout ||
        (q->raw_sp & (MI_SP | MI_DP)) != MI_SP)
        failure |= BAD_SP;
    return failure;
}

static THIRD_CODE void third_run(void)
{
    work.plan = (struct medium_plan){.cause = 1};
    typedef void (*run_fn)(const struct medium_plan *, struct medium_clock *, const void *);
    const void *const code = ACCU_SCRATCH(medium_code);
    ((run_fn)(uintptr_t)code)(&work.plan, &work.clock, code);
}

enum { PREOFFER_LINE, PREOFFER_BANK, PREOFFER_ANCHORS };
enum { PREOFFER_RI_BANK = 0x10000, PREOFFER_RI_ENABLE = 0x20000, PREOFFER_GATE = 128 };

struct preoffer_phase {
    uint32_t delay, anchor, line;
    struct span beam, refresh;
    uint32_t bank_before, bank_after;
    uint32_t policy;
    int32_t age;
    uint32_t origin;
    struct { uint32_t lo, value, hi; } initial;
    struct span first;
    uint32_t first_before, first_after;
    uint32_t shot[6], value;
    struct { uint32_t lo, value, hi; } confirm[2];
};
struct preoffer_work {
    struct medium_work medium;
    struct preoffer_phase phase;
};

_Static_assert(sizeof(struct preoffer_work) <= ACCU_medium_clock_BYTES &&
               offsetof(struct preoffer_work, phase) == 16 + MEDIUM_PHASE_DELAY &&
               offsetof(struct preoffer_work, phase.beam) == 16 + MEDIUM_PHASE_LINE &&
               offsetof(struct preoffer_work, phase.refresh) == 16 + MEDIUM_PHASE_RI &&
               offsetof(struct preoffer_work, phase.bank_before) == 16 + MEDIUM_PHASE_BANK &&
               offsetof(struct preoffer_work, phase.policy) == 16 + MEDIUM_PHASE_POLICY &&
               offsetof(struct preoffer_work, phase.age) == 16 + MEDIUM_PHASE_AGE &&
               offsetof(struct preoffer_work, phase.initial) == 16 + MEDIUM_PHASE_INITIAL &&
               offsetof(struct preoffer_work, phase.first) == 16 + MEDIUM_PHASE_FIRST &&
               offsetof(struct preoffer_work, phase.shot) == 16 + MEDIUM_PHASE_SHOT &&
               offsetof(struct preoffer_work, phase.value) == 16 + MEDIUM_PHASE_VALUE &&
               offsetof(struct preoffer_work, phase.confirm) == 16 + MEDIUM_PHASE_CONFIRM,
               "MRQ5 sampler fields");
#define phase_work (*(struct preoffer_work *)ACCU_SCRATCH(medium_clock))
extern const uint32_t accu_medium_phase_cpu[], accu_medium_phase_cpu_end[];
extern const uint32_t accu_medium_phase_cpu_read[], accu_medium_phase_cpu_dpc[];
extern const uint32_t accu_medium_preoffer_cpu[], accu_medium_preoffer_cpu_end[];
extern const uint32_t accu_medium_preoffer_cpu_read[], accu_medium_preoffer_cpu_dpc[];

static THIRD_CODE unsigned third_capture(struct queue_row *q, struct third_taps *results)
{
    /* Keep the predecessor clear of refresh. The RSP still issues the
       third request at the original slot, including both full controls. */
    phase_work.medium.clock = (struct medium_clock){0};
    phase_work.phase = (struct preoffer_phase){.anchor = PREOFFER_BANK, .delay = 128};
    third_run();
    const struct preoffer_phase *const phase = &phase_work.phase;
    unsigned failure = third_observe(q, results);
    if (results->full_before > 1 || results->full_after > 1)
        failure |= BAD_SP;
    if (vi[0] || (phase->line & 0x3fe) != 8 ||
        !(phase->bank_before & PREOFFER_RI_ENABLE) ||
        (phase->bank_before ^ phase->bank_after) != PREOFFER_RI_BANK ||
        !(phase->bank_after & PREOFFER_RI_BANK) ||
        phase->refresh.hi - phase->refresh.lo - 1u >= 96 ||
        q->clock.release.lo - phase->refresh.hi - phase->delay > 12)
        failure |= BAD_APERTURE;
    return failure;
}

static THIRD_CODE unsigned third_finish(struct queue_row *q, unsigned failure)
{
    if (dpc[2] != report.commands || (dpc[3] & DPC_ACTIVE))
        failure |= BAD_DP;
    sp[4] = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_INTR | SP_WSTATUS_CLEAR_BROKE;
    fence();
    q->ack = *mi;
    q->ri_after = reg(RI_REFRESH);
    return failure | (q->ack & (MI_SP | MI_DP) ? BAD_ACK : 0);
}

static inline unsigned third_after_clear(const struct queue_row *q)
{
    return q->first_bytes == sizes[READ_72] ? 20 : 36;
}

static THIRD_CODE unsigned third_visit(struct third_row *r)
{
    struct queue_row *const q = &r->dma;
    const unsigned second_bytes = sizes[READ_72] + sizes[READ_200] - q->first_bytes;
    r->source = PhysicalAddr(ACCU_SCRATCH(medium_rows)) + THIRD_SOURCE;
    if (!third_prepare(q, second_bytes))
        return BAD_SETUP;
    third_data(r, true);
    third_stage(r, second_bytes);
    if (!third_quiet(q))
        return BAD_SETUP;
    unsigned failure = third_capture(q, &r->taps);
    if (q->sp_rd != 0xff8 || q->sp_wr != 0xff8 ||
        !third_cursor(r, second_bytes, r->taps.dram_before) ||
        !third_cursor(r, second_bytes, r->taps.dram_after) || !third_cursor(r, second_bytes, q->sp_dram))
        failure |= BAD_SP;
    const unsigned word = q->first_bytes / 4 - 1;
    const uint32_t old = tag(SEED_LOCAL, word), next = tag(SEED_RAM, word);
    if ((r->taps.tail_before != old && r->taps.tail_before != next) ||
        (r->taps.tail_after != old && r->taps.tail_after != next))
        failure |= BAD_WORD;

    if (queue_data(q, 0, q->first_bytes, false))
        r->copied |= 1;
    failure |= third_data(r, false);
    failure |= third_second_data(r, second_bytes);
    if (!(r->copied & 1) || (q->kind < THIRD_OFFER && r->route != THIRD_UNTOUCHED))
        failure |= BAD_PAYLOAD;
    if (q->kind >= THIRD_OFFER) {
        /* Keep the near-edge routing visible. Score the separated controls. */
        const unsigned early = q->first_bytes == sizes[READ_72] ? 11 : 27;
        if ((q->slot == early && r->route != THIRD_UNTOUCHED) ||
            ((q->slot == third_after_clear(q) || q->slot == SETTLED_SLOT) && r->route != THIRD_OWN_TARGET))
            failure |= BAD_PAYLOAD;
    }
    if (((r->copied & 4) && (q->sp_mem != MEDIUM_THIRD_LOCAL + THIRD_BYTES ||
                             q->sp_dram != r->source + THIRD_BYTES)) ||
        (q->kind == THIRD_SHAM && (q->sp_mem != MEDIUM_QUEUE_LOCAL + second_bytes ||
                                   q->sp_dram != q->source[1] + second_bytes)))
        failure |= BAD_SP;
    return third_finish(q, failure);
}

static THIRD_CODE bool third_install(void)
{
    const unsigned probe = accu_medium_queue_probe - accu_medium_queue_rsp;
    report.local = MEDIUM_THIRD_LOCAL;
    report.offer_pc = queue_rsp_pc(accu_medium_queue_offer);
    report.probe_pc = queue_rsp_pc(accu_medium_queue_probe);
    report.cpu_pc = (uintptr_t)ACCU_SCRATCH(medium_code);
    report.cpu_read = report.cpu_pc + 4 * (accu_medium_cpu_read - accu_medium_cpu);
    report.cpu_dpc = report.cpu_pc + 4 * (accu_medium_cpu_dpc - accu_medium_cpu);
    report.commands = PhysicalAddr(ACCU_SCRATCH(medium_commands));
    report.command_end = report.commands;
    if (!accu_probe_quiet_ntsc_video())
        return false;
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    *mask = 0x556;
    fence();
    const size_t code_bytes = 4 * (accu_medium_cpu_end - accu_medium_cpu);
    const unsigned words = accu_medium_third_end - accu_medium_third_rsp;
    if (code_bytes > MEDIUM_CODE_BYTES || report.probe_pc + words * 4 > 4096)
        return false;
    accu_install_code(ACCU_SCRATCH(medium_code), accu_medium_cpu, code_bytes);
    for (unsigned i = 0; i < probe; ++i)
        imem[i] = accu_medium_queue_rsp[i];
    for (unsigned i = 0; i < accu_medium_third_inputs_end - accu_medium_third_inputs; ++i)
        imem[(THIRD_INPUT_PC - MEDIUM_RSP_ENTRY) / 4 + i] = accu_medium_third_inputs[i];
    for (unsigned i = 0; i < words; ++i)
        imem[probe + i] = accu_medium_third_rsp[i];
    fence();
    return true;
}

static THIRD_CODE bool third_phase_install(bool preoffer, uint32_t *origin)
{
    const uint32_t *const image = preoffer ? accu_medium_preoffer_cpu : accu_medium_phase_cpu;
    const uint32_t *const end = preoffer ? accu_medium_preoffer_cpu_end : accu_medium_phase_cpu_end;
    const uint32_t *const read = preoffer ? accu_medium_preoffer_cpu_read : accu_medium_phase_cpu_read;
    const uint32_t *const dpc_write = preoffer ? accu_medium_preoffer_cpu_dpc : accu_medium_phase_cpu_dpc;
    const size_t code_bytes = 4 * (end - image);
    if (!third_install() || code_bytes > (preoffer ? MEDIUM_PHASE_CODE_BYTES : MEDIUM_CODE_BYTES))
        return false;
    /* The DPC reference sampler shares medium_code and medium_clock. */
    if (origin && !accu_rdp_entry_phase(origin))
        return false;
    accu_install_code(ACCU_SCRATCH(medium_code), image, code_bytes);
    report.cpu_read = report.cpu_pc + 4 * (read - image);
    report.cpu_dpc = report.cpu_pc + 4 * (dpc_write - image);
    return true;
}

THIRD_CODE void accu_rdp_medium_third(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_rdp_sp_video(result))
        return;
    const size_t bytes = sizeof report + THIRD_ROWS * sizeof(struct third_row);
    memset(&report, 0, bytes);
    struct third_row *const rows = (void *)report.row;
    report.magic = THIRD_MAGIC;
    report.version = 3;
    report.count = THIRD_ROWS;
    report.stride = sizeof *rows;
    if (!third_phase_install(false, NULL)) {
        report.flags = BAD_SETUP;
        goto finish;
    }
    for (unsigned visit = 0; visit < VISITS; ++visit)
        for (unsigned i = 0; i < THIRD_VISIT_ROWS; ++i) {
            struct third_row *const r = &rows[report.complete++];
            struct queue_row *const q = &r->dma;
            unsigned cell = visit ? THIRD_VISIT_ROWS - i - 1 : i;
            const bool long_first = cell < THIRD_200_ROWS;
            cell -= long_first ? 0 : THIRD_200_ROWS;
            const uint8_t *const slots = long_first ? third_slots_200 : third_slots_72;
            q->sequence = report.complete;
            q->visit = visit;
            q->first_bytes = sizes[long_first ? READ_200 : READ_72];
            q->kind = cell % THIRD_TREATMENTS;
            q->slot = slots[cell / THIRD_TREATMENTS];
            q->flags = third_visit(r);
            report.flags |= q->flags;
            if (q->flags & BAD_SETUP)
                goto finish;
        }
finish:
    if (report.complete != report.count)
        report.flags |= BAD_SETUP;
    data_cache_hit_writeback(&report, bytes);
    accu_probe_capture(RDP_SHORT_ROWS_ID, &report, bytes);
    accu_exact(result, report.flags, 0);
}
