#include "rsp_cop2_issue_layout.h"

#define RCI_TEXT(name) __attribute__((noipa, section(".text.accu64.after_scopes.final.118.rsp_cop2_issue." #name)))

enum { RCI_MAGIC = 0x52434931 }; /* RCI1 */
enum { RCI_DEPENDENCY, RCI_LOAD_BEFORE, RCI_STORE_AFTER, RCI_REDIRECT };
enum { RCI_MFC2, RCI_CFC2, RCI_MTC2, RCI_CTC2, RCI_MOVES };
enum { RCI_BNE, RCI_BGTZ, RCI_J, RCI_JR, RCI_REDIRECTS };
enum {
    RCI_SLOTS = 4, RCI_DISTANCES = 3, RCI_ARMS = 2,
    RCI_GROUPS_DEP = RCI_MOVES * RCI_SLOTS * RCI_ARMS,
    RCI_GROUPS_MEM = RCI_MOVES * RCI_DISTANCES * RCI_ARMS,
    RCI_GROUPS_BRANCH = RCI_REDIRECTS * RCI_ARMS,
    RCI_PER_VISIT = RCI_GROUPS_DEP + 2 * RCI_GROUPS_MEM + RCI_GROUPS_BRANCH,
    RCI_GROUPS = VISITS * RCI_PER_VISIT,
    RCI_SIG_LIMIT = 16384, RCI_DMA_TAP = 96, RCI_SHOTS = TAPS,
};

struct rci_output {
    uint32_t iterations, sum, word, guard, transfer, fillers, vco, vcc, vce, reserved[3];
    uint16_t vector[2][8];
};
struct rci_shot {
    uint32_t target, flags;
    struct rvd_clock clock;
    uint32_t mi, status, pc, ack, mem, dram, rd, wr;
};
struct rci_group {
    uint32_t sequence, visit, profile, op, gap, active, dma, count, flags, dma_hash, output_hash;
    int32_t last_negative, first_positive;
    uint32_t body[RCI_WORDS];
    struct rci_output final;
    struct rci_shot shots[RCI_SHOTS];
};
struct rci_header {
    uint32_t magic, version, count, flags, groups, stride, per_visit, shots, boot_checks;
    uint32_t imem, body, signal, stop, cpu, release, offer, tap;
    uint32_t iterations, slots, limit, source, local, bytes, dma_age, dma_tap;
    uint32_t source_hash, observer_address;
};
struct rci_packet {
    struct rci_header header;
    struct rci_shot dma_checks[VISITS * RCI_GROUPS_BRANCH];
    struct rci_group groups[RCI_GROUPS];
};
#define rci_report (*(struct rci_packet *)ACCU_SCRATCH(probe_packet))

extern const uint32_t accu_rci_save[], accu_rci_save_end[], accu_rci_restore[], accu_rci_restore_end[];
extern const uint32_t accu_rci_worker[], accu_rci_body[], accu_rci_signal[], accu_rci_break[], accu_rci_worker_end[];
static bool rci_extra_saved;

_Static_assert(sizeof(struct rci_output) == 80 && offsetof(struct rci_output, vector[0]) == RCI_VECTOR5 &&
               offsetof(struct rci_output, vector[1]) == RCI_VECTOR6 && sizeof(struct rci_shot) == 92 &&
               sizeof(struct rci_group) == 1392 && offsetof(struct rci_packet, groups) == 1580 &&
               sizeof rci_report + 64 <= ACCU_probe_packet_BYTES &&
               RCI_MEM_STORE - 4 >= RVI_INPUT + 5 * 16 && RCI_MEM_STORE + 8 <= RCI_MEM_SOURCE - 4 &&
               RCI_MEM_SOURCE + 8 <= RVI_OUTPUT && RVI_OUTPUT + sizeof(struct rci_output) < RVI_SAVED &&
               RCI_EXTRA >= RVI_SCALAR_SAVE + 32 && RCI_CONTROL + 12 < RVD_LOCAL - 8 &&
               RCI_SIG_LIMIT + 256 < RVD_WAIT_AGE,
               "RCI1 fixed operand, state-save, clock and packet layout");

