#include "rdram_fixtures.h"
#include "probe_capture.h"
#include "probe_devices.h"
#include "rdp/rdp_test.h"
#include "sp_read_residue_layout.h"

#include <rdk.h>

enum {
    MAGIC = 0x53505231, VISITS = 4, PHASES = 6, CASES = 10,
    TABLE = 0x100, STEPS = 32, FULL = 5, BUSY = 6,
    BAD_SETUP = 1, BAD_DATA = 2, BAD_PHASE = 4, BAD_DEVICE = 8, BAD_TIMING = 16,
    RESIDUES = 3, PAIR_SHAM = 4, TRAIN_SHAM = 7, FIRST_TRAIN = 8,
    BAD_REFRESH = 32, RI_BANK = 0x10000, RI_ENABLE = 0x20000,
};

#define DMEM_WORD UINT32_C(0x13572468)
#define IMEM_WORD UINT32_C(0xe6b4283d)
#define GUARD UINT32_C(0x4ae671cb)

static volatile uint32_t *const banks[] = {(void *)0xa4000000u, (void *)0xa4001000u};
static volatile const uint32_t *const sp = (void *)0xa4040000u, *const pc = (void *)0xa4080000u;
static volatile const uint32_t *const vi = (void *)0xa4400000u, *const ai = (void *)0xa4500000u;
static volatile const uint32_t *const si = (void *)0xa4800018u, *const pi = (void *)0xa4600010u;
static volatile const uint32_t *const ri = (void *)0xa4700010u;

extern const uint32_t accu_sp_read_phase_one[], accu_sp_read_phase_pair[], accu_sp_read_phase_train[];
extern const uint32_t accu_sp_read_phase_pair_sham[], accu_sp_read_phase_train_sham[];

struct stamps {
    uint32_t early, open, close, tail, first, last, selector;
    uint32_t origin, age, warm, close_tail, edge[2], ri[2], done;
};
extern void accu_sp_read_phase_measure(uint32_t, unsigned, const uint32_t *, struct stamps *);

struct device_state {
    uint32_t sp, full, busy, pc, dp_status, dp_end, dp_current, mi;
    uint32_t vi_control, h_start, v_start, ai_len, ai_status, pi, si, refresh;
};
struct row {
    uint32_t visit, arm, requested, address;
    struct stamps sample;
};
struct phase_report {
    uint32_t magic, version, ready, failed, complete, tv, prime_end;
    struct device_state before, after;
    struct row rows[VISITS * CASES * PHASES];
};
#define report (*(struct phase_report *)ACCU_SCRATCH(probe_packet))
_Static_assert(offsetof(struct stamps, origin) == SPRL_ORIGIN && offsetof(struct stamps, edge) == SPRL_EDGE &&
               offsetof(struct stamps, done) == SPRL_DONE && sizeof(struct row) == 80 &&
               offsetof(struct phase_report, rows) == 156 &&
               sizeof report <= ACCU_probe_packet_BYTES, "SP read phase packet layout");

static const struct {
    uint32_t address, first, last;
    const uint32_t *body;
} cases[CASES] = {
    {0xa4040010, 0, 0, accu_sp_read_phase_one},
    {0xa4040018, 0, 0, accu_sp_read_phase_one},
    {0xa4000000, DMEM_WORD, DMEM_WORD, accu_sp_read_phase_one},
    {0xa4001000, IMEM_WORD, IMEM_WORD, accu_sp_read_phase_one},
    {0xa4000000 + TABLE, 4, 8, accu_sp_read_phase_pair_sham},
    {0xa4000000 + TABLE, 4, 8, accu_sp_read_phase_pair},
    {0xa4001000 + TABLE, 4, 8, accu_sp_read_phase_pair},
    {0xa4000000 + TABLE, 4, STEPS * 4, accu_sp_read_phase_train_sham},
    {0xa4000000 + TABLE, 4, STEPS * 4, accu_sp_read_phase_train},
    {0xa4001000 + TABLE, 4, STEPS * 4, accu_sp_read_phase_train},
};

static struct device_state snapshot(void)
{
    return (struct device_state){sp[4], sp[FULL], sp[BUSY], *pc, dpc[DPC_STATUS], dpc[DPC_END],
                                 dpc[DPC_CURRENT], *mi_interrupt, vi[0], vi[9], vi[10],
                                 ai[1], ai[3], *pi, *si, *ri};
}

static bool quiet(struct device_state s, uint32_t prime_end)
{
    return (s.sp & 13) == 1 && !s.full && !s.busy && !(s.dp_status & (DPC_BUSY | 0x20 | 7)) &&
           s.dp_end == prime_end && s.dp_current == s.dp_end && !(s.mi & 0x37) &&
           !(s.vi_control & 3) && !s.h_start && s.v_start == 0x03ff0000 &&
           !s.ai_len && !(s.ai_status & 0xc0000000u) && !((s.pi | s.si) & 3);
}

static bool prime(uint32_t *end)
{
    uint32_t *const cmd = accu_copy_commands;
    cmd[0] = 0xe9000000;
    cmd[1] = 0;
    data_cache_hit_writeback(cmd, 8);
    const uint32_t start = PhysicalAddr(cmd);
    *end = start + 8;
    dpc[DPC_START] = start;
    dpc[DPC_END] = *end;
    if (!accu_rdp_wait_dp())
        return false;
    *mi_mode = 0x800;
    return true;
}

