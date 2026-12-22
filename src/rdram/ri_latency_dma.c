#include "probe_capture.h"
#include "probe_devices.h"
#include "rdp/rdp_test.h"
#include "refresh.h"
#include "ri_latency_dma_layout.h"
#include "scratch_code.h"
#include "sp/sp_parcel_refill_layout.h"
#include "test_policy.h"

#include <rdk.h>
#include <stddef.h>

enum {
    ID = 2406, MAGIC = 0x524c4431, /* RLD1 */
    SOURCE = 0x522840, DEMAND = 0x422800, VICTIM = 0x424800, COMMAND = 0x500000,
    MAX_BYTES = 136, GUARD = 0x697bc355, SENTINEL = 0xc18bae2d, CPU_WORD = 0x4fca8321,
    LATENCY_MASK = 15, REDUCED_LATENCY = 7, RI_ENABLE = 0x20000, RI_BANK = 0x10000,
    MI_SP = 1, DP_ACTIVE = 0x752,
    BAD_SETUP = 1, BAD_EDGE = 2, BAD_TIMEOUT = 4, BAD_READBACK = 8, BAD_SP = 16,
    BAD_DATA = 32, BAD_TAG = 64, BAD_PHASE = 128,
    BAD_WITNESS = 256,
};
enum { ORIGINAL, SAME, REDUCED, SETTINGS };
enum { RESIDENT, CLEAN, TAGS };

static const uint16_t phases[] = {64, 88, 96, 112, 144};
static const uint16_t continuation_phases[] = {84, 88, 92, 96, 100, 104, 108, 110, 112, 114, 116, 118, 120};
static const uint16_t lengths[] = {0, 64, 72, 128, MAX_BYTES};
enum {
    PHASES = sizeof phases / sizeof *phases, LENGTHS = sizeof lengths / sizeof *lengths,
    CONTINUATION_PHASES = sizeof continuation_phases / sizeof *continuation_phases,
    CONTINUATION_LENGTHS = LENGTHS - 1, CONTINUATION = 1,
    MAX_ROWS = 2 * SETTINGS * CONTINUATION_LENGTHS * CONTINUATION_PHASES * TAGS,
};
struct sweep {
    const uint16_t *phases;
    unsigned phase_count, length_count, crossover;
};
static const struct sweep original_sweep = {phases, PHASES, LENGTHS, 3};
static const struct sweep continuation = {continuation_phases, CONTINUATION_PHASES, CONTINUATION_LENGTHS, 8};

struct clocks {
    uint32_t address, seed, entry, write, requested, original;
    uint32_t source, tag_before, tag_after, tag_lo, tag_hi;
    uint32_t edge_lo, edge_hi, bank_lo, bank_hi, beam, prime;
    uint32_t apply_lo, offered, apply_hi, release_lo, release_hi;
    uint32_t load_lo, load_hi, value, negative_lo, negative_hi, positive_lo, positive_hi, cause;
    uint32_t restored, restore_hi;
};
struct work {
    struct clocks clock;
    uint64_t saved[9];
    exception_handler_t previous;
};
struct sp_state { uint32_t status, pc, mem, dram, rd, wr; };
struct row {
    uint32_t visit, setting, length, slots, tag, failed, sampler;
    uint32_t refresh_before, refresh_after, pending, ack, busy_polls, hash;
    struct sp_state before, after;
    struct clocks clock;
};
struct ri_state { uint32_t mode, config, select, refresh, latency; };
struct packet {
    uint32_t magic, version, expected, count, stride, failed, restored, mi_version;
    uint32_t code, write_pc, release_pc, demand_pc, restore_pc, offer_pc, break_pc;
    uint32_t source, demand, victim, dmem, vi_control, vi_h_start, vi_v_start;
    struct ri_state before, after;
    struct row preflight[2];
    struct row rows[];
};

#define REPORT (*(struct packet *)ACCU_SCRATCH(probe_packet))
#define LIVE (*(struct work *)ACCU_SCRATCH(cache_pressure_live))
#define CODE ACCU_SCRATCH(cache_pressure_code)
#define CPU_PC(symbol) ((uintptr_t)CODE + 4 * ((symbol) - accu_rld_code))
#define RSP_PC(symbol) (PCR_RSP_START + 4 * ((symbol) - accu_rld_rsp))

