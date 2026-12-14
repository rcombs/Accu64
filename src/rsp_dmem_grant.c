#include "cpu_rsp_timing.h"
#include "probe_capture.h"
#include "probe_devices.h"
#include "rdp_startup.h"
#include "scratch_code.h"

#include <libdragon.h>
#include <string.h>

enum {
    DMEM_GRANT_MAGIC = 0x444c4731, /* DLG1 */
    VISITS = 2, SUCCESSORS = 256, PRIMARY_BYTES = 2048, LIMIT = 2000000,
    EARLY_GATE = 16, STEADY_APERTURES = 11,
    MI_SP = 1, DMA_FLAGS = SP_STATUS_DMA_BUSY | SP_STATUS_DMA_FULL,
    GUARD = 0x5931c74b, BEFORE_DATA = 0xa85f0d20, FIRST_DATA = 0x19c79300,
    NEXT_DATA = 0x62efbd50, ALT_DATA = 0xd457f520,
    BAD_SETUP = 1, BAD_IRQ = 2, BAD_PAYLOAD = 4, BAD_READ = 8,
};
enum { FIRST_BEAT, HANDOFF, STEADY };
enum { NO_DMA, ISOLATED, QUEUED, TAGGED, MODES };
enum { PROGRESS, UNRELATED, PAYLOAD, CURSOR, OBSERVERS };

struct aperture {
    unsigned group, target, offset;
};

/* Target the pre-status gate before the intended LW.
 * The packet keeps the actual opening after all launch and STATUS costs. */
#define DLG_CODE __attribute__((section(".text.accu64.after_scopes.final.50.dmem_grant")))
#define DLG_DATA __attribute__((section(".rodata.accu64.after_scopes.final.50.dmem_grant")))

static const struct aperture apertures[] DLG_DATA = {
    {FIRST_BEAT, 16, 0x78}, {FIRST_BEAT, 20, 0x78}, {FIRST_BEAT, 24, 0x78},
    {FIRST_BEAT, 28, 0x78}, {FIRST_BEAT, 32, 0x78}, {FIRST_BEAT, 36, 0x78},
    {FIRST_BEAT, 42, 0x78}, {FIRST_BEAT, 50, 0x78}, {FIRST_BEAT, 64, 0x78}, {FIRST_BEAT, 80, 0x78},
    {HANDOFF, 216, 0}, {HANDOFF, 232, 0}, {HANDOFF, 248, 0},
    {HANDOFF, 260, 0}, {HANDOFF, 272, 0}, {HANDOFF, 284, 0},
    {HANDOFF, 296, 0}, {HANDOFF, 312, 0}, {HANDOFF, 328, 0},
    {STEADY, 2000, 0x78}, {STEADY, 2008, 0x78}, {STEADY, 2016, 0x78},
    {STEADY, 2024, 0x78}, {STEADY, 2032, 0x78}, {STEADY, 2040, 0x78},
    {STEADY, 2048, 0x78}, {STEADY, 2056, 0x78}, {STEADY, 2064, 0x78},
    {STEADY, 2072, 0x78}, {STEADY, 2080, 0x78},
};
enum {
    APERTURES = sizeof apertures / sizeof *apertures,
    SLOTS = APERTURES * MODES * OBSERVERS,
    /* Three ordinary modes, two visit types without cursors, and the two
     * extra observers for each tagged steady-state aperture. */
    ROWS = VISITS * (APERTURES * (3 * OBSERVERS - 2) + STEADY_APERTURES * 2),
};

static volatile uint32_t *const dmem = (void *)0xa4000000u;
static volatile uint32_t *const sp = (void *)0xa4040000u;
static volatile uint32_t *const sp_pc = (void *)0xa4080000u;
static volatile uint32_t *const mi_mask = (void *)0xa430000cu;
static volatile uint32_t *const vi = (void *)0xa4400000u;
static volatile uint32_t *const ri = (void *)0xa4700000u;

