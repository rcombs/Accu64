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
    SMT_FOCUS_FORWARD = 0x112, SMT_FOCUS_REVERSE = 0x113,
    SMT_OPERAND_FORWARD = 0x114, SMT_OPERAND_REVERSE = 0x115,
    SMT_FOCUS_SWEEP = 7, SMT_FOCUS_AGES = SMT_FOCUS_SWEEP + 1, SMT_FOCUS_ARMS = 4,
    SMT_EXACT_SLOT = 0x100, SMT_CENTER_SELECTED = 0x200,
    SMT_FOCUS_ROWS = 2 * (SMT_FOCUS_AGES + SCR_PHASES) * SMT_FOCUS_ARMS,
    SMT_FIRST_AGE = 416, SMT_AGE_STEP = 60, SMT_AGES = 66,
    SMT_STORE_FIRST = 10, SMT_STORE_SECOND = SMT_STORE_FIRST + 2,
    SMT_LOAD_FIRST = SMT_STORE_SECOND + 3, SMT_LOAD_SECOND = SMT_LOAD_FIRST + 1,
    SMT_TAP_SECOND = 24, SMT_STORE_COST = 18, SMT_LOAD_COST = 54,
    SMT_TIGHT_LOAD = 12, SMT_BRANCH = SMT_TIGHT_LOAD - 3, SMT_TIGHT_GAPS = 3,
    SMT_REDIRECT_COST = -30, SMT_TURN_FIRST_SLOT = -18,
    SMT_ROWS = (SMT_AGES + SCR_PHASES) * SPP_ARMS * 2,
};
enum { SMT_STORES = 1, SMT_LOADS = 2 };
enum {
    SMT_SOURCE_T1 = 1, SMT_LOAD_T1 = 2, SMT_SOURCE_RIGHT = 4, SMT_ADDU = 8, SMT_OPERAND_ARMS = 10,
    SMT_OPERAND_FIRST = 18, SMT_OPERAND_LAST = 21, SMT_OPERAND_SLOT_SHIFT = 10,
};
enum {
    SMT_PRELOAD_S4, SMT_POISON_T1 = SMT_PRELOAD_S4 + 2, SMT_LW_T1,
    SMT_XOR_RIGHT, SMT_ADDU_LEFT = SMT_XOR_RIGHT + 2, SMT_CAPTURE_T1 = SMT_ADDU_LEFT + 2,
};
extern const uint32_t smt_words[], smt_redirect_words[], smt_xor_words[];
extern const uint32_t smt_operand_words[], scr_edge_ri_capture[], smt_route_sentinel[];

struct smt_body {
    bool late_loads;
    bool redirect, dmem;
    bool route_consumer;
    bool xor_load, dependent, delayed, operand_matrix;
    unsigned distance; /* Tight layout when nonzero, in instruction slots. */
    unsigned operands;
};

struct smt_focus {
    unsigned arm, first_age, phase, slot, automatic, excess;
};

/* Phase 688 and reciprocal SMT1 direct boots. Other refresh states
   and delayed consumers use the same aperture as timing controls. */
static const struct smt_focus smt_focus_cases[] = {
    {SMT_LOADS, 418, 5, 20, 1, 6},
    {SMT_STORES | SMT_LOADS, 459, 0, 48, 0, 0},
};
enum { SMT_FOCUS_CASES = sizeof smt_focus_cases / sizeof smt_focus_cases[0] };

/* Fixed independent visits. Each one is evaluated separately against
   its own enabled BANK witnesses and its treatment's quiet visit. */
static const uint8_t smt_operand_centers[] = {18, 19, 20, 21, 20, 18, 19, 20, 21, 20};
enum {
    SMT_OPERAND_AGES = SMT_FOCUS_SWEEP + sizeof smt_operand_centers / sizeof smt_operand_centers[0],
    SMT_OPERAND_ROWS = 2 * (SMT_OPERAND_AGES + SCR_PHASES) * SMT_OPERAND_ARMS,
};

