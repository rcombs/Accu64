/* Retain SWF1's resident writer and move only the third length instruction. */
#define SWT_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.128.sp_write_third_offer")))
#define SWT_DATA __attribute__((section(".rodata.accu64.after_scopes.final.128.sp_write_third_offer")))
#define SLC_DATA __attribute__((section(".rodata.accu64.after_scopes.final.134.sp_outgoing_cursor")))
#define SSE_DATA __attribute__((section(".rodata.accu64.after_scopes.final.135.sp_second_end")))
#define SPA_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.140.sp_second_address_phase")))
#define SPA_DATA __attribute__((section(".rodata.accu64.after_scopes.final.140.sp_second_address_phase")))

enum { SWT_QUIET, SWT_FULL, SWT_BUSY, SWT_CURSOR, SWT_CPU_CURSOR };
enum {
    SWT_MAGIC = 0x53575431, /* SWT1 */
    SLC_MAGIC = 0x534c4331, /* SLC1 */
    SSE_MAGIC = 0x53534531, /* SSE1 */
    SPA_MAGIC = 0x53504131, /* SPA1 */
    SWT_THIRD = SWD_BASE + 0x400, SWT_LOCAL2 = 0x600, SWT_BYTES = 32,
    SWT_MEM = 1, SWT_DRAM = 2, SWT_ADDRESSES = SWT_MEM | SWT_DRAM,
    SWT_EARLY = 9, SWT_LATE = 54, SWT_SETTLED = 56, SWT_SEED_SLOT = 12,
    SWT_SAMPLE = 0x180, SWT_SHAM = 0x6ce2,
};

struct swt_arm {
    uint8_t gap, second_addresses, second_offer, third_stage, third_offer, observer, cut;
};

#define SWT_PAIR(stage, offer, kind, time) {8, SWT_ADDRESSES, 1, stage, offer, kind, time}
#define SWT_THIRD_TAPS(slot, stage) \
    SWT_PAIR(stage, slot, SWT_FULL, (slot) + 1), SWT_PAIR(stage, slot, SWT_CURSOR, (slot) + 1)
#define SWT_PAIR_TAPS(slot) SWT_PAIR(SWT_EARLY, 0, SWT_FULL, slot), SWT_PAIR(SWT_EARLY, 0, SWT_CURSOR, slot)
#define SWT_BUSY_TAPS(gap, mask) \
    {gap, mask, 0, 0, 0, SWT_BUSY, 17}, {gap, mask, 0, 0, 0, SWT_BUSY, 21}, \
    {gap, mask, 0, 0, 0, SWT_BUSY, 24}, {gap, mask, 0, 0, 0, SWT_BUSY, 27}

static const uint8_t swt_widths[] SWT_DATA = {128, 136};
static const struct swt_arm swt_arms[] SWT_DATA = {
    SWT_PAIR(SWT_EARLY, 11, SWT_QUIET, 0), SWT_PAIR(SWT_EARLY, 12, SWT_QUIET, 0),
    SWT_PAIR(SWT_EARLY, 13, SWT_QUIET, 0), SWT_PAIR(SWT_EARLY, 14, SWT_QUIET, 0),
    SWT_PAIR(SWT_EARLY, 15, SWT_QUIET, 0), SWT_PAIR(SWT_EARLY, 16, SWT_QUIET, 0),
    SWT_PAIR(SWT_EARLY, SWT_SETTLED, SWT_QUIET, 0), SWT_PAIR(SWT_LATE, SWT_SETTLED, SWT_QUIET, 0),
    SWT_PAIR(0, 0, SWT_QUIET, 0), SWT_PAIR(SWT_EARLY, 0, SWT_QUIET, 0),
    {8, SWT_ADDRESSES, 0, SWT_EARLY, 0, SWT_QUIET, 0},
    {8, SWT_ADDRESSES, 0, SWT_EARLY, 13, SWT_QUIET, 0},
    {0, 0, 0, 0, 0, SWT_QUIET, 0},
    {8, SWT_ADDRESSES, 0, 0, 0, SWT_QUIET, 0},
    {16, SWT_ADDRESSES, 0, 0, 0, SWT_QUIET, 0},
    SWT_THIRD_TAPS(11, SWT_EARLY), SWT_THIRD_TAPS(12, SWT_EARLY),
    SWT_THIRD_TAPS(13, SWT_EARLY), SWT_THIRD_TAPS(14, SWT_EARLY),
    SWT_THIRD_TAPS(15, SWT_EARLY), SWT_THIRD_TAPS(16, SWT_EARLY),
    SWT_THIRD_TAPS(SWT_SETTLED, SWT_LATE),
    SWT_PAIR_TAPS(12), SWT_PAIR_TAPS(13), SWT_PAIR_TAPS(14), SWT_PAIR_TAPS(17),
    SWT_PAIR(SWT_EARLY, 12, SWT_CURSOR, 32), SWT_PAIR(SWT_EARLY, 13, SWT_CURSOR, 32),
    SWT_PAIR(SWT_EARLY, 14, SWT_CURSOR, 32), SWT_PAIR(SWT_EARLY, 0, SWT_CURSOR, 32),
    SWT_BUSY_TAPS(0, 0), SWT_BUSY_TAPS(8, SWT_ADDRESSES), SWT_BUSY_TAPS(16, SWT_ADDRESSES),
    SWT_BUSY_TAPS(16, SWT_MEM), SWT_BUSY_TAPS(16, SWT_DRAM),
    SWT_PAIR(SWT_EARLY, 12, SWT_CPU_CURSOR, 64), SWT_PAIR(SWT_EARLY, 12, SWT_CPU_CURSOR, 80),
    SWT_PAIR(SWT_EARLY, 14, SWT_CPU_CURSOR, 64), SWT_PAIR(SWT_EARLY, 14, SWT_CPU_CURSOR, 80),
    SWT_PAIR(SWT_EARLY, 0, SWT_CPU_CURSOR, 64), SWT_PAIR(SWT_EARLY, 0, SWT_CPU_CURSOR, 80),
};

