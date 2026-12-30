#include "test_policy.h"
#include "probe_capture.h"
#include "probe_devices.h"
#include "rdp/rdp_startup.h"
#include "rsp_foreground.h"
#include "rsp_vector_issue.h"

#include <rdk.h>

enum {
    COMPUTE, HOT_LOAD, REFILL, POLL, MODES,
    SIGNAL = 0, INTERRUPT, EVENTS,
    VISITS = 2, PHASES = 2, CENTER = 3 * FG_ITERATIONS,
    BAD_QUIET = 1, BAD_PHASE = 2, BAD_CPU = 4, BAD_SP = 8, BAD_ACK = 16, BAD_EDGE = 32,
    SP_IRQ = 1, DATA = RSP_STARTUP_DATA / 4,
};
#define GUARD UINT32_C(0x67bb418e)
#define BUSY_BITS (SP_STATUS_DMA_BUSY | SP_STATUS_DMA_FULL)
#define RESET_SP (SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_INTR | SP_WSTATUS_CLEAR_BROKE | \
                  SP_WSTATUS_CLEAR_INTR_BREAK | SP_WSTATUS_CLEAR_SIG0 | SP_WSTATUS_CLEAR_SSTEP)

static const uint32_t early_taps[] = {0, 128, 512, 4096, 16384};
static const int32_t offsets[] = {
    -2048, -512, -128, -48, -24, -8, 0, 8, 16, 24, 40, 64, 128, 512, 2048,
};
static const unsigned phases[PHASES] = {256, 384};
enum {
    EARLY = sizeof early_taps / sizeof *early_taps,
    APERTURES = EARLY + sizeof offsets / sizeof *offsets,
    ARMS = VISITS * PHASES * MODES * EVENTS * APERTURES,
    TIMING_MARGIN = 128,
};

struct stamps {
    uint32_t edge_lo, edge_hi, stop;
    uint32_t release_lo, release_hi, tap_lo, tap_hi, value;
    uint32_t blocks, checksum, polls, poll_bits;
};
struct trial {
    uint32_t visit, mode, event, phase, target, errors;
    struct stamps stamps;
    uint32_t before_sp, before_mi, before_dma[4];
    uint32_t finish_lo, finish_hi, after_sp, after_mi, after_dma[4];
    uint32_t terminal_pc, data[3], ack_lo, ack_hi, ack_mi, dp_before, dp_after;
};
struct packet {
    uint32_t magic, version, count, failed, code, ring, imem, iterations;
    struct trial rows[ARMS];
};

_Static_assert(FG_RELEASE == (SP_WSTATUS_CLEAR_HALT | SP_WSTATUS_CLEAR_BROKE | SP_WSTATUS_CLEAR_INTR |
                             SP_WSTATUS_CLEAR_SSTEP | SP_WSTATUS_SET_INTR_BREAK | SP_WSTATUS_CLEAR_SIG0),
               "Assembly SP command");
_Static_assert(offsetof(struct stamps, release_lo) == FG_RELEASE_LO &&
               offsetof(struct stamps, poll_bits) == FG_POLL_BITS &&
               sizeof(struct trial) == 164 && sizeof(struct packet) <= ACCU_probe_packet_BYTES,
               "Report and assembly layout");
_Static_assert(FG_CODE_OFFSET % 32u == 0 && FG_CODE_OFFSET % 0x4000u + FG_CODE_BYTES <= 0x4000u &&
               FG_CODE_OFFSET + FG_CODE_BYTES <= FG_RING_OFFSET &&
               FG_RING_OFFSET % 0x2000u == 0 && FG_RING_ALIAS + 16u == FG_RING_BYTES &&
               FG_RING_OFFSET + FG_RING_BYTES <= ACCU_PROBE_PACKET_OFFSET,
               "Fixed I-cache and D-cache indices and disjoint packet");
_Static_assert((POLL & FG_TAP_MI) == 0, "Assembly mode bits");

typedef unsigned cpu_program(volatile struct stamps *, unsigned target, unsigned phase, unsigned mode);
extern const uint32_t accu_rsp_foreground_cpu[], accu_rsp_foreground_cpu_end[];
extern const uint32_t accu_rsp_foreground_sp[], accu_rsp_foreground_break[], accu_rsp_foreground_sp_end[];
static volatile uint32_t *const sp = (void *)0xa4040000u, *const dmem = (void *)0xa4000000u;
static volatile uint32_t *const vi = (void *)0xa4400000u, *const pc = (void *)0xa4080000u;
static volatile const uint32_t *const dp_status = (void *)0xa410000cu, *const mi = (void *)0xa4300008u;
static volatile const uint32_t *const ai = (void *)0xa4500000u;
static volatile const uint32_t *const pi_status = (void *)0xa4600010u, *const si_status = (void *)0xa4800018u;

static void sync_bus(void) { __asm__ volatile("sync" ::: "memory"); }

