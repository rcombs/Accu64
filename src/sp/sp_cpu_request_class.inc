#include "sp_cpu_request_class_layout.h"
#include "fault.h"

/* CRC1. Match the installed SRC1 short-read offer across CPU instruction
   classes. The CPU stamps bracket instruction issue and dependent return.
   The RSP samples its own DMEM in replay visits. Neither endpoint provides
   an internal RDRAM grant timestamp. */
enum {
    CRC_ID = 4025, CRC_MAGIC = 0x43524331,
    CRC_FORWARD = 1, CRC_REVERSE = 2,
    CRC_LW = 0, CRC_D_MISS, CRC_D_HIT, CRC_I_MISS, CRC_I_HIT,
    CRC_SW, CRC_WB, CRC_VICTIM, CRC_WB_CLEAN, CRC_IDLE, CRC_OPERATIONS = CRC_IDLE,
    CRC_CPU_ONLY = 0, CRC_JOINT, CRC_SP_ONLY, CRC_VISIBLE, CRC_ORDERED, CRC_DONOR, CRC_INCUMBENT,
    CRC_OLD = 0x43ec957b, CRC_GUARD = 0x9e2d1cb7, CRC_NEIGHBOR = 0x4bff318e,
    CRC_I_VALID = 0x80, CRC_D_VALID = 0xc0, CRC_TAG_MASK = 0xffffffc0u,
    CRC_EARLY = 66, CRC_LATE = 90, CRC_BEFORE = 5, CRC_AFTER = CRC_PAD,
    CRC_INC_LOCAL = 0x600, CRC_INC_SIZE = 128,
    CRC_BAD_SETUP = 1, CRC_BAD_PHASE = 2, CRC_BAD_TAG = 4, CRC_BAD_CPU = 8,
    CRC_BAD_SP = 16, CRC_BAD_BACKING = 32, CRC_BAD_CONTROL = 64,
    CRC_BAD_TIME = 128, CRC_CAPACITY = 240,
};

static const uint8_t crc_taps[] = {16, 20, 22};

struct crc_trace {
    uint32_t edge[2], ri, prime[2][3], release[3], released, open[3], close[3], value;
    uint32_t before[2], after[2], fence[3], fenced_word, irq[2], tail_word, tail_close, prep_backing, reserved;
};
struct crc_live {
    uint32_t address, target, seed, prep, delay, origin, phase, prime[4], fence_address;
    struct crc_trace trace;
    uint64_t saved[8];
};
struct crc_row {
    uint32_t operation, role, layout, delay, phase, tap, flags, target, victim, source;
    uint32_t ri_before, ri_after, status, mem, dram, pc, pending, ack, sample, payload[2], polls;
    uint32_t old_backing, final_backing, guard_errors, open_clocks, cpu_clocks;
    struct crc_trace trace;
};
struct crc_packet {
    uint32_t magic, version, stride, expected, count, flags, profile, elapsed, origin;
    uint32_t code, cpu_release, cpu_operation, cpu_close, live, rsp_release, rsp_offer, rsp_break;
    uint32_t ri, beam, vi_control, vi_h_start, vi_v_start, bank_status, mi_version;
    struct crc_row rows[CRC_CAPACITY];
};

#define CRC_REPORT (*(struct crc_packet *)ACCU_SCRATCH(probe_packet))
#define CRC_LIVE (*(struct crc_live *)ACCU_SCRATCH(cache_pressure_live))

extern const uint32_t crc_image[], crc_end[], crc_operation[], crc_release[], crc_close[];

