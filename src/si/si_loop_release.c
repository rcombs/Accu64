#include "accu64.h"
#include "fault.h"
#include "probe_capture.h"
#include "probe_devices.h"
/* The DPC and SI expose different DMA_BUSY bits. */
#define DMA_BUSY DPC_DMA_BUSY
#include "rdp/rdp_test.h"
#undef DMA_BUSY
#include "rdram_fixtures.h"
#include "refresh.h"
#include "scratch_code.h"
#include "si_loop_release_layout.h"
#include "si_posted_read.h"
#include "test_policy.h"

#include <rdk.h>
#include <string.h>

enum {
    SLR_MAGIC = 0x534c5231, WORDS = 16,
    IO_BUSY = 2, DMA_BUSY = 1, SI_ERROR = 8, SI_IRQ = 0x1000, MI_SI = 2,
    RI_BANK = 0x10000, RI_ENABLE = 0x20000,
    BAD_SETUP = 1, BAD_WORD = 2, BAD_STATUS = 4, BAD_IRQ = 8, BAD_RESTORE = 16, BAD_PHASE = 32,
};
enum { REPLY21, REPLY22, REPLY23, REPLY64, NO_STORE, FIXED4, NO_POLL, FIRST_TAP, ARMS };
static const uint16_t histories[] = {156, 384, 8400};
enum { HISTORIES = sizeof histories / sizeof histories[0], ROWS = 2 * HISTORIES * 2 * ARMS };

struct slr_trace {
    uint32_t edge[2], bank, reference[3], marker, offer, after_offer, idle;
    uint32_t reply_open, reply_close, last_status, polls, value;
    uint32_t worker, train, age, stagger, tag, old;
};

struct slr_row {
    uint32_t place, history, launch, arm, nops, failed;
    uint32_t ri_before, ri_after, status_before, mi_before;
    uint32_t done_status, mi_open, mi_close, done_mi, ack_status, ack_mi;
    uint32_t bad_words;
    struct slr_trace time;
};

struct slr_packet {
    uint32_t magic, version, parameter, origin, count, flags, elapsed;
    uint32_t offer_pc, poll_pc, reply_pc, tag, starting_status;
    uint32_t saved[WORDS];
    struct slr_row row[ROWS];
};

struct slr_owner {
    bool owned, changed, sp_video, rdp, staged, rsp_saved;
    uint32_t mask, dram, old;
    uint32_t imem[0x400 / 4];
};

#define owner (*(struct slr_owner *)(uintptr_t)(SLR_CACHED + 0x400))
static volatile uint32_t *const pif = (void *)SLR_PIF;
static volatile uint32_t *const si_status = (void *)SLR_STATUS;
static volatile uint32_t *const si_dram = (void *)0xa4800000u;
static volatile uint32_t *const mi = (void *)0xa4300008u;
static volatile uint32_t *const mi_mask = (void *)0xa430000cu;
static volatile const uint32_t *const ri = (void *)0xa4700010u;

extern const uint32_t slr_caller[], slr_caller_end[], slr_worker[], slr_worker_end[];
extern const uint32_t slw_caller[], slw_caller_end[];
extern const uint32_t slr_store[], slr_short_branch[], slr_poll[], slr_poll_branch[];
extern const uint32_t slr_reply[], slr_read[], slr_fixed_branch[], slr_move[], slr_zero[];
static void slw_unfreeze(void);
static bool slw_registers(bool restore);

_Static_assert(offsetof(struct slr_trace, reference) == SLR_REFERENCE &&
               offsetof(struct slr_trace, after_offer) == SLR_AFTER_OFFER &&
               offsetof(struct slr_trace, worker) == SLR_WORKER &&
               offsetof(struct slr_trace, old) == SLR_OLD &&
               SLR_CALLER >= ACCU_SCRATCH_BASE + ACCU_probe_packet_OFFSET + sizeof(struct slr_packet) &&
               SLR_CACHED + 0x400 + sizeof(struct slr_owner) <
                   ACCU_SCRATCH_BASE + ACCU_probe_packet_OFFSET + ACCU_probe_packet_BYTES,
               "SLR1 report and copied workers");

static bool drain(void)
{
    const uint32_t start = TICKS_READ();
    while (*si_status & (DMA_BUSY | IO_BUSY))
        if (TICKS_READ() - start >= TICKS_FROM_MS(10))
            return false;
    return true;
}

