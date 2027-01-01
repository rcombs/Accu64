#include "cpu/count_phase.h"
#include "fault.h"
#include "probe_capture.h"
#include "probe_devices.h"
#include "rcp_command_spacing_layout.h"
#include "rdp/rdp_test.h"
#include "refresh.h"
#include "scratch_code.h"
#include "test_policy.h"

#include <rdk.h>
#include <string.h>

/* RGC1 measures local progress across a pair of scalar MTC0 instructions.
 * The SGI RSP Programmer's Guide chapter 4 defines SP length, DPC_END and
 * DPC_CURRENT. Public state changes give effect brackets for each endpoint.
 * Command eligibility and the later RDRAM grant can have different timing. */
enum { ID = 2689, MAGIC = 0x52474331 };
enum { NONE, SP, DP, BOTH, ARMS };
enum { UNTOUCHED, HEAD, BUSY, CURRENT, END };
enum { IN8, IN128, OUT8, OUT128 };
enum { SAME, CONFLICT, OTHER };
enum { QUIET, STATUS };
enum {
    CORE_FORWARD = 1, CORE_REVERSE, GEOMETRY_FORWARD, GEOMETRY_REVERSE,
    WITNESS_FORWARD, WITNESS_REVERSE, REVERSAL_FORWARD, REVERSAL_REVERSE,
};
enum {
    SETUP = 1, CLOCK = 2, RETIRE = 4, PAYLOAD = 8, TAP = 16, ANCHOR = 32, CODE = 64, PROGRESS = 128,
    RI_BANK = 1u << 16, RI_ENABLE = 1u << 17,
    SP_ADDRESS = 0x1b6300, DP_SAME = 0x1b6400, DP_OTHER = ACCU_EXPANSION_BASE + DP_SAME,
    RAM_BYTES = 128, LIMIT = 2180, GUARD = 0xa61f7e2d,
    SP_STAGE = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_BROKE | SP_WSTATUS_CLEAR_SSTEP |
               SP_WSTATUS_SET_INTR_BREAK | SP_WSTATUS_CLEAR_INTR,
};
static const uint32_t addresses[] = {DP_SAME, DP_SAME + 0x800, DP_OTHER};
static const uint8_t gaps[] = {1, 2, 3, 4, 8, 16};

/* First clear BUSY and first new CURRENT among the geometry cuts.
 * The paired columns are SP-first and DPC-first for each gap. These
 * are sampled slot boundaries, including any holes in the tap grid. */
struct geometry {
    uint8_t shape, placement, solo_busy, solo_current;
    uint8_t busy[2][2], current[2][2];
};
static const struct geometry geometries[] = {
    {IN8, CONFLICT, 18, 21, {{18, 40}, {18, 40}}, {{40, 21}, {30, 21}}},
    {IN8, OTHER,    18, 18, {{18, 30}, {18, 30}}, {{30, 18}, {30, 15}}},
    {IN128, SAME,   40, 18, {{40, 56}, {30, 40}}, {{40, 18}, {40, 15}}},
    {OUT8, SAME,    12, 18, {{12, 21}, { 9, 21}}, {{30, 18}, {24, 15}}},
    {OUT128, SAME,  24, 18, {{24, 40}, {24, 40}}, {{40, 18}, {40, 15}}},
};

struct route {
    uint8_t shape, placement, gap, order, clients, tap;
    int8_t slot;
    uint8_t probe, phase, advance;
};
struct row {
    struct route route;
    uint16_t flags;
    struct rcs_clock clock;
    uint32_t observed, sp_status, dp_status, current, final_ri, sp_before, sp_after;
};
struct packet {
    uint32_t magic, version, stride, count, expected, flags, profile, elapsed;
    uint32_t origin, reference, release_pc, load_pc, source, lists[3];
    struct row rows[LIMIT];
};
struct patch {
    unsigned second, tap, primed_bytes;
};

enum { ACCU_rcs_cpu_OFFSET = ACCU_refresh_field_code_OFFSET, ACCU_rcs_cpu_BYTES = 0x800 };
ACCU_SCRATCH_CHECK(rcs_cpu, 0x800, 32);
ACCU_SCRATCH_BEFORE(rcs_cpu, cop1_zero_live);

#define PACKET (*(struct packet *)ACCU_SCRATCH(probe_packet))
#define LIVE (*(struct rcs_live *)ACCU_SCRATCH(cop1_zero_live))
static volatile uint32_t *const regs = (void *)0xa4040000u, *const pc = (void *)0xa4080000u;
static volatile uint32_t *const imem = (void *)(0xa4001000u + RCS_IMEM), *const dmem = (void *)0xa4000000u;
static volatile uint32_t *const vi = (void *)0xa4400000u, *const mask = (void *)0xa430000cu;
static volatile const uint32_t *const ri = (void *)0xa4700010u;