#define SLC_FIRST(slot) {8, SWT_ADDRESSES, 0, 0, 0, SWT_CURSOR, slot}
#define SLC_PAIR(slot) SWT_PAIR(0, 0, SWT_CURSOR, slot)
#define SLC_CURSORS(offer) \
    SWT_PAIR(SWT_EARLY, offer, SWT_CURSOR, 11), SWT_PAIR(SWT_EARLY, offer, SWT_CURSOR, 13), \
    SWT_PAIR(SWT_EARLY, offer, SWT_CURSOR, 17), SWT_PAIR(SWT_EARLY, offer, SWT_CURSOR, 21), \
    SWT_PAIR(SWT_EARLY, offer, SWT_CURSOR, 25), SWT_PAIR(SWT_EARLY, offer, SWT_CURSOR, 29), \
    SWT_PAIR(SWT_EARLY, offer, SWT_CURSOR, 32), SWT_PAIR(SWT_EARLY, offer, SWT_CURSOR, 36), \
    SWT_PAIR(SWT_EARLY, offer, SWT_CURSOR, 40), SWT_PAIR(SWT_EARLY, offer, SWT_CURSOR, 42), \
    SWT_PAIR(SWT_EARLY, offer, SWT_CURSOR, 44), SWT_PAIR(SWT_EARLY, offer, SWT_CURSOR, 56)
#define SLC_THIRD(reg, slot) SWT_PAIR(SWT_EARLY, 12, reg, slot)
#define SLC_MARK_PAIR(offer, slot) \
    SWT_PAIR(SWT_EARLY, offer, SWT_QUIET, slot), SWT_PAIR(SWT_EARLY, offer, SWT_QUIET, slot)

static const struct swt_arm slc_arms[] SLC_DATA = {
    SLC_FIRST(5), SLC_FIRST(9), SLC_FIRST(13), SLC_FIRST(17), SLC_FIRST(21),
    SLC_FIRST(25), SLC_FIRST(29), SLC_FIRST(36), SLC_FIRST(56),
    SLC_PAIR(5), SLC_PAIR(9), SLC_PAIR(13), SLC_PAIR(17), SLC_PAIR(24),
    SLC_PAIR(30), SLC_PAIR(36), SLC_PAIR(42), SLC_PAIR(49), SLC_PAIR(72),
    SLC_CURSORS(0), SLC_CURSORS(12),
    SLC_THIRD(SWT_BUSY, 13), SLC_THIRD(SWT_BUSY, 24), SLC_THIRD(SWT_BUSY, 32), SLC_THIRD(SWT_BUSY, 40),
    SLC_THIRD(SWT_BUSY, 42), SLC_THIRD(SWT_BUSY, 44), SLC_THIRD(SWT_BUSY, 48), SLC_THIRD(SWT_BUSY, 56),
    SLC_THIRD(SWT_FULL, 11), SLC_THIRD(SWT_FULL, 13), SLC_THIRD(SWT_FULL, 20),
    SLC_THIRD(SWT_FULL, 32), SLC_THIRD(SWT_FULL, 42),
    /* Marker pairs include both observed RI phases without moving the marked instruction. */
    SLC_MARK_PAIR(0, 11), SLC_MARK_PAIR(12, 11), SLC_MARK_PAIR(0, 14), SLC_MARK_PAIR(12, 14),
    SWT_PAIR(SWT_EARLY, 0, SWT_QUIET, 0), SWT_PAIR(SWT_EARLY, 12, SWT_QUIET, 0),
};

