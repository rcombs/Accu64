/* The BVR1 SP-only setup and CPU runner are shared with this companion. */
#define BRV_TEXT __attribute__((section(".text.accu64.after_scopes.final.161.read_visibility")))
#define BRV_DATA __attribute__((section(".rodata.accu64.after_scopes.final.161.read_visibility")))

enum {
    BRV_ID = 2481, BRV_MAGIC = 0x42525631, /* BRV1 */
    BRV_BUSY = 0x1000, BRV_CONTROL = 0x1001, BRV_DISJOINT = 0x740,
    BRV_QUIET = -768, BRV_CROSS = -312, BRV_MAX_ROWS = 1500, BRV_OPEN_SLOT = 146,
};
enum { BRV_BAD_DEVICE = 1, BRV_BAD_CLOCK = 2, BRV_BAD_PHASE = 4,
       BRV_BAD_SP = 8, BRV_BAD_TAP = 16, BRV_BAD_DATA = 32, BRV_INCOMPLETE = 64 };

struct brv_tap { uint16_t target, slot; };
struct brv_row {
    struct brv_tap tap;
    uint32_t visit, flags;
    struct bvr_phase phase;
    struct bracket release;
    uint32_t quiet_end, instruction, value, sp_status, sp_pc, sp_mem, sp_dram, sp_len, raw_mi, ack_mi;
};

struct brv_packet {
    uint32_t magic, version, stride, count, complete, flags, profile, elapsed;
    uint32_t source, local, bytes, delay, offer, terminal, cpu_release, period;
    uint32_t vi[5], ri[2];
    struct brv_row rows[BRV_MAX_ROWS];
};

extern const uint32_t accu_brv_post_offer[], accu_brv_end[];
#define BRV_PACKET (*(struct brv_packet *)ACCU_SCRATCH(probe_packet))

_Static_assert(sizeof(struct brv_row) == 164 && offsetof(struct brv_packet, rows) == 92 &&
               sizeof BRV_PACKET <= ACCU_probe_packet_BYTES, "BRV1 raw packet layout");
_Static_assert(WORDS * 4 <= 2048 && (INDEX_PERIOD & 2047) == 0 && LOCAL + WORDS * 4 + 4 < BRV_DISJOINT &&
               BRV_DISJOINT + 4 < 4096, "BRV1 one aligned row and disjoint DMEM control");

static BRV_TEXT void brv_add(struct brv_packet *p, int offset, unsigned target, unsigned slot, unsigned polarity)
{
    if (p->count == BRV_MAX_ROWS) {
        p->flags |= BRV_BAD_DEVICE;
        return;
    }
    p->rows[p->count++] = (struct brv_row){
        .tap = {target, slot}, .phase = {.offset = offset, .polarity = polarity, .parked = 1},
    };
}

static BRV_TEXT void brv_add_pair(struct brv_packet *p, int offset, unsigned target, unsigned slot)
{
    for (unsigned polarity = 0; polarity < BVR_POLARITIES; ++polarity)
        brv_add(p, offset, target, slot, polarity);
}

struct brv_edge_grade {
    int16_t offset;
    uint16_t target;
    uint8_t first[BVR_POLARITIES], last[BVR_POLARITIES];
};

/* First usable data or first clear BUSY slot, indexed by target BANK
   polarity. A zero endpoint selects a one-sided contrast at a fixed tap. */
static const struct brv_edge_grade brv_edges[] BRV_DATA = {
    {BRV_QUIET, 0,        {23, 21}, {25, 23}},
    {BRV_QUIET, 128,      {42, 40}, {44, 42}},
    {BRV_QUIET, 256,      {61, 59}, {63, 61}},
    {BRV_QUIET, 312,      {67, 65}, {69, 67}},
    {BRV_QUIET, BRV_BUSY, {67, 65}, {69, 67}},
    {-336, BRV_BUSY,      {67, 65}, {69, 67}},
    {BRV_CROSS, 0,        {23, 21}, {25, 23}},
    {BRV_CROSS, 256,      {114, 112}, {117, 115}},
    {BRV_CROSS, 312,      {121, 119}, {123, 121}},
    {BRV_CROSS, BRV_BUSY, {121, 119}, {123, 121}},
    {-320, 128,          {0, 0}, {70, 70}},
    {-304, 128,          {71, 71}, {0, 0}},
    {-292, 0,            {41, 41}, {0, 0}},
};

/* Look for the transition from old to new data inside the page. A final read
 * after DMA completion cannot locate when an individual word became visible. */
