#include "count_phase.h"
#include "llsc_failure_layout.h"
#include "probe_capture.h"
#include "probe_devices.h"
#include "refresh.h"
#include "scratch_code.h"
#include "test_policy.h"

enum { SCF_ID = 1643, SCF_MAGIC = 0x53434631 }; /* SCF1 */
enum { SCF_SHAM, SCF_FAIL, SCF_LOAD_SHAM, SCF_LOAD_FAIL, SCF_LOAD_SW, SCF_MODES };
enum {
    SCF_VISITS = 2, SCF_PHASES = 6, SCF_COMPACT_PHASES = 2,
    SCF_ARMS = 2 * SCF_MODES, SCF_ROWS = SCF_VISITS * SCF_PHASES * SCF_ARMS,
    SCF_AGE = 384, SCF_ENABLE = 1u << 17, SCF_BANK = 1u << 16,
    SCF_BAD_SETUP = 1, SCF_BAD_ANCHOR = 2, SCF_BAD_COUNT = 4, SCF_BAD_TAG = 8, SCF_BAD_DATA = 16,
    SCF_BAD_TIMING = 32,
};
#define SCF_VALUE 0x89abcdefu
#define SCF_LIVE (*(struct scf_trace *)(uintptr_t)SCF_TRACE)
#define SCF_CP0 (*(struct scf_cp0 *)(uintptr_t)SCF_SAVED)
#define SCF_PACKET (*(struct scf_packet *)ACCU_SCRATCH(probe_packet))

struct scf_trace {
    uint32_t origin, counts[9], reserved, result_at, result, address, load, link;
    uint32_t lladdr[2], tags[2], edge[2], gate, ri_close, prime, backing, done;
};
struct scf_cp0 {
    uint32_t lladdr, epc, taglo, taghi;
};
struct scf_row {
    uint32_t visit, phase, mode, hot, flags, cycles, follow, ri_before;
    struct scf_trace sample;
};
struct scf_packet {
    uint32_t magic, version, argument, stride, count, expected, flags, elapsed;
    uint32_t code, op, load, target, primer, value, written;
    uint32_t ri[2], vi[6], origin;
    struct scf_row rows[SCF_ROWS];
};

_Static_assert(sizeof(struct scf_trace) == SCF_LIVE_BYTES &&
               offsetof(struct scf_trace, result_at) == SCF_RESULT_AT &&
               offsetof(struct scf_trace, lladdr) == SCF_LLADDR &&
               offsetof(struct scf_trace, done) == SCF_DONE &&
               sizeof(struct scf_row) == 140 && offsetof(struct scf_packet, rows) == 96 &&
               sizeof(struct scf_packet) <= ACCU_probe_packet_BYTES, "SCF1 trace and packet layout");
_Static_assert(SCF_CODE >= ACCU_SCRATCH_BASE && SCF_CODE + SCF_LIMIT < SCF_TRACE &&
               SCF_TRACE + sizeof(struct scf_trace) <= SCF_SAVED &&
               SCF_TARGET + 32 < SCF_CODE && (SCF_TARGET & 0x1fff) + 32 <= (SCF_TRACE & 0x1fff) &&
               ((SCF_TARGET ^ SCF_PRIMER) & 0x1ffff800) == 0 &&
               ((SCF_TARGET ^ SCF_PRIMER) & 0x1ff0) != 0, "SCF1 disjoint code, data and live cache indices");

extern const uint32_t scf_runner[], scf_runner_end[], scf_op[], scf_load_slot[];
extern const uint32_t scf_sham[], scf_sc[], scf_sw[], scf_lw[];
static volatile uint32_t *const scf_vi = (void *)0xa4400000;
static volatile const uint32_t *const scf_refresh = (void *)0xa4700010;
static const uint32_t scf_nop = 0;

static uint32_t scf_seed(int word)
{
    return word ? 0x2cc5a06fu ^ ((uint32_t)word * 0x53u) : SCF_VALUE;
}

static void scf_restore(void)
{
    const struct scf_cp0 saved = SCF_CP0;
    __asm__ volatile("mtc0 %0,$17; mtc0 %1,$14; mtc0 %2,$28; mtc0 %3,$29; nop; nop; nop"
                     :: "r"(saved.lladdr), "r"(saved.epc), "r"(saved.taglo), "r"(saved.taghi)
                     : "memory");
    accu_probe_restore_video();
}

static void scf_capture(struct accu_result *r)
{
    (void)r;
    struct scf_packet *const p = &SCF_PACKET;
    p->elapsed = TICKS_READ() - p->elapsed;
    accu_probe_capture(SCF_ID, p, offsetof(struct scf_packet, rows) + p->count * sizeof p->rows[0]);
}

