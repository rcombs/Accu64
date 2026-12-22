#include "sp_yield_eret_layout.h"
#include "rsp/rsp_cpu_yield_layout.h"
#include "probe_capture.h"
#include "probe_devices.h"
#include "rdp/rdp_test.h"
#include "rdp/rdp_vi.h"
#include "scratch_code.h"

#include <rdk.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

enum {
    TEST_ID = 1554, MAGIC = 0x53594531, /* SYE1 */
    VISITS = 2, VI_REGS = 14, HANDLER_BYTES = 0x800, TRANSFERS = 2,
    CLEAR_SIGNALS = 0x00aaaa00, STOPPED = SP_STATUS_HALTED | SP_STATUS_BROKE,
    DMA_FLAGS = SP_STATUS_DMA_BUSY | SP_STATUS_DMA_FULL,
    GUARD = 0xc19acbe7u, OLD = 0x15a3bcb5,
};
enum { BAD_SETUP = 1, BAD_EDGE = 2, BAD_IRQ = 4, BAD_DATA = 8, BAD_RESTORE = 16 };
static const uint32_t slots[] = {0, 16, 48, 128, SYE_TAIL_SLOTS};
enum { LIVE_SLOTS = sizeof slots / sizeof *slots, CASES = LIVE_SLOTS + 3,
       ARMS = TRANSFERS * CASES + 3, ROWS = VISITS * ARMS };

struct live {
    uint32_t mode, slots, dma, prior_beam, beam, beam_lo, beam_hi, release_lo, release_hi;
    uint32_t vi_entry, vi_epc, vi_mi, vi_ack, dma_lo, dma_hi, sp_at_sig, sig_lo, sig_hi, exit_count;
    uint32_t sp_entry, sp_epc, sp_cause, sp_sr, sp_mi, sp_markers, sp_ack_lo, sp_ack_hi, sp_ack_mi, sp_eret;
    uint32_t first_return, marker_close, markers, raw_clear, raw_lo, raw_hi, raw_word;
    uint32_t ie_sr, ie_mi, ie_open, stop, done;
};

struct arm {
    uint32_t visit, flags, ri_before, ri_after, status, pc, mem, dram, len, raw_mi, after_ack;
    uint32_t result, work, guard, payload_hash, payload_errors;
    struct live time;
};

struct packet {
    uint32_t magic, version, count, completed, flags, stride, arms, live_slots;
    uint32_t vector, handler, runner, release, signal, eret, vi_return, vi_markers, vi_markers_end;
    uint32_t mtc0, ie_markers, ie_markers_end, runner_end, live, anchor, compare, release_age;
    uint32_t worker, worker_poll, worker_break, source, local, dma_bytes, live_slot_counts[LIVE_SLOTS];
    uint32_t vector_before[2], vector_after[2], mask_before, mask_after, status_before, status_after;
    uint32_t vi[VI_REGS];
    struct arm row[ROWS];
};

static volatile uint32_t *const vi = (void *)0xa4400000u, *const mask = (void *)0xa430000cu;
static volatile uint32_t *const vector = (void *)0x80000180u;
static volatile uint32_t *const sp = (void *)0xa4040000u, *const pc = (void *)0xa4080000u;
static volatile uint32_t *const imem = (void *)0xa4001000u, *const dmem = (void *)0xa4000000u;
static volatile const uint32_t *const ai = (void *)0xa4500000u, *const ri = (void *)0xa4700010u;
static volatile const uint32_t *const pi = (void *)0xa4600010u, *const si = (void *)0xa4800018u;

extern const uint32_t accu_sye_handler[], accu_sye_handler_end[], accu_sye_signal[], accu_sye_eret[];
extern const uint32_t accu_sye_runner[], accu_sye_runner_end[], accu_sye_release[], accu_sye_vi_return[];
extern const uint32_t accu_sye_vi_markers[], accu_sye_vi_markers_end[], accu_sye_mtc0[];
extern const uint32_t accu_sye_ie_markers[], accu_sye_ie_markers_end[];
extern const uint32_t accu_sye_worker[], accu_sye_worker_end[], accu_sye_worker_stop[], accu_sye_worker_poll[];

