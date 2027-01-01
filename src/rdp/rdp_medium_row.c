#include "probe_capture.h"
#include "probe_devices.h"
#include "rdp_medium_row_layout.h"
#include "rdp_test.h"
#include "scratch_code.h"

#include <rdk.h>
#include <string.h>

#define MED_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.3.medium_row")))
#define MED_DATA __attribute__((section(".rodata.accu64.after_scopes.final.3.medium_row")))

enum {
    MAGIC = 0x4d524831, CONTINUATION_MAGIC = 0x4d524331, PAIR_MAGIC = 0x4d524832, /* MRH1, MRC1, MRH2 */
    VISITS = 2, PAGE = 0x800, NOT_SEAM = 0x3e0, SEAM = 0x7e0, MAX_BYTES = 200,
};
enum { READ_72, READ_200, WRITE_112, SHAPES };
enum { QUIET, MAPPED, DP_BEFORE, SP_BEFORE };
enum {
    BEFORE_OFFER, AFTER_OFFER, BREAK, RSP_HEAD, RSP_TAIL, RSP_BUSY, RSP_DRAM,
    CPU_HEAD, CPU_TAIL, CPU_SHAM, CPU_CURRENT,
    PAIR_BRACKET, PAIR_POST, PAIR_TAIL, PAIR_BUSY, PAIR_SHAM,
};
enum {
    BAD_SETUP = 1, BAD_APERTURE = 2, BAD_SP = 4, BAD_PAYLOAD = 8, BAD_DP = 16,
    BAD_ACK = 32, BAD_WORD = 64,
    MI_SP = 1, RI_REFRESH = 0xa4700010u, DMA_FLAGS = SP_STATUS_DMA_BUSY | SP_STATUS_DMA_FULL,
    DPC_ACTIVE = 0x742, PARK_TAG = 0x2bc1,
    SETTLED_SLOT = 160, SETTLED_AGE = 208,
};
#define CPU_SP_IP2 0x400u
#define SEED_RAM UINT32_C(0x76c44d23)
#define SEED_LOCAL UINT32_C(0x1cdf52a9)

static const uint8_t sizes[] MED_DATA = {72, 200, 112};
static const uint8_t slots[] MED_DATA = {4, 8, 12, 14, 16, 18, 20, 22, 24, 28, 32, 36,
                                         44, 52, 56, 64, 96, SETTLED_SLOT};
static const uint8_t cpu_ages[] MED_DATA = {24, 30, 34, 38, 42, 46, 50, 54, 58, 62, 66, 72,
                                             80, 92, 112, 144, SETTLED_AGE};
static const uint8_t order_slots[] MED_DATA = {12, 20, 28, 40, 56, 80, SETTLED_SLOT};
static const uint8_t continuation_ages[] MED_DATA = {
    24, 30, 32, 34, 36, 38, 42, 78, 80, 82, 88, 90, 92, 94, 204, 208, 212,
};
static const uint8_t continuation_slots[] MED_DATA = {16, 20, 22, 28, 48, 56, 60, 64, 72};
static const uint8_t pair_kinds[] MED_DATA = {
    RSP_TAIL, RSP_BUSY, PAIR_BRACKET, PAIR_POST, PAIR_TAIL, PAIR_BUSY, PAIR_SHAM,
};

