#include "probe_devices.h"
#include "probe_capture.h"
#include "rdram_fixtures.h"

#include <rdk.h>
#include <stdint.h>

enum {
    INDEX_PERIOD = 8192, LINE = 16, LINES = 20, WORDS = LINES * LINE / 4,
    STAGES = 6, CONTROL_OFFSET = 512, LOCAL = 0x380, VISITS = 2,
};
enum { NO_CONFLICT, OVERLAP, PUBLISHED, MODES };
enum { MEM_REG, DRAM_REG, RD_LEN_REG, WR_LEN_REG, STATUS_REG };
enum { ISSUED = 0x80, DRAINED = 0x100, MI_SP = 1 };
#define GUARD UINT32_C(0xfc39a715)
#define OLD UINT32_C(0x27c50040)
#define NEW UINT32_C(0xd9120050)
#define ALIAS UINT32_C(0x83154000)

#ifdef ACCU64_REFILL_VICTIMS
/* Only the CPU deadline changes. Keep the staged refill's RSP delay at phase 9. */
static const unsigned phases[] = {
    64, 96, 120, 136, 152, 160, 168, 176, 184, 192, 200, 208, 216, 232, 256, 288, 320, 384, 480,
};
#else
static const unsigned phases[] = {
    0, 16, 32, 40, 48, 56, 64, 72, 80, 88, 96, 112, 128, 160, 192, 256,
};
#endif
enum { PHASES = sizeof phases / sizeof *phases };
#ifdef ACCU64_REFILL_APERTURE
enum { FIRST_PHASE = 7, APERTURE_PHASES = 5, SLOTS = 9 };
enum { NO_READ, REGISTER_SHAM, READ_STATUS, READ_DRAM, READ_LEN, READ_KINDS };
enum { ARMS_PER_PHASE = MODES + SLOTS * (READ_KINDS - 1) * 2 };
enum { APERTURE_TRIALS = VISITS * APERTURE_PHASES * ARMS_PER_PHASE };
#define arena (*(uint32_t (*)[3 * INDEX_PERIOD / 4])(accu_scratch + 0xc000))
#elif defined(ACCU64_REFILL_VICTIMS)
enum { RUN_DMA = 1, WRITE_DIRTY = 2, PRIME_OTHER = 4, VICTIM_MODES = 8, RSP_DELAY = 88 };
enum { VICTIM_WORDS = STAGES * LINE / 4 };
#define OTHER_OLD UINT32_C(0x36d40070)
#define OTHER_NEW UINT32_C(0xbe310080)
#define arena (*(uint32_t (*)[4 * INDEX_PERIOD / 4])(accu_scratch + 0xc000))
extern const uint32_t refill_program_offer[];
#else
#define arena (*(uint32_t (*)[3 * INDEX_PERIOD / 4])(accu_scratch + 0xc000))
#endif
static volatile uint32_t *const dmem = (void *)0xa4000000u, *const imem = (void *)0xa4001000u;
static volatile uint32_t *const sp = (void *)0xa4040000u, *const pc = (void *)0xa4080000u;
static volatile uint32_t *const vi = (void *)0xa4400000u;
static volatile const uint32_t *const mi = (void *)0xa4300008u, *const ai = (void *)0xa4500000u;
static volatile const uint32_t *const dp = (void *)0xa410000cu, *const pi = (void *)0xa4600010u;
static volatile const uint32_t *const si = (void *)0xa4800018u;
extern const uint32_t refill_program[], refill_program_end[];

