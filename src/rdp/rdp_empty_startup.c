#include "rdp_startup.h"
#include "contention/device_overlap.h"
#include "memory/memory_map.h"
#include "probe_capture.h"
#include "probe_devices.h"
#include "rdp_vi.h"

#include <rdk.h>

enum {
    EMPTY_MAGIC = 0x45535431, /* EST1 */
    PHASE = 192, REPEATS = 4, TRIALS = 2 * REPEATS,
    DMA_WORDS = RSP_STARTUP_BYTES / 4, PENDING = START_VALID | END_VALID,
    MI_SP = 1, MI_GRAPHICS = MI_SP | MI_DP,
    SETUP = 1, BEAM = 2, EMPTY = 4, OFFER = 8, FETCH = 16, FINAL = 32, DATA = 64,
    EMPTY_TIME = 128, OFFER_TIME = 256,
};
static const unsigned ages[2] = {512, 896};
static volatile uint32_t *const vi = (void *)0xa4400000;
static volatile uint32_t *const ai = (void *)0xa4500000;
static volatile uint32_t *const sp = (void *)0xa4040000;
static volatile uint32_t *const dmem = (void *)0xa4000000;
static volatile uint32_t *const imem = (void *)0xa4001000;
static volatile uint32_t *const pc = (void *)0xa4080000;
extern const uint32_t accu_rsp_empty_startup_begin[], accu_rsp_empty_startup_dma[], accu_rsp_empty_startup_end[];

struct span { uint32_t lo, hi; };
struct snapshot {
    struct span sampled, fetch;
    uint32_t end_before, start, status, current, end_after, mi;
};
struct event {
    struct span count;
    struct snapshot state;
};
struct trial {
    uint32_t visit, dma, age, failed, beam_before, beam_after;
    struct span beam, release;
    uint32_t pre_start, pre_end, pre_current, pre_status, pre_sp, pre_mi;
    struct snapshot first;
    struct event empty, offer, fetch, sprq;
    uint32_t final_start, final_end, final_current, final_status, final_sp, final_pc, mem, dram, len;
    uint32_t checksum, mismatches, after_sp_ack, after_dp_ack;
    struct span fullsync, dp_irq;
};
struct report {
    uint32_t magic, stride, count, failed, old, start, data, final, source, halfline;
    struct trial runs[TRIALS];
};
struct work {
    _Alignas(64) uint32_t source[DMA_WORDS];
    _Alignas(16) uint32_t old[2], list[4];
};
#define packet (*(struct report *)ACCU_SCRATCH(probe_packet))
#define area (*(struct work *)(ACCU_SCRATCH(probe_packet) + 0x4000))
_Static_assert(offsetof(struct report, runs) == 40 && sizeof(struct trial) == 364 &&
               sizeof(struct report) <= 0x4000 && 0x4000 + sizeof(struct work) <= ACCU_probe_packet_BYTES,
               "Empty launch packet and RDRAM sources");

static bool inflight;

static void restore(void)
{
    if (inflight) {
        *sp_status = SP_WSTATUS_SET_HALT;
        dma_barrier();
        dpc[DPC_STATUS] = 0x20; /* Flush a still-owned test range on timeout. */
        dma_barrier();
        inflight = false;
    }
    accu_overlap_sp_restore();
    accu_rdp_restore();
    accu_probe_restore_video();
}

static uint32_t word(unsigned i)
{
    return 0x685ea23bu ^ (0x19083u * i);
}

static bool video(void)
{
    const uint32_t mode[] = {
        0x13016, 0, 320, 1023, 0, 0x03e52239, 525, 3093, 0x0c150c15, 0, 0x03ff0000, 0x000e0204, 0x200, 0x400,
    };
    accu_vi_stop_scanout();
    for (unsigned i = 1; i < sizeof mode / sizeof *mode; ++i)
        if (i != 4)
            vi[i] = mode[i];
    return accu_vi_start_scanout(mode[0], mode[9], mode[10]);
}

