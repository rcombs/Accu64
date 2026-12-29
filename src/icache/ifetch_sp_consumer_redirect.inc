/* Matched IMEM opcode stream with a straight or taken SP-data load. */
enum {
    SMR_FORWARD = 0x116, SMR_REVERSE = 0x117,
    SMR_DEPENDENT = 1, SMR_DMEM = 2, SMR_TAKEN = 4, SMR_STORE = 8, SMR_ARMS = 16,
    SMR_QUIET_ROWS = SCR_PHASES * SMR_ARMS * 2,
};

struct smr_cut {
    unsigned age, phase, centered_slot;
};

static const struct smr_cut smr_cuts[] = {
    {461, 0, 0}, {462, 0, 0},
    {459, 0, 46}, {461, 0, 47}, {462, 0, 48}, {464, 0, 49},
    {430, 2, 0}, {431, 2, 0},
    {429, 2, 25}, {430, 2, 26}, {432, 2, 27}, {433, 2, 28},
};

enum {
    SMR_CUTS = sizeof smr_cuts / sizeof smr_cuts[0],
    SMR_ROWS = SMR_QUIET_ROWS + SMR_CUTS * SMR_ARMS * 2,
};

#define SMR_QUIET ((int8_t *)(&SPP_WORK + 1))
_Static_assert((int)SMR_ROWS <= (int)SPP_ROWS &&
               sizeof SPP_PACKET + sizeof SPP_FIT + sizeof SPP_WORK + SMR_QUIET_ROWS <= ACCU_probe_packet_BYTES - 64,
               "SMR1 keeps its quiet schedule in the existing probe scratch");

static const int8_t smr_quiet_reference[SMR_ARMS] = {
#define SMR_QUIET_COST(mode, cost) [mode] = cost,
#define SMR_SLOT(phase, translated, slot, clocks, paused, enabled)
#include "ifetch_sp_consumer_redirect_slots.inc"
#undef SMR_SLOT
#undef SMR_QUIET_COST
};

static int smr_expected_excess(unsigned phase, bool translated, unsigned slot, unsigned automatic, unsigned mode)
{
    static const struct {
        uint8_t phase, translated, slot;
        int8_t clocks;
        uint16_t paused, enabled;
    } references[] = {
#define SMR_QUIET_COST(mode, cost)
#define SMR_SLOT(phase, translated, slot, clocks, paused, enabled) {phase, translated, slot, clocks, paused, enabled},
#include "ifetch_sp_consumer_redirect_slots.inc"
#undef SMR_SLOT
#undef SMR_QUIET_COST
    };
    for (unsigned i = 0; i < sizeof references / sizeof references[0]; ++i) {
        const unsigned modes = automatic ? references[i].enabled : references[i].paused;
        if (references[i].phase == phase && references[i].translated == translated &&
            references[i].slot == slot && (modes & (1u << mode)))
            return references[i].clocks;
    }
    return INT32_MIN;
}

static int smr_clock_cost(const struct spa_visit *r)
{
    return (int)r->clocks - (392 + 30 * SPA_TERMINAL_SLOT + smt_launch_bias(r->phase));
}

