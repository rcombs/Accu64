#include "../../tests/rdp_dma_start/layout.h"
#include "rdp_dma_late_refill_layout.h"

#define LATE_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.3.rdp_dma_late_refill")))

enum {
    LATE_MAGIC = 0x444c5231,
    LATE_PAIR_MAGIC = 0x444c5232,
    LATE_SINGLE_MAGIC = 0x444c5233,
    LATE_RELEASE_AGE = 1200,
    LATE_QUIET_READ = 3600,
    LATE_POLL_GATES = 16,
    LATE_GATES = LATE_POLL_GATES + 4,
    LATE_ROWS = 4 * LATE_GATES,
    LATE_FINAL_STATUS =
        (SP_STATUS_SIG0 | SP_STATUS_SIG1 | SP_STATUS_SIG2 | SP_STATUS_SIG3 | SP_STATUS_SIG5 | SP_STATUS_SIG6 |
         SP_STATUS_SIG7 | SP_STATUS_HALTED | SP_STATUS_BROKE | SP_STATUS_INTERRUPT_ON_BREAK),
    LATE_BAD_TIMING = 0x100,
    LATE_BAD_PHASE = 0x200,
    LATE_BAD_CALIBRATION = 0x400,
    LATE_BAD_CROSSOVER = 0x800,
    LATE_BAD_SETUP = 0x1000,
    LATE_CROSSOVER = 7,
    LATE_INSIDE_OFFSET = LATE_INSIDE_LINE,
    LATE_SINGLE_EARLY = 850,
    LATE_SINGLE_LATE = 3300,
    LATE_SINGLE_LINES = 3,
    LATE_SINGLE_WORDS = LATE_SINGLE_LINES * LATE_LINE_BYTES / sizeof(uint32_t),
};
enum { LATE_EARLY, LATE_WAIT = LATE_POLL_GATES - 1 };

static const int late_gates[LATE_POLL_GATES]
    __attribute__((section(".rodata.accu64.after_scopes.final.3.rdp_dma_late_refill"))) = {
    850, 2144, 2168, 2184, 2192, 2196, 2200, 2208,
    2216, 2224, 2232, 2244, 2260, 2300, 3300, -1,
};
static const unsigned late_quiet_gates[] = {LATE_EARLY, 5, 9, LATE_POLL_GATES - 2};
static const unsigned late_pair_poll[] = {LATE_EARLY, 2, 3, 5, LATE_CROSSOVER, 8, 9, 11, 14};
static const unsigned late_pair_quiet[] = {5, LATE_CROSSOVER, 9};
static const uint16_t late_single_quiet[] = {
    LATE_SINGLE_EARLY, 2200, 2208, 2216, 2224, 2232, 2240, 2248, LATE_SINGLE_LATE,
};
static const uint16_t late_single_poll[] = {2208, 2224, 2240};
enum {
    LATE_PAIR_POLL = sizeof late_pair_poll / sizeof *late_pair_poll,
    LATE_PAIR_GATES = LATE_PAIR_POLL + sizeof late_pair_quiet / sizeof *late_pair_quiet,
    LATE_PAIR_ROWS = 2 * 4 * LATE_PAIR_GATES,
    LATE_SINGLE_QUIET = sizeof late_single_quiet / sizeof *late_single_quiet,
    LATE_SINGLE_GATES = LATE_SINGLE_QUIET + sizeof late_single_poll / sizeof *late_single_poll,
    LATE_SINGLE_ROWS = 2 * LATE_SINGLE_LINES * LATE_SINGLE_GATES,
};
_Static_assert((int)LATE_PAIR_ROWS >= (int)LATE_ROWS && LATE_INSIDE_OFFSET + 16 == LATE_FIRST_OFFSET &&
               LATE_FIRST_OFFSET + 16 == 128, "Two same-row CACHE placements around the first 128 bytes");

struct late_plan {
    uint32_t due, gap, observe_after, address;
    struct suffix_bracket release, wb[2];
    uint32_t ordered, initial, used, complete, backing_before[2];
    struct suffix_tap trace[LATE_SAMPLES];
};

