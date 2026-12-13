#define QUEUE_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.24.medium_queue")))
#define QUEUE_DATA __attribute__((section(".rodata.accu64.after_scopes.final.24.medium_queue")))

enum {
    QUEUE_MAGIC = 0x4d525131, QUEUE_TAIL_MAGIC = 0x4d525132, /* MRQ1, MRQ2 */
    QUEUE_SOURCE = 0xbe0, QUEUE_DELAY = 160, QUEUE_IMMEDIATE_SLOT = 1, QUEUE_MIN_LATE_SLOT = 5,
    QUEUE_MARKER = 0x40882000, QUEUE_READ_BUSY = 0x400c3000, QUEUE_READ_FULL = 0x400c2800,
    QUEUE_READ_DRAM = 0x400c0800, QUEUE_READ_WORD = 0x8c0c0000,
};
enum { QUEUED, FIRST_ONLY, ALREADY_IDLE };
enum { QUEUE_BEFORE, QUEUE_AFTER, QUEUE_PRE_BUSY, QUEUE_FULL, QUEUE_BUSY, QUEUE_DRAM, QUEUE_HEAD, QUEUE_TAIL };
enum { QUEUE_FIRST_TAIL = QUEUE_TAIL + 1, QUEUE_DRAM_THEN_TAIL, QUEUE_TAIL_THEN_DRAM };
#define QUEUE_SEED_RAM UINT32_C(0x67455321)
#define QUEUE_SEED_LOCAL UINT32_C(0x11335577)
#define QUEUE_TAIL_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.27.medium_queue")))
#define QUEUE_TAIL_DATA __attribute__((section(".rodata.accu64.after_scopes.final.27.medium_queue")))

static const uint8_t queue_slots[] QUEUE_DATA = {
    1, 5, 7, 9, 11, 13, 15, 17, 19, 21, 24, 27, 30, 34, 38, 44, 52, 64, 80, SETTLED_SLOT,
};
static const uint8_t queue_control_slots[] QUEUE_DATA = {1, 8, 16, 24, 36, 56, SETTLED_SLOT};
#define TAIL_EARLY_SLOTS 1, 2, 5, 8, 10, 11, 12, 13, 14, 15, 16, 18, 22, 26, \
                         28, 29, 30, 31, 32, 33, 34, 35, 36, 38, 44
static const uint8_t queue_tail_72[] QUEUE_TAIL_DATA = {TAIL_EARLY_SLOTS, 56, 80, SETTLED_SLOT};
static const uint8_t queue_tail_200[] QUEUE_TAIL_DATA = {
    TAIL_EARLY_SLOTS, 46, 48, 50, 52, 54, 56, 80, SETTLED_SLOT,
};
#undef TAIL_EARLY_SLOTS
static const uint8_t queue_idle_slots[] QUEUE_TAIL_DATA = {1, 2, 8, SETTLED_SLOT};
static const uint8_t queue_pair_200[] QUEUE_TAIL_DATA = {28, 29, 30, 31, 32, 33, 34, 35, 36};
static const uint8_t queue_pair_72[] QUEUE_TAIL_DATA = {11, 12, 13, 14};

enum {
    QUEUE_ANCHORS = QUEUE_FULL, QUEUE_OBSERVERS = QUEUE_TAIL - QUEUE_FULL + 1,
    QUEUE_ACTIVE_ROWS = QUEUE_ANCHORS + QUEUE_OBSERVERS * sizeof queue_slots,
    QUEUE_CONTROL_ROWS = QUEUE_ANCHORS + QUEUE_OBSERVERS * sizeof queue_control_slots,
    QUEUE_ORDER_ROWS = QUEUE_ACTIVE_ROWS + 2 * QUEUE_CONTROL_ROWS,
    QUEUE_PER_VISIT = 2 * QUEUE_ORDER_ROWS, QUEUE_ROWS = VISITS * QUEUE_PER_VISIT,
    TAIL_OBSERVERS = QUEUE_FIRST_TAIL - QUEUE_FULL + 1,
    TAIL_SHORT_ARM_ROWS = QUEUE_ANCHORS + TAIL_OBSERVERS * sizeof queue_tail_72,
    TAIL_LONG_ARM_ROWS = QUEUE_ANCHORS + TAIL_OBSERVERS * sizeof queue_tail_200,
    TAIL_IDLE_ROWS = QUEUE_ANCHORS + TAIL_OBSERVERS * sizeof queue_idle_slots,
    TAIL_200_ROWS = 2 * TAIL_LONG_ARM_ROWS + TAIL_IDLE_ROWS + 2 * sizeof queue_pair_200,
    TAIL_PER_VISIT = TAIL_200_ROWS + 2 * TAIL_SHORT_ARM_ROWS + TAIL_IDLE_ROWS + 2 * sizeof queue_pair_72,
    TAIL_ROWS = VISITS * TAIL_PER_VISIT,
};