_Static_assert(offsetof(struct clocks, address) == RLD_ADDRESS && offsetof(struct clocks, seed) == RLD_SEED &&
               offsetof(struct clocks, entry) == RLD_ENTRY && offsetof(struct clocks, write) == RLD_WRITE &&
               offsetof(struct clocks, requested) == RLD_REQUESTED && offsetof(struct clocks, original) == RLD_ORIGINAL &&
               offsetof(struct clocks, source) == RLD_SOURCE &&
               offsetof(struct clocks, tag_before) == RLD_TAG && offsetof(struct clocks, edge_lo) == RLD_EDGE &&
               offsetof(struct clocks, apply_lo) == RLD_APPLY && offsetof(struct clocks, release_lo) == RLD_RELEASE &&
               offsetof(struct clocks, load_lo) == RLD_LOAD && offsetof(struct clocks, negative_lo) == RLD_IRQ &&
               offsetof(struct clocks, restored) == RLD_RESTORE && offsetof(struct work, saved) == RLD_SAVED,
               "RI latency sampler offsets");
_Static_assert(RLD_CODE_BYTES <= ACCU_cache_pressure_code_BYTES &&
               sizeof(LIVE) <= ACCU_cache_pressure_live_BYTES && sizeof(struct row) == 228 &&
               offsetof(struct packet, rows) + MAX_ROWS * sizeof(struct row) + 64 <= ACCU_probe_packet_BYTES &&
               MAX_ROWS >= 2 * SETTINGS * LENGTHS * PHASES * TAGS,
               "RI latency sampler and packet storage");
_Static_assert(SOURCE % 8 == 0 && (SOURCE & 0x7ff) + MAX_BYTES < 0x800 &&
               (DEMAND & 0x1fff) == (VICTIM & 0x1fff) && VICTIM < SOURCE &&
               PCR_LOCAL + MAX_BYTES + 4 < 4096 && SOURCE + MAX_BYTES < ACCU_EXPANSION_FIXTURE_END,
               "In-page DMA and distinct same-index clean victim");
ACCU_SCRATCH_BEFORE(cache_pressure_code, cache_pressure_live);
ACCU_SCRATCH_BEFORE(cache_pressure_live, probe_packet);

extern const uint32_t accu_rld_code[], accu_rld_code_end[], accu_rld_write[], accu_rld_restore[];
extern const uint32_t accu_rld_release[], accu_rld_sled_end[], accu_rld_load[];
extern const uint32_t accu_rld_rsp[], accu_rld_rsp_end[], accu_rld_rsp_offer[], accu_rld_rsp_break[], accu_rld_rsp_length[];

static volatile uint32_t *const ri = (void *)0xa4700000u;
static volatile uint32_t *const sp = (void *)0xa4040000u;
static volatile uint32_t *const pc = (void *)0xa4080000u;
static volatile uint32_t *const imem = (void *)0xa4001000u;
static volatile uint32_t *const dmem = (void *)0xa4000000u;
static volatile uint32_t *const vi = (void *)0xa4400000u;
static volatile uint32_t *const mi_mask = (void *)0xa430000cu;

static inline void *cached(uint32_t address)
{
    return (void *)(uintptr_t)(address | 0x80000000u);
}

static inline volatile uint32_t *ram(uint32_t address)
{
    return UncachedAddr(cached(address));
}

static struct ri_state ri_state(void)
{
    return (struct ri_state){ri[0], ri[1], ri[3], ri[4], ri[5]};
}

static struct sp_state sp_state(void)
{
    return (struct sp_state){sp[4], *pc, sp[0], sp[1], sp[2], sp[3]};
}

static uint32_t pattern(unsigned word)
{
    return 0xdf601bcdu ^ (word * UINT32_C(0x9e3779b9));
}

static uint32_t tag_word(unsigned address)
{
    return (address & ~0xfffu) >> 4 | 0xc0;
}

