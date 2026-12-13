#define ER_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.20.rdram_sp_release_window")))
#define ER_DATA __attribute__((section(".rodata.accu64.after_scopes.final.20.rdram_sp_release_window")))

enum { ER_SHAM, ER_END, ER_STATUS, ER_VI, ER_TREATMENTS };
enum { ER_DRAM, ER_SP_STATUS, ER_CAUSE, ER_CAUSE_DRY, ER_READ_DRY, ER_OBSERVERS };
enum {
    ER_MAGIC = 0x44534532, ER_ANCHOR = 104, ER_GATE = 256, ER_MI_MASK = 0xa430000cu, ER_SP_MASK = 0x556,
    ER_DRY_IRQ = 0x80,
};
static const uint8_t er_gaps[] ER_DATA = {0, 2, 8, 24, ER_MAX_NOPS};
static const uint8_t er_cuts[] ER_DATA = {196, 198, 200, 202, 204};
static const uint8_t er_marker_cuts[] ER_DATA = {198, 202, 204, 206, 207, 208, 210, 224};
static const uint8_t er_dry_cuts[] ER_DATA = {198, 202};
enum { ER_ROWS = VISITS * sizeof er_gaps * ER_TREATMENTS *
                 (2 * sizeof er_cuts + 2 * sizeof er_marker_cuts + sizeof er_dry_cuts) };

struct er_plan {
    struct dip_plan base;
    const uint32_t *entry;
    uint32_t wait;
};
struct er_row {
    struct es_row base;
    uint32_t gap, treatment, observer;
};
struct er_packet {
    uint32_t magic, version, count, completed, flags, stride, owner, line, h, v, control;
    uint32_t code, rsp_offer, rsp_tap, cpu_tap, cpu_start, cpu_end, cpu_demand, color_image;
    uint32_t cpu_write, cpu_release, rsp_marker, mi_mask;
    struct er_row rows[ER_ROWS];
};
#define er (*(struct er_packet *)(ACCU_SCRATCH(probe_packet) + ES_STAGE))
_Static_assert(sizeof(struct er_row) == 188 && offsetof(struct er_packet, rows) == 92 &&
               offsetof(struct er_plan, entry) == ER_PLAN_ENTRY &&
               offsetof(struct er_plan, wait) == ER_PLAN_WAIT && ES_STAGE + sizeof er <= ACCU_probe_packet_BYTES,
               "Empty-END release window packet and worker layout");

extern const uint32_t accu_er_cpu[], accu_er_cpu_end[], accu_er_write[], accu_er_sled[];
extern const uint32_t accu_er_release[], accu_er_return[];

static size_t er_parent_words(void)
{
    return (accu_row_inc_end - accu_row_cpu) + (accu_cross_extra_end - accu_cross_extra) +
           (accu_empty_drain_end - accu_empty_drain);
}

static ER_CODE bool er_install(void)
{
    const size_t parent = er_parent_words() * 4;
    const size_t release = 4 * (accu_er_cpu_end - accu_er_cpu);
    if (parent + release > ACCU_grant_release_code_BYTES || parent % 32 || !es_install())
        return false;
    accu_install_code(ACCU_SCRATCH(grant_release_code) + parent, accu_er_cpu, release);
    return true;
}

static ER_CODE const uint32_t *er_stage_cpu(unsigned gap, unsigned treatment, unsigned observer)
{
    uint32_t *const code = (void *)ACCU_SCRATCH(grant_release_code);
    uint32_t *const extra = code + (accu_row_inc_end - accu_row_cpu);
    uint32_t *const tail = code + er_parent_words();
    uint32_t *const sled = tail + (accu_er_sled - accu_er_cpu);
    uint32_t *const first = sled + ER_MAX_NOPS - gap;
    volatile uint32_t *const hook = UncachedAddr(extra), *const image = UncachedAddr(tail);
    volatile uint32_t *const delay = UncachedAddr(sled);
    const uint32_t writes[] = {
        0,             /* No MMIO access. */
        0xacf50004u,   /* sw r21,4(r7): empty END at the settled endpoint. */
        0xace0000cu,   /* sw zero,12(r7): no DPC STATUS command bits. */
        0xade00024u,   /* sw zero,36(r15): unchanged VI_H_START while VI is stopped. */
    };

    hook[accu_cross_return_owner - accu_cross_extra] =
        inc_branch(extra + (accu_cross_return_owner - accu_cross_extra), tail);
    image[accu_er_return - accu_er_cpu] =
        inc_branch(tail + (accu_er_return - accu_er_cpu), extra + (accu_cross_schedule - accu_cross_extra));
    image[accu_er_write - accu_er_cpu] = writes[treatment];
    for (unsigned i = 0; i < ER_MAX_NOPS + 2; ++i)
        delay[i] = 0;
    delay[first - sled] = 0x0000000fu;     /* sync */
    delay[first - sled + 1] = 0x40154800u; /* mfc0 r21,Count */
    if (observer == ER_CAUSE || observer == ER_CAUSE_DRY)
        hook[accu_cross_access - accu_cross_extra] = 0x40166800u; /* mfc0 r22,Cause */
    fence();
    inst_cache_hit_invalidate(code, 4 * (er_parent_words() + (accu_er_cpu_end - accu_er_cpu)));
    return first;
}

