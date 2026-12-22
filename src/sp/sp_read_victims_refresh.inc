#include "refresh.h"
#include "scratch_code.h"
#include "sp_read_victims_refresh_layout.h"

#define BVR_TEXT __attribute__((section(".text.accu64.after_scopes.final.160.victim_refresh")))
#define BVR_DATA __attribute__((section(".rodata.accu64.after_scopes.final.160.victim_refresh")))

enum {
    BVR_ID = 2474, BVR_MAGIC = 0x42565231, /* BVR1 */
    BVR_SMALL = 0, BVR_168 = 1, BVR_176 = 2, BVR_POLARITIES = 2,
    BVR_RI_BANK = 1u << 16, BVR_RI_ENABLE = 1u << 17,
    BVR_BAD_DEVICE = 1, BVR_BAD_PHASE = 2, BVR_BAD_CPU = 4, BVR_BAD_TAG = 8,
    BVR_BAD_SP = 16, BVR_BAD_DATA = 32,
};
enum { BVR_DONOR, BVR_OFF, BVR_OTHER, BVR_SOLO, BVR_ARMS };

static const int16_t bvr_offsets[] BVR_DATA = {
    -768, -360, -336, -312, -288, -264, -240, -228,
    -216, -204, -192, -180, -168, -156, -144, 96,
};
static const uint8_t bvr_default[] BVR_DATA = {0, 3, 9, 11};
enum {
    BVR_OFFSETS = sizeof bvr_offsets / sizeof *bvr_offsets,
    BVR_MAX_ROWS = VISITS * BVR_POLARITIES * BVR_ARMS * BVR_OFFSETS,
    ACCU_bvr_runner_OFFSET = BVR_RUNNER - ACCU_SCRATCH_BASE, ACCU_bvr_runner_BYTES = BVR_CODE_BYTES,
    ACCU_bvr_burst_OFFSET = BVR_BURST - ACCU_SCRATCH_BASE, ACCU_bvr_burst_BYTES = BVR_BURST_BYTES,
    ACCU_bvr_trial_OFFSET = 0x20000, ACCU_bvr_trial_BYTES = sizeof(struct trial),
    ACCU_bvr_live_OFFSET = 0x11c00, ACCU_bvr_live_BYTES = BVR_PHASE_BYTES,
};
enum { BVR_REFRESH_REG = 0xa4700010u };

struct bvr_edge {
    struct bracket count;
    uint32_t ri;
};

struct bvr_phase {
    int32_t offset;
    uint32_t polarity, parked, gate, initial;
    struct bvr_edge pre[3], first_post, post[2];
    struct bracket irq;
    uint32_t stage;
};

struct bvr_row {
    uint32_t visit, delay, arm, flags;
    struct bvr_phase phase;
    struct cpu_burst cpu;
    struct bracket issue, drain, raw_sp, ack;
    uint32_t status, terminal_status, raw_mi, ack_mi, pc;
    uint32_t busy_first, busy_count, rsp_mem, rsp_dram, rsp_len, cpu_mem, cpu_dram, cpu_len;
    uint32_t rdlen_instruction, guards;
    uint32_t before_tag[STAGES], after_tag[STAGES];
    uint32_t donor[VICTIM_WORDS], other[VICTIM_WORDS], copied[WORDS];
};

struct bvr_packet {
    uint32_t magic, version, stride, expected, complete, flags, elapsed, profile;
    uint32_t source, demand, other, local, bytes, rsp_delay, sp_offer, sp_break;
    uint32_t cpu_code, cpu_release, cpu_load, cpu_stack, solo_release, original_code, period;
    uint32_t vi[5], ri[2];
    struct bvr_row rows[BVR_MAX_ROWS];
};

#define BVR_PACKET (*(struct bvr_packet *)ACCU_SCRATCH(probe_packet))
#define BVR_WORK (*(volatile struct bvr_phase *)UncachedAddr(ACCU_SCRATCH(bvr_live)))
#define BVR_TRIAL (*(volatile struct trial *)UncachedAddr(ACCU_SCRATCH(bvr_trial)))
static volatile const uint32_t *const bvr_ri = (void *)BVR_REFRESH_REG;

