#include "contention/device_overlap.h"
#include "probe_capture.h"
#include "probe_devices.h"
#include "rdp/rdp_test.h"
#include "scratch_code.h"

#include <rdk.h>

#define IWA_CODE __attribute__((section(".text.accu64.after_scopes.final.51.imem_write_aperture")))
#define IWA_DATA __attribute__((section(".rodata.accu64.after_scopes.final.51.imem_write_aperture")))

enum {
    MAGIC = 0x49574131, /* IWA1 */
    WAIT_STOP = 16384, LIMIT = 1171875, VISITS = 2,
    PRIMARY_ROW = 4096, OUTPUT_BYTES = 2048, SEED = 0x5a5a5a5a,
    DMA_FLAGS = SP_STATUS_DMA_BUSY | SP_STATUS_DMA_FULL,
    BAD_SETUP = 1, BAD_STOP = 2, BAD_ANCHOR = 4, BAD_DRAIN = 8, BAD_COPY = 16, BAD_REPLAY = 32,
    IRQ = 1 | 2 | MI_DP,
};
enum { FIRST, LAST, BUSY, CURSOR, OBSERVERS };

static const uint16_t queued_cuts[] IWA_DATA = {
    0, 384, 432, 456, 464, 472, 480, 488, 496, 512, 560, 624,
    648, 656, 664, 672, 680, 688, 696, 704, 720, 736, 832,
};
static const uint16_t idle_cuts[] IWA_DATA = {
    0, 4, 8, 12, 16, 24, 32, 48, 72, 112, 152, 176,
    192, 200, 208, 216, 224, 232, 240, 248, 256, 272, 288,
};
enum {
    QUEUED_CUTS = sizeof queued_cuts / sizeof queued_cuts[0],
    IDLE_CUTS = sizeof idle_cuts / sizeof idle_cuts[0],
    CUTS = QUEUED_CUTS + IDLE_CUTS, ROWS = VISITS * CUTS * OBSERVERS,
};

struct bracket { uint32_t lo, hi; };
struct sample { uint32_t lo, value, hi; };
struct plan {
    uint32_t address, delay, final_row, primary_end, start, limit;
    uint32_t origin;
    struct sample anchor;
    uint32_t previous_cursor;
    struct sample tap;
};
struct row {
    uint32_t visit, idle, cut, observer, flags, address, target, ri_before, ri_after;
    struct bracket release, stop;
    uint32_t stopped_status, stopped_cursor, stopped_pc, stopped_mi;
    uint32_t origin;
    struct sample anchor;
    uint32_t previous_cursor;
    struct sample tap;
    struct bracket drain;
    uint32_t final_status, final_mem, final_dram, final_mi, final_pc;
    uint32_t initial_instruction, copied[5], replayed, adjacent, replay_pc, replay_mi;
};
struct packet {
    uint32_t magic, stride, count, flags, cpu_tap, cpu_poll, sp_offer;
    struct imem_halt_geometry geometry;
    uint32_t vi_control, h_start, v_start;
    uint32_t setup[8];
    struct row rows[ROWS];
};
#define REPORT (*(struct packet *)ACCU_SCRATCH(probe_packet))

_Static_assert(sizeof(struct plan) == 56 && offsetof(struct plan, tap) == 44, "IWA1 register sampler ABI");
_Static_assert(offsetof(struct packet, rows) == 96 && sizeof REPORT <= ACCU_probe_packet_BYTES,
               "IWA1 raw layout");
ACCU_SCRATCH_CHECK(imem_write_aperture_code, 320, 32);
ACCU_SCRATCH_CHECK(imem_write_aperture_live, sizeof(struct plan), 16);
ACCU_SCRATCH_BEFORE(imem_write_aperture_code, imem_write_aperture_live);
ACCU_SCRATCH_CHECK(imem_write_aperture_prime, 16, 16);
ACCU_SCRATCH_BEFORE(imem_write_aperture_live, imem_write_aperture_prime);
ACCU_SCRATCH_BEFORE(imem_write_aperture_prime, probe_packet);
_Static_assert((ACCU_imem_write_aperture_live_OFFSET & 0x3fff) >=
               (ACCU_imem_write_aperture_code_OFFSET & 0x3fff) + ACCU_imem_write_aperture_code_BYTES,
               "Separate live plan and sampler indices");

