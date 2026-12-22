#include "probe_devices.h"
#include "probe_capture.h"
#include "rdram_fixtures.h"

#include <rdk.h>
#include <stdint.h>

enum {
    MAGIC = 0x52535031, VISITS = 2, LENGTHS = 3, MODES = 3,
    LOOP = 0, STRAIGHT, FALLTHROUGH,
    ENTRY = 0x100, DATA = 0x240, IP2 = 0x400,
    SIG0 = 0x80, SIG1 = 0x100, SET_SIG0 = 0x400, SET_SIG1 = 0x1000,
    CLEAR_SIGS = 0xa00, QUIET = 1, TIMEOUT = 2, INTERRUPT = 4, RESULT = 8, CODE = 16,
};
#define GUARD UINT32_C(0x518b62df)
#define RELEASE ((1u << 0) | (1u << 2) | (1u << 3) | (1u << 5) | (1u << 8) | CLEAR_SIGS)

static const unsigned lengths[LENGTHS] = {32, 128, 256};
static volatile uint32_t *const sp = (void *)0xa4040000u, *const pc = (void *)0xa4080000u;
static volatile uint32_t *const imem = (void *)0xa4001000u, *const dmem = (void *)0xa4000000u;
static volatile uint32_t *const mi = (void *)0xa4300000u, *const vi = (void *)0xa4400000u;
static volatile uint32_t *const ai = (void *)0xa4500000u;
static volatile const uint32_t *const dp = (void *)0xa4100000u, *const pi = (void *)0xa4600010u;
static volatile const uint32_t *const si = (void *)0xa4800018u;
static uint32_t program[780];

struct trial {
    uint32_t words, release_lo, release_hi, irq_lo, irq_hi, cause_pre, cause_irq, cause_ack;
    uint32_t status_pre, status_end, status_ack, mi_pre, mi_end, mi_ack, pc, data[4], dma[4], failed;
};
struct rsp_scalar_pacing_report {
    uint32_t magic, version, ready, failed, tv, completed, mask_before, mask_test, mask_after;
    uint32_t ai_status, dp_status, vi_ctrl;
    struct trial rows[VISITS][LENGTHS][MODES];
};
#define report (*(struct rsp_scalar_pacing_report *)ACCU_SCRATCH(probe_packet))
_Static_assert(sizeof report <= ACCU_probe_packet_BYTES, "Probe packet scratch capacity");
_Static_assert(sizeof report == 1776, "Scalar RSP packet layout");
_Static_assert(ENTRY + sizeof program < 4096, "Instruction RAM program and guards");

static void fence(void) { __asm__ volatile("sync" ::: "memory"); }

static uint32_t cause(void)
{
    uint32_t value;
    __asm__ volatile("mfc0 %0,$13" : "=r"(value) :: "memory");
    return value;
}

static bool quiet(void)
{
    return vi[0] == 0 && ai[2] == 0 && ai[1] == 0 && !(ai[3] & 0x80000000u) &&
           !((*pi | *si) & 3) && !(dp[3] & 0x742u) &&
           (sp[4] & 0xdu) == 1 && !sp[5] && !sp[6];
}

/* The generated instruction sequence sets the spacing between operations on the
 * RSP. CPU work to construct it stays outside the run. */
static unsigned build_program(unsigned mode, unsigned length)
{
    unsigned w = 0;
    program[w++] = 0x34020000u | length;                   /* ori r2,zero,length */
    program[w++] = 0x24030000u | (uint16_t)(1 - length);   /* addiu r3,zero,1-length */
    program[w++] = 0x34050001;                             /* ori r5,zero,1 */
    program[w++] = 0x34060000u | SET_SIG0;
    program[w++] = 0x40862000;                             /* mtc0 r6,SP_STATUS */
    const bool loop = mode == LOOP;
    const uint32_t branch[MODES] = {
        [LOOP] = 0x1440fffe,                              /* bnez r2, iteration */
        [STRAIGHT] = 0x00000021,                          /* addu zero,zero,zero */
        [FALLTHROUGH] = 0x14000002,                       /* bne zero,zero, skip next slot */
    };
    for (unsigned i = 0; i < (loop ? 1 : length); ++i) {
        program[w++] = 0x2442ffff;                         /* addiu r2,r2,-1 */
        program[w++] = branch[mode];
        program[w++] = 0x00651821;                         /* addu r3,r3,r5 */
    }
    program[w++] = 0xac020000u | (DATA + 4);
    program[w++] = 0xac030000u | (DATA + 8);
    program[w++] = 0x34060000u | SET_SIG1;
    program[w++] = 0x40862000;
    program[w++] = 13;
    program[w++] = 0;
    return w;
}

