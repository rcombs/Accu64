#define DIP_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.8.rdram_dpc_publication")))
#define DIP_DATA __attribute__((section(".rodata.accu64.after_scopes.final.8.rdram_dpc_publication")))

enum {
    DIP_PAGE, DIP_LOCAL_TAG, DIP_LOCAL_BUSY, DIP_LOCAL_DRAM, DIP_LOCAL_CURRENT,
    DIP_LOCAL_END, DIP_LOCAL_STATUS, DIP_CPU_STATUS, DIP_CPU_DRAM, DIP_CPU_TAG,
    DIP_SOURCE, DIP_SHAM, DIP_CPU_CURRENT, DIP_CPU_END, DIP_CPU_DPC_STATUS,
};
enum {
    DIP_MAGIC = 0x44495031, /* DIP1 */
    DIP_CPU_DELAY = 36, DIP_CPU_GATE = 168, DIP_LOCAL_GATE = 192,
    DIP_REWRITE = 0xf3a92e80u, DIP_SHAM_OFFSET = SP_OFFSET + 0x10,
    DIP_PRIMER = INC_THIRD + 0x480, DIP_PRIMER_DEST = 0x300,
};
static const uint8_t dip_delays[] DIP_DATA = {24, 28, 32, 36, 40, 44, 56};
static const uint8_t dip_slots[] DIP_DATA = {4, 20};
/* Add DPC witnesses at the local transition without putting extra reads
   in the tag or BUSY visit. Each entry selects one instruction. */
static const uint8_t dip_fine[][2] DIP_DATA = {
    {0, DIP_LOCAL_TAG}, {0, DIP_LOCAL_BUSY}, {12, DIP_LOCAL_TAG}, {12, DIP_LOCAL_BUSY},
    {24, DIP_LOCAL_TAG}, {24, DIP_LOCAL_BUSY}, {24, DIP_LOCAL_DRAM},
    {24, DIP_LOCAL_CURRENT}, {24, DIP_LOCAL_END}, {24, DIP_LOCAL_STATUS},
    {26, DIP_LOCAL_TAG}, {26, DIP_LOCAL_BUSY},
    {28, DIP_LOCAL_TAG}, {28, DIP_LOCAL_BUSY}, {28, DIP_LOCAL_CURRENT}, {28, DIP_LOCAL_STATUS},
    {40, DIP_LOCAL_TAG}, {40, DIP_LOCAL_BUSY},
};
static const uint16_t dip_cpu_ages[] DIP_DATA = {200, 208, 212, 224, 236, 272};
static const uint16_t dip_write_ages[] DIP_DATA = {184, 204, 206, 208, 210, 212, 216, 288};
static const uint8_t dip_page_keys[][2] DIP_DATA = {{28, 174}, {36, 192}, {36, 200}};
enum {
    DIP_LOCAL_ROWS = sizeof dip_delays * sizeof dip_slots * 6,
    DIP_FINE_ROWS = sizeof dip_fine / sizeof *dip_fine,
    DIP_CPU_ROWS = sizeof dip_cpu_ages / sizeof *dip_cpu_ages * 6,
    DIP_WRITE_ROWS = sizeof dip_write_ages / sizeof *dip_write_ages * 2,
    DIP_PAGE_ROWS = sizeof dip_page_keys / sizeof *dip_page_keys,
    DIP_ROWS = VISITS * 2 * 2 * (DIP_LOCAL_ROWS + DIP_FINE_ROWS + DIP_CPU_ROWS +
                                DIP_WRITE_ROWS + 2 * DIP_PAGE_ROWS),
};