extern const uint32_t accu_imem_write_aperture[], accu_imem_write_aperture_end[];
extern const uint32_t accu_imem_write_aperture_tap[], accu_imem_write_aperture_poll[];
static volatile uint32_t *const sp = (void *)0xa4040000;
static volatile uint32_t *const pc = (void *)0xa4080000;
static volatile uint32_t *const vi = (void *)0xa4400000;
static volatile uint32_t *const ri = (void *)0xa4700000;

static IWA_CODE bool quiet(uint32_t *save)
{
    const volatile uint32_t *const ai = (void *)0xa4500000u;
    const volatile uint32_t *const pi = (void *)0xa4600000u;
    const volatile uint32_t *const si = (void *)0xa4800000u;
    const uint32_t state[] = {
        *mi_interrupt, dpc[DPC_STATUS], ai[1], ai[3], pi[4], si[6], vi[0], *sp_status,
    };
    if (save)
        memcpy(save, state, sizeof state);
    return !(state[0] & IRQ) && !(state[1] & (DPC_BUSY | 0x20u)) &&
           !(state[2] || (state[3] & 0xc0000000u) || (state[4] & 3u) ||
             (state[5] & 3u) || (state[6] & 3u));
}

static IWA_CODE bool prime_dp(void)
{
    volatile uint32_t *const code = UncachedAddr(ACCU_SCRATCH(imem_write_aperture_prime));
    const uint32_t start = (uintptr_t)code & 0x007fffffu;
    code[0] = 0xe9000000u;
    code[1] = 0;
    dma_barrier();
    dpc[DPC_START] = start;
    dpc[DPC_END] = start + 8;
    const bool retired = accu_rdp_wait_dp() && dpc[DPC_CURRENT] == start + 8;
    *mi_mode = 0x800;
    dma_barrier();
    return retired;
}

static IWA_CODE bool stop_rsp(struct row *r, uint32_t start)
{
    r->stop.lo = TICKS_READ();
    *sp_status = SP_WSTATUS_SET_HALT;
    dma_barrier();
    do {
        r->stopped_status = *sp_status;
        r->stop.hi = TICKS_READ();
        if (r->stopped_status & SP_STATUS_HALTED) {
            r->stopped_cursor = sp[1];
            r->stopped_pc = *pc;
            r->stopped_mi = *mi_interrupt;
            return true;
        }
    } while (r->stop.hi - start < LIMIT);
    return false;
}

static IWA_CODE bool settle(struct row *r)
{
    const struct imem_halt_geometry *const g = &REPORT.geometry;
    r->drain.lo = r->tap.hi;
    do {
        const uint32_t before = TICKS_READ();
        r->final_status = *sp_status;
        r->final_dram = sp[1];
        r->drain.hi = TICKS_READ();
        if (!(r->final_status & DMA_FLAGS) && r->final_dram == g->successor_end) {
            r->final_mem = sp[0];
            r->final_mi = *mi_interrupt;
            r->final_pc = *pc;
            return true;
        }
        r->drain.lo = before;
    } while (r->drain.hi - r->origin < LIMIT);
    return false;
}

static IWA_CODE bool verify_word(const struct row *r)
{
    const struct imem_halt_geometry *const g = &REPORT.geometry;
    if (r->observer == FIRST || r->observer == LAST)
        return r->tap.value == SEED || r->tap.value == r->copied[r->observer == FIRST ? 3 : 4];
    if (r->observer == BUSY)
        return (r->tap.value & SP_STATUS_HALTED) == (r->idle ? 0u : SP_STATUS_HALTED);
    const uint32_t value = r->tap.value;
    return !(value & 7u) &&
           ((value >= g->successor && value <= g->successor_end) ||
            (!r->idle && value >= g->end - PRIMARY_ROW && value <= g->end));
}

