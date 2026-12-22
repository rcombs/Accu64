#include "memory/memory_map.h"
#include "contention/device_overlap.h"
#include "probe_capture.h"
#include "probe_devices.h"
#include "rdp/rdp_test.h"
#include "rdp/rdp_vi.h"
#include "scratch_code.h"
#include "rsp_wide_imem.h"

#include <rdk.h>

enum {
    MAGIC = 0x57494d31, /* WIM1 */
    PLAIN = 0, STATUS_POLL, DRAM_POLL, CAUSE_POLL, OBSERVERS,
};
enum {
    VISITS = 4, ARMS = 2 * OBSERVERS, TRIALS = VISITS * ARMS,
    HALF_LINE = WIDE_OBSERVER_LINE, TAPS = 72, PERIOD = 32,
    BEGIN = WIDE_IMEM_LOCAL & 0xfff, WORDS = WIDE_IMEM_LENGTH / 4,
    SP_MEM = 0, SP_DRAM, SP_RD_LEN, SP_WR_LEN, SP_STATUS_INDEX,
    BAD_SETUP = 1, BAD_PHASE = 2, BAD_OFFER = 4, BAD_PROGRESS = 8,
    BAD_END = 16, BAD_DATA = 32, BAD_STATE = 64,
    BAD_RETIRE_TIME = 128, BAD_CURSOR_TIME = 256,
};
enum { BUSY = SP_STATUS_DMA_BUSY, FULL = SP_STATUS_DMA_FULL };
static const unsigned phases[] = {0x330, 0x380};
static const uint32_t left_guard = 0x822c0971, right_guard = 0xbf7612ae;
static volatile uint32_t *const sp = (void *)0xa4040000;
static volatile uint32_t *const dmem = (void *)0xa4000000;
static volatile uint32_t *const imem = (void *)0xa4001000;
static volatile uint32_t *const pc = (void *)0xa4080000;
static volatile uint32_t *const vi = (void *)0xa4400000;
static volatile const uint32_t *const ai = (void *)0xa4500000;
static volatile const uint32_t *const pi = (void *)0xa4600010;
static volatile const uint32_t *const si = (void *)0xa4800018;
static volatile uint32_t *const mi_mask = (void *)0xa430000c;
static uint32_t saved_mask;
extern const uint32_t accu_wide_imem_begin[], accu_wide_imem_halted[], accu_wide_imem_end[];
extern const uint32_t accu_wide_imem_offer[];

struct span { uint32_t lo, hi; };
struct tap { uint32_t lo, value, hi; };
struct stage {
    uint32_t before, mem, dram, rd_len, wr_len, after, mi, pc;
};
struct trial {
    uint32_t visit, phase, observer, source, due, failed;
    uint32_t beam_previous, beam_line, release_line, initial_dpc, initial_current, initial_mi, initial_dram;
    struct span beam, release, late_count;
    struct stage late;
    uint32_t final_sp, final_pc, final_dpc, final_current, final_mi, work, ack_mi;
    uint32_t imem_hash, source_hash, resident_hash, imem_errors, source_errors, resident_errors;
    struct tap samples[TAPS];
};
struct report {
    uint32_t magic, size, trials, completed, failed, local, length, data_page;
    uint32_t terminal_pc, halfline, period, tap_count;
    struct trial runs[TRIALS];
};
#define packet (*(struct report *)ACCU_SCRATCH(probe_packet))
#define AREA_OFFSET 0x10000
#define source_page (ACCU_SCRATCH(probe_packet) + AREA_OFFSET)
_Static_assert(BEGIN + WIDE_IMEM_LENGTH == 0x1000 && sizeof packet <= AREA_OFFSET &&
               (ACCU_SCRATCH_BASE + ACCU_probe_packet_OFFSET + AREA_OFFSET) % 2048 == 0 &&
               AREA_OFFSET + 0x380 + WIDE_IMEM_LENGTH + 4 <= ACCU_probe_packet_BYTES,
               "Wide IMEM row and guarded source fit the fixture");

static uint32_t tag(unsigned i)
{
    return 0x932c97b1u ^ (0x113327u * i);
}

static uint32_t resident(unsigned i)
{
    return i < (unsigned)(accu_wide_imem_end - accu_wide_imem_begin) ?
           accu_wide_imem_begin[i] : (0x49f308bdu ^ i);
}

static uint32_t mix(uint32_t sum, uint32_t value)
{
    return (sum ^ value) * 16777619u;
}

static void restore_mask(void)
{
    uint32_t command = 0;
    for (unsigned i = 0; i < 6; ++i)
        command |= (saved_mask & (1u << i) ? 2u : 1u) << (2 * i);
    *mi_mask = command;
}

static bool configure_video(void)
{
    const uint32_t mode[] = {
        0x13016, 0, 320, 1023, 0, 0x03e52239, 525, 3093, 0x0c150c15, 0, 0x03ff0000, 0x000e0204, 0x200, 0x400,
    };
    accu_vi_stop_scanout();
    for (unsigned i = 1; i < sizeof mode / sizeof *mode; ++i)
        if (i != 4)
            vi[i] = mode[i];
    return accu_vi_start_scanout(mode[0], mode[9], mode[10]);
}

static bool align(struct trial *r)
{
    const uint32_t start = TICKS_READ();
    uint32_t last_clock = start, last_line = UINT32_MAX;
    do {
        const uint32_t begin = TICKS_READ();
        const uint32_t line = vi[4];
        if ((last_line & 0x3fe) == HALF_LINE - 2 && (line & 0x3fe) == HALF_LINE) {
            r->beam = (struct span){last_clock, TICKS_READ()};
            r->beam_previous = last_line;
            r->beam_line = line;
            return true;
        }
        last_clock = begin;
        last_line = line;
    } while (TICKS_READ() - start < TICKS_FROM_MS(40));
    return false;
}

static void stage(struct trial *r, volatile uint32_t *ram)
{
    const uint32_t prepare = SP_WSTATUS_CLEAR_BROKE | SP_WSTATUS_CLEAR_INTR |
        SP_WSTATUS_CLEAR_SSTEP | SP_WSTATUS_SET_INTR_BREAK | SP_WSTATUS_CLEAR_SIG0 |
        SP_WSTATUS_CLEAR_SIG1 | SP_WSTATUS_CLEAR_SIG2 | SP_WSTATUS_CLEAR_SIG3;
    sp[SP_STATUS_INDEX] = prepare;
    for (unsigned i = 0; i < WORDS; ++i) {
        ram[i] = tag(i);
        imem[BEGIN / 4 + i] = ~tag(i);
    }

    for (unsigned i = 0; i < BEGIN / 4; ++i)
        imem[i] = resident(i);
    ram[-1] = left_guard;
    ram[WORDS] = right_guard;
    dmem[WIDE_IMEM_SOURCE / 4] = r->source;
    dmem[WIDE_IMEM_WORK / 4] = UINT32_MAX;
    sp[SP_MEM] = 0;
    sp[SP_DRAM] = 0x800;
    *pc = 0;
    dma_barrier();
}

static __attribute__((noipa)) void observe(struct trial *r, volatile const uint32_t *reg)
{
    const uint32_t release = r->release.lo;
    if (r->observer == CAUSE_POLL) {
        uint32_t previous = release;
        do {
            const uint32_t lo = TICKS_READ();
            const uint32_t cause = C0_CAUSE();
            if (cause & 0x400) {
                r->samples[0] = (struct tap){previous, cause, TICKS_READ()};
                break;
            }
            previous = lo;
        } while (previous - release < TAPS * PERIOD);
    } else if (reg) {
        for (unsigned i = 0; i < TAPS; ++i) {
            while (TICKS_READ() - release < (i + 1) * PERIOD) {}
            struct tap sample;
            sample.lo = TICKS_READ();
            sample.value = *reg;
            sample.hi = TICKS_READ();
            r->samples[i] = sample;
        }
    }

    while (TICKS_READ() - release < TAPS * PERIOD) {}
}

static bool finish_devices(struct trial *r)
{
    const uint32_t timeout = TICKS_READ();
    do {
        const uint32_t state = sp[SP_STATUS_INDEX];
        if ((state & (SP_STATUS_SIG2 | BUSY | FULL)) == SP_STATUS_SIG2)
            break;
        if (TICKS_READ() - timeout > TICKS_FROM_MS(6))
            return false;
    } while (true);
    r->late_count.lo = TICKS_READ();
    r->late.before = sp[SP_STATUS_INDEX];
    r->late.mem = sp[SP_MEM];
    r->late.dram = sp[SP_DRAM];
    r->late.rd_len = sp[SP_RD_LEN];
    r->late.wr_len = sp[SP_WR_LEN];
    r->late.pc = *pc;
    r->late.mi = *mi_interrupt;
    r->late.after = sp[SP_STATUS_INDEX];
    r->late_count.hi = TICKS_READ();
    *sp_status = SP_WSTATUS_SET_SIG3;
    dma_barrier();

    const uint32_t stop = TICKS_READ();
    while (!(sp[SP_STATUS_INDEX] & SP_STATUS_HALTED))
        if (TICKS_READ() - stop > TICKS_FROM_MS(6))
            return false;

    r->final_sp = sp[SP_STATUS_INDEX];
    r->final_pc = *pc;
    r->final_dpc = dpc[DPC_STATUS];
    r->final_current = dpc[DPC_CURRENT];
    r->final_mi = *mi_interrupt;
    *sp_status = SP_WSTATUS_CLEAR_INTR;
    dma_barrier();
    r->ack_mi = *mi_interrupt;
    r->work = dmem[WIDE_IMEM_WORK / 4];
    return true;
}

