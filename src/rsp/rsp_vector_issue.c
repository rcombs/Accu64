#include "memory/memory_map.h"
#include "probe_capture.h"
#include "probe_devices.h"
#include "rdp/rdp_vi.h"
#include "rsp_foreground.h"
#include "rsp_vector_issue.h"
#include "scratch_code.h"

#include <rdk.h>

#define RVI_TEXT(name) __attribute__((noinline, section(".text.accu64.after_scopes.final.3.rsp_vector_issue." #name)))
#define RVI_DATA __attribute__((section(".rodata.accu64.after_scopes.final.3.rsp_vector_issue")))
#define GUARD UINT32_C(0x67bb418e)
#define SP_IRQ 1u
#define DMA_FLAGS (SP_STATUS_DMA_BUSY | SP_STATUS_DMA_FULL)
#define STOP_SP (SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_INTR | SP_WSTATUS_CLEAR_BROKE | \
                 SP_WSTATUS_CLEAR_INTR_BREAK | SP_WSTATUS_CLEAR_SIG0 | SP_WSTATUS_CLEAR_SSTEP)

enum kernel {
    SCALAR, VECTOR, SCALAR_VECTOR, VECTOR_SCALAR, MAC_INDEPENDENT, MAC_DEPENDENT,
    LQV_IMMEDIATE, LQV_SPACED, LW_VECTOR, VECTOR_LW, ALU_SQV, SQV_ALU, KERNELS,
};
enum {
    SIG0, BREAK_IRQ, EVENTS, PHASES = 2, VISITS = 2,
    SEARCH_STEPS = 11, TAPS = SEARCH_STEPS + 2, SIG_LIMIT = 32768, IRQ_LIMIT = 65536,
    GROUPS = VISITS * PHASES * KERNELS * EVENTS,
    BODY_WORDS = KERNELS * RVI_SLOTS,
    BAD_SETUP = 1, BAD_PHASE = 2, BAD_CPU = 4, BAD_RSP = 8,
    BAD_ACK = 16, BAD_DATA = 32, BAD_EDGE = 64, BAD_RESTORE = 128, BAD_THROUGHPUT = 256,
};

struct stamps {
    uint32_t edge_lo, edge_hi, stop, release_lo, release_hi, tap_lo, tap_hi, value;
    uint32_t blocks, checksum, polls, poll_bits;
};
struct tap {
    uint32_t target, flags;
    struct stamps timing;
    uint32_t finish_lo, finish_hi, mi, status, pc, ack_lo, ack_hi, ack_mi;
};
struct output {
    uint32_t iterations, scalar, word, guard;
    uint16_t lane[5][8];               /* v5, v6, ACC high/mid/low */
};
struct group {
    uint32_t visit, phase, kernel, event;
    int32_t last_negative, first_positive;
    struct output final;
    struct tap taps[TAPS];
};
struct report {
    uint32_t magic, version, count, failed, code, imem, body, signal_pc, break_pc;
    uint32_t iterations, slots, group_bytes, taps, bodies[BODY_WORDS];
    struct group groups[GROUPS];
};
_Static_assert(sizeof(struct group) == 1264 && sizeof(struct report) <= ACCU_probe_packet_BYTES,
               "Mailbox layout");
_Static_assert(offsetof(struct stamps, release_lo) == FG_RELEASE_LO &&
               offsetof(struct stamps, poll_bits) == FG_POLL_BITS &&
               FG_CODE_OFFSET + FG_CODE_BYTES <= FG_RING_OFFSET &&
               FG_RING_OFFSET + FG_RING_BYTES <= ACCU_PROBE_PACKET_OFFSET,
               "Shared foreground sampler layout");
_Static_assert(RVI_OUTPUT + sizeof(struct output) <= RVI_SAVED &&
               RVI_SAVED + 10 * 16 == RVI_ACC_SAVE &&
               RVI_ACC_SAVE + 3 * 16 == RVI_ACC_INPUT &&
               RVI_ACC_INPUT + 3 * 16 == RVI_SCALAR_SAVE,
               "SP local data and save slots");