extern const uint32_t rcs_rsp[], rcs_rsp_break[], rcs_rsp_end[];
extern const uint32_t rcs_dma_read[], rcs_dma_write[], rcs_dp_end[], rcs_head[], rcs_busy[], rcs_current[], rcs_end[];

_Static_assert(offsetof(struct rcs_clock, ri) == RCS_RI && offsetof(struct rcs_clock, prime) == RCS_PRIME &&
               offsetof(struct rcs_clock, release) == RCS_RELEASE && offsetof(struct rcs_clock, released) == RCS_RELEASED &&
               offsetof(struct rcs_clock, access) == RCS_ACCESS && offsetof(struct rcs_clock, value) == RCS_VALUE &&
               offsetof(struct rcs_clock, irq) == RCS_IRQ && offsetof(struct rcs_live, origin) == RCS_ORIGIN &&
               offsetof(struct rcs_live, advance) == RCS_ADVANCE && offsetof(struct rcs_live, save) == RCS_SAVE &&
               sizeof(struct rcs_live) <= ACCU_cop1_zero_live_BYTES && sizeof(struct row) == 120 &&
               offsetof(struct packet, rows) == 64 && sizeof(struct packet) <= ACCU_probe_packet_BYTES,
               "RGC1 runner and wire layout");
_Static_assert(ACCU_SCRATCH_BASE + ACCU_rcs_cpu_OFFSET == RCS_CPU &&
               (SP_ADDRESS >> 11) == (DP_SAME >> 11) &&
               SP_ADDRESS + RAM_BYTES + 8 < DP_SAME && DP_OTHER > ACCU_EXPANSION_FIXTURE_BASE &&
               DP_OTHER + 16 < ACCU_EXPANSION_FIXTURE_END &&
               RCS_OFFER + 16 + 56 < RCS_RUN && RCS_IMEM + 4 * (RCS_RUN + 6) <= 4096,
               "RGC1 private descriptor, list and resident instructions");

static uint32_t word(unsigned i)
{
    return 0x574bb2d1u ^ (0x01020305u * i);
}

static uint32_t *cached(unsigned address)
{
    return (void *)(uintptr_t)(0x80000000u | address);
}

static unsigned transfer_bytes(const struct route *route)
{
    return route->shape & 1 ? 128 : 8;
}

static unsigned issue_slot(const struct route *route, unsigned client)
{
    return RCS_OFFER + ((client == DP) != !!route->order ? route->gap : 0);
}

static bool stage(const struct route *route, struct patch *prior)
{
    const unsigned dp = addresses[route->placement];
    const unsigned bytes = transfer_bytes(route);
    const bool outgoing = route->shape >= OUT8;
    volatile uint32_t *const source = UncachedAddr(cached(SP_ADDRESS));
    volatile uint32_t *const list = UncachedAddr(cached(dp));
    volatile uint32_t *const local = dmem + RCS_LOCAL / 4;

    if (accu_refresh_devices_busy() || vi[0] || vi[9] || (*mi_interrupt & (1 | MI_DP)))
        return false;
    *sp_status = SP_STAGE;
    *pc = RCS_IMEM;
    data_cache_hit_writeback_invalidate(cached(SP_ADDRESS - 16), RAM_BYTES + 32);
    source[-1] = source[RAM_BYTES / 4] = GUARD;
    local[-1] = local[RAM_BYTES / 4] = ~GUARD;
    for (unsigned i = 0; i < RAM_BYTES / 4; ++i) {
        source[i] = outgoing ? ~word(i) : word(i);
        local[i] = outgoing ? word(i) : ~word(i);
    }
    if (prior->primed_bytes != bytes) {
        /* CPU writes to DRAM_ADDR stage the next descriptor. Establish
           the public idle cursor with a completed transfer before the
           scored cohort, then configure the measured descriptor. */
        regs[0] = RCS_LOCAL + RAM_BYTES + 16;
        regs[1] = SP_ADDRESS;
        regs[2] = bytes - 1;
        dma_barrier();
        const uint32_t start = TICKS_READ();
        while (regs[6] && TICKS_READ() - start < 4096) {}
        if (regs[6] || regs[1] != SP_ADDRESS + bytes)
            return false;
        prior->primed_bytes = bytes;
    }
    regs[0] = RCS_LOCAL;
    regs[1] = SP_ADDRESS;
    dmem[RCS_LENGTH / 4] = bytes - 1;
    dmem[RCS_END / 4] = dp + 8;
    dmem[RCS_OBSERVED / 4] = GUARD;

    if (prior->second)
        imem[prior->second] = 0;
    if (prior->tap)
        imem[prior->tap] = 0;
    prior->second = RCS_OFFER + route->gap;
    prior->tap = route->tap ? RCS_OFFER + route->slot : 0;
    imem[issue_slot(route, SP)] = route->clients & SP ? (outgoing ? *rcs_dma_write : *rcs_dma_read) : 0;
    imem[issue_slot(route, DP)] = route->clients & DP ? *rcs_dp_end : 0;
    if (route->tap) {
        const uint32_t *const ops[] = {NULL, rcs_head, rcs_busy, rcs_current, rcs_end};
        imem[prior->tap] = *ops[route->tap];
    }

    /* START and an empty END establish a common initial cursor. The
       RSP later extends that same range by precisely one NOOP word. */
    data_cache_hit_writeback_invalidate(cached(dp - 16), 32);
    list[-1] = list[2] = GUARD;
    list[0] = list[1] = 0;
    dma_barrier();
    dpc[DPC_START] = dp;
    dpc[DPC_END] = dp;
    dma_barrier();
    return dpc[DPC_START] == dp && dpc[DPC_END] == dp && dpc[DPC_CURRENT] == dp &&
           !(dpc[DPC_STATUS] & DPC_BUSY) && (*sp_status & 0x7f) == (SP_STATUS_HALTED | 0x40) &&
           *pc == RCS_IMEM && regs[5] == 0 && regs[6] == 0;
}

