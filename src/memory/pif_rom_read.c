#include "memory_map.h"
#include "pif_rom_read_layout.h"
#include "probe_capture.h"
#include "probe_devices.h"
#include "rdp/rdp_test.h"
#include "rdp/rdp_vi.h"
#include "refresh.h"
#include "report.h"
#include "scratch_code.h"
#include "test_policy.h"

#include <rdk.h>
#include <string.h>

#define PRR_TEXT __attribute__((noipa, section(".text.accu64.after_scopes.final.180.pif_rom_read")))
#define PRR_DATA __attribute__((section(".rodata.accu64.after_scopes.final.180.pif_rom_read")))

enum {
    PRR_MAGIC = 0x50525231, /* PRR1 */
    PRR_SCOPE = 1, PRR_REFRESH_CONTROL = 2, PRR_STATUS_ARM = 1,
    PRR_STATUS = 0xa4800018, PRR_MI_INTR = 0xa4300008, PRR_RI = 0xa4700010,
    PRR_SI_BUSY = 3, PRR_SI_ERROR = 8, PRR_SI_IRQ = 0x1000, PRR_MI_SI = 2,
    PRR_RI_BANK = 0x10000, PRR_RI_ENABLE = 0x20000,
    PRR_SETUP = 1, PRR_STATE = 2, PRR_STAMPS = 4, PRR_VALUE = 8, PRR_TIMING = 16, PRR_REFRESH = 32,
    PRR_PIF_CLOCKS = 2 * PRR_PERIOD, PRR_PIF_MIN = 1957, PRR_PIF_RECOVERY = 31 * PRR_PIF_CLOCKS,
    PRR_LINE_COUNT = 2979, PRR_LINE_LEAD = 800, PRR_LINE_MARGIN = 96, PRR_LINE_BRACKET = 48,
};

static const unsigned prr_residues[] PRR_DATA = {0, 1, 2, 5, 11, 17, 23, 29, 30, 35, 41, 47};
static const struct prr_pair {
    uint32_t first, second;
} prr_pairs[] PRR_DATA = {
    {0, 0}, {PRR_STATUS, 0}, {PRR_PIF_RAM, 0},
    {PRR_ROM_FIRST, 0}, {PRR_ROM_LAST, 0},
    {PRR_STATUS, PRR_STATUS}, {PRR_PIF_RAM, PRR_PIF_RAM},
    {PRR_ROM_FIRST, PRR_ROM_FIRST}, {PRR_ROM_LAST, PRR_ROM_LAST},
    {PRR_ROM_FIRST, PRR_PIF_RAM}, {PRR_ROM_LAST, PRR_PIF_RAM},
    {PRR_PIF_RAM, PRR_ROM_FIRST}, {PRR_PIF_RAM, PRR_ROM_LAST},
};

enum {
    PRR_PHASES = sizeof prr_residues / sizeof *prr_residues,
    PRR_ARMS = sizeof prr_pairs / sizeof *prr_pairs,
    PRR_CELLS = PRR_PHASES * PRR_ARMS,
    PRR_ROWS = 4 * PRR_CELLS,
};

struct prr_trace {
    uint32_t pre_status, pre_mi, quiet;
    uint32_t anchor_open[3], anchor_close[3], anchor_value;
    uint32_t open[3], close[3];
    uint32_t first_use, second_use, first_value, second_value;
    uint32_t post_status, post_mi, post_count;
};

struct prr_row {
    uint32_t visit, residue, arm, flags;
    struct prr_pair pair;
    struct accu_refresh_edge edge;
    uint32_t ri_before, ri_after;
    struct prr_trace trace;
};

struct prr_packet {
    uint32_t magic, version, expected, complete, flags, stride;
    uint32_t code, first_pc, second_pc, elapsed;
    uint32_t initial_status, initial_mi, final_status, final_mi;
    uint32_t ram_before, ram_after, profile;
    struct prr_row rows[PRR_ROWS];
};

#define PRR_WORK (*(struct prr_trace *)(void *)ACCU_SCRATCH(cop1_zero_live))
#define PRR_PACKET (*(struct prr_packet *)(void *)ACCU_SCRATCH(probe_packet))