#define SSE_PAIR(gap, tap) {gap, SWT_ADDRESSES, 1, 0, 0, SWT_CURSOR, tap}
#define SSE_MARK(gap, tap) {gap, SWT_ADDRESSES, 1, 0, 0, SWT_QUIET, tap}
#define SSE_MARKS(gap) \
    SSE_MARK(gap, (gap) - 3), SSE_MARK(gap, (gap) - 3), \
    SSE_MARK(gap, (gap) + 1), SSE_MARK(gap, (gap) + 1)
static const struct swt_arm sse_arms[] SSE_DATA = {
    SSE_MARKS(8),
    SSE_PAIR(8, 9), SSE_PAIR(8, 10), SSE_PAIR(8, 11), SSE_PAIR(8, 12),
    SSE_PAIR(8, 13), SSE_PAIR(8, 14), SSE_PAIR(8, 16), SSE_PAIR(8, 18),
    SSE_PAIR(8, 20), SSE_PAIR(8, 21), SSE_PAIR(8, 22), SSE_PAIR(8, 24),
    SSE_PAIR(8, 26), SSE_PAIR(8, 27), SSE_PAIR(8, 28), SSE_PAIR(8, 29),
    SSE_PAIR(8, 30), SSE_PAIR(8, 31), SSE_PAIR(8, 32),
    SSE_MARKS(16),
    SSE_PAIR(16, 13), SSE_PAIR(16, 17), SSE_PAIR(16, 18), SSE_PAIR(16, 19),
    SSE_PAIR(16, 20), SSE_PAIR(16, 21), SSE_PAIR(16, 22), SSE_PAIR(16, 23),
    SSE_PAIR(16, 24), SSE_PAIR(16, 25), SSE_PAIR(16, 26), SSE_PAIR(16, 28),
    SSE_PAIR(16, 29), SSE_PAIR(16, 30), SSE_PAIR(16, 31), SSE_PAIR(16, 32),
    SSE_PAIR(16, 34), SSE_PAIR(16, 36), SSE_PAIR(16, 40),
    SSE_MARKS(56),
    SSE_PAIR(56, 53), SSE_PAIR(56, 57), SSE_PAIR(56, 58), SSE_PAIR(56, 59),
    SSE_PAIR(56, 60), SSE_PAIR(56, 61), SSE_PAIR(56, 62), SSE_PAIR(56, 63),
    SSE_PAIR(56, 64), SSE_PAIR(56, 65), SSE_PAIR(56, 66), SSE_PAIR(56, 70), SSE_PAIR(56, 76),
};
#undef SSE_MARKS
#undef SSE_MARK
#undef SSE_PAIR
#define SSE_ISOLATED(tap) {0, 0, 0, 0, 0, SWT_CURSOR, tap}
static const struct swt_arm sse_isolated_arms[] SSE_DATA = {
    SSE_ISOLATED(2), SSE_ISOLATED(3), SSE_ISOLATED(4), SSE_ISOLATED(5),
    SSE_ISOLATED(6), SSE_ISOLATED(8), SSE_ISOLATED(12), SSE_ISOLATED(16),
};
#undef SSE_ISOLATED
#undef SLC_MARK_PAIR
#undef SLC_THIRD
#undef SLC_CURSORS
#undef SLC_PAIR
#undef SLC_FIRST
#undef SWT_BUSY_TAPS
#undef SWT_PAIR_TAPS
#undef SWT_THIRD_TAPS
#undef SWT_PAIR

