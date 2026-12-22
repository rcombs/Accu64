#include "si_word_clock_layout.h"
#include "cpu/count_phase.h"
#include "rdp/rdp_test.h"

#define SIC_TEXT __attribute__((noipa, section(".text.accu64.after_scopes.final.19.si_word_clock")))

enum {
    SIC_MAGIC = 0x53494331, /* SIC1 */
    SIC_PHASES = 6, SIC_COMPACT_PHASES = 2, SIC_VISITS = 2, SIC_AGES = 2,
    SIC_FIRST_AGE = 512, SIC_PIF_QUIET = 8192, SIC_PIF_PERIOD = 48,
    SIC_BAD_SETUP = 1, SIC_BAD_RI = 2, SIC_BAD_CLOCK = 4, SIC_BAD_STATE = 8,
    SIC_BAD_DATA = 16, SIC_BAD_MATCH = 32,
};
enum { SIC_NOP, SIC_STATUS, SIC_DRAM, SIC_MI, SIC_TARGETS };
enum { SIC_IMMEDIATE, SIC_DELAYED, SIC_INDEPENDENT_CLOSE, SIC_USES };

static const uint32_t sic_address[SIC_TARGETS] = {0, 0xa4800018u, 0xa4800000u, 0xa4300008u};
static const uint8_t sic_gaps[] = {0, 1, 2, 3, 4, 8, 16, 32, 48, SIC_MAX_GAP};
enum {
    SIC_GAPS = sizeof sic_gaps / sizeof *sic_gaps,
    SIC_REGISTER_ARMS = SIC_TARGETS * SIC_USES,
    SIC_PIF_ARMS = SIC_AGES * 2 * SIC_GAPS,
    SIC_ROWS = SIC_VISITS * SIC_PHASES * (SIC_REGISTER_ARMS + SIC_PIF_ARMS),
};

struct sic_trace {
    uint32_t pre_status, pre_mi, quiet_start, ri_lo, ri_hi, ri_before, ri_after;
    uint32_t stamp[6], pif_issue[3], pif_close[3];
    uint32_t value, use, independent, pif_value, pif_use, post_status, post_mi;
    uint32_t phase_origin;
};
struct sic_arm { uint32_t target, use, pif, gap, age; };
struct sic_row {
    uint32_t visit, phase, flags;
    struct sic_arm arm;
    struct sic_trace trace;
};
struct sic_packet {
    uint32_t magic, version, profile, complete, expected, flags, stride, elapsed;
    uint32_t code, load, close, pif_load, pif_close, status, mi, dram;
    uint32_t video[3], before[WORDS], after[WORDS];
    uint32_t phase_origin;
    struct sic_row row[SIC_ROWS];
};

#define SIC_LIVE (*(struct sic_trace *)ACCU_SCRATCH(cop1_zero_live))
#define SIC_REPORT (*(struct sic_packet *)ACCU_SCRATCH(probe_packet))

enum {
    ACCU_si_word_clock_code_OFFSET = ACCU_SI_STREAM_CODE_OFFSET,
    ACCU_si_word_clock_code_BYTES = SIC_CODE_BYTES,
};

_Static_assert(sizeof SIC_LIVE == SIC_WORK_BYTES && sizeof SIC_LIVE <= ACCU_cop1_zero_live_BYTES &&
               offsetof(struct sic_trace, stamp) == SIC_OPEN && SIC_CLOSE == SIC_OPEN + 3 * sizeof(uint32_t) &&
               offsetof(struct sic_trace, pif_issue) == SIC_PIF_ISSUE &&
               offsetof(struct sic_trace, pif_close) == SIC_PIF_CLOSE &&
               offsetof(struct sic_trace, post_mi) == SIC_POST_MI &&
               offsetof(struct sic_trace, phase_origin) == SIC_PHASE_ORIGIN &&
               sizeof(struct sic_row) == 140 && offsetof(struct sic_packet, row) == 208 &&
               sizeof SIC_REPORT <= ACCU_probe_packet_BYTES, "SIC1 worker and packet layout");
ACCU_SCRATCH_CHECK(si_word_clock_code, SIC_CODE_BYTES, 32);
ACCU_SCRATCH_BEFORE(cop1_zero_live, si_word_clock_code);
ACCU_SCRATCH_BEFORE(si_word_clock_code, probe_packet);