struct dip_plan {
    struct incumbent_plan base;
    uint32_t address, cut, word;
};
struct dip_clock {
    struct incumbent_clock base;
    struct stamp tap;
    uint32_t value;
};
struct dip_key {
    uint8_t visit, live, swap, observer;
    uint16_t delay, gate, cut, probe;
};
struct dip_row {
    uint32_t sequence, flags;
    struct dip_key key;
    uint32_t beam_before, beam_at;
    struct stamp beam;
    uint32_t ri_before, ri_after;
    struct dip_clock clock;
    uint32_t local_value, dp_current, dp_end, dp_status, sp_status, sp_dram, sp_len, mi, ack;
    uint32_t tag_hi, tag_lo, source_word, sham_word, errors;
    struct stamp fullsync, irq;
};
struct dip_report {
    uint32_t magic, version, count, complete, flags, stride, owner, end, scan, line;
    uint32_t h, v, control, code, offer_pc, tap_pc, cpu_tap_pc, demand_pc;
    struct dip_row rows[DIP_ROWS];
};
#define dip (*(struct dip_report *)ACCU_SCRATCH(probe_packet))
_Static_assert(offsetof(struct dip_plan, address) == DIP_PLAN_TAP_ADDR &&
               offsetof(struct dip_plan, cut) == DIP_PLAN_TAP_AGE &&
               offsetof(struct dip_plan, word) == DIP_PLAN_TAP_WORD &&
               offsetof(struct dip_clock, tap) == DIP_CLOCK_TAP && sizeof(struct dip_row) == 204 &&
               sizeof dip <= ACCU_probe_packet_BYTES, "DIP1 packet and scratch layout");

extern const uint32_t accu_row_inc_poll_hook[], accu_row_inc_poll[];
extern const uint32_t accu_dip_extra[], accu_dip_extra_end[], accu_dip_enter_owner[];
extern const uint32_t accu_dip_tap[], accu_dip_access[], accu_dip_enter_poll[];

static DIP_CODE bool dip_install(void)
{
    const size_t base = (accu_row_inc_end - accu_row_cpu) * 4;
    const size_t extra = (accu_dip_extra_end - accu_dip_extra) * 4;
    if (base + extra > ACCU_grant_inc_code_BYTES || base % 32)
        return false;
    uint32_t *const code = (void *)ACCU_SCRATCH(grant_inc_code);
    accu_install_code(code, accu_row_cpu, base);
    accu_install_code(code + base / 4, accu_dip_extra, extra);
    return true;
}

static inline bool dip_write(unsigned observer)
{
    return observer == DIP_SOURCE || observer == DIP_SHAM;
}

static DIP_CODE void dip_stage_cpu(unsigned observer)
{
    uint32_t *const code = (void *)ACCU_SCRATCH(grant_inc_code);
    uint32_t *const extra = code + (accu_row_inc_end - accu_row_cpu);
    const bool cpu = observer >= DIP_CPU_STATUS;
    volatile uint32_t *const dispatch = UncachedAddr(code + (accu_row_inc_dispatch - accu_row_cpu));
    volatile uint32_t *const hook = UncachedAddr(code + (accu_row_inc_poll_hook - accu_row_cpu));
    const size_t bytes = ((accu_row_inc_end - accu_row_cpu) + (accu_dip_extra_end - accu_dip_extra)) * 4;
    const uint32_t *const worker = code + (accu_row_inc_worker - accu_row_cpu);
    *dispatch = inc_branch(code + (accu_row_inc_dispatch - accu_row_cpu), cpu ? extra : worker);
    *hook = cpu ? inc_branch(code + (accu_row_inc_poll_hook - accu_row_cpu),
                             extra + (accu_dip_tap - accu_dip_extra)) : *accu_row_inc_poll_hook;
    volatile uint32_t *const alias = UncachedAddr(code);
    alias[accu_row_inc_save_site - accu_row_cpu] = inc_branch(accu_row_inc_save_site, accu_row_inc_save);
    volatile uint32_t *const addon = UncachedAddr(extra);
    addon[accu_dip_enter_owner - accu_dip_extra] =
        inc_branch(extra + (accu_dip_enter_owner - accu_dip_extra), worker);
    addon[accu_dip_enter_poll - accu_dip_extra] =
        inc_branch(extra + (accu_dip_enter_poll - accu_dip_extra), code + (accu_row_inc_poll - accu_row_cpu));
    addon[accu_dip_access - accu_dip_extra] = dip_write(observer) ? 0xad560000u : *accu_dip_access;
    fence();
    inst_cache_hit_invalidate(code, bytes);
}