static const uint16_t inputs[5][8] RVI_DATA = {
    {1,2,3,4,5,6,7,8},
    {1,1,1,1,1,1,1,1},
    {0xfffc,0xfffd,0xfffe,0xffff,1,2,3,4},
    {1,0xffff,1,0xffff,1,0xffff,1,0xffff},
    {0},
};
static volatile uint32_t *const sp = (void *)0xa4040000u, *const pc = (void *)0xa4080000u;
static volatile uint32_t *const dmem = (void *)0xa4000000u, *const imem = (void *)0xa4001000u;
static volatile uint32_t *const vi = (void *)0xa4400000u;
static volatile const uint32_t *const dpc = (void *)0xa410000cu, *const mi = (void *)0xa4300008u;
static volatile const uint32_t *const ai = (void *)0xa4500000u;
static volatile const uint32_t *const pi = (void *)0xa4600010u, *const si = (void *)0xa4800018u;
static bool vector_saved;
typedef unsigned sampler(volatile struct stamps *, unsigned target, unsigned phase, unsigned mode);
extern const uint32_t accu_rsp_foreground_cpu[], accu_rsp_foreground_cpu_end[];
extern const uint32_t accu_rvi_worker[], accu_rvi_body[], accu_rvi_signal[], accu_rvi_break[], accu_rvi_worker_end[];
extern const uint32_t accu_rvi_save[], accu_rvi_save_end[], accu_rvi_restore[], accu_rvi_restore_end[];
extern const uint32_t accu_rvi_bodies[], accu_rvi_bodies_end[];
extern void accu_test_rsp_foreground(struct accu_result *);

static inline void sync_bus(void) { __asm__ volatile("sync" ::: "memory"); }

static RVI_TEXT(install) void install(const uint32_t *begin, const uint32_t *end)
{
    for (unsigned i = 0; i < end - begin; ++i)
        imem[RVI_IMEM / 4 + i] = begin[i];
    sync_bus();
}

static RVI_TEXT(auxiliary) bool auxiliary(const uint32_t *begin, const uint32_t *end)
{
    sp[4] = STOP_SP;
    install(begin, end);
    *pc = RVI_IMEM;
    sync_bus();
    const uint32_t start = TICKS_READ();
    sp[4] = SP_WSTATUS_CLEAR_HALT;
    sync_bus();
    do {
        if ((sp[4] & (SP_STATUS_HALTED | SP_STATUS_BROKE | DMA_FLAGS)) ==
            (SP_STATUS_HALTED | SP_STATUS_BROKE))
            return !(*mi & SP_IRQ) && *pc == RVI_IMEM + (end - begin - 1) * 4;
    } while (TICKS_READ() - start < TICKS_FROM_MS(5));
    sp[4] = STOP_SP;
    return false;
}

static RVI_TEXT(cleanup) void cleanup(void)
{
    if (vector_saved)
        auxiliary(accu_rvi_restore, accu_rvi_restore_end);
    vector_saved = false;
    accu_probe_restore_sp_video();
}

static RVI_TEXT(quiet) bool quiet(void)
{
    return !(*dpc & 0x742) && !ai[2] && !ai[1] && !(ai[3] & 0xc0000000u) &&
           !((*pi | *si) & 3) && !vi[0] && !vi[9] && vi[10] == 0x03ff0000;
}

static RVI_TEXT(prepare) void prepare(void)
{
    accu_install_code(accu_scratch + FG_CODE_OFFSET, accu_rsp_foreground_cpu, FG_CODE_BYTES);
    volatile uint32_t *const ring = UncachedAddr(accu_scratch + FG_RING_OFFSET);
    data_cache_hit_writeback_invalidate(accu_scratch + FG_RING_OFFSET, FG_RING_BYTES);
    ring[0] = ring[4] = 3;              /* #1516's fixed compute escape reads */
    for (unsigned v = 0; v < 5; ++v)
        for (unsigned w = 0; w < 4; ++w)
            dmem[RVI_INPUT / 4 + 4 * v + w] = ((uint32_t)inputs[v][2 * w] << 16) | inputs[v][2 * w + 1];
    dmem[RVI_INPUT / 4 - 1] = GUARD;
    dmem[RVI_STORE / 4 + 4] = ~GUARD;
    dmem[RVI_OUTPUT / 4 + 3] = GUARD;
    sync_bus();
}