struct queue_row {
    uint32_t sequence, flags, visit, arm, first_bytes, kind, slot;
    uint32_t source[2], vi_control, vi_h, vi_v, vi_beam, ri_before, ri_after, before_status;
    struct medium_clock clock;
    uint32_t sample, sp_status, sp_pc, sp_mem, sp_dram, sp_rd, sp_wr, raw_sp, ack;
    uint32_t ram_hash[2], local_hash[2];
};

extern const uint32_t accu_medium_queue_rsp[], accu_medium_queue_end[], accu_medium_queue_first[];
extern const uint32_t accu_medium_queue_ready[], accu_medium_queue_before[], accu_medium_queue_offer[];
extern const uint32_t accu_medium_queue_immediate[], accu_medium_queue_after[], accu_medium_queue_probe[];
extern const uint32_t accu_medium_queue_signal[];
extern const uint32_t accu_medium_queue_pairs[], accu_medium_queue_pairs_end[];

_Static_assert(sizeof report + QUEUE_ROWS * sizeof(struct queue_row) <= ACCU_probe_packet_BYTES,
               "Queued medium DMA sweep fits the scope mailbox");
_Static_assert(sizeof(struct queue_row) == 152, "MRQ1 wire record");
_Static_assert(sizeof report + TAIL_ROWS * (sizeof(struct queue_row) + sizeof(uint32_t)) <= ACCU_probe_packet_BYTES,
               "MRQ2 rows and second samples fit the scope mailbox");
_Static_assert(SEAM + MAX_BYTES + 4 < QUEUE_SOURCE && QUEUE_SOURCE + MAX_BYTES + 4 < ACCU_medium_rows_BYTES &&
               MEDIUM_LOCAL + MAX_BYTES + 4 < MEDIUM_QUEUE_LOCAL && MEDIUM_QUEUE_LOCAL + MAX_BYTES + 4 < 4096,
               "Queued read regions and their guards are disjoint");

static QUEUE_CODE unsigned queue_rsp_pc(const uint32_t *slot)
{
    return MEDIUM_RSP_ENTRY + 4 * (slot - accu_medium_queue_rsp);
}

static QUEUE_CODE void queue_key(struct queue_row *r, unsigned cell)
{
    r->first_bytes = cell < QUEUE_ORDER_ROWS ? sizes[READ_200] : sizes[READ_72];
    cell %= QUEUE_ORDER_ROWS;
    const uint8_t *taps = queue_slots;
    if (cell >= QUEUE_ACTIVE_ROWS) {
        cell -= QUEUE_ACTIVE_ROWS;
        r->arm = FIRST_ONLY + cell / QUEUE_CONTROL_ROWS;
        cell %= QUEUE_CONTROL_ROWS;
        taps = queue_control_slots;
    }
    if (cell < QUEUE_ANCHORS) {
        r->kind = cell;
        return;
    }
    cell -= QUEUE_ANCHORS;
    r->kind = QUEUE_FULL + cell % QUEUE_OBSERVERS;
    r->slot = taps[cell / QUEUE_OBSERVERS];
}

static QUEUE_TAIL_CODE void queue_tail_key(struct queue_row *r, unsigned cell)
{
    const bool long_first = cell < TAIL_200_ROWS;
    r->first_bytes = sizes[long_first ? READ_200 : READ_72];
    cell -= long_first ? 0 : TAIL_200_ROWS;
    const unsigned arm_rows = long_first ? TAIL_LONG_ARM_ROWS : TAIL_SHORT_ARM_ROWS;
    const unsigned shape_rows = 2 * arm_rows + TAIL_IDLE_ROWS;
    if (cell >= shape_rows) {
        cell -= shape_rows;
        const uint8_t *slots = long_first ? queue_pair_200 : queue_pair_72;
        r->kind = QUEUE_DRAM_THEN_TAIL + cell % 2;
        r->slot = slots[cell / 2];
        return;
    }
    const uint8_t *taps = long_first ? queue_tail_200 : queue_tail_72;
    r->arm = cell / arm_rows;
    cell %= arm_rows;
    if (r->arm == ALREADY_IDLE)
        taps = queue_idle_slots;
    r->kind = cell;
    if (cell >= QUEUE_ANCHORS) {
        cell -= QUEUE_ANCHORS;
        r->kind = QUEUE_FULL + cell % TAIL_OBSERVERS;
        r->slot = taps[cell / TAIL_OBSERVERS];
    }
}

