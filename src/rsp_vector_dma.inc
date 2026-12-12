/* The resident vector worker, its save/restore path and operand checks
   come from rsp_vector_issue.c. Only this CPU sampler introduces DMA. */

#define RVD_TEXT(name) __attribute__((noinline, section(".text.accu64.after_scopes.final.4.rsp_vector_dma." #name)))
#define RVD_DATA __attribute__((section(".rodata.accu64.after_scopes.final.4.rsp_vector_dma")))

enum {
    RVD_SP = 1, RVD_DP = 2, RVD_BOTH = 3,
    RVD_BYTES = 320, RVD_LOCAL = 0x500,
    RVD_LIST = 0x1d0040, RVD_SAME_PAGE = 0x1d0200, RVD_OTHER_PAGE = 0x1d0a00,
    RVD_FIRST_AGE = 56, RVD_SPACED_GAP = 24, RVD_DEADLINE_MIN = 512,
    RVD_SIG_LIMIT = 12000, RVD_IRQ_LIMIT = 23000,
    RVD_ROWS = 2 * 2 * 2 * 2 * 4 * 2 * TAPS,
    RVD_BAD_DP = 0x100, RVD_BAD_PAYLOAD = 0x200, RVD_BAD_SAMPLE = 0x400, RVD_NO_CLOCK = 0x800,
    RVD_ABORT = BAD_SETUP | RVD_NO_CLOCK,
};
enum {
    RVD_SIG, RVD_IRQ, RVD_REG, RVD_STATUS, RVD_SOURCE, RVD_FIRST, RVD_LAST, RVD_CURRENT,
};

#define RVD_OLD UINT32_C(0xb489a8e5)
#define RVD_NEIGHBOR UINT32_C(0xda7166d2)
#define RVD_MI_DP UINT32_C(0x20)
#define RVD_DP_ACTIVE UINT32_C(0x742)

struct rvd_plan {
    uint32_t a_age, b_age, a_address, a_value, b_address, b_value, tap_address, target;
};
struct rvd_clock {
    uint32_t edge_lo, edge_hi, stop, release_lo, release_hi;
    uint32_t a_lo, a_hi, b_lo, b_hi, tap_lo, tap_hi, value, close;
};
struct rvd_row {
    uint32_t key, observer, target, flags;
    struct rvd_clock clock;
    uint32_t ri_before, ri_after, mi, ack, pc, status, mem, cursor, len;
    uint32_t start, end, current, dp_status, worker_hash, local_hash, guard_left, guard_right;
};
struct rvd_report {
    uint32_t magic, version, mode, count, failed, row_bytes;
    uint32_t imem, body, signal, stop, cpu, release, offer_a, offer_b, tap;
    uint32_t list, source[2], bytes, local, work[2][RVI_SLOTS];
    struct rvd_row rows[RVD_ROWS];
};

_Static_assert(sizeof(struct rvd_plan) == 32 && sizeof(struct rvd_clock) == 52 &&
               sizeof(struct rvd_row) == 136 &&
               offsetof(struct rvd_report, rows) == 208 &&
               sizeof(struct rvd_report) <= ACCU_probe_packet_BYTES,
               "Register plan and mailbox layout");
_Static_assert(RVD_LIST + RVD_BYTES <= RVD_SAME_PAGE - 8 &&
               (RVD_LIST >> 11) == (RVD_SAME_PAGE >> 11) &&
               (RVD_LIST >> 11) != (RVD_OTHER_PAGE >> 11) &&
               RVD_OTHER_PAGE + RVD_BYTES <= 0x200000 &&
               RVI_SCALAR_SAVE + 32 < RVD_LOCAL - 4 && RVD_LOCAL + RVD_BYTES < 0x1000,
               "SP local data and disjoint mapped command/source buffers");

static const uint8_t rvd_progress[] RVD_DATA = {64, 82, 96, 112, 136, 176, 248};
_Static_assert(2 * 2 * 2 * 4 * (RVD_CURRENT - RVD_REG + 1) * sizeof rvd_progress <= RVD_ROWS,
               "Progress profile fits in the mailbox");
