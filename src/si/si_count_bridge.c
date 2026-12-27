#include "si_count_bridge_layout.h"
#include "fault.h"
#include "probe_capture.h"
#include "probe_devices.h"
#include "rdp/rdp_test.h"
#include "refresh.h"
#include "scope_mailbox.h"
#include "scratch_code.h"
#include "si_visibility.h"

#include <rdk.h>

enum {
    SCB_MAGIC = 0x53434231, /* SCB1 */
    RETAIN = 0, ZERO, NONZERO, MODES,
    VISITS = 2, CELLS = SCB_GAPS * MODES, DMEM_ROWS = VISITS * SCB_GAPS * SCB_STORE_MODES,
    NEW_COUNT = 0x40001234, TIMER = 0x8000, PENDING = 0xff00,
    PERIOD = 2 * SIR_PERIOD_COUNT,
    BAD_SETUP = 1, BAD_TAPS = 2, BAD_SI = 4, BAD_SP = 8, BAD_RESTORE = 16, BAD_PAIR = 32,
    BAD_BANK = 64, BAD_CLOCK = 128, BANK_READY = 0x30000, SP_APERTURE = 11300,
    MAX_DMEM_BRIDGE = 1024, DPC_CLOCK_MASK = 0xffffff, REPLY_SKEW = 3,
};

struct scb_sample {
    uint32_t first_open[3], first_close[3], pre[3], post[3], second_open[3], second_close[3];
    uint32_t word[2], si[3], mi[3], wait, marker, done, seed;
    uint32_t bank_edge[2], bank_word;
};
struct scb_clock {
    uint32_t open[3], close[3], value;
};
struct scb_dmem_sample {
    struct scb_clock dpc[2];
    uint32_t old, new;
};
struct scb_live {
    struct scb_sample sample;
    uint64_t saved[8];
    struct scb_dmem_sample dmem;
};
struct scb_row {
    uint32_t visit, gap, mode, origin, phase, flags;
    struct scb_sample sample;
};
struct scb_packet {
    uint32_t magic, version, profile, expected, complete, flags, stride;
    uint32_t runner, load, sp_body;
    uint32_t count[2], compare[2], cause[2], status[2], mask[2], dram[2], busy[2], vi[2];
    uint32_t original_sp[SCB_SP_BYTES / 4];
    struct scb_row rows[DMEM_ROWS];
    uint32_t original_data[SCB_DMEM_WORDS];
    struct scb_dmem_row {
        struct scb_dmem_sample sample;
        uint32_t data[SCB_DMEM_WORDS];
        int32_t aperture[2], eventual_to_reset[2];
    } dmem[DMEM_ROWS];
};

enum {
    ACCU_scb_live_OFFSET = ACCU_si_stream_code_OFFSET + ACCU_si_stream_code_BYTES,
    ACCU_scb_live_BYTES = (SCB_DMEM_LIVE_BYTES + 15) & ~15,
};
#define LIVE (*(struct scb_live *)ACCU_SCRATCH(scb_live))
#define PACKET (*(struct scb_packet *)ACCU_SCRATCH(probe_packet))
ACCU_SCRATCH_CHECK(si_stream_code, SCB_CODE_BYTES, 32);
ACCU_SCRATCH_CHECK(scb_live, (SCB_DMEM_LIVE_BYTES + 15) & ~15, 16);
ACCU_SCRATCH_BEFORE(si_stream_code, scb_live);
ACCU_SCRATCH_BEFORE(scb_live, probe_packet);
_Static_assert(offsetof(struct scb_sample, pre) == SCB_PRE &&
               offsetof(struct scb_sample, word) == SCB_WORD &&
               offsetof(struct scb_sample, wait) == SCB_WAIT &&
               offsetof(struct scb_sample, seed) == SCB_SEED &&
               offsetof(struct scb_sample, bank_edge) == SCB_BANK_EDGE &&
               offsetof(struct scb_sample, bank_word) == SCB_BANK_WORD &&
               offsetof(struct scb_live, saved) == SCB_SAVED &&
               offsetof(struct scb_live, dmem.dpc[0]) == SCB_DPC_PRE &&
               offsetof(struct scb_live, dmem.dpc[1]) == SCB_DPC_POST &&
               offsetof(struct scb_live, dmem.old) == SCB_DMEM_OLD &&
               offsetof(struct scb_live, dmem.new) == SCB_DMEM_NEW &&
               sizeof LIVE == SCB_DMEM_LIVE_BYTES && sizeof(struct scb_row) == 156 &&
               offsetof(struct scb_packet, rows) == 136 && sizeof(struct scb_dmem_row) == 96 &&
               sizeof PACKET <= ACCU_probe_packet_BYTES, "SCB1 worker and packet layout");