_Static_assert(CRC_CODE == ACCU_SCRATCH_BASE + ACCU_cache_pressure_code_OFFSET &&
    sizeof CRC_LIVE <= ACCU_cache_pressure_live_BYTES && sizeof CRC_REPORT <= ACCU_probe_packet_BYTES &&
    offsetof(struct crc_live, fence_address) == CRC_FENCE_ADDRESS &&
    offsetof(struct crc_live, trace.edge) == CRC_EDGE && offsetof(struct crc_live, trace.prime) == CRC_PRIMED &&
    offsetof(struct crc_live, trace.release) == CRC_RELEASE && offsetof(struct crc_live, trace.open) == CRC_OPEN &&
    offsetof(struct crc_live, trace.close) == CRC_CLOSE && offsetof(struct crc_live, trace.before) == CRC_TAG_BEFORE &&
    offsetof(struct crc_live, trace.after) == CRC_TAG_AFTER && offsetof(struct crc_live, trace.fence) == CRC_FENCE &&
    offsetof(struct crc_live, trace.irq) == CRC_IRQ && offsetof(struct crc_live, trace.tail_word) == CRC_TAIL_WORD &&
    offsetof(struct crc_live, trace.prep_backing) == CRC_PREP_BACKING &&
    offsetof(struct crc_live, saved) == CRC_SAVE &&
    (SHORT_DEMAND & 0x3fff) >= (CRC_CODE & 0x3fff) + CRC_CODE_BYTES &&
    ((SHORT_DEMAND ^ SHORT_ALIAS) & 0x1fff) == 0 &&
    (SHORT_DEMAND & 0x1fff) + 16 <= ((ACCU_SCRATCH_BASE + PRESS_LIVE_OFFSET) & 0x1fff) &&
    offsetof(struct crc_packet, rows) == 96 && sizeof(struct crc_row) == 244,
    "CRC1 fixed code, live state, candidate indices and packet layout");

struct crc_operation {
    uint32_t instruction, prep;
    bool uncached, victim, writes, jump;
};
static const struct crc_operation crc_ops[] = {
    [CRC_LW]       = {0x8ee30000, 0, true},
    [CRC_D_MISS]   = {0x8ee30000, CRC_PREP_D, false, true},
    [CRC_D_HIT]    = {0x8ee30000, CRC_PREP_D},
    [CRC_I_MISS]   = {0x02e00008, 0, false, false, false, true},
    [CRC_I_HIT]    = {0x02e00008, CRC_PREP_I_HOT, false, false, false, true},
    [CRC_SW]       = {0xaee60000, 0, true, false, true},
    [CRC_WB]       = {0xbef90000, CRC_PREP_D | CRC_PREP_DIRTY, false, false, true},
    [CRC_VICTIM]   = {0x8ee30000, CRC_PREP_D | CRC_PREP_DIRTY, false, true, true},
    [CRC_WB_CLEAN] = {0xbef90000, CRC_PREP_D},
    [CRC_IDLE]     = {0, 0},
};
_Static_assert(sizeof crc_ops / sizeof *crc_ops == CRC_OPERATIONS + 1, "CPU operations");

static uint32_t crc_pc(const uint32_t *label)
{
    return CRC_CODE + 4 * (label - crc_image);
}

static uint32_t crc_dtag(unsigned address)
{
    return ((address & ~0xfffu) >> 4) | CRC_D_VALID;
}

static bool crc_sp_dma(unsigned role)
{
    return role == CRC_JOINT || role == CRC_SP_ONLY || role == CRC_VISIBLE || role == CRC_INCUMBENT;
}

static void crc_seed_line(unsigned address, bool jump)
{
    volatile uint32_t *const p = ram(address);
    data_cache_hit_writeback_invalidate(cached(address), 32);
    p[-1] = p[8] = CRC_GUARD;
    for (unsigned i = 0; i < 8; ++i)
        p[i] = i ? CRC_NEIGHBOR ^ i : CRC_OLD;
    if (jump) {
        /* First instruction supplies the dependent marker, then returns
           to the same close PC as the other instruction forms. */
        p[0] = 0x34030000 | CRC_I_MARKER; /* ORI v1,zero,marker. */
        p[1] = 0x00a00008;              /* JR a1. */
        p[2] = 0;
        inst_cache_hit_invalidate(cached(address), 32);
    }
}