static DIP_CODE void dip_stage_rsp(const struct dip_key *key, uint32_t source)
{
    const struct incumbent_row cfg = {.kind = INC_DPC, .delay = key->delay, .source = source};
    inc_stage_rsp(&cfg);
    const unsigned offer = accu_first_rsp_offer - accu_first_rsp;
    imem[offer + 2] = accu_first_rsp[offer + 2];
    dmem[PGO_SP_RESULT / 4] = OLD;
    if (key->observer == DIP_PAGE)
        return;
    const unsigned tap = accu_first_rsp_read - accu_first_rsp;
    uint32_t opcode = *accu_first_rsp_read;
    switch (key->observer) {
    case DIP_LOCAL_TAG: opcode = inc_rsp_load(8, PGO_SP_OWNER_DEST); break;
    case DIP_LOCAL_BUSY: opcode = inc_rsp_mfc(8, 6); break;
    case DIP_LOCAL_DRAM: opcode = inc_rsp_mfc(8, 1); break;
    case DIP_LOCAL_CURRENT: opcode = inc_rsp_mfc(8, 10); break;
    case DIP_LOCAL_END: opcode = inc_rsp_mfc(8, 9); break;
    case DIP_LOCAL_STATUS: opcode = inc_rsp_mfc(8, 11); break;
    }
    imem[offer + 2] = 0;             /* SIG0 and SIG1 straddle RD_LEN. */
    imem[tap] = opcode;
    dmem[PGO_SP_TAP_DELAY / 4] = (tap - (key->observer < DIP_CPU_STATUS ? key->cut : 0)) * 4;
    /* Seed the queue output register in the slot after the observation.
       The ordinary drain still stores the observation and issues BREAK. */
    imem[tap + 1] = 0x00004825u;     /* or r9,zero,zero */
}

static DIP_CODE bool dip_prime_sp(void)
{
    sp[0] = DIP_PRIMER_DEST;
    sp[1] = DIP_PRIMER;
    sp[2] = 7;
    fence();
    const uint32_t start = TICKS_READ();
    while (sp[4] & 0xc) {
        if (TICKS_READ() - start >= TIMEOUT)
            return false;
    }
    return dmem[DIP_PRIMER_DEST / 4] == PRIME;
}

static inline bool dip_address(uint32_t address, uint32_t source)
{
    return address == source || address == source + 8 || address == DIP_PRIMER + 8 ||
           address == DIP_PRIMER;
}

static DIP_CODE bool dip_beam(struct dip_row *r)
{
    const uint32_t start = TICKS_READ();
    uint32_t last = start, prior = vi[4];
    do {
        const uint32_t now = TICKS_READ();
        const uint32_t line = vi[4];
        if ((prior & 0x3fe) == LINE - 2 && (line & 0x3fe) == LINE) {
            r->beam_before = prior;
            r->beam_at = line;
            r->beam.lo = last;
            r->beam.hi = TICKS_READ();
            return true;
        }
        prior = line;
        last = now;
    } while (last - start < TICKS_FROM_MS(45));
    return false;
}