struct bracket { uint32_t lo, hi; };
struct cpu_burst {
    struct bracket release, load[STAGES];
    uint32_t loaded;
#ifdef ACCU64_REFILL_APERTURE
    struct bracket sample;
    uint32_t value;
#elif defined(ACCU64_REFILL_VICTIMS)
    uint32_t quiet_end;
#endif
};
struct trial {
    uint32_t visit, phase, delay, mode, errors;
    struct cpu_burst cpu;
    struct bracket issue_signal, drain_signal, raw_sp, ack;
    uint32_t first_status, terminal_status, raw_mi, ack_mi, sp_pc;
    uint32_t busy_first, busy_count, rsp_mem, rsp_dram, rsp_len;
    uint32_t cpu_mem, cpu_dram, cpu_len, guard_errors;
    uint32_t backing_before[WORDS], backing_after[WORDS], copied[WORDS];
#ifdef ACCU64_REFILL_APERTURE
    uint32_t slot, read_kind;
#elif defined(ACCU64_REFILL_VICTIMS)
    uint32_t other_before[WORDS], other_after[WORDS], rdlen_instruction;
#endif
};
struct cache_probe_packet {
    uint32_t magic, version, ready, errors, complete, source, conflict, control;
    uint32_t local, stages, phases, visits, modes, words, break_pc, tv;
#ifdef ACCU64_REFILL_APERTURE
    struct trial rows[APERTURE_TRIALS];
#elif defined(ACCU64_REFILL_VICTIMS)
    uint32_t fixed_rsp_delay, vi_control, vi_horizontal, vi_vertical, memory;
    struct trial rows[VISITS * PHASES * VICTIM_MODES];
#else
    struct trial rows[VISITS][PHASES][MODES];
#endif
};
#define packet (*(struct cache_probe_packet *)(accu_scratch + 0x20000))
_Static_assert(0x20000 + sizeof packet <= ACCU_SCRATCH_BYTES, "Refill packet fits in scratch RAM");
#ifdef ACCU64_REFILL_APERTURE
_Static_assert(offsetof(struct cpu_burst, sample) == 60 && sizeof(struct cpu_burst) == 72, "Aperture CPU trace");
_Static_assert(sizeof(struct trial) == 1148 && sizeof packet == 861064, "Aperture USB packet layout");
extern void stage_refill_aperture(volatile uint32_t *loads, volatile struct cpu_burst *cpu,
                                  unsigned slot, volatile const uint32_t *reg);
#elif defined(ACCU64_REFILL_VICTIMS)
_Static_assert(offsetof(struct cpu_burst, quiet_end) == 60, "Victim quiet stamp");
_Static_assert(sizeof(struct trial) == 1776 && sizeof packet == 539988, "Victim USB packet layout");
extern void stage_refill_evictions_relative(volatile uint32_t *loads, volatile struct cpu_burst *cpu,
                                           unsigned cpu_delay);
#else
_Static_assert(sizeof(struct cpu_burst) == 60, "Assembly CPU trace");
_Static_assert(sizeof(struct trial) == 1128, "Trial layout");
_Static_assert(sizeof packet == 108352, "USB packet layout");
#endif

extern void stage_refill_evictions(volatile uint32_t *loads, volatile struct cpu_burst *cpu);

static void fence(void)
{
    __asm__ volatile("sync" ::: "memory");
}

static bool quiet(void)
{
    return (sp[STATUS_REG] & 0xd) == 1 && !(*dp & 0x742) && !(*pi & 3) &&
           !(*si & 3) && !ai[1] && !(ai[3] & 0xc0000000u) && !(*mi & 0x37);
}

#ifdef ACCU64_REFILL_VICTIMS
static inline __attribute__((always_inline)) bool park_video(void)
{
    vi[0] = 0;
    vi[6] = 525;
    vi[7] = 3093;
    vi[8] = 0x0c150c15;
    vi[9] = 0;
    vi[10] = 0x03ff0000;
    vi[0] = 0x13016;
    fence();

    const uint32_t start = TICKS_READ();
    unsigned previous = vi[4] & 0x3fe, wraps = 0;
    do {
        const unsigned current = vi[4] & 0x3fe;
        if (previous > 512 && current < 8)
            ++wraps;
        previous = current;
    } while (wraps < 2 && TICKS_READ() - start < TICKS_FROM_MS(55));
    vi[0] = 0;
    fence();
    return wraps == 2 && vi[0] == 0 && vi[9] == 0;
}

