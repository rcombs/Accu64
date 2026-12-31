/* Compare one isolated read with a device completion launched by the
   fixed PTM1 worker. VR4300 UM §§4.6.5, 6.3.3 and 12.6.8. */
enum {
    MIE_PI_ID = 4095, MIE_TIMING_ID = 4096, MIE_SP_ID = 4097,
    MIE_MAGIC = 0x4d494531, /* MIE1 */
    MIE_INTR = PTM_MI, MIE_STATUS = PTM_STATUS, MIE_VERSION = PTM_PORTS,
    MIE_SP_IRQ = 1, MIE_RSP_ENTRY = 0xc00, MIE_RSP_NOPS = 128,
    MIE_RSP_END = MIE_RSP_ENTRY + 4 * (MIE_RSP_NOPS + 1),
    MIE_EDGE_AGES = 16, MIE_TIMING_AGES = 11,
    MIE_MAX_ROWS = MIE_EDGE_AGES * PTM_PHASES * 3,
};
enum { MIE_PI_EDGE, MIE_TIMING, MIE_SP_EDGE };
static const int8_t mie_edge_compact[] = {-9, -8, -7, -1, 0, 1};
static const int8_t mie_timing_compact[] = {-2, -1, 0, 1, 2};

struct mie_packet {
    struct ptm_header header;
    uint32_t mode, mask, pending, version, saved_status, sp_initial, sp_pc, sp_final;
    struct ptm_row rows[MIE_MAX_ROWS];
};
#define MIE_PACKET (*(struct mie_packet *)ACCU_SCRATCH(probe_packet))

extern const uint32_t ptm_use[], ptm_port_base[], mie_version_read[], mie_sp_base[], mie_sp_start[];

_Static_assert(sizeof MIE_PACKET + 64 <= ACCU_probe_packet_BYTES &&
               offsetof(struct mie_packet, rows) == 120 && MIE_RSP_END < 0x1000 &&
               4 * MIE_TIMING_AGES <= 3 * MIE_EDGE_AGES,
               "MIE1 packet and SP program");

static volatile uint32_t *const mie_pc = (void *)0xa4080000;
static volatile uint32_t *const mie_sp_status = (void *)0xa4040010;
static volatile uint32_t *const mie_rsp = (void *)(0xa4001000 + MIE_RSP_ENTRY);

static void mie_patch(const uint32_t *site, uint32_t op)
{
    accu_install_code((void *)(uintptr_t)ptm_pc(site), &op, sizeof op);
}

static void mie_sp_restore(void)
{
    const struct mie_packet *const p = &MIE_PACKET;
    accu_probe_restore_sp_video();
    uint32_t command = 0;
    for (unsigned i = 0; i < 6; ++i)
        command |= (p->mask & (1u << i) ? 2u : 1u) << (2 * i);
    *mi_mask = command;
    status_write(p->saved_status);
}

static bool mie_sp_prepare(struct accu_result *result, struct mie_packet *p)
{
    p->mask = *mi_mask;
    p->pending = *mi;
    p->saved_status = C0_STATUS();
    p->sp_initial = *sp;
    p->sp_pc = *mie_pc;
    status_write((p->saved_status & ~0xff01u) | IP2);
    if (!accu_probe_claim_sp_video(result)) {
        status_write(p->saved_status);
        return false;
    }
    accu_on_cleanup(mie_sp_restore);
    *mi_mask = 0x556; /* Enable only SP during the independent BREAK treatment. */
    vi[3] = 0x3ff; /* Park the VI comparator before crossing the empty field. */

    if (!accu_probe_quiet_ntsc_video() || !accu_rdp_entry_phase(&p->header.origin))
        return false;
    const uint32_t pending = *mi;
    if ((pending & MIE_SP_IRQ) || *mi_mask != MIE_SP_IRQ)
        return false;
    p->pending = pending;
    p->header.vi_control = vi[0];
    p->header.h_start = vi[9];
    p->header.current = vi[4];
    p->header.ri_before = *ri;

    /* The SP executes only NOPs and BREAK. No DMA, DMEM or GPR changes
       participate in the source publication control. */
    for (unsigned i = 0; i < MIE_RSP_NOPS; ++i)
        mie_rsp[i] = 0;
    mie_rsp[MIE_RSP_NOPS] = 0xd;
    __asm__ volatile("sync" ::: "memory");
    for (unsigned i = 0; i < MIE_RSP_NOPS; ++i)
        if (mie_rsp[i] != 0)
            return false;
    return mie_rsp[MIE_RSP_NOPS] == 0xd;
}

