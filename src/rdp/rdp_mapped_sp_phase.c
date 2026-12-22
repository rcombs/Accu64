#include "test_policy.h"
#include "contention/device_overlap.h"
#include "rsp/dmem_bandwidth.h"
#include "fault.h"
#include "memory/memory_map.h"
#include "probe_capture.h"
#include "probe_devices.h"
#include "rdp_mapped_prefix.h"
#include "rdp_startup.h"
#include "rdp_vi.h"
#include "rdram/rdram_grant_order.h"

#include <rdk.h>
#include <string.h>

enum {
    MAGIC = 0x4d535032, HALF_LINE = 192, LAUNCH = 2048, FOLLOWUP = 1024,
    VISIBLE_H = 0x006c02ec, VI_CONTROL = 0x13016, VI_V = 0x002501ff,
    CLEAR_DP = 0x800, MI_SP = 1, END_BYTES = 8 + RDP_MAPPED_NOP_BYTES,
    WORDS = RDP_MAPPED_READ_BYTES / 4, REPEATS = 64, PRIME_OFFSET = 0x200,
};
enum traffic { PARKED, SINGLE, REPEATED, TRAFFIC };
enum observer { CURRENT, DRAM, LEN, STATUS, TAG128, TAG256, TAG320, ROUNDS, OBSERVERS };
enum visit_kind { FETCH, MILESTONE, REPEAT_PROGRESS, REPEAT_INTERMEDIATE };
enum { VISITS = 2, MODES = 2, PHASES = 4, CUTS = 3, FETCH_OBSERVERS = 3, MILESTONES = 18,
       FETCH_ARMS = TRAFFIC * PHASES * CUTS * FETCH_OBSERVERS,
       MILESTONE_ARMS = MILESTONES * ROUNDS,
       REPEAT_END_PHASE = 192, REPEAT_FETCH_AGE = 512,
       REPEAT_ARMS = OBSERVERS + (OBSERVERS - FETCH_OBSERVERS),
       EARLY_INTERMEDIATE_ARMS = 4, MID_FETCH_AGE = 384,
       INTERMEDIATE_ARMS = EARLY_INTERMEDIATE_ARMS + 1 + FETCH_OBSERVERS + 2,
       INTERMEDIATE_FIRST = FETCH_ARMS + MILESTONE_ARMS + REPEAT_ARMS,
       ARMS = INTERMEDIATE_FIRST + INTERMEDIATE_ARMS,
       ROWS = VISITS * MODES * ARMS };
enum { BAD_SETUP = 1, BAD_BEAM = 2, BAD_CLOCK = 4, BAD_PREFIX = 8, BAD_DP = 16,
       BAD_SP = 32, BAD_SOURCE = 64, BAD_PAYLOAD = 128, BAD_COMMANDS = 256,
       BAD_FETCH_PHASE = 512, BAD_SP_PHASE = 1024, BAD_REPEAT_ROUNDS = 2048, BAD_REPEAT_FETCH = 4096 };
enum { EVENT_RELEASE, EVENT_END, EVENT_TAP, EVENTS };
enum { SP_INTERRUPTED = SP_STATUS_HALTED | SP_STATUS_BROKE,
       SP_PENDING = SP_STATUS_DMA_BUSY | SP_STATUS_DMA_FULL, SP_LOW = SP_INTERRUPTED | SP_PENDING };
#define BEFORE_GUARD 0x22232223u
#define AFTER_GUARD 0xfffcfffcu

/* The milestone sweep uses release-relative cuts; the fetch sweep uses
 * offer-relative cuts. Count stamps retain any actual schedule slip. */
static const int end_phases[PHASES] = {-208, -96, 64, 192};
static const int fetch_cuts[CUTS] = {128, 256, 512};
static const int milestone_cuts[MILESTONES] = {
    -48, 0, 16, 20, 24, 28, 32, 36, 40, 44, 48, 52, 64, 72, 96, 144, 288, 512,
};
static volatile uint32_t *const vi = (void *)0xa4400000u, *const ai = (void *)0xa4500000u;
static volatile const uint32_t *const pi = (void *)0xa4600010u, *const si = (void *)0xa4800018u;
static volatile uint32_t *const sp = (void *)0xa4040000u, *const pc = (void *)0xa4080000u;
static volatile uint32_t *const dmem = (void *)0xa4000000u;
#define local_words (dmem + RSP_STARTUP_DATA / 4)

struct stamp { uint32_t lo, hi; };
struct sample { struct stamp count; uint32_t value; };
struct event { uint32_t deadline; volatile uint32_t *address; uint32_t value; };
struct trial {
    uint32_t sequence, failed, visit, kind, horizontal, mode, observer;
    int32_t end_phase, tap_phase;
    struct sample previous, edge, release, first_end, tap, after_beam, append, dp;
    uint32_t sp_pre[4], sp_terminal[5], mi_before_append, mi_before_sp_ack, mi_after_sp_ack;
    uint32_t current_before_append, terminal_current, terminal_status, mi_after_dp_ack;
    uint32_t source_errors, payload_errors, guard_errors;
};
struct report_header {
    uint32_t magic, version, ready, failed, complete, rows, source, start, prefix_end, final_end,
             origin, vi_control, v_start, half_line, launch, followup;
};
struct report {
    struct report_header header;
    struct trial row[ROWS];
};

#define packet (*(struct report *)ACCU_SCRATCH(mapped_sp_packet))
_Static_assert(sizeof(struct event) == 12 && sizeof(struct sample) == 12, "Timed assembly ABI");
_Static_assert(sizeof(struct trial) == 208 && sizeof packet <= ACCU_mapped_sp_packet_BYTES,
               "Mapped SP phase packet layout");
_Static_assert((RDP_MAPPED_SOURCE & 7) == 0 &&
               (RDP_MAPPED_SOURCE & 0x7ff) + RDP_MAPPED_READ_BYTES <= 2048,
               "320-byte SP read fits an aligned in-page range");

static bool inflight;
static uint32_t final_end;

extern void accu_mapped_sp_schedule(const struct event events[EVENTS], struct sample result[EVENTS + 1]);

static uint32_t tag(unsigned word)
{
    return 0x716d9bc3u ^ (word * 0x10001u);
}

static bool wait_sp(bool halt)
{
    const uint32_t start = TICKS_READ();
    do {
        const uint32_t status = *sp_status;
        if (!(status & SP_PENDING) && (!halt || (status & SP_STATUS_HALTED)))
            return true;
    } while (TICKS_READ() - start < TICKS_FROM_MS(20));
    return false;
}

static void restore(void)
{
    if (inflight) {
        dpc[DPC_END] = final_end;
        dma_barrier();
        (void)accu_rdp_wait_dp();
        inflight = false;
    }
    accu_rdp_restore();
    accu_overlap_sp_restore();
    accu_probe_restore_video();
}

static bool video_mode(uint32_t origin, unsigned horizontal)
{
    const uint32_t mode[] = {
        VI_CONTROL, origin, 320, 1023, 0, 0x03e52239, 0x20d, 0xc15, 0x0c150c15,
        horizontal, VI_V, 0x000e0204, 0x200, 0x400,
    };
    accu_vi_stop_scanout();
    for (unsigned i = 1; i < sizeof mode / sizeof *mode; ++i)
        if (i != 4)
            vi[i] = mode[i];
    return accu_vi_start_scanout(mode[0], mode[9], mode[10]);
}

static struct sample sample(volatile const uint32_t *address)
{
    struct sample s;
    s.count.lo = TICKS_READ();
    s.value = *address;
    s.count.hi = TICKS_READ();
    return s;
}

static bool beam_edge(struct trial *r)
{
    const uint32_t start = TICKS_READ();
    do {
        const struct sample beam = sample(vi + 4);
        if ((beam.value & 0x3feu) == HALF_LINE - 2)
            r->previous = beam;
        else if ((beam.value & 0x3feu) == HALF_LINE &&
                 (r->previous.value & 0x3feu) == HALF_LINE - 2) {
            r->edge = beam;
            return true;
        }
    } while (TICKS_READ() - start < TICKS_FROM_MS(40));
    return false;
}

static bool stage(struct trial *r, uint32_t source, unsigned rounds)
{
    for (unsigned i = 0; i < WORDS; ++i)
        local_words[i] = ~tag(i);
    local_words[-1] = BEFORE_GUARD;
    local_words[WORDS] = AFTER_GUARD;

    /* Distinguish the original readback from the tested DMA's terminal
     * cursor even when the previous visit ran the same 320-byte descriptor. */
    sp[0] = PRIME_OFFSET;
    sp[1] = source + PRIME_OFFSET;
    sp[2] = 7;
    dma_barrier();
    if (!wait_sp(true))
        return false;
    dmem[RSP_STARTUP_INPUT / 4] = source;
    dmem[RSP_STARTUP_INPUT / 4 + 1] = RDP_MAPPED_READ_BYTES - 1;
    dmem[RSP_STARTUP_SUM / 4] = rounds;
    *pc = RSP_STARTUP_IMEM;
    *sp_status = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_INTR | SP_WSTATUS_CLEAR_BROKE |
                 SP_WSTATUS_CLEAR_SSTEP | SP_WSTATUS_SET_INTR_BREAK;
    dma_barrier();
    r->sp_pre[0] = sp[0];
    r->sp_pre[1] = sp[1];
    r->sp_pre[2] = sp[2];
    r->sp_pre[3] = *sp_status;
    return (r->sp_pre[3] & SP_LOW) == SP_STATUS_HALTED &&
           r->sp_pre[1] == source + PRIME_OFFSET + 8 && r->sp_pre[2] == 0xff8 &&
           !(*mi_interrupt & (MI_SP | MI_DP));
}

