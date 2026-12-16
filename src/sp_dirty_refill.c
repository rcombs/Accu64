#include "memory_map.h"
#include "probe_capture.h"
#include "probe_devices.h"
#include "rdp_vi.h"
#include "rdram_fixtures.h"
#include "scratch_code.h"
#include "sp_dirty_refill_layout.h"
#include "sp_parcel_refill_layout.h"

#include <libdragon.h>
#include <stddef.h>

enum {
    DWC_ID = 1535, DWC_MAGIC = 0x44574331, /* DWC1 */
    DEMAND = 0x424800, VICTIM = 0x422800, WARM = VICTIM + 0x200,
    DESTINATION = 0x460000, PRIMER = DESTINATION - 0x100, PRIMER_LOCAL = 0x100,
    CLOSED_ORIGIN = 0x560000, PARKED_DPC = 0x500000,
    SINGLE_BYTES = 128, SPLIT_BYTES = 176, CHECK_WORDS = SPLIT_BYTES / 4,
    WINDOW = 0x002501ff, PIXEL_CONTROL = 0x13016,
    MI_SP = 1, MI_DP = 0x20, DPC_BUSY = 0x752,
    OLD = 0x924a81e6, DEMAND_WORD = 0x370ae2c9,
    GUARD = 0x624bd739, PRIMER_WORD = 0xa5d7f163,
};
enum { DRY, SINGLE, SPLIT, TRANSFERS };
enum { CLEAN, DIRTY, CLEAN_ORDERED, DIRTY_ORDERED, CURSOR, MODES };
enum { BAD_SETUP = 1, BAD_PHASE = 2, BAD_TAG = 4, BAD_CPU = 8, BAD_SP = 16, BAD_IRQ = 32, BAD_DATA = 64 };

static const uint32_t slots[] = {48, 64, 72, 76, 80, 84, 88, 90, 92, 94,
                                 96, 98, 100, 102, 104, 108, 112, 120, 136};
static const uint32_t lengths[] = {0, SINGLE_BYTES, SPLIT_BYTES};
enum { PER_VISIT = sizeof slots / sizeof *slots * TRANSFERS * MODES, ROWS = 2 * PER_VISIT };

struct bracket { uint32_t lo, hi; };
struct access { struct bracket time; uint32_t value; };
struct sp_state { uint32_t status, pc, mem, dram, rd, wr; };

struct clock_sample {
    uint32_t address, victim, next, warm, entry, dirty;
    uint32_t previous, beam;
    struct bracket edge, release;
    struct access demand, successor;
    struct bracket irq_negative, irq_positive;
    uint32_t cause;
    struct access raw_mi;
    uint32_t tag_before, tag_after, pre_backing, cached_victim, saved_lo, saved_hi;
};

struct row {
    uint32_t visit, slot, transfer, mode, errors, ri_before, ri_after;
    struct sp_state before, after;
    uint32_t busy_polls, ack, dpc_start, dpc_end, dpc_current, dpc_status;
    uint32_t victim_settled, dma_hash, guard_errors;
    struct clock_sample sample;
};

struct packet {
    uint32_t magic, version, count, completed, errors, stride, per_visit;
    uint32_t code, live, release, demand_pc, successor_pc, victim, demand, warm;
    uint32_t destination, single_bytes, split_bytes, primer, local, rsp_start, rsp_offer, rsp_break;
    uint32_t beam, age, parked, vi[7];
    struct row rows[ROWS];
};

extern const uint32_t accu_dwc_cpu[], accu_dwc_cpu_end[], accu_dwc_sled_end[], accu_dwc_release[];
extern const uint32_t accu_dwc_demand[], accu_dwc_successor[];
extern const uint32_t accu_dwc_rsp[], accu_dwc_rsp_end[], accu_dwc_rsp_length[], accu_dwc_rsp_offer[], accu_dwc_rsp_break[];

#define dwc_live (*(struct clock_sample *)ACCU_SCRATCH(cache_pressure_live))
#define report (*(struct packet *)ACCU_SCRATCH(probe_packet))
#define CPU_PC(symbol) ((uintptr_t)ACCU_SCRATCH(cache_pressure_code) + ((symbol) - accu_dwc_cpu) * 4)
#define RSP_PC(symbol) (PCR_RSP_START + ((symbol) - accu_dwc_rsp) * 4)