_Static_assert((int)SMT_ROWS == (int)SPP_ROWS && SMT_STORE_FIRST > SPA_TAP_FIRST &&
               2 * SMT_XOR_ARMS * (SMT_XOR_AGES + SCR_PHASES) == SMT_ROWS &&
               SMT_FOCUS_CASES * SMT_FOCUS_ROWS <= SMT_ROWS &&
               (int)SMT_OPERAND_ROWS <= (int)SMT_ROWS &&
               SMT_TIGHT_LOAD - SMT_TIGHT_GAPS > SPA_TAP_FIRST && SMT_TIGHT_LOAD < SMT_TAP_SECOND &&
               SMT_LOAD_SECOND + 1 < SMT_TAP_SECOND && SMT_TAP_SECOND < SPA_TERMINAL_SLOT &&
               SFI_IMEM + 8 < SMT_SOURCE - 4 && SMT_SOURCE + 8 < SCR_IMEM &&
               SFI_DMEM + 8 < SMT_DMEM_SOURCE - 4 && SMT_DMEM_SOURCE + 8 < SCR_DMEM,
               "SMT1 reuses the complete SPP1 packet and keeps both data pairs outside the image");

static uint32_t smt_instruction(unsigned word, unsigned arm, struct smt_body body)
{
    if (word == 1)
        return spm_words[0]; /* Both pairs use the same prepared SP base. */
    if (word == 4 || (word == 3 && !body.operand_matrix))
        return spl_words[word - 3];
    if (body.operand_matrix) {
        const bool load_t1 = body.operands & SMT_LOAD_T1;
        const bool source_t1 = body.operands & SMT_SOURCE_T1;
        if (word == 5 || word == 6)
            return load_t1 ? smt_operand_words[SMT_PRELOAD_S4 + word - 5] : smt_xor_words[word - 5];
        if (word == 7)
            return load_t1 ? smt_operand_words[SMT_POISON_T1] : spl_words[0];
        if (word == SMT_TIGHT_LOAD)
            return load_t1 ? smt_operand_words[SMT_LW_T1] : smt_words[2];
        if (word == SMT_TIGHT_LOAD + 1) {
            if (body.operands & SMT_ADDU)
                return smt_operand_words[SMT_ADDU_LEFT + source_t1];
            if (body.operands & SMT_SOURCE_RIGHT)
                return smt_operand_words[SMT_XOR_RIGHT + source_t1];
            return smt_xor_words[3 - source_t1];
        }
    } else if (body.xor_load) {
        if (word == 5 || word == 6)
            return smt_xor_words[word - 5];
        /* Exchange the XOR and the following independent ALU. The
           LW, live result registers and post-operation tap stay fixed. */
        if (word == SMT_TIGHT_LOAD + 1 + body.delayed)
            return smt_xor_words[2 + body.dependent];
        if (word == SMT_TIGHT_LOAD + 1 && body.delayed)
            return spa_body[word + 1];
    }
    if (body.distance) {
        if (body.route_consumer && body.redirect && word == SMT_TIGHT_LOAD - 1)
            return smt_route_sentinel[0];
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
    const unsigned seed = body.dmem && !body.route_consumer ? 8 : 4;
    for (unsigned i = 0; i < SPA_WORDS; ++i)
        code[i] = smt_instruction(i, arm, body);
    for (unsigned i = 0; i < 4; ++i) {
        sfi_memory[SPM_IMEM - 1][i] = scs_word(i);
        source[i] = scs_word(seed + i);
        if (body.route_consumer) {
            volatile uint32_t *const other = (void *)((body.dmem ? SMT_SOURCE : SMT_DMEM_SOURCE) - 4);
            other[i] = scs_word(seed + i);
        }
    }
    __asm__ volatile("sync" ::: "memory");
}

static void smt_verify(struct spp_row *out, struct spa_visit *r, unsigned arm, struct smt_body body)
{
    volatile const uint32_t *const source = (void *)((body.dmem ? SMT_DMEM_SOURCE : SMT_SOURCE) - 4);
    const unsigned seed = body.dmem && !body.route_consumer ? 8 : 4;
    for (unsigned i = 0; i < 4; ++i) {
        const uint32_t dst = sfi_memory[SPM_IMEM - 1][i];
        const uint32_t src = source[i];
        uint32_t expected = scs_word(i);
        if ((arm & SMT_STORES) && (i == 1 || (i == 2 && !body.distance)))
            expected = i == 1 ? SCR_PRIME_WORD : SMT_SECOND_DATA;
        if (dst != expected || src != scs_word(seed + i))
            r->flags |= SCR_BAD_WORD;
        if (body.route_consumer) {
            volatile const uint32_t *const other = (void *)((body.dmem ? SMT_SOURCE : SMT_DMEM_SOURCE) - 4);
            if (other[i] != scs_word(seed + i))
                r->flags |= SCR_BAD_WORD;
        }
        if (i == 1 || i == 2) {
            out->words[i - 1] = dst;
            out->words[i + 1] = src;
        }
    }
    /* SCR's absolute call leaves its two BANK slots free for the
       load results, written by the caller after the closing triplet. */
    const unsigned first = arm & SMT_LOADS ? scs_word(seed + 1) : 0x6211;
    const unsigned second = body.operand_matrix && (body.operands & SMT_ADDU) ? first + SCR_PRIME_WORD :
                            body.xor_load ? (scs_word(seed + 1) ^ SCR_PRIME_WORD) :
                            (arm & SMT_LOADS) && !body.distance ? scs_word(6) : 0x6212;
    if (r->s.edge[0] != first || r->s.edge[1] != second ||
        (body.operand_matrix && r->s.ri[0] != first))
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

static int smt_launch_bias(unsigned phase)
{
    static const uint8_t bias[] = {0, 2, 1};
    return bias[phase % 3];
}

static int32_t smt_slot_end(unsigned slot, unsigned phase)
{
    return 3 * ((int32_t)slot + 260) + 2 * smt_launch_bias(phase);
}

static bool smt_center_edge(struct spa_launch *selected, const struct spa_clock *g,
                            const struct local_bound *clock, int64_t rate, unsigned phase, int32_t right)
{
    const unsigned residue = phase / 2, half = phase & 1;
    /* The full search can consume the usual 500 us opening lead.
       Start with a separate lead while automatic refresh is enabled. */
    unsigned line = spa_line(g, TICKS_READ() + TICKS_FROM_MS(8), rate) + 1;
    int32_t best_margin = INT32_MIN;
    for (unsigned i = 0; i < SPA_FORECAST; ++i, ++line) {
        struct local_bound edge = {.lo = INT32_MIN, .hi = INT32_MAX, .line = line};
        local_intersect(&edge, clock, &g->rates, line);
        const uint32_t base = line * g->period;
        const uint32_t approximate = g->base + base +
            (edge.lo + (edge.hi - edge.lo) / 2 - right + 1 - 2 * (int32_t)half) / 4;
        const uint32_t aligned = approximate + (residue + 3 - (approximate - g->origin) % 3) % 3;
        for (unsigned candidate = 0; candidate < 2; ++candidate) {
            const uint32_t target = aligned - 3 * candidate;
            /* Reserve time for the search itself as well as the usual guard. */
            if ((int32_t)(target - TICKS_READ()) < (int32_t)TICKS_FROM_MS(2))
                continue;
            const int32_t opening = 4 * (int32_t)(target - g->base - base) + 2 * (int32_t)half;
            const int32_t left_margin = edge.lo - opening - (right - 2);
            const int32_t right_margin = right + opening - edge.hi;
            const int32_t margin = left_margin < right_margin ? left_margin : right_margin;
            if (margin > best_margin) {
                *selected = (struct spa_launch){target, line, half, edge.lo, edge.hi};
                best_margin = margin;
            }
        }
        if (best_margin >= 0)
            return true;
    }
    return best_margin != INT32_MIN &&
           (int32_t)(selected->target - TICKS_READ()) >= (int32_t)TICKS_FROM_US(500);
}

static bool smt_center_slot(struct spa_launch *selected, const struct spa_clock *g,
                            const struct local_bound *clock, int64_t rate, unsigned phase, unsigned slot)
{
    return smt_center_edge(selected, g, clock, rate, phase, smt_slot_end(slot, phase));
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

static int smt_operand_excess(unsigned slot, unsigned automatic, unsigned treatment)
{
    static const struct {
        uint8_t slot, clocks;
        uint16_t paused, enabled;
    } references[] = {
#define SMT_OPERAND_SLOT(slot, clocks, paused, enabled) {slot, clocks, paused, enabled},
#include "ifetch_sp_operand_slots.inc"
#undef SMT_OPERAND_SLOT
    };
    for (unsigned i = 0; i < sizeof references / sizeof references[0]; ++i) {
        const unsigned treatments = automatic ? references[i].enabled : references[i].paused;
        if (references[i].slot == slot && (treatments & (1u << treatment)))
            return references[i].clocks;
    }
    return -1;
}

static bool smt_certify_edge(struct spa_visit *r, const struct spa_clock *g, int64_t rate, int32_t right)
{
    struct local_bound bounds[SPA_WITNESSES + 1];
    for (unsigned i = 0; i < SPA_WITNESSES; ++i) {
        const struct dsr_clock_marker *const witness = &r->witness[i];
        const unsigned line = spa_line(g, witness->pre[RCS_PRE_COUNT - 1].hi, rate) + 1;
        if (!local_bound(&bounds[i], witness, g->base, g->period, line, false)) {
            r->flags |= SPA_BAD_WITNESS;
            return false;
        }
    }
    const int32_t opening = 4 * (int32_t)(r->s.open[2] - g->base - r->line * g->period) + 2 * (int32_t)r->half;
    bounds[SPA_WITNESSES] = (struct local_bound){opening + r->edge[0], opening + r->edge[1], r->line, false};
    struct ros_rates feasible = g->rates;
    for (unsigned i = 0; i <= SPA_WITNESSES; ++i) {
        for (unsigned j = 0; j <= SPA_WITNESSES; ++j) {
            if (bounds[i].lo != INT32_MIN && bounds[j].hi != INT32_MAX &&
                !ros_limit(&feasible, bounds[i].lo, bounds[i].line, bounds[j].hi, bounds[j].line, false)) {
                r->flags |= LOCAL_BAD_FIT;
                return false;
            }
        }
    }

    /* The normalized slot is (end - 3, end]. Ask whether either
       outside half-space is feasible before rounding any projection. */
    const int32_t end = opening + right;
    struct ros_rates below = feasible, above = feasible;
    bool can_be_below = true, can_be_above = true;
    for (unsigned i = 0; i <= SPA_WITNESSES; ++i) {
        const struct local_bound *const bound = &bounds[i];
        if (can_be_below && bound->lo != INT32_MIN)
            can_be_below = ros_limit(&below, bound->lo, bound->line, end - 3, r->line, false);
        if (can_be_above && bound->hi != INT32_MAX)
            can_be_above = ros_limit(&above, end, r->line, bound->hi, bound->line, true);
    }
    return !can_be_below && !can_be_above;
}

static bool smt_certify_slot(struct spa_visit *r, const struct spa_clock *g, int64_t rate, unsigned slot)
{
    return smt_certify_edge(r, g, rate, smt_slot_end(slot, r->phase));
}

static void smt_grade(struct spa_visit *r, const struct spa_clock *g, const struct local_bound *edge,
                      int64_t rate, unsigned arm, struct smt_body body, const struct smt_focus *focus)
{
    /* VR4300 UM §§4.3 and 4.9 cover the dependent load interlock and
       posted store. STT1/SPU1 and the quiet SMT1 controls place the
       extra three clocks on the adjacent store/load pair. */
    const unsigned pair_cost = (arm & SMT_STORES) * SMT_STORE_COST + (arm >> 1) * SMT_LOAD_COST;
    const bool interlock = body.dependent && !body.delayed && body.distance == 1 && arm == (SMT_STORES | SMT_LOADS);
    const int cost = (body.distance ? (int)pair_cost / 2 : (int)pair_cost) +
                     (body.redirect ? SMT_REDIRECT_COST : 0) + (interlock ? 3 : 0);
    const unsigned ages = body.operand_matrix ? SMT_OPERAND_AGES :
                          focus ? SMT_FOCUS_AGES : body.xor_load ? SMT_XOR_AGES : SMT_AGES;
    spp_grade_body(r, g, edge, rate, cost, ages, SMT_TAP_SECOND, true);
    if (r->flags || r->classification != SPA_CROSSING_CLASS)
        return;

    const int phase_bias = smt_launch_bias(r->phase);
    const unsigned observed_tap = r->s.early - r->s.open[2];
    const unsigned quiet = 392 + 30 * SPA_TERMINAL_SLOT + phase_bias + cost;
    const unsigned tap = 89 + phase_bias + r->half + 30 * SMT_TAP_SECOND + cost;
    const int first = smt_edge_slot(r->edge[0] - 2 * phase_bias);
    const int last = smt_edge_slot(r->edge[1] - 2 * phase_bias);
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
        if (body.operand_matrix) {
            for (int slot = first; slot <= last && slot <= SMT_OPERAND_LAST; ++slot) {
                if (slot >= SMT_OPERAND_FIRST && smt_certify_slot(r, g, rate, slot)) {
                    r->classification |= SMT_EXACT_SLOT |
                                         (unsigned)(slot - SMT_OPERAND_FIRST) << SMT_OPERAND_SLOT_SHIFT;
                    const int extra = smt_operand_excess(slot, r->automatic, body.operands);
                    if (extra >= 0 && r->clocks != quiet + (unsigned)extra)
                        r->flags |= SPA_BAD_APERTURE;
                    break;
                }
            }
            return;
        }
        if (focus && smt_certify_slot(r, g, rate, focus->slot)) {
            r->classification |= SMT_EXACT_SLOT;
            if (body.dependent && !body.delayed && r->automatic == focus->automatic &&
                r->clocks != quiet + focus->excess)
                r->flags |= SPA_BAD_APERTURE;
        }
        /* Keep the dependent grade within its exact Count phase and RI
           setting. The whole closed bank interval must agree. */
        if (body.dependent) {
            if (focus)
                return;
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
    const bool focused = profile >= SMT_FOCUS_FORWARD;
    const bool operand_matrix = profile >= SMT_OPERAND_FORWARD;
    p->header = (struct spa_header){.magic = SMT_MAGIC,
                                    .version = operand_matrix ? 12 : focused ? 10 : xor_load ? 8 : tight ? 5 : 2,
                                    .profile = profile, .groups = 1};
    if (!spa_prepare(result, &p->header, spp_capture))
        return;
    if (operand_matrix) {
        void *const capture = (void *)(SCR_RUNNER + 4 * (scr_edge_ri_capture - scr_runner));
        accu_install_code(capture, &smt_operand_words[SMT_CAPTURE_T1], sizeof(uint32_t));
    }

    struct refresh_vi_horizontal saved;
    struct spa_clock *const g = &p->clock;
    if (!spa_train_waveform(g, &SPP_FIT, &saved, 0x7ff)) {
        p->header.flags |= g->flags;
        return;
    }
    const bool new_geometry = profile >= SMT_REDIRECT_FORWARD && profile <= SMT_REDIRECT_LAST;
    const bool leading = profile >= SMT_LEAD_FORWARD && profile <= SMT_LEAD_LAST;
    const bool late_loads = !tight && profile >= SMT_LATE_FORWARD;
    const unsigned first_profile = operand_matrix ? SMT_OPERAND_FORWARD :
                                   focused ? SMT_FOCUS_FORWARD : xor_load ? SMT_XOR_FORWARD :
                                   new_geometry ? SMT_REDIRECT_FORWARD : leading ? SMT_LEAD_FORWARD :
                                   tight ? SMT_TIGHT_FORWARD : late_loads ? SMT_LATE_FORWARD : SMT_FORWARD;
    const unsigned index = profile - first_profile;
    struct smt_body body = {
        .late_loads = late_loads,
        .redirect = new_geometry && profile < SMT_STRAIGHT_DMEM,
        .dmem = new_geometry && profile >= SMT_REDIRECT_DMEM,
        .xor_load = xor_load,
        .operand_matrix = operand_matrix,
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
    const unsigned ages = operand_matrix ? SMT_OPERAND_AGES : focused ? SMT_FOCUS_AGES :
                          xor_load ? SMT_XOR_AGES : SMT_AGES;
    const unsigned arms = operand_matrix ? SMT_OPERAND_ARMS : focused ? SMT_FOCUS_ARMS :
                          xor_load ? SMT_XOR_ARMS : SPP_ARMS;
    const unsigned visits = operand_matrix ? SMT_OPERAND_ROWS : focused ? SMT_FOCUS_CASES * SMT_FOCUS_ROWS : SMT_ROWS;
    /* The no-LW arms share the independent XOR. Each LW arm gets
       successive independent and dependent visits at the same age. */
    static const uint8_t xor_arms[SMT_XOR_ARMS] = {0, 1, 2, 2, 3, 3};
    const int64_t rate = spa_rate(g);
    struct local_bound edge = local_project(&SPP_FIT, spa_line(g, TICKS_READ(), rate));
    for (unsigned i = 0; i < visits; ++i) {
        const unsigned order = reverse ? visits - 1 - i : i;
        const struct smt_focus *const focus = operand_matrix ? &smt_focus_cases[0] :
                                              focused ? &smt_focus_cases[order / SMT_FOCUS_ROWS] : NULL;
        const unsigned treatment = order / 2 % arms;
        const unsigned arm = focus ? focus->arm : xor_load ? xor_arms[treatment] : treatment;
        body.dependent = xor_load && (focus || treatment >= 2) && (treatment & 1);
        body.delayed = focus && !operand_matrix && treatment >= 2;
        if (operand_matrix) {
            body.operands = treatment;
            body.dependent = !!(treatment & SMT_LOAD_T1) == !!(treatment & SMT_SOURCE_T1);
        }
        struct spa_visit *const r = &SPP_WORK;
        *r = (struct spa_visit){.slot = (focus && !operand_matrix ? order % SMT_FOCUS_ROWS : order) / (2 * arms),
                                .automatic = !(order & 1)};
        const bool crossing = r->slot < ages;
        r->phase = focus ? (crossing ? focus->phase : r->slot - ages) : r->slot % SCR_PHASES;
        const bool centered = focus && crossing && r->slot >= SMT_FOCUS_SWEEP;
        const unsigned slot = centered && operand_matrix ? smt_operand_centers[r->slot - SMT_FOCUS_SWEEP] :
                              focus ? focus->slot : 0;
        const unsigned offset = !centered ? r->slot : operand_matrix ? (3 * (slot - SMT_OPERAND_FIRST) + 1) / 2 :
                                           SMT_FOCUS_SWEEP / 2;
        const unsigned age = crossing ? (focus ? focus->first_age : first_age) + offset : SPM_QUIET_AGE;
        bool center_selected = false;
        struct spp_row *const out = &p->rows[g->visits++];
        smt_stage(arm, body);
        for (unsigned j = 0; j < 2; ++j)
            if (!spa_witness(&edge, g, &r->witness[j], SPA_WITNESSES * i + j, rate))
                r->flags |= SPA_BAD_WITNESS;
        if (!r->flags) {
            struct spa_launch plan;
            center_selected = centered && smt_center_slot(&plan, g, &edge, rate, r->phase, slot);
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
            if (!r->flags)
                smt_grade(r, g, &edge, rate, arm, body, focus);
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
