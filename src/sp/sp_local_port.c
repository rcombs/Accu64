#include "fault.h"
#include "probe_capture.h"
#include "probe_devices.h"
#include "rdp/rdp_test.h"
#include "rdram_fixtures.h"
#include "scratch_code.h"
#include "sp_local_port_layout.h"
#include "test_policy.h"

#include <rdk.h>

enum {
    ID = 4033, MAGIC = 0x534c5031, /* SLP1 */
    LOCAL = 0x400, PARCEL = 128, PRIMARY_BYTES = 512, NEXT_BYTES = 256,
    LIST = 0x4e0, COLOR = LIST + 28, DISJOINT = 0x650, OPPOSITE = 0x1300,
    SOURCE = 0x1d4000, NEXT = 0x1d4800, MAPPED_LIST = 0x1d5000, FRAME = 0x1d5800,
    GUARD = 0xbc71652a, OLD = 0xb17127cc, FIRST = 0xe18238dd, SECOND = 0x2f9349ee,
    RED = 0xf801f801, GREEN = 0x07c107c1, BLUE = 0x003f003f,
    FETCH_OLD = 0x1421, FETCH_NEW = 0x2572, FETCH_INS = 0x34090000, JUMP_RA = 0x03e00008,
    IRA = 0xa4700010, RI_BANK = 0x10000, RI_ENABLE = 0x20000,
    DP_START_PENDING = 0x400, DP_END_PENDING = 0x200, DP_BUSY_MASK = 0x740,
    SP_IRQ = 1, DP_IRQ = 0x20, LIMIT = 20000,
    BAD_SETUP = 1, BAD_CLOCK = 2, BAD_SP = 4, BAD_WORD = 8, BAD_DP = 16, BAD_BRIDGE = 32,
};
enum { DRY, IN, OUT, IN_QUEUE, OUT_QUEUE, XBUS, MAPPED, FETCH_DRY, FETCH_SAME, FETCH_OTHER, MODES };
enum { CPU_DONOR, CPU_READ, CPU_WRITE, CPU_CURSOR, CPU_STATUS, CPU_DISJOINT, CPU_OPPOSITE,
       CPU_DPC, CPU_OTHER_WRITE };
enum { RSP_DONOR, RSP_READ, RSP_WRITE, RSP_CURSOR, RSP_FETCH };
enum { CPU_FIRST_CUT = 0, RSP_FIRST_CUT = 1, CPU_LAST_CUT = 9, RSP_LAST_CUT = 10 };
struct actor { uint8_t cpu, rsp; };
struct cut { uint16_t age, nops; };
struct actors_config {
    struct cut timing;
    uint32_t cpu_color, rsp_color, opposite;
    bool bank_wait;
};
static const struct cut cuts[] = {
    {0, 160}, {0, 0}, {12, 24}, {24, 32}, {40, 56}, {64, 88},
    {92, 112}, {140, 192}, {208, 256}, {300, 12}, {320, 400},
};
static const struct actor data_actors[] = {
    {CPU_DONOR, RSP_READ}, {CPU_READ, RSP_DONOR}, {CPU_READ, RSP_WRITE},
    {CPU_WRITE, RSP_READ}, {CPU_DONOR, RSP_WRITE}, {CPU_WRITE, RSP_DONOR},
    {CPU_CURSOR, RSP_DONOR}, {CPU_DONOR, RSP_CURSOR}, {CPU_STATUS, RSP_DONOR},
    {CPU_DISJOINT, RSP_WRITE}, {CPU_OPPOSITE, RSP_WRITE},
};
static const struct actor dpc_actors[] = {
    {CPU_DONOR, RSP_DONOR}, {CPU_WRITE, RSP_DONOR}, {CPU_DONOR, RSP_WRITE},
    {CPU_DPC, RSP_DONOR}, {CPU_OTHER_WRITE, RSP_DONOR}, {CPU_READ, RSP_WRITE},
};
static const struct actor fetch_actors[] = {
    {CPU_DONOR, RSP_FETCH}, {CPU_CURSOR, RSP_FETCH}, {CPU_READ, RSP_FETCH},
};
#define COUNT(a) (sizeof (a) / sizeof *(a))
#define K1(address) (0xa0000000u | (address))
#define REG(address) (*(volatile uint32_t *)(uintptr_t)(address))
#define FIFO (SP_STATUS_DMA_FULL | SP_STATUS_DMA_BUSY)

