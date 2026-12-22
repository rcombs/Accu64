#define ES_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.18.rdram_sp_empty_end")))
#define ES_DATA __attribute__((section(".rodata.accu64.after_scopes.final.18.rdram_sp_empty_end")))

enum { ES_MAGIC = 0x44534531, ES_SETUP_START = 1, ES_EARLY_END = 2, ES_TREATMENTS = 4 };
static const uint8_t es_ages[] ES_DATA = {196, 198, 200, EL_LATE};
static const uint8_t es_marker_cuts[] ES_DATA = {184, 198, 216};
static const uint8_t es_slots[] ES_DATA = {1, 2, 7};
enum { ES_ROWS = VISITS * 2 * 2 * ES_TREATMENTS *
                 (2 * sizeof es_ages + 2 * sizeof es_marker_cuts * sizeof es_slots) };

struct es_clock { struct cross_clock base; struct stamp drain; };
struct es_observations {
    struct stamp setup, early, drain;
    uint32_t offers, setup_status;
};
struct es_row { struct dr_row cursor; struct es_observations observations; };
struct es_report {
    uint32_t magic, version, count, completed, flags, stride, owner, line, h, v, control;
    uint32_t code, rsp_offer, rsp_tap, cpu_tap, cpu_start, cpu_end, cpu_demand, color_image;
    struct es_row rows[ES_ROWS];
};
enum { ES_STAGE = (DR_STAGE_BYTES + offsetof(struct dr_report, rows) + sizeof(struct dr_row) + 31) & ~31u };
#define es (*(struct es_report *)((uint8_t *)ACCU_SCRATCH(probe_packet) + ES_STAGE))
_Static_assert((unsigned)INC_OLD_LIST == ES_DPC_OWNER &&
               offsetof(struct es_clock, drain) == ES_DRAIN_CLOCK &&
               offsetof(struct es_report, rows) == offsetof(struct dr_report, rows) &&
               sizeof(struct es_row) == 176 && ES_STAGE + sizeof es <= ACCU_probe_packet_BYTES,
               "Empty-END scope uses separate clock and packet staging");

extern const uint32_t accu_cross_order[], accu_cross_offer_wait[], accu_cross_offer_stamp[], accu_cross_save[];
extern const uint32_t accu_empty_drain[], accu_empty_drain_end[], accu_empty_drain_return[], accu_empty_drain_abort[];

static ES_CODE void es_stage_cpu(unsigned offers)
{
    uint32_t *const code = (void *)ACCU_SCRATCH(grant_inc_code);
    uint32_t *const extra = code + (accu_row_inc_end - accu_row_cpu);
    uint32_t *const tail = extra + (accu_cross_extra_end - accu_cross_extra);
    volatile uint32_t *const base = UncachedAddr(code), *const hook = UncachedAddr(extra);
    volatile uint32_t *const branches = UncachedAddr(tail);
    base[accu_row_inc_old_end - accu_row_cpu] = offers & ES_EARLY_END ? *accu_row_inc_old_end : 0;
    /* Force the same tap-first schedule at the nominal +200 equality. */
    hook[accu_cross_order - accu_cross_extra] = 0;
    hook[accu_cross_offer_wait - accu_cross_extra] =
        inc_branch(extra + (accu_cross_offer_wait - accu_cross_extra), tail);
    branches[accu_empty_drain_return - accu_empty_drain] =
        inc_branch(tail + (accu_empty_drain_return - accu_empty_drain), extra + (accu_cross_offer_stamp - accu_cross_extra));
    branches[accu_empty_drain_abort - accu_empty_drain] =
        inc_branch(tail + (accu_empty_drain_abort - accu_empty_drain), extra + (accu_cross_save - accu_cross_extra));
    fence();
    inst_cache_hit_invalidate(code, 4 * ((tail - code) + (accu_empty_drain_end - accu_empty_drain)));
}

static ES_CODE void es_sample(struct dip_key key, unsigned kind, unsigned clients, unsigned direction,
                              unsigned detail, unsigned offers, struct es_observations *observations)
{
    const unsigned offer = accu_first_rsp_offer - accu_first_rsp;
    imem[offer + 1] = accu_first_rsp[offer + 1];
    imem[offer + 4] = accu_first_rsp[offer + 4];
#define DSV_HANDOFF
#define DSV_ELIGIBILITY
#define DSV_SP_CURSOR
#define DSV_EMPTY_PHASE
#include "rdram_dpc_first_visit.inc"
#undef DSV_EMPTY_PHASE
#undef DSV_SP_CURSOR
#undef DSV_ELIGIBILITY
#undef DSV_HANDOFF
}

static ES_CODE void es_visit(struct dip_key key, unsigned slot, unsigned detail, unsigned offers)
{
    struct es_row *const out = &es.rows[es.completed++];
    out->observations.offers = offers;
    ds.completed = dr.completed = 0;
    memset(&ds.rows[0], 0, sizeof ds.rows[0]);
    es_sample(key, DS_LITERAL, DS_BOTH, slot, detail, offers, &out->observations);
    el_record(key, DS_BOTH, slot, detail, true);
    out->cursor = dr.rows[0];
    const struct es_observations *const o = &out->observations;
    if (!ds.flags && ((int32_t)(o->setup.hi - o->setup.lo) < 0 ||
                     (int32_t)(o->early.lo - o->setup.hi) < 0 ||
                     (int32_t)(o->early.hi - o->early.lo) < 0 ||
                     (int32_t)(out->cursor.release.lo - o->early.hi) < 0))
        ds.flags |= out->cursor.flags |= BAD_CLOCK;
    es.flags |= dr.flags | ds.flags;
}