ACCU_SCRATCH_CHECK(bvr_runner, BVR_CODE_BYTES, 32);
ACCU_SCRATCH_CHECK(bvr_burst, BVR_BURST_BYTES, 32);
ACCU_SCRATCH_BEFORE(bvr_runner, bvr_trial);
ACCU_SCRATCH_BEFORE(bvr_trial, probe_packet);
_Static_assert(ACCU_bvr_burst_OFFSET + BVR_BURST_BYTES <= 0xc000 &&
               (BVR_BURST & 0x3fff) == 0x2a20 &&
               (BVR_RUNNER & 0x3fff) + BVR_CODE_BYTES <= (BVR_BURST & 0x3fff) &&
               (BVR_STACK & 0x1fff) > STAGES * LINE + 32,
               "BVR1 code and stack indices stay disjoint from the six victims");
_Static_assert(sizeof(struct bvr_phase) == BVR_PHASE_BYTES &&
               offsetof(struct bvr_phase, post) == BVR_POST &&
               offsetof(struct bvr_phase, irq) == BVR_IRQ &&
               offsetof(struct bvr_phase, stage) == BVR_STAGE &&
               offsetof(struct bvr_packet, rows) == 120 &&
               sizeof(struct bvr_row) == 836 && sizeof BVR_PACKET <= ACCU_probe_packet_BYTES,
               "BVR1 raw phase and payload layout");

extern const uint32_t accu_bvr_runner[], accu_bvr_runner_end[], accu_bvr_solo_release[];
extern const uint32_t accu_sp_victims_cpu_end[], accu_sp_victims_release[], accu_sp_victims_first_load[];
typedef void bvr_run(volatile uint32_t *, volatile struct cpu_burst *, unsigned, volatile struct bvr_phase *);

static BVR_TEXT void bvr_capture(struct accu_result *result)
{
    struct bvr_packet *const p = UncachedAddr(&BVR_PACKET);
    p->elapsed = TICKS_READ() - p->elapsed;
    p->ri[1] = *bvr_ri;
    if ((p->ri[0] ^ p->ri[1]) & ~BVR_RI_BANK) {
        p->flags |= BVR_BAD_DEVICE;
        if (result->kind != ACCU_FAULT)
            accu_exact(result, p->flags, 0);
    }

    accu_probe_capture(BVR_ID, p, offsetof(struct bvr_packet, rows) + p->complete * sizeof p->rows[0]);
}

static BVR_TEXT bool bvr_edge_bounds(const struct bvr_phase *s, int32_t *lo, int32_t *hi)
{
    const struct bvr_edge *const edges[] = {&s->pre[0], &s->pre[1], &s->pre[2], &s->post[0], &s->post[1]};
    const uint32_t anchor = s->pre[2].count.hi;
    int32_t low = INT32_MIN, high = INT32_MAX;
    int previous = INT32_MIN;
    for (unsigned i = 0; i < sizeof edges / sizeof *edges; ++i) {
        const struct bvr_edge *const edge = edges[i];
        const int32_t end = (int32_t)(edge->count.hi - anchor);

        const int index = (end + (end < 0 ? -BVR_PERIOD / 2 : BVR_PERIOD / 2)) / BVR_PERIOD;
        if (index <= previous || (i == 3 && index != 1) ||
            ((edge->ri ^ s->initial) & ~BVR_RI_BANK) ||
            (i && (edge->ri ^ edges[i - 1]->ri) != BVR_RI_BANK))
            return false;
        previous = index;
        const int steps = 1 - index, margin = steps < 0 ? -2 * steps : 2 * steps;
        const int32_t a = (int32_t)(edge->count.lo - anchor) + steps * BVR_PERIOD - margin;
        const int32_t b = end + steps * BVR_PERIOD + margin;

        if (a > low)
            low = a;
        if (b < high)
            high = b;
    }
    *lo = low;
    *hi = high;
    return low <= high && high - low <= 64;
}

