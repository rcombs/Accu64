/* SRI1's single SW, ALU, SW, ALU, ALU, LW, LW group in SPL1's
   independent edge fixture. Stores and loads target different IMEM
   pairs, and the loaded registers are retained through closure. */
enum {
    SMT_MAGIC = 0x534d5431, /* SMT1 */
    SMT_FORWARD = 0xbc, SMT_LAST = 0xc5,
    SMT_LATE_FORWARD = 0xcc, SMT_LATE_LAST = 0xd1, SMT_LATE_FIRST_AGE = 492,
    SMT_TIGHT_FORWARD = 0xee, SMT_TIGHT_LAST = 0xf9, SMT_TIGHT_FIRST_AGE = 392,
    SMT_LEAD_FORWARD = 0xfa, SMT_LEAD_LAST = 0xff, SMT_LEAD_FIRST_AGE = 350,
    SMT_REDIRECT_FORWARD = 0x100, SMT_REDIRECT_DMEM = 0x102, SMT_STRAIGHT_DMEM = 0x104,
    SMT_REDIRECT_LAST = 0x105,
    SMT_XOR_FORWARD = 0x106, SMT_XOR_LAST = 0x111,
    SMT_XOR_FIRST_AGE = 386, SMT_XOR_STEP = 40, SMT_XOR_AGES = 42, SMT_XOR_ARMS = 6,
    SMT_FIRST_AGE = 416, SMT_AGE_STEP = 60, SMT_AGES = 66,
    SMT_STORE_FIRST = 10, SMT_STORE_SECOND = SMT_STORE_FIRST + 2,
    SMT_LOAD_FIRST = SMT_STORE_SECOND + 3, SMT_LOAD_SECOND = SMT_LOAD_FIRST + 1,
    SMT_TAP_SECOND = 24, SMT_STORE_COST = 18, SMT_LOAD_COST = 54,
    SMT_TIGHT_LOAD = 12, SMT_BRANCH = SMT_TIGHT_LOAD - 3, SMT_TIGHT_GAPS = 3,
    SMT_REDIRECT_COST = -30, SMT_TURN_FIRST_SLOT = -18,
    SMT_ROWS = (SMT_AGES + SCR_PHASES) * SPP_ARMS * 2,
};
enum { SMT_STORES = 1, SMT_LOADS = 2 };
extern const uint32_t smt_words[], smt_redirect_words[], smt_xor_words[];

struct smt_body {
    bool late_loads;
    bool redirect, dmem;
    bool xor_load, dependent;
    unsigned distance; /* Tight layout when nonzero, in instruction slots. */
};

_Static_assert((int)SMT_ROWS == (int)SPP_ROWS && SMT_STORE_FIRST > SPA_TAP_FIRST &&
               2 * SMT_XOR_ARMS * (SMT_XOR_AGES + SCR_PHASES) == SMT_ROWS &&
               SMT_TIGHT_LOAD - SMT_TIGHT_GAPS > SPA_TAP_FIRST && SMT_TIGHT_LOAD < SMT_TAP_SECOND &&
               SMT_LOAD_SECOND + 1 < SMT_TAP_SECOND && SMT_TAP_SECOND < SPA_TERMINAL_SLOT &&
               SFI_IMEM + 8 < SMT_SOURCE - 4 && SMT_SOURCE + 8 < SCR_IMEM &&
               SFI_DMEM + 8 < SMT_DMEM_SOURCE - 4 && SMT_DMEM_SOURCE + 8 < SCR_DMEM,
               "SMT1 reuses the complete SPP1 packet and keeps both data pairs outside the image");

static uint32_t smt_instruction(unsigned word, unsigned arm, struct smt_body body)
{
    if (word == 1)
        return spm_words[0]; /* Both pairs use the same prepared SP base. */
    if (word == 3 || word == 4)
        return spl_words[word - 3];
    if (body.xor_load) {
        if (word == 5 || word == 6)
            return smt_xor_words[word - 5];
        if (word == SMT_TIGHT_LOAD + 1)
            return smt_xor_words[2 + body.dependent];
    }
    if (body.distance) {
        if (body.redirect && (word == SMT_BRANCH || word == SMT_TIGHT_LOAD - 1))
            return smt_redirect_words[word - SMT_BRANCH];
        if (word == SMT_TIGHT_LOAD - body.distance && (arm & SMT_STORES))
            return spm_words[SPM_IMEM];
        if (word == SMT_TIGHT_LOAD && (arm & SMT_LOADS))
            return body.dmem ? smt_redirect_words[3] : smt_words[2];
    } else {
        if (word == 5)
            return smt_words[0];
        if (word == SMT_STORE_FIRST && (arm & SMT_STORES))
            return spm_words[SPM_IMEM];
        if (word == SMT_STORE_SECOND && (arm & SMT_STORES))
            return smt_words[1];
        if (arm & SMT_LOADS) {
            if (word == SMT_LOAD_FIRST + (unsigned)body.late_loads)
                return smt_words[2];
            if (word == SMT_LOAD_SECOND + (unsigned)body.late_loads)
                return smt_words[3];
            if (body.late_loads && word == SMT_LOAD_FIRST)
                return spa_body[SMT_LOAD_SECOND + 1];
        }
    }
    if (word == SMT_TAP_SECOND)
        return spa_body[SPA_TAP_SECOND];
    if (word == SPA_TAP_SECOND)
        return spa_body[SPA_TAP_SECOND + 1];
    return spa_body[word];
}