extern const uint32_t scb_runner[], scb_load[], scb_sp_image[], scb_write[];
extern const uint32_t scb_dmem_runner[], scb_dmem_load[], scb_dmem_image[];
extern const uint32_t scb_dmem_store_old[], scb_dmem_reset[], scb_dmem_store_new[];
static volatile uint32_t *const dmem_data = (void *)(SCB_DMEM + SCB_DMEM_DATA);
static const uint32_t canary[SCB_DMEM_WORDS] = {0x537ca82d, 0xb4e9f10c, 0x6ad9c2b4, 0x913761fa};
static const volatile uint32_t *const si_dram = (void *)0xa4800000u;
static const volatile uint32_t *const mi_mask = (void *)0xa430000cu;
static const volatile uint32_t *const vi = (void *)0xa4400000u;

static unsigned half(const uint32_t t[3])
{
    return t[1] - t[0] - 1;
}

static bool taps(const uint32_t t[3])
{
    return half(t) <= 1 && t[2] - t[0] == 3;
}

static int span(const uint32_t start[3], unsigned from, const uint32_t end[3])
{
    const uint32_t ticks = end[0] - start[from];
    if (ticks > 0x10000)
        return 0x20000;
    return 2 * (int)ticks + (int)half(end) - (int)half(start);
}

static unsigned wrap_period(int value)
{
    const int r = value % PERIOD;
    return r < 0 ? r + PERIOD : r;
}

static void snapshot(unsigned end)
{
    PACKET.count[end] = C0_COUNT();
    PACKET.compare[end] = C0_COMPARE();
    PACKET.cause[end] = C0_CAUSE();
    PACKET.status[end] = C0_STATUS();
    PACKET.mask[end] = *mi_mask;
    PACKET.dram[end] = *si_dram;
    PACKET.busy[end] = accu_refresh_devices_busy();
    PACKET.vi[end] = *vi;
}

static void restore(void)
{
    accu_probe_restore_rdp_sp_video();
    /* Resume the saved entry epoch for the terminal mailbox. VR4300
       UM §6.3.4 specifies that rewriting Compare clears IP7. Preserve
       an entry pending interrupt and clear only one raised in the probe. */
    __asm__ volatile("mtc0 %0,$9; nop; nop; nop" :: "r"(PACKET.count[0]) : "memory");
    if (!(PACKET.cause[0] & TIMER) && (C0_CAUSE() & TIMER))
        C0_WRITE_COMPARE(PACKET.compare[0]);
}

static void capture(struct accu_result *result)
{
    snapshot(1);
    struct scb_packet *const p = &PACKET;
    if (p->count[1] - p->count[0] > 1024 ||
        p->compare[0] != p->compare[1] || ((p->cause[0] ^ p->cause[1]) & PENDING) ||
        p->status[0] != p->status[1] || p->mask[0] != p->mask[1] ||
        p->dram[0] != p->dram[1] || p->busy[1] || p->vi[0] != p->vi[1])
        p->flags |= BAD_RESTORE;
    const volatile uint32_t *const code = (void *)(uintptr_t)p->sp_body;
    for (unsigned i = 0; i < SCB_SP_BYTES / 4; ++i)
        if (p->original_sp[i] != code[i])
            p->flags |= BAD_RESTORE;
    if (p->version == 5) {
        for (unsigned i = 0; i < SCB_DMEM_WORDS; ++i)
            if (p->original_data[i] != dmem_data[i])
                p->flags |= BAD_RESTORE;
    }
    if (p->flags && result->kind != ACCU_FAULT)
        accu_exact(result, p->flags, 0);
    const size_t bytes = p->version == 5 ? offsetof(struct scb_packet, dmem) + p->complete * sizeof *p->dmem :
                         offsetof(struct scb_packet, rows) + p->complete * sizeof *p->rows;
    accu_probe_capture(SI_COMPLETION_OWNER, p, bytes);
}

