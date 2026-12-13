#define DH_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.12.rdram_dpc_handoff")))
#define DH_DATA __attribute__((section(".rodata.accu64.after_scopes.final.12.rdram_dpc_handoff")))

enum {
    DH_MAGIC = 0x44535633, /* DSV3 */
    DH_SHARED = 1, DH_CURRENT = 2, DH_SP_CLOCK = 4,
    DH_CLOCK_SLOT = 25, DH_CENTER = 200,
};
static const uint8_t dh_gates[] DH_DATA = {196, 198, 199, 200, 201, 202, 204};
static const uint8_t dh_local_gates[] DH_DATA = {192, 198, 200, 202};
static const uint8_t dh_cut[][2] DH_DATA = {
    {DIP_LOCAL_TAG, 12}, {DIP_LOCAL_TAG, 20}, {DIP_LOCAL_TAG, 28}, {DIP_LOCAL_TAG, 36},
    {DIP_LOCAL_BUSY, 20}, {DIP_LOCAL_BUSY, 28}, {DIP_LOCAL_DRAM, 20},
};
static const int8_t dh_stores[] DH_DATA = {-4, 6, 16};
static const int8_t dh_center_stores[] DH_DATA = {10, 20};
static const uint8_t dh_current[] DH_DATA = {204, 210, 216, 224};
static const uint8_t dh_sp_clock[] DH_DATA = {188, 204, 212, 220, 228};
enum {
    DH_GATES = sizeof dh_gates,
    DH_LOCALS = sizeof dh_local_gates,
    DH_LOCAL_CUTS = sizeof dh_cut / sizeof *dh_cut,
    DH_STORES = sizeof dh_stores,
    DH_EXTRA = sizeof dh_center_stores + 2,
    DH_ROWS = VISITS * 2 * (
        (DH_GATES + 1) * 2 * 3 + 2 * (2 * 4 + 1) +
        2 * (4 * (DH_GATES * DH_STORES + DH_EXTRA) + 2 * DH_LOCALS * DH_LOCAL_CUTS +
             2 * (3 * DH_STORES + 1) + 2 * (sizeof dh_current + sizeof dh_sp_clock))),
};
_Static_assert((unsigned)DH_ROWS <= (unsigned)DR_ROWS, "DSV3 report fits the DSV2 mailbox workspace");
_Static_assert(DP_OFFSET + DS_TAG_BYTES + 4 < CPU_OFFSET && CPU_OFFSET + 4 < SP_OFFSET &&
               DIP_SHAM_OFFSET + 4 <= 0x800, "Shared page command, probe and SP words must be disjoint");

static DH_CODE void dh_sample(struct dip_key key, unsigned kind, unsigned clients, unsigned direction,
                              unsigned detail)
{
#define DSV_HANDOFF
#include "rdram_dpc_first_visit.inc"
#undef DSV_HANDOFF
}

static DH_CODE void dh_visit(struct dip_key key, unsigned kind, unsigned clients, unsigned direction,
                             unsigned detail)
{
    ds.completed = 0;
    memset(&ds.rows[0], 0, sizeof ds.rows[0]);
    dh_sample(key, kind, clients, direction, detail);
    const struct ds_row *const sampled = &ds.rows[0];
    const struct cross_row *const r = &sampled->cross;
    const bool tagged = kind <= DS_STORE_SHAM;
    const bool source_store = kind == DS_LITERAL && dip_write(key.observer);
    dr.rows[dr.completed++] = (struct dr_row){
        .key = r->key, .kind = kind, .clients = clients, .direction = direction, .reserved = detail,
        .flags = r->flags, .epoch = r->epoch, .release = r->release, .start = r->start, .end = r->end,
        .tap = kind == DS_LATE ? sampled->late_write : r->tap,
        .dpc_done = r->dpc_done, .sp_done = r->sp_done, .demand = r->demand, .beam = r->beam,
        .ri_before = r->ri_before, .ri_after = r->ri_after,
        .tap_value = r->tap_value, .local_value = r->local_value,
        .sp_status = r->sp_status, .sp_dram = r->sp_dram, .sp_len = r->sp_len, .tag_hi = r->tag_hi,
        .dp_current = r->dp_current, .dp_status = r->dp_status, .mi = r->mi, .ack = r->ack,
        .witness = tagged ? sampled->color : source_store ? r->source_word : r->tag_lo,
        .backing = tagged ? sampled->backing : source_store ? r->sham_word : r->dp_end,
    };
    dr.flags |= ds.flags;
}