static unsigned inspect(struct row *r)
{
    const struct route *t = &r->route;
    const struct rcs_clock *s = &r->clock;
    const unsigned bytes = transfer_bytes(t);
    const unsigned dp = addresses[t->placement], dp_end = dp + ((t->clients & DP) ? 8 : 0);
    const bool outgoing = t->shape >= OUT8;
    const bool sp = t->clients & SP;
    uint32_t cycles;
    unsigned flags = 0;
    if (!accu_count_phase_cycles(s->access, &cycles) ||
        s->release[1] - s->release[0] - 1 > 1 || s->release[2] - s->release[0] != 4 ||
        s->released - s->release[2] > 64 || s->access[2] - s->released > 128 ||
        s->irq[1] - s->irq[0] > 32 || s->irq[1] - s->release[2] > 512 ||
        s->irq[0] - s->release[2] > 512)
        flags |= CLOCK;
    if ((s->ri[0] ^ s->ri[1]) != RI_BANK || !(s->ri[1] & RI_ENABLE) ||
        ((s->ri[1] ^ r->final_ri) & ~RI_BANK) || s->edge[1] - s->edge[0] > 128 ||
        s->prime[0] - s->edge[1] < 768 || s->prime[0] - s->edge[0] > 896 ||
        s->prime[2] != (outgoing ? ~word(0) : word(0)))
        flags |= ANCHOR;

    if ((r->sp_status & 0x7f) != (SP_STATUS_HALTED | SP_STATUS_BROKE | 0x40) ||
        *pc != RCS_IMEM + 4 * (rcs_rsp_break - rcs_rsp + 1) ||
        r->sp_before != SP_ADDRESS + bytes || r->sp_after != r->sp_before ||
        r->current != dp_end || dpc[DPC_START] != dp || dpc[DPC_END] != dp_end ||
        (r->dp_status & DPC_BUSY) || (*mi_interrupt & (1 | MI_DP)) != 1 || vi[0] || vi[9])
        flags |= RETIRE;

    const volatile uint32_t *const source = UncachedAddr(cached(SP_ADDRESS));
    const volatile uint32_t *const list = UncachedAddr(cached(dp));
    const volatile uint32_t *const local = dmem + RCS_LOCAL / 4;
    if (source[-1] != GUARD || source[RAM_BYTES / 4] != GUARD || local[-1] != ~GUARD ||
        local[RAM_BYTES / 4] != ~GUARD || list[-1] != GUARD || list[2] != GUARD || list[0] || list[1])
        flags |= PAYLOAD;
    for (unsigned i = 0; i < RAM_BYTES / 4; ++i) {
        const bool moved = sp && i < bytes / 4;
        if (source[i] != (outgoing && !moved ? ~word(i) : word(i)) ||
            local[i] != (!outgoing && !moved ? ~word(i) : word(i)))
            flags |= PAYLOAD;
    }
    switch (t->tap) {
    case UNTOUCHED:
        if (r->observed != RCS_UNTAPPED)
            flags |= TAP;
        break;
    case HEAD:
        if (r->observed != ~word(0) && (!sp || r->observed != word(0)))
            flags |= TAP;
        break;
    case BUSY:
        if (r->observed > !!sp)
            flags |= TAP;
        break;
    case CURRENT:
    case END:
        if (r->observed != dp && r->observed != dp_end)
            flags |= TAP;
        break;
    }
    const uint32_t state = s->value;
    if (t->probe ? ((state & SP_STATUS_HALTED) && (state & SP_STATUS_DMA_BUSY)) ||
                   !(state & 0x40) || (state & ~0x7fu) : state != 0)
        flags |= TAP;
    return flags;
}

