#include "vi_fetch_priority_layout.h"
#include "fault.h"
#include "probe_capture.h"
#include "probe_devices.h"
#include "rdp/rdp_test.h"

#include "rdp/rdp_vi.h"
#include "refresh.h"
#include "rdram_fixtures.h"
#include "scratch_code.h"
#include "test_policy.h"

#include <rdk.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

enum {
    ID = 4027, MAGIC = 0x56465031, SLOTS = 128, MAX_ROWS = 320,
    CODE_PA = 0x1a8000, SOURCE_PA = 0x1b4000, REMOTE_PA = 0x5b4000,
    BLOCK = 128, PITCH = 320, SP_SHORT = 0x3c0, SP_LONG = 0x800, DEMAND = 0x540,
    SHORT_LOCAL = 0x100, LONG_LOCAL = 0x400, LONG_BYTES = 1024,
    SCAN_CTRL = 0x3303, VI_DIAG = 0x3880, VI_ACTIVE = 0x00a100a3, VI_EMPTY = 0x00a100a1,
    PORT = 127, RI_BANK = 0x10000, RI_ENABLE = 0x20000,
    ACCU_vfp_source_OFFSET = SOURCE_PA - (ACCU_SCRATCH_BASE & 0x1fffffff),
    ACCU_vfp_source_BYTES = 0x1000,
};
enum { ORDINARY, SHIFTED, EMPTY };
enum { CAL, SP_JOINT, SP_TAP, CPU_LOAD, QUEUE_QUIET, QUEUE_STATUS, QUEUE_LOCAL };
enum {
    BAD_SETUP = 1, BAD_BEAM = 2, BAD_RI = 4, BAD_BANK = 8, BAD_RAM = 16,
    BAD_SP = 32, BAD_RESTORE = 64, BAD_CUT = 128,
};
#define RAM_TAG UINT32_C(0x4a1200e0)
#define DONOR_TAG UINT32_C(0xb7a600e0)
#define SP_TAG UINT32_C(0x6f4800e0)
#define SP_BLOCK UINT32_C(0xc8420100)
#define SENTINEL UINT32_C(0x952461e0)
#define OLD UINT32_C(0x235a904c)
#define GUARD UINT32_C(0x8b12e46a)
#define CPU_WORD UINT32_C(0x0421ea64)

struct edge { uint32_t lo, hi; };
struct step {
    uint32_t age, op, address, data_hi, data_lo;
    struct edge at;
    uint32_t value;
};
struct clock {
    struct step step[VFP_MAX_STEPS];
    uint32_t count;
    struct edge beam;
    uint32_t beam_before, beam_at;
    struct edge ri;
    uint32_t ri_before, ri_at;
    struct edge stop;
    uint32_t stop_line, done;
};
struct case_plan {
    uint32_t mode, block, path, focus;
    uint32_t donor, competitor, observer;
};
struct row {
    struct case_plan plan;
    uint32_t order, placement, flags, source, h, v;
    uint32_t before_port, stop_port, after_ri, sp_status, sp_dram, sp_len, mi;
    uint32_t opponent[2], guard_errors, bank_errors;
    struct clock c;
    uint32_t banks[SLOTS];
};
struct report {
    uint32_t magic, version, profile, expected, count, flags, stride, elapsed;
    uint32_t origin, code, sites[6], pitch, config, line, port, owns_bank;
    uint32_t previous_ri, final_ri, saved_video[15], restored_video[15];
    uint32_t previous_banks[SLOTS], restored_banks[SLOTS];
    struct row row[MAX_ROWS];
};
#define CODE ACCU_SCRATCH(paced_wrap_code)
#define LIVE (*(struct clock *)ACCU_SCRATCH(paced_wrap_work))
#define PACKET (*(struct report *)ACCU_SCRATCH(probe_packet))
static volatile uint32_t *const vi = (void *)0xa4400000u;
static volatile uint32_t *const sp = (void *)0xa4040000u;
static volatile uint32_t *const dmem = (void *)0xa4000000u;
static volatile const uint32_t *const ri = (void *)0xa4700010u;
static volatile const uint32_t *const mi = (void *)0xa4300008u;
extern const uint32_t vfp_start[], vfp_end[], vfp_donor[], vfp_own[], vfp_follow[], vfp_cpu[], vfp_local[], vfp_status[];

