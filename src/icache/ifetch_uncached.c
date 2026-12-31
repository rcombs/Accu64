#include "test_policy.h"
#define PROBE_ID ACCU_IFETCH_UNCACHED
#include "contention/device_overlap.h"
#include "fault.h"
#include "memory/memory_map.h"
#include "probe_devices.h"
#include "probe_capture.h"
#include "rdram_fixtures.h"
#include "ifetch_layout.h"
#include "ifetch_count_layout.h"
#include "ifetch_count_reset_layout.h"
#include "ifetch_younger_refill_layout.h"
#include "boot_ipl3.h"
#include "cpu/count_phase.h"
#include "rdp/rdp_test.h"
#include "refresh.h"
#include "scope_mailbox.h"
#include "scratch_code.h"

#include "../../tests/ifetch_uncached/layout.h"

#include <exception.h>
#include <rdk.h>
#include <stddef.h>

enum {
    MAGIC = 0x55494631, ORIGIN = 0x20fa80, TARGET = 0x80764000,
    WIDTH = 320, HEIGHT = 240, REGS = 14, DEVICES = 8,
    ORIGIN_SHIFT = 0x180, PIXEL_PAIR = 0x00010001,
    VI_CONTROL = 0x13016, H_VISIBLE = 0x006c02ec, V_PASS = 0x002501ff, V_EMPTY = 0x03ff0000,
    RI_ENABLE = 0x20000, RI_BANK = 0x10000, PAUSE_MAX = 6000, GUARD = 0x146ad597, WORDS = 80,
    VISITS = 2, CROSS_VISITS = 3, ORIGIN_VISITS = 6, ORIGIN_AGES = 3, LINES = 2, AGES = 17, MODES = 2, BODIES = 4,
    BAD_SETUP = 1, BAD_DEVICE = 2, BAD_EDGE = 4, BAD_SAMPLE = 8, BAD_REFRESH = 16, BAD_CODE = 32,
};
enum { TIGHT, UNTAKEN, WARM, COUNT_ONLY, CROSS };
_Static_assert(TARGET % IFETCH_CODE_ALIGN == 0, "Warm body starts at the reserved I-cache indices");
enum { SP, DPC, AI_LEN, AI_STATUS, PI, SI, MI, DEVICE_DPC_CURRENT };

static const unsigned lines[LINES] __attribute__((section(".rodata.ifetch_lines"))) = {114, 192};
static const unsigned shifted_origins[LINES] __attribute__((section(".rodata.ifetch_origins"))) = {
    ORIGIN + ORIGIN_SHIFT, ORIGIN - ORIGIN_SHIFT,
};
static const unsigned origin_ages[ORIGIN_AGES] = {200, 390, 510};
static const unsigned ages[AGES] = {
    128, 256, 384, 448, 480, 512, 544, 576, 608, 640, 672, 704, 736, 768, 800, 928, 1088,
};
/* Different deadlines let engines with different VI read service still
   overlap the measured opening brackets. All late arms cross one line. */
static const unsigned cross_ages[CROSS_VISITS][2] = {{256, 2292}, {352, 2340}, {448, 2388}};
static volatile uint32_t *const vi = (void *)0xa4400000u, *const ri = (void *)0xa4700010u;
static volatile uint32_t *const ai = (void *)0xa4500000u;
static volatile uint32_t armed_refresh;
static exception_handler_t previous_handler;
static volatile uint32_t *const pixels = (void *)(0xa0000000 | (ORIGIN - ORIGIN_SHIFT));

struct reading { uint32_t lo, line, hi; };
struct sample {
    uint32_t edge_lo, edge_hi, previous, current;
    struct reading open, close;
    uint32_t outer_start, outer_stop, inner_start, inner_stop, tag, remaining;
    uint32_t deadline, h_start, v_start, sequence, phase_count;
};
struct crossing {
    struct sample sample;
    uint32_t before, during, after, pause, resume;
};
struct origin_trial {
    struct sample sample;
    uint32_t origin;
};
_Static_assert(sizeof(struct sample) == 84 && offsetof(struct sample, open) == OPEN_LO &&
               offsetof(struct sample, remaining) == RETURN_COUNTER &&
               offsetof(struct sample, phase_count) == PHASE_COUNT, "assembly record layout");
_Static_assert(offsetof(struct sample, deadline) == CROSS_DEADLINE &&
               BAD_EDGE == CROSS_BAD_EDGE && BAD_REFRESH == CROSS_BAD_REFRESH &&
               offsetof(struct crossing, before) == CROSS_RI_BEFORE &&
               offsetof(struct crossing, during) == CROSS_RI_DURING &&
               offsetof(struct crossing, after) == CROSS_RI_AFTER &&
               offsetof(struct crossing, pause) == CROSS_PAUSE &&
               offsetof(struct crossing, resume) == CROSS_RESUME, "crossing record layout");
enum {
    VERTICAL_MAGIC = 0x55494632, VERTICAL_EDGES = 8, VERTICAL_STEPS = 9,
    VERTICAL_LINE_MIN = 2978, VERTICAL_LINE_MAX = 2979,
};