static inline bool queue_pair(unsigned kind)
{
    return kind == QUEUE_DRAM_THEN_TAIL || kind == QUEUE_TAIL_THEN_DRAM;
}

static QUEUE_TAIL_CODE void queue_stage_tail(const struct queue_row *r, uint32_t tap)
{
    const unsigned after = accu_medium_queue_after - accu_medium_queue_rsp;
    const unsigned probe = accu_medium_queue_probe - accu_medium_queue_rsp;
    const unsigned signal = accu_medium_queue_signal - accu_medium_queue_rsp;
    const unsigned count = accu_medium_queue_end - accu_medium_queue_signal;
    const unsigned pair_count = accu_medium_queue_pairs_end - accu_medium_queue_pairs;
    const bool pair = queue_pair(r->kind);
    const uint32_t tail = QUEUE_READ_WORD | (MEDIUM_LOCAL + r->first_bytes - 4);
    /* Restore exactly the same branch-delay slot and post-tap runway every visit. */
    imem[after + 2] = 0;
    for (unsigned i = 0; i < pair_count; ++i)
        imem[signal + i] = pair ? accu_medium_queue_pairs[i] :
                                 i < count ? accu_medium_queue_signal[i] : 0;
    dmem[MEDIUM_BUSY_BEFORE / 4] = 0;
    if (pair) {
        const bool dram_first = r->kind == QUEUE_DRAM_THEN_TAIL;
        imem[probe] = dram_first ? QUEUE_READ_DRAM : tail;
        imem[signal] = (dram_first ? tail : QUEUE_READ_DRAM) | 0x10000; /* r13 */
    } else if (r->slot == 2) {
        imem[after] = tap;
        imem[after + 2] = QUEUE_MARKER;
    } else if (r->slot >= QUEUE_MIN_LATE_SLOT) {
        imem[signal] = QUEUE_MARKER;
    }
    fence();
}

static QUEUE_CODE void queue_stage(const struct queue_row *r, unsigned second_bytes, bool tail_scope)
{
    const unsigned ready = accu_medium_queue_ready - accu_medium_queue_rsp;
    const unsigned before = accu_medium_queue_before - accu_medium_queue_rsp;
    const unsigned offer = accu_medium_queue_offer - accu_medium_queue_rsp;
    const unsigned immediate = accu_medium_queue_immediate - accu_medium_queue_rsp;
    const unsigned after = accu_medium_queue_after - accu_medium_queue_rsp;
    const unsigned probe = accu_medium_queue_probe - accu_medium_queue_rsp;
    const unsigned signal = accu_medium_queue_signal - accu_medium_queue_rsp;
    const bool short_tap = r->slot == QUEUE_IMMEDIATE_SLOT;
    const bool late_tap = r->slot >= QUEUE_MIN_LATE_SLOT;
    const bool second = r->arm != FIRST_ONLY;
    uint32_t tap = 0;
    switch (r->kind) {
    case QUEUE_FULL: tap = QUEUE_READ_FULL; break;
    case QUEUE_BUSY: tap = QUEUE_READ_BUSY; break;
    case QUEUE_DRAM: tap = QUEUE_READ_DRAM; break;
    case QUEUE_HEAD: tap = QUEUE_READ_WORD | MEDIUM_QUEUE_LOCAL; break;
    case QUEUE_TAIL: tap = QUEUE_READ_WORD | (MEDIUM_QUEUE_LOCAL + second_bytes - 4); break;
    case QUEUE_FIRST_TAIL: tap = QUEUE_READ_WORD | (MEDIUM_LOCAL + r->first_bytes - 4); break;
    }
    dmem[MEDIUM_INPUT / 4] = r->source[0];
    dmem[MEDIUM_INPUT / 4 + 1] = r->first_bytes - 1;
    dmem[MEDIUM_INPUT / 4 + 2] = queue_rsp_pc(accu_medium_queue_ready) -
                                 (r->arm == ALREADY_IDLE ? QUEUE_DELAY * 4 : 0);
    dmem[MEDIUM_INPUT / 4 + 3] = r->source[1];
    dmem[MEDIUM_INPUT / 4 + 4] = second_bytes - 1;
    dmem[MEDIUM_INPUT / 4 + 5] = queue_rsp_pc(accu_medium_queue_probe) -
                                 (late_tap ? (r->slot - QUEUE_MIN_LATE_SLOT) * 4 : 0);
    dmem[MEDIUM_RESULT / 4] = dmem[MEDIUM_RESULT / 4 + 1] = UINT32_MAX;
    imem[ready] = second ? accu_medium_queue_rsp[ready] : 0;
    imem[ready + 1] = second ? accu_medium_queue_rsp[ready + 1] : 0;
    imem[before] = r->kind == QUEUE_BEFORE ? QUEUE_MARKER : r->kind == QUEUE_PRE_BUSY ? QUEUE_READ_BUSY : 0;
    imem[offer] = second ? accu_medium_queue_rsp[offer] : 0;
    imem[immediate] = r->kind == QUEUE_AFTER ? QUEUE_MARKER : short_tap ? tap : 0;
    imem[after] = short_tap || r->kind == QUEUE_PRE_BUSY ? QUEUE_MARKER : 0;
    imem[probe] = late_tap ? tap : 0;
    imem[signal] = late_tap ? QUEUE_MARKER : 0;
    if (tail_scope)
        queue_stage_tail(r, tap);
    *sp_pc = MEDIUM_RSP_ENTRY;
    fence();
}