static volatile uint32_t *observer_address(enum observer which)
{
    switch (which) {
    case CURRENT: return dpc + DPC_CURRENT;
    case DRAM: return sp + 1;
    case LEN: return sp + 2;
    case STATUS: return sp_status;
    case TAG128: return local_words + 128 / 4 - 1;
    case TAG256: return local_words + 256 / 4 - 1;
    case TAG320: return local_words + 320 / 4 - 1;
    case ROUNDS: return dmem + RSP_STARTUP_SUM / 4;
    default: __builtin_unreachable();
    }
}

static void events(struct trial *r, uint32_t launch, uint32_t prefix_end)
{
    struct event plan[EVENTS] = {
        {launch, sp_status, r->mode == PARKED ? SP_WSTATUS_SET_HALT : SP_WSTATUS_CLEAR_HALT},
        {launch + r->end_phase, dpc + DPC_END, prefix_end},
        {launch + r->tap_phase, observer_address(r->observer), 0},
    };
    unsigned order[EVENTS] = {EVENT_RELEASE, EVENT_END, EVENT_TAP};
    for (unsigned i = 1; i < EVENTS; ++i) {
        for (unsigned j = i; j && (int32_t)(plan[order[j]].deadline - plan[order[j - 1]].deadline) < 0; --j) {
            const unsigned swap = order[j];
            order[j] = order[j - 1];
            order[j - 1] = swap;
        }
    }

    const struct event ordered[EVENTS] = {plan[order[0]], plan[order[1]], plan[order[2]]};
    struct sample observed[EVENTS + 1], selected[EVENTS];
    accu_mapped_sp_schedule(ordered, observed);
    for (unsigned i = 0; i < EVENTS; ++i)
        selected[order[i]] = observed[i];
    r->release = selected[EVENT_RELEASE];
    r->first_end = selected[EVENT_END];
    r->tap = selected[EVENT_TAP];
    r->after_beam = observed[EVENTS];
}

static bool finish_dp(struct trial *r, uint32_t end)
{
    r->mi_before_append = *mi_interrupt;
    r->current_before_append = dpc[DPC_CURRENT];
    r->append.count.lo = TICKS_READ();
    dpc[DPC_END] = end;
    dma_barrier();
    r->append.count.hi = TICKS_READ();
    r->append.value = end;
    r->dp.count.lo = r->append.count.lo;
    do {
        const struct sample mi = sample(mi_interrupt);

        if (mi.value & MI_DP) {
            r->dp.count.hi = mi.count.hi;
            r->dp.value = mi.value;
            r->terminal_current = dpc[DPC_CURRENT];
            r->terminal_status = dpc[DPC_STATUS];
            *mi_mode = CLEAR_DP;
            dma_barrier();
            r->mi_after_dp_ack = *mi_interrupt;
            inflight = false;
            return r->terminal_current == end && !(r->terminal_status & (DPC_BUSY | 2u)) &&
                   !(r->mi_before_append & MI_DP) && !(r->mi_after_dp_ack & MI_DP);
        }
        r->dp.count.lo = mi.count.lo;
    } while (TICKS_READ() - r->append.count.lo < TICKS_FROM_MS(10));
    return false;
}

static inline __attribute__((always_inline)) void snapshot_sp(struct trial *r)
{
    r->sp_terminal[0] = sp[0];
    r->sp_terminal[1] = sp[1];
    r->sp_terminal[2] = sp[2];
    r->sp_terminal[3] = *sp_status;
    r->sp_terminal[4] = dmem[RSP_STARTUP_SUM / 4];
    r->mi_before_sp_ack = *mi_interrupt;
    *sp_status = SP_WSTATUS_CLEAR_INTR | SP_WSTATUS_CLEAR_BROKE;
    dma_barrier();
    r->mi_after_sp_ack = *mi_interrupt;
}

static bool finish_sp(struct trial *r, uint32_t source, unsigned rounds)
{
    if (!wait_sp(true))
        return false;
    snapshot_sp(r);
    const bool ran = r->mode != PARKED;
    return !(r->mi_after_sp_ack & MI_SP) && !!(r->mi_before_sp_ack & MI_SP) == ran &&
           r->sp_terminal[4] == (ran ? 0 : rounds) &&
           (r->sp_terminal[3] & SP_LOW) == (ran ? SP_INTERRUPTED : SP_STATUS_HALTED) &&
           r->sp_terminal[0] == (ran ? RSP_STARTUP_DATA + RDP_MAPPED_READ_BYTES : r->sp_pre[0]) &&
           r->sp_terminal[1] == (ran ? source + RDP_MAPPED_READ_BYTES : r->sp_pre[1]) &&
           r->sp_terminal[2] == 0xff8;
}

static inline __attribute__((always_inline)) unsigned check_payload(struct trial *r, volatile const uint32_t *commands,
                              volatile const uint32_t *ram, bool dma)
{
    unsigned failed = 0;
    for (unsigned i = 0; i < WORDS; ++i) {
        r->source_errors += ram[i] != tag(i);
        r->payload_errors += local_words[i] != (dma ? tag(i) : ~tag(i));
    }
    r->guard_errors = (ram[-1] != BEFORE_GUARD) + (ram[WORDS] != AFTER_GUARD) +
                      (local_words[-1] != BEFORE_GUARD) + (local_words[WORDS] != AFTER_GUARD);

    if (r->source_errors || r->guard_errors)
        failed |= BAD_SOURCE;
    if (r->payload_errors)
        failed |= BAD_PAYLOAD;
    for (unsigned i = 0; i < END_BYTES / 4 + 2; ++i)
        if (commands[i] != (i == 0 ? 0xe7000000u : i == END_BYTES / 4 ? 0xe9000000u : 0))
            failed |= BAD_COMMANDS;
    return failed;
}

static unsigned measure(struct trial *r, const struct report_header *p,
                        volatile const uint32_t *commands, volatile const uint32_t *ram)
{
    const unsigned rounds = r->mode == REPEATED ? REPEATS : 1;
    if (!stage(r, p->source, rounds) || ai[1] || (ai[3] & 0xc0000000u) ||
            ((*pi | *si) & 3) || (*mi_interrupt & (MI_SP | MI_DP)) ||
            (dpc[DPC_STATUS] & DPC_BUSY))
        return BAD_SETUP;
    dpc[DPC_START] = p->start;
    dma_barrier();
    inflight = true;

    if (!beam_edge(r))
        return BAD_BEAM;
    const uint32_t launch = r->edge.count.hi + LAUNCH;
    events(r, launch, p->prefix_end);
    while ((int32_t)(TICKS_READ() - (launch + FOLLOWUP)) < 0) {}

    unsigned failed = 0;
    if (!finish_dp(r, p->final_end))
        failed |= BAD_DP;
    if (!finish_sp(r, p->source, rounds))
        failed |= BAD_SP;
    if ((r->after_beam.value & 0x3feu) != HALF_LINE || vi[9] != r->horizontal)
        failed |= BAD_BEAM;
    if ((int32_t)(r->release.count.lo - launch) < 0 ||
            (int32_t)(r->first_end.count.lo - (launch + r->end_phase)) < 0 ||
            (int32_t)(r->tap.count.lo - (launch + r->tap_phase)) < 0 ||
            r->append.count.lo - r->edge.count.lo >= 4096)
        failed |= BAD_CLOCK;

    if (r->current_before_append < p->start || r->current_before_append > p->prefix_end ||
            (r->current_before_append & 7))
        failed |= BAD_PREFIX;
    if (r->observer == CURRENT &&
            (r->tap.value < p->start || r->tap.value > p->prefix_end || (r->tap.value & 7)))
        failed |= BAD_PREFIX;
    if (r->observer >= TAG128 && r->observer <= TAG320) {
        const unsigned index = (r->observer == TAG128 ? 128 : r->observer == TAG256 ? 256 : 320) / 4 - 1;
        if (r->tap.value != ~tag(index) && (r->mode == PARKED || r->tap.value != tag(index)))
            failed |= BAD_PAYLOAD;
    }

    if (r->observer == ROUNDS && r->tap.value > rounds)
        failed |= BAD_PAYLOAD;
    return failed | check_payload(r, commands, ram, r->mode != PARKED);
}

static void select_arm(struct trial *r, unsigned step)
{
    if (step < FETCH_ARMS) {
        r->kind = FETCH;
        r->observer = step % FETCH_OBSERVERS;
        step /= FETCH_OBSERVERS;
        const unsigned cut = step % CUTS;
        step /= CUTS;
        r->end_phase = end_phases[step % PHASES];
        r->tap_phase = r->end_phase + fetch_cuts[cut];
        r->mode = step / PHASES;
    } else if (step < FETCH_ARMS + MILESTONE_ARMS) {
        step -= FETCH_ARMS;
        r->kind = MILESTONE;
        r->mode = SINGLE;
        r->observer = step % ROUNDS;
        r->end_phase = -96;
        r->tap_phase = milestone_cuts[step / ROUNDS];
    } else if (step < INTERMEDIATE_FIRST) {
        step -= FETCH_ARMS + MILESTONE_ARMS;
        r->kind = REPEAT_PROGRESS;
        r->mode = REPEATED;
        r->end_phase = REPEAT_END_PHASE;
        r->tap_phase = REPEAT_END_PHASE;
        r->observer = step;
        /* At the later cut FETCH already samples CURRENT, DRAM and LEN. */
        if (step >= OBSERVERS) {
            r->tap_phase += REPEAT_FETCH_AGE;
            r->observer = step - OBSERVERS + FETCH_OBSERVERS;
        }
    } else {
        step -= INTERMEDIATE_FIRST;
        r->kind = REPEAT_INTERMEDIATE;
        r->end_phase = REPEAT_END_PHASE;
        r->mode = REPEATED;
        /* FETCH already supplies CURRENT, DRAM_ADDR and RD_LEN at +128
         * and +256. Add single-read STATUS and loop counter visits. */
        if (step < EARLY_INTERMEDIATE_ARMS) {
            r->tap_phase = REPEAT_END_PHASE + fetch_cuts[step / 2];
            r->observer = step & 1 ? ROUNDS : STATUS;
        } else {
            step -= EARLY_INTERMEDIATE_ARMS;
            r->tap_phase = REPEAT_END_PHASE + MID_FETCH_AGE;
            if (step == 0) {
                r->mode = PARKED;
                r->observer = CURRENT;
            } else {
                --step;
                r->observer = step <= STATUS ? step : ROUNDS;
            }
        }
    }
}