struct vertical_clocks {
    uint32_t start_pre, start, stop, stop_post, inner_start, inner_stop, tag, remaining;
};
struct vertical_edge {
    uint32_t lo, hi, previous, current;
};
struct vertical_trial {
    struct vertical_clocks clocks;
    struct vertical_edge preceding[VERTICAL_EDGES], following;
    uint32_t edge_lo, edge_hi, deadline, h_start, v_start;
    uint32_t before, during, after, pause, resume, sequence;
};
typedef struct vertical_trial vertical_rows[VISITS][MODES][LINES][VERTICAL_STEPS][MODES];

enum {
    COUNT_MAGIC = 0x55435031, COUNT_MODES = 3, COUNT_GAPS = 3, COUNT_AGE = 1024,
    BAD_PUBLICATION = 64, BAD_STAMP_STAGE = 128,
};
enum { COUNT_WARM, COUNT_UNCACHED, COUNT_COLD_NEXT };
static const unsigned consumer_gaps[COUNT_GAPS] = {0, 1, 3};

struct count_clocks {
    uint32_t outer[6], first, second, early, late, tag, before[2], after[2];
};
struct count_trial {
    struct count_clocks clocks;
    struct vertical_edge edge;
    uint32_t deadline, stopped, beam_after, before, during, after, pause, resume, recovery;
    uint32_t sequence, errors;
};
typedef struct count_trial publication_rows[VISITS][COUNT_PHASES][COUNT_GAPS][COUNT_MODES];

struct ifetch_uncached_report {
    uint32_t magic, version, ready, failed, tv, ram, completed, cross_completed;
    uint32_t ri_initial, ri_final, origin, target, recovery, guard_errors;
    uint32_t vi[REGS], before[DEVICES], after[DEVICES], origin_completed, pixel_errors;
    union {
        struct sample rows[VISITS][MODES][LINES][AGES][BODIES];
        vertical_rows vertical;
        publication_rows publication;
    };
    struct crossing cross[CROSS_VISITS][MODES][MODES][LINES][MODES];
    struct origin_trial origin_rows[ORIGIN_VISITS][MODES][LINES][ORIGIN_AGES][MODES];
};
#define report (*(struct ifetch_uncached_report *)ACCU_SCRATCH(probe_packet))
_Static_assert(sizeof report <= ACCU_probe_packet_BYTES, "Probe packet scratch capacity");
_Static_assert(sizeof report == 63544, "UIF1 wire layout");
_Static_assert(sizeof report.vertical <= sizeof report.rows, "UIF2 fits UIF1 row storage");
_Static_assert(sizeof report.publication <= sizeof report.rows, "UCP1 fits UIF1 row storage");
_Static_assert(offsetof(struct ifetch_uncached_report, vertical) == 184, "UIF2 header layout");

extern void measure_fetch(uint32_t *, uint32_t, struct sample *);
extern unsigned measure_fetch_cross(uint32_t *, unsigned, struct crossing *, volatile uint32_t *);
extern const uint32_t fetch_tight[], fetch_tight_end[], fetch_untaken[], fetch_untaken_end[];
extern const uint32_t fetch_count[], fetch_count_end[], fetch_cross[], fetch_cross_end[];

static volatile uint32_t *const code = (void *)(TARGET | 0x20000000u);
static const struct body {
    const uint32_t *begin, *end;
    uint32_t tag, remaining;
} bodies[] = {
    [TIGHT] = {fetch_tight, fetch_tight_end, TIGHT_TAG, 0},
    [UNTAKEN] = {fetch_untaken, fetch_untaken_end, UNTAKEN_TAG, 0},
    [WARM] = {fetch_tight, fetch_tight_end, TIGHT_TAG, 0},
    [COUNT_ONLY] = {fetch_count, fetch_count_end, COUNT_TAG, 4},
    [CROSS] = {fetch_cross, fetch_cross_end, CROSS_TAG, 4},
};

static void fence(void)
{
    __asm__ volatile("sync" ::: "memory");
}

static void wait_for(uint32_t ticks)
{
    const uint32_t start = TICKS_READ();
    while (TICKS_READ() - start < ticks) {}
}

static void restore_refresh(void)
{
    const uint32_t saved = armed_refresh;
    if (saved) {
        const uint32_t current = *ri;
        if ((saved ^ current) & ~RI_BANK) {
            *ri = (saved & ~RI_BANK) | (current & RI_BANK);
            fence();
        }
        armed_refresh = 0;
    }
}

static void fault(exception_t *exception)
{
    restore_refresh();
    if (previous_handler)
        previous_handler(exception);
}

static void restore(void)
{
    restore_refresh();
    register_exception_handler(previous_handler);
    accu_overlap_ai_restore();
    accu_probe_restore_video();
}


static void devices(uint32_t snapshot[DEVICES])
{
    static volatile const uint32_t *const regs[DEVICES] = {
        (void *)0xa4040010u, (void *)0xa410000cu, (void *)0xa4500004u, (void *)0xa450000cu,
        (void *)0xa4600010u, (void *)0xa4800018u, (void *)0xa4300008u, (void *)0xa4100008u,
    };
    for (unsigned i = 0; i < DEVICES; ++i)
        snapshot[i] = *regs[i];
}

static bool quiet(const uint32_t *s)
{
    return (s[SP] & 0xd) == 1 && !(s[DPC] & 0x742) && !s[AI_LEN] &&
           !(s[AI_STATUS] & 0xc0000000) && !((s[PI] | s[SI]) & 3) && !(s[MI] & 0x37);
}

