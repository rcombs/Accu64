#define fetch_program accu_imem_first_fetch_fetch_program
#define fetch_break_end accu_imem_first_fetch_fetch_break_end
#define PROBE_ID ACCU_IMEM_FIRST_FETCH
#define PROBE_WORKSPACE imem_first_fetch
#define FIXTURE_BUFFER(name) ACCU_PROBE_BUFFER(name)
#define FIXTURE_CLEAR(name) ACCU_PROBE_CLEAR_BUFFERS(name)

#include "probe_devices.h"
#include "probe_capture.h"
#include "rdram_fixtures.h"

/* The CPU polls CP0 while the RSP makes its first measured call into IMEM. */
#include <rdk.h>
#include <cop0.h>
#include <string.h>

#include "../../tests/imem_first_fetch/layout.h"

enum {
    ROWS = 256, ROW_BYTES = 4096, STRIDE = ROW_BYTES + 4088, SOURCE_PHASE = 0x690,
    SPAN = (ROWS - 1) * STRIDE + ROW_BYTES, HALF_LINE = 192, REPEATS = 4,
    LANES = 2, LIMIT = 3000000, SP_MI = 1, SP_DMA = SP_STATUS_DMA_BUSY | SP_STATUS_DMA_FULL,
    MEM_ADDR = 0, DRAM_ADDR, RD_LEN, WR_LEN, STATUS,
    BAD_PHASE = 1, BAD_IRQ = 2, BAD_DRAIN = 4, BAD_STATE = 8,
};

static const unsigned nops[] = {0, 48, 56, 64, 72, 80, 88, 96, 144, 192, 240, 272, 304, 336, 368, 400, 448};
enum { PHASES = sizeof nops / sizeof *nops, ARMS = PHASES + 2 };
_Static_assert(CALL_PC - 448 * 4 >= SLED_PC, "All phases enter the neutral sled");

extern const uint32_t fetch_program[IMEM_BYTES / 4], fetch_break_end[];
static volatile uint32_t *const imem = (void *)0xa4001000;
static volatile uint32_t *const mailbox = (void *)(0xa4000000 + MAILBOX);
static volatile uint32_t *const sp_regs = (void *)0xa4040000;
static volatile uint32_t *const sp_pc = (void *)0xa4080000;
static volatile const uint32_t *const mi = (void *)0xa4300008;
static volatile uint32_t *const mi_mask = (void *)0xa430000c;
static volatile uint32_t *const vi = (void *)0xa4400000;

/* Preserve the qualified 2 KiB phase and its position in a 2 MiB device. */
#define SOURCE_BASE 0x44d000u
#define source_buffer (*(uint32_t (*)[(SOURCE_PHASE + SPAN) / 4])(uintptr_t)(0x80000000u | SOURCE_BASE))
_Static_assert(SOURCE_BASE + sizeof source_buffer < ACCU_EXPANSION_FIXTURE_END, "Wrapped IMEM source fits in expansion RAM");
#define scanout (*(uint16_t (*)[320 * 240])0x804273c0u)
_Static_assert(0x4273c0 + sizeof scanout <= SOURCE_BASE, "Scanout ends before the qualified DMA source");

struct interval {
    uint32_t lo, hi;
};
struct cpu_point {
    uint32_t lo, beam, status_before, dram_before, local, dram_after, status_after, hi;
};
struct rsp_point {
    uint32_t dram_before, local, busy, full, dram_after;
};
struct trial {
    uint32_t repeat, lane, mode, nops, failed, irq, ack, imem_errors;
    struct interval beam, release, complete, drain;
    struct cpu_point cpu[2];
    struct rsp_point rsp[2];
    uint32_t operands[2], final_status, final_local, final_dram, final_len;
};
struct imem_first_fetch_report {
    uint32_t magic, version, ready, attempted;
    uint32_t source, span, program_hash, vi_control, h_sync, h_start, v_start, vi_origin;
    uint32_t driver_pc, call_pc, split_pc, same_pc;
    struct trial runs[REPEATS * LANES * ARMS];
};
#define report (*(struct imem_first_fetch_report *)ACCU_SCRATCH(probe_packet))
_Static_assert(sizeof report <= ACCU_probe_packet_BYTES, "Probe packet scratch capacity");

_Static_assert(sizeof(struct trial) == 192 && sizeof report == 29248, "USB packet layout");

static void fence(void)
{
    __asm__ volatile("sync" ::: "memory");
}

static uint32_t phys(const void *p)
{
    return (uintptr_t)p & 0x007fffff;
}