static const struct { uint8_t width, gap, first_cut; } spa_shapes[] SPA_DATA = {
    {SWD_SECOND_BYTES, 0, 1}, {128, 56, 1}, {136, 56, 1}, {136, 16, 8},
};
static const int8_t spa_markers[] SPA_DATA = {-6, -6, 2, 2};
enum {
    SPA_EXACT = -1, SPA_ADVANCES = 3,
    SPA_MARKERS = sizeof spa_markers / sizeof *spa_markers,
    SPA_CURSORS = 6, SPA_CUTS = SPA_MARKERS + SPA_CURSORS,
    SPA_SHIFTED = sizeof spa_shapes / sizeof *spa_shapes * SPA_ADVANCES * SPA_CUTS,
    SPA_PER_VISIT = SPA_SHIFTED + SPA_CUTS - 1,
};

enum {
    SWT_ARMS = sizeof swt_arms / sizeof *swt_arms,
    SLC_ARMS = sizeof slc_arms / sizeof *slc_arms,
    SSE_ARMS = sizeof sse_arms / sizeof *sse_arms,
    SSE_PAIRS_PER_VISIT = SSE_ARMS * sizeof swt_widths,
    SSE_PER_VISIT = SSE_PAIRS_PER_VISIT + sizeof sse_isolated_arms / sizeof *sse_isolated_arms,
    SWT_PER_VISIT = SWT_ARMS * sizeof swt_widths,
    SWT_ROWS = VISITS * SWT_PER_VISIT,
};

struct swt_row {
    uint32_t visit, arm, width, errors;
    uint32_t gap, second_addresses, second_offer, third_stage, third_offer, observer, cut;
    uint32_t ri_before, ri_after, pending, ack, dpc_current, dpc_status, local_value, guards;
    struct swd_clock clock;
    struct sdc_sp_state after;
    uint32_t ram[3][SWD_RAM_WORDS];
};

struct swt_packet {
    uint32_t magic, version, count, complete, flags, stride, per_visit;
    uint32_t first_rdram, second_rdram, third_rdram, first_local, second_local, third_local;
    uint32_t second_bytes, third_bytes, sample_local, words;
    uint32_t scan, scan_hash, dpc, line, release_age;
    uint32_t rsp_start, first_offer, save_pc, break_pc, cpu, cpu_release, cpu_irq;
    uint32_t vi_control, vi_origin, vi_h, vi_v, vi_width, vi_x, vi_y;
    struct swt_row rows[SWT_ROWS];
};

#define swt_report (*(struct swt_packet *)ACCU_SCRATCH(probe_packet))
_Static_assert(sizeof(struct swt_row) == 952 && offsetof(struct swt_packet, rows) == 144 &&
    sizeof swt_report + 64 <= ACCU_probe_packet_BYTES, "SWT1 packet fits the scope mailbox");
_Static_assert(SLC_ARMS <= SWT_ARMS, "SLC1 reuses the SWT1 packet capacity");
_Static_assert(VISITS * SSE_PER_VISIT <= SWT_ROWS && VISITS * SPA_PER_VISIT <= SWT_ROWS,
    "SSE1 and SPA1 reuse the SWT1 packet capacity");
_Static_assert(SWT_THIRD + SWD_RAM_WORDS * 4 < SWD_BASE + 2048 &&
    SWD_LOCAL1 + SWD_LOCAL_WORDS * 4 + 4 < SWT_LOCAL2 - 4 &&
    SWT_LOCAL2 + SWD_LOCAL_WORDS * 4 + 4 < 4096 && SWT_SAMPLE + 4 < SWD_LOCAL0 - 4,
    "SWT1 uses disjoint local and backing ranges");

static inline uint32_t swt_word(unsigned buffer, unsigned word)
{
    return buffer == 2 ? sca_write_word(word) ^ 0xa67b2e59u : swd_word(buffer, word);
}

static inline bool swt_only_successor(const struct swt_row *r)
{
    return r->width == SWD_SECOND_BYTES && !r->gap;
}

static SWT_CODE void swt_seed(void)
{
    swd_seed(SWD_LOCAL_WORDS);
    data_cache_hit_writeback_invalidate(pressure_ram(SWT_THIRD - 16), (SWD_RAM_WORDS + 8) * 4);
    volatile uint32_t *const ram = sca_ram(SWT_THIRD);
    volatile uint32_t *const local = sca_dmem + SWT_LOCAL2 / 4;
    ram[-1] = ram[SWD_RAM_WORDS] = local[-1] = local[SWD_LOCAL_WORDS] = SCA_GUARD;
    for (unsigned i = 0; i < SWD_RAM_WORDS; ++i)
        ram[i] = SCA_UNWRITTEN;
    for (unsigned i = 0; i < SWD_LOCAL_WORDS; ++i)
        local[i] = swt_word(2, i);
}