extern const uint32_t sic_image[], sic_end[], sic_load[], sic_first[], sic_second[];
extern const uint32_t sic_route[], sic_gap[], sic_opcodes[], sic_close[], sic_pif_load[], sic_pif_close[];
typedef void sic_runner(struct sic_trace *, uint32_t, uint32_t, uint32_t);

static struct sic_arm sic_schedule(unsigned index)
{
    if (index < SIC_REGISTER_ARMS)
        return (struct sic_arm){.target = index / SIC_USES, .use = index % SIC_USES, .age = SIC_FIRST_AGE};
    index -= SIC_REGISTER_ARMS;
    return (struct sic_arm){.target = index / SIC_GAPS % 2, .use = SIC_IMMEDIATE, .pif = 1,
                            .gap = sic_gaps[index % SIC_GAPS], .age = SIC_FIRST_AGE + 69 * (index / (2 * SIC_GAPS))};
}

static void sic_install(const struct sic_arm *arm, unsigned bytes)
{
    uint32_t image[SIC_CODE_BYTES / 4];
    memcpy(image, sic_image, bytes);
    if (arm->target != SIC_NOP)
        image[sic_load - sic_image] = sic_opcodes[0];
    image[sic_first - sic_image] = sic_opcodes[arm->use == SIC_IMMEDIATE ? 1 : 2];
    image[sic_second - sic_image] = arm->use == SIC_INDEPENDENT_CLOSE ? 0 :
                                   sic_opcodes[arm->use == SIC_IMMEDIATE ? 2 : 1];
    if (arm->pif) {
        image[sic_route - sic_image] = 0;
        image[sic_gap - sic_image] -= arm->gap;
    }
    accu_install_code(ACCU_SCRATCH(si_word_clock_code), image, bytes);
}

static unsigned sic_half(const uint32_t *count)
{
    return count[1] - count[0] - 1;
}

static uint32_t sic_check(const struct sic_packet *p, const struct sic_row *r)
{
    const struct sic_trace *const w = &r->trace;
    if (!sil_idle(w->pre_status, w->pre_mi))
        return SIC_BAD_SETUP;
    const uint32_t status_mask = SI_BUSY | SI_INTERRUPT | SI_ERROR;
    uint32_t bad = 0;
    if (!sil_idle(w->post_status, w->post_mi) || ((w->pre_status ^ p->status) & status_mask) ||
        ((w->post_status ^ p->status) & status_mask) || w->pre_mi != p->mi || w->post_mi != p->mi)
        bad |= SIC_BAD_STATE;
    const uint32_t age = w->stamp[2] - w->ri_hi;
    if ((!w->ri_lo && !w->ri_hi) || (w->ri_before & 0x30000) != 0x30000 ||
        ((w->ri_before ^ w->ri_after) & ~0x10000u) || w->ri_hi - w->ri_lo > 128 ||
        age < r->arm.age || age > r->arm.age + 96)
        bad |= SIC_BAD_RI;
    uint32_t clocks;
    if (!accu_count_phase_cycles(w->stamp, &clocks) || clocks > 256 ||
        2 * ((w->stamp[2] - p->phase_origin) % 3) + sic_half(w->stamp) != r->phase)
        bad |= SIC_BAD_CLOCK;
    const uint32_t value[] = {0, w->pre_status, p->dram, w->pre_mi};
    if (w->value != value[r->arm.target] || w->independent != 1 ||
        w->use != (r->arm.use == SIC_INDEPENDENT_CLOSE ? 0 : w->value & 0xffffu))
        bad |= SIC_BAD_DATA;
    if (r->arm.pif) {
        if (w->stamp[2] - w->quiet_start < SIC_PIF_QUIET || sic_half(w->pif_issue) > 1 ||
            sic_half(w->pif_close) > 1 || w->pif_issue[2] - w->pif_issue[0] != 3 ||
            w->pif_close[2] - w->pif_close[0] != 3 || w->pif_close[0] - w->pif_issue[2] > 8192)
            bad |= SIC_BAD_CLOCK;
        if (w->pif_value != p->before[WORDS - 1] || w->pif_use != (w->pif_value & 0xffffu))
            bad |= SIC_BAD_DATA;
    }
    return bad;
}

