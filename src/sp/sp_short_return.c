#include "accu64.h"
#include "cpu/count_phase.h"
#include "fault.h"
#include "memory/pif_zero_fetch_trace.h"
#include "probe_capture.h"
#include "probe_devices.h"
#include "rdp/rdp_vi.h"
#include "report.h"
#include "scratch_code.h"
#include "sp_short_return_layout.h"
#include "test_policy.h"

#include <rdk.h>
#include <string.h>

enum {
    SSRT_DMEM_ID = 4179, SSRT_IMEM_ID = 4180, SSRT_MAGIC = 0x53535231, /* SSR1 */
    SSRT_BANK_CODE = 0x800, SSRT_DMEM = 0xa4000000u, SSRT_IMEM = 0xa4001000u,
    SSRT_PHASES = 6, SSRT_ARMS = 8, SSRT_CELLS = SSRT_PHASES * SSRT_ARMS, SSRT_ROWS = 2 * SSRT_CELLS,
    SSRT_USEFUL = 1, SSRT_LONG = 2, SSRT_RESIDENT = 4,
    SSRT_LEFT = 0x72b314d9, SSRT_RIGHT = 0x96fc217b,
    SSRT_MI_SI = 2, SSRT_MI_VI = 8, SSRT_RI_BANK = 0x10000,
    SSRT_RI_ENABLE = 0x20000, SSRT_VI_IRQ_PARKED = 1023,
    SSRT_LINE_COUNT = 2979, SSRT_LINE_MARGIN = 96, SSRT_LINE_WINDOW = 16,
    SSRT_BAD_SETUP = 1, SSRT_BAD_STATE = 2, SSRT_BAD_TAPS = 4, SSRT_BAD_VALUE = 8,
    SSRT_BAD_TIME = 16, SSRT_BAD_RESTORE = 32,
};
static const uint16_t leads[] = {1152, 640};

struct ssrt_trace {
    struct pzf_trace pzf;
    uint32_t link, cpu_status;
};
struct ssrt_row {
    uint32_t phase, realized, arm, lead, flags, target, ri_before, ri_after, clocks;
    struct ssrt_trace trace;
};
struct ssrt_state {
    uint32_t mi, mask, si_status, si_dram, pif, ri, cpu_status;
    uint32_t sp_status, sp_mem, sp_dram, sp_pc, sp_busy, sp_full;
    uint32_t vi[14];
};
struct ssrt_packet {
    uint32_t magic, version, id, profile, count, expected, flags, stride;
    uint32_t origin, code, close_pc, bank_code, restored;
    struct ssrt_state before, trial, after;
    struct ssrt_row rows[SSRT_ROWS];
};
struct ssrt_saved {
    uint32_t words[SSRT_WORDS + 2];
};

static volatile const uint32_t *const sp = (void *)0xa4040000u;
static volatile const uint32_t *const sp_pc = (void *)0xa4080000u;
static volatile const uint32_t *const si = (void *)0xa4800000u;
static volatile const uint32_t *const mi = (void *)0xa4300000u;
static volatile const uint32_t *const ri = (void *)0xa4700010u;
static volatile uint32_t *const vi = (void *)0xa4400000u;
static volatile const uint32_t *const pif = (void *)PRR_PIF_RAM;

extern const uint32_t ssrt_image[], ssrt_end[], ssrt_prefix[], ssrt_stub[], ssrt_slot[], ssrt_close[];
typedef void ssrt_runner(struct ssrt_trace *, uint32_t, uint32_t, unsigned);

#define WORK (*(struct ssrt_trace *)(void *)ACCU_SCRATCH(cop1_zero_live))
#define PACKET (*(struct ssrt_packet *)ACCU_SCRATCH(probe_packet))
#define SAVED (*(struct ssrt_saved *)(&PACKET + 1))
_Static_assert(sizeof WORK == SSRT_TRACE_BYTES && sizeof WORK <= ACCU_cop1_zero_live_BYTES &&
               offsetof(struct ssrt_trace, link) == SSRT_LINK &&
               offsetof(struct ssrt_trace, cpu_status) == SSRT_CPU_STATUS &&
               sizeof(struct ssrt_row) == 152 && offsetof(struct ssrt_packet, rows) == 376 &&
               sizeof PACKET + sizeof SAVED <= ACCU_probe_packet_BYTES &&
               SSRT_BANK_CODE % 32 == 0 && SSRT_CACHED % 32 == 0,
               "SSR1 fixed caller, trace and packet layout");