static DIP_CODE void dip_finish(struct dip_row *r, uint32_t list, uint32_t source)
{
    const struct dip_key *const k = &r->key;
    r->dp_current = dp[2];
    r->dp_end = dp[1];
    r->dp_status = dp[3];
    r->sp_status = sp[4];
    r->sp_dram = sp[1];
    r->sp_len = sp[2];
    r->mi = *mi;
    if (r->dp_current != list + 8 || r->dp_end != list + 8 ||
        r->dp_status & DPC_BUSY_MASK || r->mi & MI_DP)
        r->flags |= BAD_DP;
    if ((r->sp_status & 0xd) != 1 || !(r->mi & MI_SP) || r->sp_dram != source + 8)
        r->flags |= BAD_SP;
    if (!(r->flags & (BAD_CLOCK | BAD_DP))) {
        r->fullsync.lo = TICKS_READ();
        dp[1] = list + 16;
        fence();
        r->fullsync.hi = TICKS_READ();
        do {
            const uint32_t lo = TICKS_READ();
            const uint32_t pending = *mi;
            const uint32_t hi = TICKS_READ();
            note_edge(&r->irq, lo, hi, pending & MI_DP);
        } while (!r->irq.hi && TICKS_READ() - r->fullsync.lo < TIMEOUT);
        if (!r->irq.hi || dp[2] != list + 16)
            r->flags |= BAD_DP;
    }
    r->ri_after = REG(RI_REFRESH);
    if (!(r->ri_before & r->ri_after & FIRST_REFRESH_ENABLED))
        r->flags |= BAD_CLOCK;
    sp[4] = SP_WSTATUS_CLEAR_INTR | SP_WSTATUS_SET_HALT;
    REG(0xa4300000u) = 0x800;
    fence();
    r->ack = *mi;
    if (r->ack & (MI_SP | MI_DP))
        r->flags |= BAD_ACK;
    if (r->sp_status & 0xc)
        return;

    const unsigned word = PGO_SP_OWNER_DEST / 4;
    const uint32_t initial = RHG_TAG_HIGH | k->swap, rewritten = DIP_REWRITE | k->swap;
    const volatile uint32_t *const backing = (void *)(uintptr_t)(0xa0000000u | list);
    r->local_value = dmem[PGO_SP_RESULT / 4];
    r->tag_hi = dmem[word];
    r->tag_lo = dmem[word + 1];
    r->source_word = REG(0xa0000000u | source);
    r->sham_word = REG(0xa0000000u | (source + (DIP_SHAM_OFFSET - SP_OFFSET)));
    r->errors += r->source_word != (k->observer == DIP_SOURCE ? rewritten : initial);
    r->errors += r->sham_word != (k->observer == DIP_SHAM ? rewritten : OLD);
    r->errors += r->tag_hi != initial && (k->observer != DIP_SOURCE || r->tag_hi != rewritten);
    r->errors += r->tag_lo != (RHG_TAG_LOW | k->swap) || dmem[word - 1] != OLD || dmem[word + 2] != OLD;
    r->errors += backing[-1] != OLD || backing[0] || backing[1] ||
                 backing[2] != 0xe9000000u || backing[3] || backing[4] != OLD;
    if (k->observer == DIP_LOCAL_TAG)
        r->errors += r->local_value != OLD && r->local_value != initial;
    if (k->observer == DIP_LOCAL_BUSY)
        r->errors += r->local_value > 1;
    if (k->observer == DIP_LOCAL_DRAM)
        r->errors += !dip_address(r->local_value, source);
    if (k->observer == DIP_CPU_TAG)
        r->errors += r->clock.value != OLD && r->clock.value != initial;
    if (k->observer == DIP_CPU_DRAM)
        r->errors += !dip_address(r->clock.value, source);
    if (r->errors)
        r->flags |= BAD_DATA;
}

