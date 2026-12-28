#include "si_direct_write_pair_layout.h"

enum { DWP_MAGIC = 0x44575031 }; /* DWP1 */
struct dwp_cut {
    uint16_t gap, lead;
};

static const struct dwp_cut dwp_cuts[] = {
    {960, 96}, {960, 64}, {1008, 96}, {1056, 96}, {1104, 96}, {1152, 96},
    {1200, 96}, {1392, 96}, {1536, 96}, {1632, 96}, {1680, 96}, {1728, 96},
    {1920, 96}, {4080, 96},
};
static const struct dwp_cut dwp_edge_anchors[] = {
    {1200, 96}, {1392, 96}, {1536, 96}, {1632, 96}, {1680, 96},
};
enum {
    DWP_PLACES = sizeof dwp_cuts / sizeof dwp_cuts[0],
    DWP_EDGE_SWEEP = 33,
    DWP_EDGE_PLACES = DWP_EDGE_SWEEP + sizeof dwp_edge_anchors / sizeof dwp_edge_anchors[0],
    DWP_ROWS = 1 + 3 * DWP_EDGE_PLACES,
    DWP_FIRST_GAP = 864,
    DWP_EDGE_FIRST = 4,
    DWP_EDGE_LAST = 7,
};

struct dwp_tap {
    uint32_t open, close, raw;
};

struct dwp_trace {
    uint32_t edge[2], bank, reference[3], marker, first[3], after_first;
    struct dwp_tap first_status, pre_status, pre_mi;
    uint32_t ack[2], ack_mi, second[3], after_second, value, issued;
    struct dwp_tap poll_first;
    uint32_t poll_second, busy_lo, idle_hi, mi_lo, mi_hi, tail_status, tail_mi, polls;
    uint32_t gap, arm, stagger, tag1, tag2, lead;
};

struct dwp_row {
    uint32_t failed, flags, ri_before, ri_after, status_before, mi_before;
    uint32_t final_status, final_mi, good[2], bad_words, ack_status, ack_mi;
    struct dwp_trace t;
};

struct dwp_packet {
    uint32_t magic, version, parameter, origin, count, failed, start_status, elapsed;
    uint32_t first_pc, second_pc, pre_status_pc, poll_status_pc;
    uint32_t saved[WORDS];
    struct dwp_row row[DWP_ROWS];
};

struct dwp_owner {
    uint32_t dram, mask, original[2], pending;
    bool active;
};
#define DWP_OWNER (*(struct dwp_owner *)(uintptr_t)(DWP_WORKER + 0x800))

enum { DWP_HELD = 1, DWP_PUBLISHED = 2, DWP_READ = 4, DWP_ACKED_FIRST = 8, DWP_FIXED_MI = 16 };

extern const uint32_t dwp_worker[], dwp_worker_end[], dwp_first_store[], dwp_second_slot[], dwp_load[];
extern const uint32_t dwp_pre_status[], dwp_poll_status[];
extern const uint32_t dwp_edge_worker[], dwp_edge_worker_end[], dwp_edge_first_store[], dwp_edge_second_slot[];
extern const uint32_t dwp_edge_pre_status[], dwp_edge_poll_status[];

struct dwp_program {
    const uint32_t *worker, *end, *first_store, *second_slot, *pre_status, *poll_status;
};

static const struct dwp_program dwp_programs[] = {
    {dwp_worker, dwp_worker_end, dwp_first_store, dwp_second_slot, dwp_pre_status, dwp_poll_status},
    {dwp_edge_worker, dwp_edge_worker_end, dwp_edge_first_store, dwp_edge_second_slot,
     dwp_edge_pre_status, dwp_edge_poll_status},
};

_Static_assert(DWP_PLACES <= DWP_EDGE_PLACES &&
               offsetof(struct dwp_trace, reference) == DWP_REF &&
               offsetof(struct dwp_trace, first) == DWP_FIRST &&
               offsetof(struct dwp_trace, first_status) == DWP_FIRST_STATUS &&
               offsetof(struct dwp_trace, second) == DWP_SECOND &&
               offsetof(struct dwp_trace, poll_first) == DWP_POLL_FIRST &&
               offsetof(struct dwp_trace, tag2) == DWP_TAG2 &&
               offsetof(struct dwp_trace, lead) == DWP_PLAN_LEAD &&
               sizeof(struct dwp_trace) == DWP_TRACE_BYTES &&
               DWP_WORKER >= ACCU_SCRATCH_BASE + ACCU_probe_packet_OFFSET + sizeof(struct dwp_packet) &&
               DWP_WORKER + 0x800 + sizeof(struct dwp_owner) <
                  ACCU_SCRATCH_BASE + ACCU_probe_packet_OFFSET + ACCU_probe_packet_BYTES,
               "DWP1 trace and copied worker layout");