static bool drain_empty_audio(void)
{
    if (ai[1] || (ai[3] & 0x80000000))
        return false;
    ai[4] = 1520;
    ai[2] = 1;
    const uint32_t start = TICKS_READ();
    do {
        if (!ai[1] && !(ai[3] & 0xc0000000)) {
            ai[2] = 0;
            ai[3] = 0;
            fence();
            return true;
        }
    } while (TICKS_READ() - start < TICKS_FROM_MS(10));
    ai[2] = 0;
    return false;
}

static void program_video(const uint32_t mode[REGS])
{
    vi[0] = 0;
    for (unsigned i = 1; i < REGS; ++i)
        if (i != 4)
            vi[i] = mode[i];
    vi[0] = mode[0];
    fence();
}

static struct reading read_line(void)
{
    struct reading r;
    r.lo = TICKS_READ();
    r.line = vi[4];
    r.hi = TICKS_READ();
    return r;
}

static unsigned halfline(uint32_t value)
{
    return value & 0x3fe;
}

static bool select_windows(unsigned h, unsigned v, unsigned origin)
{
    const uint32_t start = TICKS_READ();
    do {
        if (halfline(vi[4]) == 522) {
            vi[1] = origin;
            vi[9] = h;
            vi[10] = v;
            fence();
            /* One complete field in the new mode before sampling. */
            wait_for(TICKS_FROM_MS(18));
            return vi[1] == origin && vi[9] == h && vi[10] == v;
        }
    } while (TICKS_READ() - start < TICKS_FROM_MS(40));
    return false;
}

static bool anchor(struct sample *s, unsigned line)
{
    struct reading old = read_line();
    const uint32_t start = old.lo;
    do {
        const struct reading next = read_line();
        if (halfline(old.line) == line - 2 && halfline(next.line) == line) {
            s->edge_lo = old.lo;
            s->edge_hi = next.hi;
            s->previous = old.line;
            s->current = next.line;
            return true;
        }
        old = next;
    } while (TICKS_READ() - start < TICKS_FROM_MS(40));
    return false;
}

static uint32_t *install(unsigned kind)
{
    const struct body *const body = &bodies[kind];
    const unsigned words = body->end - body->begin;
    code[-1] = GUARD;
    for (unsigned i = 0; i < WORDS; ++i)
        code[i] = i < words ? body->begin[i] : GUARD;
    fence();
    inst_cache_hit_invalidate((void *)TARGET, WORDS * sizeof(uint32_t));

    if (kind == WARM)
        return (void *)TARGET;
    return (void *)code;
}

static bool code_intact(unsigned kind)
{
    const struct body *const body = &bodies[kind];
    unsigned differences = code[-1] != GUARD;
    const unsigned words = body->end - body->begin;
    for (unsigned i = 0; i < WORDS; ++i)
        differences += code[i] != (i < words ? body->begin[i] : GUARD);
    report.guard_errors += differences;
    return !differences;
}

static unsigned prepare_sample(struct sample *s, unsigned line, unsigned age)
{
    s->h_start = vi[9];
    s->v_start = vi[10];
    if (!anchor(s, line))
        return BAD_EDGE;
    s->deadline = s->edge_hi + age;
    return 0;
}

static bool valid(const struct sample *s, unsigned line, unsigned kind, bool crosses)
{
    const struct body *const body = &bodies[kind];
    return s->tag == body->tag && s->remaining == body->remaining &&
           halfline(s->open.line) == line && halfline(s->close.line) == line + (crosses ? 2 : 0) &&
           s->outer_stop - s->outer_start < 2000 && s->inner_stop - s->inner_start > 0;
}

static unsigned within_line(struct sample *s, unsigned line, unsigned age, unsigned kind)
{
    uint32_t *const entry = install(kind);
    unsigned failed = prepare_sample(s, line, age);
    if (failed)
        return failed;
    measure_fetch(entry, s->deadline, s);
    if (!valid(s, line, kind, false))
        return BAD_SAMPLE;
    return code_intact(kind) ? 0 : BAD_CODE;
}

static unsigned inner_sweep(unsigned visit, unsigned visible)
{
    if (!select_windows(visible ? H_VISIBLE : 0, V_PASS, ORIGIN))
        return BAD_EDGE;
    if (!visit && !visible) {
        /* Prime the setup and call path ahead of the first short deadline. */
        struct sample warmup;
        const unsigned failed = within_line(&warmup, lines[0], ages[0], TIGHT);
        if (failed)
            return failed;
    }
    for (unsigned l = 0; l < LINES; ++l) {
        const unsigned line = l ^ visit;
        for (unsigned a = 0; a < AGES; ++a) {
            const unsigned age = visit ? AGES - 1 - a : a;
            for (unsigned b = 0; b < BODIES; ++b) {
                const unsigned kind = (age + line + visit) & 1 ? BODIES - 1 - b : b;
                struct sample *const s = &report.rows[visit][visible][line][age][kind];
                const unsigned failed = within_line(s, lines[line], ages[age], kind);
                if (failed)
                    return failed;
                s->sequence = ++report.completed;
            }
        }
    }
    return 0;
}

