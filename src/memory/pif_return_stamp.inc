#include "pif_return_stamp_layout.h"

#define PRS_TEXT __attribute__((noipa, section(".text.accu64.after_scopes.final.187.pif_return_stamp")))
#define PRS_DATA __attribute__((section(".rodata.accu64.after_scopes.final.187.pif_return_stamp")))

enum {
    PRS_ID = 4178, PRS_MAGIC = 0x50525331, /* PRS1 */
    PRS_FORWARD = 1, PRS_REVERSE = 2, PRS_SHORT_REVERSE = 3,
    PRS_WORDS = 4, PRS_SHAPES = 3,
    PRS_TAGGED = 0, PRS_SLOT, PRS_STRAIGHT,
    PRS_MI_VI = 8, PRS_VI_IRQ_PARKED = 1023,
};

static const struct pfst_arm {
    uint8_t shape, landing;
    bool cached;
} pfst_arms[] PRS_DATA = {
    {PRS_TAGGED, 0, false}, {PRS_SLOT, 0, false}, {PRS_STRAIGHT, 0, false},
    {PRS_TAGGED, 0, true}, {PRS_SLOT, 0, true}, {PRS_STRAIGHT, 0, true},
    {PRS_SLOT, 1, false}, {PRS_STRAIGHT, 1, false}, {PRS_SLOT, 1, true}, {PRS_STRAIGHT, 1, true},
    {PRS_SLOT, 2, false}, {PRS_STRAIGHT, 2, false}, {PRS_SLOT, 2, true}, {PRS_STRAIGHT, 2, true},
};
enum {
    PRS_ARMS = sizeof pfst_arms / sizeof *pfst_arms,
    PRS_ROWS = PZF_PHASES * PRS_ARMS,
};

struct pfst_trace {
    struct pzf_trace pzf;
    uint32_t interior, link, cpu_status;
};
struct pfst_row {
    uint32_t phase, arm, flags, target, poison, ri_before, ri_after;
    struct pfst_trace trace;
};
struct pfst_state {
    uint32_t status, mi, mask, dram, control, ri, cpu_status, vi[14];
};
struct pfst_packet {
    uint32_t magic, version, profile, expected, count, flags, stride, elapsed;
    uint32_t code, close_pc, ram_diff;
    struct pfst_state before, after;
    struct pfst_row rows[PRS_ROWS];
};
struct pfst_saved {
    uint32_t ram[PZF_RAM_WORDS];
    unsigned staged;
};

#define PRS_PACKET (*(struct pfst_packet *)ACCU_SCRATCH(probe_packet))
#define PRS_SAVED (*(struct pfst_saved *)(&PRS_PACKET + 1))
#define PRS_WORK (*(struct pfst_trace *)(void *)ACCU_SCRATCH(cop1_zero_live))

extern const uint32_t pfst_image[], pfst_end[], pfst_close[], pfst_tagged[], pfst_slot[], pfst_straight[];
extern const uint32_t pfst_gap1[], pfst_gap2[];
typedef void pfst_runner(struct pfst_trace *, uint32_t, uint32_t, unsigned);

static const uint32_t *const pfst_stubs[] PRS_DATA = {pfst_tagged, pfst_slot, pfst_straight};
static const uint32_t *const pfst_images[] PRS_DATA = {pfst_image, pfst_gap1, pfst_gap2};
static const uint8_t pfst_compact_phases[] PRS_DATA = {0, 1, 64, 65};
static volatile uint32_t *const pfst_vi PRS_DATA = (void *)0xa4400000u;

_Static_assert(sizeof PRS_WORK == PRS_TRACE_BYTES && sizeof PRS_WORK <= ACCU_cop1_zero_live_BYTES &&
               offsetof(struct pfst_trace, interior) == PRS_INTERIOR &&
               offsetof(struct pfst_trace, link) == PRS_LINK &&
               offsetof(struct pfst_trace, cpu_status) == PRS_CPU_STATUS &&
               sizeof(struct pfst_row) == 148 && offsetof(struct pfst_packet, rows) == 212 &&
               sizeof PRS_PACKET + sizeof PRS_SAVED <= ACCU_probe_packet_BYTES &&
               sizeof pfst_stubs / sizeof *pfst_stubs == PRS_SHAPES && PRS_WORDS < PZF_RAM_WORDS - 1,
               "Fixed PIF sampler, live trace and packet layout");