static void smt_stage(unsigned arm, struct smt_body body)
{
    volatile uint32_t *const code = (void *)SCR_IMEM;
    volatile uint32_t *const source = (void *)((body.dmem ? SMT_DMEM_SOURCE : SMT_SOURCE) - 4);
    const unsigned seed = body.dmem ? 8 : 4;
    for (unsigned i = 0; i < SPA_WORDS; ++i)
        code[i] = smt_instruction(i, arm, body);
    for (unsigned i = 0; i < 4; ++i) {
        sfi_memory[SPM_IMEM - 1][i] = scs_word(i);
        source[i] = scs_word(seed + i);
    }
    __asm__ volatile("sync" ::: "memory");
}

static void smt_verify(struct spp_row *out, struct spa_visit *r, unsigned arm, struct smt_body body)
{
    volatile const uint32_t *const source = (void *)((body.dmem ? SMT_DMEM_SOURCE : SMT_SOURCE) - 4);
    const unsigned seed = body.dmem ? 8 : 4;
    for (unsigned i = 0; i < 4; ++i) {
        const uint32_t dst = sfi_memory[SPM_IMEM - 1][i];
        const uint32_t src = source[i];
        uint32_t expected = scs_word(i);
        if ((arm & SMT_STORES) && (i == 1 || (i == 2 && !body.distance)))
            expected = i == 1 ? SCR_PRIME_WORD : SMT_SECOND_DATA;
        if (dst != expected || src != scs_word(seed + i))
            r->flags |= SCR_BAD_WORD;
        if (i == 1 || i == 2) {
            out->words[i - 1] = dst;
            out->words[i + 1] = src;
        }
    }
    /* SCR's absolute call leaves its two BANK slots free for the
       load results, written by the caller after the closing triplet. */
    const unsigned first = arm & SMT_LOADS ? scs_word(seed + 1) : 0x6211;
    const unsigned second = body.xor_load ? (scs_word(seed + 1) ^ SCR_PRIME_WORD) :
                            (arm & SMT_LOADS) && !body.distance ? scs_word(6) : 0x6212;
    if (r->s.edge[0] != first || r->s.edge[1] != second)
        r->flags |= SCR_BAD_WORD;
    volatile const uint32_t *const code = (void *)SCR_IMEM;
    for (unsigned i = 0; i < SPA_WORDS; ++i)
        if (code[i] != smt_instruction(i, arm, body))
            r->flags |= SCR_BAD_CODE;
}

static bool smt_exposed(int offset)
{
    return offset == 0 || offset == 1 || offset == 8;
}

static bool smt_stalls(int slot, unsigned arm, bool late_loads)
{
    if (arm & SMT_STORES) {
        if (slot < 72)
            return slot == 26 || slot == 27 || slot == 34 || slot == 45 || slot == 46 || slot == 60;
        slot -= 12;
    }
    if (arm & SMT_LOADS) {
        /* The two LWs split two 38-slot groups into four 19-slot
           turns. Moving the pair leaves one more ordinary
           20-slot turn before the group begins. */
        const int first = late_loads ? 80 : 60;
        const int after = first + 4 * 19;
        if (slot >= after)
            return smt_exposed((slot - after) % 20);
        if (slot >= first)
            return smt_exposed((slot - first) % 19);
    }
    return slot >= 20 && smt_exposed((slot - 20) % 20);
}

static int smt_edge_slot(int half_clocks)
{
    return half_clocks / 3 + (half_clocks % 3 > 0) - 260;
}

