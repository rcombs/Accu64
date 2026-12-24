#include "mmio_bus_layout.h"

#include "device_overlap.h"
#include "probe_capture.h"
#include "probe_devices.h"
#include "rdp/rdp_test.h"
#include "rdp/rdp_vi.h"
#include "scratch_code.h"
#include "test_policy.h"

#include <rdk.h>
#include <string.h>

enum { ID = 2433, MAGIC = 0x4d424331, VISITS = 2 };
enum { DRY, DMEM, IMEM, T_SP_STATUS, T_DP_STATUS, T_DP_CLOCK, DPS,
       MI, VI, AI, PI, RI, SI, CART, PIF, RAM, TARGETS,
       DMEM_OTHER = TARGETS + 1, DMEM_STORE, DMEM_OTHER_STORE, IMEM_STORE, DMEM_INTERIOR };
enum { QUIET, SP_DMA, DP_MAPPED, DP_XBUS, PI_DMA, SI_DMA, AI_DMA,
       SP_LOCAL, SP_COP0, DP_COP0, VI_CLOSED, VI_OPEN, PEERS, PAIRS = PEERS, ALIAS, DP_ALIAS,
       PORT_ALU, PORT_LW, PORT_CPU_SW, PORT_RSP_SW, PORT_DMA_IN, PORT_DMA_OUT, PORT_END };
enum { MATRIX = 1, ORDERED = 2, REQUESTERS = 3, SP_PORTS = 4, PIF_SP_SCOPE = 5, PIF_SP_RD64B = 6, SP_RETURN_SCOPE = 7, SP_TRAIN_SCOPE = 8 };
enum { SP_TRAIN_PAGES = 9, SP_SINGLE_PAGES = 10, SP_FIRST_GRANT = 11 };
enum { SP_COMMAND_PHASE = 12, SP_COMMAND_REVERSE = 13 };
enum { SP_CONTINUATION = 14, SP_CONTINUATION_REVERSE = 15 };
enum { DMA_BYTES = 512, COMMAND_BYTES = 896, XBUS_START = 0x400,
       RSP_ENTRY = 0x680, RSP_RESULT = 0x114, SP_DEST = 0x200,
       LIMIT = 131072, H_OPEN = 0x006c02ec, V_OPEN = 0x002501ff, LINE = 104 };
enum { BAD_SETUP = 1, BAD_DRAIN = 2, BAD_DATA = 4, BAD_CLOCK = 8, BAD_VALUE = 16 };
#define GUARD UINT32_C(0x5d7124c3)
#define SEED UINT32_C(0x3a572120)
#define NEW_TAG UINT32_C(0x47b294d3)
#define SCAN 0x560000 /* Shared expansion-memory scanout surface used by the raster probes. */

struct aperture { uint32_t lo, hi; };
struct plan {
    uint32_t offer_addr, offer_data, target, witness, age, cut;
    struct aperture offer, probe;
    uint32_t value;
    struct aperture sample;
    uint32_t progress, cause_before, cause_after;
};
struct row {
    uint32_t visit, peer, target, second, flags;
    uint32_t ri_before, ri_after, beam, expected, terminal;
    struct plan run;
    uint32_t h_start;
    union { uint32_t second_terminal, refresh_age; };
};
struct packet {
    uint32_t magic, version, mode, count, stride, flags, access_pc;
    uint32_t video, h, v, pif, sp_source, dp_source, pi_source;
    struct row rows[];
};
#define REPORT (*(struct packet *)ACCU_SCRATCH(probe_packet))
#define WORK (*(struct plan *)ACCU_SCRATCH(dcr_work))
#define SAVED (*(struct saved *) (ACCU_SCRATCH(dcr_work) + sizeof(struct plan)))
struct saved { uint32_t pi_dram, pi_cart, si_dram, pending; struct aperture edge; };

static volatile uint32_t *const sp = (void *)0xa4040000;
static volatile uint32_t *const sp_pc = (void *)0xa4080000;
static volatile uint32_t *const dmem = (void *)0xa4000000;
static volatile uint32_t *const imem = (void *)0xa4001000;
static volatile uint32_t *const vi = (void *)0xa4400000;
static volatile uint32_t *const ai = (void *)0xa4500000;
static volatile uint32_t *const pi = (void *)0xa4600000;
static volatile uint32_t *const si = (void *)0xa4800000;
static volatile const uint32_t *const pif = (void *)0xbfc007c0;
static volatile const uint32_t *const ri = (void *)0xa4700000;
static bool io_owned;
static volatile uint32_t *const commands = (void *)(0xa0000000u | ((ACCU_SCRATCH_BASE + ACCU_dcr_commands_OFFSET) & 0x7fffff));
#define BUFFER ((volatile uint32_t *)UncachedAddr(ACCU_SCRATCH(dcr_source)))

/* SGI RSP Programmer's Guide §§4.2–4.4, and SDK PR/rcp.h memory map.
 * Each port here is a CPU address. The RSP and DPC have separate routes. */
