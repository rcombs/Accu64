#define DA_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.13.rdram_dpc_aperture")))
#define DA_DATA __attribute__((section(".rodata.accu64.after_scopes.final.13.rdram_dpc_aperture")))

enum {
    DA_MAGIC = 0x44535634, /* DSV4 */
    DA_ADJACENT = 8, DA_BARE_STORE = 16, DA_SHAM = 32,
    DA_SHAM_WORD = INC_THIRD + 0x6d0,
};
static const uint8_t da_current[] DA_DATA = {214, 218, 222, 223, 224, 225, 226, 228, 230, 232, 234, 238, 242};
static const uint8_t da_register[] DA_DATA = {218, 224, 236};
static const uint8_t da_stores[] DA_DATA = {196, 204, 206, 210, 212, 214, 216, 218, 220, 222};
static const uint8_t da_phase[] DA_DATA = {200, 212, 224, 240};
static const uint8_t da_markers[] DA_DATA = {192, 208, 220};
static const uint8_t da_late_markers[] DA_DATA = {220, 226, 230};
static const uint8_t da_local[][2] DA_DATA = {
    {DIP_LOCAL_TAG, 12}, {DIP_LOCAL_TAG, 20}, {DIP_LOCAL_TAG, 28},
    {DIP_LOCAL_BUSY, 20}, {DIP_LOCAL_DRAM, 20}, {DIP_LOCAL_END, 20},
};
enum {
    DA_LOCAL_CUTS = sizeof da_local / sizeof *da_local,
    DA_ROWS = VISITS * 2 * 2 * (
        2 * (2 * (sizeof da_stores + 1) + 1) * 2 +
        2 * (2 * sizeof da_current + sizeof da_register) +
        sizeof da_phase * 2 * (DA_LOCAL_CUTS + sizeof da_markers) + 2 * 2),
};
_Static_assert(sizeof da_markers == sizeof da_late_markers && (unsigned)DA_ROWS <= (unsigned)DR_ROWS &&
               DA_SHAM_WORD + 4 < INC_THIRD + 0x800 &&
               DA_SHAM_WORD - 4 > DIP_PRIMER + 8 &&
               DA_SHAM_WORD - 4 > INC_OLD_LIST + INC_OLD_BYTES,
               "DSV4 report and unrelated write guard must fit their reserved storage");

extern const uint32_t accu_cross_tap_sync[], accu_cross_tap_close[];

static DA_CODE void da_stage_cpu(unsigned detail)
{
    uint32_t *const code = (void *)ACCU_SCRATCH(grant_inc_code);
    uint32_t *const extra = code + (accu_row_inc_end - accu_row_cpu);
    volatile uint32_t *const install = UncachedAddr(extra);
    install[accu_cross_tap_sync - accu_cross_extra] = detail & DA_ADJACENT ? *accu_cross_tap_close :
                                                     detail & DA_BARE_STORE ? 0 : *accu_cross_tap_sync;
    install[accu_cross_tap_close - accu_cross_extra] = detail & DA_ADJACENT ? 0 : *accu_cross_tap_close;
    if ((detail & (DH_CURRENT | DA_SHAM)) == (DH_CURRENT | DA_SHAM))
        install[accu_cross_access - accu_cross_extra] = 0;
    fence();
    inst_cache_hit_invalidate(extra + (accu_cross_access - accu_cross_extra), 3 * sizeof *extra);
}

static DA_CODE void da_sample(struct dip_key key, unsigned kind, unsigned clients, unsigned direction,
                              unsigned detail)
{
#define DSV_HANDOFF
#define DSV_APERTURE
#include "rdram_dpc_first_visit.inc"
#undef DSV_APERTURE
#undef DSV_HANDOFF
}

static DA_CODE void da_visit(struct dip_key key, unsigned kind, unsigned clients, unsigned direction,
                             unsigned detail)
{
    ds.completed = 0;
    memset(&ds.rows[0], 0, sizeof ds.rows[0]);
    da_sample(key, kind, clients, direction, detail);
    const struct ds_row *const sampled = &ds.rows[0];
    const struct cross_row *const r = &sampled->cross;
    const bool tagged = kind <= DS_STORE_SHAM;
    dr.rows[dr.completed++] = (struct dr_row){
        .key = r->key, .kind = kind, .clients = clients, .direction = direction, .reserved = detail,
        .flags = r->flags, .epoch = r->epoch, .release = r->release, .start = r->start, .end = r->end,
        .tap = kind == DS_LATE ? sampled->late_write : r->tap,
        .dpc_done = r->dpc_done, .sp_done = r->sp_done, .demand = r->demand, .beam = r->beam,
        .ri_before = r->ri_before, .ri_after = r->ri_after,
        .tap_value = r->tap_value, .local_value = r->local_value,
        .sp_status = r->sp_status, .sp_dram = r->sp_dram, .sp_len = r->sp_len, .tag_hi = r->tag_hi,
        .dp_current = r->dp_current, .dp_status = r->dp_status, .mi = r->mi, .ack = r->ack,
        .witness = tagged ? sampled->color : r->tag_lo,
        .backing = tagged ? sampled->backing : r->dp_end,
    };
    dr.flags |= ds.flags;
}

