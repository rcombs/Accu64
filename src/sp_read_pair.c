#include "memory_map.h"
#include "probe_capture.h"
#include "probe_devices.h"
#include "rdram_fixtures.h"
#include "scratch_code.h"
#include "sp_read_pair_layout.h"
#include "sp_row_edge_layout.h"
#include "sp_row_width_layout.h"

#include <libdragon.h>
#include <stddef.h>

enum {
    TEST_ID = 1539, MAGIC = 0x53524731, /* SRG1 */
    SOURCE = RWS_SOURCE, LOCAL = RWE_SCALAR_LOCAL, MAX_BYTES = 208,
    DISJOINT = 0x740, PARKED = 0x500000, GUARD = 0x71c5f893,
    MI_SP = 1, MI_DP = 0x20, DPC_BUSY = 0x752,
    BAD_SETUP = 1, BAD_CLOCK = 2, BAD_SP = 4, BAD_DATA = 8, BAD_TAP = 16,
    PER_VISIT_CAPACITY = 1636, BUSY_OPEN = 80, BUSY_MARGIN = 2,
};
enum { SCALAR, DRY, OFFER_BEFORE, OFFER_AFTER, BUSY, DATA, LOCAL_LW, POLL6, POLL8, USE_NOP, USE_DATA, USE_LOCAL };

struct aperture {
    uint32_t release_lo, release_hi, negative_lo, negative_hi, positive_lo, positive_hi;
};

struct row {
    uint16_t bytes, offset;
    uint8_t phase, kind, slot, visit;
    struct aperture clock;
    uint32_t flags, ri_before, ri_after, cause, value, polls, payload, guards, dram;
    uint16_t status, pc, mem, rd, beam;
    uint8_t raw, ack;
};

struct packet {
    uint32_t magic, version, count, completed, flags, stride, per_visit;
    uint32_t cpu_pc, cpu_bytes, release_pc, rsp_start, setup_pc, late_pc, break_pc;
    uint32_t source, local, primer, primer_local, disjoint, parked, vi[8];
    struct row rows[2 * PER_VISIT_CAPACITY];
};

extern const uint32_t accu_srg_cpu[], accu_srg_cpu_end[], accu_srg_release[];
extern const uint32_t accu_srg_rsp[], accu_srg_setup[], accu_srg_late[], accu_srg_break[], accu_srg_rsp_end[];

static const unsigned widths[] = {56, 64, 72, 80, 88, 120, 128, 136, 144, 152, 160, 168, 200, 208};
/* Apertures from the wider console pilot. One-shot endpoints remain open if a
 * different engine places the transition outside the dense part of the sweep. */
static const unsigned busy_center[] = {21, 23, 23, 25, 25, 29, 31, 36, 36, 36, 38, 38, 42, 44};
static const unsigned head_slots[] = {3, 16, 17, 18, 19, 20, 21, 22, 80};
static const unsigned first_slots[] = {3, 22, 23, 24, 25, 26, 27, 28, 29, 30, 80};
static const unsigned seam_slots[] = {3, 29, 30, 31, 32, 33, 34, 35, 36, 37, 38, 39, 42, 80};
static const unsigned late_slots[] = {3, 35, 38, 40, 41, 42, 43, 44, 45, 46, 48, 54, 80};
static const unsigned local_slots[] = {8, 16, 24, 40};

static volatile uint32_t *const sp = (void *)0xa4040000;
static volatile uint32_t *const dmem = (void *)0xa4000000;
static volatile uint32_t *const imem = (void *)0xa4001000;
static volatile uint32_t *const pc = (void *)0xa4080000;
static volatile uint32_t *const dp = (void *)0xa4100000;
static volatile uint32_t *const vi = (void *)0xa4400000;
static volatile uint32_t *const mi_mask = (void *)0xa430000c;
static volatile const uint32_t *const mi = (void *)0xa4300008;
static volatile const uint32_t *const ri = (void *)0xa4700010;