static volatile uint32_t *const dp = (void *)0xa4100000u;
static volatile uint32_t *const mi_mode_word = (void *)0xa4300000u;
static volatile const uint32_t *const ri_select = (void *)0xa470000cu;
extern const uint32_t accu_rvd_cpu[], accu_rvd_cpu_end[], accu_rvd_release[];
extern const uint32_t accu_rvd_offer_a[], accu_rvd_offer_b[], accu_rvd_tap[];
typedef unsigned rvd_sampler(const struct rvd_plan *, struct rvd_clock *);

static inline uint32_t rvd_word(unsigned i)
{
    return 0x65f7e417u ^ (i * 0x11337795u);
}

static inline uint32_t rvd_command(unsigned i)
{
    /* One short mapped NOP range and a terminal FullSync. */
    return i == RVD_BYTES / 4 - 2 ? 0xe9000000u : 0;
}

static inline volatile uint32_t *rvd_ram(uint32_t physical)
{
    return (void *)(0xa0000000u | physical);
}

static RVD_TEXT(init_memory) void rvd_init_memory(const struct rvd_report *p)
{
    volatile uint32_t *const list = rvd_ram(p->list);
    volatile uint32_t *const same = rvd_ram(p->source[0]);
    volatile uint32_t *const other = rvd_ram(p->source[1]);
    data_cache_hit_writeback_invalidate(CachedAddr((void *)list), RVD_BYTES);
    data_cache_hit_writeback_invalidate(CachedAddr((void *)(same - 4)), RVD_BYTES + 16);
    data_cache_hit_writeback_invalidate(CachedAddr((void *)(other - 4)), RVD_BYTES + 16);
    same[-2] = other[-2] = rvd_word(0);
    same[-1] = other[-1] = ~rvd_word(0);
    for (unsigned i = 0; i < RVD_BYTES / 4; ++i) {
        list[i] = rvd_command(i);
        same[i] = other[i] = rvd_word(i);
    }
    sync_bus();
}

static inline uint32_t rvd_cpu_pc(const uint32_t *site)
{
    return ACCU_SCRATCH_BASE + FG_CODE_OFFSET + 4 * (site - accu_rvd_cpu);
}

static RVD_TEXT(patch) void rvd_patch(const uint32_t *site, uint32_t word)
{
    void *const address = (void *)rvd_cpu_pc(site);
    *(volatile uint32_t *)UncachedAddr(address) = word;
    sync_bus();
    inst_cache_hit_invalidate(address, 4);
}

static inline uint32_t rvd_hash(uint32_t hash, uint32_t word)
{
    return (hash ^ word) * 16777619u;
}

static RVD_TEXT(stage) bool rvd_stage(const struct rvd_report *p, uint32_t source)
{
    if (!quiet() || (*mi & (SP_IRQ | RVD_MI_DP)))
        return false;
    sp[4] = STOP_SP;
    *pc = RVI_IMEM;
    /* Staged addresses are not the public cursor. Complete a primer
       ending at the next transfer's first local and source words. */
    sp[0] = RVD_LOCAL - 8;
    sp[1] = source - 8;
    dmem[RVD_LOCAL / 4 - 2] = RVD_OLD;
    sync_bus();
    sp[2] = 7;
    sync_bus();
    const uint32_t primer = TICKS_READ();
    while ((sp[4] & DMA_FLAGS) && TICKS_READ() - primer < TICKS_FROM_MS(5)) {}
    if ((sp[4] & DMA_FLAGS) || sp[0] != RVD_LOCAL || sp[1] != source ||
        dmem[RVD_LOCAL / 4 - 2] != rvd_word(0) || dmem[RVD_LOCAL / 4 - 1] != ~rvd_word(0))
        return false;
    for (unsigned i = 0; i < 4; ++i)
        dmem[RVI_STORE / 4 + i] = GUARD;
    dmem[RVI_OUTPUT / 4] = 0;
    dmem[RVD_LOCAL / 4 - 1] = RVD_NEIGHBOR;
    for (unsigned i = 0; i < RVD_BYTES / 4; ++i)
        dmem[RVD_LOCAL / 4 + i] = RVD_OLD;
    dmem[(RVD_LOCAL + RVD_BYTES) / 4] = ~RVD_NEIGHBOR;
    sp[0] = RVD_LOCAL;
    sp[1] = source;
    dp[0] = p->list;
    sync_bus();
    dp[1] = p->list;                    /* preaccept an empty range outside the aperture */
    sync_bus();
    const uint32_t start = TICKS_READ();
    while ((dp[2] != p->list || (dp[3] & RVD_DP_ACTIVE)) &&
           TICKS_READ() - start < TICKS_FROM_MS(5)) {}
    return dp[2] == p->list && !(dp[3] & RVD_DP_ACTIVE) &&
           (sp[4] & (SP_STATUS_HALTED | SP_STATUS_BROKE | SP_STATUS_SIG0 | DMA_FLAGS)) == SP_STATUS_HALTED;
}

