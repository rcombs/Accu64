#include "rdp/rdp_test.h"

enum { PRA_WORD, PRA_REFILL, PRA_HIT, PRA_ACCESSES };
enum { PRA_LOAD, PRA_MI, PRA_CAUSE };
enum {
    PRA_ID = 2866, PRA_REVERSE = 4, PRA_IP2 = 0x400,
    PRA_SITES = 2, PRA_IRQ_GROUPS = 2 * PRA_SITES,
};

static const uint8_t pra_pads[] = {0, 1, 7, 8, 9, 13, 14, 15, 16, 17, 24};
static const uint8_t pra_controls[] = {0, 8, 16};
static const uint8_t pra_compact[] = {0, 8, 13, 14, 16};

struct pra_row {
    struct prc_row sample;
    uint32_t access, opening, cause;
};
struct pra_report {
    struct prc_header header;
    uint32_t origin, elapsed;
    struct accu_result load_timing, irq_timing;
    struct pra_row rows[PRC_VISITS * PRC_MODES *
        (PRA_ACCESSES * (sizeof pra_pads + sizeof pra_controls) + PRA_IRQ_GROUPS)];
};

#define PRA_REPORT (*(struct pra_report *)ACCU_SCRATCH(probe_packet))
#define PRA_WORK_ORIGIN (*(uint32_t *)(uintptr_t)(PRC_LIVE + PRA_ORIGIN))

extern const uint32_t prca_warm_size[], prca_setup_slot[], prca_setup[], prca_hot_slot[],
                      prca_preload[], prca_alias[], prca_irq_read[], prca_irq_mask[],
                      prca_cause_read[], prca_cause_mask[];
static uint32_t pra_saved_mi_mask;

_Static_assert(PRA_ORIGIN + sizeof PRA_WORK_ORIGIN <= ACCU_cop1_zero_live_BYTES &&
               sizeof PRA_REPORT <= ACCU_probe_packet_BYTES &&
               sizeof(struct accu_result) == 16 &&
               sizeof(struct pra_row) == 148 && offsetof(struct pra_report, rows) == 148,
               "PI admission workspace and packet ABI");

static uint32_t pra_cause(void)
{
    uint32_t cause;
    __asm__ volatile("mfc0 %0,$13" : "=r"(cause));
    return cause;
}

static void pra_restore(void)
{
    *mi_mask = MI_MASK_CLEAR_PI;
    prc_restore();
    /* Restore the unrelated MI enables, leaving the original PI enable
       to the guarded PI cleanup. Pending device latches are preserved. */
    uint32_t restore = 0;
    for (unsigned bit = 0; bit < 6; ++bit) {
        if (bit != 4)
            restore |= 1u << (2 * bit + ((pra_saved_mi_mask >> bit) & 1));
    }
    *mi_mask = restore;
}

static void pra_capture(struct accu_result *result)
{
    struct pra_report *const p = &PRA_REPORT;
    const unsigned id = p->header.parameter ? PRC_ID : PRA_ID;
    prc_capture_report(result, &p->header, id,
                       offsetof(struct pra_report, rows) + p->header.count * sizeof p->rows[0]);
}

static void pra_patch(const uint32_t *site, uint32_t instruction)
{
    accu_install_code((void *)prc_pc(site), &instruction, sizeof instruction);
}

static uint32_t pra_branch(const uint32_t *site, const uint32_t *target)
{
    const unsigned offset = (prc_pc(target) - prc_pc(site) - 4) / 4;
    return 0x10000000u | (uint16_t)offset;
}

static bool pra_configure(struct prc_header *header, uint32_t *origin)
{
    if (!prc_configure(header) || !accu_rdp_entry_phase(origin))
        return false;
    pra_saved_mi_mask = *mi_mask;
    accu_on_cleanup(pra_restore);
    *mi_mask = 0x555;
    *mi_mask = MI_MASK_SET_PI;

    /* Extend the I-cache warm interval and redirect preparation without
       moving the WR_LEN/RD_LEN store, delay runway or CPU load. */
    const unsigned size = (uintptr_t)prc_end - (uintptr_t)prc_image;
    pra_patch(prca_warm_size, (*prca_warm_size & 0xffff0000u) | size);
    pra_patch(prca_setup_slot, pra_branch(prca_setup_slot, prca_setup));
    return *mi_mask == MI_PI;
}

static void pra_irq_observer(bool cause)
{
    pra_patch(prca_irq_read, *(cause ? prca_cause_read : prca_irq_read));
    pra_patch(prca_irq_mask, *(cause ? prca_cause_mask : prca_irq_mask));
}

/* The Count halves recover the actual issue spacing independently
   of LW completion (VR4300 User's Manual §6.3.3). */
static uint32_t pra_opening(const struct prc_trace *t)
{
    return 2 * (t->tap[2] - t->offer[2]) + (t->tap[1] - t->tap[0]) - (t->offer[1] - t->offer[0]);
}