static bool crc_check_line(unsigned address, bool jump, bool written, bool dirty)
{
    volatile const uint32_t *const p = ram(address);
    bool good = p[-1] == CRC_GUARD && p[8] == CRC_GUARD;
    for (unsigned i = 0; i < 8; ++i) {
        const uint32_t expected = i == 3 && dirty ? CRC_NEW_TAIL :
            i ? CRC_NEIGHBOR ^ i : written ? CRC_NEW_WORD : CRC_OLD;
        const uint32_t code[] = {0x34030000 | CRC_I_MARKER, 0x00a00008, 0};
        good &= p[i] == (jump && i < 3 ? code[i] : expected);
    }
    return good;
}

static void crc_stage_rsp(const struct crc_row *r, unsigned common_source)
{
    const unsigned offer = accu_short_packet_rsp_offer - accu_short_packet_rsp;
    volatile uint32_t *const image = imem + PCR_RSP_START / 4;
    volatile uint32_t *const slot = image + offer;
    const bool donor = r->role == CRC_DONOR;
    image[accu_short_packet_rsp_length - accu_short_packet_rsp] =
        0x34030000 | (donor ? SP_WSTATUS_SET_INTR : 7);
    for (int i = -34; i < 0; ++i)
        slot[i] = accu_short_packet_rsp[offer + i];
    /* The donor takes the same path to the offer slot and writes
       SET_INTR instead of RD_LEN. Its IP2 bracket includes propagation. */
    slot[0] = donor ? 0x40832000 : crc_sp_dma(r->role) ? accu_short_packet_rsp[offer] : 0;
    for (unsigned i = 1; i <= 6; ++i)
        slot[i] = r->tap ? 0 : accu_short_packet_rsp[offer + i];
    for (unsigned i = 0; i < sizeof crc_taps; ++i) {
        const unsigned tap = crc_taps[i];
        slot[tap] = r->tap == tap ? 0x8c040000 | PCR_LOCAL : 0;
        slot[tap + 1] = r->tap == tap ? 0xac040000 | PCR_RSP_POLL_COUNT : 0;
    }
    if (r->role == CRC_INCUMBENT) {
        /* Keep the primary offer PC. The incumbent is an earlier
           same-row 128-byte read with its own guarded destination. */
        slot[-34] = 0x24210140;                    /* ADDIU r1,r1,0x140. */
        slot[-33] = 0x34020000 | CRC_INC_LOCAL;
        slot[-32] = 0x34030000 | (CRC_INC_SIZE - 1);
        slot[-31] = 0x40820000;                    /* MTC0 r2,SP_MEM_ADDR. */
        slot[-30] = 0x40810800;                    /* MTC0 r1,SP_DRAM_ADDR. */
        slot[-29] = 0x40831000;                    /* MTC0 r3,SP_RD_LEN. */
        slot[-27] = 0x2421fec0;                    /* ADDIU r1,r1,-0x140. */
        slot[-26] = 0x34020000 | PCR_LOCAL;
        slot[-25] = 0x34030007;
    }
    dmem[(PCR_RSP_SAVED + 16) / 4] = r->source;
    dmem[PCR_RSP_POLL_COUNT / 4] = 0;
    for (int i = -1; i <= 2; ++i)
        dmem[PCR_LOCAL / 4 + i] = CRC_GUARD;
    for (unsigned i = 0; i < CRC_INC_SIZE / 4 + 2; ++i)
        dmem[CRC_INC_LOCAL / 4 - 1 + i] = CRC_GUARD;
    for (unsigned i = 0; i < CRC_INC_SIZE / 4; ++i)
        ram(common_source + 0x140)[i] = CRC_NEIGHBOR ^ i;
    *pc = PCR_RSP_START;
    sp[4] = SP_WSTATUS_CLEAR_INTR | SP_WSTATUS_CLEAR_BROKE | SP_WSTATUS_SET_INTR_BREAK |
            SP_WSTATUS_CLEAR_SSTEP;
    dma_barrier();
}

/* Count triplets are sampled 0, 3 and 8 CPU clocks apart. The middle
   read recovers the half tick, including across a Count rollover. */
static bool crc_stamp(const uint32_t stamp[3], uint32_t *half)
{
    *half = stamp[1] - stamp[0] - 1;
    return *half <= 1 && stamp[2] - stamp[0] == 4;
}