static bool align(struct trial *r)
{
    const uint32_t timeout = TICKS_READ();
    unsigned last_line = UINT32_MAX;
    uint32_t last_sample = timeout;
    while (TICKS_READ() - timeout < TICKS_FROM_MS(40)) {
        const uint32_t t = TICKS_READ();
        const unsigned line = vi[4];
        if ((last_line & 0x3fe) == PHASE - 2 && (line & 0x3fe) == PHASE) {
            r->beam = (struct span){last_sample, TICKS_READ()};
            return true;
        }
        last_line = line;
        last_sample = t;
    }
    return false;
}

static struct snapshot sample(void)
{
    struct snapshot s;
    s.sampled.lo = TICKS_READ();
    s.end_before = dpc[DPC_END];
    s.start = dpc[DPC_START];
    s.status = dpc[DPC_STATUS];
    s.fetch.lo = TICKS_READ();
    s.current = dpc[DPC_CURRENT];
    s.fetch.hi = TICKS_READ();
    s.end_after = dpc[DPC_END];
    s.mi = *mi_interrupt;
    s.sampled.hi = TICKS_READ();
    return s;
}

static void record(struct event *event, const struct snapshot *s, uint32_t lo, uint32_t hi)
{
    if (!event->state.sampled.hi)
        *event = (struct event){{lo, hi}, *s};
}

static __attribute__((noipa)) void observe(struct trial *r, uint32_t base, uint32_t data)
{
    uint32_t no_empty = r->release.lo, no_offer = no_empty, no_fetch = no_empty, no_sp = no_empty;
    do {
        struct snapshot s = sample();
        if (!r->first.sampled.hi)
            r->first = s;
        /* The first END read still bounds a transition when END changes
         * inside this snapshot. A positive needs two equal reads. */
        const bool stable = s.end_before == s.end_after;
        const bool accepted = stable && !(s.status & PENDING);
        if (accepted && s.end_after == base)
            record(&r->empty, &s, no_empty, s.sampled.hi);
        else if (s.end_before != base && s.end_before != data)
            no_empty = s.sampled.lo;
        if (accepted && s.end_after == data)
            record(&r->offer, &s, no_offer, s.sampled.hi);
        else if (s.end_before != data || (stable && (s.status & PENDING)))
            no_offer = s.sampled.lo;

        if (s.current == data)
            record(&r->fetch, &s, no_fetch, s.fetch.hi);
        else
            no_fetch = s.fetch.lo;
        if (s.mi & MI_SP)
            record(&r->sprq, &s, no_sp, s.sampled.hi);
        else
            no_sp = s.sampled.lo;
        if (r->offer.state.sampled.hi && r->fetch.state.sampled.hi && r->sprq.state.sampled.hi)
            break;
    } while (TICKS_READ() - r->release.lo < TICKS_FROM_MS(6));
}

static void stage(const struct trial *r)
{
    volatile uint32_t *const local = dmem + RSP_STARTUP_DATA / 4;
    for (unsigned i = 0; i < DMA_WORDS; ++i)
        local[i] = r->dma ? ~word(i) : word(i);
    local[-1] = 0xa9e13b72;
    local[DMA_WORDS] = 0x5c7014d9;
    dmem[RSP_STARTUP_INPUT / 4] = packet.start;
    dmem[RSP_STARTUP_INPUT / 4 + 1] = packet.source;
    dmem[RSP_STARTUP_SUM / 4] = 0;
    imem[RSP_STARTUP_IMEM / 4 + (accu_rsp_empty_startup_dma - accu_rsp_empty_startup_begin)] =
        r->dma ? *accu_rsp_empty_startup_dma : 0;
    *pc = RSP_STARTUP_IMEM;
    *sp_status = SP_WSTATUS_CLEAR_BROKE | SP_WSTATUS_CLEAR_INTR | SP_WSTATUS_CLEAR_SSTEP |
                 SP_WSTATUS_SET_INTR_BREAK;
    dma_barrier();
}