static void take(struct packet *p, struct patch *prior, struct route route, bool record)
{
    const int slot = RCS_OFFER + (int)route.slot;
    if (route.tap && (slot == RCS_OFFER || slot == RCS_OFFER + route.gap))
        return; /* The two command PCs remain reserved in dry visits. */
    ++p->expected;
    if (!record || p->count >= LIMIT || (p->flags & SETUP))
        return;
    struct row *r = &p->rows[p->count++];
    *r = (struct row){.route = route};
    if (!stage(&route, prior)) {
        r->observed = dpc[DPC_END];
        r->sp_status = *sp_status;
        r->dp_status = dpc[DPC_STATUS];
        r->current = dpc[DPC_CURRENT];
        r->final_ri = *ri;
        p->flags |= r->flags = SETUP;
        return;
    }
    r->sp_before = regs[1];
    LIVE.origin = p->origin;
    LIVE.advance = route.advance;
    const uintptr_t port = route.probe ? (uintptr_t)sp_status : 0;
    const unsigned failed = ((rcs_runner *)RCS_CPU)(&LIVE, (uintptr_t)UncachedAddr(cached(SP_ADDRESS)), port, route.phase);
    if (failed) {
        p->flags |= r->flags = SETUP | ANCHOR;
        return;
    }
    r->clock = LIVE.clock;
    r->observed = dmem[RCS_OBSERVED / 4];
    r->sp_status = *sp_status;
    r->dp_status = dpc[DPC_STATUS];
    r->current = dpc[DPC_CURRENT];
    r->final_ri = *ri;
    r->sp_after = regs[1];
    p->flags |= r->flags = inspect(r);
    *sp_status = SP_WSTATUS_CLEAR_INTR;
    dma_barrier();
}

static void cohort(struct packet *p, struct patch *prior, struct route t, bool reverse, bool record)
{
    for (unsigned i = 0; i < ARMS; ++i) {
        t.clients = reverse ? ARMS - 1 - i : i;
        take(p, prior, t, record);
    }
    static const int8_t head_cuts[] = {4, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23,
                                       24, 25, 26, 27, 28, 29, 30, 40, 56};
    static const int8_t busy_cuts[] = {-3, -2, -1, 1, 2, 3, 4, 8, 14, 15, 16, 17, 18, 19,
                                      20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 40, 56};
    static const int8_t current_cuts[] = {-2, 4, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21,
                                         22, 23, 24, 25, 26, 27, 28, 29, 30, 40, 56};
    static const int8_t end_cuts[] = {-3, -2, -1, 1, 2, 3, 4, 5, 7, 12, 48};
    static const struct {
        const int8_t *slots;
        unsigned count;
    } cuts[] = {
        [HEAD] = {head_cuts, sizeof head_cuts}, [BUSY] = {busy_cuts, sizeof busy_cuts},
        [CURRENT] = {current_cuts, sizeof current_cuts}, [END] = {end_cuts, sizeof end_cuts},
    };
    for (unsigned j = HEAD; j <= END; ++j) {
        const unsigned tap = reverse ? HEAD + END - j : j;
        const unsigned client = tap <= BUSY ? SP : DP;
        const unsigned offer = issue_slot(&t, client) - RCS_OFFER;
        for (unsigned i = 0; i < 2; ++i) {
            t.clients = (i ^ reverse) ? BOTH : client;
            t.tap = tap;
            for (unsigned k = 0; k < cuts[tap].count; ++k) {
                const unsigned cut = reverse ? cuts[tap].count - 1 - k : k;
                t.slot = (int)offer + cuts[tap].slots[cut];
                take(p, prior, t, record);
            }
        }
    }
}

static void reversal_schedule(struct packet *p, struct patch *prior, bool record)
{
    static const int8_t busy[] = {-1, 1, 3, 4, 6, 10, 14, 16, 18, 20, 22, 24, 26, 30, 44};
    static const int8_t current[] = {4, 10, 14, 16, 18, 20, 22, 24, 26, 28, 30, 34, 44};
    static const int8_t end[] = {-1, 1, 3, 4, 5, 7, 22, 44};
    static const int8_t anchors[] = {22, 24};
    static const struct {
        const int8_t *slots;
        unsigned count;
    } cuts[] = {
        [BUSY] = {busy, sizeof busy}, [CURRENT] = {current, sizeof current},
        [END] = {end, sizeof end},
    };
    const bool compact = p->profile == 0;
    const bool reverse = p->profile == REVERSAL_REVERSE;
    struct route t = {.gap = 2};
    /* Each advance moves the same cached branch-likely load by one CPU
       clock, measured with Count halves (VR4300 User's Manual §6.3.3).
       Tap PCs are offsets from the first RSP MTC0. */
    for (unsigned i = 0; i <= 6; i += compact ? 6 : 1) {
        t.advance = 48 + (reverse ? 6 - i : i);
        for (unsigned order = 0; order < (compact ? 1u : 2u); ++order) {
            t.order = compact || (order ^ reverse);
            for (unsigned probe = 0; probe < 2; ++probe) {
                t.probe = probe ^ reverse;
                for (unsigned arm = 0; arm < ARMS; ++arm) {
                    t.clients = reverse ? ARMS - 1 - arm : arm;
                    t.tap = t.slot = 0;
                    take(p, prior, t, record);
                    const unsigned last = compact ? CURRENT : END;
                    for (unsigned k = BUSY; k <= last; ++k) {
                        const unsigned tap = reverse ? BUSY + last - k : k;
                        if (!(t.clients & (tap == BUSY ? SP : DP)))
                            continue;
                        t.tap = tap;
                        const int8_t *slots = compact ? anchors : cuts[tap].slots;
                        const unsigned count = compact ? sizeof anchors : cuts[tap].count;
                        for (unsigned j = 0; j < count; ++j) {
                            t.slot = slots[reverse ? count - 1 - j : j];
                            take(p, prior, t, record);
                        }
                    }
                }
            }
        }
    }
}