static unsigned crc_check_phase(struct crc_row *r)
{
    const struct crc_trace *const t = &r->trace;
    uint32_t release, open, close;
    if (!crc_stamp(t->release, &release) || !crc_stamp(t->open, &open) ||
        !crc_stamp(t->close, &close))
        return CRC_BAD_PHASE;
    r->open_clocks = 2 * (t->open[0] - t->release[0]) + open - release;
    r->cpu_clocks = 2 * (t->close[0] - t->open[0]) + close - open;
    const unsigned phase = 2 * ((t->release[0] - CRC_REPORT.origin) % 3) + release;
    if (phase != r->phase || r->open_clocks != r->delay + 15 || t->edge[1] - t->edge[0] > 112 ||
        t->release[0] - t->edge[1] < 512 || t->release[0] - t->edge[1] > 576 ||
        t->release[0] - t->prime[0][0] < 105 || t->release[0] - t->prime[0][0] > 160 ||
        t->release[0] - t->prime[1][0] < 61 || t->release[0] - t->prime[1][0] > 116 ||
        r->cpu_clocks < 13 || r->cpu_clocks > 256 ||
        t->irq[1] - t->edge[1] > 1024 || !(t->ri & RI_ENABLE) || !(t->ri & BANK) ||
        ((r->ri_before ^ t->ri) | (r->ri_after ^ t->ri)) & ~BANK)
        return CRC_BAD_PHASE;
    if (r->role == CRC_DONOR) {
        const uint32_t lo = 2 * (t->irq[0] - t->release[0]) - release - 10;
        const uint32_t hi = 2 * (t->irq[1] - t->release[0]) - release - 10;
        if (lo < 90 || hi > 134 || hi - lo > 20)
            return CRC_BAD_PHASE;
    }
    return 0;
}

static unsigned crc_check_tags(const struct crc_row *r)
{
    const struct crc_operation *const op = &crc_ops[r->operation];
    const struct crc_trace *const t = &r->trace;
    if (op->jump) {
        const uint32_t tag_i = ((r->target & ~0xfffu) >> 4) | CRC_I_VALID;
        if ((op->prep & CRC_PREP_I_HOT ? (t->before[0] & CRC_TAG_MASK) != tag_i :
              (t->before[0] & 0xc0) != 0) || (t->after[0] & CRC_TAG_MASK) != tag_i)
            return CRC_BAD_TAG;
    }
    if (op->prep & CRC_PREP_D) {
        const unsigned after = op->victim ? r->target : r->victim;
        if ((t->before[1] & CRC_TAG_MASK) != crc_dtag(r->victim) ||
            (t->after[1] & CRC_TAG_MASK) != crc_dtag(after))
            return CRC_BAD_TAG;
    }
    return 0;
}

static unsigned crc_check_rsp(struct crc_row *r)
{
    const bool dma = crc_sp_dma(r->role);
    const bool incumbent = r->role == CRC_INCUMBENT;
    const unsigned stop = CRC_REPORT.rsp_break;
    unsigned flags = 0;
    unsigned sp_errors = 0;
    if ((r->status & 15) != 3 || r->pc != stop + 4 || !(r->pending & MI_SP) ||
        r->ack & MI_SP || (dma && (r->mem != PCR_LOCAL + 8 || r->dram != r->source + 8)))
        sp_errors |= 1;
    if (r->payload[1] != (dma ? CRC_NEIGHBOR ^ 1 : CRC_GUARD) ||
        (r->payload[0] != (dma ? CRC_OLD : CRC_GUARD) &&
          !(r->role == CRC_VISIBLE && r->payload[0] == CRC_NEW_WORD)) ||
        (r->tap && r->sample != CRC_GUARD && r->sample != r->payload[0]) ||
        (!r->tap && !dma && r->polls))
        sp_errors |= 2;
    if (r->role == CRC_VISIBLE) {
        const bool new_word = r->delay == CRC_BEFORE ||
            (r->delay == CRC_EARLY && r->operation != CRC_VICTIM);
        if (r->payload[0] != (new_word ? CRC_NEW_WORD : CRC_OLD))
            flags |= CRC_BAD_CONTROL;
    }
    if (r->tap && r->sample != (r->tap == crc_taps[0] ? CRC_GUARD : CRC_OLD))
        flags |= CRC_BAD_CONTROL;
    if (dmem[PCR_LOCAL / 4 - 1] != CRC_GUARD || dmem[PCR_LOCAL / 4 + 2] != CRC_GUARD ||
        dmem[CRC_INC_LOCAL / 4 - 1] != CRC_GUARD || dmem[(CRC_INC_LOCAL + CRC_INC_SIZE) / 4] != CRC_GUARD)
        sp_errors |= 4;
    for (unsigned i = 0; i < CRC_INC_SIZE / 4; ++i)
        if (dmem[CRC_INC_LOCAL / 4 + i] != (incumbent ? CRC_NEIGHBOR ^ i : CRC_GUARD))
            sp_errors |= 8;
    r->guard_errors |= sp_errors << 8;
    return flags | (sp_errors ? CRC_BAD_SP : 0);
}

