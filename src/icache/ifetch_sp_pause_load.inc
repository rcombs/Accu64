/* The same halted IMEM stream in every arm. Two independent LW results
   remain in registers until after the closing triplet. The edge and the
   matched quiet cost let us measure the whole load and its next fetches
   without putting a dependent consumer in the aperture. */
enum {
    SPL_MAGIC = 0x53504c31, /* SPL1 */
    SPL_FORWARD = 0xb2, SPL_LAST = 0xb7,
    SPL_HOLD_FORWARD = 0x11a, SPL_HOLD_REVERSE,
    SPL_FIRST = 11, SPL_SECOND = 12,
    SPL_FIRST_AGE = 392, SPL_AGE_STEP = 48, SPL_AGES = 52, SPL_HOLD_AGE = 416,
    SPL_SENTINEL = 0x6211,
};
enum {
    SPL_NONE, SPL_FIRST_IMEM = 1, SPL_SECOND_IMEM = 2,
    SPL_BOTH_IMEM = SPL_FIRST_IMEM | SPL_SECOND_IMEM, SPL_FIRST_DMEM, SPL_ARMS,
};
enum { SPL_ROWS = 2 * SPL_ARMS * (SPL_AGES + SCR_PHASES) };

struct spl_packet {
    struct spa_header header;
    struct spa_clock clock;
    struct spp_row rows[SPL_ROWS];
};

#define SPL_PACKET (*(struct spl_packet *)ACCU_SCRATCH(probe_packet))
#define SPL_FIT (*(struct local_fit *)(&SPL_PACKET + 1))
#define SPL_WORK (*(struct spa_visit *)(&SPL_FIT + 1))
extern const uint32_t spl_words[];

_Static_assert(SPA_TAP_FIRST < SPL_FIRST && SPL_SECOND < SPA_TAP_SECOND &&
               sizeof SPL_PACKET + sizeof SPL_FIT + sizeof SPL_WORK <= ACCU_probe_packet_BYTES - 64,
               "SPL1 fixed load PCs and complete clock evidence");

static uint32_t spl_instruction(unsigned word, unsigned arm)
{
    if (word == 1)
        return spm_words[0]; /* The same uncached SP base used by SPP1. */
    if (word == 3 || word == 4)
        return spl_words[word - 3];
    if (word == SPL_FIRST) {
        if (arm == SPL_FIRST_DMEM)
            return spl_words[4];
        if (arm & SPL_FIRST_IMEM)
            return spl_words[2];
    }
    if (word == SPL_SECOND && (arm & SPL_SECOND_IMEM))
        return spl_words[3];
    return spa_body[word];
}

static void spl_stage(unsigned arm)
{
    volatile uint32_t *const code = (void *)SCR_IMEM;
    for (unsigned i = 0; i < SPA_WORDS; ++i)
        code[i] = spl_instruction(i, arm);
    for (unsigned bank = 0; bank < 2; ++bank)
        for (unsigned i = 0; i < 4; ++i)
            sfi_memory[bank][i] = scs_word(4 * bank + i);
    __asm__ volatile("sync" ::: "memory");
}

static void spl_verify(struct spp_row *out, struct spa_visit *r, unsigned arm)
{
    const unsigned selected_bank = arm != SPL_FIRST_DMEM;
    for (unsigned bank = 0; bank < 2; ++bank) {
        for (unsigned i = 0; i < 4; ++i) {
            const uint32_t value = sfi_memory[bank][i];
            if (bank == selected_bank)
                out->words[i] = value;
            if (value != scs_word(4 * bank + i))
                r->flags |= SCR_BAD_WORD;
        }
    }

    /* The common caller exports s4 and s5 in the unused BANK slots
       after the closing triplet. The RI guard is retained separately. */
    const uint32_t first = arm == SPL_FIRST_DMEM || (arm & SPL_FIRST_IMEM) ?
                           scs_word(4 * selected_bank + 1) : SPL_SENTINEL;
    const uint32_t second = arm & SPL_SECOND_IMEM ? scs_word(6) : SPL_SENTINEL + 1;
    if (r->s.edge[0] != first || r->s.edge[1] != second)
        r->flags |= SCR_BAD_WORD;
    volatile const uint32_t *const code = (void *)SCR_IMEM;
    for (unsigned i = 0; i < SPA_WORDS; ++i)
        if (code[i] != spl_instruction(i, arm))
            r->flags |= SCR_BAD_CODE;
}

static bool spl_crosses_turn(int slot)
{
    return slot == 0 || slot == 1 || slot == 8;
}

static bool spl_crossing_stall(int slot, unsigned loads)
{
    /* Express turns in RCP clocks relative to the ordinary second-slot
       fetch. A quiet LW occupies 18 clocks. The data crossing is two
       clocks after the shifted turn, and the next fetch uses offset one.
       Moving only the data turn six clocks earlier models local sampling. */
    int turn = -40;
    if (spl_crosses_turn(slot - turn))
        return true;
    for (unsigned mask = SPL_FIRST_IMEM; mask <= SPL_SECOND_IMEM; mask <<= 1) {
        const bool active = loads & mask;
        if (active) {
            turn += 18;
            if (spl_crosses_turn(slot - (turn + 2)))
                return true;
        }
        turn += 20;
        if (spl_crosses_turn(slot - (turn + active)))
            return true;
    }
    const int tail = slot - turn;
    return tail >= 20 && spl_crosses_turn(tail % 20);
}