PRS_TEXT static void pfst_state(struct pfst_state *s)
{
    s->status = pzf_si[6];
    s->mi = pzf_mi[2];
    s->mask = pzf_mi[3];
    s->dram = pzf_si[0];
    s->ri = *pzf_ri & ~PRR_RI_BANK;
    s->cpu_status = C0_STATUS();
    for (unsigned i = 0; i < 14; ++i)
        if (i != 4)
            s->vi[i] = pfst_vi[i];
    if (prr_idle(s->status, s->mi))
        s->control = pzf_ram[PZF_RAM_WORDS - 1];
}

PRS_TEXT static uint32_t pfst_ram_diff(const uint32_t *stub)
{
    uint32_t diff = 0;
    for (unsigned i = 0; i < PZF_RAM_WORDS; ++i) {
        const uint32_t expected = stub && i < PRS_WORDS ? stub[i] : PRS_SAVED.ram[i];
        if (pzf_ram[i] != expected)
            diff |= 1u << i;
    }
    return diff;
}

PRS_TEXT static void pfst_restore(void)
{
    if (PRS_SAVED.staged) {
        const uint32_t error = PRS_PACKET.before.status & PRR_SI_ERROR;
        if (!prr_idle(*pzf_status, pzf_mi[2]) && !pzf_drain_store(error))
            PRS_PACKET.flags |= PZF_RESTORE;
        for (unsigned i = 0; i < PRS_SAVED.staged; ++i)
            if (!pzf_store(i, PRS_SAVED.ram[i], error))
                PRS_PACKET.flags |= PZF_RESTORE;
        if (prr_idle(*pzf_status, pzf_mi[2]))
            PRS_PACKET.ram_diff = pfst_ram_diff(NULL);
        if (PRS_PACKET.ram_diff)
            PRS_PACKET.flags |= PZF_RESTORE;
    }
    /* Inherit the masked menu IRQ as it was. The parked comparator
       prevents a new assertion while the blank line clock runs. */
    if (PRS_PACKET.before.mi & PRS_MI_VI)
        accu_probe_restore_video_preserve_vi_irq();
    else
        accu_probe_restore_video();
}

PRS_TEXT static void pfst_capture(struct accu_result *result)
{
    struct pfst_packet *const p = &PRS_PACKET;
    p->elapsed = C0_COUNT() - p->elapsed;
    pfst_state(&p->after);
    if (memcmp(&p->before, &p->after, sizeof p->before))
        p->flags |= PZF_RESTORE;
    if (result->kind != ACCU_FAULT)
        accu_exact_scored(result, p->flags, PRR_TIMING);
    accu_probe_capture(PRS_ID, p, offsetof(struct pfst_packet, rows) + p->count * sizeof p->rows[0]);
}

PRS_TEXT static bool pfst_stage(const uint32_t *stub, uint32_t error)
{
    for (unsigned i = 0; i < PRS_WORDS; ++i) {
        /* A timed-out store could already have been posted. Include
           that word in cleanup even when its drain reports failure. */
        if (PRS_SAVED.staged <= i)
            PRS_SAVED.staged = i + 1;
        if (!pzf_store(i, stub[i], error))
            return false;
    }
    return !pfst_ram_diff(stub);
}

PRS_TEXT static bool pfst_witness(const struct pfst_packet *p, const struct pfst_row *r)
{
    const struct pfst_trace *const t = &r->trace;
    const struct pzf_trace *const s = &t->pzf;
    const unsigned shape = pfst_arms[r->arm].shape;
    return s->anchor_value == p->before.control && s->witness[0] == (shape == PRS_SLOT ? 0 : PZF_TAG) &&
           t->link == p->close_pc &&
           (shape == PRS_TAGGED ? t->interior == r->poison :
            t->interior != r->poison && t->interior - s->open[2] <= s->close[0] - s->open[2]);
}