static void dwp_settle(void)
{
    /* Preserve the previous transfer's full recovery in the untimed
     * restoration path, including between the two restored words. */
    const uint32_t start = TICKS_READ();
    while (TICKS_READ() - start < 4096) {}
}

static bool dwp_restore_words(void)
{
    if (!drain())
        return false;
    if (DWP_OWNER.pending)
        dwp_settle();
    for (unsigned i = 0; i < 2; ++i) {
        if (!(DWP_OWNER.pending & (1u << i)))
            continue;
        if (pif[i + 1] != DWP_OWNER.original[i]) {
            pif[i + 1] = DWP_OWNER.original[i];
            __asm__ volatile("sync" ::: "memory");
            if (!drain())
                return false;
            dwp_settle();
            if (pif[i + 1] != DWP_OWNER.original[i])
                return false;
        }
        DWP_OWNER.pending &= ~(1u << i);
    }
    *si_status = 0;
    __asm__ volatile("sync" ::: "memory");
    return !(*mi & MI_SI) && !(*si_status & (DMA_BUSY | IO_BUSY | SI_IRQ));
}

static void dwp_cleanup(void)
{
    if (!DWP_OWNER.active)
        return;
    if (dwp_restore_words()) {
        *mi_mask = DWP_OWNER.mask & MI_SI ? 8u : 4u;
        __asm__ volatile("sync" ::: "memory");
        DWP_OWNER.active = false;
    }
    accu_probe_restore_video();
}

static void dwp_install(const struct dwp_program *program, unsigned arm, unsigned bytes)
{
    uint32_t image[0x800 / sizeof(uint32_t)];
    memcpy(image, program->worker, bytes);
    if (arm == DWP_ARM_SOLO)
        image[program->first_store - program->worker] = 0;
    if (arm == DWP_ARM_LOAD)
        image[program->second_slot - program->worker] = *dwp_load;
    accu_install_code((void *)DWP_WORKER, image, bytes);
}

static int dwp_half(const uint32_t stamp[3])
{
    const uint32_t hop = stamp[1] - stamp[0];
    return (hop == 1 || hop == 2) && stamp[2] - stamp[0] == 3 ? (int)hop - 1 : -1;
}