enum {
    ANCHORS = 5, LOCAL_ROWS = 4 * sizeof slots, WRITE_ROWS = 2 * sizeof slots + 3 * sizeof cpu_ages,
    QUIET_ROWS = 4 * (ANCHORS + LOCAL_ROWS) + 2 * (ANCHORS + WRITE_ROWS),
    MAPPED_ROWS = ANCHORS + LOCAL_ROWS + sizeof cpu_ages,
    ORDER_ROWS = ANCHORS + 4 * sizeof order_slots + sizeof cpu_ages,
    PER_VISIT = QUIET_ROWS + MAPPED_ROWS + 2 * ORDER_ROWS + sizeof cpu_ages,
    ROWS = VISITS * PER_VISIT,
    CONTINUATION_CELLS = 3 + 3 * sizeof continuation_slots + sizeof continuation_ages,
    CONTINUATION_PER_VISIT = 2 * CONTINUATION_CELLS,
    CONTINUATION_ROWS = VISITS * CONTINUATION_PER_VISIT,
    FIRST_PAIR_SLOT = 24, LAST_PAIR_SLOT = 32, DRY_PAIR_SLOT = 28,
    PAIR_CUTS = LAST_PAIR_SLOT - FIRST_PAIR_SLOT + 2,
    PAIR_PLACEMENT_ROWS = ANCHORS + PAIR_CUTS * sizeof pair_kinds + 3,
    PAIR_PER_VISIT = 2 * PAIR_PLACEMENT_ROWS,
    PAIR_ROWS = VISITS * PAIR_PER_VISIT,
};

struct span { uint32_t lo, hi; };
struct medium_plan {
    uint32_t dpc_end, cpu_age, address, cause;
};
struct medium_clock {
    struct span release, end, tap, negative;
    uint32_t value;
};
struct medium_work {
    struct medium_plan plan;
    struct medium_clock clock;
};
struct medium_key {
    uint32_t shape, split, peer, kind, cut, repeats;
};
struct medium_row {
    uint32_t sequence, flags, visit;
    struct medium_key key;
    uint32_t source, bytes, before_status, vi_control, vi_h, vi_v, vi_beam, ri_before, ri_after;
    struct medium_clock clock;
    struct span dp_offer, dp_drain;
    uint32_t sample, sp_status, sp_pc, sp_mem, sp_dram, sp_rd, sp_wr, sp_rows_left;
    uint32_t raw_sp, raw_dp, ack, current, dpc_status;
    uint32_t ram_hash, local_hash;
};
struct medium_packet {
    uint32_t magic, version, count, complete, flags, stride;
    uint32_t local, offer_pc, probe_pc, cpu_pc, cpu_read, cpu_dpc, commands, command_end;
    struct medium_row row[];
};
struct medium_pair {
    uint32_t first, last;
};
#define report (*(struct medium_packet *)ACCU_SCRATCH(probe_packet))
#define work (*(struct medium_work *)ACCU_SCRATCH(medium_clock))
_Static_assert(sizeof report + ROWS * sizeof(struct medium_row) <= ACCU_probe_packet_BYTES,
               "Medium DMA sweeps fit the scope mailbox");
_Static_assert(sizeof report + PAIR_ROWS * (sizeof(struct medium_row) + sizeof(struct medium_pair)) <=
               ACCU_probe_packet_BYTES, "Paired medium DMA observations fit the scope mailbox");
_Static_assert(sizeof work <= ACCU_medium_clock_BYTES && sizeof sizes == SHAPES, "Medium DMA work layout");
_Static_assert(offsetof(struct medium_clock, value) == MEDIUM_CLOCK_VALUE &&
               offsetof(struct medium_work, clock) == 16, "Installed medium DMA clock layout");
_Static_assert(NOT_SEAM + MAX_BYTES < PAGE && SEAM + MAX_BYTES < ACCU_medium_rows_BYTES,
               "Contained and crossing layouts share the same backing");
_Static_assert(MEDIUM_LOCAL + MAX_BYTES + 4 < 4096, "Medium DMA DMEM guards");

extern const uint32_t accu_medium_rsp[], accu_medium_rsp_end[], accu_medium_offer[];
extern const uint32_t accu_medium_pre[], accu_medium_post[], accu_medium_probe[], accu_medium_signal[], accu_medium_drain[];
extern const uint32_t accu_medium_cpu[], accu_medium_cpu_end[], accu_medium_cpu_read[], accu_medium_cpu_dpc[];
extern const uint32_t accu_medium_pair_tail[], accu_medium_pair_end[];