static uint32_t demand_word(unsigned i);

static void check_wide_image(struct trial *r, volatile const uint32_t *ram, bool dma_off,
                             unsigned changed_word, uint32_t change, unsigned demand_offset, unsigned demand_words)
{
    const unsigned offer = accu_wide_imem_offer - accu_wide_imem_begin;
    r->source_errors = (ram[-1] != left_guard) + (ram[WORDS] != right_guard);
    r->imem_hash = r->source_hash = r->resident_hash = 2166136261u;
    for (unsigned i = 0; i < WORDS; ++i) {
        const uint32_t actual = imem[BEGIN / 4 + i], expected = tag(i), source_word = ram[i];
        const uint32_t dirty = i == changed_word ? expected ^ change : expected;
        r->imem_errors += dma_off ? actual != ~expected : actual != expected && actual != dirty;

        const unsigned demand_index = i - demand_offset;
        r->source_errors += source_word != (demand_index < demand_words ? demand_word(demand_index) : dirty);
        r->imem_hash = mix(r->imem_hash, actual);
        r->source_hash = mix(r->source_hash, source_word);
    }
    for (unsigned i = 0; i < BEGIN / 4; ++i) {
        const uint32_t value = imem[i];
        r->resident_errors += value != (dma_off && i == offer ? 0 : resident(i));
        r->resident_hash = mix(r->resident_hash, value);
    }
}

static bool finish(struct trial *r, volatile const uint32_t *ram)
{
    if (!finish_devices(r))
        return false;
    check_wide_image(r, ram, false, WORDS, 0, WORDS, 0);
    return true;
}

static bool run(struct trial *r)
{
    volatile uint32_t *const ram = (void *)(uintptr_t)(0xa0000000u | r->source);
    stage(r, ram);
    r->initial_dpc = dpc[DPC_STATUS];
    r->initial_current = dpc[DPC_CURRENT];
    r->initial_mi = *mi_interrupt;
    r->initial_dram = sp[SP_DRAM];
    if (!align(r)) {
        r->failed |= BAD_PHASE;
        return false;
    }

    while (TICKS_READ() - r->beam.hi < r->due) {}
    r->release_line = vi[4];
    r->release.lo = TICKS_READ();
    *sp_status = SP_WSTATUS_CLEAR_HALT;
    dma_barrier();
    r->release.hi = TICKS_READ();
    volatile const uint32_t *reg = NULL;
    if (r->observer == STATUS_POLL)
        reg = sp + SP_STATUS_INDEX;
    else if (r->observer == DRAM_POLL)
        reg = sp + SP_DRAM;
    observe(r, reg);

    if (!finish(r, ram)) {
        r->failed |= BAD_END;
        *sp_status = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_INTR;
        dma_barrier();
        return false;
    }
    return true;
}

static void grade_wide_state(struct trial *r)
{
    if ((r->release_line & 0x3fe) != HALF_LINE || r->release.lo - r->beam.hi > r->due + 128)
        r->failed |= BAD_PHASE;
    if ((r->initial_dpc | r->final_dpc) & DPC_BUSY || r->initial_current != r->final_current ||
        (r->initial_mi & (MI_DP | 1)) || (r->late.mi & (MI_DP | 1)) != 1 ||
        (r->final_mi & (MI_DP | 1)) != 1 || (r->ack_mi & (MI_DP | 1)))
        r->failed |= BAD_STATE;
}

static void grade(struct trial *r, uint32_t terminal_pc)
{
    grade_wide_state(r);
    if (r->late.mem != 0x1000 || r->late.dram != r->source + WIDE_IMEM_LENGTH ||
        r->late.rd_len != 0xff8 || r->late.wr_len != 0xff8 ||
        (r->late.before | r->late.after) & (BUSY | FULL | 3) ||
        (r->final_sp & (BUSY | FULL | 3)) != 1 || r->final_pc != terminal_pc ||
        !r->work || r->work == UINT32_MAX)
        r->failed |= BAD_END;

    if (r->imem_errors || r->source_errors || r->resident_errors || r->imem_hash != r->source_hash)
        r->failed |= BAD_DATA;
    if (r->observer == STATUS_POLL) {
        bool before = false, after = false, busy = false, retired = false;
        for (unsigned i = 0; i < TAPS; ++i) {
            const uint32_t status = r->samples[i].value;
            before |= (status & SP_STATUS_SIG0) != 0;
            after |= (status & SP_STATUS_SIG1) != 0;
            if (status & BUSY)
                busy = true;
            if (busy && after && !(status & BUSY))
                retired = true;
            if (status & (FULL | 3) || ((status & SP_STATUS_SIG1) && !(status & SP_STATUS_SIG0)))
                r->failed |= BAD_STATE;
        }

        if (!before || !after)
            r->failed |= BAD_OFFER;
        if (!busy || !retired)
            r->failed |= BAD_PROGRESS;
    } else if (r->observer == DRAM_POLL) {
        uint32_t last = r->source;
        const uint32_t end = r->source + WIDE_IMEM_LENGTH;
        uint32_t negative = r->release.lo;
        struct span first = {0}, terminal = {0};

        bool live = false;
        for (unsigned i = 0; i < TAPS; ++i) {
            const struct tap *const tap = &r->samples[i];
            const uint32_t value = tap->value;
            if (value == r->initial_dram && last == r->source) {
                negative = tap->lo;
                continue;
            }
            if (value < last || value > end || (value & 7))
                r->failed |= BAD_PROGRESS;
            if (value > r->source && value < end) {
                if (!live)
                    first = (struct span){negative, tap->hi};
                live = true;
            }
            if (value == end && !terminal.hi)
                terminal = (struct span){negative, tap->hi};
            else if (value < end)
                negative = tap->lo;
            last = value;
        }

        if (!live || last != end)
            r->failed |= BAD_PROGRESS;
        else if ((!accu_timing_at_least((int32_t)(terminal.hi - first.lo), 520) ||
                  !accu_timing_at_most((int32_t)(terminal.lo - first.hi), 900)))
            r->failed |= BAD_CURSOR_TIME;
    } else if (r->observer == CAUSE_POLL) {
        const struct tap *const tap = &r->samples[0];
        if (!(tap->value & 0x400))
            r->failed |= BAD_PROGRESS;
        else if ((!accu_timing_at_least((int32_t)(tap->hi - r->release.lo), 540) ||
                  !accu_timing_at_most((int32_t)(tap->lo - r->release.hi), 650)))
            r->failed |= BAD_RETIRE_TIME;
    }
}

static void wide_imem(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_sp_video(result))
        return;
    memset(&packet, 0, sizeof packet);
    packet.magic = MAGIC;
    packet.size = sizeof(struct trial);
    packet.trials = TRIALS;
    packet.local = WIDE_IMEM_LOCAL;
    packet.length = WIDE_IMEM_LENGTH;
    packet.data_page = PhysicalAddr(source_page);
    packet.terminal_pc = (accu_wide_imem_halted - accu_wide_imem_begin + 1) * 4;
    packet.halfline = HALF_LINE;
    packet.period = PERIOD;
    packet.tap_count = TAPS;
    disable_interrupts();
    saved_mask = *mi_mask;
    accu_on_cleanup(restore_mask);
    *mi_mask = 0x556; /* SP only. CPU interrupt delivery stays disabled. */
    dma_barrier();
    if (ai[1] || (ai[3] & 0xc0000000) || ((*pi | *si) & 3) || (dpc[DPC_STATUS] & DPC_BUSY) ||
        (*mi_interrupt & (MI_DP | 1)) || !configure_video()) {
        packet.failed = BAD_SETUP;
    } else {
        for (unsigned i = 0; i < TRIALS; ++i) {
            struct trial *const r = &packet.runs[i];
            r->visit = i / ARMS;
            const unsigned sequence = i % ARMS;
            const unsigned arm = (r->visit & 1) ? ARMS - 1 - sequence : sequence;
            r->phase = arm / OBSERVERS;
            r->observer = arm % OBSERVERS;
            r->source = packet.data_page + phases[r->phase];
            r->due = r->visit < 2 ? 512 : 896;
            ++packet.completed;
            if (!run(r))
                break;
        }

        for (unsigned i = 0; i < packet.completed; ++i) {
            struct trial *const r = &packet.runs[i];
            if (!r->failed)
                grade(r, packet.terminal_pc);
            packet.failed |= r->failed;
        }
    }
    enable_interrupts();
    data_cache_hit_writeback(&packet, sizeof packet);

    accu_probe_capture(ACCU_RDP_DMA_START, &packet, sizeof packet);
    accu_exact_scored(result, packet.failed, BAD_CURSOR_TIME | BAD_RETIRE_TIME);
}

void accu_rdp_dma_start_default(struct accu_result *);

void accu_rdp_dma_start_profile(struct accu_result *result)
{
    if (accu_test_argument() == ACCU_WIDE_IMEM_SCOPE)
        wide_imem(result);
    else
        accu_rdp_dma_start_default(result);
}

/* WIO1 borrows WIM1's RSP, source and end checks. The only active CPU
 * operations are the register sampler and the shared Cause.IP2 observer. */