/* The 3/5-clock triplet recovers the half of its last Count stamp
   relative to the quiet DPC origin (VR4300 UM §6.3.3). Unsigned
   subtraction retains the phase across a Count rollover. */
static unsigned pra_phase(const uint32_t *stamps, uint32_t origin)
{
    return 2 * ((stamps[2] - origin) % 3) + (stamps[1] - stamps[0]) - 1;
}

static void pra_visit(struct pra_report *p, struct pra_row *row)
{
    struct prc_row *const r = &row->sample;
    const uintptr_t source = prc_sources[r->site];
    const uint32_t cart = r->mode == PRC_WR ? CART_ROM : PI_PROBE_SINK;
    const bool cause = r->irq_only == PRA_CAUSE;
    const uint32_t mask = cause ? PRA_IP2 : MI_PI;

    if (!prc_prepare_offer(r, source, cart))
        return;
    if (pra_cause() & PRA_IP2) {
        r->flags = PRC_SETUP;
        return;
    }
    pra_patch(prca_hot_slot, row->access == PRA_HIT ? *prca_preload : *prca_hot_slot);
    pra_patch(prca_alias, row->access == PRA_WORD ? *prca_alias : *prca_alias & ~0x2000u);
    pra_irq_observer(cause);
    PRA_WORK_ORIGIN = p->origin;
    PRC_WORK = (struct prc_trace){
        .pad = prc_pc(prc_pad_end) - 4 * r->delay, .phase = r->visit, .irq_only = r->irq_only,
    };
    if (!prc_run_worker(r)) {
        r->flags = PRC_DEVICE;
        return;
    }

    r->flags = prc_check(r, source, &p->header, p->origin, mask);
    row->cause = pra_cause();
    const unsigned length = r->mode == PRC_SHAM ? 0 : 8;
    if (!!(row->cause & PRA_IP2) != !!length || r->dram != source + length || r->cart != cart + length)
        r->flags |= PRC_DEVICE;
    *PI_STATUS = PI_ACK;
    if ((*PI_STATUS & 15u) || (*mi_pending & MI_PI) || (pra_cause() & PRA_IP2))
        r->flags |= PRC_DEVICE;

    if (!r->irq_only)
        row->opening = pra_opening(&r->trace);
}

static void pra_cell(struct pra_row *row, unsigned slot, unsigned visit, bool full)
{
    const unsigned same = full ? sizeof pra_pads : sizeof pra_compact;
    const unsigned other = full ? sizeof pra_controls : 1;
    const unsigned loads = PRA_ACCESSES * (same + other);
    const unsigned group = slot / PRC_MODES;
    struct prc_row *const r = &row->sample;
    *row = (struct pra_row){.sample = {.visit = visit, .mode = slot % PRC_MODES}};
    if (group >= loads) {
        const unsigned irq = group - loads;
        r->site = irq % PRA_SITES;
        r->irq_only = PRA_MI + irq / PRA_SITES;
    } else {
        unsigned pad = group / PRA_ACCESSES;
        row->access = group % PRA_ACCESSES;
        if (pad >= same) {
            r->site = 1;
            pad -= same;
        }
        r->delay = (r->site ? pra_controls : full ? pra_pads : pra_compact)[pad];
    }
}

static void pra_grade_loads(struct accu_result *result, const struct pra_row *group, uint32_t origin)
{
    const struct prc_row *const rd = &group[1].sample;
    const struct prc_row *const sham = &group[rd->visit ? 2 : 0].sample;
    const struct prc_row *const wr = &group[rd->visit ? 0 : 2].sample;
    const unsigned access = group[1].access;
    const int rd_delta = (int)rd->clocks - (int)sham->clocks;
    const int wr_delta = (int)wr->clocks - (int)sham->clocks;

    /* SysAD synchronization and critical-doubleword return permit
       phase-dependent miss timings (VR4300 UM §11.3.2). Both halves
       of each three-clock idle response residue agree on console. */
    const unsigned phase = pra_phase(rd->trace.tap, origin);
    const unsigned residue = phase % 3;
    const int idle = access == PRA_WORD ? 36 - (residue == 1) :
                     access == PRA_REFILL ? 37 + (residue == 0) : 4;

    /* In the measured collision window the dependent return follows
       the PI offer. An other-page source moves that return 15 clocks
       later. Once the gate opens late enough, the idle path dominates. */
    const unsigned launch = pra_phase(rd->trace.offer, origin);
    const int blocked = 65 + 15 * (int)rd->site + (access == PRA_REFILL ? 1 + (int)launch : 0)
                        - (int)group[1].opening;
    const int outbound = access != PRA_HIT && blocked > idle ? blocked : idle;
    accu_timing_check(result, sham->clocks, idle, idle);
    accu_timing_check(result, rd->clocks, outbound, outbound);
    accu_timing_check(result, wr->clocks, idle, idle);
    accu_timing_check(result, rd_delta, outbound - idle, outbound - idle);
    accu_timing_check(result, wr_delta, 0, 0);
}