#define RSP_PC(symbol) (SRG_RSP_START + 4 * ((symbol) - accu_srg_rsp))
#define REPORT (*(struct packet *)ACCU_SCRATCH(probe_packet))

_Static_assert(sizeof(struct aperture) == 24 && sizeof(struct row) == 80 &&
    offsetof(struct packet, rows) == 112 && sizeof REPORT + 64 <= ACCU_probe_packet_BYTES,
    "SRG1 packet layout");
_Static_assert((SOURCE - 32) / 2048 == (SOURCE + MAX_BYTES - 1) / 2048 &&
    LOCAL + MAX_BYTES + 4 < 4096 && DISJOINT + 4 < LOCAL &&
    SRG_PRIMER_LOCAL + 16 < DISJOINT,
    "same-page predecessor and independent local ranges");

static inline void fence(void)
{
    __asm__ volatile("sync" ::: "memory");
}

static uint32_t old_word(unsigned index)
{
    return 0x21436587u ^ (index * 0x01010307u);
}

static uint32_t new_word(unsigned index)
{
    return ~old_word(index);
}

static uint32_t hash_word(uint32_t hash, uint32_t word)
{
    return (hash ^ word) * 16777619;
}

static bool parked(void)
{
    return dp[0] == PARKED && dp[1] == PARKED && dp[2] == PARKED && !(dp[3] & DPC_BUSY);
}

static bool configure(void)
{
    volatile const uint32_t *const ai = (void *)0xa4500000;
    volatile const uint32_t *const pi = (void *)0xa4600010;
    volatile const uint32_t *const si = (void *)0xa4800018;
    if (!accu_probe_quiet_ntsc_video() || ai[1] || (ai[3] & 0xc0000000u) || ((*pi | *si) & 3))
        return false;
    *mi_mask = 0x556; /* Cause.IP2 sees SP only. */
    dp[0] = PARKED;
    dp[1] = PARKED;
    fence();
    const uint32_t start = TICKS_READ();
    while (!parked() && TICKS_READ() - start < TICKS_FROM_MS(3)) {}
    return parked() && *mi_mask == MI_SP && !(vi[0] & 3);
}

static void seed_source(void)
{
    void *const cached = (void *)(uintptr_t)(0x80000000 | (SOURCE - 32));
    volatile uint32_t *const words = UncachedAddr(cached);
    data_cache_hit_writeback_invalidate(cached, 32 + MAX_BYTES);
    for (unsigned i = 0; i < 4; ++i)
        words[i] = GUARD ^ i;
    for (unsigned i = 0; i < MAX_BYTES / 4; ++i)
        words[8 + i] = new_word(i);
    fence();
}

static uint32_t branch(unsigned from, unsigned to, uint32_t opcode)
{
    return opcode | ((to - from - 1) & 0xffff);
}

static bool early_use(const struct row *r)
{
    return r->kind >= USE_NOP;
}