static DIP_CODE void dip_visit(const struct dip_key *key)
{
    struct dip_row *const r = &dip.rows[dip.complete];
    r->sequence = ++dip.complete;
    r->key = *key;
    const uint32_t pages[] = {ARENA, RHG_NEAR};
    const uint32_t source = pages[key->swap] + SP_OFFSET, list = pages[!key->swap] + DP_OFFSET;
    sp[4] = SP_WSTATUS_SET_HALT | SP_CLEAR_SIGNAL | SP_WSTATUS_CLEAR_INTR | SP_WSTATUS_CLEAR_BROKE;
    REG(0xa4080000u) = 0;
    REG(0xa0000000u | source) = RHG_TAG_HIGH | key->swap;
    REG(0xa0000000u | (pages[key->swap] + DIP_SHAM_OFFSET)) = OLD;
    if (key->observer != DIP_PAGE && !dip_prime_sp()) {
        dip.flags |= r->flags = BAD_SETUP;
        return;
    }
    dip_stage_rsp(key, source);
    dip_stage_cpu(key->observer);
    dp[0] = INC_OLD_LIST;
    fence();
    dp[1] = INC_OLD_LIST;
    fence();
    const uint32_t begin = TICKS_READ();
    while (dp[2] != INC_OLD_LIST && TICKS_READ() - begin < TIMEOUT) {}
    if (dp[2] != INC_OLD_LIST || dp[3] & DPC_BUSY_MASK || *mi & (MI_SP | MI_DP)) {
        dip.flags |= r->flags = BAD_SETUP;
        return;
    }
    dp[0] = INC_OLD_LIST;
    fence();
    if (!dip_beam(r)) {
        dip.flags |= r->flags = BAD_BEAM;
        return;
    }
    vi[0] = 0;
    fence();
    r->ri_before = REG(RI_REFRESH);
    const uint32_t addresses[] = {0xa4040010u, 0xa4040004u, 0xa4000000u + PGO_SP_OWNER_DEST,
                                  0xa0000000u | source, 0xa0000000u | (pages[key->swap] + DIP_SHAM_OFFSET),
                                  0xa4100008u, 0xa4100004u, 0xa410000cu};
    const struct dip_plan plan = {
        .base = {
            .base = {.mode = RHG_PENDING_DP, .end = list + 8, .target = 0xa0000000u | (pages[key->probe] + CPU_OFFSET),
                     .prime = 0xa0000000u | RHG_CLEAN_PRIME, .age = INC_AGE, .checkpoint = key->gate},
            .owner_end = key->live ? INC_OLD_LIST + INC_OLD_BYTES : INC_OLD_LIST,
            .next_start = list,
        },
        .address = key->observer >= DIP_CPU_STATUS ? addresses[key->observer - DIP_CPU_STATUS] : 0,
        .cut = key->cut,
        .word = DIP_REWRITE | key->swap,
    };
    void *const code = ACCU_SCRATCH(grant_inc_code);
    const size_t bytes = 4 * (accu_row_inc_end - accu_row_cpu) +
        (key->observer >= DIP_CPU_STATUS ? 4 * (accu_dip_extra_end - accu_dip_extra) : 0);
    typedef void (*worker_fn)(const struct dip_plan *, struct dip_clock *, const void *, const void *);
    ((worker_fn)code)(&plan, &r->clock, code, (uint8_t *)code + bytes);
    const struct row_history_clock *const c = &r->clock.base.base;
    if (c->timeout || c->prime != (PRIME ^ PGO_CONSUME) || c->result != (DEMAND ^ PGO_CONSUME) ||
        (int32_t)(c->demand.lo - c->epoch) < INC_AGE ||
        (int32_t)(c->demand.lo - c->sp_done) < 0 || (int32_t)(c->demand.lo - c->dp_done) < 0 ||
        (key->observer >= DIP_CPU_STATUS &&
         ((int32_t)(r->clock.tap.lo - c->epoch) < key->cut ||
          (int32_t)(r->clock.tap.hi - r->clock.tap.lo) < 0)))
        r->flags |= BAD_CLOCK;
    dip_finish(r, list, source);
    vi[0] = dip.control;
    fence();
    dip.flags |= r->flags;
}

static DIP_CODE void dip_matrix(unsigned visit, unsigned live, unsigned swap)
{
    const unsigned rows = DIP_LOCAL_ROWS + DIP_FINE_ROWS + DIP_CPU_ROWS + DIP_WRITE_ROWS + DIP_PAGE_ROWS;
    for (unsigned i = 0; i < rows && !dip.flags; ++i) {
        unsigned j = ordered(i, rows, visit);
        struct dip_key key = {.visit = visit, .live = live, .swap = swap, .probe = swap};
        if (j < DIP_LOCAL_ROWS) {
            key.observer = DIP_LOCAL_TAG + j % 6;
            j /= 6;
            key.cut = dip_slots[j % sizeof dip_slots];
            key.delay = dip_delays[j / sizeof dip_slots];
            key.gate = DIP_LOCAL_GATE;
        } else if ((j -= DIP_LOCAL_ROWS) < DIP_FINE_ROWS) {
            key.cut = dip_fine[j][0];
            key.observer = dip_fine[j][1];
            key.delay = 36;
            key.gate = DIP_LOCAL_GATE;
        } else if ((j -= DIP_FINE_ROWS) < DIP_CPU_ROWS) {
            key.observer = j % 6 < 3 ? DIP_CPU_STATUS + j % 6 : DIP_CPU_CURRENT + j % 6 - 3;
            key.cut = dip_cpu_ages[j / 6];
            key.delay = DIP_CPU_DELAY;
            key.gate = DIP_CPU_GATE;
        } else if ((j -= DIP_CPU_ROWS) < DIP_WRITE_ROWS) {
            key.observer = DIP_SOURCE + j % 2;
            key.cut = dip_write_ages[j / 2];
            key.delay = DIP_CPU_DELAY;
            key.gate = DIP_CPU_GATE;
        } else {
            j -= DIP_WRITE_ROWS;
            key.observer = DIP_PAGE;
            key.delay = dip_page_keys[j][0];
            key.gate = dip_page_keys[j][1];
            for (unsigned p = 0; p < 2 && !dip.flags; ++p) {
                key.probe = ordered(p, 2, visit);
                dip_visit(&key);
            }
            continue;
        }
        dip_visit(&key);
    }
}