static SPA_CODE int spa_plan(struct swt_row *r, unsigned visit, unsigned arm)
{
    const bool exact = arm >= SPA_SHIFTED;
    const unsigned shape = exact ? 0 : arm / (SPA_ADVANCES * SPA_CUTS);
    const int advance = exact ? SPA_EXACT : (int)(arm / SPA_CUTS % SPA_ADVANCES);
    const unsigned cut = exact ? arm - SPA_SHIFTED : arm % SPA_CUTS;
    const unsigned gap = spa_shapes[shape].gap;
    const int from_offer = cut < SPA_MARKERS ? spa_markers[cut] :
        (int)(spa_shapes[shape].first_cut + cut - SPA_MARKERS + exact);
    *r = (struct swt_row){
        .visit = visit, .arm = arm, .width = spa_shapes[shape].width, .gap = gap,
        .second_addresses = gap ? SWT_ADDRESSES : 0, .second_offer = !!gap,
        .observer = cut < SPA_MARKERS ? SWT_QUIET : SWT_CURSOR, .cut = (uint32_t)((int)gap + from_offer),
    };
    return advance;
}

static SPA_CODE bool spa_shift(volatile uint32_t *code, unsigned offer, bool isolated, unsigned advance)
{
    const unsigned old_mem = offer - (isolated ? 3 : 2);
    const uint32_t mem = code[old_mem], dram = code[old_mem + 1];
    if (!mem || !dram)
        return false;
    code[old_mem] = code[old_mem + 1] = 0;
    if (isolated) {
        /* Shared outer signal slots leave the same staging and tap slots as in a pair. */
        if (code[offer - 5] || code[offer + 7])
            return false;
        code[offer - 5] = code[offer - 1];
        code[offer + 7] = code[offer + 1];
        code[offer - 1] = code[offer + 1] = 0;
    }
    const unsigned next_mem = offer - 2 - advance;
    if (code[next_mem] || code[next_mem + 1])
        return false;
    code[next_mem] = mem;
    code[next_mem + 1] = dram;
    return true;
}

static SWT_CODE bool swt_stage(const struct swt_row *r, int advance)
{
    const struct swd_case shape = {.bytes = r->width, .gap = r->gap};
    const struct swd_row witness = {.kind = SWQ_HEAD, .active = r->second_offer};
    const unsigned offer = accu_sp_drain_rsp_offer - accu_sp_drain_rsp;
    const unsigned save = accu_sp_drain_rsp_break - accu_sp_drain_rsp;
    if (swd_pc(accu_sp_drain_rsp_break) + 8 > 4096)
        return false;
    swt_seed();
    swd_stage(&witness, &shape);
    volatile uint32_t *const code = (void *)(uintptr_t)(0xa4001000u + SWD_RSP_PC);
    if (swt_only_successor(r)) {
        const unsigned pre = accu_sp_drain_rsp_pre - accu_sp_drain_rsp;
        code[pre - 2] = accu_sp_drain_queue[0]; /* mtc0 $5, SP_MEM_ADDR */
        sca_dmem[SWD_INPUT / 4] = SWD_SECOND;
    }

    /* Five scalar instructions replace early NOPs in every arm. */
    for (unsigned i = SWT_SEED_SLOT; i < SWT_SEED_SLOT + 5; ++i)
        if (code[i])
            return false;
    code[SWT_SEED_SLOT] = 0x34070000u | SWT_LOCAL2;          /* ori $7, $zero, local */
    code[SWT_SEED_SLOT + 1] = 0x3c0d0000u | (SWT_THIRD >> 16); /* lui $13, backing >> 16 */
    code[SWT_SEED_SLOT + 2] = 0x35ad0000u | (SWT_THIRD & 0xffff);
    code[SWT_SEED_SLOT + 3] = 0x340e0000u | (SWT_BYTES - 1);
    code[SWT_SEED_SLOT + 4] = 0x340c0000u | SWT_SHAM;

    if (r->gap) {
        if (!(r->second_addresses & SWT_MEM))
            code[offer + r->gap - 2] = 0;
        if (!(r->second_addresses & SWT_DRAM))
            code[offer + r->gap - 1] = 0;
    }
    if (advance != SPA_EXACT && !spa_shift(code, offer + r->gap, swt_only_successor(r), (unsigned)advance))
        return false;
    if (r->third_stage) {
        if (code[offer + r->third_stage] || code[offer + r->third_stage + 1])
            return false;
        code[offer + r->third_stage] = 0x40870000u;     /* mtc0 $7, SP_MEM_ADDR */
        code[offer + r->third_stage + 1] = 0x408d0800u; /* mtc0 $13, SP_DRAM_ADDR */
    }
    if (r->third_offer) {
        if (code[offer + r->third_offer])
            return false;
        code[offer + r->third_offer] = 0x408e1800u;     /* mtc0 $14, SP_WR_LEN */
    }
    const int cut = (int32_t)r->cut;
    if (cut < -(int)offer || cut >= SWD_WINDOW)
        return false;
    const unsigned tap = (unsigned)((int)offer + cut);
    if (r->observer != SWT_QUIET && r->observer != SWT_CPU_CURSOR) {
        if (code[tap])
            return false;
        code[tap] = r->observer == SWT_FULL ? 0x400c2800u :
            r->observer == SWT_BUSY ? 0x400c3000u : 0x400c0800u;
    } else if (r->observer == SWT_QUIET && cut) {
        if (code[tap])
            return false;
        code[tap] = *accu_sp_drain_phase_signal;
    }
    code[save + 1] = code[save];
    code[save] = 0xac0c0000u | SWT_SAMPLE;
    sca_dmem[SWT_SAMPLE / 4] = UINT32_MAX;
    fence();
    return true;
}

