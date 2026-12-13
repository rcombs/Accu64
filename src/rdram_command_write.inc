/* One qword is offered during the transfer. Its color is decoded by an
   audit issued only after the original qword fetch and SP retirement. */
#define CWW_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.23.rdram_command_write")))
#define CWW_DATA __attribute__((section(".rodata.accu64.after_scopes.final.23.rdram_command_write")))

enum { CWW_WIDE, CWW_QWORD, CWW_REMOTE, CWW_DRY, CWW_EARLY, CWW_SAME_PAGE, CWW_REMOTE_LIST };
enum { CWW_QUIET, CWW_PENDING, CWW_HEAD, CWW_TAIL, CWW_CURRENT, CWW_SHAM, CWW_STATUS, CWW_DRAM, CWW_LEN,
       CWW_BEFORE_OFFER, CWW_AFTER_OFFER };
enum {
    CWW_MAGIC = 0x43575731, CWW_PLACEMENT_MAGIC = 0x43575732,
    CWW_BYTES = 176, CWW_WORDS = CWW_BYTES / 4, CWW_PAGE_SHIFT = 0x200,
    CWW_SEAM = 0x1800, CWW_EARLY_GATE = 44, CWW_FIRST_GATE = 74, CWW_LATE_GATE = 412,
};
static const uint8_t cww_splits[] CWW_DATA = {48, 128};
static const uint16_t cww_gates[] CWW_DATA = {CWW_FIRST_GATE, 122, 220, 252, 284, CWW_LATE_GATE};
static const uint16_t cww_slots[] CWW_DATA = {8, 44, 132, 164, 188, 216, 272};
static const uint16_t cww_word_ages[] CWW_DATA = {210, 226, 242, 258, 274, 290, 306, 326};
static const uint16_t cww_register_ages[] CWW_DATA = {218, 242, 266, 290, 314, 338};
static const struct { uint16_t mode, gate; } cww_controls[] CWW_DATA = {
    {CWW_QWORD, CWW_FIRST_GATE}, {CWW_QWORD, CWW_LATE_GATE},
    {CWW_REMOTE, CWW_FIRST_GATE}, {CWW_REMOTE, CWW_LATE_GATE},
    {CWW_DRY, CWW_FIRST_GATE}, {CWW_EARLY, CWW_EARLY_GATE},
};
struct cww_cut { uint16_t kind, slot; };
static const struct cww_cut cww_placement_cuts[] CWW_DATA = {
    {CWW_QUIET, 0}, {CWW_CURRENT, 210}, {CWW_CURRENT, 226}, {CWW_CURRENT, 242},
    {CWW_CURRENT, 258}, {CWW_CURRENT, 274}, {CWW_STATUS, 242}, {CWW_STATUS, 258},
    {CWW_SHAM, 242}, {CWW_PENDING, 132}, {CWW_PENDING, 164}, {CWW_PENDING, 188},
    {CWW_PENDING, 204}, {CWW_PENDING, 216}, {CWW_PENDING, 272},
};
static const struct cww_cut cww_parked_cuts[] CWW_DATA = {
    {CWW_QUIET, 0}, {CWW_CURRENT, 226}, {CWW_CURRENT, 258}, {CWW_PENDING, 164}, {CWW_PENDING, 216},
};
static const unsigned cww_placements[] CWW_DATA = {CWW_WIDE, CWW_SAME_PAGE, CWW_REMOTE_LIST};
#define CWW_COUNT(array) (sizeof(array) / sizeof *(array))
enum {
    CWW_ROWS = VISITS * 4 * (2 * (CWW_COUNT(cww_gates) + 2 * CWW_COUNT(cww_slots) + CWW_COUNT(cww_controls)) +
                              4 * CWW_COUNT(cww_word_ages) + 3 * CWW_COUNT(cww_register_ages) + 2),
    CWW_PLACEMENT_ROWS = VISITS * 4 * (2 * (CWW_COUNT(cww_placements) * CWW_COUNT(cww_placement_cuts) +
                                         CWW_COUNT(cww_parked_cuts)) + 1),
};
struct cww_extra {
    uint32_t writer, list, bytes, split, tail, swap, mode, kind;
    struct command_extension command;
    uint32_t tap_status, tap_dpc, retire_end, retire_current, retire_status, final_len, final_mem;
};
_Static_assert((unsigned)CWW_ROWS <= (unsigned)ROWS &&
               CWW_PLACEMENT_ROWS <= CWW_ROWS &&
               offsetof(struct grant_report, row) + CWW_ROWS * (sizeof(struct row) + sizeof(struct cww_extra)) <=
                   ACCU_probe_packet_BYTES && sizeof(struct cww_extra) == 31 * 4,
               "Wide command-write packet fits the mailbox");