enum {
    REG_MAGIC = 0x57494f31, /* WIO1 */
    REG_QUIET = 0, REG_COUNT, REG_STATUS, REG_DPC,
    REG_ARMS = 7, REG_TRIALS = VISITS * 2 * REG_ARMS,
    REG_WINDOW = WIDE_OBSERVER_WINDOW, REG_CODE_OFFSET = WIDE_OBSERVER_OFFSET, REG_TEMP_OFFSET = 0x13000,
    TRIAL_WORDS = offsetof(struct trial, samples) / sizeof(uint32_t),
    BAD_SAMPLER = 512,
};

struct register_sample {
    struct span release, irq;
    uint32_t cause;
    struct span busy;
    uint32_t first_open, last_open, last_close, values_or, first_value, last_value;
    uint32_t reads, max_gate_delay, end, release_line;
    uint32_t beam_previous, beam_line;
    struct span beam;
};

struct register_trial {
    uint32_t arm, period, context[TRIAL_WORDS];
    struct register_sample sample;
};

struct register_report {
    uint32_t magic, stride, trials, completed, failed, local, length, data_page;
    uint32_t terminal_pc, halfline, code, window;
    struct register_trial runs[REG_TRIALS];
};

#define register_packet (*(struct register_report *)ACCU_SCRATCH(probe_packet))
#define register_code ((uint32_t *)(ACCU_SCRATCH(probe_packet) + REG_CODE_OFFSET))
#define register_temp (*(struct trial *)(ACCU_SCRATCH(probe_packet) + REG_TEMP_OFFSET))

_Static_assert(sizeof(struct register_sample) == 84 && offsetof(struct register_sample, beam) == 76 &&
               sizeof register_packet <= AREA_OFFSET && REG_CODE_OFFSET % 32 == 0 &&
               REG_CODE_OFFSET > AREA_OFFSET + 0x380 + WIDE_IMEM_LENGTH + 4 &&
               REG_TEMP_OFFSET + sizeof register_temp < ACCU_probe_packet_BYTES,
               "Register sample ABI and separate packet, source, code and work areas");

extern const uint32_t accu_wide_observer[], accu_wide_observer_end[];
extern const uint32_t accu_wide_observer_access[], accu_wide_observer_count[];

typedef void (*register_sampler)(struct register_sample *, volatile const uint32_t *,
                                 unsigned period, uint32_t launch_age);

static bool install_sampler(bool count_only)
{
    const size_t bytes = (accu_wide_observer_end - accu_wide_observer) * sizeof(uint32_t);
    if (bytes > REG_TEMP_OFFSET - REG_CODE_OFFSET)
        return false;
    memcpy(register_code, accu_wide_observer, bytes);
    if (count_only)
        register_code[accu_wide_observer_access - accu_wide_observer] = accu_wide_observer_count[0];
    data_cache_hit_writeback(register_code, bytes);
    inst_cache_hit_invalidate(register_code, bytes);
    return true;
}

static void grade_sampler(struct register_trial *out, struct trial *r)
{
    const struct register_sample *const s = &out->sample;
    if (!(s->cause & 0x400) || s->end - s->release.lo < REG_WINDOW ||
        s->irq.hi - s->irq.lo > REG_WINDOW ||
        (out->period ? s->reads != REG_WINDOW / out->period - 1 : s->reads != 0)) {
        r->failed |= BAD_SAMPLER;
        return;
    }

    if (out->arm == REG_STATUS) {
        if (!s->busy.lo || !s->busy.hi || s->busy.hi - s->busy.lo > REG_WINDOW ||
            (s->values_or & (FULL | 3)) ||
            (s->values_or & (SP_STATUS_SIG0 | SP_STATUS_SIG1 | SP_STATUS_SIG2)) !=
                (SP_STATUS_SIG0 | SP_STATUS_SIG1 | SP_STATUS_SIG2))
            r->failed |= BAD_SAMPLER;
    } else if (out->arm == REG_DPC) {
        if ((s->values_or & DPC_BUSY) || s->first_value != r->initial_dpc ||
            s->last_value != r->final_dpc)
            r->failed |= BAD_SAMPLER;
    } else if (out->arm == REG_COUNT) {
        if (s->last_value - s->last_open > s->last_close - s->last_open)
            r->failed |= BAD_SAMPLER;
    }
}

static bool run_register_trial(struct register_trial *out, struct trial *r)
{
    volatile uint32_t *const ram = (void *)(uintptr_t)(0xa0000000u | r->source);
    stage(r, ram);
    r->initial_dpc = dpc[DPC_STATUS];
    r->initial_current = dpc[DPC_CURRENT];
    r->initial_mi = *mi_interrupt;
    r->initial_dram = sp[SP_DRAM];
    if (!install_sampler(out->arm == REG_COUNT)) {
        r->failed |= BAD_PHASE;
        return false;
    }

    volatile const uint32_t *const reg = out->arm == REG_STATUS ? sp + SP_STATUS_INDEX : dpc + DPC_STATUS;
    const unsigned period = out->period ? out->period : REG_WINDOW + 1;
    ((register_sampler)register_code)(&out->sample, reg, period, r->due);
    r->beam_previous = out->sample.beam_previous;
    r->beam_line = out->sample.beam_line;
    r->beam = out->sample.beam;
    if ((r->beam_line & 0x3fe) != HALF_LINE) {
        r->failed |= BAD_PHASE;
        return false;
    }
    r->release_line = out->sample.release_line;
    r->release = out->sample.release;

    if (!finish(r, ram)) {
        r->failed |= BAD_END;
        *sp_status = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_INTR;
        dma_barrier();
        return false;
    }
    grade(r, register_packet.terminal_pc);
    grade_sampler(out, r);
    return true;
}

static void wide_imem_register_observer(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_sp_video(result))
        return;
    memset(&register_packet, 0, sizeof register_packet);
    register_packet.magic = REG_MAGIC;
    register_packet.stride = sizeof(struct register_trial);
    register_packet.trials = REG_TRIALS;
    register_packet.local = WIDE_IMEM_LOCAL;
    register_packet.length = WIDE_IMEM_LENGTH;
    register_packet.data_page = PhysicalAddr(source_page);
    register_packet.terminal_pc = (accu_wide_imem_halted - accu_wide_imem_begin + 1) * 4;
    register_packet.halfline = HALF_LINE;
    register_packet.code = (uintptr_t)register_code;
    register_packet.window = REG_WINDOW;

    disable_interrupts();
    saved_mask = *mi_mask;
    accu_on_cleanup(restore_mask);
    *mi_mask = 0x556;
    dma_barrier();
    if (ai[1] || (ai[3] & 0xc0000000) || ((*pi | *si) & 3) || (dpc[DPC_STATUS] & DPC_BUSY) ||
        (*mi_interrupt & (MI_DP | 1)) || !configure_video()) {
        register_packet.failed = BAD_SETUP;
    } else {
        for (unsigned i = 0; i < REG_TRIALS; ++i) {
            const unsigned visit = i / (2 * REG_ARMS), index = i % (2 * REG_ARMS);
            const unsigned arm = (visit & 1) ? 2 * REG_ARMS - 1 - index : index;
            struct register_trial *const out = &register_packet.runs[i];
            struct trial *const r = &register_temp;
            memset(r, 0, offsetof(struct trial, samples));
            const unsigned kind = arm % REG_ARMS;
            out->arm = kind ? 1 + (kind - 1) % 3 : REG_QUIET;
            out->period = kind ? (kind < 4 ? 40 : 80) : 0;
            r->visit = visit;
            r->phase = arm / REG_ARMS;
            r->source = register_packet.data_page + phases[r->phase];
            r->due = visit < 2 ? 512 : 896;
            const bool complete = run_register_trial(out, r);
            memcpy(out->context, r, sizeof out->context);
            ++register_packet.completed;
            register_packet.failed |= r->failed;
            if (!complete)
                break;
        }
    }
    enable_interrupts();

    data_cache_hit_writeback(&register_packet, sizeof register_packet);
    accu_probe_capture(ACCU_RDP_DMA_START, &register_packet, sizeof register_packet);
    accu_exact(result, register_packet.failed, 0);
}

static void wide_arbiter_observer(struct accu_result *, bool);
static void sp_row_history(struct accu_result *);
static void wide_imem_refill_observer(struct accu_result *, unsigned);
static void wide_imem_single_observer(struct accu_result *, unsigned scope);

void accu_rdp_dma_start_profiles(struct accu_result *result)
{
    const unsigned scope = accu_test_argument();
    if (scope == ACCU_WIDE_REFILL_SCOPE || scope == ACCU_WIDE_ALLOCATE_SCOPE ||
        scope == ACCU_WIDE_CADENCE_SCOPE || scope == ACCU_WIDE_CLOSE_SCOPE)
        wide_imem_refill_observer(result, scope);
    else if (scope == ACCU_WIDE_SINGLE_SCOPE || scope == ACCU_WIDE_DENSE_SCOPE ||
             scope == ACCU_WIDE_CROSSOVER_SCOPE || scope == ACCU_WIDE_PREDECESSOR_SCOPE ||
             scope == ACCU_WIDE_SOURCE_PHASE_SCOPE)
        wide_imem_single_observer(result, scope);
    else if (scope == ACCU_WIDE_ARBITER_SCOPE || scope == ACCU_WIDE_AI_RESERVE_SCOPE)
        wide_arbiter_observer(result, scope == ACCU_WIDE_AI_RESERVE_SCOPE);
    else if (scope == ACCU_SP_ROW_HISTORY_SCOPE)
        sp_row_history(result);
    else if (scope == ACCU_WIDE_OBSERVER_SCOPE)
        wide_imem_register_observer(result);
    else
        accu_rdp_dma_start_profile(result);
}