struct plan {
    uint32_t target, age, origin, phase, release;
    uint32_t offer_reg, offer_word, next_memory, next_dram, next_length, cpu_tag;
    uint32_t offer_lead;
};
struct aperture { uint32_t lo, hi; };
struct trace {
    struct aperture bank;
    uint32_t bank_ok, open[3];
    struct aperture release, offer, queue, tap;
    uint32_t value;
    struct aperture irq;
    uint32_t irq_valid;
};
struct row {
    uint32_t mode, placement, cut, cpu, rsp, phase, local;
    struct trace trace;
    uint32_t ri_before, ri_after, beam, value, marker, settled, sp_status, sp_pc;
    uint32_t local_end, dram_end, remaining, mi_before_sync, mi_before_ack, mi_after_ack;
    uint32_t dp_current, dp_status, pixel, first_word, next_word, flags;
};
enum {
    ROWS = 2 * (5 * (COUNT(cuts) * 8 + 2 * 3) +
                COUNT(cuts) * (2 * COUNT(dpc_actors) + 3 * COUNT(fetch_actors))),
};
struct packet {
    uint32_t magic, version, profile, count, flags, stride, origin;
    uint32_t cpu_entry, cpu_open, cpu_release, cpu_offer, cpu_queue, cpu_tap, rsp_entry, rsp_slot, fetch;
    uint32_t source, next, vi_h, vi_v, vi_status, elapsed;
    struct row rows[ROWS];
};
#define PACKET (*(struct packet *)ACCU_SCRATCH(probe_packet))
#define CODE ACCU_SCRATCH_ARRAY(grant_inc_code, uint32_t)
_Static_assert(offsetof(struct plan, offer_lead) == SLP_OFFER_LEAD && sizeof(struct trace) == 72 &&
               sizeof(struct row) == 180 && sizeof PACKET <= ACCU_probe_packet_BYTES, "SLP1 wire layout");
_Static_assert(SLP_RSP_SLOT - 400 * 4 >= SLP_RSP_ENTRY + 20, "RSP sled stays beyond its launch jump");

extern const uint32_t accu_slp_cpu[], accu_slp_cpu_end[], accu_slp_open[], accu_slp_release[];
extern const uint32_t accu_slp_offer[], accu_slp_queue[], accu_slp_tap[];
extern const uint32_t accu_slp_rsp[], accu_slp_rsp_jump[], accu_slp_rsp_op[], accu_slp_rsp_end[];

static volatile uint32_t *const sp = (void *)0xa4040000u;
static volatile uint32_t *const sp_pc = (void *)0xa4080000u;
static volatile uint32_t *const dmem = (void *)0xa4000000u;
static volatile uint32_t *const imem = (void *)0xa4001000u;
static volatile uint32_t *const vi = (void *)0xa4400000u;
static volatile uint32_t *const mi_mask = (void *)0xa430000cu;

static bool is_dp(unsigned mode) { return mode == XBUS || mode == MAPPED; }
static bool is_fetch(unsigned mode) { return mode >= FETCH_DRY; }
static bool is_queue(unsigned mode) { return mode == IN_QUEUE || mode == OUT_QUEUE; }
static bool is_out(unsigned mode) { return mode == OUT || mode == OUT_QUEUE; }
static bool is_dma(unsigned mode) { return (mode >= IN && mode <= OUT_QUEUE) || mode >= FETCH_SAME; }

static unsigned local_list(const struct row *r) { return r->local - (COLOR - LIST); }
static uint32_t dp_start(const struct row *r) { return r->mode == XBUS ? local_list(r) : MAPPED_LIST; }

static void load_rsp(const struct row *r, const struct actors_config *config)
{
    volatile uint32_t *const code = imem + SLP_RSP_ENTRY / 4;
    const uint32_t tag = config->rsp_color;
    code[0] = 0x3c080000 | tag >> 16;         /* LUI r8. */
    code[1] = 0x35080000 | (tag & 0xffff);    /* ORI r8,r8. */
    code[accu_slp_rsp_jump - accu_slp_rsp] = 0x08000000 | ((SLP_RSP_SLOT / 4) - config->timing.nops);

    uint32_t op = 0;
    switch (r->rsp) {
    case RSP_READ:   op = 0x8c090000 | r->local; break;
    case RSP_WRITE:  op = 0xac080000 | r->local; break;
    case RSP_CURSOR: op = 0x40090800; break;  /* MFC0 r9, SP_DRAM_ADDR. */
    case RSP_FETCH:  op = 0x0c000000 | (SLP_FETCH / 4); break;
    }
    code[accu_slp_rsp_op - accu_slp_rsp] = op;
    dmem[SLP_RSP_REPLY / 4] = dmem[SLP_RSP_REPLY / 4 + 1] = GUARD;
    *sp_pc = SLP_RSP_ENTRY;
    sp[4] = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_BROKE | SP_WSTATUS_CLEAR_INTR |
            SP_WSTATUS_CLEAR_SSTEP | SP_WSTATUS_SET_INTR_BREAK;
}

