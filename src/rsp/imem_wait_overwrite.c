#define wait_program accu_imem_wait_overwrite_wait_program
#define wait_break_end accu_imem_wait_overwrite_wait_break_end
#define wait_copied_word accu_imem_wait_overwrite_wait_copied_word
#define PROBE_ID ACCU_IMEM_WAIT_OVERWRITE
#define PROBE_WORKSPACE imem_wait_overwrite
#define FIXTURE_BUFFER(name) ACCU_PROBE_BUFFER(name)
#define FIXTURE_CLEAR(name) ACCU_PROBE_CLEAR_BUFFERS(name)

#include "probe_devices.h"
#include "probe_capture.h"
#include "rdram_fixtures.h"

#include <cop0.h>
#include <rdk.h>

#include "../../tests/imem_wait_overwrite/layout.h"

enum {
    ROWS = 256, ROW_BYTES = 4096, STRIDE = ROW_BYTES + 4088,
    SPAN = (ROWS - 1) * STRIDE + ROW_BYTES, SOURCE_PHASE = 0x7f8,
    TARGET_OFFSET = (SLOT_PC - (RAW_LOCAL & 0xff8) + IMEM_BYTES) % IMEM_BYTES,
    REPEATS = 4, LIMIT = 3000000, SP_MI = 1, DP_MI = 0x20,
    DMA_FLAGS = SP_STATUS_DMA_BUSY | SP_STATUS_DMA_FULL,
    MEM_ADDR = 0, DRAM_ADDR, RD_LEN, WR_LEN, STATUS,
    WIDTH = 256, HEIGHT = 64, DRAWS = 64, PAINT_WORDS = WIDTH * HEIGHT / 2,
    BAD_SETUP = 1, BAD_SP = 2, BAD_DRAIN = 4, BAD_DP = 8,
};
#define GUARD UINT32_C(0xa7c05c3b)
#define COLOR UINT32_C(0x07c107c1)

static const unsigned nops[] = {0, 24, 48, 64, 80, 96, 112, 128, 160, 192, 224, 272, 336, 448};
enum { PHASES = sizeof nops / sizeof *nops, ARMS = PHASES + 2 };
_Static_assert(LOOP_PC - 448 * 4 >= SLED_PC, "Neutral delay fits before the loop");
_Static_assert((SOURCE_PHASE + TARGET_OFFSET) % 2048 == 0, "Slot source starts at the seam");

extern const uint32_t wait_program[IMEM_BYTES / 4], wait_break_end[], wait_copied_word[];
static volatile uint32_t *const imem = (void *)0xa4001000;
static volatile uint32_t *const mailbox = (void *)(0xa4000000 + MAILBOX);
static volatile uint32_t *const sp = (void *)0xa4040000;
static volatile uint32_t *const pc = (void *)0xa4080000;
static volatile const uint32_t *const mi = (void *)0xa4300008;
static volatile uint32_t *const mi_mode = (void *)0xa4300000, *const mi_mask = (void *)0xa430000c;
static volatile uint32_t *const dp = (void *)0xa4100000, *const vi = (void *)0xa4400000;
static volatile const uint32_t *const ai_len = (void *)0xa4500004;
/* Preserve the qualified 2 KiB phase and its position in a 2 MiB device. */
#define SOURCE_BASE 0x458800u
#define source_buffer (*(uint32_t (*)[(SOURCE_PHASE + SPAN) / 4])(uintptr_t)(0x80000000u | SOURCE_BASE))
_Static_assert(SOURCE_BASE + sizeof source_buffer < ACCU_EXPANSION_FIXTURE_END, "Wrapped IMEM source fits in expansion RAM");
static _Alignas(64) uint16_t scanout[320 * 240] FIXTURE_BUFFER(PROBE_WORKSPACE);
static _Alignas(64) uint32_t paint[PAINT_WORDS + 16] FIXTURE_BUFFER(PROBE_WORKSPACE);
static _Alignas(64) uint32_t list[(DRAWS + 7) * 2] FIXTURE_BUFFER(PROBE_WORKSPACE);