static bool parked(void)
{
    return dpc[0] == COMMAND && dpc[1] == COMMAND && dpc[2] == COMMAND && !(dpc[3] & DP_ACTIVE);
}

static void restore_ri(void)
{
    if (ri[5] != REPORT.before.latency) {
        ri[5] = REPORT.before.latency;
        dma_barrier();
    }
    REPORT.restored = ri[5];
}

static void fault(exception_t *exception)
{
    restore_ri();
    if (LIVE.previous)
        LIVE.previous(exception);
}

static void restore(void)
{
    /* Restore RI before the shared cleanup reads the SP or its backing state. */
    restore_ri();
    register_exception_handler(LIVE.previous);
    accu_probe_restore_rdp_sp_video();
}

static void capture(struct accu_result *result)
{
    REPORT.after = ri_state();
    if (REPORT.after.latency != REPORT.before.latency || REPORT.restored != REPORT.before.latency ||
        REPORT.after.mode != REPORT.before.mode || REPORT.after.config != REPORT.before.config ||
        REPORT.after.select != REPORT.before.select || ((REPORT.after.refresh ^ REPORT.before.refresh) & ~RI_BANK)) {
        REPORT.failed |= BAD_READBACK;
        accu_exact(result, REPORT.failed, 0);
    }

    accu_probe_capture(ID, &REPORT, offsetof(struct packet, rows) + REPORT.count * sizeof(struct row));
}

static void seed(void)
{
    const unsigned addresses[] = {DEMAND, VICTIM};
    for (unsigned i = 0; i < 2; ++i) {
        data_cache_hit_writeback_invalidate(cached(addresses[i] - 4), 32);
        volatile uint32_t *const p = ram(addresses[i]);
        p[-1] = p[4] = GUARD;
        for (unsigned w = 0; w < 4; ++w)
            p[w] = CPU_WORD ^ addresses[i] ^ w;
    }

    data_cache_hit_writeback_invalidate(cached(SOURCE - 4), MAX_BYTES + 8);
    volatile uint32_t *const p = ram(SOURCE);
    p[-1] = p[MAX_BYTES / 4] = GUARD;
    for (unsigned w = 0; w < MAX_BYTES / 4; ++w)
        p[w] = pattern(w);
    dma_barrier();
}

static bool prepare(unsigned length)
{
    if (ri[5] != REPORT.before.latency || accu_refresh_devices_busy() || !parked() ||
        (*mi_interrupt & (MI_SP | MI_DP)))
        return false;
    sp[4] = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_BROKE | SP_WSTATUS_CLEAR_INTR |
            SP_WSTATUS_CLEAR_SSTEP | SP_WSTATUS_SET_INTR_BREAK;
    *pc = PCR_RSP_START;
    sp[0] = PCR_LOCAL;
    sp[1] = SOURCE;
    imem[RSP_PC(accu_rld_rsp_length) / 4] = (*accu_rld_rsp_length & 0xffff0000u) | (length ? length - 1 : 7);
    imem[RSP_PC(accu_rld_rsp_offer) / 4] = length ? *accu_rld_rsp_offer : 0;
    dmem[(PCR_RSP_SAVED + 16) / 4] = SOURCE;
    dmem[PCR_RSP_POLL_COUNT / 4] = GUARD;

    volatile uint32_t *const local = dmem + PCR_LOCAL / 4;
    local[-1] = local[MAX_BYTES / 4] = GUARD;
    for (unsigned i = 0; i < MAX_BYTES / 4; ++i)
        local[i] = SENTINEL;
    dma_barrier();
    return true;
}

static bool check_data(struct row *r)
{
    const volatile uint32_t *const src = ram(SOURCE);
    const volatile uint32_t *const local = dmem + PCR_LOCAL / 4;
    bool good = src[-1] == GUARD && src[MAX_BYTES / 4] == GUARD &&
                local[-1] == GUARD && local[MAX_BYTES / 4] == GUARD;
    uint32_t hash = 2166136261u;
    for (unsigned w = 0; w < MAX_BYTES / 4; ++w) {
        const uint32_t word = local[w];
        good &= src[w] == pattern(w) && word == (w < r->length / 4 ? pattern(w) : SENTINEL);
        hash = (hash ^ word) * 16777619u;
    }

    const unsigned addresses[] = {DEMAND, VICTIM};
    for (unsigned i = 0; i < 2; ++i) {
        const volatile uint32_t *const p = ram(addresses[i]);
        good &= p[-1] == GUARD && p[4] == GUARD;
        for (unsigned w = 0; w < 4; ++w)
            good &= p[w] == (CPU_WORD ^ addresses[i] ^ w);
    }
    r->hash = hash;
    return good;
}