static void prepare(volatile uint32_t *source, unsigned mode, volatile struct trial *row)
{
    volatile uint32_t *const other = source + 2 * INDEX_PERIOD / 4;
    volatile uint32_t *const alias = source + INDEX_PERIOD / 4;
    volatile uint32_t *const backing = UncachedAddr(source);
    volatile uint32_t *const other_ram = UncachedAddr(other);
    volatile uint32_t *const alias_ram = UncachedAddr(alias);
    data_cache_hit_writeback_invalidate(arena, sizeof arena);
    backing[-1] = backing[WORDS] = other_ram[-1] = other_ram[WORDS] =
        alias_ram[-1] = alias_ram[WORDS] = GUARD;

    for (unsigned i = 0; i < WORDS; ++i) {
        backing[i] = OLD + i;
        other_ram[i] = OTHER_OLD + i;
        alias_ram[i] = ALIAS + i;
        dmem[LOCAL / 4 + i] = GUARD;
    }
    dmem[LOCAL / 4 - 1] = dmem[LOCAL / 4 + WORDS] = GUARD;
    fence();
    volatile uint32_t *const victim = mode & PRIME_OTHER ? other : source;

    const uint32_t new_word = mode & PRIME_OTHER ? OTHER_NEW : NEW;
    if (mode & WRITE_DIRTY)
        for (unsigned i = 0; i < VICTIM_WORDS; ++i)
            victim[i] = new_word + i;
    else
        for (unsigned i = 0; i < VICTIM_WORDS; i += LINE / 4)
            (void)victim[i];
    fence();
    for (unsigned i = 0; i < WORDS; ++i) {
        row->backing_before[i] = backing[i];
        row->other_before[i] = other_ram[i];
    }
}
#else
static void prepare(volatile uint32_t *source, unsigned mode, volatile struct trial *row)
{
    volatile uint32_t *const backing = UncachedAddr(source);

    volatile uint32_t *const alias = source + INDEX_PERIOD / 4;
    volatile uint32_t *const alias_ram = UncachedAddr(alias);
    volatile uint32_t *const shadow_ram = alias_ram + CONTROL_OFFSET / 4;
    /* Include both buffer guards and the candidate replacement lines. */
    data_cache_hit_writeback_invalidate(arena, sizeof arena);
    backing[-1] = backing[WORDS] = GUARD;
    for (unsigned i = 0; i < WORDS; ++i) {
        backing[i] = OLD + i;
        alias_ram[i] = ALIAS + i;
        shadow_ram[i] = ALIAS + i;
        dmem[LOCAL / 4 + i] = GUARD;
    }
    dmem[LOCAL / 4 - 1] = dmem[LOCAL / 4 + WORDS] = GUARD;
    fence();

    for (unsigned i = 0; i < WORDS; ++i)
        source[i] = NEW + i;
    if (mode == PUBLISHED)
        for (unsigned i = 0; i < WORDS; i += LINE / 4)
            (void)alias[i];
    fence();
    for (unsigned i = 0; i < WORDS; ++i)
        row->backing_before[i] = backing[i];
}
#endif

/* TICKS_FROM_MS reads the SDK console type. Its cache line can evict a
 * prepared victim or a freshly loaded demand before BVR1 reads the tags.
 * Materialize the timeout before prepare() and carry only the scalar
 * through the launch, even when MI.SP is already set on the first poll. */
static inline uint32_t observation_timeout(void)
{
    uint32_t ticks = TICKS_FROM_MS(25);
    __asm__ volatile("" : "+r"(ticks) :: "memory");
    return ticks;
}

/* After the CPU refill, reconstruct when the RSP reported issue, drain and
 * interrupt. Any of these events may already have happened by the first poll. */
static bool observe(volatile struct trial *row, uint32_t timeout)
{
    uint32_t issue_below = row->cpu.release.lo;
    uint32_t drain_below = issue_below, irq_below = issue_below;
    bool first = true;
    do {
        const uint32_t lo = TICKS_READ();
        const uint32_t status = sp[STATUS_REG];
        const uint32_t raw = *mi;

        const uint32_t hi = TICKS_READ();
        if (first) {
            row->first_status = status;
            first = false;
        }

        /* For each event keep the start of the last negative poll and the end of
         * the first positive one. Use release as the lower bound if there was no
         * negative poll. */
        if (!row->issue_signal.hi) {
            if (status & ISSUED)
                row->issue_signal = (struct bracket){issue_below, hi};
            else
                issue_below = lo;
        }
        if (!row->drain_signal.hi) {
            if (status & DRAINED)
                row->drain_signal = (struct bracket){drain_below, hi};
            else
                drain_below = lo;
        }

        if (raw & MI_SP) {
            row->raw_sp = (struct bracket){irq_below, hi};
            row->terminal_status = sp[STATUS_REG];
            row->raw_mi = raw;
            row->sp_pc = *pc;
            return true;
        }
        irq_below = lo;
    } while (TICKS_READ() - row->cpu.release.lo < timeout);
    return false;
}