static ES_CODE void es_matrix(unsigned visit, unsigned swap)
{
    for (unsigned p = 0; p < 2 && !es.flags; ++p) {
        const unsigned placement = ordered(p, 2, visit);
        struct dip_key key = {.visit = visit, .swap = swap, .probe = swap, .delay = DS_DELAY,
                              .gate = DH_CENTER, .observer = DIP_CPU_STATUS};
        /* Reciprocal treatment order for each matched read cohort. */
        for (unsigned a = 0; a < sizeof es_ages && !es.flags; ++a) {
            key.cut = es_ages[ordered(a, sizeof es_ages, visit)];
            for (unsigned k = 0; k < 2 && !es.flags; ++k) {
                const unsigned dry = ordered(k, 2, visit) ? EC_DRY : 0;
                for (unsigned i = 0; i < ES_TREATMENTS && !es.flags; ++i)
                    es_visit(key, 0, placement | EL_DRAM | EC_DEPENDENT | dry, ordered(i, ES_TREATMENTS, visit));
            }
        }
        for (unsigned s = 0; s < sizeof es_slots && !es.flags; ++s) {
            const unsigned slot = es_slots[ordered(s, sizeof es_slots, visit)];
            for (unsigned a = 0; a < sizeof es_marker_cuts && !es.flags; ++a) {
                key.cut = es_marker_cuts[ordered(a, sizeof es_marker_cuts, visit)];
                for (unsigned k = 0; k < 2 && !es.flags; ++k) {
                    const unsigned dry = ordered(k, 2, visit) ? EC_DRY : 0;
                    for (unsigned i = 0; i < ES_TREATMENTS && !es.flags; ++i)
                        es_visit(key, slot, placement | DH_SP_CLOCK | EL_DRAM | dry, ordered(i, ES_TREATMENTS, visit));
                }
            }
        }
    }
}

static ES_CODE bool es_install(void)
{
    const size_t base = 4 * ((accu_row_inc_end - accu_row_cpu) + (accu_cross_extra_end - accu_cross_extra));
    const size_t tail = 4 * (accu_empty_drain_end - accu_empty_drain);
    if (base + tail > ACCU_grant_inc_code_BYTES || base % 32 || !cross_install())
        return false;
    accu_install_code(ACCU_SCRATCH(grant_inc_code) + base, accu_empty_drain, tail);
    return true;
}

ES_CODE void accu_rdram_sp_empty_end(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC || get_memory_size() != 0x800000) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_rdp_sp_video(result))
        return;
    prepare_video();
    memset(&es, 0, sizeof es);
    const uintptr_t code = (uintptr_t)ACCU_SCRATCH(grant_inc_code);
    const uintptr_t extra = code + 4 * (accu_row_inc_end - accu_row_cpu);
    es.magic = ES_MAGIC;
    es.version = 1;
    es.count = ES_ROWS;
    es.stride = sizeof(struct es_row);
    es.owner = INC_OLD_LIST;
    es.line = LINE;
    es.h = vi[9];
    es.v = vi[10];
    es.control = ds.control = vi[0];
    es.code = code;
    es.rsp_offer = 4 * (accu_first_rsp_offer - accu_first_rsp);
    es.rsp_tap = 4 * (accu_first_rsp_read - accu_first_rsp);
    es.cpu_tap = extra + 4 * (accu_cross_access - accu_cross_extra);
    es.cpu_start = extra + 4 * (accu_cross_start - accu_cross_extra);
    es.cpu_end = extra + 4 * (accu_cross_end - accu_cross_extra);
    es.cpu_demand = code + 4 * (accu_row_cpu_load - accu_row_cpu);
    ds.flags = dr.flags = 0;
    if (!es_install() || REG(0xa4500004u) || REG(0xa450000cu) & 0xc0000000u ||
        ((REG(0xa4600010u) | REG(0xa4800018u)) & 3) || *mi & (MI_SP | MI_DP)) {
        es.flags = BAD_SETUP;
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
            es.flags |= BAD_BEAM;
        for (unsigned v = 0; v < VISITS && !es.flags; ++v)
            for (unsigned s = 0; s < 2 && !es.flags; ++s)
                es_matrix(v, ordered(s, 2, v));
    }
    sp[4] = SP_WSTATUS_CLEAR_SIG3;
    fence();
    if (es.completed != es.count)
        es.flags |= BAD_SETUP;
    const uint32_t flags = es.flags;
    void *const packet = ACCU_SCRATCH(probe_packet);
    memmove(packet, &es, sizeof es);
    data_cache_hit_writeback(packet, sizeof es);
    accu_probe_capture(ACCU_RDP_MAPPED_SP_PHASE, packet, sizeof es);
    accu_exact(result, flags, 0);
}