_Static_assert(ARENA + OWNER_OFFSET + PGO_OWNER_LONG_BYTES < ARENA + CWW_SEAM - 128 &&
               ARENA + CWW_SEAM + CWW_BYTES + COMMAND_FINAL_BYTES < SCAN &&
               REMOTE + CWW_SEAM + CWW_BYTES + 8 < ACCU_EXPANSION_FIXTURE_END &&
               PGO_SP_OWNER_DEST + CWW_BYTES + 4 <= 4096,
               "The DMA targets, audit and older RDRAM donor have disjoint backing");
_Static_assert(CWW_PAGE_SHIFT > CWW_BYTES + COMMAND_FINAL_BYTES &&
               CWW_SEAM - 128 - CWW_PAGE_SHIFT - 4 > OWNER_OFFSET + PGO_OWNER_LONG_BYTES &&
               ARENA + CWW_SEAM + CWW_PAGE_SHIFT + CWW_BYTES + COMMAND_FINAL_BYTES < SCAN &&
               REMOTE + CWW_SEAM + CWW_BYTES + COMMAND_FINAL_BYTES < ACCU_EXPANSION_FIXTURE_END,
               "The two disjoint command windows, audit and writer stay in reserved backing");

extern const uint32_t accu_command_write_retire[], accu_command_write_signal[], accu_command_write_retire_end[];

static inline volatile uint32_t *cww_uncached(uint32_t physical)
{
    return (void *)(uintptr_t)(0xa0000000u | physical);
}

static inline uint32_t cww_mfc(unsigned rt, unsigned rd)
{
    return 0x40000000u | (rt << 16) | (rd << 11);
}

static inline bool cww_disjoint(unsigned mode)
{
    return mode == CWW_REMOTE || mode == CWW_SAME_PAGE || mode == CWW_REMOTE_LIST;
}

static uint32_t cww_word(unsigned i, bool swap, bool written)
{
    if (i < 2 || i >= CWW_WORDS - 2) {
        const bool fill = swap != written;
        return i & 1u ? (fill ? COMMAND_FILL_COLOR : COMMAND_NOP_PAYLOAD) : (fill ? 0xf7000000u : 0);
    }
    return i & 1u ? (written ? 0x678b0100u : 0x265c0200u) | i : 0;
}