static void run(struct trial *row, unsigned mode, unsigned length)
{
    const unsigned words = build_program(mode, length);
    row->words = words;
    volatile uint32_t *const code = imem + ENTRY / 4;
    volatile uint32_t *const data = dmem + DATA / 4;
    imem[(ENTRY - 4) / 4] = code[words] = GUARD;
    for (unsigned i = 0; i < words; ++i)
        code[i] = program[i];
    data[0] = data[3] = GUARD;
    data[1] = data[2] = ~GUARD;
    *pc = ENTRY;
    fence();

    row->status_pre = sp[4];
    row->mi_pre = mi[2];
    row->cause_pre = cause();
    if (!quiet() || row->mi_pre & 1 || row->cause_pre & IP2) {
        row->failed = QUIET;
        return;
    }

    const uint32_t lo = TICKS_READ();
    sp[4] = RELEASE;
    fence();
    const uint32_t hi = TICKS_READ();
    uint32_t last = lo, first, seen;
    for (;;) {
        const uint32_t until = TICKS_READ();
        seen = cause();
        first = TICKS_READ();

        if (seen & IP2 || first - lo >= TICKS_FROM_MS(15))
            break;
        last = until;
    }
    row->release_lo = lo;
    row->release_hi = hi;
    row->irq_lo = last;
    row->irq_hi = first;
    row->cause_irq = seen;
    row->status_end = sp[4];
    row->mi_end = mi[2];
    row->pc = *pc;

    for (unsigned i = 0; i < 4; ++i)
        row->dma[i] = sp[i];

    sp[4] = (1 << 1) | (1 << 3);                           /* HALT and ACK MI.SP */
    fence();
    row->status_ack = sp[4];
    row->mi_ack = mi[2];
    row->cause_ack = cause();
    if (!(seen & IP2))
        row->failed |= TIMEOUT;
    if (!(row->mi_end & 1) || row->mi_ack & 1 || row->cause_ack & IP2)
        row->failed |= INTERRUPT;
    for (unsigned i = 0; i < 4; ++i)
        row->data[i] = data[i];

    if ((row->status_end & (3 | SIG0 | SIG1)) != (3 | SIG0 | SIG1) || row->status_end & 0xc ||
        row->pc != ENTRY + 4 * (words - 1) || row->data[0] != GUARD || row->data[1] ||
        row->data[2] != 1 || row->data[3] != GUARD)
        row->failed |= RESULT;
    for (unsigned i = 0; i < words; ++i)
        if (code[i] != program[i])
            row->failed |= CODE;
    if (imem[(ENTRY - 4) / 4] != GUARD || code[words] != GUARD)
        row->failed |= CODE;
}

static void test(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_sp_video(result))
        return;
    memset(&report, 0, sizeof report);
    report.magic = MAGIC;
    report.version = 1;
    report.tv = get_tv_type();

    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    const uint32_t saved_vi = vi[0];
    vi[0] = 0;
    report.mask_before = mi[3];
    mi[3] = 0x555;                                        /* Clear all MI mask bits. */
    mi[3] = 2;                                            /* Unmask SP only. */
    fence();
    report.mask_test = mi[3];
    report.ai_status = ai[3];
    report.dp_status = dp[3];
    report.vi_ctrl = vi[0];
    if (report.tv != TV_NTSC || !quiet() || report.mask_test != 1)
        report.failed = QUIET;
    for (unsigned visit = 0; visit < VISITS && !report.failed; ++visit) {
        for (unsigned i = 0; i < LENGTHS && !report.failed; ++i) {
            const unsigned length = visit ? LENGTHS - 1 - i : i;
            for (unsigned j = 0; j < MODES && !report.failed; ++j) {
                const unsigned mode = visit ? MODES - 1 - j : j;
                struct trial *const row = &report.rows[visit][length][mode];
                run(row, mode, lengths[length]);
                report.failed |= row->failed;
                report.completed += !row->failed;
            }
        }
    }

    uint32_t restore = 0;
    for (unsigned i = 0; i < 6; ++i)
        restore |= (report.mask_before >> i & 1) << (2 * i + 1);
    mi[3] = 0x555;
    mi[3] = restore;
    vi[0] = saved_vi;
    fence();
    report.mask_after = mi[3];
    if (report.mask_after != report.mask_before)
        report.failed |= QUIET;

    data_cache_hit_writeback(&report, sizeof report);
    report.ready = 1;
    data_cache_hit_writeback(&report, 16);
    data_cache_hit_writeback(&report, sizeof report);
    accu_probe_capture(PROBE_ID, &report, sizeof report);
    accu_exact(result, report.failed, 0);
}