static void mie_sp_visit(const struct ptm_header *h, struct ptm_row *r, const uint32_t *instruction)
{
    *mie_sp_status = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_BROKE |
                     SP_WSTATUS_CLEAR_INTR | SP_WSTATUS_SET_INTR_BREAK;
    *mie_pc = MIE_RSP_ENTRY;
    __asm__ volatile("sync" ::: "memory");
    if ((*mi & MIE_SP_IRQ) || (cause_read() & IP2) ||
        (*sp & (SP_STATUS_HALTED | SP_STATUS_BROKE)) != SP_STATUS_HALTED) {
        r->flags |= BAD_SETUP;
        return;
    }

    ptm_observe(h, r, instruction, SP_WSTATUS_CLEAR_HALT, 0);
    r->status = *sp;
    r->cart = *mie_pc;
    r->mi = *mi;
    r->cause = cause_read();
    const unsigned done = SP_STATUS_HALTED | SP_STATUS_BROKE;
    if ((r->status & done) != done || !(r->mi & MIE_SP_IRQ) || !(r->cause & IP2) ||
        r->cart != MIE_RSP_END)
        r->flags |= BAD_IRQ;
    *mie_sp_status = SP_WSTATUS_CLEAR_INTR;
    __asm__ volatile("sync" ::: "memory");
    if ((*mi & MIE_SP_IRQ) || (cause_read() & IP2))
        r->flags |= BAD_ACK;
}

#include "pi_mi_intr_edge_grade.h"

static unsigned mie_ages(unsigned mode, bool compact)
{
    if (mode == MIE_TIMING)
        return compact ? LEN(mie_timing_compact) : MIE_TIMING_AGES;
    return compact ? LEN(mie_edge_compact) : MIE_EDGE_AGES;
}

static void mie_schedule(struct ptm_row *r, unsigned mode, unsigned slot, bool compact)
{
    const unsigned arms = mode == MIE_TIMING ? 4 : 3;
    const unsigned age = slot / arms % mie_ages(mode, compact);
    const unsigned phase = slot / arms / mie_ages(mode, compact);
    const unsigned arm = slot % arms;
    r->clock.tap_address = phase;
    r->lead = PTM_PHASE_LEAD;
    r->bytes = mode == MIE_SP_EDGE ? 0 : BOUNDARY;
    r->port = arm == 0 ? MIE_INTR : arm == 1 ? MIE_VERSION :
              mode == MIE_TIMING ? (arm == 2 ? MIE_INTR : MIE_VERSION) : MIE_STATUS;
    r->visit = mode == MIE_TIMING && arm >= 2;
    const int offset = mode == MIE_TIMING ? (compact ? mie_timing_compact[age] : (int)age - 5) :
                                            (compact ? mie_edge_compact[age] : (int)age - 10);
    r->clocks = mie_first_set(phase, MIE_INTR, mode == MIE_SP_EDGE) + offset;
}

static void mie_check_values(const struct mie_packet *p, struct ptm_row *r)
{
    const bool rsp = p->mode == MIE_SP_EDGE;
    const uint32_t bit = rsp ? MIE_SP_IRQ : MI_PI;
    if (*mi_mask != bit || (C0_STATUS() & 1) || vi[0] || vi[9])
        r->flags |= BAD_SETUP;
    r->flags |= mie_value_flags(p, r);
}