static void visit(struct row *r)
{
    if (!prepare(r->length)) {
        r->failed = BAD_SETUP;
        return;
    }
    const uint32_t original = REPORT.before.latency;
    const unsigned seed_addr = r->tag == CLEAN ? VICTIM : DEMAND;
    const uint32_t selected = r->setting == REDUCED ? (original & ~LATENCY_MASK) | REDUCED_LATENCY : original;
    LIVE.clock = (struct clocks){
        .address = (uintptr_t)cached(DEMAND), .seed = (uintptr_t)cached(seed_addr),
        .entry = CPU_PC(accu_rld_sled_end) - r->slots * 4, .source = (uintptr_t)ram(SOURCE),
        .write = r->setting != ORIGINAL, .requested = selected, .original = original,
    };
    r->before = sp_state();
    r->refresh_before = ri[4];
    typedef unsigned (*sampler)(struct clocks *, void *);
    r->sampler = ((sampler)(uintptr_t)CODE)(&LIVE.clock, CODE);
    r->clock = LIVE.clock;

    const struct clocks *const c = &r->clock;
    r->pending = *mi_interrupt;
    r->after = sp_state();
    r->busy_polls = dmem[PCR_RSP_POLL_COUNT / 4];
    r->refresh_after = ri[4];
    *sp_status = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_BROKE | SP_WSTATUS_CLEAR_INTR;
    dma_barrier();
    r->ack = *mi_interrupt;
    if (r->sampler) {
        r->failed = r->sampler == 1 ? BAD_EDGE : r->sampler == 2 ? BAD_TIMEOUT : BAD_READBACK;
        return;
    }

    if (c->offered != selected || c->restored != original || ri[5] != original)
        r->failed |= BAD_READBACK;
    /* An address write stages the next descriptor. On the dry path the
     * external cursor can still show the previous drained descriptor. */
    const bool cursor = r->length ? r->after.mem == PCR_LOCAL + r->length &&
                                   r->after.dram == SOURCE + r->length :
                        (r->after.mem == r->before.mem || r->after.mem == PCR_LOCAL) &&
                        (r->after.dram == r->before.dram || r->after.dram == SOURCE);
    if ((r->before.status & 15) != 1 || (r->after.status & 15) != 3 ||
        r->after.pc != RSP_PC(accu_rld_rsp_break) + 4 || !cursor ||
        (r->length ? (r->after.rd & 0xfff) != 0xff8 : r->busy_polls != 0) ||
        (r->pending & (MI_SP | MI_DP)) != MI_SP || (r->ack & (MI_SP | MI_DP)) || !(c->cause & 0x400) || !parked())
        r->failed |= BAD_SP;

    if ((c->tag_before & 0xffffffc0u) != tag_word(seed_addr) ||
        (c->tag_after & 0xffffffc0u) != tag_word(DEMAND))
        r->failed |= BAD_TAG;
    if (c->value != (CPU_WORD ^ DEMAND) || c->prime != pattern(0) || !check_data(r))
        r->failed |= BAD_DATA;
    if ((c->bank_lo & RI_BANK) || !(c->bank_hi & RI_BANK) || c->beam != 0 ||
        !(r->refresh_before & r->refresh_after & RI_ENABLE) || ((r->refresh_before ^ r->refresh_after) & ~RI_BANK) ||
        c->edge_hi - c->edge_lo >= 128 || c->release_lo - c->edge_hi < RLD_RELEASE_AGE ||
        c->release_lo - c->edge_hi >= RLD_RELEASE_AGE + 24 || c->release_hi - c->release_lo >= 64 ||
        c->load_lo - c->release_hi < r->slots / 2 || c->load_lo - c->release_hi > r->slots / 2 + 24 ||
        c->load_hi - c->load_lo >= 256 || c->positive_hi - c->release_hi >= RLD_IRQ_LIMIT)
        r->failed |= BAD_PHASE;
}