static bool run(struct trial *r)
{
    inflight = true;
    dpc[DPC_START] = packet.old;
    dpc[DPC_END] = packet.old + 8;
    dma_barrier();
    if (!accu_rdp_wait_dp()) {
        r->failed |= SETUP;
        return false;
    }
    *mi_mode = 0x800;
    dma_barrier();
    stage(r);
    r->pre_start = dpc[DPC_START];
    r->pre_end = dpc[DPC_END];
    r->pre_current = dpc[DPC_CURRENT];
    r->pre_status = dpc[DPC_STATUS];
    r->pre_sp = *sp_status;
    r->pre_mi = *mi_interrupt;

    if (r->pre_start != packet.old || r->pre_end != packet.old + 8 || r->pre_current != r->pre_end ||
        (r->pre_mi & MI_GRAPHICS) || (r->pre_status & DPC_BUSY) || (r->pre_sp & 0xf) != 1 || !align(r)) {
        r->failed |= SETUP;
        return false;
    }
    while (TICKS_READ() - r->beam.hi < r->age) {}
    r->beam_before = vi[4];
    r->release.lo = TICKS_READ();
    *sp_status = SP_WSTATUS_CLEAR_HALT;
    dma_barrier();
    r->release.hi = TICKS_READ();
    observe(r, packet.start, packet.data);
    r->beam_after = vi[4];

    if ((r->beam_before & 0x3fe) != PHASE || r->release.lo - r->beam.hi > r->age + 128)
        r->failed |= BEAM;
    if (!r->empty.state.sampled.hi || r->empty.state.start != packet.start || r->empty.state.current != packet.start || (r->empty.state.mi & MI_DP))
        r->failed |= EMPTY;
    if (!r->offer.state.sampled.hi || r->offer.state.start != packet.start || (r->offer.state.mi & MI_DP))
        r->failed |= OFFER;
    if (!r->fetch.state.sampled.hi || (r->fetch.state.mi & MI_DP))
        r->failed |= FETCH;
    r->final_sp = *sp_status;
    r->final_pc = *pc;
    r->mem = sp[0];
    r->dram = sp[1];
    r->len = sp[2];

    const uint32_t halt = RSP_STARTUP_IMEM + (accu_rsp_empty_startup_end - accu_rsp_empty_startup_begin - 1) * 4;
    if (!r->sprq.state.sampled.hi || (r->final_sp & 0x4f) != 0x43 || r->final_pc != halt ||
        dpc[DPC_START] != packet.start || (dpc[DPC_STATUS] & PENDING) ||
        (*mi_interrupt & MI_DP) || !r->offer.state.sampled.hi || !r->fetch.state.sampled.hi) {
        r->failed |= FINAL;
        return false;
    }
    *sp_status = SP_WSTATUS_CLEAR_INTR;
    dma_barrier();
    r->after_sp_ack = *mi_interrupt;

    r->fullsync.lo = TICKS_READ();
    dpc[DPC_END] = packet.final;
    dma_barrier();
    r->fullsync.hi = TICKS_READ();
    uint32_t start = r->fullsync.lo;
    do {
        const uint32_t lo = TICKS_READ();
        if (*mi_interrupt & MI_DP) {
            r->dp_irq = (struct span){start, TICKS_READ()};
            break;
        }
        start = lo;
    } while (TICKS_READ() - r->fullsync.lo < TICKS_FROM_MS(6));
    r->final_start = dpc[DPC_START];
    r->final_end = dpc[DPC_END];
    r->final_current = dpc[DPC_CURRENT];
    r->final_status = dpc[DPC_STATUS];
    *mi_mode = 0x800;
    dma_barrier();
    r->after_dp_ack = *mi_interrupt;

    if (!r->dp_irq.hi || (r->after_sp_ack & MI_GRAPHICS) || (r->after_dp_ack & MI_GRAPHICS) ||
        r->final_start != packet.start || r->final_end != packet.final || r->final_current != packet.final ||
        (r->final_status & DPC_BUSY)) {
        r->failed |= FINAL;
        return false;
    }
    inflight = false;

    volatile const uint32_t *const local = dmem + RSP_STARTUP_DATA / 4;
    r->mismatches = (local[-1] != 0xa9e13b72) + (local[DMA_WORDS] != 0x5c7014d9);
    for (unsigned i = 0; i < DMA_WORDS; ++i)
        r->mismatches += local[i] != word(i);
    r->checksum = dmem[RSP_STARTUP_SUM / 4];
    if (r->mismatches || r->checksum != (word(0) ^ word(DMA_WORDS - 1)) ||
        (r->dma && (r->mem != RSP_STARTUP_DATA + RSP_STARTUP_BYTES ||
                    r->dram != packet.source + RSP_STARTUP_BYTES || r->len != 0xff8)))
        r->failed |= DATA;
    return true;
}