static bool other_devices_idle(uint32_t dpc)
{
    return !(dpc & 0x742u) && !ai[2] && !ai[1] && !(ai[3] & 0xc0000000u) &&
           !((*pi_status | *si_status) & 3);
}

static void prepare_cpu(void)
{
    void *const code = accu_scratch + FG_CODE_OFFSET;
    data_cache_hit_writeback_invalidate(code, FG_CODE_BYTES);
    volatile uint32_t *const raw = UncachedAddr(code);
    for (unsigned i = 0; i < FG_CODE_BYTES / 4; ++i)
        raw[i] = accu_rsp_foreground_cpu[i];

    void *const ring = accu_scratch + FG_RING_OFFSET;
    data_cache_hit_writeback_invalidate(ring, FG_RING_BYTES);
    volatile uint32_t *const words = UncachedAddr(ring);
    const unsigned alias = FG_RING_ALIAS / 4;
    words[0] = words[4] = words[alias] = 3;
    words[1] = words[5] = words[alias + 1] = GUARD;
    sync_bus();
    inst_cache_hit_invalidate(code, FG_CODE_BYTES);
}

static bool guards(void)
{
    volatile const uint32_t *const ring = UncachedAddr(accu_scratch + FG_RING_OFFSET);
    const unsigned alias = FG_RING_ALIAS / 4;
    return ring[0] == 3 && ring[4] == 3 && ring[alias] == 3 &&
           ring[1] == GUARD && ring[5] == GUARD && ring[alias + 1] == GUARD;
}

static uint32_t check_stamps(volatile const struct trial *r)
{
    volatile const struct stamps *t = &r->stamps;
    uint32_t errors = 0;
    if (t->edge_hi - t->edge_lo > 128 || t->stop - t->edge_hi > 128 ||
        t->release_lo - t->edge_hi < r->phase ||
        t->release_lo - t->edge_hi > r->phase + 12 ||
        t->release_hi - t->release_lo > 80 ||
        t->tap_lo - t->release_hi < r->target ||
        t->tap_lo - t->release_hi > r->target + 128 ||
        t->tap_hi - t->tap_lo > 80)
        errors |= BAD_PHASE;
    const bool loads = r->mode == HOT_LOAD || r->mode == REFILL;
    const uint32_t polls = r->mode == POLL ? t->blocks / 32 : 0;
    if (!t->blocks || t->checksum != t->blocks * (loads ? 6 : 16) ||
        t->polls != polls || (!polls && t->poll_bits))
        errors |= BAD_CPU;
    return errors;
}

static uint32_t drain(volatile struct trial *r)
{
    /* The measured visit ends at its single tap. Wait past the nominal
       BREAK before collecting completion and ACK witnesses. */
    const uint32_t origin = r->stamps.release_hi;
    while (TICKS_READ() - origin < 2 * CENTER + 4096) {}
    do {
        r->finish_lo = TICKS_READ();
        r->after_mi = *mi;
        r->finish_hi = TICKS_READ();
    } while (!(r->after_mi & SP_IRQ) && r->finish_hi - origin < TICKS_FROM_MS(20));
    r->after_sp = sp[4];
    r->terminal_pc = *pc;
    r->dp_after = *dp_status;
    for (unsigned i = 0; i < 4; ++i)
        r->after_dma[i] = sp[i];
    for (unsigned i = 0; i < 3; ++i)
        r->data[i] = dmem[DATA + i];

    r->ack_lo = TICKS_READ();
    sp[4] = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_INTR;
    sync_bus();
    r->ack_mi = *mi;
    r->ack_hi = TICKS_READ();

    uint32_t errors = 0;
    const unsigned break_pc = RSP_STARTUP_IMEM + 4 * (accu_rsp_foreground_break - accu_rsp_foreground_sp);
    const unsigned done = SP_STATUS_HALTED | SP_STATUS_BROKE | SP_STATUS_SIG0;
    if (!(r->after_mi & SP_IRQ) || (r->after_sp & (done | BUSY_BITS)) != done ||
        r->terminal_pc != break_pc + 4 || r->data[1] != 2 * FG_ITERATIONS ||
        r->data[0] != GUARD || r->data[2] != ~GUARD)
        errors |= BAD_SP;
    for (unsigned i = 0; i < 4; ++i)
        if (r->before_dma[i] != r->after_dma[i])
            errors |= BAD_SP;
    if (r->ack_mi & SP_IRQ)
        errors |= BAD_ACK;
    if (!other_devices_idle(r->dp_after) || vi[0] || vi[9] || vi[10] != 0x03ff0000)
        errors |= BAD_QUIET;
    return errors;
}