static volatile uint32_t *const sp = (void *)0xa4040000u, *const sp_pc = (void *)0xa4080000u;
static volatile uint32_t *const imem = (void *)(0xa4001000u + MEDIUM_RSP_ENTRY);
static volatile uint32_t *const dmem = (void *)0xa4000000u, *const vi = (void *)0xa4400000u;
static volatile uint32_t *const mi = (void *)0xa4300008u;
static volatile uint32_t *const mask = (void *)0xa430000cu;

static inline void fence(void)
{
    __asm__ volatile("sync" ::: "memory");
}

static inline uint32_t reg(uint32_t address)
{
    return *(volatile uint32_t *)(uintptr_t)address;
}

static inline uint32_t tag(uint32_t seed, int word)
{
    return seed ^ ((uint32_t)word * UINT32_C(0x39cb76f1));
}

static inline bool paired_kind(unsigned kind)
{
    return kind >= PAIR_BRACKET;
}

static inline bool cpu_kind(unsigned kind)
{
    return kind >= CPU_HEAD && kind <= CPU_CURRENT;
}

static MED_CODE bool wait_current(uint32_t end, bool irq, struct span *done)
{
    const uint32_t start = TICKS_READ();
    done->lo = start;
    do {
        const uint32_t before = TICKS_READ();
        if (dpc[2] == end && (!irq || (*mi & MI_DP)) && !(dpc[3] & DPC_ACTIVE)) {
            done->hi = TICKS_READ();
            return true;
        }
        done->lo = before;
    } while (TICKS_READ() - start < TICKS_FROM_MS(20));
    return false;
}

static MED_CODE void mapped_offer(struct medium_row *r)
{
    r->dp_offer.lo = TICKS_READ();
    dpc[1] = report.command_end;
    fence();
    r->dp_offer.hi = TICKS_READ();
}

static MED_CODE bool prime(struct medium_row *r)
{
    sp[4] = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_INTR | SP_WSTATUS_CLEAR_BROKE |
            SP_WSTATUS_CLEAR_SSTEP | SP_WSTATUS_SET_INTR_BREAK |
            SP_WSTATUS_CLEAR_SIG0 | SP_WSTATUS_CLEAR_SIG1;
    sp[0] = MEDIUM_LOCAL;
    sp[1] = r->source;
    fence();
    r->before_status = sp[4];
    if ((r->before_status & (SP_STATUS_HALTED | DMA_FLAGS)) != SP_STATUS_HALTED)
        return false;
    dpc[3] = 0x15; /* RDRAM commands, clear freeze and flush. */
    dpc[0] = report.commands;
    dpc[1] = report.commands;
    fence();
    struct span empty = {0};
    if (!wait_current(report.commands, false, &empty) || (*mi & (MI_SP | MI_DP)))
        return false;
    if (r->key.peer != QUIET) {
        dpc[0] = report.commands;
        fence();
    }
    if (r->key.peer == DP_BEFORE) {
        mapped_offer(r);
        if (!wait_current(report.command_end, true, &r->dp_drain))
            return false;
        r->raw_dp = *mi;
        *(volatile uint32_t *)0xa4300000u = 0x800;
        fence();
        if (*mi & MI_DP)
            return false;
    }
    return true;
}