DIP_CODE void accu_rdram_dpc_publication(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC || get_memory_size() != 0x800000) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_rdp_sp_video(result))
        return;
    prepare_video();
    const uint32_t control = vi[0], h = vi[9], v = vi[10];
    memset(&dip, 0, sizeof dip);
    dip.magic = DIP_MAGIC;
    dip.version = 1;
    dip.count = DIP_ROWS;
    dip.stride = sizeof(struct dip_row);
    dip.owner = INC_OLD_LIST;
    dip.end = INC_OLD_LIST + INC_OLD_BYTES;
    dip.scan = SCAN;
    dip.line = LINE;
    dip.h = h;
    dip.v = v;
    dip.control = control;
    dip.code = (uintptr_t)ACCU_SCRATCH(grant_inc_code);
    dip.demand_pc = dip.code + 4 * (accu_row_cpu_load - accu_row_cpu);
    dip.offer_pc = 4 * (accu_first_rsp_offer - accu_first_rsp);
    dip.tap_pc = 4 * (accu_first_rsp_read - accu_first_rsp);
    dip.cpu_tap_pc = dip.code + 4 * ((accu_row_inc_end - accu_row_cpu) + (accu_dip_access - accu_dip_extra));
    if (!dip_install() || REG(0xa4500004u) || REG(0xa450000cu) & 0xc0000000u ||
        ((REG(0xa4600010u) | REG(0xa4800018u)) & 3) || *mi & (MI_SP | MI_DP)) {
        dip.flags = BAD_SETUP;
    } else {
        C0_WRITE_STATUS(C0_STATUS() & ~1u);
        dp[3] = 0x15;
        seed_row_history(ARENA, 0);
        seed_row_history(RHG_NEAR, 1);
        REG(0xa0000000u | RHG_CLEAN_PRIME) = PRIME;
        REG(0xa0000000u | DIP_PRIMER) = PRIME;
        REG(0xa0000000u | (DIP_PRIMER + 4)) = OLD;
        for (unsigned i = 0; i < INC_OLD_BYTES / 4; ++i)
            REG((0xa0000000u | INC_OLD_LIST) + 4 * i) = 0;
        for (unsigned i = 0; i < (unsigned)(accu_first_rsp_end - accu_first_rsp); ++i)
            imem[i] = accu_first_rsp[i];
        fence();
        struct row settle;
        if (!align_beam(&settle))
            dip.flags |= BAD_BEAM;
        for (unsigned visit = 0; visit < VISITS && !dip.flags; ++visit)
            for (unsigned s = 0; s < 2 && !dip.flags; ++s)
                for (unsigned a = 0; a < 2 && !dip.flags; ++a)
                    dip_matrix(visit, ordered(a, 2, visit), ordered(s, 2, visit));
    }
    if (dip.complete != dip.count)
        dip.flags |= BAD_SETUP;
    const size_t size = offsetof(struct dip_report, rows) + dip.count * sizeof *dip.rows;
    data_cache_hit_writeback(&dip, size);
    accu_probe_capture(ACCU_RDP_MAPPED_SP_PHASE, &dip, size);
    accu_exact(result, dip.flags, 0);
}