struct bracket { uint32_t lo, hi; };
struct cpu_point {
    uint32_t lo, status_before, dram_before, local, length, dram_after, status_after;
    uint32_t dpc_current, dpc_end, dpc_status, raw_mi, hi;
};
struct trial {
    uint32_t repeat, dpc, mode, nops, failed, imem_errors, sp_pc, sp_ack, dp_ack, paint_errors;
    struct bracket dp_offer, release, sp_irq, drain, dp_irq;
    struct cpu_point before, after;
    uint32_t visits, first_token, resident_rank, copy_rank, last_token;
    uint32_t resident[CAPTURE_WORDS], copied[CAPTURE_WORDS];
    uint32_t final_status, final_local, final_dram, final_rd_len, final_wr_len;
};
struct imem_wait_overwrite_report {
    uint32_t magic, version, ready, attempted;
    uint32_t source, raw_source, span, raw_local, slot_offset, program_hash;
    uint32_t driver, slot, loop, vi_control, list_start, list_end;
    struct trial runs[REPEATS * 2 * ARMS];
};
#define report (*(struct imem_wait_overwrite_report *)ACCU_SCRATCH(probe_packet))
_Static_assert(sizeof report <= ACCU_probe_packet_BYTES, "Probe packet scratch capacity");

_Static_assert(sizeof(struct trial) == 312 && sizeof report == 40000, "USB packet layout");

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
    const unsigned start = (RAW_LOCAL & 0xff8) / 4;
    for (unsigned row = 0; row < ROWS; ++row) {
        uint32_t *const dst = first + row * STRIDE / 4;
        for (unsigned word = 0; word < IMEM_BYTES / 4; ++word)
            dst[word] = wait_program[(word + start) % (IMEM_BYTES / 4)];
        dst[TARGET_OFFSET / 4] = wait_copied_word[0];
    }

    data_cache_hit_writeback(source_buffer, sizeof source_buffer);
    report.source = phys(first);
    report.raw_source = report.source | 5;
    report.span = SPAN;
    report.program_hash = 2166136261u;
    for (unsigned i = 0; i < IMEM_BYTES / 4; ++i)
        report.program_hash = (report.program_hash ^ wait_program[i]) * 16777619u;
}

static bool wait_line(unsigned line)
{
    const uint32_t begin = TICKS_READ();
    do {
        if ((vi[4] & 0x3fe) == line)
            return true;
    } while (TICKS_READ() - begin < LIMIT);
    return false;
}

static bool settle_and_stop_vi(void)
{
    const uint32_t mode[] = {
        0x13016, phys(scanout), 320, 1023, 0, 0x03e52239, 525, 3093,
        0x0c150c15, 0, 0x03ff0000, 0x000e0204, 512, 1024,
    };
    vi[0] = 0;
    for (unsigned i = 1; i < sizeof mode / sizeof *mode; ++i)
        if (i != 4)
            vi[i] = mode[i];
    vi[0] = mode[0];
    fence();

    if (!wait_line(522) || !wait_line(0) || !wait_line(522))
        return false;
    vi[0] = 0;
    fence();
    report.vi_control = vi[0];
    return !report.vi_control;
}

static void stage_list(void)
{
    const uint32_t setup[] = {
        0xe7000000, 0,
        0xed000000, (WIDTH * 4 << 12) | HEIGHT * 4,
        0xef300000, 0,
        0xff100000 | (WIDTH - 1), phys(paint + 8),
        0xf7000000, COLOR,
    };

    unsigned n = 0;
    for (unsigned i = 0; i < sizeof setup / sizeof *setup; ++i)
        list[n++] = setup[i];
    for (unsigned i = 0; i < DRAWS; ++i) {
        list[n++] = 0xf6000000 | ((WIDTH - 1) * 4 << 12) | (HEIGHT - 1) * 4;
        list[n++] = 0;
    }
    list[n++] = 0xe9000000;
    list[n++] = 0;

    data_cache_hit_writeback(list, n * sizeof *list);
    report.list_start = phys(list);
    report.list_end = phys(list + n);
}

static struct cpu_point sample_cpu(void)
{
    struct cpu_point s;
    s.lo = TICKS_READ();
    s.status_before = sp[STATUS];
    s.dram_before = sp[DRAM_ADDR];
    s.local = sp[MEM_ADDR];
    s.length = sp[RD_LEN];
    s.dram_after = sp[DRAM_ADDR];
    s.status_after = sp[STATUS];
    s.dpc_current = dp[2];
    s.dpc_end = dp[1];
    s.dpc_status = dp[3];
    s.raw_mi = *mi;
    s.hi = TICKS_READ();
    return s;
}