static SWT_CODE void swt_payload(struct swt_row *r, bool check_content)
{
    const bool only_successor = swt_only_successor(r);
    const unsigned bytes[] = {only_successor ? 0 : r->width,
        r->second_offer || only_successor ? SWD_SECOND_BYTES : 0, r->third_offer ? SWT_BYTES : 0};
    const unsigned local_offsets[] = {SWD_LOCAL0, SWD_LOCAL1, SWT_LOCAL2};
    bool standard = !r->third_stage && !r->third_offer && (r->second_offer || !r->second_addresses);
    standard |= r->third_stage == SWT_LATE && r->third_offer == SWT_SETTLED;
    for (unsigned buffer = 0; buffer < 3; ++buffer) {
        const volatile uint32_t *const ram = sca_ram(SWD_BASE + buffer * 0x200);
        const volatile uint32_t *const local = sca_dmem + local_offsets[buffer] / 4;
        bool bad = ram[-1] != SCA_GUARD || ram[SWD_RAM_WORDS] != SCA_GUARD ||
            local[-1] != SCA_GUARD || local[SWD_LOCAL_WORDS] != SCA_GUARD;
        for (unsigned i = 0; i < SWD_LOCAL_WORDS; ++i)
            bad |= local[i] != swt_word(buffer, i);
        r->guards |= (uint32_t)bad << buffer;
        for (unsigned i = 0; i < SWD_RAM_WORDS; ++i) {
            r->ram[buffer][i] = ram[i];
            if (check_content && standard &&
                r->ram[buffer][i] != (i < bytes[buffer] / 4 ? swt_word(buffer, i) : SCA_UNWRITTEN))
                r->errors |= SCA_BAD_PAYLOAD;
        }
    }
    if (r->guards)
        r->errors |= SCA_BAD_PAYLOAD;
}

static SWT_CODE bool swt_arm_sp(void)
{
    if (!quiet() || !pcr_parked() || (*mi & (SCA_MI_SP | MI_DP)))
        return false;
    *sp_status = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_BROKE | SP_WSTATUS_CLEAR_INTR |
        SP_WSTATUS_CLEAR_SSTEP | SP_WSTATUS_CLEAR_SIG0 | SP_WSTATUS_CLEAR_SIG1 | SP_WSTATUS_SET_INTR_BREAK;
    sca_regs[0] = SWD_PRIME_LOCAL;
    sca_regs[1] = SWD_PRIME;
    return true;
}