static void crc_visit(struct crc_row *r)
{
    const struct crc_operation *const op = &crc_ops[r->operation];
    const unsigned common_source = SHORT_REMOTE ^ (r->layout << 21);
    r->target = SHORT_DEMAND ^ (r->layout << 21);
    r->victim = r->target ^ (op->victim ? 0x2000 : 0);
    const unsigned backing = op->victim ? r->victim : r->target;
    r->source = r->role == CRC_VISIBLE ? backing : common_source;

    if ((sp[4] & (SP_STATUS_HALTED | SP_STATUS_DMA_BUSY | SP_STATUS_DMA_FULL)) != SP_STATUS_HALTED) {
        r->flags = CRC_BAD_SETUP;
        return;
    }
    crc_seed_line(r->target, op->jump);
    if (r->target != r->victim)
        crc_seed_line(r->victim, false);
    crc_seed_line(common_source, false);
    *ram(r->target + SHORT_ROW_BYTES) = PRIME_WORD;
    *ram(common_source + SHORT_ROW_BYTES) = PRIME_WORD;
    crc_stage_rsp(r, common_source);
    r->old_backing = *ram(backing);
    r->ri_before = *ri;
    if ((sp[4] & 15) != 1 || *pc != PCR_RSP_START || (*mi_interrupt & MI_SP)) {
        r->flags = CRC_BAD_SETUP;
        return;
    }

    CRC_LIVE = (struct crc_live){
        .address = (op->uncached ? 0xa0000000u : 0x80000000u) | r->target,
        .target = (uintptr_t)cached(r->target), .seed = (uintptr_t)cached(r->victim),
        .prep = op->prep, .delay = r->delay, .origin = CRC_REPORT.origin,
        .phase = (r->phase + 2) % 6, /* The shared gate selects the last of the triplet. */
        .prime = {(uintptr_t)ram(common_source + SHORT_ROW_BYTES), (uintptr_t)ram(r->target + SHORT_ROW_BYTES),
                  (uintptr_t)ram(common_source), (uintptr_t)ram(r->target)},
        .fence_address = r->role == CRC_ORDERED ? (uintptr_t)ram(backing) : 0,
    };
    /* All variants share the same installed CPU operation PC and NOP
       delay slot. The entire patched path is re-filled before preparation. */
    accu_install_code((void *)(uintptr_t)crc_pc(crc_operation), &op->instruction, sizeof op->instruction);
    typedef unsigned (*crc_worker)(struct crc_live *);
    const unsigned error = ((crc_worker)(uintptr_t)CRC_CODE)(&CRC_LIVE);
    r->trace = CRC_LIVE.trace;
    if (error) {
        r->flags = CRC_BAD_SETUP;
        return;
    }

    if (r->role == CRC_DONOR) {
        const uint32_t start = TICKS_READ();
        while (!(sp[4] & SP_STATUS_HALTED) && TICKS_READ() - start < 1000) {}
    }
    r->status = sp[4];
    r->pc = *pc;
    r->mem = sp[0];
    r->dram = sp[1];
    r->ri_after = *ri;
    r->pending = *mi_interrupt;
    r->payload[0] = dmem[PCR_LOCAL / 4];
    r->payload[1] = dmem[PCR_LOCAL / 4 + 1];
    if (r->tap)
        r->sample = dmem[PCR_RSP_POLL_COUNT / 4];
    else
        r->polls = dmem[PCR_RSP_POLL_COUNT / 4];
    sp[4] = SP_WSTATUS_CLEAR_INTR | SP_WSTATUS_CLEAR_BROKE;
    dma_barrier();
    r->ack = *mi_interrupt;
    r->final_backing = *ram(backing);
    const bool dirty = op->prep & CRC_PREP_DIRTY;
    r->guard_errors = (!crc_check_line(r->target, op->jump, op->writes && !op->victim, dirty && !op->victim)) |
                      (!crc_check_line(common_source, false, false, false) << 1) |
                      ((r->target != r->victim && !crc_check_line(r->victim, false, op->writes, dirty)) << 2);
    r->flags = crc_check_phase(r) | crc_check_tags(r) | crc_check_rsp(r);
    const uint32_t want = op->jump ? CRC_I_MARKER :
        r->operation == CRC_LW || r->operation == CRC_D_MISS || r->operation == CRC_D_HIT ||
        r->operation == CRC_VICTIM ? CRC_OLD : 0;
    if (r->trace.value != want)
        r->flags |= CRC_BAD_CPU;
    const uint32_t initial = op->jump ? 0x34030000 | CRC_I_MARKER : CRC_OLD;
    const uint32_t final = op->writes ? CRC_NEW_WORD : initial;
    if (r->old_backing != initial || r->final_backing != final || (r->guard_errors & 7) ||
        r->trace.prime[0][2] != CRC_OLD || r->trace.prime[1][2] != initial ||
        (dirty && r->trace.prep_backing != CRC_OLD) ||
        (r->role == CRC_ORDERED && (r->trace.fenced_word != final ||
          r->trace.tail_word != (dirty ? CRC_NEW_TAIL : CRC_NEIGHBOR ^ 3))))
        r->flags |= CRC_BAD_BACKING;
}