static void observe(struct ssrt_state *s)
{
    s->mi = mi[2];
    s->mask = mi[3];
    s->si_status = si[6];
    s->si_dram = si[0];
    s->ri = *ri & ~SSRT_RI_BANK;
    s->cpu_status = C0_STATUS();
    s->sp_status = sp[4];
    s->sp_mem = sp[0];
    s->sp_dram = sp[1];
    s->sp_pc = *sp_pc;
    s->sp_busy = sp[6];
    s->sp_full = sp[5];
    if (!(s->si_status & SSRT_SI_ACTIVE) && !(s->mi & SSRT_MI_SI))
        s->pif = *pif;
    for (unsigned i = 0; i < 14; ++i)
        if (i != 4)
            s->vi[i] = vi[i];
}

static unsigned half(const uint32_t stamp[3])
{
    return stamp[1] - stamp[0] - 1;
}

static bool triplet(const uint32_t stamp[3])
{
    return half(stamp) <= 1 && stamp[2] - stamp[0] == 3;
}

static int clocks(const uint32_t start[3], unsigned a, const uint32_t finish[3], unsigned b)
{
    return (int)(2u * (finish[b] - start[a])) + (int)half(finish) - (int)half(start);
}

static bool clear_line(const struct accu_refresh_edge *edge, const uint32_t stamp[3])
{
    const unsigned pos = (stamp[0] - edge->upper) % SSRT_LINE_COUNT;
    return pos >= SSRT_LINE_MARGIN && pos <= SSRT_LINE_COUNT - SSRT_LINE_MARGIN;
}

static void capture(struct accu_result *result)
{
    struct ssrt_packet *const p = &PACKET;
    observe(&p->after);
    bool restored = !memcmp(&p->before, &p->after, sizeof p->before);
    const volatile uint32_t *const bank = (void *)(uintptr_t)p->bank_code;
    for (unsigned i = 0; i < SSRT_WORDS + 2; ++i)
        restored &= bank[(int)i - 1] == SAVED.words[i];
    p->restored = restored;
    if (!restored)
        p->flags |= SSRT_BAD_RESTORE;
    if (p->count != p->expected && !p->flags)
        p->flags |= SSRT_BAD_SETUP;
    if (result->kind != ACCU_FAULT)
        accu_exact_scored(result, p->flags, SSRT_BAD_TIME);
    accu_probe_capture(p->id, p, offsetof(struct ssrt_packet, rows) + p->count * sizeof p->rows[0]);
}

static bool install(const struct ssrt_packet *p, unsigned arm, size_t bytes)
{
    uint32_t image[PRR_CODE_BYTES / 4];
    memcpy(image, ssrt_image, bytes);
    if (!(arm & SSRT_USEFUL))
        image[ssrt_slot - ssrt_image] = 0;
    accu_install_code(ACCU_SCRATCH(si_stream_code), image, bytes);

    volatile uint32_t *const bank = (void *)(uintptr_t)p->bank_code;
    bank[-1] = SSRT_LEFT;
    bank[SSRT_WORDS] = SSRT_RIGHT;
    for (unsigned i = 0; i < SSRT_WORDS; ++i)
        bank[i] = image[SSRT_CACHED / 4 + i];
    __asm__ volatile("sync" ::: "memory");
    for (unsigned i = 0; i < SSRT_WORDS; ++i)
        if (bank[i] != image[SSRT_CACHED / 4 + i])
            return false;
    return bank[-1] == SSRT_LEFT && bank[SSRT_WORDS] == SSRT_RIGHT;
}

static bool witness(const struct ssrt_packet *p, const struct ssrt_row *r)
{
    const struct pzf_trace *const t = &r->trace.pzf;
    return t->anchor_value == p->trial.pif && t->witness[0] == PZF_TAG &&
           t->witness[1] == ((r->arm & SSRT_LONG) ? SSRT_PREFIX : 0) &&
           r->trace.link == p->close_pc;
}