struct bracket { uint32_t lo, hi; };
struct sample { uint32_t open, value, close; };
struct tap {
    struct bracket release;
    struct sample before, demand;
    uint32_t cause;
    struct sample after;
};
struct trial {
    uint32_t visit, aperture, mode, observer, address, flags;
    uint32_t ri_before, ri_after;
    struct tap tap;
    struct bracket irq;
    uint32_t raw, ack, status, pc, mem, dram, rd_len, wr_len, remaining;
};
struct packet {
    uint32_t magic, stride, count, flags, cpu_release, cpu_read, rsp_offer;
    uint32_t sources[3];
    uint32_t vi_control, h_start, v_start;
    struct trial rows[ROWS];
};

#define REPORT (*(struct packet *)ACCU_SCRATCH(probe_packet))
_Static_assert(offsetof(struct packet, rows) == 52 && sizeof REPORT <= ACCU_probe_packet_BYTES,
               "DLG1 mailbox layout");
_Static_assert(sizeof(struct tap) == 48 && offsetof(struct tap, after) == 36,
               "DLG1 register sampler layout");
ACCU_SCRATCH_CHECK(dmem_grant_code, 0x200, 32);
ACCU_SCRATCH_CHECK(dmem_grant_live, sizeof(struct tap), 16);
ACCU_SCRATCH_CHECK(dmem_grant_primary, PRIMARY_BYTES + 8, 4);
ACCU_SCRATCH_CHECK(dmem_grant_next, RSP_STARTUP_BYTES + 8, 4);
ACCU_SCRATCH_CHECK(dmem_grant_alternate, RSP_STARTUP_BYTES + 8, 4);
ACCU_SCRATCH_BEFORE(dmem_grant_code, dmem_grant_live);
ACCU_SCRATCH_BEFORE(dmem_grant_live, dmem_grant_primary);
ACCU_SCRATCH_BEFORE(dmem_grant_primary, dmem_grant_next);
ACCU_SCRATCH_BEFORE(dmem_grant_next, dmem_grant_alternate);
_Static_assert(ACCU_probe_packet_OFFSET + sizeof REPORT <= ACCU_dmem_grant_primary_OFFSET,
               "DLG1 occupies the packet prefix and sources occupy its unused tail");
_Static_assert(((ACCU_dmem_grant_next_OFFSET + 4) ^ 0x400) == ACCU_dmem_grant_alternate_OFFSET + 4,
               "RSP successor source toggle");
_Static_assert((ACCU_dmem_grant_code_OFFSET & 0x3fff) + ACCU_dmem_grant_code_BYTES <=
               (ACCU_dmem_grant_live_OFFSET & 0x3fff), "Separate sampler and result indices");

extern const uint32_t accu_dmem_grant_sample[], accu_dmem_grant_sample_end[];
extern const uint32_t accu_dmem_grant_release[], accu_dmem_grant_read[];
extern const uint32_t accu_dmem_grant_tagged[], accu_dmem_grant_tagged_end[];

static DLG_CODE uint32_t physical(const void *address)
{
    return (uintptr_t)address & 0x007fffffu;
}

static DLG_CODE uint32_t cause(void)
{
    uint32_t value;
    __asm__ volatile("mfc0 %0,$13" : "=r"(value) :: "memory");
    return value;
}

static DLG_CODE bool quiet(void)
{
    const volatile uint32_t *const ai = (void *)0xa4500000u;
    const volatile uint32_t *const pi = (void *)0xa4600000u;
    const volatile uint32_t *const si = (void *)0xa4800000u;
    return !(*mi_interrupt & (MI_SP | MI_DP)) && !(dpc[DPC_STATUS] & DPC_BUSY) &&
           !(ai[1] || (ai[3] & 0xc0000000u) || (pi[4] & 3u) || (si[6] & 3u));
}

static DLG_CODE unsigned worker_words(unsigned mode)
{
    return mode == TAGGED ? accu_dmem_grant_tagged_end - accu_dmem_grant_tagged :
                            accu_dmem_read_end - accu_dmem_read_begin;
}