_Static_assert(offsetof(struct clock_sample, previous) == DWC_EDGE &&
    offsetof(struct clock_sample, release) == DWC_RELEASE &&
    offsetof(struct clock_sample, demand) == DWC_DEMAND &&
    offsetof(struct clock_sample, successor) == DWC_SUCCESSOR &&
    offsetof(struct clock_sample, irq_negative) == DWC_IRQ &&
    offsetof(struct clock_sample, raw_mi) == DWC_RAW_MI &&
    offsetof(struct clock_sample, tag_before) == DWC_TAG &&
    offsetof(struct clock_sample, pre_backing) == DWC_BACKING &&
    offsetof(struct clock_sample, saved_lo) == DWC_SAVED_TAGS &&
    sizeof(struct clock_sample) == DWC_SAVED && DWC_SAVED + 64 <= ACCU_cache_pressure_live_BYTES &&
    offsetof(struct packet, rows) == 132 && sizeof(struct row) == 240 &&
    sizeof report + 64 <= ACCU_probe_packet_BYTES, "DWC1 capture and sampler layout");
_Static_assert(VICTIM % 16 == 0 && (DEMAND ^ VICTIM) == 0x6000 &&
    (DEMAND & 0x1fff) == (VICTIM & 0x1fff) &&
    (WARM & 0x1fff) != (VICTIM & 0x1fff) &&
    (WARM & 0x1fff) + 16 <= ((ACCU_SCRATCH_BASE + ACCU_cache_pressure_live_OFFSET) & 0x1fff) &&
    DWC_CODE_BYTES <= ACCU_cache_pressure_code_BYTES &&
    PCR_LOCAL + SPLIT_BYTES + 4 < 4096 && DESTINATION % 2048 == 0, "DWC1 disjoint fixture geometry");

static volatile uint32_t *const sp = (void *)0xa4040000;
static volatile uint32_t *const dmem = (void *)0xa4000000;
static volatile uint32_t *const imem = (void *)0xa4001000;
static volatile uint32_t *const pc = (void *)0xa4080000;
static volatile uint32_t *const dp = (void *)0xa4100000;
static volatile uint32_t *const vi = (void *)0xa4400000;
static volatile uint32_t *const mi_mask = (void *)0xa430000c;
static volatile const uint32_t *const mi = (void *)0xa4300008;
static volatile const uint32_t *const ri = (void *)0xa4700010;

static inline uint32_t *cached(uint32_t address)
{
    return (void *)(uintptr_t)(0x80000000 | address);
}

static inline volatile uint32_t *ram(uint32_t address)
{
    return UncachedAddr(cached(address));
}

static inline void fence(void)
{
    __asm__ volatile("sync" ::: "memory");
}

static inline bool parked(void)
{
    return dp[0] == PARKED_DPC && dp[1] == PARKED_DPC && dp[2] == PARKED_DPC && !(dp[3] & DPC_BUSY);
}

static inline bool other_devices_quiet(void)
{
    volatile const uint32_t *const ai = (void *)0xa4500000;
    volatile const uint32_t *const pi = (void *)0xa4600010, *const si = (void *)0xa4800018;
    return !ai[1] && !(ai[3] & 0xc0000000u) && !((*pi | *si) & 3);
}

static struct sp_state sp_snapshot(void)
{
    return (struct sp_state){sp[4], *pc & 0xffc, sp[0], sp[1], sp[2], sp[3]};
}

static bool configure(void)
{
    const uint32_t mode[] = {
        PIXEL_CONTROL, CLOSED_ORIGIN, 320, 1023, 0, 0x03e52239,
        525, 3093, 0x0c150c15, 0, WINDOW, 0x000e0204, 512, 1024,
    };
    vi[0] = 0;
    for (unsigned i = 1; i < sizeof mode / sizeof *mode; ++i)
        if (i != 4)
            vi[i] = mode[i];
    if (!accu_vi_start_scanout(mode[0], 0, mode[10]))
        return false;

    *mi_mask = 0x556; /* Enable only SP in the device mask. */
    dp[0] = PARKED_DPC;
    dp[1] = PARKED_DPC;
    fence();
    const uint32_t start = TICKS_READ();
    while (!parked() && TICKS_READ() - start < TICKS_FROM_MS(3)) {}
    return parked() && *mi_mask == MI_SP && other_devices_quiet();
}