struct crc_plan { uint8_t operation, role, layout, delay, phase, tap; };

static void crc_append(struct crc_plan *plan, unsigned *length, unsigned op, unsigned role,
                       unsigned layout, unsigned delay, unsigned phase, unsigned tap)
{
    plan[(*length)++] = (struct crc_plan){op, role, layout, delay, phase, tap};
}

static unsigned crc_plan(struct crc_plan *plan, bool compact)
{
    const unsigned delays[] = {CRC_EARLY, CRC_LATE};
    const unsigned writers[] = {CRC_SW, CRC_WB, CRC_VICTIM};
    const unsigned taps[] = {CRC_IDLE, CRC_LW, CRC_D_MISS, CRC_I_MISS, CRC_SW, CRC_WB, CRC_VICTIM};
    unsigned n = 0;
    for (unsigned layout = 0; layout < (compact ? 1u : 2u); ++layout) {
        for (unsigned gate = 0; gate < 2; ++gate) {
            const unsigned delay = delays[gate];
            const unsigned phase = 2 * gate;
            crc_append(plan, &n, CRC_IDLE, CRC_SP_ONLY, layout, delay, phase, 0);
            crc_append(plan, &n, CRC_IDLE, CRC_DONOR, layout, CRC_BEFORE, phase, 0);
            for (unsigned op = 0; op < CRC_OPERATIONS; ++op) {
                crc_append(plan, &n, op, CRC_CPU_ONLY, layout, delay, phase, 0);
                crc_append(plan, &n, op, CRC_JOINT, layout, delay, phase, 0);
            }
            for (unsigned i = 0; i < sizeof writers / sizeof *writers; ++i) {
                crc_append(plan, &n, writers[i], CRC_ORDERED, layout, delay, phase, 0);
                crc_append(plan, &n, writers[i], CRC_VISIBLE, layout, delay, phase, 0);
                if (!compact)
                    crc_append(plan, &n, writers[i], CRC_VISIBLE, layout,
                               gate ? CRC_AFTER : CRC_BEFORE, phase, 0);
            }
            if (compact)
                continue;
            for (unsigned i = 0; i < sizeof taps / sizeof *taps; ++i) {
                const unsigned role = taps[i] == CRC_IDLE ? CRC_SP_ONLY : CRC_JOINT;
                for (unsigned j = 0; j < sizeof crc_taps; ++j)
                    crc_append(plan, &n, taps[i], role, layout, delay, phase, crc_taps[j]);
            }
            crc_append(plan, &n, CRC_LW, CRC_INCUMBENT, layout, delay, phase, 0);
            crc_append(plan, &n, CRC_SW, CRC_INCUMBENT, layout, delay, phase, 0);
        }
    }
    return n;
}