static RVI_TEXT(restore_inputs) void restore_inputs(void)
{
    for (unsigned i = 0; i < 4; ++i) {
        const uint32_t high = dmem[RVI_ACC_SAVE / 4 + i];
        const uint32_t mid = dmem[RVI_ACC_SAVE / 4 + 4 + i];
        const uint16_t left = -(uint16_t)(high >> 16) - (mid >> 31);
        const uint16_t right = -(uint16_t)high - ((mid >> 15) & 1);
        dmem[RVI_ACC_INPUT / 4 + i] = ((uint32_t)left << 16) | right;
        dmem[RVI_ACC_INPUT / 4 + 4 + i] = 0x80008000;
        dmem[RVI_ACC_INPUT / 4 + 8 + i] = 0x00010001;
    }
    sync_bus();
}

static RVI_TEXT(expected) void expected(enum kernel kernel, struct output *out)
{
    const unsigned n = 2 * RVI_ITERATIONS;
    *out = (struct output){.iterations = n, .guard = GUARD};
    if (kernel == SCALAR)
        out->scalar = n * RVI_SLOTS;
    if (kernel == SCALAR_VECTOR || kernel == VECTOR_SCALAR || kernel == ALU_SQV || kernel == SQV_ALU)
        out->scalar = n * RVI_SLOTS / 2;
    if (kernel == LW_VECTOR || kernel == VECTOR_LW)
        out->word = (uint32_t)inputs[0][0] << 16 | inputs[0][1];

    for (unsigned i = 0; i < 8; ++i) {
        const uint16_t xor = inputs[0][i] ^ inputs[1][i];
        const uint16_t other = inputs[2][i] ^ inputs[3][i];
        if (kernel == MAC_INDEPENDENT || kernel == MAC_DEPENDENT) {
            int64_t acc = 0;
            for (unsigned pair = 0; pair < n * RVI_SLOTS / 2; ++pair) {
                acc += inputs[0][i];   /* VMADN unsigned input times signed +1 */
                const int64_t mid = acc >> 16;
                const uint16_t low = mid < INT16_MIN ? 0 : mid > INT16_MAX ? UINT16_MAX : (uint16_t)acc;
                const int16_t source = kernel == MAC_DEPENDENT ? low : inputs[2][i];
                acc += (int64_t)source * (int16_t)inputs[3][i] * 65536;
                const int64_t high = acc >> 16;
                out->lane[0][i] = low;
                out->lane[1][i] = high < INT16_MIN ? INT16_MIN : high > INT16_MAX ? INT16_MAX : high;
            }
            out->lane[2][i] = acc >> 32;
            out->lane[3][i] = acc >> 16;
            out->lane[4][i] = acc;
        } else if (kernel == LQV_IMMEDIATE || kernel == LQV_SPACED) {
            out->lane[0][i] = xor;
            out->lane[1][i] = out->lane[4][i] = other;
        } else if (kernel != SCALAR && kernel != ALU_SQV && kernel != SQV_ALU) {
            out->lane[0][i] = out->lane[4][i] = xor;
        }
    }
}

static RVI_TEXT(check_data) bool check_data(struct output *out, const struct output *want, bool store)
{
    volatile const uint32_t *const words = dmem + RVI_OUTPUT / 4;
    out->iterations = words[0];
    out->scalar = words[1];
    out->word = words[2];
    out->guard = words[3];
    for (unsigned v = 0; v < 5; ++v)
        for (unsigned w = 0; w < 4; ++w) {
            const uint32_t pair = words[4 + v * 4 + w];
            out->lane[v][2 * w] = pair >> 16;
            out->lane[v][2 * w + 1] = pair;
        }

    uint32_t mismatch = dmem[RVI_INPUT / 4 - 1] ^ GUARD;
    mismatch |= dmem[RVI_STORE / 4 + 4] ^ ~GUARD;
    for (unsigned i = 0; i < 4; ++i) {
        const uint32_t word = store ? ((uint32_t)inputs[0][i * 2] << 16) | inputs[0][i * 2 + 1] : GUARD;
        mismatch |= dmem[RVI_STORE / 4 + i] ^ word;
    }
    return !mismatch && !memcmp(out, want, sizeof *out);
}