static void run_trial(volatile uint32_t *source, volatile struct trial *row)
{
    const unsigned mode = row->mode;
    volatile uint32_t *const backing = UncachedAddr(source);
#ifdef ACCU64_REFILL_VICTIMS
    const unsigned offer_word = refill_program_offer - refill_program;
    imem[offer_word] = mode & RUN_DMA ? refill_program_offer[0] : 0;
#endif
    const uint32_t timeout = observation_timeout();
    prepare(source, mode, row);
    dmem[0] = PhysicalAddr(source);
#ifdef ACCU64_REFILL_VICTIMS
    dmem[1] = RSP_DELAY;
#else
    dmem[1] = row->delay;
#endif
    for (unsigned i = 2; i < 7; ++i)
        dmem[i] = GUARD;
    *pc = 0;
    sp[STATUS_REG] = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_BROKE | SP_WSTATUS_CLEAR_INTR |
                    SP_WSTATUS_CLEAR_SSTEP | SP_WSTATUS_CLEAR_SIG0 | SP_WSTATUS_CLEAR_SIG1;
    fence();

#ifdef ACCU64_REFILL_VICTIMS
    stage_refill_evictions_relative(source + INDEX_PERIOD / 4, &row->cpu, row->delay);
#else
    const unsigned offset = INDEX_PERIOD + (mode == OVERLAP ? 0 : CONTROL_OFFSET);
#ifdef ACCU64_REFILL_APERTURE
    if (row->read_kind) {
        volatile const uint32_t *const regs[] = {
            [REGISTER_SHAM] = NULL, [READ_STATUS] = sp + STATUS_REG,
            [READ_DRAM] = sp + DRAM_REG, [READ_LEN] = sp + RD_LEN_REG,
        };
        stage_refill_aperture(source + offset / 4, &row->cpu, row->slot, regs[row->read_kind]);
    } else
#endif
        stage_refill_evictions(source + offset / 4, &row->cpu);
#endif
    if (!observe(row, timeout)) {
        row->errors = 2;
        return;
    }
    row->busy_first = dmem[2];
    row->busy_count = dmem[3];
    row->rsp_mem = dmem[4];
    row->rsp_dram = dmem[5];
    row->rsp_len = dmem[6];
    row->cpu_mem = sp[MEM_REG];
    row->cpu_dram = sp[DRAM_REG];
    row->cpu_len = sp[RD_LEN_REG];
    row->ack.lo = TICKS_READ();
    sp[STATUS_REG] = SP_WSTATUS_CLEAR_INTR;
    fence();
    row->ack_mi = *mi;
    row->ack.hi = TICKS_READ();

#ifdef ACCU64_REFILL_VICTIMS
    volatile uint32_t *const other = backing + 2 * INDEX_PERIOD / 4;
    volatile uint32_t *const alias = backing + INDEX_PERIOD / 4;
    row->rdlen_instruction = imem[offer_word];
    row->guard_errors += (other[-1] != GUARD) + (other[WORDS] != GUARD) +
                         (alias[-1] != GUARD) + (alias[WORDS] != GUARD);
#endif
    for (unsigned i = 0; i < WORDS; ++i) {
        row->backing_after[i] = backing[i];
        row->copied[i] = dmem[LOCAL / 4 + i];
        row->guard_errors += backing[INDEX_PERIOD / 4 + i] != ALIAS + i;
#ifdef ACCU64_REFILL_VICTIMS
        row->other_after[i] = other[i];
#else
        row->guard_errors += backing[(INDEX_PERIOD + CONTROL_OFFSET) / 4 + i] != ALIAS + i;
#endif
    }
    row->guard_errors += (backing[-1] != GUARD) + (backing[WORDS] != GUARD) +
                         (dmem[LOCAL / 4 - 1] != GUARD) + (dmem[LOCAL / 4 + WORDS] != GUARD);

    if (row->guard_errors || !quiet())
        row->errors = 4;
}

#ifdef ACCU64_REFILL_VICTIMS
__attribute__((noinline))
#endif
static void test(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }

    if (get_memory_size() != 0x800000u) {
        accu_skip(result, ACCU_SKIP_EXPANSION);
        return;
    }
    if (!accu_probe_claim_sp_video(result))
        return;
    if (!accu_probe_quiet_ntsc_video()) {
        accu_exact(result, 1, 0);
        return;
    }

    memset(&packet, 0, sizeof packet);
    /* Put the source one aligned page into the arena to leave a leading guard. */
    volatile uint32_t *const source = arena + INDEX_PERIOD / 4;
    data_cache_hit_writeback_invalidate(&packet, sizeof packet);
    volatile struct cache_probe_packet *const out = UncachedAddr(&packet);
    out->magic = 0x53524631;
#ifdef ACCU64_REFILL_APERTURE
    out->version = 2;
#elif defined(ACCU64_REFILL_VICTIMS)
    out->version = 4;
    out->fixed_rsp_delay = RSP_DELAY;
    out->memory = get_memory_size();
#else
    out->version = 1;
#endif
    out->source = PhysicalAddr(source);
    out->conflict = out->source + INDEX_PERIOD;
#ifdef ACCU64_REFILL_VICTIMS
    out->control = out->conflict + INDEX_PERIOD;
    out->modes = VICTIM_MODES;
#else
    out->control = out->conflict + CONTROL_OFFSET;
#endif
    out->local = LOCAL;
    out->stages = STAGES;