static uint32_t payload_word(unsigned word)
{
    return 0xe9c74d93u ^ (word * 0x10204081u);
}

static void seed_line(uint32_t address, uint32_t word)
{
    data_cache_hit_writeback_invalidate(cached(address) - 4, 48);
    volatile uint32_t *const line = ram(address);
    line[-1] = line[4] = GUARD;
    for (unsigned i = 0; i < 4; ++i)
        line[i] = word ^ i;
}

static bool stage(unsigned bytes)
{
    if (sp[5] | sp[6])
        return false;
    sp[4] = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_BROKE | SP_WSTATUS_CLEAR_INTR |
        SP_WSTATUS_CLEAR_SSTEP | SP_WSTATUS_SET_INTR_BREAK;
    *pc = PCR_RSP_START;
    imem[RSP_PC(accu_dwc_rsp_length) / 4] = (*accu_dwc_rsp_length & 0xffff0000) | (bytes ? bytes - 1 : SPLIT_BYTES - 1);
    imem[RSP_PC(accu_dwc_rsp_offer) / 4] = bytes ? *accu_dwc_rsp_offer ^ (1 << 11) : 0;
    dmem[(PCR_RSP_SAVED + 16) / 4] = DESTINATION;
    dmem[PCR_RSP_POLL_COUNT / 4] = UINT32_MAX;

    seed_line(VICTIM, OLD);
    seed_line(DEMAND, DEMAND_WORD);
    seed_line(WARM, DWC_VICTIM_WORD);
    data_cache_hit_writeback_invalidate(cached(DESTINATION) - 4, SPLIT_BYTES + 32);
    data_cache_hit_writeback_invalidate(cached(PRIMER), 16);
    volatile uint32_t *const destination = ram(DESTINATION);
    volatile uint32_t *const local = dmem + PCR_LOCAL / 4;
    destination[-1] = destination[CHECK_WORDS] = local[-1] = local[CHECK_WORDS] = GUARD;
    for (unsigned i = 0; i < CHECK_WORDS; ++i) {
        destination[i] = OLD ^ i;
        local[i] = payload_word(i);
    }

    ram(PRIMER)[0] = PRIMER_WORD;
    ram(PRIMER)[1] = ~PRIMER_WORD;
    dmem[PRIMER_LOCAL / 4] = dmem[PRIMER_LOCAL / 4 + 1] = 0;
    sp[0] = PRIMER_LOCAL;
    sp[1] = PRIMER;
    fence();
    sp[2] = 7;
    fence();
    const uint32_t start = TICKS_READ();
    while ((sp[5] | sp[6]) && TICKS_READ() - start < TICKS_FROM_MS(2)) {}
    return !(sp[5] | sp[6]) && dmem[PRIMER_LOCAL / 4] == PRIMER_WORD &&
        dmem[PRIMER_LOCAL / 4 + 1] == ~PRIMER_WORD && sp[1] == PRIMER + 8;
}

static void check_payload(struct row *r, unsigned bytes, bool cursor)
{
    fence();
    const volatile uint32_t *const destination = ram(DESTINATION);
    const volatile uint32_t *const local = dmem + PCR_LOCAL / 4;
    unsigned bad = (local[-1] != GUARD) + (local[CHECK_WORDS] != GUARD) +
        (destination[-1] != GUARD) + (destination[CHECK_WORDS] != GUARD) +
        (dmem[PRIMER_LOCAL / 4] != PRIMER_WORD) + (dmem[PRIMER_LOCAL / 4 + 1] != ~PRIMER_WORD);
    uint32_t hash = 2166136261u;
    for (unsigned i = 0; i < CHECK_WORDS; ++i) {
        const uint32_t word = destination[i];
        bad += (local[i] != payload_word(i)) + (word != (i < bytes / 4 ? payload_word(i) : (OLD ^ i)));
        hash = (hash ^ word) * 16777619u;
    }
    r->dma_hash = hash;
    r->victim_settled = ram(VICTIM)[0];
    bad += r->victim_settled != DWC_VICTIM_WORD;
    const uint32_t addresses[] = {VICTIM, DEMAND, WARM};
    const uint32_t words[] = {OLD, DEMAND_WORD, DWC_VICTIM_WORD};
    for (unsigned i = 0; i < sizeof addresses / sizeof *addresses; ++i) {
        const volatile uint32_t *const line = ram(addresses[i]);
        bad += (line[-1] != GUARD) + (line[4] != GUARD) + (i && line[0] != words[i]);
        for (unsigned j = 1; j < 4; ++j)
            bad += line[j] != (words[i] ^ j);
    }
    r->guard_errors = bad;
    if (bad)
        r->errors |= BAD_DATA;
    if (r->sample.successor.value != DWC_VICTIM_WORD &&
        (cursor || r->mode != DIRTY_ORDERED || r->sample.successor.value != OLD))
        r->errors |= BAD_CPU;
}