static void smr_run(struct accu_result *result, unsigned profile)
{
    if (!spa_selected(profile)) {
        accu_skip(result, ACCU_SKIP_BOOT_FIXTURE);
        return;
    }
    struct spp_packet *const p = &SPP_PACKET;
    accu_probe_clear_buffers(p, sizeof *p);
    p->header = (struct spa_header){.magic = SMT_MAGIC, .version = 14, .profile = profile, .groups = 1};
    if (!spa_prepare(result, &p->header, spp_capture))
        return;

    struct refresh_vi_horizontal saved;
    struct spa_clock *const g = &p->clock;
    if (!spa_train_waveform(g, &SPP_FIT, &saved, 0x7ff)) {
        p->header.flags |= g->flags;
        return;
    }
    const bool reverse = profile == SMR_REVERSE;
    const int64_t rate = spa_rate(g);
    struct local_bound edge = local_project(&SPP_FIT, spa_line(g, TICKS_READ(), rate));
    for (unsigned i = 0; i < SMR_ROWS; ++i) {
        const bool quiet = i < SMR_QUIET_ROWS;
        /* Quiet controls always precede the active region. Reverse
           each complete walk so every treatment has its own baseline. */
        const unsigned begin = quiet ? 0 : SMR_QUIET_ROWS;
        const unsigned end = quiet ? SMR_QUIET_ROWS : SMR_ROWS;
        const unsigned walk = reverse ? end - 1 - i : i - begin;
        const unsigned point = walk / (SMR_ARMS * 2);
        const unsigned mode = walk / 2 % SMR_ARMS;
        const bool taken = mode & SMR_TAKEN;
        const unsigned arm = SMT_LOADS | ((mode & SMR_STORE) ? SMT_STORES : 0);
        const struct smt_body body = {
            .route_consumer = true, .redirect = taken, .distance = taken ? 2 : 1,
            .dmem = mode & SMR_DMEM, .xor_load = true, .dependent = mode & SMR_DEPENDENT,
        };
        const struct smr_cut *const cut = quiet ? NULL : &smr_cuts[point];
        struct spa_visit *const r = &SPP_WORK;
        *r = (struct spa_visit){.slot = quiet ? SMR_CUTS + point : point,
                                .phase = quiet ? point : cut->phase, .automatic = !(walk & 1)};
        const unsigned quiet_index = (r->phase * SMR_ARMS + mode) * 2 + !r->automatic;
        const unsigned anchor_mode = (mode & SMR_STORE) | (r->phase == 2 ? SMR_TAKEN : 0);
        const unsigned anchor_index = (r->phase * SMR_ARMS + anchor_mode) * 2 + !r->automatic;
        const bool centered = !quiet && cut->centered_slot;
        const int shift = centered ? SMR_QUIET[quiet_index] - SMR_QUIET[anchor_index] : 0;
        const unsigned age = quiet ? SPM_QUIET_AGE : (int)cut->age + shift;
        bool center_selected = false;
        struct spp_row *const out = &p->rows[g->visits++];
        smt_stage(arm, body);
        for (unsigned j = 0; j < 2; ++j)
            if (!spa_witness(&edge, g, &r->witness[j], SPA_WITNESSES * i + j, rate))
                r->flags |= SPA_BAD_WITNESS;
        if (!r->flags) {
            struct spa_launch plan;
            center_selected = centered && smt_center_edge(&plan, g, &edge, rate, r->phase,
                                                           smt_slot_end(cut->centered_slot, r->phase) + 2 * shift);
            if (center_selected || spa_schedule(&plan, g, r, &edge, rate, age))
                spa_measure(r, g, &plan);
            else
                r->flags |= SCR_BAD_PHASE;
        }
        if (r->s.done)
            smt_verify(out, r, arm, body);
        if (!r->flags) {
            for (unsigned j = 2; j < SPA_WITNESSES; ++j)
                if (!spa_witness(&edge, g, &r->witness[j], SPA_WITNESSES * i + j, rate))
                    r->flags |= SPA_BAD_WITNESS;
        }
        if (!r->flags) {
            const int cost = quiet ? smr_clock_cost(r) : SMR_QUIET[quiet_index];
            spp_grade_body(r, g, &edge, rate, cost, SMR_CUTS, SMT_TAP_SECOND, false);
            if (quiet) {
                if (cost < INT8_MIN || cost > INT8_MAX)
                    r->flags |= CBI_BAD_TIMING;
                else
                    SMR_QUIET[quiet_index] = cost;
                if (cost != smr_quiet_reference[mode])
                    r->flags |= CBI_BAD_TIMING;
            } else if (!r->flags) {
                const unsigned tail = 392 - 89 + 30 * (SPA_TERMINAL_SLOT - SMT_TAP_SECOND) - r->half;
                if (r->clocks < tail || r->s.early - r->s.open[2] != (r->clocks - tail) / 2)
                    r->flags |= CBI_BAD_TIMING;
                const unsigned first = r->phase == 2 ? 25 : 46;
                for (unsigned offset = 0; offset < 4; ++offset) {
                    const int32_t end = smt_slot_end(first + offset, r->phase) + 2 * shift;
                    if (r->edge[0] <= end && r->edge[1] > end - 3 &&
                        smt_certify_edge(r, g, rate, end)) {
                        r->classification |= SMT_EXACT_SLOT | offset << SMT_OPERAND_SLOT_SHIFT;
                        const int expected = smr_expected_excess(r->phase, centered, first + offset,
                                                                  r->automatic, mode);
                        if (expected != INT32_MIN && (int)r->clocks != 392 + 30 * SPA_TERMINAL_SLOT +
                                                                       smt_launch_bias(r->phase) + cost + expected)
                            r->flags |= SPA_BAD_APERTURE;
                        break;
                    }
                }
            }
        }
        if (center_selected)
            r->classification |= SMT_CENTER_SELECTED;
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