static unsigned crossing_sample(struct crossing *r, unsigned line, unsigned age, bool late, bool pause)
{
    uint32_t *const entry = install(CROSS);
    struct sample *const s = &r->sample;
    s->h_start = vi[9];
    s->v_start = vi[10];
    const unsigned failed = measure_fetch_cross(entry, line << 16 | age, r, pause ? &armed_refresh : NULL);
    if (pause) {
        wait_for(TICKS_FROM_MS(45));
        ++report.recovery;
    }
    if (failed)
        return failed;
    if (!(r->after & RI_ENABLE) || r->resume - r->pause >= PAUSE_MAX)
        return BAD_REFRESH;
    if (!valid(s, line, CROSS, late) || s->open.lo - s->deadline >= 256)
        return BAD_SAMPLE;
    if (!code_intact(CROSS))
        return BAD_CODE;
    return 0;
}

/* Compare the cost at the boundary with the within-line path. Uncached execution
 * still has a sequence of instruction addresses, even though no instruction line
 * is retained. */
static unsigned crossing_sweep(unsigned visit)
{
    for (unsigned i = 0; i < MODES; ++i) {
        const unsigned v = i ^ (visit & 1);
        if (!select_windows(0, v ? V_PASS : V_EMPTY, ORIGIN))
            return BAD_EDGE;
        if (!visit && !v) {
            struct crossing warmup;
            const unsigned failed = crossing_sample(&warmup, lines[0], cross_ages[0][0], false, false);
            if (failed)
                return failed;
        }

        for (unsigned l = 0; l < LINES; ++l) {
            const unsigned line = l ^ (visit & 1);
            for (unsigned a = 0; a < MODES; ++a) {
                const unsigned late = a ^ (visit & 1);
                for (unsigned r = 0; r < MODES; ++r) {
                    const unsigned pause = r ^ ((visit + v + line + late) & 1);
                    struct crossing *const r = &report.cross[visit][v][pause][line][late];
                    const unsigned failed = crossing_sample(r, lines[line], cross_ages[visit][late], late, pause);
                    if (failed)
                        return failed;
                    r->sample.sequence = ++report.cross_completed;
                }
            }
        }
    }
    return 0;
}

static unsigned origin_sweep(unsigned visit)
{
    const unsigned reverse = visit & 1;
    for (unsigned m = 0; m < MODES; ++m) {
        const unsigned visible = m ^ reverse;
        for (unsigned l = 0; l < LINES; ++l) {
            const unsigned line = l ^ reverse;
            for (unsigned a = 0; a < ORIGIN_AGES; ++a) {
                const unsigned age = reverse ? ORIGIN_AGES - 1 - a : a;
                for (unsigned o = 0; o < MODES; ++o) {
                    const unsigned shifted = o ^ ((visit + visible + line + age) & 1);
                    const unsigned origin = shifted ? shifted_origins[line] : ORIGIN;
                    struct origin_trial *const r = &report.origin_rows[visit][visible][line][age][shifted];
                    if (!select_windows(visible ? H_VISIBLE : 0, V_PASS, origin))
                        return BAD_EDGE;
                    const unsigned failed = within_line(&r->sample, lines[line], origin_ages[age], TIGHT);
                    if (failed)
                        return failed;
                    r->origin = vi[1];
                    if (r->origin != origin)
                        return BAD_SAMPLE;
                    r->sample.sequence = ++report.origin_completed;
                }
            }
        }
    }
    return 0;
}

#include "ifetch_vertical.inc"
#include "ifetch_count.inc"
#include "ifetch_count_reset.inc"
#include "ifetch_count_consecutive.inc"
#include "ifetch_count_epoch_edge.inc"
#include "ifetch_posted_opcode.inc"
#include "ifetch_count_branch.inc"
#include "ifetch_count_store.inc"
#include "ifetch_count_two_stores.inc"
#include "ifetch_sp_copy.inc"
#include "ifetch_pi_word_slopes.inc"
#include "ifetch_sp_strobe.inc"
#include "ifetch_sp_adjacent_cart.inc"
#include "ifetch_sp_local_strobe.inc"
#include "ifetch_sp_fetch_isolation.inc"
#include "ifetch_sp_pause_aperture.inc"
#include "ifetch_sp_pause_mixed.inc"
#include "ifetch_sp_pause_pair.inc"
#include "ifetch_sp_pause_load.inc"
#include "ifetch_sp_cached_horizontal.inc"
#include "ifetch_sp_pause_turn.inc"
#include "ifetch_sp_consumer_redirect.inc"
#include "ifetch_sp_guard_readback.inc"
#include "ifetch_sp_cart_horizontal.inc"
#include "ifetch_sp_cart_pipeline.inc"
#include "ifetch_ri_bus.inc"
#include "ifetch_sp_train.inc"
#include "ifetch_sp_slip.inc"
#include "ifetch_sp_two_edge.inc"
#include "ifetch_sp_mixed_return.inc"
#include "ifetch_sp_paired_opportunity.inc"
#include "ifetch_sp_incoming.inc"
#include "ifetch_dmem_copy.inc"
#include "ifetch_sp_owner.inc"
#include "ifetch_sp_dma_port.inc"
#include "ifetch_instruction_latch.inc"
#include "ifetch_instruction_replacement.inc"