static DLG_CODE void stage(unsigned mode, volatile uint32_t *const data[3])
{
    const uint32_t *const code = mode == TAGGED ? accu_dmem_grant_tagged : accu_dmem_read_begin;
    volatile uint32_t *const imem = (void *)(0xa4001000 + RSP_STARTUP_IMEM);
    for (unsigned i = 0; i < worker_words(mode); ++i)
        imem[i] = code[i];
    if (mode == NO_DMA)
        imem[accu_dmem_read_offer - accu_dmem_read_begin] = 0;

    for (unsigned i = 0; i < PRIMARY_BYTES / 4; ++i) {
        data[0][i] = FIRST_DATA ^ i;
        dmem[RSP_STARTUP_DATA / 4 + i] = BEFORE_DATA ^ i;
    }
    for (unsigned i = 0; i < RSP_STARTUP_BYTES / 4; ++i) {
        data[1][i] = NEXT_DATA ^ i;
        data[2][i] = ALT_DATA ^ i;
    }
    for (unsigned i = 0; i < 3; ++i)
        data[i][-1] = data[i][(i ? RSP_STARTUP_BYTES : PRIMARY_BYTES) / 4] = GUARD;
    dmem[RSP_STARTUP_DATA / 4 - 1] = dmem[(RSP_STARTUP_DATA + PRIMARY_BYTES) / 4] = GUARD;
    dmem[RSP_STARTUP_INPUT / 4] = REPORT.sources[0];
    dmem[RSP_STARTUP_INPUT / 4 + 1] = REPORT.sources[1];
    dmem[RSP_STARTUP_SUM / 4] = mode >= QUEUED ? SUCCESSORS : 0;
    *sp_pc = RSP_STARTUP_IMEM;
    *sp_status = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_INTR | SP_WSTATUS_CLEAR_BROKE |
                 SP_WSTATUS_CLEAR_SSTEP | SP_WSTATUS_SET_INTR_BREAK;
    dma_barrier();
}

static DLG_CODE bool settled_data(unsigned mode, volatile uint32_t *const data[3])
{
    if (dmem[RSP_STARTUP_DATA / 4 - 1] != GUARD ||
        dmem[(RSP_STARTUP_DATA + PRIMARY_BYTES) / 4] != GUARD || dmem[RSP_STARTUP_SUM / 4])
        return false;
    for (unsigned i = 0; i < 3; ++i)
        if (data[i][-1] != GUARD || data[i][(i ? RSP_STARTUP_BYTES : PRIMARY_BYTES) / 4] != GUARD)
            return false;
    for (unsigned i = 0; i < PRIMARY_BYTES / 4; ++i) {
        uint32_t expected = mode == NO_DMA ? BEFORE_DATA : FIRST_DATA;
        if (i < RSP_STARTUP_BYTES / 4) {
            if (data[1][i] != (NEXT_DATA ^ i) || data[2][i] != (ALT_DATA ^ i))
                return false;
            if (mode >= QUEUED)
                expected = mode == TAGGED ? ALT_DATA : NEXT_DATA;
        }
        if (data[0][i] != (FIRST_DATA ^ i) || dmem[RSP_STARTUP_DATA / 4 + i] != (expected ^ i))
            return false;
    }
    return true;
}

static DLG_CODE bool valid_sample(const struct trial *r, const struct aperture *a)
{
    const uint32_t value = r->tap.demand.value;
    switch (r->observer) {
    case PROGRESS: return r->mode >= QUEUED ? value <= SUCCESSORS : !value;
    case UNRELATED: return value == GUARD;
    case PAYLOAD:
        switch ((value ^ (a->offset / 4))) {
        case BEFORE_DATA: return true;
        case FIRST_DATA: return r->mode != NO_DMA;
        case NEXT_DATA: return r->mode >= QUEUED;
        case ALT_DATA: return r->mode == TAGGED;
        default: return false;
        }
    case CURSOR:
        for (unsigned i = 0; i <= (r->mode == TAGGED ? 2u : 1u); ++i)
            if (value >= REPORT.sources[i] &&
                value <= REPORT.sources[i] + (i ? RSP_STARTUP_BYTES : PRIMARY_BYTES) && !(value & 7))
                return true;
        return false;
    }
    return false;
}

