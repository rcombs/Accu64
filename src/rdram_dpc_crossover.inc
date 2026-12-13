#define CROSS_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.9.rdram_dpc_crossover")))
#define CROSS_DATA __attribute__((section(".rodata.accu64.after_scopes.final.9.rdram_dpc_crossover")))

enum { CROSS_EMPTY, CROSS_MAPPED, CROSS_PARKED, CROSS_BACKGROUNDS };
enum { CROSS_MAGIC = 0x44495032, CROSS_LOCAL_CENTRAL = 20 };
static const uint8_t cross_phase[][2] CROSS_DATA = {{32, 192}, {36, 176}, {36, 192}, {36, 208}, {40, 192}};
static const uint8_t cross_status_ages[][8] CROSS_DATA = {
    {180, 188, 192, 196, 200, 204, 208, 216},
    {172, 184, 188, 196, 200, 204, 208, 224},
    {204, 212, 216, 220, 224, 228, 232, 244},
};
static const uint8_t cross_store_ages[] CROSS_DATA = {184, 204, 208, 212, 236};
enum {
    CROSS_PHASES = sizeof cross_phase / sizeof *cross_phase,
    CROSS_MARKERS = sizeof *cross_status_ages,
    CROSS_LOCAL = DIP_LOCAL_STATUS - DIP_LOCAL_TAG + 1,
    CROSS_STORES = 2 * sizeof cross_store_ages,
    CROSS_ROWS = VISITS * 2 * CROSS_BACKGROUNDS *
        (CROSS_PHASES * (CROSS_MARKERS + CROSS_LOCAL) + 2 * CROSS_LOCAL + 3 * CROSS_STORES + 2),
};

struct cross_clock {
    struct dip_clock base;
    struct stamp start;
    uint32_t release_hi;
};
struct cross_row {
    uint32_t sequence, flags;
    struct dip_key key;
    uint32_t beam_before, beam_at;
    struct stamp beam;
    uint32_t ri_before, ri_after, epoch;
    struct stamp owner, release, start, end, tap, dpc_done, sp_done, demand;
    uint32_t tap_value, local_value, dp_current, dp_end, dp_status, sp_status, sp_dram, sp_len, mi, ack;
    uint32_t tag_hi, tag_lo, source_word, sham_word, errors;
    struct stamp fullsync, irq;
};
struct cross_report {
    uint32_t magic, version, count, completed, flags, stride, owner, end, line, h, v, control;
    uint32_t code, rsp_offer, rsp_tap, cpu_tap, cpu_start, cpu_end;
    struct cross_row rows[CROSS_ROWS];
};
#define crossover (*(struct cross_report *)ACCU_SCRATCH(probe_packet))

_Static_assert(offsetof(struct cross_clock, start) == DIP_CROSS_START &&
               offsetof(struct cross_clock, release_hi) == DIP_CROSS_RELEASE_HI &&
               sizeof(struct cross_row) == 188 && sizeof crossover <= ACCU_probe_packet_BYTES,
               "DIP2 packet and installed clock layout");

extern const uint32_t accu_row_inc_old_end[], accu_row_inc_gate[];
extern const uint32_t accu_cross_extra[], accu_cross_extra_end[], accu_cross_return_owner[];
extern const uint32_t accu_cross_schedule[], accu_cross_access[], accu_cross_start[], accu_cross_end[];
extern const uint32_t accu_cross_return_poll[];

static inline bool cross_parked(const struct dip_key *key)
{
    return key->live == CROSS_PARKED;
}

static CROSS_CODE bool cross_install(void)
{
    const size_t base = 4 * (accu_row_inc_end - accu_row_cpu);
    const size_t extra = 4 * (accu_cross_extra_end - accu_cross_extra);
    if (base + extra > ACCU_grant_inc_code_BYTES || base % 32)
        return false;
    uint32_t *const code = (void *)ACCU_SCRATCH(grant_inc_code);
    accu_install_code(code, accu_row_cpu, base);
    accu_install_code(code + base / 4, accu_cross_extra, extra);
    return true;
}