static RCI_TEXT(cleanup) void rci_cleanup(void)
{
    if (vector_saved)
        auxiliary(accu_rvi_restore, accu_rvi_restore_end);
    if (rci_extra_saved)
        auxiliary(accu_rci_restore, accu_rci_restore_end);
    vector_saved = false;
    rci_extra_saved = false;
    accu_probe_restore_sp_video();
}

static inline uint32_t rci_cop2(unsigned sub, unsigned rt, unsigned rd)
{
    return 0x48000000u | sub << 21 | rt << 16 | rd << 11;
}

static inline uint32_t rci_vector(unsigned fn, unsigned dest, unsigned left, unsigned right)
{
    return 0x4a000000u | right << 16 | left << 11 | dest << 6 | fn;
}

static inline uint32_t rci_move(unsigned op, bool independent_flag)
{
    switch (op) {
    case RCI_MFC2: return rci_cop2(0, 6, 1);  /* v1[0] */
    case RCI_CFC2: return rci_cop2(2, 6, 1);  /* VCC */
    case RCI_MTC2: return rci_cop2(4, 6, 5);  /* v5[0] */
    default:       return rci_cop2(6, 6, independent_flag ? 0 : 1);
    }
}

static RCI_TEXT(make_body) void rci_make_body(const struct rci_header *p, struct rci_group *g)
{
    for (unsigned i = 0; i < RCI_WORDS; ++i)
        g->body[i] = 0x24e70001u;                   /* Independent scalar filler counter. */
    if (g->profile == RCI_REDIRECT) {
        const unsigned target = p->body + 4 * RCI_REDIRECT_TARGET;
        const unsigned delta = RCI_REDIRECT_TARGET - RCI_REDIRECT_SLOT - 1;
        uint32_t branch;
        switch (g->op) {
        case RCI_BNE:  branch = 0x14200000u | delta; break;
        case RCI_BGTZ: branch = 0x1c200000u | delta; break;
        case RCI_J:    branch = 0x08000000u | target / 4; break;
        default:       branch = 0x01000008u; break; /* JR $8, same aligned target. */
        }
        g->body[RCI_REDIRECT_SLOT] = branch;
        g->body[RCI_REDIRECT_SLOT + 2] = g->body[RCI_REDIRECT_SLOT + 3] = 0x24a50001u;
        return;
    }

    for (unsigned i = 0; i < RCI_WORDS; i += 8) {
        uint32_t *const cell = g->body + i;
        if (g->profile == RCI_DEPENDENCY) {
            cell[3 - g->gap] = g->op == RCI_MTC2 ? rci_cop2(4, 6, 6) :
                                rci_move(g->op, g->op == RCI_CTC2 && !g->active);
            if (g->op < RCI_MTC2) {
                cell[4] = 0x00802021u | (g->active ? 6u << 16 : 0);
            } else {
                /* The shared v6 destination prevents MTC2 and either
                   consumer from pairing at zero spacing. Only the
                   dependent consumer also reads that destination. */
                cell[4] = g->op == RCI_MTC2 ? rci_vector(0x2c, 6, g->active ? 6 : 3, 2) :
                                            rci_vector(0x27, 6, 1, 2);
                /* The consumer position and following vector slot are fixed. */
                cell[5] = rci_vector(0x2c, 0, 1, 2);
                cell[6] = 0x38c60000u | RCI_TRANSFER;
            }
        } else {
            cell[3] = rci_move(g->op, false);
            if (g->profile == RCI_LOAD_BEFORE)
                cell[3 - g->gap] = g->active ? 0x8c050000u | RCI_MEM_SOURCE : 0x34050000u | RCI_VALUE;
            else
                cell[3 + g->gap] = g->active ? 0xac050000u | RCI_MEM_STORE : 0x00a02825u;
        }
    }
}