static inline bool valid_tag(uint32_t tag, uint32_t address)
{
    return (tag & 0xffffffc0u) == ((address & ~0xfffu) >> 4 | 0xc0u);
}

static void capture(struct row *r)
{
    const bool cursor = r->mode == CURSOR, dirty = r->mode & 1;
    const bool ordered = r->mode == CLEAN_ORDERED || r->mode == DIRTY_ORDERED;
    const unsigned bytes = lengths[r->transfer];
    if (!parked() || (*mi & (MI_SP | MI_DP)) || !stage(bytes)) {
        r->errors = BAD_SETUP;
        return;
    }

    r->before = sp_snapshot();
    r->ri_before = *ri;
    dwc_live = (struct clock_sample){
        .address = cursor ? 0xa4040004u : (uintptr_t)cached(DEMAND),
        .victim = (uintptr_t)cached(VICTIM),
        .next = ordered ? (uintptr_t)ram(VICTIM) : (uintptr_t)cached(WARM),
        .warm = (uintptr_t)cached(WARM),
        .entry = CPU_PC(accu_dwc_sled_end) - r->slot * 4, .dirty = dirty,
    };
    void *const code = ACCU_SCRATCH(cache_pressure_code);
    typedef unsigned (*sampler)(struct clock_sample *, const void *);
    if (((sampler)(uintptr_t)code)(&dwc_live, code)) {
        r->errors = BAD_PHASE;
        return;
    }

    r->sample = dwc_live;
    r->after = sp_snapshot();
    r->ri_after = *ri;
    r->busy_polls = dmem[PCR_RSP_POLL_COUNT / 4];
    r->dpc_start = dp[0];
    r->dpc_end = dp[1];
    r->dpc_current = dp[2];
    r->dpc_status = dp[3];
    sp[4] = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_BROKE | SP_WSTATUS_CLEAR_INTR;
    fence();
    r->ack = *mi;

    const struct clock_sample *const s = &r->sample;
    if ((r->before.status & 15) != 1 || (r->after.status & 15) != 3 ||
        r->before.pc != PCR_RSP_START || r->after.pc != RSP_PC(accu_dwc_rsp_break) + 4 ||
        r->after.rd != r->before.rd ||
        (bytes && (r->after.mem != PCR_LOCAL + bytes || r->after.dram != DESTINATION + bytes || r->after.wr != 0xff8)) ||
        (!bytes && ((r->after.mem != r->before.mem && r->after.mem != PCR_LOCAL) ||
                    (r->after.dram != r->before.dram && r->after.dram != DESTINATION) || r->after.wr != r->before.wr)) ||
        (bytes ? r->busy_polls > 200 : r->busy_polls != 0))
        r->errors |= BAD_SP;
    if ((s->raw_mi.value & (MI_SP | MI_DP)) != MI_SP || (r->ack & (MI_SP | MI_DP)) ||
        !(s->cause & 0x400) || s->irq_positive.hi - s->release.hi >= PCR_IRQ_LIMIT)
        r->errors |= BAD_IRQ;
    if (!valid_tag(s->tag_before, VICTIM) || !valid_tag(s->tag_after, cursor ? VICTIM : DEMAND))
        r->errors |= BAD_TAG;
    if (s->cached_victim != DWC_VICTIM_WORD || s->pre_backing != (dirty ? OLD : DWC_VICTIM_WORD) ||
        (!cursor && s->demand.value != DEMAND_WORD) ||
        (cursor && s->demand.value != r->before.dram &&
         (s->demand.value & 7 || s->demand.value - DESTINATION > bytes)))
        r->errors |= BAD_CPU;
    if ((s->previous & 0x3fe) != PCR_LINE - 2 || (s->beam & 0x3fe) != PCR_LINE ||
        s->edge.hi - s->edge.lo >= 128 || s->release.lo - s->edge.hi < PCR_RELEASE_AGE ||
        s->release.lo - s->edge.hi >= PCR_RELEASE_AGE + 32 || s->release.hi - s->release.lo >= 64 ||
        s->demand.time.lo - s->release.hi < r->slot / 2 ||
        s->demand.time.lo - s->release.hi >= r->slot / 2 + 16 ||
        s->demand.time.hi - s->demand.time.lo >= 256 ||
        s->successor.time.lo - s->demand.time.hi >= 16 ||
        s->successor.time.hi - s->successor.time.lo >= 256)
        r->errors |= BAD_PHASE;
    if (!parked() || vi[9] || vi[10] != WINDOW || !other_devices_quiet() ||
        !(r->ri_before & r->ri_after & 0x20000))
        r->errors |= BAD_SETUP;
    if (!(r->errors & BAD_SP))
        check_payload(r, bytes, cursor);
}