static unsigned scf_check(struct scf_row *r, const volatile uint32_t *backing)
{
    const struct scf_trace *const t = &r->sample;
    if (!t->done)
        return SCF_BAD_ANCHOR;
    unsigned flags = 0;
    const uint32_t *const c = t->counts;
    const uint32_t age = c[2] - t->edge[1];
    if (!(t->edge[1] - t->edge[0]) || t->edge[1] - t->edge[0] > 96 ||
        t->gate != t->edge[1] + SCF_AGE || age < SCF_AGE || age > SCF_AGE + 64 ||
        (t->ri_close & (SCF_ENABLE | SCF_BANK)) != (SCF_ENABLE | SCF_BANK) ||
        ((r->ri_before ^ t->ri_close) & ~SCF_BANK) || c[8] - t->edge[0] >= 1600)
        flags |= SCF_BAD_ANCHOR;

    uint32_t ready = c[4] - c[3], close = c[7] - c[6], follow = c[6] - c[5];
    if (!accu_count_phase_cycles(c, &r->cycles) || ready < 1 || ready > 2 || close < 1 || close > 2 ||
        c[8] - c[6] != 3 || !follow || follow > 128 ||
        (2 * ((c[2] - t->origin) % 3) + c[1] - c[0] - 1) % 6 != r->phase ||
        t->result_at - c[2] > c[3] - c[2])
        flags |= SCF_BAD_COUNT;
    else
        r->follow = 2 * follow + close - ready;

    const uint32_t tag_mask = 0xffffffc0u, valid = ((SCF_TARGET & 0x1ffff000u) >> 4) | 0xc0;
    if (r->hot ? (t->tags[0] & tag_mask) != valid : (t->tags[0] & 0xc0))
        flags |= SCF_BAD_TAG;
    const bool expect_valid = r->hot || r->mode >= SCF_LOAD_SHAM;
    if (expect_valid ? (t->tags[1] & tag_mask) != valid : (t->tags[1] & 0xc0))
        flags |= SCF_BAD_TAG;
    const uint32_t lladdr = (SCF_TARGET & 0x1fffffffu) >> 4;
    const uint32_t written = r->mode == SCF_LOAD_SW ? SCF_WRITTEN : SCF_VALUE;
    if (t->result || t->address != SCF_TARGET || t->link != SCF_VALUE ||
        t->lladdr[0] != lladdr || t->lladdr[1] != lladdr ||
        t->prime != scf_seed(32) || t->backing != SCF_VALUE ||
        t->load != (r->mode >= SCF_LOAD_SHAM ? written : 0))
        flags |= SCF_BAD_DATA;
    for (int i = -4; i < 8; ++i)
        if (backing[i] != (i ? scf_seed(i) : written))
            flags |= SCF_BAD_DATA;
    if (!(flags & SCF_BAD_COUNT)) {
        /* The control reaches the same dependent address consumer in five CPU
           clocks on both cache states. A real SW can stall for its allocation. */
        if ((r->hot || r->mode != SCF_LOAD_SW) && !accu_timing_in_range(r->cycles, 5, 5))
            flags |= SCF_BAD_TIMING;
        if (r->mode < SCF_LOAD_SHAM) {
            if (!accu_timing_in_range(r->follow, 3, 3))
                flags |= SCF_BAD_TIMING;
        } else if (r->hot || r->mode == SCF_LOAD_SW) {
            if (!accu_timing_in_range(r->follow, 4, 4))
                flags |= SCF_BAD_TIMING;
        } else if (!accu_timing_at_least(r->follow, 5)) {
            /* The cold LW still pays a miss. Preserve its absolute duration as
               a measurement because it also includes RDRAM service. */
            flags |= SCF_BAD_TIMING;
        }
    }
    return flags;
}

static void scf_measure(struct scf_row *r, unsigned visit, unsigned phase, unsigned arm)
{
    *r = (struct scf_row){.visit = visit, .phase = phase, .mode = arm / 2, .hot = arm % 2};
    const uint32_t *op = r->mode == SCF_LOAD_SW ? scf_sw :
                         r->mode == SCF_FAIL || r->mode == SCF_LOAD_FAIL ? scf_sc : scf_sham;
    accu_install_code((void *)(uintptr_t)SCF_PACKET.op, op, sizeof *op);
    accu_install_code((void *)(uintptr_t)SCF_PACKET.load,
                      r->mode >= SCF_LOAD_SHAM ? scf_lw : &scf_nop, sizeof scf_nop);
    data_cache_hit_writeback_invalidate((void *)(SCF_TARGET - 16), 48);
    volatile uint32_t *const backing = (void *)(SCF_TARGET | 0x20000000u);
    for (int i = -4; i < 8; ++i)
        backing[i] = scf_seed(i);
    __asm__ volatile("sync" ::: "memory");
    SCF_LIVE = (struct scf_trace){.origin = SCF_PACKET.origin};
    r->ri_before = *scf_refresh;
    typedef void (*runner)(struct scf_trace *, unsigned, unsigned, unsigned);
    ((runner)SCF_CODE)(&SCF_LIVE, r->hot * SCF_HOT | (r->mode == SCF_LOAD_SW ? SCF_SW : 0), SCF_AGE, phase);
    r->sample = SCF_LIVE;
    r->flags = scf_check(r, backing);
}