static CROSS_CODE void cross_stage_cpu(const struct dip_key *key)
{
    uint32_t *const code = (void *)ACCU_SCRATCH(grant_inc_code);
    const size_t base = accu_row_inc_end - accu_row_cpu;
    uint32_t *const extra = code + base;
    volatile uint32_t *const a = UncachedAddr(code), *const b = UncachedAddr(extra);
    const bool parked = cross_parked(key);
    a[accu_row_inc_old_end - accu_row_cpu] = parked ? 0 : *accu_row_inc_old_end;
    a[accu_row_inc_dispatch - accu_row_cpu] =
        inc_branch(code + (accu_row_inc_dispatch - accu_row_cpu), extra);
    a[accu_row_inc_gate - accu_row_cpu] = inc_branch(code + (accu_row_inc_gate - accu_row_cpu),
                                                   extra + (accu_cross_schedule - accu_cross_extra));
    a[accu_row_inc_save_site - accu_row_cpu] = inc_branch(accu_row_inc_save_site, accu_row_inc_save);
    b[accu_cross_return_owner - accu_cross_extra] =
        inc_branch(extra + (accu_cross_return_owner - accu_cross_extra), code + (accu_row_inc_worker - accu_row_cpu));
    b[accu_cross_return_poll - accu_cross_extra] =
        inc_branch(extra + (accu_cross_return_poll - accu_cross_extra), code + (accu_row_inc_poll - accu_row_cpu));
    b[accu_cross_start - accu_cross_extra] = parked ? 0 : *accu_cross_start;
    b[accu_cross_end - accu_cross_extra] = parked ? 0 : *accu_cross_end;
    b[accu_cross_access - accu_cross_extra] = dip_write(key->observer) ? 0xad560000u :
        key->observer == DIP_CPU_STATUS ? *accu_cross_access : 0;
    fence();
    inst_cache_hit_invalidate(code, 4 * (base + (accu_cross_extra_end - accu_cross_extra)));
}

/* The parked arm never submits a DPC range. Check that it stayed at the
   empty START through retirement and that only the SP interrupt is fresh. */
static CROSS_CODE void cross_finish_parked(struct dip_row *r, uint32_t source)
{
    const unsigned word = PGO_SP_OWNER_DEST / 4;
    const uint32_t original = RHG_TAG_HIGH | r->key.swap, rewritten = DIP_REWRITE | r->key.swap;
    const unsigned observer = r->key.observer;
    r->dp_current = dp[2];
    r->dp_end = dp[1];
    r->dp_status = dp[3];
    r->sp_status = sp[4];
    r->sp_dram = sp[1];
    r->sp_len = sp[2];
    r->mi = *mi;
    r->ri_after = REG(RI_REFRESH);
    if (r->dp_current != INC_OLD_LIST || r->dp_end != INC_OLD_LIST ||
        r->dp_status & DPC_BUSY_MASK || r->mi & MI_DP)
        r->flags |= BAD_DP;
    if ((r->sp_status & 0xd) != 1 || !(r->mi & MI_SP) || r->sp_dram != source + 8)
        r->flags |= BAD_SP;
    if (!(r->ri_before & r->ri_after & FIRST_REFRESH_ENABLED))
        r->flags |= BAD_CLOCK;
    sp[4] = SP_WSTATUS_CLEAR_INTR | SP_WSTATUS_SET_HALT;
    fence();
    r->ack = *mi;
    if (r->ack & (MI_SP | MI_DP))
        r->flags |= BAD_ACK;
    if (r->sp_status & 0xc)
        return;
    r->local_value = dmem[PGO_SP_RESULT / 4];
    r->tag_hi = dmem[word];
    r->tag_lo = dmem[word + 1];
    r->source_word = REG(0xa0000000u | source);
    r->sham_word = REG(0xa0000000u | (source + (DIP_SHAM_OFFSET - SP_OFFSET)));
    r->errors += r->source_word != (observer == DIP_SOURCE ? rewritten : original);
    r->errors += r->sham_word != (observer == DIP_SHAM ? rewritten : OLD);
    r->errors += r->tag_hi != original && (observer != DIP_SOURCE || r->tag_hi != rewritten);
    r->errors += r->tag_lo != (RHG_TAG_LOW | r->key.swap) || dmem[word - 1] != OLD || dmem[word + 2] != OLD;
    if (observer == DIP_LOCAL_TAG)
        r->errors += r->local_value != OLD && r->local_value != original;
    if (observer == DIP_LOCAL_BUSY)
        r->errors += r->local_value > 1;
    if (observer == DIP_LOCAL_DRAM)
        r->errors += !dip_address(r->local_value, source);
    if (r->errors)
        r->flags |= BAD_DATA;
}