static const uint32_t addresses[TARGETS] = {
    [DRY] = SEED, [DMEM] = 0xa4000108, [IMEM] = 0xa4001800,
    [T_SP_STATUS] = 0xa4040010, [T_DP_STATUS] = 0xa410000c, [T_DP_CLOCK] = 0xa4100010,
    [DPS] = 0xa4200000, /* DPS TMEM BIST register, read only in this test. */
    [MI] = 0xa4300008, [VI] = 0xa4400010, [AI] = 0xa4500004,
    [PI] = 0xa4600010, [RI] = 0xa4700010, [SI] = 0xa4800018,
    [CART] = 0xb0000000, [PIF] = 0xbfc007c0,
    [RAM] = 0xa0000000u | ((ACCU_SCRATCH_BASE + ACCU_dcr_source_OFFSET + 0xc00) & 0x7fffff),
};
static const uint16_t ages[PEERS][7] = {
    [QUIET] = {16, 32, 64, 128, 224, 384, 1024},
    [SP_DMA] = {16, 32, 64, 96, 128, 224, 576},
    [DP_MAPPED] = {16, 32, 64, 96, 128, 224, 576},
    [DP_XBUS] = {16, 32, 64, 96, 128, 224, 576},
    [PI_DMA] = {16, 64, 128, 224, 384, 576, 1536},
    [SI_DMA] = {16, 128, 256, 512, 1024, 2048, 4096},
    [AI_DMA] = {16, 96, 768, 1420, 2800, 6000, 12000},
    [SP_LOCAL] = {16, 32, 64, 96, 128, 224, 576},
    [SP_COP0] = {16, 32, 64, 96, 128, 224, 576},
    [DP_COP0] = {16, 32, 64, 96, 128, 224, 576},
    [VI_CLOSED] = {16, 64, 128, 224, 384, 576, 1024},
    [VI_OPEN] = {16, 64, 128, 224, 384, 576, 1024},
};
enum { CUTS = 6, MAX_ROWS = VISITS * PEERS * TARGETS * CUTS };

extern const uint32_t accu_mbc_anchored[], accu_mbc_image[], accu_mbc_image_end[], accu_mbc_access[], accu_mbc_witness[];

_Static_assert(sizeof(struct plan) == 64 && offsetof(struct plan, cause_after) == MBC_CAUSE_AFTER &&
               sizeof(struct plan) + sizeof(struct saved) <= ACCU_dcr_work_BYTES &&
               sizeof REPORT + MAX_ROWS * sizeof(struct row) <= ACCU_probe_packet_BYTES, "MBC packet and sampler layout");
_Static_assert(DMA_BYTES * 3 + 16 <= ACCU_dcr_source_BYTES && COMMAND_BYTES + 8 <= ACCU_dcr_commands_BYTES,
               "Keep DMA source, destination, quiet control and command guards disjoint");

static bool idle(volatile uint32_t *port, unsigned mask)
{
    const uint32_t start = TICKS_READ();
    do {
        if (!(*port & mask))
            return true;
    } while (TICKS_READ() - start < LIMIT);
    return false;
}

static void restore_io(void)
{
    if (idle(pi + 4, 3)) {
        if (!(SAVED.pending & 0x10))
            pi[4] = 2;
        pi[0] = SAVED.pi_dram;
        pi[1] = SAVED.pi_cart;
    }
    if (idle(si + 6, 3)) {
        if (!(SAVED.pending & 2))
            si[6] = 0;
        si[0] = SAVED.si_dram;
    }
    dma_barrier();
}

static void restore(void)
{
    if (io_owned)
        restore_io();
    accu_overlap_ai_restore();
    accu_probe_restore_rdp_sp_video();
}

static uint32_t source_word(unsigned i)
{
    return SEED ^ (i * 0x391d2e51u);
}

static uint32_t pi_destination(void)
{
    return (REPORT.sp_source + 0x47f) & ~127u;
}

static volatile uint32_t *pi_buffer(void)
{
    return (void *)(uintptr_t)(0xa0000000u | pi_destination());
}

static volatile const uint32_t *pi_rom(void)
{
    return (void *)(uintptr_t)(0xa0000000u | REPORT.pi_source);
}

static void stage_rsp(unsigned peer, uint32_t target)
{
    const unsigned op = peer == SP_COP0 ? 0x40092000u :   /* mfc0 r9, SP_STATUS */
                        peer == DP_COP0 ? 0x40094800u :   /* mfc0 r9, DPC_END */
                        peer == ALIAS ? 0x8d490000u | (target & 0xffffu) : 0x8c090108u;
    const unsigned alias = target & 0xffcu;
    if (peer == ALIAS)
        dmem[alias / 4] = source_word(alias / 4);
    const uint32_t code[] = {
        0xac080118, 0xac09011c, 0xac0a0120,
        0x3c0a0000u | (target >> 16),  /* lui r10, high part of CPU address */
        0x34080040, 0x34090000, op,   /* 64 reads at the same slot. */
        0x2508ffff, 0x1500fffd, 0,
        0xac090000u | RSP_RESULT,
        0x8c080118, 0x8c09011c, 0x8c0a0120, 13, 0,
    };
    for (unsigned i = 0; i < sizeof code / sizeof *code; ++i)
        imem[RSP_ENTRY / 4 + i] = code[i];
    *sp_pc = RSP_ENTRY;
    dma_barrier();
}

static bool rsp_peer(unsigned peer)
{
    return (peer >= SP_LOCAL && peer <= DP_COP0) || peer == ALIAS;
}

static bool align_video(unsigned peer)
{
    if (peer != VI_OPEN && peer != VI_CLOSED)
        return true;
    const uint32_t start = TICKS_READ();
    while ((vi[4] & 0x3fe) == LINE)
        if (TICKS_READ() - start > LIMIT * 8)
            return false;
    while ((vi[4] & 0x3fe) != LINE)
        if (TICKS_READ() - start > LIMIT * 8)
            return false;
    return true;
}

static void dp_prepare(unsigned peer, uint32_t tag, struct plan *p)
{
    const bool xbus = peer == DP_XBUS;
    const uint32_t start = xbus ? XBUS_START : REPORT.dp_source;
    dpc[DPC_STATUS] = xbus ? 0x16 : 0x15;
    dpc[DPC_START] = tag | start;
    p->offer_addr = 0xa4100004;
    p->offer_data = tag | (start + COMMAND_BYTES);
}