static void stage_source(void)
{
    uint32_t *const first = source_buffer + SOURCE_PHASE / 4;
    for (unsigned row = 0; row < ROWS; ++row) {
        uint32_t *const dst = first + row * STRIDE / 4;
        memcpy(dst, fetch_program, IMEM_BYTES);
        /* Change only the two SLL shift immediates in each producer pair. */
        dst[SPLIT_PC / 4] += 1u << 6;
        dst[SPLIT_PC / 4 + 1] += 1u << 6;
        dst[SAME_PC / 4] += 1u << 6;
        dst[SAME_PC / 4 + 1] += 1u << 6;
    }
    data_cache_hit_writeback(source_buffer, sizeof source_buffer);
    report.source = phys(first);
    report.span = SPAN;
    report.program_hash = 2166136261u;

    for (unsigned i = 0; i < IMEM_BYTES / 4; ++i)
        report.program_hash = (report.program_hash ^ fetch_program[i]) * 16777619u;
}

static void configure_vi(void)
{
    static const uint32_t mode[14] = {
        0x13016, 0, 320, 1023, 0, 0x03e52239, 0x20d, 0xc15, 0x0c150c15,
        0, 0x002501ff, 0x000e0204, 0x200, 0x400,
    };
    vi[0] = 0;
    data_cache_hit_writeback(scanout, sizeof scanout);
    vi[1] = phys(scanout);

    for (unsigned i = 2; i < 14; ++i)
        if (i != 4)
            vi[i] = mode[i];
    vi[0] = mode[0];
    fence();
    report.vi_control = vi[0];
    report.h_sync = vi[7];
    report.h_start = vi[9];
    report.v_start = vi[10];
    report.vi_origin = vi[1];
}

static bool wait_line(unsigned line, struct interval *edge)
{
    const uint32_t start = TICKS_READ();
    do {
        uint32_t before = TICKS_READ();
        if ((vi[4] & 0x3fe) == line) {
            edge->hi = TICKS_READ();
            return true;
        }
        edge->lo = before;
    } while (TICKS_READ() - start < LIMIT);
    return false;
}

static struct cpu_point sample_cpu(void)
{
    struct cpu_point s;
    s.lo = TICKS_READ();
    s.beam = vi[4];
    s.status_before = sp_regs[STATUS];
    s.dram_before = sp_regs[DRAM_ADDR];
    s.local = sp_regs[MEM_ADDR];
    s.dram_after = sp_regs[DRAM_ADDR];
    s.status_after = sp_regs[STATUS];
    s.hi = TICKS_READ();
    return s;
}

static struct rsp_point read_rsp(unsigned offset)
{
    struct rsp_point s;
    s.dram_before = mailbox[offset];
    s.local = mailbox[offset + 1];
    s.busy = mailbox[offset + 2];
    s.full = mailbox[offset + 3];
    s.dram_after = mailbox[offset + 4];
    return s;
}

/* The CPU observes SP state while the RSP records the effect of its first fetch.
 * The latter distinguishes which instruction ran even when IMEM later contains
 * the same bytes. */