static MED_CODE void stage(const struct medium_row *r, volatile uint32_t *ram)
{
    volatile uint32_t *const local = dmem + MEDIUM_LOCAL / 4;
    for (int i = -1; i <= MAX_BYTES / 4; ++i) {
        ram[i] = tag(SEED_RAM, i);
        local[i] = tag(SEED_LOCAL, i);
    }
    const unsigned last = MEDIUM_LOCAL + r->bytes - 4;
    const unsigned probe = accu_medium_probe - accu_medium_rsp;
    const unsigned kind = r->key.kind;
    const bool pair = paired_kind(kind);
    const bool pulse = pair || (kind >= RSP_HEAD && kind <= RSP_DRAM);
    dmem[MEDIUM_INPUT / 4] = r->source;
    dmem[MEDIUM_INPUT / 4 + 1] = r->bytes - 1;
    /* The post-offer marker, JR, and its delay slot account for three slots.
       Repeated rows jump directly to the BUSY drain. */
    dmem[MEDIUM_INPUT / 4 + 2] = MEDIUM_RSP_ENTRY +
        4 * (pulse ? probe - (r->key.cut - 4) : (unsigned)(accu_medium_drain - accu_medium_rsp));
    dmem[MEDIUM_INPUT / 4 + 3] = r->key.repeats ? r->key.repeats : 1;
    dmem[MEDIUM_RESULT / 4] = dmem[MEDIUM_RESULT / 4 + 1] = UINT32_MAX;
    imem[accu_medium_pre - accu_medium_rsp] = kind == BEFORE_OFFER ? 0x40892000u : 0;
    imem[accu_medium_offer - accu_medium_rsp] =
        !r->key.repeats ? 0 : 0x40820000u | (r->key.shape == WRITE_112 ? 3u << 11 : 2u << 11);
    imem[accu_medium_post - accu_medium_rsp] = kind == AFTER_OFFER ? 0x408a2000u : 0;
    switch (kind) {
    case RSP_HEAD: imem[probe] = 0x8c0c0000u | MEDIUM_LOCAL; break;
    case RSP_TAIL: imem[probe] = 0x8c0c0000u | last; break;
    case RSP_BUSY: imem[probe] = 0x400c3000u; break;
    case RSP_DRAM: imem[probe] = 0x400c0800u; break;
    default: imem[probe] = 0; break;
    }
    imem[accu_medium_signal - accu_medium_rsp] = pulse ? 0x40882000u : 0;
    if (report.version == 2) {
        /* Keep the old single-observer schedule intact when returning from a
           paired visit. The common offer and local load PCs never move. */
        const unsigned tail = probe + 1;
        const uint32_t *const image = pair ? accu_medium_pair_tail : accu_medium_rsp + tail;
        const uint32_t *const end = pair ? accu_medium_pair_end : accu_medium_rsp_end;
        for (const uint32_t *word = image; word < end; ++word)
            imem[tail + (word - image)] = *word;
        imem[probe - 1] = accu_medium_rsp[probe - 1];
        imem[tail] = pulse ? 0x40882000u : 0;
        if (pair) {
            const uint32_t busy_first = 0x400d3000u; /* MFC0 r13, SP_DMA_BUSY. */
            const uint32_t busy_last = 0x400e3000u;
            imem[probe - 1] = kind == PAIR_BRACKET ? busy_first : 0x00006825u;
            imem[probe] = kind == PAIR_BUSY ? 0x400c3000u : kind == PAIR_SHAM ? 0x00006025u
                                                                          : 0x8c0c0000u | last;
            imem[tail] = kind == PAIR_BRACKET ? busy_last : kind == PAIR_POST ? busy_first : 0x00007025u;
            imem[tail + 1] = kind == PAIR_POST ? busy_last : 0;
            dmem[MEDIUM_BUSY_BEFORE / 4] = dmem[MEDIUM_BUSY_AFTER / 4] = UINT32_MAX;
        }
    }
    *sp_pc = MEDIUM_RSP_ENTRY;
    fence();
}

static MED_CODE unsigned sample_guard(const struct medium_row *r)
{
    unsigned kind = r->key.kind;
    if (kind == CPU_SHAM)
        return r->sample == PARK_TAG ? 0 : BAD_WORD;
    if (kind == CPU_CURRENT)
        return (r->sample - report.commands <= ACCU_medium_commands_BYTES && !(r->sample & 7) &&
                (r->key.peer != QUIET || r->sample == report.commands)) ? 0 : BAD_DP;
    const bool settled = r->key.cut == (kind >= CPU_HEAD ? SETTLED_AGE : SETTLED_SLOT);
    if (kind == RSP_BUSY)
        return r->sample <= (settled || !r->key.repeats ? 0u : 1u) ? 0 : BAD_SP;
    if (kind == RSP_DRAM) {
        const uint32_t end = r->source + r->bytes;
        const uint32_t first = settled ? end : r->source;
        return r->sample >= first && r->sample <= end && !(r->sample & 7) ? 0 : BAD_SP;
    }
    if (kind == RSP_HEAD || kind == RSP_TAIL || kind == CPU_HEAD || kind == CPU_TAIL) {
        const int word = (kind == RSP_TAIL || kind == CPU_TAIL) ? r->bytes / 4 - 1 : 0;
        const uint32_t prior = tag(kind >= CPU_HEAD ? SEED_RAM : SEED_LOCAL, word);
        const uint32_t next = tag(kind >= CPU_HEAD ? SEED_LOCAL : SEED_RAM, word);
        if (!r->key.repeats)
            return r->sample == prior ? 0 : BAD_WORD;
        return ((!settled && r->sample == prior) || r->sample == next) ? 0 : BAD_WORD;
    }
    return 0;
}