static void test(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (get_memory_size() != 0x800000u) {
        accu_skip(result, ACCU_SKIP_EXPANSION);
        return;
    }

    const unsigned parameter = accu_test_argument();
    if (parameter == SDP_FORWARD || parameter == SDP_REVERSE) {
        sdp_run(result, parameter);
        return;
    }
    if (parameter == OWNER_FORWARD || parameter == OWNER_REVERSE) {
        owner_run(result, parameter);
        return;
    }
    if (parameter >= SOA_FORWARD && parameter <= SOA_CUT_REVERSE) {
        soa_run(result, parameter);
        return;
    }
    if (parameter == SIL_FORWARD || parameter == SIL_REVERSE) {
        sil_run(result, parameter);
        return;
    }
    if (parameter >= SIL2_RAM_FORWARD && parameter <= SIL2_IMEM_REVERSE) {
        sil2_run(result, parameter);
        return;
    }
    if (parameter >= SIP_IMEM_FORWARD && parameter <= SIP_PAUSE_DMEM_REVERSE) {
        sip_run(result, parameter);
        return;
    }
    if (parameter >= SLP_FORWARD && parameter <= SLP_SHIFT_REVERSE) {
        slp_run(result, parameter);
        return;
    }
    if (parameter >= SLM_FORWARD && parameter <= SLM_ALT_REVERSE) {
        slm_run(result, parameter);
        return;
    }
    if (parameter >= SPR_FORWARD && parameter <= SPR_SINGLE_REVERSE) {
        spr_run(result, parameter);
        return;
    }
    if (parameter >= SLT_FORWARD && parameter <= SLT_PREFIX_REVERSE) {
        slt_run(result, parameter);
        return;
    }
    if (parameter == RBS_FORWARD || parameter == RBS_REVERSE) {
        rbs_run(result, parameter);
        return;
    }
    if ((parameter >= SML_FORWARD && parameter <= SML_ROT_ENDS_REVERSE) ||
        (parameter >= SCL_SHORT_FORWARD && parameter <= SCL_LAST)) {
        sml_run(result, parameter);
        return;
    }
    if (parameter == SGR_FORWARD || parameter == SGR_REVERSE) {
        sgr_run(result, parameter);
        return;
    }
    if (parameter >= SMR_FORWARD && parameter <= SMR_REVERSE) {
        smr_run(result, parameter);
        return;
    }
    if (parameter >= CWH_QUIET_FORWARD && parameter <= CWH_LAST) {
        cwh_run(result, parameter);
        return;
    }
    if (parameter == CPD_FORWARD || parameter == CPD_REVERSE) {
        cpd_run(result, parameter);
        return;
    }
    if ((parameter >= CHR_FORWARD && parameter <= CHR_LAST) ||
        (parameter >= CHR_GRID_FORWARD && parameter <= CHR_GRID_LAST)) {
        chr_run(result, parameter);
        return;
    }
    if ((parameter >= SMT_FORWARD && parameter <= SMT_LAST) ||
        (parameter >= SMT_LATE_FORWARD && parameter <= SMT_LATE_LAST) ||
        (parameter >= SMT_TIGHT_FORWARD && parameter <= SMT_OPERAND_REVERSE)) {
        smt_run(result, parameter);
        return;
    }
    if ((parameter >= SPL_FORWARD && parameter <= SPL_LAST) ||
        (parameter >= SPL_HOLD_FORWARD && parameter <= SPL_HOLD_REVERSE)) {
        spl_run(result, parameter);
        return;
    }
    if (parameter >= SPP_FORWARD && parameter <= SPP_LAST) {
        spp_run(result, parameter);
        return;
    }
    if (parameter >= SPM_FORWARD && parameter <= SPM_DOUBLE_REVERSE) {
        spm_run(result, parameter);
        return;
    }
    if (parameter == DCC_FORWARD || parameter == DCC_REVERSE ||
        parameter == DCC_FIRST_FORWARD || parameter == DCC_FIRST_REVERSE ||
        parameter == DCC_ODD_FORWARD || parameter == DCC_ODD_REVERSE) {
        dcc_run(result, parameter);
        return;
    }
    if (parameter == SPA_FORWARD || parameter == SPA_REVERSE) {
        spa_run(result, parameter);
        return;
    }
    if (parameter == SAC_FORWARD || parameter == SAC_REVERSE) {
        sac_run(result, parameter);
        return;
    }
    if (parameter == SFI_FORWARD || parameter == SFI_REVERSE ||
        parameter == SFI_FOCUS_FORWARD || parameter == SFI_FOCUS_REVERSE) {
        sfi_run(result, parameter);
        return;
    }
    if (parameter == LOCAL_FORWARD || parameter == LOCAL_REVERSE ||
        parameter == LOOP_FORWARD || parameter == LOOP_REVERSE) {
        local_strobe_run(result, parameter);
        return;
    }
    if (parameter == STROBE_FORWARD || parameter == STROBE_REVERSE) {
        strobe_run(result, parameter);
        return;
    }
    if (parameter == SCS_FORWARD || parameter == SCS_REVERSE) {
        scs_run(result, parameter);
        return;
    }
    if (parameter == CTS_FORWARD || parameter == CTS_REVERSE) {
        cts_run(result, parameter);
        return;
    }
    if (parameter == CSS_FORWARD || parameter == CSS_REVERSE) {
        css_run(result, parameter);
        return;
    }
    if (parameter == CBI_FORWARD || parameter == CBI_REVERSE) {
        cbi_run(result, parameter);
        return;
    }
    if (parameter == CCR_FORWARD || parameter == CCR_REVERSE) {
        ccr_run(result, parameter);
        return;
    }
    if (parameter >= SCE_FORWARD && parameter <= SCE_CONTROL_REVERSE) {
        sce_run(result, parameter);
        return;
    }
    if (parameter >= SCE_MAIN_FORWARD && parameter <= SCE_ALIAS_REVERSE) {
        sce_sweep_run(result, parameter);
        return;
    }
    /* SCT1 exchanges the immediate consumer in the SCR1 terminal path. */
    if (parameter == SCR_FORWARD || parameter == SCR_REVERSE ||
        parameter == SCT_FORWARD || parameter == SCT_REVERSE ||
        parameter == SCT_SP_FORWARD || parameter == SCT_SP_REVERSE) {
        scr_run(result, parameter);
        return;
    }
    if (parameter == YRF_FORWARD || parameter == YRF_REVERSE) {
        accu_ifetch_younger_refill(result, parameter);
        return;
    }
    if (!accu_probe_claim_ai_video(result))
        return;
    const bool vertical_only = parameter == ACCU_IFETCH_VERTICAL_SCOPE;
    const bool publication = parameter == ACCU_IFETCH_COUNT_SCOPE;
    const size_t bytes = publication
        ? offsetof(struct ifetch_uncached_report, publication) + sizeof report.publication
        : vertical_only
        ? offsetof(struct ifetch_uncached_report, vertical) + sizeof report.vertical
        : sizeof report;

    memset(&report, 0, bytes);
    report.magic = publication ? COUNT_MAGIC : vertical_only ? VERTICAL_MAGIC : MAGIC;
    report.version = vertical_only || publication ? 1 : 2;
    report.tv = get_tv_type();
    report.ram = get_memory_size();
    report.origin = ORIGIN;
    report.target = TARGET;
    report.ri_initial = *ri;
    if (report.tv != TV_NTSC || report.ram != 0x800000 || !(report.ri_initial & RI_ENABLE)) {
        report.failed = BAD_SETUP;
    } else {
        C0_WRITE_STATUS(C0_STATUS() & ~1u);
        previous_handler = register_exception_handler(fault);
        accu_on_cleanup(restore);

        uint32_t saved[REGS];
        for (unsigned i = 0; i < REGS; ++i)
            saved[i] = vi[i];
        vi[0] = 0;
        /* All three overlapping origins show the same opaque RGBA16 pixels. */
        const unsigned pixel_words = WIDTH * HEIGHT / 2 + (2 * ORIGIN_SHIFT) / sizeof(uint32_t);
        for (unsigned i = 0; i < pixel_words; ++i)
            pixels[i] = PIXEL_PAIR;
        const uint32_t mode[REGS] = {
            VI_CONTROL, ORIGIN, WIDTH, 1023, 0, 0x03e52239, 525, 3093, 0x0c150c15,
            0, V_PASS, 0x000e0204, 512, 1024,
        };
        const bool audio_ok = drain_empty_audio();
        devices(report.before);

        if (!audio_ok || !quiet(report.before)) {
            report.failed = BAD_DEVICE;
        } else {
            program_video(mode);
            wait_for(TICKS_FROM_MS(18));
            for (unsigned i = 0; i < REGS; ++i)
                report.vi[i] = vi[i];
            if (publication) {
                report.failed = count_sweep();
            } else if (vertical_only) {
                report.failed = vertical_sweep();
            } else {
                for (unsigned visit = 0; visit < VISITS && !report.failed; ++visit)
                    for (unsigned m = 0; m < MODES && !report.failed; ++m)
                        report.failed = inner_sweep(visit, m ^ visit);
                for (unsigned visit = 0; visit < CROSS_VISITS && !report.failed; ++visit)
                    report.failed = crossing_sweep(visit);
                for (unsigned visit = 0; visit < ORIGIN_VISITS && !report.failed; ++visit)
                    report.failed = origin_sweep(visit);
            }
            for (unsigned i = 0; i < pixel_words; ++i)
                report.pixel_errors += pixels[i] != PIXEL_PAIR;
            if (report.pixel_errors)
                report.failed |= BAD_CODE;
            devices(report.after);
            if (!quiet(report.after) || report.before[DEVICE_DPC_CURRENT] != report.after[DEVICE_DPC_CURRENT])
                report.failed |= BAD_DEVICE;
        }
        restore_refresh();
        program_video(saved);
    }
    report.ri_final = *ri;

    if ((publication || vertical_only) && ((report.ri_final ^ report.ri_initial) & ~RI_BANK))
        report.failed |= BAD_REFRESH;
    report.ready = 1;
    data_cache_hit_writeback(&report, bytes);
    accu_probe_capture(PROBE_ID, &report, bytes);
    if (vertical_only && !report.failed)
        vertical_score(result);
    else
        accu_exact(result, report.failed, 0);
}