static CROSS_CODE void cross_collect(struct cross_row *r, const struct dip_row *w, const struct cross_clock *clock)
{
    const struct row_history_clock *c = &clock->base.base.base;
    r->flags = w->flags;
    r->beam_before = w->beam_before;
    r->beam_at = w->beam_at;
    r->beam = w->beam;
    r->ri_before = w->ri_before;
    r->ri_after = w->ri_after;
    r->epoch = c->epoch;
    r->owner = (struct stamp){c->aux_offer, c->retouch_value};
    r->release = (struct stamp){c->sp_offer, clock->release_hi};
    r->start = clock->start;
    r->end = (struct stamp){c->dp_offer, clock->base.base.dp_offer_hi};
    r->tap = clock->base.tap;
    r->dpc_done = (struct stamp){clock->base.base.dp_negative, c->dp_done};
    r->sp_done = (struct stamp){clock->base.base.sp_negative, c->sp_done};
    r->demand = c->demand;
    r->tap_value = clock->base.value;
    r->local_value = w->local_value;
    r->dp_current = w->dp_current;
    r->dp_end = w->dp_end;
    r->dp_status = w->dp_status;
    r->sp_status = w->sp_status;
    r->sp_dram = w->sp_dram;
    r->sp_len = w->sp_len;
    r->mi = w->mi;
    r->ack = w->ack;
    r->tag_hi = w->tag_hi;
    r->tag_lo = w->tag_lo;
    r->source_word = w->source_word;
    r->sham_word = w->sham_word;
    r->errors = w->errors;
    r->fullsync = w->fullsync;
    r->irq = w->irq;
}