static void install_worker(const struct row *r)
{
    for (unsigned i = 0; i < accu_srg_rsp_end - accu_srg_rsp; ++i)
        imem[SRG_RSP_START / 4 + i] = accu_srg_rsp[i];
    volatile uint32_t *const slots = imem + RSP_PC(accu_srg_setup) / 4;
    const unsigned offer = 2 + r->phase;
    const unsigned tap = offer + r->slot;
    const unsigned late = (accu_srg_late - accu_srg_setup);
    slots[offer - 2] = 0x40920000; /* MTC0 s2, MEM_ADDR */
    slots[offer - 1] = 0x40900800; /* MTC0 s0, DRAM_ADDR */
    if (r->kind != DRY)
        slots[offer] = 0x40911000; /* MTC0 s1, RD_LEN */
    switch (r->kind) {
    case OFFER_BEFORE:
    case OFFER_AFTER:
        slots[offer + (r->kind == OFFER_AFTER)] = 0x0000000d;
        break;
    case BUSY:
    case DATA:
    case LOCAL_LW:
        slots[tap] = r->kind == BUSY ? 0x40093000 : 0x8c090000 | r->offset;
        slots[tap + 1] = 0x01204821; /* ADDU t1,t1,zero, immediately consuming the value. */
        break;
    case USE_NOP:
    case USE_DATA:
    case USE_LOCAL:
        if (r->kind != USE_NOP)
            slots[tap] = 0x8c090000 | r->offset;
        /* The sign-dependent branch and its two BREAKs use equal instruction
         * counts. The captured PC identifies which sign became usable. */
        slots[tap + 1] = branch(tap + 1, tap + 4, 0x05210000); /* BGEZ t1 */
        slots[tap + 3] = slots[tap + 4] = 0x0000000d;
        break;
    case POLL6:
    case POLL8:
        slots[tap] = 0x40093000; /* MFC0 t1, BUSY */
        slots[tap + 1] = 0x256b0001; /* ADDIU t3,t3,1, independent of the read. */
        slots[tap + 2] = branch(tap + 2, late, 0x11200000); /* BEQ t1,zero */
        const unsigned back = tap + (r->kind == POLL6 ? 4 : 6);
        slots[back] = branch(back, tap, 0x10000000);
        break;
    }
    fence();
}

static bool measure_data(struct row *r)
{
    const bool live = r->kind != DRY && r->kind != OFFER_BEFORE;
    const unsigned copied = live ? r->bytes / 4 : 0;
    volatile const uint32_t *const local = dmem + LOCAL / 4;
    volatile const uint32_t *const primer = dmem + SRG_PRIMER_LOCAL / 4;
    bool good = true;
    r->payload = r->guards = 2166136261u;
    for (unsigned i = 0; i < MAX_BYTES / 4; ++i) {
        const uint32_t word = local[i];
        r->payload = hash_word(r->payload, word);
        good &= word == (i < copied ? new_word(i) : old_word(i));
    }
    const uint32_t guards[] = {local[-1], local[MAX_BYTES / 4], dmem[DISJOINT / 4],
        primer[0], primer[1], primer[2], primer[3]};
    for (unsigned i = 0; i < sizeof guards / sizeof *guards; ++i) {
        r->guards = hash_word(r->guards, guards[i]);
        good &= guards[i] == (i < 3 ? GUARD : GUARD ^ (i - 3));
    }
    return good;
}

static bool valid_tap(const struct row *r)
{
    if (r->kind == BUSY)
        return r->value <= 1 && r->polls == 0;
    if (r->kind == POLL6 || r->kind == POLL8)
        return r->value == 0 && r->polls > 0 && r->polls < 112;
    if (r->kind == LOCAL_LW)
        return r->value == GUARD && r->polls == 0;
    if (r->kind == DATA) {
        const unsigned byte = r->offset - LOCAL;
        const uint32_t old = old_word(byte / 4);
        const uint32_t difference = r->value ^ old;
        for (unsigned shift = 0; shift < 32; shift += 8) {
            const unsigned part = difference >> shift & 255;
            if (part && (byte >= r->bytes || part != 255))
                return false;
        }
        return r->polls == 0;
    }
    return r->value == 0 && r->polls == 0;
}

static unsigned break_pc(const struct row *r)
{
    const unsigned offer = RSP_PC(accu_srg_setup) + 4 * (2 + r->phase);
    if (r->kind == OFFER_BEFORE || r->kind == OFFER_AFTER)
        return offer + 4 * (1 + (r->kind == OFFER_AFTER));
    if (early_use(r))
        return offer + 4 * (r->slot + 5);
    return RSP_PC(accu_srg_break) + 4;
}