ACCU_SCRATCH_CHECK(si_stream_code, PRR_CODE_BYTES, 32);
ACCU_SCRATCH_BEFORE(cop1_zero_live, si_stream_code);
ACCU_SCRATCH_BEFORE(si_stream_code, probe_packet);
_Static_assert(sizeof PRR_WORK == PRR_TRACE_BYTES && sizeof PRR_WORK <= ACCU_cop1_zero_live_BYTES &&
               offsetof(struct prr_trace, anchor_close) == PRR_ANCHOR_CLOSE &&
               offsetof(struct prr_trace, open) == PRR_OPEN &&
               offsetof(struct prr_trace, first_use) == PRR_FIRST_USE &&
               offsetof(struct prr_trace, post_count) == PRR_POST_COUNT &&
               sizeof(struct prr_row) == 132 && offsetof(struct prr_packet, rows) == 68 &&
               sizeof PRR_PACKET <= ACCU_probe_packet_BYTES, "PRR1 sampler and packet layout");

extern const uint32_t prr_image[], prr_end[], prr_first[], prr_second[], prr_opcodes[];
typedef void prr_runner(struct prr_trace *, uint32_t, uint32_t, unsigned);

static void prr_install(struct prr_pair pair, size_t bytes)
{
    uint32_t image[PRR_CODE_BYTES / sizeof(uint32_t)];
    memcpy(image, prr_image, bytes);
    if (pair.first)
        image[prr_first - prr_image] = prr_opcodes[0];
    if (pair.second)
        image[prr_second - prr_image] = prr_opcodes[1];
    accu_install_code(ACCU_SCRATCH(si_stream_code), image, bytes);
}

static bool prr_idle(uint32_t status, uint32_t mi)
{
    return !(status & (PRR_SI_BUSY | PRR_SI_IRQ)) && !(mi & PRR_MI_SI);
}

static unsigned prr_half(const uint32_t stamp[3])
{
    return stamp[1] - stamp[0] - 1;
}

static bool prr_taps(const uint32_t stamp[3])
{
    return prr_half(stamp) <= 1 && stamp[2] - stamp[0] == 3;
}

static int prr_clocks(const uint32_t earlier[3], unsigned a, const uint32_t later[3], unsigned b)
{
    return (int)(2u * (later[b] - earlier[a])) + (int)prr_half(later) - (int)prr_half(earlier);
}

static uint32_t prr_expected(const struct prr_packet *p, const struct prr_trace *t, uint32_t address)
{
    if (address == PRR_STATUS)
        return t->pre_status;
    if (address == PRR_PIF_RAM)
        return p->ram_before;
    return 0;
}

static bool prr_rom(uint32_t address)
{
    return address == PRR_ROM_FIRST || address == PRR_ROM_LAST;
}

static bool prr_automatic(unsigned profile, unsigned visit)
{
    return profile != PRR_REFRESH_CONTROL || visit == 0 || visit == 3;
}

PRR_TEXT static bool prr_wait_line(struct accu_refresh_edge *edge)
{
    const volatile uint32_t *const current = (void *)0xa4400010u;
    const uint32_t start = C0_COUNT();
    uint32_t lower = start, prior = *current;
    do {
        const uint32_t next_lower = C0_COUNT();
        const uint32_t next = *current;
        const uint32_t upper = C0_COUNT();
        if (next == prior + 2 && next >= 64 && next <= 480 && upper - lower <= PRR_LINE_BRACKET) {
            *edge = (struct accu_refresh_edge){lower, upper};
            while (C0_COUNT() - upper < PRR_LINE_LEAD) {}
            return true;
        }
        prior = next;
        lower = next_lower;
    } while (lower - start < 1200000);
    return false;
}

PRR_TEXT static bool prr_clear_of_line(const struct accu_refresh_edge *edge, const uint32_t stamp[3])
{
    /* The 3094-clock blank line is about 2979.19 Count. Allow for
       MMIO sampling phase, edge bracket, and accumulated rounding. */
    const unsigned phase = (stamp[0] - edge->upper) % PRR_LINE_COUNT;
    return phase >= PRR_LINE_MARGIN && phase + PRR_LINE_MARGIN <= PRR_LINE_COUNT;
}