static CROSS_CODE void cross_visit(const struct dip_key *key)
{
    struct cross_row *const r = &crossover.rows[crossover.completed];
    r->sequence = ++crossover.completed;
    r->key = *key;
    struct dip_row work = {.key = *key};
    struct cross_clock clock = {0};
    const uint32_t pages[] = {ARENA, RHG_NEAR};
    const uint32_t source = pages[key->swap] + SP_OFFSET, list = pages[!key->swap] + DP_OFFSET;
    const bool parked = cross_parked(key);
    const bool cpu_tap = key->observer >= DIP_CPU_STATUS;
    sp[4] = SP_WSTATUS_SET_HALT | SP_CLEAR_SIGNAL | SP_WSTATUS_CLEAR_INTR | SP_WSTATUS_CLEAR_BROKE;
    REG(0xa4080000u) = 0;
    REG(0xa0000000u | source) = RHG_TAG_HIGH | key->swap;
    REG(0xa0000000u | (pages[key->swap] + DIP_SHAM_OFFSET)) = OLD;
    if (!dip_prime_sp()) {
        crossover.flags |= r->flags = BAD_SETUP;
        return;
    }
    dip_stage_rsp(key, source);
    cross_stage_cpu(key);
    dp[0] = INC_OLD_LIST;
    fence();
    dp[1] = INC_OLD_LIST;
    fence();
    const uint32_t begin = TICKS_READ();
    while (dp[2] != INC_OLD_LIST && TICKS_READ() - begin < TIMEOUT) {}
    if (dp[2] != INC_OLD_LIST || dp[3] & DPC_BUSY_MASK || *mi & (MI_SP | MI_DP)) {
        crossover.flags |= r->flags = BAD_SETUP;
        return;
    }
    if (!parked) {
        dp[0] = INC_OLD_LIST;
        fence();
    }
    if (!dip_beam(&work)) {
        crossover.flags |= r->flags = BAD_BEAM;
        return;
    }
    vi[0] = 0;
    fence();
    work.ri_before = REG(RI_REFRESH);
    const struct dip_plan plan = {
        .base = {
            .base = {.mode = RHG_PENDING_DP, .end = parked ? INC_OLD_LIST : list + 8,
                     .target = 0xa0000000u | (pages[key->swap] + CPU_OFFSET),
                     .prime = 0xa0000000u | RHG_CLEAN_PRIME, .age = INC_AGE, .checkpoint = key->gate},
            .owner_end = key->live == CROSS_MAPPED ? INC_OLD_LIST + INC_OLD_BYTES : INC_OLD_LIST,
            .next_start = list,
        },
        .address = key->observer == DIP_SOURCE ? 0xa0000000u | source :
                   key->observer == DIP_SHAM ? 0xa0000000u | (pages[key->swap] + DIP_SHAM_OFFSET) : 0xa4040010u,
        .cut = cpu_tap ? key->cut : key->gate,
        .word = DIP_REWRITE | key->swap,
    };
    void *const code = ACCU_SCRATCH(grant_inc_code);
    const size_t bytes = 4 * ((accu_row_inc_end - accu_row_cpu) + (accu_cross_extra_end - accu_cross_extra));
    typedef void (*worker_fn)(const struct dip_plan *, struct cross_clock *, const void *, const void *);
    ((worker_fn)code)(&plan, &clock, code, (uint8_t *)code + bytes);

    const struct row_history_clock *const c = &clock.base.base.base;
    const struct stamp tap = clock.base.tap;
    const bool tap_first = plan.cut < key->gate;
    if (c->timeout || c->prime != (PRIME ^ PGO_CONSUME) || c->result != (DEMAND ^ PGO_CONSUME) ||
        (int32_t)(c->demand.lo - c->epoch) < INC_AGE ||
        (int32_t)(c->demand.lo - c->sp_done) < 0 || (int32_t)(c->demand.lo - c->dp_done) < 0 ||
        (int32_t)(clock.start.lo - c->epoch) < key->gate ||
        (int32_t)(clock.start.hi - clock.start.lo) < 0 ||
        (int32_t)(c->dp_offer - clock.start.hi) < 0 ||
        (int32_t)(clock.base.base.dp_offer_hi - c->dp_offer) < 0 ||
        (int32_t)(tap.lo - c->epoch) < (int32_t)plan.cut ||
        (int32_t)(tap.hi - tap.lo) < 0 ||
        (tap_first ? (int32_t)(clock.start.lo - tap.hi) < 0 :
                     (int32_t)(tap.lo - clock.base.base.dp_offer_hi) < 0))
        work.flags |= BAD_CLOCK;
    if (parked)
        cross_finish_parked(&work, source);
    else
        dip_finish(&work, list, source);
    cross_collect(r, &work, &clock);
    vi[0] = crossover.control;
    fence();
    crossover.flags |= r->flags;
}