static RCI_TEXT(expected) void rci_expected(const struct rci_group *g, struct rci_output *out)
{
    const bool dependency = g->profile == RCI_DEPENDENCY;
    *out = (struct rci_output){
        .iterations = RCI_ITERATIONS, .word = RCI_VALUE, .guard = GUARD,
        .transfer = RCI_TRANSFER, .vcc = RCI_VCC,
        .fillers = RCI_ITERATIONS * (g->profile == RCI_REDIRECT ? 13 : dependency && g->op >= RCI_MTC2 ? 8 : 12),
    };
    if (g->profile == RCI_REDIRECT)
        return;
    if (g->op <= RCI_CFC2) {
        out->transfer = g->op == RCI_MFC2 ? inputs[0][0] : RCI_VCC;
        if (dependency && g->active)
            out->sum = RCI_ITERATIONS * 2 * out->transfer;
    } else if (dependency) {
        if (g->op == RCI_CTC2 && g->active)
            out->vcc = 0;
        for (unsigned i = 0; i < 8; ++i)
            out->vector[1][i] = g->op == RCI_MTC2 ? (g->active ? (i == 0) : inputs[2][i] ^ inputs[1][i]) :
                                out->vcc & (1u << i) ? inputs[0][i] : inputs[1][i];
    } else if (g->op == RCI_MTC2) {
        out->vector[0][0] = RCI_TRANSFER;
    } else {
        out->vcc = RCI_TRANSFER;
    }
}

static RCI_TEXT(stage) bool rci_stage(const struct rci_header *p)
{
    if (!quiet() || (*mi & (SP_IRQ | RVD_MI_DP)))
        return false;
    sp[4] = STOP_SP;
    *pc = p->imem;
    /* The RVD1 primer completes before the measured release. It
       normalizes the published address in both live and dry visits. */
    sp[0] = p->local - 8;
    sp[1] = p->source - 8;
    dmem[p->local / 4 - 2] = RVD_OLD;
    sync_bus();
    sp[2] = 7;
    sync_bus();
    const uint32_t start = TICKS_READ();
    while ((sp[4] & DMA_FLAGS) && TICKS_READ() - start < TICKS_FROM_MS(5)) {}
    if ((sp[4] & DMA_FLAGS) || sp[0] != p->local || sp[1] != p->source ||
        dmem[p->local / 4 - 2] != rvd_word(0) || dmem[p->local / 4 - 1] != ~rvd_word(0))
        return false;
    dmem[p->local / 4 - 1] = RVD_NEIGHBOR;
    dmem[(p->local + p->bytes) / 4] = ~RVD_NEIGHBOR;
    for (unsigned i = 0; i < p->bytes / 4; ++i)
        dmem[p->local / 4 + i] = RVD_OLD;
    dmem[RCI_MEM_SOURCE / 4 - 1] = GUARD;
    dmem[RCI_MEM_SOURCE / 4] = RCI_VALUE;
    dmem[RCI_MEM_SOURCE / 4 + 1] = ~GUARD;
    dmem[RCI_MEM_STORE / 4 - 1] = GUARD;
    dmem[RCI_MEM_STORE / 4] = RVD_OLD;
    dmem[RCI_MEM_STORE / 4 + 1] = ~GUARD;
    for (unsigned i = 0; i < sizeof(struct rci_output) / 4; ++i)
        dmem[RVI_OUTPUT / 4 + i] = 0;
    dmem[RVI_OUTPUT / 4 + 3] = GUARD;
    dmem[(RVI_OUTPUT + sizeof(struct rci_output)) / 4] = ~GUARD;
    sp[0] = p->local;
    sp[1] = p->source;
    sync_bus();
    return true;
}