static bool restore_word(void)
{
    if (!drain())
        return false;
    if (owner.changed) {
        pif[1] = owner.old;
        __asm__ volatile("sync" ::: "memory");
        if (!drain() || pif[1] != owner.old)
            return false;
        owner.changed = false;
    }
    *si_status = 0;
    __asm__ volatile("sync" ::: "memory");
    return !(*mi & MI_SI) && !(*si_status & (DMA_BUSY | IO_BUSY | SI_IRQ));
}

static void cleanup(void)
{
    if (owner.owned && restore_word()) {
        owner.owned = false;
        *mi_mask = owner.mask & MI_SI ? 8u : 4u;
        __asm__ volatile("sync" ::: "memory");
    }
    if (owner.sp_video) {
        owner.sp_video = false;
        if (owner.rdp) {
            if (owner.rsp_saved)
                slw_registers(true);
            if (owner.staged)
                slw_unfreeze();
            accu_probe_restore_rdp_sp_video();
        } else {
            accu_probe_restore_sp_video();
        }
    }
}

static bool slr_prepare(struct accu_result *result, uint32_t *origin, uint32_t *starting_status,
                        uint32_t saved[WORDS], unsigned bytes, bool competition)
{
    owner = (struct slr_owner){0};
    const uint32_t *const caller = competition ? slw_caller : slr_caller;
    const unsigned caller_bytes = 4 * ((competition ? slw_caller_end : slr_caller_end) - caller);
    if (bytes > sizeof owner.imem || caller_bytes > SLR_CACHED - SLR_CALLER ||
        !accu_guard_rcp_origin(origin) || accu_refresh_devices_busy()) {
        accu_exact(result, BAD_SETUP, 0);
        return false;
    }
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    *starting_status = *si_status;
    if ((*starting_status & (DMA_BUSY | IO_BUSY | SI_IRQ)) || (*mi & MI_SI)) {
        accu_skip(result, 1);
        return false;
    }
    owner.mask = *mi_mask;
    owner.dram = *si_dram;
    for (unsigned i = 0; i < WORDS; ++i)
        saved[i] = pif[i];
    if (saved[WORDS - 1] & 0xffu) {
        accu_skip(result, 0x200u | (saved[WORDS - 1] & 0xffu));
        return false;
    }
    if (!(competition ? accu_probe_claim_rdp_sp_video(result) : accu_probe_claim_sp_video(result)))
        return false;
    owner.rdp = competition;
    owner.sp_video = true;
    owner.owned = true;
    owner.old = saved[1];
    volatile const uint32_t *const imem = (void *)SLR_IMEM;
    for (unsigned i = 0; i < bytes / 4; ++i)
        owner.imem[i] = imem[i];
    accu_on_cleanup(cleanup);
    *mi_mask = 4;
    __asm__ volatile("sync" ::: "memory");
    if (!accu_probe_quiet_ntsc_video()) {
        accu_exact(result, BAD_SETUP, 0);
        return false;
    }
    accu_install_code((void *)SLR_CALLER, caller, caller_bytes);
    return true;
}

static unsigned slr_restore(const uint32_t saved[WORDS], unsigned bytes)
{
    cleanup();
    bool restored = !owner.owned && !((*mi_mask ^ owner.mask) & MI_SI);
    volatile const uint32_t *const imem = (void *)SLR_IMEM;
    for (unsigned i = 0; i < bytes / 4; ++i)
        restored &= owner.imem[i] == imem[i];
    for (unsigned i = 0; i < WORDS; ++i)
        restored &= pif[i] == saved[i];
    return restored ? 0 : BAD_RESTORE;
}

static unsigned offset(const uint32_t *pc)
{
    return 4 * (pc - slr_worker);
}

static bool writes(unsigned arm)
{
    return arm != NO_STORE && arm != FIXED4;
}