struct late_single_cpu {
    uint32_t sham, prior[LATE_SINGLE_WORDS];
    struct suffix_bracket read;
    uint32_t value, dirty_tag, clean_tag;
};
struct late_single_extra {
    struct late_single_cpu cpu;
    uint32_t copied[LATE_SINGLE_WORDS], backing[LATE_SINGLE_WORDS], sham[4];
};
struct late_trial {
    uint32_t visit, gate, short_imem, quiet, failed;
    struct suffix_bracket edge;
    uint32_t vi_before, beam_before, h_start, v_start, beam_after, vi_after, ri_before, ri_after;
    struct state terminal;
    uint32_t pc, mi_after, bad_dmem, bad_imem, bad_rdram;
    uint32_t copied[8], backing[8];
    struct late_plan cpu;
};

struct late_report {
    uint32_t magic, stride, total, complete, flags, source, target, imem_source, dmem_source, short_source;
    uint32_t code, release_pc, wb0_pc, wb1_pc, status_pc, short_pc, offer_pc, break_pc;
    uint32_t line_offset, work, vi_line, release_age;
    union {
        struct late_trial r[LATE_PAIR_ROWS];
        struct {
            struct late_trial r[LATE_SINGLE_ROWS];
            struct late_single_extra extra[LATE_SINGLE_ROWS];
            uint32_t ordered_read_pc;
        } single;
    };
};

#define late_live (*(struct late_plan *)ACCU_SCRATCH(rdp_suffix_plan))
#define late_result (*(struct late_report *)ACCU_SCRATCH(rdp_suffix_retained_report))
#define late_sham ACCU_SCRATCH_ARRAY(rdp_suffix_sham, uint32_t)
#define late_single_live (*(struct late_single_cpu *)((uint8_t *)&late_live + LATE_SINGLE_SHAM))
ACCU_SCRATCH_CHECK(rdp_suffix_sham, sizeof late_sham, 16);
ACCU_SCRATCH_BEFORE(rdp_suffix_donor, rdp_suffix_sham);
ACCU_SCRATCH_BEFORE(rdp_suffix_sham, rdp_suffix_retained_report);
_Static_assert((ACCU_SCRATCH_BASE + ACCU_rdp_suffix_donor_OFFSET) % 2048 == 0,
               "Single-refill prior reads address the donor's 2 KiB page");

extern const uint32_t accu_rsp_suffix_after_imem[];
extern const uint32_t accu_rsp_late_refill[], accu_rsp_late_refill_end[], accu_rsp_late_offer[], accu_rsp_late_break[];
extern const uint32_t accu_cpu_late_refill[], accu_cpu_late_refill_end[];
extern const uint32_t accu_cpu_late_release[], accu_cpu_late_wb0[], accu_cpu_late_wb1[], accu_cpu_late_read[];
extern const uint32_t accu_cpu_single_late_refill[], accu_cpu_single_late_refill_end[];
extern const uint32_t accu_cpu_single_late_release[], accu_cpu_single_late_wb0[], accu_cpu_single_late_wb1[];
extern const uint32_t accu_cpu_single_late_read[], accu_cpu_single_late_ordered_read[];

_Static_assert(offsetof(struct late_plan, trace) == LATE_TRACE &&
               offsetof(struct late_plan, wb) == LATE_WRITEBACK &&
               offsetof(struct late_plan, backing_before) == LATE_BACKING &&
               sizeof(struct late_plan) <= ACCU_rdp_suffix_plan_BYTES &&
               sizeof(struct late_report) <= ACCU_rdp_suffix_retained_report_BYTES, "Late refill packet layout");