enum {
    REFILL_MAGIC = 0x57494331, /* WIC1 */
    REFILL_QUIET = 0, REFILL_REGISTER, REFILL_HIT, REFILL_CLEAN, REFILL_DIRTY, REFILL_LOG,
    ALLOCATE_MAGIC = 0x57494332, /* WIC2 */
    CADENCE_MAGIC = 0x57494333, /* WIC3 */
    CLOSE_MAGIC = 0x57494334, /* WIC4 */
    STORE_HIT = REFILL_LOG + 1, STORE_CLEAN, STORE_DIRTY,
    ALLOCATE_TRIALS = VISITS * 2 * (1 + 2 * STORE_DIRTY),
    CADENCE_TRIALS = VISITS * 2 * (1 + 3 * STORE_DIRTY),
    REFILL_SAMPLE_OFFSET = 0x13800, REFILL_DATA_OFFSET = 0x15440, CADENCE_PACKET_OFFSET = 0x1a000,
    REFILL_BYTES = WIDE_REFILL_LINES * WIDE_REFILL_STRIDE,
    REFILL_WORDS = REFILL_BYTES / sizeof(uint32_t), REFILL_DIRTY_XOR = 0x5aa5,
    BAD_REFILL_DATA = 1024,
};

struct refill_sample {
    struct register_sample base;
    uint32_t prime, dirty_xor;
    uint32_t post_lo, post_cause, post_hi, pre_tag_first, pre_tag_last;
};

struct refill_trial {
    uint32_t arm, period, context[TRIAL_WORDS];
    struct refill_sample sample;
    uint32_t post_tag_first, post_tag_last, tag_errors, backing_errors, valid_writes;
};

struct allocate_witness {
    uint32_t cached_errors, demand_writes;
    uint32_t backing_first, backing_last, cached_first, cached_last, settled_first, settled_last;
};

struct allocate_trial {
    struct refill_trial refill;
    struct allocate_witness store;
};

struct cadence_trial {
    struct allocate_trial allocate;
    uint64_t openings[3];
};

struct refill_report {
    uint32_t magic, stride, trials, completed, failed, local, length, data_page;
    uint32_t terminal_pc, halfline, code, window, demand, alias, log;
    uint8_t runs[];
};

#define refill_packet (*(struct refill_report *)ACCU_SCRATCH(probe_packet))
#define cadence_packet (*(struct refill_report *)(ACCU_SCRATCH(probe_packet) + CADENCE_PACKET_OFFSET))
#define cadence_work (*(struct cadence_trial *)(ACCU_SCRATCH(probe_packet) + REFILL_SAMPLE_OFFSET))
#define refill_work cadence_work.allocate
#define refill_demand ((uint32_t *)(ACCU_SCRATCH(probe_packet) + REFILL_DATA_OFFSET))
#define refill_alias (refill_demand + WIDE_REFILL_ALIAS_DELTA / sizeof(uint32_t))
#define refill_log (refill_demand + WIDE_REFILL_LOG_DELTA / sizeof(uint32_t))

_Static_assert(sizeof(struct refill_sample) == 112 && offsetof(struct refill_sample, prime) == 84 &&
               offsetof(struct refill_sample, post_lo) == 92 && offsetof(struct refill_sample, pre_tag_first) == 104 &&
               sizeof refill_packet + ALLOCATE_TRIALS * sizeof refill_work <= AREA_OFFSET &&
               REG_TEMP_OFFSET + sizeof register_temp <= REFILL_SAMPLE_OFFSET &&
               REFILL_SAMPLE_OFFSET + sizeof cadence_work <= REFILL_DATA_OFFSET &&
               offsetof(struct cadence_trial, openings) - offsetof(struct refill_trial, sample) == 168 &&
               sizeof(struct cadence_trial) == 360 &&
               WIDE_REFILL_TRACE_TAPS * WIDE_REFILL_TRACE_BITS <= 192 &&
               REFILL_DATA_OFFSET + WIDE_REFILL_ALIAS_DELTA + REFILL_BYTES <= CADENCE_PACKET_OFFSET &&
               CADENCE_PACKET_OFFSET + sizeof cadence_packet +
                   CADENCE_TRIALS * sizeof cadence_work <= ACCU_probe_packet_BYTES &&
               REFILL_BYTES <= WIDE_REFILL_LOG_DELTA &&
               WIDE_REFILL_LOG_DELTA + REFILL_BYTES <= WIDE_REFILL_ALIAS_DELTA &&
               REFILL_DATA_OFFSET + WIDE_REFILL_ALIAS_DELTA + REFILL_BYTES <= ACCU_probe_packet_BYTES,
               "WIC1 sample ABI and disjoint fixture storage");

extern const uint32_t accu_wide_refill[], accu_wide_refill_end[];
extern const uint32_t accu_wide_refill_access[], accu_wide_refill_log[];
extern const uint32_t accu_wide_cadence[], accu_wide_cadence_end[];
extern const uint32_t accu_wide_cadence_access[], accu_wide_cadence_log[];
extern const uint32_t accu_wide_cadence_pack_value[], accu_wide_cadence_duration[];
extern const uint32_t accu_wide_refill_register[], accu_wide_refill_store[], accu_wide_refill_allocate[];

static uint32_t refill_tag(const uint32_t *address)
{
    uint32_t value;
    __asm__ volatile(
        ".set push\n.set noreorder\n"
        "cache 0x05,0(%1)\n"
        "nop\nnop\nnop\n"
        "mfc0 %0,$28\n"
        "nop\n.set pop"
        : "=r"(value) : "r"(address) : "memory");
    return value;
}

static uint32_t refill_expected_tag(const uint32_t *address)
{
    return ((PhysicalAddr(address) & 0x1ffff000u) >> 4) | 0xc0u;
}

static uint32_t demand_word(unsigned i)
{
    return 0xc53d1a37u ^ (0x6c403u * i);
}

static uint32_t alias_word(unsigned i)
{
    return 0xbc625078u ^ (0x1a133u * i);
}

static uint32_t log_word(unsigned i)
{
    return 0xe8143c9bu ^ (0x30929u * i);
}

static bool refill_dirty(unsigned arm)
{
    return arm == REFILL_DIRTY || arm == STORE_DIRTY;
}

static unsigned refill_accesses(unsigned period)
{
    return period ? (REG_WINDOW - 1) / period : 0;
}

static bool refill_prepare(unsigned arm, unsigned scope)
{
    const bool trace = scope >= ACCU_WIDE_CADENCE_SCOPE;
    const uint32_t *const start = trace ? accu_wide_cadence : accu_wide_refill;
    const uint32_t *const end = trace ? accu_wide_cadence_end : accu_wide_refill_end;
    const uint32_t *const access = trace ? accu_wide_cadence_access : accu_wide_refill_access;
    const uint32_t *const log_slot = trace ? accu_wide_cadence_log : accu_wide_refill_log;
    const size_t bytes = (end - start) * sizeof(uint32_t);
    if (bytes > REG_TEMP_OFFSET - REG_CODE_OFFSET)
        return false;

    memcpy(register_code, start, bytes);
    if (arm == REFILL_REGISTER)
        register_code[access - start] = accu_wide_refill_register[0];
    if (arm == REFILL_LOG)
        register_code[log_slot - start] = accu_wide_refill_store[0];
    if (arm >= STORE_HIT)
        register_code[access - start] = accu_wide_refill_allocate[0];
    if (scope == ACCU_WIDE_CLOSE_SCOPE)
        register_code[accu_wide_cadence_pack_value - start] = accu_wide_cadence_duration[0];

    data_cache_hit_writeback(register_code, bytes);
    inst_cache_hit_invalidate(register_code, bytes);

    data_cache_hit_writeback_invalidate(refill_demand, REFILL_BYTES);
    data_cache_hit_writeback_invalidate(refill_alias, REFILL_BYTES);
    data_cache_hit_writeback_invalidate(refill_log, REFILL_BYTES);
    volatile uint32_t *const demand = UncachedAddr(refill_demand);
    volatile uint32_t *const alias = UncachedAddr(refill_alias);
    volatile uint32_t *const log = UncachedAddr(refill_log);
    for (unsigned i = 0; i < REFILL_WORDS; ++i) {
        demand[i] = demand_word(i);
        alias[i] = alias_word(i);
        log[i] = log_word(i);
    }

    const bool miss = arm == REFILL_CLEAN || arm == STORE_CLEAN || refill_dirty(arm);
    refill_work.refill.sample.prime = (uintptr_t)(miss ? refill_alias : refill_demand);
    refill_work.refill.sample.dirty_xor = refill_dirty(arm) ? REFILL_DIRTY_XOR : 0;
    dma_barrier();
    return true;
}