static void scf_test(struct accu_result *r, unsigned argument)
{
    if (get_tv_type() != TV_NTSC || (C0_STATUS() & 6)) {
        if (argument)
            accu_skip(r, get_tv_type() != TV_NTSC ? ACCU_SKIP_TV_REGION : ACCU_SKIP_BOOT_DEVICE_STATE);
        return;
    }
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    struct scf_cp0 saved;
    __asm__ volatile("mfc0 %0,$17; mfc0 %1,$14; mfc0 %2,$28; mfc0 %3,$29"
                     : "=r"(saved.lladdr), "=r"(saved.epc), "=r"(saved.taglo), "=r"(saved.taghi));
    SCF_CP0 = saved;
    accu_probe_save_video();
    accu_on_cleanup(scf_restore);
    accu_after_cleanup(scf_capture);

    struct scf_packet *const p = &SCF_PACKET;
    memset(p, 0, offsetof(struct scf_packet, rows));
    const unsigned phases = argument ? SCF_PHASES : SCF_COMPACT_PHASES;
    p->magic = SCF_MAGIC;
    p->version = 1;
    p->argument = argument;
    p->stride = sizeof(struct scf_row);
    p->expected = SCF_VISITS * phases * SCF_ARMS;
    p->code = SCF_CODE;
    p->op = SCF_CODE + ((uintptr_t)scf_op - (uintptr_t)scf_runner);
    p->load = SCF_CODE + ((uintptr_t)scf_load_slot - (uintptr_t)scf_runner);
    p->target = SCF_TARGET;
    p->primer = SCF_PRIMER;
    p->value = SCF_VALUE;
    p->written = SCF_WRITTEN;
    p->origin = TICKS_READ();
    p->elapsed = p->origin;
    p->ri[0] = *scf_refresh;
    if (accu_refresh_devices_busy() || !(p->ri[0] & SCF_ENABLE)) {
        p->flags |= SCF_BAD_SETUP;
        goto done;
    }
    scf_vi[0] = 0;
    scf_vi[5] = 0x03e52239;
    scf_vi[6] = 525;
    scf_vi[7] = 2047;
    scf_vi[8] = 0x0c150c15;
    if (!accu_probe_quiet_video()) {
        p->flags |= SCF_BAD_SETUP;
        goto done;
    }
    p->vi[0] = scf_vi[0];
    p->vi[1] = scf_vi[9];
    p->vi[2] = scf_vi[10];
    p->vi[3] = scf_vi[7];
    p->vi[4] = scf_vi[6];
    p->vi[5] = scf_vi[8];
    const size_t bytes = (uintptr_t)scf_runner_end - (uintptr_t)scf_runner;
    if (bytes > SCF_LIMIT || p->vi[0] || p->vi[1] || p->vi[2] != 0x03ff0000 || p->vi[3] != 2047) {
        p->flags |= SCF_BAD_SETUP;
        goto done;
    }
    accu_install_code((void *)SCF_CODE, scf_runner, bytes);
    data_cache_hit_writeback_invalidate(CachedAddr((void *)SCF_PRIMER), 4);
    *(volatile uint32_t *)SCF_PRIMER = scf_seed(32);
    for (unsigned pass = 0; pass < SCF_VISITS; ++pass) {
        const unsigned visit = pass ^ (argument == 2);
        for (unsigned i = 0; i < phases * SCF_ARMS; ++i) {
            const unsigned cell = visit ? phases * SCF_ARMS - 1 - i : i;
            struct scf_row *const row = &p->rows[p->count++];
            scf_measure(row, visit, (cell / SCF_ARMS) * (argument ? 1 : 3), cell % SCF_ARMS);
            p->flags |= row->flags;
            if (row->flags & SCF_BAD_ANCHOR)
                goto done;
        }
    }
done:
    p->ri[1] = *scf_refresh;
    if (p->count != p->expected || ((p->ri[0] ^ p->ri[1]) & ~SCF_BANK) || accu_refresh_devices_busy())
        p->flags |= SCF_BAD_SETUP;
    accu_exact_scored(r, p->flags, SCF_BAD_TIMING);
}

static const struct accu_parameter_range scf_ranges[] = {
    {1, 1, 1, "Failed SC and allocation controls, six phases"},
    {2, 2, 1, "Failed SC and allocation controls, reverse first"},
};
static const struct accu_parameters scf_parameters = {
    .ranges = scf_ranges, .range_count = sizeof scf_ranges / sizeof *scf_ranges,
};
const struct accu_test_meta accu_meta_1643 = {.parameters = &scf_parameters};
