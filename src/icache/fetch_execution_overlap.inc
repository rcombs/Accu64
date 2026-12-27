#include "fetch_execution_overlap_layout.h"
#include "refresh.h"

/* Change only the instruction in a fixed SIS1 group to distinguish
   visible execution cost from cost hidden by the next fetch. The warm
   cached arm measures the same operation's full resident cost. */
enum { FXO_FORWARD = 2, FXO_REVERSE = 3, FXO_MAGIC = 0x46584f31 };
enum { FXO_NOP, FXO_MULTU, FXO_MUL_S, FXO_MULT, FXO_DMULTU, FXO_DIVU, FXO_ADD_S, FXO_MTC0, FXO_OPS };
enum {
    FXO_SOURCES = 5, FXO_SLOTS = 2, FXO_GROUPS = 1 + (FXO_OPS - 1) * FXO_SLOTS,
    FXO_NORMAL_CASES = FXO_GROUPS * FXO_SOURCES,
    FXO_ROWS = (FXO_NORMAL_CASES + 2) * PHASES,
    FXO_RETURN_SLOT = 31, FXO_BAD_IMAGE = 64, FXO_BAD_TIMING = 128,
    FXO_BANK_LIMIT = 2304,
};

struct fxo_state { uint32_t status, pc, full, busy, irq, video, horizontal, ri; };
struct fxo_cell { unsigned op, slot, source; };
struct fxo_live {
    struct live core;
    uint32_t end;
    uint64_t hi, lo;
};
struct fxo_row {
    uint32_t cell, flags, clocks, expected;
    int32_t extra, hidden;
    struct fxo_live sample;
};
struct fxo_packet {
    uint32_t magic, version, profile, count, flags, origin, elapsed, pagemask, restored, runner, target, close;
    struct fxo_state before, after;
    struct fxo_row rows[FXO_ROWS];
};

#define FXO_LIVE (*(struct fxo_live *)SIS_LIVE)
#define FXO_REPORT (*(struct fxo_packet *)ACCU_SCRATCH(probe_packet))
static bool fxo_owned;
extern const uint32_t accu_fxo_runner[], accu_fxo_ops[];

_Static_assert(SIS_RUNNER + FXO_RUNNER_BYTES <= SIS_SAME - SIS_PRIME_OFFSET &&
               SIS_SAME + SIS_BODY_BYTES + 4 <= SIS_LIVE &&
               SIS_LIVE + FXO_LIVE_BYTES <= SIS_RUNNER + ACCU_cache_probe_arena_BYTES,
               "FXO1 runner, worker, prime, guards and observation are disjoint");
_Static_assert(offsetof(struct fxo_live, end) == FXO_END && offsetof(struct fxo_live, hi) == FXO_HI &&
               offsetof(struct fxo_live, lo) == FXO_LO && sizeof(struct fxo_live) == FXO_LIVE_BYTES &&
               offsetof(struct fxo_packet, rows) == 112 && sizeof(struct fxo_row) == 160 &&
               sizeof FXO_REPORT <= ACCU_probe_packet_BYTES, "FXO1 capture layout");

static struct fxo_state fxo_state(void)
{
    const volatile uint32_t *const sp = (void *)0xa4040000;
    return (struct fxo_state){sp[4], *(volatile uint32_t *)0xa4080000, sp[5], sp[6],
                             *(volatile uint32_t *)0xa4300008 & 1u, vi[0], vi[7], *ri};
}

static bool fxo_quiet(struct fxo_state s)
{
    return (s.status & 0xd) == 1 && !s.full && !s.busy && !s.irq && !s.video && s.horizontal == 3093 &&
           (s.ri & RI_ENABLE) && !accu_refresh_devices_busy();
}

static void fxo_restore(void)
{
    if (!fxo_owned)
        return;
    fxo_owned = false;
    FXO_REPORT.restored = restore_registers(saved);
    if (!FXO_REPORT.restored)
        FXO_REPORT.flags |= BAD_RESTORE;
}

static struct fxo_cell fxo_describe(unsigned which)
{
    if (which >= FXO_NORMAL_CASES)
        return (struct fxo_cell){FXO_MULTU, FXO_RETURN_SLOT, FXO_DMEM + which - FXO_NORMAL_CASES};
    const unsigned group = which / FXO_SOURCES;
    return (struct fxo_cell){
        group ? 1 + (group - 1) / FXO_SLOTS : FXO_NOP,
        group ? 6 + (group - 1) % FXO_SLOTS : 6,
        which % FXO_SOURCES,
    };
}

static uintptr_t fxo_target(unsigned source)
{
    static const uintptr_t targets[] = {SIS_SAME, SIS_SAME, SIS_SAME | 0x20000000, 0xa4000800, 0xa4001800};
    return targets[source];
}