static CWW_CODE void cww_stage(struct row *r, struct cww_extra *x)
{
    const unsigned target = x->tail ? CWW_BYTES - 8 : 0;
    const uint32_t window = x->list - target;
    volatile uint32_t *const list = cww_uncached(window);
    volatile uint32_t *const writer = cww_uncached(x->writer - (x->mode == CWW_QWORD ? target : 0));
    list[-1] = list[CWW_WORDS] = OLD;
    writer[-1] = writer[CWW_WORDS] = OLD;
    for (unsigned i = 0; i < CWW_WORDS; ++i) {
        list[i] = cww_word(i, x->swap, false);
        writer[i] = cww_word(i, x->swap, false);
    }
    for (unsigned i = 0; i < 2; ++i) {
        x->command.initial[i] = cww_word(target / 4 + i, x->swap, false);
        x->command.writer[i] = cww_word(target / 4 + i, x->swap, true);
    }
    volatile uint32_t *const surface = cww_uncached(COMMAND_COLOR_IMAGE);
    for (unsigned i = 0; i < 8; ++i)
        surface[i] = COMMAND_SENTINEL;

    stage_first_rsp(r, x->writer, false);
    for (unsigned i = CWW_SP_TAP_STATUS / 4; i <= CWW_RETIRE_STATUS / 4; ++i)
        dmem[i] = UINT32_MAX;
    const unsigned dest = PGO_SP_OWNER_DEST / 4;
    dmem[dest - 1] = dmem[dest + CWW_WORDS] = OLD;
    for (unsigned i = 0; i < CWW_WORDS; ++i)
        dmem[dest + i] = cww_word(i, x->swap, true);
    dmem[PGO_SP_DEST / 4] = PGO_SP_OWNER_DEST + (x->mode == CWW_QWORD ? target : 0);
    dmem[PGO_SP_LEN / 4] = (x->bytes ? x->bytes : 8) - 1;
    const unsigned offer = accu_first_rsp_offer - accu_first_rsp;
    imem[offer] = x->bytes ? 0x40821800u : 0; /* MTC0 r2, SP_WR_LEN */
    imem[offer - 5] = x->mode == CWW_EARLY ? LOCAL_PEER_DP : 0;
    /* The marker visits add SET_INTR to the unchanged pre/post signal
       instruction and leave the length-write instruction at its original PC. */
    imem[4] = accu_first_rsp[4] | (x->kind == CWW_BEFORE_OFFER ? 0x10 : 0);
    imem[5] = accu_first_rsp[5] | (x->kind == CWW_AFTER_OFFER ? 0x10 : 0);
    const bool pending = x->kind == CWW_PENDING;
    const unsigned after = accu_first_rsp_after - accu_first_rsp;
    imem[after] = pending ? cww_mfc(16, 4) : 0x00008025u;
    imem[after + 1] = pending ? cww_mfc(17, 11) : 0x00008825u;
    if (pending && report.magic == CWW_PLACEMENT_MAGIC) {
        const unsigned before = accu_first_rsp_before - accu_first_rsp;
        imem[before] = LOCAL_PEER_END;
        imem[before + 1] = cww_mfc(17, 11);
        imem[after] = LOCAL_PEER_DP;
        imem[after + 1] = cww_mfc(16, 4);
    }
    const unsigned retire = (accu_first_rsp_marker - accu_first_rsp) + 1;
    for (unsigned i = 0; i < (unsigned)(accu_command_write_retire_end - accu_command_write_retire); ++i)
        imem[retire + i] = accu_command_write_retire[i];
    if (pending || x->kind == CWW_BEFORE_OFFER || x->kind == CWW_AFTER_OFFER)
        imem[retire + (accu_command_write_signal - accu_command_write_retire)] = 0;
    install_port_instruction(accu_first_cpu_owner_offer, r->blocker ? *accu_first_cpu_owner_offer : 0);
    install_port_instruction(accu_first_cpu_tap_read, x->kind == CWW_SHAM ? 0x00003825u : *accu_first_cpu_tap_read);
    fence();
}

static CWW_CODE unsigned cww_check_memory(const struct row *r, struct cww_extra *x)
{
    const unsigned target = x->tail ? CWW_WORDS - 2 : 0;
    const volatile uint32_t *const list = cww_uncached(x->list - 4 * target);
    const volatile uint32_t *const writer = cww_uncached(x->writer - (x->mode == CWW_QWORD ? 4 * target : 0));
    const unsigned dest = PGO_SP_OWNER_DEST / 4;
    unsigned bad = list[-1] != OLD || list[CWW_WORDS] != OLD || writer[-1] != OLD || writer[CWW_WORDS] != OLD ||
                   dmem[dest - 1] != OLD || dmem[dest + CWW_WORDS] != OLD;
    for (unsigned i = 0; i < CWW_WORDS; ++i) {
        const bool touched = x->bytes && (x->mode != CWW_QWORD || (i >= target && i < target + 2));
        bad += writer[i] != cww_word(i, x->swap, touched);
        bad += list[i] != cww_word(i, x->swap, touched && !cww_disjoint(x->mode));
        bad += dmem[dest + i] != cww_word(i, x->swap, true);
    }
    for (unsigned i = 0; i < PGO_OWNER_LONG_BYTES / 4; ++i)
        bad += dmem[PGO_SP_BLOCK_DATA / 4 + i] != (r->blocker ? block_word(i) : OLD);
    bad += dmem[PGO_SP_BLOCK_DATA / 4 - 1] != OLD || dmem[(PGO_SP_BLOCK_DATA + PGO_OWNER_LONG_BYTES) / 4] != OLD;
    x->command.backing[0] = list[target];
    x->command.backing[1] = list[target + 1];
    return bad;
}