static SWT_CODE bool swt_capture(struct swt_row *r, unsigned break_pc)
{
    const bool cpu_cursor = r->observer == SWT_CPU_CURSOR;
    swd_live = (struct swd_clock){.mode = cpu_cursor ? SWD_DRAM : SWD_IRQ, .age = cpu_cursor ? r->cut : 0};
    r->ri_before = *(volatile const uint32_t *)FOOTPRINT_RI;
    const void *const code = ACCU_SCRATCH(cache_pressure_code);
    typedef unsigned (*run_fn)(struct swd_clock *, const void *);
    if (((run_fn)(uintptr_t)code)(&swd_live, code)) {
        r->errors |= BAD_PHASE;
        return false;
    }
    r->clock = swd_live;
    r->local_value = sca_dmem[SWT_SAMPLE / 4];
    r->after = sdc_sp();
    r->pending = *mi;
    r->dpc_current = dp[2];
    r->dpc_status = dp[3];
    r->ri_after = *(volatile const uint32_t *)FOOTPRINT_RI;

    if ((r->after.status & 15u) != 3 || r->after.pc != break_pc + 4)
        r->errors |= SCA_BAD_SP;
    const struct swd_clock *const c = &r->clock;
    if ((r->pending & (SCA_MI_SP | MI_DP)) != SCA_MI_SP || (!cpu_cursor && !(c->sample[0].value & 0x400)))
        r->errors |= BAD_IRQ;
    *sp_status = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_INTR | SP_WSTATUS_CLEAR_BROKE;
    fence();
    r->ack = *mi;
    if (r->ack & (SCA_MI_SP | MI_DP))
        r->errors |= BAD_IRQ;
    if (!pcr_parked() || !quiet() ||
        ((r->observer == SWT_QUIET || cpu_cursor) && r->local_value != SWT_SHAM) ||
        ((r->observer == SWT_FULL || r->observer == SWT_BUSY) && r->local_value > 1))
        r->errors |= BAD_DMA;
    if ((c->previous & 0x3fe) != SWD_LINE - 2 || (c->beam & 0x3fe) != SWD_LINE ||
        c->edge_hi - c->edge_lo >= 128 || c->release_hi - c->release_lo >= 64 ||
        c->release_lo - c->edge_hi < SWD_RELEASE_AGE ||
        c->release_lo - c->edge_hi >= SWD_RELEASE_AGE + 32 ||
        c->sample[0].hi - c->sample[0].lo >= 128 || (!cpu_cursor && !c->negative_hi))
        r->errors |= BAD_PHASE;
    if (!(r->ri_before & r->ri_after & 0x20000) || vi[9] || vi[10] != V_WINDOW)
        r->errors |= BAD_SETUP;
    return true;
}

static SWT_CODE void swt_trial(struct swt_row *r, const struct swt_packet *p, int advance)
{
    if (!swt_arm_sp() || !swt_stage(r, advance)) {
        r->errors |= BAD_SETUP;
        return;
    }
    if (swt_capture(r, p->break_pc)) {
        swt_payload(r, true);
        if (p->magic == SSE_MAGIC || p->magic == SPA_MAGIC) {
            if ((r->observer == SWT_CURSOR && (r->local_value & 0xff000007u)) ||
                r->after.dram != SWD_SECOND + SWD_SECOND_BYTES ||
                r->after.mem != SWD_LOCAL1 + SWD_SECOND_BYTES ||
                (r->after.rd != 0xff8 || r->after.wr != 0xff8))
                r->errors |= BAD_DMA;
            return;
        }
        if (p->magic != SLC_MAGIC)
            return;
        if (r->observer == SWT_CURSOR && (r->local_value & 0xff000007u))
            r->errors |= BAD_DMA;
        if (!r->second_offer) {
            for (unsigned bank = 0; bank < 3; ++bank)
                for (unsigned i = 0; i < SWD_RAM_WORDS; ++i)
                    if (r->ram[bank][i] != (!bank && i < r->width / 4 ? swt_word(0, i) : SCA_UNWRITTEN))
                        r->errors |= SCA_BAD_PAYLOAD;
        }
    }
}