static void prepare_peer(struct row *r)
{
    struct plan *const p = &r->run;
    const unsigned peer = r->peer;
    p->witness = 0xa4300008;
    if (peer == SP_DMA) {
        sp[0] = SP_DEST;
        sp[1] = REPORT.sp_source;
        dmem[SP_DEST / 4] = GUARD;
        dmem[(SP_DEST + DMA_BYTES - 4) / 4] = GUARD;
        p->offer_addr = 0xa4040008;
        p->offer_data = DMA_BYTES - 1;
        p->witness = 0xa4040004;
        r->expected = REPORT.sp_source + DMA_BYTES;
    } else if (peer == DP_MAPPED || peer == DP_XBUS || peer == DP_ALIAS) {
        /* DPC START/END expose only 24 address bits (SGI RSP Guide
           §4.4, registers c8–c11). The common suffix holds guarded NOPs. */
        const uint32_t tag = peer == DP_ALIAS ? addresses[r->target] & 0xff000000u : 0;
        dp_prepare(peer, tag, p);
        p->witness = 0xa4100008;
        r->expected = p->offer_data & 0xffffffu;
    } else if (peer == PI_DMA) {
        volatile uint32_t *const dest = pi_buffer();
        r->expected = pi_rom()[0];
        dest[0] = GUARD;
        dest[DMA_BYTES / 4 - 1] = GUARD;
        pi[0] = pi_destination();
        pi[1] = REPORT.pi_source;
        p->offer_addr = 0xa460000c;
        p->offer_data = DMA_BYTES - 1;
        p->witness = 0xa4600010;
    } else if (peer == SI_DMA) {
        BUFFER[2 * DMA_BYTES / 4] = ~REPORT.pif;
        si[0] = REPORT.sp_source + 2 * DMA_BYTES;
        p->offer_addr = 0xa4800004;
        p->offer_data = 0x1fc007c0;
        p->witness = 0xa4800018;
        r->expected = REPORT.pif;
    } else if (peer == AI_DMA) {
        ai[0] = REPORT.sp_source + 0x800;
        ai[2] = 1;
        ai[4] = 1520;
        ai[5] = 15;
        p->offer_addr = 0xa4500004;
        p->offer_data = 32;
        p->witness = 0xa4500004;
    } else if (rsp_peer(peer)) {
        sp[4] = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_BROKE | SP_WSTATUS_CLEAR_INTR_BREAK |
                SP_WSTATUS_CLEAR_SSTEP | SP_WSTATUS_CLEAR_INTR;
        sp[0] = SP_DEST;

        const uint32_t target = addresses[r->target];
        if (peer == ALIAS)
            r->second_terminal = dmem[(target & 0xffcu) / 4];
        stage_rsp(peer, target);
        dmem[RSP_RESULT / 4] = GUARD;
        p->offer_addr = 0xa4040010;
        p->offer_data = SP_WSTATUS_CLEAR_HALT;
        p->witness = 0xa4040010;
        r->expected = peer == SP_COP0 ? 0 : peer == DP_COP0 ? dpc[DPC_END] :
                      peer == ALIAS ? source_word((target & 0xffcu) / 4) : SEED;
    } else if (peer == VI_CLOSED || peer == VI_OPEN) {
        p->witness = 0xa4400010;
    } else if (peer == PAIRS) {
        p->witness = addresses[r->second];
    }
}

static bool finish(struct row *r)
{
    const unsigned peer = r->peer;
    if (peer == SP_DMA) {
        if (!idle(sp + 4, SP_STATUS_DMA_BUSY | SP_STATUS_DMA_FULL))
            return false;
        r->terminal = sp[1];
        if (dmem[SP_DEST / 4] != source_word(0) ||
            dmem[(SP_DEST + DMA_BYTES - 4) / 4] != source_word(DMA_BYTES / 4 - 1))
            r->flags |= BAD_DATA;
    } else if (peer == DP_MAPPED || peer == DP_XBUS || peer == DP_ALIAS) {
        if (!accu_rdp_wait_dp())
            return false;
        r->terminal = dpc[DPC_CURRENT];
        *mi_mode = 0x800;
    } else if (peer == PI_DMA) {
        if (!idle(pi + 4, 3))
            return false;
        r->terminal = pi_buffer()[0];

        const uint32_t status = pi[4];
        if ((status & 4) && r->target != CART)
            r->flags |= BAD_DATA;
        if (status & 4)
            pi[4] = 1; /* Clear the I/O collision after DMA ownership ends. */
        if (pi_buffer()[DMA_BYTES / 4 - 1] != pi_rom()[DMA_BYTES / 4 - 1])
            r->flags |= BAD_DATA;
        if (!(SAVED.pending & 0x10))
            pi[4] = 2;
    } else if (peer == SI_DMA) {
        if (!idle(si + 6, 3))
            return false;
        r->terminal = BUFFER[2 * DMA_BYTES / 4];
        if (!(SAVED.pending & 2))
            si[6] = 0;
    } else if (peer == AI_DMA) {
        if (!accu_overlap_ai_drain())
            return false;
        r->terminal = ai[1];
    } else if (rsp_peer(peer)) {
        if (!idle(sp + 4, SP_STATUS_DMA_BUSY | SP_STATUS_DMA_FULL))
            return false;

        const uint32_t start = TICKS_READ();
        while (!(sp[4] & SP_STATUS_HALTED))
            if (TICKS_READ() - start > LIMIT)
                return false;
        r->terminal = dmem[RSP_RESULT / 4];
        if ((sp[4] & (SP_STATUS_HALTED | SP_STATUS_BROKE)) != (SP_STATUS_HALTED | SP_STATUS_BROKE))
            r->flags |= BAD_DATA;
        if (peer == ALIAS)
            dmem[(addresses[r->target] & 0xffcu) / 4] = r->second_terminal;
    }
    dma_barrier();
    return true;
}

static bool valid_value(const struct row *r, unsigned target, uint32_t value)
{
    switch (target) {
    case DRY: return value == SEED;
    case DMEM: return r->peer == ALIAS || value == SEED;
    case IMEM: return value == SEED;
    case T_DP_CLOCK: return value <= 0xffffffu;
    case MI: return value <= 0x3fu;
    case VI: return value < 0x400u;
    case AI: return value <= 32;
    case RI: return ((value ^ r->ri_before) & ~0x10000u) == 0;
    case CART: return r->peer == PI_DMA || value == 0x80371240u;
    case PIF: return r->peer == SI_DMA || value == REPORT.pif;
    case RAM: return value == GUARD;
    default: return true;
    }
}