static CWW_CODE void cww_audit(struct row *r, struct cww_extra *x)
{
    volatile uint32_t *const list = cww_uncached(x->list);
    const uint32_t audit[] = {
        0xe7000000u, 0, 0xff100007u, COMMAND_COLOR_IMAGE, 0xed000000u, 0x00020008,
        0xef300000u, 0, 0xf6004000u, 0,
        0xe7000000u, 0, 0xf7000000u, COMMAND_AUDIT_COLOR, 0xf6014000u, 0x00010000,
        0xe9000000u, 0,
    };
    for (unsigned i = 0; i < sizeof audit / sizeof *audit; ++i)
        list[2 + i] = audit[i];
    fence();
    x->command.first.offer.lo = TICKS_READ();
    dp[1] = x->list + COMMAND_FINAL_BYTES;
    fence();
    x->command.first.offer.hi = TICKS_READ();
    r->dp_irq.lo = x->command.first.offer.lo;
    complete(r, true);
    const volatile uint32_t *const surface = cww_uncached(COMMAND_COLOR_IMAGE);
    x->command.color = surface[0];
    x->command.guard = surface[1];
    x->command.reference = surface[2];
    x->command.guard_next = surface[4];
    r->payload_errors += x->command.reference != COMMAND_AUDIT_COLOR || x->command.guard != COMMAND_SENTINEL ||
                         surface[3] != COMMAND_SENTINEL || x->command.guard_next != COMMAND_SENTINEL;
    r->payload_errors += x->command.color != COMMAND_BASE_COLOR && x->command.color != COMMAND_FILL_COLOR &&
                         x->command.color != COMMAND_NOP_PAYLOAD;
    if (x->mode == CWW_DRY || cww_disjoint(x->mode) || x->mode == CWW_EARLY)
        r->payload_errors += x->command.color != (x->swap ? COMMAND_FILL_COLOR : COMMAND_BASE_COLOR);
    else if (r->skew == CWW_LATE_GATE) {
        r->payload_errors += x->command.color != (x->swap ? COMMAND_BASE_COLOR : COMMAND_FILL_COLOR);
    }
    if (r->dp_current != x->list + COMMAND_FINAL_BYTES)
        r->failed |= BAD_DP;
}

struct cww_key { unsigned visit, split, tail, swap, mode, gate, kind, slot; };