static BVR_TEXT uint32_t bvr_observations(struct bvr_row *r, volatile const struct trial *t,
                                        const struct bvr_packet *p)
{
    const bool solo = r->arm == BVR_SOLO, dma = r->arm != BVR_OFF;
    const bool donor = r->arm == BVR_DONOR || r->arm == BVR_OFF;
    uint32_t flags = 0;
    r->cpu = t->cpu;
    const uint32_t release = r->cpu.release.lo;
    if (!release || r->cpu.release.hi - release > 32 ||
        r->cpu.quiet_end - r->cpu.release.hi < 1024 ||
        r->cpu.quiet_end - r->cpu.release.hi > 1100 ||
        (!solo && (r->cpu.loaded != 4 || r->cpu.load[0].lo - r->cpu.release.hi < r->delay ||
                   r->cpu.load[0].lo - r->cpu.release.hi > r->delay + 16)))
        flags |= BVR_BAD_CPU;

    if (!solo)
        for (unsigned i = 0; i < STAGES; ++i)
            if (r->cpu.load[i].hi - r->cpu.load[i].lo > 256 ||
                (i && r->cpu.load[i].lo - r->cpu.load[i - 1].hi > 16))
                flags |= BVR_BAD_CPU;

    int32_t lo, hi;
    if (r->phase.stage != 7 || !(r->phase.initial & BVR_RI_ENABLE) ||
        r->phase.polarity != !!(r->phase.post[0].ri & BVR_RI_BANK) ||
        r->phase.gate != r->phase.pre[2].count.hi + BVR_PERIOD + r->phase.offset -
                         (solo ? BVR_SOLO_LEAD : BVR_LEAD) ||
        release - r->phase.gate > 32 || !bvr_edge_bounds(&r->phase, &lo, &hi))
        flags |= BVR_BAD_PHASE;

    r->issue = t->issue_signal;
    r->drain = t->drain_signal;
    r->raw_sp = t->raw_sp;
    r->ack = t->ack;
    r->status = t->first_status;
    r->terminal_status = t->terminal_status;
    r->raw_mi = t->raw_mi;
    r->ack_mi = t->ack_mi;
    r->pc = t->sp_pc;
    r->busy_first = t->busy_first;
    r->busy_count = t->busy_count;
    r->rsp_mem = t->rsp_mem;
    r->rsp_dram = t->rsp_dram;
    r->rsp_len = t->rsp_len;
    r->cpu_mem = t->cpu_mem;
    r->cpu_dram = t->cpu_dram;
    r->cpu_len = t->cpu_len;
    r->rdlen_instruction = t->rdlen_instruction;
    r->guards = t->guard_errors;

    if ((r->status & 0x1cf) != 0x1c3 || (r->terminal_status & 0x1cf) != 0x1c3 ||
        (r->pc & 0xffc) != p->sp_break || !(r->raw_mi & MI_SP) || (r->ack_mi & MI_SP) ||
        !r->issue.hi || !r->drain.hi || !r->raw_sp.hi ||
        r->phase.irq.hi - release > 4096 || r->busy_first != !!r->busy_count ||
        r->rdlen_instruction != (dma ? refill_program_offer[0] : 0) ||
        (dma && (r->rsp_mem != LOCAL + WORDS * 4 || r->rsp_dram != p->source + WORDS * 4 ||
                 r->rsp_len != 0xff8 || r->cpu_mem != r->rsp_mem || r->cpu_dram != r->rsp_dram ||
                 r->cpu_len != r->rsp_len)) ||
        (!dma && r->busy_count))
        flags |= BVR_BAD_SP;

    if (r->guards)
        flags |= BVR_BAD_DATA;

    for (unsigned i = 0; i < WORDS; ++i) {
        const bool written = i < VICTIM_WORDS && !solo;
        const uint32_t payload = t->copied[i];
        if (i < VICTIM_WORDS) {
            r->donor[i] = t->backing_after[i];
            r->other[i] = t->other_after[i];
        }
        r->copied[i] = payload;
        if (t->backing_before[i] != OLD + i || t->other_before[i] != OTHER_OLD + i ||
            t->backing_after[i] != (written && donor ? NEW : OLD) + i ||
            t->other_after[i] != (written && !donor ? OTHER_NEW : OTHER_OLD) + i ||
            (dma ? payload != OLD + i && (!(written && donor) || payload != NEW + i) : payload != GUARD))
            flags |= BVR_BAD_DATA;
    }
    return flags;
}