static BRV_TEXT void brv_score_edge(struct accu_result *result, const struct brv_packet *p,
                                    const struct brv_edge_grade *edge, unsigned polarity)
{
    const unsigned first = edge->first[polarity], last = edge->last[polarity];
    unsigned last_before = 0, first_after = BRV_OPEN_SLOT;
    unsigned first_tap = BRV_OPEN_SLOT, last_tap = 0;
    const uint32_t after = edge->target == BRV_BUSY ? 0 : OLD + edge->target / 4;
    const uint32_t before = edge->target == BRV_BUSY ? 1 : ~after;
    for (unsigned i = 0; i < p->complete; ++i) {
        const struct brv_row *const r = &p->rows[i];

        if (r->phase.offset != edge->offset || r->tap.target != edge->target ||
            r->phase.polarity != polarity)
            continue;
        if ((!first || !last) && r->tap.slot != (first ? first - 1 : last))
            continue;
        if (r->tap.slot < first_tap)
            first_tap = r->tap.slot;
        if (r->tap.slot > last_tap)
            last_tap = r->tap.slot;

        if (r->value == before && r->tap.slot > last_before)
            last_before = r->tap.slot;
        if (r->value == after && r->tap.slot < first_after)
            first_after = r->tap.slot;
    }
    /* A missing side stays open. Grade the closest physically probed slot
       that proves the miss, one slot beyond the sampled end. */
    if (!last_before && last_tap)
        last_before = first_tap - 1;
    if (first_after == BRV_OPEN_SLOT && last_tap)
        first_after = last_tap + 1;
    accu_timing_check(result, last_before, first ? first - 1 : 0, last ? last - 1 : BRV_OPEN_SLOT - 1);
    accu_timing_check(result, first_after, first ? first : 2, last ? last : BRV_OPEN_SLOT);
}

static BRV_TEXT void brv_plan(struct brv_packet *p)
{
    static const struct {
        int16_t offset;
        uint16_t target, first, last, step;
    } sweeps[] BRV_DATA = {
        {BRV_QUIET, 0, 2, 28, 1}, {BRV_QUIET, 128, 34, 46, 1}, {BRV_QUIET, 256, 54, 66, 1},
        {BRV_QUIET, 312, 60, 75, 1}, {BRV_QUIET, BRV_BUSY, 60, 75, 1},
        {-336, 0, 16, 26, 1}, {-336, 312, 60, 130, 2}, {-336, BRV_BUSY, 60, 130, 2},
        {-320, 128, 36, 52, 1},
        {BRV_CROSS, 0, 16, 30, 1}, {BRV_CROSS, 128, 38, 112, 2}, {BRV_CROSS, 256, 54, 124, 2},
        {BRV_CROSS, 312, 108, 134, 1}, {BRV_CROSS, BRV_BUSY, 108, 134, 1},
        {-304, 128, 78, 111, 1}, {-292, 0, 43, 82, 1},
        {-288, 0, 32, 82, 2}, {-288, 312, 92, 136, 2}, {-288, BRV_BUSY, 92, 136, 2},
        {-264, 0, 18, 34, 1}, {-264, 312, 62, 95, 1}, {-264, BRV_BUSY, 62, 95, 1},
    };

    for (unsigned i = 0; i < sizeof brv_edges / sizeof *brv_edges; ++i)
        for (unsigned pol = 0; pol < BVR_POLARITIES; ++pol) {
            const struct brv_edge_grade *const edge = &brv_edges[i];
            const unsigned first = edge->first[pol], last = edge->last[pol];
            if (first)
                brv_add(p, edge->offset, edge->target, first - 1, pol);
            if (last)
                brv_add(p, edge->offset, edge->target, last, pol);
            if (edge->target != BRV_BUSY && (p->profile || edge->target == 0 || edge->target == 312))
                brv_add(p, edge->offset, BRV_CONTROL, last ? last : first - 1, pol);
        }

    if (p->profile)
        for (unsigned n = 0; n < sizeof sweeps / sizeof *sweeps; ++n) {
            for (unsigned slot = sweeps[n].first; slot <= sweeps[n].last; slot += sweeps[n].step)
                brv_add_pair(p, sweeps[n].offset, sweeps[n].target, slot);
            brv_add_pair(p, sweeps[n].offset, BRV_CONTROL, sweeps[n].first);
            brv_add_pair(p, sweeps[n].offset, BRV_CONTROL, sweeps[n].last);
        }
    if (p->profile == 2)
        for (unsigned i = 0; i < p->count / 2; ++i) {
            struct brv_row tmp = p->rows[i];
            p->rows[i] = p->rows[p->count - 1 - i];
            p->rows[p->count - 1 - i] = tmp;
        }
}