#define PACKET (*(struct packet *)ACCU_SCRATCH(probe_packet))
#define LIVE (*(struct live *)VHC_LIVE)
#define RUNNER_PC(site) (VHC_RUNNER + 4 * ((site) - accu_sye_runner))
#define HANDLER_PC(site) (VHC_HANDLER + 4 * ((site) - accu_sye_handler))

_Static_assert(sizeof(struct live) == SYE_LIVE_BYTES && offsetof(struct live, sig_lo) == SYE_SIG_LO &&
               offsetof(struct live, sp_epc) == SYE_SP_EPC && offsetof(struct live, ie_mi) == SYE_IE_MI &&
               sizeof(struct arm) == 228 && offsetof(struct packet, row) == 232 &&
               sizeof PACKET + 64 <= ACCU_probe_packet_BYTES, "SYE assembly and packet layout");
_Static_assert((VHC_HANDLER & 0x3fff) + HANDLER_BYTES < (VHC_RUNNER & 0x3fff) &&
               (VHC_RUNNER & 0x3fff) + VHC_RUNNER_BYTES <= 0x4000 &&
               (VHC_LIVE & 0x1fff) + SYE_LIVE_BYTES <= 0x2000 &&
               (SYE_SOURCE | 0x80000000) >= VHC_LIVE + SYE_LIVE_BYTES &&
               (SYE_SOURCE | 0x80000000) + SYE_DMA_BYTES <= ACCU_SCRATCH_BASE + ACCU_PROBE_PACKET_OFFSET &&
               SYE_LOCAL + SYE_DMA_BYTES < 0x1000 && YTK_GUARD < SYE_LOCAL,
               "SYE runner, handler, samples and DMA payload are disjoint");

#define VI_IRQ_SAVE_STORAGE (VHC_LIVE + 0x200)
#include "vi/vi_irq_vector.inc"
_Static_assert(SYE_LIVE_BYTES <= 0x200 && (VI_IRQ_SAVE_STORAGE & 0x1fff) + sizeof saved <= 0x2000,
               "Saved CPU state fits the fixture scratch");

static void restore_probe(void)
{
    restore_cpu();
    accu_probe_restore_sp_video();
}

static bool configure_video(struct packet *p)
{
    static const uint32_t setup[VI_REGS] = {
        0x13016, 0, 320, 1023, 0, 0x03e52239, 525, 3093,
        0x0c150c15, 0, 0x03ff0000, 0x000e0204, 512, 1024,
    };
    if (!accu_probe_quiet_ntsc_video())
        return false;
    for (unsigned i = 1; i < VI_REGS; ++i)
        if (i != 4)
            vi[i] = setup[i];

    if (!accu_vi_start_scanout(setup[0], 0, setup[10]))
        return false;
    for (unsigned i = 0; i < VI_REGS; ++i)
        p->vi[i] = vi[i];
    return true;
}

static bool quiet(void)
{
    return (sp[4] & (SP_STATUS_HALTED | DMA_FLAGS)) == SP_STATUS_HALTED &&
        !(dpc[DPC_STATUS] & DPC_BUSY) && !ai[1] && !(ai[3] & 0xc0000000u) && !((*pi | *si) & 3);
}

static uint32_t payload_word(unsigned i)
{
    return 0x13ecb701u ^ (0x10203u * i);
}

static bool follows(uint32_t later, uint32_t earlier)
{
    return later - earlier <= SYE_LIMIT;
}

/* Check the saved interrupt frame first. An ERET returning to a different point
 * in the sequence would also change the measured time. */