static RVI_TEXT(sample) uint32_t sample(struct group *g, struct tap *t, const struct output *want, uint32_t break_pc)
{
    sp[4] = STOP_SP;
    *pc = RVI_IMEM;
    for (unsigned i = 0; i < 4; ++i)
        dmem[RVI_STORE / 4 + i] = GUARD;
    dmem[RVI_OUTPUT / 4] = 0;
    sync_bus();
    if (!quiet() || (*mi & (SP_IRQ | 0x20)) ||
        (sp[4] & (SP_STATUS_HALTED | SP_STATUS_BROKE | SP_STATUS_SIG0 | DMA_FLAGS)) != SP_STATUS_HALTED)
        return BAD_SETUP;

    uint32_t cursor[4];
    for (unsigned i = 0; i < 4; ++i)
        cursor[i] = sp[i];

    vi[0] = 0x13016;
    sync_bus();
    sampler *const run = (void *)(accu_scratch + FG_CODE_OFFSET);
    if (run(&t->timing, t->target, g->phase, g->event == BREAK_IRQ ? FG_TAP_MI : 0))
        return BAD_PHASE;

    struct stamps *const s = &t->timing;
    uint32_t flags = 0;
    if (s->edge_hi - s->edge_lo > 128 || s->stop - s->edge_hi > 128 ||
        s->release_lo - s->edge_hi < g->phase || s->release_lo - s->edge_hi > g->phase + 12 ||
        s->release_hi - s->release_lo > 80 || s->tap_lo - s->release_hi < t->target ||
        s->tap_lo - s->release_hi > t->target + 32 || s->tap_hi - s->tap_lo > 80)
        flags |= BAD_PHASE;
    if (!s->blocks || s->checksum != 16 * s->blocks || s->polls || s->poll_bits)
        flags |= BAD_CPU;

    /* Leave the worker alone until after its latest scheduled aperture. */
    while (TICKS_READ() - s->release_hi < IRQ_LIMIT + 512) {}
    do {
        t->finish_lo = TICKS_READ();
        t->mi = *mi;
        t->finish_hi = TICKS_READ();
    } while (!(t->mi & SP_IRQ) && t->finish_hi - s->release_hi < TICKS_FROM_MS(10));
    t->status = sp[4];
    t->pc = *pc;
    const uint32_t done = SP_STATUS_HALTED | SP_STATUS_BROKE | SP_STATUS_SIG0;

    if (!(t->mi & SP_IRQ) || (t->status & (done | DMA_FLAGS)) != done || t->pc != break_pc + 4 ||
        (g->event == SIG0 && (s->value & DMA_FLAGS)))
        flags |= BAD_RSP;
    for (unsigned i = 0; i < 4; ++i)
        if (sp[i] != cursor[i])
            flags |= BAD_RSP;
    t->ack_lo = TICKS_READ();
    sp[4] = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_INTR;
    sync_bus();
    t->ack_mi = *mi;
    t->ack_hi = TICKS_READ();

    if (t->ack_mi & SP_IRQ)
        flags |= BAD_ACK;
    if (!quiet() || (t->mi & 0x20))
        flags |= BAD_SETUP;
    if (!check_data(&g->final, want, g->kernel == ALU_SQV || g->kernel == SQV_ALU))
        flags |= BAD_DATA;
    return flags;
}

static RVI_TEXT(measure) uint32_t measure(struct group *g, const struct output *want, uint32_t break_pc)
{
    const uint32_t limit = g->event == BREAK_IRQ ? IRQ_LIMIT : SIG_LIMIT;
    uint32_t flags = 0, low = 0, high = limit;
    g->last_negative = INT32_MIN;
    g->first_positive = INT32_MAX;
    const uint32_t mask = g->event == BREAK_IRQ ? SP_IRQ : SP_STATUS_SIG0;
    for (unsigned i = 0; i < TAPS; ++i) {
        struct tap *const t = &g->taps[i];

        const bool upper = (i == 1) != (g->visit != 0);
        t->target = i < 2 ? (upper ? limit : 0) : (low + high) / 2;
        flags |= (t->flags = sample(g, t, want, break_pc));
        if (t->flags & (BAD_SETUP | BAD_RSP | BAD_ACK) || !t->timing.blocks)
            return flags;
        const struct stamps *const s = &t->timing;
        const bool seen = s->value & mask;
        if (i < 2 && seen != upper)
            return flags | BAD_EDGE;

        if (seen) {
            const int32_t bound = s->tap_hi - s->release_lo;
            if (bound < g->first_positive)
                g->first_positive = bound;
            high = t->target;
        } else {
            const int32_t bound = s->tap_lo - s->release_hi;
            if (bound > g->last_negative)
                g->last_negative = bound;
            low = t->target;
        }
    }

    if (g->first_positive - g->last_negative > 128 || g->last_negative - g->first_positive > 24)
        flags |= BAD_EDGE;
    return flags;
}