static void schedule(struct packet *p, struct patch *prior, bool record)
{
    const unsigned profile = p->profile;
    const bool reverse = profile && !(profile & 1);
    struct route t = {.advance = 48};
    if (profile <= CORE_REVERSE) {
        for (unsigned i = 0; i < (profile ? sizeof gaps : 1); ++i) {
            t.gap = profile ? gaps[reverse ? sizeof gaps - 1 - i : i] : 2;
            for (unsigned o = 0; o < 2; ++o) {
                t.order = o ^ reverse;
                if (profile) {
                    cohort(p, prior, t, reverse, record);
                    continue;
                }
                for (unsigned a = 0; a < ARMS; ++a) {
                    t.clients = a;
                    t.tap = t.slot = 0;
                    take(p, prior, t, record);
                    t.tap = HEAD;
                    t.slot = issue_slot(&t, SP) - RCS_OFFER + 18;
                    take(p, prior, t, record);
                    t.slot += 30;
                    take(p, prior, t, record);
                    t.tap = BUSY;
                    t.slot = issue_slot(&t, SP) - RCS_OFFER + 4;
                    take(p, prior, t, record);
                    t.tap = CURRENT;
                    t.slot = issue_slot(&t, DP) - RCS_OFFER + 18;
                    take(p, prior, t, record);
                    t.slot += 30;
                    take(p, prior, t, record);
                    t.tap = END;
                    t.slot = issue_slot(&t, DP) - RCS_OFFER + 4;
                    take(p, prior, t, record);
                }
            }
        }
        return;
    }
    if (profile <= GEOMETRY_REVERSE) {
        /* Alternate pages, direction and length with the same late
           offers, preserving a local witness for each endpoint. */
        static const int8_t cuts[] = {-2, 3, 6, 9, 12, 15, 18, 21, 24, 30, 40, 56};
        const unsigned count = sizeof geometries / sizeof *geometries;
        for (unsigned g = 0; g < count; ++g) {
            const struct geometry *geometry = &geometries[reverse ? count - 1 - g : g];
            t.shape = geometry->shape;
            t.placement = geometry->placement;
            for (unsigned j = 0; j < 4; ++j) {
                const unsigned cell = reverse ? 3 - j : j;
                t.order = cell % 2;
                t.gap = 1 + cell / 2;
                for (unsigned a = 0; a < ARMS; ++a) {
                    t.clients = reverse ? ARMS - 1 - a : a;
                    t.tap = t.slot = 0;
                    take(p, prior, t, record);
                    for (unsigned tap = BUSY; tap <= CURRENT; ++tap) {
                        const unsigned client = tap == BUSY ? SP : DP;
                        if (!(t.clients & client))
                            continue;
                        t.tap = tap;
                        for (unsigned k = 0; k < sizeof cuts; ++k) {
                            t.slot = issue_slot(&t, client) - RCS_OFFER +
                                     cuts[reverse ? sizeof cuts - 1 - k : k];
                            take(p, prior, t, record);
                        }
                        t.tap = t.slot = 0;
                    }
                }
            }
        }
        return;
    }

    /* A separate CPU SP_STATUS treatment. The returned BUSY bit can be
       matched to the swept local BUSY pulse independently of read time. */
    static const uint8_t advances[] = {24, 36, 42, 48, 54, 60, 66, 78};
    static const uint8_t witness_slots[] = {2, 4, 6, 8, 10, 12, 14, 16, 18, 20, 22, 24, 26, 28, 30, 34, 44};
    for (unsigned i = 0; i < sizeof advances; ++i) {
        t.advance = advances[reverse ? sizeof advances - 1 - i : i];
        t.gap = 2;
        for (unsigned o = 0; o < 2; ++o) {
            t.order = o ^ reverse;
            for (unsigned j = 0; j < 2; ++j) {
                t.probe = j ^ reverse;
                for (unsigned a = 0; a < 3; ++a) {
                    const unsigned arm = reverse ? 2 - a : a;
                    t.clients = arm == 2 ? BOTH : arm;
                    t.tap = t.slot = 0;
                    take(p, prior, t, record);
                    for (unsigned tap = BUSY; tap <= CURRENT; ++tap) {
                        const unsigned client = tap == BUSY ? SP : DP;
                        if (!(t.clients & client))
                            continue;
                        t.tap = tap;
                        for (unsigned k = 0; k < sizeof witness_slots; ++k) {
                            const unsigned cut = reverse ? sizeof witness_slots - 1 - k : k;
                            t.slot = issue_slot(&t, client) - RCS_OFFER + witness_slots[cut];
                            take(p, prior, t, record);
                        }
                    }
                }
            }
        }
    }
}