static unsigned inspect_interrupt(const struct packet *p, const struct live *t)
{
    const bool live = t->mode == SYE_LIVE;
    if (!t->sp_entry || !(t->sp_mi & SYE_MI_SP) || (t->sp_ack_mi & SYE_MI_SP) ||
        (t->sp_cause & 0x47c) != 0x400 || (t->sp_sr & 0xff07) != 0x403 ||
        t->sp_epc < (live ? p->vi_return : p->ie_markers) || t->sp_epc >= p->runner_end ||
        !follows(t->sp_entry, live ? t->exit_count : t->ie_open) ||
        !follows(t->sp_ack_lo, t->sp_entry) || !follows(t->sp_ack_hi, t->sp_ack_lo) ||
        !follows(t->sp_eret, t->sp_ack_hi))
        return BAD_IRQ;

    const uint32_t first = live ? p->vi_markers : p->ie_markers;
    const uint32_t end = live ? p->vi_markers_end : p->ie_markers_end;
    if (t->sp_epc >= first && t->sp_epc < end) {

        /* Each marker is one instruction and sets one more low bit. EPC
         * identifies the next instruction, so the saved mask must contain exactly
         * the preceding bits. No marker is in a delay slot. */
        const unsigned retired = (t->sp_epc - first) / 4;
        if (t->sp_markers != (1u << retired) - 1 || t->sp_cause >> 31)
            return BAD_IRQ;
    } else if (t->sp_markers != (t->sp_epc < first ? 0u : 255u)) {
        return BAD_IRQ;
    }
    return 0;
}

static unsigned inspect_time(const struct packet *p, const struct live *t)
{
    if (t->stop || !t->done || (t->beam & 0x3fe) != SYE_ANCHOR ||
        (t->prior_beam & 0x3fe) != SYE_ANCHOR - 2 || t->beam_hi - t->beam_lo > 128 ||
        t->release_lo - t->beam_hi - SYE_RELEASE_AGE > 16 || t->release_hi - t->release_lo > 128)
        return BAD_EDGE;
    const bool raw = t->mode == SYE_RAW_MI || t->mode == SYE_RAW_HALT;
    const bool unmask = t->mode >= SYE_IE_PENDING;

    /* In the VI path, the handler acknowledges VI before signalling SP. The
     * unmask cases instead open IE directly, with the SP request already pending
     * in just one case. */
    if (!unmask) {
        if (!t->vi_entry || !(t->vi_mi & SYE_MI_VI) || (t->vi_ack & SYE_MI_VI) ||
            (t->vi_mi & SYE_MI_SP) || (t->sp_at_sig & STOPPED) ||
            !!(t->sp_at_sig & SP_STATUS_DMA_BUSY) != t->dma ||
            !follows(t->vi_entry, t->release_hi) || !follows(t->dma_lo, t->vi_entry) ||
            !follows(t->dma_hi, t->dma_lo) || !follows(t->sig_lo, t->dma_hi) ||
            !follows(t->sig_hi, t->sig_lo) || !follows(t->exit_count, t->sig_hi))
            return BAD_IRQ;
    } else if (t->vi_entry || (t->ie_sr & 7) || (t->ie_sr & 0xff00) != 0x400 ||
               (t->ie_mi & SYE_MI_VI) || !!(t->ie_mi & SYE_MI_SP) != (t->mode == SYE_IE_PENDING) ||
               !follows(t->ie_open, t->release_hi)) {
        return BAD_IRQ;
    }

    if (raw) {
        if (t->sp_entry || !(t->raw_word & 1u) || !follows(t->raw_clear, t->sig_lo) ||
            !follows(t->raw_lo, t->raw_clear) || !follows(t->raw_hi, t->raw_lo))
            return BAD_IRQ;
    } else if (t->markers != 255 || !follows(t->first_return, unmask ? t->ie_open : t->exit_count) ||
               !follows(t->marker_close, t->first_return)) {
        return BAD_IRQ;
    }
    if (t->mode == SYE_LIVE || t->mode == SYE_IE_PENDING || t->mode == SYE_IE_EARLY) {
        unsigned flags = inspect_interrupt(p, t);

        if (t->mode == SYE_IE_EARLY && t->sp_markers != 255)
            flags |= BAD_IRQ;
        return flags;
    }
    return t->sp_entry ? BAD_IRQ : 0;
}