static RCI_TEXT(check_data) uint32_t rci_check_data(const struct rci_header *p, struct rci_group *g,
                                                   const struct rci_output *want)
{
    volatile const uint32_t *const words = dmem + RVI_OUTPUT / 4;
    struct rci_output *const d = &g->final;
    *d = (struct rci_output){
        .iterations = words[0], .sum = words[1], .word = words[2], .guard = words[3], .transfer = words[4],
        .fillers = words[5], .vco = words[6], .vcc = words[7], .vce = words[8],
    };
    uint32_t hash = 2166136261u;
    for (unsigned i = 0; i < sizeof *d / 4; ++i)
        hash = rvd_hash(hash, words[i]);
    g->output_hash = hash;
    for (unsigned v = 0; v < 2; ++v)
        for (unsigned i = 0; i < 4; ++i) {
            const uint32_t pair = words[RCI_VECTOR5 / 4 + v * 4 + i];
            d->vector[v][i * 2] = pair >> 16;
            d->vector[v][i * 2 + 1] = pair;
        }
    const uint32_t store = g->profile == RCI_STORE_AFTER && g->active ? RCI_VALUE : RVD_OLD;
    uint32_t flags = 0;
    if (memcmp(d, want, sizeof *d) || dmem[RCI_MEM_SOURCE / 4 - 1] != GUARD ||
        dmem[RCI_MEM_SOURCE / 4] != RCI_VALUE || dmem[RCI_MEM_SOURCE / 4 + 1] != ~GUARD ||
        dmem[RCI_MEM_STORE / 4 - 1] != GUARD || dmem[RCI_MEM_STORE / 4] != store ||
        dmem[RCI_MEM_STORE / 4 + 1] != ~GUARD || dmem[(RVI_OUTPUT + sizeof *d) / 4] != ~GUARD)
        flags |= BAD_DATA;
    uint32_t mismatch = 0;
    hash = 2166136261u;
    for (unsigned i = 0; i < p->bytes / 4; ++i) {
        const uint32_t word = dmem[p->local / 4 + i];
        mismatch |= word ^ (g->dma ? rvd_word(i) : RVD_OLD);
        hash = rvd_hash(hash, word);
    }
    g->dma_hash = hash;
    if (mismatch || dmem[p->local / 4 - 1] != RVD_NEIGHBOR ||
        dmem[(p->local + p->bytes) / 4] != ~RVD_NEIGHBOR)
        flags |= RVD_BAD_PAYLOAD;
    return flags;
}

static RCI_TEXT(shot) uint32_t rci_shot(const struct rci_header *p, struct rci_group *g, struct rci_shot *t,
                                       const struct rci_output *want)
{
    if (!rci_stage(p))
        return BAD_SETUP;
    const struct rvd_plan plan = {
        .a_age = RVD_FIRST_AGE, .b_age = RVD_FIRST_AGE,
        .a_address = 0xa4040008u, .a_value = RVD_BYTES - 1,
        .b_address = 0xa4040008u, .tap_address = p->observer_address, .target = t->target,
    };
    vi[0] = 0x13016;
    sync_bus();
    rvd_sampler *const run = (void *)p->cpu;
    if (run(&plan, &t->clock))
        return BAD_PHASE | RVD_NO_CLOCK;

    t->mi = *mi;
    t->status = sp[4];
    t->pc = *pc;
    t->mem = sp[0];
    t->dram = sp[1];
    t->rd = sp[2];
    t->wr = sp[3];
    sp[4] = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_INTR;
    sync_bus();
    t->ack = *mi;

    const struct rvd_clock *const c = &t->clock;
    uint32_t flags = 0;
    if (c->edge_hi - c->edge_lo > 128 || c->stop - c->edge_hi > 128 ||
        c->release_lo - c->edge_hi - RVD_RELEASE_AGE > 12 || c->release_hi - c->release_lo > 80 ||
        c->a_lo - c->release_hi < plan.a_age || c->b_lo - c->release_hi < plan.b_age ||
        c->a_hi - c->a_lo > 80 || c->b_hi - c->b_lo > 80 ||
        c->tap_lo - c->release_hi < t->target || c->tap_hi - c->tap_lo > 128 ||
        c->close - c->release_hi < RVD_WAIT_AGE)
        flags |= BAD_PHASE;
    const uint32_t terminal = SP_STATUS_HALTED | SP_STATUS_BROKE | SP_STATUS_SIG0;
    const uint32_t bytes = g->dma ? p->bytes : 0;
    if (!(t->mi & SP_IRQ) || (t->status & (terminal | DMA_FLAGS)) != terminal || t->pc != p->stop + 4 ||
        t->mem != p->local + bytes || t->dram != p->source + bytes ||
        (!g->dma && (c->value & DMA_FLAGS)))
        flags |= BAD_RSP;
    if (!quiet() || (t->mi & RVD_MI_DP))
        flags |= BAD_SETUP;
    if (t->ack & (SP_IRQ | RVD_MI_DP))
        flags |= BAD_ACK;
    return flags | rci_check_data(p, g, want);
}