static BVR_TEXT void bvr_visit(volatile uint32_t *source, struct bvr_row *r, const struct bvr_packet *p)
{
    const bool solo = r->arm == BVR_SOLO;
    const unsigned mode = r->arm == BVR_DONOR ? WRITE_DIRTY | RUN_DMA :
                          r->arm == BVR_OFF ? WRITE_DIRTY :
                          r->arm == BVR_OTHER ? WRITE_DIRTY | PRIME_OTHER | RUN_DMA : RUN_DMA;
    volatile struct trial *const t = &BVR_TRIAL;
    volatile uint32_t *const target = source + INDEX_PERIOD / 4;
    volatile uint32_t *const other = target + INDEX_PERIOD / 4;

    const volatile uint32_t *const victim = mode & PRIME_OTHER ? other : source;
    const unsigned offer_word = refill_program_offer - refill_program;
    *t = (struct trial){0};
    imem[offer_word] = mode & RUN_DMA ? refill_program_offer[0] : 0;
    const uint32_t timeout = observation_timeout();
    prepare(source, mode, t);

    dmem[0] = PhysicalAddr(source);
    dmem[1] = RSP_DELAY;
    for (unsigned i = 2; i < 7; ++i)
        dmem[i] = GUARD;
    *pc = 0;
    sp[STATUS_REG] = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_BROKE | SP_WSTATUS_CLEAR_INTR |
                    SP_WSTATUS_CLEAR_SSTEP | SP_WSTATUS_CLEAR_SIG0 | SP_WSTATUS_CLEAR_SIG1;
    for (unsigned i = 0; i < STAGES; ++i)
        r->before_tag[i] = single_tag(target + i * LINE / 4);
    fence();
    BVR_WORK = (struct bvr_phase){.offset = r->phase.offset, .polarity = r->phase.polarity, .parked = solo};
    ((bvr_run *)BVR_RUNNER)(target, &t->cpu, r->delay, &BVR_WORK);
    r->phase = BVR_WORK;

    if (r->phase.stage != 7) {
        r->flags = BVR_BAD_PHASE;
        return;
    }
    if (!observe(t, timeout)) {
        r->flags = BVR_BAD_SP;
        return;
    }
    t->busy_first = dmem[2];
    t->busy_count = dmem[3];
    t->rsp_mem = dmem[4];
    t->rsp_dram = dmem[5];
    t->rsp_len = dmem[6];
    t->cpu_mem = sp[MEM_REG];
    t->cpu_dram = sp[DRAM_REG];
    t->cpu_len = sp[RD_LEN_REG];
    t->rdlen_instruction = imem[offer_word];
    t->ack.lo = TICKS_READ();
    sp[STATUS_REG] = SP_WSTATUS_CLEAR_INTR;
    fence();
    t->ack_mi = *mi;
    t->ack.hi = TICKS_READ();
    /* The six CPU loads replace the prepared tags with demand tags.
     * The SP-only control must leave all six victim lines resident.
     * Keep trace traffic uncached through this last tag read. */
    for (unsigned i = 0; i < STAGES; ++i) {
        const unsigned index = i * LINE / 4;
        r->after_tag[i] = single_tag(target + index);
        if ((r->before_tag[i] & 0x0fffffc0u) != single_expected_tag(victim + index) ||
            (r->after_tag[i] & 0x0fffffc0u) != single_expected_tag((solo ? victim : target) + index))
            r->flags |= BVR_BAD_TAG;
    }
    volatile const uint32_t *const donor_ram = UncachedAddr(source);
    volatile const uint32_t *const other_ram = UncachedAddr(other);

    volatile const uint32_t *const demand_ram = UncachedAddr(target);
    for (unsigned i = 0; i < WORDS; ++i) {
        t->backing_after[i] = donor_ram[i];
        t->other_after[i] = other_ram[i];
        t->copied[i] = dmem[LOCAL / 4 + i];
        t->guard_errors += demand_ram[i] != ALIAS + i;
    }
    t->guard_errors += (donor_ram[-1] != GUARD) + (donor_ram[WORDS] != GUARD) +
                       (other_ram[-1] != GUARD) + (other_ram[WORDS] != GUARD) +
                       (demand_ram[-1] != GUARD) + (demand_ram[WORDS] != GUARD) +
                       (dmem[LOCAL / 4 - 1] != GUARD) + (dmem[LOCAL / 4 + WORDS] != GUARD);
    r->flags |= bvr_observations(r, t, p);

    if (!quiet())
        r->flags |= BVR_BAD_DEVICE;
}

static BVR_TEXT uint32_t bvr_irq_upper(const struct bvr_row *r)
{
    return r->phase.irq.hi - r->cpu.release.lo;
}

static BVR_TEXT int32_t bvr_duration(struct bracket b)
{
    return b.hi - b.lo;
}

/* Count bytes already replaced at the observation point. The final image gives no
 * indication of how far the read had progressed when refresh intervened. */
static BVR_TEXT unsigned bvr_new_bytes(const struct bvr_row *r)
{
    unsigned fresh = 0;
    for (unsigned i = 0; i < VICTIM_WORDS; ++i)
        fresh += r->copied[i] == NEW + i;
    return fresh * 4;
}