static unsigned prr_check(const struct prr_packet *p, const struct prr_row *r)
{
    const struct prr_trace *const t = &r->trace;
    if (!prr_idle(t->pre_status, t->pre_mi))
        return PRR_SETUP;
    unsigned flags = 0;
    if (!prr_idle(t->post_status, t->post_mi) || t->pre_mi != p->initial_mi ||
        t->post_mi != p->initial_mi ||
        (((p->initial_status ^ t->pre_status) | (p->initial_status ^ t->post_status)) & PRR_SI_ERROR))
        flags |= PRR_STATE;
    const uint32_t enabled = prr_automatic(p->profile, r->visit) ? PRR_RI_ENABLE : 0;
    if ((r->ri_before & PRR_RI_ENABLE) != enabled ||
        ((r->ri_before ^ r->ri_after) & ~PRR_RI_BANK) ||
        (p->profile == PRR_REFRESH_CONTROL && r->edge.upper - r->edge.lower > 128))
        flags |= PRR_REFRESH;
    if (t->anchor_open[2] - t->quiet < PRR_QUIET ||
        t->anchor_open[2] - t->quiet > PRR_QUIET + 12 ||
        !prr_taps(t->anchor_open) || !prr_taps(t->anchor_close) ||
        !prr_taps(t->open) || !prr_taps(t->close) ||
        t->anchor_close[0] - t->anchor_open[2] > 4096 ||
        t->close[0] - t->open[2] > 8192 || t->post_count - t->close[2] > 512 ||
        prr_clocks(t->anchor_close, 0, t->open, 2) != 2 * (int)(PRR_BASE_GAP + r->residue))
        flags |= PRR_STAMPS;
    if (p->profile == PRR_SCOPE &&
        (!prr_clear_of_line(&r->edge, t->anchor_open) || !prr_clear_of_line(&r->edge, t->anchor_close) ||
         !prr_clear_of_line(&r->edge, t->open) || !prr_clear_of_line(&r->edge, t->close)))
        flags |= PRR_STAMPS;
    if (t->anchor_value != p->ram_before ||
        t->first_value != prr_expected(p, t, r->pair.first) ||
        t->second_value != prr_expected(p, t, r->pair.second) ||
        t->first_use != (t->first_value & 0xffffu) || t->second_use != (t->second_value & 0xffffu))
        flags |= PRR_VALUE;
    return flags;
}

static int prr_first_pif_edge(int opening)
{
    return PRR_PIF_CLOCKS * ((opening + PRR_PIF_MIN + PRR_PIF_CLOCKS - 1) / PRR_PIF_CLOCKS);
}

PRR_TEXT static void prr_grade(struct accu_result *result, const struct prr_packet *p)
{
    if (p->profile == PRR_REFRESH_CONTROL) {
        /* The matched RI windows can move the observed PIF reference by a
           few clocks, even with refresh paused. Keep those returns as
           observations. The independent ALU bracket still has a fixed cost. */
        for (unsigned i = 0; i < p->complete; ++i) {
            const struct prr_row *const r = &p->rows[i];
            if (!r->pair.first)
                accu_timing_check(result, prr_clocks(r->trace.open, 2, r->trace.close, 0), 5, 5);
        }
        return;
    }

    /* The PIF anchor fixes its serial epoch. SI_STATUS has a separate
       three-CPU-clock phase response, with one slow residue. Establish
       that residue from the first three single-register controls and
       verify it in both visits, including the paired register controls. */
    unsigned slow = 0, slow_count = 0;
    for (unsigned group = 0; group < 3; ++group) {
        const struct prr_row *const r = &p->rows[group * PRR_ARMS + PRR_STATUS_ARM];
        const int elapsed = prr_clocks(r->trace.open, 2, r->trace.close, 0);
        accu_timing_check(result, elapsed, 27, 28);
        if (elapsed == 28) {
            slow = (2 * r->residue) % 3;
            ++slow_count;
        }
    }
    accu_timing_check(result, slow_count, 1, 1);
    const uint32_t *const phase = p->rows[0].trace.anchor_close;
    for (unsigned i = 0; i < p->complete; ++i) {
        const struct prr_row *const r = &p->rows[i];
        const struct prr_trace *const t = &r->trace;
        const int elapsed = prr_clocks(t->open, 2, t->close, 0);
        const int opening = 2 * (int)r->residue;
        const unsigned residue = opening % 3;
        const int rom = residue == 0 ? 362 : residue == 1 ? 358 : 360;
        const int status = residue == slow ? 28 : 27;
        const int anchor_clocks = prr_clocks(t->anchor_open, 2, t->anchor_close, 0);
        accu_timing_check(result, prr_clocks(phase, 0, t->anchor_close, 0) % PRR_PIF_CLOCKS, 0, 0);
        accu_timing_check(result, anchor_clocks < PRR_PIF_MIN ? anchor_clocks : PRR_PIF_MIN,
                          PRR_PIF_MIN, PRR_PIF_MIN);
        if (r->pair.first != PRR_PIF_RAM && r->pair.second != PRR_PIF_RAM) {
            const int exact = prr_rom(r->pair.first) ? rom + (r->pair.second ? 352 : 0) :
                              r->pair.first == PRR_STATUS ? status + (r->pair.second ? 22 : 0) : 5;
            accu_timing_check(result, elapsed, exact, exact);
            continue;
        }

        /* Model the first eligible serial return independently of the
           ROM-only issue cost. Additional whole periods remain visible. */
        int first = prr_first_pif_edge(opening);
        int tail = 2; /* Single LW ends with two register-only instructions. */
        if (r->pair.first == PRR_PIF_RAM && r->pair.second == PRR_PIF_RAM) {
            first += PRR_PIF_RECOVERY;
            tail = 0;
        } else if (prr_rom(r->pair.first)) {
            /* Second LW's virtual opening is one clock before its issue. */
            first = prr_first_pif_edge(opening + rom - 3);
            tail = 0;
        } else if (prr_rom(r->pair.second)) {
            tail = 354;
        }
        const int margin = opening + elapsed - first - tail;
        accu_timing_check(result, margin < 0 ? margin : 0, 0, 0);
        accu_timing_check(result, margin % PRR_PIF_CLOCKS, 0, 0);
    }
}