static void measure(struct scb_row *r, struct scb_dmem_row *dmem)
{
    volatile uint32_t *const code = (void *)(uintptr_t)PACKET.sp_body;
    const uint32_t *const image = dmem ? scb_dmem_image : scb_sp_image;
    uint32_t program[SCB_SP_BYTES / 4];
    memcpy(program, image, sizeof program);
    if (dmem) {
        if (r->mode & SCB_STORE_OLD) program[1] = *scb_dmem_store_old;
        if (r->mode & SCB_RESET) program[2] = *scb_dmem_reset;
        if (r->mode & SCB_STORE_NEW) program[4] = *scb_dmem_store_new;
        for (unsigned i = 0; i < SCB_DMEM_WORDS; ++i)
            dmem_data[i] = canary[i];
        LIVE.dmem = (struct scb_dmem_sample){0};
    } else if (r->mode != RETAIN) {
        program[0] = *scb_write;
    }
    if (dmem) {
        for (unsigned i = 0; i < SCB_SP_BYTES / 4; ++i)
            code[i] = program[i];
    } else {
        code[0] = program[0];
    }
    __asm__ volatile("sync" ::: "memory");
    /* The previous arm may have written Count. Reacquire a physical
       CPU/RCP origin before warming, and use it only in this old epoch. */
    if (!accu_rdp_entry_phase(&r->origin)) {
        r->flags = BAD_SETUP;
        return;
    }
    LIVE.sample = (struct scb_sample){.seed = !dmem && r->mode == NONZERO ? NEW_COUNT : 0};
    ((void (*)(struct scb_live *, unsigned))SCB_RUNNER)(&LIVE, r->gap);
    r->sample = LIVE.sample;
    if (dmem) {
        dmem->sample = LIVE.dmem;
        for (unsigned i = 0; i < SCB_DMEM_WORDS; ++i)
            dmem->data[i] = dmem_data[i];
    }

    const struct scb_sample *const s = &r->sample;
    if (!s->done) {
        r->flags = s->bank_word ? BAD_SI : BAD_BANK;
        return;
    }
    for (unsigned i = 0; i < 3; ++i)
        if ((s->si[i] & SCB_SI_ACTIVE) || (s->mi[i] & SCB_MI_SI) ||
            s->si[i] != s->si[0] || s->mi[i] != s->mi[0])
            r->flags |= BAD_SI;
    if (s->word[0] != s->word[1] || s->word[0] != PACKET.rows[0].sample.word[0])
        r->flags |= BAD_SI;
    if (!taps(s->first_open) || !taps(s->first_close) || !taps(s->pre) || !taps(s->post) ||
        !taps(s->second_open) || !taps(s->second_close) ||
        s->first_open[0] - s->wait < SIR_QUIET_COUNT ||
        s->second_open[0] - s->post[0] < SIR_QUIET_COUNT ||
        s->first_close[0] - s->first_open[2] > 4096 ||
        s->second_close[0] - s->second_open[2] > 4096 ||
        s->pre[0] - s->first_close[0] > (dmem ? 128u : 64u))
        r->flags |= BAD_TAPS;
    /* Bound the late tap on the old axis. The matched old bridge
       takes at most 256 clocks before the first warm return tap. */
    const bool reset = dmem ? (r->mode & SCB_RESET) != 0 : r->mode != RETAIN;
    const uint32_t limit = dmem ? MAX_DMEM_BRIDGE / 2 : 128;
    const uint32_t old_end = reset ? s->pre[2] + limit + (s->second_close[2] - s->post[0]) : s->second_close[2];
    if ((s->bank_word & BANK_READY) != BANK_READY || s->bank_edge[1] - s->bank_edge[0] > 96 ||
        s->first_open[0] - s->bank_edge[1] < SCB_BANK_SETTLE || old_end - s->bank_edge[0] >= SP_APERTURE)
        r->flags |= BAD_BANK;
    r->phase = (2 * ((s->pre[2] - r->origin) % 3) + half(s->pre) + r->gap) % SCB_GAPS;
    if (s->marker != SCB_MARK || !(*sp_status & SP_STATUS_HALTED) || *vi)
        r->flags |= BAD_SP;
    for (unsigned i = 0; i < SCB_SP_BYTES / 4; ++i)
        if (code[i] != program[i])
            r->flags |= BAD_SP;
}