static DH_CODE void dh_page(struct dip_key key, bool outer)
{
    const unsigned clients = outer ? 4 : 3;
    key.observer = DIP_CPU_TAG; /* Register-only CPU slot. */
    key.cut = key.gate;
    for (unsigned p = 0; p < 2 && !dr.flags; ++p) {
        key.probe = ordered(p, 2, key.visit);
        for (unsigned c = 0; c < clients && !dr.flags; ++c)
            dh_visit(key, DS_PAGE, ordered(c, clients, key.visit), 0, 0);
    }
    if (outer && !dr.flags) {
        key.observer = DIP_CPU_STATUS;
        key.cut = key.gate == 120 ? 176 : 250;
        dh_visit(key, DS_LITERAL, DS_BOTH, 0, 0);
    }
}

static DH_CODE void dh_command(struct dip_key key, unsigned placement)
{
    const unsigned stores = DH_STORES + (key.gate == DH_CENTER ? sizeof dh_center_stores : 0);
    const unsigned visits = stores + (key.gate == DH_CENTER ? 2 : 0);
    for (unsigned c = 0; c < 2 && !dr.flags; ++c) {
        const unsigned clients = ordered(c, 2, key.visit);
        for (unsigned d = 0; d < 2 && !dr.flags; ++d) {
            const unsigned direction = ordered(d, 2, key.visit);
            for (unsigned i = 0; i < visits && !dr.flags; ++i) {
                const unsigned j = ordered(i, visits, key.visit);
                const unsigned kind = j < stores ? DS_COMMAND : j == stores ? DS_STORE_SHAM : DS_LATE;
                key.observer = kind == DS_LATE ? DIP_CPU_TAG : DIP_SHAM;
                key.cut = (int)key.gate + (j < DH_STORES ? dh_stores[j] :
                           j < stores ? dh_center_stores[j - DH_STORES] : dh_stores[1]);
                dh_visit(key, kind, clients, direction, placement);
            }
        }
    }
}

static DH_CODE void dh_source_and_local(struct dip_key key, unsigned placement)
{
    const unsigned stores = DH_STORES + (key.gate == DH_CENTER);
    for (unsigned c = 0; c < 2 && !dr.flags; ++c) {
        const unsigned clients = ordered(c, 2, key.visit) ? DS_SP_ONLY : DS_BOTH;
        for (unsigned i = 0; i < DH_LOCAL_CUTS && !dr.flags; ++i) {
            const unsigned j = ordered(i, DH_LOCAL_CUTS, key.visit);
            key.observer = dh_cut[j][0];
            key.cut = dh_cut[j][1];
            dh_visit(key, DS_LITERAL, clients, 0, placement);
        }
        if (key.gate == 192)
            continue;
        for (unsigned i = 0; i < stores && !dr.flags; ++i) {
            const unsigned j = ordered(i, stores, key.visit);
            key.observer = j < DH_STORES ? DIP_SOURCE : DIP_SHAM;
            key.cut = (int)key.gate + dh_stores[j < DH_STORES ? j : 1];
            dh_visit(key, DS_LITERAL, clients, 0, placement);
        }
    }
}

static DH_CODE void dh_clock_bridge(struct dip_key key, unsigned placement)
{
    key.gate = DH_CENTER;
    key.observer = DIP_CPU_STATUS; /* Same installed CPU LW slot for both MMIO addresses. */
    for (unsigned c = 0; c < 2 && !dr.flags; ++c) {
        const bool solo = ordered(c, 2, key.visit);
        for (unsigned i = 0; i < sizeof dh_current && !dr.flags; ++i) {
            key.cut = dh_current[ordered(i, sizeof dh_current, key.visit)];
            dh_visit(key, DS_LITERAL, solo ? DS_DP_ONLY : DS_BOTH, 0, placement | DH_CURRENT);
        }
        for (unsigned i = 0; i < sizeof dh_sp_clock && !dr.flags; ++i) {
            key.cut = dh_sp_clock[ordered(i, sizeof dh_sp_clock, key.visit)];
            dh_visit(key, DS_LITERAL, solo ? DS_SP_ONLY : DS_BOTH, 0, placement | DH_SP_CLOCK);
        }
    }
}