static CWW_CODE void cww_visit(struct cww_key key)
{
    if (report.failed & (BAD_SETUP | BAD_BEAM))
        return;
    struct row *const r = &report.row[report.complete];
    struct cww_extra *const extras = (void *)(report.row + report.expected);
    struct cww_extra *const x = &extras[report.complete++];
    const uint32_t window = ARENA + CWW_SEAM - cww_splits[key.split];
    const uint32_t target = key.tail ? CWW_BYTES - 8 : 0;
    r->sequence = report.complete;
    r->visit = key.visit;
    r->blocker = key.mode == CWW_EARLY ? 0 : PGO_OWNER_LONG_BYTES;
    r->placement = key.mode == CWW_REMOTE ? REMOTE_SP : key.mode == CWW_REMOTE_LIST ? REMOTE_PEER : SAME_PAGE;
    r->request = key.mode == CWW_DRY ? PEER_ONLY : BOTH;
    r->observer = key.kind == CWW_PENDING ? FIRST_OWNER_PENDING : QUIET;
    r->local_delay = key.kind == CWW_PENDING ? key.slot | FIRST_PEER_BEFORE : 0;
    r->tap_age = key.kind >= CWW_HEAD && key.kind <= CWW_LEN ? key.slot : 0;
    r->skew = key.gate;
    x->list = window + target;
    if (key.mode == CWW_SAME_PAGE)
        x->list += key.tail ? CWW_PAGE_SHIFT : -CWW_PAGE_SHIFT;
    if (key.mode == CWW_REMOTE_LIST)
        x->list += REMOTE - ARENA;
    x->writer = window + (key.mode == CWW_REMOTE ? REMOTE - ARENA : key.mode == CWW_QWORD ? target : 0);
    x->bytes = key.mode == CWW_DRY ? 0 : key.mode == CWW_QWORD ? 8 : CWW_BYTES;
    x->split = cww_splits[key.split];
    x->tail = key.tail;
    x->swap = key.swap;
    x->mode = key.mode;
    x->kind = key.kind;
    if (!prime_command_color()) {
        report.failed |= r->failed = BAD_SETUP;
        return;
    }
    cww_stage(r, x);
    dp[0] = x->list;
    fence();
    dp[1] = x->list;
    fence();
    const uint32_t start = TICKS_READ();
    while (dp[2] != x->list && TICKS_READ() - start < TIMEOUT) {}
    if (dp[2] != x->list || (*mi & (MI_SP | MI_DP)) || (dp[3] & DPC_BUSY_MASK))
        r->failed |= BAD_SETUP;
    if (!align_beam(r))
        r->failed |= BAD_BEAM;
    if (r->failed) {
        report.failed |= r->failed;
        return;
    }
    vi[0] = 0;
    fence();
    r->ri_before = REG(RI_REFRESH);
    const bool known_before = key.mode == CWW_EARLY;
    struct stamp early_end = {0};
    if (known_before) {
        early_end.lo = TICKS_READ();
        dp[1] = x->list + 8;
        fence();
        early_end.hi = TICKS_READ();
        while (dp[2] != x->list + 8 && TICKS_READ() - early_end.lo < TIMEOUT) {}
        if (dp[2] != x->list + 8)
            r->failed |= BAD_DP;
    }
    const uint32_t addresses[] = {
        [CWW_QUIET] = 0, [CWW_PENDING] = 0, [CWW_HEAD] = 0xa0000000u | (x->writer + 4),
        [CWW_TAIL] = 0xa0000000u | (x->writer + CWW_BYTES - 4), [CWW_CURRENT] = 0xa4100008,
        [CWW_SHAM] = 0xa0000000u | (x->writer + 4), [CWW_STATUS] = 0xa4040010,
        [CWW_DRAM] = 0xa4040004, [CWW_LEN] = 0xa404000c,
        [CWW_BEFORE_OFFER] = 0, [CWW_AFTER_OFFER] = 0,
    };
    const struct grant_plan plan = {
        .action = known_before ? PGO_SHAM : PGO_END, .value = x->list + 8, .age = key.gate,
        .tap = addresses[key.kind], .tap_age = r->tap_age, .blocker = PGO_OWNER_LONG_BYTES - 1,
        .prime = 0xa0000000u | (ARENA + PRIME_OFFSET),
    };
    void *const code = ACCU_SCRATCH(grant_order_code);
    ((grant_run_fn)code)(&plan, &r->clock, code, (uint8_t *)code + (accu_first_cpu_end - accu_first_cpu) * 4);

    struct first_extension *const a = &x->command.first;
    a->current = dp[2];
    a->end = dp[1];
    a->status = dp[3];
    a->mi = *mi;
    x->final_mem = sp[0];
    x->final_len = sp[3];
    if (a->current != x->list + 8 || a->end != x->list + 8 || (a->mi & MI_DP) ||
        (sp[4] & (SP_STATUS_DMA_BUSY | SP_STATUS_DMA_FULL))) {
        r->failed |= BAD_DP;
    } else {
        r->payload_errors = cww_check_memory(r, x);
        cww_audit(r, x);
        const unsigned dest = PGO_SP_OWNER_DEST + (key.mode == CWW_QWORD ? target : 0);
        if (x->bytes && (r->sp_dram != x->writer + x->bytes || x->final_mem != dest + x->bytes || x->final_len != 0xff8))
            r->failed |= BAD_SP;
    }
    /* The RSP stores these observations just before BREAK. Read them
       after complete() observes HALT so the host never exports stale DMEM. */
    r->queue = dmem[PGO_SP_QUEUE / 4];
    r->local = dmem[PGO_SP_RESULT / 4];
    r->local_peer = dmem[PGO_SP_PEER / 4];
    r->local_peer_end = dmem[PGO_SP_PEER_END / 4];
    x->tap_status = dmem[CWW_SP_TAP_STATUS / 4];
    x->tap_dpc = dmem[CWW_DPC_TAP_STATUS / 4];
    x->retire_end = dmem[CWW_RETIRE_END / 4];
    x->retire_current = dmem[CWW_RETIRE_CURRENT / 4];
    x->retire_status = dmem[CWW_RETIRE_STATUS / 4];
    if ((known_before && r->local_peer != x->list + 8) ||
        (key.gate == CWW_LATE_GATE && x->retire_end != x->list))
        r->failed |= BAD_CLOCK;
    if (key.kind == CWW_HEAD || key.kind == CWW_TAIL)
        r->payload_errors += r->clock.tap_value != x->command.initial[1] &&
                             r->clock.tap_value != x->command.writer[1];
    if (key.kind == CWW_SHAM)
        r->payload_errors += r->clock.tap_value != 0;
    if (report.magic == CWW_PLACEMENT_MAGIC) {
        if (key.kind == CWW_CURRENT &&
            r->clock.tap_value != x->list && r->clock.tap_value != x->list + 8)
            r->failed |= BAD_DP;
        if (key.kind == CWW_PENDING &&
            ((r->local_peer != x->list && r->local_peer != x->list + 8) ||
             r->local_peer_end != x->list + 8 || x->tap_status == UINT32_MAX ||
             (r->local != OLD && r->local != block_word(PGO_OWNER_LONG_BYTES / 4 - 1))))
            r->failed |= BAD_CLOCK;
    }
    if (r->payload_errors)
        r->failed |= BAD_DATA;
    if ((x->retire_status & 0xc) || !(r->ri_before & r->ri_after & FIRST_REFRESH_ENABLED) ||
        r->clock.prime_value != (PRIME ^ PGO_CONSUME) || r->clock.peer_value != plan.value ||
        r->clock.issue.lo - r->clock.release.hi < plan.age || !r->clock.cause_after)
        r->failed |= BAD_CLOCK;
    if (known_before)
        r->clock.issue = early_end;
    vi[0] = report.vi_control;
    fence();
    report.failed |= r->failed;
}