static void refill_check(struct refill_trial *out, struct trial *r)
{
    const struct refill_sample *const t = &out->sample;
    const struct register_sample *const s = &t->base;
    const bool fast = out->period == WIDE_REFILL_FAST_PERIOD;
    const unsigned reads = fast ? s->reads : refill_accesses(out->period);
    const unsigned words = WIDE_REFILL_STRIDE / sizeof(uint32_t);
    if (!(s->cause & 0x400) || !(t->post_cause & 0x400) || s->end - s->release.lo < REG_WINDOW ||
        s->irq.hi - s->irq.lo > REG_WINDOW ||
        (fast ? !reads || reads > WIDE_REFILL_TRACE_TAPS :
                s->reads != reads || (out->period && s->max_gate_delay >= out->period)))
        r->failed |= BAD_SAMPLER;

    if (reads > WIDE_REFILL_TRACE_TAPS)
        return;

    const uint32_t *const prime = (const uint32_t *)(uintptr_t)t->prime;
    out->tag_errors += (t->pre_tag_first & 0xffffffc0u) != refill_expected_tag(prime);
    out->tag_errors += (t->pre_tag_last & 0xffffffc0u) != refill_expected_tag(prime + REFILL_WORDS - words);
    uint32_t tag_lo, tag_hi;
    __asm__ volatile("mfc0 %0,$28; mfc0 %1,$29" : "=r"(tag_lo), "=r"(tag_hi));
    for (unsigned i = 0; i < WIDE_REFILL_LINES; ++i) {
        const unsigned w = i * words;
        const uint32_t *const expected = i < reads && out->arm != REFILL_REGISTER ? refill_demand : prime;
        const uint32_t value = refill_tag(refill_demand + w);

        if (!i)
            out->post_tag_first = value;
        if (i + 1 == (reads ? reads : WIDE_REFILL_LINES))
            out->post_tag_last = value;
        out->tag_errors += (value & 0xffffffc0u) != refill_expected_tag(expected + w);
    }
    __asm__ volatile("mtc0 %0,$28; mtc0 %1,$29; nop; nop; nop" :: "r"(tag_lo), "r"(tag_hi) : "memory");

    uint32_t expected_sum = 0, first = 0, last = 0;
    for (unsigned i = 0; i < reads && out->arm < STORE_HIT; ++i) {
        last = out->arm == REFILL_REGISTER ? (uintptr_t)(refill_demand + i * words) : demand_word(i * words);
        if (!i)
            first = last;
        expected_sum += last;
    }
    if (s->values_or != expected_sum || s->first_value != first || s->last_value != last)
        r->failed |= BAD_REFILL_DATA;

    volatile const uint32_t *const demand = UncachedAddr(refill_demand);
    volatile const uint32_t *const alias = UncachedAddr(refill_alias);
    volatile const uint32_t *const log = UncachedAddr(refill_log);
    dma_barrier();
    for (unsigned i = 0; i < REFILL_WORDS; ++i) {
        const bool touched = i % words == 0 && i / words < reads;
        const uint32_t expected = alias_word(i) ^ (touched && refill_dirty(out->arm) ? REFILL_DIRTY_XOR : 0);
        out->backing_errors += demand[i] != demand_word(i);
        const uint32_t saved = alias[i];
        out->backing_errors += saved != expected;
        out->backing_errors += log[i] != log_word(i);
        out->valid_writes += saved != alias_word(i);
    }

    data_cache_hit_writeback(refill_log, REFILL_BYTES);
    for (unsigned i = 0; i < REFILL_WORDS; ++i) {
        const bool logged = out->arm == REFILL_LOG && i % words == 0 && i / words < reads;
        const uint32_t expected = logged ? demand_word(i) : log_word(i);
        const uint32_t saved = log[i];
        out->backing_errors += saved != expected;
        out->valid_writes += saved != log_word(i);
    }
    if (out->tag_errors || out->backing_errors)
        r->failed |= BAD_REFILL_DATA;
}

static void check_allocated_words(const struct refill_trial *out, struct allocate_witness *w,
                                  struct trial *r)
{
    const unsigned words = WIDE_REFILL_STRIDE / sizeof(uint32_t);
    const unsigned stores = out->sample.base.reads;
    if (!stores || stores > WIDE_REFILL_TRACE_TAPS)
        return;
    const unsigned last = (stores - 1) * words;
    volatile const uint32_t *const ram = UncachedAddr(refill_demand);

    volatile const uint32_t *const cached = refill_demand;

    w->backing_first = ram[0];
    w->backing_last = ram[last];
    for (unsigned i = 0; i < stores * words; ++i) {
        const uint32_t value = cached[i];
        if (i == 0)
            w->cached_first = value;
        if (i == last)
            w->cached_last = value;
        w->cached_errors += value != (i % words ? demand_word(i) : 0);
    }

    data_cache_hit_writeback(refill_demand, REFILL_BYTES);
    dma_barrier();
    for (unsigned i = 0; i < REFILL_WORDS; ++i) {
        const bool stored = i % words == 0 && i / words < stores;
        const uint32_t value = ram[i];
        if (i == 0)
            w->settled_first = value;
        if (i == last)
            w->settled_last = value;
        w->demand_writes += value != demand_word(i);
        w->cached_errors += value != (stored ? 0 : demand_word(i));
    }

    if (w->cached_errors || w->demand_writes != stores)
        r->failed |= BAD_REFILL_DATA;
}

static bool run_refill_trial(struct refill_trial *out, struct trial *r, uint32_t terminal_pc, unsigned scope)
{
    volatile uint32_t *const ram = (void *)(uintptr_t)(0xa0000000u | r->source);
    stage(r, ram);
    r->initial_dpc = dpc[DPC_STATUS];
    r->initial_current = dpc[DPC_CURRENT];
    r->initial_mi = *mi_interrupt;
    r->initial_dram = sp[SP_DRAM];
    if (!refill_prepare(out->arm, scope)) {
        r->failed |= BAD_PHASE;
        return false;
    }

    const unsigned period = out->period ? out->period : REG_WINDOW + 1;
    ((register_sampler)register_code)(&out->sample.base, refill_demand, period, r->due);
    const struct register_sample *const s = &out->sample.base;
    r->beam_previous = s->beam_previous;
    r->beam_line = s->beam_line;
    r->beam = s->beam;
    r->release_line = s->release_line;
    r->release = s->release;
    if ((r->beam_line & 0x3fe) != HALF_LINE) {
        r->failed |= BAD_PHASE;
        return false;
    }

    if (!finish(r, ram)) {
        r->failed |= BAD_END;
        *sp_status = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_INTR;
        dma_barrier();
        return false;
    }
    grade(r, terminal_pc);
    refill_check(out, r);
    if (out->arm >= STORE_HIT)
        check_allocated_words(out, &refill_work.store, r);

    data_cache_hit_writeback_invalidate(refill_alias, REFILL_BYTES);
    data_cache_hit_writeback_invalidate(refill_log, REFILL_BYTES);
    data_cache_hit_writeback_invalidate(refill_demand, REFILL_BYTES);
    return true;
}

static void wide_imem_refill_observer(struct accu_result *result, unsigned scope)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_sp_video(result))
        return;
    const bool with_stores = scope >= ACCU_WIDE_ALLOCATE_SCOPE;

    const bool trace = scope >= ACCU_WIDE_CADENCE_SCOPE;
    struct refill_report *const report = trace ? &cadence_packet : &refill_packet;
    const unsigned modes = with_stores ? STORE_DIRTY : REFILL_LOG;
    const unsigned arms = 1 + (trace ? 3 : 2) * modes;
    const unsigned trials = VISITS * 2 * arms;
    const unsigned stride = trace ? sizeof(struct cadence_trial) :
                            with_stores ? sizeof(struct allocate_trial) : sizeof(struct refill_trial);
    const size_t size = sizeof *report + trials * stride;
    memset(report, 0, size);

    const uint32_t magic[] = {REFILL_MAGIC, ALLOCATE_MAGIC, CADENCE_MAGIC, CLOSE_MAGIC};
    report->magic = magic[(scope - ACCU_WIDE_REFILL_SCOPE) / 4];
    report->stride = stride;
    report->trials = trials;
    report->local = WIDE_IMEM_LOCAL;
    report->length = WIDE_IMEM_LENGTH;
    report->data_page = PhysicalAddr(source_page);
    report->terminal_pc = (accu_wide_imem_halted - accu_wide_imem_begin + 1) * 4;
    report->halfline = HALF_LINE;
    report->code = (uintptr_t)register_code;
    report->window = REG_WINDOW;
    report->demand = PhysicalAddr(refill_demand);
    report->alias = PhysicalAddr(refill_alias);
    report->log = PhysicalAddr(refill_log);

    disable_interrupts();
    saved_mask = *mi_mask;
    accu_on_cleanup(restore_mask);
    *mi_mask = 0x556;
    dma_barrier();
    if (ai[1] || (ai[3] & 0xc0000000) || ((*pi | *si) & 3) || (dpc[DPC_STATUS] & DPC_BUSY) ||
        (*mi_interrupt & (MI_DP | 1)) || !configure_video()) {
        report->failed = BAD_SETUP;
    } else {
        for (unsigned i = 0; i < trials; ++i) {
            const unsigned visit = i / (2 * arms), index = i % (2 * arms);
            const unsigned arm = (visit & 1) ? 2 * arms - 1 - index : index;
            const unsigned kind = arm % arms;
            struct refill_trial *const out = &refill_work.refill;
            memset(&cadence_work, 0, sizeof cadence_work);
            struct trial *const r = &register_temp;
            memset(r, 0, offsetof(struct trial, samples));
            out->arm = kind ? 1 + (kind - 1) % modes : REFILL_QUIET;
            const unsigned periods[] = {64, 96, WIDE_REFILL_FAST_PERIOD};
            out->period = kind ? periods[(kind - 1) / modes] : 0;
            r->visit = visit;
            r->phase = arm / arms;
            r->source = report->data_page + phases[r->phase];
            r->due = visit < 2 ? 512 : 896;
            const bool complete = run_refill_trial(out, r, report->terminal_pc, scope);
            memcpy(out->context, r, sizeof out->context);
            memcpy(report->runs + i * stride, &cadence_work, stride);
            ++report->completed;
            report->failed |= r->failed;
            if (!complete)
                break;
        }
    }
    enable_interrupts();

    data_cache_hit_writeback(report, size);
    accu_probe_capture(ACCU_RDP_DMA_START, report, size);
    accu_exact(result, report->failed, 0);
}