static int local_slot(const struct route *r)
{
    const unsigned client = r->tap <= BUSY ? SP : DP;
    return (int)r->slot + RCS_OFFER - (int)issue_slot(r, client);
}

static bool core_progress(const struct row *r)
{
    static const uint8_t sp_first_current[] = {27, 25, 25, 24, 20, 16};
    static const uint8_t dp_first_head[] = {32, 26, 26, 25, 21, 17};
    const struct route *t = &r->route;
    if (!t->tap)
        return true;
    const int slot = local_slot(t);
    const bool paired = t->clients == BOTH;
    const unsigned base = addresses[t->placement];
    unsigned gap_index = 0;
    while (gaps[gap_index] != t->gap)
        ++gap_index;

    if (t->tap == END) {
        if ((t->clients & DP) && slot >= -1 && slot <= 2)
            return true; /* These taps resolve the early latch aperture. */
        return r->observed == base + ((t->clients & DP) && slot > 0 ? 8 : 0);
    }
    if (t->tap == CURRENT) {
        int first = 16;
        if (paired)
            first = t->order ? 16 - (t->gap == 2) : sp_first_current[gap_index];
        return r->observed == base + ((t->clients & DP) && slot >= first ? 8 : 0);
    }

    const bool active = t->clients & SP;
    if (t->tap == BUSY && paired && t->order && t->gap < 16) {
        /* BUSY deassertion has its own bracket. The incoming word
           can become visible on a different observation slot. */
        if (slot > 20 && slot < 32)
            return true;
        return r->observed == (slot > 0 && slot <= 20);
    }
    int first = 17;
    if (paired) {
        first = t->order ? dp_first_head[gap_index] : 17 - (t->gap == 2);
        /* The first qualification brackets the delayed +1 SP head
           between taps 26 and 32, with the BUSY drain in that range. */
        if (t->order && t->gap == 1 && slot > 26 && slot < 32)
            return true;
    }
    if (t->tap == BUSY)
        return r->observed == (active && slot > 0 && slot < first);
    return r->observed == (active && slot >= first ? word(0) : ~word(0));
}

static bool geometry_progress(const struct row *r)
{
    const struct route *t = &r->route;
    if (!t->tap)
        return true;
    for (unsigned i = 0; i < sizeof geometries / sizeof *geometries; ++i) {
        const struct geometry *g = &geometries[i];
        if (t->shape != g->shape || t->placement != g->placement)
            continue;
        const int slot = local_slot(t);
        if (t->tap == BUSY) {
            const int drain = t->clients == BOTH ? g->busy[t->gap - 1][t->order] : g->solo_busy;
            return r->observed == (slot > 0 && slot < drain);
        }
        const int first = t->clients == BOTH ? g->current[t->gap - 1][t->order] : g->solo_current;
        return r->observed == addresses[t->placement] + (slot >= first ? 8 : 0);
    }
    return false;
}

static bool witness_progress(const struct row *r)
{
    const struct route *t = &r->route;
    if (t->tap) {
        if (t->order && t->clients == BOTH && (t->slot == 22 || t->slot == 24) &&
            (t->advance == 48 || t->advance == 54) && (t->tap == BUSY || t->tap == CURRENT)) {
            const bool initial_order = !t->probe || t->advance == 48;
            return r->observed == (t->tap == BUSY ? (unsigned)initial_order :
                                   addresses[t->placement] + 8 * initial_order);
        }
        const int slot = local_slot(t);
        if (slot >= 44)
            return r->observed == (t->tap == BUSY ? 0 : addresses[t->placement] + 8);
        if (slot == 4)
            return r->observed == (t->tap == BUSY ? 1 : addresses[t->placement]);
        return true;
    }
    if (!t->probe)
        return true;
    const bool busy = r->clock.value & SP_STATUS_DMA_BUSY;
    if (!(t->clients & SP) || t->advance >= 60)
        return !busy;
    if (t->advance == 24)
        return busy == (t->order && t->clients == BOTH);
    if (t->advance == 36 || t->advance == 42 || t->advance == 48)
        return busy;
    return true;
}