_Static_assert(sizeof(struct late_trial) == 640 && offsetof(struct late_report, r) == 88, "DLR1 wire layout");
_Static_assert(LATE_SINGLE_ROWS == 72 && sizeof(struct late_single_extra) == 184 &&
               sizeof(struct late_plan) == LATE_SINGLE_SHAM &&
               offsetof(struct late_single_cpu, prior) + LATE_SINGLE_SHAM == LATE_SINGLE_PRIOR &&
               offsetof(struct late_single_cpu, read) + LATE_SINGLE_SHAM == LATE_SINGLE_READ &&
               offsetof(struct late_single_cpu, value) + LATE_SINGLE_SHAM == LATE_SINGLE_READ_VALUE &&
               offsetof(struct late_single_cpu, dirty_tag) + LATE_SINGLE_SHAM == LATE_SINGLE_DIRTY_TAG &&
               offsetof(struct late_single_cpu, clean_tag) + LATE_SINGLE_SHAM == LATE_SINGLE_CLEAN_TAG &&
               sizeof(struct late_plan) + sizeof(struct late_single_cpu) <= ACCU_rdp_suffix_plan_BYTES,
               "DLR3 wire layout");

static uint32_t late_old(unsigned i)
{
    return 0x25bd0000u + i;
}

static uint32_t late_new(unsigned tag)
{
    return (LATE_NEW_HI << 16) + tag;
}

static uint32_t late_cpu_pc(const uint32_t *pc_word, const uint32_t *image)
{
    return (uintptr_t)ACCU_SCRATCH(rdp_suffix_code) + 4 * (pc_word - image);
}

static uint32_t late_rsp_pc(const uint32_t *pc_word)
{
    return suffix_pc(accu_rsp_suffix_after_imem) + 4 * (pc_word - accu_rsp_late_refill);
}

LATE_CODE static void late_install_rsp(bool transfer)
{
    const unsigned head = accu_rsp_suffix_after_imem - accu_rsp_suffix;
    const unsigned tail = accu_rsp_late_refill_end - accu_rsp_late_refill;
    for (unsigned i = 0; i < head; ++i)
        imem_source[i] = accu_rsp_suffix[i];
    if (!transfer)
        imem_source[accu_rsp_suffix_imem - accu_rsp_suffix] = 0;
    for (unsigned i = 0; i < tail; ++i)
        imem_source[head + i] = accu_rsp_late_refill[i];
    data_cache_hit_writeback(imem_source, (head + tail) * 4);
}

static uint32_t late_sham_word(unsigned word)
{
    return 0x9af3fa70u + word;
}

LATE_CODE static void late_single_payload(struct late_trial *r, struct late_single_extra *single)
{
    const unsigned first = LATE_INSIDE_OFFSET / 4;
    for (unsigned i = 0; i < LATE_SINGLE_WORDS; ++i)
        r->bad_rdram += single->cpu.prior[i] != late_old(first + i);
    volatile const uint32_t *const sham = UncachedAddr(late_sham);
    for (unsigned i = 0; i < 4; ++i) {
        single->sham[i] = sham[i];
        r->bad_rdram += single->sham[i] != late_sham_word(i);
    }
    const uint32_t tag = ((r->cpu.address & 0x1ffff000u) >> 4) | 0xc0;
    /* Index Load Tag reports valid for both clean and dirty D-cache lines.
       The sham was invalidated before its only cached LW in the primer. */
    const uint32_t sham_tag = ((bus(late_sham) & 0x1ffff000u) >> 4) | 0xc0;
    r->bad_rdram += (single->cpu.dirty_tag & 0xffffffc0u) != tag ||
                    (single->cpu.clean_tag & 0xffffffc0u) != sham_tag ||
                    single->cpu.value != late_new(0);
    if (!accu_timing_at_least((int32_t)(single->cpu.read.lo - r->cpu.ordered), 0) ||
        !accu_timing_at_most(single->cpu.read.hi - single->cpu.read.lo, 384))
        r->failed |= LATE_BAD_TIMING;
}