static CWW_CODE void cww_matrix(unsigned visit)
{
    for (unsigned b = 0; b < 2; ++b)
        for (unsigned q = 0; q < 2; ++q) {
            struct cww_key key = {.visit = visit, .split = ordered(b, 2, visit), .tail = ordered(q, 2, visit)};
            for (unsigned p = 0; p < 2; ++p) {
                key.swap = ordered(p, 2, visit);
                key.mode = CWW_WIDE;
                key.kind = CWW_QUIET;
                for (unsigned g = 0; g < CWW_COUNT(cww_gates); ++g) {
                    key.gate = cww_gates[ordered(g, CWW_COUNT(cww_gates), visit)];
                    cww_visit(key);
                }
                key.kind = CWW_PENDING;
                for (unsigned g = 0; g < 2; ++g) {
                    key.gate = cww_gates[ordered(g, 2, visit)];
                    for (unsigned s = 0; s < CWW_COUNT(cww_slots); ++s) {
                        key.slot = cww_slots[ordered(s, CWW_COUNT(cww_slots), visit)];
                        cww_visit(key);
                    }
                }
                key.kind = CWW_QUIET;
                for (unsigned c = 0; c < CWW_COUNT(cww_controls); ++c) {
                    const unsigned idx = ordered(c, CWW_COUNT(cww_controls), visit);
                    key.mode = cww_controls[idx].mode;
                    key.gate = cww_controls[idx].gate;
                    cww_visit(key);
                }
            }
            key.mode = CWW_WIDE;
            key.gate = CWW_FIRST_GATE;
            key.swap = visit;
            for (unsigned k = 0; k <= CWW_LEN - CWW_HEAD; ++k) {
                key.kind = CWW_HEAD + ordered(k, CWW_LEN - CWW_HEAD + 1, visit);
                const bool words = key.kind <= CWW_SHAM;
                const uint16_t *const ages = words ? cww_word_ages : cww_register_ages;
                const unsigned count = words ? CWW_COUNT(cww_word_ages) : CWW_COUNT(cww_register_ages);
                for (unsigned a = 0; a < count; ++a) {
                    key.slot = ages[ordered(a, count, visit)];
                    cww_visit(key);
                }
            }
            for (unsigned m = 0; m < 2; ++m) {
                key.kind = CWW_BEFORE_OFFER + ordered(m, 2, visit);
                cww_visit(key);
            }
        }
}