ACCU_SCRATCH_CHECK(vfp_source, 0x1000, 64);
ACCU_SCRATCH_BEFORE(paced_wrap_code, vfp_source);
ACCU_SCRATCH_BEFORE(vfp_source, paced_wrap_work);
_Static_assert(sizeof(struct step) == VFP_STEP_BYTES && offsetof(struct clock, beam) == VFP_BEAM_LO &&
               offsetof(struct clock, ri) == VFP_RI_LO && offsetof(struct clock, stop) == VFP_STOP_LO &&
               sizeof LIVE == VFP_CLOCK_BYTES && sizeof LIVE <= ACCU_paced_wrap_work_BYTES &&
               sizeof(struct row) == 788 && sizeof PACKET <= ACCU_probe_packet_BYTES,
               "VFP1 installed clock and packet");

static volatile uint32_t *ram(uint32_t physical)
{
    return (void *)(uintptr_t)(0xa0000000u | physical);
}

/* Stop the VI before selecting any diagnostic slot. These are the four
   data and auxiliary lanes used by the existing VI bank fixtures. */
static void bank_read(uint32_t *out)
{
    for (unsigned i = 0; i < SLOTS; ++i) {
        vi[14] = i;
        out[i] = vi[15];
    }
    vi[14] = PORT;
    dma_barrier();
}

static void bank_write(const uint32_t *in)
{
    for (unsigned i = 0; i < SLOTS; ++i) {
        vi[14] = i;
        vi[15] = in[i];
    }
    vi[14] = PORT;
    dma_barrier();
}

static uint32_t seed(unsigned i)
{
    if (i % 4 == 3)
        return 0;
    if (i % 4 == 2)
        return 0xff;
    return SENTINEL | (i << 8);
}

static uint32_t tag(unsigned word, bool new)
{
    return (new ? DONOR_TAG : RAM_TAG) | (word << 8);
}

static void restore(void)
{
    struct report *const p = &PACKET;
    vi[0] = 0;
    dma_barrier();
    if (p->owns_bank) {
        vi[0] = VI_DIAG;
        dma_barrier();
        bank_write(p->previous_banks);
        bank_read(p->restored_banks);
        vi[14] = p->saved_video[14];
        p->restored_video[14] = vi[14];
        for (unsigned i = 0; i < SLOTS; ++i)
            if (p->restored_banks[i] != p->previous_banks[i])
                p->flags |= BAD_RESTORE;
    }
    vi[0] = 0;
    dma_barrier();
    accu_probe_restore_sp_video();
    for (unsigned i = 0; i < 14; ++i) {
        p->restored_video[i] = vi[i];
        if (i != 4 && p->restored_video[i] != p->saved_video[i])
            p->flags |= BAD_RESTORE;
    }
    p->final_ri = ri[0];
    if (((p->final_ri ^ p->previous_ri) & ~RI_BANK) ||
        (p->owns_bank && p->restored_video[14] != p->saved_video[14]))
        p->flags |= BAD_RESTORE;
}

static void capture(struct accu_result *result)
{
    struct report *const p = &PACKET;
    p->elapsed = TICKS_READ() - p->elapsed;
    if (result->kind != ACCU_FAULT)
        accu_exact(result, p->flags, 0);
    accu_probe_capture(ID, p, offsetof(struct report, row) + p->count * sizeof *p->row);
}

static bool wait_line(unsigned line)
{
    const uint32_t start = TICKS_READ();
    unsigned previous = vi[4] & 0x3fe;
    do {
        const unsigned now = vi[4] & 0x3fe;
        if (previous == line - 2 && now == line)
            return true;
        previous = now;
    } while (TICKS_READ() - start < TICKS_FROM_MS(43));
    return false;
}

static bool set_mode(struct row *r)
{
    static const uint32_t mode[] = {
        0, 0, PITCH, 1023, 0, 0x03e52239, 525, 3093, 0x0c150c15, 0, VI_EMPTY, 0x000e0204, 512, 0,
    };
    uint32_t pattern[SLOTS];
    for (unsigned i = 0; i < SLOTS; ++i)
        pattern[i] = seed(i);
    vi[0] = VI_DIAG;
    dma_barrier();
    bank_write(pattern);
    bank_read(r->banks);
    if (memcmp(r->banks, pattern, sizeof pattern))
        r->flags |= BAD_BANK;
    vi[0] = 0;
    dma_barrier();
    for (unsigned i = 1; i < sizeof mode / sizeof *mode; ++i)
        if (i != 4)
            vi[i] = mode[i];
    vi[1] = r->source;
    vi[0] = SCAN_CTRL;
    dma_barrier();
    if (!wait_line(150))
        return false;
    /* The preceding field segment ran an empty vertical window. The
       diagnostic port will remain parked until CURRENT 164 is stopped. */
    vi[9] = r->h;
    vi[10] = r->v;
    dma_barrier();
    r->before_port = vi[14];
    return vi[1] == r->source && vi[2] == PITCH && vi[12] == 512 && vi[13] == 0 &&
           vi[9] == r->h && vi[10] == r->v;
}