static bool terminal_matches(const struct row *r)
{
    return (r->peer == SP_COP0 ? r->terminal & 15u : r->terminal) == r->expected;
}

static void grade(struct row *r)
{
    const struct plan *const p = &r->run;
    if (!terminal_matches(r) || !(r->ri_before & r->ri_after & 0x20000u))
        r->flags |= BAD_DATA;
    if (p->offer.hi - p->offer.lo > LIMIT || p->probe.lo - p->offer.lo < p->age ||
        p->probe.hi - p->probe.lo > LIMIT || p->sample.lo - p->offer.lo < p->cut ||
        p->sample.hi - p->sample.lo > LIMIT || p->sample.lo - p->probe.hi > LIMIT)
        r->flags |= BAD_CLOCK;

    if (r->target == DRY && (p->probe.hi - p->probe.lo < 1 || p->probe.hi - p->probe.lo > 3))
        r->flags |= BAD_VALUE;
    if (!valid_value(r, r->target, p->value) ||
        (r->peer == PAIRS && !valid_value(r, r->second, p->progress)))
        r->flags |= BAD_VALUE;
}

static bool trial(unsigned visit, unsigned peer, unsigned target, unsigned second, unsigned age, unsigned delay)
{
    struct row *const r = &REPORT.rows[REPORT.count++];
    *r = (struct row){.visit = visit, .peer = peer, .target = target, .second = second,
                      .run = {.target = target == TARGETS ? 0 : addresses[target],
                              .age = age, .cut = age + delay}};
    prepare_peer(r);
    struct row contender = {.peer = second};
    const bool paired = REPORT.mode == REQUESTERS;

    if (paired) {
        prepare_peer(&contender);
        if (contender.run.offer_addr) {
            r->run.target = contender.run.offer_addr;
            r->run.value = contender.run.offer_data;
        }
    }
    r->ri_before = ri[4];
    if (!align_video(paired ? second : peer)) {
        r->flags = BAD_SETUP;
        REPORT.flags |= r->flags;
        return false;
    }
    r->beam = vi[4];
    r->h_start = vi[9];
    WORK = r->run;
    void *const code = ACCU_SCRATCH(dcr_code);

    const uint32_t tap = paired && contender.run.offer_addr ? 0xaca20000u :
                         target == DRY ? 0x00a01025u : 0x8ca20000u;
    accu_install_code((uint32_t *)code + (accu_mbc_access - accu_mbc_image), &tap, sizeof tap);
    if (!paired && age == 32 && (target == DMEM || target == IMEM) && (peer == QUIET || peer == SP_DMA)) {
        /* Reciprocal visits exercise early and late offers in the same RI interval. */
        const unsigned delay = visit ? 2752 : 160;
        void (*anchored)(struct plan *, void *, unsigned, struct aperture *) =
            (void *)((uint32_t *)code + (accu_mbc_anchored - accu_mbc_image));
        anchored(&WORK, code, delay, &SAVED.edge);
        const unsigned lo = WORK.offer.lo - SAVED.edge.hi, hi = WORK.offer.hi - SAVED.edge.lo;
        r->refresh_age = (lo << 16) | hi;
        if (SAVED.edge.lo == SAVED.edge.hi || lo < delay || hi > delay + 56 ||
            WORK.probe.lo - WORK.offer.lo != 38 || WORK.probe.lo - WORK.offer.hi != 36)
            r->flags |= BAD_CLOCK;
    } else {
        ((void (*)(struct plan *, void *))code)(&WORK, code);
    }
    r->run = WORK;

    if (!finish(r))
        r->flags |= BAD_DRAIN;
    if (paired) {
        if (!finish(&contender))
            r->flags |= BAD_DRAIN;
        r->second_terminal = contender.terminal;
        if (peer == DP_COP0 && (second == DP_MAPPED || second == DP_XBUS) && r->terminal == contender.expected)
            r->expected = contender.expected;
        if (second == DP_COP0 && (peer == DP_MAPPED || peer == DP_XBUS) && contender.terminal == r->expected)
            contender.expected = r->expected;

        if (contender.flags || !terminal_matches(&contender))
            r->flags |= BAD_DATA;
    }
    if (!(r->flags & BAD_DRAIN))
        r->ri_after = ri[4];
    grade(r);
    REPORT.flags |= r->flags;
    return !(r->flags & BAD_DRAIN);
}

static bool video(bool open)
{
    vi[1] = SCAN;
    vi[2] = 320;
    vi[3] = 1023;
    vi[11] = 0;
    vi[12] = 0x200;
    vi[13] = 0x400;
    return accu_vi_start_scanout(0x13016, open ? H_OPEN : 0, V_OPEN);
}

static void quiet_video(void)
{
    accu_vi_stop_scanout();
}

static bool run_matrix(unsigned mode)
{
    const unsigned max_peer = mode == MATRIX ? PEERS : SP_LOCAL;
    for (unsigned pass = 0; pass < VISITS; ++pass) {
        for (unsigned i = 0; i < max_peer; ++i) {
            const unsigned peer = pass ? max_peer - 1 - i : i;
            if ((peer == VI_CLOSED || peer == VI_OPEN) && !video(peer == VI_OPEN))
                return false;
            for (unsigned j = 0; j < TARGETS; ++j) {
                const unsigned target = pass ? TARGETS - 1 - j : j;
                /* Even one RI_REFRESH read can stall active SP or DPC
                   traffic (see docs/refresh.md). Their RI samples bracket
                   the transfer through the common setup and drain path. */
                if (target == RI && (peer == SP_DMA || peer == DP_MAPPED || peer == DP_XBUS))
                    continue;
                for (unsigned k = 0; k < (mode == MATRIX ? CUTS : 1); ++k) {
                    const unsigned cut = pass ? CUTS - 1 - k : k;
                    const unsigned age = ages[peer][mode == MATRIX ? cut + (cut >= 4) : 1];
                    if (!trial(pass, peer, target, 0, age, 28))
                        return false;
                }
            }
            if (peer == VI_CLOSED || peer == VI_OPEN)
                quiet_video();
        }
    }
    return true;
}