static CWW_CODE void cww_placement_matrix(unsigned visit)
{
    for (unsigned b = 0; b < 2; ++b)
        for (unsigned q = 0; q < 2; ++q) {
            struct cww_key key = {.visit = visit, .split = ordered(b, 2, visit),
                                  .tail = ordered(q, 2, visit), .swap = visit};
            for (unsigned g = 0; g < 2; ++g) {
                key.gate = cww_gates[ordered(g, 2, visit)];
                for (unsigned m = 0; m <= CWW_COUNT(cww_placements); ++m) {
                    const unsigned index = ordered(m, CWW_COUNT(cww_placements) + 1, visit);
                    const bool parked = index == CWW_COUNT(cww_placements);
                    const struct cww_cut *const cuts = parked ? cww_parked_cuts : cww_placement_cuts;
                    const unsigned count = parked ? CWW_COUNT(cww_parked_cuts) : CWW_COUNT(cww_placement_cuts);
                    key.mode = parked ? CWW_DRY : cww_placements[index];
                    for (unsigned a = 0; a < count; ++a) {
                        const struct cww_cut *const cut = &cuts[ordered(a, count, visit)];
                        key.kind = cut->kind;
                        key.slot = cut->slot;
                        cww_visit(key);
                    }
                }
            }
            key.mode = CWW_EARLY;
            key.kind = CWW_QUIET;
            key.gate = CWW_EARLY_GATE;
            key.slot = 0;
            cww_visit(key);
        }
}

CWW_CODE void accu_rdram_command_write(struct accu_result *result, bool placement_scope)
{
    if (get_tv_type() != TV_NTSC || get_memory_size() != 0x800000) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_rdp_sp_video(result))
        return;
    const unsigned count = placement_scope ? CWW_PLACEMENT_ROWS : CWW_ROWS;
    const size_t bytes = offsetof(struct grant_report, row) + count * (sizeof(struct row) + sizeof(struct cww_extra));
    memset(&report, 0, bytes);
    report.magic = placement_scope ? CWW_PLACEMENT_MAGIC : CWW_MAGIC;
    report.version = placement_scope ? 13 : 12;
    report.expected = count;
    report.profile = DP_SP;
    report.line = LINE;
    report.arena = ARENA;
    report.remote = REMOTE;
    report.prime = ARENA + PRIME_OFFSET;
    report.dp_offset = CWW_SEAM;
    report.blocker = ARENA + OWNER_OFFSET;
    report.blocker_bytes = PGO_OWNER_LONG_BYTES;
    report.sp_bytes = CWW_BYTES;
    report.dp_bytes = FIRST_BYTES;
    report.code = (uint32_t)(uintptr_t)ACCU_SCRATCH(grant_order_code);
    report.rsp_offer_pc = (accu_first_rsp_offer - accu_first_rsp) * 4;
    report.rsp_tap_pc = (accu_first_rsp_read - accu_first_rsp) * 4;
    const size_t cpu_bytes = (accu_first_cpu_end - accu_first_cpu) * 4;
    if (cpu_bytes > ACCU_grant_order_code_BYTES || REG(0xa4500004u) || (REG(0xa450000cu) & 0xc0000000u) ||
        ((REG(0xa4600010u) | REG(0xa4800018u)) & 3) || (*mi & (MI_SP | MI_DP))) {
        report.failed = BAD_SETUP;
    } else {
        C0_WRITE_STATUS(C0_STATUS() & ~1u);
        mi[1] = 0x556;
        report.mask = mi[1];
        dp[3] = 0x15;
        fence();
        prepare_source(ARENA);
        prepare_video();
        struct row settle;
        if (!align_beam(&settle))
            report.failed = BAD_BEAM;
        accu_install_code(ACCU_SCRATCH(grant_order_code), accu_first_cpu, cpu_bytes);
        for (unsigned i = 0; i < (unsigned)(accu_first_rsp_end - accu_first_rsp); ++i)
            imem[i] = accu_first_rsp[i];
        for (unsigned v = 0; v < VISITS && !(report.failed & (BAD_SETUP | BAD_BEAM)); ++v) {
            if (placement_scope)
                cww_placement_matrix(v);
            else
                cww_matrix(v);
        }
    }
    if (report.complete != report.expected)
        report.failed |= BAD_SETUP;
    report.ready = 1;
    data_cache_hit_writeback(&report, bytes);
    accu_probe_capture(ACCU_RDP_MAPPED_SP_PHASE, &report, bytes);
    accu_exact(result, report.failed, 0);
}
