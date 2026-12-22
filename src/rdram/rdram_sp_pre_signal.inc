#define PS_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.15.rdram_sp_pre_signal")))
#define PS_DATA __attribute__((section(".rodata.accu64.after_scopes.final.15.rdram_sp_pre_signal")))

enum {
    PS_MAGIC = 0x50534731, /* PSG1 */
    PS_SHAM = EL_DRAM, PS_FAST = EL_SHALLOW, PS_EARLY_END = 180,
};
static const uint8_t ps_status[] PS_DATA = {
    176, 188, 190, 192, 193, 194, 195, 196, 197, 198, 199, 200, 201, 202, 204, 206, 212, EL_LATE,
};
static const uint8_t ps_early_status[] PS_DATA = {
    184, 186, 188, 190, 192, 193, 194, 195, 196, 197, 198, 199, 200, 202, 204, 212,
};
static const uint8_t ps_original[] PS_DATA = {176, 192, 194, 196, 198, 200, 204, 212, EL_LATE};
static const uint8_t ps_dmem[] PS_DATA = {176, 192, 194, 196, 198, 200, 202, 204, 208, 212, EL_LATE};
static const uint8_t ps_local[] PS_DATA = {196, 198, 200, 202, 204, 208, 212, 216, 220, 224};
static const uint8_t ps_sham[] PS_DATA = {188, 194, 198, 200, 204};
static const uint8_t ps_dry[] PS_DATA = {176, 188, 190, 192, 193, 194, 195, 196, 197, 198, 199, 200, 206, 212, EL_LATE};

static const struct ps_schedule {
    const uint8_t *cuts;
    uint8_t count, gate, detail;
} ps_schedule[] PS_DATA = {
    {ps_status, sizeof ps_status, DH_CENTER, PS_FAST},
    {ps_early_status, sizeof ps_early_status, PS_EARLY_END, PS_FAST},
    {ps_original, sizeof ps_original, DH_CENTER, 0},
    {ps_dmem, sizeof ps_dmem, DH_CENTER, PS_FAST | EL_DMEM},
    {ps_local, sizeof ps_local, DH_CENTER, PS_FAST | DH_SP_CLOCK | EL_LOCAL_EARLY},
    {ps_sham, sizeof ps_sham, DH_CENTER, PS_FAST | PS_SHAM},
    {ps_dry, sizeof ps_dry, DH_CENTER, PS_FAST | EL_SIGNAL},
};
enum {
    PS_SCHEDULES = sizeof ps_schedule / sizeof *ps_schedule,
    PS_ROWS = VISITS * 2 * 2 * 2 * (sizeof ps_status + sizeof ps_early_status + sizeof ps_original +
                                    sizeof ps_dmem + sizeof ps_local + sizeof ps_sham + sizeof ps_dry),
};
_Static_assert((unsigned)PS_ROWS <= (unsigned)DR_ROWS, "Pre-offer signal report fits the DSV workspace");

static PS_CODE void ps_stage_cpu(unsigned detail)
{
    uint32_t *const code = (void *)ACCU_SCRATCH(grant_inc_code);
    uint32_t *const extra = code + (accu_row_inc_end - accu_row_cpu);
    const unsigned access = accu_cross_access - accu_cross_extra;
    volatile uint32_t *const install = UncachedAddr(extra);
    if (detail & PS_SHAM)
        install[access] = 0x0000b025u; /* or r22,zero,zero */
    /* Keep the original load and Count PCs. The dependent instruction
       consumes the loaded word before the closing stamp. */
    install[accu_cross_tap_sync - accu_cross_extra] =
        detail & PS_FAST ? 0x02c0b025u : *accu_cross_tap_sync; /* or r22,r22,zero */
    fence();
    inst_cache_hit_invalidate(extra + access, 3 * sizeof *extra);
}

static PS_CODE void ps_sample(struct dip_key key, unsigned kind, unsigned clients, unsigned direction,
                              unsigned detail)
{
#define DSV_HANDOFF
#define DSV_ELIGIBILITY
#define DSV_PRE_SIGNAL
#include "rdram_dpc_first_visit.inc"
#undef DSV_PRE_SIGNAL
#undef DSV_ELIGIBILITY
#undef DSV_HANDOFF
}

static PS_CODE unsigned ps_guard(const struct cross_row *r, unsigned detail)
{
    const uint32_t markers = SP_STATUS_SIG0 | SP_STATUS_SIG1;
    const uint32_t value = r->tap_value;
    if ((r->sp_status & markers) != markers)
        return BAD_SP;
    if (detail & PS_SHAM)
        return value == 0 ? 0 : BAD_CLOCK;
    if (detail & EL_DMEM) {
        const uint32_t new_word = RHG_TAG_HIGH | r->key.swap;
        return (value == new_word || (value == OLD && r->key.cut != EL_LATE)) ? 0 : BAD_DATA;
    }
    if ((value & SP_STATUS_SIG1) && !(value & SP_STATUS_SIG0))
        return BAD_SP;
    if ((detail & EL_SIGNAL) && (!(r->sp_status & SP_STATUS_SIG3) || (value & 0xc)))
        return BAD_SP;
    if (r->key.cut == EL_LATE && ((value & (markers | 0xc)) != markers ||
                                 ((detail & EL_SIGNAL) && !(value & SP_STATUS_SIG3))))
        return BAD_SP;
    return 0;
}

static PS_CODE void ps_matrix(unsigned visit, unsigned swap)
{
    for (unsigned p = 0; p < 2 && !ds.flags; ++p) {
        const unsigned placement = ordered(p, 2, visit);
        for (unsigned c = 0; c < 2 && !ds.flags; ++c) {
            const bool parked = ordered(c, 2, visit);
            for (unsigned i = 0; i < PS_SCHEDULES && !ds.flags; ++i) {
                const struct ps_schedule *const schedule = &ps_schedule[ordered(i, PS_SCHEDULES, visit)];
                const unsigned detail = placement | schedule->detail;
                const unsigned clients = (parked ? DS_SP_ONLY : DS_BOTH) | (detail & EL_SIGNAL ? DS_DP_ONLY : 0);
                struct dip_key key = {
                    .visit = visit, .swap = swap, .probe = swap, .delay = DS_DELAY,
                    .gate = schedule->gate, .observer = DIP_CPU_STATUS,
                };
                for (unsigned j = 0; j < schedule->count && !ds.flags; ++j) {
                    key.cut = schedule->cuts[ordered(j, schedule->count, visit)];
                    ds.completed = 0;
                    memset(&ds.rows[0], 0, sizeof ds.rows[0]);
                    ps_sample(key, DS_LITERAL, clients, 0, detail);
                    const struct cross_row *const r = &ds.rows[0].cross;
                    el_collect(r, clients, 0, detail, ds.flags ? 0 : ps_guard(r, detail));
                }
            }
        }
    }
}