static unsigned dwp_sample(const struct dwp_packet *p, struct dwp_row *r,
                           const struct dwp_program *program, unsigned bytes)
{
    struct dwp_trace *t = &r->t;
    dwp_install(program, t->arm, bytes);
    const bool first = t->arm != DWP_ARM_SOLO;
    const bool second_store = t->arm == DWP_ARM_PAIR || t->arm == DWP_ARM_SOLO;
    t->stagger = p->parameter & 1u;
    t->tag1 = p->saved[1] ^ SI_POSTED_TAG;
    t->tag2 = p->saved[2] ^ SI_POSTED_GUARD;
    r->status_before = *si_status;
    r->mi_before = *mi;
    r->ri_before = *ri;
    if ((r->status_before & (DMA_BUSY | IO_BUSY | SI_IRQ)) || (r->mi_before & MI_SI))
        return BAD_SETUP;
    DWP_OWNER.pending = (first ? 1u : 0u) | (second_store ? 2u : 0u);
    const unsigned error = ((unsigned (*)(struct dwp_trace *))DWP_WORKER)(t);
    r->ri_after = *ri;
    if (error || !drain())
        return BAD_SETUP;
    r->final_status = *si_status;
    r->final_mi = *mi;
    dwp_settle();
    r->good[0] = pif[1];
    r->good[1] = pif[2];
    for (unsigned i = 0; i < WORDS; ++i)
        if (i != 1 && i != 2 && pif[i] != p->saved[i])
            r->bad_words |= 1u << i;

    const bool admit = t->arm != DWP_ARM_FIRST && !(t->pre_status.raw & (DMA_BUSY | IO_BUSY)) &&
                       !!(t->pre_mi.raw & MI_SI) == first;
    const bool second = t->issued && second_store;
    const bool reply = t->issued && t->arm == DWP_ARM_LOAD;
    const bool irq = second || (first && !t->issued);
    if (t->arm != DWP_ARM_FIRST && !t->issued)
        r->flags |= DWP_HELD;
    if (t->issued && first)
        r->flags |= DWP_ACKED_FIRST;
    if (second && r->good[1] == t->tag2)
        r->flags |= DWP_PUBLISHED;
    if (reply)
        r->flags |= DWP_READ;
    unsigned flags = 0;
    if (t->issued != admit || (t->issued && (t->ack_mi & MI_SI)))
        flags |= BAD_IRQ;
    if (!!(r->final_mi & MI_SI) != irq || !!(r->final_status & SI_IRQ) != irq ||
        (irq && (!t->mi_hi || !t->polls)))
        flags |= BAD_IRQ;
    if ((r->final_status & (IO_BUSY | DMA_BUSY)) ||
        ((r->final_status ^ p->start_status) & SI_ERROR) ||
        ((t->first_status.raw ^ p->start_status) & SI_ERROR) ||
        ((t->pre_status.raw ^ p->start_status) & SI_ERROR) ||
        (!!(t->first_status.raw & IO_BUSY) != first) || *si_dram != DWP_OWNER.dram)
        flags |= BAD_STATUS;
    if (r->bad_words || t->marker != p->saved[3] ||
        r->good[0] != (first ? t->tag1 : p->saved[1]) ||
        r->good[1] != (second ? t->tag2 : p->saved[2]) || (reply && t->value != p->saved[2]))
        flags |= BAD_WORD;
    const int ref_half = dwp_half(t->reference), first_half = dwp_half(t->first);
    if (!(t->bank & RI_BANK) || !(r->ri_before & RI_ENABLE) ||
        ((r->ri_before ^ r->ri_after) & ~RI_BANK) || t->edge[1] - t->edge[0] > 128 ||
        t->reference[0] - t->edge[1] < 160 || t->reference[0] - t->edge[1] > 2000 ||
        ref_half < 0 || first_half < 0 ||
        2 * (int32_t)(t->first[0] - t->reference[0]) + first_half - ref_half != 16800 + (int)t->stagger ||
        t->first_status.close - t->first_status.open > 64 ||
        t->pre_status.close - t->pre_status.open > 64 ||
        t->pre_mi.close - t->pre_mi.open > 96 ||
        t->pre_status.open - t->first[0] != t->gap - t->lead ||
        ((r->flags & DWP_FIXED_MI) && t->pre_mi.open - t->first[0] != t->gap - DWP_FIXED_MI_LEAD) ||
        (p->version == 3 && t->issued &&
         (t->ack[0] - t->first[0] <= t->pre_mi.close - t->first[0] ||
          t->ack[1] - t->ack[0] > 64)) ||
        (t->issued && (dwp_half(t->second) != first_half || t->second[0] - t->first[0] != t->gap ||
                       t->ack[1] - t->first[0] >= t->gap)) ||
        (irq && (!t->idle_hi || (t->busy_lo && (t->issued || (t->pre_status.raw & IO_BUSY)) &&
                               t->idle_hi - t->busy_lo > 160))))
        flags |= BAD_PHASE;
    if (!dwp_restore_words())
        flags |= BAD_RESTORE;
    r->ack_status = *si_status;
    r->ack_mi = *mi;
    if ((r->ack_status ^ p->start_status) & SI_ERROR)
        flags |= BAD_STATUS;
    return flags;
}

static unsigned dwp_phase(const uint32_t stamp[3], uint32_t origin)
{
    return 2 * ((stamp[0] - origin) % 3) + dwp_half(stamp);
}

static bool dwp_reverse(const struct dwp_packet *p)
{
    return p->parameter & (p->version == 3 ? 2u : 1u);
}

static void dwp_score(struct accu_result *result, struct dwp_packet *p)
{
    /* At these two admitted openings the paired terminal is well beyond
     * the matched sham terminal, even at the closest bracket endpoints.
     * Keep the magnitude, the knee and out-of-aperture cuts in the trace. */
    for (unsigned i = 0; i < p->count; ++i) {
        struct dwp_row *r = &p->row[i];
        const struct dwp_trace *t = &r->t;
        if (t->arm != DWP_ARM_PAIR || (t->gap != 1200 && t->gap != 1392))
            continue;
        const struct dwp_trace *control = &p->row[i + (dwp_reverse(p) ? -1 : 1)].t;
        if (!t->issued || !control->issued || !t->busy_lo || !control->idle_hi ||
            dwp_phase(t->reference, p->origin) != dwp_phase(control->reference, p->origin) ||
            dwp_phase(t->first, p->origin) != dwp_phase(control->first, p->origin)) {
            r->failed |= BAD_PHASE;
            p->failed |= BAD_PHASE;
            continue;
        }
        const int32_t paired_low = t->busy_lo - t->first[0];
        const int32_t sham_high = control->idle_hi - control->first[0];
        accu_timing_check(result, paired_low - sham_high, 1, INT32_MAX);
    }
}