static bool prime_dma(void)
{
    sp[0] = SYE_LOCAL - 8;
    sp[1] = SYE_SOURCE - 8;
    dma_barrier();
    sp[2] = 7;
    dma_barrier();
    const uint32_t start = TICKS_READ();
    while ((sp[4] & DMA_FLAGS) && TICKS_READ() - start < TICKS_FROM_MS(5)) {}
    return !(sp[4] & DMA_FLAGS) && sp[0] == SYE_LOCAL && sp[1] == SYE_SOURCE &&
        dmem[SYE_LOCAL / 4 - 2] == GUARD && dmem[SYE_LOCAL / 4 - 1] == ~GUARD;
}

static void measure(struct arm *r, const struct packet *p, uint32_t sr, unsigned index)
{
    const unsigned choice = index % CASES;
    const unsigned mode = index >= TRANSFERS * CASES ? SYE_IE_PENDING + index - TRANSFERS * CASES :
        choice < LIVE_SLOTS ? SYE_LIVE : SYE_RAW_MI + choice - LIVE_SLOTS;
    const bool dma = index >= CASES && index < 2 * CASES;
    const bool request = mode <= SYE_RAW_HALT;
    const bool has_irq = mode != SYE_VI_CONTROL && mode != SYE_IE_DRY;
    const bool unmask = mode >= SYE_IE_PENDING;

    const bool raw = mode == SYE_RAW_MI || mode == SYE_RAW_HALT;
    LIVE = (struct live){.mode = mode, .slots = mode == SYE_LIVE ? slots[choice] : 0, .dma = dma};
    set_mask(0);
    vi[3] = unmask ? 1023 : SYE_COMPARE;
    vi[4] = 0;
    sp[4] = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_BROKE | SP_WSTATUS_CLEAR_INTR |
        SP_WSTATUS_CLEAR_SSTEP | CLEAR_SIGNALS |
        (has_irq ? SP_WSTATUS_SET_INTR_BREAK : SP_WSTATUS_CLEAR_INTR_BREAK);
    dma_barrier();

    if (!quiet() || (*mi_interrupt & (SYE_MI_SP | SYE_MI_VI | MI_DP)) || !prime_dma()) {
        r->flags = BAD_SETUP;
        r->time = LIVE;
        return;
    }
    *pc = SYE_RSP_ENTRY;
    sp[0] = SYE_LOCAL;
    sp[1] = SYE_SOURCE;
    dmem[YTK_RESULT / 4] = OLD;
    dmem[YTK_WORK / 4] = 0;
    dmem[YTK_GUARD / 4] = GUARD;
    dmem[SYE_LOCAL / 4 - 1] = GUARD;

    for (unsigned i = 0; i < SYE_DMA_BYTES / 4; ++i)
        dmem[SYE_LOCAL / 4 + i] = OLD;
    dmem[(SYE_LOCAL + SYE_DMA_BYTES) / 4] = ~GUARD;
    set_mask((unmask ? 0 : SYE_MI_VI) | (raw || !has_irq ? 0 : SYE_MI_SP));
    r->ri_before = *ri;
    ((void (*)(struct live *, uint32_t))VHC_RUNNER)(&LIVE, sr);
    r->ri_after = *ri;
    r->time = LIVE;
    r->flags = inspect_time(p, &r->time);

    const uint32_t start = TICKS_READ();
    do {
        r->status = sp[4];
        r->raw_mi = *mi_interrupt;
        if ((r->status & (STOPPED | DMA_FLAGS)) == STOPPED)
            break;
    } while (TICKS_READ() - start < TICKS_FROM_MS(5));
    r->pc = *pc;
    r->mem = sp[0];
    r->dram = sp[1];
    r->len = sp[2];
    r->result = dmem[YTK_RESULT / 4];
    r->work = dmem[YTK_WORK / 4];
    r->guard = dmem[YTK_GUARD / 4];

    const volatile uint32_t *const source = UncachedAddr((void *)(SYE_SOURCE | 0x80000000));
    for (unsigned i = 0; i < SYE_DMA_BYTES / 4; ++i) {
        const uint32_t word = dmem[SYE_LOCAL / 4 + i];
        r->payload_hash = r->payload_hash * 33u ^ word;
        r->payload_errors += word != (dma ? payload_word(i) : OLD) || source[i] != payload_word(i);
    }
    const volatile uint32_t *const prefix = UncachedAddr((void *)((SYE_SOURCE - 8) | 0x80000000));
    r->payload_errors += prefix[0] != GUARD || prefix[1] != ~GUARD;
    r->payload_errors += dmem[SYE_LOCAL / 4 - 1] != GUARD;
    r->payload_errors += dmem[(SYE_LOCAL + SYE_DMA_BYTES) / 4] != ~GUARD;
    sp[4] = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_INTR;
    vi[4] = 0;
    dma_barrier();
    r->after_ack = *mi_interrupt;

    const uint32_t expected = STOPPED | (has_irq ? SP_STATUS_INTERRUPT_ON_BREAK : 0) |
        (request ? SP_STATUS_SIG0 : 0);
    if ((r->status & (STOPPED | DMA_FLAGS | SP_STATUS_INTERRUPT_ON_BREAK | SP_STATUS_SIG0)) != expected ||
        r->pc != p->worker_break + 4 || r->mem != SYE_LOCAL + dma * SYE_DMA_BYTES ||
        r->dram != SYE_SOURCE + dma * SYE_DMA_BYTES || r->payload_errors || r->guard != GUARD ||
        r->result != (request ? YTK_YIELDED : YTK_NORMAL) ||
        r->work < YTK_ADDITIONS || r->work > YTK_ITERATIONS * YTK_ADDITIONS ||
        r->work % YTK_ADDITIONS || (!request && r->work != YTK_ITERATIONS * YTK_ADDITIONS))
        r->flags |= BAD_DATA;

    if ((r->raw_mi & (SYE_MI_SP | SYE_MI_VI | MI_DP)) != (raw ? SYE_MI_SP : 0) ||
        (r->after_ack & (SYE_MI_SP | SYE_MI_VI | MI_DP)))
        r->flags |= BAD_IRQ;
    if (!(r->ri_before & r->ri_after & 0x20000u))
        r->flags |= BAD_SETUP;
}