static bool trial(struct trial *r, unsigned lane, unsigned mode, unsigned padding)
{
    if ((sp_regs[STATUS] & (SP_STATUS_HALTED | SP_DMA)) != SP_STATUS_HALTED || (*mi & SP_MI)) {
        r->failed = BAD_STATE;
        return false;
    }
    for (unsigned i = 0; i < IMEM_BYTES / 4; ++i)
        imem[i] = fetch_program[i];
    mailbox[0] = report.source;
    mailbox[1] = mode;
    mailbox[2] = CALL_PC - padding * 4;
    mailbox[3] = lane ? SAME_PC : SPLIT_PC;

    for (unsigned i = 4; i < 16; ++i)
        mailbox[i] = UINT32_MAX;
    sp_regs[MEM_ADDR] = 0;
    sp_regs[DRAM_ADDR] = 0;
    *sp_pc = DRIVER_PC;
    fence();

    struct interval previous = {0};
    if (!wait_line(HALF_LINE - 2, &previous) || !wait_line(HALF_LINE, &r->beam)) {
        r->failed = BAD_PHASE;
        return false;
    }
    r->cpu[0] = sample_cpu();
    r->release.lo = TICKS_READ();
    sp_regs[STATUS] = SP_WSTATUS_CLEAR_HALT | SP_WSTATUS_CLEAR_BROKE |
                      SP_WSTATUS_CLEAR_SSTEP | SP_WSTATUS_SET_INTR_BREAK;
    fence();
    r->release.hi = TICKS_READ();

    r->complete.lo = r->release.lo;
    for (;;) {
        const uint32_t before = TICKS_READ();
        if (C0_CAUSE() & 0x400) {
            r->complete.hi = TICKS_READ();
            break;
        }
        r->complete.lo = before;
        if (before - r->release.lo >= LIMIT) {
            r->failed = BAD_IRQ;
            goto recover;
        }
    }
    r->cpu[1] = sample_cpu();
    r->irq = *mi;

    if (*sp_pc != (uintptr_t)(fetch_break_end - fetch_program) * 4 || !(r->irq & SP_MI))
        r->failed |= BAD_IRQ;
    sp_regs[STATUS] = SP_WSTATUS_CLEAR_INTR;
    fence();
    r->ack = *mi;

    r->drain.lo = r->complete.lo;
    for (;;) {
        const uint32_t before = TICKS_READ();
        r->final_status = sp_regs[STATUS];
        if (!(r->final_status & SP_DMA)) {
            r->drain.hi = TICKS_READ();
            break;
        }
        r->drain.lo = before;

        if (before - r->release.lo >= LIMIT) {
            r->failed |= BAD_DRAIN;
            goto recover;
        }
    }
    r->final_local = sp_regs[MEM_ADDR];
    r->final_dram = sp_regs[DRAM_ADDR];
    r->final_len = sp_regs[RD_LEN];
    r->rsp[0] = read_rsp(4);
    r->rsp[1] = read_rsp(9);
    r->operands[0] = mailbox[14];
    r->operands[1] = mailbox[15];

    /* Read local memory only after drain. Active apertures came from the RSP. */
    const uint32_t *const copied = source_buffer + SOURCE_PHASE / 4 + (ROWS - 1) * STRIDE / 4;
    const uint32_t *const final = mode == RESIDENT ? fetch_program : copied;
    for (unsigned i = 0; i < IMEM_BYTES / 4; ++i)
        r->imem_errors += imem[i] != final[i];
    return !r->failed;

recover:
    sp_regs[STATUS] = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_INTR;
    fence();
    return false;
}

static void test(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (get_memory_size() != 0x800000u) {
        accu_skip(result, ACCU_SKIP_EXPANSION);
        return;
    }

    if (!accu_probe_claim_rdp_sp_video(result))
        return;
    accu_probe_clear_buffers(scanout, sizeof scanout);
    memset(&report, 0, sizeof report);
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    report.magic = 0x49535048;
    report.version = 1;
    report.driver_pc = DRIVER_PC;
    report.call_pc = CALL_PC;
    report.split_pc = SPLIT_PC;
    report.same_pc = SAME_PC;

    if (get_tv_type() != TV_NTSC || ((*mi & 0x21) != 0) ||
        (*(volatile const uint32_t *)0xa410000c & 0x740) ||
        *(volatile const uint32_t *)0xa4500004 || (*(volatile const uint32_t *)0xa450000c & 0x80000000u))
        goto publish;

    const uint32_t old_mask = *mi_mask;
    *mi_mask = 0x556;
    configure_vi();
    stage_source();
    for (unsigned repeat = 0; repeat < REPEATS; ++repeat)
        for (unsigned l = 0; l < LANES; ++l) {
            const unsigned lane = l ^ (repeat & 1);
            for (unsigned i = 0; i < ARMS; ++i) {
                const unsigned arm = repeat & 1 ? ARMS - 1 - i : i;
                const unsigned mode = arm == 0 ? RESIDENT : arm == ARMS - 1 ? DRAINED : ACTIVE;
                struct trial *const r = &report.runs[report.attempted++];
                r->repeat = repeat;
                r->lane = lane;
                r->mode = mode;
                r->nops = mode == ACTIVE ? nops[arm - 1] : 0;
                if (!trial(r, lane, mode, r->nops))
                    goto restore;
            }
        }
restore:
    vi[0] = 0;

    uint32_t restore = 0;
    for (unsigned bit = 0; bit < 6; ++bit)
        restore |= (old_mask & (1u << bit) ? 2u : 1u) << (2 * bit);
    *mi_mask = restore;
    fence();
publish:
    data_cache_hit_writeback(&report, sizeof report);
    report.ready = 1;
    data_cache_hit_writeback(&report, 16);

    data_cache_hit_writeback(&report, sizeof report);
    accu_probe_capture(PROBE_ID, &report, sizeof report);
    uint32_t failed = report.attempted == REPEATS * LANES * ARMS ? 0 : BAD_STATE;
    for (unsigned i = 0; i < report.attempted; ++i)
        failed |= report.runs[i].failed | report.runs[i].imem_errors;
    accu_exact(result, failed, 0);
}

ACCU_TEST_TABLE(accu_imem_first_fetch_tests) = {
    ACCU_ON_DEMAND(ACCU_IMEM_FIRST_FETCH, "rsp.imem-first-fetch", test, .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI),
    {0},
};