static BRV_TEXT void brv_visit(volatile uint32_t *source, struct brv_row *r, const struct brv_packet *p)
{
    volatile struct trial *const t = &BVR_TRIAL;
    volatile uint32_t *const local = dmem + LOCAL / 4;
    volatile const uint32_t *const backing = UncachedAddr(source);
    volatile uint32_t *const slots = imem + p->offer / 4 + 2;
    const uint32_t instruction = r->tap.target == BRV_BUSY ? 0x400f3000 :
        0x8c0f0000 | (r->tap.target == BRV_CONTROL ? BRV_DISJOINT : LOCAL + r->tap.target);
    prepare(source, RUN_DMA, t);

    for (unsigned i = 0; i < WORDS; ++i)
        local[i] = ~(OLD + i);
    dmem[BRV_DISJOINT / 4] = GUARD;
    dmem[0] = p->source;
    dmem[1] = RSP_DELAY;
    for (unsigned i = 2; i < 7; ++i)
        dmem[i] = GUARD;
    *pc = 0;
    sp[STATUS_REG] = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_BROKE | SP_WSTATUS_CLEAR_INTR |
        SP_WSTATUS_CLEAR_SSTEP | SP_WSTATUS_CLEAR_SIG0 | SP_WSTATUS_CLEAR_SIG1;

    const unsigned slot = r->tap.slot - 2;
    slots[slot] = instruction;
    slots[slot + 1] = 0x01e07821; /* ADDU t7,t7,zero, consuming the one tap. */
    for (unsigned i = 0; i < STAGES; ++i)
        (void)single_tag(source + INDEX_PERIOD / 4 + i * LINE / 4);
    fence();

    BVR_WORK = r->phase;
    ((bvr_run *)BVR_RUNNER)(source + INDEX_PERIOD / 4, &t->cpu, 168, &BVR_WORK);
    r->phase = BVR_WORK;
    r->release = t->cpu.release;
    r->quiet_end = t->cpu.quiet_end;
    r->instruction = instruction;
    r->value = dmem[2];
    r->sp_status = sp[STATUS_REG];
    r->sp_pc = *pc & 0xffc;
    r->sp_mem = sp[MEM_REG];
    r->sp_dram = sp[DRAM_REG];
    r->sp_len = sp[RD_LEN_REG];
    r->raw_mi = *mi;
    sp[STATUS_REG] = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_INTR | SP_WSTATUS_CLEAR_BROKE;
    fence();
    r->ack_mi = *mi;
    slots[slot] = slots[slot + 1] = 0;

    const struct bvr_phase *const phase = &r->phase;
    int32_t lo, hi;
    if (phase->stage != 7 || !(phase->initial & BVR_RI_ENABLE) ||
        phase->polarity != !!(phase->post[0].ri & BVR_RI_BANK) ||
        phase->gate != phase->pre[2].count.hi + BVR_PERIOD + phase->offset - BVR_SOLO_LEAD ||
        !bvr_edge_bounds(phase, &lo, &hi))
        r->flags |= BRV_BAD_PHASE;
    if (r->release.lo - phase->gate > 32 || r->release.hi - r->release.lo > 32 ||
        r->quiet_end - r->release.hi < 1024 || r->quiet_end - r->release.hi > 1100 ||
        phase->irq.hi - r->release.lo > 4096)
        r->flags |= BRV_BAD_CLOCK;

    if ((r->sp_status & 0x1cf) != 0x0c3 || r->sp_pc != p->terminal ||
        r->sp_mem != LOCAL + WORDS * 4 || r->sp_dram != p->source + WORDS * 4 || r->sp_len != 0xff8 ||
        (r->raw_mi & 0x37) != MI_SP || (r->ack_mi & 0x37))
        r->flags |= BRV_BAD_SP;
    if (r->tap.target == BRV_CONTROL) {
        if (r->value != GUARD)
            r->flags |= BRV_BAD_TAP;
    } else if (r->tap.target == BRV_BUSY) {
        if (r->value > 1)
            r->flags |= BRV_BAD_TAP;
    } else {
        const uint32_t diff = r->value ^ (OLD + r->tap.target / 4);

        for (unsigned shift = 0; shift < 32; shift += 8)
            if ((diff >> shift & 255) != 0 && (diff >> shift & 255) != 255)
                r->flags |= BRV_BAD_TAP;
    }
    if (local[-1] != GUARD || local[WORDS] != GUARD || dmem[BRV_DISJOINT / 4] != GUARD ||
        backing[-1] != GUARD || backing[WORDS] != GUARD)
        r->flags |= BRV_BAD_DATA;
    for (unsigned i = 0; i < WORDS; ++i)
        if (local[i] != OLD + i || backing[i] != OLD + i)
            r->flags |= BRV_BAD_DATA;

    if (!quiet() || vi[0] || vi[9])
        r->flags |= BRV_BAD_DEVICE;
}

