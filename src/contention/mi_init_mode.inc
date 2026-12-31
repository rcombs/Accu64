#include "probe_devices.h"
#include "probe_capture.h"
#include "rdram_fixtures.h"

#include <rdk.h>
#include <stdint.h>

enum {
    MAGIC = 0x4d494d31, VISITS = 4, ARMS = 8, LENGTH = 15,
    MI_ACK_DP = 0x800, MI_SET_RDRAM = 0x2000, MI_CLEAR_RDRAM = 0x1000,
    MI_CLEAR_INIT = 0x80, MI_UNSAFE = 0x280,
    BAD_SETUP = 1, BAD_DP = 2, BAD_KERNEL = 4, BAD_PREARM = 8, BAD_RESTORE = 16,
    BAD_READBACK = 32, BAD_DEVICE_STATE = 64, BAD_LENGTH_MATRIX = 128,
};
#define CANARY UINT32_C(0x8ddc615a)

extern const uint32_t mi_init_probe[], mi_init_probe_end[];
static volatile uint32_t *const mi = (void *)0xa4300000u;
static volatile uint32_t *const dp = (void *)0xa4100000u;
static volatile const uint32_t *const sp = (void *)0xa4040000u, *const sp_pc = (void *)0xa4080000u;
static volatile const uint32_t *const vi = (void *)0xa4400000u, *const ai = (void *)0xa4500000u;
static volatile const uint32_t *const pi = (void *)0xa4600010u, *const si = (void *)0xa4800018u;
static volatile uint32_t *const imem = (void *)0xa4001000u;
static volatile uint32_t *const dmem = (void *)0xa4000000u;

static const uint32_t commands[] = {0, MI_ACK_DP, MI_SET_RDRAM, MI_CLEAR_RDRAM};
static _Alignas(16) uint32_t fullsync[] = {0xe9000000, 0};

struct quiet {
    uint32_t sp_status, sp_full, sp_busy, sp_pc, dpc_start, dpc_end, dpc_current, dpc_status;
    uint32_t mi, mode, vi, h_start, ai_control, ai_len, ai_status, pi, si;
};
struct sample { uint32_t prime, prearm, lo, observed, hi, restore_first, restored; };
struct row {
    uint32_t command, prearm_command;
    struct sample sample;
    uint32_t mi_intr, dpc_current, dpc_status, sp_status, scratch_errors;
};
struct mi_init_mode_report {
    uint32_t magic, version, ready, failed, tv, ram, complete, incoming_mode, setup_mode;
    struct quiet before, after;
    uint32_t list, dp_pending, dp_acked, code_words, code_errors;
    struct row row[VISITS][ARMS];
};
#define report (*(struct mi_init_mode_report *)ACCU_SCRATCH(probe_packet))
_Static_assert(sizeof report <= ACCU_probe_packet_BYTES, "Probe packet scratch capacity");
_Static_assert(sizeof report == 1984, "MI INIT readback packet layout");
_Static_assert(sizeof(struct sample) == 28, "IMEM kernel stores seven words");

static void fence(void) { __asm__ volatile("sync" ::: "memory"); }

static struct quiet state(void)
{
    return (struct quiet){sp[4], sp[5], sp[6], *sp_pc, dp[0], dp[1], dp[2], dp[3],
                          mi[2], mi[0], vi[0], vi[9], ai[2], ai[1], ai[3], *pi, *si};
}

static bool idle(struct quiet q)
{
    return (q.sp_status & 0xdu) == 1 && !q.sp_full && !q.sp_busy && !(q.mi & 0x21) &&
           !(q.dpc_status & 0x742) && !(q.vi & 3) && !(q.ai_control & 1) &&
           !q.ai_len && !(q.ai_status & 0x80000000u) && !((q.pi | q.si) & 3);
}

static bool drain_dp(uint32_t *list, uint32_t *pending, uint32_t *acked)
{
    *list = PhysicalAddr(fullsync);
    data_cache_hit_writeback(fullsync, sizeof fullsync);
    dp[3] = 0x15;
    dp[0] = *list;
    fence();
    dp[1] = *list + sizeof fullsync;
    fence();

    uint32_t start = TICKS_READ();
    while (!(mi[2] & 0x20u) && TICKS_READ() - start < TICKS_FROM_MS(20)) {}
    *pending = mi[2];
    mi[0] = MI_ACK_DP | LENGTH;
    fence();
    *acked = mi[2];
    return (*pending & 0x20) && !(*acked & 0x20) &&
           dp[1] == *list + sizeof fullsync && dp[2] == dp[1] && mi[0] == LENGTH;
}

static void check_code(void)
{
    for (unsigned i = 0; i < report.code_words; ++i)
        report.code_errors += imem[i] != mi_init_probe[i];
    if (report.code_errors)
        report.failed |= BAD_KERNEL;
}

