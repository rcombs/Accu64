#include "fault.h"
#include "probe_capture.h"
#include "probe_devices.h"
#include "rdp_clock_epoch.h"
#include "rdp_test.h"
#include "refresh.h"
#include "scratch_code.h"

#include <rdk.h>

enum { ALU, CLOCK, STATUS };
enum { EMPTY, FIRST, SECOND, BOTH, STATUS_FIRST, STATUS_SECOND, ARMS };
enum { HOT, DMEM, PATHS, PREFIXES = 2, PHASES = 6, VISITS = 2 };
enum {
    CELLS = PATHS * PREFIXES * PHASES * ARMS, ROWS = VISITS * CELLS,
    MAGIC = 0x44434531, CLOCK_MASK = 0xffffff, RI_ON = 0x20000, RI_BANK = 0x10000,
    BAD_SETUP = 1, BAD_TAPS = 2, BAD_BANK = 4, BAD_DATA = 8, BAD_CLOCK = 16, BAD_CODE = 32,
    DATA_WORD = 0x4f03168a, GUARD_WORD = 0xb22645d7,
};

static const uint8_t registers[ARMS][2] = {
    {ALU, ALU}, {CLOCK, ALU}, {ALU, CLOCK}, {CLOCK, CLOCK}, {STATUS, ALU}, {ALU, STATUS},
};

struct dce_ref {
    uint32_t open[3], close[3], value;
};
struct dce_sample {
    struct dce_ref ref[2];
    uint32_t open[3], close[3], count[4], value[2], edge[2], ri[2], marker, done;
};
struct dce_row {
    uint32_t visit, path, store, phase, arm, flags, clocks, data, guard, sp, status;
    struct dce_sample trace;
};
struct dce_report {
    uint32_t magic, version, argument, expected, complete, flags, stride, origin;
    uint32_t code, hot, dmem, data, status, sp, vi, ri;
    struct dce_row rows[ROWS];
};

#define PACKET (*(struct dce_report *)ACCU_SCRATCH(probe_packet))
#define LIVE (*(struct dce_sample *)ACCU_SCRATCH(dcr_work))
ACCU_SCRATCH_CHECK(dcr_code, DCR_CODE_BYTES, 32);
_Static_assert(DCE_CODE == ACCU_SCRATCH_BASE + ACCU_dcr_code_OFFSET && DCE_IMAGE_BYTES <= ACCU_dcr_code_BYTES &&
               sizeof LIVE <= ACCU_dcr_work_BYTES && sizeof PACKET <= ACCU_probe_packet_BYTES &&
               offsetof(struct dce_sample, ref[1]) == DCE_REF_AFTER && offsetof(struct dce_sample, open) == DCE_OPEN &&
               offsetof(struct dce_sample, count) == DCE_COUNTS && offsetof(struct dce_sample, edge) == DCE_EDGE &&
               offsetof(struct dce_sample, done) == DCE_DONE && sizeof LIVE == DCE_SAMPLE_BYTES &&
               offsetof(struct dce_report, rows) == 64 && sizeof(struct dce_row) == 172, "DCE1 packet and worker layout");

extern const uint32_t dce_image[], dce_body[], dce_store_old[], dce_clock0[], dce_clock1[], dce_status0[], dce_status1[];
static volatile uint32_t *const sp_data = (void *)DCE_STORE;
static const volatile uint32_t *const vi_control = (void *)0xa4400000u;
static const volatile uint32_t *const ri_refresh = (void *)0xa4700010u;

static unsigned half(const uint32_t stamp[3])
{
    return stamp[1] - stamp[0] - 1;
}

static bool taps(const uint32_t stamp[3], unsigned span)
{
    return half(stamp) <= 1 && stamp[2] - stamp[0] == span;
}

static int clocks(const uint32_t a[3], unsigned index, const uint32_t b[3], unsigned end)
{
    return 2 * (int)(b[end] - a[index]) + (int)half(b) - (int)half(a);
}

static unsigned phase(const uint32_t open[3], uint32_t origin)
{
    return (2 * ((open[2] - origin) % 3) + half(open)) % PHASES;
}

static int dpc_delta(uint32_t a, uint32_t b)
{
    return (b - a) & CLOCK_MASK;
}