static const struct sic_row *sic_cell(const struct sic_packet *p, unsigned arms, unsigned phases,
                                      unsigned visit, unsigned arm, unsigned phase)
{
    const unsigned visits = arms * phases;
    const unsigned cell = arm * phases + phase;
    return &p->row[visit * visits + (visit ? visits - 1 - cell : cell)];
}

static bool sic_matched(const struct sic_row *const *rows, unsigned count)
{
    uint32_t lower = 0, upper = UINT32_MAX;
    for (unsigned i = 0; i < count; ++i) {
        const struct sic_trace *const t = &rows[i]->trace;
        if (rows[i]->phase != rows[0]->phase || t->ri_before != rows[0]->trace.ri_before)
            return false;
        const uint32_t lo = t->stamp[2] - t->ri_hi;
        const uint32_t hi = t->stamp[2] - t->ri_lo;
        if (lower < lo)
            lower = lo;
        if (upper > hi)
            upper = hi;
    }
    return lower <= upper;
}

static void sic_match_matrix(struct sic_packet *p, unsigned arms, unsigned phases)
{
    for (unsigned visit = 0; visit < SIC_VISITS; ++visit)
        for (unsigned phase = 0; phase < phases; ++phase) {
            const struct sic_row *regs[SIC_REGISTER_ARMS];
            for (unsigned slot = 0; slot < SIC_REGISTER_ARMS; ++slot)
                regs[slot] = sic_cell(p, arms, phases, visit, slot, phase);
            if (!sic_matched(regs, SIC_REGISTER_ARMS))
                p->flags |= SIC_BAD_MATCH;
            for (unsigned i = SIC_REGISTER_ARMS; i < arms; i += 2 * SIC_GAPS)
                for (unsigned gap = 0; gap < SIC_GAPS; ++gap) {
                    const struct sic_row *const pair[] = {
                        sic_cell(p, arms, phases, visit, i + gap, phase),
                        sic_cell(p, arms, phases, visit, i + SIC_GAPS + gap, phase),
                    };
                    if (!sic_matched(pair, 2))
                        p->flags |= SIC_BAD_MATCH;
                }
        }
}

static void sic_grade(struct accu_result *result, const struct sic_packet *p)
{
    /* Six issue phases on NTSC. The second issue slot hides one CPU
       clock of load-use delay in both SI registers and MI_INTR. */
    const uint32_t *anchor = NULL;
    for (unsigned i = 0; i < p->complete; ++i) {
        const struct sic_row *const r = &p->row[i];
        const struct sic_trace *const t = &r->trace;
        const unsigned phase = r->phase % 3;
        const int base[SIC_TARGETS] = {4, 25 + (phase == 0), 25 + (phase == 0), 14 + (phase != 1)};
        const int expected = base[r->arm.target] + (r->arm.target != SIC_NOP && r->arm.use == SIC_IMMEDIATE);
        uint32_t clocks = 0;
        (void)accu_count_phase_cycles(t->stamp, &clocks);
        accu_timing_check(result, clocks, expected, expected);
        if (!r->arm.pif)
            continue;

        /* The first return establishes the absolute phase for this
           run. Score the spacing to issue and the return residue
           independently of the number of elapsed service periods. */
        const int gap = 2 * (t->pif_issue[2] - t->stamp[5]) + sic_half(t->pif_issue) - sic_half(t->stamp + 3);
        accu_timing_check(result, gap, 11 + r->arm.gap, 11 + r->arm.gap);
        if (!anchor)
            anchor = t->pif_close;
        const uint32_t ticks = (t->pif_close[0] - anchor[0]) % SIC_PIF_PERIOD;
        int residue = (2 * ticks + sic_half(t->pif_close) + 2 * SIC_PIF_PERIOD - sic_half(anchor)) % (2 * SIC_PIF_PERIOD);
        if (residue > SIC_PIF_PERIOD)
            residue -= 2 * SIC_PIF_PERIOD;
        accu_timing_check(result, residue, 0, 0);
    }
}