static SWT_CODE void raster_sp_write_third_offer(struct accu_result *result, unsigned profile)
{
    if (get_tv_type() != TV_NTSC || get_memory_size() != 0x800000) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_rdp_sp_video(result))
        return;
    const uint32_t status = C0_STATUS();
    C0_WRITE_STATUS(status & ~1u);

    struct swt_packet *const p = &swt_report;
    const bool local_cursor = profile == ACCU_RDP_PUBLICATION_SP_OUTGOING_CURSOR;
    const bool second_end = profile == ACCU_RDP_PUBLICATION_SP_LOCAL_SECOND_END;
    const bool staging = profile == ACCU_RDP_PUBLICATION_SP_SECOND_ADDRESS_PHASE;
    const struct swt_arm *const arms = second_end ? sse_arms : local_cursor ? slc_arms : swt_arms;
    const unsigned arm_count = second_end ? SSE_ARMS : local_cursor ? SLC_ARMS : SWT_ARMS;
    const unsigned per_visit = staging ? SPA_PER_VISIT : second_end ? SSE_PER_VISIT : arm_count * sizeof swt_widths;
    struct swd_packet setup;
    swd_header(&setup, SWT_MAGIC, 0);
    *p = (struct swt_packet){
        .magic = staging ? SPA_MAGIC : second_end ? SSE_MAGIC : local_cursor ? SLC_MAGIC : SWT_MAGIC,
        .version = 1, .count = VISITS * per_visit,
        .stride = sizeof(struct swt_row), .per_visit = per_visit,
        .first_rdram = SWD_BASE, .second_rdram = SWD_SECOND, .third_rdram = SWT_THIRD,
        .first_local = SWD_LOCAL0, .second_local = SWD_LOCAL1, .third_local = SWT_LOCAL2,
        .second_bytes = SWD_SECOND_BYTES, .third_bytes = SWT_BYTES, .sample_local = SWT_SAMPLE, .words = SWD_RAM_WORDS,
        .scan = PRESS_SCAN, .dpc = PRESS_COMMAND, .line = SWD_LINE, .release_age = SWD_RELEASE_AGE,
        .rsp_start = SWD_RSP_PC, .first_offer = setup.rsp_offer,
        .save_pc = setup.rsp_break, .break_pc = setup.rsp_break + 4,
        .cpu = setup.cpu, .cpu_release = setup.cpu_release, .cpu_irq = setup.cpu_irq,
    };
    if (!swd_prepare(&setup)) {
        p->flags |= BAD_SETUP;
        goto done;
    }
    p->scan_hash = setup.scan_hash;
    p->vi_control = vi[0];
    p->vi_origin = vi[1];
    p->vi_h = vi[9];
    p->vi_v = vi[10];
    p->vi_width = vi[2];
    p->vi_x = vi[12];
    p->vi_y = vi[13];
    if (p->vi_control != VI_CONTROL || p->vi_origin != PRESS_SCAN || p->vi_h ||
        p->vi_v != V_WINDOW || p->vi_width != PRESS_WIDTH || p->vi_x != 512 || p->vi_y != 1024) {
        p->flags |= BAD_SETUP;
        goto done;
    }
    for (unsigned visit = 0; visit < VISITS; ++visit)
        for (unsigned i = 0; i < per_visit; ++i) {
            const unsigned arm = visit ? per_visit - 1 - i : i;
            struct swt_row *const r = &p->rows[p->complete++];
            int advance = SPA_EXACT;
            if (staging) {
                advance = spa_plan(r, visit, arm);
            } else {
                const bool isolated = second_end && arm >= SSE_PAIRS_PER_VISIT;
                const struct swt_arm *const plan = isolated ? &sse_isolated_arms[arm - SSE_PAIRS_PER_VISIT] :
                                                            &arms[arm % arm_count];
                *r = (struct swt_row){
                    .visit = visit, .arm = arm, .width = isolated ? SWD_SECOND_BYTES : swt_widths[arm / arm_count],
                    .gap = plan->gap, .second_addresses = plan->second_addresses, .second_offer = plan->second_offer,
                    .third_stage = plan->third_stage, .third_offer = plan->third_offer,
                    .observer = plan->observer, .cut = plan->cut,
                };
            }
            swt_trial(r, p, advance);
            p->flags |= r->errors;
            if (r->errors & (BAD_SETUP | SCA_BAD_SP | BAD_IRQ))
                goto done;
        }
    if (hash(sca_ram(PRESS_SCAN), PRESS_PIXELS / 2) != p->scan_hash)
        p->flags |= BAD_RENDER;
done:
    C0_WRITE_STATUS(status);
    accu_probe_capture(ACCU_RDP_SECOND_YIELD_PUBLICATION, p,
                       offsetof(struct swt_packet, rows) + p->complete * sizeof(struct swt_row));
    accu_exact(result, p->flags, 0);
    if (!p->flags)
        accu_exact(result, p->complete, p->count);
}

#undef SWT_DATA
#undef SWT_CODE
#undef SLC_DATA
#undef SSE_DATA
#undef SPA_CODE
#undef SPA_DATA