static bool run_ordered(void)
{
    for (unsigned pass = 0; pass < VISITS; ++pass)
        for (unsigned i = 0; i < TARGETS; ++i) {
            const unsigned target = pass ? TARGETS - 1 - i : i;
            for (unsigned j = 1; j < TARGETS; ++j) {
                const unsigned second = pass ? TARGETS - j : j;
                if (!trial(pass, PAIRS, target, second, 32, 0) ||
                    !trial(pass, PAIRS, target, second, 32, 256))
                    return false;
            }
            if (target != DRY && (!trial(pass, ALIAS, target, 0, 40, 32) ||
                                  (target != RI && !trial(pass, DP_ALIAS, target, 0, 40, 32))))
                return false;
        }
    return true;
}

static unsigned unit(unsigned peer)
{
    if (rsp_peer(peer))
        return SP_DMA;
    return peer == DP_XBUS ? DP_MAPPED : peer;
}

static bool run_requesters(void)
{
    static const uint16_t skews[] = {16, 48, 96, 224, 576};
    for (unsigned pass = 0; pass < VISITS; ++pass)
        for (unsigned i = 0; i < PEERS; ++i) {
            const unsigned second = pass ? PEERS - 1 - i : i;
            const bool video_peer = second == VI_CLOSED || second == VI_OPEN;
            if (video_peer && !video(second == VI_OPEN))
                return false;
            for (unsigned j = SP_DMA; j < VI_CLOSED; ++j) {
                const unsigned primary = pass ? VI_CLOSED + SP_DMA - 1 - j : j;
                if (unit(primary) == unit(second))
                    continue;
                const unsigned count = sizeof skews / sizeof *skews;
                for (unsigned k = 0; k < count; ++k) {
                    const unsigned slot = pass ? count - 1 - k : k;
                    if (!trial(pass, primary, second == QUIET || video_peer ? DRY : TARGETS,
                               second, skews[slot], 28))
                        return false;
                }
            }
            if (video_peer)
                quiet_video();
        }
    return true;
}

enum { PORT_BYTES = 320, PORT_OTHER = 0x188, PORT_RESULT = 0x114, PORT_DMA_OUTPUT = 0xa00,
       PORT_INTERIOR = SP_DEST + 0x38, PORT_BOUNDARY = SP_DEST + 0x78 };

static bool port_dma(unsigned peer)
{
    return peer == PORT_DMA_IN || peer == PORT_DMA_OUT;
}

static unsigned port_word(unsigned peer)
{
    return port_dma(peer) ? PORT_BOUNDARY : 0x108;
}

static uint32_t *port_code(void)
{
    return (void *)ACCU_SCRATCH(dcr_code);
}

static void stage_port_worker(unsigned peer)
{
    const unsigned word = port_word(peer);
    uint32_t code[80] = {
        0xac080128, 0xac09012c, 0xac0a0130,
        0x3c090000u | (NEW_TAG >> 16),
        0x35290000u | (NEW_TAG & 0xffffu),
        0x34080000u | (PORT_BYTES - 1),
        [40] = 0x8c0a0000u | word,
        [41] = 0x40083000, /* mfc0 r8, SP_DMA_BUSY. */
        [42] = 0xac0a0000u | PORT_RESULT,
        [43] = 0xac080000u | (PORT_RESULT + 4),
        [44] = 0x40080800, /* mfc0 r8, SP_DRAM_ADDR. */
        [45] = 0xac080000u | (PORT_RESULT + 8),
        [74] = 0x8c080128, 0x8c09012c, 0x8c0a0130, 13, 0,
    };
    if (peer == PORT_ALU)
        code[40] = 0x01205025u; /* or r10,r9,zero */
    if (peer == PORT_LW)
        for (unsigned i = 8; i < 72; ++i)
            if (i < 40 || i > 45)
                code[i] = 0x8c0a0000u | word;
    if (peer == PORT_RSP_SW)
        code[39] = 0xac090000u | word;
    if (port_dma(peer))
        code[6] = peer == PORT_DMA_IN ? 0x40881000u : 0x40881800u;
    for (unsigned i = 0; i < sizeof code / sizeof *code; ++i)
        imem[RSP_ENTRY / 4 + i] = code[i];
    *sp_pc = RSP_ENTRY;
    sp[4] = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_BROKE | SP_WSTATUS_CLEAR_INTR |
            SP_WSTATUS_CLEAR_SSTEP | SP_WSTATUS_SET_INTR_BREAK;
    dmem[word / 4] = SEED;
    dmem[PORT_OTHER / 4] = GUARD;
    dmem[PORT_RESULT / 4] = GUARD;
    dmem[PORT_RESULT / 4 + 1] = GUARD;
    dmem[PORT_RESULT / 4 + 2] = GUARD;

    if (port_dma(peer)) {
        const bool incoming = peer == PORT_DMA_IN;
        for (unsigned i = 0; i < PORT_BYTES / 4; ++i) {
            dmem[SP_DEST / 4 + i] = incoming ? SEED : source_word(i);
            BUFFER[PORT_DMA_OUTPUT / 4 + i] = GUARD;
        }
        if (incoming)
            dmem[word / 4] = NEW_TAG;
        dmem[(SP_DEST + PORT_BYTES) / 4] = GUARD;
        BUFFER[(PORT_DMA_OUTPUT + PORT_BYTES) / 4] = GUARD;
        sp[0] = SP_DEST;
        sp[1] = REPORT.sp_source + (incoming ? 0 : PORT_DMA_OUTPUT);
    }
    dma_barrier();
}