static void grade(struct accu_result *result, struct scb_packet *p)
{
    const struct scb_row *arms[VISITS][SCB_GAPS][MODES];
    const struct scb_row *const first_arm = &p->rows[0];
    const unsigned base_phase = (first_arm->phase + 3 - first_arm->gap % 3) % 3;
    for (unsigned i = 0; i < p->complete; ++i) {
        const struct scb_row *const r = &p->rows[i];
        arms[r->visit][r->gap][r->mode] = r;
        const struct scb_sample *const s = &r->sample;
        const int first = span(s->first_open, 2, s->first_close);
        const int second = span(s->second_open, 2, s->second_close);
        /* This independently launched reply can close one CPU clock
           below the SIR1 Count-based floor. The second read still uses
           the floor after the matched bridge and recovery interval. */
        accu_timing_check(result, first, 2 * SIR_MIN_READ_COUNT - 1, 8193);
        accu_timing_check(result, second, 2 * SIR_MIN_READ_COUNT, 8193);
        accu_timing_check(result, span(s->first_close, 0, s->pre), 22, 22);
        /* The DPC origin chooses the even Count half from two possible
           anchors three clocks apart. The PIF reply fixes the physical
           opening, and each gap moves the SP launch by one clock. */
        const unsigned phase = (base_phase + r->gap) % 3;
        accu_timing_check(result, r->phase % 3, phase, phase);
    }
    for (unsigned visit = 0; visit < VISITS; ++visit) {
        for (unsigned gap = 0; gap < SCB_GAPS; ++gap) {
            const struct scb_row *const control = arms[visit][gap][RETAIN];
            const struct scb_sample *const nop = &control->sample;
            /* The SP return stays at the same bridge edge within a
               three-clock group. Subtract the realized residue from
               the added warm clocks to get the new return edge. */
            const int bridge = 251 + (int)gap - (int)(control->phase % 3);
            accu_timing_check(result, span(nop->pre, 0, nop->post), bridge, bridge);
            /* Unsigned Count deltas in span preserve the uninterrupted
               epoch if the counter wrapped between the two replies. */
            accu_timing_check(result, wrap_period(span(nop->first_close, 0, nop->second_close)), 0, 0);
            const int control_aperture = span(nop->first_close, 0, nop->post);
            for (unsigned mode = ZERO; mode < MODES; ++mode) {
                const struct scb_row *const active = arms[visit][gap][mode];
                const struct scb_sample *const s = &active->sample;
                if (active->phase % 3 != control->phase % 3 ||
                    span(s->first_close, 0, s->pre) != span(nop->first_close, 0, nop->pre))
                    p->flags |= BAD_PAIR;

                /* The return observes the seed plus 122 CPU clocks.
                   Carry the observed PIF edge through the fixed old
                   aperture and the new epoch. A second reply may be a
                   whole period later while retaining that phase. */
                const uint32_t ticks = s->post[0] - s->seed;
                const int new_epoch = ticks <= 4096 ? 2 * (int)ticks + (int)half(s->post) : 8194;
                accu_timing_check(result, new_epoch, 122, 122);
                accu_timing_check(result, wrap_period(control_aperture + span(s->post, 0, s->second_close)),
                                  0, 0);
            }
        }
    }
}

static unsigned dpc_span(const struct scb_dmem_row *d)
{
    return (d->sample.dpc[1].value - d->sample.dpc[0].value) & DPC_CLOCK_MASK;
}