static void dirty_refill(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC || get_memory_size() != 0x800000) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_rdp_sp_video(result))
        return;
    const uint32_t status = C0_STATUS();
    C0_WRITE_STATUS(status & ~1u);

    struct packet *const p = &report;
    *p = (struct packet){
        .magic = DWC_MAGIC, .version = 1, .count = ROWS, .stride = sizeof(struct row), .per_visit = PER_VISIT,
        .code = CPU_PC(accu_dwc_cpu), .live = (uintptr_t)&dwc_live, .release = CPU_PC(accu_dwc_release),
        .demand_pc = CPU_PC(accu_dwc_demand), .successor_pc = CPU_PC(accu_dwc_successor),
        .victim = VICTIM, .demand = DEMAND, .warm = WARM, .destination = DESTINATION,
        .single_bytes = SINGLE_BYTES, .split_bytes = SPLIT_BYTES, .primer = PRIMER, .local = PCR_LOCAL,
        .rsp_start = RSP_PC(accu_dwc_rsp), .rsp_offer = RSP_PC(accu_dwc_rsp_offer), .rsp_break = RSP_PC(accu_dwc_rsp_break),
        .beam = PCR_LINE, .age = PCR_RELEASE_AGE, .parked = PARKED_DPC,
    };
    if ((accu_dwc_cpu_end - accu_dwc_cpu) * 4 != DWC_CODE_BYTES || RSP_PC(accu_dwc_rsp_end) > 4096 || !configure()) {
        p->errors = BAD_SETUP;
        goto done;
    }
    const unsigned registers[] = {0, 1, 9, 10, 2, 12, 13};
    for (unsigned i = 0; i < sizeof registers / sizeof *registers; ++i)
        p->vi[i] = vi[registers[i]];
    for (unsigned i = 0; i < accu_dwc_rsp_end - accu_dwc_rsp; ++i)
        imem[PCR_RSP_START / 4 + i] = accu_dwc_rsp[i];
    accu_install_code(ACCU_SCRATCH(cache_pressure_code), accu_dwc_cpu, DWC_CODE_BYTES);

    for (unsigned i = 0; i < ROWS; ++i) {
        const unsigned ordinal = i % PER_VISIT, visit = i / PER_VISIT;
        const unsigned arm = visit ? PER_VISIT - 1 - ordinal : ordinal;
        struct row *const r = &p->rows[p->completed++];
        *r = (struct row){
            .visit = visit, .slot = slots[arm / (TRANSFERS * MODES)],
            .transfer = arm / MODES % TRANSFERS, .mode = arm % MODES,
        };
        capture(r);
        p->errors |= r->errors;
        if (r->errors & (BAD_SETUP | BAD_SP | BAD_IRQ))
            break;
    }
done:
    C0_WRITE_STATUS(status);
    accu_probe_capture(DWC_ID, p, offsetof(struct packet, rows) + p->completed * sizeof(struct row));
    accu_exact(result, p->errors, 0);
    if (!p->errors)
        accu_exact(result, p->completed, p->count);
}

ACCU_TEST_TABLE(accu_sp_dirty_refill_tests) = {
    ACCU_ON_DEMAND(DWC_ID, "sp.dirty-refill-write-continuation", dirty_refill,
                   .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI),
    {0},
};
