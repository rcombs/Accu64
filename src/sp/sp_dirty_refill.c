#include "memory/memory_map.h"
#include "probe_capture.h"
#include "probe_devices.h"
#include "rdp/rdp_vi.h"
#include "rdram_fixtures.h"
#include "scratch_code.h"
#include "sp_dirty_refill_layout.h"
#include "sp_parcel_refill_layout.h"
#include "test_policy.h"

#include <rdk.h>
#include <stddef.h>

enum {
    DWC_ID = 1535, DWC_SHORT_ID = 1571, DWC_MAGIC = 0x44574331, /* DWC1 */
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
enum { DWB_SCOPE = 1, DWB_MAGIC = 0x44574231, CAUSE_ONLY = MODES };
enum {
    DWB_CPU_SLOT = 48, DWB_FIRST_TAP = 1, DWB_TAP_STEP = 5, DWB_TAPS = 15,
    DWB_POLL_LOOP = 0, DWB_SHAM = -1, DWB_TRAIN = -2, DWB_SAVE = DWB_FIRST_TAP + DWB_TAP_STEP * DWB_TAPS,
    DWB_CELL = DWB_TAPS + 3, DWB_PER_VISIT = TRANSFERS * 2 * 2 * DWB_CELL, DWB_ROWS = 2 * DWB_PER_VISIT,
};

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

struct cadence_row {
    struct row capture;
    uint32_t gap, tap;
};

struct packet {
    uint32_t magic, version, count, completed, errors, stride, per_visit;
    uint32_t code, live, release, demand_pc, successor_pc, victim, demand, warm;
    uint32_t destination, single_bytes, split_bytes, primer, local, rsp_start, rsp_offer, rsp_break;
    uint32_t beam, age, parked, vi[7];
    union {
        struct row original[ROWS];
        struct cadence_row cadence[DWB_ROWS];
    } rows;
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
_Static_assert(sizeof(struct cadence_row) == 248 && sizeof(struct cadence_row) * DWB_ROWS <= sizeof(struct row) * ROWS &&
    DWB_SAVE < PCR_RSP_TAIL, "DWB1 reciprocal rows and taps fit the DWC1 workspace");

#include "sp_parcel_probe.inc"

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

static void stage_cadence_rsp(const struct cadence_row *c)
{
    volatile uint32_t *const offer = imem + RSP_PC(accu_dwc_rsp_offer) / 4;
    const unsigned address = accu_dwc_rsp_offer - accu_dwc_rsp - 2;
    const uint32_t mem = accu_dwc_rsp[address], dram = accu_dwc_rsp[address + 1];
    offer[-3] = c->gap ? mem : 0;
    offer[-2] = c->gap ? dram : mem;
    offer[-1] = c->gap ? 0 : dram;
    for (unsigned i = 1; i <= DWB_SAVE; ++i)
        offer[i] = c->tap == DWB_POLL_LOOP ? accu_dwc_rsp_offer[i] : 0;

    if (c->tap != DWB_POLL_LOOP) {
        const bool train = c->tap == (uint32_t)DWB_TRAIN;
        for (unsigned i = DWB_FIRST_TAP; i < DWB_SAVE; i += DWB_TAP_STEP) {
            offer[i] = train || i == c->tap ? accu_dwc_rsp_offer[1] : 0x34630000u; /* ori $3,$3,0 */
            offer[i + 2] = 0x00042040u; /* sll $4,$4,1 */
            offer[i + 4] = train ? 0x00812025u : 0x00802025u; /* or $4,$4,$1 or or $4,$4,$0 */
        }
        /* The train publishes its bit mask. A one-shot keeps the original MFC0 result live. */
        const uint32_t store = train || c->tap == (uint32_t)DWB_SHAM ? 0xac040000u : 0xac010000u;
        offer[DWB_SAVE] = store | PCR_RSP_POLL_COUNT;
    }
}

static void stage_cadence_cpu(bool idle)
{
    const uint32_t demand = idle ? 0x02203025u : *accu_dwc_demand; /* or $6,$17,$0 */
    const uint32_t successor = idle ? 0x0260c025u : *accu_dwc_successor; /* or $24,$19,$0 */
    accu_install_code((void *)CPU_PC(accu_dwc_demand), &demand, sizeof demand);
    accu_install_code((void *)CPU_PC(accu_dwc_successor), &successor, sizeof successor);
}

static bool stage(unsigned bytes, const struct cadence_row *cadence)
{
    if (sp[5] | sp[6])
        return false;
    sp[4] = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_BROKE | SP_WSTATUS_CLEAR_INTR |
        SP_WSTATUS_CLEAR_SSTEP | SP_WSTATUS_SET_INTR_BREAK;
    *pc = PCR_RSP_START;
    if (cadence)
        stage_cadence_rsp(cadence);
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

    const uint32_t successor = r->mode == CAUSE_ONLY ? r->sample.next : DWC_VICTIM_WORD;
    if (r->sample.successor.value != successor &&
        (cursor || r->mode != DIRTY_ORDERED || r->sample.successor.value != OLD))
        r->errors |= BAD_CPU;
}

static inline bool valid_tag(uint32_t tag, uint32_t address)
{
    return (tag & 0xffffffc0u) == ((address & ~0xfffu) >> 4 | 0xc0u);
}

static void capture(struct row *r, const struct cadence_row *cadence)
{
    const bool cursor = r->mode == CURSOR, idle = r->mode == CAUSE_ONLY;
    const bool dirty = r->mode == DIRTY || r->mode == DIRTY_ORDERED;
    const bool ordered = r->mode == CLEAN_ORDERED || r->mode == DIRTY_ORDERED;
    const unsigned bytes = lengths[r->transfer];
    if (!parked() || (*mi & (MI_SP | MI_DP)) || !stage(bytes, cadence)) {
        r->errors = BAD_SETUP;
        return;
    }

    if (cadence)
        stage_cadence_cpu(idle);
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
    const uint32_t max_busy = !bytes || (cadence && cadence->tap == (uint32_t)DWB_SHAM) ? 0 :
        cadence && cadence->tap == (uint32_t)DWB_TRAIN ? (1u << DWB_TAPS) - 1 :
        cadence && cadence->tap != DWB_POLL_LOOP ? 1 : 200;
    if ((r->before.status & 15) != 1 || (r->after.status & 15) != 3 ||
        r->before.pc != PCR_RSP_START || r->after.pc != RSP_PC(accu_dwc_rsp_break) + 4 ||
        r->after.rd != r->before.rd ||
        (bytes && (r->after.mem != PCR_LOCAL + bytes || r->after.dram != DESTINATION + bytes || r->after.wr != 0xff8)) ||
        (!bytes && ((r->after.mem != r->before.mem && r->after.mem != PCR_LOCAL) ||
                    (r->after.dram != r->before.dram && r->after.dram != DESTINATION) || r->after.wr != r->before.wr)) ||
        r->busy_polls > max_busy)
        r->errors |= BAD_SP;

    if ((s->raw_mi.value & (MI_SP | MI_DP)) != MI_SP || (r->ack & (MI_SP | MI_DP)) ||
        !(s->cause & 0x400) || s->irq_positive.hi - s->release.hi >= PCR_IRQ_LIMIT)
        r->errors |= BAD_IRQ;
    if (!valid_tag(s->tag_before, VICTIM) || !valid_tag(s->tag_after, cursor || idle ? VICTIM : DEMAND))
        r->errors |= BAD_TAG;
    if (s->cached_victim != DWC_VICTIM_WORD || s->pre_backing != (dirty ? OLD : DWC_VICTIM_WORD) ||
        (!cursor && s->demand.value != (idle ? s->address : DEMAND_WORD)) ||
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

static void capture_cadence(struct cadence_row *c, unsigned visit, unsigned arm)
{
    const unsigned shape = arm / DWB_CELL, cut = arm % DWB_CELL;
    *c = (struct cadence_row){
        .capture = {
            .visit = visit, .slot = DWB_CPU_SLOT, .transfer = shape / 4,
            .mode = shape & 1 ? CLEAN_ORDERED : CAUSE_ONLY,
        },
        .gap = shape / 2 % 2,
        .tap = !cut ? DWB_POLL_LOOP : cut == DWB_CELL - 1 ? (uint32_t)DWB_SHAM :
            cut == DWB_CELL - 2 ? (uint32_t)DWB_TRAIN :
            DWB_FIRST_TAP + DWB_TAP_STEP * (cut - 1),
    };
    capture(&c->capture, c);
}

/* Evicting a dirty line adds outgoing data to the traffic competing with SP.
 * Compare successive intervals to locate where that work delays continuation. */
static void score_cadence(struct accu_result *result, const struct packet *p)
{
    /* Positive samples from the original loop, separate taps, and fixed-cadence train. */
    static const uint8_t quiet_counts[TRANSFERS][3] = {{0, 0, 0}, {3, 5, 5}, {4, 7, 6}};
    for (unsigned base = 0; base < p->count; base += DWB_CELL) {
        const struct cadence_row *const group = &p->rows.cadence[base];
        const unsigned transfer = group[0].capture.transfer;
        if (group[0].capture.mode != CAUSE_ONLY) {
            if (transfer == SPLIT) {
                const unsigned loop = group[0].tap == DWB_POLL_LOOP ? 0 : DWB_CELL - 1;
                accu_timing_check(result, group[loop].capture.busy_polls, 7, 7);
            }
            continue;
        }

        int32_t repeated = 0, independent = 0, train = 0;
        for (unsigned i = 0; i < DWB_CELL; ++i) {
            const struct cadence_row *const r = &group[i];
            if (r->tap == DWB_POLL_LOOP)
                repeated = r->capture.busy_polls;
            else if (r->tap == (uint32_t)DWB_TRAIN) {
                for (uint32_t bits = r->capture.busy_polls; bits; bits >>= 1)
                    train += bits & 1;
            } else if (r->tap != (uint32_t)DWB_SHAM)
                independent += r->capture.busy_polls;
        }

        const uint8_t *const expected = quiet_counts[transfer];
        accu_timing_check(result, repeated, expected[0], expected[0]);
        accu_timing_check(result, independent, expected[1], expected[1]);
        accu_timing_check(result, train, expected[2], expected[2]);
    }
}

static const struct {
    uint8_t slot, transfer, mode;
    uint8_t min_polls, max_polls, refill_min, refill_max, next_min, next_max;
    uint8_t cursor;
} short_arms[] = {
    {64,  DRY,    CLEAN,         0, 0, 22, 23,  2,  2,   0},
    {64,  DRY,    DIRTY,         0, 0, 22, 23,  2,  2,   0},
    {64,  SINGLE, CLEAN,         3, 3, 22, 23,  2,  2,   0},
    {64,  SINGLE, DIRTY,         3, 3, 22, 23,  2,  2,   0},
    {64,  SPLIT,  CLEAN,         4, 4, 22, 23,  2,  2,   0},
    {64,  SPLIT,  DIRTY,         7, 7, 22, 23,  2,  2,   0},
    {64,  SPLIT,  CLEAN_ORDERED, 7, 7, 22, 23, 30, 33,   0},
    {64,  SPLIT,  DIRTY_ORDERED, 7, 7, 22, 23, 51, 53,   0},
    {88,  SPLIT,  CURSOR,        4, 5, 13, 15,  2,  2, 128},
    {112, SPLIT,  CURSOR,        4, 4, 13, 15,  2,  2, 176},
};

static void score_short(struct accu_result *result, struct packet *p)
{
    for (unsigned i = 0; i < p->count; ++i) {
        struct row *const r = &p->rows.original[i];
        if ((r->mode == DIRTY_ORDERED && r->sample.successor.value != DWC_VICTIM_WORD) ||
            (r->mode == CURSOR && r->sample.demand.value != DESTINATION + short_arms[i].cursor)) {
            r->errors |= BAD_CPU;
            p->errors |= BAD_CPU;
        }
    }

    accu_exact(result, p->errors, 0);
    if (p->errors)
        return;

    accu_timing_relative();
    for (unsigned i = 0; i < p->count; ++i) {
        const struct row *const r = &p->rows.original[i];
        const struct clock_sample *const s = &r->sample;
        (void)accu_timing_in_range(r->busy_polls, short_arms[i].min_polls, short_arms[i].max_polls);
        (void)accu_timing_in_range(s->demand.time.hi - s->demand.time.lo,
                                   short_arms[i].refill_min, short_arms[i].refill_max);
        (void)accu_timing_in_range(s->successor.time.hi - s->successor.time.lo,
                                   short_arms[i].next_min, short_arms[i].next_max);
    }
}

static void dirty_refill_run(struct accu_result *result, bool short_run)
{
    if (get_tv_type() != TV_NTSC || get_memory_size() != 0x800000) {
        accu_skip(result, short_run ? ACCU_SKIP_TV_REGION : ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_rdp_sp_video(result))
        return;
    const uint32_t status = C0_STATUS();

    C0_WRITE_STATUS(status & ~1u);

    const bool cadence = !short_run && accu_test_argument() == DWB_SCOPE;
    const unsigned per_visit = short_run ? sizeof short_arms / sizeof *short_arms :
                               cadence ? DWB_PER_VISIT : PER_VISIT;
    struct packet *const p = &report;
    *p = (struct packet){
        .magic = cadence ? DWB_MAGIC : DWC_MAGIC, .version = short_run ? 2 : 1,
        .count = short_run ? per_visit : 2 * per_visit,
        .stride = cadence ? sizeof(struct cadence_row) : sizeof(struct row), .per_visit = per_visit,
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

    for (unsigned i = 0; i < p->count; ++i) {
        const unsigned ordinal = i % per_visit, visit = i / per_visit;
        const unsigned arm = visit ? per_visit - 1 - ordinal : ordinal;
        struct row *const r = cadence ? &p->rows.cadence[i].capture : &p->rows.original[i];
        ++p->completed;
        if (cadence) {
            capture_cadence(&p->rows.cadence[i], visit, arm);
        } else {
            *r = short_run ? (struct row){
                .slot = short_arms[arm].slot, .transfer = short_arms[arm].transfer, .mode = short_arms[arm].mode,
            } : (struct row){
                .visit = visit, .slot = slots[arm / (TRANSFERS * MODES)],
                .transfer = arm / MODES % TRANSFERS, .mode = arm % MODES,
            };
            capture(r, NULL);
        }
        p->errors |= r->errors;

        if (r->errors & (BAD_SETUP | BAD_SP | BAD_IRQ))
            break;
    }
done:
    C0_WRITE_STATUS(status);
    accu_exact(result, p->errors, 0);
    if (!p->errors) {
        accu_exact(result, p->completed, p->count);
        if (p->completed == p->count) {
            if (short_run)
                score_short(result, p);
            else if (cadence)
                score_cadence(result, p);
        }
    }

    accu_probe_capture(short_run ? DWC_SHORT_ID : DWC_ID, p,
                       offsetof(struct packet, rows) + p->completed * p->stride);
}

static void dirty_refill(struct accu_result *result) { dirty_refill_run(result, false); }
static void dirty_refill_short(struct accu_result *result) { dirty_refill_run(result, true); }

static const struct accu_parameter_range dwc_ranges[] = {
    {0, 0, 1, "Dirty refill and write continuation"},
    {DWB_SCOPE, DWB_SCOPE, 1, "Outgoing SP BUSY cadence"},
};
static const struct accu_parameters dwc_parameters = {
    .ranges = dwc_ranges, .range_count = sizeof dwc_ranges / sizeof dwc_ranges[0],
};
const struct accu_test_meta accu_meta_1535 = {.parameters = &dwc_parameters};

ACCU_TEST_TABLE(accu_sp_dirty_refill_tests) = {
    ACCU_EXPANSION_TEST(DWC_SHORT_ID, "sp.dirty-victim-write-continuation [ppm]", dirty_refill_short,
                        .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI),
    ACCU_ON_DEMAND(DWC_ID, "sp.dirty-refill-write-continuation", dirty_refill,
                   .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_1535),
    {0},
};