static void capture(struct row *r, void *code)
{
    if ((sp[5] | sp[6]) || (*mi & (MI_SP | MI_DP))) {
        r->flags = BAD_SETUP;
        return;
    }
    sp[4] = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_BROKE | SP_WSTATUS_CLEAR_INTR |
        SP_WSTATUS_CLEAR_SSTEP | SP_WSTATUS_SET_INTR_BREAK;
    *pc = SRG_RSP_START;
    dmem[SRG_ARG_SOURCE / 4] = SOURCE;
    dmem[SRG_ARG_LENGTH / 4] = r->bytes - 1;
    dmem[SRG_ARG_TARGET / 4] = LOCAL;
    dmem[SRG_RESULT / 4] = dmem[SRG_POLLS / 4] = 0;
    volatile uint32_t *const local = dmem + LOCAL / 4;
    local[-1] = local[MAX_BYTES / 4] = dmem[DISJOINT / 4] = GUARD;
    for (unsigned i = 0; i < MAX_BYTES / 4; ++i)
        local[i] = old_word(i);
    for (unsigned i = 0; i < 4; ++i)
        dmem[SRG_PRIMER_LOCAL / 4 + i] = 0;
    install_worker(r);
    r->beam = vi[4];
    r->ri_before = *ri;

    typedef uint32_t (*sampler)(struct aperture *, const void *);
    r->cause = ((sampler)(uintptr_t)code)(&r->clock, code);

    /* Even a BREAK immediately after the offer may leave the DMA in flight. */
    const uint32_t start = TICKS_READ();
    while (TICKS_READ() - start < 256) {}
    r->raw = *mi;
    r->status = sp[4];
    r->pc = *pc & 0xffc;
    r->mem = sp[0];
    r->dram = sp[1];
    r->rd = sp[2];
    r->ri_after = *ri;
    sp[4] = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_BROKE | SP_WSTATUS_CLEAR_INTR;
    fence();
    r->ack = *mi;
    r->value = dmem[SRG_RESULT / 4];
    r->polls = dmem[SRG_POLLS / 4];

    const unsigned expected_pc = break_pc(r);
    if (!(r->cause & 0x400) || (r->raw & (MI_SP | MI_DP)) != MI_SP || (r->ack & (MI_SP | MI_DP)) ||
        r->clock.release_hi - r->clock.release_lo >= 64 ||
        r->clock.positive_hi - r->clock.release_hi >= SRG_CPU_LIMIT)
        r->flags |= BAD_CLOCK;
    const bool alternate = r->kind == USE_DATA && r->pc == expected_pc - 4;
    if ((r->status & 15) != 3 || (r->pc != expected_pc && !alternate) || r->rd != 0xff8)
        r->flags |= BAD_SP;
    if (r->kind == DRY || r->kind == OFFER_BEFORE) {
        if ((r->mem != LOCAL && r->mem != SRG_PRIMER_LOCAL + 16) ||
            (r->dram != SOURCE && r->dram != SOURCE - 16))
            r->flags |= BAD_SP;
    } else if (r->mem != LOCAL + r->bytes || r->dram != SOURCE + r->bytes) {
        r->flags |= BAD_SP;
    }
    if (!measure_data(r))
        r->flags |= BAD_DATA;
    if (!valid_tap(r))
        r->flags |= BAD_TAP;
    if (!(r->ri_before & r->ri_after & 0x20000) || !parked() || (vi[0] & 3))
        r->flags |= BAD_SETUP;
}

static void add(struct packet *p, unsigned bytes, unsigned phase, unsigned kind, unsigned slot, unsigned offset)
{
    if (p->per_visit == PER_VISIT_CAPACITY) {
        p->flags |= BAD_SETUP;
        return;
    }
    p->rows[p->per_visit++] = (struct row){.bytes = bytes, .offset = offset, .phase = phase, .kind = kind, .slot = slot};
}