static unsigned check(const struct ssrt_packet *p, struct ssrt_row *r)
{
    const struct pzf_trace *const t = &r->trace.pzf;
    const volatile uint32_t *const bank = (void *)(uintptr_t)p->bank_code;
    unsigned flags = 0;
    if (t->pre_status != p->trial.si_status || t->post_status != p->trial.si_status ||
        t->pre_mi != p->trial.mi || t->post_mi != p->trial.mi || si[0] != p->trial.si_dram ||
        mi[3] != p->trial.mask || r->trace.cpu_status != p->trial.cpu_status ||
        sp[4] != p->trial.sp_status || sp[0] != p->trial.sp_mem || sp[1] != p->trial.sp_dram ||
        *sp_pc != p->trial.sp_pc || sp[5] || sp[6] || vi[3] != SSRT_VI_IRQ_PARKED ||
        (r->ri_before & ~SSRT_RI_BANK) != p->trial.ri || (r->ri_after & ~SSRT_RI_BANK) != p->trial.ri)
        flags |= SSRT_BAD_STATE;

    /* Keep the established blank-line aperture of the PZF1 sampler.
       Its PIF anchor selects the launch, while the DPC reference
       identifies the CPU/RCP phase independently. */
    if (t->bank[1] == t->bank[0] || t->bank[1] - t->bank[0] > 128 ||
        t->quiet - t->bank[1] > 256 || t->line.upper - t->line.lower > PZF_LINE_BRACKET ||
        t->line.upper == t->line.lower || t->line.lower - t->quiet < PRR_QUIET ||
        t->line.lower - t->quiet > PRR_QUIET + PZF_LINE_SEARCH ||
        t->anchor_open[2] - t->line.upper < r->lead ||
        t->anchor_open[2] - t->line.upper > r->lead + SSRT_LINE_WINDOW ||
        !clear_line(&t->line, t->anchor_open) || !clear_line(&t->line, t->anchor_close) ||
        !clear_line(&t->line, t->open) || !clear_line(&t->line, t->close))
        flags |= SSRT_BAD_SETUP;
    if (!triplet(t->anchor_open) || !triplet(t->anchor_close) || !triplet(t->open) || !triplet(t->close) ||
        clocks(t->anchor_close, 0, t->open, 2) != 2 * PRR_BASE_GAP + (int)r->phase ||
        t->close[0] - t->open[2] > 1024 || t->post_count - t->close[2] > 512)
        flags |= SSRT_BAD_TAPS;
    else {
        r->realized = accu_count_phase_elapsed(t->open[2], p->origin, half(t->open));
        r->clocks = clocks(t->open, 2, t->close, 0);
    }
    const uint32_t expected_slot = r->arm & SSRT_USEFUL ? *ssrt_slot : 0;
    if (!witness(p, r) || bank[-1] != SSRT_LEFT || bank[SSRT_WORDS] != SSRT_RIGHT ||
        bank[SSRT_WORDS - 1] != expected_slot)
        flags |= SSRT_BAD_VALUE;
    return flags;
}

static void measure(const struct ssrt_packet *p, struct ssrt_row *r)
{
    if (sp[4] != p->trial.sp_status || sp[5] || sp[6] || si[6] != p->trial.si_status || mi[2] != p->trial.mi) {
        r->flags = SSRT_BAD_STATE;
        return;
    }
    const uint32_t target = r->arm & SSRT_RESIDENT ? p->bank_code : PRR_CODE + SSRT_CACHED;
    r->target = target + ((r->arm & SSRT_LONG) ? 0 : 4 * SSRT_PREFIX);
    WORK = (struct ssrt_trace){.pzf = {.extra_clock = r->phase & 1, .line_lead = r->lead}};
    r->ri_before = *ri;
    ((ssrt_runner *)ACCU_SCRATCH(si_stream_code))(&WORK, r->target, (r->arm & SSRT_USEFUL) ? 0 : PZF_TAG,
                                                PRR_BASE_GAP + r->phase / 2 - PZF_GAP_OVERHEAD);
    r->ri_after = *ri;
    r->trace = WORK;
    r->flags = check(p, r);
}

static struct ssrt_row *cell(struct ssrt_packet *p, unsigned i)
{
    return &p->rows[p->profile == 2 || p->profile == 3 ? p->expected - 1 - i : i];
}

static unsigned expected_time(const struct ssrt_row *r)
{
    static const uint8_t sp_short[] = {62, 61, 63};
    const bool resident = r->arm & SSRT_RESIDENT;
    const unsigned short_time = resident ? sp_short[r->realized % 3] : 5;
    const unsigned prefix_time = resident ? 240 : SSRT_PREFIX;
    return short_time + (r->arm & SSRT_LONG ? prefix_time : 0);
}

static void grade(struct ssrt_packet *p)
{
    for (unsigned base = 0; base < p->count; base += SSRT_CELLS) {
        unsigned phases = 0;
        for (unsigned i = 0; i < SSRT_PHASES; ++i)
            phases |= 1u << cell(p, base + i)->realized;
        if (phases != (1u << SSRT_PHASES) - 1)
            p->flags |= SSRT_BAD_TAPS;
        for (unsigned i = 0; i < SSRT_CELLS; ++i) {
            struct ssrt_row *const r = cell(p, base + i);
            const unsigned phase = r->phase;
            const struct ssrt_row *const sham = cell(p, base + (r->arm & ~SSRT_USEFUL) * SSRT_PHASES + phase);
            const struct ssrt_row *const short_arm = cell(p, base + (r->arm & ~SSRT_LONG) * SSRT_PHASES + phase);
            const struct ssrt_row *const cached = cell(p, base + (r->arm & ~SSRT_RESIDENT) * SSRT_PHASES + phase);
            const int absolute = expected_time(r);

            /* Pair all trials at the same physical opening and line
               lead. Useful work in the slot has zero timing cost.
               Longer SP fetch adds 240 CPU clocks in either bank. */
            if (r->realized != sham->realized || r->realized != short_arm->realized ||
                r->realized != cached->realized || r->clocks != (unsigned)absolute ||
                r->clocks != sham->clocks ||
                (int)r->clocks - (int)short_arm->clocks != absolute - (int)expected_time(short_arm) ||
                (int)r->clocks - (int)cached->clocks != absolute - (int)expected_time(cached))
                r->flags |= SSRT_BAD_TIME;
            p->flags |= r->flags;
        }
    }
}