static ER_CODE void er_sample(struct dip_key key, unsigned kind, unsigned clients, unsigned direction,
                              unsigned detail, unsigned gap, unsigned treatment, unsigned observer,
                              struct es_observations *observations)
{
    const unsigned offer = accu_first_rsp_offer - accu_first_rsp;
    imem[offer + 1] = accu_first_rsp[offer + 1];
    imem[offer + 4] = accu_first_rsp[offer + 4];
    imem[4] = accu_first_rsp[4];
    const unsigned offers = 0;
#define DSV_HANDOFF
#define DSV_ELIGIBILITY
#define DSV_SP_CURSOR
#define DSV_EMPTY_PHASE
#define DSV_RELEASE_WINDOW
#include "rdram_dpc_first_visit.inc"
#undef DSV_RELEASE_WINDOW
#undef DSV_EMPTY_PHASE
#undef DSV_SP_CURSOR
#undef DSV_ELIGIBILITY
#undef DSV_HANDOFF
}

static ER_CODE void er_visit(struct dip_key key, unsigned gap, unsigned treatment, unsigned observer)
{
    struct er_row *const out = &er.rows[er.completed++];
    out->gap = gap;
    out->treatment = treatment;
    out->observer = observer;
    out->base.observations.offers = treatment == ER_END ? ES_EARLY_END : 0;
    const unsigned detail = EC_DEPENDENT |
        (observer == ER_DRAM || observer == ER_READ_DRY ? EL_DRAM : 0) |
        (observer == ER_READ_DRY ? EC_DRY : 0);
    ds.completed = dr.completed = 0;
    memset(&ds.rows[0], 0, sizeof ds.rows[0]);
    er_sample(key, DS_LITERAL, DS_BOTH, 0, detail, gap, treatment, observer, &out->base.observations);
    el_record(key, DS_BOTH, 0, detail, true);
    out->base.cursor = dr.rows[0];

    const struct es_observations *const o = &out->base.observations;
    const struct stamp release = out->base.cursor.release;
    const uint32_t value = out->base.cursor.tap_value;
    if (!ds.flags && ((int32_t)(o->setup.hi - o->setup.lo) < 0 ||
                     (int32_t)(o->early.lo - o->setup.hi) < 0 ||
                     (int32_t)(o->early.hi - o->early.lo) < 0 ||
                     (int32_t)(release.lo - o->early.hi) < (int32_t)(gap / 2) ||
                     (int32_t)(release.lo - o->early.hi) > (int32_t)(gap / 2 + 6)))
        out->base.cursor.flags |= BAD_CLOCK;
    er.flags |= dr.flags | ds.flags | out->base.cursor.flags;
    /* A positive dry Cause sample disqualifies the marker interpretation.
       Keep the other visitors so the observed discrepancy can be located. */
    if (observer == ER_CAUSE_DRY && value & 0x400) {
        out->base.cursor.flags |= ER_DRY_IRQ;
        er.flags |= ER_DRY_IRQ;
    }
}