/* These bands apply to the dependent return in the fixed runner.
   SP BUSY and local-word checks are independent observations. */
static bool crc_solo_time(const struct crc_row *solo)
{
    static const struct { uint8_t lo, hi; } bands[] = {
        [CRC_LW] = {44, 46}, [CRC_D_MISS] = {45, 48}, [CRC_D_HIT] = {13, 13},
        [CRC_I_MISS] = {58, 61}, [CRC_I_HIT] = {16, 16}, [CRC_SW] = {13, 13},
        [CRC_WB] = {23, 23}, [CRC_VICTIM] = {45, 48}, [CRC_WB_CLEAN] = {17, 17},
    };
    return accu_timing_in_range(solo->cpu_clocks, bands[solo->operation].lo, bands[solo->operation].hi);
}

static unsigned crc_grade(void)
{
    const struct crc_row *solo[2][2][CRC_OPERATIONS] = {0};
    const struct crc_row *peer[2][2] = {0};
    unsigned flags = 0;
    for (unsigned i = 0; i < CRC_REPORT.count; ++i) {
        const struct crc_row *const r = &CRC_REPORT.rows[i];
        const unsigned late = r->delay == CRC_LATE;
        if (r->role == CRC_CPU_ONLY)
            solo[r->layout][late][r->operation] = r;
        if (r->role == CRC_SP_ONLY && !r->tap)
            peer[r->layout][late] = r;
    }
    for (unsigned i = 0; i < CRC_REPORT.count; ++i) {
        struct crc_row *const r = &CRC_REPORT.rows[i];
        if (r->role != CRC_JOINT || r->tap)
            continue;
        const bool late = r->delay == CRC_LATE;
        const struct crc_row *const cpu = solo[r->layout][late][r->operation];
        const struct crc_row *const rsp = peer[r->layout][late];
        if (!cpu || !rsp || cpu->phase != r->phase || rsp->phase != r->phase ||
            cpu->open_clocks != r->open_clocks || rsp->open_clocks != r->open_clocks) {
            r->flags |= CRC_BAD_PHASE;
            flags |= r->flags;
            continue;
        }
        const bool refill = r->operation == CRC_LW || r->operation == CRC_D_MISS ||
                            r->operation == CRC_I_MISS || r->operation == CRC_VICTIM;
        const bool sp_delayed = !late && (refill || r->operation == CRC_WB);
        if (rsp->polls != 2 || r->polls != rsp->polls + sp_delayed)
            r->flags |= CRC_BAD_CONTROL;
        const int delta = (int)r->cpu_clocks - (int)cpu->cpu_clocks;
        const int min = refill ? (late ? 7 : -1) : 0;
        const int max = refill ? (late ? 13 : 1) : 0;
        const bool solo_ok = crc_solo_time(cpu);
        const bool contrast_ok = accu_timing_in_range(delta, min, max);
        if (!solo_ok || !contrast_ok)
            r->flags |= CRC_BAD_TIME;
        flags |= r->flags;
    }
    return flags;
}