/* Keep the original WIS1 visits first, then sample the cursor on
   independent forward and reverse sweeps. */
static const uint16_t single_cursor_delays[] = {
    224, 248, 280, 296, 304, 320, 332, 344, 464, 488, 512, 560, 624,
};

enum {
    SINGLE_MAGIC = 0x57495332, /* WIS2 */
    CROSSOVER_MAGIC = 0x57495831, /* WIX1 */
    PREDECESSOR_MAGIC = 0x57495832, /* WIX2 */
    DENSE_MAGIC = 0x57495333, /* WIS3 */
    SOURCE_PHASE_MAGIC = 0x57495334, /* WIS4 */
    SOURCE_PHASE = 0x370,
    SOURCE_PHASE_FIRST = 282,
    SINGLE_LOAD = 0, SINGLE_DMA_OFF, SINGLE_REGISTER, SINGLE_CURSOR, SINGLE_CURSOR_OFF,
    DENSE_PHASES = WIDE_DENSE_LAST - WIDE_DENSE_FIRST + 1, DENSE_OPERATIONS = 4,
    SINGLE_OPERATIONS = SINGLE_CURSOR,
    SINGLE_PHASES = 13, SINGLE_START = 288, SINGLE_STEP = 2, SINGLE_DUE = 512,
    SINGLE_PLACEMENTS = 2, SINGLE_VISITS = 2,
    SINGLE_ARMS = 2 * SINGLE_OPERATIONS * SINGLE_PHASES + 2,
    SINGLE_CURSOR_ARMS = sizeof single_cursor_delays / sizeof *single_cursor_delays,
    DENSE_ARMS = DENSE_PHASES * DENSE_OPERATIONS,
    DENSE_TRIALS = SINGLE_VISITS * SINGLE_PLACEMENTS * DENSE_ARMS,
    SINGLE_ORIGINAL_TRIALS = SINGLE_VISITS * SINGLE_PLACEMENTS * SINGLE_ARMS,
    SINGLE_TRIALS = SINGLE_ORIGINAL_TRIALS + SINGLE_VISITS * SINGLE_PLACEMENTS * SINGLE_CURSOR_ARMS,
    SINGLE_VICTIM_OFFSET = 0x0a40, SINGLE_ALIAS = 0x6000,
    SINGLE_DONOR_LINE = (ACCU_SCRATCH_BASE & 0x1fffffff) + ACCU_PROBE_PACKET_OFFSET + AREA_OFFSET + SINGLE_VICTIM_OFFSET,
    SINGLE_LOCAL_DEMAND = SINGLE_DONOR_LINE + SINGLE_ALIAS,
    SINGLE_ALT_VICTIM = 0x570a40, SINGLE_ALT_DEMAND = 0x676a40, CROSSOVER_ALT_DEMAND = 0x476a40,
    SINGLE_BYTES = WIDE_SINGLE_LINES * WIDE_REFILL_STRIDE,
    SINGLE_WORDS = SINGLE_BYTES / sizeof(uint32_t),
};

/* Each demand row shares the original index and low page offset. */
static const struct { uint32_t target, victim; } crossover_pairs[] = {
    {SINGLE_LOCAL_DEMAND, SINGLE_DONOR_LINE},
    {SINGLE_ALT_DEMAND, SINGLE_ALT_VICTIM},
    {SINGLE_LOCAL_DEMAND, SINGLE_ALT_VICTIM},
    {SINGLE_ALT_DEMAND, SINGLE_DONOR_LINE},
    {SINGLE_DONOR_LINE, SINGLE_LOCAL_DEMAND},
    {SINGLE_ALT_VICTIM, SINGLE_ALT_DEMAND},
    {CROSSOVER_ALT_DEMAND, SINGLE_DONOR_LINE},
    {CROSSOVER_ALT_DEMAND, SINGLE_ALT_VICTIM},
};
enum {
    CROSSOVER_PAIRS = sizeof crossover_pairs / sizeof *crossover_pairs,
    CROSSOVER_PHASES = 3, CROSSOVER_PHASE_STEP = (SINGLE_PHASES - 1) / (CROSSOVER_PHASES - 1),
    CROSSOVER_ARMS = 2 * CROSSOVER_PAIRS * CROSSOVER_PHASES,
    CROSSOVER_TRIALS = SINGLE_VISITS * CROSSOVER_ARMS,
};

enum {
    PREDECESSOR_DISJOINT = 0x226b40,
    PREDECESSOR_OFFSET = 0x100,
    PREDECESSOR_LOW = 0x1a6a40,
    PREDECESSOR_MIDDLE = 0x1e6a40,
    PREDECESSOR_BELOW = 0x3fea40,
    PREDECESSOR_ABOVE = 0x400a40,
};
static const uint32_t predecessor_targets[] = {
    PREDECESSOR_LOW, PREDECESSOR_MIDDLE, SINGLE_LOCAL_DEMAND, PREDECESSOR_BELOW,
    PREDECESSOR_ABOVE, CROSSOVER_ALT_DEMAND, SINGLE_ALT_DEMAND,
};
static const uint32_t predecessor_word = 0xb6a5c732;
enum {
    PREDECESSOR_TARGETS = sizeof predecessor_targets / sizeof *predecessor_targets,
    PREDECESSOR_ARMS = 4 * PREDECESSOR_TARGETS * CROSSOVER_PHASES,
    PREDECESSOR_TRIALS = SINGLE_VISITS * PREDECESSOR_ARMS,
};
_Static_assert((int)PREDECESSOR_TRIALS <= (int)SINGLE_TRIALS &&
               ((PREDECESSOR_LOW | PREDECESSOR_MIDDLE | PREDECESSOR_BELOW |
                 PREDECESSOR_ABOVE) & 0x1fff) == SINGLE_VICTIM_OFFSET &&
               (PREDECESSOR_DISJOINT & 0x7ff) == ((SINGLE_LOCAL_DEMAND + PREDECESSOR_OFFSET) & 0x7ff),
               "WIX2 keeps the demand index and predecessor page offset fixed");

struct single_sample {
    struct refill_sample read;
    uint32_t pre_cause, pre_count, post_cause, post_count;
};

struct single_trial {
    uint32_t placement, operation, dirty, target, victim, delay;
    uint32_t context[TRIAL_WORDS];
    struct single_sample sample;
    uint32_t mem_before, rd_before, wr_before, tag_after, neighbor_tag;
    uint32_t result, victim_word, copied_word, guard_errors;
};

struct single_report {
    uint32_t magic, stride, trials, completed, failed, local, length, source, terminal_pc;
    uint32_t halfline, code, demand_pc, vi_ctrl, vi_h_start, vi_v_start, vi_width;
    struct single_trial runs[DENSE_TRIALS];
};

#define single_work (*(struct single_trial *)(ACCU_SCRATCH(probe_packet) + REFILL_SAMPLE_OFFSET))

/* The source and measurements precede the packet in shared scratch. */
static struct single_report *const single_report_address =
    (void *)(accu_scratch + ACCU_probe_packet_OFFSET + CADENCE_PACKET_OFFSET);

_Static_assert(SOURCE_PHASE % 8 == 0 && SOURCE_PHASE + WIDE_IMEM_LENGTH + 4 < REG_CODE_OFFSET - AREA_OFFSET &&
               SOURCE_PHASE_FIRST + DENSE_PHASES - 1 <= WIDE_DENSE_LAST &&
               sizeof(struct single_sample) == 128 && offsetof(struct single_sample, pre_cause) == 112 &&
               sizeof(struct single_trial) == 348 && DENSE_TRIALS >= SINGLE_TRIALS &&
               CADENCE_PACKET_OFFSET + sizeof(struct single_report) <= ACCU_probe_packet_BYTES &&
               REFILL_SAMPLE_OFFSET + sizeof single_work <= REFILL_DATA_OFFSET &&
               AREA_OFFSET + SINGLE_VICTIM_OFFSET + SINGLE_ALIAS >= REFILL_SAMPLE_OFFSET + sizeof single_work &&
               AREA_OFFSET + SINGLE_VICTIM_OFFSET + SINGLE_ALIAS + SINGLE_BYTES <= CADENCE_PACKET_OFFSET &&
               (SINGLE_ALT_VICTIM & 0x1fff) == SINGLE_VICTIM_OFFSET &&
               (SINGLE_ALT_DEMAND & 0x1fff) == SINGLE_VICTIM_OFFSET,
               "Single demand sample ABI and arena bounds");