static void stage_dma(const struct row *r)
{
    const unsigned mode = r->mode;
    const unsigned words = is_fetch(mode) ? 2 : PRIMARY_BYTES / 4;
    volatile uint32_t *const source = (void *)K1(SOURCE), *const next = (void *)K1(NEXT);
    const unsigned mem = mode == FETCH_SAME ? 0x1000 + SLP_FETCH :
                         mode == FETCH_OTHER ? SLP_FETCH : LOCAL;
    sp[0] = mem;
    sp[1] = SOURCE;
    for (unsigned i = 0; i < words; ++i)
        source[i] = is_out(mode) ? GUARD : FIRST ^ i;
    for (unsigned i = 0; i < NEXT_BYTES / 4; ++i)
        next[i] = is_out(mode) ? GUARD : SECOND ^ i;
    source[-1] = source[words] = next[-1] = next[NEXT_BYTES / 4] = GUARD;
    if (is_fetch(mode)) {
        source[0] = FETCH_INS | FETCH_NEW;
        source[1] = JUMP_RA;
        dmem[SLP_FETCH / 4] = dmem[SLP_FETCH / 4 + 1] = GUARD;
    }
}

static void stage_words(const struct row *r, unsigned opposite)
{
    if (is_fetch(r->mode)) {
        imem[SLP_FETCH / 4 - 1] = imem[SLP_FETCH / 4 + 2] = GUARD;
        imem[SLP_FETCH / 4] = FETCH_INS | FETCH_OLD;
        imem[SLP_FETCH / 4 + 1] = JUMP_RA;
    } else {
        for (unsigned i = 0; i < PRIMARY_BYTES / 4; ++i)
            dmem[LOCAL / 4 + i] = OLD ^ i;
        dmem[LOCAL / 4 - 1] = dmem[(LOCAL + PRIMARY_BYTES) / 4] = GUARD;
    }
    dmem[DISJOINT / 4] = dmem[opposite / 4] = GUARD;
}

static const uint32_t commands[] = {
    0xff100007, FRAME,          /* Eight RGBA16 pixels per scanline. */
    0xed000000, 0x00020008,     /* Scissor 8 by 2, in quarter pixels. */
    0xef300000, 0,              /* Fill cycle. */
    0xf7000000, RED,            /* Only this color word is mutable. */
    0xf601c004, 0,              /* Inclusive rectangle from (0,0) to (7,1). */
    0xe9000000, 0,              /* Excluded from the first END. */
};
enum { LIST_BYTES = sizeof commands - 8 };

static void stage_dpc(const struct row *r)
{
    const unsigned list = local_list(r);
    for (unsigned i = 0; i < COUNT(commands); ++i)
        REG(K1(MAPPED_LIST + i * 4)) = dmem[list / 4 + i] = commands[i];
    REG(K1(MAPPED_LIST - 4)) = REG(K1(MAPPED_LIST + sizeof commands)) = GUARD;
    dmem[list / 4 - 1] = dmem[list / 4 + COUNT(commands)] = GUARD;
    for (int i = -1; i <= 8; ++i)
        REG(K1(FRAME + 4 * i)) = GUARD;
    dpc[DPC_STATUS] = r->mode == XBUS ? 0x16 : 0x15;
    dpc[DPC_START] = dp_start(r);
}

static uint32_t cpu_target(const struct row *r, unsigned opposite)
{
    switch (r->cpu) {
    case CPU_CURSOR: return 0xa4040004;
    case CPU_STATUS: return 0xa4040010;
    case CPU_DISJOINT: case CPU_OTHER_WRITE: return 0xa4000000 + DISJOINT;
    case CPU_OPPOSITE: return 0xa4000000 + opposite;
    case CPU_DPC: return 0xa4100008;
    default: return 0xa4000000 + r->local;
    }
}

static bool valid_data_word(uint32_t value, const struct row *r, const struct actors_config *config,
                            unsigned index, bool previous)
{
    return value == (OLD ^ index) || (previous && value == (FIRST ^ index)) ||
           (is_queue(r->mode) && !is_out(r->mode) && value == (SECOND ^ index)) ||
           (r->cpu == CPU_WRITE && value == config->cpu_color) ||
           (r->rsp == RSP_WRITE && value == config->rsp_color);
}