static MED_CODE unsigned pair_guard(const struct medium_row *r, const struct medium_pair *pair)
{
    if (!paired_kind(r->key.kind))
        return 0;
    const bool settled = r->key.cut == SETTLED_SLOT;
    const bool dry = !r->key.repeats;
    const bool double_busy = r->key.kind == PAIR_BRACKET || r->key.kind == PAIR_POST;
    if ((pair->first | pair->last) > (double_busy && !settled && !dry ? 1u : 0u))
        return BAD_SP;
    if (r->key.kind == PAIR_BUSY)
        return r->sample <= (settled || (report.version != 2 && !r->key.repeats) ? 0u : 1u) ? 0 : BAD_SP;
    if (r->key.kind == PAIR_SHAM)
        return r->sample == 0 ? 0 : BAD_WORD;
    const int last = r->bytes / 4 - 1;
    if (!dry && r->sample == tag(SEED_RAM, last))
        return 0;
    return !settled && r->sample == tag(SEED_LOCAL, last) ? 0 : BAD_WORD;
}

static MED_CODE bool payload(struct medium_row *r, volatile const uint32_t *ram)
{
    volatile const uint32_t *const local = dmem + MEDIUM_LOCAL / 4;
    uint32_t a = 2166136261u, b = a;
    unsigned bad = 0;
    for (int i = -1; i <= MAX_BYTES / 4; ++i) {
        const bool changed = r->key.repeats && i >= 0 && i < r->bytes / 4;
        const uint32_t ram_word = ram[i], local_word = local[i];
        bad |= ram_word != tag(changed && r->key.shape == WRITE_112 ? SEED_LOCAL : SEED_RAM, i);
        bad |= local_word != tag(changed && r->key.shape != WRITE_112 ? SEED_RAM : SEED_LOCAL, i);
        a = (a ^ ram_word) * 16777619u;
        b = (b ^ local_word) * 16777619u;
    }
    r->ram_hash = a;
    r->local_hash = b;
    return !bad;
}