static void seed(void)
{
    for (unsigned bank = 0; bank < 2; ++bank) {
        volatile uint32_t *const words = banks[bank];
        words[0] = bank ? IMEM_WORD : DMEM_WORD;
        words[1] = GUARD;
        words[TABLE / 4 - 1] = GUARD;
        for (unsigned i = 0; i < STEPS; ++i)
            words[TABLE / 4 + i] = (i + 1) * 4;
        words[TABLE / 4 + STEPS] = GUARD;
    }
    __asm__ volatile("sync" ::: "memory");
}

static bool intact(void)
{
    for (unsigned bank = 0; bank < 2; ++bank) {
        volatile const uint32_t *const words = banks[bank];
        if (words[0] != (bank ? IMEM_WORD : DMEM_WORD) || words[1] != GUARD ||
            words[TABLE / 4 - 1] != GUARD || words[TABLE / 4 + STEPS] != GUARD)
            return false;
        for (unsigned i = 0; i < STEPS; ++i)
            if (words[TABLE / 4 + i] != (i + 1) * 4)
                return false;
    }
    return true;
}

static void measure(uint32_t origin)
{
    for (unsigned visit = 0; visit < VISITS; ++visit) {
        for (unsigned i = 0; i < CASES * PHASES; ++i) {
            const unsigned slot = visit & 1 ? CASES * PHASES - 1 - i : i;
            const unsigned arm = slot / PHASES, phase = slot % PHASES;
            struct row *const r = &report.rows[report.complete++];
            *r = (struct row){visit, arm, phase, cases[arm].address, {.origin = origin, .age = SPRR_BANK_AGE}};
            accu_sp_read_phase_measure(r->address, phase, cases[arm].body, &r->sample);
            const uint32_t first = arm == 0 ? report.before.sp : cases[arm].first;
            const uint32_t last = arm == 0 ? report.before.sp : cases[arm].last;
            if (r->sample.first != first || r->sample.last != last)
                report.failed |= BAD_DATA;
            const struct stamps *s = &r->sample;
            const uint32_t pre = s->open - s->early;
            const uint32_t close_half = s->tail - s->close;
            if (!s->done || s->selector != ((phase & 1) << 8 | phase / 2) ||
                pre < 2 || pre > 3 || s->open - s->warm != 4 || close_half > 1 ||
                s->close_tail - s->close != 1 + close_half ||
                2 * ((s->open - origin) % RESIDUES) + 3 - pre != phase ||
                !((uint32_t)(s->close - s->open)) || s->close - s->open > 2048)
                report.failed |= BAD_PHASE;
            if (s->edge[1] - s->edge[0] > 96 || s->open - s->edge[1] < s->age ||
                s->open - s->edge[0] > s->age + 128 || (s->ri[0] & (RI_BANK | RI_ENABLE)) != (RI_BANK | RI_ENABLE) ||
                s->ri[0] != s->ri[1])
                report.failed |= BAD_REFRESH;
        }
    }
}

static unsigned elapsed_cpu(const struct stamps *s, unsigned half)
{
    return 2 * (s->close - s->open) + (s->tail - s->close) - half;
}

/* Short probes keep their exact cycle cost at the DPC-relative phase.
 * Score the train floor on each visit and retain every slower sample. */
__attribute__((cold, noinline)) static bool timing_matches(void)
{
    static const uint16_t short_cycles[CASES] = {26, 26, 32, 32, 8, 62, 62, 98, 962, 962};
    bool matches = true;
    for (unsigned i = 0; i < report.complete; ++i) {
        const struct row *const r = &report.rows[i];
        const struct stamps *const s = &r->sample;
        const bool variable = r->arm != PAIR_SHAM && r->arm != TRAIN_SHAM;
        const unsigned expected = short_cycles[r->arm] + (r->requested % RESIDUES == 2 && variable);
        const unsigned clocks = elapsed_cpu(s, 3 - (s->open - s->early));
        matches &= r->arm < FIRST_TRAIN ? accu_timing_in_range(clocks, expected, expected) :
                                        accu_timing_at_least(clocks, expected);
    }
    return matches;
}

void accu_sp_read_phase(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_rdp_sp_video(result))
        return;
    memset(&report, 0, sizeof report);
    report.magic = MAGIC;
    report.version = 2;
    report.tv = get_tv_type();
    uint32_t origin;
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    if (!accu_probe_quiet_ntsc_video() || !prime(&report.prime_end) || !accu_rdp_entry_phase(&origin))
        report.failed = BAD_SETUP;
    else {
        seed();
        report.before = snapshot();
        if (!quiet(report.before, report.prime_end))
            report.failed = BAD_DEVICE;
        else {
            measure(origin);
            report.after = snapshot();
            if (!quiet(report.after, report.prime_end) || report.before.pc != report.after.pc ||
                (report.before.refresh ^ report.after.refresh) & ~0x10000u)
                report.failed |= BAD_DEVICE;
            if (!intact())
                report.failed |= BAD_DATA;
            if ((!report.failed && !timing_matches()))
                report.failed |= BAD_TIMING;
        }
    }
    report.ready = 1;
    data_cache_hit_writeback(&report, sizeof report);
    accu_probe_capture(ACCU_SP_CPU_ISSUER, &report, sizeof report);
    accu_exact_scored(result, report.failed, BAD_TIMING);
}

#include "sp_read_residue.inc"