static DLG_CODE bool run_trial(struct trial *r, volatile uint32_t *const data[3])
{
    const struct aperture *const a = &apertures[r->aperture];
    stage(r->mode, data);
    r->ri_before = ri[4];
    if (!quiet() || (cause() & 0x400u)) {
        r->flags |= BAD_SETUP;
        return false;
    }
    const uintptr_t addresses[OBSERVERS] = {
        0xa4000000 + RSP_STARTUP_SUM, 0xa4000000 + RSP_STARTUP_DATA + PRIMARY_BYTES,
        0xa4000000 + RSP_STARTUP_DATA + a->offset, 0xa4040004,
    };
    r->address = addresses[r->observer];
    void *const code = ACCU_SCRATCH(dmem_grant_code);
    struct tap *const live = (void *)ACCU_SCRATCH(dmem_grant_live);
    typedef void (*sample_fn)(uintptr_t, unsigned, struct tap *, void *);
    ((sample_fn)code)(r->address, a->target - EARLY_GATE, live, code);

    r->tap = *live;
    const uint32_t start = r->tap.release.lo;
    r->irq.lo = r->tap.cause & 0x400u ? start : r->tap.demand.close;
    uint32_t elapsed;
    do {
        const uint32_t before = TICKS_READ();
        if (cause() & 0x400u) {
            r->irq.hi = TICKS_READ();
            break;
        }
        r->irq.lo = before;
        elapsed = before - start;
    } while (elapsed < LIMIT);
    r->raw = *mi_interrupt;
    r->status = *sp_status;
    r->pc = *sp_pc;
    r->mem = sp[0];
    r->dram = sp[1];
    r->rd_len = sp[2];
    r->wr_len = sp[3];
    *sp_status = SP_WSTATUS_CLEAR_INTR | SP_WSTATUS_CLEAR_BROKE;
    dma_barrier();
    r->ack = *mi_interrupt;
    r->ri_after = ri[4];
    if (!r->irq.hi || !(r->raw & MI_SP) || (r->ack & MI_SP) || !quiet() ||
        (cause() & 0x400u) || (r->status & 15u) != 3 ||
        r->pc != RSP_STARTUP_IMEM + worker_words(r->mode) * 4) {
        r->flags |= BAD_IRQ;
        return false;
    }

    r->remaining = dmem[RSP_STARTUP_SUM / 4];
    if (r->mode != NO_DMA) {
        const unsigned length = r->mode == ISOLATED ? PRIMARY_BYTES : RSP_STARTUP_BYTES;
        const unsigned source = r->mode == ISOLATED ? 0 : r->mode == TAGGED ? 2 : 1;
        if (r->mem != RSP_STARTUP_DATA + length || r->dram != REPORT.sources[source] + length ||
            r->rd_len != 0xff8 || r->wr_len != 0xff8)
            r->flags |= BAD_PAYLOAD;
    }
    if (!settled_data(r->mode, data))
        r->flags |= BAD_PAYLOAD;
    if (!valid_sample(r, a) || (!r->mode && ((r->tap.before.value | r->tap.after.value) & DMA_FLAGS)))
        r->flags |= BAD_READ;
    return true;
}

static DLG_CODE void score(struct accu_result *result)
{
    for (unsigned i = 0; i < REPORT.count; ++i) {
        const struct trial *const r = &REPORT.rows[i];
        const struct aperture *const a = &apertures[r->aperture];
        if (r->observer > UNRELATED)
            continue;
        const uint32_t duration = r->tap.demand.close - r->tap.demand.open;
        if (r->mode == NO_DMA || (r->mode == ISOLATED && a->group == STEADY)) {
            accu_timing_check(result, duration, 8, 40);
        } else if (r->mode == QUEUED || r->mode == ISOLATED) {
            if (a->group == FIRST_BEAT && a->target >= 32)
                accu_timing_check(result, duration, 135, 315);
            else if (r->mode == QUEUED && a->group == HANDOFF)
                accu_timing_check(result, duration, 25, 140);
            else if (r->mode == QUEUED && a->group == STEADY)
                accu_timing_check(result, duration, 20, 145);
        }
    }
}