static unsigned smt_tight_excess(int slot, unsigned arm, unsigned distance)
{
    if (arm & SMT_LOADS) {
        const bool adjacent = arm == (SMT_STORES | SMT_LOADS) && distance == 1;
        const int first = 19 + 6 * (arm & SMT_STORES);
        /* One slot separates the two short turns from the ordinary cadence. */
        const int after = first + 2 * 19 + 1;
        if (slot >= after)
            return smt_exposed((slot - after) % 20) ? 3 : 0;
        if (adjacent && slot >= 18) {
            switch (slot) {
            case 20: case 46:
                return 6;
            case 18: case 19: case 33: case 34:
            case 44: case 45: case 52: case 53:
                return 3;
            default:
                return 0;
            }
        }
        if (slot >= first)
            return slot < after - 1 && smt_exposed((slot - first) % 19) ? 3 : 0;
    }
    const int store = 40 - 20 * (int)distance;
    if ((arm & SMT_STORES) && slot >= store - 1) {
        const int offset = slot - store;
        if (offset < 26)
            return offset == -1 || offset == 0 || offset == 14 ? 3 : 0;
        return smt_exposed((offset - 26) % 20) ? 3 : 0;
    }
    const int offset = slot % 20;
    return smt_exposed(offset < 0 ? offset + 20 : offset) ? 3 : 0;
}

static int smt_xor_excess(int slot, const struct spa_visit *r, unsigned arm, unsigned gap)
{
    static const struct {
        uint8_t gap, arm;
        int8_t slot;
        uint8_t clocks, paused, enabled;
    } references[] = {
#define SMT_XOR_SLOT(gap, arm, slot, clocks, paused, enabled) {gap, arm, slot, clocks, paused, enabled},
#include "ifetch_sp_xor_slots.inc"
#undef SMT_XOR_SLOT
    };
    for (unsigned i = 0; i < sizeof references / sizeof references[0]; ++i) {
        const unsigned phases = r->automatic ? references[i].enabled : references[i].paused;
        if (references[i].slot == slot && references[i].arm == arm &&
            references[i].gap == gap && (phases & (1u << r->phase)))
            return references[i].clocks;
    }
    return -1;
}

static void smt_grade(struct spa_visit *r, const struct spa_clock *g, const struct local_bound *edge,
                      int64_t rate, unsigned arm, struct smt_body body)
{
    /* VR4300 UM §§4.3 and 4.9 cover the dependent load interlock and
       posted store. STT1/SPU1 and the quiet SMT1 controls place the
       extra three clocks on the adjacent store/load pair. */
    const unsigned pair_cost = (arm & SMT_STORES) * SMT_STORE_COST + (arm >> 1) * SMT_LOAD_COST;
    const bool interlock = body.dependent && body.distance == 1 && arm == (SMT_STORES | SMT_LOADS);
    const int cost = (body.distance ? (int)pair_cost / 2 : (int)pair_cost) +
                     (body.redirect ? SMT_REDIRECT_COST : 0) + (interlock ? 3 : 0);
    spp_grade_body(r, g, edge, rate, cost, body.xor_load ? SMT_XOR_AGES : SMT_AGES, SMT_TAP_SECOND);
    if (r->flags || r->classification != SPA_CROSSING_CLASS)
        return;

    static const uint8_t bias[] = {0, 2, 1};
    const unsigned phase_bias = bias[r->phase % 3];
    const unsigned observed_tap = r->s.early - r->s.open[2];
    const unsigned quiet = 392 + 30 * SPA_TERMINAL_SLOT + phase_bias + cost;
    const unsigned tap = 89 + phase_bias + r->half + 30 * SMT_TAP_SECOND + cost;
    const int first = smt_edge_slot(r->edge[0] - 2 * (int)phase_bias);
    const int last = smt_edge_slot(r->edge[1] - 2 * (int)phase_bias);
    if (body.distance) {
        /* Verify the measured cost landed between the original taps
           before testing the straight-body slot prediction. */
        const unsigned closing_tail = quiet - tap;
        if (r->clocks < closing_tail || observed_tap != (r->clocks - closing_tail) / 2) {
            r->flags |= CBI_BAD_TIMING;
            return;
        }
        if (body.redirect || body.dmem)
            return;
        /* Keep the dependent grade within its exact Count phase and RI
           setting. The whole closed bank interval must agree. */
        if (body.dependent) {
            const int predicted = smt_xor_excess(first, r, arm, body.distance - 1);
            if (predicted < 0)
                return;
            for (int slot = first + 1; slot <= last; ++slot)
                if (smt_xor_excess(slot, r, arm, body.distance - 1) != predicted)
                    return;
            if (r->clocks != quiet + (unsigned)predicted)
                r->flags |= SPA_BAD_APERTURE;
            return;
        }
        if (first < SMT_TURN_FIRST_SLOT)
            return;
        const unsigned predicted = smt_tight_excess(first, arm, body.distance);
        for (int slot = first + 1; slot <= last; ++slot)
            if (smt_tight_excess(slot, arm, body.distance) != predicted)
                return;
        if (r->clocks != quiet + predicted)
            r->flags |= SPA_BAD_APERTURE;
        return;
    }
    /* The independent BANK interval is closed. Both endpoint slots
       participate, with one shared cost for the duration and stamp. */
    for (int slot = first; slot <= last; ++slot) {
        const unsigned extra = smt_stalls(slot, arm, body.late_loads) ? 3 : 0;
        if (r->clocks == quiet + extra && observed_tap == (tap + extra) / 2)
            return;
    }
    r->flags |= SPA_BAD_APERTURE;
}