static MED_CODE unsigned medium_visit(struct medium_row *r, struct medium_pair *pair)
{
    const struct medium_key *const key = &r->key;
    const unsigned offset = key->split ? SEAM : NOT_SEAM;
    uint32_t *const backing = (uint32_t *)((uint8_t *)ACCU_SCRATCH(medium_rows) + offset);
    volatile uint32_t *const ram = UncachedAddr(backing);
    r->source = PhysicalAddr(backing);
    r->bytes = sizes[key->shape];
    if (!prime(r))
        return BAD_SETUP;
    stage(r, ram);
    r->vi_control = vi[0];
    r->vi_h = vi[9];
    r->vi_v = vi[10];
    r->vi_beam = vi[4];
    r->ri_before = reg(RI_REFRESH);
    unsigned failure = 0;
    if ((r->vi_control & 3) || r->vi_h || r->vi_v != 0x03ff0000u ||
        reg(0xa4500004u) || (reg(0xa450000cu) & 0xc0000000u) ||
        ((reg(0xa4600010u) | reg(0xa4800018u)) & 3) || *mask != MI_SP)
        return BAD_SETUP;
    work.plan = (struct medium_plan){
        .dpc_end = key->peer == MAPPED ? report.command_end : 0, .cpu_age = key->cut,
        .cause = !cpu_kind(key->kind),
    };
    if (key->kind == CPU_HEAD || key->kind == CPU_TAIL)
        work.plan.address = (uintptr_t)(ram + (key->kind == CPU_TAIL ? r->bytes / 4 - 1 : 0));
    if (key->kind == CPU_CURRENT)
        work.plan.address = (uintptr_t)&dpc[2];

    typedef void (*run_fn)(const struct medium_plan *, struct medium_clock *, const void *);
    const void *const code = ACCU_SCRATCH(medium_code);
    ((run_fn)(uintptr_t)code)(&work.plan, &work.clock, code);
    r->clock = work.clock;
    if (key->peer == MAPPED)
        r->dp_offer = r->clock.end;
    if (r->clock.release.hi - r->clock.release.lo >= 128 ||
        r->clock.tap.hi - r->clock.tap.lo >= 128 ||
        (work.plan.cause ? !(r->clock.value & CPU_SP_IP2) :
                          r->clock.tap.lo - r->clock.release.lo < key->cut))
        failure |= BAD_APERTURE;

    r->raw_sp = *mi;
    r->sp_status = sp[4];
    r->sp_pc = *sp_pc;
    r->sp_mem = sp[0];
    r->sp_dram = sp[1];
    r->sp_rd = sp[2];
    r->sp_wr = sp[3];
    r->sp_rows_left = dmem[MEDIUM_RESULT / 4 + 1];
    r->sample = cpu_kind(key->kind) ? r->clock.value : dmem[MEDIUM_RESULT / 4];
    unsigned end = accu_medium_rsp_end - accu_medium_rsp;
    if (paired_kind(key->kind)) {
        pair->first = dmem[MEDIUM_BUSY_BEFORE / 4];
        pair->last = dmem[MEDIUM_BUSY_AFTER / 4];
        end = (accu_medium_signal - accu_medium_rsp) + (accu_medium_pair_end - accu_medium_pair_tail);
    }
    const uint32_t expected_end = MEDIUM_RSP_ENTRY + 4 * end;
    if ((r->sp_status & 15u) != 3 || r->sp_pc != expected_end ||
        !(r->raw_sp & MI_SP) || r->sp_rows_left)
        failure |= BAD_SP;
    if (key->repeats && (r->sp_mem != MEDIUM_LOCAL + r->bytes || r->sp_dram != r->source + r->bytes ||
                         r->sp_rd != 0xff8 || r->sp_wr != 0xff8))
        failure |= BAD_SP;
    if (!payload(r, ram))
        failure |= BAD_PAYLOAD;

    if (key->peer == SP_BEFORE)
        mapped_offer(r);
    if (key->peer == SP_BEFORE || key->peer == MAPPED) {
        if (!wait_current(report.command_end, true, &r->dp_drain))
            failure |= BAD_DP;
        r->raw_dp = *mi;
    }
    r->current = dpc[2];
    r->dpc_status = dpc[3];
    if (r->current != (key->peer == QUIET ? report.commands : report.command_end) ||
        (r->dpc_status & DPC_ACTIVE) || (key->peer == QUIET && (*mi & MI_DP)))
        failure |= BAD_DP;
    sp[4] = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_INTR | SP_WSTATUS_CLEAR_BROKE;
    *(volatile uint32_t *)0xa4300000u = 0x800;
    fence();
    r->ack = *mi;
    r->ri_after = reg(RI_REFRESH);
    if (r->ack & (MI_SP | MI_DP))
        failure |= BAD_ACK;
    return failure | sample_guard(r) | pair_guard(r, pair);
}