static SIC_TEXT void sic_run(struct accu_result *result, bool full)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    const unsigned arms = full ? SIC_REGISTER_ARMS + SIC_PIF_ARMS : SIC_REGISTER_ARMS;
    const unsigned phases = full ? SIC_PHASES : SIC_COMPACT_PHASES;
    struct sic_packet *const p = &SIC_REPORT;
    const unsigned bytes = 4 * (sic_end - sic_image);
    *p = (struct sic_packet){
        .magic = SIC_MAGIC, .version = 2, .stride = sizeof(struct sic_row), .profile = full,
        .expected = SIC_VISITS * arms * phases, .elapsed = count_now(), .code = SIC_CODE,
        .load = SIC_CODE + 4 * (sic_load - sic_image), .close = SIC_CODE + 4 * (sic_close - sic_image),
        .pif_load = SIC_CODE + 4 * (sic_pif_load - sic_image), .pif_close = SIC_CODE + 4 * (sic_pif_close - sic_image),
    };
    accu_probe_save_video();
    accu_on_cleanup(accu_probe_restore_video);
    /* CP0 Count is writable independently of the RCP. Resolve the
       clock relationship before warming the SIC image and taking any stamps. */
    if (bytes > SIC_CODE_BYTES || !accu_probe_quiet_ntsc_video() || accu_refresh_devices_busy() ||
        !accu_rdp_entry_phase(&p->phase_origin)) {
        p->flags = SIC_BAD_SETUP;
        goto finish;
    }
    const volatile uint32_t *const video = (void *)0xa4400000u;
    p->video[0] = video[0];
    p->video[1] = video[9];
    p->video[2] = video[10];
    p->status = si[SI_STATUS];
    p->mi = *mi_irq;
    p->dram = si[SI_DRAM];
    if (!sil_idle(p->status, p->mi) || p->video[0] || p->video[1] || p->video[2] != 0x03ff0000) {
        p->flags = SIC_BAD_SETUP;
        goto finish;
    }
    if (full)
        for (unsigned i = 0; i < WORDS; ++i)
            p->before[i] = pif_ram[i];

    for (unsigned visit = 0; visit < SIC_VISITS; ++visit)
        for (unsigned slot = 0; slot < arms * phases; ++slot) {
            const unsigned cell = visit ? arms * phases - 1 - slot : slot;
            const struct sic_arm arm = sic_schedule(cell / phases);
            if (slot % phases == 0)
                sic_install(&arm, bytes);
            struct sic_row *const r = &p->row[p->complete++];
            *r = (struct sic_row){.visit = visit, .phase = cell % phases * (SIC_PHASES / phases), .arm = arm};
            SIC_LIVE = (struct sic_trace){.phase_origin = p->phase_origin};
            ((sic_runner *)ACCU_SCRATCH(si_word_clock_code))(&SIC_LIVE, sic_address[arm.target],
                                                            arm.age << 16 | (arm.pif ? SIC_PIF_QUIET : 0), r->phase);
            r->trace = SIC_LIVE;
            r->flags = sic_check(p, r);
            p->flags |= r->flags;
            if (r->flags & (SIC_BAD_SETUP | SIC_BAD_RI | SIC_BAD_STATE))
                goto finish;
        }
    if (full)
        for (unsigned i = 0; i < WORDS; ++i) {
            p->after[i] = pif_ram[i];
            if (p->after[i] != p->before[i])
                p->flags |= SIC_BAD_DATA;
        }
    if (accu_refresh_devices_busy() || !sil_idle(si[SI_STATUS], *mi_irq) ||
        *mi_irq != p->mi || si[SI_DRAM] != p->dram || video[0] || video[9] || video[10] != p->video[2])
        p->flags |= SIC_BAD_STATE;
    if (!p->flags)
        sic_match_matrix(p, arms, phases);
finish:
    p->elapsed = count_now() - p->elapsed;
    accu_exact(result, p->flags, 0);
    if (!p->flags)
        sic_grade(result, p);
    accu_probe_capture(full ? SI_COMPLETION_OWNER : SIC_ID, p,
                       offsetof(struct sic_packet, row) + p->complete * sizeof(struct sic_row));
}

static void sic_compact(struct accu_result *result) { sic_run(result, false); }
