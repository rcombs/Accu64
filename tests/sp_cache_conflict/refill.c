#include <libdragon.h>
#include <stdint.h>
#include <usb.h>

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

static const unsigned phases[] = {
    0, 16, 32, 40, 48, 56, 64, 72, 80, 88, 96, 112, 128, 160, 192, 256,
};
enum { PHASES = sizeof phases / sizeof *phases };
static _Alignas(INDEX_PERIOD) uint32_t arena[3 * INDEX_PERIOD / 4];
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
};
struct trial {
    uint32_t visit, phase, delay, mode, errors;
    struct cpu_burst cpu;
    struct bracket issue_signal, drain_signal, raw_sp, ack;
    uint32_t first_status, terminal_status, raw_mi, ack_mi, sp_pc;
    uint32_t busy_first, busy_count, rsp_mem, rsp_dram, rsp_len;
    uint32_t cpu_mem, cpu_dram, cpu_len, guard_errors;
    uint32_t backing_before[WORDS], backing_after[WORDS], copied[WORDS];
};
static _Alignas(16) struct packet {
    uint32_t magic, version, ready, errors, complete, source, conflict, control;
    uint32_t local, stages, phases, visits, modes, words, break_pc, tv;
    struct trial rows[VISITS][PHASES][MODES];
} packet;
_Static_assert(sizeof(struct cpu_burst) == 60, "Assembly CPU trace");
_Static_assert(sizeof(struct trial) == 1128, "Trial layout");
_Static_assert(sizeof packet == 108352, "USB packet layout");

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

static bool observe(volatile struct trial *row)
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
    } while (TICKS_READ() - row->cpu.release.lo < TICKS_FROM_MS(25));
    return false;
}

static void run_trial(volatile uint32_t *source, volatile struct trial *row)
{
    const unsigned mode = row->mode;
    volatile uint32_t *const backing = UncachedAddr(source);
    prepare(source, mode, row);
    dmem[0] = PhysicalAddr(source);
    dmem[1] = row->delay;
    for (unsigned i = 2; i < 7; ++i)
        dmem[i] = GUARD;
    *pc = 0;
    sp[STATUS_REG] = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_BROKE | SP_WSTATUS_CLEAR_INTR |
                    SP_WSTATUS_CLEAR_SSTEP | SP_WSTATUS_CLEAR_SIG0 | SP_WSTATUS_CLEAR_SIG1;
    fence();

    const unsigned offset = INDEX_PERIOD + (mode == OVERLAP ? 0 : CONTROL_OFFSET);
    stage_refill_evictions(source + offset / 4, &row->cpu);
    if (!observe(row)) {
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

    for (unsigned i = 0; i < WORDS; ++i) {
        row->backing_after[i] = backing[i];
        row->copied[i] = dmem[LOCAL / 4 + i];
        row->guard_errors += backing[INDEX_PERIOD / 4 + i] != ALIAS + i;
        row->guard_errors += backing[(INDEX_PERIOD + CONTROL_OFFSET) / 4 + i] != ALIAS + i;
    }
    row->guard_errors += (backing[-1] != GUARD) + (backing[WORDS] != GUARD) +
                         (dmem[LOCAL / 4 - 1] != GUARD) + (dmem[LOCAL / 4 + WORDS] != GUARD);
    if (row->guard_errors || !quiet())
        row->errors = 4;
}

int main(void)
{
    /* Put the source one aligned page into the arena to leave a leading guard. */
    volatile uint32_t *const source = arena + INDEX_PERIOD / 4;
    data_cache_hit_writeback_invalidate(&packet, sizeof packet);
    volatile struct packet *const out = UncachedAddr(&packet);
    out->magic = 0x53524631;
    out->version = 1;
    out->source = PhysicalAddr(source);
    out->conflict = out->source + INDEX_PERIOD;
    out->control = out->conflict + CONTROL_OFFSET;
    out->local = LOCAL;
    out->stages = STAGES;
    out->phases = PHASES;
    out->visits = VISITS;
    out->modes = MODES;
    out->words = WORDS;
    out->break_pc = (refill_program_end - refill_program) * 4;
    out->tv = get_tv_type();

    disable_interrupts();
    if (!quiet()) {
        out->errors = 1;
    } else {
        const uint32_t saved_control = vi[0], saved_h = vi[9];
        vi[9] = 0;
        vi[0] = 0;
        fence();
        for (unsigned i = 0; i < refill_program_end - refill_program; ++i)
            imem[i] = refill_program[i];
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
        data_cache_hit_writeback_invalidate(arena, sizeof arena);
        vi[9] = saved_h;
        vi[0] = saved_control;
    }
    sp[STATUS_REG] = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_BROKE | SP_WSTATUS_CLEAR_INTR |
                    SP_WSTATUS_CLEAR_INTR_BREAK | SP_WSTATUS_CLEAR_SIG0 | SP_WSTATUS_CLEAR_SIG1;
    fence();
    out->ready = 1;
    fence();
    enable_interrupts();
    if (usb_initialize())
        usb_write(DATATYPE_RAWBINARY, &packet, sizeof packet);
    for (;;) {}
}