static bool intersect(struct stamp a, struct stamp a_base, struct stamp b, struct stamp b_base)
{
    return (int32_t)(a.lo - a_base.hi) <= (int32_t)(b.hi - b_base.lo) &&
           (int32_t)(b.lo - b_base.hi) <= (int32_t)(a.hi - a_base.lo);
}

static bool matched(const struct trial *a, const struct trial *b)
{
    const struct stamp a_edge = {a->previous.count.lo, a->edge.count.hi};
    const struct stamp b_edge = {b->previous.count.lo, b->edge.count.hi};
    return intersect(a->first_end.count, a_edge, b->first_end.count, b_edge) &&
           intersect(a->first_end.count, a->release.count, b->first_end.count, b->release.count) &&
           intersect(a->tap.count, a_edge, b->tap.count, b_edge) &&
           intersect(a->tap.count, a->first_end.count, b->tap.count, b->first_end.count);
}

static const struct trial *arm_at(const struct trial *group, unsigned visit, unsigned index)
{
    return &group[visit ? ARMS - 1 - index : index];
}

static const struct trial *fetch_row(const struct trial *group, unsigned visit,
                                     unsigned mode, unsigned phase, unsigned cut)
{
    const unsigned index = (((mode * PHASES + phase) * CUTS + cut) * FETCH_OBSERVERS) + CURRENT;
    return arm_at(group, visit, index);
}

__attribute__((noinline)) static unsigned score_phase(const struct trial *group, unsigned visit,
                                                      const struct report_header *p)
{
    const struct trial *const early_park = fetch_row(group, visit, PARKED, 1, 1);
    const struct trial *const early_single = fetch_row(group, visit, SINGLE, 1, 1);
    const struct trial *const late_park = fetch_row(group, visit, PARKED, 3, 2);
    const struct trial *const late_single = fetch_row(group, visit, SINGLE, 3, 2);
    const struct trial *const late_repeat = fetch_row(group, visit, REPEATED, 3, 2);
    const int32_t early = (int32_t)(early_single->tap.value - early_park->tap.value);

    const int32_t sustained = (int32_t)(late_repeat->tap.value - late_park->tap.value);

    /* Two cold pilots put the -96/+256 single-read pair at -160..-136
     * bytes and the +192/+512 repeated pair at -984..-904. Keep the
     * observed lag and catch-up distinct, with room for launch variance. */
    unsigned failed = 0;
    if (!matched(early_single, early_park) || !matched(late_repeat, late_park))
        failed |= BAD_CLOCK;
    else if (early > -96 || sustained > -800 || late_single->tap.value != p->prefix_end ||
            late_park->tap.value != p->prefix_end)
        failed |= BAD_FETCH_PHASE;

    bool live_cursor = false, live_length = false, live_busy = false;
    for (unsigned i = 0; i < ARMS; ++i) {
        const struct trial *const r = &group[i];
        if (r->kind != MILESTONE || r->tap_phase < 16 || r->tap_phase > 52)
            continue;
        if (r->observer == DRAM)
            live_cursor |= r->tap.value > p->source && r->tap.value < p->source + RDP_MAPPED_READ_BYTES;
        if (r->observer == LEN)
            live_length |= r->tap.value != r->sp_pre[2];

        if (r->observer == STATUS)
            live_busy |= (r->tap.value & SP_STATUS_DMA_BUSY) != 0;
    }
    if (!live_cursor || !live_length || !live_busy)
        failed |= BAD_SP_PHASE;
    return failed;
}

/* The counter and CURRENT come from separately timed visits. Score
 * each counter at its matched cut, and score fetch at +384 against a
 * parked visit with the same END schedule. */
__attribute__((noinline, section(".text.accu64.after_timing.mapped_sp")))
static unsigned score_repeated(const struct report *p)
{
    static const unsigned min_rounds[MODES][3] = {{5, 7, 9}, {4, 6, 8}};
    static const unsigned max_rounds[CUTS] = {5, 7, 9};
    unsigned failed = 0;
    for (unsigned base = 0; base < p->header.rows; base += ARMS) {
        const struct trial *const group = &p->row[base];
        const unsigned visit = group->visit;

        const bool visible = group->horizontal != 0;
        const unsigned parked_index = INTERMEDIATE_FIRST + EARLY_INTERMEDIATE_ARMS;
        const struct trial *const parked = arm_at(group, visit, parked_index);
        const struct trial *const active = arm_at(group, visit, parked_index + 1);
        const int32_t lag = (int32_t)(active->tap.value - parked->tap.value);
        if (!matched(active, parked))
            failed |= BAD_CLOCK;
        /* Cold captures put the +384 lag at -1040 blank and -936..-880
         * visible. Allow one fetch step at the smaller visible margin. */
        else if (lag > -800)
            failed |= BAD_REPEAT_FETCH;

        for (unsigned cut = 0; cut < 3; ++cut) {
            const struct trial *const current = cut < 2 ? fetch_row(group, visit, REPEATED, 3, cut) : active;
            const unsigned index = cut < 2 ? INTERMEDIATE_FIRST + 2 * cut + 1 : ARMS - 1;
            const struct trial *const counter = arm_at(group, visit, index);
            const unsigned completed = REPEATS - counter->tap.value;
            if (!matched(counter, current))
                failed |= BAD_CLOCK;
            /* The one DMEM load can span a counter update. Direct boots
             * saw both adjacent counts at each visible cut, including
             * +256 on the unchanged main ROM. */
            else if (completed < min_rounds[visible][cut] || completed > max_rounds[cut])
                failed |= BAD_REPEAT_ROUNDS;
        }
    }
    return failed;
}

static inline __attribute__((always_inline)) void prepare_prefix(struct report_header *p, const uint32_t **list_out, const uint32_t **source_out)
{
    uint8_t *const arena = ACCU_SCRATCH(opaque_workspace);
    uint32_t *const list = (void *)(arena + RDP_MAPPED_COMMANDS);
    uint32_t *const source = (void *)(arena + RDP_MAPPED_SOURCE);
    accu_probe_clear_buffers(list, END_BYTES + 8);
    accu_probe_clear_buffers(source - 4, PRIME_OFFSET + 24);
    volatile uint32_t *const commands = UncachedAddr(list), *const ram = UncachedAddr(source);
    commands[0] = 0xe7000000;
    commands[END_BYTES / 4] = 0xe9000000;

    for (unsigned i = 0; i < WORDS; ++i)
        ram[i] = tag(i);
    ram[-1] = BEFORE_GUARD;
    ram[WORDS] = AFTER_GUARD;
    ram[PRIME_OFFSET / 4] = BEFORE_GUARD;
    ram[PRIME_OFFSET / 4 + 1] = AFTER_GUARD;
    dma_barrier();

    struct dmem_bw_video video;
    accu_dmem_bw_video(&video, true, false);
    p->source = PhysicalAddr(source);
    p->start = PhysicalAddr(list);
    p->prefix_end = p->start + END_BYTES;
    p->final_end = final_end = p->prefix_end + 8;
    p->origin = video.scanout;
    p->vi_control = VI_CONTROL;
    p->v_start = VI_V;
    p->half_line = HALF_LINE;
    p->launch = LAUNCH;
    p->followup = FOLLOWUP;
    *list_out = list;
    *source_out = source;
}

__attribute__((noinline)) static void test(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_rdp_claim(result) || !accu_overlap_sp_claim(result))
        return;
    accu_probe_save_video();
    accu_on_cleanup(restore);

    if (!accu_rsp_dma_work_prepare(accu_short_row_begin, accu_short_row_end - accu_short_row_begin)) {
        accu_exact(result, BAD_SETUP, 0);
        return;
    }
    C0_WRITE_STATUS(C0_STATUS() & ~1u);

    struct report *const report = &packet;
    struct report_header *const p = &report->header;
    accu_probe_clear_buffers(report, sizeof *report);
    const uint32_t *list, *source;
    prepare_prefix(p, &list, &source);
    volatile const uint32_t *const commands = UncachedAddr(list), *const ram = UncachedAddr(source);
    p->magic = MAGIC;
    p->version = 4;
    dpc[DPC_START] = p->prefix_end;
    dpc[DPC_END] = final_end;
    dma_barrier();
    inflight = true;

    if (!accu_rdp_wait_dp()) {
        p->failed = BAD_DP;
        goto done;
    }
    *mi_mode = CLEAR_DP;
    dma_barrier();
    inflight = false;

    for (unsigned visit = 0; visit < VISITS; ++visit) {
        for (unsigned display_step = 0; display_step < MODES; ++display_step) {
            const unsigned visible = visit ? MODES - 1 - display_step : display_step;
            const unsigned horizontal = visible ? VISIBLE_H : 0;
            if (!video_mode(p->origin, horizontal)) {
                p->failed |= BAD_BEAM;
                goto done;
            }
            const unsigned base = p->rows;
            for (unsigned i = 0; i < ARMS; ++i) {
                struct trial *const r = &report->row[p->rows++];
                r->sequence = p->rows;
                r->visit = visit;
                r->horizontal = horizontal;
                select_arm(r, visit ? ARMS - 1 - i : i);
                r->failed = measure(r, p, commands, ram);
                p->failed |= r->failed;
                p->complete += !r->failed;
                if (r->failed & (BAD_SETUP | BAD_DP | BAD_SP | BAD_BEAM))
                    goto done;
            }
            if (p->complete == p->rows)
                p->failed |= score_phase(&report->row[base], visit, p);
        }
    }

done:
    if (p->complete == ROWS)
        p->failed |= score_repeated(report);
    p->ready = 1;
    data_cache_hit_writeback(report, sizeof *report);
    accu_probe_capture(ACCU_RDP_MAPPED_SP_PHASE, report, sizeof *report);
    accu_exact(result, p->failed, 0);
}