static void stage(struct row *r)
{
    const unsigned source = r->source;
    volatile uint32_t *const frame = ram(source);
    volatile uint32_t *const small = ram(source + SP_SHORT);
    volatile uint32_t *const long_row = ram(source + SP_LONG);
    frame[-1] = frame[64] = GUARD;
    for (unsigned i = 0; i < 64; ++i)
        frame[i] = tag(i, false);
    small[-1] = small[2] = GUARD;
    small[0] = SP_TAG;
    small[1] = SP_TAG ^ 0x01000100;
    long_row[-1] = long_row[LONG_BYTES / 4] = GUARD;
    for (unsigned i = 0; i < LONG_BYTES / 4; ++i)
        long_row[i] = SP_BLOCK ^ i;
    *ram(source + DEMAND) = CPU_WORD;

    sp[4] = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_BROKE | SP_WSTATUS_CLEAR_INTR;
    dmem[SHORT_LOCAL / 4 - 1] = dmem[SHORT_LOCAL / 4 + 2] = GUARD;
    dmem[SHORT_LOCAL / 4] = dmem[SHORT_LOCAL / 4 + 1] = OLD;
    dmem[LONG_LOCAL / 4 - 1] = dmem[(LONG_LOCAL + LONG_BYTES) / 4] = GUARD;
    for (unsigned i = 0; i < LONG_BYTES / 4; ++i)
        dmem[LONG_LOCAL / 4 + i] = OLD;
    sp[0] = LONG_LOCAL;
    sp[1] = source + SP_LONG;
    dma_barrier();
}

static void add_step(struct clock *c, const struct step *step)
{
    if (c->count >= VFP_MAX_STEPS)
        return;
    unsigned i = c->count++;
    while (i && c->step[i - 1].age > step->age) {
        c->step[i] = c->step[i - 1];
        --i;
    }
    c->step[i] = *step;
}

static bool queued(unsigned path)
{
    return path >= QUEUE_QUIET;
}

static bool sp_live(unsigned path)
{
    return path == SP_JOINT || path == SP_TAP || queued(path);
}

static void plan_steps(struct row *r)
{
    const struct case_plan *const plan = &r->plan;
    struct clock *const c = &r->c;
    const unsigned word = plan->block * (BLOCK / 4);
    if (plan->donor)
        add_step(c, &(struct step){plan->donor, VFP_DONOR, (uintptr_t)ram(r->source + 4 * word),
                                   tag(word, true), tag(word + 1, true)});
    if (sp_live(plan->path))
        add_step(c, &(struct step){plan->competitor, VFP_FOLLOW, r->source + SP_SHORT, SHORT_LOCAL, 7});
    if (queued(plan->path))
        add_step(c, &(struct step){plan->competitor - 14, VFP_INCUMBENT, 0, 0, LONG_BYTES - 1});
    if (plan->path == CPU_LOAD)
        add_step(c, &(struct step){plan->competitor, VFP_CPU, (uintptr_t)ram(r->source + DEMAND)});
    if (plan->path == SP_TAP || plan->path == QUEUE_LOCAL)
        add_step(c, &(struct step){plan->observer, VFP_LOCAL, (uintptr_t)&dmem[SHORT_LOCAL / 4]});
    if (plan->path == QUEUE_STATUS)
        add_step(c, &(struct step){plan->observer, VFP_STATUS});
    if (!c->count)
        add_step(c, &(struct step){plan->focus, VFP_SHAM});
}