static void pra_grade_irq(struct accu_result *result, const struct prc_row *r)
{
    if (r->mode == PRC_SHAM)
        return;
    const struct prc_trace *const t = &r->trace;
    /* Polling gives an outer Count interval. Report both endpoints in
       CPU clocks so IRQ and load checks use the same verdict units. */
    const int32_t last_clear = t->irq[0] - t->offer[3];
    const int32_t first_set = t->irq[1] - t->offer[2];
    const int center = 146 + (r->mode == PRC_RD ? 4 : 0) + 4 * r->site;
    const int lo = r->irq_only == PRA_CAUSE ? center - 6 : 128;
    const int hi = r->irq_only == PRA_CAUSE ? center + 6 : 176;
    accu_timing_check(result, 2 * last_clear, 2 * lo, 2 * hi);
    accu_timing_check(result, 2 * first_set, 2 * lo, 2 * hi);
}

static void pra_grade(struct accu_result *result, struct pra_report *p)
{
    struct prc_header *const h = &p->header;
    for (unsigned i = 0; i < h->count; i += PRC_MODES) {
        struct pra_row *const group = &p->rows[i];
        int32_t lo = 0, hi = INT32_MAX;
        for (unsigned j = 0; j < PRC_MODES; ++j) {
            const struct prc_trace *const t = &group[j].sample.trace;
            const int32_t first = t->offer[2] - t->edge[1];
            const int32_t last = t->offer[3] - t->edge[0];
            if (first > lo)
                lo = first;
            if (last < hi)
                hi = last;
            if (!group[j].sample.irq_only &&
                (group[j].opening != 15 + group[j].sample.delay ||
                 pra_phase(t->tap, p->origin) != (group[j].sample.visit + group[j].opening) % 6))
                group[j].sample.flags |= PRC_PHASE_ERROR;
        }
        if (lo > hi)
            group[0].sample.flags |= PRC_PHASE_ERROR;
        for (unsigned j = 0; j < PRC_MODES; ++j)
            h->flags |= group[j].sample.flags;
    }
    accu_exact(result, h->flags, 0);
    if (h->flags)
        return;
    accu_exact(&p->load_timing, 0, 0);
    accu_exact(&p->irq_timing, 0, 0);
    for (unsigned i = 0; i < h->count; i += PRC_MODES) {
        const struct pra_row *const group = &p->rows[i];
        if (!group->sample.irq_only) {
            pra_grade_loads(&p->load_timing, group, p->origin);
        } else {
            for (unsigned j = 0; j < PRC_MODES; ++j)
                pra_grade_irq(&p->irq_timing, &group[j].sample);
        }
    }
    *result = p->load_timing;
    accu_timing_check(result, (int32_t)p->irq_timing.value,
                      (int32_t)p->irq_timing.lower, (int32_t)p->irq_timing.upper);
}

static void prc_admission_run(struct accu_result *result, unsigned argument)
{
    if (!claim_pi_probe(result))
        return;

    const unsigned ages = argument ? sizeof pra_pads + sizeof pra_controls : sizeof pra_compact + 1;
    const unsigned cells = PRC_MODES * (PRA_ACCESSES * ages + PRA_IRQ_GROUPS);
    const unsigned start = TICKS_READ();
    struct pra_report *const p = &PRA_REPORT;
    struct prc_header *const h = &p->header;
    *h = prc_header(argument, PRC_VISITS * cells, sizeof(struct pra_row));
    h->magic = 0x50524332; /* PRC2 */
    h->version = 2;
    p->origin = 0;
    p->load_timing = p->irq_timing = (struct accu_result){0};
    accu_after_cleanup(pra_capture);
    if (!pra_configure(h, &p->origin)) {
        h->flags = PRC_SETUP;
        goto finish;
    }

    for (unsigned pass = 0; pass < PRC_VISITS; ++pass) {
        const unsigned visit = pass ^ (argument == PRA_REVERSE);
        for (unsigned i = 0; i < cells; ++i) {
            const unsigned slot = visit ? cells - 1 - i : i;
            struct pra_row *const r = &p->rows[h->count++];
            pra_cell(r, slot, visit, argument != 0);
            pra_visit(p, r);
            h->flags |= r->sample.flags;
            if (r->sample.flags & (PRC_SETUP | PRC_DEVICE))
                goto finish;
        }
    }
finish:
    h->final_ri = *prc_refresh;
    p->elapsed = TICKS_READ() - start;
    if (h->count != h->expected || ((h->initial_ri ^ h->final_ri) & ~PRC_BANK))
        h->flags |= PRC_SETUP;
    if (h->flags)
        accu_exact(result, h->flags, 0);
    else
        pra_grade(result, p);
}

static void pra_default(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    prc_admission_run(result, 0);
}