static RVD_TEXT(check_words) uint32_t rvd_check_words(struct rvd_row *r, const struct output *want)
{
    const bool transfer = r->key & RVD_SP;
    struct output actual;
    uint32_t flags = check_data(&actual, want, false) ? 0 : BAD_DATA;
    r->worker_hash = rvd_hash(rvd_hash(rvd_hash(rvd_hash(0, actual.iterations),
                                            actual.scalar), actual.word), actual.guard);
    for (unsigned k = 0; k < 5; ++k)
        for (unsigned i = 0; i < 8; ++i)
            r->worker_hash = rvd_hash(r->worker_hash, actual.lane[k][i]);

    uint32_t mismatch = 0;
    for (unsigned i = 0; i < RVD_BYTES / 4; ++i) {
        const uint32_t word = dmem[RVD_LOCAL / 4 + i];
        mismatch |= word ^ (transfer ? rvd_word(i) : RVD_OLD);
        mismatch |= rvd_ram(RVD_LIST)[i] ^ rvd_command(i);
        r->local_hash = rvd_hash(r->local_hash, word);
    }
    r->guard_left = dmem[RVD_LOCAL / 4 - 1];
    r->guard_right = dmem[(RVD_LOCAL + RVD_BYTES) / 4];
    if (mismatch || r->guard_left != RVD_NEIGHBOR || r->guard_right != ~RVD_NEIGHBOR)
        flags |= RVD_BAD_PAYLOAD;
    return flags;
}