static void verify_memory(struct row *r)
{
    const unsigned source = r->source;
    const unsigned donor_word = r->plan.block * (BLOCK / 4);
    volatile const uint32_t *const frame = ram(source);
    volatile const uint32_t *const small = ram(source + SP_SHORT);
    volatile const uint32_t *const long_row = ram(source + SP_LONG);
    const bool live = sp_live(r->plan.path);
    const bool incumbent = queued(r->plan.path);
    r->guard_errors = frame[-1] != GUARD || frame[64] != GUARD ||
                      small[-1] != GUARD || small[2] != GUARD ||
                      long_row[-1] != GUARD || long_row[LONG_BYTES / 4] != GUARD ||
                      *ram(source + DEMAND) != CPU_WORD;
    for (unsigned i = 0; i < 64; ++i)
        r->guard_errors += frame[i] != tag(i, r->plan.donor && i >= donor_word && i <= donor_word + 1);
    for (unsigned i = 0; i < LONG_BYTES / 4; ++i) {
        r->guard_errors += long_row[i] != (SP_BLOCK ^ i);
        r->guard_errors += dmem[LONG_LOCAL / 4 + i] != (incumbent ? SP_BLOCK ^ i : OLD);
    }
    r->opponent[0] = dmem[SHORT_LOCAL / 4];
    r->opponent[1] = dmem[SHORT_LOCAL / 4 + 1];
    r->guard_errors += small[0] != SP_TAG || small[1] != (SP_TAG ^ 0x01000100) ||
                       dmem[SHORT_LOCAL / 4 - 1] != GUARD || dmem[SHORT_LOCAL / 4 + 2] != GUARD ||
                       dmem[LONG_LOCAL / 4 - 1] != GUARD || dmem[(LONG_LOCAL + LONG_BYTES) / 4] != GUARD ||
                       r->opponent[0] != (live ? SP_TAG : OLD) ||
                       r->opponent[1] != (live ? SP_TAG ^ 0x01000100 : OLD);
    if (r->guard_errors)
        r->flags |= BAD_RAM;
}

static void verify_capture(struct row *r)
{
    uint32_t repeated[SLOTS];
    vi[0] = VI_DIAG;
    dma_barrier();
    r->stop_port = vi[14];
    bank_read(r->banks);
    bank_read(repeated);
    vi[0] = 0;
    dma_barrier();
    r->bank_errors = r->stop_port != PORT || r->before_port != PORT ||
                     memcmp(r->banks, repeated, sizeof repeated) != 0;

    /* The quiet early/late visits have an unambiguous complete map.
       Other visitors preserve per-word choices and untouched groups. */
    const bool cal = r->plan.path == CAL;
    const bool early = r->plan.donor && r->plan.donor + 100 < r->plan.focus;
    const bool late = !r->plan.donor || r->plan.donor > r->plan.focus + 100;
    for (unsigned i = 0; i < SLOTS; ++i) {
        if (r->plan.mode == EMPTY) {
            r->bank_errors += r->banks[i] != seed(i);
        } else if (i % 4 < 2) {
            const unsigned block = i < 64;
            const unsigned word = block * (BLOCK / 4) + (i % 64) / 4 * 2 + i % 4;
            const bool target = r->plan.donor && block == r->plan.block && word % (BLOCK / 4) < 2;
            const bool old = r->banks[i] == tag(word, false);
            const bool new = r->banks[i] == tag(word, true);
            if (target && cal && early)
                r->bank_errors += !new;
            else if (target && !(cal && late))
                r->bank_errors += !old && !new;
            else
                r->bank_errors += !old;
        }
    }
    if (r->bank_errors)
        r->flags |= BAD_BANK;
}