static unsigned spl_allowed_excess(const struct spa_visit *r, unsigned bias, unsigned arm)
{
    const int lo = r->edge[0] - 2 * (int)bias, hi = r->edge[1] - 2 * (int)bias;
    /* Ceil on both ends keeps the boundary at the earlier RCP slot and
       includes all later slots touched by the closed BANK enclosure. */
    const int first = lo / 3 + (lo % 3 > 0) - 260;
    const int last = hi / 3 + (hi % 3 > 0) - 260;
    const unsigned loads = arm == SPL_FIRST_DMEM ? SPL_FIRST_IMEM : arm;
    unsigned allowed = 0;
    for (int slot = first; slot <= last; ++slot)
        allowed |= 1u << (spl_crossing_stall(slot, loads) ? 3 : 0);
    return allowed;
}

static void spl_grade(struct spa_visit *r, const struct spa_clock *g, const struct local_bound *edge,
                      int64_t rate, unsigned arm)
{
    if (!spa_enclose(r, g, edge, rate, 1))
        return;
    const struct scr_sample *const s = &r->s;
    static const uint8_t launch_bias[] = {0, 2, 1};
    const unsigned bias = launch_bias[r->phase % 3];
    const unsigned start = 89 + bias + r->half;
    const unsigned sham = 392 + 30 * SPA_TERMINAL_SLOT + bias;
    const int32_t cost = (int32_t)r->clocks - (int32_t)sham;
    const int quiet = arm == SPL_NONE ? 0 : arm == SPL_BOTH_IMEM ? 54 : 27;
    /* VR4300 UM §§4.6.5 and 6.3.3. The load targets stay independent
       through the measured interval. Count halves and the unchanged
       path outside the two interior taps constrain the measured cost. */
    if (s->late - s->open[2] != start / 2 || s->seed - s->late != 15 * SPA_TAP_FIRST ||
        r->terminal - s->early != 15 * (SPA_TERMINAL_SLOT - SPA_TAP_SECOND) ||
        s->gpr - r->terminal != 150 || cost < 0 ||
        s->early - s->open[2] != (start + 30 * SPA_TAP_SECOND + cost) / 2)
        r->flags |= CBI_BAD_TIMING;
    if (r->slot >= SPL_AGES) {
        r->classification = SPA_QUIET_CLASS;
        if (r->edge[0] <= 2 * (int32_t)r->clocks + 8)
            r->flags |= LOCAL_BAD_FIT;
        /* The quiet SP issue stream repeats every 30 CPU clocks.
           The SPR2 fast independent return charge is 27 clocks.
           SPL1 quiet controls confirm this residue for both slots
           and both data banks, including the adjacent pair. */
        if (cost != quiet)
            r->flags |= CBI_BAD_TIMING;
        return;
    }

    if (r->edge[0] <= 4 * (int32_t)(s->seed - s->open[2]) + 8 ||
        r->edge[1] >= 4 * (int32_t)(s->early - s->open[2]) - 8) {
        r->flags |= LOCAL_BAD_FIT;
        return;
    }
    r->classification = SPA_CROSSING_CLASS;
    const unsigned extra = (unsigned)(cost - quiet);
    if (extra > 3 || !(spl_allowed_excess(r, bias, arm) & (1u << extra)))
        r->flags |= SPA_BAD_APERTURE;
}

static void spl_capture(struct accu_result *result)
{
    struct spl_packet *const p = &SPL_PACKET;
    spa_finish(&p->header, result);
    accu_probe_capture(PROBE_ID, p, offsetof(struct spl_packet, rows) + p->clock.visits * sizeof p->rows[0]);
}

static void spl_run(struct accu_result *result, unsigned profile)
{
    if (!spa_selected(profile)) {
        accu_skip(result, ACCU_SKIP_BOOT_FIXTURE);
        return;
    }
    struct spl_packet *const p = &SPL_PACKET;
    accu_probe_clear_buffers(p, sizeof *p);
    p->header = (struct spa_header){.magic = SPL_MAGIC, .version = 2, .profile = profile, .groups = 1};
    if (!spa_prepare(result, &p->header, spl_capture))
        return;

    struct refresh_vi_horizontal saved;
    struct spa_clock *const g = &p->clock;
    if (!spa_train_waveform(g, &SPL_FIT, &saved, 0x7ff)) {
        p->header.flags |= g->flags;
        return;
    }
    const bool holdout = profile >= SPL_HOLD_FORWARD;
    const unsigned first_age = holdout ? SPL_HOLD_AGE : SPL_FIRST_AGE + (profile - SPL_FORWARD) / 2 * SPL_AGE_STEP;
    const bool reverse = profile & 1;
    const int64_t rate = spa_rate(g);
    struct local_bound edge = local_project(&SPL_FIT, spa_line(g, TICKS_READ(), rate));
    for (unsigned i = 0; i < SPL_ROWS; ++i) {
        const unsigned order = reverse ? SPL_ROWS - 1 - i : i;
        const unsigned arm = order / 2 % SPL_ARMS;
        struct spa_visit *const r = &SPL_WORK;
        *r = (struct spa_visit){.slot = order / (2 * SPL_ARMS), .automatic = !(order & 1)};
        r->phase = r->slot < SPL_AGES ? (r->slot + holdout) % SCR_PHASES : r->slot - SPL_AGES;
        const unsigned age = r->slot < SPL_AGES ? first_age + r->slot : SPM_QUIET_AGE;
        struct spp_row *const out = &p->rows[g->visits++];
        spl_stage(arm);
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
            spl_verify(out, r, arm);
        if (!r->flags) {
            for (unsigned j = 2; j < SPA_WITNESSES; ++j)
                if (!spa_witness(&edge, g, &r->witness[j], SPA_WITNESSES * i + j, rate))
                    r->flags |= SPA_BAD_WITNESS;
            if (!r->flags)
                spl_grade(r, g, &edge, rate, arm);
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