static uint32_t check_dma_words(struct row *r, const struct actors_config *config)
{
    const unsigned mode = r->mode;
    const unsigned words = is_fetch(mode) ? 2 : PRIMARY_BYTES / 4;
    volatile const uint32_t *const source = (void *)K1(SOURCE), *const next = (void *)K1(NEXT);
    if (source[-1] != GUARD || source[words] != GUARD ||
        next[-1] != GUARD || next[NEXT_BYTES / 4] != GUARD)
        return BAD_WORD;
    if (is_fetch(mode)) {
        const uint32_t expected = mode == FETCH_SAME ? FETCH_NEW : FETCH_OLD;
        if (source[0] != (FETCH_INS | FETCH_NEW) || source[1] != JUMP_RA ||
            imem[SLP_FETCH / 4] != (FETCH_INS | expected) || imem[SLP_FETCH / 4 + 1] != JUMP_RA ||
            imem[SLP_FETCH / 4 - 1] != GUARD || imem[SLP_FETCH / 4 + 2] != GUARD ||
            (r->value != FETCH_OLD && (mode != FETCH_SAME || r->value != FETCH_NEW)) ||
            (mode == FETCH_OTHER && (dmem[SLP_FETCH / 4] != (FETCH_INS | FETCH_NEW) ||
                                     dmem[SLP_FETCH / 4 + 1] != JUMP_RA)))
            return BAD_WORD;
        if (mode == FETCH_SAME &&
            ((r->cut == RSP_FIRST_CUT && r->value != FETCH_OLD) ||
             (r->cut == CPU_FIRST_CUT && r->value != FETCH_NEW)))
            return BAD_WORD;
        return 0;
    }

    const unsigned target = (r->local - LOCAL) / 4;
    const uint32_t final_tag = r->cpu == CPU_WRITE ? config->cpu_color :
                               r->rsp == RSP_WRITE ? config->rsp_color : OLD ^ target;
    r->settled = dmem[r->local / 4];
    r->first_word = source[target];
    r->next_word = next[target];
    if (is_out(mode) && r->rsp == RSP_WRITE &&
        ((r->cut == RSP_FIRST_CUT && r->first_word != config->rsp_color) ||
         (r->cut == RSP_LAST_CUT && r->first_word != (OLD ^ target))))
        return BAD_WORD;
    for (unsigned i = 0; i < words; ++i) {
        const bool contested = i == target;
        const bool has_next = i < NEXT_BYTES / 4;
        const uint32_t old = OLD ^ i, first = FIRST ^ i, second = SECOND ^ i;
        const uint32_t external = source[i];
        const uint32_t local = dmem[LOCAL / 4 + i];
        if (is_out(mode)) {
            if (contested) {
                if (!valid_data_word(external, r, config, i, false) || local != final_tag ||
                    (is_queue(mode) && !valid_data_word(next[i], r, config, i, false)))
                    return BAD_WORD;
            } else if (external != old || local != old || (is_queue(mode) && has_next && next[i] != old)) {
                return BAD_WORD;
            }
            if (!is_queue(mode) && has_next && next[i] != GUARD)
                return BAD_WORD;
        } else if (external != first || (has_next && next[i] != second)) {
            return BAD_WORD;
        } else {
            const uint32_t expected = is_queue(mode) && has_next ? second : first;
            const bool stored = r->cpu == CPU_WRITE || r->rsp == RSP_WRITE;
            if (local != expected && (!contested || !stored || local != final_tag))
                return BAD_WORD;
        }
    }
    return dmem[LOCAL / 4 - 1] == GUARD && dmem[(LOCAL + PRIMARY_BYTES) / 4] == GUARD ? 0 : BAD_WORD;
}