static unsigned length_index(const struct sweep *sweep, unsigned index)
{
    /* The continuation scope uses 72 bytes for the CPU-first control. */
    return index + (sweep->length_count == CONTINUATION_LENGTHS && index != 0);
}

static const struct row *arm(const struct sweep *sweep, unsigned visit, unsigned setting,
                             unsigned phase, unsigned length, unsigned tag)
{
    const unsigned index = ((setting * sweep->phase_count + phase) * sweep->length_count + length) * TAGS + tag;
    return &REPORT.rows[visit ? REPORT.expected - 1 - index : index];
}

static bool matched(const struct clocks *a, const struct clocks *b)
{
    return (int32_t)(a->release_lo - a->edge_hi) <= (int32_t)(b->release_hi - b->edge_lo) &&
           (int32_t)(b->release_lo - b->edge_hi) <= (int32_t)(a->release_hi - a->edge_lo) &&
           (int32_t)(a->load_lo - a->release_hi) <= (int32_t)(b->load_lo - b->release_lo) &&
           (int32_t)(b->load_lo - b->release_hi) <= (int32_t)(a->load_lo - a->release_lo);
}

static int32_t load_span(const struct row *r)
{
    return r->clock.load_hi - r->clock.load_lo;
}

/* Compare the continuation at the same point in the transfer to see whether the
 * latency setting changes how much work remains. */
static void score_continuation_cut(struct accu_result *result, const struct row *live,
                                   const struct row *dry, const struct row *original,
                                   const struct row *original_dry)
{
    const unsigned slot = live->slots;
    const bool reduced = live->setting == REDUCED;
    const bool longest = live->length == MAX_BYTES;
    const unsigned polls = live->busy_polls;
    /* The RSP guide (pp. 88, 96) defines DMA_BUSY as a completion
     * witness. These loop classes come from hardware, including both
     * observed transition classes at 136 bytes, slot 120. */
    const bool continued = longest && reduced && slot >= 112 && (slot < 120 || polls == 7);
    unsigned expected;
    if (!longest)
        expected = (live->length == 72 ? 3 : 4) + (slot < 96 ? 2 : 0);
    else if (slot < 92)
        expected = slot == 88 && polls == 7 ? 7 : 6;
    else
        expected = slot < 112 || continued ? 7 : 5;
    if (polls != expected)
        REPORT.failed |= BAD_WITNESS;

    const int32_t extra = load_span(live) - load_span(dry);
    const int32_t previous = load_span(original) - load_span(original_dry);
    const int32_t signed_span = load_span(live) - load_span(original);
    accu_timing_check(result, signed_span, continued ? -11 : -2, continued ? -7 : 2);
    accu_timing_check(result, extra - previous, continued ? -12 : -2, continued ? -6 : 2);
    if (slot <= 92 || (!longest && slot == 120))
        accu_timing_check(result, extra, -2, 2);
    if (slot == 96)
        accu_timing_check(result, extra, live->length == 72 ? 5 : 10, live->length == 72 ? 9 : 14);

    if (longest && slot >= 112) {
        const struct clocks *const c = &live->clock;
        if (!c->negative_hi)
            REPORT.failed |= BAD_WITNESS;
        else
            accu_timing_overlaps(c->negative_lo - c->release_hi, c->positive_hi - c->release_lo,
                                 continued ? 108 : 99, continued ? 122 : 112);
    }
}