static unsigned clock_check(const struct dce_row *r, uint32_t origin)
{
    const struct dce_sample *const s = &r->trace;
    const struct dce_ref *const before = &s->ref[0], *const after = &s->ref[1];
    for (unsigned i = 0; i < 2; ++i)
        if (!taps(s->ref[i].open, 4) || !taps(s->ref[i].close, 3) || phase(s->ref[i].open, origin) ||
            s->ref[i].value > CLOCK_MASK)
            return BAD_TAPS;
    /* Evaluate the same-PC reference on each side before interpreting
       either body read. DPC ticks are three half CPU clocks. */
    const int ref_residual = 3 * dpc_delta(before->value, after->value) - 2 * clocks(before->open, 2, after->open, 2);
    if (ref_residual < -6 || ref_residual > 6)
        return BAD_CLOCK;

    const int ref_window = 2 * clocks(before->open, 2, before->close, 0);
    const unsigned ref_half = half(before->open);
    for (unsigned i = 0; i < 2; ++i) {
        if (registers[r->arm][i] != CLOCK)
            continue;
        /* The sampled tick places the offer within the Count bracket,
           including the fractional tick and the unresolved interior halves. */
        const int sample = 3 * dpc_delta(before->value, s->value[i]);
        const int open = 4 * (int)(s->count[i + 1] - before->open[2]) - 2 * (int)ref_half;
        const int close = 4 * (int)(s->count[i + 2] - before->open[2]) - 2 * (int)ref_half + 2;
        if (s->value[i] > CLOCK_MASK || sample - 2 > close || sample + ref_window + 2 < open)
            return BAD_CLOCK;
    }
    return 0;
}

static unsigned check(struct dce_row *r, const struct dce_report *p)
{
    const struct dce_sample *const s = &r->trace;
    if (!s->done)
        return BAD_BANK;
    if (s->marker != DCE_MARK || (r->sp & 13) != SP_STATUS_HALTED || r->status != p->status)
        return BAD_SETUP;
    if (!taps(s->open, 4) || !taps(s->close, 3) || phase(s->open, p->origin) != r->phase)
        return BAD_TAPS;
    r->clocks = clocks(s->open, 2, s->close, 0);
    if (r->clocks > 1024 || s->count[0] - s->open[2] > r->clocks / 2 + 1 ||
        s->count[3] - s->count[0] > r->clocks / 2 + 1 || s->close[0] - s->count[3] > r->clocks / 2 + 1)
        return BAD_TAPS;
    if ((s->ri[0] & (RI_ON | RI_BANK)) != (RI_ON | RI_BANK) || s->ri[0] != s->ri[1] ||
        s->edge[1] - s->edge[0] > 96 || s->open[2] - s->edge[1] < DCE_BANK_SETTLE ||
        s->ref[1].close[2] - s->edge[0] > 2048)
        return BAD_BANK;
    if (r->guard != GUARD_WORD || (!r->store && r->data != DATA_WORD) ||
        (r->store && r->data - s->open[2] > s->count[0] - s->open[2]))
        return BAD_DATA;
    for (unsigned i = 0; i < 2; ++i)
        if ((registers[r->arm][i] == ALU && s->value[i]) ||
            (registers[r->arm][i] == STATUS && s->value[i] != p->status))
            return BAD_DATA;
    return clock_check(r, p->origin);
}

static void measure(struct dce_row *r, const struct dce_report *p)
{
    const uint32_t *const ops[2][3] = {{NULL, dce_clock0, dce_status0}, {NULL, dce_clock1, dce_status1}};
    uint32_t program[DCE_BODY_BYTES / 4];
    memcpy(program, dce_body, sizeof program);
    if (r->store)
        program[1] = *dce_store_old;
    for (unsigned i = 0; i < 2; ++i) {
        const uint32_t *const op = ops[i][registers[r->arm][i]];
        if (op)
            program[3 + 2 * i] = *op;
    }
    const uintptr_t pc = r->path == HOT ? p->hot : p->dmem;
    if (r->path == HOT) {
        accu_install_code((void *)pc, program, sizeof program);
    } else {
        volatile uint32_t *const body = (void *)pc;
        for (unsigned i = 0; i < DCE_BODY_BYTES / 4; ++i)
            body[i] = program[i];
    }
    sp_data[0] = DATA_WORD;
    sp_data[1] = GUARD_WORD;
    memset(&LIVE, 0, sizeof LIVE);
    __asm__ volatile("sync" ::: "memory");
    ((void (*)(struct dce_sample *, uintptr_t, uint32_t, unsigned))DCE_CODE)(&LIVE, pc, p->origin, r->phase);
    r->trace = LIVE;
    r->data = sp_data[0];
    r->guard = sp_data[1];
    r->sp = *sp_status;
    r->status = dpc[DPC_STATUS];
    r->flags = check(r, p);
    const volatile uint32_t *const body = (const void *)(r->path == HOT ? pc + 0x20000000u : pc);
    for (unsigned i = 0; i < DCE_BODY_BYTES / 4; ++i)
        if (body[i] != program[i])
            r->flags |= BAD_CODE;
}

static int projection(const struct dce_row *r, unsigned slot)
{
    const struct dce_sample *const s = &r->trace;
    /* The reference LW has the same PC and phase in every row. Its
       unknown latch offset cancels in a difference of projections. */
    return 3 * dpc_delta(s->ref[0].value, s->value[slot]) - 2 * clocks(s->ref[0].open, 2, s->open, 2);
}