static void data_plan(struct packet *p, unsigned bytes, unsigned phase, unsigned pair)
{
    const unsigned *slots = first_slots;
    size_t count = sizeof first_slots / sizeof *first_slots;
    if (bytes >= 200) {
        slots = late_slots;
        count = sizeof late_slots / sizeof *late_slots;
    } else if (bytes >= 120) {
        slots = seam_slots;
        count = sizeof seam_slots / sizeof *seam_slots;
    }
    for (unsigned i = 0; i < sizeof head_slots / sizeof *head_slots; ++i)
        add(p, bytes, phase, DATA, head_slots[i], LOCAL);
    const unsigned offsets[] = {pair, pair + 8, bytes - 4};
    for (unsigned i = 0; i < sizeof offsets / sizeof *offsets; ++i) {
        const unsigned offset = offsets[i];
        if (offset >= bytes) {
            add(p, bytes, phase, DATA, 3, LOCAL + offset);
            add(p, bytes, phase, DATA, 80, LOCAL + offset);
        } else {
            for (unsigned j = 0; j < count; ++j)
                add(p, bytes, phase, DATA, slots[j], LOCAL + offset);
        }
    }
}

static void plan(struct packet *p)
{
    for (unsigned i = 0; i < sizeof widths / sizeof *widths; ++i) {
        const unsigned bytes = widths[i];
        const unsigned pair = bytes < 120 ? 56 : bytes < 200 ? 120 : 184;
        const bool two_data_phases = bytes == 80 || bytes == 136 || bytes == 208;
        for (unsigned phase = 0; phase < 2; ++phase) {
            for (unsigned kind = SCALAR; kind <= OFFER_AFTER; ++kind)
                add(p, bytes, phase, kind, 0, 0);
            add(p, bytes, phase, BUSY, 1, 0);
            add(p, bytes, phase, BUSY, bytes / 8 + 1, 0);
            for (unsigned slot = busy_center[i] - 5; slot <= busy_center[i] + 6; ++slot)
                add(p, bytes, phase, BUSY, slot, 0);
            add(p, bytes, phase, BUSY, BUSY_OPEN, 0);
            for (unsigned j = 0; j < sizeof local_slots / sizeof *local_slots; ++j)
                add(p, bytes, phase, LOCAL_LW, local_slots[j], DISJOINT);
            for (unsigned kind = POLL6; kind <= POLL8; ++kind)
                for (unsigned start = 1; start <= 3; start += 2)
                    add(p, bytes, phase, kind, start, 0);
            if (!phase || two_data_phases)
                data_plan(p, bytes, phase, pair);
            if (two_data_phases) {
                for (unsigned slot = busy_center[i] - 1; slot <= busy_center[i] + 1; ++slot) {
                    add(p, bytes, phase, USE_NOP, slot, 0);
                    add(p, bytes, phase, USE_DATA, slot, LOCAL + pair + 8);
                    add(p, bytes, phase, USE_LOCAL, slot, DISJOINT);
                }
                for (unsigned offset = pair + 4; offset <= pair + 12; offset += 8) {
                    add(p, bytes, phase, DATA, 3, LOCAL + offset);
                    for (unsigned slot = busy_center[i] - 3; slot <= busy_center[i] + 1; ++slot)
                        add(p, bytes, phase, DATA, slot, LOCAL + offset);
                    add(p, bytes, phase, DATA, BUSY_OPEN, LOCAL + offset);
                }
            }
        }
    }
    p->count = p->per_visit * 2;
}

static void score_middle(struct accu_result *result, unsigned samples[4], unsigned center)
{
    for (unsigned i = 1; i < 4; ++i) {
        const unsigned sample = samples[i];
        unsigned j = i;
        while (j && samples[j - 1] > sample) {
            samples[j] = samples[j - 1];
            --j;
        }
        samples[j] = sample;
    }
    /* Keep both middle endpoints in scalar slots. The outer endpoints and
     * their RI snapshots remain in the raw packet, including refresh tails. */
    accu_timing_check(result, samples[1], center - BUSY_MARGIN, center + BUSY_MARGIN);
    accu_timing_check(result, samples[2], center - BUSY_MARGIN, center + BUSY_MARGIN);
}