static IWA_CODE bool trial(struct row *r)
{
    const struct imem_halt_geometry *const g = &REPORT.geometry;
    r->initial_instruction = accu_imem_halt_aperture_stage(g, r->idle);
    *sp_status = SP_WSTATUS_CLEAR_INTR | SP_WSTATUS_CLEAR_BROKE | SP_WSTATUS_CLEAR_SSTEP |
                 SP_WSTATUS_CLEAR_INTR_BREAK | SP_WSTATUS_CLEAR_SIG0 |
                 SP_WSTATUS_CLEAR_SIG1 | SP_WSTATUS_CLEAR_SIG2;
    dma_barrier();
    r->ri_before = ri[4];
    if (!quiet(NULL) || (*sp_status & (SP_STATUS_HALTED | DMA_FLAGS)) != SP_STATUS_HALTED) {
        r->flags |= BAD_SETUP;
        return false;
    }
    const uint32_t destination = 0xa0000000u | g->successor;
    const uint32_t selectors[] = {destination, destination + OUTPUT_BYTES - 4, 0xa4040010u, 0xa4040004u};
    r->address = selectors[r->observer];
    r->target = r->idle ? idle_cuts[r->cut] : queued_cuts[r->cut];
    struct plan *const p = (void *)ACCU_SCRATCH(imem_write_aperture_live);
    *p = (struct plan){
        .address = r->address, .delay = r->target, .final_row = r->idle ? 0 : g->end - PRIMARY_ROW,
        .primary_end = g->end, .limit = LIMIT,
    };
    if (!r->idle) {
        const uint32_t start = TICKS_READ();
        *sp_status = SP_WSTATUS_CLEAR_HALT;
        dma_barrier();
        r->release = (struct bracket){start, TICKS_READ()};
        p->start = start;
        while (TICKS_READ() - start < WAIT_STOP) {}
        if (!stop_rsp(r, start)) {
            r->flags |= BAD_STOP;
            return false;
        }
        if ((r->stopped_status & DMA_FLAGS) != DMA_FLAGS || r->stopped_cursor < g->source ||
            r->stopped_cursor >= g->end || (r->stopped_mi & IRQ))
            r->flags |= BAD_STOP;
    }
    void *const sampler = ACCU_SCRATCH(imem_write_aperture_code);
    ((void (*)(struct plan *, void *))sampler)(p, sampler);
    r->origin = p->origin;
    r->anchor = p->anchor;
    r->previous_cursor = p->previous_cursor;
    r->tap = p->tap;
    if (r->idle)
        r->release = (struct bracket){p->anchor.lo, p->anchor.hi};
    else if (p->anchor.value < p->final_row || p->anchor.value >= g->end)
        r->flags |= BAD_ANCHOR;

    if (!settle(r)) {
        r->flags |= BAD_DRAIN;
        return false;
    }
    if (r->idle && !stop_rsp(r, r->origin)) {
        r->flags |= BAD_STOP;
        return false;
    }
    if (r->final_mem != 0x1000 || (r->final_mi & IRQ) || !quiet(NULL) ||
        (!r->idle && r->final_pc != r->stopped_pc) ||
        r->initial_instruction != 0x340b0000u + IMEM_HALT_OLD)
        r->flags |= BAD_DRAIN;
    if (r->idle ? !accu_imem_halt_idle_payload(g, r->copied) : !accu_imem_halt_payload(g, r->copied))
        r->flags |= BAD_COPY;
    if (r->copied[2] || r->copied[3] == SEED || r->copied[4] == SEED || !verify_word(r))
        r->flags |= BAD_COPY;

    accu_imem_halt_replay(g);
    *sp_status = SP_WSTATUS_CLEAR_BROKE | SP_WSTATUS_CLEAR_INTR_BREAK |
                 SP_WSTATUS_CLEAR_SIG0 | SP_WSTATUS_CLEAR_HALT;
    const uint32_t start = TICKS_READ();
    while (!(*sp_status & SP_STATUS_HALTED) && TICKS_READ() - start < LIMIT) {}
    r->replay_pc = *pc;
    r->replay_mi = *mi_interrupt;
    r->replayed = accu_imem_halt_witness(&r->adjacent);
    r->ri_after = ri[4];
    if (r->replay_pc != g->stop_pc + 16 || (r->replay_mi & IRQ) ||
        r->replayed != (r->idle ? IMEM_HALT_OLD : IMEM_HALT_NEW) || r->adjacent ||
        (*sp_status & (DMA_FLAGS | 3u)) != 3)
        r->flags |= BAD_REPLAY;
    return true;
}

