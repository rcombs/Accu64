/* Independent schedules sharing only the calibrated demand body. */
#define INC_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.7.rdram_incumbent")))
#define INC_DATA __attribute__((section(".rodata.accu64.after_scopes.final.7.rdram_incumbent")))

enum { INC_ON_SP, INC_ON_DP, INC_ON_THIRD, INC_DPC, INC_NONE, INC_SP_SOLO };
enum {
    INC_MAGIC = 0x494e4331, INC_THIRD = ARENA + 0x1000, INC_OLD_LIST = INC_THIRD + 0x80,
    INC_OLD_BYTES = 896, INC_AGE = 340, INC_IDEAL_ROWS = 984,
    INC_DELAY = 0x10, INC_PRE_END = 0x110, INC_TAP_SP = 0x114,
    INC_TAP_DP = 0x118, INC_TAP_FOLLOW = 0x11c,
    INC_PRE_STATUS = 0x120, INC_POST_STATUS = 0x124,
    INC_NEXT_MAGIC = 0x494e4332,
};
static const uint8_t inc_delays[] INC_DATA = {28, 36, 44};
static const uint16_t inc_centers[] INC_DATA = {198, 216, 234};
static const int8_t inc_sp_skews[] INC_DATA = {-28, -16, -8, 0, 16};
static const int8_t inc_dpc_skews[] INC_DATA = {-24, -16, -8};
static const int8_t inc_idle_skews[] INC_DATA = {-28, -8, 16};
static const uint8_t inc_next_delays[] INC_DATA = {32, 34, 36, 38, 40};
static const int8_t inc_next_skews[] INC_DATA = {
    -14, -8, -7, -6, -5, -4, -3, -2, -1, 0, 1, 2, 3, 4, 5, 6, 7, 8, 14,
};
static const uint8_t inc_next_late[] INC_DATA = {196, 198, 200, 202, 204, 206, 208};
static const uint8_t inc_next_controls[] INC_DATA = {168, 182, 190, 198, 224};
enum {
    INC_NEXT_ROWS = VISITS * 2 * 2 *
        (sizeof inc_next_delays * sizeof inc_next_skews + sizeof inc_next_late +
         4 * sizeof inc_next_controls),
};

struct incumbent_plan {
    struct row_history_plan base;
    uint32_t owner_sp, owner_end, next_start;
};
struct incumbent_clock {
    struct row_history_clock base;
    uint32_t dp_offer_hi, dp_negative, sp_negative;
};
struct incumbent_row {
    uint32_t sequence, flags, visit, kind, placement, swap, probe, delay, gate;
    uint32_t tap, age, owner, source, list, target;
    uint32_t beam_before, beam_at, beam_lo, beam_hi, ri_before, ri_after;
    struct incumbent_clock clock;
    uint32_t queue_at_offer, pre_end, tap_sp, tap_dp, tap_current, tap_end, tail, follower;
    uint32_t sp_status, sp_dram, sp_len, dp_current, dp_end, dp_status, mi, ack;
    uint32_t tag_hi, tag_lo, errors;
    struct stamp fullsync, irq;
};
struct incumbent_report {
    uint32_t magic, version, count, completed, flags, stride, vi_control, vi_origin, h, v;
    uint32_t line, old_start, old_end, demand_pc, rsp_offer_pc, prime;
    struct incumbent_row rows[INC_IDEAL_ROWS];
};
#define incumbent (*(struct incumbent_report *)ACCU_SCRATCH(probe_packet))
_Static_assert(offsetof(struct incumbent_plan, owner_sp) == INC_PLAN_OWNER &&
               offsetof(struct incumbent_plan, owner_end) == INC_PLAN_OWNER_END &&
               offsetof(struct incumbent_plan, next_start) == INC_PLAN_NEXT &&
               sizeof(struct incumbent_clock) == 76 && sizeof(struct incumbent_row) == 252 &&
               (unsigned)INC_NEXT_ROWS <= (unsigned)INC_IDEAL_ROWS && sizeof incumbent <= ACCU_probe_packet_BYTES &&
               INC_OLD_LIST + INC_OLD_BYTES + 8 <= SCAN, "Independent incumbent observer layout");