static void scope(struct accu_result *result, bool imem)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    const unsigned profile = accu_test_argument();
    const bool reverse = profile == 2 || profile == 3;
    const size_t bytes = 4 * (ssrt_end - ssrt_image);
    struct ssrt_packet *const p = &PACKET;
    *p = (struct ssrt_packet){
        .magic = SSRT_MAGIC, .version = 1, .id = imem ? SSRT_IMEM_ID : SSRT_DMEM_ID, .profile = profile,
        .expected = profile == 1 || profile == 2 ? SSRT_ROWS : SSRT_CELLS, .stride = sizeof p->rows[0],
        .code = PRR_CODE, .close_pc = PRR_CODE + 4 * (ssrt_close - ssrt_image),
        .bank_code = (imem ? SSRT_IMEM : SSRT_DMEM) + SSRT_BANK_CODE,
    };
    observe(&p->before);
    const uint32_t saved_status = p->before.cpu_status;
    if (bytes > PRR_CODE_BYTES || p->before.si_status & SSRT_SI_ACTIVE || p->before.mi & SSRT_MI_SI ||
        !(p->before.ri & SSRT_RI_ENABLE) || !accu_guard_rcp_origin(&p->origin))
        goto bad_setup;
    if (!accu_probe_claim_sp_video(result))
        return;
    /* Preserve a raw VI interrupt inherited from menu dispatch. No
       new beam compare is admitted while the empty window is active. */
    if (p->before.mi & SSRT_MI_VI)
        accu_on_cleanup(accu_probe_restore_sp_video_preserve_vi_irq);
    C0_WRITE_STATUS(saved_status & ~1u);
    const volatile uint32_t *const bank = (void *)(uintptr_t)p->bank_code;
    for (unsigned i = 0; i < SSRT_WORDS + 2; ++i)
        SAVED.words[i] = bank[(int)i - 1];
    accu_after_cleanup(capture);
    vi[3] = SSRT_VI_IRQ_PARKED;
    if (!accu_probe_quiet_ntsc_video() || !accu_vi_start_scanout(0x13016, 0, 0x03ff0000))
        goto bad_setup;
    observe(&p->trial);
    if (!(p->trial.sp_status & 1u) || p->trial.sp_full || p->trial.sp_busy ||
        (p->trial.si_status & SSRT_SI_ACTIVE) || (p->trial.mi & SSRT_MI_SI) ||
        p->trial.si_status != p->before.si_status ||
        p->trial.pif != p->before.pif || p->trial.ri != p->before.ri)
        goto bad_setup;

    for (unsigned i = 0; i < p->expected && !p->flags; ++i) {
        const unsigned index = reverse ? p->expected - 1 - i : i;
        const unsigned arm = index / SSRT_PHASES % SSRT_ARMS;
        if (i % SSRT_PHASES == 0 && !install(p, arm, bytes))
            goto bad_setup;
        struct ssrt_row *const r = &p->rows[p->count++];
        r->phase = index % SSRT_PHASES;
        r->arm = arm;
        r->lead = leads[index / SSRT_CELLS];
        measure(p, r);
        p->flags |= r->flags;
    }
    if (!p->flags)
        grade(p);
    return;

bad_setup:
    p->flags |= SSRT_BAD_SETUP;
    accu_exact(result, p->flags, 0);
}

static void dmem(struct accu_result *r) { scope(r, false); }
static void imem(struct accu_result *r) { scope(r, true); }

ACCU_TEST_TABLE(accu_sp_short_return_tests) = {
    {SSRT_DMEM_ID, "sp.short-return-dmem (CPU clocks)", dmem,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_RCP_PHASE_ENTRY, .meta = &accu_meta_reciprocal_scope},
    {SSRT_IMEM_ID, "sp.short-return-imem (CPU clocks)", imem,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_RCP_PHASE_ENTRY, .meta = &accu_meta_reciprocal_scope},
    {0},
};
