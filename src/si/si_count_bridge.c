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
    VISITS = 2, CELLS = SCB_GAPS * MODES,
    NEW_COUNT = 0x40001234, TIMER = 0x8000, PENDING = 0xff00,
    PERIOD = 2 * SIR_PERIOD_COUNT,
    BAD_SETUP = 1, BAD_TAPS = 2, BAD_SI = 4, BAD_SP = 8, BAD_RESTORE = 16, BAD_PAIR = 32,
    BAD_BANK = 64, BANK_READY = 0x30000, SP_APERTURE = 11300,
};

struct scb_sample {
    uint32_t first_open[3], first_close[3], pre[3], post[3], second_open[3], second_close[3];
    uint32_t word[2], si[3], mi[3], wait, marker, done, seed;
    uint32_t bank_edge[2], bank_word;
};
struct scb_live {
    struct scb_sample sample;
    uint64_t saved[8];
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
    struct scb_row rows[VISITS * CELLS];
};

enum {
    ACCU_scb_live_OFFSET = ACCU_si_stream_code_OFFSET + ACCU_si_stream_code_BYTES,
    ACCU_scb_live_BYTES = SCB_LIVE_BYTES,
};
#define LIVE (*(struct scb_live *)ACCU_SCRATCH(scb_live))
#define PACKET (*(struct scb_packet *)ACCU_SCRATCH(probe_packet))
ACCU_SCRATCH_CHECK(si_stream_code, SCB_CODE_BYTES, 32);
ACCU_SCRATCH_CHECK(scb_live, SCB_LIVE_BYTES, 16);
ACCU_SCRATCH_BEFORE(si_stream_code, scb_live);
ACCU_SCRATCH_BEFORE(scb_live, probe_packet);
_Static_assert(offsetof(struct scb_sample, pre) == SCB_PRE &&
               offsetof(struct scb_sample, word) == SCB_WORD &&
               offsetof(struct scb_sample, wait) == SCB_WAIT &&
               offsetof(struct scb_sample, seed) == SCB_SEED &&
               offsetof(struct scb_sample, bank_edge) == SCB_BANK_EDGE &&
               offsetof(struct scb_sample, bank_word) == SCB_BANK_WORD &&
               offsetof(struct scb_live, saved) == SCB_SAVED &&
               sizeof LIVE == SCB_LIVE_BYTES && sizeof(struct scb_row) == 156 &&
               offsetof(struct scb_packet, rows) == 136 &&
               sizeof PACKET <= ACCU_probe_packet_BYTES, "SCB1 worker and packet layout");

extern const uint32_t scb_runner[], scb_load[], scb_sp_image[], scb_write[];
static volatile uint32_t *const imem = (void *)SCB_SP;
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
    for (unsigned i = 0; i < SCB_SP_BYTES / 4; ++i)
        if (p->original_sp[i] != imem[i])
            p->flags |= BAD_RESTORE;
    if (p->flags && result->kind != ACCU_FAULT)
        accu_exact(result, p->flags, 0);
    accu_probe_capture(SI_COMPLETION_OWNER, p,
                       offsetof(struct scb_packet, rows) + p->complete * sizeof(struct scb_row));
}

static void measure(struct scb_row *r)
{
    const uint32_t operation = r->mode == RETAIN ? scb_sp_image[0] : *scb_write;
    imem[0] = operation;
    __asm__ volatile("sync" ::: "memory");
    /* The previous arm may have written Count. Reacquire a physical
       CPU/RCP origin before warming, and use it only in this old epoch. */
    if (!accu_rdp_entry_phase(&r->origin)) {
        r->flags = BAD_SETUP;
        return;
    }
    LIVE.sample = (struct scb_sample){.seed = r->mode == NONZERO ? NEW_COUNT : 0};
    ((void (*)(struct scb_live *, unsigned))SCB_RUNNER)(&LIVE, r->gap);
    r->sample = LIVE.sample;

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
        s->pre[0] - s->first_close[0] > 64)
        r->flags |= BAD_TAPS;
    /* Bound the late tap on the old axis. The matched old bridge
       takes at most 256 clocks before the first warm return tap. */
    const uint32_t old_end = r->mode == RETAIN ? s->second_close[2] :
                             s->pre[2] + 128 + (s->second_close[2] - s->post[0]);
    if ((s->bank_word & BANK_READY) != BANK_READY || s->bank_edge[1] - s->bank_edge[0] > 96 ||
        s->first_open[0] - s->bank_edge[1] < SCB_BANK_SETTLE || old_end - s->bank_edge[0] >= SP_APERTURE)
        r->flags |= BAD_BANK;
    r->phase = (2 * ((s->pre[2] - r->origin) % 3) + half(s->pre) + r->gap) % SCB_GAPS;
    if (s->marker != SCB_MARK || imem[0] != operation || *vi)
        r->flags |= BAD_SP;
    for (unsigned i = 1; i < SCB_SP_BYTES / 4; ++i)
        if (imem[i] != scb_sp_image[i])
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

    struct scb_packet *const p = &PACKET;
    memset(p, 0, offsetof(struct scb_packet, rows));
    p->magic = SCB_MAGIC;
    p->version = 4;
    p->profile = profile;
    p->expected = VISITS * CELLS;
    p->stride = sizeof(struct scb_row);
    p->runner = SCB_RUNNER;
    p->load = SCB_RUNNER + (uintptr_t)scb_load - (uintptr_t)scb_runner;
    p->sp_body = SCB_SP;
    if (!accu_probe_claim_rdp_sp_video(result))
        return;
    snapshot(0);
    for (unsigned i = 0; i < SCB_SP_BYTES / 4; ++i)
        p->original_sp[i] = imem[i];
    C0_WRITE_STATUS(p->status[0] & ~1u);
    accu_on_cleanup(restore);
    accu_after_cleanup(capture);

    if (p->busy[0] || !accu_probe_quiet_ntsc_video()) {
        p->flags = BAD_SETUP;
        return;
    }
    accu_install_code(ACCU_SCRATCH(si_stream_code), scb_runner, SCB_CODE_BYTES);
    for (unsigned i = 1; i < SCB_SP_BYTES / 4; ++i)
        imem[i] = scb_sp_image[i];
    for (unsigned visit = 0; visit < VISITS; ++visit) {
        const bool reverse = (visit != 0) != (profile == SCB_REVERSE);
        for (unsigned i = 0; i < CELLS; ++i) {
            const unsigned cell = reverse ? CELLS - i - 1 : i;
            struct scb_row *const r = &p->rows[p->complete++];
            *r = (struct scb_row){.visit = visit, .gap = cell / MODES, .mode = cell % MODES};
            measure(r);
            p->flags |= r->flags;
            if (p->flags)
                return;
        }
    }
    grade(result, p);
}