static void acknowledge_dp(void)
{
    *mi_mode = 0x800;
    fence();
}

static void observe_dp(struct trial *r)
{
    if (r->dpc && !r->dp_irq.hi) {
        const uint32_t before = TICKS_READ();
        if (*mi & DP_MI)
            r->dp_irq.hi = TICKS_READ();
        else
            r->dp_irq.lo = before;
    }
}

static bool finish(struct trial *r)
{
    r->drain.lo = r->sp_irq.lo;
    for (;;) {
        const uint32_t before = TICKS_READ();
        r->final_status = sp[STATUS];
        if (!(r->final_status & DMA_FLAGS)) {
            r->drain.hi = TICKS_READ();
            break;
        }
        r->drain.lo = before;
        observe_dp(r);

        if (before - r->release.lo >= LIMIT) {
            r->failed |= BAD_DRAIN;
            return false;
        }
    }
    r->final_local = sp[MEM_ADDR];
    r->final_dram = sp[DRAM_ADDR];
    r->final_rd_len = sp[RD_LEN];
    r->final_wr_len = sp[WR_LEN];
    r->visits = mailbox[OUT_VISITS / 4];
    r->first_token = mailbox[OUT_FIRST_TOKEN / 4];
    r->resident_rank = mailbox[OUT_RESIDENT_RANK / 4];
    r->copy_rank = mailbox[OUT_COPY_RANK / 4];
    r->last_token = mailbox[OUT_LAST_TOKEN / 4];

    for (unsigned i = 0; i < CAPTURE_WORDS; ++i) {
        r->resident[i] = mailbox[LAST_RESIDENT / 4 + i];
        r->copied[i] = mailbox[FIRST_COPY / 4 + i];
    }
    for (unsigned i = 0; i < IMEM_BYTES / 4; ++i) {
        const uint32_t expected = r->mode != RESIDENT && i == SLOT_PC / 4 ? wait_copied_word[0] : wait_program[i];
        r->imem_errors += imem[i] != expected;
    }
    if (r->dpc) {
        while (!r->dp_irq.hi && TICKS_READ() - r->dp_offer.lo < LIMIT)
            observe_dp(r);

        if (!r->dp_irq.hi || dp[2] != report.list_end)
            r->failed |= BAD_DP;
        acknowledge_dp();
        r->dp_ack = *mi;
        if (r->dp_ack & DP_MI)
            r->failed |= BAD_DP;
        const volatile uint32_t *const out = UncachedAddr(paint);
        r->paint_errors = (out[8] != COLOR) + (out[7 + PAINT_WORDS] != COLOR);
        for (unsigned i = 0; i < 8; ++i)
            r->paint_errors += (out[i] != GUARD) + (out[8 + PAINT_WORDS + i] != GUARD);
    }
    return !r->failed;
}

/* Use the program's behavior after the wait to identify which instruction it
 * fetched. Reading IMEM at the end reveals only the last write. */