LATE_CODE static void late_payload(struct late_trial *r, struct late_single_extra *single)
{
    for (unsigned i = 0; i < DMEM_BYTES / 4; ++i)
        r->bad_dmem += dmem[i] != dmem_source[i];
    for (unsigned i = 0; i < IMEM_LONG / 4; ++i) {
        const unsigned local = i + (IMEM_LOCAL & 0xfff) / 4;
        const unsigned short_word = local - (SUFFIX_IMEM_LOCAL & 0xfff) / 4;
        const uint32_t expected = r->short_imem && short_word < SUFFIX_IMEM_BYTES / 4 ?
            imem_source[SUFFIX_IMEM_SOURCE_OFFSET / 4 + short_word] : imem_source[i];
        r->bad_imem += imem[local] != expected;
    }

    volatile const uint32_t *const memory = UncachedAddr(suffix_donor);
    const unsigned first = (r->cpu.address - (uintptr_t)suffix_donor) / 4;
    for (unsigned i = 0; i < SUFFIX_DMEM_BYTES / 4; ++i) {
        const uint32_t copied = dmem[SUFFIX_DMEM_LOCAL / 4 + i];
        const unsigned candidate = i - LATE_INSIDE_OFFSET / 4;
        if (single && candidate < LATE_SINGLE_WORDS) {
            single->copied[candidate] = copied;
            single->backing[candidate] = memory[i];
        }
        if (i >= first && i < first + (single ? 4 : 8)) {
            const unsigned tag = i - first;
            r->copied[tag] = copied;
            r->backing[tag] = memory[i];
            r->bad_dmem += copied != late_old(i) && copied != late_new(tag);
            r->bad_rdram += memory[i] != late_new(tag);
            if (single) {
                if (r->gate == LATE_SINGLE_EARLY || r->gate == LATE_SINGLE_LATE)
                    r->bad_dmem += copied != (r->gate == LATE_SINGLE_EARLY ? late_new(tag) : late_old(i));
            } else if (r->gate == LATE_WAIT) {
                r->bad_dmem += copied != late_old(i);
            }
        } else {
            r->bad_dmem += copied != late_old(i);
            r->bad_rdram += memory[i] != late_old(i);
        }
    }
    r->bad_rdram += r->cpu.backing_before[0] != late_old(first) ||
                    r->cpu.backing_before[1] != late_old(first + 4);
    r->bad_dmem += dmem[SUFFIX_DMEM_LOCAL / 4 - 1] != guard_local ||
                   dmem[(SUFFIX_DMEM_LOCAL + SUFFIX_DMEM_BYTES) / 4] != guard_local ||
                   dmem[OUTPUT_MARK / 4] != PRODUCER_MARK ||
                   dmem[OUTPUT_SUM / 4] != LATE_WORK * (LATE_WORK + 1) / 2;
    if (single) {
        late_single_payload(r, single);
    } else if (r->gate == LATE_EARLY || r->gate == LATE_POLL_GATES - 2) {
        for (unsigned i = 0; i < 8; ++i)
            r->bad_dmem += r->copied[i] != (r->gate == LATE_EARLY ? late_new(i) : late_old(first + i));
    }
    if (r->bad_dmem || r->bad_imem || r->bad_rdram)
        r->failed |= BAD_PAYLOAD;
}

static bool late_overlaps(struct suffix_bracket observed, struct suffix_bracket band)
{
    return observed.lo <= band.hi && observed.hi >= band.lo;
}

LATE_CODE static bool late_wait_clock(const struct late_trial *r)
{
    /* Pilot hardware wait visits stage both prefix forms before any CPU
       publication. Compare the measured edges against those apertures. */
    const struct suffix_bracket offer_bands[] = {{2176, 2224}, {2200, 2280}};
    const struct suffix_bracket break_bands[] = {{2224, 2272}, {2248, 2308}};
    const struct late_plan *const p = &r->cpu;
    struct suffix_bracket offer = {0, 0};
    for (unsigned i = 0; i < p->used; ++i) {
        const struct suffix_tap *const t = &p->trace[i];
        if (!offer.lo && (t->value & SP_STATUS_SIG6))
            offer.lo = t->previous - p->release.hi;
        if (t->value & SP_STATUS_SIG7) {
            offer.hi = t->hi - p->release.lo;
            break;
        }
    }
    const struct suffix_tap *const terminal = &p->trace[p->used - 1];
    const struct suffix_bracket broke = {terminal->previous - p->release.hi, terminal->hi - p->release.lo};
    return offer.lo && offer.hi - offer.lo <= 128 && broke.hi - broke.lo <= 128 &&
           late_overlaps(offer, offer_bands[r->short_imem]) &&
           late_overlaps(broke, break_bands[r->short_imem]);
}