PRS_TEXT static unsigned pfst_check(const struct pfst_packet *p, const struct pfst_row *r)
{
    const struct pfst_trace *const t = &r->trace;
    const struct pzf_trace *const s = &t->pzf;
    unsigned flags = 0;
    if (s->pre_status != p->before.status || s->post_status != p->before.status ||
        s->pre_mi != p->before.mi || s->post_mi != p->before.mi || pzf_si[0] != p->before.dram ||
        pzf_mi[3] != p->before.mask || t->cpu_status != (p->before.cpu_status & ~1u))
        flags |= PRR_STATE;
    if ((r->ri_before & ~PRR_RI_BANK) != p->before.ri || (r->ri_after & ~PRR_RI_BANK) != p->before.ri ||
        s->bank[1] == s->bank[0] || s->bank[1] - s->bank[0] > 128 || s->quiet - s->bank[1] > 256)
        flags |= PRR_REFRESH;
    if (s->line.upper == s->line.lower || s->line.upper - s->line.lower > PZF_LINE_BRACKET ||
        s->line.lower - s->quiet < PRR_QUIET || s->line.lower - s->quiet > PRR_QUIET + PZF_LINE_SEARCH ||
        s->anchor_open[2] - s->line.upper < s->line_lead ||
        s->anchor_open[2] - s->line.upper > s->line_lead + PZF_LINE_WINDOW ||
        !prr_clear_of_line(&s->line, s->anchor_open) || !prr_clear_of_line(&s->line, s->anchor_close) ||
        !prr_clear_of_line(&s->line, s->open) || !prr_clear_of_line(&s->line, s->close))
        flags |= PRR_SETUP;
    if (!prr_taps(s->anchor_open) || !prr_taps(s->anchor_close) || !prr_taps(s->open) || !prr_taps(s->close) ||
        prr_clocks(s->anchor_close, 0, s->open, 2) != 2 * PRR_BASE_GAP + (int)r->phase ||
        s->close[0] - s->open[2] > 24576 || s->post_count - s->close[2] > 512)
        flags |= PRR_STAMPS;

    if (!pfst_witness(p, r) || pfst_ram_diff(pfst_stubs[pfst_arms[r->arm].shape]))
        flags |= PRR_VALUE;
    return flags;
}

PRS_TEXT static void pfst_measure(const struct pfst_packet *p, struct pfst_row *r)
{
    const uint32_t status = *pzf_status;
    if (!prr_idle(status, pzf_mi[2]) || status != p->before.status) {
        r->flags = PRR_STATE;
        return;
    }
    const struct pfst_arm a = pfst_arms[r->arm];
    const uint32_t *const stub = pfst_stubs[a.shape];
    r->target = a.cached ? PRR_CODE + 4 * (stub - pfst_image) : PZF_RAM;
    r->poison = C0_COUNT() ^ UINT32_C(0x80000000);
    PRS_WORK = (struct pfst_trace){.pzf = {
        .extra_clock = r->phase & 1,
        .line_lead = PZF_LATE_LINE_LEAD,
    }};
    r->ri_before = *pzf_ri;
    ((pfst_runner *)ACCU_SCRATCH(si_stream_code))(&PRS_WORK, r->target, r->poison,
                                               PRR_BASE_GAP + r->phase / 2 - PZF_GAP_OVERHEAD);
    r->ri_after = *pzf_ri;
    r->trace = PRS_WORK;
    r->flags = pfst_check(p, r);
}

PRS_TEXT static bool pfst_pair(const struct pfst_row *r, int close)
{
    const struct pfst_trace *const t = &r->trace;
    const struct pzf_trace *const s = &t->pzf;
    const struct pfst_arm a = pfst_arms[r->arm];
    if (a.shape == PRS_TAGGED)
        return true;
    const int earlier = (int)(2u * (t->interior - s->anchor_close[0])) - (int)prr_half(s->anchor_close);
    const int later = (int)(2u * (s->close[0] - t->interior)) + (int)prr_half(s->close);
    const int gap = a.shape == PRS_SLOT ? 1 : 3;

    /* Only the interior read lacks a Count-half witness. Keep both
       halves of that read as joint alternatives. Both realized anchor
       halves admit the one-clock slot and three-clock straight split,
       including the corresponding cached controls. */
    const int expected = (close + PZF_PHASES - gap) % PZF_PHASES;
    for (int h = 0; h <= 1; ++h) {
        const int before = (earlier + h) % PZF_PHASES;
        const int after = later - h - a.landing;
        if (before == expected && after == gap)
            return true;
    }
    return false;
}