static bool port_trial(unsigned visit, unsigned peer, unsigned target, unsigned age, unsigned cut)
{
    const bool store = target == DMEM_STORE || target == DMEM_OTHER_STORE || target == IMEM_STORE;
    const unsigned word = port_word(peer);
    const uint32_t addr = target == DMEM || target == DMEM_STORE ? 0xa4000000u + word :
                          target == DMEM_OTHER || target == DMEM_OTHER_STORE ? 0xa4000000u + PORT_OTHER :
                          target == DMEM_INTERIOR ? 0xa4000000u + PORT_INTERIOR :
                          target == IMEM_STORE ? addresses[IMEM] : addresses[target];
    struct row *const r = &REPORT.rows[REPORT.count++];
    *r = (struct row){.visit = visit, .peer = peer, .target = target, .second = DRY,
        .run = {.offer_addr = 0xa4040010, .offer_data = SP_WSTATUS_CLEAR_HALT,
                .target = addr, .age = age, .cut = cut, .value = NEW_TAG}};
    stage_port_worker(peer);
    imem[0x800 / 4] = SEED;
    r->beam = vi[4];
    r->h_start = vi[9];
    r->ri_before = ri[4];
    WORK = r->run;

    const uint32_t tap = target == DRY ? 0x00a01025u : store ? 0xaca20000u : 0x8ca20000u;
    accu_install_code(port_code() + (accu_mbc_access - accu_mbc_image), &tap, sizeof tap);
    ((void (*)(struct plan *, void *))port_code())(&WORK, port_code());
    r->run = WORK;
    const uint32_t start = TICKS_READ();
    while (!(sp[4] & SP_STATUS_HALTED))
        if (TICKS_READ() - start > LIMIT) {
            r->flags = BAD_DRAIN;
            REPORT.flags |= r->flags;
            return false;
        }

    if (!idle(sp + 4, SP_STATUS_DMA_BUSY | SP_STATUS_DMA_FULL)) {
        r->flags = BAD_DRAIN;
        REPORT.flags |= r->flags;
        return false;
    }
    r->terminal = dmem[PORT_RESULT / 4];
    const uint32_t busy = dmem[PORT_RESULT / 4 + 1];
    const uint32_t cursor = dmem[PORT_RESULT / 4 + 2];
    r->second_terminal = (cursor << 1) | (busy & 1);

    const uint32_t tag = port_dma(peer) ? source_word((word - SP_DEST) / 4) : SEED;
    r->expected = peer == PORT_ALU ? NEW_TAG : tag;
    if (!(sp[4] & SP_STATUS_BROKE) || !(*mi_interrupt & 1u) || busy > 1)
        r->flags |= BAD_DATA;
    if (r->terminal != r->expected && !(r->terminal == NEW_TAG &&
        (target == DMEM_STORE || peer == PORT_RSP_SW || peer == PORT_DMA_IN)))
        r->flags |= BAD_DATA;
    if ((!store && target == DMEM && r->run.value != tag &&
         !((peer == PORT_RSP_SW || peer == PORT_DMA_IN) && r->run.value == NEW_TAG)) ||
        (target == DMEM_INTERIOR && r->run.value != source_word((PORT_INTERIOR - SP_DEST) / 4) &&
         !(peer == PORT_DMA_IN && r->run.value == SEED)) ||
        (target == DMEM_OTHER && r->run.value != GUARD) ||
        (target == IMEM && r->run.value != SEED) || (target == DRY && r->run.value != SEED) ||
        (target == DMEM_STORE && dmem[word / 4] != NEW_TAG) ||
        (target == DMEM_OTHER_STORE && dmem[PORT_OTHER / 4] != NEW_TAG) ||
        (target == IMEM_STORE && imem[0x800 / 4] != NEW_TAG))
        r->flags |= BAD_VALUE;
    /* The 24-Count race stays in the raw packet. Check the stable
       endpoints before publishing the separate CPU timing verdict. */
    if ((peer == PORT_CPU_SW && target == DMEM_STORE && age != 24 &&
         r->terminal != (age < 24 ? NEW_TAG : SEED)) ||
        (peer == PORT_RSP_SW && target == DMEM && age != 24 &&
         r->run.value != (age < 24 ? SEED : NEW_TAG)))
        r->flags |= BAD_VALUE;
    if (port_dma(peer)) {
        const bool incoming = peer == PORT_DMA_IN;
        const uint32_t source = REPORT.sp_source + (incoming ? 0 : PORT_DMA_OUTPUT);
        volatile const uint32_t *const result = incoming ? dmem + SP_DEST / 4 : BUFFER + PORT_DMA_OUTPUT / 4;

        for (unsigned i = 0; i < PORT_BYTES / 4; ++i)
            if (result[i] != source_word(i))
                r->flags |= BAD_DATA;
        if (result[PORT_BYTES / 4] != GUARD || cursor < source || cursor > source + PORT_BYTES ||
            (cursor & 7u))
            r->flags |= BAD_DATA;
    }
    *sp_status = SP_WSTATUS_CLEAR_INTR;
    dma_barrier();
    r->ri_after = ri[4];

    if (r->run.probe.lo - r->run.offer.lo < age || r->run.probe.hi - r->run.probe.lo > LIMIT ||
        r->run.sample.lo - r->run.offer.lo < r->run.cut)
        r->flags |= BAD_CLOCK;
    REPORT.flags |= r->flags;
    return true;
}