static void direct_write_pair(struct accu_result *result, unsigned parameter)
{
    const bool edge = parameter >= DWP_EDGE_FIRST;
    const struct dwp_program *const program = &dwp_programs[edge];
    const unsigned rows = 1 + 3 * (edge ? DWP_EDGE_PLACES : DWP_PLACES);
    struct dwp_packet *const p = (void *)ACCU_SCRATCH(probe_packet);
    *p = (struct dwp_packet){.magic = DWP_MAGIC, .version = edge ? 3 : 2, .parameter = parameter};
    DWP_OWNER = (struct dwp_owner){0};
    const unsigned bytes = 4 * (program->end - program->worker);
    const unsigned original_bytes = 4 * (dwp_worker_end - dwp_worker);
    if (bytes > 0x800 || original_bytes > 0x800 ||
        !accu_guard_rcp_origin(&p->origin) || accu_refresh_devices_busy()) {
        accu_exact(result, BAD_SETUP, 0);
        return;
    }
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    p->start_status = *si_status;
    if ((p->start_status & (IO_BUSY | DMA_BUSY | SI_IRQ)) || (*mi & MI_SI)) {
        accu_skip(result, 1);
        return;
    }
    for (unsigned i = 0; i < WORDS; ++i)
        p->saved[i] = pif[i];
    if (p->saved[WORDS - 1] & 0xffu) {
        accu_skip(result, 0x200u | (p->saved[WORDS - 1] & 0xffu));
        return;
    }
    DWP_OWNER.mask = *mi_mask;
    DWP_OWNER.dram = *si_dram;
    DWP_OWNER.original[0] = p->saved[1];
    DWP_OWNER.original[1] = p->saved[2];
    accu_probe_save_video();
    DWP_OWNER.active = true;
    accu_on_cleanup(dwp_cleanup);
    *mi_mask = 4;
    __asm__ volatile("sync" ::: "memory");
    if (!accu_probe_quiet_ntsc_video()) {
        accu_exact(result, BAD_SETUP, 0);
        return;
    }
    p->first_pc = DWP_WORKER + 4 * (program->first_store - program->worker);
    p->second_pc = DWP_WORKER + 4 * (program->second_slot - program->worker);
    p->pre_status_pc = DWP_WORKER + 4 * (program->pre_status - program->worker);
    p->poll_status_pc = DWP_WORKER + 4 * (program->poll_status - program->worker);
    const uint32_t start = TICKS_READ();
    for (unsigned i = 0; i < rows; ++i) {
        const unsigned cell = dwp_reverse(p) ? rows - i - 1 : i;
        struct dwp_row *r = &p->row[p->count++];
        struct dwp_cut cut = {DWP_FIRST_GAP, DWP_STANDARD_LEAD};
        if (cell) {
            const unsigned index = (cell - 1) / 3;
            if (!edge)
                cut = dwp_cuts[index];
            else if (index < DWP_EDGE_SWEEP)
                cut = (struct dwp_cut){960, DWP_STANDARD_LEAD - index};
            else
                cut = dwp_edge_anchors[index - DWP_EDGE_SWEEP];
        }
        r->t.arm = cell == 0 ? DWP_ARM_FIRST : (cell - 1) % 3;
        r->t.gap = cut.gap;
        r->t.lead = cut.lead;
        /* Preserve the adjacent-tap and ACK schedule at the interior
         * and knee anchors. Only the +960 sweep uses the split taps. */
        const bool fixed_mi = edge && r->t.gap == 960;
        if (fixed_mi)
            r->flags |= DWP_FIXED_MI;
        r->failed = dwp_sample(p, r, &dwp_programs[fixed_mi], fixed_mi ? bytes : original_bytes);
        p->failed |= r->failed;
        if (r->failed & (BAD_SETUP | BAD_RESTORE))
            break;
    }
    dwp_cleanup();
    if (DWP_OWNER.active || ((*mi_mask ^ DWP_OWNER.mask) & MI_SI))
        p->failed |= BAD_RESTORE;
    for (unsigned i = 0; i < WORDS; ++i)
        if (pif[i] != p->saved[i])
            p->failed |= BAD_RESTORE;
    p->elapsed = TICKS_READ() - start;
    accu_exact(result, p->failed, 0);
    if (!p->failed) {
        dwp_score(result, p);
        if (p->failed)
            accu_exact(result, p->failed, 0);
    }
    accu_probe_capture(SLR_ID, p, offsetof(struct dwp_packet, row) + p->count * sizeof p->row[0]);
}