extern const uint32_t accu_row_inc_dispatch[], accu_row_inc_save_site[];
extern const uint32_t accu_row_inc_worker[], accu_row_inc_save[], accu_row_inc_end[];

static inline __attribute__((always_inline)) uint32_t inc_branch(const uint32_t *from, const uint32_t *to)
{
    return 0x10000000u | ((to - from - 1) & 0xffffu);
}

static inline uint32_t inc_rsp_mfc(unsigned rt, unsigned rd)
{
    return 0x40000000u | (rt << 16) | (rd << 11);
}

static inline uint32_t inc_rsp_load(unsigned rt, unsigned addr)
{
    return 0x8c000000u | (rt << 16) | addr;
}

static inline uint32_t inc_rsp_save(unsigned rt, unsigned addr)
{
    return 0xac000000u | (rt << 16) | addr;
}

static INC_CODE void inc_stage_rsp(const struct incumbent_row *r)
{
    const unsigned offer = accu_first_rsp_offer - accu_first_rsp;
    const unsigned before = accu_first_rsp_before - accu_first_rsp;
    const unsigned mark = accu_first_rsp_marker - accu_first_rsp;
    /* Reuse four slots at the front of the old NOP lead. The offer PC and
       the post-offer local sampling PCs stay fixed across all runs. */
    imem[11] = inc_rsp_load(17, INC_DELAY);
    imem[12] = 0x2631ffffu;            /* addiu r17,r17,-1 */
    imem[13] = 0x1620fffeu;            /* bnez r17,12 */
    imem[14] = 0;
    imem[offer - 4] = r->tap ? inc_rsp_mfc(15, 9) : 0;
    imem[offer] = r->kind == INC_SP_SOLO ? 0 : *accu_first_rsp_offer;
    imem[before] = r->tap ? LOCAL_PEER_DP : 0;
    imem[before + 1] = r->tap ? LOCAL_PEER_END : 0;
    imem[accu_first_rsp_read - accu_first_rsp] = r->tap ?
        inc_rsp_load(8, PGO_SP_BLOCK_DATA + PGO_OWNER_LONG_BYTES - 4) : *accu_first_rsp_read;
    imem[before + 3] = r->tap ? inc_rsp_mfc(16, 4) : 0;
    imem[before + 4] = r->tap ? inc_rsp_mfc(17, 11) : 0;
    imem[mark + 0] = r->tap ? inc_rsp_load(18, PGO_SP_OWNER_DEST) : 0;
    imem[mark + 1] = r->tap ? inc_rsp_save(15, INC_PRE_END) : 0;
    imem[mark + 2] = r->tap ? inc_rsp_save(16, INC_TAP_SP) : 0;
    imem[mark + 3] = r->tap ? inc_rsp_save(17, INC_TAP_DP) : 0;
    imem[mark + 4] = r->tap ? inc_rsp_save(18, INC_TAP_FOLLOW) : 0;
    imem[mark + 5] = 0x08000000u | (accu_first_rsp_drain - accu_first_rsp);
    imem[mark + 6] = 0;
    if (incumbent.version == 2) {
        /* Bracket the offer with latch snapshots. Keep the RD_LEN PC,
           signal, queue sample and all later local sample PCs fixed. */
        imem[offer - 5] = inc_rsp_mfc(19, 11);
        imem[offer + 4] = inc_rsp_mfc(20, 11);  /* JR delay slot. */
        imem[mark + 5] = inc_rsp_save(19, INC_PRE_STATUS);
        imem[mark + 6] = inc_rsp_save(20, INC_POST_STATUS);
        imem[mark + 7] = 0x08000000u | (accu_first_rsp_drain - accu_first_rsp);
        imem[mark + 8] = 0;
    }

    dmem[INC_DELAY / 4] = r->delay;
    dmem[PGO_SP_SOURCE / 4] = r->source;
    dmem[PGO_SP_LEN / 4] = 7;
    dmem[PGO_SP_DEST / 4] = PGO_SP_OWNER_DEST;
    dmem[PGO_SP_TAP_DELAY / 4] = (before - r->tap) * 4;
    for (unsigned i = PGO_SP_BLOCK_DATA / 4 - 1; i <= (PGO_SP_BLOCK_DATA + PGO_OWNER_LONG_BYTES) / 4; ++i)
        dmem[i] = OLD;
    for (unsigned i = PGO_SP_OWNER_DEST / 4 - 1; i <= PGO_SP_OWNER_DEST / 4 + 2; ++i)
        dmem[i] = OLD;
    sp[0] = PGO_SP_BLOCK_DATA;
    sp[1] = r->owner;
}