static CROSS_CODE void cross_phase_matrix(unsigned visit, unsigned live, unsigned swap, unsigned phase)
{
    const unsigned delay = cross_phase[phase][0], gate = cross_phase[phase][1];
    const unsigned slots = gate == 192 && delay == 36 ? 3 : 1;
    const unsigned stores = delay == 36 ? CROSS_STORES + (gate == 208 ? 2 : 0) : 0;
    const unsigned count = CROSS_MARKERS + slots * CROSS_LOCAL + stores;
    for (unsigned i = 0; i < count && !crossover.flags; ++i) {
        unsigned j = ordered(i, count, visit);
        struct dip_key key = {.visit = visit, .live = live, .swap = swap, .probe = swap,
                              .delay = delay, .gate = gate};
        if (j < CROSS_MARKERS) {
            key.observer = DIP_CPU_STATUS;
            key.cut = cross_status_ages[(delay - 32) / 4][j];
        } else if ((j -= CROSS_MARKERS) < slots * CROSS_LOCAL) {
            const uint8_t gaps[] = {CROSS_LOCAL_CENTRAL, 4, 28};
            key.observer = DIP_LOCAL_TAG + j % CROSS_LOCAL;
            key.cut = gaps[j / CROSS_LOCAL];
        } else {
            j -= slots * CROSS_LOCAL;
            key.observer = DIP_SOURCE + j % 2;
            key.cut = j < CROSS_STORES ? cross_store_ages[j / 2] : 206;
        }
        cross_visit(&key);
    }
}

CROSS_CODE void accu_rdram_dpc_crossover(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC || get_memory_size() != 0x800000) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_rdp_sp_video(result))
        return;
    prepare_video();
    const uint32_t control = vi[0], h = vi[9], v = vi[10];
    memset(&crossover, 0, sizeof crossover);
    crossover.magic = CROSS_MAGIC;
    crossover.version = 1;
    crossover.count = CROSS_ROWS;
    crossover.stride = sizeof(struct cross_row);
    crossover.owner = INC_OLD_LIST;
    crossover.end = INC_OLD_LIST + INC_OLD_BYTES;
    crossover.line = LINE;
    crossover.h = h;
    crossover.v = v;
    crossover.control = control;
    crossover.code = (uintptr_t)ACCU_SCRATCH(grant_inc_code);
    crossover.rsp_offer = 4 * (accu_first_rsp_offer - accu_first_rsp);
    crossover.rsp_tap = 4 * (accu_first_rsp_read - accu_first_rsp);
    const uintptr_t extra = crossover.code + 4 * (accu_row_inc_end - accu_row_cpu);
    crossover.cpu_tap = extra + 4 * (accu_cross_access - accu_cross_extra);
    crossover.cpu_start = extra + 4 * (accu_cross_start - accu_cross_extra);
    crossover.cpu_end = extra + 4 * (accu_cross_end - accu_cross_extra);
    if (!cross_install() || REG(0xa4500004u) || REG(0xa450000cu) & 0xc0000000u ||
        ((REG(0xa4600010u) | REG(0xa4800018u)) & 3) || *mi & (MI_SP | MI_DP)) {
        crossover.flags = BAD_SETUP;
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
            crossover.flags |= BAD_BEAM;
        for (unsigned visit = 0; visit < VISITS && !crossover.flags; ++visit)
            for (unsigned s = 0; s < 2 && !crossover.flags; ++s)
                for (unsigned a = 0; a < CROSS_BACKGROUNDS && !crossover.flags; ++a)
                    for (unsigned p = 0; p < CROSS_PHASES && !crossover.flags; ++p)
                        cross_phase_matrix(visit, ordered(a, CROSS_BACKGROUNDS, visit),
                                           ordered(s, 2, visit), ordered(p, CROSS_PHASES, visit));
    }
    if (crossover.completed != crossover.count)
        crossover.flags |= BAD_SETUP;
    const size_t bytes = offsetof(struct cross_report, rows) + crossover.count * sizeof *crossover.rows;
    data_cache_hit_writeback(&crossover, bytes);
    accu_probe_capture(ACCU_RDP_MAPPED_SP_PHASE, &crossover, bytes);
    accu_exact(result, crossover.flags, 0);
}