static DH_CODE void dh_matrix(unsigned visit, unsigned swap)
{
    struct dip_key key = {.visit = visit, .swap = swap, .probe = swap, .delay = DS_DELAY};
    for (unsigned i = 0; i < DH_GATES && !dr.flags; ++i) {
        key.gate = dh_gates[ordered(i, DH_GATES, visit)];
        dh_page(key, false);
    }
    key.gate = 192;
    if (!dr.flags)
        dh_page(key, false);
    for (unsigned i = 0; i < 2 && !dr.flags; ++i) {
        key.gate = ordered(i, 2, visit) ? 276 : 120;
        dh_page(key, true);
    }
    for (unsigned p = 0; p < 2 && !dr.flags; ++p) {
        const unsigned placement = ordered(p, 2, visit);
        for (unsigned g = 0; g < DH_GATES && !dr.flags; ++g) {
            key.gate = dh_gates[ordered(g, DH_GATES, visit)];
            dh_command(key, placement);
        }
        for (unsigned g = 0; g < DH_LOCALS && !dr.flags; ++g) {
            key.gate = dh_local_gates[ordered(g, DH_LOCALS, visit)];
            dh_source_and_local(key, placement);
        }
        if (!dr.flags)
            dh_clock_bridge(key, placement);
    }
}

DH_CODE void accu_rdram_dpc_handoff(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC || get_memory_size() != 0x800000) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_rdp_sp_video(result))
        return;
    prepare_video();
    const size_t bytes = offsetof(struct dr_report, rows) + DH_ROWS * sizeof(struct dr_row);
    memset(&dr, 0, bytes);
    dr.magic = DH_MAGIC;
    dr.version = 1;
    dr.count = DH_ROWS;
    dr.stride = sizeof(struct dr_row);
    dr.owner = INC_OLD_LIST;
    dr.line = LINE;
    dr.h = vi[9];
    dr.v = vi[10];
    dr.control = ds.control = vi[0];
    dr.code = (uintptr_t)ACCU_SCRATCH(grant_inc_code);
    dr.rsp_offer = 4 * (accu_first_rsp_offer - accu_first_rsp);
    dr.rsp_tap = 4 * (accu_first_rsp_read - accu_first_rsp);
    const uintptr_t extra = dr.code + 4 * (accu_row_inc_end - accu_row_cpu);
    dr.cpu_tap = extra + 4 * (accu_cross_access - accu_cross_extra);
    dr.cpu_start = extra + 4 * (accu_cross_start - accu_cross_extra);
    dr.cpu_end = extra + 4 * (accu_cross_end - accu_cross_extra);
    dr.cpu_demand = dr.code + 4 * (accu_row_cpu_load - accu_row_cpu);
    dr.color_image = COMMAND_COLOR_IMAGE;
    ds.flags = 0;
    if (!cross_install() || REG(0xa4500004u) || REG(0xa450000cu) & 0xc0000000u ||
        ((REG(0xa4600010u) | REG(0xa4800018u)) & 3) || *mi & (MI_SP | MI_DP)) {
        dr.flags = BAD_SETUP;
    } else {
        C0_WRITE_STATUS(C0_STATUS() & ~1u);
        dp[3] = 0x15;
        seed_row_history(ARENA, 0);
        seed_row_history(RHG_NEAR, 1);
        REG(0xa0000000u | RHG_CLEAN_PRIME) = PRIME;
        REG(0xa0000000u | DIP_PRIMER) = PRIME;
        REG(0xa0000000u | (DIP_PRIMER + 4)) = OLD;
        for (unsigned i = 0; i < (unsigned)(accu_first_rsp_end - accu_first_rsp); ++i)
            imem[i] = accu_first_rsp[i];
        fence();
        struct row settle;
        if (!align_beam(&settle))
            dr.flags |= BAD_BEAM;
        for (unsigned v = 0; v < VISITS && !dr.flags; ++v)
            for (unsigned s = 0; s < 2 && !dr.flags; ++s)
                dh_matrix(v, ordered(s, 2, v));
    }
    sp[4] = SP_WSTATUS_CLEAR_SIG3;
    fence();
    if (dr.completed != dr.count)
        dr.flags |= BAD_SETUP;
    const uint32_t flags = dr.flags;
    void *const packet = ACCU_SCRATCH(probe_packet);
    memmove(packet, &dr, bytes);
    data_cache_hit_writeback(packet, bytes);
    accu_probe_capture(ACCU_RDP_MAPPED_SP_PHASE, packet, bytes);
    accu_exact(result, flags, 0);
}