static INC_CODE void inc_finish(struct incumbent_row *r)
{
    r->dp_current = dp[2];
    r->dp_end = dp[1];
    r->dp_status = dp[3];
    r->sp_status = sp[4];
    r->sp_dram = sp[1];
    r->sp_len = sp[2];
    r->mi = *mi;
    const bool solo = r->kind == INC_SP_SOLO;
    const uint32_t end = r->list + (solo ? 0 : 8);
    if (r->dp_current != end || r->dp_end != end || (r->dp_status & DPC_BUSY_MASK) || (r->mi & MI_DP))
        r->flags |= BAD_DP;
    if ((r->sp_status & 0xd) != 1 || !(r->mi & MI_SP) ||
        r->sp_dram != (solo ? r->owner + PGO_OWNER_LONG_BYTES : r->source + 8))
        r->flags |= BAD_SP;

    if (!solo && !(r->flags & (BAD_CLOCK | BAD_DP))) {
        r->fullsync.lo = TICKS_READ();
        dp[1] = r->list + 16;
        fence();
        r->fullsync.hi = TICKS_READ();
        do {
            const uint32_t lo = TICKS_READ();
            const uint32_t pending = *mi;
            const uint32_t hi = TICKS_READ();
            note_edge(&r->irq, lo, hi, pending & MI_DP);
        } while (!r->irq.hi && TICKS_READ() - r->fullsync.lo < TIMEOUT);
        if (!r->irq.hi || dp[2] != r->list + 16)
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

    if (!(r->sp_status & 0xc)) {
        const unsigned word = PGO_SP_OWNER_DEST / 4;
        r->tag_hi = dmem[word];
        r->tag_lo = dmem[word + 1];
        r->errors += r->tag_hi != (solo ? OLD : RHG_TAG_HIGH | r->swap);
        r->errors += r->tag_lo != (solo ? OLD : RHG_TAG_LOW | r->swap);
        r->errors += dmem[word - 1] != OLD || dmem[word + 2] != OLD;
        r->queue_at_offer = dmem[PGO_SP_QUEUE / 4];
        if (r->tap) {
            r->pre_end = dmem[INC_PRE_END / 4];
            r->tap_sp = dmem[INC_TAP_SP / 4];
            r->tap_dp = dmem[INC_TAP_DP / 4];
            r->tap_current = dmem[PGO_SP_PEER / 4];
            r->tap_end = dmem[PGO_SP_PEER_END / 4];
            r->tail = dmem[PGO_SP_RESULT / 4];
            r->follower = dmem[INC_TAP_FOLLOW / 4];
            if (incumbent.version == 2) {
                /* Preserve the original record width. DPC STATUS is retained in eleven bits; the queue uses the low ten. */
                r->queue_at_offer = (r->queue_at_offer & 0x3ff) | (dmem[INC_PRE_STATUS / 4] & 0x7ff) << 10;
                r->queue_at_offer |= (dmem[INC_POST_STATUS / 4] & 0x7ff) << 21;
            }
        }
        if (r->owner) {
            const volatile uint32_t *const backing = (void *)(uintptr_t)(0xa0000000u | r->owner);
            for (unsigned i = 0; i < PGO_OWNER_LONG_BYTES / 4; ++i)
                r->errors += dmem[PGO_SP_BLOCK_DATA / 4 + i] != backing[i];
            r->errors += dmem[PGO_SP_BLOCK_DATA / 4 - 1] != OLD ||
                         dmem[(PGO_SP_BLOCK_DATA + PGO_OWNER_LONG_BYTES) / 4] != OLD;
            if (r->tap)
                r->errors += r->tail != OLD && r->tail != block_word(PGO_OWNER_LONG_BYTES / 4 - 1);
        }
    }
    const volatile uint32_t *const list = (void *)(uintptr_t)(0xa0000000u | r->list);
    r->errors += list[-1] != OLD || list[0] || list[1] ||
                 list[2] != 0xe9000000u || list[3] || list[4] != OLD;
    if (r->errors)
        r->flags |= BAD_DATA;
}

struct incumbent_key {
    unsigned visit, kind, placement, swap, phase;
    int skew;
    unsigned probe, tap;
    unsigned delay, gate;
};

static INC_CODE void inc_visit(const struct incumbent_key *key)
{
    struct incumbent_row *const r = &incumbent.rows[incumbent.completed];
    const uint32_t pages[] = {ARENA, RHG_NEAR, INC_THIRD};
    r->sequence = incumbent.completed + 1;
    r->visit = key->visit;
    r->kind = key->kind;
    r->placement = key->placement;
    r->swap = key->swap;
    r->probe = key->probe;
    r->tap = key->tap;
    r->age = INC_AGE;
    r->delay = key->delay ? key->delay : inc_delays[key->phase];
    r->gate = key->gate ? key->gate : inc_centers[key->phase] + key->skew;
    r->owner = r->kind <= INC_ON_THIRD || r->kind == INC_SP_SOLO ?
               pages[r->placement == INC_ON_SP ? r->swap : r->placement == INC_ON_DP ? !r->swap : 2] : 0;
    r->source = pages[r->swap] + SP_OFFSET;
    r->list = pages[!r->swap] + DP_OFFSET;
    r->target = pages[r->probe] + CPU_OFFSET;
    sp[4] = SP_WSTATUS_SET_HALT | SP_CLEAR_SIGNAL | SP_WSTATUS_CLEAR_INTR | SP_WSTATUS_CLEAR_BROKE;
    REG(0xa4080000u) = 0;
    inc_stage_rsp(r);
    dp[0] = INC_OLD_LIST;
    fence();
    dp[1] = INC_OLD_LIST;
    fence();
    const uint32_t start = TICKS_READ();
    while (dp[2] != INC_OLD_LIST && TICKS_READ() - start < TIMEOUT) {}
    if (dp[2] != INC_OLD_LIST || dp[3] & DPC_BUSY_MASK || *mi & (MI_SP | MI_DP)) {
        incumbent.flags |= BAD_SETUP;
        return;
    }
    dp[0] = INC_OLD_LIST;
    fence();

    uint32_t beam = vi[4];
    uint32_t lo = TICKS_READ();
    const uint32_t deadline = lo + TICKS_FROM_MS(45);
    do {
        const uint32_t stamp = TICKS_READ();
        const uint32_t current = vi[4];
        if ((beam & 0x3fe) == LINE - 2 && (current & 0x3fe) == LINE) {
            r->beam_before = beam;
            r->beam_at = current;
            r->beam_lo = lo;
            r->beam_hi = TICKS_READ();
            break;
        }
        beam = current;
        lo = stamp;
    } while ((int32_t)(lo - deadline) < 0);
    if (!r->beam_hi) {
        incumbent.flags |= BAD_BEAM;
        return;
    }
    vi[0] = 0;
    fence();
    r->ri_before = REG(RI_REFRESH);
    const struct incumbent_plan plan = {
        .base = {
            .mode = RHG_PENDING_DP, .end = r->list + (r->kind == INC_SP_SOLO ? 0 : 8),
            .target = 0xa0000000u | r->target, .prime = 0xa0000000u | RHG_CLEAN_PRIME,
            .age = r->age, .checkpoint = r->gate,
        },
        .owner_sp = !!r->owner, .owner_end = r->kind == INC_DPC ? INC_OLD_LIST + INC_OLD_BYTES : INC_OLD_LIST,
        .next_start = r->list,
    };
    void *const code = ACCU_SCRATCH(grant_inc_code);
    typedef void (*worker_fn)(const struct incumbent_plan *, struct incumbent_clock *, const void *, const void *);
    ((worker_fn)code)(&plan, &r->clock, code, (uint8_t *)code + (accu_row_inc_end - accu_row_cpu) * 4);
    const struct row_history_clock *const c = &r->clock.base;
    if (c->timeout || c->prime != (PRIME ^ PGO_CONSUME) || c->result != (DEMAND ^ PGO_CONSUME) ||
        (int32_t)(c->demand.lo - c->epoch) < (int32_t)r->age ||
        (int32_t)(c->demand.lo - c->sp_done) < 0 || (int32_t)(c->demand.lo - c->dp_done) < 0)
        r->flags |= BAD_CLOCK;
    inc_finish(r);
    vi[0] = incumbent.vi_control;
    fence();
    incumbent.flags |= r->flags;
    ++incumbent.completed;
}

static INC_CODE void inc_matrix(unsigned v)
{
    for (unsigned o = 0; o < 5 && !incumbent.flags; ++o) {
        const unsigned owner = ordered(o, 5, v);
        const int8_t *const skews = owner < INC_DPC ? inc_sp_skews :
                                    owner == INC_DPC ? inc_dpc_skews : inc_idle_skews;
        const unsigned gates = owner < INC_DPC ? sizeof inc_sp_skews : sizeof inc_dpc_skews;
        const unsigned phases = owner == INC_NONE ? 1 : 3;
        for (unsigned s = 0; s < 2 && !incumbent.flags; ++s)
            for (unsigned p = 0; p < phases && !incumbent.flags; ++p)
                for (unsigned g = 0; g < gates && !incumbent.flags; ++g)
                    for (unsigned t = 0; t < 4 && !incumbent.flags; ++t) {
                        const unsigned flavor = ordered(t, 4, v);
                        const struct incumbent_key key = {
                            .visit = v, .kind = owner, .placement = owner, .swap = ordered(s, 2, v),
                            .phase = phases == 1 ? 1 : ordered(p, phases, v),
                            .skew = skews[ordered(g, gates, v)],
                            .probe = flavor & 1, .tap = flavor < 2 ? 0 : flavor == 2 ? 4 : 20,
                        };
                        inc_visit(&key);
                    }
    }
    for (unsigned o = 0; o < 3 && !incumbent.flags; ++o)
        for (unsigned s = 0; s < 2 && !incumbent.flags; ++s)
            for (unsigned p = 0; p < 3 && !incumbent.flags; ++p)
                for (unsigned t = 0; t < 2 && !incumbent.flags; ++t) {
                    const struct incumbent_key key = {
                        .visit = v, .kind = INC_SP_SOLO, .placement = ordered(o, 3, v),
                        .swap = ordered(s, 2, v), .phase = ordered(p, 3, v),
                        .tap = ordered(t, 2, v) ? 20 : 4,
                    };
                    inc_visit(&key);
                }
}

static INC_CODE void inc_next_pair(unsigned visit, unsigned kind, unsigned delay, unsigned gate, unsigned tap)
{
    for (unsigned s = 0; s < 2 && !incumbent.flags; ++s)
        for (unsigned p = 0; p < 2 && !incumbent.flags; ++p) {
            const struct incumbent_key key = {
                .visit = visit, .kind = kind, .placement = kind,
                .swap = ordered(s, 2, visit), .probe = ordered(p, 2, visit),
                .tap = tap, .delay = delay, .gate = gate,
            };
            inc_visit(&key);
        }
}

static INC_CODE void inc_next_matrix(unsigned visit)
{
    for (unsigned k = 0; k <= INC_NONE && !incumbent.flags; ++k) {
        const unsigned kind = ordered(k, INC_NONE + 1, visit);
        if (kind != INC_DPC) {
            for (unsigned g = 0; g < sizeof inc_next_controls && !incumbent.flags; ++g)
                inc_next_pair(visit, kind, 36, inc_next_controls[ordered(g, sizeof inc_next_controls, visit)], 4);
            continue;
        }
        for (unsigned d = 0; d < sizeof inc_next_delays && !incumbent.flags; ++d) {
            const unsigned phase = ordered(d, sizeof inc_next_delays, visit);
            const unsigned delay = inc_next_delays[phase];
            for (unsigned g = 0; g < sizeof inc_next_skews && !incumbent.flags; ++g)
                inc_next_pair(visit, kind, delay,
                              188 + 6 * phase + inc_next_skews[ordered(g, sizeof inc_next_skews, visit)], 4);
        }
        for (unsigned g = 0; g < sizeof inc_next_late && !incumbent.flags; ++g)
            inc_next_pair(visit, kind, 36, inc_next_late[ordered(g, sizeof inc_next_late, visit)], 12);
    }
}

static INC_CODE void inc_run(struct accu_result *result, bool next)
{
    if (get_tv_type() != TV_NTSC || get_memory_size() != 0x800000) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_rdp_sp_video(result))
        return;
    prepare_video();
    const uint32_t video[] = {vi[0], vi[1], vi[9], vi[10]};
    memset(&incumbent, 0, sizeof incumbent);
    incumbent.magic = next ? INC_NEXT_MAGIC : INC_MAGIC;
    incumbent.version = next ? 2 : 1;
    incumbent.count = next ? INC_NEXT_ROWS : INC_IDEAL_ROWS;
    incumbent.stride = sizeof(struct incumbent_row);
    incumbent.vi_control = video[0];
    incumbent.vi_origin = video[1];
    incumbent.h = video[2];
    incumbent.v = video[3];
    incumbent.line = LINE;
    incumbent.old_start = INC_OLD_LIST;
    incumbent.old_end = INC_OLD_LIST + INC_OLD_BYTES;
    incumbent.demand_pc = (uint32_t)(uintptr_t)ACCU_SCRATCH(grant_inc_code) + (accu_row_cpu_load - accu_row_cpu) * 4;
    incumbent.rsp_offer_pc = (accu_first_rsp_offer - accu_first_rsp) * 4;
    incumbent.prime = RHG_CLEAN_PRIME;
    const size_t bytes = (accu_row_inc_end - accu_row_cpu) * 4;
    if (bytes > ACCU_grant_inc_code_BYTES || REG(0xa4500004u) || (REG(0xa450000cu) & 0xc0000000u) ||
        ((REG(0xa4600010u) | REG(0xa4800018u)) & 3) || (*mi & (MI_SP | MI_DP))) {
        incumbent.flags = BAD_SETUP;
    } else {
        C0_WRITE_STATUS(C0_STATUS() & ~1u);
        dp[3] = 0x15;
        fence();
        for (unsigned p = 0; p < 3; ++p) {
            const uint32_t page = ARENA + p * 0x800;
            volatile uint32_t *const backing = (void *)(uintptr_t)(0xa0000000u | page);
            for (unsigned i = 0; i < PGO_OWNER_LONG_BYTES / 4; ++i)
                backing[i] = block_word(i);
        }
        seed_row_history(ARENA, 0);
        seed_row_history(RHG_NEAR, 1);
        REG(0xa0000000u | RHG_CLEAN_PRIME) = PRIME;
        for (unsigned i = 0; i < INC_OLD_BYTES / 4; ++i)
            REG((0xa0000000u | INC_OLD_LIST) + 4 * i) = 0;
        fence();

        uint32_t *const code = (void *)ACCU_SCRATCH(grant_inc_code);
        accu_install_code(code, accu_row_cpu, bytes);
        volatile uint32_t *const installed = UncachedAddr(code);
        installed[accu_row_inc_dispatch - accu_row_cpu] = inc_branch(accu_row_inc_dispatch, accu_row_inc_worker);
        installed[accu_row_inc_save_site - accu_row_cpu] = inc_branch(accu_row_inc_save_site, accu_row_inc_save);
        fence();
        inst_cache_hit_invalidate(code, bytes);
        for (unsigned i = 0; i < (unsigned)(accu_first_rsp_end - accu_first_rsp); ++i)
            imem[i] = accu_first_rsp[i];
        struct row settle;
        if (!align_beam(&settle))
            incumbent.flags = BAD_BEAM;
        for (unsigned v = 0; v < VISITS && !incumbent.flags; ++v) {
            if (next)
                inc_next_matrix(v);
            else
                inc_matrix(v);
        }
    }
    if (incumbent.completed != incumbent.count)
        incumbent.flags |= BAD_SETUP;
    const size_t length = offsetof(struct incumbent_report, rows) + incumbent.count * sizeof *incumbent.rows;
    data_cache_hit_writeback(&incumbent, length);
    accu_probe_capture(ACCU_RDP_MAPPED_SP_PHASE, &incumbent, length);
    accu_exact(result, incumbent.flags, 0);
}

INC_CODE void accu_rdram_incumbent(struct accu_result *result)
{
    inc_run(result, false);
}

__attribute__((noipa, section(".text.accu64.after_scopes.final.22.rdram_next_parcels")))
void accu_rdram_next_parcels(struct accu_result *result)
{
    inc_run(result, true);
}