static ER_CODE void er_matrix(unsigned visit)
{
    /* The reciprocal order also exchanges the two separately mapped pages.
       Each write and its sham use the same placement within that visit. */
    struct dip_key key = {.visit = visit, .swap = visit, .probe = visit, .delay = DS_DELAY,
                          .gate = ER_GATE, .observer = DIP_CPU_STATUS};
    for (unsigned j = 0; j < sizeof er_gaps && !(er.flags & ~ER_DRY_IRQ); ++j) {
        const unsigned gap = er_gaps[ordered(j, sizeof er_gaps, visit)];
        for (unsigned k = 0; k < ER_OBSERVERS && !(er.flags & ~ER_DRY_IRQ); ++k) {
            const unsigned observer = ordered(k, ER_OBSERVERS, visit);
            const bool cause = observer == ER_CAUSE || observer == ER_CAUSE_DRY;
            const uint8_t *const cuts = cause ? er_marker_cuts : observer == ER_READ_DRY ? er_dry_cuts : er_cuts;
            const unsigned count = cause ? sizeof er_marker_cuts :
                                   observer == ER_READ_DRY ? sizeof er_dry_cuts : sizeof er_cuts;
            for (unsigned i = 0; i < count && !(er.flags & ~ER_DRY_IRQ); ++i) {
                key.cut = cuts[ordered(i, count, visit)];
                for (unsigned t = 0; t < ER_TREATMENTS && !(er.flags & ~ER_DRY_IRQ); ++t)
                    er_visit(key, gap, ordered(t, ER_TREATMENTS, visit), observer);
            }
        }
    }
}

ER_CODE void accu_rdram_sp_release_window(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC || get_memory_size() != 0x800000) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_rdp_sp_video(result))
        return;
    prepare_video();
    memset(&er, 0, sizeof er);
    const uintptr_t code = (uintptr_t)ACCU_SCRATCH(grant_release_code);
    const uintptr_t extra = code + 4 * (accu_row_inc_end - accu_row_cpu);
    const uintptr_t tail = code + 4 * er_parent_words();
    er.magic = ER_MAGIC;
    er.version = 1;
    er.count = ER_ROWS;
    er.stride = sizeof(struct er_row);
    er.owner = INC_OLD_LIST;
    er.line = LINE;
    er.h = vi[9];
    er.v = vi[10];
    er.control = ds.control = vi[0];
    er.code = code;
    er.rsp_offer = 4 * (accu_first_rsp_offer - accu_first_rsp);
    er.rsp_tap = 4 * (accu_first_rsp_read - accu_first_rsp);
    er.cpu_tap = extra + 4 * (accu_cross_access - accu_cross_extra);
    er.cpu_start = extra + 4 * (accu_cross_start - accu_cross_extra);
    er.cpu_end = extra + 4 * (accu_cross_end - accu_cross_extra);
    er.cpu_demand = code + 4 * (accu_row_cpu_load - accu_row_cpu);
    er.cpu_write = tail + 4 * (accu_er_write - accu_er_cpu);
    er.cpu_release = tail + 4 * (accu_er_release - accu_er_cpu);
    er.rsp_marker = er.rsp_offer - 4;
    ds.flags = dr.flags = 0;
    if (!er_install() || REG(0xa4500004u) || REG(0xa450000cu) & 0xc0000000u ||
        ((REG(0xa4600010u) | REG(0xa4800018u)) & 3) || *mi & (MI_SP | MI_DP)) {
        er.flags = BAD_SETUP;
    } else {
        C0_WRITE_STATUS(C0_STATUS() & ~1u);
        REG(ER_MI_MASK) = ER_SP_MASK;
        dp[3] = 0x15;
        fence();
        er.mi_mask = REG(ER_MI_MASK);
        seed_row_history(ARENA, 0);
        seed_row_history(RHG_NEAR, 1);
        REG(0xa0000000u | RHG_CLEAN_PRIME) = PRIME;
        REG(0xa0000000u | DIP_PRIMER) = PRIME;
        REG(0xa0000000u | (DIP_PRIMER + 4)) = OLD;
        for (unsigned i = 0; i < (unsigned)(accu_first_rsp_end - accu_first_rsp); ++i)
            imem[i] = accu_first_rsp[i];
        fence();
        struct row settle;
        if (er.mi_mask != MI_SP)
            er.flags |= BAD_SETUP;
        else if (!align_beam(&settle))
            er.flags |= BAD_BEAM;
        for (unsigned v = 0; v < VISITS && !(er.flags & ~ER_DRY_IRQ); ++v)
            er_matrix(v);
    }
    if (er.completed != er.count)
        er.flags |= BAD_SETUP;
    const uint32_t flags = er.flags;
    void *const packet = ACCU_SCRATCH(probe_packet);
    memmove(packet, &er, sizeof er);
    data_cache_hit_writeback(packet, sizeof er);
    accu_probe_capture(ACCU_RDP_MAPPED_SP_PHASE, packet, sizeof er);
    accu_exact(result, flags, 0);
}