LATE_CODE static void late_check_time(struct late_trial *r)
{
    const struct late_plan *const p = &r->cpu;
    if (!p->complete || !p->used || p->used > LATE_SAMPLES) {
        r->failed |= LATE_BAD_TIMING | LATE_BAD_SETUP;
        return;
    }
    const struct suffix_bracket pub = {p->wb[0].lo, p->ordered};
    const struct suffix_tap *const last = &p->trace[p->used - 1];
    if ((p->initial & 0x7fcf) != (SP_STATUS_HALTED | SP_STATUS_INTERRUPT_ON_BREAK) ||
        (last->value & 0x7fcf) != LATE_FINAL_STATUS)
        r->failed |= LATE_BAD_SETUP;
    if (!accu_timing_at_most(p->release.lo - p->due, 24) || !accu_timing_at_most(p->release.hi - p->release.lo, 96) ||
        (p->initial & 0x7fcf) != (SP_STATUS_HALTED | SP_STATUS_INTERRUPT_ON_BREAK) ||
        (last->value & 0x7fcf) != LATE_FINAL_STATUS || !accu_timing_at_most(pub.hi - pub.lo, 384) ||
        !accu_timing_at_most(p->wb[1].lo - p->wb[0].hi, 8) ||
        (r->gate != LATE_WAIT && !accu_timing_at_most(pub.lo - p->release.lo - p->gap, 144)) ||
        (r->gate == LATE_WAIT && !accu_timing_at_least((int32_t)(pub.lo - last->hi), 0)))
        r->failed |= LATE_BAD_TIMING;

    if (r->gate == LATE_WAIT && !late_wait_clock(r))
        r->failed |= LATE_BAD_CALIBRATION;

    if (!r->quiet) {
        const unsigned masks[] = {SP_STATUS_SIG0, SP_STATUS_SIG1, SP_STATUS_SIG2, SP_STATUS_SIG3,
                                 SP_STATUS_SIG4, SP_STATUS_SIG5, SP_STATUS_SIG7};
        unsigned next = 0;
        bool local_idle = false;
        for (unsigned i = 0; i < p->used; ++i) {
            const uint32_t status = p->trace[i].value;
            while (next < sizeof masks / sizeof *masks && (status & masks[next]))
                ++next;
            local_idle |= (status & 0x780cu) == 0x7000;
        }
        if (next != sizeof masks / sizeof *masks || !local_idle)
            r->failed |= BAD_EVENTS;
    }
}