PRS_TEXT static void pfst_grade(struct pfst_packet *p)
{
    const uint32_t *const origin = p->rows[0].trace.pzf.anchor_close;
    for (unsigned i = 0; i < p->count; ++i) {
        struct pfst_row *const r = &p->rows[i];
        const struct pzf_trace *const s = &r->trace.pzf;
        const struct pfst_arm a = pfst_arms[r->arm];
        const int elapsed = prr_clocks(s->open, 2, s->close, 0) - a.landing;
        const int close = elapsed + (int)r->phase;
        bool valid = prr_clocks(origin, 0, s->anchor_close, 0) % PZF_PHASES == 0;
        if (a.cached)
            valid &= elapsed == (a.shape == PRS_STRAIGHT ? 7 : 5);
        else
            valid &= close % PZF_PHASES == 0 && elapsed >= PZF_RAM_MIN;
        valid &= pfst_pair(r, close);
        if (!valid)
            r->flags |= PRR_TIMING;
        p->flags |= r->flags;
    }
}

PRS_TEXT static void pfst_test(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    const unsigned profile = accu_test_argument();
    const bool compact = profile == 0 || profile == PRS_SHORT_REVERSE;
    const bool reverse = profile == PRS_REVERSE || profile == PRS_SHORT_REVERSE;
    const unsigned phases = compact ? sizeof pfst_compact_phases : PZF_PHASES;
    const size_t bytes = 4 * (pfst_end - pfst_image);
    struct pfst_packet *const p = &PRS_PACKET;
    *p = (struct pfst_packet){
        .magic = PRS_MAGIC, .version = 3, .profile = profile, .expected = phases * PRS_ARMS,
        .stride = sizeof p->rows[0], .elapsed = C0_COUNT(), .code = PRR_CODE,
        .close_pc = PRR_CODE + 4 * (pfst_close - pfst_image),
    };
    const uint32_t saved_status = C0_STATUS();
    C0_WRITE_STATUS(saved_status & ~1u);
    pfst_state(&p->before);
    /* The guarded caller restores Status before the after-cleanup
       capture. The hot return checks the masked in-test value. */
    p->before.cpu_status = saved_status;
    accu_after_cleanup(pfst_capture);
    if (bytes > PRR_CODE_BYTES || !prr_idle(p->before.status, p->before.mi) ||
        (p->before.control & 0xffu) ||
        !(p->before.ri & PRR_RI_ENABLE))
        goto bad_setup;

    accu_probe_save_video();
    PRS_SAVED.staged = 0;
    accu_on_cleanup(pfst_restore);
    pfst_vi[3] = PRS_VI_IRQ_PARKED;
    if (!accu_probe_quiet_ntsc_video() || !accu_vi_start_scanout(0x13016, 0, 0x03ff0000) ||
        !prr_idle(*pzf_status, pzf_mi[2]))
        goto bad_setup;
    for (unsigned i = 0; i < PZF_RAM_WORDS; ++i)
        PRS_SAVED.ram[i] = pzf_ram[i];
    if (PRS_SAVED.ram[PZF_RAM_WORDS - 1] != p->before.control || pzf_si[6] != p->before.status ||
        pzf_mi[2] != p->before.mi)
        goto bad_setup;

    /* Each full or compact order crosses both Count halves. No path
       executes or writes Boot ROM. The only uncached code is the four
       verified PIF RAM words installed by the IRQ-draining writer. */
    for (unsigned i = 0; i < p->expected && !p->flags; ++i) {
        const unsigned cell = reverse ? p->expected - 1 - i : i;
        const unsigned arm = cell / phases, phase = cell % phases;
        if (i % phases == 0) {
            const struct pfst_arm a = pfst_arms[arm];
            if (!pfst_stage(pfst_stubs[a.shape], p->before.status & PRR_SI_ERROR))
                goto bad_setup;
            accu_install_code(ACCU_SCRATCH(si_stream_code), pfst_images[a.landing], bytes);
        }
        struct pfst_row *const r = &p->rows[p->count++];
        r->arm = arm;
        r->phase = compact ? pfst_compact_phases[phase] : phase;
        pfst_measure(p, r);
        p->flags |= r->flags;
    }
    if (!p->flags)
        pfst_grade(p);
    return;

bad_setup:
    p->flags |= PRR_SETUP;
}

ACCU_TEST_TABLE(accu_pif_return_stamp_tests) = {
    {PRS_ID, "si.pif-ram-return-stamps", pfst_test, .flags = ACCU_TEST_QUIET, .meta = &accu_meta_reciprocal_scope},
    {0},
};