static uint32_t finish_dpc(struct row *r, const struct actors_config *config)
{
    const unsigned list = local_list(r);
    const uint32_t end = dp_start(r) + LIST_BYTES;
    const uint32_t now = TICKS_READ();
    do {
        r->dp_current = dpc[DPC_CURRENT];
        r->dp_status = dpc[DPC_STATUS];
        if (r->dp_current == end && !(r->dp_status & (DP_START_PENDING | DP_END_PENDING)))
            break;
    } while (TICKS_READ() - now < LIMIT);
    r->mi_before_sync = *mi_interrupt;
    if (r->dp_current != end || (r->mi_before_sync & DP_IRQ))
        return BAD_DP;
    dpc[DPC_END] = end + 8;
    dma_barrier();
    if (!accu_rdp_wait_dp())
        return BAD_DP;
    r->pixel = REG(K1(FRAME));
    r->settled = dmem[r->local / 4];
    if (dpc[DPC_CURRENT] != end + 8 ||
        REG(K1(FRAME - 4)) != GUARD || REG(K1(FRAME + 32)) != GUARD ||
        REG(K1(MAPPED_LIST - 4)) != GUARD || REG(K1(MAPPED_LIST + sizeof commands)) != GUARD ||
        dmem[list / 4 - 1] != GUARD || dmem[list / 4 + COUNT(commands)] != GUARD)
        return BAD_DP;
    const uint32_t final_tag = r->cpu == CPU_WRITE ? config->cpu_color :
                               r->rsp == RSP_WRITE ? config->rsp_color : RED;
    if (r->settled != final_tag)
        return BAD_DP;
    for (unsigned i = 0; i < COUNT(commands); ++i)
        if (REG(K1(MAPPED_LIST + i * 4)) != commands[i] ||
            ((list + i * 4) != r->local && dmem[list / 4 + i] != commands[i]))
            return BAD_DP;
    const bool changed = (r->cpu == CPU_WRITE && r->pixel == config->cpu_color) ||
                         (r->rsp == RSP_WRITE && r->pixel == config->rsp_color);
    if (r->pixel != RED && (r->mode != XBUS || !changed))
        return BAD_DP;
    if (r->mode == XBUS &&
        ((r->rsp == RSP_WRITE && r->cut == RSP_FIRST_CUT && r->pixel != config->rsp_color) ||
         (r->rsp == RSP_WRITE && r->cut == CPU_FIRST_CUT && r->pixel != RED) ||
         (r->cpu == CPU_WRITE && r->cut == CPU_LAST_CUT && r->pixel != RED)))
        return BAD_DP;
    for (unsigned i = 1; i < 8; ++i)
        if (REG(K1(FRAME + 4 * i)) != r->pixel)
            return BAD_DP;
    return 0;
}

static uint32_t check_observation(const struct row *r, const struct actors_config *config)
{
    const uint32_t cpu = r->trace.value ^ SLP_COOKIE;
    const unsigned index = (r->local - LOCAL) / 4;
    if ((r->cpu == CPU_DISJOINT || r->cpu == CPU_OPPOSITE) && cpu != GUARD)
        return BAD_WORD;
    if (r->cpu == CPU_READ) {
        bool valid = is_fetch(r->mode) ? cpu == (FETCH_INS | FETCH_OLD) ||
                     (r->mode == FETCH_SAME && cpu == (FETCH_INS | FETCH_NEW)) :
                     is_dp(r->mode) ? cpu == RED || (r->rsp == RSP_WRITE && cpu == config->rsp_color) :
                     valid_data_word(cpu, r, config, index, is_dma(r->mode) && !is_out(r->mode));
        if (!valid)
            return BAD_WORD;
    }
    if (r->rsp == RSP_READ && !valid_data_word(r->value, r, config, index, is_dma(r->mode) && !is_out(r->mode)))
        return BAD_WORD;
    if ((r->mode == IN || r->mode == IN_QUEUE) && r->rsp == RSP_READ &&
        r->cut == RSP_FIRST_CUT && r->value != (OLD ^ index))
        return BAD_WORD;
    if ((r->rsp == RSP_DONOR || r->rsp == RSP_WRITE) && r->value != SLP_COOKIE)
        return BAD_WORD;
    if (r->mode == DRY) {
        const uint32_t expected = r->cpu == CPU_WRITE ? config->cpu_color :
                                  r->rsp == RSP_WRITE ? config->rsp_color : OLD ^ index;
        if (r->settled != expected)
            return BAD_WORD;
        if (r->cpu == CPU_WRITE && r->rsp == RSP_READ && r->cut == CPU_FIRST_CUT && r->value != config->cpu_color)
            return BAD_WORD;
        if (r->cpu == CPU_WRITE && r->rsp == RSP_READ && r->cut == CPU_LAST_CUT && r->value != (OLD ^ index))
            return BAD_WORD;
        if (r->cpu == CPU_READ && r->rsp == RSP_WRITE &&
            ((r->cut == CPU_FIRST_CUT && cpu != (OLD ^ index)) ||
             (r->cut == CPU_LAST_CUT && cpu != config->rsp_color)))
            return BAD_WORD;
    }
    return 0;
}