static void score_continuation(struct accu_result *result, const struct sweep *sweep)
{
    for (unsigned v = 0; v < 2; ++v) {
        for (unsigned p = 0; p < sweep->phase_count; ++p) {
            const struct row *const original_dry = arm(sweep, v, ORIGINAL, p, 0, CLEAN);
            for (unsigned s = 0; s < SETTINGS; ++s) {
                const struct row *const dry = arm(sweep, v, s, p, 0, CLEAN);
                accu_timing_check(result, load_span(dry), 22, 23);
                for (unsigned n = 1; n < sweep->length_count; ++n) {
                    const struct row *const live = arm(sweep, v, s, p, n, CLEAN);
                    const struct row *const original = arm(sweep, v, ORIGINAL, p, n, CLEAN);
                    const struct row *const resident = arm(sweep, v, s, p, n, RESIDENT);
                    if (!matched(&live->clock, &dry->clock) || !matched(&live->clock, &resident->clock) ||
                        !matched(&live->clock, &original->clock) || !matched(&live->clock, &original_dry->clock) ||
                        !matched(&dry->clock, &original_dry->clock) || !matched(&original->clock, &original_dry->clock) ||
                        !matched(&dry->clock, &original->clock)) {
                        REPORT.failed |= BAD_PHASE;
                        continue;
                    }
                    score_continuation_cut(result, live, dry, original, original_dry);
                }
            }
        }
    }
}

static void score(struct accu_result *result, const struct sweep *sweep)
{
    /* Independent cold SC64 calibration in docs/memory.md. CPU timing is
     * in Count. The RSP loop counter is a separate exact witness. */
    static const uint8_t polls[] = {0, 3, 3, 4, 5};
    static const uint8_t irq[][2] = {{67, 77}, {85, 95}, {85, 95}, {91, 101}, {97, 107}};
    static const int8_t contention[][2] = {{12, 15}, {12, 15}, {3, 6}};
    const unsigned longest = sweep->length_count - 1;

    for (unsigned v = 0; v < 2; ++v) {
        const struct row *const original = arm(sweep, v, ORIGINAL, sweep->crossover, longest, CLEAN);
        for (unsigned s = 0; s < SETTINGS; ++s) {
            for (unsigned n = 0; n < sweep->length_count; ++n) {
                const unsigned k = length_index(sweep, n);
                const struct row *const r = arm(sweep, v, s, 0, n, RESIDENT);
                const struct clocks *const c = &r->clock;
                if (!c->negative_hi)
                    REPORT.failed |= BAD_WITNESS;
                else
                    accu_timing_overlaps(c->negative_lo - c->release_hi, c->positive_hi - c->release_lo,
                                         irq[k][0], irq[k][1]);
                for (unsigned p = 0; p < sweep->phase_count; ++p) {
                    const struct row *const isolated = arm(sweep, v, s, p, n, RESIDENT);
                    if (isolated->busy_polls != polls[k])
                        REPORT.failed |= BAD_WITNESS;
                    accu_timing_check(result, load_span(isolated), 2, 2);
                }
            }

            const struct row *const live = arm(sweep, v, s, sweep->crossover, longest, CLEAN);
            const struct row *const dry = arm(sweep, v, s, sweep->crossover, 0, CLEAN);
            const struct row *const isolated = arm(sweep, v, s, sweep->crossover, longest, RESIDENT);
            if (!matched(&live->clock, &dry->clock) || !matched(&live->clock, &isolated->clock) ||
                !matched(&live->clock, &original->clock)) {
                REPORT.failed |= BAD_PHASE;
                continue;
            }
            if (live->busy_polls != isolated->busy_polls + (s == REDUCED ? 2 : 0))
                REPORT.failed |= BAD_WITNESS;
            accu_timing_check(result, load_span(live) - load_span(dry), contention[s][0], contention[s][1]);
            if (s == SAME)
                accu_timing_check(result, load_span(live) - load_span(original), -2, 2);
            if (s == REDUCED)
                accu_timing_check(result, load_span(live) - load_span(original), -10, -7);
        }
    }

    if (sweep == &continuation)
        score_continuation(result, sweep);
    if (REPORT.failed)
        accu_exact(result, REPORT.failed, 0);
}