/* Keep the companion outside the qualified scheduler's I-cache layout. */
#define PARCEL_CODE __attribute__((section(".text.accu64.after_timing.mapped_sp_parcels")))
enum parcel_arm {
    LOCAL_READ, LOCAL_SHAM, NO_DMA, LATE_STATUS, REGISTER_TAP,
    ISSUE_BEFORE, ISSUE_AFTER, DRY_BEFORE, DRY_AFTER,
    DRAIN_TAP, DRY_TAP, TAG_SHAM_STATUS,
};
enum {
    PARCEL_MAGIC = 0x4d535035, PARCELS = 3, PARCEL_PHASE = -96, MARKER_LIMIT = 192,
    CAUSE_IP2 = 0x400, PROGRAM_WORDS = 32, BAD_MARKER = 0x2000, BAD_PARCEL_ORDER = 0x4000,
    BAD_ISSUE = 0x8000, PARCEL_SIGNALS = SP_STATUS_SIG0 | SP_STATUS_SIG1,
};
static const unsigned parcel_delays[] = {
    0, 4, 8, 12, 16, 22, 25, 28, 34, 37, 40, 43, 46, 70,
};
static const unsigned late_control_delays[] = {0, 16, 70};
static const unsigned register_cuts[] = {16, 24, 32, 40, 44, 48, 52, 60, 72, 96};
static const unsigned retirement_cuts[] = {16, 52, 56, 60, 64, 68, 72, 76, 80, 88, 96, 112};
static const unsigned late_cursor_cuts[] = {16, 52, 64, 72, 96};
static const unsigned tagged_status_cuts[] = {64, 68, 72, 76, 80, 88, 96};
static const unsigned original_status_cuts[] = {16, 72, 96};
enum {
    PARCEL_DELAYS = sizeof parcel_delays / sizeof *parcel_delays,
    REGISTER_CUTS = sizeof register_cuts / sizeof *register_cuts,
    PARCEL_STRIDE = 2 * PARCEL_DELAYS + 1 + sizeof late_control_delays / sizeof *late_control_delays,
    PARCEL_ARMS = PARCELS * PARCEL_STRIDE + 3 * REGISTER_CUTS,
    LATE_DELAY_FIRST = 49, LATE_DELAY_LAST = 67, DRAINED_DELAY = 70, TAGGED_STATUS_DELAY = 58,
    DENSE_DELAYS = LATE_DELAY_LAST - LATE_DELAY_FIRST + 3,
    DENSE_STRIDE = 2 * DENSE_DELAYS + 1,
    BEFORE_AFTER_ARMS = 4,
    RETIREMENT_ARMS = 2 * sizeof retirement_cuts / sizeof *retirement_cuts,
    CURSOR_ARMS = 4 * sizeof late_cursor_cuts / sizeof *late_cursor_cuts,
    TAGGED_ARMS = 2 * sizeof tagged_status_cuts / sizeof *tagged_status_cuts,
    ORIGINAL_ARMS = sizeof original_status_cuts / sizeof *original_status_cuts,
    LATE_ARMS = BEFORE_AFTER_ARMS + PARCELS * DENSE_STRIDE + RETIREMENT_ARMS +
                CURSOR_ARMS + TAGGED_ARMS + ORIGINAL_ARMS,
};

struct parcel_trial {
    struct trial base;
    uint32_t offset, delay, result, mi_mask, entry_cause;
};
struct parcel_report {
    struct report_header header;
    struct parcel_trial row[];
};
_Static_assert(offsetof(struct report, row) == 64 &&
               sizeof(struct parcel_trial) == 228 &&
               sizeof(struct parcel_report) + VISITS * MODES * LATE_ARMS * sizeof(struct parcel_trial) <=
                   ACCU_mapped_sp_packet_BYTES, "Parcel packet layout");

extern const uint32_t accu_mapped_sp_local_slot[], accu_mapped_sp_local_end[];
extern void accu_mapped_sp_marker(const struct event events[EVENTS], struct sample result[EVENTS + 1]);
static volatile uint32_t *const mi_mask = (void *)0xa430000cu;
static uint32_t parcel_saved_mask;

PARCEL_CODE static void restore_parcel_mask(void)
{
    uint32_t commands = 0x555;
    for (unsigned i = 0; i < 6; ++i)
        if (parcel_saved_mask & (1u << i))
            commands ^= 3u << (2 * i);
    *mi_mask = commands;
    dma_barrier();
}

PARCEL_CODE static void select_parcel_arm(struct parcel_trial *p, unsigned index)
{
    struct trial *const r = &p->base;
    r->mode = SINGLE;
    r->end_phase = PARCEL_PHASE;
    if (index >= PARCELS * PARCEL_STRIDE) {
        index -= PARCELS * PARCEL_STRIDE;
        r->kind = REGISTER_TAP;
        r->observer = DRAM + index % 3;
        r->tap_phase = register_cuts[index / 3];
        return;
    }

    const unsigned step = index % PARCEL_STRIDE;
    p->offset = (index / PARCEL_STRIDE + 1) * 128;
    if (p->offset > RDP_MAPPED_READ_BYTES)
        p->offset = RDP_MAPPED_READ_BYTES;
    r->observer = STATUS;
    if (step < 2 * PARCEL_DELAYS) {
        r->kind = step % 2 ? LOCAL_SHAM : LOCAL_READ;
        p->delay = parcel_delays[step / 2];
    } else if (step == 2 * PARCEL_DELAYS) {
        r->kind = NO_DMA;
    } else {
        r->kind = LATE_STATUS;
        r->tap_phase = 144;
        p->delay = late_control_delays[step - 2 * PARCEL_DELAYS - 1];
    }
}

PARCEL_CODE static void restore_parcel_signals(void)
{
    *sp_status = (parcel_saved_mask & SP_STATUS_SIG0 ? SP_WSTATUS_SET_SIG0 : SP_WSTATUS_CLEAR_SIG0) |
                 (parcel_saved_mask & SP_STATUS_SIG1 ? SP_WSTATUS_SET_SIG1 : SP_WSTATUS_CLEAR_SIG1);
    dma_barrier();
}

/* The guard has one cleanup slot. Restore the devices/video and the
 * additional profile state through one callback, including on early exit. */
PARCEL_CODE static void restore_parcels(void)
{
    restore();
    restore_parcel_mask();
}

PARCEL_CODE static void restore_late_parcels(void)
{
    restore();
    restore_parcel_signals();
    restore_parcel_mask();
}

static bool parcel_dry(enum parcel_arm kind)
{
    return kind == NO_DMA || kind == DRY_TAP || kind == DRY_BEFORE || kind == DRY_AFTER;
}

static bool issue_marker(enum parcel_arm kind)
{
    return kind >= ISSUE_BEFORE && kind <= DRY_AFTER;
}

static bool local_marker(enum parcel_arm kind)
{
    return kind == LOCAL_READ || kind == LOCAL_SHAM || kind == NO_DMA;
}

static bool tag_result(enum parcel_arm kind)
{
    return local_marker(kind) || kind == LATE_STATUS || kind == TAG_SHAM_STATUS;
}

PARCEL_CODE static void select_late_arm(struct parcel_trial *p, unsigned index)
{
    struct trial *const r = &p->base;
    r->mode = SINGLE;
    r->end_phase = PARCEL_PHASE;
    r->observer = STATUS;
    if (index < BEFORE_AFTER_ARMS) {
        r->kind = ISSUE_BEFORE + index;
        return;
    }
    index -= BEFORE_AFTER_ARMS;

    if (index < PARCELS * DENSE_STRIDE) {
        const unsigned step = index % DENSE_STRIDE;
        const unsigned tail = index / DENSE_STRIDE;
        p->offset = tail == PARCELS - 1 ? RDP_MAPPED_READ_BYTES : (tail + 1) * 128;
        if (step == 2 * DENSE_DELAYS) {
            r->kind = NO_DMA;
        } else {
            r->kind = step & 1 ? LOCAL_SHAM : LOCAL_READ;
            const unsigned delay = step / 2;
            p->delay = !delay ? 0 : delay == DENSE_DELAYS - 1 ? DRAINED_DELAY :
                       LATE_DELAY_FIRST + delay - 1;
        }
        return;
    }
    index -= PARCELS * DENSE_STRIDE;

    if (index < RETIREMENT_ARMS) {
        r->kind = index & 1 ? DRY_TAP : DRAIN_TAP;
        r->tap_phase = retirement_cuts[index / 2];
        return;
    }
    index -= RETIREMENT_ARMS;
    if (index < CURSOR_ARMS) {
        r->kind = index & 1 ? DRY_TAP : DRAIN_TAP;
        r->observer = index & 2 ? LEN : DRAM;
        r->tap_phase = late_cursor_cuts[index / 4];
        return;
    }
    index -= CURSOR_ARMS;

    if (index < TAGGED_ARMS) {
        r->kind = index & 1 ? TAG_SHAM_STATUS : LATE_STATUS;
        r->tap_phase = tagged_status_cuts[index / 2];
        p->offset = RDP_MAPPED_READ_BYTES;
        p->delay = TAGGED_STATUS_DELAY;
        return;
    }
    r->kind = REGISTER_TAP;
    r->tap_phase = original_status_cuts[index - TAGGED_ARMS];
}