static QUEUE_CODE bool queue_data(struct queue_row *r, unsigned dma, unsigned bytes, bool seed)
{
    const uint32_t source_seed = dma ? QUEUE_SEED_RAM : SEED_RAM;
    const uint32_t local_seed = dma ? QUEUE_SEED_LOCAL : SEED_LOCAL;
    const unsigned local_addr = dma ? MEDIUM_QUEUE_LOCAL : MEDIUM_LOCAL;
    volatile uint32_t *const local = dmem + local_addr / 4;
    volatile uint32_t *const ram = (void *)(uintptr_t)(0xa0000000u | r->source[dma]);
    uint32_t a = 2166136261u, b = a;
    unsigned bad = 0;
    for (int i = -1; i <= MAX_BYTES / 4; ++i) {
        if (seed) {
            ram[i] = tag(source_seed, i);
            local[i] = tag(local_seed, i);
        } else {
            const bool changed = (!dma || r->arm != FIRST_ONLY) && i >= 0 && i < bytes / 4;
            const uint32_t ram_word = ram[i], local_word = local[i];
            bad |= ram_word != tag(source_seed, i);
            bad |= local_word != tag(changed ? source_seed : local_seed, i);
            a = (a ^ ram_word) * 16777619u;
            b = (b ^ local_word) * 16777619u;
        }
    }
    if (!seed) {
        r->ram_hash[dma] = a;
        r->local_hash[dma] = b;
    }
    return !bad;
}

static QUEUE_CODE unsigned queue_guard(const struct queue_row *r, unsigned second_bytes)
{
    const bool second = r->arm != FIRST_ONLY;
    const bool settled = r->slot == SETTLED_SLOT;
    switch (r->kind) {
    case QUEUE_PRE_BUSY:
        return r->sample == (r->arm != ALREADY_IDLE) ? 0 : BAD_SP;
    case QUEUE_FULL:
        /* A fresh descriptor also raises FULL at the first local slot
           when the preceding descriptor was already idle. */
        if (r->slot == QUEUE_IMMEDIATE_SLOT)
            return r->sample == second ? 0 : BAD_SP;
        return r->sample <= (second && !settled ? 1u : 0u) ? 0 : BAD_SP;
    case QUEUE_BUSY:
        return r->sample <= (settled ? 0u : 1u) ? 0 : BAD_SP;
    case QUEUE_DRAM: {
        const bool first_addr = r->sample - r->source[0] <= r->first_bytes;
        const bool second_addr = r->sample - r->source[1] <= second_bytes;
        const uint32_t end = second ? r->source[1] + second_bytes : r->source[0] + r->first_bytes;
        return !(r->sample & 7) &&
               (settled ? r->sample == end : first_addr || (second && second_addr)) ? 0 : BAD_SP;
    }
    case QUEUE_HEAD:
    case QUEUE_TAIL: {
        const int word = r->kind == QUEUE_HEAD ? 0 : (int)second_bytes / 4 - 1;
        const uint32_t old = tag(QUEUE_SEED_LOCAL, word), next = tag(QUEUE_SEED_RAM, word);
        if (r->slot == QUEUE_IMMEDIATE_SLOT || !second)
            return r->sample == old ? 0 : BAD_WORD;
        return (r->sample == old && !settled) || r->sample == next ? 0 : BAD_WORD;
    }
    default:
        return r->sample ? BAD_WORD : 0;
    }
}