static bool outside(const struct event *event, struct span release, int32_t low, int32_t high)
{
    return event->state.sampled.hi && !accu_timing_overlaps((int32_t)(event->count.lo - release.hi),
                                                            (int32_t)(event->count.hi - release.lo), low, high);
}

static __attribute__((noipa)) void grade_launches(void)
{
    /* Direct-console envelopes, with room for a partial sampling slot.
     * A fetch timestamp never substitutes for an acceptance timestamp. */
    for (unsigned i = 0; i < packet.count; ++i) {
        struct trial *const r = &packet.runs[i];
        if (outside(&r->empty, r->release, r->dma ? 704 : 640, r->dma ? 1088 : 1024))
            r->failed |= EMPTY_TIME;
        if (outside(&r->offer, r->release, 1728, 2304))
            r->failed |= OFFER_TIME;
        if ((i & 1) && !(r->failed & SETUP)) {
            const struct trial *const other = r - 1;
            const struct span age = {r->release.lo - r->beam.hi, r->release.hi - r->beam.lo};
            const struct span peer = {other->release.lo - other->beam.hi,
                                      other->release.hi - other->beam.lo};
            if (age.hi < peer.lo || peer.hi < age.lo)
                r->failed |= BEAM;
        }
        packet.failed |= r->failed;
    }
}

/* An empty range removes drawing work from startup. The observed delay still
 * includes the path that hands the range to the graphics engine. */
static void empty_startup(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_rdp_claim(result) || !accu_overlap_sp_claim(result))
        return;
    accu_probe_save_video();
    accu_on_cleanup(restore);
    inflight = false;

    memset(&packet, 0, sizeof packet);
    packet.magic = EMPTY_MAGIC;
    packet.stride = sizeof(struct trial);
    packet.old = PhysicalAddr(area.old);
    packet.start = PhysicalAddr(area.list);
    packet.data = packet.start + 8;
    packet.final = packet.data + 8;
    packet.source = PhysicalAddr(area.source);
    packet.halfline = PHASE;

    volatile struct work *const ram = UncachedAddr(&area);
    for (unsigned i = 0; i < DMA_WORDS; ++i)
        ram->source[i] = word(i);
    ram->old[0] = ram->list[2] = 0xe9000000;
    ram->old[1] = ram->list[0] = ram->list[1] = ram->list[3] = 0;
    dma_barrier();

    disable_interrupts();
    if (ai[1] || (ai[3] & 0xc0000000) || !video() ||
        !accu_rsp_dma_work_prepare(accu_rsp_empty_startup_begin, accu_rsp_empty_startup_end - accu_rsp_empty_startup_begin))
        packet.failed = SETUP;
    else
        for (unsigned i = 0; i < TRIALS; ++i) {
            struct trial *const r = &packet.runs[i];
            r->visit = i / 2;
            r->dma = (i ^ r->visit) & 1;
            r->age = ages[r->visit / 2];
            const bool completed = run(r);
            ++packet.count;
            packet.failed |= r->failed;
            if (!completed)
                break;
        }
    grade_launches();
    enable_interrupts();

    data_cache_hit_writeback(&packet, sizeof packet);
    accu_probe_capture(RDP_STARTUP_ID, &packet, sizeof packet);
    accu_exact_scored(result, packet.failed, EMPTY_TIME | OFFER_TIME);
}

void accu_rdp_startup_default(struct accu_result *);

void accu_rdp_startup_profile(struct accu_result *result)
{
    if (accu_test_argument() == RDP_STARTUP_EMPTY_SCOPE)
        empty_startup(result);
    else
        accu_rdp_startup_default(result);
}