PARCEL_CODE static bool stage_parcel(const struct parcel_trial *p)
{
    volatile uint32_t *const imem = (void *)(0xa4001000u + RSP_STARTUP_IMEM);
    const unsigned offer = accu_short_row_offer - accu_short_row_begin;
    const bool original = p->base.kind == REGISTER_TAP;
    const unsigned prefix = original ? accu_short_row_end - accu_short_row_begin : offer + 1;
    for (unsigned i = 0; i < prefix; ++i)
        imem[i] = accu_short_row_begin[i];
    if (!original) {
        if (p->base.kind == NO_DMA)
            imem[offer] = 0;

        unsigned next = prefix;
        if (p->delay <= 12) {
            for (unsigned i = 0; i < p->delay; ++i)
                imem[next++] = 0;
        } else {
            /* One setup plus three instructions per iteration, including
             * the delay slot. This keeps long delays inside saved IMEM. */
            imem[next++] = 0x34070000u | ((p->delay - 1) / 3);
            imem[next++] = 0x24e7ffffu; /* addiu $7,$7,-1 */
            imem[next++] = 0x14e0fffeu; /* bne $7,$0,-2 */
            imem[next++] = 0;
        }
        const unsigned tail = accu_mapped_sp_local_end - accu_mapped_sp_local_slot;
        if (next + tail > PROGRAM_WORDS)
            return false;
        imem[next++] = p->base.kind == LOCAL_SHAM ? 0x00003025u :
            (*accu_mapped_sp_local_slot & 0xffff0000u) | (RSP_STARTUP_DATA + p->offset - 4);
        for (unsigned i = 1; i < tail; ++i)
            imem[next++] = accu_mapped_sp_local_slot[i];
        dmem[RSP_VISIBILITY_OUTPUT / 4] = BEFORE_GUARD;
        *sp_status = SP_WSTATUS_CLEAR_INTR_BREAK;
    }
    dma_barrier();
    return true;
}

PARCEL_CODE static bool stage_late_parcel(struct parcel_trial *p)
{
    volatile uint32_t *const imem = (void *)(0xa4001000u + RSP_STARTUP_IMEM);
    struct trial *const r = &p->base;
    *sp_status = SP_WSTATUS_CLEAR_SIG0 | SP_WSTATUS_CLEAR_SIG1;
    dma_barrier();
    r->sp_pre[3] = *sp_status;
    if (r->sp_pre[3] & PARCEL_SIGNALS)
        return false;

    if (r->kind == REGISTER_TAP)
        return stage_parcel(p);

    const unsigned offer = accu_short_row_offer - accu_short_row_begin;
    const unsigned original_words = accu_short_row_end - accu_short_row_begin;
    unsigned next = 0;
    for (; next < offer; ++next)
        imem[next] = accu_short_row_begin[next];

    /* The two signals flank the RD_LEN write at fixed PCs. Moving SET_INTR
     * between them changes only their immediate command word. Dry arms
     * retain the same signal instructions with the offer replaced by NOP. */
    const bool before = r->kind == ISSUE_BEFORE || r->kind == DRY_BEFORE;
    const bool after = r->kind == ISSUE_AFTER || r->kind == DRY_AFTER;
    imem[next++] = 0x34020000u | SP_WSTATUS_SET_SIG0 | (before ? SP_WSTATUS_SET_INTR : 0);
    imem[next++] = 0x34050000u | SP_WSTATUS_SET_SIG1 | (after ? SP_WSTATUS_SET_INTR : 0);
    imem[next++] = 0x40822000u; /* mtc0 $2,STATUS */
    imem[next++] = parcel_dry(r->kind) ? 0 : *accu_short_row_offer;
    imem[next++] = 0x40852000u; /* mtc0 $5,STATUS */

    if (tag_result(r->kind)) {
        /* The mandatory post-offer signal already occupies the first slot. */
        unsigned padding = p->delay ? p->delay - 1 : 0;
        if (padding > 12) {
            const unsigned rounds = (padding - 1) / 3;
            imem[next++] = 0x34070000u | rounds;
            imem[next++] = 0x24e7ffffu;
            imem[next++] = 0x14e0fffeu;
            imem[next++] = 0;
            padding -= 1 + 3 * rounds;
        }

        while (padding--)
            imem[next++] = 0;

        const unsigned tail = accu_mapped_sp_local_end - accu_mapped_sp_local_slot;
        if (next + tail > PROGRAM_WORDS)
            return false;
        imem[next++] = (r->kind == LOCAL_SHAM || r->kind == TAG_SHAM_STATUS) ? 0x00003025u :
            (*accu_mapped_sp_local_slot & 0xffff0000u) | (RSP_STARTUP_DATA + p->offset - 4);
        for (unsigned i = 1; i < tail; ++i)
            imem[next++] = accu_mapped_sp_local_slot[i];
        dmem[RSP_VISIBILITY_OUTPUT / 4] = BEFORE_GUARD;
        *sp_status = SP_WSTATUS_CLEAR_INTR_BREAK;
    } else {
        /* One ordinary drain and BREAK. The unused repeat branch in the
         * original tail is replaced by an equal-slot register-only NOP. */
        for (unsigned i = offer + 1; i < original_words; ++i)
            imem[next++] = i == offer + 5 ? 0 : accu_short_row_begin[i];
    }
    if (issue_marker(r->kind))
        *sp_status = SP_WSTATUS_CLEAR_INTR_BREAK;
    dma_barrier();
    return true;
}

PARCEL_CODE static void parcel_events(struct trial *r, uint32_t launch, uint32_t end)
{
    if (!local_marker(r->kind) && !issue_marker(r->kind)) {
        events(r, launch, end);
        return;
    }
    const struct event plan[EVENTS] = {
        {launch + PARCEL_PHASE, dpc + DPC_END, end},
        {launch, sp_status, SP_WSTATUS_CLEAR_HALT},
        {launch + MARKER_LIMIT, NULL, 0},
    };

    struct sample s[EVENTS + 1];
    accu_mapped_sp_marker(plan, s);
    r->first_end = s[0];
    r->release = s[1];
    r->tap = s[2];
    r->after_beam = s[3];
}

/* Dense intermediate taps remain raw measurements. The original
 * producer and the marked program each retain their own endpoint gates. */
static unsigned late_status_errors(const struct trial *r)
{
    if (r->observer != STATUS || local_marker(r->kind) || issue_marker(r->kind))
        return 0;
    const uint32_t state = r->tap.value & SP_LOW;
    if (r->kind == DRY_TAP && (state & SP_PENDING))
        return BAD_SP_PHASE;
    if (r->tap_phase == 16 && (r->kind == REGISTER_TAP || r->kind == DRAIN_TAP))
        return state == SP_STATUS_DMA_BUSY ? 0 : BAD_SP_PHASE;

    if (r->tap_phase == 96)
        return state == SP_INTERRUPTED ? 0 : BAD_SP_PHASE;
    return 0;
}

PARCEL_CODE static unsigned measure_parcel(struct parcel_trial *p, const struct report_header *config,
                               volatile const uint32_t *commands, volatile const uint32_t *ram)
{
    struct trial *const r = &p->base;
    const bool late = config->version == 2;
    if (!stage(r, config->source, 1) || !(late ? stage_late_parcel(p) : stage_parcel(p)) ||
        ai[1] || (ai[3] & 0xc0000000u) || ((*pi | *si) & 3) ||
        (*mi_interrupt & (MI_SP | MI_DP)) || (dpc[DPC_STATUS] & DPC_BUSY))
        return BAD_SETUP;
    p->mi_mask = *mi_mask;
    p->entry_cause = C0_CAUSE();

    if (p->mi_mask != MI_SP || (p->entry_cause & CAUSE_IP2))
        return BAD_SETUP;
    dpc[DPC_START] = config->start;
    dma_barrier();
    inflight = true;
    if (!beam_edge(r))
        return BAD_BEAM;
    const uint32_t launch = r->edge.count.hi + LAUNCH;
    parcel_events(r, launch, config->prefix_end);

    while ((int32_t)(TICKS_READ() - (launch + FOLLOWUP)) < 0) {}

    unsigned failed = 0;
    if (!finish_dp(r, config->final_end))
        failed |= BAD_DP;
    const bool dma = !parcel_dry(r->kind);
    if (dma ? !finish_sp(r, config->source, 1) : !wait_sp(true)) {
        failed |= BAD_SP;
    } else if (!dma) {
        snapshot_sp(r);
        if (!(r->mi_before_sp_ack & MI_SP) || (r->mi_after_sp_ack & MI_SP) ||
            r->sp_terminal[4] || (r->sp_terminal[3] & SP_LOW) != SP_INTERRUPTED ||
            (late && memcmp(r->sp_pre, r->sp_terminal, 3 * sizeof(uint32_t))))
            failed |= BAD_SP;
    }

    if (late && r->kind != REGISTER_TAP && (r->sp_terminal[3] & PARCEL_SIGNALS) != PARCEL_SIGNALS)
        failed |= BAD_ISSUE;
    if (late && issue_marker(r->kind) && (r->sp_terminal[3] & SP_STATUS_INTERRUPT_ON_BREAK))
        failed |= BAD_ISSUE;
    if (late)
        failed |= late_status_errors(r);
    if (tag_result(r->kind))
        p->result = dmem[RSP_VISIBILITY_OUTPUT / 4];
    if ((r->after_beam.value & 0x3feu) != HALF_LINE || vi[9] != r->horizontal)
        failed |= BAD_BEAM;

    if (r->release.count.lo - launch > 24 ||
        r->first_end.count.lo - (launch + PARCEL_PHASE) > 24 ||
        r->append.count.lo - r->edge.count.lo >= 4096)
        failed |= BAD_CLOCK;
    if (local_marker(r->kind) || issue_marker(r->kind)) {
        if (!(r->tap.value & CAUSE_IP2) || r->tap.count.hi - r->release.count.lo > MARKER_LIMIT)
            failed |= BAD_MARKER;
    } else if (r->tap.count.lo - (launch + r->tap_phase) > 24) {
        failed |= BAD_CLOCK;
    }

    if (tag_result(r->kind)) {
        const uint32_t expected = tag(p->offset / 4 - 1);
        if ((r->kind == LOCAL_SHAM || r->kind == TAG_SHAM_STATUS) ? p->result != 0 :
            p->result != ~expected && (!dma || p->result != expected))
            failed |= BAD_PAYLOAD;
    }
    if (r->current_before_append < config->start || r->current_before_append > config->prefix_end ||
        (r->current_before_append & 7))
        failed |= BAD_PREFIX;
    return failed | check_payload(r, commands, ram, dma);
}