static bool run_sp_ports(bool compact)
{
    static const uint8_t targets[] = {
        DRY, MI, T_SP_STATUS, DMEM, DMEM_OTHER, IMEM, DMEM_STORE, DMEM_OTHER_STORE, IMEM_STORE, DMEM_INTERIOR,
    };
    static const uint8_t cuts[] = {16, 24, 32, 38, 44, 50, 56, 64, 96, 144};
    const uint32_t cause = 0x40036800; /* mfc0 v1, Cause */
    accu_install_code(port_code() + (accu_mbc_witness - accu_mbc_image), &cause, sizeof cause);
    *(volatile uint32_t *)0xa430000cu = 0x556; /* Enable SP only. */
    for (unsigned visit = 0; visit < VISITS; ++visit)
        for (unsigned i = PORT_ALU; i < PORT_END; ++i) {
            const unsigned peer = visit ? PORT_END + PORT_ALU - 1 - i : i;
            if (compact && peer != PORT_CPU_SW && peer != PORT_RSP_SW)
                continue;
            for (unsigned j = 0; j < sizeof targets; ++j) {
                const unsigned target = targets[visit ? sizeof targets - 1 - j : j];
                if (compact && target != DRY && target != DMEM && target != DMEM_STORE)
                    continue;
                if (target == DMEM_STORE && (port_dma(peer) || peer == PORT_RSP_SW))
                    continue;
                if (target == DMEM_INTERIOR && !port_dma(peer))
                    continue;
                for (unsigned k = 0; k < sizeof cuts; ++k) {
                    const unsigned age = cuts[visit ? sizeof cuts - 1 - k : k];
                    if (compact && age != 16 && age != 38)
                        continue;
                    for (unsigned c = 0; c < 2; ++c)
                        if ((!compact || c == visit) && !port_trial(visit, peer, target, age, (c ^ visit) ? 65 : 78))
                            return false;
                }
            }
        }
    return true;
}

/* Read pairs exercise the path from one device to another. Keep the individual
 * values alongside the elapsed clocks. A stale reply can make the second access
 * appear cheap. */
static void score(struct accu_result *result)
{
    /* Peer order reverses on the second pass. Pair only within a visit. */
    const struct row *local[VISITS][2][2] = {0};
    for (unsigned i = 0; i < REPORT.count; ++i) {
        const struct row *const r = &REPORT.rows[i];
        const struct plan *const p = &r->run;
        const unsigned count = p->probe.hi - p->probe.lo;
        /* The +32 probe is inside the first 512-byte SP read. */
        if (p->age == 32 && (r->target == DMEM || r->target == IMEM)) {
            if (r->peer != QUIET && r->peer != SP_DMA)
                continue;
            const struct row **pair = local[r->visit][r->target - DMEM];
            pair[r->peer] = r;
            if (r->peer == QUIET)
                accu_timing_check(result, count, 16, 17);
            else
                accu_timing_check(result, count, 46, 50);
            if (pair[QUIET] && pair[SP_DMA]) {
                const struct row *quiet = pair[QUIET], *dma = pair[SP_DMA];
                if ((quiet->refresh_age >> 16) > (dma->refresh_age & 0xffff) ||
                    (dma->refresh_age >> 16) > (quiet->refresh_age & 0xffff)) {
                    accu_exact(result, BAD_CLOCK, 0);
                    return;
                }
                const int stalled = dma->run.probe.hi - dma->run.probe.lo;
                const int idle = quiet->run.probe.hi - quiet->run.probe.lo;
                accu_timing_check(result, stalled - idle, 30, 33);
            }
        }
    }
}

/* Default has already crossed the empty field before run_matrix.
 * Only the full matrix starts scanout. Keep it stopped throughout
 * the compact port, return, register and page cohorts. */
static bool mbc_quiet_sp(bool compact)
{
    return compact ? !(vi[0] & 3) : accu_probe_quiet_ntsc_video();
}

#include "mmio_pif_sp.inc"
#include "mmio_sp_return.inc"
#include "mmio_sp_train.inc"
#include "mmio_sp_command.inc"
#include "mmio_sp_continuation.inc"
#include "mmio_sp_sample.inc"