DLG_CODE void accu_dmem_grant_sweep(struct accu_result *result)
{
    REPORT.magic = DMEM_GRANT_MAGIC;
    REPORT.stride = sizeof(struct trial);
    REPORT.count = REPORT.flags = 0;
    const size_t bytes = (accu_dmem_grant_sample_end - accu_dmem_grant_sample) * sizeof(uint32_t);
    if (!accu_probe_claim_rdp_sp_video(result))
        return;
    if (bytes > ACCU_dmem_grant_code_BYTES || !accu_probe_quiet_ntsc_video() ||
        !accu_rsp_dma_work_prepare(accu_dmem_grant_tagged, worker_words(TAGGED))) {
        accu_exact(result, BAD_SETUP, 0);
        return;
    }
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    *mi_mask = 0x556;
    dma_barrier();
    if (!quiet() || *mi_mask != MI_SP || (vi[0] & 3u)) {
        accu_exact(result, BAD_SETUP, 0);
        return;
    }
    volatile uint32_t *const data[] = {
        (volatile uint32_t *)UncachedAddr(ACCU_SCRATCH(dmem_grant_primary)) + 1,
        (volatile uint32_t *)UncachedAddr(ACCU_SCRATCH(dmem_grant_next)) + 1,
        (volatile uint32_t *)UncachedAddr(ACCU_SCRATCH(dmem_grant_alternate)) + 1,
    };
    for (unsigned i = 0; i < 3; ++i)
        REPORT.sources[i] = physical((const void *)data[i]);
    REPORT.vi_control = vi[0];
    REPORT.h_start = vi[9];
    REPORT.v_start = vi[10];
    void *const code = ACCU_SCRATCH(dmem_grant_code);
    accu_install_code(code, accu_dmem_grant_sample, bytes);
    REPORT.cpu_release = (uintptr_t)code + (accu_dmem_grant_release - accu_dmem_grant_sample) * 4;
    REPORT.cpu_read = (uintptr_t)code + (accu_dmem_grant_read - accu_dmem_grant_sample) * 4;
    REPORT.rsp_offer = RSP_STARTUP_IMEM + (accu_dmem_read_offer - accu_dmem_read_begin) * 4;

    for (unsigned v = 0; v < VISITS; ++v)
        for (unsigned i = 0; i < SLOTS; ++i) {
            const unsigned index = v ? SLOTS - 1 - i : i;
            const unsigned observer = index % OBSERVERS, mode = index / OBSERVERS % MODES;
            const unsigned aperture = index / (OBSERVERS * MODES);
            if ((observer == CURSOR && mode < QUEUED) ||
                (mode == TAGGED && (apertures[aperture].group != STEADY || observer < PAYLOAD)))
                continue;
            if (REPORT.count == ROWS) {
                REPORT.flags |= BAD_SETUP;
                goto done;
            }
            struct trial *const r = &REPORT.rows[REPORT.count++];
            *r = (struct trial){ .visit = v, .aperture = aperture, .mode = mode, .observer = observer };
            const bool complete = run_trial(r, data);
            REPORT.flags |= r->flags;
            if (!complete)
                goto done;
        }
done:
    if (REPORT.count != ROWS)
        REPORT.flags |= BAD_SETUP;
    accu_exact(result, REPORT.flags, 0);
    if (!REPORT.flags)
        score(result);
    const size_t used = offsetof(struct packet, rows) + REPORT.count * sizeof(struct trial);
    data_cache_hit_writeback(&REPORT, used);
    accu_probe_capture(RSP_DMEM_READ_ID, &REPORT, used);
}