static void grade_dmem_row(struct accu_result *result, struct scb_row *r, struct scb_dmem_row *d)
{
    const struct scb_sample *const s = &r->sample;
    const struct scb_clock *const before = &d->sample.dpc[0], *const after = &d->sample.dpc[1];
    const bool reset = (r->mode & SCB_RESET) != 0;
    /* An adjacent SW can consume the earlier MFC0 bypass value even
       when a later read of the register gives a larger Count (CSS1).
       Check each destination against its own epoch and keep both values. */
    const uint32_t old_origin = s->pre[0], new_origin = reset ? 0 : old_origin;
    const bool old_ok = r->mode & SCB_STORE_OLD ? d->data[0] - old_origin <= d->sample.old - old_origin :
                        d->data[0] == canary[0];
    const bool new_ok = r->mode & SCB_STORE_NEW ? d->data[1] - new_origin <= d->sample.new - new_origin :
                        d->data[1] == canary[1];
    if (!old_ok || !new_ok ||
        d->data[2] != canary[2] || d->data[3] != canary[3])
        r->flags |= BAD_SP;

    /* VR4300 UM §6.3.3. Each free-running DPC tick is 3/2 CPU clocks.
       The MMIO sample falls within its Count bracket, with an additional
       tick of quantization across the pair. This bounds whole periods. */
    const uint32_t ticks = dpc_span(d);
    if (!taps(before->open) || !taps(before->close) || !taps(after->open) || !taps(after->close) ||
        !ticks || ticks > MAX_DMEM_BRIDGE || d->sample.old - s->pre[0] > MAX_DMEM_BRIDGE / 2 ||
        (reset && (s->post[0] > MAX_DMEM_BRIDGE / 2 || d->sample.new > s->post[0])) ||
        (!reset && (d->sample.new - d->sample.old > MAX_DMEM_BRIDGE / 2 ||
                    s->post[0] - d->sample.new > MAX_DMEM_BRIDGE / 2))) {
        r->flags |= BAD_CLOCK;
        return;
    }
    const int lower = (int)(3 * ticks / 2) - 2 - span(before->open, 2, s->pre) - span(s->post, 0, after->close);
    const int upper = (int)((3 * ticks + 1) / 2) + 2 - span(before->close, 0, s->pre) - span(s->post, 0, after->open) - 6;
    const int lead = span(s->first_close, 0, s->pre), tail = span(s->post, 0, s->second_close);
    const int intact = span(s->pre, 0, s->post);
    int first = 0, last = 0;
    /* Allow the two dependent uses to observe the same reply lattice
       at different positions within its three-clock close bracket. */
    for (int clocks = lower > 0 ? lower : 1; clocks <= upper && clocks <= MAX_DMEM_BRIDGE; ++clocks) {
        const unsigned residue = wrap_period(lead + clocks + tail);
        if ((!reset && clocks != intact) || (residue > REPLY_SKEW && residue < PERIOD - REPLY_SKEW))
            continue;
        if (!first) first = clocks;
        last = clocks;
    }
    if (!first) {
        r->flags |= BAD_CLOCK;
        return;
    }
    d->aperture[0] = first;
    d->aperture[1] = last;
    if (reset) {
        const int new_epoch = 2 * (int)s->post[0] + (int)half(s->post);
        /* The interior MFC0 records only a whole Count. Preserve both
           possibilities for its half and report the effective zero epoch. */
        const int old = 2 * (int)(d->sample.old - s->pre[0]) - (int)half(s->pre);
        d->eventual_to_reset[0] = first - new_epoch - old - 1;
        d->eventual_to_reset[1] = last - new_epoch - old;
        if (d->eventual_to_reset[1] < 0)
            r->flags |= BAD_CLOCK;
    }
    accu_timing_check(result, span(s->first_open, 2, s->first_close), SIR_MIN_READ_CLOCKS, 8193);
    accu_timing_check(result, span(s->second_open, 2, s->second_close), SIR_MIN_READ_CLOCKS, 8193);
}