static void fxo_install(uintptr_t target, const uint32_t *image)
{
    volatile uint32_t *const code = UncachedAddr((void *)target);
    code[-1] = FXO_MAGIC;
    code[SIS_BODY_BYTES / 4] = SIS_PRIME;
    if (target < 0xa4000000) {
        accu_install_code((void *)SIS_SAME, image, SIS_BODY_BYTES);
    } else {
        for (unsigned i = 0; i < SIS_BODY_BYTES / 4; ++i)
            code[i] = image[i];
        __asm__ volatile("sync" ::: "memory");
    }
}

static unsigned fxo_validate(struct fxo_row *r, struct fxo_cell cell, unsigned phase)
{
    const struct fxo_live *const live = &r->sample;
    const struct live *const s = &live->core;
    const uint32_t age = s->stamp[2] - s->edge[1];
    unsigned flags = 0;
    if (!s->ready || s->prime != SIS_PRIME || s->edge[1] - s->edge[0] > 96 ||
            age < SIS_AGE || age > SIS_AGE + 128 || live->end - s->edge[0] >= FXO_BANK_LIMIT ||
            (s->ri & (RI_ENABLE | RI_BANK)) != (RI_ENABLE | RI_BANK) ||
            ((s->ri ^ FXO_REPORT.before.ri) & ~(uint32_t)RI_BANK))
        flags |= BAD_REFRESH;
    if (!accu_count_phase_cycles(s->stamp, &r->clocks) ||
            2 * ((s->stamp[2] - s->origin) % 3) + s->stamp[1] - s->stamp[0] - 1 != phase)
        flags |= BAD_STAMP;

    /* Read actual I-cache tags for both endpoints. The uncached paths
       only require a resident observer. Only the cached miss arm has
       a deliberately absent successor. */
    for (unsigned i = cell.source < FXO_UNCACHED ? 0 : LINES - 1; i < LINES; ++i) {
        const uint32_t pc = i == LINES - 1 ? SIS_RUNNER + SIS_CLOSE_OFF : SIS_SAME + i * 32;
        const bool warm = i != SIS_NEXT_OFF / 32 || cell.source != FXO_COLD;
        if (resident(s->before[i], pc) != warm || !resident(s->after[i], pc))
            flags |= BAD_TAG;
    }

    /* Table 3-12 covers the integer latencies. The sign-extended
       word operands and full-width operands have distinct products. */
    static const uint64_t integer[][2] = {
        [FXO_MULTU] = {0x02139328, UINT64_C(0xffffffffb9e867af)},
        [FXO_MULT] = {UINT64_C(0xffffffffffdf3caf), UINT64_C(0xffffffffb9e867af)},
        [FXO_DMULTU] = {UINT64_C(0x0282174aa485e231), UINT64_C(0xb8cc56ffb9e867af)},
        [FXO_DIVU] = {0x00da73e2, 0x6d},
    };
    const bool hilo = cell.op == FXO_MULTU || (cell.op >= FXO_MULT && cell.op <= FXO_DIVU);
    const uint64_t hi = hilo ? integer[cell.op][0] : FXO_MARK_HI;
    const uint64_t lo = hilo ? integer[cell.op][1] : FXO_MARK_LO;
    const uint32_t fp = cell.op == FXO_MUL_S ? SRU_PRODUCT : cell.op == FXO_ADD_S ? 0x40800000 : SRU_POISON;
    const uint32_t different_mask = saved.pagemask == 0x6000 ? 0 : 0x6000;
    const uint32_t mask = cell.op == FXO_MTC0 ? different_mask : saved.pagemask;
    if (live->hi != hi || live->lo != lo || s->product != fp || s->fcsr ||
            s->pagemask != mask || s->marker != 0x5a11)
        flags |= BAD_RESULT;
    return flags;
}

static void fxo_measure(struct fxo_packet *p, bool reverse)
{
    void *const prime = (void *)(SIS_SAME - SIS_PRIME_OFFSET);
    data_cache_hit_writeback_invalidate(prime, sizeof(uint32_t));
    *(volatile uint32_t *)UncachedAddr(prime) = SIS_PRIME;
    accu_install_code((void *)SIS_RUNNER, accu_fxo_runner, FXO_RUNNER_BYTES);
    for (unsigned i = 0; i < FXO_ROWS / PHASES; ++i) {
        const unsigned which = reverse ? FXO_ROWS / PHASES - 1 - i : i;
        const struct fxo_cell cell = fxo_describe(which);
        const uintptr_t target = fxo_target(cell.source);
        uint32_t image[SIS_BODY_BYTES / 4];
        memcpy(image, accu_sis_body, sizeof image);
        const unsigned slot = cell.slot == FXO_RETURN_SLOT ? cell.slot : SIS_STALL_OFF / 4 + cell.slot;
        image[slot] = accu_fxo_ops[cell.op];
        fxo_install(target, image);
        for (unsigned k = 0; k < PHASES; ++k) {
            const unsigned phase = reverse ? PHASES - 1 - k : k;
            struct fxo_row *const row = &p->rows[p->count++];
            row->cell = which * PHASES + phase;
            FXO_LIVE = (struct fxo_live){.core.origin = p->origin};
            ((void (*)(struct fxo_live *, uintptr_t, unsigned, unsigned))SIS_RUNNER)(
                &FXO_LIVE, target, cell.source, phase);
            row->sample = FXO_LIVE;
            row->flags = fxo_validate(row, cell, phase);
            p->flags |= row->flags;
        }
        const volatile uint32_t *const code = UncachedAddr((void *)target);
        for (unsigned word = 0; word < SIS_BODY_BYTES / 4; ++word)
            if (code[word] != image[word])
                p->flags |= FXO_BAD_IMAGE;
        if (code[-1] != FXO_MAGIC || code[SIS_BODY_BYTES / 4] != SIS_PRIME)
            p->flags |= FXO_BAD_IMAGE;
    }
}