static MED_CODE void decode_cell(struct medium_key *key, unsigned cell, const uint8_t *taps, unsigned count)
{
    if (cell < ANCHORS) {
        key->kind = cell < 2 ? cell : BREAK;
        key->repeats = cell == 4 ? 0 : cell == 3 ? 4 : 1;
        return;
    }
    cell -= ANCHORS;
    const bool write = key->shape == WRITE_112;
    const unsigned local_rows = (write ? 2 : 4) * count;
    if (cell < local_rows) {
        key->kind = (write ? RSP_BUSY : RSP_HEAD) + cell % (write ? 2 : 4);
        key->cut = taps[cell / (write ? 2 : 4)];
        return;
    }
    cell -= local_rows;
    key->kind = write ? CPU_HEAD + cell % 3 : CPU_CURRENT;
    key->cut = cpu_ages[write ? cell / 3 : cell];
}

static MED_CODE struct medium_key cell_key(unsigned i)
{
    struct medium_key key = {.repeats = 1};
    if (i < QUIET_ROWS) {
        const unsigned read_cells = ANCHORS + LOCAL_ROWS;
        if (i < 4 * read_cells) {
            const unsigned row = i / read_cells;
            key.shape = row / 2;
            key.split = row % 2;
            decode_cell(&key, i % read_cells, slots, sizeof slots);
        } else {
            i -= 4 * read_cells;
            key.shape = WRITE_112;
            key.split = i / (ANCHORS + WRITE_ROWS);
            decode_cell(&key, i % (ANCHORS + WRITE_ROWS), slots, sizeof slots);
        }
        return key;
    }
    i -= QUIET_ROWS;
    key.shape = READ_200;
    key.split = 1;
    if (i < sizeof cpu_ages) {
        key.kind = CPU_CURRENT;
        key.cut = cpu_ages[i];
    } else if ((i -= sizeof cpu_ages) < MAPPED_ROWS) {
        key.peer = MAPPED;
        decode_cell(&key, i, slots, sizeof slots);
    } else {
        i -= MAPPED_ROWS;
        key.peer = DP_BEFORE + i / ORDER_ROWS;
        decode_cell(&key, i % ORDER_ROWS, order_slots, sizeof order_slots);
    }
    return key;
}

static MED_CODE struct medium_key continuation_key(unsigned index)
{
    unsigned cell = index % CONTINUATION_CELLS;
    struct medium_key key = {
        .shape = READ_200, .split = 1, .peer = MAPPED,
        .repeats = index / CONTINUATION_CELLS,
    };
    if (cell < 3) {
        key.kind = cell;
    } else if ((cell -= 3) < 3 * sizeof continuation_slots) {
        key.kind = RSP_HEAD + cell % 3;
        key.cut = continuation_slots[cell / 3];
    } else {
        key.kind = CPU_CURRENT;
        key.cut = continuation_ages[cell - 3 * sizeof continuation_slots];
    }
    return key;
}

static MED_CODE struct medium_key pair_key(unsigned i)
{
    struct medium_key key = {.split = i / PAIR_PLACEMENT_ROWS, .repeats = 1};
    unsigned cell = i % PAIR_PLACEMENT_ROWS;
    if (cell < ANCHORS) {
        decode_cell(&key, cell, slots, sizeof slots);
        return key;
    }
    cell -= ANCHORS;
    if (cell >= PAIR_CUTS * sizeof pair_kinds) {
        cell -= PAIR_CUTS * sizeof pair_kinds;
        key.kind = cell == 2 ? PAIR_SHAM : PAIR_BRACKET + cell;
        key.cut = DRY_PAIR_SLOT;
        key.repeats = 0;
        return key;
    }
    const unsigned cut = cell / sizeof pair_kinds;
    key.kind = pair_kinds[cell % sizeof pair_kinds];
    key.cut = cut < PAIR_CUTS - 1 ? FIRST_PAIR_SLOT + cut : SETTLED_SLOT;
    return key;
}