LATE_CODE static bool late_trial(struct late_trial *r, unsigned offset, struct late_single_extra *single)
{
    late_install_rsp(r->short_imem);
    stage(IMEM_LONG);
    sp[4] = SP_WSTATUS_CLEAR_SIG4 | SP_WSTATUS_CLEAR_SIG5 | SP_WSTATUS_CLEAR_SIG6 | SP_WSTATUS_CLEAR_SIG7;
    dmem[SUFFIX_IMEM_INPUT / 4] = bus(imem_source) + SUFFIX_IMEM_SOURCE_OFFSET;
    dmem[SUFFIX_DMEM_INPUT / 4] = bus(suffix_donor);
    volatile uint32_t *const memory = UncachedAddr(suffix_donor);
    data_cache_hit_writeback_invalidate(suffix_donor, SUFFIX_DMEM_BYTES);
    for (unsigned i = 0; i < SUFFIX_DMEM_BYTES / 4; ++i) {
        const uint32_t old = late_old(i);
        memory[i] = old;
        dmem[SUFFIX_DMEM_LOCAL / 4 + i] = ~old;
    }
    if (single) {
        data_cache_hit_writeback_invalidate(late_sham, sizeof late_sham);
        volatile uint32_t *const sham = UncachedAddr(late_sham);
        for (unsigned i = 0; i < 4; ++i)
            sham[i] = late_sham_word(i);
    }
    dmem[SUFFIX_DMEM_LOCAL / 4 - 1] = guard_local;
    dmem[(SUFFIX_DMEM_LOCAL + SUFFIX_DMEM_BYTES) / 4] = guard_local;
    sync_bus();
    struct trial old = {0};
    if (!submit_prior(&old, 0) || !drain_prior(&old)) {
        r->failed |= BAD_OLD;
        return false;
    }

    memset(&late_live, 0, sizeof late_live);
    late_live.gap = single ? r->gate : late_gates[r->gate];
    if (single) {
        memset(&late_single_live, 0, sizeof late_single_live);
        late_single_live.sham = (uintptr_t)late_sham;
        for (unsigned i = 0; i < LATE_SINGLE_WORDS; ++i)
            late_single_live.prior[i] = memory[LATE_INSIDE_OFFSET / 4 + i];
        /* Warm the longer image before the beam anchor as well as at entry.
           The first visit otherwise spends the release lead on I-cache fills. */
        const uintptr_t code = (uintptr_t)ACCU_SCRATCH(rdp_suffix_code);
        const size_t bytes = 4 * (accu_cpu_single_late_refill_end - accu_cpu_single_late_refill);
        for (size_t i = 0; i < bytes; i += 32)
            __asm__ volatile("cache 0x14,0(%0)" :: "r"(code + i) : "memory");
        sync_bus();
    }
    late_live.observe_after = r->quiet ? LATE_QUIET_READ : 0;
    late_live.address = (uintptr_t)suffix_donor + offset;
    r->ri_before = *suffix_ri;
    vi[0] = VI_CONTROL;
    sync_bus();
    uint32_t lo, hi;
    if (!wait_beam(522, &lo, &hi) || !wait_beam(ANCHOR, &r->edge.lo, &r->edge.hi)) {
        r->failed |= BAD_BEAM;
        return false;
    }
    r->vi_before = vi[0];
    r->h_start = vi[9];
    r->v_start = vi[10];
    r->beam_before = vi[4];
    vi[0] = 0;
    sync_bus();
    late_live.due = r->edge.hi + LATE_RELEASE_AGE;
    ((void (*)(struct late_plan *))ACCU_SCRATCH(rdp_suffix_code))(&late_live);
    r->cpu = late_live;
    if (single)
        single->cpu = late_single_live;
    r->beam_after = vi[4];
    r->vi_after = vi[0];
    r->ri_after = *suffix_ri;
    r->terminal = sample(0);
    r->pc = *pc;
    sp[4] = SP_WSTATUS_CLEAR_INTR;
    sync_bus();
    r->mi_after = *mi;
    if (r->vi_before != VI_CONTROL || r->h_start || r->v_start != SUFFIX_EMPTY_V || r->vi_after ||
        (r->beam_before & 0x3fe) != ANCHOR || r->edge.hi - r->edge.lo > 128 ||
        !((r->ri_before & r->ri_after) & 0x20000))
        r->failed |= BAD_BEAM;
    if (!r->cpu.complete || (r->terminal.sp_after & 0x7fcf) != LATE_FINAL_STATUS ||
        r->terminal.mem != SUFFIX_DMEM_LOCAL + SUFFIX_DMEM_BYTES ||
        r->terminal.dram != bus(suffix_donor) + SUFFIX_DMEM_BYTES ||
        r->terminal.start != bus(commands) || r->terminal.end != bus(commands) ||
        r->terminal.current != bus(commands) || r->terminal.dp & dp_busy ||
        (r->terminal.mi & (mi_sp | mi_dp)) != mi_sp || r->mi_after & (mi_sp | mi_dp) ||
        r->pc != late_result.break_pc + 4 || ai[1] || (ai[3] & 0xc0000000u) ||
        (*pi_status & 3) || (*si_status & 3))
        r->failed |= BAD_TERMINAL;
    late_check_time(r);
    if (r->cpu.complete)
        late_payload(r, single);
    return r->cpu.complete;
}

