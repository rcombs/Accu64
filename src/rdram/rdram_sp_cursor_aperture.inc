#define EC_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.17.rdram_sp_cursor")))
#define EC_DATA __attribute__((section(".rodata.accu64.after_scopes.final.17.rdram_sp_cursor")))

enum { EC_MAGIC = 0x44534131 }; /* DSA1 */
static const uint8_t ec_ages[] EC_DATA = {192, 196, 198, 200, 204};
static const uint8_t ec_observers[] EC_DATA = {EL_DRAM, EL_DRAM | EC_DEPENDENT,
                                              EL_DRAM | EC_DEPENDENT | EC_DRY, 0, EL_DMEM};
static const uint8_t ec_marker_cuts[] EC_DATA = {184, 194, 198, 202, 208, 216};
static const uint8_t ec_slots[] EC_DATA = {1, 2, 7, 10, 13, 25};
static const uint8_t ec_local_cuts[] EC_DATA = {196, 208, 220};
enum {
    EC_ROWS = VISITS * 2 * 2 * 2 * (sizeof ec_ages * sizeof ec_observers +
                                   2 * sizeof ec_marker_cuts * sizeof ec_slots +
                                   2 * sizeof ec_local_cuts),
};
_Static_assert((unsigned)EC_ROWS <= (unsigned)DR_ROWS, "DRAM_ADDR aperture fits DSV staging");

static EC_CODE void ec_stage_cpu(unsigned detail, unsigned rsp_slot)
{
    uint32_t *const code = (void *)ACCU_SCRATCH(grant_inc_code);
    uint32_t *const extra = code + (accu_row_inc_end - accu_row_cpu);
    volatile uint32_t *const install = UncachedAddr(extra);
    const bool dependent = !rsp_slot && (detail & EC_DEPENDENT);
    if (dependent && (detail & EC_DRY))
        install[accu_cross_access - accu_cross_extra] = 0x0140b025u; /* or r22,r10,zero */
    install[accu_cross_tap_sync - accu_cross_extra] =
        dependent ? 0x3ad60000u | EC_CONSUME : *accu_cross_tap_sync; /* xori r22,r22,EC_CONSUME */
    fence();
    inst_cache_hit_invalidate(extra + (accu_cross_access - accu_cross_extra), 2 * sizeof *extra);
}

static EC_CODE void ec_stage_early_rsp(unsigned slot, bool dry)
{
    const unsigned offer = accu_first_rsp_offer - accu_first_rsp;
    const unsigned read = accu_first_rsp_read - accu_first_rsp;
    /* Slot 1 moves the post-offer SIG1 one instruction to make room.
       Slot 2 uses the existing no-op and signals after it in the JR
       delay slot. Both keep the identical descriptor offer PC. */
    const uint32_t observe = dry ? *accu_first_rsp_read : inc_rsp_mfc(8, 1);
    imem[offer + 1] = slot == 1 ? observe : accu_first_rsp[offer + 1];
    imem[offer + 2] = slot == 1 ? accu_first_rsp[offer + 1] : observe;
    imem[offer + 4] = 0x40922000u; /* SET_SIG3 */
    imem[accu_first_rsp_before - accu_first_rsp] = 0;
    imem[read] = 0;              /* Preserve r8 through the ordinary drain. */
}

static EC_CODE void ec_sample(struct dip_key key, unsigned kind, unsigned clients,
                              unsigned direction, unsigned detail)
{
    const unsigned offer = accu_first_rsp_offer - accu_first_rsp;
    /* The immediate slots temporarily reuse SIG1 or the JR delay slot. */
    imem[offer + 1] = accu_first_rsp[offer + 1];
    imem[offer + 4] = accu_first_rsp[offer + 4];
#define DSV_HANDOFF
#define DSV_ELIGIBILITY
#define DSV_SP_CURSOR
#include "rdram_dpc_first_visit.inc"
#undef DSV_SP_CURSOR
#undef DSV_ELIGIBILITY
#undef DSV_HANDOFF
}

static EC_CODE void ec_visit(struct dip_key key, unsigned clients, unsigned rsp_slot, unsigned detail)
{
    ds.completed = 0;
    memset(&ds.rows[0], 0, sizeof ds.rows[0]);
    ec_sample(key, DS_LITERAL, clients, rsp_slot, detail);
    el_record(key, clients, rsp_slot, detail, true);
}

static EC_CODE void ec_matrix(unsigned visit, unsigned swap)
{
    for (unsigned p = 0; p < 2 && !ds.flags; ++p) {
        const unsigned placement = ordered(p, 2, visit);
        struct dip_key key = {.visit = visit, .swap = swap, .probe = swap, .delay = DS_DELAY,
                              .gate = DH_CENTER, .observer = DIP_CPU_STATUS};
        for (unsigned c = 0; c < 2 && !ds.flags; ++c) {
            const unsigned clients = ordered(c, 2, visit) ? DS_SP_ONLY : DS_BOTH;
            for (unsigned a = 0; a < sizeof ec_ages && !ds.flags; ++a) {
                key.cut = ec_ages[ordered(a, sizeof ec_ages, visit)];
                for (unsigned k = 0; k < sizeof ec_observers && !ds.flags; ++k) {
                    const unsigned observer = ec_observers[ordered(k, sizeof ec_observers, visit)];
                    ec_visit(key, clients, 0, placement | observer);
                }
            }
            for (unsigned a = 0; a < sizeof ec_local_cuts && !ds.flags; ++a) {
                key.cut = ec_local_cuts[ordered(a, sizeof ec_local_cuts, visit)];
                for (unsigned k = 0; k < 2 && !ds.flags; ++k) {
                    const unsigned slot = ordered(k, 2, visit) ? 0 : EL_LOCAL_EARLY;
                    ec_visit(key, clients, 0, placement | DH_SP_CLOCK | slot);
                }
            }
            for (unsigned s = 0; s < sizeof ec_slots && !ds.flags; ++s) {
                const unsigned slot = ec_slots[ordered(s, sizeof ec_slots, visit)];
                for (unsigned a = 0; a < sizeof ec_marker_cuts && !ds.flags; ++a) {
                    key.cut = ec_marker_cuts[ordered(a, sizeof ec_marker_cuts, visit)];
                    for (unsigned k = 0; k < 2 && !ds.flags; ++k) {
                        const unsigned dry = ordered(k, 2, visit) ? EC_DRY : 0;
                        ec_visit(key, clients, slot, placement | DH_SP_CLOCK | EL_DRAM | dry);
                    }
                }
            }
        }
    }
}