static bool received(const struct parcel_trial *row)
{
    return row->result == tag(row->offset / 4 - 1);
}

/* The opening and drained controls bracket all three tails. Require
 * partial publication at a common RSP delay and intersecting CPU
 * apertures, with the exact intermediate transition left to the packet. */
PARCEL_CODE static unsigned score_parcels(const struct parcel_trial *group, unsigned visit)
{
    const struct parcel_trial *tails[PARCELS];
    const int stride = visit ? -1 : 1;
    if (visit)
        group += PARCEL_ARMS - 1;
    for (unsigned i = 0; i < PARCELS; ++i) {
        tails[i] = group + stride * (int)(i * PARCEL_STRIDE);
        if (received(tails[i]) || !received(tails[i] + stride * (2 * (PARCEL_DELAYS - 1))))
            return BAD_PARCEL_ORDER;
    }

    for (int i = 1; i < PARCEL_DELAYS - 1; ++i) {
        const struct parcel_trial *first = tails[0] + stride * (2 * i);
        const struct parcel_trial *last = tails[PARCELS - 1] + stride * (2 * i);
        if (received(first) && !received(last) && matched(&first->base, &last->base))
            return 0;
    }
    return BAD_PARCEL_ORDER;
}

static const struct parcel_trial *late_arm(const struct parcel_trial *group, unsigned visit, unsigned i)
{
    return &group[visit ? LATE_ARMS - 1 - i : i];
}

PARCEL_CODE static unsigned score_late_parcels(const struct parcel_trial *group, unsigned visit)
{
    unsigned failed = 0;
    for (unsigned i = 0; i < BEFORE_AFTER_ARMS; i += 2) {
        const struct trial *const before = &late_arm(group, visit, i)->base;
        const struct trial *const after = &late_arm(group, visit, i + 1)->base;
        const struct stamp before_edge = {before->previous.count.lo, before->edge.count.hi};
        const struct stamp after_edge = {after->previous.count.lo, after->edge.count.hi};
        if (!intersect(before->release.count, before_edge, after->release.count, after_edge) ||
            !intersect(before->first_end.count, before->release.count,
                       after->first_end.count, after->release.count) ||
            (int32_t)(before->tap.count.lo - before->release.count.hi) >
                (int32_t)(after->tap.count.hi - after->release.count.lo))
            failed |= BAD_ISSUE;
    }

    for (unsigned tail = 0; tail < PARCELS; ++tail) {
        const unsigned base = BEFORE_AFTER_ARMS + tail * DENSE_STRIDE;
        if (received(late_arm(group, visit, base)) ||
            !received(late_arm(group, visit, base + 2 * (DENSE_DELAYS - 1))))
            failed |= BAD_PARCEL_ORDER;
    }
    return failed;
}

PARCEL_CODE static void test_parcels(struct accu_result *result, bool late)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_rdp_claim(result) || !accu_overlap_sp_claim(result))
        return;
    accu_probe_save_video();
    parcel_saved_mask = *mi_mask | (late ? *sp_status & PARCEL_SIGNALS : 0);
    accu_on_cleanup(late ? restore_late_parcels : restore_parcels);

    const uint32_t saved_code[PROGRAM_WORDS] = {0};
    if (!accu_rsp_dma_work_prepare(saved_code, PROGRAM_WORDS)) {
        accu_exact(result, BAD_SETUP, 0);
        return;
    }
    C0_WRITE_STATUS((C0_STATUS() & ~0xff01u) | CAUSE_IP2);
    *mi_mask = 0x556; /* Only SP propagates to IP2. */
    dma_barrier();
    struct parcel_report *const p = (void *)ACCU_SCRATCH(mapped_sp_packet);
    struct report_header *const config = &p->header;
    const unsigned arms = late ? LATE_ARMS : PARCEL_ARMS;
    accu_probe_clear_buffers(p, sizeof *p + VISITS * MODES * arms * sizeof p->row[0]);
    config->magic = PARCEL_MAGIC;
    config->version = late ? 2 : 1;
    const uint32_t *list, *source;
    prepare_prefix(config, &list, &source);

    volatile const uint32_t *const commands = UncachedAddr(list), *const ram = UncachedAddr(source);
    dpc[DPC_START] = config->prefix_end;
    dpc[DPC_END] = final_end;
    dma_barrier();
    inflight = true;
    if (!accu_rdp_wait_dp()) {
        config->failed = BAD_DP;
        goto done;
    }
    *mi_mode = CLEAR_DP;
    dma_barrier();
    inflight = false;

    for (unsigned visit = 0; visit < VISITS; ++visit) {
        for (unsigned display_step = 0; display_step < MODES; ++display_step) {
            const unsigned visible = visit ? MODES - 1 - display_step : display_step;
            const unsigned horizontal = visible ? VISIBLE_H : 0;
            if (!video_mode(config->origin, horizontal)) {
                config->failed |= BAD_BEAM;
                goto done;
            }
            const unsigned base = config->rows;
            for (unsigned i = 0; i < arms; ++i) {
                struct parcel_trial *const row = &p->row[config->rows++];
                struct trial *const r = &row->base;
                r->sequence = config->rows;
                r->visit = visit;
                r->horizontal = horizontal;
                const unsigned index = visit ? arms - 1 - i : i;
                if (late)
                    select_late_arm(row, index);
                else
                    select_parcel_arm(row, index);
                r->failed = measure_parcel(row, config, commands, ram);
                config->failed |= r->failed;
                config->complete += !r->failed;
                if (r->failed & (BAD_SETUP | BAD_DP | BAD_SP | BAD_BEAM))
                    goto done;
            }
            if (late)
                config->failed |= score_late_parcels(&p->row[base], visit);
            else if (config->complete == config->rows)
                config->failed |= score_parcels(&p->row[base], visit);
        }
    }

done:
    config->ready = 1;
    const size_t bytes = offsetof(struct parcel_report, row) + config->rows * sizeof p->row[0];
    data_cache_hit_writeback(p, bytes);
    accu_probe_capture(ACCU_RDP_MAPPED_SP_PHASE, p, bytes);
    accu_exact(result, config->failed, 0);
}

/* The new observer uses fixed scratch and its own warmed assembly. The
 * qualified parcel programs and their launches are independently retained. */
#define RELEASE_CODE __attribute__((section(".text.accu64.after_timing.mapped_sp_release")))
enum release_observer { BEFORE_LEN, AFTER_LEN, LATE_SIGNAL, FIRST_BUSY, RELEASE_OBSERVERS };
enum release_traffic { RELEASE_DRY, RELEASE_DMA, RELEASE_TRAFFIC };
enum {
    RELEASE_MAGIC = 0x4d535236, RELEASE_PHASES = 32,
    RELEASE_ARMS = RELEASE_PHASES * RELEASE_TRAFFIC * RELEASE_OBSERVERS,
    RELEASE_ROWS = VISITS * RELEASE_ARMS,
    RELEASE_SIGNALS = PARCEL_SIGNALS | SP_STATUS_SIG2,
    RELEASE_WORK_OFFSET = ACCU_mapped_sp_packet_BYTES - 128,
};
struct release_plan {
    uint32_t end_due, end, release_due, phase, busy;
};
struct release_samples {
    struct stamp end;
    uint32_t open, next, close;
    struct sample previous, first;
    uint32_t polls;
    struct sample beam;
    uint32_t end_next;
};
struct release_work {
    struct release_plan plan;
    struct release_samples samples;
};
struct release_trial {
    struct trial base;
    uint32_t phase, release_next, polls, mi_mask, entry_cause;
    struct sample previous_poll;
    uint32_t end_next;
};
struct release_report {
    struct report_header header;
    struct release_trial row[RELEASE_ROWS];
};
_Static_assert(sizeof(struct release_plan) == 20 && sizeof(struct release_samples) == 64 &&
               offsetof(struct release_samples, first) == 32 &&
               offsetof(struct release_samples, beam) == 48 && offsetof(struct release_samples, end_next) == 60, "Release scheduler ABI");
_Static_assert(sizeof(struct release_trial) == 244 && sizeof(struct release_report) <= RELEASE_WORK_OFFSET &&
               sizeof(struct release_work) <= ACCU_mapped_sp_packet_BYTES - RELEASE_WORK_OFFSET,
               "Release profile packet and fixed work fit without overlap");

extern const uint32_t accu_mapped_release_rsp[], accu_mapped_release_rsp_end[];
extern const uint32_t accu_mapped_release_rsp_dma[], accu_mapped_release_rsp_dry[];
extern void accu_mapped_release_schedule(const struct release_plan *, struct release_samples *);

RELEASE_CODE static void restore_release_signals(void)
{
    *sp_status = (parcel_saved_mask & SP_STATUS_SIG0 ? SP_WSTATUS_SET_SIG0 : SP_WSTATUS_CLEAR_SIG0) |
                 (parcel_saved_mask & SP_STATUS_SIG1 ? SP_WSTATUS_SET_SIG1 : SP_WSTATUS_CLEAR_SIG1) |
                 (parcel_saved_mask & SP_STATUS_SIG2 ? SP_WSTATUS_SET_SIG2 : SP_WSTATUS_CLEAR_SIG2);
    dma_barrier();
}

RELEASE_CODE static void restore_release(void)
{
    restore();
    restore_release_signals();
    restore_parcel_mask();
}