static bool quiet(void)
{
    return !(sp[4] & FIFO) && (sp[4] & SP_STATUS_HALTED) &&
           !(dpc[DPC_STATUS] & DP_BUSY_MASK) && !(*mi_interrupt & (SP_IRQ | DP_IRQ)) &&
           !REG(0xa4500004) && !(REG(0xa450000c) & 0xc0000000u) &&
           !((REG(0xa4600010) | REG(0xa4800018)) & 3);
}

static uint32_t check_clock(const struct row *r, uint32_t origin, const struct actors_config *config)
{
    const struct trace *const t = &r->trace;
    const uint32_t half = t->open[1] - t->open[0] - 1;
    const unsigned bank_age = t->open[2] - t->bank.hi;
    const bool bank_ready = config->bank_wait ? bank_age >= 512 && bank_age <= 640 : bank_age <= 160;
    return !t->bank_ok || t->bank.hi - t->bank.lo > 128 || !bank_ready ||
           half > 1 || t->open[2] - t->open[0] != 4 ||
           2 * ((t->open[2] - origin) % 3) + half != r->phase ||
           !(r->ri_before & RI_ENABLE) || (r->ri_before & ~RI_BANK) != (r->ri_after & ~RI_BANK) ||
           t->tap.lo - t->offer.hi - config->timing.age > 64 || t->tap.hi - t->tap.lo > LIMIT
           ? BAD_CLOCK : 0;
}

static uint32_t check_bridge(const struct row *r)
{
    /* These two apertures have one CPU LW and a neutral RSP slot.
       They score the bridge reply, independent of the local data tag. */
    static const struct { uint8_t first, last; } early[] = {
        [DRY] = {15, 18}, [IN] = {74, 88}, [OUT] = {65, 78},
        [IN_QUEUE] = {70, 85}, [OUT_QUEUE] = {62, 76},
    };
    if (r->mode > OUT_QUEUE || r->cpu != CPU_READ || r->rsp != RSP_DONOR)
        return 0;
    const uint32_t width = r->trace.tap.hi - r->trace.tap.lo;
    if (r->cut == CPU_FIRST_CUT)
        return width < early[r->mode].first || width > early[r->mode].last ? BAD_BRIDGE : 0;
    if (r->cut == CPU_LAST_CUT || r->cut == RSP_LAST_CUT)
        return width < 15 || width > 18 ? BAD_BRIDGE : 0;
    return 0;
}