static void measure(const struct case_plan *plan, unsigned order, unsigned placement)
{
    struct report *const p = &PACKET;
    if (p->count == MAX_ROWS) {
        p->flags |= BAD_SETUP;
        return;
    }
    struct row *const r = &p->row[p->count++];
    *r = (struct row){
        .plan = *plan, .order = order, .placement = placement,
        .source = placement ? REMOTE_PA : SOURCE_PA,
        .h = plan->mode == SHIFTED ? 0x008000e4 : 0x006000c4,
        .v = plan->mode == EMPTY ? VI_EMPTY : VI_ACTIVE,
    };
    stage(r);
    plan_steps(r);
    LIVE = r->c;
    if (!set_mode(r)) {
        p->flags |= r->flags |= BAD_SETUP;
        return;
    }
    ((void (*)(struct clock *, const void *))CODE)(&LIVE, CODE);
    r->c = LIVE;
    r->after_ri = ri[0];
    r->sp_status = sp[4];
    r->sp_dram = sp[1];
    r->sp_len = sp[2];
    r->mi = *mi;
    if (r->sp_status & 12 || (sp_live(plan->path) && r->sp_dram != r->source + SP_SHORT + 8))
        r->flags |= BAD_SP;
    const struct clock *const c = &r->c;
    if (!c->done || (c->beam_before & 0x3fe) != VFP_OPEN_LINE - 2 || (c->beam_at & 0x3fe) != VFP_OPEN_LINE ||
        (c->stop_line & 0x3fe) != VFP_STOP_AT || c->stop.lo - c->beam.hi < 5900 ||
        c->stop.hi - c->beam.hi > 8000 || c->beam.hi - c->beam.lo > 110)
        r->flags |= BAD_BEAM;
    if (!c->ri.hi || c->ri.hi - c->ri.lo > 520 || c->ri.hi - c->beam.hi > 190 ||
        (c->ri_before ^ c->ri_at) != RI_BANK || !(c->ri_at & RI_ENABLE) ||
        ((c->ri_at ^ r->after_ri) & ~RI_BANK))
        r->flags |= BAD_RI;
    for (unsigned i = 0; i < c->count; ++i) {
        const struct step *const s = &c->step[i];
        if (s->at.lo - c->beam.hi < s->age || s->at.lo - c->beam.hi > s->age + 100 ||
            s->at.hi - s->at.lo > 140)
            r->flags |= BAD_CUT;
        if (s->op == VFP_CPU && s->value != (CPU_WORD ^ VFP_XOR))
            r->flags |= BAD_RAM;
        if (s->op == VFP_LOCAL && s->value != OLD && s->value != SP_TAG)
            r->flags |= BAD_SP;
    }
    if (!(r->flags & (BAD_BEAM | BAD_SP))) {
        verify_memory(r);
        verify_capture(r);
    }
    p->flags |= r->flags;
}

/* Absolute ages are from the same CURRENT 158→160 bracket. In the
   crossed visits H moves while the SP and CPU schedules stay fixed. */
static unsigned cases(struct case_plan *plan)
{
    static const struct {
        unsigned block, focus, donor, cpu;
        int before, after;
    } cuts[] = {
        {0, 2944, 2944, 2980, -20, 14},
        {1, 3308, 3308, 3306, -20, 14},
        {1, 3431, 3431, 3432, -20, 14},
    };
    static const int known_edges[] = {-160, -8, 0, 8, 160};
    unsigned n = 0;
    for (unsigned mode = ORDINARY; mode <= SHIFTED; ++mode) {
        for (unsigned block = 0; block < 2; ++block) {
            const unsigned cut = block ? mode + 1 : 0;
            const unsigned focus = cuts[cut].focus;
            for (unsigned i = 0; i < sizeof known_edges / sizeof *known_edges; ++i)
                plan[n++] = (struct case_plan){mode, block, CAL, focus, focus + known_edges[i], 0, 0};
            if (block) {
                const unsigned other = mode == ORDINARY ? 2 : 1;
                plan[n++] = (struct case_plan){mode, block, CAL, focus, cuts[other].donor, 0, 0};
                plan[n++] = (struct case_plan){mode, block, CAL, focus, focus + 16, 0, 0};
            }
        }
    }
    for (unsigned block = 0; block < 2; ++block)
        plan[n++] = (struct case_plan){EMPTY, block, CAL, cuts[block].focus, 0, 0, 0};

    for (unsigned cut = 0; cut < sizeof cuts / sizeof *cuts; ++cut) {
        const unsigned focus = cuts[cut].focus;
        const unsigned block = cuts[cut].block;
        for (unsigned mode = ORDINARY; mode <= EMPTY; ++mode) {
            const unsigned offers[] = {focus + cuts[cut].before, focus + cuts[cut].after};
            for (unsigned i = 0; i < sizeof offers / sizeof *offers; ++i) {
                const unsigned offer = offers[i];
                plan[n++] = (struct case_plan){mode, block, SP_TAP, focus, 0, offer, offer + 15};
                if (mode != EMPTY)
                    plan[n++] = (struct case_plan){mode, block, SP_JOINT, focus, cuts[cut].donor, offer, 0};
            }
            plan[n++] = (struct case_plan){mode, block, CPU_LOAD, focus, 0, cuts[cut].cpu, 0};
            if (cut != 2)
                plan[n++] = (struct case_plan){mode, block, CPU_LOAD, focus, 0, cuts[cut].cpu + 24, 0};
        }
    }

    const unsigned focus = cuts[2].focus;
    const unsigned offer = focus - 15;
    for (unsigned mode = ORDINARY; mode <= EMPTY; ++mode) {
        plan[n++] = (struct case_plan){mode, 1, QUEUE_QUIET, focus, cuts[2].donor, offer, 0};
        plan[n++] = (struct case_plan){mode, 1, QUEUE_STATUS, focus, 0, offer, focus};
        plan[n++] = (struct case_plan){mode, 1, QUEUE_LOCAL, focus, 0, offer, focus + 50};
    }
    return n;
}