static bool reversal_progress(const struct row *r)
{
    const struct route *t = &r->route;
    const int slot = local_slot(t);
    const unsigned base = addresses[t->placement];
    const bool pair = t->clients == BOTH;
    const bool switched = pair && t->order && t->probe && t->advance >= 53;
    switch (t->tap) {
    case BUSY: {
        if (slot <= 0)
            return r->observed == 0;
        /* Guard the common rise and drain cut even when an individual
           boundary tap falls inside the aperture. */
        const bool late_drain = pair && t->order && !switched;
        const int last_busy = late_drain ? 24 : t->order ? 16 : 14;
        const int first_idle = late_drain ? 28 : switched ? 18 : 20;
        if (slot <= last_busy)
            return r->observed == 1;
        return slot < first_idle || r->observed == 0;
    }
    case CURRENT: {
        int first_possible = 16, first_required = 20;
        if (switched) {
            first_possible = first_required = 30;
        } else if (pair && t->order) {
            first_required = 18;
        } else if (pair) {
            first_possible = 26;
            first_required = 28;
        }
        if (slot < first_possible)
            return r->observed == base;
        return slot < first_required || r->observed == base + 8;
    }
    case END:
        return r->observed == base + (slot > 0 ? 8 : 0);
    default:
        return !t->probe || !!(r->clock.value & SP_STATUS_DMA_BUSY) == (!!(t->clients & SP) && !switched);
    }
}

static void reversal_response(struct accu_result *result, const struct route *t, uint32_t cycles)
{
    /* At 159–161 the earlier issuer can occupy the bus alone; by 162
       either issuer suffices. The parked load and earlier openings
       provide the independent short-return band. */
    const unsigned first = t->order ? DP : SP;
    const bool delayed = t->clients && (t->advance <= 49 ||
                         (t->advance <= 52 && (t->clients & first)));
    accu_timing_check(result, cycles, delayed ? 30 : 27, delayed ? 32 : 28);
}

static bool same_cohort(const struct route *a, const struct route *b)
{
    return a->shape == b->shape && a->placement == b->placement && a->gap == b->gap &&
        a->order == b->order && a->probe == b->probe && a->phase == b->phase && a->advance == b->advance;
}

static bool matched(const struct row *a, const struct row *b)
{
    const struct rcs_clock *x = &a->clock, *y = &b->clock;
    const uint32_t xage = x->release[2] - x->edge[1], yage = y->release[2] - y->edge[1];
    return x->ri[1] == y->ri[1] &&
        x->released - x->release[2] == y->released - y->release[2] &&
        xage <= y->release[2] - y->edge[0] && yage <= x->release[2] - x->edge[0];
}

static void grade(struct accu_result *result, struct packet *p, unsigned first, unsigned limit, bool reversal)
{
    const bool geometry = p->profile == GEOMETRY_FORWARD || p->profile == GEOMETRY_REVERSE;
    const bool witness = p->profile >= WITNESS_FORWARD || reversal;
    while (first < limit) {
        const struct row *control[ARMS] = {0};
        unsigned end = first;
        while (end < limit && same_cohort(&p->rows[first].route, &p->rows[end].route)) {
            const struct row *r = &p->rows[end++];
            if (!r->route.tap)
                control[r->route.clients] = r;
        }
        for (unsigned i = first; i < end; ++i) {
            struct row *r = &p->rows[i];
            const struct route *t = &r->route;
            const struct rcs_clock *s = &r->clock;
            const unsigned phase = 2 * ((s->release[2] - p->origin) % 3) + s->release[1] - s->release[0] - 1;
            if (!control[t->clients] || !control[NONE] || !matched(r, control[t->clients]) ||
                !matched(r, control[NONE]) || phase != t->phase)
                p->flags |= r->flags |= ANCHOR;
            bool progress;
            if (reversal)
                progress = reversal_progress(r);
            else if (witness)
                progress = witness_progress(r);
            else
                progress = geometry ? geometry_progress(r) : core_progress(r);
            if (!progress)
                p->flags |= r->flags |= PROGRESS;

            uint32_t cycles = 0;
            accu_count_phase_cycles(s->access, &cycles);
            if (witness) {
                const int opening = 2 * (s->access[2] - s->release[2]) +
                                    (int)(s->access[1] - s->access[0]) -
                                    (int)(s->release[1] - s->release[0]);
                accu_timing_check(result, opening, 211 - t->advance, 211 - t->advance);
            }
            if (!t->probe)
                accu_timing_check(result, cycles, 5, 5);
            else if (reversal)
                reversal_response(result, t, cycles);
            else if (!t->tap) {
                const bool active = t->clients & SP;
                const int lo = active && t->advance == 48 ? 31 : 28;
                const int hi = active && t->advance == 48 ? 32 : t->clients == SP && t->advance == 42 ? 29 : 28;
                accu_timing_check(result, cycles, lo, hi);
            }
        }
        first = end;
    }
    if (p->flags)
        accu_exact(result, p->flags, 0);
}