static void install(const struct slr_row *row, unsigned bytes)
{
    uint32_t image[0x400 / 4];
    memcpy(image, slr_worker, bytes);
    const unsigned branch = slr_poll_branch - slr_worker;
    if (row->launch == 3) {
        const unsigned short_at = slr_short_branch - slr_worker;
        const unsigned long_at = short_at + 4;
        image[short_at] = 0x10000000u | (slr_poll - slr_worker - short_at - 1);
        image[short_at + 1] = image[long_at + 1];
    }
    if (!writes(row->arm))
        image[slr_store - slr_worker] = 0;
    if (row->arm == FIXED4)
        image[branch] = (*slr_fixed_branch & 0xffff0000u) | (image[branch] & 0xffffu);
    if (row->arm == NO_POLL)
        image[slr_poll - slr_worker] = *slr_zero;
    if (row->arm == FIRST_TAP) {
        image[branch] = 0;
        image[slr_read - slr_worker] = *slr_move;
    }
    if (!row->place) {
        accu_install_code((void *)SLR_CACHED, image, bytes);
    } else {
        volatile uint32_t *imem = (void *)SLR_IMEM;
        for (unsigned i = 0; i < bytes / 4; ++i)
            imem[i] = image[i];
        __asm__ volatile("sync" ::: "memory");
    }
}

static unsigned sample(struct slr_packet *p, struct slr_row *r, unsigned bytes)
{
    install(r, bytes);
    const bool store = writes(r->arm);
    struct slr_trace *const t = &r->time;
    t->worker = r->place ? SLR_IMEM : SLR_CACHED;
    t->train = t->worker + offset(slr_reply) - 4 * r->nops;
    /* The heated cached gate ends before the dispatch and worker entry
       stamp. Leave room for the first uncached fetch when placing the
       offer near the desired reference age. */
    t->age = r->history - (r->place ? 52 : 4);
    t->stagger = p->parameter & 1u;
    t->tag = p->tag;
    t->old = p->saved[1];
    r->status_before = *si_status;
    r->mi_before = *mi;
    r->ri_before = *ri;
    if ((r->status_before & (DMA_BUSY | IO_BUSY | SI_IRQ)) || (r->mi_before & MI_SI))
        return BAD_SETUP;
    owner.changed = store;
    const unsigned error = ((unsigned (*)(struct slr_trace *))SLR_CALLER)(t);
    r->ri_after = *ri;
    if (error || !drain())
        return BAD_SETUP;
    r->done_status = *si_status;
    r->mi_open = TICKS_READ();
    r->done_mi = *mi;
    r->mi_close = TICKS_READ();

    const uint32_t expected = store ? p->tag : p->saved[1];
    for (unsigned i = 0; i < WORDS; ++i)
        if (pif[i] != (i == 1 ? expected : p->saved[i]))
            r->bad_words |= 1u << i;
    unsigned flags = r->bad_words || t->marker != p->saved[2] ||
                     t->value != (r->arm == FIRST_TAP ? p->saved[1] : expected) ? BAD_WORD : 0;
    if (((r->done_status ^ p->starting_status) & SI_ERROR) || (*si_dram != owner.dram) ||
        (r->done_status & (DMA_BUSY | IO_BUSY)) ||
        (!store && (t->last_status & DMA_BUSY)) ||
        (r->arm != NO_POLL && ((t->last_status ^ p->starting_status) & SI_ERROR)) ||
        ((t->last_status & IO_BUSY) != (r->arm == FIRST_TAP ? IO_BUSY : 0)))
        flags |= BAD_STATUS;
    if (!!(r->done_mi & MI_SI) != store || !!(r->done_status & SI_IRQ) != store)
        flags |= BAD_IRQ;
    const uint32_t half = t->reference[1] - t->reference[0];
    if (!(t->bank & RI_BANK) || !(r->ri_before & RI_ENABLE) ||
        ((r->ri_before ^ r->ri_after) & ~RI_BANK) || t->edge[1] - t->edge[0] > 128 ||
        t->reference[2] - t->reference[0] != 3 || (half != 1 && half != 2) ||
        t->reference[0] - t->edge[1] < 160 || t->reference[0] - t->edge[1] > 2000 ||
        t->after_offer - t->offer > 256 || t->idle - t->after_offer > 12000 ||
        t->reply_open - t->idle > 2000 || t->reply_close - t->reply_open > 10000 ||
        !t->polls || t->polls > SLR_MAX_POLLS || (r->arm <= REPLY64 && t->polls < 2) ||
        (r->arm == FIXED4 ? t->polls != 4 : (r->arm >= NO_STORE && t->polls != 1)))
        flags |= BAD_SETUP;
    const uint32_t opened = t->offer - t->reference[0];
    if (opened < r->history - 10 || opened > r->history)
        flags |= BAD_PHASE;
    if (!restore_word())
        flags |= BAD_RESTORE;
    r->ack_status = *si_status;
    r->ack_mi = *mi;
    return flags;
}