static const struct accu_parameter_range ranges_1457[] = {
    {ACCU_IFETCH_VERTICAL_SCOPE, LOCAL_REVERSE, 4, "Scope"},
    {SFI_FORWARD, SFI_REVERSE, 4, "SFI1 single SP store"},
    {SFI_FOCUS_FORWARD, SFI_FOCUS_REVERSE, 4, "SFI1 slot 166"},
    {LOOP_FORWARD, LOOP_REVERSE, 4, "SLE1 IMEM loop edge"},
    {SAC_FORWARD, SAC_REVERSE, 4, "SAC1 adjacent SP store and PI read"},
    {SPA_FORWARD, SPA_REVERSE, 4, "SPA1 horizontal edge with refresh paused"},
    {DCC_FORWARD, DCC_REVERSE, 4, "DCC1 boot-shaped DMEM copy"},
    {DCC_FIRST_FORWARD, DCC_FIRST_REVERSE, 4, "DCC2 first cartridge word supply"},
    {DCC_ODD_FORWARD, DCC_ODD_REVERSE, 4, "DCC3 odd LAT and queued store"},
    {SPM_FORWARD, SPM_LAST, 1, "SPM1 short SP store with refresh paused"},
    {SPM_DOUBLE_FORWARD, SPM_DOUBLE_REVERSE, 1, "SPM1 two horizontal opportunities"},
    {SPP_FORWARD, SPP_LAST, 1, "SPP1 paired SP stores at a horizontal opportunity"},
    {SPL_FORWARD, SPL_LAST, 1, "SPL1 SP data reads at a horizontal opportunity"},
    {SPL_HOLD_FORWARD, SPL_HOLD_REVERSE, 1, "SPL1 shifted horizontal opening and reciprocal order"},
    {CHR_FORWARD, CHR_LAST, 1, "CHR1 cached data read at a horizontal opportunity"},
    {SMT_FORWARD, SMT_LAST, 1, "SMT1 SP stores and reads at a horizontal opportunity"},
    {CHR_GRID_FORWARD, CHR_GRID_LAST, 1, "CHR1 independent horizontal read phases and shifted slot"},
    {SMT_LATE_FORWARD, SMT_LATE_LAST, 1, "SMT1 shifted adjacent SP reads at a horizontal opportunity"},
    {CWH_QUIET_FORWARD, CWH_LAST, 1, "CWH1 six-slot SP cartridge copy at a horizontal opportunity"},
    {SMT_TIGHT_FORWARD, SMT_TIGHT_LAST, 1, "SMT1 single SP store and load separated by zero to two ALUs"},
    {SMT_LEAD_FORWARD, SMT_LEAD_LAST, 1, "SMT1 early horizontal shoulder for a single SP store and load"},
    {SMT_REDIRECT_FORWARD, SMT_REDIRECT_LAST, 1, "SMT1 SP load after a taken branch or straight DMEM control"},
    {SMT_XOR_FORWARD, SMT_XOR_LAST, 1, "SMT1 immediate dependent and independent SP load XOR"},
    {SMT_FOCUS_FORWARD, SMT_FOCUS_REVERSE, 1, "SMT1 focused SP load XOR with an independent intervening ALU"},
    {SMT_OPERAND_FORWARD, SMT_OPERAND_REVERSE, 1, "SMT1 crossed SP load destination and consumer source ports"},
    {SMR_FORWARD, SMR_REVERSE, 1, "SMT1 redirected immediate SP load consumers and data banks"},
    {SGR_FORWARD, SGR_REVERSE, 1, "SGR1 SP refresh guard readback"},
    {SML_FORWARD, SML_SPACED_REVERSE, 1, "SML1 sustained SP instruction and data trains"},
    {SML_ROT_FORWARD, SML_ROT_SPACED_REVERSE, 1, "SML1 one-opportunity full-group rotations"},
    {SML_ROT_SEAM_FORWARD, SML_ROT_SEAM_REVERSE, 1, "SML1 straight and taken unrolled seams"},
    {SML_ROT_ENDS_FORWARD, SML_ROT_ENDS_REVERSE, 1, "SML1 entry and exit opportunities"},
    {SIP_IMEM_FORWARD, SIP_PAUSE_DMEM_REVERSE, 1, "SIP1 SP instruction and data memory turnaround"},
    {RBS_FORWARD, RBS_REVERSE, 1, "RBS1 PI publication, horizontal SP fetch and BANK visibility"},
    {SCL_SHORT_FORWARD, SCL_SHORT_LAST, 1, "SML1 short single SW/LW clusters"},
    {SCL_LONG_FORWARD, SCL_LAST, 1, "SML1 repeating SW/LW clusters"},
    {SLP_FORWARD, SLP_REVERSE, 1, "SLP1 alternating SP trips and equal-prefix cuts"},
    {SLP_LONG_FORWARD, SLP_LONG_REVERSE, 1, "SLP1 sustained alternating SP trips"},
    {SLP_SHIFT_FORWARD, SLP_SHIFT_REVERSE, 1, "SLP1 sustained alternating SP trips at shifted H_SYNC"},
    {SLT_FORWARD, SLT_REVERSE, 1, "SLT1 two horizontal edges and late SP acquisition cuts"},
    {SLT_ALT_FORWARD, SLT_ALT_REVERSE, 1, "SLT1 two-edge cuts at H_SYNC 2047"},
    {SLT_HOLD_FORWARD, SLT_HOLD_REVERSE, 1, "SLT1 four-, sixteen- and 256-edge holdouts"},
    {SLT_PREFIX_FORWARD, SLT_PREFIX_REVERSE, 1, "SLT1 equal prefixes before the second-edge data access"},
    {SLM_FORWARD, SLM_REVERSE, 1, "SLT1 mixed second-edge return and quiet suffix"},
    {SLM_SINGLE_FORWARD, SLM_SINGLE_REVERSE, 1, "SLT1 translated single-edge return"},
    {SLM_ALT_FORWARD, SLM_ALT_REVERSE, 1, "SLT1 alternate mixed return"},
    {SPR_FORWARD, SPR_REVERSE, 1, "SLT1 paired subject and RAM restoration"},
    {SPR_SHORT_FORWARD, SPR_SHORT_REVERSE, 1, "SLT1 paired subject with shorter divider"},
    {SPR_LONG_FORWARD, SPR_LONG_REVERSE, 1, "SLT1 paired subject with longer divider"},
    {SPR_SINGLE_FORWARD, SPR_SINGLE_REVERSE, 1, "SLT1 falling single-edge subject control"},
    {CPD_FORWARD, CPD_REVERSE, 1, "CPD1 cartridge-to-DMEM pipeline, equal prefixes and repeated calls"},
    {CCR_FORWARD, CCR_REVERSE, 1, "CCR1 consecutive Count returns from halted SP memory"},
    {SCE_FORWARD, SCE_REVERSE, 1, "SCE1 Count consumers and independent elapsed time from DMEM"},
    {SCE_IMEM_FORWARD, SCE_IMEM_REVERSE, 1, "SCE1 Count consumers and independent elapsed time from IMEM"},
    {SCE_CONTROL_FORWARD, SCE_CONTROL_REVERSE, 1, "SCE1 consecutive Count reads and uncached RDRAM holdout"},
    {SCE_MAIN_FORWARD, SCE_MAIN_REVERSE, 1, "SCE1 control writes and Count consumers in uncached RDRAM"},
    {SCE_LINE_FORWARD, SCE_LINE_REVERSE, 1, "SCE1 control writes across a neighboring fetch line"},
    {SCE_BANK_FORWARD, SCE_BANK_REVERSE, 1, "SCE1 control writes in a second RDRAM bank"},
    {SCE_ALIAS_FORWARD, SCE_ALIAS_REVERSE, 1, "SCE1 control writes at the warmed cached alias"},
    {SOA_FORWARD, SOA_REVERSE, 1, "SOA1 posted store position in uncached RDRAM instruction fetches"},
    {SOA_HOT_FORWARD, SOA_HOT_REVERSE, 1, "SOA1 posted store position at the warmed alias"},
    {SOA_SINK_FORWARD, SOA_SINK_REVERSE, 1, "SOA1 store destinations, paired stores and width"},
    {SOA_CUT_FORWARD, SOA_CUT_REVERSE, 1, "SOA1 equal-prefix store and instruction cuts"},
    {SIL_FORWARD, SIL_REVERSE, 1, "SIL1 uncached instruction word replacement"},
    {OWNER_FORWARD, OWNER_REVERSE, 1, "SPO1 halted SP fetch under nontransferring RCP state"},
    {SDP_FORWARD, SDP_REVERSE, 1, "SDF1 halted SP fetch during a disjoint DMA"},
    {SIL2_RAM_FORWARD, SIL2_RAM_REVERSE, 1, "SIL2 RDRAM instruction replacement and redirect control"},
    {SIL2_DMEM_FORWARD, SIL2_DMEM_REVERSE, 1, "SIL2 DMEM instruction replacement and redirect"},
    {SIL2_IMEM_FORWARD, SIL2_IMEM_REVERSE, 1, "SIL2 IMEM instruction replacement and redirect"},
};