extern const uint32_t accu_wide_single[], accu_wide_single_access[], accu_wide_single_end[];
extern const uint32_t accu_wide_single_cursor[];
extern const uint32_t accu_wide_predecessor[], accu_wide_predecessor_access[], accu_wide_predecessor_end[];
extern const uint32_t accu_wide_dense[], accu_wide_dense_access[], accu_wide_dense_end[];

static void single_cache_tags(struct single_trial *out, const uint32_t *target)
{
    uint32_t tag_lo, tag_hi;
    __asm__ volatile("mfc0 %0,$28; mfc0 %1,$29" : "=r"(tag_lo), "=r"(tag_hi));
    out->tag_after = refill_tag(target);
    out->neighbor_tag = refill_tag(target + WIDE_REFILL_STRIDE / sizeof(uint32_t));
    __asm__ volatile("mtc0 %0,$28; mtc0 %1,$29; nop; nop; nop" :: "r"(tag_lo), "r"(tag_hi) : "memory");
}

static bool single_off(unsigned operation)
{
    return operation == SINGLE_DMA_OFF || operation == SINGLE_CURSOR_OFF;
}

static unsigned single_donor_word(uint32_t source)
{
    return (SINGLE_VICTIM_OFFSET - (source & 0x7ffu)) / sizeof(uint32_t);
}

static uint32_t predecessor_address(const struct single_trial *out)
{
    return out->placement & 1 ? out->target + PREDECESSOR_OFFSET : PREDECESSOR_DISJOINT;
}

static void single_prepare(struct single_trial *out, struct trial *r, bool dense, unsigned scope)
{
    uint32_t *const target = (void *)(uintptr_t)(0x80000000 | out->target);
    uint32_t *const victim = (void *)(uintptr_t)(0x80000000 | out->victim);
    volatile uint32_t *const source = (void *)(uintptr_t)(0xa0000000 | r->source);
    data_cache_hit_writeback_invalidate(target, SINGLE_BYTES);
    data_cache_hit_writeback_invalidate(victim, SINGLE_BYTES);
    stage(r, source);
    if (single_off(out->operation))
        imem[accu_wide_imem_offer - accu_wide_imem_begin] = 0;

    volatile uint32_t *const target_ram = UncachedAddr(target);
    volatile uint32_t *const victim_ram = UncachedAddr(victim);
    const unsigned separated_seed = single_donor_word(phases[0]);
    for (unsigned i = 0; i < SINGLE_WORDS; ++i) {
        target_ram[i] = demand_word(i);
        if (out->placement || scope == ACCU_WIDE_CROSSOVER_SCOPE || scope == ACCU_WIDE_PREDECESSOR_SCOPE)
            victim_ram[i] = tag(separated_seed + i);
    }
    const bool predecessor = scope == ACCU_WIDE_PREDECESSOR_SCOPE;

    const uint32_t *const code = predecessor ? accu_wide_predecessor : accu_wide_single;
    const uint32_t *const end = predecessor ? accu_wide_predecessor_end : accu_wide_single_end;
    if (predecessor) {
        *(volatile uint32_t *)(0xa0000000u | (out->target + PREDECESSOR_OFFSET)) = predecessor_word;
        *(volatile uint32_t *)(0xa0000000u | PREDECESSOR_DISJOINT) = predecessor_word;
        out->sample.read.base.max_gate_delay = 0xa0000000u | predecessor_address(out);
    }
    uint32_t *const slot = &register_code[accu_wide_single_access - accu_wide_single];
    if (dense) {
        const size_t bytes = (accu_wide_dense_end - accu_wide_dense) * sizeof(uint32_t);
        accu_install_code(register_code, accu_wide_dense, bytes);

        if (out->operation == SINGLE_CURSOR || out->operation == SINGLE_CURSOR_OFF)
            accu_install_code(slot, accu_wide_single_cursor, sizeof *slot);
    } else {
        const size_t bytes = (end - code) * sizeof(uint32_t);
        memcpy(register_code, code, bytes);
        if (out->operation == SINGLE_REGISTER)
            *slot = accu_wide_refill_register[0];
        else if (out->operation == SINGLE_CURSOR)
            *slot = accu_wide_single_cursor[0];

        data_cache_hit_writeback(register_code, bytes);
        inst_cache_hit_invalidate(register_code, bytes);
    }

    out->sample.read.prime = (uintptr_t)victim;
    out->sample.read.dirty_xor = out->dirty ? REFILL_DIRTY_XOR : 0;
    out->mem_before = sp[SP_MEM];
    out->rd_before = sp[SP_RD_LEN];
    out->wr_before = sp[SP_WR_LEN];
    r->initial_dpc = dpc[DPC_STATUS];
    r->initial_current = dpc[DPC_CURRENT];
    r->initial_mi = *mi_interrupt;
    r->initial_dram = sp[SP_DRAM];
    dma_barrier();
}

/* Check the single observer's evidence against the prepared instruction image.
 * The preceding address matters when a fetch straddles the region being changed. */
static void single_check(struct single_trial *out, struct trial *r, uint32_t terminal_pc, bool dense)
{
    const bool off = single_off(out->operation);
    const bool load = out->operation == SINGLE_LOAD || out->operation == SINGLE_DMA_OFF;
    const uint32_t *const target = (void *)(uintptr_t)(0x80000000 | out->target);
    uint32_t *const victim = (void *)(uintptr_t)(0x80000000 | out->victim);
    volatile const uint32_t *const source = (void *)(uintptr_t)(0xa0000000 | r->source);
    const volatile uint32_t *const target_ram = UncachedAddr(target);
    const volatile uint32_t *const victim_ram = UncachedAddr(victim);

    const unsigned offset = single_donor_word(r->source);
    const unsigned seed = out->victim == SINGLE_DONOR_LINE ? offset : single_donor_word(phases[0]);
    const uint32_t change = out->dirty && load ? REFILL_DIRTY_XOR : 0;
    const struct register_sample *const s = &out->sample.read.base;
    const unsigned line_words = WIDE_REFILL_STRIDE / sizeof(uint32_t);

    grade_wide_state(r);
    /* Address programming alone leaves the public cursor at the
       previous accepted descriptor in the DMA-off visit. */
    const uint32_t wanted_mem = off ? out->mem_before : 0x1000;
    const uint32_t wanted_dram = off ? r->initial_dram : r->source + WIDE_IMEM_LENGTH;
    if (r->late.mem != wanted_mem || r->late.dram != wanted_dram ||
        r->late.rd_len != (off ? out->rd_before : 0xff8) ||
        r->late.wr_len != (off ? out->wr_before : 0xff8) ||
        ((r->late.before | r->late.after) & (BUSY | FULL | 3)) ||
        (r->final_sp & (BUSY | FULL | 3)) != 1 || r->final_pc != terminal_pc ||
        !r->work || r->work == UINT32_MAX || (off && r->work != 1))
        r->failed |= BAD_END;

    const int32_t opening_slip = (int32_t)(s->last_open - s->release.lo - out->delay);
    if (opening_slip < (dense ? -16 : 0) || opening_slip > 32)
        r->failed |= BAD_PHASE;
    if (!(s->cause & 0x400) || s->reads != 1 || s->last_close - s->last_open > REG_WINDOW ||
        s->irq.hi - s->irq.lo > REG_WINDOW)
        r->failed |= BAD_PROGRESS;

    out->result = s->values_or ^ WIDE_SINGLE_COOKIE;
    if ((load && out->result != demand_word(0)) ||
        (out->operation == SINGLE_REGISTER && out->result != (uintptr_t)target) ||
        (out->operation == SINGLE_CURSOR && (out->result < r->source || out->result > wanted_dram || out->result & 7)) ||
        (out->operation == SINGLE_CURSOR_OFF && out->result != r->initial_dram))
        r->failed |= BAD_DATA;

    single_cache_tags(out, target);
    out->guard_errors += (out->sample.read.pre_tag_first & 0xffffffc0u) != refill_expected_tag(victim);
    out->guard_errors += (out->sample.read.pre_tag_last & 0xffffffc0u) != refill_expected_tag(victim + line_words);
    out->guard_errors += (out->tag_after & 0xffffffc0u) != refill_expected_tag(load ? target : victim);
    out->guard_errors += (out->neighbor_tag & 0xffffffc0u) != refill_expected_tag(victim + line_words);
    dma_barrier();
    out->victim_word = victim_ram[0];
    out->copied_word = imem[BEGIN / 4 + offset];
    for (unsigned i = 0; i < SINGLE_WORDS; ++i) {
        out->guard_errors += target_ram[i] != demand_word(i);
        out->guard_errors += victim_ram[i] != (tag(seed + i) ^ (i == 0 ? change : 0));
    }
    /* Only the first word of the overlapping line may race the copy. */
    const unsigned donor = out->victim == SINGLE_DONOR_LINE ? offset : WORDS;
    const unsigned demand = out->target == SINGLE_DONOR_LINE ? offset : WORDS;
    check_wide_image(r, source, off, donor, change, demand, demand < WORDS ? SINGLE_WORDS : 0);

    if (r->imem_errors || r->source_errors || r->resident_errors || out->guard_errors)
        r->failed |= BAD_DATA;
    data_cache_hit_writeback_invalidate(victim, SINGLE_BYTES);
}