static void crc_capture(struct accu_result *result)
{
    CRC_REPORT.elapsed = TICKS_READ() - CRC_REPORT.elapsed;
    accu_probe_capture(CRC_ID, &CRC_REPORT, offsetof(struct crc_packet, rows) +
                       CRC_REPORT.count * sizeof(struct crc_row));
}

static void crc_run(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC || get_memory_size() != 0x800000) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    const unsigned profile = accu_test_argument();
    const unsigned bytes = 4 * (crc_end - crc_image);
    const uint32_t entry = TICKS_READ();
    struct crc_plan plan[CRC_CAPACITY];
    const unsigned n = crc_plan(plan, !profile);

    /* The DPC-derived Count reference fixes the release residue. A
       separate rising RI BANK bracket and clean primers establish the
       row history. RI is sampled again only after the terminal BREAK. */
    CRC_REPORT = (struct crc_packet){
        .magic = CRC_MAGIC, .version = 2, .stride = sizeof(struct crc_row),
        .expected = n, .profile = profile, .elapsed = entry,
        .code = CRC_CODE, .cpu_release = crc_pc(crc_release), .cpu_operation = crc_pc(crc_operation),
        .cpu_close = crc_pc(crc_close), .live = (uintptr_t)&CRC_LIVE,
        .rsp_release = PCR_RSP_START, .rsp_offer = RSP_PC(accu_short_packet_rsp_offer),
        .rsp_break = RSP_PC(accu_short_packet_rsp_break),
    };
    accu_after_cleanup(crc_capture);
    if (n > CRC_CAPACITY || bytes > CRC_CODE_BYTES || RSP_PC(accu_short_packet_rsp_end) > 4096 ||
        accu_refresh_devices_busy() || !accu_guard_rcp_origin(&CRC_REPORT.origin)) {
        CRC_REPORT.flags = CRC_BAD_SETUP;
        goto done;
    }
    if (!accu_probe_claim_rdp_sp_video(result))
        return;
    if (!accu_probe_quiet_ntsc_video()) {
        CRC_REPORT.flags = CRC_BAD_SETUP;
        goto done;
    }
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    *mi_mask = 0x556;
    CRC_REPORT.ri = *ri;
    CRC_REPORT.beam = vi[4];
    CRC_REPORT.vi_control = vi[0];
    CRC_REPORT.vi_h_start = vi[9];
    CRC_REPORT.vi_v_start = vi[10];
    CRC_REPORT.bank_status = *bank_status;
    CRC_REPORT.mi_version = *mi_version;
    if ((CRC_REPORT.vi_control & 3) || CRC_REPORT.vi_h_start || CRC_REPORT.vi_v_start != 0x03ff0000u) {
        CRC_REPORT.flags = CRC_BAD_SETUP;
        goto done;
    }
    accu_install_code((void *)(uintptr_t)CRC_CODE, crc_image, bytes);
    for (unsigned i = 0; i < (unsigned)(accu_short_packet_rsp_end - accu_short_packet_rsp); ++i)
        imem[PCR_RSP_START / 4 + i] = accu_short_packet_rsp[i];
    dma_barrier();

    for (unsigned i = 0; i < n; ++i) {
        const struct crc_plan *const p = &plan[profile == CRC_REVERSE ? n - 1 - i : i];
        struct crc_row *const r = &CRC_REPORT.rows[CRC_REPORT.count++];
        *r = (struct crc_row){.operation = p->operation, .role = p->role,
            .layout = p->layout, .delay = p->delay, .phase = p->phase, .tap = p->tap};
        crc_visit(r);
        CRC_REPORT.flags |= r->flags;
        if (r->flags & CRC_BAD_SETUP)
            break;
    }

    if (!CRC_REPORT.flags)
        CRC_REPORT.flags = crc_grade();
done:
    if (CRC_REPORT.count != CRC_REPORT.expected && !CRC_REPORT.flags)
        CRC_REPORT.flags = CRC_BAD_SETUP;
    accu_exact_scored(result, CRC_REPORT.flags, CRC_BAD_TIME);
}
