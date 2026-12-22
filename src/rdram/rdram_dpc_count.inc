#define DC_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.14.rdram_dpc_count")))
#define DC_DATA __attribute__((section(".rodata.accu64.after_scopes.final.14.rdram_dpc_count")))

enum { DC_STORE, DC_CURRENT, DC_REGISTER, DC_EARLY, DC_LATE };
enum {
    DC_MAGIC = 0x44534331, /* DSC1 */
    DC_SLOTS = 56, DC_TAPS = DC_SLOTS + 2, DC_SEEDS = 3, DC_CONTROLS = 3,
    DC_CASES = DC_SEEDS * (2 * DC_TAPS + DC_CONTROLS),
    DC_ROWS = VISITS * 2 * DC_CASES, DC_LATE_SLOT = 72, DC_BAD_TAIL = 128,
    DC_MI_VI = 8, DC_MI_MASK = 0xa430000cu, DC_SEED = 0x60000000u,
    DC_TIMER_IRQ = 0x8000, DC_LIST = RHG_NEAR + DP_OFFSET,
};

struct dc_plan { uint32_t address, word, list, end, slide, seed; };
struct dc_clock {
    struct stamp edge;
    uint32_t prewrite, seeded;
    struct stamp start, end, tap;
    uint32_t ordered, value, line, complete;
};
struct dc_row {
    uint32_t sequence, visit, direction, observer, slots, seed, failed;
    struct dc_clock clock;
    uint32_t ri_before, ri_after, mi_before, mi_first, mi_irq, ack, sp_before, sp_after;
    struct stamp completion, audit, irq;
    uint32_t current, status, terminal, backing, color, reference, guard, restore;
};
struct dc_report {
    uint32_t magic, version, count, completed, failed, stride;
    uint32_t list, owner, line, h_start, v_start, vi_control, vi_origin, vi_width;
    uint32_t code, seed_pc, start_pc, end_pc, tap_pc, color_image, compare, masked_status, seed_rotation;
    struct dc_row rows[DC_ROWS];
};

#define dc (*(struct dc_report *)ACCU_SCRATCH(probe_packet))
_Static_assert(sizeof(struct dc_plan) == 24 && sizeof(struct dc_clock) == 56 &&
               offsetof(struct dc_clock, tap) == 32 && offsetof(struct dc_clock, complete) == 52 &&
               offsetof(struct dc_report, rows) == 92 && sizeof(struct dc_row) == 172 &&
               sizeof dc <= ACCU_probe_packet_BYTES, "Count scope wire and assembly layout");

extern const uint32_t accu_dpc_count_worker[], accu_dpc_count_worker_end[], accu_dpc_count_seed[];
extern const uint32_t accu_dpc_count_start[], accu_dpc_count_end[], accu_dpc_count_access[], accu_dpc_count_open[];

static DC_CODE bool dc_drain(uint32_t end, struct stamp *edge, uint32_t *current, uint32_t *status)
{
    const uint32_t start = TICKS_READ();
    edge->lo = start;
    do {
        const uint32_t lo = TICKS_READ();
        *current = dp[2];
        *status = dp[3];
        const uint32_t hi = TICKS_READ();
        if (*current == end && !(*status & DPC_BUSY_MASK)) {
            edge->hi = hi;
            return true;
        }
        edge->lo = lo;
    } while (TICKS_READ() - start < TIMEOUT);
    return false;
}

static DC_CODE bool dc_clock_valid(const struct dc_row *r)
{
    const struct dc_clock *const c = &r->clock;
    return c->complete && c->edge.lo && c->edge.hi - c->edge.lo < 128 &&
           c->prewrite - c->edge.hi < 256 && (c->line & 0x3fe) == LINE &&
           c->seeded - r->seed < 32 && c->start.lo - c->seeded < 32 &&
           c->start.hi - c->start.lo < 128 && c->end.lo - c->start.hi < 32 &&
           c->end.hi - c->end.lo < 128 && c->tap.lo - c->end.hi < 128 &&
           c->tap.hi - c->tap.lo < 128 && c->ordered - c->tap.hi < 128;
}