static uint32_t measure(volatile struct trial *r)
{
    sp[4] = RESET_SP;
    *pc = RSP_STARTUP_IMEM;
    dmem[DATA] = GUARD;
    dmem[DATA + 1] = 0;
    dmem[DATA + 2] = ~GUARD;
    sync_bus();
    r->before_sp = sp[4];
    r->before_mi = *mi;
    r->dp_before = *dp_status;
    for (unsigned i = 0; i < 4; ++i)
        r->before_dma[i] = sp[i];
    if ((r->before_sp & (SP_STATUS_HALTED | SP_STATUS_BROKE | BUSY_BITS | SP_STATUS_SIG0)) != SP_STATUS_HALTED ||
        r->before_mi & SP_IRQ || !other_devices_idle(r->dp_before))
        return BAD_QUIET;

    vi[0] = 0x13016;                     /* The window has already crossed a field empty. */
    sync_bus();
    cpu_program *const cpu = (void *)(accu_scratch + FG_CODE_OFFSET);
    if (cpu(&r->stamps, r->target, r->phase, r->mode | (r->event == INTERRUPT ? FG_TAP_MI : 0)))
        return BAD_PHASE;

    uint32_t errors = check_stamps(r);
    const bool sig = r->event == SIGNAL;
    const uint32_t value = r->stamps.value;
    const bool seen = value & (sig ? SP_STATUS_SIG0 : SP_IRQ);
    const uint32_t deadline = CENTER * (1 + r->event);
    const uint32_t youngest = r->stamps.tap_lo - r->stamps.release_hi;
    const uint32_t oldest = r->stamps.tap_hi - r->stamps.release_lo;
    /* Use only apertures that lie wholly outside the measured timing band. */
    if ((sig && (value & (SP_STATUS_HALTED | SP_STATUS_BROKE | BUSY_BITS))) ||
        (seen && oldest < deadline - TIMING_MARGIN) ||
        (!seen && youngest > deadline + TIMING_MARGIN))
        errors |= BAD_EDGE;
    return errors | drain(r);
}

void accu_test_rsp_foreground(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_sp_video(result))
        return;
    struct packet *const storage = (void *)ACCU_SCRATCH(probe_packet);
    accu_probe_clear_buffers(storage, sizeof *storage);
    volatile struct packet *const p = UncachedAddr(storage);
    p->magic = 0x52534631;               /* RSF1 */
    p->version = 2;
    p->code = ACCU_SCRATCH_BASE + FG_CODE_OFFSET;
    p->ring = ACCU_SCRATCH_BASE + FG_RING_OFFSET;
    p->imem = RSP_STARTUP_IMEM;
    p->iterations = FG_ITERATIONS;

    const unsigned words = accu_rsp_foreground_sp_end - accu_rsp_foreground_sp;
    if ((accu_rsp_foreground_cpu_end - accu_rsp_foreground_cpu) * 4 != FG_CODE_BYTES ||
        !accu_probe_quiet_ntsc_video() || !accu_rsp_dma_work_prepare(accu_rsp_foreground_sp, words)) {
        p->failed = BAD_QUIET;
        goto done;
    }
    prepare_cpu();
    const uint32_t status = C0_STATUS();
    C0_WRITE_STATUS(status & ~1u);
    for (unsigned visit = 0; visit < VISITS; ++visit)
        for (unsigned i = 0; i < PHASES * MODES * EVENTS * APERTURES; ++i) {
            const unsigned index = visit ? PHASES * MODES * EVENTS * APERTURES - 1 - i : i;
            const unsigned aperture = index / (MODES * EVENTS) % APERTURES;
            volatile struct trial *const r = &p->rows[p->count++];
            r->visit = visit;
            r->mode = index % MODES;
            r->event = index / MODES % EVENTS;
            r->phase = phases[index / (MODES * EVENTS * APERTURES)];
            r->target = aperture < EARLY ? early_taps[aperture] :
                        CENTER * (1 + r->event) + offsets[aperture - EARLY];
            r->errors = measure(r);
            p->failed |= r->errors;
            if (r->errors & (BAD_QUIET | BAD_SP | BAD_ACK) || !r->stamps.blocks)
                goto restore_cpu;
        }
restore_cpu:
    if (!guards())
        p->failed |= BAD_CPU;
    C0_WRITE_STATUS(status);
done:
    accu_probe_capture(ACCU_RSP_FOREGROUND, storage, offsetof(struct packet, rows) + p->count * sizeof p->rows[0]);
    accu_exact(result, p->failed, 0);
}

extern void accu_rsp_foreground_dispatch(struct accu_result *result);

static const struct accu_parameter_range ranges_1516[] = {
    {RVI_SCOPE, SEM_SCOPE, 4, "Scope"},
    {SVW_FORWARD, SVW_REVERSE, 1, "Posted stores, marker, and semaphore"},
};

static const struct accu_parameters parameters_1516 = {
    .ranges = ranges_1516,
    .range_count = sizeof ranges_1516 / sizeof *ranges_1516,
};

const struct accu_test_meta accu_meta_1516 = {
    .parameters = &parameters_1516
};

ACCU_TEST_TABLE(accu_rsp_foreground_tests) = {
    ACCU_ON_DEMAND(ACCU_RSP_FOREGROUND, "rsp.cpu-foreground", accu_rsp_foreground_dispatch, .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_1516),
    {0},
};