static void grade_dmem(struct accu_result *result, struct scb_packet *p)
{
    const unsigned base = (p->rows[0].phase + 3 - p->rows[0].gap % 3) % 3;
    for (unsigned i = 0; i < p->complete; ++i) {
        struct scb_row *const r = &p->rows[i];
        grade_dmem_row(result, r, &p->dmem[i]);
        const unsigned phase = (base + r->gap) % 3;
        accu_timing_check(result, r->phase % 3, phase, phase);
        p->flags |= r->flags;
    }
    for (unsigned i = 0; i < p->complete; ++i) {
        const unsigned mode = p->rows[i].mode;
        if (!(mode & SCB_RESET))
            continue;
        /* Each visit is in binary mode order or its exact reverse.
           Reversing both indices preserves this single-bit difference. */
        const unsigned nop = i ^ SCB_RESET;
        const int contrast = (int)dpc_span(&p->dmem[i]) - (int)dpc_span(&p->dmem[nop]);
        const int expected = mode & SCB_STORE_OLD ? 2 : 0;
        accu_timing_check(result, contrast, expected, expected);
    }
}

void accu_si_count_bridge(struct accu_result *result, unsigned profile)
{
    struct accu_scope_selection selection;
    if (!accu_scope_read_selection(&selection) || selection.version != ACCU_SCOPE_CONFIG_VERSION ||
        selection.id != SI_COMPLETION_OWNER || selection.parameter != profile ||
        sys_reset_type() != RESET_COLD) {
        accu_skip(result, ACCU_SKIP_BOOT_FIXTURE);
        return;
    }
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }

    const bool dmem = profile == SCB_STORE_FORWARD || profile == SCB_STORE_REVERSE;
    const unsigned modes = dmem ? SCB_STORE_MODES : MODES;
    const unsigned cells = SCB_GAPS * modes;
    const uint32_t *const runner = dmem ? scb_dmem_runner : scb_runner;
    const uint32_t *const load = dmem ? scb_dmem_load : scb_load;
    struct scb_packet *const p = &PACKET;
    memset(p, 0, offsetof(struct scb_packet, rows));
    p->magic = SCB_MAGIC;
    p->version = dmem ? 5 : 4;
    p->profile = profile;
    p->expected = VISITS * cells;
    p->stride = sizeof(struct scb_row);
    p->runner = SCB_RUNNER;
    p->load = SCB_RUNNER + (uintptr_t)load - (uintptr_t)runner;
    p->sp_body = dmem ? SCB_DMEM : SCB_SP;
    if (!accu_probe_claim_rdp_sp_video(result))
        return;
    snapshot(0);
    const volatile uint32_t *const code = (void *)(uintptr_t)p->sp_body;
    for (unsigned i = 0; i < SCB_SP_BYTES / 4; ++i)
        p->original_sp[i] = code[i];
    if (dmem) {
        for (unsigned i = 0; i < SCB_DMEM_WORDS; ++i)
            p->original_data[i] = dmem_data[i];
        memset(p->rows, 0, sizeof p->rows);
    }
    C0_WRITE_STATUS(p->status[0] & ~1u);
    accu_on_cleanup(restore);
    accu_after_cleanup(capture);

    if (p->busy[0] || !accu_probe_quiet_ntsc_video()) {
        p->flags = BAD_SETUP;
        return;
    }
    accu_install_code(ACCU_SCRATCH(si_stream_code), runner, SCB_CODE_BYTES);
    if (!dmem) {
        volatile uint32_t *const imem = (void *)SCB_SP;
        for (unsigned i = 1; i < SCB_SP_BYTES / 4; ++i)
            imem[i] = scb_sp_image[i];
    }
    for (unsigned visit = 0; visit < VISITS; ++visit) {
        const bool reverse = (visit != 0) != (profile == SCB_REVERSE || profile == SCB_STORE_REVERSE);
        for (unsigned i = 0; i < cells; ++i) {
            const unsigned cell = reverse ? cells - i - 1 : i;
            const unsigned row = p->complete++;
            struct scb_row *const r = &p->rows[row];
            *r = (struct scb_row){.visit = visit, .gap = cell / modes, .mode = cell % modes};
            measure(r, dmem ? &p->dmem[row] : NULL);
            p->flags |= r->flags;
            if (p->flags)
                return;
        }
    }
    if (dmem)
        grade_dmem(result, p);
    else
        grade(result, p);
}