static const struct fxo_row *fxo_row_at(const struct fxo_packet *p, unsigned which, unsigned phase)
{
    const unsigned cell = which * PHASES + phase;
    return &p->rows[p->profile == FXO_REVERSE ? FXO_ROWS - 1 - cell : cell];
}

static void fxo_grade(struct fxo_packet *p)
{
    /* Original-console totals for the identical NOP path. The table
       keeps the response residue separate from visible execution. */
    static const uint16_t nop[FXO_SOURCES][3] = {
        {35, 35, 35}, {78, 79, 78}, {1059, 1061, 1060}, {962, 961, 963}, {962, 961, 963},
    };
    static const uint8_t resident_cost[FXO_OPS] = {0, 4, 4, 4, 7, 36, 2, 1};
    for (unsigned i = 0; i < p->count; ++i) {
        struct fxo_row *const r = &p->rows[i];
        const unsigned which = r->cell / PHASES;
        const unsigned phase = r->cell % PHASES;
        const struct fxo_cell c = fxo_describe(which);
        const unsigned cost = resident_cost[c.op];
        unsigned visible = 0, shift = 0;
        if (c.source == FXO_WARM || (c.source == FXO_COLD && c.op == FXO_MTC0) || c.slot == FXO_RETURN_SLOT)
            visible = cost;
        else if (c.source == FXO_COLD && c.slot == 6)
            shift = visible = cost;
        else if (c.source >= FXO_UNCACHED && c.op == FXO_DIVU)
            visible = 6;
        else if (c.source == FXO_UNCACHED && c.op == FXO_MTC0)
            visible = 3;

        const unsigned response_phase = (phase + shift) % PHASES;
        const unsigned warm_case = c.slot == FXO_RETURN_SLOT ? 2 * FXO_SOURCES : which - c.source;
        const int warm_extra = (int)fxo_row_at(p, warm_case, phase)->clocks -
                               (int)fxo_row_at(p, FXO_WARM, phase)->clocks;
        const int base = fxo_row_at(p, c.source, phase)->clocks;
        const int shifted_base = fxo_row_at(p, c.source, response_phase)->clocks;
        r->expected = nop[c.source][response_phase % 3] + visible;
        r->extra = (int)r->clocks - base;
        r->hidden = warm_extra - ((int)r->clocks - shifted_base);
        /* Compare both the absolute clocks and the phase-adjusted
           contrast so a changed NOP path cannot hide a mismatch. */
        if (r->clocks != r->expected || r->hidden != (int)cost - (int)visible)
            r->flags |= FXO_BAD_TIMING;
        p->flags |= r->flags;
    }
}

static void fxo_run(struct accu_result *result, unsigned profile)
{
    if (!accu_probe_claim_sp_video(result))
        return;
    struct fxo_packet *const p = &FXO_REPORT;
    const uint32_t started = TICKS_READ();
    accu_probe_clear_buffers(p, sizeof *p);
    p->magic = FXO_MAGIC;
    p->version = 2;
    p->profile = profile;
    p->runner = SIS_RUNNER;
    p->target = SIS_SAME;
    p->close = SIS_RUNNER + SIS_CLOSE_OFF;
    C0_WRITE_STATUS((C0_STATUS() | CU1) & ~1u);
    saved = snapshot();
    p->pagemask = saved.pagemask;
    fxo_owned = true;
    accu_on_cleanup(fxo_restore);
    if (!accu_guard_rcp_origin(&p->origin) || !accu_probe_quiet_ntsc_video())
        p->flags |= BAD_SETUP;
    p->before = fxo_state();
    if (!fxo_quiet(p->before))
        p->flags |= BAD_SETUP;
    if (!p->flags)
        fxo_measure(p, profile == FXO_REVERSE);
    p->after = fxo_state();
    if (!fxo_quiet(p->after) || p->after.status != p->before.status || p->after.pc != p->before.pc ||
            ((p->after.ri ^ p->before.ri) & ~(uint32_t)RI_BANK))
        p->flags |= BAD_SETUP;
    fxo_restore();
    if (!p->flags)
        fxo_grade(p);
    p->elapsed = TICKS_READ() - started;
    accu_probe_capture(ID, p, offsetof(struct fxo_packet, rows) + p->count * sizeof *p->rows);
    accu_exact_scored(result, p->flags, FXO_BAD_TIMING);
}