static unsigned reference_phase(const struct slr_trace *t, uint32_t origin)
{
    return 2 * ((t->reference[0] - origin) % 3) + t->reference[1] - t->reference[0] - 1;
}

static void grade(struct accu_result *result, struct slr_packet *p)
{
    for (unsigned group = 0; group < ROWS; group += ARMS) {
        struct slr_row *const block = &p->row[group];
        const unsigned idle_slot = p->parameter ? ARMS - NO_STORE - 1 : NO_STORE;
        const struct slr_trace *const idle = &block[idle_slot].time;
        const unsigned phase = reference_phase(idle, p->origin);
        const uint32_t offer = idle->offer - idle->reference[0];
        const int32_t base = idle->idle - idle->after_offer;
        const bool imem = block[0].place;
        /* Three additional repetitions of the same four-opcode loop.
         * SPT1 resolves an IMEM repetition to 141 CPU clocks. The
         * cached loop takes 27 clocks. Both whole Count halves are valid. */
        const int32_t clocks = imem ? 141 : 27;
        for (unsigned i = 0; i < ARMS; ++i) {
            struct slr_row *const r = &block[i];
            const struct slr_trace *const t = &r->time;
            if (r->arm > REPLY64 && r->arm != FIXED4)
                continue;
            if (reference_phase(t, p->origin) != phase || t->offer - t->reference[0] != offer ||
                (t->offer - p->origin) % 3 != (idle->offer - p->origin) % 3) {
                r->failed |= BAD_PHASE;
                p->flags |= BAD_PHASE;
                continue;
            }
            const int32_t extra = (int32_t)(t->idle - t->after_offer) - base;
            if (r->arm == FIXED4) {
                accu_timing_check(result, extra, 3 * clocks / 2, (3 * clocks + 1) / 2);
            } else {
                /* The live write can move the start of the first status
                 * response. Admit that boundary and both Count halves,
                 * then price every subsequent poll by the idle cadence. */
                const int32_t repetitions = t->polls - 1;
                accu_timing_check(result, extra, (repetitions * clocks - 3) / 2,
                                  (repetitions * clocks + 4) / 2);
            }
        }
    }
}

#include "si_direct_write_pair.inc"
#include "si_poll_phase.inc"
#include "si_word_edges.inc"
#include "si_release_redirect.inc"
#include "si_target_supply.inc"
#include "si_supply_context.inc"
#include "si_guarded_offer.inc"
#include "si_word_competition.inc"

static void si_loop_release(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    const unsigned argument = accu_test_argument();
    if (argument >= 2 && argument <= DWP_EDGE_LAST) {
        direct_write_pair(result, argument);
        return;
    }
    if (argument >= SLP_FORWARD && argument <= SLP_RECENT_REVERSE) {
        slp_sweep(result, argument);
        return;
    }
    if (argument == SWE_FORWARD || argument == SWE_REVERSE) {
        swe_sweep(result, argument);
        return;
    }
    if (argument == RSC_FORWARD || argument == RSC_REVERSE) {
        rsc_sweep(result, argument);
        return;
    }
    if (argument == SUL_FORWARD || argument == SUL_REVERSE) {
        sul_sweep(result, argument);
        return;
    }
    if (argument == SCX_FORWARD || argument == SCX_REVERSE) {
        scx_sweep(result, argument);
        return;
    }
    if (argument == GSO_FORWARD || argument == GSO_REVERSE) {
        gso_sweep(result, argument);
        return;
    }
    if (argument >= SLW_WITNESS_FORWARD && argument <= SLW_LOCAL_REVERSE) {
        slw_sweep(result, argument);
        return;
    }
    struct slr_packet *const p = (void *)ACCU_SCRATCH(probe_packet);
    *p = (struct slr_packet){.magic = SLR_MAGIC, .version = 2, .parameter = argument};
    const unsigned bytes = offset(slr_worker_end);
    if (p->parameter > 1) {
        accu_exact(result, BAD_SETUP, 0);
        return;
    }
    if (!slr_prepare(result, &p->origin, &p->starting_status, p->saved, bytes, false))
        return;
    p->tag = p->saved[1] ^ SI_POSTED_TAG;
    p->offer_pc = offset(slr_store);
    p->poll_pc = offset(slr_poll);
    p->reply_pc = offset(slr_read);
    const uint32_t start = TICKS_READ();
    for (unsigned i = 0; i < ROWS; ++i) {
        const unsigned cell = p->parameter ? ROWS - i - 1 : i;
        struct slr_row *r = &p->row[p->count++];
        r->arm = cell % ARMS;
        r->place = cell / (2 * HISTORIES * ARMS);
        r->history = histories[cell / ARMS % HISTORIES];
        r->launch = 3 + 4 * (cell / (ARMS * HISTORIES) % 2);
        r->nops = r->arm <= REPLY23 ? 21 + r->arm : r->arm == REPLY64 ? 64 : 22;
        r->failed = sample(p, r, bytes);
        p->flags |= r->failed;
        if (r->failed & (BAD_SETUP | BAD_RESTORE))
            break;
    }
    p->flags |= slr_restore(p->saved, bytes);
    p->elapsed = TICKS_READ() - start;
    accu_exact(result, p->flags, 0);
    if (!p->flags) {
        grade(result, p);
        if (p->flags)
            accu_exact(result, p->flags, 0);
    }
    accu_probe_capture(SLR_ID, p, offsetof(struct slr_packet, row) + p->count * sizeof p->row[0]);
}