static QUEUE_TAIL_CODE unsigned queue_tail_guard(const struct queue_row *r, uint32_t paired)
{
    const uint32_t sample = r->kind == QUEUE_DRAM_THEN_TAIL ? paired : r->sample;
    const int word = r->first_bytes / 4 - 1;
    const uint32_t old = tag(SEED_LOCAL, word), next = tag(SEED_RAM, word);
    const bool must_be_new = r->slot == SETTLED_SLOT || r->arm == ALREADY_IDLE;
    if (queue_pair(r->kind)) {
        const uint32_t cursor = r->kind == QUEUE_DRAM_THEN_TAIL ? r->sample : paired;
        const bool first = cursor - r->source[0] <= r->first_bytes;
        const bool second = cursor - r->source[1] <= sizes[READ_72] + sizes[READ_200] - r->first_bytes;
        if ((cursor & 7) || (!first && !second))
            return BAD_SP;
    }
    return sample == next || (sample == old && !must_be_new) ? 0 : BAD_WORD;
}

static QUEUE_CODE unsigned queue_visit(struct queue_row *r, uint32_t *paired)
{
    const unsigned second_bytes = sizes[READ_72] + sizes[READ_200] - r->first_bytes;
    const unsigned terminal = r->arm != FIRST_ONLY;
    const uint32_t base = PhysicalAddr(ACCU_SCRATCH(medium_rows));
    r->source[0] = base + SEAM;
    r->source[1] = base + QUEUE_SOURCE;
    struct medium_row setup = {.source = r->source[0]};
    if (!prime(&setup))
        return BAD_SETUP;
    r->before_status = setup.before_status;
    queue_data(r, 0, r->first_bytes, true);
    queue_data(r, 1, second_bytes, true);
    queue_stage(r, second_bytes, paired != NULL);
    r->vi_control = vi[0];
    r->vi_h = vi[9];
    r->vi_v = vi[10];
    r->vi_beam = vi[4];
    r->ri_before = reg(RI_REFRESH);
    if ((r->vi_control & 3) || r->vi_h || r->vi_v != 0x03ff0000u ||
        reg(0xa4500004u) || (reg(0xa450000cu) & 0xc0000000u) ||
        ((reg(0xa4600010u) | reg(0xa4800018u)) & 3) || *mask != MI_SP)
        return BAD_SETUP;

    work.plan = (struct medium_plan){.cause = 1};
    typedef void (*run_fn)(const struct medium_plan *, struct medium_clock *, const void *);
    const void *const code = ACCU_SCRATCH(medium_code);
    ((run_fn)(uintptr_t)code)(&work.plan, &work.clock, code);
    r->clock = work.clock;
    unsigned failure = 0;
    if (r->clock.release.hi - r->clock.release.lo >= 128 ||
        r->clock.tap.hi - r->clock.tap.lo >= 128 ||
        !(r->clock.value & CPU_SP_IP2) || !r->clock.negative.hi ||
        r->clock.tap.hi - r->clock.release.lo >= MEDIUM_CAUSE_TIMEOUT)
        failure |= BAD_APERTURE;

    r->raw_sp = *mi;
    r->sp_status = sp[4];
    r->sp_pc = *sp_pc;
    r->sp_mem = sp[0];
    r->sp_dram = sp[1];
    r->sp_rd = sp[2];
    r->sp_wr = sp[3];
    r->sample = dmem[MEDIUM_RESULT / 4];
    const bool pair = queue_pair(r->kind);
    if (pair)
        *paired = dmem[MEDIUM_BUSY_BEFORE / 4];
    const unsigned last_bytes = terminal ? second_bytes : r->first_bytes;
    const unsigned last_local = terminal ? MEDIUM_QUEUE_LOCAL : MEDIUM_LOCAL;
    const unsigned end_pc = pair ? queue_rsp_pc(accu_medium_queue_signal) +
                                   4 * (accu_medium_queue_pairs_end - accu_medium_queue_pairs) :
                                   queue_rsp_pc(accu_medium_queue_end);
    if ((r->sp_status & 15u) != 3 || r->sp_pc != end_pc ||
        (r->raw_sp & (MI_SP | MI_DP)) != MI_SP || dmem[MEDIUM_RESULT / 4 + 1] ||
        r->sp_mem != last_local + last_bytes || r->sp_dram != r->source[terminal] + last_bytes ||
        r->sp_rd != 0xff8 || r->sp_wr != 0xff8)
        failure |= BAD_SP;
    const bool first_valid = queue_data(r, 0, r->first_bytes, false);
    const bool second_valid = queue_data(r, 1, second_bytes, false);
    if (!first_valid || !second_valid)
        failure |= BAD_PAYLOAD;
    if (dpc[2] != report.commands || (dpc[3] & DPC_ACTIVE))
        failure |= BAD_DP;
    sp[4] = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_INTR | SP_WSTATUS_CLEAR_BROKE;
    fence();
    r->ack = *mi;
    r->ri_after = reg(RI_REFRESH);
    if (r->ack & (MI_SP | MI_DP))
        failure |= BAD_ACK;
    return failure | (r->kind >= QUEUE_FIRST_TAIL ? queue_tail_guard(r, pair ? *paired : 0) :
                                                     queue_guard(r, second_bytes));
}

