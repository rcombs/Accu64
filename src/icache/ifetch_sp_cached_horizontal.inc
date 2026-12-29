#include "ifetch_sp_cached_horizontal_layout.h"

/* Isolate one data request by keeping all CPU opcodes in the I-cache.
   The single replaced word has the same PC and KSEG1 operand setup in
   all five arms. SP remains halted and the BANK fit is independent. */
enum {
    CHR_MAGIC = 0x43485231, /* CHR1 */
    CHR_FORWARD = 0xb8, CHR_LAST = 0xbb,
    CHR_GRID_FORWARD = 0xc6, CHR_GRID_LAST = 0xcb,
    CHR_IMEM = 0xa4001400u, CHR_DMEM = 0xa4000400u,
    CHR_SP_STATUS = 0xa4040010u, CHR_MI_VERSION = 0xa4300004u,
};
enum { CHR_ALU, CHR_IMEM_LW, CHR_DMEM_LW, CHR_STATUS_LW, CHR_MI_LW, CHR_ARMS };

static const uint32_t chr_addresses[] = {CHR_IMEM, CHR_IMEM, CHR_DMEM, CHR_SP_STATUS, CHR_MI_VERSION};
extern const uint32_t chr_image[], chr_demand[], chr_shifted_demand[], chr_lw[];

struct chr_grid { unsigned first_age, rotation, load_shift; };

static const struct chr_grid chr_grids[] = {
    {24, 0, 0}, {24, 3, 0}, /* Original CHR1 schedules. */
    {25, 2, 0}, {23, 1, 0}, /* Different DPC residue at a matched age. */
    {25 + CHR_LOAD_SHIFT, 2, CHR_LOAD_SHIFT},
};

_Static_assert((int)CHR_ARMS == (int)SPL_ARMS && SCR_RUNNER + CHR_IMAGE_BYTES <= SCR_BODY &&
               (SCR_RUNNER & 0xfffu) + CHR_IMAGE_BYTES <= 0x1000 &&
               CHR_CLOSE_CLOCK == CHR_DRAIN_CLOCK + 1 && CHR_LOAD_CLOCK + CHR_LOAD_SHIFT < CHR_POST_CLOCK,
               "CHR1 shares the SPL1 packet and keeps every sampler line in one I-cache tag page");

static void chr_verify(struct spp_row *out, struct spa_visit *r, unsigned arm, uint32_t expected,
                       uintptr_t demand)
{
    out->words[0] = chr_addresses[arm];
    out->words[1] = r->s.ri[0]; /* Reserved by the absolute gate and exported here after closure. */
    out->words[2] = expected;
    out->words[3] = demand;
    if (r->s.edge[0] || r->s.edge[1])
        r->flags |= SCR_BAD_CODE;
    if (out->words[1] != expected)
        r->flags |= SCR_BAD_WORD;
    for (unsigned bank = 0; bank < 2; ++bank)
        for (unsigned i = 0; i < 3; ++i)
            if (sfi_memory[bank][i] != scs_word(3 * bank + i))
                r->flags |= SCR_BAD_WORD;
}

static int chr_floor_slot(int half_clocks)
{
    return half_clocks / 3 - (half_clocks % 3 < 0);
}

static unsigned chr_stall(unsigned arm, int slot, unsigned residue)
{
    if (arm == CHR_ALU || arm == CHR_MI_LW)
        return 0;
    if (slot == 0)
        return 4 + residue;
    if (slot == 1)
        return 3;
    if (slot == 2)
        return 1 + residue;
    if (arm == CHR_STATUS_LW)
        return slot >= -3 && slot <= -1 ? 3 : 0;
    if (slot == -7)
        return 3;
    return slot == -6 ? 1 + residue : 0;
}

static unsigned chr_allowed_stalls(const struct spa_visit *r, unsigned arm, unsigned load_shift)
{
    /* Each candidate RCP slot is three half-CPU clocks. The edge
       bounds come from the independent enabled BANK observations.
       Preserve the discrete costs even when the bound crosses a slot. */
    const int phase = r->phase % 3;
    const int origin = 2 * (CHR_LOAD_CLOCK + (int)load_shift) + phase - 1;
    const int first = chr_floor_slot(origin - r->edge[1]);
    const int last = chr_floor_slot(origin - r->edge[0]);
    unsigned mask = 0;
    for (int slot = first; slot <= last; ++slot)
        mask |= 1u << chr_stall(arm, slot, phase == 1);
    return mask;
}