static DC_CODE void dc_run(struct dc_row *r)
{
    const uint32_t initial = r->direction ? DS_COLOR_B : DS_COLOR_A;
    const uint32_t offered = r->direction ? DS_COLOR_A : DS_COLOR_B;
    volatile uint32_t *const words = (void *)(uintptr_t)(0xa0000000u | DC_LIST);
    const volatile uint32_t *const surface = (void *)(uintptr_t)(0xa0000000u | COMMAND_COLOR_IMAGE);
    struct ds_row tags = {.kind = DS_COMMAND, .initial = initial};
    ds_stage_commands(DC_LIST, &tags);
    if (r->observer == DC_EARLY)
        words[1] = offered;
    dp[0] = INC_OLD_LIST;
    fence();
    dp[1] = INC_OLD_LIST;
    fence();
    struct stamp idle;
    uint32_t current, status;
    if (!dc_drain(INC_OLD_LIST, &idle, &current, &status)) {
        r->failed |= BAD_SETUP;
        return;
    }

    uint32_t *const code = (void *)ACCU_SCRATCH(grant_inc_code);
    uint32_t *const site = code + (accu_dpc_count_access - accu_dpc_count_worker);
    const uint32_t instruction = r->observer == DC_STORE ? *accu_dpc_count_access :
                                 r->observer == DC_CURRENT ? 0x8cc70000u : 0;
    *(volatile uint32_t *)UncachedAddr(site) = instruction;
    fence();
    inst_cache_hit_invalidate(site, sizeof *site);
    if (*(const volatile uint32_t *)UncachedAddr(site) != instruction) {
        r->failed |= BAD_SETUP;
        return;
    }
    const struct dc_plan plan = {
        .address = r->observer == DC_CURRENT ? 0xa4100008u : (0xa0000000u | (DC_LIST + 4)),
        .word = offered, .list = DC_LIST, .end = DC_LIST + 8,
        .slide = (uintptr_t)(code + (accu_dpc_count_open - accu_dpc_count_worker) - r->slots),
        .seed = r->seed,
    };
    r->ri_before = REG(RI_REFRESH);
    r->sp_before = sp[4];
    vi[0] = dc.vi_control;
    vi[3] = LINE;
    vi[4] = 0;
    fence();
    r->mi_before = *mi;
    typedef void (*worker_fn)(const struct dc_plan *, struct dc_clock *, const void *, const void *);
    ((worker_fn)code)(&plan, &r->clock, code, code + (accu_dpc_count_worker_end - accu_dpc_count_worker));
    struct dc_clock *const c = &r->clock;
    if (!dc_clock_valid(r))
        r->failed |= BAD_CLOCK;
    if (!c->complete) {
        vi[4] = 0;
        return;
    }

    r->mi_first = *mi;
    if (!dc_drain(DC_LIST + 8, &r->completion, &r->current, &r->status) ||
        (r->mi_before & (MI_DP | MI_SP | DC_MI_VI)) ||
        (r->mi_first & (MI_DP | MI_SP | DC_MI_VI)) != DC_MI_VI)
        r->failed |= BAD_DP;
    if (r->observer == DC_CURRENT && c->value != INC_OLD_LIST && c->value != DC_LIST && c->value != DC_LIST + 8)
        r->failed |= BAD_DP;
    if (r->observer == DC_LATE) {
        words[1] = offered;
        fence();
    }

    r->audit.lo = TICKS_READ();
    dp[1] = DC_LIST + DS_TAG_BYTES;
    fence();
    r->audit.hi = TICKS_READ();
    do {
        const uint32_t lo = TICKS_READ();
        r->mi_irq = *mi;
        const uint32_t hi = TICKS_READ();
        note_edge(&r->irq, lo, hi, r->mi_irq & MI_DP);
    } while (!r->irq.hi && TICKS_READ() - r->audit.lo < TIMEOUT);
    r->terminal = dp[2];
    if (!r->irq.hi || r->terminal != DC_LIST + DS_TAG_BYTES)
        r->failed |= BAD_DP;
    r->ri_after = REG(RI_REFRESH);
    r->sp_after = sp[4];
    if ((r->sp_before & 0xd) != 1 || r->sp_before != r->sp_after ||
        !(r->ri_before & r->ri_after & FIRST_REFRESH_ENABLED) ||
        (r->ri_before ^ r->ri_after) & ~0x10000u)
        r->failed |= BAD_SETUP;
    vi[4] = 0;
    REG(0xa4300000u) = 0x800;
    fence();
    r->ack = *mi;
    if (r->ack & (MI_DP | MI_SP | DC_MI_VI))
        r->failed |= BAD_ACK;
    r->backing = words[1];
    r->color = surface[0];
    r->reference = surface[2];
    r->guard = surface[1];
    const uint32_t expected_backing = r->observer == DC_REGISTER || r->observer == DC_CURRENT ? initial : offered;
    if (r->backing != expected_backing || words[-1] != OLD || words[0] != 0xf7000000u ||
        words[DS_TAG_BYTES / 4] != OLD || r->reference != COMMAND_AUDIT_COLOR ||
        r->guard != COMMAND_SENTINEL || surface[3] != COMMAND_SENTINEL || surface[4] != COMMAND_SENTINEL)
        r->failed |= BAD_DATA;
    for (unsigned i = 0; i < sizeof ds_audit / sizeof *ds_audit; ++i)
        if (words[2 + i] != ds_audit[i])
            r->failed |= BAD_DATA;
    if (r->observer == DC_STORE ? (r->color != initial && r->color != offered) :
        r->color != (r->observer == DC_EARLY ? offered : initial))
        r->failed |= BAD_DATA;

    /* Undo the label change without using it to time any device access. */
    r->restore = c->prewrite + (TICKS_READ() - r->seed);
    __asm__ volatile("mtc0 %0,$9\n\tnop\n\tnop" :: "r"(r->restore));
}