static RCI_TEXT(measure) void rci_measure(struct rci_packet *p, struct rci_group *g)
{
    struct rci_output want;
    rci_expected(g, &want);
    for (unsigned i = 0; i < RCI_WORDS; ++i)
        imem[p->header.body / 4 + i] = g->body[i];
    sync_bus();
    rvd_patch(accu_rvd_offer_a, g->dma ? *accu_rvd_offer_a : 0);
    if (g->profile == RCI_REDIRECT) {
        struct rci_shot *const t = &p->dma_checks[p->header.boot_checks++];
        *t = (struct rci_shot){.target = RCI_DMA_TAP};
        g->flags |= t->flags = rci_shot(&p->header, g, t, &want);
        if (g->flags & (BAD_SETUP | BAD_RSP | BAD_ACK | RVD_NO_CLOCK))
            return;
    }

    uint32_t low = 0, high = RCI_SIG_LIMIT;
    g->last_negative = INT32_MIN;
    g->first_positive = INT32_MAX;
    for (unsigned i = 0; i < RCI_SHOTS; ++i) {
        struct rci_shot *const t = &g->shots[g->count++];
        const bool upper = (i == 1) != (g->visit != 0);
        t->target = i < 2 ? (upper ? high : low) : (low + high) / 2;
        g->flags |= t->flags = rci_shot(&p->header, g, t, &want);
        if (g->flags & (BAD_SETUP | BAD_RSP | BAD_ACK | RVD_NO_CLOCK))
            return;
        const struct rvd_clock *const c = &t->clock;
        const bool seen = c->value & SP_STATUS_SIG0;
        if (i < 2 && seen != upper) {
            g->flags |= BAD_EDGE;
            return;
        }
        if (seen) {
            const int32_t bound = c->tap_hi - c->release_lo;
            if (bound < g->first_positive)
                g->first_positive = bound;
            high = t->target;
        } else {
            const int32_t bound = c->tap_lo - c->release_hi;
            if (bound > g->last_negative)
                g->last_negative = bound;
            low = t->target;
        }
    }
    if (g->first_positive - g->last_negative > 128 || g->last_negative - g->first_positive > 24)
        g->flags |= BAD_EDGE;
}

static RCI_TEXT(key) void rci_key(struct rci_group *g, unsigned index)
{
    if (index < RCI_GROUPS_DEP) {
        g->profile = RCI_DEPENDENCY;
        g->op = index / (RCI_SLOTS * RCI_ARMS);
        g->gap = index / RCI_ARMS % RCI_SLOTS;
        g->active = index % RCI_ARMS;
    } else if (index < RCI_GROUPS_DEP + 2 * RCI_GROUPS_MEM) {
        index -= RCI_GROUPS_DEP;
        g->profile = RCI_LOAD_BEFORE + index / RCI_GROUPS_MEM;
        g->op = index / (RCI_DISTANCES * RCI_ARMS) % RCI_MOVES;
        g->gap = 1 + index / RCI_ARMS % RCI_DISTANCES;
        g->active = index % RCI_ARMS;
    } else {
        index -= RCI_GROUPS_DEP + 2 * RCI_GROUPS_MEM;
        g->profile = RCI_REDIRECT;
        g->op = index / RCI_ARMS;
        g->active = 1;
        g->dma = index % RCI_ARMS;
    }
}