/* Direct-boot edge centers in Count. Allow for the overlapping release
   and one-shot read brackets. One extra RSP clock per iteration would
   move either edge farther than its allowance. */
static const uint16_t deadlines[KERNELS][EVENTS] RVI_DATA = {
    [SCALAR] = {7700, 15390},
    [VECTOR] = {7310, 14620},
    [SCALAR_VECTOR] = {4630, 9250},
    [VECTOR_SCALAR] = {4630, 9250},
    [MAC_INDEPENDENT] = {7310, 14620},
    [MAC_DEPENDENT] = {16535, 33055},
    [LQV_IMMEDIATE] = {10775, 21535},
    [LQV_SPACED] = {9230, 18460},
    [LW_VECTOR] = {4630, 9250},
    [VECTOR_LW] = {4630, 9250},
    [ALU_SQV] = {7700, 15390},
    [SQV_ALU] = {7700, 15390},
};

static RVI_TEXT(grade) uint32_t grade(const struct report *p)
{
    uint32_t flags = 0;
    for (unsigned i = 0; i < p->count; ++i) {
        const struct group *const g = &p->groups[i];
        const int center = deadlines[g->kernel][g->event];
        const int margin = g->event == SIG0 ? 96 : 128;
        if (!accu_timing_overlaps(g->last_negative, g->first_positive, center - margin, center + margin))
            flags |= BAD_THROUGHPUT;
    }
    return flags;
}

static RVI_TEXT(run) void run_vector(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_sp_video(result))
        return;
    struct report *const p = (void *)ACCU_SCRATCH(probe_packet);

    memset(p, 0, sizeof *p);
    p->magic = 0x52564931;              /* RVI1 */
    p->version = 1;
    p->imem = RVI_IMEM;
    p->code = ACCU_SCRATCH_BASE + FG_CODE_OFFSET;
    p->body = RVI_IMEM + 4 * (accu_rvi_body - accu_rvi_worker);
    p->signal_pc = RVI_IMEM + 4 * (accu_rvi_signal - accu_rvi_worker);
    p->break_pc = RVI_IMEM + 4 * (accu_rvi_break - accu_rvi_worker);
    p->iterations = RVI_ITERATIONS;
    p->slots = RVI_SLOTS;
    p->group_bytes = sizeof(struct group);
    p->taps = TAPS;
    vector_saved = false;
    accu_on_cleanup(cleanup);

    if ((accu_rsp_foreground_cpu_end - accu_rsp_foreground_cpu) * 4 != FG_CODE_BYTES ||
        accu_rvi_bodies_end - accu_rvi_bodies != BODY_WORDS ||
        !accu_probe_quiet_ntsc_video() || !quiet() ||
        !auxiliary(accu_rvi_save, accu_rvi_save_end)) {
        p->failed = BAD_SETUP;
        goto report;
    }
    vector_saved = true;
    restore_inputs();

    memcpy(p->bodies, accu_rvi_bodies, sizeof p->bodies);
    prepare();
    install(accu_rvi_worker, accu_rvi_worker_end);

    const uint32_t status = C0_STATUS();
    C0_WRITE_STATUS(status & ~1u);
    for (unsigned visit = 0; visit < VISITS; ++visit)
        for (unsigned i = 0; i < PHASES * KERNELS; ++i) {
            const unsigned index = visit ? PHASES * KERNELS - 1 - i : i;
            const enum kernel kernel = index % KERNELS;
            struct output want;
            expected(kernel, &want);
            for (unsigned w = 0; w < RVI_SLOTS; ++w)
                imem[p->body / 4 + w] = p->bodies[kernel * RVI_SLOTS + w];
            sync_bus();
            struct group *const first = &p->groups[p->count];
            for (unsigned e = 0; e < EVENTS; ++e) {
                struct group *const g = &p->groups[p->count++];
                g->visit = visit;
                g->phase = index / KERNELS ? 384 : 256;
                g->kernel = kernel;
                g->event = visit ? EVENTS - 1 - e : e;
                p->failed |= measure(g, &want, p->break_pc);
                if (p->failed & (BAD_SETUP | BAD_RSP | BAD_ACK))
                    goto restore;
            }
            const struct group *const sig = first + visit, *const irq = first + 1 - visit;
            if (sig->first_positive != INT32_MAX && irq->first_positive != INT32_MAX &&
                sig->last_negative != INT32_MIN && irq->last_negative != INT32_MIN &&
                (irq->last_negative - 2 * sig->first_positive > 128 ||
                 irq->first_positive - 2 * sig->last_negative < -128))
                p->failed |= BAD_EDGE;
        }