MED_CODE void accu_rdp_medium_row(struct accu_result *result, unsigned profile)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_rdp_sp_video(result))
        return;
    const bool continuation = profile == MEDIUM_CONTINUATION_SCOPE;
    const bool paired = profile == MEDIUM_PAIR_SCOPE;
    const unsigned per_visit = paired ? PAIR_PER_VISIT : continuation ? CONTINUATION_PER_VISIT : PER_VISIT;
    const unsigned count = VISITS * per_visit;
    struct medium_pair *const pairs = paired ? (void *)(report.row + count) : NULL;
    const size_t bytes = sizeof report + count * (sizeof(struct medium_row) + (paired ? sizeof *pairs : 0));
    memset(&report, 0, bytes);
    report.magic = paired ? PAIR_MAGIC : continuation ? CONTINUATION_MAGIC : MAGIC;
    report.version = paired ? 2 : 1;
    report.count = count;
    report.stride = sizeof(struct medium_row);
    report.local = MEDIUM_LOCAL;
    report.offer_pc = MEDIUM_RSP_ENTRY + 4 * (accu_medium_offer - accu_medium_rsp);
    report.probe_pc = MEDIUM_RSP_ENTRY + 4 * (accu_medium_probe - accu_medium_rsp);
    report.cpu_pc = (uintptr_t)ACCU_SCRATCH(medium_code);
    report.cpu_read = report.cpu_pc + 4 * (accu_medium_cpu_read - accu_medium_cpu);
    report.cpu_dpc = report.cpu_pc + 4 * (accu_medium_cpu_dpc - accu_medium_cpu);
    report.commands = PhysicalAddr(ACCU_SCRATCH(medium_commands));
    report.command_end = report.commands + ACCU_medium_commands_BYTES;
    if (!accu_probe_quiet_ntsc_video()) {
        report.flags = BAD_SETUP;
        goto finish;
    }
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    *mask = 0x556;
    fence();
    const size_t code_bytes = 4 * (accu_medium_cpu_end - accu_medium_cpu);
    const size_t rsp_words = accu_medium_rsp_end - accu_medium_rsp;
    const size_t pair_words = (accu_medium_signal - accu_medium_rsp) + (accu_medium_pair_end - accu_medium_pair_tail);
    if (code_bytes > MEDIUM_CODE_BYTES || MEDIUM_RSP_ENTRY + 4 * rsp_words > 4096 ||
        MEDIUM_RSP_ENTRY + 4 * pair_words > 4096) {
        report.flags = BAD_SETUP;
        goto finish;
    }
    accu_install_code(ACCU_SCRATCH(medium_code), accu_medium_cpu, code_bytes);
    volatile uint32_t *const commands = UncachedAddr(ACCU_SCRATCH(medium_commands));
    for (unsigned i = 0; i < ACCU_medium_commands_BYTES / 4; ++i)
        commands[i] = 0;
    commands[ACCU_medium_commands_BYTES / 4 - 2] = 0xe9000000u; /* FullSync. */
    for (unsigned i = 0; i < rsp_words; ++i)
        imem[i] = accu_medium_rsp[i];
    fence();

    for (unsigned v = 0; v < VISITS; ++v)
        for (unsigned i = 0; i < per_visit; ++i) {
            const unsigned index = report.complete++;
            struct medium_row *const row = &report.row[index];
            const unsigned cell = v ? per_visit - i - 1 : i;
            row->sequence = report.complete;
            row->visit = v;
            row->key = paired ? pair_key(cell) : continuation ? continuation_key(cell) : cell_key(cell);
            row->flags = medium_visit(row, paired ? &pairs[index] : NULL);
            report.flags |= row->flags;
            if (row->flags & (BAD_SETUP | BAD_SP | BAD_DP))
                goto finish;
        }
finish:
    if (report.complete != report.count)
        report.flags |= BAD_SETUP;
    data_cache_hit_writeback(&report, bytes);
    accu_probe_capture(RDP_SHORT_ROWS_ID, &report, bytes);
    accu_exact(result, report.flags, 0);
}

#include "rdp_medium_queue.inc"
#include "rdp_medium_third.inc"
#include "rdp_medium_latch.inc"
#include "rdp_medium_preoffer.inc"
#include "rdp_medium_last_packet.inc"

#include "rdp_medium_mixed.inc"