static bool trial(struct trial *r)
{
    if ((sp[STATUS] & (SP_STATUS_HALTED | DMA_FLAGS)) != SP_STATUS_HALTED || *mi & (SP_MI | DP_MI)) {
        r->failed = BAD_SETUP;
        return false;
    }
    for (unsigned i = 0; i < IMEM_BYTES / 4; ++i)
        imem[i] = wait_program[i];
    for (unsigned i = 0; i < (FIRST_COPY / 4 + CAPTURE_WORDS); ++i)
        mailbox[i] = 0;
    mailbox[0] = report.raw_source;
    mailbox[1] = r->mode;
    mailbox[2] = LOOP_PC - 4 * r->nops;
    sp[MEM_ADDR] = 0;
    sp[DRAM_ADDR] = 0;
    *pc = DRIVER_PC;
    fence();

    if (r->dpc) {
        volatile uint32_t *const out = UncachedAddr(paint);
        for (unsigned i = 0; i < 8; ++i)
            out[i] = out[8 + PAINT_WORDS + i] = GUARD;
        out[8] = out[7 + PAINT_WORDS] = 0;
        fence();
        dp[0] = report.list_start;
        fence();
        r->dp_offer.lo = TICKS_READ();
        dp[1] = report.list_end;
        fence();
        r->dp_offer.hi = TICKS_READ();
        r->dp_irq.lo = r->dp_offer.lo;
    }
    r->before = sample_cpu();
    r->release.lo = TICKS_READ();
    sp[STATUS] = SP_WSTATUS_CLEAR_HALT | SP_WSTATUS_CLEAR_BROKE |
                 SP_WSTATUS_CLEAR_SSTEP | SP_WSTATUS_SET_INTR_BREAK;
    fence();
    r->release.hi = TICKS_READ();
    r->sp_irq.lo = r->release.lo;

    for (;;) {
        const uint32_t before = TICKS_READ();
        if (C0_CAUSE() & 0x400) {
            r->sp_irq.hi = TICKS_READ();
            break;
        }
        r->sp_irq.lo = before;
        if (before - r->release.lo >= LIMIT) {
            sp[STATUS] = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_INTR;
            r->failed = BAD_SP;
            return false;
        }
    }
    r->after = sample_cpu();

    if (r->dpc) {
        if (r->after.raw_mi & DP_MI) {
            if (!(r->before.raw_mi & DP_MI))
                r->dp_irq.lo = r->before.lo;
            r->dp_irq.hi = r->after.hi;
        } else {
            r->dp_irq.lo = r->after.lo;
        }
    }
    r->sp_pc = *pc;

    if (r->sp_pc != (uintptr_t)(wait_break_end - wait_program) * 4 || !(r->after.raw_mi & SP_MI))
        r->failed |= BAD_SP;
    sp[STATUS] = SP_WSTATUS_CLEAR_INTR;
    fence();
    r->sp_ack = *mi;
    return finish(r);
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
    FIXTURE_CLEAR(PROBE_WORKSPACE);
    memset(&report, 0, sizeof report);
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    report.magic = 0x49535731;
    report.version = 1;
    report.raw_local = RAW_LOCAL;
    report.slot_offset = TARGET_OFFSET;
    report.driver = DRIVER_PC;
    report.slot = SLOT_PC;
    report.loop = LOOP_PC;

    if (get_tv_type() != TV_NTSC || *mi & (SP_MI | DP_MI) || dp[3] & 0x740 || *ai_len || !settle_and_stop_vi())
        goto publish;
    const uint32_t old_mask = *mi_mask;
    *mi_mask = 0x556;
    stage_source();
    stage_list();
    dp[3] = 0x15;
    for (unsigned repeat = 0; repeat < REPEATS; ++repeat)
        for (unsigned seat = 0; seat < 2; ++seat)
            for (unsigned i = 0; i < ARMS; ++i) {
                const unsigned arm = repeat & 1 ? ARMS - 1 - i : i;
                struct trial *const r = &report.runs[report.attempted++];
                r->repeat = repeat;
                r->dpc = seat ^ (repeat & 1);
                r->mode = arm == 0 ? RESIDENT : arm == ARMS - 1 ? DRAINED : ACTIVE;
                r->nops = r->mode == ACTIVE ? nops[arm - 1] : 0;
                if (!trial(r))
                    goto restore;
            }
restore:;

    uint32_t restore_mask = 0;
    for (unsigned bit = 0; bit < 6; ++bit)
        restore_mask |= (old_mask & (1u << bit) ? 2u : 1u) << (2 * bit);
    *mi_mask = restore_mask;
    fence();
publish:
    data_cache_hit_writeback(&report, sizeof report);
    report.ready = 1;
    data_cache_hit_writeback(&report, 16);

    data_cache_hit_writeback(&report, sizeof report);
    accu_probe_capture(PROBE_ID, &report, sizeof report);
    uint32_t failed = report.attempted == REPEATS * 2 * ARMS ? 0 : BAD_SETUP;
    for (unsigned i = 0; i < report.attempted; ++i)
        failed |= report.runs[i].failed;
    accu_exact(result, failed, 0);
}

ACCU_TEST_TABLE(accu_imem_wait_overwrite_tests) = {
    ACCU_ON_DEMAND(ACCU_IMEM_WAIT_OVERWRITE, "rsp.imem-wait-overwrite", test, .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI),
    {0},
};