static void priority(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC || !accu_expansion_workspace(REMOTE_PA - 4, 0x1004)) {
        accu_skip(result, get_tv_type() != TV_NTSC ? ACCU_SKIP_TV_REGION : ACCU_SKIP_EXPANSION);
        return;
    }
    if (!accu_probe_claim_sp_video(result))
        return;
    struct report *const p = &PACKET;
    memset(p, 0, offsetof(struct report, row));
    p->elapsed = TICKS_READ();
    p->magic = MAGIC;
    p->version = 1;
    p->profile = accu_test_argument();
    p->stride = sizeof *p->row;
    p->code = (uintptr_t)CODE;
    const uint32_t *const sites[] = {vfp_donor, vfp_own, vfp_follow, vfp_cpu, vfp_local, vfp_status};
    for (unsigned i = 0; i < sizeof sites / sizeof *sites; ++i)
        p->sites[i] = p->code + 4 * (sites[i] - vfp_start);
    p->pitch = PITCH;
    p->config = SCAN_CTRL;
    p->line = VFP_OPEN_LINE;
    p->port = PORT;
    p->previous_ri = ri[0];
    for (unsigned i = 0; i < 15; ++i)
        p->saved_video[i] = vi[i];
    accu_on_cleanup(restore);
    accu_after_cleanup(capture);

    const unsigned bytes = (vfp_end - vfp_start) * 4;
    if (p->code != (0x80000000u | CODE_PA) || bytes > ACCU_paced_wrap_code_BYTES ||
        !(p->previous_ri & RI_ENABLE) || !accu_guard_rcp_origin(&p->origin) || accu_refresh_devices_busy()) {
        p->flags = BAD_SETUP;
        return;
    }
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    accu_vi_stop_scanout();
    vi[0] = VI_DIAG;
    dma_barrier();
    bank_read(p->previous_banks);
    p->owns_bank = 1;
    vi[14] = PORT;
    vi[0] = 0;
    dma_barrier();
    accu_install_code(CODE, vfp_start, bytes);
    data_cache_hit_writeback_invalidate((void *)(0x80000000u | (SOURCE_PA - 16)), 0x1000);
    data_cache_hit_writeback_invalidate((void *)(0x80000000u | (REMOTE_PA - 16)), 0x1000);

    const bool full = p->profile == ACCU_RECIPROCAL_FORWARD || p->profile == ACCU_RECIPROCAL_REVERSE;
    if (full) {
        struct case_plan plan[80];
        const unsigned n = cases(plan);
        p->expected = 4 * n;
        for (unsigned pass = 0; pass < 2; ++pass) {
            const unsigned reverse = pass ^ (p->profile == ACCU_RECIPROCAL_REVERSE);
            for (unsigned i = 0; i < n && !(p->flags & (BAD_SETUP | BAD_BEAM)); ++i)
                for (unsigned place = 0; place < 2 && !(p->flags & (BAD_SETUP | BAD_BEAM)); ++place)
                    measure(&plan[reverse ? n - 1 - i : i], reverse, place ^ reverse);
        }
    } else {
        static const struct case_plan compact[] = {
            {ORDINARY, 0, CAL, 2990, 2830, 0, 0},
            {ORDINARY, 0, CAL, 2990, 3150, 0, 0},
            {SHIFTED, 1, CAL, 3470, 3310, 0, 0},
            {SHIFTED, 1, CAL, 3470, 3630, 0, 0},
            {EMPTY, 1, CAL, 3470, 0, 0, 0},
            {SHIFTED, 1, SP_TAP, 3470, 0, 3435, 3489},
        };
        p->expected = sizeof compact / sizeof *compact;
        for (unsigned i = 0; i < p->expected && !(p->flags & (BAD_SETUP | BAD_BEAM)); ++i)
            measure(&compact[i], 0, i & 1);
    }
    if (p->count != p->expected)
        p->flags |= BAD_SETUP;
}

ACCU_TEST_TABLE(accu_vi_fetch_priority_tests) = {
    {ID, "vi.fetch-priority", priority, .expansion = true,
     .flags = ACCU_TEST_RCP_PHASE_ENTRY, .meta = &accu_meta_reciprocal_scope},
    {0},
};