/* MI_INIT_MODE is a command register. Use readback after the writes to identify
 * the resulting mode and keep track of changes that would interfere with
 * subsequent device tests. */
static void measure(struct row *r, unsigned arm)
{
    unsigned operation = arm % (sizeof commands / sizeof *commands);
    const bool deselect = commands[operation] == MI_CLEAR_RDRAM;
    const unsigned carry = arm >= ARMS / 2 ? LENGTH : 0;
    r->command = commands[operation] | carry;
    r->prearm_command = LENGTH | (deselect ? MI_SET_RDRAM : 0);

    enum { SCRATCH = 0x180 / 4, WORDS = sizeof(struct sample) / 4 };
    dmem[SCRATCH - 1] = dmem[SCRATCH + WORDS] = CANARY;
    fence();
    volatile struct sample *const out = (void *)(dmem + SCRATCH);
    typedef void (*kernel)(uint32_t, uint32_t, volatile struct sample *);
    ((kernel)(uintptr_t)imem)(r->command, r->prearm_command, out);
    /* Read the local port with LW. A volatile structure copy can emit LD. */
    r->sample = (struct sample){out->prime, out->prearm, out->lo, out->observed,
                                out->hi, out->restore_first, out->restored};
    r->scratch_errors = (dmem[SCRATCH - 1] != CANARY) + (dmem[SCRATCH + WORDS] != CANARY);
    r->mi_intr = mi[2];
    r->dpc_current = dp[2];
    r->dpc_status = dp[3];
    r->sp_status = sp[4];
    if (r->sample.prime != LENGTH || r->sample.prearm != (deselect ? 0x20f : LENGTH))
        report.failed |= BAD_PREARM;

    if (r->sample.restore_first != LENGTH || r->sample.restored != LENGTH)
        report.failed |= BAD_RESTORE;
    if (r->scratch_errors)
        report.failed |= BAD_KERNEL;
    if (r->sample.observed != (r->command & MI_SET_RDRAM ? 0x20f : LENGTH))
        report.failed |= BAD_READBACK;
    if ((r->mi_intr & 0x21) || r->dpc_current != report.list + sizeof fullsync ||
        (r->dpc_status & 0x742) || (r->sp_status & 0xd) != 1)
        report.failed |= BAD_DEVICE_STATE;
    ++report.complete;
}

static uint32_t close_mode(void)
{
    uint32_t mode;
    do {
        mi[0] = MI_CLEAR_RDRAM | MI_CLEAR_INIT | LENGTH;
        fence();
        mode = mi[0];
    } while (mode & MI_UNSAFE);
    return mode;
}

static bool mi_length_default(void);

static void test(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_rdp_sp_video(result))
        return;
    memset(&report, 0, sizeof report);

    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    const uint32_t incoming = mi[0];
    /* The repeat count latches on a repeat write. Seed it independently
       of the last RDK graphics fill before checking INIT-clear commands. */
    sys_hw_memset(&report, 0, LENGTH + 1);
    const uint32_t prepared = close_mode();
    report.magic = MAGIC;
    report.version = 1;
    report.incoming_mode = incoming;
    report.setup_mode = prepared;
    report.tv = get_tv_type();
    report.ram = get_memory_size();
    report.before = state();
    report.code_words = mi_init_probe_end - mi_init_probe;

    if (report.tv != TV_NTSC || (report.ram != 0x400000 && report.ram != 0x800000) ||
        prepared != LENGTH || !idle(report.before)) {
        report.failed = BAD_SETUP;
    } else if (!drain_dp(&report.list, &report.dp_pending, &report.dp_acked)) {
        report.failed = BAD_DP;
    } else if (!report.code_words || report.code_words > 0x1000 / 4) {
        report.failed = BAD_KERNEL;
    } else {
        for (unsigned i = 0; i < report.code_words; ++i)
            imem[i] = mi_init_probe[i];
        fence();
        check_code();

        if (!(report.failed & BAD_KERNEL))
            for (unsigned visit = 0; visit < VISITS; ++visit)
                for (unsigned i = 0; i < ARMS; ++i) {
                    unsigned arm = visit & 1 ? ARMS - 1 - i : i;
                    measure(&report.row[visit][arm], arm);
                }
        check_code();
    }
    report.after = state();

    if (!idle(report.after) || report.after.mode != LENGTH || report.after.sp_pc != report.before.sp_pc)
        report.failed |= BAD_RESTORE;
    else if (!mi_length_default())
        report.failed |= BAD_LENGTH_MATRIX;
    data_cache_hit_writeback(&report, sizeof report);
    report.ready = 1;
    data_cache_hit_writeback(&report, 16);
    data_cache_hit_writeback(&report, sizeof report);
    accu_probe_capture(PROBE_ID, &report, sizeof report);
    accu_exact(result, report.failed, 0);
}