static void score(struct accu_result *result, struct dce_report *p)
{
    struct dce_row *rows[VISITS][PATHS][PREFIXES][PHASES][ARMS];
    for (unsigned i = 0; i < p->complete; ++i) {
        struct dce_row *const r = &p->rows[i];
        rows[r->visit][r->path][r->store][r->phase][r->arm] = r;
    }
    /* Fixed-PC costs at the three CPU/RCP phases under a rising BANK.
       The two Count halves visit each phase independently. */
    static const uint8_t cached[PREFIXES][3][3] = {
        {{22, 21, 44}, {21, 22, 43}, {21, 21, 42}},
        {{26, 24, 47}, {25, 23, 46}, {26, 24, 48}},
    };
    static const uint8_t dmem[] = {21, 21, 42};
    static const uint8_t cached_ticks[PREFIXES][3] = {{16, 16, 15}, {15, 15, 16}};
    for (unsigned visit = 0; visit < VISITS; ++visit) {
        for (unsigned path = 0; path < PATHS; ++path) {
            for (unsigned store = 0; store < PREFIXES; ++store) {
                for (unsigned opening = 0; opening < PHASES; ++opening) {
                    struct dce_row *const *const a = rows[visit][path][store][opening];
                    const uint8_t *const expected = path == HOT ? cached[store][opening % 3] : dmem;
                    const int idle = a[EMPTY]->clocks;
                    accu_timing_check(result, (int)a[FIRST]->clocks - idle, expected[0], expected[0]);
                    accu_timing_check(result, (int)a[SECOND]->clocks - idle, expected[1], expected[1]);
                    accu_timing_check(result, (int)a[BOTH]->clocks - idle, expected[2], expected[2]);
                    accu_timing_check(result, (int)a[STATUS_FIRST]->clocks - idle, expected[0], expected[0]);
                    accu_timing_check(result, (int)a[STATUS_SECOND]->clocks - idle, expected[1], expected[1]);

                    const uint32_t *const pair = a[BOTH]->trace.value;
                    const int ticks = path == DMEM ? 54 - (int)store : cached_ticks[store][opening % 3];
                    bool clock_ok = dpc_delta(pair[0], pair[1]) == ticks &&
                                    projection(a[BOTH], 0) == projection(a[FIRST], 0);
                    if (path == DMEM && store) {
                        const struct dce_row *const no_store = rows[visit][path][0][opening][BOTH];
                        /* The prefix store moves the first clock sample
                           by 9 half clocks and the second by 6. */
                        clock_ok &= projection(a[BOTH], 0) - projection(no_store, 0) == 9 &&
                                    projection(a[BOTH], 1) - projection(no_store, 1) == 6;
                    }
                    if (!clock_ok)
                        a[BOTH]->flags |= BAD_CLOCK;
                    p->flags |= a[BOTH]->flags;
                }
            }
        }
    }
    if (p->flags && !accu_outside(result))
        accu_exact(result, p->flags, 0);
}

void accu_dpc_clock_epoch(struct accu_result *result, unsigned id, unsigned argument)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    if (!accu_probe_claim_rdp_sp_video(result))
        return;

    struct dce_report *const p = &PACKET;
    memset(p, 0, offsetof(struct dce_report, rows));
    p->magic = MAGIC;
    p->version = 1;
    p->argument = argument;
    p->expected = ROWS;
    p->stride = sizeof *p->rows;
    p->code = DCE_CODE;
    p->hot = DCE_CODE + DCE_BODY;
    p->dmem = DCE_DMEM;
    p->data = DCE_STORE;
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    if (!accu_probe_quiet_ntsc_video() || !accu_guard_rcp_origin(&p->origin) || accu_refresh_devices_busy()) {
        p->flags = BAD_SETUP;
        goto finish;
    }
    p->status = dpc[DPC_STATUS];
    p->sp = *sp_status;
    p->vi = *vi_control;
    p->ri = *ri_refresh;
    if (p->vi || !(p->ri & RI_ON)) {
        p->flags = BAD_SETUP;
        goto finish;
    }
    accu_install_code((void *)DCE_CODE, dce_image, DCE_IMAGE_BYTES);
    for (unsigned visit = 0; visit < VISITS; ++visit) {
        const bool reverse = (visit != 0) != (argument == 2);
        for (unsigned i = 0; i < CELLS; ++i) {
            const unsigned cell = reverse ? CELLS - i - 1 : i;
            struct dce_row *const r = &p->rows[p->complete++];
            *r = (struct dce_row){.visit = visit, .path = cell / (PREFIXES * PHASES * ARMS),
                                 .store = cell / (PHASES * ARMS) % PREFIXES,
                                 .phase = cell / ARMS % PHASES, .arm = cell % ARMS};
            measure(r, p);
            p->flags |= r->flags;
            if (p->flags)
                goto finish;
        }
    }
    if (accu_refresh_devices_busy() || *vi_control)
        p->flags |= BAD_SETUP;

finish:
    accu_exact(result, p->flags, 0);
    if (!p->flags)
        score(result, p);
    accu_probe_capture(id, p, offsetof(struct dce_report, rows) + p->complete * sizeof *p->rows);
}