QUEUE_CODE void accu_rdp_medium_queue(struct accu_result *result, unsigned scope)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_rdp_sp_video(result))
        return;

    const bool tail_scope = scope == MEDIUM_QUEUE_TAIL_SCOPE;
    const unsigned count = tail_scope ? TAIL_ROWS : QUEUE_ROWS;
    const unsigned per_visit = tail_scope ? TAIL_PER_VISIT : QUEUE_PER_VISIT;
    const size_t bytes = sizeof report + count * sizeof(struct queue_row) +
                         (tail_scope ? count * sizeof(uint32_t) : 0);
    memset(&report, 0, bytes);
    struct queue_row *rows = (void *)report.row;
    uint32_t *const paired = (void *)(rows + count);
    report.magic = tail_scope ? QUEUE_TAIL_MAGIC : QUEUE_MAGIC;
    report.version = tail_scope ? 2 : 1;
    report.count = count;
    report.stride = sizeof *rows;
    report.local = MEDIUM_QUEUE_LOCAL;
    report.offer_pc = queue_rsp_pc(accu_medium_queue_offer);
    report.probe_pc = queue_rsp_pc(accu_medium_queue_probe);
    report.cpu_pc = (uintptr_t)ACCU_SCRATCH(medium_code);
    report.cpu_read = report.cpu_pc + 4 * (accu_medium_cpu_read - accu_medium_cpu);
    report.cpu_dpc = report.cpu_pc + 4 * (accu_medium_cpu_dpc - accu_medium_cpu);
    report.commands = PhysicalAddr(ACCU_SCRATCH(medium_commands));
    report.command_end = report.commands;
    if (!accu_probe_quiet_ntsc_video()) {
        report.flags = BAD_SETUP;
        goto finish;
    }
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    *mask = 0x556;
    fence();
    const size_t code_bytes = 4 * (accu_medium_cpu_end - accu_medium_cpu);
    if (code_bytes > MEDIUM_CODE_BYTES || queue_rsp_pc(accu_medium_queue_end) > 4096) {
        report.flags = BAD_SETUP;
        goto finish;
    }
    accu_install_code(ACCU_SCRATCH(medium_code), accu_medium_cpu, code_bytes);
    for (unsigned i = 0; i < accu_medium_queue_end - accu_medium_queue_rsp; ++i)
        imem[i] = accu_medium_queue_rsp[i];
    fence();

    for (unsigned visit = 0; visit < VISITS; ++visit)
        for (unsigned i = 0; i < per_visit; ++i) {
            struct queue_row *const r = &rows[report.complete++];
            r->sequence = report.complete;
            r->visit = visit;
            const unsigned cell = visit ? per_visit - i - 1 : i;
            if (tail_scope)
                queue_tail_key(r, cell);
            else
                queue_key(r, cell);
            r->flags = queue_visit(r, tail_scope ? &paired[report.complete - 1] : NULL);
            report.flags |= r->flags;
            if (r->flags & BAD_SETUP)
                goto finish;
        }
finish:
    if (report.complete != report.count)
        report.flags |= BAD_SETUP;
    data_cache_hit_writeback(&report, bytes);
    accu_probe_capture(RDP_SHORT_ROWS_ID, &report, bytes);
    accu_exact(result, report.flags, 0);
}