static DA_CODE void da_writers(struct dip_key key, unsigned placement)
{
    for (unsigned c = 0; c < 2 && !dr.flags; ++c) {
        const unsigned clients = ordered(c, 2, key.visit);
        for (unsigned d = 0; d < 2 && !dr.flags; ++d) {
            const unsigned direction = ordered(d, 2, key.visit);
            for (unsigned i = 0; i < sizeof da_stores + 1 && !dr.flags; ++i) {
                const unsigned j = ordered(i, sizeof da_stores + 1, key.visit);
                const bool sham = j == sizeof da_stores;
                key.observer = DIP_SHAM;
                key.cut = sham ? 216 : da_stores[j];
                for (unsigned p = 0; p < 2 && !dr.flags; ++p) {
                    const bool bare = ordered(p, 2, key.visit);
                    const unsigned detail = placement | (bare ? DA_BARE_STORE : 0) | (sham ? DA_SHAM : 0);
                    da_visit(key, sham ? DS_STORE_SHAM : DS_COMMAND, clients, direction, detail);
                }
            }
            if (!dr.flags) {
                key.observer = DIP_CPU_TAG;
                key.cut = 216;
                da_visit(key, DS_LATE, clients, direction, placement);
            }
        }
    }
}

static DA_CODE void da_cursors(struct dip_key key, unsigned placement)
{
    key.observer = DIP_CPU_STATUS; /* Same installed LW site, with DPC CURRENT as its address. */
    for (unsigned c = 0; c < 2 && !dr.flags; ++c) {
        const unsigned clients = ordered(c, 2, key.visit);
        for (unsigned p = 0; p < 2 && !dr.flags; ++p) {
            const unsigned path = ordered(p, 2, key.visit);
            for (unsigned i = 0; i < sizeof da_current && !dr.flags; ++i) {
                key.cut = da_current[ordered(i, sizeof da_current, key.visit)];
                da_visit(key, DS_LITERAL, clients, 0, placement | DH_CURRENT | (path ? DA_ADJACENT : 0));
            }
            /* Fourteen visits per path align the two read flows and
               the two participants across the alternating RI bank. */
            if (!dr.flags) {
                key.cut = da_register[path];
                da_visit(key, DS_LITERAL, clients, 0, placement | DH_CURRENT | DA_ADJACENT | DA_SHAM);
            }
        }
    }
    key.cut = da_register[2];
    for (unsigned c = 0; c < 2 && !dr.flags; ++c)
        da_visit(key, DS_LITERAL, ordered(c, 2, key.visit), 0, placement | DH_CURRENT | DA_ADJACENT | DA_SHAM);
}

static DA_CODE void da_phase_cuts(struct dip_key key, unsigned placement)
{
    for (unsigned c = 0; c < 2 && !dr.flags; ++c) {
        const unsigned clients = ordered(c, 2, key.visit) ? DS_SP_ONLY : DS_BOTH;
        for (unsigned i = 0; i < DA_LOCAL_CUTS && !dr.flags; ++i) {
            const unsigned j = ordered(i, DA_LOCAL_CUTS, key.visit);
            key.observer = da_local[j][0];
            key.cut = da_local[j][1];
            da_visit(key, DS_LITERAL, clients, 0, placement);
        }
        const uint8_t *const markers = key.gate == da_phase[sizeof da_phase - 1] ? da_late_markers : da_markers;
        for (unsigned i = 0; i < sizeof da_markers && !dr.flags; ++i) {
            key.observer = DIP_CPU_STATUS;
            key.cut = markers[ordered(i, sizeof da_markers, key.visit)];
            da_visit(key, DS_LITERAL, clients, 0, placement | DH_SP_CLOCK);
        }
    }
    if (key.gate == 200 || key.gate == 224) {
        key.observer = DIP_LOCAL_END;
        for (unsigned i = 0; i < 2 && !dr.flags; ++i) {
            key.cut = ordered(i, 2, key.visit) ? 28 : 12;
            da_visit(key, DS_LITERAL, DS_BOTH, 0, placement);
        }
    }
}

static DA_CODE void da_matrix(unsigned visit, unsigned swap)
{
    for (unsigned p = 0; p < 2 && !dr.flags; ++p) {
        const unsigned placement = ordered(p, 2, visit);
        struct dip_key key = {.visit = visit, .swap = swap, .probe = swap, .delay = DS_DELAY, .gate = DH_CENTER};
        da_writers(key, placement);
        if (!dr.flags)
            da_cursors(key, placement);
        for (unsigned i = 0; i < sizeof da_phase && !dr.flags; ++i) {
            key.gate = da_phase[ordered(i, sizeof da_phase, visit)];
            da_phase_cuts(key, placement);
        }
    }
}

DA_CODE void accu_rdram_dpc_aperture(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC || get_memory_size() != 0x800000) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_rdp_sp_video(result))
        return;
    prepare_video();
    const size_t bytes = offsetof(struct dr_report, rows) + DA_ROWS * sizeof(struct dr_row);
    memset(&dr, 0, bytes);
    dr.magic = DA_MAGIC;
    dr.version = 1;
    dr.count = DA_ROWS;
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
                da_matrix(v, ordered(s, 2, v));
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