static RVD_TEXT(visit) void rvd_visit(struct rvd_report *p, unsigned key, unsigned observer,
                                     unsigned target, const struct output *want)
{
    struct rvd_row *const r = &p->rows[p->count++];
    r->key = key;
    r->observer = observer;
    r->target = target;
    const bool sp_live = key & RVD_SP, dp_live = key & RVD_DP;
    const bool dp_first = key & 16;
    const uint32_t source = p->source[(key >> 3) & 1];
    const uint32_t end = p->list + RVD_BYTES;

    const uint32_t addresses[] = {
        [RVD_SIG] = 0xa4040010u, [RVD_IRQ] = 0xa4300008u, [RVD_REG] = 0,
        [RVD_STATUS] = 0xa4040010u, [RVD_SOURCE] = 0xa4040004u,
        [RVD_FIRST] = 0xa4000000u + RVD_LOCAL,
        [RVD_LAST] = 0xa4000000u + RVD_LOCAL + RVD_BYTES - 4,
        [RVD_CURRENT] = 0xa4100008u,
    };
    const struct rvd_plan plan = {
        RVD_FIRST_AGE, RVD_FIRST_AGE + ((key & 4) ? RVD_SPACED_GAP : 0),
        dp_first ? 0xa4100004u : 0xa4040008u, dp_first ? end : RVD_BYTES - 1,
        dp_first ? 0xa4040008u : 0xa4100004u, dp_first ? RVD_BYTES - 1 : end,
        addresses[observer], target,
    };
    rvd_patch(accu_rvd_offer_a, (dp_first ? dp_live : sp_live) ? *accu_rvd_offer_a : 0);
    rvd_patch(accu_rvd_offer_b, (dp_first ? sp_live : dp_live) ? *accu_rvd_offer_b : 0);
    rvd_patch(accu_rvd_tap, observer == RVD_REG ? 0x00001025u : *accu_rvd_tap);
    if (!rvd_stage(p, source)) {
        r->flags = BAD_SETUP;
        goto record;
    }

    r->ri_before = *ri_select;
    vi[0] = 0x13016;
    sync_bus();
    rvd_sampler *const sample = (void *)p->cpu;
    if (sample(&plan, &r->clock)) {
        r->flags = BAD_PHASE | RVD_NO_CLOCK;
        goto record;
    }
    r->ri_after = *ri_select;
    r->mi = *mi;
    r->pc = *pc;
    r->status = sp[4];
    r->mem = sp[0];
    r->cursor = sp[1];
    r->len = sp[2];
    r->start = dp[0];
    r->end = dp[1];
    r->current = dp[2];
    r->dp_status = dp[3];
    sp[4] = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_INTR;
    if (dp_live)
        *mi_mode_word = 0x800;
    sync_bus();
    r->ack = *mi;

    if (!quiet())
        r->flags |= BAD_SETUP;
    const struct rvd_clock *const c = &r->clock;
    if (c->edge_hi - c->edge_lo > 128 || c->stop - c->edge_hi > 128 ||
        c->release_lo - c->edge_hi < RVD_RELEASE_AGE ||
        c->release_lo - c->edge_hi > RVD_RELEASE_AGE + 12 ||
        c->release_hi - c->release_lo > 80 ||
        c->a_lo - c->release_hi < plan.a_age || c->b_lo - c->release_hi < plan.b_age ||
        c->a_hi - c->a_lo > 80 || c->b_hi - c->b_lo > 80 ||
        c->tap_lo - c->release_hi < target || c->tap_hi - c->tap_lo > 1024 ||
        c->close - c->release_hi < RVD_WAIT_AGE)
        r->flags |= BAD_PHASE;
    const uint32_t terminal = SP_STATUS_HALTED | SP_STATUS_BROKE | SP_STATUS_SIG0;
    if (!(r->mi & SP_IRQ) || (r->status & (terminal | DMA_FLAGS)) != terminal || r->pc != p->stop + 4 ||
        r->mem != RVD_LOCAL + (sp_live ? RVD_BYTES : 0) ||
        r->cursor != source + (sp_live ? RVD_BYTES : 0))
        r->flags |= BAD_RSP;
    if (!!(r->mi & RVD_MI_DP) != dp_live || r->start != p->list ||
        r->end != (dp_live ? end : p->list) || r->current != r->end || (r->dp_status & RVD_DP_ACTIVE))
        r->flags |= RVD_BAD_DP;
    if (r->ack & (SP_IRQ | RVD_MI_DP))
        r->flags |= BAD_ACK;
    if (observer == RVD_REG && c->value)
        r->flags |= BAD_CPU;
    if (observer == RVD_SOURCE &&
        (c->value < source || c->value > r->cursor || (c->value - source) % 8))
        r->flags |= RVD_BAD_SAMPLE;
    if (observer == RVD_CURRENT &&
        (c->value < p->list || c->value > r->current || (c->value - p->list) % 8))
        r->flags |= RVD_BAD_SAMPLE;
    if (observer == RVD_FIRST || observer == RVD_LAST) {
        const uint32_t tag = rvd_word(observer == RVD_FIRST ? 0 : RVD_BYTES / 4 - 1);
        if (c->value != RVD_OLD && (!sp_live || c->value != tag))
            r->flags |= RVD_BAD_SAMPLE;
    }
    if (observer == RVD_STATUS && !sp_live && (c->value & DMA_FLAGS))
        r->flags |= RVD_BAD_SAMPLE;
    r->flags |= rvd_check_words(r, want);

record:
    p->failed |= r->flags;
}

static RVD_TEXT(edges) void rvd_edges(struct rvd_report *p, unsigned key, unsigned observer,
                                     const struct output *want)
{
    const uint32_t mask = observer == RVD_SIG ? SP_STATUS_SIG0 : SP_IRQ;
    const uint32_t limit = observer == RVD_SIG ? RVD_SIG_LIMIT : RVD_IRQ_LIMIT;
    uint32_t low = RVD_DEADLINE_MIN, high = limit;
    for (unsigned i = 0; i < TAPS; ++i) {
        const bool upper = (i == 1) != !!(key & 16);
        const uint32_t target = i < 2 ? (upper ? limit : RVD_DEADLINE_MIN) : (low + high) / 2;
        rvd_visit(p, key, observer, target, want);
        struct rvd_row *const r = &p->rows[p->count - 1];
        if (r->flags & RVD_ABORT)
            break;
        const bool seen = r->clock.value & mask;
        if (i < 2 && seen != upper)
            p->failed |= (r->flags |= BAD_EDGE);
        if (seen)
            high = target;
        else
            low = target;
    }
}