restore:
    if (auxiliary(accu_rvi_restore, accu_rvi_restore_end))
        vector_saved = false;
    else
        p->failed |= BAD_RESTORE;

    C0_WRITE_STATUS(status);
report:
    if (!p->failed)
        p->failed = grade(p);
    accu_probe_capture(ACCU_RSP_FOREGROUND, p, offsetof(struct report, groups) + p->count * sizeof p->groups[0]);
    accu_exact_scored(result, p->failed, BAD_THROUGHPUT);
}

#include "rsp_vector_dma.inc"

static RVD_TEXT(other_scope) void run_other_scope(struct accu_result *result)
{
    const unsigned scope = accu_test_argument();
    if (scope >= RVD_DEADLINES && scope < RVD_SCOPE_END)
        run_vector_dma(result, scope);
    else
        accu_test_rsp_foreground(result);
}

#include "rsp_vi_compare.inc"
#include "rsp_access.inc"
#include "rsp_status_issue.inc"
#include "rsp_status_spacing.inc"
#include "rsp_vector_phase.inc"
#include "rsp_first_retirement.inc"
static void hfp_dispatch_other(struct accu_result *result);
#include "rsp_effect_publication.inc"
#include "rsp_halt_phase.inc"
#include "rsp_cop2_issue.inc"
#include "rsp_semaphore.inc"
#include "rsp_semaphore_visibility.inc"

static RFR_TEXT(dispatch_other) void rfr_dispatch_other(struct accu_result *result)
{
    if (accu_test_argument() == RFR_SCOPE)
        rfr_run(result);
    else
        rpe_dispatch_other(result);
}

static RVP_TEXT(dispatch_other) void rvp_dispatch_other(struct accu_result *result)
{
    if (accu_test_argument() == RVP_SCOPE)
        rvp_run(result);
    else
        rfr_dispatch_other(result);
}

static RSB_TEXT(dispatch_other) void rsb_dispatch_other(struct accu_result *result)
{
    if (accu_test_argument() == RSB_SCOPE)
        rsb_run(result);
    else
        rvp_dispatch_other(result);
}

static RSD_TEXT(dispatch_other) void rsd_dispatch_other(struct accu_result *result)
{
    if (accu_test_argument() == RSD_SCOPE)
        rsd_run(result);
    else
        rsb_dispatch_other(result);
}

static RVA_TEXT(dispatch_other) void rva_dispatch_other(struct accu_result *result)
{
    if (accu_test_argument() == RVA_SCOPE)
        rva_run(result);
    else
        rsd_dispatch_other(result);
}

static RVC_TEXT(dispatch_other) void rvc_dispatch_other(struct accu_result *result)
{
    if (accu_test_argument() == RVC_SCOPE)
        rvc_run(result);
    else
        rva_dispatch_other(result);
}

RVI_TEXT(dispatch) void accu_rsp_foreground_dispatch(struct accu_result *result)
{
    if (accu_test_argument() == RVI_SCOPE)
        run_vector(result);
    else if (accu_test_argument() == RCI_SCOPE)
        rci_run(result);
    else if (accu_test_argument() == SEM_SCOPE)
        sem_run(result);
    else if (accu_test_argument() == SVW_FORWARD || accu_test_argument() == SVW_REVERSE)
        svw_run(result);
    else
        rvc_dispatch_other(result);
}