static BVR_TEXT bool bvr_paired(const struct bvr_row *const arms[BVR_ARMS])
{
    int32_t youngest = INT32_MIN, oldest = INT32_MAX;
    for (unsigned arm = 0; arm < BVR_ARMS; ++arm) {
        const struct bvr_row *const r = arms[arm];
        int32_t lo, hi;
        if (!bvr_edge_bounds(&r->phase, &lo, &hi))
            return false;
        const int32_t open = (int32_t)(r->cpu.release.lo - r->phase.pre[2].count.hi);

        if (open - hi > youngest)
            youngest = open - hi;
        if (open - lo < oldest)
            oldest = open - lo;
    }
    return youngest <= oldest;
}

static BVR_TEXT void bvr_score(struct accu_result *result, struct bvr_packet *p)
{
    enum { EARLY_OFFSET = -768, LATE_OFFSET = 96, SP_OFFSET = -312 };
    const unsigned offsets = p->profile ? BVR_OFFSETS : sizeof bvr_default;
    const unsigned cells = offsets * BVR_POLARITIES * BVR_ARMS;
    for (unsigned visit = 0; visit < VISITS; ++visit)
        for (unsigned polarity = 0; polarity < BVR_POLARITIES; ++polarity) {
            const struct bvr_row *early = NULL, *near = NULL;
            int32_t front = 0, tail = 0;
            unsigned fewest = VICTIM_WORDS * 4;
            for (unsigned step = 0; step < offsets; ++step) {
                const struct bvr_row *arms[BVR_ARMS];
                for (unsigned arm = 0; arm < BVR_ARMS; ++arm) {
                    const unsigned cell = (step * BVR_POLARITIES + polarity) * BVR_ARMS + arm;
                    arms[arm] = &p->rows[visit ? 2 * cells - 1 - cell : cell];
                }
                if (!bvr_paired(arms)) {
                    p->flags |= BVR_BAD_PHASE;
                    continue;
                }
                const struct bvr_row *const dry = arms[BVR_OFF], *const donor = arms[BVR_DONOR];
                const int32_t offset = dry->phase.offset;
                const unsigned fresh = bvr_new_bytes(donor);
                if (offset == EARLY_OFFSET || offset == LATE_OFFSET) {
                    if (offset == EARLY_OFFSET)
                        early = arms[BVR_SOLO];
                    accu_timing_check(result, bvr_duration(dry->cpu.load[0]), 22, 24);
                    for (unsigned j = 1; j < STAGES; ++j)
                        accu_timing_check(result, bvr_duration(dry->cpu.load[j]), 34, 35);
                    const int32_t dry_total = dry->cpu.load[5].hi - dry->cpu.load[0].lo;
                    const int32_t donor_total = donor->cpu.load[5].hi - donor->cpu.load[0].lo;
                    accu_timing_check(result, donor_total - dry_total, 18, 29);
                    accu_timing_check(result, bvr_irq_upper(arms[BVR_SOLO]), 355, 358);
                    accu_timing_check(result, arms[BVR_SOLO]->busy_count, 9, 9);
                    if (fresh != 48)
                        p->flags |= BVR_BAD_DATA;
                    continue;
                }
                if (offset == SP_OFFSET)
                    near = arms[BVR_SOLO];
                if (fresh < fewest)
                    fewest = fresh;
                for (unsigned j = 0; j < STAGES; ++j) {
                    const int32_t excess = bvr_duration(dry->cpu.load[j]) - (j == 0 ? 23 : 35);
                    if (j < 2 && excess > front)
                        front = excess;
                    if ((j == 3 || j == 4) && excess > tail)
                        tail = excess;
                }
            }
            if (!early || !near) {
                p->flags |= BVR_BAD_PHASE;
                continue;
            }
            /* Peak controls tolerate the sampled edge sliding within
               its Count bracket. Payload at the edge can vary by word. */
            accu_timing_check(result, front, 26, 43);
            accu_timing_check(result, tail, 26, 43);
            accu_timing_check(result, (int32_t)bvr_irq_upper(near) - (int32_t)bvr_irq_upper(early), 39, 42);
            accu_timing_check(result, (int32_t)near->busy_count - (int32_t)early->busy_count, 8, 8);
            if (fewest > 32)
                p->flags |= BVR_BAD_DATA;
        }
    if (p->flags)
        accu_exact(result, p->flags, 0);
}