static DC_CODE void dc_score_tail(void)
{
    /* The two late cuts are past both transitions in the independent
       original-console captures. Keep the mixed boundary cuts raw. */
    for (unsigned i = 0; i < dc.completed; ++i) {
        struct dc_row *const r = &dc.rows[i];
        if (r->slots < DC_LATE_SLOT)
            continue;
        const uint32_t old = r->direction ? DS_COLOR_B : DS_COLOR_A;
        if ((r->observer == DC_STORE && r->color != old) ||
            (r->observer == DC_CURRENT && r->clock.value != DC_LIST + 8)) {
            r->failed |= DC_BAD_TAIL;
            dc.failed |= DC_BAD_TAIL;
        }
    }
}

DC_CODE void accu_rdram_dpc_count(struct accu_result *result, unsigned rotation)
{
    static const uint8_t controls[] DC_DATA = {DC_REGISTER, DC_EARLY, DC_LATE};
    static const uint8_t later_slots[] DC_DATA = {DC_LATE_SLOT, DPC_COUNT_SLIDE_MAX};
    if (get_tv_type() != TV_NTSC || get_memory_size() != 0x800000) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_rdp_sp_video(result))
        return;
    prepare_video();
    memset(&dc, 0, sizeof dc);
    uint32_t *const code = (void *)ACCU_SCRATCH(grant_inc_code);
    const unsigned bytes = 4 * (accu_dpc_count_worker_end - accu_dpc_count_worker);
    dc.magic = DC_MAGIC;
    dc.version = 3;
    dc.count = DC_ROWS;
    dc.stride = sizeof(struct dc_row);
    dc.list = DC_LIST;
    dc.owner = INC_OLD_LIST;
    dc.line = LINE;
    dc.h_start = vi[9];
    dc.v_start = vi[10];
    dc.vi_control = vi[0];
    dc.vi_origin = vi[1];
    dc.vi_width = vi[2];
    dc.code = (uintptr_t)code;
    dc.seed_pc = (uintptr_t)(code + (accu_dpc_count_seed - accu_dpc_count_worker));
    dc.start_pc = (uintptr_t)(code + (accu_dpc_count_start - accu_dpc_count_worker));
    dc.end_pc = (uintptr_t)(code + (accu_dpc_count_end - accu_dpc_count_worker));
    dc.tap_pc = (uintptr_t)(code + (accu_dpc_count_access - accu_dpc_count_worker));
    dc.color_image = COMMAND_COLOR_IMAGE;
    const uint32_t old_status = C0_STATUS();
    const bool pending_timer = C0_CAUSE() & DC_TIMER_IRQ;
    dc.compare = C0_COMPARE();
    dc.masked_status = old_status & ~(1u | DC_TIMER_IRQ);
    dc.seed_rotation = rotation;
    C0_WRITE_STATUS(dc.masked_status);
    if (bytes > ACCU_grant_inc_code_BYTES || REG(0xa4500004u) || REG(0xa450000cu) & 0xc0000000u ||
        ((REG(0xa4600010u) | REG(0xa4800018u)) & 3) || *mi & (MI_SP | MI_DP)) {
        dc.failed |= BAD_SETUP;
    } else {
        accu_install_code(code, accu_dpc_count_worker, bytes);
        REG(DC_MI_MASK) = 0x555;
        REG(DC_MI_MASK) = 0x80;
        dp[3] = 0x15;
        fence();
        struct row settle;
        if (REG(DC_MI_MASK) != DC_MI_VI || !align_beam(&settle))
            dc.failed |= BAD_BEAM;
        for (unsigned visit = 0; visit < VISITS && !dc.failed; ++visit)
            for (unsigned d = 0; d < 2 && !dc.failed; ++d)
                for (unsigned i = 0; i < DC_CASES && !dc.failed; ++i) {
                    const unsigned index = ordered(i, DC_CASES, visit);
                    const unsigned tap = index / DC_SEEDS;
                    struct dc_row *const r = &dc.rows[dc.completed];
                    r->sequence = ++dc.completed;
                    r->visit = visit;
                    r->direction = ordered(d, 2, visit);
                    /* Rotate labels independently of the order of the three
                       otherwise identical visits. */
                    r->seed = DC_SEED + (index + rotation) % DC_SEEDS;
                    if (tap < 2 * DC_TAPS) {
                        const unsigned slots = tap / 2;
                        r->slots = slots < DC_SLOTS ? slots : later_slots[slots - DC_SLOTS];
                        r->observer = tap % 2;
                    } else {
                        r->slots = DPC_COUNT_SLIDE_MAX;
                        r->observer = controls[tap - 2 * DC_TAPS];
                    }
                    dc_run(r);
                    dc.failed |= r->failed;
                }
    }
    if (C0_COMPARE() != dc.compare)
        dc.failed |= BAD_SETUP;
    if (!pending_timer && (C0_CAUSE() & DC_TIMER_IRQ))
        C0_WRITE_COMPARE(dc.compare);
    C0_WRITE_STATUS(old_status);
    if (dc.completed != dc.count)
        dc.failed |= BAD_SETUP;
    if (!dc.failed)
        dc_score_tail();
    data_cache_hit_writeback(&dc, sizeof dc);
    accu_probe_capture(ACCU_RDP_MAPPED_SP_PHASE, &dc, sizeof dc);
    accu_exact(result, dc.failed, 0);
}