static void mie_finish(struct accu_result *result)
{
    struct mie_packet *const p = &MIE_PACKET;
    struct ptm_header *const h = &p->header;
    h->elapsed = TICKS_READ() - h->elapsed;
    if (result->kind != ACCU_FAULT && result->kind != ACCU_SKIPPED) {
        p->sp_final = *sp;
        const unsigned bit = p->mode == MIE_SP_EDGE ? MIE_SP_IRQ : MI_PI;
        if (*mi_mask != p->mask || ((*mi ^ p->pending) & bit) ||
            (p->mode == MIE_SP_EDGE && (p->sp_initial != p->sp_final || *mie_pc != p->sp_pc)))
            h->flags |= BAD_ACK;
        if (h->complete != h->expected)
            h->flags |= BAD_SETUP;
        if (!h->flags) {
            accu_exact(result, 0, 0);
            mie_score(result, p);
        } else {
            accu_exact(result, h->flags, 0);
        }
    }
    const unsigned ids[] = {MIE_PI_ID, MIE_TIMING_ID, MIE_SP_ID};
    accu_probe_capture(ids[p->mode], p, offsetof(struct mie_packet, rows) +
                       h->complete * sizeof p->rows[0]);
}

static void mie_run(struct accu_result *result, unsigned mode)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    struct mie_packet *const p = &MIE_PACKET;
    struct ptm_header *const h = &p->header;
    const unsigned profile = accu_test_argument();
    const unsigned arms = mode == MIE_TIMING ? 4 : 3;
    const unsigned expected = mie_ages(mode, !profile) * PTM_PHASES * arms;
    const uint32_t start = TICKS_READ();
    const bool rsp = mode == MIE_SP_EDGE;
    uint32_t asset = 0;
    bool ready;
    if (rsp) {
        *h = (struct ptm_header){.expected = expected, .profile = profile,
            .offer_pc = ptm_pc(ptm_offer), .sample_pc = ptm_pc(ptm_sample)};
        ready = mie_sp_prepare(result, p);
    } else {
        ready = ptm_configure(h, expected, profile, &asset);
        p->mask = WORKSPACE.saved.mask;
        p->pending = *mi;
        p->sp_initial = *sp;
    }
    h->magic = MIE_MAGIC;
    h->version = 1;
    h->stride = sizeof p->rows[0];
    h->elapsed = start;
    p->mode = mode;
    p->version = *(volatile const uint32_t *)0xa4300004u;
    accu_after_cleanup(mie_finish);
    if (!ready || p->version != 0x02020102u) {
        h->flags = BAD_SETUP;
        return;
    }

    accu_install_code(CODE, ptm_image, PTM_CODE_BYTES);
    if (rsp) {
        mie_patch(ptm_port_base, *mie_sp_base);
        mie_patch(ptm_offer, *mie_sp_start);
    }
    for (unsigned i = 0; i < expected; ++i) {
        struct ptm_row *const r = &p->rows[h->complete++];
        *r = (struct ptm_row){0};
        mie_schedule(r, mode, profile == 2 ? expected - 1 - i : i, !profile);
        const uint32_t *const sample = r->port == MIE_STATUS ? ptm_status :
                                      r->port == MIE_VERSION ? mie_version_read : ptm_sample;
        mie_patch(ptm_use, r->visit ? *ptm_use : 0);
        if (rsp)
            mie_sp_visit(h, r, sample);
        else
            ptm_visit_read(h, r, asset, 0, sample);
        mie_check_values(p, r);
        h->flags |= r->flags;
        if (r->flags & (BAD_SETUP | BAD_IRQ | BAD_ACK))
            break;
    }
    h->ri_after = *ri;
    if (!(h->ri_after & PRD_REFRESH))
        h->flags |= BAD_PHASE;
}

static void mie_pi(struct accu_result *r) { mie_run(r, MIE_PI_EDGE); }
static void mie_timing(struct accu_result *r) { mie_run(r, MIE_TIMING); }
static void mie_sp(struct accu_result *r) { mie_run(r, MIE_SP_EDGE); }

static const struct accu_parameter_range mie_ranges[] = {
    {1, 2, 1, "MIE1 expanded one-clock sweep in reciprocal orders"},
};
static const struct accu_parameters mie_parameters = {.ranges = mie_ranges, .range_count = LEN(mie_ranges)};
const struct accu_test_meta accu_meta_4095 = {.parameters = &mie_parameters};
const struct accu_test_meta accu_meta_4096 = {.parameters = &mie_parameters};
const struct accu_test_meta accu_meta_4097 = {.parameters = &mie_parameters};