static BVR_TEXT void bvr_test(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC || get_memory_size() != 0x800000u) {
        accu_skip(result, get_tv_type() != TV_NTSC ? ACCU_SKIP_TV_REGION : ACCU_SKIP_EXPANSION);
        return;
    }
    const unsigned profile = accu_test_argument();
    data_cache_hit_writeback_invalidate(&BVR_PACKET, sizeof BVR_PACKET);
    data_cache_hit_writeback_invalidate(ACCU_SCRATCH(bvr_trial), sizeof BVR_TRIAL);

    data_cache_hit_writeback_invalidate(ACCU_SCRATCH(bvr_live), sizeof BVR_WORK);
    struct bvr_packet *const p = UncachedAddr(&BVR_PACKET);
    const unsigned runner_bytes = 4 * (accu_bvr_runner_end - accu_bvr_runner);
    const uint32_t *const burst = (const uint32_t *)(uintptr_t)stage_refill_evictions_relative;
    const unsigned burst_bytes = (uintptr_t)accu_sp_victims_cpu_end - (uintptr_t)burst;
    volatile uint32_t *const source = arena + INDEX_PERIOD / 4;
    const unsigned offsets = profile ? BVR_OFFSETS : sizeof bvr_default;
    *p = (struct bvr_packet){
        .magic = BVR_MAGIC, .version = 1, .stride = sizeof p->rows[0], .profile = profile, .elapsed = TICKS_READ(),
        .expected = VISITS * offsets * BVR_POLARITIES * BVR_ARMS,
        .source = PhysicalAddr(source), .demand = PhysicalAddr(source) + INDEX_PERIOD,
        .other = PhysicalAddr(source) + 2 * INDEX_PERIOD, .local = LOCAL, .bytes = WORDS * 4, .rsp_delay = RSP_DELAY,
        .sp_offer = (refill_program_offer - refill_program) * 4, .sp_break = (refill_program_end - refill_program) * 4,
        .cpu_code = BVR_BURST, .cpu_release = BVR_BURST + ((uintptr_t)accu_sp_victims_release - (uintptr_t)burst),
        .cpu_load = BVR_BURST + ((uintptr_t)accu_sp_victims_first_load - (uintptr_t)burst), .cpu_stack = BVR_STACK,
        .solo_release = BVR_RUNNER + ((uintptr_t)accu_bvr_solo_release - (uintptr_t)accu_bvr_runner),
        .original_code = (uintptr_t)burst, .period = BVR_PERIOD,
    };

    if (!victims_claim_sp_video_mask(result))
        return;
    accu_after_cleanup(bvr_capture);

    if (!quiet() || !park_video() || burst_bytes > BVR_BURST_BYTES || runner_bytes > BVR_CODE_BYTES) {
        p->flags = BVR_BAD_DEVICE;
        goto finish;
    }
    p->ri[0] = *bvr_ri;
    p->vi[0] = vi[0];
    p->vi[1] = vi[6];
    p->vi[2] = vi[7];
    p->vi[3] = vi[9];
    p->vi[4] = vi[10];
    accu_install_code((void *)BVR_BURST, burst, burst_bytes);
    accu_install_code((void *)BVR_RUNNER, accu_bvr_runner, runner_bytes);

    for (unsigned i = 0; i < (unsigned)(refill_program_end - refill_program); ++i)
        imem[i] = refill_program[i];
    fence();

    const unsigned cells = offsets * BVR_POLARITIES * BVR_ARMS;
    for (unsigned visit = 0; visit < VISITS; ++visit)
        for (unsigned i = 0; i < cells; ++i) {
            const unsigned cell = visit ? cells - 1 - i : i;
            const unsigned slot = cell / (BVR_ARMS * BVR_POLARITIES) % offsets;
            struct bvr_row *const r = &p->rows[p->complete++];
            *r = (struct bvr_row){
                .visit = visit, .delay = profile == BVR_176 ? 176 : 168, .arm = cell % BVR_ARMS,
                .phase = {.offset = bvr_offsets[profile ? slot : bvr_default[slot]],
                          .polarity = cell / BVR_ARMS % BVR_POLARITIES},
            };
            bvr_visit(source, r, p);
            p->flags |= r->flags;
            if (r->phase.stage != 7 || (r->flags & BVR_BAD_DEVICE))
                goto finish;
        }

finish:
    data_cache_hit_writeback_invalidate(arena, sizeof arena);
    accu_exact(result, p->flags, 0);
    if (!p->flags)
        bvr_score(result, p);
}

static const struct accu_parameter_range bvr_ranges[] = {{BVR_168, BVR_176, 1, "Full sweep: 168 or 176 Count"}};
static const struct accu_parameters bvr_parameters = {.ranges = bvr_ranges, .range_count = 1};
const struct accu_test_meta accu_meta_2474 = {.parameters = &bvr_parameters};