static void smt_run(struct accu_result *result, unsigned profile)
{
    if (!spa_selected(profile)) {
        accu_skip(result, ACCU_SKIP_BOOT_FIXTURE);
        return;
    }
    struct spp_packet *const p = &SPP_PACKET;
    accu_probe_clear_buffers(p, sizeof *p);
    const bool tight = profile >= SMT_TIGHT_FORWARD;
    const bool xor_load = profile >= SMT_XOR_FORWARD;
    p->header = (struct spa_header){.magic = SMT_MAGIC, .version = xor_load ? 8 : tight ? 5 : 2,
                                    .profile = profile, .groups = 1};
    if (!spa_prepare(result, &p->header, spp_capture))
        return;

    struct refresh_vi_horizontal saved;
    struct spa_clock *const g = &p->clock;
    if (!spa_train_waveform(g, &SPP_FIT, &saved, 0x7ff)) {
        p->header.flags |= g->flags;
        return;
    }
    const bool new_geometry = profile >= SMT_REDIRECT_FORWARD && profile <= SMT_REDIRECT_LAST;
    const bool leading = profile >= SMT_LEAD_FORWARD && profile <= SMT_LEAD_LAST;
    const bool late_loads = !tight && profile >= SMT_LATE_FORWARD;
    const unsigned first_profile = xor_load ? SMT_XOR_FORWARD :
                                   new_geometry ? SMT_REDIRECT_FORWARD : leading ? SMT_LEAD_FORWARD :
                                   tight ? SMT_TIGHT_FORWARD : late_loads ? SMT_LATE_FORWARD : SMT_FORWARD;
    const unsigned index = profile - first_profile;
    struct smt_body body = {
        .late_loads = late_loads,
        .redirect = new_geometry && profile < SMT_STRAIGHT_DMEM,
        .dmem = new_geometry && profile >= SMT_REDIRECT_DMEM,
        .xor_load = xor_load,
        .distance = xor_load ? 1 + index / 2 % 2 :
                    new_geometry ? 2 : tight ? 1 + index / 2 % SMT_TIGHT_GAPS : 0,
    };
    const unsigned panel = xor_load ? index / 4 : new_geometry ? 0 :
                           tight ? index / (2 * SMT_TIGHT_GAPS) : index / 2;
    const unsigned base_age = xor_load ? SMT_XOR_FIRST_AGE :
                              leading ? SMT_LEAD_FIRST_AGE : tight ? SMT_TIGHT_FIRST_AGE :
                              late_loads ? SMT_LATE_FIRST_AGE : SMT_FIRST_AGE;
    const unsigned first_age = base_age + panel * (xor_load ? SMT_XOR_STEP : SMT_AGE_STEP);
    const bool reverse = index & 1;
    const unsigned ages = xor_load ? SMT_XOR_AGES : SMT_AGES;
    const unsigned arms = xor_load ? SMT_XOR_ARMS : SPP_ARMS;
    /* The no-LW arms share the independent XOR. Each LW arm gets
       successive independent and dependent visits at the same age. */
    static const uint8_t xor_arms[SMT_XOR_ARMS] = {0, 1, 2, 2, 3, 3};
    const int64_t rate = spa_rate(g);
    struct local_bound edge = local_project(&SPP_FIT, spa_line(g, TICKS_READ(), rate));
    for (unsigned i = 0; i < SMT_ROWS; ++i) {
        const unsigned order = reverse ? SMT_ROWS - 1 - i : i;
        const unsigned treatment = order / 2 % arms;
        const unsigned arm = xor_load ? xor_arms[treatment] : treatment;
        body.dependent = xor_load && treatment >= 2 && (treatment & 1);
        struct spa_visit *const r = &SPP_WORK;
        *r = (struct spa_visit){.slot = order / (2 * arms), .automatic = !(order & 1)};
        r->phase = r->slot % SCR_PHASES;
        const unsigned age = r->slot < ages ? first_age + r->slot : SPM_QUIET_AGE;
        struct spp_row *const out = &p->rows[g->visits++];
        smt_stage(arm, body);
        for (unsigned j = 0; j < 2; ++j)
            if (!spa_witness(&edge, g, &r->witness[j], SPA_WITNESSES * i + j, rate))
                r->flags |= SPA_BAD_WITNESS;
        if (!r->flags) {
            struct spa_launch plan;
            if (spa_schedule(&plan, g, r, &edge, rate, age))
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
            if (!r->flags)
                smt_grade(r, g, &edge, rate, arm, body);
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