static void score_busy(struct accu_result *result, const struct packet *p)
{
    for (unsigned i = 0; i < sizeof widths / sizeof *widths; ++i) {
        unsigned first_low[4] = {BUSY_OPEN + 1, BUSY_OPEN + 1, BUSY_OPEN + 1, BUSY_OPEN + 1};
        unsigned after_high[4] = {1, 1, 1, 1};
        for (unsigned n = 0; n < p->completed; ++n) {
            const struct row *const r = &p->rows[n];
            if (r->kind != BUSY || r->bytes != widths[i])
                continue;
            const unsigned arm = 2 * r->visit + r->phase;
            if (r->value && r->slot >= after_high[arm])
                after_high[arm] = r->slot + 1;
            if (!r->value && r->slot < first_low[arm])
                first_low[arm] = r->slot;
        }
        score_middle(result, first_low, busy_center[i]);
        score_middle(result, after_high, busy_center[i]);
    }
}

static void read_pair(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC || get_memory_size() != 0x800000) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_rdp_sp_video(result))
        return;

    const uint32_t status = C0_STATUS();
    C0_WRITE_STATUS(status & ~1u);
    void *const cpu = ACCU_SCRATCH(cache_pressure_code);
    struct packet *const p = &REPORT;
    *p = (struct packet){
        .magic = MAGIC, .version = 1, .stride = sizeof(struct row),
        .cpu_pc = (uintptr_t)cpu, .cpu_bytes = 4 * (accu_srg_cpu_end - accu_srg_cpu),
        .release_pc = (uintptr_t)cpu + 4 * (accu_srg_release - accu_srg_cpu),
        .rsp_start = SRG_RSP_START, .setup_pc = RSP_PC(accu_srg_setup), .late_pc = RSP_PC(accu_srg_late),
        .break_pc = RSP_PC(accu_srg_break), .source = SOURCE, .local = LOCAL, .primer = SOURCE - 32,
        .primer_local = SRG_PRIMER_LOCAL, .disjoint = DISJOINT, .parked = PARKED,
    };
    plan(p);
    if (p->flags || p->cpu_bytes > ACCU_cache_pressure_code_BYTES ||
        RSP_PC(accu_srg_rsp_end) > 4096 || !configure()) {
        p->flags = BAD_SETUP;
    } else {
        const unsigned regs[] = {0, 2, 5, 6, 7, 8, 9, 10};
        for (unsigned i = 0; i < sizeof regs / sizeof *regs; ++i)
            p->vi[i] = vi[regs[i]];
        accu_install_code(cpu, accu_srg_cpu, p->cpu_bytes);
        seed_source();
        for (unsigned i = 0; i < p->count; ++i) {
            struct row *const r = &p->rows[i];
            if (i >= p->per_visit) {
                const struct row *const original = &p->rows[p->count - 1 - i];
                *r = (struct row){.bytes = original->bytes, .offset = original->offset,
                    .phase = original->phase, .kind = original->kind, .slot = original->slot, .visit = 1};
            }
            ++p->completed;
            capture(r, cpu);
            p->flags |= r->flags;
            if (r->flags & (BAD_SETUP | BAD_CLOCK | BAD_SP))
                break;
        }
    }
    C0_WRITE_STATUS(status);
    accu_probe_capture(TEST_ID, p, offsetof(struct packet, rows) + p->completed * sizeof(struct row));
    accu_exact(result, p->flags, 0);
    if (!p->flags) {
        accu_exact(result, p->completed, p->count);
        if (p->completed == p->count)
            score_busy(result, p);
    }
}

ACCU_TEST_TABLE(accu_sp_read_pair_tests) = {
    ACCU_ON_DEMAND(TEST_ID, "sp.read-pair-granularity", read_pair,
                   .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI),
    {0},
};