static void run(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC || get_memory_size() != 0x800000) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    const bool dense = accu_test_argument() == CONTINUATION;
    const struct sweep *const sweep = dense ? &continuation : &original_sweep;
    const unsigned per_setting = sweep->phase_count * sweep->length_count * TAGS;

    const unsigned per_visit = SETTINGS * per_setting;
    REPORT = (struct packet){
        .magic = MAGIC, .version = dense ? 2 : 1, .expected = 2 * per_visit,
        .stride = sizeof(struct row), .mi_version = *MI_VERSION,
        .code = (uintptr_t)CODE, .write_pc = CPU_PC(accu_rld_write), .release_pc = CPU_PC(accu_rld_release),
        .demand_pc = CPU_PC(accu_rld_load), .restore_pc = CPU_PC(accu_rld_restore),
        .offer_pc = RSP_PC(accu_rld_rsp_offer), .break_pc = RSP_PC(accu_rld_rsp_break),
        .source = SOURCE, .demand = DEMAND, .victim = VICTIM, .dmem = PCR_LOCAL,
        .before = ri_state(), .restored = ri[5],
    };
    accu_after_cleanup(capture);

    if ((REPORT.before.latency & LATENCY_MASK) != LATENCY_MASK ||
        !(REPORT.before.refresh & RI_ENABLE) || accu_refresh_devices_busy()) {
        REPORT.failed = BAD_SETUP;
        goto done;
    }
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    if (!accu_probe_claim_rdp_sp_video(result))
        return;
    LIVE.previous = register_exception_handler(fault);
    accu_on_cleanup(restore);

    if (4 * (accu_rld_code_end - accu_rld_code) != RLD_CODE_BYTES || RSP_PC(accu_rld_rsp_end) > 4096 ||
        !accu_probe_quiet_ntsc_video()) {
        REPORT.failed = BAD_SETUP;
        goto done;
    }
    REPORT.vi_control = vi[0];
    REPORT.vi_h_start = vi[9];
    REPORT.vi_v_start = vi[10];
    *mi_mask = 0x556;
    dpc[0] = COMMAND;
    dpc[1] = COMMAND;
    dma_barrier();

    const uint32_t begin = TICKS_READ();
    while (!parked() && TICKS_READ() - begin < TICKS_FROM_MS(2)) {}
    if (!parked() || REPORT.vi_control || REPORT.vi_h_start) {
        REPORT.failed = BAD_SETUP;
        goto done;
    }

    seed();
    accu_install_code(CODE, accu_rld_code, RLD_CODE_BYTES);
    for (unsigned i = 0; i < accu_rld_rsp_end - accu_rld_rsp; ++i)
        imem[PCR_RSP_START / 4 + i] = accu_rld_rsp[i];
    for (unsigned i = SAME; i <= REDUCED; ++i) {
        struct row *const r = &REPORT.preflight[i - SAME];
        *r = (struct row){.setting = i, .slots = phases[0], .tag = RESIDENT};
        visit(r);
        REPORT.failed |= r->failed;

        if (REPORT.failed)
            goto done;
    }
    for (unsigned i = 0; i < REPORT.expected; ++i) {
        const unsigned slot = i < per_visit ? i : REPORT.expected - 1 - i;
        struct row *const r = &REPORT.rows[REPORT.count++];
        *r = (struct row){.visit = i / per_visit, .tag = slot % TAGS,
            .length = lengths[length_index(sweep, slot / TAGS % sweep->length_count)],
            .slots = sweep->phases[slot / (TAGS * sweep->length_count) % sweep->phase_count],
            .setting = slot / per_setting};
        visit(r);
        REPORT.failed |= r->failed;

        if (REPORT.failed & (BAD_SETUP | BAD_TIMEOUT | BAD_READBACK | BAD_EDGE))
            break;
    }
done:
    accu_exact(result, REPORT.failed, 0);
    if (!REPORT.failed && REPORT.count == REPORT.expected)
        score(result, sweep);
}

static const struct accu_parameter_range profiles[] = {{CONTINUATION, CONTINUATION, 1, "Continuation window"}};
static const struct accu_parameters parameters = {.ranges = profiles, .range_count = 1};
const struct accu_test_meta accu_meta_2406 = {.parameters = &parameters};

ACCU_TEST_TABLE(accu_ri_latency_dma_tests) = {
    {ID, "ri.latency-dma-overlap", run, .on_demand = 1, .expansion = 1,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_2406},
    {0},
};