static void mmio_bus(struct accu_result *result)
{
    const unsigned mode = accu_test_argument();
    const bool scanout = mode == MATRIX || mode == REQUESTERS;
    const bool placed = mode == SP_TRAIN_PAGES || mode == SP_SINGLE_PAGES || mode == SP_FIRST_GRANT;
    if (get_tv_type() != TV_NTSC || ((scanout || placed) && get_memory_size() <= 4 * 1024 * 1024)) {
        accu_skip(result, get_tv_type() == TV_NTSC ? ACCU_SKIP_EXPANSION : ACCU_SKIP_TV_REGION);
        return;
    }

    if (!accu_probe_claim_rdp_sp_video(result))
        return;
    if (!accu_overlap_ai_claim(result)) {
        accu_on_cleanup(accu_probe_restore_rdp_sp_video);
        return;
    }
    io_owned = false;
    accu_on_cleanup(restore);
    C0_WRITE_STATUS(C0_STATUS() & ~1u);

    if (!idle(pi + 4, 3) || !idle(si + 6, 3) || (pi[4] & 4) || (pif[15] & 0xffu)) {
        accu_skip(result, ACCU_SKIP_BOOT_DEVICE_STATE);
        return;
    }
    SAVED = (struct saved){.pi_dram = pi[0], .pi_cart = pi[1], .si_dram = si[0], .pending = *mi_interrupt};
    io_owned = true;
    if (mode == SP_TRAIN_SCOPE) {
        sp_register_train(result, false);
        return;
    }

    if (mode == SP_FIRST_GRANT) {
        sp_first_grant(result);
        return;
    }
    if (placed) {
        sp_train_pages(result, mode == SP_SINGLE_PAGES, false);
        return;
    }
    if (mode == SP_RETURN_SCOPE) {
        sp_return(result, PhysicalAddr(BUFFER), false);
        return;
    }
    if (mode == SP_COMMAND_PHASE || mode == SP_COMMAND_REVERSE) {
        sp_command_phase(result, false, mode == SP_COMMAND_REVERSE);
        return;
    }
    if (mode == SP_CONTINUATION || mode == SP_CONTINUATION_REVERSE) {
        sp_continuation(result, mode, mode == SP_CONTINUATION_REVERSE);
        return;
    }

    if (mode == PIF_SP_SCOPE || mode == PIF_SP_RD64B) {
        pif_sp(result, pif[0], PhysicalAddr(BUFFER), mode == PIF_SP_RD64B);
        return;
    }
    REPORT = (struct packet){.magic = MAGIC, .version = 4, .mode = mode, .stride = sizeof(struct row),
        .access_pc = (uintptr_t)ACCU_SCRATCH(dcr_code) + (accu_mbc_access - accu_mbc_image) * 4,
        .pif = pif[0], .sp_source = PhysicalAddr(BUFFER), .dp_source = PhysicalAddr(commands), .pi_source = 0x10001000};
    if (!accu_probe_quiet_ntsc_video()) {
        REPORT.flags = BAD_SETUP;
        goto export;
    }
    REPORT.video = vi[0];
    REPORT.h = vi[9];
    REPORT.v = vi[10];

    data_cache_hit_writeback_invalidate(ACCU_SCRATCH(dcr_commands), ACCU_dcr_commands_BYTES);
    data_cache_hit_writeback_invalidate(ACCU_SCRATCH(dcr_source), ACCU_dcr_source_BYTES);
    for (unsigned i = 0; i < DMA_BYTES / 4; ++i)
        BUFFER[i] = source_word(i);
    for (unsigned i = 0; i < 32 / 4; ++i)
        BUFFER[0x800 / 4 + i] = 0;
    *(volatile uint32_t *)(uintptr_t)addresses[RAM] = GUARD;
    dmem[0x108 / 4] = SEED;
    imem[0x800 / 4] = SEED;

    for (unsigned i = 0; i < COMMAND_BYTES / 4; ++i) {
        const uint32_t word = i == COMMAND_BYTES / 4 - 2 ? 0xe9000000u : 0;
        commands[i] = dmem[XBUS_START / 4 + i] = word;
    }
    if (scanout) {
        /* Scanout alone reads this silent RGBA16 surface. */
        volatile uint32_t *const scan = (void *)(0xa0000000u | SCAN);
        for (unsigned i = 0; i < 320 * 240 / 2; ++i)
            scan[i] = 0;
    }
    if ((accu_mbc_image_end - accu_mbc_image) * 4 > ACCU_dcr_code_BYTES) {
        REPORT.flags = BAD_SETUP;
        goto export;
    }
    accu_install_code(ACCU_SCRATCH(dcr_code), accu_mbc_image, (accu_mbc_image_end - accu_mbc_image) * 4);

    const bool complete = mode == SP_PORTS ? run_sp_ports(false) : mode == ORDERED ? run_ordered() :
                          mode == REQUESTERS ? run_requesters() : run_matrix(mode) && (mode || run_sp_ports(true));
    if (!complete)
        REPORT.flags |= BAD_SETUP;
export:
    const size_t bytes = sizeof REPORT + REPORT.count * sizeof(struct row);
    data_cache_hit_writeback(&REPORT, bytes);
    accu_probe_capture(ID, &REPORT, bytes);
    accu_exact(result, REPORT.flags, 0);

    if (!REPORT.flags) {
        score(result);
        if (!mode) {
            if (bytes <= PSR_DEFAULT_OFFSET) {
                sp_return(result, REPORT.sp_source, true);
                sp_register_train(result, true);
                if (result->kind != ACCU_DIFFERENT && get_memory_size() > 4 * 1024 * 1024) {
                    sp_train_pages(result, false, true);
                    if (result->kind != ACCU_DIFFERENT)
                        sp_train_pages(result, true, true);
                }
                if (result->kind != ACCU_DIFFERENT)
                    sp_command_phase(result, true, false);
            } else
                accu_exact(result, PSR_BAD_SETUP, 0);
        }
    }
}

static const struct accu_parameter_range profiles[] = {
    {MATRIX, MATRIX, 1, "Full CPU and peer phase matrix"},
    {ORDERED, ORDERED, 1, "Ordered CPU pairs and RSP address aliases"},
    {REQUESTERS, REQUESTERS, 1, "Reciprocal requester overlap"},
    {SP_PORTS, SP_PORTS, 1, "CPU and SP local memory"},
    {PIF_SP_SCOPE, PIF_SP_SCOPE, 1, "CPU PIF read and RSP DMA overlap"},
    {PIF_SP_RD64B, PIF_SP_RD64B, 1, "CPU PIF read and RSP DMA during SI RD64B"},
    {SP_RETURN_SCOPE, SP_RETURN_SCOPE, 1, "CPU MMIO at the SP DMA return edges"},
    {SP_TRAIN_SCOPE, SP_TRAIN_SCOPE, 1, "Paced CPU register reads during bidirectional SP DMA"},
    {SP_TRAIN_PAGES, SP_TRAIN_PAGES, 1, "Paced uncached loads across SP DMA pages"},
    {SP_SINGLE_PAGES, SP_SINGLE_PAGES, 1, "Single uncached load across the SP DMA offer"},
    {SP_FIRST_GRANT, SP_FIRST_GRANT, 1, "Single uncached load across the first SP memory grants"},
    {SP_COMMAND_PHASE, SP_COMMAND_REVERSE, 1, "Single CPU MMIO command across SP launch (reciprocal)"},
    {SP_CONTINUATION, SP_CONTINUATION_REVERSE, 1, "Single CPU MMIO probe across the SP read continuation (reciprocal)"},
};
static const struct accu_parameters parameters = {
    .ranges = profiles, .range_count = sizeof profiles / sizeof *profiles,
};
const struct accu_test_meta accu_meta_2433 = {.parameters = &parameters};

ACCU_TEST_TABLE(accu_mmio_bus_tests) = {
    {ID, "bus.non-rdram-pairs", mmio_bus, .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI,
     .meta = &accu_meta_2433},
    {PSM_ID, "bus.sp-register-sample (CPU clocks)", psm_test, .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI,
     .meta = &accu_psm_meta},
    {0},
};