static void observe_row(struct packet *p, struct row *r, const struct actors_config *config)
{
    const unsigned mode = r->mode;
    if (!quiet()) {
        p->flags |= r->flags = BAD_SETUP;
        return;
    }
    stage_words(r, config->opposite);
    load_rsp(r, config);
    if (is_dma(mode))
        stage_dma(r);
    if (is_dp(mode))
        stage_dpc(r);

    const uint32_t offer_reg = is_dp(mode) ? 0xa4100004 :
                               is_dma(mode) ? (is_out(mode) ? 0xa404000c : 0xa4040008) : 0;
    const struct plan plan = {
        .target = cpu_target(r, config->opposite), .age = config->timing.age, .origin = p->origin, .phase = r->phase,
        .release = SP_WSTATUS_CLEAR_HALT, .offer_reg = offer_reg,
        .offer_word = is_dp(mode) ? dp_start(r) + LIST_BYTES : is_fetch(mode) ? 7 : PRIMARY_BYTES - 1,
        .next_memory = LOCAL, .next_dram = NEXT, .next_length = is_queue(mode) ? NEXT_BYTES - 1 : 0,
        .cpu_tag = config->cpu_color,
        .offer_lead = r->cut == RSP_FIRST_CUT && (is_dp(mode) || is_dma(mode)) ? 64 : 0,
    };
    uint32_t *const tap = CODE + (accu_slp_tap - accu_slp_cpu);
    const bool store = r->cpu == CPU_WRITE || r->cpu == CPU_OTHER_WRITE;
    *(volatile uint32_t *)UncachedAddr(tap) = store ? 0xae1e0000 : r->cpu == CPU_DONOR ? 0 : *accu_slp_tap;
    dma_barrier();
    inst_cache_hit_invalidate(tap, sizeof *tap);

    r->beam = vi[4];
    r->ri_before = REG(IRA);
    typedef void (*sampler)(const struct plan *, struct trace *, const void *);
    ((sampler)(uintptr_t)CODE)(&plan, &r->trace, CODE);

    const uint32_t start = TICKS_READ();
    while ((sp[6] | sp[5]) && TICKS_READ() - start < LIMIT) {}
    r->sp_status = sp[4];
    r->sp_pc = *sp_pc;
    r->local_end = sp[0];
    r->dram_end = sp[1];
    r->remaining = sp[is_out(mode) ? 3 : 2];
    r->value = dmem[SLP_RSP_REPLY / 4];
    r->marker = dmem[SLP_RSP_REPLY / 4 + 1];
    if (!(r->trace.irq_valid & 1) || (r->sp_status & 15) != 3 || r->marker != SLP_RSP_DONE ||
        r->sp_pc != SLP_RSP_ENTRY + (accu_slp_rsp_end - accu_slp_rsp) * 4)
        r->flags |= BAD_SP;

    if (is_dma(mode)) {
        const unsigned bytes = is_fetch(mode) ? 8 : is_queue(mode) ? NEXT_BYTES : PRIMARY_BYTES;
        const unsigned mem = mode == FETCH_SAME ? 0x1000 + SLP_FETCH :
                             mode == FETCH_OTHER ? SLP_FETCH : LOCAL;
        if (r->local_end != mem + bytes || r->dram_end != (is_queue(mode) ? NEXT : SOURCE) + bytes ||
            r->remaining != 0xff8)
            r->flags |= BAD_SP;
        r->flags |= check_dma_words(r, config);
    } else if (is_dp(mode)) {
        r->flags |= finish_dpc(r, config);
    } else if (mode == FETCH_DRY) {
        if (r->value != FETCH_OLD || imem[SLP_FETCH / 4] != (FETCH_INS | FETCH_OLD) ||
            imem[SLP_FETCH / 4 - 1] != GUARD || imem[SLP_FETCH / 4 + 2] != GUARD)
            r->flags |= BAD_WORD;
    } else {
        r->settled = dmem[r->local / 4];
    }
    r->mi_before_ack = *mi_interrupt;
    const uint32_t pending = SP_IRQ | (is_dp(mode) ? DP_IRQ : 0);
    if ((r->mi_before_ack & (SP_IRQ | DP_IRQ)) != pending)
        r->flags |= BAD_SP;
    sp[4] = SP_WSTATUS_CLEAR_INTR | SP_WSTATUS_CLEAR_BROKE;
    if (is_dp(mode))
        *mi_mode = 0x800;
    dma_barrier();
    r->mi_after_ack = *mi_interrupt;
    if (r->mi_after_ack & (SP_IRQ | DP_IRQ))
        r->flags |= BAD_SP;
    r->ri_after = REG(IRA);
    r->flags |= check_clock(r, p->origin, config) | check_observation(r, config) | check_bridge(r);
    p->flags |= r->flags;
}

static void observe(struct packet *p, unsigned mode, unsigned placement, unsigned cut, struct actor actor)
{
    if (p->flags & (BAD_SETUP | BAD_SP | BAD_DP))
        return;
    struct row *const r = &p->rows[p->count++];
    memset(r, 0, sizeof *r);
    r->mode = mode;
    r->placement = placement;
    r->cut = cut;
    r->cpu = actor.cpu;
    r->rsp = actor.rsp;
    r->phase = 2 * placement;
    r->local = is_fetch(mode) ? 0x1000 + SLP_FETCH : is_dp(mode) ? COLOR :
               LOCAL + PARCEL + (placement ? 4 : -4);
    const struct actors_config config = {
        .timing = cuts[cut], .cpu_color = placement ? BLUE : GREEN,
        .rsp_color = placement ? GREEN : BLUE, .opposite = OPPOSITE,
    };
    observe_row(p, r, &config);
}

static unsigned order(unsigned i, unsigned count, bool reverse)
{
    return reverse ? count - i - 1 : i;
}