static void chr_grade(struct spa_visit *r, const struct spa_clock *g, const struct local_bound *edge,
                      int64_t rate, unsigned arm, unsigned load_shift)
{
    if (!spa_enclose(r, g, edge, rate, 1))
        return;
    const struct scr_sample *const s = &r->s;
    const unsigned start = r->half;
    const int delay = (int)r->clocks - CHR_CLOSE_CLOCK;
    static const uint8_t quiet_delays[CHR_ARMS][3] = {
        [CHR_ALU] = {0, 0, 0},
        [CHR_IMEM_LW] = {27, 27, 28},
        [CHR_DMEM_LW] = {27, 27, 28},
        [CHR_STATUS_LW] = {21, 21, 22},
        [CHR_MI_LW] = {10, 11, 11},
    };
    const int quiet = quiet_delays[arm][r->phase % 3];
    /* VR4300 UM §§4.6.5 and 6.3.3. No result dependency or tag read
       occurs between the Count taps. All elapsed cost must lie between
       the two independent interior stamps. */
    if (delay < 0 || s->late - s->open[2] != (start + CHR_ENTRY_CLOCK) / 2 ||
        s->seed - s->open[2] != (start + CHR_PRE_CLOCK) / 2 ||
        s->early - s->open[2] != (start + CHR_POST_CLOCK + delay) / 2 ||
        r->terminal - s->open[2] != (start + CHR_TERMINAL_CLOCK + delay) / 2 ||
        s->gpr - s->open[2] != (start + CHR_DRAIN_CLOCK + delay) / 2)
        r->flags |= CBI_BAD_TIMING;
    if (r->slot >= SPL_AGES) {
        r->classification = SPA_QUIET_CLASS;
        if (r->edge[0] <= 2 * (int32_t)r->clocks + 8)
            r->flags |= LOCAL_BAD_FIT;
        if (delay != quiet)
            r->flags |= CBI_BAD_TIMING;
        return;
    }

    if (r->edge[0] <= 4 * (int32_t)(s->seed - s->open[2]) + 8 ||
        r->edge[1] >= 4 * (int32_t)(s->early - s->open[2]) - 8) {
        r->flags |= LOCAL_BAD_FIT;
        return;
    }
    r->classification = SPA_CROSSING_CLASS;
    const unsigned extra = (unsigned)(delay - quiet);
    if (extra > 5 || !(chr_allowed_stalls(r, arm, load_shift) & (1u << extra)))
        r->flags |= SPA_BAD_APERTURE;
}

static void chr_run(struct accu_result *result, unsigned profile)
{
    if (!spa_selected(profile)) {
        accu_skip(result, ACCU_SKIP_BOOT_FIXTURE);
        return;
    }
    struct spl_packet *const p = &SPL_PACKET;
    accu_probe_clear_buffers(p, sizeof *p);
    p->header = (struct spa_header){.magic = CHR_MAGIC, .version = 2, .profile = profile, .groups = 1};
    if (!spa_prepare(result, &p->header, spl_capture))
        return;

    struct refresh_vi_horizontal saved;
    struct spa_clock *const g = &p->clock;
    if (!spa_train_waveform(g, &SPL_FIT, &saved, 0x7ff)) {
        p->header.flags |= g->flags;
        return;
    }

    for (unsigned bank = 0; bank < 2; ++bank)
        for (unsigned i = 0; i < 3; ++i)
            sfi_memory[bank][i] = scs_word(3 * bank + i);
    __asm__ volatile("sync" ::: "memory");
    const uint32_t expected[] = {
        CHR_IMEM, scs_word(4), scs_word(1), refresh_read(CHR_SP_STATUS), refresh_read(CHR_MI_VERSION),
    };
    accu_install_code((void *)SCR_RUNNER, chr_image, CHR_IMAGE_BYTES);
    const unsigned grid_index = profile >= CHR_GRID_FORWARD ?
                                2 + (profile - CHR_GRID_FORWARD) / 2 : (profile - CHR_FORWARD) / 2;
    const struct chr_grid *const grid = &chr_grids[grid_index];
    const uintptr_t original = SCR_RUNNER + (chr_demand - chr_image) * sizeof(uint32_t);
    const uintptr_t demand = original + grid->load_shift * sizeof(uint32_t);
    if (grid->load_shift)
        accu_install_code((void *)original, chr_shifted_demand, sizeof(uint32_t));
    const bool reverse = (profile - CHR_FORWARD) & 1;
    const int64_t rate = spa_rate(g);
    struct local_bound edge = local_project(&SPL_FIT, spa_line(g, TICKS_READ(), rate));
    for (unsigned i = 0; i < SPL_ROWS; ++i) {
        const unsigned order = reverse ? SPL_ROWS - 1 - i : i;
        const unsigned arm = order / 2 % CHR_ARMS;
        struct spa_visit *const r = &SPL_WORK;
        *r = (struct spa_visit){.slot = order / (2 * CHR_ARMS), .automatic = !(order & 1)};
        r->phase = r->slot < SPL_AGES ? (r->slot + grid->rotation) % SCR_PHASES : r->slot - SPL_AGES;
        const unsigned age = r->slot < SPL_AGES ? grid->first_age + r->slot : SPM_QUIET_AGE;
        struct spp_row *const out = &p->rows[g->visits++];
        accu_install_code((void *)demand, arm == CHR_ALU ? chr_demand : chr_lw, sizeof(uint32_t));
        for (unsigned j = 0; j < 2; ++j)
            if (!spa_witness(&edge, g, &r->witness[j], SPA_WITNESSES * i + j, rate))
                r->flags |= SPA_BAD_WITNESS;
        if (!r->flags) {
            struct spa_launch plan;
            if (spa_schedule(&plan, g, r, &edge, rate, age))
                spa_measure_at(r, g, &plan, chr_addresses[arm]);
            else
                r->flags |= SCR_BAD_PHASE;
        }
        if (r->s.done)
            chr_verify(out, r, arm, expected[arm], demand);
        if (!r->flags) {
            for (unsigned j = 2; j < SPA_WITNESSES; ++j)
                if (!spa_witness(&edge, g, &r->witness[j], SPA_WITNESSES * i + j, rate))
                    r->flags |= SPA_BAD_WITNESS;
            if (!r->flags)
                chr_grade(r, g, &edge, rate, arm, grid->load_shift);
        }
        spp_record(out, r);
        if (!r->automatic && r->resume_hi)
            while (TICKS_READ() - r->resume_hi < TICKS_FROM_MS(45)) {}
        g->flags |= r->flags;
        if (r->flags & ~(CBI_BAD_TIMING | SPA_BAD_APERTURE))
            break;
    }
    p->header.flags |= g->flags;
    refresh_vi_restore_horizontal(&saved);
}