PRR_TEXT static void prr_capture(struct accu_result *result)
{
    struct prr_packet *const p = &PRR_PACKET;
    if (result->kind == ACCU_FAULT)
        p->flags |= PRR_SETUP;
    p->elapsed = C0_COUNT() - p->elapsed;
    accu_probe_capture(MAP_PIF_BOOT_ROM, p,
                       offsetof(struct prr_packet, rows) + p->complete * sizeof p->rows[0]);
}

/* See whether the normal zero-return addresses behave like SI_STATUS or
   participate in the settled PIF RAM service cadence. The same two slots
   cover ALU, single LW, consecutive LW and both mixed ROM/RAM orders. */
PRR_TEXT static void prr_scope(struct accu_result *result, unsigned profile)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    struct prr_packet *const p = &PRR_PACKET;
    const size_t bytes = sizeof(uint32_t) * (prr_end - prr_image);
    const volatile uint32_t *const status = (void *)PRR_STATUS;
    const volatile uint32_t *const mi = (void *)PRR_MI_INTR;
    const volatile uint32_t *const ram = (void *)PRR_PIF_RAM;
    const volatile uint32_t *const ri = (void *)PRR_RI;
    const bool controlled = profile == PRR_REFRESH_CONTROL;
    const unsigned visits = controlled ? 4 : 2;
    *p = (struct prr_packet){
        .magic = PRR_MAGIC, .version = 2, .expected = visits * PRR_CELLS, .stride = sizeof p->rows[0],
        .profile = profile,
        .code = PRR_CODE, .first_pc = PRR_CODE + 4 * (prr_first - prr_image),
        .second_pc = PRR_CODE + 4 * (prr_second - prr_image), .elapsed = C0_COUNT(),
    };
    accu_after_cleanup(prr_capture);
    accu_probe_save_video();
    accu_on_cleanup(accu_probe_restore_video);
    if (bytes > PRR_CODE_BYTES || !accu_probe_quiet_ntsc_video() ||
        (controlled ? !accu_refresh_begin(result) : !accu_vi_start_scanout(0x13016, 0, 0x03ff0000))) {
        p->flags = PRR_SETUP;
        goto finish;
    }
    p->initial_status = *status;
    p->initial_mi = *mi;
    if (!prr_idle(p->initial_status, p->initial_mi)) {
        p->flags = PRR_SETUP;
        goto finish;
    }
    p->ram_before = *ram;

    for (unsigned visit = 0; visit < visits; ++visit)
        for (unsigned i = 0; i < PRR_CELLS; ++i) {
            const unsigned cell = visit & 1 ? PRR_CELLS - 1 - i : i;
            const unsigned residue = prr_residues[cell / PRR_ARMS];
            const unsigned arm = cell % PRR_ARMS;
            const struct prr_pair pair = prr_pairs[arm];
            struct prr_row *const row = &p->rows[p->complete++];
            *row = (struct prr_row){.visit = visit, .residue = residue, .arm = arm, .pair = pair};
            PRR_WORK = (struct prr_trace){0};
            prr_install(pair, bytes);
            if (controlled && !accu_refresh_rising_window(result, prr_automatic(profile, visit), &row->edge)) {
                p->flags |= PRR_REFRESH;
                goto finish;
            }
            /* The empty windows suppress scanout reads while VI_CURRENT
               provides a fresh horizontal reference for the exact grade.
               The paused-refresh control keeps its independent RI gate. */
            if (!controlled && !prr_wait_line(&row->edge)) {
                p->flags |= PRR_SETUP;
                goto finish;
            }
            row->ri_before = *ri;
            ((prr_runner *)ACCU_SCRATCH(si_stream_code))(&PRR_WORK, pair.first, pair.second,
                PRR_BASE_GAP + residue - PRR_GAP_OVERHEAD);
            row->ri_after = *ri;
            if (controlled && !accu_refresh_resume(result))
                p->flags |= PRR_REFRESH;
            row->trace = PRR_WORK;
            row->flags = prr_check(p, row);
            p->flags |= row->flags;
            /* A ROM result is a zero/nonzero witness. Keep the original
               boot ROM contents out of diagnostic packets. */
            if (prr_rom(pair.first)) {
                row->trace.first_value = !!row->trace.first_value;
                row->trace.first_use = !!row->trace.first_use;
            }
            if (prr_rom(pair.second)) {
                row->trace.second_value = !!row->trace.second_value;
                row->trace.second_use = !!row->trace.second_use;
            }
            if (p->flags & (PRR_SETUP | PRR_STATE | PRR_REFRESH))
                goto finish;
        }

    p->ram_after = *ram;
    p->final_status = *status;
    p->final_mi = *mi;
    if (!prr_idle(p->final_status, p->final_mi) || p->final_mi != p->initial_mi ||
        ((p->initial_status ^ p->final_status) & PRR_SI_ERROR))
        p->flags |= PRR_STATE;
    if (p->ram_after != p->ram_before)
        p->flags |= PRR_VALUE;