static struct suffix_bracket late_relative(struct suffix_bracket event, struct suffix_bracket origin)
{
    return (struct suffix_bracket){event.lo - origin.hi, event.hi - origin.lo};
}

static struct suffix_bracket late_intersection(struct suffix_bracket a, struct suffix_bracket b)
{
    return (struct suffix_bracket){a.lo > b.lo ? a.lo : b.lo, a.hi < b.hi ? a.hi : b.hi};
}

LATE_CODE static void late_check_pairs(void)
{
    for (unsigned i = 0; i < late_result.total; i += 2) {
        struct late_trial *const a = &late_result.r[i];
        struct late_trial *const b = &late_result.r[i + 1];
        struct late_trial *const short_imem = a->short_imem ? a : b;
        struct late_trial *const nop = a->short_imem ? b : a;
        const struct suffix_bracket release = late_intersection(late_relative(a->cpu.release, a->edge),
                                                                 late_relative(b->cpu.release, b->edge));
        if (a->visit != b->visit || a->gate != b->gate || a->quiet != b->quiet ||
            a->cpu.address != b->cpu.address || a->short_imem == b->short_imem ||
            a->beam_before != b->beam_before || release.lo > release.hi) {
            late_result.flags |= LATE_BAD_PHASE;
            continue;
        }

        /* The intersection of both reciprocal pairs on both original
           cold DLR1 packets at gate +2208. Match both CACHE brackets. */
        if (a->gate != LATE_CROSSOVER || a->quiet ||
            a->cpu.address != (uintptr_t)suffix_donor + LATE_FIRST_OFFSET ||
            !late_overlaps(release, (struct suffix_bracket){1204, 1236}))
            continue;
        const struct suffix_bracket wb0 = late_intersection(late_relative(a->cpu.wb[0], a->cpu.release),
                                                            late_relative(b->cpu.wb[0], b->cpu.release));
        const struct suffix_bracket wb1 = late_intersection(late_relative(a->cpu.wb[1], a->cpu.release),
                                                            late_relative(b->cpu.wb[1], b->cpu.release));
        if (wb0.lo > wb0.hi || wb1.lo > wb1.hi ||
            !late_overlaps(wb0, (struct suffix_bracket){2227, 2232}) ||
            !late_overlaps(wb1, (struct suffix_bracket){2233, 2239}))
            continue;
        for (unsigned j = 0; j < 8; ++j) {
            if (nop->copied[j] != late_old(LATE_FIRST_OFFSET / 4 + j))
                nop->failed |= LATE_BAD_CROSSOVER;
            if (short_imem->copied[j] != late_new(j))
                short_imem->failed |= LATE_BAD_CROSSOVER;
        }
        late_result.flags |= nop->failed | short_imem->failed;
    }
}