RELEASE_CODE static unsigned measure_release(struct release_trial *row, const struct report_header *p,
                                               volatile const uint32_t *commands, volatile const uint32_t *ram)
{
    struct trial *const r = &row->base;
    const bool dma = r->mode == RELEASE_DMA;
    const bool busy = r->observer == FIRST_BUSY;
    if (!stage(r, p->source, 1) || ai[1] || (ai[3] & 0xc0000000u) ||
        ((*pi | *si) & 3) || (*mi_interrupt & (MI_SP | MI_DP)) ||
        (dpc[DPC_STATUS] & DPC_BUSY))
        return BAD_SETUP;

    *sp_status = SP_WSTATUS_CLEAR_INTR_BREAK | SP_WSTATUS_CLEAR_SIG0 | SP_WSTATUS_CLEAR_SIG1 |
                 SP_WSTATUS_CLEAR_SIG2;
    dmem[RSP_STARTUP_INPUT / 4 + 2] = SP_WSTATUS_SET_SIG0 |
        (r->observer == BEFORE_LEN ? SP_WSTATUS_SET_INTR : 0);
    dmem[RSP_STARTUP_INPUT / 4 + 3] = SP_WSTATUS_SET_SIG1 |
        (r->observer == AFTER_LEN ? SP_WSTATUS_SET_INTR : 0);
    dmem[RSP_STARTUP_INPUT / 4 + 4] = SP_WSTATUS_SET_SIG2 |
        (r->observer == LATE_SIGNAL ? SP_WSTATUS_SET_INTR : 0);
    const uint32_t *const slot = dma ? accu_mapped_release_rsp_dma : accu_mapped_release_rsp_dry;
    dmem[RSP_STARTUP_INPUT / 4 + 5] = RSP_STARTUP_IMEM + 4 * (slot - accu_mapped_release_rsp);
    dma_barrier();
    r->sp_pre[3] = *sp_status;
    row->mi_mask = *mi_mask;
    row->entry_cause = C0_CAUSE();

    if (row->mi_mask != MI_SP || (row->entry_cause & CAUSE_IP2) ||
        (r->sp_pre[3] & (SP_LOW | RELEASE_SIGNALS | SP_STATUS_INTERRUPT_ON_BREAK)) != SP_STATUS_HALTED)
        return BAD_SETUP;

    dpc[DPC_START] = p->start;
    dma_barrier();
    inflight = true;
    if (!beam_edge(r))
        return BAD_BEAM;
    const uint32_t launch = r->edge.count.hi + LAUNCH;
    struct release_work *const work = (void *)(ACCU_SCRATCH(mapped_sp_packet) + RELEASE_WORK_OFFSET);
    const uint32_t end_due = (launch + PARCEL_PHASE + 15) & ~15u;
    const uint32_t release_due = end_due - PARCEL_PHASE + row->phase / 2;
    work->plan = (struct release_plan){end_due, p->prefix_end, release_due, row->phase, busy};
    accu_mapped_release_schedule(&work->plan, &work->samples);

    const struct release_samples *const s = &work->samples;
    r->first_end = (struct sample){s->end, p->prefix_end};
    r->release = (struct sample){{s->open, s->close}, SP_WSTATUS_CLEAR_HALT};
    row->release_next = s->next;
    row->end_next = s->end_next;
    row->previous_poll = s->previous;
    r->tap = s->first;
    row->polls = s->polls;
    r->after_beam = s->beam;

    while ((int32_t)(TICKS_READ() - (launch + FOLLOWUP)) < 0) {}

    unsigned failed = 0;
    if (!finish_dp(r, p->final_end))
        failed |= BAD_DP;
    if (!wait_sp(true)) {
        failed |= BAD_SP;
    } else {
        snapshot_sp(r);
        if ((r->sp_terminal[3] & (RELEASE_SIGNALS | SP_LOW | SP_STATUS_INTERRUPT_ON_BREAK)) !=
                    (RELEASE_SIGNALS | SP_INTERRUPTED) ||
            r->sp_terminal[4] || !!(r->mi_before_sp_ack & MI_SP) != !busy ||
            (r->mi_after_sp_ack & MI_SP) ||
            r->sp_terminal[0] != (dma ? RSP_STARTUP_DATA + RDP_MAPPED_READ_BYTES : r->sp_pre[0]) ||
            r->sp_terminal[1] != (dma ? p->source + RDP_MAPPED_READ_BYTES : r->sp_pre[1]) ||
            r->sp_terminal[2] != 0xff8)
            failed |= BAD_SP;
    }

    if ((r->after_beam.value & 0x3feu) != HALF_LINE || vi[9] != r->horizontal)
        failed |= BAD_BEAM;
    const unsigned half = row->release_next - r->release.count.lo;
    const unsigned actual = (2 * r->release.count.lo + half) & (RELEASE_PHASES - 1);
    if (half > 1 || actual != row->phase ||
        r->release.count.lo != release_due || r->first_end.count.lo != end_due ||
        row->end_next != r->first_end.count.lo ||
        r->append.count.lo - r->edge.count.lo >= 4096 ||
        r->release.count.hi - r->release.count.lo > 64 ||
        r->tap.count.lo - r->release.count.lo > MARKER_LIMIT + 32 || !row->polls)
        failed |= BAD_CLOCK;

    const uint32_t mask = busy ? SP_STATUS_DMA_BUSY : CAUSE_IP2;
    if ((row->previous_poll.value & mask) || !!(r->tap.value & mask) != (!busy || dma))
        failed |= busy ? BAD_SP_PHASE : BAD_MARKER;
    if (busy && !dma && r->tap.count.hi - r->release.count.lo < MARKER_LIMIT)
        failed |= BAD_SP_PHASE;
    if (r->current_before_append < p->start || r->current_before_append > p->prefix_end ||
        (r->current_before_append & 7))
        failed |= BAD_PREFIX;
    return failed | check_payload(r, commands, ram, dma);
}

RELEASE_CODE static void test_release_phase(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_rdp_claim(result) || !accu_overlap_sp_claim(result))
        return;
    accu_probe_save_video();
    parcel_saved_mask = *mi_mask | (*sp_status & RELEASE_SIGNALS);
    accu_on_cleanup(restore_release);

    if (!accu_rsp_dma_work_prepare(accu_mapped_release_rsp, accu_mapped_release_rsp_end - accu_mapped_release_rsp)) {
        accu_exact(result, BAD_SETUP, 0);
        return;
    }
    C0_WRITE_STATUS((C0_STATUS() & ~0xff01u) | CAUSE_IP2);
    *mi_mask = 0x556; /* Only SP propagates to IP2. */
    dma_barrier();

    struct release_report *const report = (void *)ACCU_SCRATCH(mapped_sp_packet);
    struct report_header *const p = &report->header;
    accu_probe_clear_buffers(report, sizeof *report);
    const uint32_t *list, *source;
    prepare_prefix(p, &list, &source);
    volatile const uint32_t *const commands = UncachedAddr(list), *const ram = UncachedAddr(source);
    p->magic = RELEASE_MAGIC;
    p->version = 1;
    dpc[DPC_START] = p->prefix_end;
    dpc[DPC_END] = final_end;
    dma_barrier();
    inflight = true;

    if (!accu_rdp_wait_dp()) {
        p->failed = BAD_DP;
        goto done;
    }
    *mi_mode = CLEAR_DP;
    dma_barrier();
    inflight = false;

    if (!video_mode(p->origin, 0)) {
        p->failed = BAD_BEAM;
        goto done;
    }
    for (unsigned visit = 0; visit < VISITS; ++visit) {
        for (unsigned i = 0; i < RELEASE_ARMS; ++i) {
            const unsigned index = visit ? RELEASE_ARMS - 1 - i : i;
            struct release_trial *const row = &report->row[p->rows++];
            struct trial *const r = &row->base;
            r->sequence = p->rows;
            r->visit = visit;
            r->mode = index / RELEASE_OBSERVERS % RELEASE_TRAFFIC;
            r->observer = index % RELEASE_OBSERVERS;
            r->end_phase = PARCEL_PHASE;
            row->phase = index / (RELEASE_TRAFFIC * RELEASE_OBSERVERS);
            r->failed = measure_release(row, p, commands, ram);
            p->failed |= r->failed;
            p->complete += !r->failed;
            if (r->failed & (BAD_SETUP | BAD_BEAM | BAD_DP | BAD_SP))
                goto done;
        }
    }

done:
    p->ready = 1;
    const size_t bytes = offsetof(struct release_report, row) + p->rows * sizeof report->row[0];
    data_cache_hit_writeback(report, bytes);
    accu_probe_capture(ACCU_RDP_MAPPED_SP_PHASE, report, bytes);
    accu_exact(result, p->failed, 0);
}

#include "rdp_mapped_sp_location.inc"

bool accu_mapped_sp_parcels;

PARCEL_CODE static void run_profile(struct accu_result *result)
{
    const uint32_t profile = accu_test_argument();
    const bool late = profile == ACCU_MAPPED_SP_LATE_PARCELS;
    if (profile == ACCU_GRANT_INCUMBENT)
        accu_rdram_incumbent(result);
    else if (profile == ACCU_GRANT_ROW || profile == ACCU_GRANT_ROW_PENDING ||
             profile == ACCU_GRANT_ROW_LATE || profile == ACCU_GRANT_INC_BRIDGE)
        accu_rdram_post_grant_row(result, profile);
    else if ((profile >= ACCU_GRANT_CPU_SP && profile <= ACCU_GRANT_FIRST_LAUNCH) ||
        profile == ACCU_GRANT_COMMAND_WORD || profile == ACCU_GRANT_OWNER_TAIL || profile == ACCU_GRANT_LOCAL_PORT)
        accu_rdram_grant_order(result, profile);
    else if (profile == ACCU_MAPPED_SP_RELEASE_PHASE)
        test_release_phase(result);
    else if (profile == ACCU_MAPPED_SP_LOCATION)
        test_location(result);
    else if (late || accu_mapped_sp_parcels)
        test_parcels(result, late);
    else
        test(result);
}

__attribute__((noipa, section(".text.accu64.after_scopes.final.8.rdram_dpc_publication")))
static void profile_with_dpc_publication(struct accu_result *result)
{
    if (accu_test_argument() == ACCU_GRANT_DPC_PUBLICATION)
        accu_rdram_dpc_publication(result);
    else
        run_profile(result);
}