static const struct accu_parameter_range ranges[] = {
    {0, 1, 1, "Loop release and reply, forward and reciprocal"},
    {2, 3, 1, "Two direct words, forward and reciprocal with one CPU clock stagger"},
    {DWP_EDGE_FIRST, DWP_EDGE_LAST, 1, "Direct-word admission sweep, order crossed with CPU clock stagger"},
    {SLP_FORWARD, SLP_REVERSE, 1, "Absolute IMEM SI poll count across one serial period"},
    {SLP_TAP_FORWARD, SLP_TAP_REVERSE, 1, "Independent IMEM SI_STATUS and MI.SI release cuts"},
    {SLP_CACHED_FORWARD, SLP_CACHED_REVERSE, 1, "Cached SW with the same IMEM SI poll and reply"},
    {SLP_RECENT_FORWARD, SLP_RECENT_REVERSE, 1, "IMEM SI release with a recent reference read"},
    {SWE_FORWARD, SWE_REVERSE, 1, "Independent cached-word SI release, IRQ and read recovery"},
    {RSC_FORWARD, RSC_REVERSE, 1, "Cached SI store timing before or in the redirect delay slot"},
    {SUL_FORWARD, SUL_REVERSE, 1, "SI release with independent first and second target cache lines"},
    {SCX_FORWARD, SCX_REVERSE, 1, "SI reply and release apertures across a shifted reference"},
    {GSO_FORWARD, GSO_REVERSE, 1, "Cached SI store and recovery from a recognized PIF guard"},
    {SLW_WITNESS_FORWARD, SLW_WITNESS_REVERSE, 1, "Independent RSP register and DMA visibility witnesses"},
    {SLW_COMMAND_FORWARD, SLW_COMMAND_REVERSE, 1, "Cached SI word release across RSP register offers"},
    {SLW_DATA_FORWARD, SLW_DATA_REVERSE, 1, "Cached SI word release across SP DMA returns"},
    {SLW_IMEM_FORWARD, SLW_IMEM_REVERSE, 1, "IMEM SI word release across the same RSP competitors"},
    {SLW_LOCAL_FORWARD, SLW_LOCAL_REVERSE, 1, "Independent RSP-local DMA busy and data cuts"},
};
static const struct accu_parameters parameters = {.ranges = ranges, .range_count = sizeof ranges / sizeof ranges[0]};
const struct accu_test_meta accu_meta_4059 = {.parameters = &parameters};

#include "si_cached_turn.inc"

ACCU_TEST_TABLE(accu_si_loop_release_tests) = {
    ACCU_ON_DEMAND(SLR_ID, "si.direct-word-loop-release (Count)", si_loop_release,
                   .flags = ACCU_TEST_QUIET | ACCU_TEST_RCP_PHASE_ENTRY, .meta = &accu_meta_4059),
    {SCT_ID, "si.pif.cached-saved-word-turn", si_cached_turn,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_RCP_PHASE_ENTRY, .meta = &accu_meta_4065},
    {0},
};