finish:
    if (controlled) {
        accu_refresh_cleanup(result);
        if (result->kind == ACCU_DIFFERENT)
            p->flags |= PRR_REFRESH;
    }
    if (!(p->flags & ~PRR_VALUE)) {
        struct accu_result timing;
        accu_exact(&timing, 0, 0);
        prr_grade(&timing, p);
        if (accu_outside(&timing))
            p->flags |= PRR_TIMING;
        if (!(p->flags & PRR_VALUE)) {
            *result = timing;
            return;
        }
    }
    accu_exact(result, p->flags, 0);
}

#include "pif_zero_fetch.inc"
#include "pif_return_stamp.inc"
#include "pif_sp_store.inc"
#include "pif_store_row.inc"
#include "pif_zero_timer.inc"

PRR_TEXT void accu_pif_rom_read_test(struct accu_result *result)
{
    const unsigned profile = accu_test_argument();
    if (profile == PZF_FORWARD || profile == PZF_REVERSE)
        pzf_scope(result, profile);
    else if ((profile >= PWS_FORWARD && profile <= PWS_REVERSE) ||
             (profile >= PWS_RESIDUE_FORWARD && profile <= PWS_CUT_REVERSE) ||
             profile == PWS_REGISTER_FORWARD || profile == PWS_REGISTER_REVERSE)
        pws_run(result, profile, false);
    else if (profile >= PWR_FORWARD && profile <= PWR_DENSE_REVERSE)
        pwr_run(result, profile);
    else if (profile == PZT_FORWARD || profile == PZT_REVERSE ||
             profile == PZT_TURN_FORWARD || profile == PZT_TURN_REVERSE ||
             profile == PZT_REGISTER_FORWARD || profile == PZT_REGISTER_REVERSE)
        pzt_scope(result, profile);
    else if (profile)
        prr_scope(result, profile);
    else
        accu_map_pif_boot_rom(result);
}

static const uint32_t prr_profiles[] = {
    PRR_SCOPE, PRR_REFRESH_CONTROL, PZF_FORWARD, PZF_REVERSE, PWS_FORWARD, PWS_REVERSE,
    PZT_FORWARD, PZT_REVERSE,
    PWS_RESIDUE_FORWARD, PWS_RESIDUE_REVERSE,
    PWS_POSITION_FORWARD, PWS_POSITION_REVERSE,
    PWS_CUT_FORWARD, PWS_CUT_REVERSE,
    PWR_FORWARD, PWR_REVERSE,
    PWR_DENSE_FORWARD, PWR_DENSE_REVERSE,
    PZT_TURN_FORWARD, PZT_TURN_REVERSE,
    PWS_REGISTER_FORWARD, PWS_REGISTER_REVERSE,
    PZT_REGISTER_FORWARD, PZT_REGISTER_REVERSE,
};
static const struct accu_parameters prr_parameters = {
    .values = prr_profiles, .value_count = sizeof prr_profiles / sizeof *prr_profiles,
};
const struct accu_test_meta accu_pif_rom_read_meta = {
    .begin = accu_memory_map_begin, .parameters = &prr_parameters,
};

#include "pif_word_chain.inc"
#include "pif_register_read.inc"