static void sweep(struct packet *p, bool compact)
{
    static const uint8_t compact_cuts[] = {CPU_FIRST_CUT, RSP_FIRST_CUT, CPU_LAST_CUT};
    const bool reverse = p->profile == ACCU_RECIPROCAL_REVERSE;
    for (unsigned m = 0; m < MODES; ++m) {
        const unsigned mode = order(m, MODES, reverse);
        const struct actor *const actors = is_dp(mode) ? dpc_actors : is_fetch(mode) ? fetch_actors : data_actors;
        const unsigned n = is_dp(mode) ? COUNT(dpc_actors) : is_fetch(mode) ? COUNT(fetch_actors) : COUNT(data_actors);
        for (unsigned z = 0; z < (compact ? 1u : 2u); ++z)
            for (unsigned a = 0; a < (compact ? COUNT(compact_cuts) : COUNT(cuts)); ++a) {
                const unsigned cut = compact ? (a == 2 && is_out(mode) ? RSP_LAST_CUT : compact_cuts[a]) :
                                     order(a, COUNT(cuts), reverse);
                for (unsigned k = 0; k < n; ++k) {
                    const struct actor actor = actors[order(k, n, reverse)];
                    if (compact && (actor.cpu > CPU_WRITE || actor.rsp == RSP_CURSOR ||
                        (!is_fetch(mode) && !is_dp(mode) && actor.cpu != CPU_WRITE &&
                         actor.cpu != CPU_READ && actor.rsp != RSP_WRITE)))
                        continue;
                    if (!is_fetch(mode) && !is_dp(mode) && actor.cpu >= CPU_STATUS &&
                        cut != 3 && cut != 6)
                        continue;
                    observe(p, mode, order(z, 2, reverse), cut, actor);
                }
            }
    }
}

static uint32_t pc(const uint32_t *label)
{
    return (uintptr_t)(CODE + (label - accu_slp_cpu));
}

static void sample_scope(struct accu_result *result, unsigned id, uint32_t magic, unsigned version,
                         void (*run)(struct packet *, bool))
{
    if (get_tv_type() != TV_NTSC || get_memory_size() != 0x800000) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_rdp_sp_video(result))
        return;
    const uint32_t status = C0_STATUS(), start = TICKS_READ();
    C0_WRITE_STATUS(status & ~1u);
    *mi_mask = 0x555;
    *mi_mask = 2;
    struct packet *const p = &PACKET;
    memset(p, 0, offsetof(struct packet, rows));
    p->magic = magic;
    p->version = version;
    p->profile = accu_test_argument();
    p->stride = sizeof *p->rows;
    p->cpu_entry = pc(accu_slp_cpu);
    p->cpu_open = pc(accu_slp_open);
    p->cpu_release = pc(accu_slp_release);
    p->cpu_offer = pc(accu_slp_offer);
    p->cpu_queue = pc(accu_slp_queue);
    p->cpu_tap = pc(accu_slp_tap);
    p->rsp_entry = SLP_RSP_ENTRY;
    p->rsp_slot = SLP_RSP_SLOT;
    p->fetch = SLP_FETCH;
    p->source = SOURCE;
    p->next = NEXT;
    const unsigned bytes = (accu_slp_cpu_end - accu_slp_cpu) * 4;
    if (bytes > ACCU_grant_inc_code_BYTES || !accu_guard_rcp_origin(&p->origin) ||
        !accu_probe_quiet_ntsc_video() || !quiet()) {
        p->flags = BAD_SETUP;
    } else {
        p->vi_h = vi[9];
        p->vi_v = vi[10];
        p->vi_status = vi[0];
        data_cache_hit_writeback_invalidate((void *)(0x80000000u | (SOURCE - 32)), FRAME - SOURCE + 96);
        for (unsigned i = 0; i < (unsigned)(accu_slp_rsp_end - accu_slp_rsp); ++i)
            imem[SLP_RSP_ENTRY / 4 + i] = accu_slp_rsp[i];
        dma_barrier();
        accu_install_code(CODE, accu_slp_cpu, bytes);
        const bool compact = !p->profile || p->profile == ACCU_RECIPROCAL_COMPACT;
        run(p, compact);
    }
    p->elapsed = TICKS_READ() - start;
    C0_WRITE_STATUS(status);
    accu_exact(result, p->flags, 0);
    if (p->profile || p->flags) {
        const unsigned bytes = offsetof(struct packet, rows) + p->count * sizeof *p->rows;
        data_cache_hit_writeback(p, bytes);
        accu_probe_capture(id, p, bytes);
    }
}

static void run_slp(struct packet *p, bool compact)
{
    sweep(p, compact);
    if (!p->flags && p->count != (compact ? 117u : ROWS))
        p->flags |= BAD_SETUP;
}

static void local_port(struct accu_result *result)
{
    sample_scope(result, ID, MAGIC, 4, run_slp);
}

ACCU_TEST_TABLE(accu_sp_local_port_tests) = {
    {ID, "sp.local-port-xbus", local_port, .expansion = true,
     .flags = ACCU_TEST_RCP_PHASE_ENTRY | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_reciprocal_scope},
    {0},
};

#include "sp_local_race.inc"