static const struct accu_parameters parameters_1457 = {
    .ranges = ranges_1457,
    .range_count = sizeof ranges_1457 / sizeof ranges_1457[0],
};

const struct accu_test_meta accu_meta_1457 = {
    .parameters = &parameters_1457
};

#include "ifetch_sp_store_return.inc"
#include "ifetch_sp_odd_return.inc"
#include "ifetch_sp_count_publication.inc"
#include "ifetch_sp_local_walk.inc"
#include "ifetch_sp_immediate.inc"
#include "ifetch_sp_branch_distance.inc"

ACCU_TEST_TABLE(accu_ifetch_uncached_tests) = {
    ACCU_ON_DEMAND(ACCU_IFETCH_UNCACHED, "cpu.ifetch-uncached", test, .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_1457),
    {SRT_ID, "cpu.sp-store-hot-return-tail", srt_test, .expansion = true,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_reciprocal_scope},
    {SOR_ID, "pi.odd-latency-sp-return (CPU clocks)", sor_test,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_4055},
    {SCP_ID, "cpu.sp-store-count-publication (CPU clocks)", scp_test,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_reciprocal_scope},
    {SLW_DMEM_ID, "cpu.sp-local-walk-dmem (CPU clocks)", slw_dmem,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_reciprocal_scope},
    {SLW_IMEM_ID, "cpu.sp-local-walk-imem (CPU clocks)", slw_imem,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_reciprocal_scope},
    {SLI_ID, "cpu.sp-local-immediate-store (CPU clocks)", sli_test,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_reciprocal_scope},
    {SBD_ID, "cpu.sp-store-branch-distance (CPU clocks)", sbd_test,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_reciprocal_scope},
    {0},
};