LATE_CODE static void late_refill_scope(struct accu_result *result, unsigned scope)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_rdp_sp_video(result))
        return;
    disable_interrupts();
    configure_vi();
    vi[10] = SUFFIX_EMPTY_V;
    sync_bus();
    const bool single = scope == ACCU_DMA_START_REFILL_SINGLE;
    const bool placements = scope == ACCU_DMA_START_REFILL_PAIR;
    const unsigned total = single ? LATE_SINGLE_ROWS : placements ? LATE_PAIR_ROWS : LATE_ROWS;
    const size_t bytes = offsetof(struct late_report, r) +
                         (single ? sizeof late_result.single : total * sizeof(struct late_trial));
    const uint32_t *const image = single ? accu_cpu_single_late_refill : accu_cpu_late_refill;
    const uint32_t *const image_end = single ? accu_cpu_single_late_refill_end : accu_cpu_late_refill_end;
    memset(&late_result, 0, bytes);
    late_result.magic = single ? LATE_SINGLE_MAGIC : placements ? LATE_PAIR_MAGIC : LATE_MAGIC;
    late_result.stride = sizeof(struct late_trial);
    late_result.total = total;
    late_result.source = bus(suffix_donor);
    late_result.target = SUFFIX_DMEM_LOCAL;
    late_result.imem_source = bus(imem_source);
    late_result.dmem_source = bus(dmem_source);
    late_result.short_source = bus(imem_source) + SUFFIX_IMEM_SOURCE_OFFSET;
    late_result.code = (uintptr_t)ACCU_SCRATCH(rdp_suffix_code);
    late_result.release_pc = late_cpu_pc(single ? accu_cpu_single_late_release : accu_cpu_late_release, image);
    late_result.wb0_pc = late_cpu_pc(single ? accu_cpu_single_late_wb0 : accu_cpu_late_wb0, image);
    late_result.wb1_pc = late_cpu_pc(single ? accu_cpu_single_late_wb1 : accu_cpu_late_wb1, image);
    late_result.status_pc = late_cpu_pc(single ? accu_cpu_single_late_read : accu_cpu_late_read, image);
    if (single)
        late_result.single.ordered_read_pc = late_cpu_pc(accu_cpu_single_late_ordered_read, image);
    late_result.short_pc = suffix_pc(accu_rsp_suffix_imem);
    late_result.offer_pc = late_rsp_pc(accu_rsp_late_offer);
    late_result.break_pc = late_rsp_pc(accu_rsp_late_break);
    late_result.line_offset = LATE_FIRST_OFFSET;
    late_result.work = LATE_WORK;
    late_result.vi_line = ANCHOR;
    late_result.release_age = LATE_RELEASE_AGE;

    const size_t code_bytes = 4 * (image_end - image);
    ai[2] = 1;
    if (code_bytes > ACCU_rdp_suffix_code_BYTES || !wait_empty_ai() ||
        (*pi_status & 3) || (*si_status & 3) || !suffix_video_prepare(SUFFIX_STOPPED)) {
        late_result.flags = BAD_CLAIM;
    } else {
        ai[2] = 0;
        vi[0] = 0;
        dp[3] = 0x15;
        sync_bus();
        FIXTURE_CLEAR(PROBE_WORKSPACE);
        prepare();
        accu_install_code(ACCU_SCRATCH(rdp_suffix_code), image, code_bytes);
        for (unsigned i = 0; i < total; ++i) {
            struct late_trial *const r = single ? &late_result.single.r[i] : &late_result.r[i];
            struct late_single_extra *const extra = single ? &late_result.single.extra[i] : NULL;
            r->visit = i >= total / 2;
            const unsigned key = r->visit ? total - 1 - i : i;
            r->short_imem = key & 1;
            unsigned offset = LATE_FIRST_OFFSET;
            r->gate = key / 2;
            if (single) {
                const unsigned gate = key % LATE_SINGLE_GATES;
                offset = LATE_INSIDE_OFFSET + key / LATE_SINGLE_GATES * LATE_LINE_BYTES;
                r->short_imem = 1;
                r->quiet = gate < LATE_SINGLE_QUIET;
                r->gate = r->quiet ? late_single_quiet[gate] : late_single_poll[gate - LATE_SINGLE_QUIET];
            } else if (placements) {
                if (r->gate >= LATE_PAIR_GATES)
                    offset = LATE_INSIDE_OFFSET;
                const unsigned gate = r->gate % LATE_PAIR_GATES;
                r->quiet = gate >= LATE_PAIR_POLL;
                r->gate = r->quiet ? late_pair_quiet[gate - LATE_PAIR_POLL] : late_pair_poll[gate];
            } else if (r->gate >= LATE_POLL_GATES) {
                r->quiet = 1;
                r->gate = late_quiet_gates[r->gate - LATE_POLL_GATES];
            }
            const bool done = late_trial(r, offset, extra);
            late_result.flags |= r->failed;
            late_result.complete += done;
            if (!done)
                break;
        }
        if (!single && late_result.complete == total)
            late_check_pairs();
    }
    enable_interrupts();
    data_cache_hit_writeback(&late_result, bytes);
    accu_probe_capture(PROBE_ID, &late_result, bytes);
    accu_exact_scored(result, late_result.flags, LATE_BAD_TIMING);
}