static bool run_single_trial(struct single_trial *out, struct trial *r, uint32_t terminal_pc, bool dense, unsigned scope)
{
    single_prepare(out, r, dense, scope);
    const uint32_t *const target = (void *)(uintptr_t)(0x80000000 | out->target);
    ((register_sampler)register_code)(&out->sample.read.base, target, out->delay, r->due);
    const struct register_sample *const s = &out->sample.read.base;
    r->beam_previous = s->beam_previous;
    r->beam_line = s->beam_line;
    r->beam = s->beam;
    r->release_line = s->release_line;
    r->release = s->release;

    if ((r->beam_line & 0x3fe) != HALF_LINE) {
        r->failed |= BAD_PHASE;
        return false;
    }
    if (!finish_devices(r)) {
        r->failed |= BAD_END;
        *sp_status = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_INTR;
        dma_barrier();
        return false;
    }
    single_check(out, r, terminal_pc, dense);

    if (scope == ACCU_WIDE_PREDECESSOR_SCOPE) {
        /* The WIX2 sampler uses three otherwise unused slots for the
           predecessor opening, close, and data with the normal cookie. */
        const uint32_t since_release = s->busy.lo - s->release.lo;
        const uint32_t lead = out->delay - WIDE_PREDECESSOR_LEAD;
        if (since_release < lead || since_release > lead + 32 ||
            s->first_open - s->busy.lo > REG_WINDOW ||
            s->last_open - s->first_open > WIDE_PREDECESSOR_LEAD + 32)
            r->failed |= BAD_PHASE;
        if ((s->max_gate_delay ^ WIDE_SINGLE_COOKIE) != predecessor_word)
            r->failed |= BAD_DATA;
    }
    return true;
}

static void dry_single_arm(struct single_trial *out, struct trial *r, unsigned index, bool predecessor)
{
    const unsigned arms = predecessor ? PREDECESSOR_ARMS : CROSSOVER_ARMS;
    const unsigned visit = index / arms, step = index % arms;
    const unsigned arm = visit ? arms - 1 - step : step;
    const unsigned pair = arm / (2 * CROSSOVER_PHASES);
    r->visit = visit;
    r->phase = (arm / 2 % CROSSOVER_PHASES) * CROSSOVER_PHASE_STEP;
    out->placement = pair;
    out->operation = SINGLE_DMA_OFF;
    out->dirty = arm & 1;
    out->victim = predecessor ? SINGLE_ALT_VICTIM : crossover_pairs[pair].victim;
    out->target = predecessor ? predecessor_targets[pair / 2] : crossover_pairs[pair].target;
    out->delay = SINGLE_START + r->phase * SINGLE_STEP;
}

static void wide_imem_single_observer(struct accu_result *result, unsigned scope)
{
    const bool crossover = scope == ACCU_WIDE_CROSSOVER_SCOPE;
    const bool predecessor = scope == ACCU_WIDE_PREDECESSOR_SCOPE;
    const bool dense = scope == ACCU_WIDE_DENSE_SCOPE || scope == ACCU_WIDE_SOURCE_PHASE_SCOPE;
    const bool relocated = scope == ACCU_WIDE_SOURCE_PHASE_SCOPE;
    const unsigned dense_first = relocated ? SOURCE_PHASE_FIRST : WIDE_DENSE_FIRST;
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }

    if (!accu_expansion_workspace(SINGLE_ALT_VICTIM, SINGLE_BYTES) ||
        !accu_expansion_workspace(SINGLE_ALT_DEMAND, SINGLE_BYTES) ||
        ((crossover || predecessor) && !accu_expansion_workspace(CROSSOVER_ALT_DEMAND, SINGLE_BYTES)) ||
        (predecessor && (!accu_expansion_workspace(PREDECESSOR_BELOW, PREDECESSOR_OFFSET + 4) ||
                         !accu_expansion_workspace(PREDECESSOR_ABOVE, PREDECESSOR_OFFSET + 4)))) {
        accu_skip(result, ACCU_SKIP_EXPANSION);
        return;
    }
    if (!accu_probe_claim_sp_video(result))
        return;

    struct single_report *const report = single_report_address;
    const unsigned trials = crossover ? CROSSOVER_TRIALS : predecessor ? PREDECESSOR_TRIALS :
                            dense ? DENSE_TRIALS : SINGLE_TRIALS;
    const size_t bytes = offsetof(struct single_report, runs) + trials * sizeof(struct single_trial);
    memset(report, 0, bytes);
    report->magic = crossover ? CROSSOVER_MAGIC : predecessor ? PREDECESSOR_MAGIC :
                    relocated ? SOURCE_PHASE_MAGIC : dense ? DENSE_MAGIC : SINGLE_MAGIC;
    report->stride = sizeof(struct single_trial);
    report->trials = trials;
    report->local = WIDE_IMEM_LOCAL;
    report->length = WIDE_IMEM_LENGTH;

    const uint32_t data_page = PhysicalAddr(source_page);
    report->source = data_page + (relocated ? SOURCE_PHASE : phases[0]);
    report->terminal_pc = (accu_wide_imem_halted - accu_wide_imem_begin + 1) * 4;
    report->halfline = HALF_LINE;
    report->code = (uintptr_t)register_code;
    report->demand_pc = (uintptr_t)(register_code + (accu_wide_single_access - accu_wide_single));

    disable_interrupts();
    saved_mask = *mi_mask;
    accu_on_cleanup(restore_mask);
    *mi_mask = 0x556;
    dma_barrier();
    if (ai[1] || (ai[3] & 0xc0000000) || ((*pi | *si) & 3) || (dpc[DPC_STATUS] & DPC_BUSY) ||
        (*mi_interrupt & (MI_DP | 1)) || !configure_video() ||
        (accu_wide_single_end - accu_wide_single) * sizeof(uint32_t) > REG_TEMP_OFFSET - REG_CODE_OFFSET ||
        (predecessor && ((accu_wide_predecessor_end - accu_wide_predecessor) * sizeof(uint32_t) > REG_TEMP_OFFSET - REG_CODE_OFFSET ||
                         accu_wide_predecessor_access - accu_wide_predecessor != accu_wide_single_access - accu_wide_single)) ||
        (dense && ((accu_wide_dense_end - accu_wide_dense) * sizeof(uint32_t) > REG_TEMP_OFFSET - REG_CODE_OFFSET ||
                   accu_wide_dense_access - accu_wide_dense != accu_wide_single_access - accu_wide_single))) {
        report->failed = BAD_SETUP;
    } else {
        report->vi_ctrl = vi[0];
        report->vi_h_start = vi[9];
        report->vi_v_start = vi[10];
        report->vi_width = vi[2];

        for (unsigned i = 0; i < trials; ++i) {
            const bool sweep = !dense && i >= SINGLE_ORIGINAL_TRIALS;
            const unsigned arms = dense ? DENSE_ARMS : sweep ? SINGLE_CURSOR_ARMS : SINGLE_ARMS;
            const unsigned per_visit = SINGLE_PLACEMENTS * arms;
            const unsigned step = sweep ? i - SINGLE_ORIGINAL_TRIALS : i;
            const unsigned visit = step / per_visit, index = step % per_visit;
            const unsigned key = (visit & 1) ? per_visit - 1 - index : index;
            const unsigned placement = key / arms, arm = key % arms;
            const bool cursor = !dense && (sweep || arm >= SINGLE_ARMS - 2);
            const unsigned phase = dense ? arm / DENSE_OPERATIONS : sweep ? SINGLE_PHASES + arm :
                cursor ? (arm == SINGLE_ARMS - 2 ? 0 : SINGLE_PHASES - 1) : arm / (2 * SINGLE_OPERATIONS);
            struct single_trial *const out = &single_work;
            struct trial *const r = &register_temp;
            memset(out, 0, sizeof *out);
            memset(r, 0, offsetof(struct trial, samples));
            out->placement = placement;
            static const unsigned dense_operations[] = {SINGLE_LOAD, SINGLE_DMA_OFF, SINGLE_CURSOR, SINGLE_CURSOR_OFF};
            out->operation = dense ? dense_operations[arm % DENSE_OPERATIONS] : cursor ? SINGLE_CURSOR : arm % SINGLE_OPERATIONS;
            out->dirty = !dense && !cursor && arm / SINGLE_OPERATIONS % 2;
            out->victim = placement ? SINGLE_ALT_VICTIM : data_page + SINGLE_VICTIM_OFFSET;
            out->target = placement ? SINGLE_ALT_DEMAND : out->victim + SINGLE_ALIAS;
            out->delay = dense ? dense_first + phase : sweep ? single_cursor_delays[arm] : SINGLE_START + phase * SINGLE_STEP;
            r->visit = visit;
            r->phase = phase;
            if (crossover || predecessor)
                dry_single_arm(out, r, i, predecessor);
            r->source = report->source;
            r->due = SINGLE_DUE;
            const bool complete = run_single_trial(out, r, report->terminal_pc, dense, scope);
            memcpy(out->context, r, sizeof out->context);
            report->runs[i] = *out;
            ++report->completed;
            report->failed |= r->failed;
            if (!complete)
                break;
        }
    }
    enable_interrupts();

    data_cache_hit_writeback(report, bytes);
    accu_probe_capture(ACCU_RDP_DMA_START, report, bytes);
    accu_exact(result, report->failed, 0);
}

#include "rsp_wide_arbiter.inc"

#include "rsp_wide_row.inc"