#ifdef ACCU64_REFILL_APERTURE
    out->phases = APERTURE_PHASES;
#else
    out->phases = PHASES;
#endif
    out->visits = VISITS;
#ifndef ACCU64_REFILL_VICTIMS
    out->modes = MODES;
#endif
    out->words = WORDS;
    out->break_pc = (refill_program_end - refill_program) * 4;
    out->tv = get_tv_type();

    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    if (!quiet()) {
        out->errors = 1;
    } else {
        const uint32_t saved_control = vi[0], saved_h = vi[9];
#ifdef ACCU64_REFILL_VICTIMS
        const uint32_t saved_v = vi[10], saved_sync = vi[6], saved_hsync = vi[7], saved_leap = vi[8];
        if (out->tv != TV_NTSC || out->memory != 0x800000 || !park_video())
            out->errors = 1;
        out->vi_control = vi[0];
        out->vi_horizontal = vi[9];
        out->vi_vertical = vi[10];
#endif
        vi[9] = 0;
        vi[0] = 0;
        fence();

        for (unsigned i = 0; i < refill_program_end - refill_program; ++i)
            imem[i] = refill_program[i];
#ifdef ACCU64_REFILL_APERTURE
        unsigned next = 0;
        for (unsigned visit = 0; visit < VISITS && !out->errors; ++visit)
            for (unsigned p = 0; p < APERTURE_PHASES && !out->errors; ++p) {
                const unsigned phase = FIRST_PHASE + (visit ? APERTURE_PHASES - 1 - p : p);
                for (unsigned step = 0; step < ARMS_PER_PHASE && !out->errors; ++step) {
                    const unsigned arm = visit ? ARMS_PER_PHASE - 1 - step : step;
                    volatile struct trial *const row = &out->rows[next++];
                    row->visit = visit;
                    row->phase = phase;
                    row->delay = phases[phase];
                    if (arm < MODES) {
                        row->mode = arm;
                    } else {
                        const unsigned aperture = arm - MODES;
                        row->slot = aperture / ((READ_KINDS - 1) * 2);
                        row->read_kind = REGISTER_SHAM + (aperture / 2) % (READ_KINDS - 1);
                        row->mode = aperture % 2;
                    }
                    run_trial(source, row);
                    out->errors |= row->errors;
                    out->complete += !row->errors;
                }
            }
#elif defined(ACCU64_REFILL_VICTIMS)
        unsigned next = 0;

        for (unsigned visit = 0; visit < VISITS && !out->errors; ++visit)
            for (unsigned p = 0; p < PHASES && !out->errors; ++p)
                for (unsigned m = 0; m < VICTIM_MODES && !out->errors; ++m) {
                    const unsigned phase = visit ? PHASES - 1 - p : p;
                    const unsigned mode = visit ? VICTIM_MODES - 1 - m : m;
                    volatile struct trial *const row = &out->rows[next++];
                    row->visit = visit;
                    row->phase = phase;
                    row->delay = phases[phase];
                    row->mode = mode;
                    run_trial(source, row);
                    out->errors |= row->errors;
                    out->complete += !row->errors;
                }
#else
        for (unsigned visit = 0; visit < VISITS && !out->errors; ++visit)
            for (unsigned p = 0; p < PHASES && !out->errors; ++p)
                for (unsigned m = 0; m < MODES && !out->errors; ++m) {
                    const unsigned phase = visit ? PHASES - 1 - p : p;
                    const unsigned mode = visit ? MODES - 1 - m : m;
                    volatile struct trial *const row = &out->rows[visit][phase][mode];
                    row->visit = visit;
                    row->phase = phase;
                    row->delay = phases[phase];
                    row->mode = mode;
                    run_trial(source, row);
                    out->errors |= row->errors;
                    out->complete += !row->errors;
                }
#endif
        data_cache_hit_writeback_invalidate(arena, sizeof arena);
#ifdef ACCU64_REFILL_VICTIMS
        vi[6] = saved_sync;
        vi[7] = saved_hsync;
        vi[8] = saved_leap;
        vi[10] = saved_v;
#endif
        vi[9] = saved_h;
        vi[0] = saved_control;
    }
    sp[STATUS_REG] = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_BROKE | SP_WSTATUS_CLEAR_INTR |
                    SP_WSTATUS_CLEAR_INTR_BREAK | SP_WSTATUS_CLEAR_SIG0 | SP_WSTATUS_CLEAR_SIG1;
    fence();
    out->ready = 1;
    fence();

    accu_probe_capture(PROBE_ID, &packet, sizeof packet);
    accu_exact(result, out->errors, 0);
}