static void score_order(struct accu_result *result, const struct packet *p)
{
    for (unsigned i = 0; i < p->completed; ++i) {
        const struct live *const t = &p->row[i].time;
        if (t->mode != SYE_LIVE)
            continue;
        const int32_t separation = (int32_t)(t->sp_entry - t->first_return);
        if (!t->slots)
            accu_timing_check(result, separation, 1, SYE_LIMIT);
        else if (t->slots == SYE_TAIL_SLOTS)
            accu_timing_check(result, separation, -SYE_LIMIT, -1);
    }
}

static void sp_yield_eret(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    if (!accu_probe_claim_sp_video(result))
        return;
    const unsigned handler_bytes = 4 * (accu_sye_handler_end - accu_sye_handler);

    const unsigned runner_bytes = 4 * (accu_sye_runner_end - accu_sye_runner);
    const unsigned worker_words = accu_sye_worker_end - accu_sye_worker;
    struct packet *const p = &PACKET;
    *p = (struct packet){
        .magic = MAGIC, .version = 1, .count = ROWS, .stride = sizeof(struct arm), .arms = ARMS,
        .live_slots = LIVE_SLOTS, .vector = (uintptr_t)vector, .handler = VHC_HANDLER,
        .runner = VHC_RUNNER, .release = RUNNER_PC(accu_sye_release),
        .signal = HANDLER_PC(accu_sye_signal), .eret = HANDLER_PC(accu_sye_eret),
        .vi_return = RUNNER_PC(accu_sye_vi_return), .vi_markers = RUNNER_PC(accu_sye_vi_markers),
        .vi_markers_end = RUNNER_PC(accu_sye_vi_markers_end), .mtc0 = RUNNER_PC(accu_sye_mtc0),
        .ie_markers = RUNNER_PC(accu_sye_ie_markers), .ie_markers_end = RUNNER_PC(accu_sye_ie_markers_end),
        .runner_end = RUNNER_PC(accu_sye_runner_end), .live = VHC_LIVE, .anchor = SYE_ANCHOR,
        .compare = SYE_COMPARE, .release_age = SYE_RELEASE_AGE, .worker = SYE_RSP_ENTRY,
        .worker_poll = SYE_RSP_ENTRY + 4 * (accu_sye_worker_poll - accu_sye_worker),
        .worker_break = SYE_RSP_ENTRY + 4 * (accu_sye_worker_stop - accu_sye_worker),
        .source = SYE_SOURCE, .local = SYE_LOCAL, .dma_bytes = SYE_DMA_BYTES,
    };

    memcpy(p->live_slot_counts, slots, sizeof slots);
    saved = (struct vi_irq_saved){.status = status_read()};
    if ((saved.status & 0x40001e) || runner_bytes > VHC_RUNNER_BYTES || handler_bytes > HANDLER_BYTES ||
        SYE_RSP_ENTRY + worker_words * 4 > 0x1000 || !quiet()) {
        p->flags = BAD_SETUP;
        goto done;
    }
    const uint32_t sr = (saved.status & ~0xff01u) | 0x400u;
    status_write(sr);
    saved.vector[0] = vector[0];
    saved.vector[1] = vector[1];
    saved.mask = *mask & 0x3f;
    __asm__ volatile("mfc0 %0,$14; mfc0 %1,$28; mfc0 %2,$29"
                     : "=r"(saved.epc), "=r"(saved.taglo), "=r"(saved.taghi));
    saved.armed = true;
    accu_on_cleanup(restore_probe);
    p->status_before = saved.status;
    p->mask_before = saved.mask;

    memcpy(p->vector_before, saved.vector, sizeof saved.vector);
    set_mask(0);
    if (!configure_video(p)) {
        p->flags = BAD_EDGE;
    } else {
        accu_install_code((void *)VHC_RUNNER, accu_sye_runner, runner_bytes);
        accu_install_code((void *)VHC_HANDLER, accu_sye_handler, handler_bytes);
        for (unsigned i = 0; i < worker_words; ++i)
            imem[SYE_RSP_ENTRY / 4 + i] = accu_sye_worker[i];

        data_cache_hit_writeback_invalidate((void *)((SYE_SOURCE - 16) | 0x80000000), SYE_DMA_BYTES + 16);
        volatile uint32_t *const source = UncachedAddr((void *)((SYE_SOURCE - 8) | 0x80000000));
        source[0] = GUARD;
        source[1] = ~GUARD;
        for (unsigned i = 0; i < SYE_DMA_BYTES / 4; ++i)
            source[i + 2] = payload_word(i);
        set_vector(0x08000000 | ((VHC_HANDLER >> 2) & 0x03ffffff), 0x401b4800);
        for (unsigned visit = 0; visit < VISITS && !(p->flags & BAD_SETUP); ++visit) {
            for (unsigned i = 0; i < ARMS && !(p->flags & BAD_SETUP); ++i) {
                const unsigned index = visit ? ARMS - 1 - i : i;
                struct arm *const r = &p->row[p->completed++];
                r->visit = visit;
                measure(r, p, sr, index);
                p->flags |= r->flags;
            }
        }
    }
    restore_cpu();
    p->vector_after[0] = vector[0];
    p->vector_after[1] = vector[1];
    p->mask_after = *mask & 0x3f;
    p->status_after = status_read();

    if (memcmp(p->vector_before, p->vector_after, sizeof p->vector_before) ||
        p->mask_before != p->mask_after || p->status_before != p->status_after)
        p->flags |= BAD_RESTORE;
done:
    accu_probe_capture(TEST_ID, p, offsetof(struct packet, row) + p->completed * sizeof(struct arm));
    accu_exact(result, p->flags, 0);
    if (!p->flags) {
        accu_exact(result, p->completed, p->count);
        score_order(result, p);
    }
}

ACCU_TEST_TABLE(accu_sp_yield_eret_tests) = {
    ACCU_ON_DEMAND(TEST_ID, "cpu.sp-yield-eret-crossover", sp_yield_eret,
                   .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI),
    {0},
};