static RVD_TEXT(run) void run_vector_dma(struct accu_result *result, unsigned mode)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_rdp_sp_video(result))
        return;
    struct rvd_report *const p = (void *)ACCU_SCRATCH(probe_packet);
    memset(p, 0, sizeof *p);
    p->magic = 0x52564431;                /* RVD1 */
    p->version = 1;
    p->mode = mode;
    p->row_bytes = sizeof(struct rvd_row);
    p->imem = RVI_IMEM;
    p->body = RVI_IMEM + 4 * (accu_rvi_body - accu_rvi_worker);
    p->signal = RVI_IMEM + 4 * (accu_rvi_signal - accu_rvi_worker);
    p->stop = RVI_IMEM + 4 * (accu_rvi_break - accu_rvi_worker);
    p->cpu = rvd_cpu_pc(accu_rvd_cpu);
    p->release = rvd_cpu_pc(accu_rvd_release);
    p->offer_a = rvd_cpu_pc(accu_rvd_offer_a);
    p->offer_b = rvd_cpu_pc(accu_rvd_offer_b);
    p->tap = rvd_cpu_pc(accu_rvd_tap);
    p->list = RVD_LIST;
    p->source[0] = RVD_SAME_PAGE;
    p->source[1] = RVD_OTHER_PAGE;
    p->bytes = RVD_BYTES;
    p->local = RVD_LOCAL;
    if (accu_rvd_cpu_end - accu_rvd_cpu != FG_CODE_BYTES / 4 ||
        !accu_probe_quiet_ntsc_video() || !quiet() ||
        !auxiliary(accu_rvi_save, accu_rvi_save_end)) {
        p->failed = BAD_SETUP;
        goto report;
    }
    const uint32_t status = C0_STATUS();
    C0_WRITE_STATUS(status & ~1u);
    restore_inputs();
    prepare();
    accu_install_code((void *)p->cpu, accu_rvd_cpu, FG_CODE_BYTES);
    rvd_init_memory(p);
    install(accu_rvi_worker, accu_rvi_worker_end);

    const enum kernel kernels[] = {MAC_INDEPENDENT, LQV_IMMEDIATE};
    for (unsigned worker = 0; worker < 2; ++worker)
        memcpy(p->work[worker], accu_rvi_bodies + kernels[worker] * RVI_SLOTS, sizeof p->work[worker]);
    for (unsigned visit = 0; visit < 2; ++visit)
        for (unsigned k = 0; k < 2; ++k) {
            const unsigned worker = k ^ visit;
            if (mode != RVD_DEADLINES && worker != (mode == RVD_LQV_PROGRESS))
                continue;
            struct output want;
            expected(kernels[worker], &want);
            for (unsigned i = 0; i < RVI_SLOTS; ++i)
                imem[p->body / 4 + i] = p->work[worker][i];
            sync_bus();
            for (unsigned i = 0; i < 16; ++i) {
                /* Reverse placement, gap, treatment and observer order together. */
                const unsigned key = worker * 32 + visit * 16 + (i ^ (visit ? 15 : 0));
                if (mode == RVD_DEADLINES) {
                    rvd_edges(p, key, RVD_SIG + visit, &want);
                    if (!(p->failed & RVD_ABORT))
                        rvd_edges(p, key, RVD_IRQ - visit, &want);
                } else {
                    for (unsigned j = 0; j <= RVD_CURRENT - RVD_REG; ++j) {
                        const unsigned observer = visit ? RVD_CURRENT - j : RVD_REG + j;
                        for (unsigned a = 0; a < sizeof rvd_progress; ++a) {
                            const unsigned index = visit ? sizeof rvd_progress - 1 - a : a;
                            rvd_visit(p, key, observer, rvd_progress[index], &want);
                            if (p->failed & RVD_ABORT)
                                goto restore;
                        }
                    }
                }
                if (p->failed & RVD_ABORT)
                    goto restore;
            }
        }
restore:
    if (!auxiliary(accu_rvi_restore, accu_rvi_restore_end))
        p->failed |= BAD_RESTORE;
    C0_WRITE_STATUS(status);
report:
    accu_probe_capture(ACCU_RSP_FOREGROUND, p, offsetof(struct rvd_report, rows) + p->count * sizeof p->rows[0]);
    accu_exact(result, p->failed, 0);
}