static RCI_TEXT(run) void rci_run(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC || get_memory_size() != 0x800000) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_sp_video(result))
        return;
    struct rci_packet *const p = &rci_report;
    memset(p, 0, sizeof *p);
    struct rci_header *const h = &p->header;
    *h = (struct rci_header){
        .magic = RCI_MAGIC, .version = 1, .groups = RCI_GROUPS, .stride = sizeof(struct rci_group),
        .per_visit = RCI_PER_VISIT, .shots = RCI_SHOTS, .imem = RVI_IMEM,
        .body = RVI_IMEM + 4 * (accu_rci_body - accu_rci_worker),
        .signal = RVI_IMEM + 4 * (accu_rci_signal - accu_rci_worker),
        .stop = RVI_IMEM + 4 * (accu_rci_break - accu_rci_worker),
        .cpu = ACCU_SCRATCH_BASE + FG_CODE_OFFSET, .release = rvd_cpu_pc(accu_rvd_release),
        .offer = rvd_cpu_pc(accu_rvd_offer_a), .tap = rvd_cpu_pc(accu_rvd_tap),
        .iterations = RCI_ITERATIONS, .slots = RCI_WORDS, .limit = RCI_SIG_LIMIT,
        .source = RVD_OTHER_PAGE, .local = RVD_LOCAL, .bytes = RVD_BYTES, .dma_age = RVD_FIRST_AGE, .dma_tap = RCI_DMA_TAP,
        .observer_address = 0xa4040010u,
    };
    vector_saved = false;
    rci_extra_saved = false;
    accu_on_cleanup(rci_cleanup);
    if ((accu_rvd_cpu_end - accu_rvd_cpu) * 4 != FG_CODE_BYTES ||
        RVI_IMEM + 4 * (accu_rci_worker_end - accu_rci_worker) >= 0x1000 ||
        !accu_probe_quiet_ntsc_video() || !quiet() || !auxiliary(accu_rvi_save, accu_rvi_save_end)) {
        h->flags = BAD_SETUP;
        goto report;
    }
    vector_saved = true;
    if (!auxiliary(accu_rci_save, accu_rci_save_end)) {
        h->flags = BAD_SETUP;
        goto report;
    }
    rci_extra_saved = true;
    restore_inputs();
    prepare();
    accu_install_code((void *)(uintptr_t)h->cpu, accu_rvd_cpu, FG_CODE_BYTES);
    rvd_patch(accu_rvd_offer_b, 0);
    install(accu_rci_worker, accu_rci_worker_end);

    volatile uint32_t *const source = rvd_ram(h->source);
    data_cache_hit_writeback_invalidate(CachedAddr((void *)(source - 4)), RVD_BYTES + 16);
    source[-2] = rvd_word(0);
    source[-1] = ~rvd_word(0);
    h->source_hash = 2166136261u;
    for (unsigned i = 0; i < RVD_BYTES / 4; ++i) {
        source[i] = rvd_word(i);
        h->source_hash = rvd_hash(h->source_hash, source[i]);
    }
    sync_bus();
    const uint32_t status = C0_STATUS();
    C0_WRITE_STATUS(status & ~1u);
    for (unsigned visit = 0; visit < VISITS; ++visit)
        for (unsigned i = 0; i < RCI_PER_VISIT; ++i) {
            struct rci_group *const group = &p->groups[h->count++];
            group->sequence = h->count;
            group->visit = visit;
            rci_key(group, visit ? RCI_PER_VISIT - 1 - i : i);
            rci_make_body(h, group);
            rci_measure(p, group);
            h->flags |= group->flags;
            if (group->flags & (BAD_SETUP | BAD_RSP | BAD_ACK | RVD_NO_CLOCK))
                goto restore;
        }
restore:
    if (auxiliary(accu_rvi_restore, accu_rvi_restore_end))
        vector_saved = false;
    else
        h->flags |= BAD_RESTORE;
    if (auxiliary(accu_rci_restore, accu_rci_restore_end))
        rci_extra_saved = false;
    else
        h->flags |= BAD_RESTORE;
    C0_WRITE_STATUS(status);
report:
    accu_probe_capture(ACCU_RSP_FOREGROUND, p, offsetof(struct rci_packet, groups) + h->count * h->stride);
    accu_exact(result, h->flags, 0);
    if (!h->flags)
        accu_exact(result, h->count, h->groups);
}

#undef rci_report
#undef RCI_TEXT