static void capture(struct accu_result *result)
{
    (void)result;
    struct packet *p = &PACKET;
    p->elapsed = TICKS_READ() - p->elapsed;
    accu_probe_capture(ID, p, offsetof(struct packet, rows) + p->count * sizeof(*p->rows));
}

static void test(struct accu_result *result)
{
    const unsigned profile = accu_test_argument();
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    if ((profile == GEOMETRY_FORWARD || profile == GEOMETRY_REVERSE) && get_memory_size() < 0x800000) {
        accu_skip(result, ACCU_SKIP_EXPANSION);
        return;
    }
    if (!accu_probe_claim_rdp_sp_video(result))
        return;
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    struct packet *p = &PACKET;
    memset(p, 0, offsetof(struct packet, rows));
    p->magic = MAGIC;
    p->version = 2;
    p->stride = sizeof(*p->rows);
    p->profile = profile;
    p->elapsed = TICKS_READ();
    p->source = SP_ADDRESS;
    memcpy(p->lists, addresses, sizeof p->lists);
    p->release_pc = RCS_CPU + 4 * (rcs_cpu_release - rcs_cpu);
    p->load_pc = RCS_CPU + 4 * (rcs_cpu_load - rcs_cpu);
    accu_after_cleanup(capture);

    struct patch prior = {0};
    if (profile < REVERSAL_FORWARD)
        schedule(p, &prior, false);
    const unsigned compact_core = profile == 0 ? p->expected : 0;
    if (profile == 0 || profile >= REVERSAL_FORWARD)
        reversal_schedule(p, &prior, false);
    const unsigned expected = p->expected;
    p->expected = 0;
    const size_t bytes = (rcs_cpu_end - rcs_cpu) * 4;
    if (expected > LIMIT || bytes > ACCU_rcs_cpu_BYTES) {
        p->flags = SETUP | CODE;
    } else if (!accu_probe_quiet_ntsc_video() || accu_refresh_devices_busy()) {
        p->flags = SETUP;
    } else {
        *mask = 0x5556u; /* Enable only SP, with the original mask saved by the claim. */
        p->reference = accu_rdp_entry_phase(&p->origin);
        if (!p->reference)
            p->origin = TICKS_READ();
        accu_install_code((void *)RCS_CPU, rcs_cpu, bytes);
        for (unsigned i = 0; i < (unsigned)(rcs_rsp_end - rcs_rsp); ++i)
            imem[i] = rcs_rsp[i];
        dma_barrier();
        if (profile < REVERSAL_FORWARD)
            schedule(p, &prior, true);
        if (profile == 0 || profile >= REVERSAL_FORWARD)
            reversal_schedule(p, &prior, true);
    }

    p->expected = expected;
    accu_exact(result, p->count == expected ? p->flags : p->flags | SETUP, 0);
    if (!p->flags && p->count == expected) {
        if (compact_core)
            grade(result, p, 0, compact_core, false);
        grade(result, p, compact_core, p->count, compact_core || profile >= REVERSAL_FORWARD);
    }
}

static const struct accu_parameter_range ranges[] = {
    {CORE_FORWARD, CORE_REVERSE, 1, "Command separation and separate local taps"},
    {GEOMETRY_FORWARD, GEOMETRY_REVERSE, 1, "Repeat near boundaries with other DMA geometries"},
    {WITNESS_FORWARD, WITNESS_REVERSE, 1, "Independent local taps with a CPU SP_STATUS probe"},
    {REVERSAL_FORWARD, REVERSAL_REVERSE, 1, "Single-clock CPU SP_STATUS opening sweep"},
};
static const struct accu_parameters parameters = {.ranges = ranges, .range_count = sizeof ranges / sizeof *ranges};
const struct accu_test_meta accu_meta_2689 = {.parameters = &parameters};

#include "cbus_late_contender.inc"

#include "dp_local_parcel.inc"
#include "dp_local_vi_return.inc"
#include "sp_quiet_launch_vi.inc"

ACCU_TEST_TABLE(accu_rcp_command_spacing_tests) = {
    {ID, "rcp.sp-dp-command-spacing (CPU clocks)", test,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_2689},
    {LCC_ID, "sp.late-cpu-dma-contender", lcc_test,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI | ACCU_TEST_RCP_PHASE_ENTRY, .meta = &accu_meta_4126},
    {DLP_ID, "rcp.dp-local-parcel-release", dp_local_parcel,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_4136},
    {DVC_ID, "rcp.dp-local-vi-return", dvc_test,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_4139},
    {QSL_ID, "rcp.sp-quiet-launch-vi-phase", qsl_test,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_4141},
    {0},
};