static BRV_TEXT void brv_capture(struct accu_result *result)
{
    struct brv_packet *const p = UncachedAddr(&BRV_PACKET);
    p->elapsed = TICKS_READ() - p->elapsed;
    p->ri[1] = *bvr_ri;
    if ((p->ri[0] ^ p->ri[1]) & ~BVR_RI_BANK) {
        p->flags |= BRV_BAD_DEVICE;
        if (result->kind != ACCU_FAULT)
            accu_exact(result, p->flags, 0);
    }

    accu_probe_capture(BRV_ID, p, offsetof(struct brv_packet, rows) + p->complete * sizeof p->rows[0]);
}

static BRV_TEXT void brv_test(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC || get_memory_size() != 0x800000u) {
        accu_skip(result, get_tv_type() != TV_NTSC ? ACCU_SKIP_TV_REGION : ACCU_SKIP_EXPANSION);
        return;
    }
    if (!victims_claim_sp_video_mask(result))
        return;
    data_cache_hit_writeback_invalidate(&BRV_PACKET, sizeof BRV_PACKET);

    data_cache_hit_writeback_invalidate(ACCU_SCRATCH(bvr_trial), sizeof BVR_TRIAL);
    data_cache_hit_writeback_invalidate(ACCU_SCRATCH(bvr_live), sizeof BVR_WORK);
    struct brv_packet *const p = UncachedAddr(&BRV_PACKET);
    volatile uint32_t *const source = arena + INDEX_PERIOD / 4;
    const unsigned prefix = refill_program_offer - refill_program + 1;
    const unsigned suffix = accu_brv_end - accu_brv_post_offer;
    const unsigned runner_bytes = 4 * (accu_bvr_runner_end - accu_bvr_runner);
    const unsigned burst_bytes = (uintptr_t)accu_sp_victims_cpu_end - (uintptr_t)stage_refill_evictions_relative;
    memset(p, 0, offsetof(struct brv_packet, rows));
    p->magic = BRV_MAGIC;
    p->version = 1;
    p->stride = sizeof(struct brv_row);
    p->profile = accu_test_argument();
    p->elapsed = TICKS_READ();
    p->source = PhysicalAddr(source);
    p->local = LOCAL;
    p->bytes = WORDS * 4;
    p->delay = RSP_DELAY;
    p->offer = 4 * (prefix - 1);
    p->terminal = 4 * (prefix + suffix);
    p->period = BVR_PERIOD;
    p->cpu_release = BVR_RUNNER + 4 * (accu_bvr_solo_release - accu_bvr_runner);
    p->ri[0] = *bvr_ri;
    accu_after_cleanup(brv_capture);
    brv_plan(p);

    if (p->flags || !quiet() || !park_video() || runner_bytes > BVR_CODE_BYTES ||
        burst_bytes > BVR_BURST_BYTES || p->terminal > 4096) {
        p->flags |= BRV_BAD_DEVICE;
    } else {
        p->vi[0] = vi[0];
        p->vi[1] = vi[6];
        p->vi[2] = vi[7];
        p->vi[3] = vi[9];
        p->vi[4] = vi[10];
        accu_install_code((void *)BVR_RUNNER, accu_bvr_runner, runner_bytes);
        accu_install_code((void *)BVR_BURST, (const void *)stage_refill_evictions_relative, burst_bytes);

        for (unsigned i = 0; i < prefix; ++i)
            imem[i] = refill_program[i];
        for (unsigned i = 0; i < suffix; ++i)
            imem[prefix + i] = accu_brv_post_offer[i];
        for (unsigned i = 0; i < p->count; ++i) {
            struct brv_row *const r = &p->rows[p->complete++];
            brv_visit(source, r, p);
            p->flags |= r->flags;
            if (r->flags & (BRV_BAD_DEVICE | BRV_BAD_CLOCK | BRV_BAD_SP))
                break;
        }
    }

    data_cache_hit_writeback_invalidate(arena, sizeof arena);
    if (p->complete != p->count)
        p->flags |= BRV_INCOMPLETE;
    accu_exact(result, p->flags, 0);
    if (!p->flags)
        for (unsigned pol = 0; pol < BVR_POLARITIES; ++pol)
            for (unsigned i = 0; i < sizeof brv_edges / sizeof *brv_edges; ++i)
                brv_score_edge(result, p, &brv_edges[i], pol);
}

static const struct accu_parameter_range brv_ranges[] = {{1, 2, 1, "Scope: forward or reverse"}};
static const struct accu_parameters brv_parameters = {.ranges = brv_ranges, .range_count = 1};
const struct accu_test_meta accu_meta_2481 = {.parameters = &brv_parameters};