__attribute__((noipa, section(".text.accu64.after_scopes.final.9.rdram_dpc_crossover")))
static void profile_with_dpc_crossover(struct accu_result *result)
{
    if (accu_test_argument() == ACCU_GRANT_DPC_CROSSOVER)
        accu_rdram_dpc_crossover(result);
    else
        profile_with_dpc_publication(result);
}

__attribute__((noipa, section(".text.accu64.after_scopes.final.10.rdram_dpc_first_service")))
static void profile_with_dpc_first_service(struct accu_result *result)
{
    if (accu_test_argument() == ACCU_GRANT_DPC_FIRST_SERVICE)
        accu_rdram_dpc_first_service(result);
    else
        profile_with_dpc_crossover(result);
}

__attribute__((noipa, section(".text.accu64.after_scopes.final.11.rdram_dpc_ready")))
static void profile_with_dpc_ready(struct accu_result *result)
{
    if (accu_test_argument() == ACCU_GRANT_DPC_READY)
        accu_rdram_dpc_ready(result);
    else
        profile_with_dpc_first_service(result);
}

__attribute__((noipa, section(".text.accu64.after_scopes.final.12.rdram_dpc_handoff")))
static void profile_with_dpc_handoff(struct accu_result *result)
{
    if (accu_test_argument() == ACCU_GRANT_DPC_HANDOFF)
        accu_rdram_dpc_handoff(result);
    else
        profile_with_dpc_ready(result);
}

__attribute__((noipa, section(".text.accu64.after_scopes.final.13.rdram_dpc_aperture")))
static void profile_with_dpc_aperture(struct accu_result *result)
{
    if (accu_test_argument() == ACCU_GRANT_DPC_APERTURE)
        accu_rdram_dpc_aperture(result);
    else
        profile_with_dpc_handoff(result);
}

__attribute__((noipa, section(".text.accu64.after_scopes.final.14.rdram_sp_eligibility")))
static void profile_with_sp_eligibility(struct accu_result *result)
{
    const unsigned profile = accu_test_argument();
    if (profile == ACCU_GRANT_SP_ELIGIBILITY || profile == ACCU_GRANT_SP_CURSOR_APERTURE)
        accu_rdram_sp_eligibility(result, profile == ACCU_GRANT_SP_CURSOR_APERTURE);
    else
        profile_with_dpc_aperture(result);
}

__attribute__((noipa, section(".text.accu64.after_scopes.final.18.rdram_sp_empty_end")))
static void profile_with_sp_empty_end(struct accu_result *result)
{
    if (accu_test_argument() == ACCU_GRANT_SP_EMPTY_END)
        accu_rdram_sp_empty_end(result);
    else
        profile_with_sp_eligibility(result);
}

__attribute__((noipa, section(".text.accu64.after_scopes.final.19.rdram_dpc_launch")))
static void profile_with_dpc_launch_crosscheck(struct accu_result *result)
{
    if (accu_test_argument() == ACCU_GRANT_DPC_LAUNCH_CROSSCHECK)
        accu_rdram_dpc_launch_crosscheck(result);
    else
        profile_with_sp_empty_end(result);
}

__attribute__((noipa, section(".text.accu64.after_scopes.final.20.rdram_sp_release_window")))
static void profile_with_sp_release_window(struct accu_result *result)
{
    if (accu_test_argument() == ACCU_GRANT_SP_RELEASE_WINDOW)
        accu_rdram_sp_release_window(result);
    else
        profile_with_dpc_launch_crosscheck(result);
}

__attribute__((noipa, section(".text.accu64.after_scopes.final.21.rdram_dpc_start")))
static void profile_with_dpc_start_address(struct accu_result *result)
{
    if (accu_test_argument() == ACCU_GRANT_DPC_START_ADDRESS)
        accu_rdram_dpc_start_address(result);
    else
        profile_with_sp_release_window(result);
}

__attribute__((noipa, section(".text.accu64.after_scopes.final.22.rdram_next_parcels")))
static void profile_with_next_parcels(struct accu_result *result)
{
    if (accu_test_argument() == ACCU_GRANT_NEXT_PARCELS)
        accu_rdram_next_parcels(result);
    else
        profile_with_dpc_start_address(result);
}

__attribute__((noipa, section(".text.accu64.after_scopes.final.23.rdram_command_write")))
static void profile_with_command_write(struct accu_result *result)
{
    const unsigned profile = accu_test_argument();
    if (profile == ACCU_GRANT_WIDE_COMMAND_WRITE || profile == ACCU_GRANT_COMMAND_PLACEMENT)
        accu_rdram_command_write(result, profile == ACCU_GRANT_COMMAND_PLACEMENT);
    else
        profile_with_next_parcels(result);
}

__attribute__((noipa, section(".text.accu64.after_scopes.final.14.rdram_dpc_count")))
static void profile_with_dpc_count(struct accu_result *result)
{
    const unsigned profile = accu_test_argument();
    if (profile >= ACCU_GRANT_DPC_COUNT && profile <= ACCU_GRANT_DPC_COUNT_LAST)
        accu_rdram_dpc_count(result, (profile - ACCU_GRANT_DPC_COUNT) / 4);
    else
        profile_with_command_write(result);
}

__attribute__((noipa, section(".text.accu64.after_scopes.final.15.rdram_sp_pre_signal")))
static void profile_with_sp_pre_signal(struct accu_result *result)
{
    if (accu_test_argument() == ACCU_GRANT_SP_PRE_SIGNAL)
        accu_rdram_sp_pre_signal(result);
    else
        profile_with_dpc_count(result);
}

__attribute__((noipa, section(".text.accu64.after_scopes.final.15.sp_retirement")))
static void profile_with_sp_retirement(struct accu_result *result)
{
    if (accu_test_argument() == ACCU_GRANT_SP_RETIREMENT)
        accu_rdram_sp_retirement(result);
    else
        profile_with_sp_pre_signal(result);
}

__attribute__((noipa, section(".text.accu64.after_scopes.final.16.sp_interlock")))
static void profile_with_sp_interlock(struct accu_result *result)
{
    if (accu_test_argument() == ACCU_GRANT_SP_INTERLOCK)
        accu_rdram_sp_interlock(result);
    else
        profile_with_sp_retirement(result);
}

__attribute__((noipa, section(".text.accu64.after_scopes.final.32.sp_irq_publication")))
static void profile_with_sp_irq_publication(struct accu_result *result)
{
    if (accu_test_argument() == ACCU_GRANT_SP_IRQ_PUBLICATION)
        accu_rdram_sp_irq_publication(result);
    else
        profile_with_sp_interlock(result);
}

__attribute__((noipa, section(".text.accu64.after_scopes.final.34.sp_cause_phase")))
static void profile_with_sp_cause_phase(struct accu_result *result)
{
    const uint32_t profile = accu_test_argument();
    if (profile == ACCU_GRANT_SP_CAUSE_PHASE || profile == ACCU_GRANT_SP_CAUSE_PENDING)
        accu_rdram_sp_cause_phase(result, profile == ACCU_GRANT_SP_CAUSE_PENDING);
    else
        profile_with_sp_irq_publication(result);
}

enum { RSP_CPU_YIELD_SCOPE = 0xbc };

__attribute__((noipa, section(".text.accu64.after_scopes.final.62.rsp_cpu_yield")))
static void profile_with_rsp_cpu_yield(struct accu_result *result)
{
    if (accu_test_argument() == RSP_CPU_YIELD_SCOPE)
        accu_rsp_cpu_yield(result);
    else
        profile_with_sp_cause_phase(result);
}

static const struct accu_parameter_alias aliases_1507[] = {
    {"parcels", &accu_mapped_sp_parcels, 1, sizeof accu_mapped_sp_parcels},
};

static const struct accu_parameter_range ranges_1507[] = {
    {0x4, 0xc, 4, "Scope"},
    {0x20, 0x40, 4, "Scope"},
    {0x44, 0x44, 4, "Scope"},
    {0x48, 0x48, 4, "Scope"},
    {0x4c, 0x4c, 4, "Scope"},
    {0x50, 0x50, 4, "Scope"},
    {0x54, 0x54, 4, "Scope"},
    {0x58, 0x58, 4, "Scope"},
    {0x5c, 0x5c, 4, "Scope"},
    {0x60, 0x60, 4, "Scope"},
    {0x64, 0x64, 4, "Scope"},
    {0x68, 0x68, 4, "Scope"},
    {0x6c, 0x6c, 4, "Scope"},
    {0x70, 0x70, 4, "Scope"},
    {0x74, 0x74, 4, "Scope"},
    {0x78, 0x78, 4, "Scope"},
    {0x7c, 0x7c, 4, "Scope"},
    {0x88, 0x88, 4, "Scope"},
    {0x8c, 0x8c, 4, "Scope"},
    {0x90, 0x90, 4, "Scope"},
    {0x94, 0x94, 4, "Scope"},
    {0x98, 0x98, 4, "Scope"},
    {0x9c, 0x9c, 4, "Scope"},
    {0xa0, 0xa4, 4, "Scope"},
    {0xc0, 0xc8, 4, "Scope"},
    {0xac, 0xac, 4, "Scope"},
    {0xb0, ACCU_GRANT_SP_CAUSE_PENDING, 4, "Scope"},
    {0x80, 0x80, 4, "Scope"},
    {0x84, 0x84, 4, "Scope"},
    {RSP_CPU_YIELD_SCOPE, RSP_CPU_YIELD_SCOPE, 1, "CPU yield task kind"},
};

static const struct accu_parameters parameters_1507 = {
    .ranges = ranges_1507,
    .range_count = sizeof ranges_1507 / sizeof *ranges_1507,
    .aliases = aliases_1507,
    .alias_count = 1
};

const struct accu_test_meta accu_meta_1507 = {
    .parameters = &parameters_1507
};

ACCU_TEST_TABLE(accu_rdp_mapped_sp_phase_tests) = {
    ACCU_ON_DEMAND(ACCU_RDP_MAPPED_SP_PHASE, "rdp.mapped-sp-phase", profile_with_rsp_cpu_yield, .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_1507),
    {0},
};