static IWA_CODE struct bracket sample_edge(unsigned visit, bool idle, unsigned observer)
{
    uint32_t first_running = UINT32_MAX;
    struct bracket edge = {0, UINT32_MAX};
    for (unsigned i = 0; i < REPORT.count; ++i) {
        const struct row *const r = &REPORT.rows[i];
        if (r->visit != visit || r->idle != idle || r->observer != observer)
            continue;
        const uint32_t anchor = idle ? r->origin : r->anchor.hi;
        const bool before = observer == BUSY ? (r->tap.value & SP_STATUS_DMA_BUSY) != 0 : r->tap.value == SEED;
        const uint32_t open = r->tap.lo - anchor;
        if (before && open < first_running)
            first_running = open;
    }
    for (unsigned i = 0; i < REPORT.count; ++i) {
        const struct row *const r = &REPORT.rows[i];
        if (r->visit != visit || r->idle != idle || r->observer != observer)
            continue;
        const uint32_t anchor = idle ? r->origin : r->anchor.hi;
        const bool before = observer == BUSY ? (r->tap.value & SP_STATUS_DMA_BUSY) != 0 : r->tap.value == SEED;
        const uint32_t open = r->tap.lo - anchor, close = r->tap.hi - anchor;
        if (!before && (observer != BUSY || !idle || open >= first_running) && close < edge.hi)
            edge.hi = close;
    }
    for (unsigned i = 0; i < REPORT.count; ++i) {
        const struct row *const r = &REPORT.rows[i];
        if (r->visit != visit || r->idle != idle || r->observer != observer)
            continue;
        const uint32_t anchor = idle ? r->origin : r->anchor.hi;
        const bool before = observer == BUSY ? (r->tap.value & SP_STATUS_DMA_BUSY) != 0 : r->tap.value == SEED;
        const uint32_t open = r->tap.lo - anchor;
        if (before && open < edge.hi && open > edge.lo)
            edge.lo = open;
    }
    return edge;
}

static IWA_CODE void score(void)
{
    static const struct bracket bands[2][BUSY + 1] IWA_DATA = {
        {{450, 555}, {625, 735}, {655, 795}},
        {{0, 70}, {170, 285}, {205, 325}},
    };
    for (unsigned v = 0; v < VISITS; ++v)
        for (unsigned idle = 0; idle < 2; ++idle)
            for (unsigned o = FIRST; o <= BUSY; ++o) {
                const struct bracket e = sample_edge(v, idle, o), b = bands[idle][o];
                if (e.hi == UINT32_MAX)
                    accu_timing_at_most(e.lo, b.hi);
                else if (!e.lo && b.lo)
                    accu_timing_in_range(e.hi, b.lo, b.hi);
                else
                    accu_timing_overlaps(e.lo, e.hi, b.lo, b.hi);
            }
}

IWA_CODE void accu_imem_write_aperture_run(struct accu_result *result)
{
    REPORT.magic = MAGIC;
    REPORT.stride = sizeof(struct row);
    REPORT.count = REPORT.flags = 0;
    const size_t bytes = (accu_imem_write_aperture_end - accu_imem_write_aperture) * 4;
    if (!accu_probe_claim_rdp_sp_video(result))
        return;
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    if (bytes > ACCU_imem_write_aperture_code_BYTES || !accu_probe_quiet_ntsc_video() ||
        !accu_imem_halt_prepare(&REPORT.geometry) || !prime_dp() || !quiet(REPORT.setup)) {
        REPORT.flags = BAD_SETUP;
        goto done;
    }
    REPORT.vi_control = vi[0];
    REPORT.h_start = vi[9];
    REPORT.v_start = vi[10];
    void *const code = ACCU_SCRATCH(imem_write_aperture_code);
    accu_install_code(code, accu_imem_write_aperture, bytes);
    REPORT.cpu_tap = (uintptr_t)code + (accu_imem_write_aperture_tap - accu_imem_write_aperture) * 4;
    REPORT.cpu_poll = (uintptr_t)code + (accu_imem_write_aperture_poll - accu_imem_write_aperture) * 4;
    REPORT.sp_offer = REPORT.geometry.wait_pc - 3 * 4;
    accu_imem_halt_stage(&REPORT.geometry, IMEM_HALT_CPU);
    for (unsigned v = 0; v < VISITS; ++v) {
        for (unsigned i = 0; i < CUTS * OBSERVERS; ++i) {
            const unsigned index = v ? CUTS * OBSERVERS - 1 - i : i;
            const unsigned cut = index / OBSERVERS;
            const bool idle = cut >= QUEUED_CUTS;
            struct row *const row = &REPORT.rows[REPORT.count++];
            *row = (struct row){
                .visit = v, .idle = idle, .cut = idle ? cut - QUEUED_CUTS : cut,
                .observer = index % OBSERVERS,
            };
            const bool complete = trial(row);
            REPORT.flags |= row->flags;
            if (!complete)
                goto done;
        }
    }
done:
    accu_exact(result, REPORT.flags, 0);
    if (!REPORT.flags)
        score();
    const size_t used = offsetof(struct packet, rows) + REPORT.count * sizeof REPORT.rows[0];
    data_cache_hit_writeback(&REPORT, used);
    accu_probe_capture(RSP_IMEM_HALT_ID, &REPORT, used);
}
