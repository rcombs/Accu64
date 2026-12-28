/* Vary the architectural store position around IMEM word 12. With
   Count looking ahead, a scalar slot is not an observed bus grant. */
enum {
    SPM_MAGIC = 0x53504d31, /* SPM1 */
    SPM_FORWARD = 0x9c, SPM_REVERSE = 0xa0, SPM_LAST = 0xa3,
    SPM_DOUBLE_FORWARD = 0xa4, SPM_DOUBLE_REVERSE = 0xa5,
    SPM_FETCH_SLOT = 12, SPM_FIRST_STORE = SPM_FETCH_SLOT - 2,
    SPM_PHASE = 1, SPM_FIRST_AGE = 433, SPM_QUIET_AGE = 1900,
    SPM_QUIET = 0, SPM_DMEM, SPM_IMEM, SPM_ARMS,
    SPM_VISITS = 2 * SPM_ARMS * (SPA_SLOTS + 1),
    SPM_SECOND_PRE = 140, SPM_SECOND_POST = 148, SPM_LONG_TERMINAL = 156,
    SPM_LONG_WORDS = SPM_LONG_TERMINAL + SPA_WORDS - SPA_TERMINAL_SLOT,
    SPM_LONG_VISITS = 2 * SPM_ARMS * SPA_SLOTS,
};

struct spm_visit {
    struct spa_visit visit;
    uint32_t arm, words[2][3];
};

struct spm_packet {
    struct spa_header header;
    struct spa_clock clock;
    struct spm_visit rows[SPM_VISITS];
};

#define SPM_PACKET (*(struct spm_packet *)ACCU_SCRATCH(probe_packet))
#define SPM_FIT (*(struct local_fit *)(&SPM_PACKET + 1))
extern const uint32_t spm_words[];

_Static_assert(SPM_FIRST_STORE > SPA_TAP_FIRST && SPM_FETCH_SLOT + 1 < SPA_TAP_SECOND &&
               SCR_IMEM + 4 * SPM_LONG_WORDS <= 0xa4002000 &&
               sizeof SPM_PACKET + sizeof SPM_FIT <= ACCU_probe_packet_BYTES - 64,
               "The store sweep stays between the interior taps and fits the packet scratch");

static uint32_t spm_word(unsigned word, unsigned arm, unsigned store, bool double_edge)
{
    if (word == 1)
        return spm_words[0];
    if (arm && word == store)
        return spm_words[arm];
    if (double_edge && word > SPA_TAP_SECOND) {
        if (word == SPM_SECOND_PRE || word == SPM_SECOND_POST)
            return spm_words[word == SPM_SECOND_PRE ? 3 : 4];
        if (word < SPM_LONG_TERMINAL)
            return spa_body[SPA_TAP_SECOND + 1];
        return spa_body[word - SPM_LONG_TERMINAL + SPA_TERMINAL_SLOT];
    }
    return spa_body[word];
}

static void spm_stage(unsigned arm, unsigned store, bool double_edge)
{
    volatile uint32_t *const imem = (void *)SCR_IMEM;
    const unsigned words = double_edge ? SPM_LONG_WORDS : SPA_WORDS;
    for (unsigned i = 0; i < words; ++i)
        imem[i] = spm_word(i, arm, store, double_edge);
    for (unsigned bank = 0; bank < 2; ++bank)
        for (unsigned i = 0; i < 3; ++i)
            sfi_memory[bank][i] = scs_word(3 * bank + i);
    __asm__ volatile("sync" ::: "memory");
}

static void spm_verify(struct spm_visit *row, unsigned store, bool double_edge)
{
    const unsigned arm = row->arm;
    volatile const uint32_t *const imem = (void *)SCR_IMEM;
    for (unsigned bank = 0; bank < 2; ++bank) {
        for (unsigned i = 0; i < 3; ++i) {
            const uint32_t expected = arm == bank + 1 && i == 1 ? SCR_PRIME_WORD : scs_word(3 * bank + i);
            row->words[bank][i] = sfi_memory[bank][i];
            if (row->words[bank][i] != expected)
                row->visit.flags |= SCR_BAD_WORD;
        }
    }
    const unsigned words = double_edge ? SPM_LONG_WORDS : SPA_WORDS;
    for (unsigned i = 0; i < words; ++i)
        if (imem[i] != spm_word(i, arm, store, double_edge))
            row->visit.flags |= SCR_BAD_CODE;
}

static void spm_grade(struct spm_visit *row, const struct spa_clock *clock,
                      const struct local_bound *edge, int64_t rate, bool double_edge)
{
    struct spa_visit *const r = &row->visit;
    if (!spa_enclose(r, clock, edge, rate, double_edge ? 2 : 1))
        return;

    const struct scr_sample *const s = &r->s;
    const unsigned bias = 2; /* SPM_PHASE uses SPA1's phase-1 bias. */
    const unsigned start = 89 + bias + r->half;
    const unsigned store = row->arm == SPM_IMEM ? 9 : 3 * row->arm;
    /* VR4300 UM §6.3.3 and the quiet SFI1 controls. Quantize every
       cut with the realized opening half. The first interior tap
       precedes every possible store and the entire fitted edge. */
    const uint32_t tail_open = double_edge ? s->edge[1] : s->early;
    const unsigned tail_slots = double_edge ? SPM_LONG_TERMINAL - SPM_SECOND_POST : SPA_TERMINAL_SLOT - SPA_TAP_SECOND;
    if (s->late - s->open[2] != start / 2 || s->seed - s->late != 15 * SPA_TAP_FIRST ||
        r->terminal - tail_open != 15 * tail_slots || s->gpr - r->terminal != 150)
        r->flags |= CBI_BAD_TIMING;

    if (r->slot == SPA_SLOTS) {
        if (r->edge[0] <= 2 * (int32_t)r->clocks + 8) {
            r->flags |= LOCAL_BAD_FIT;
            return;
        }
        r->classification = SPA_QUIET_CLASS;
        if (r->clocks != 392 + 30 * SPA_TERMINAL_SLOT + bias + store ||
            s->early - s->open[2] != (start + 30 * SPA_TAP_SECOND + store) / 2)
            r->flags |= CBI_BAD_TIMING;
        return;
    }

    const int32_t before = 4 * (int32_t)(s->seed - s->open[2]);
    const int32_t after = 4 * (int32_t)(s->early - s->open[2]);
    if (r->edge[0] <= before + 8 || r->edge[1] >= after - 8) {
        r->flags |= LOCAL_BAD_FIT;
        return;
    }
    r->classification = SPA_CROSSING_CLASS;
    if (double_edge) {
        const int32_t base = 4 * clock->period;
        const int32_t second_lo = r->edge[0] + base + local_delta(clock->rates.low, 1, false);
        const int32_t second_hi = r->edge[1] + base + local_delta(clock->rates.high, 1, true);
        const int32_t pre = 4 * (int32_t)(s->edge[0] - s->open[2]);
        const int32_t post = 4 * (int32_t)(s->edge[1] - s->open[2]);
        if (s->edge[0] - s->early >= r->terminal - s->early || second_lo <= pre + 8 || second_hi >= post - 8)
            r->flags |= LOCAL_BAD_FIT;
    }
    if (row->arm == SPM_QUIET) {
        const int excess = spa_crossing_excess(r->edge[0], r->edge[1], bias);
        if (excess >= 0 && (s->early - s->open[2] != (start + 30 * SPA_TAP_SECOND + (unsigned)excess) / 2 ||
                           (!double_edge && r->clocks != 392 + 30 * SPA_TERMINAL_SLOT + bias + (unsigned)excess)))
            r->flags |= SPA_BAD_APERTURE;
    }
}

static void spm_capture(struct accu_result *result)
{
    struct spm_packet *const p = &SPM_PACKET;
    spa_finish(&p->header, result);
    accu_probe_capture(PROBE_ID, p, offsetof(struct spm_packet, rows) + p->clock.visits * sizeof p->rows[0]);
}

static void spm_run(struct accu_result *result, unsigned profile)
{
    if (!spa_selected(profile)) {
        accu_skip(result, ACCU_SKIP_BOOT_FIXTURE);
        return;
    }
    struct spm_packet *const p = &SPM_PACKET;
    accu_probe_clear_buffers(p, sizeof *p);
    p->header = (struct spa_header){.magic = SPM_MAGIC, .version = 1, .profile = profile, .groups = 1};
    if (!spa_prepare(result, &p->header, spm_capture))
        return;

    struct refresh_vi_horizontal saved;
    struct spa_clock *const clock = &p->clock;
    if (!spa_train_waveform(clock, &SPM_FIT, &saved, 0x7ff)) {
        p->header.flags |= clock->flags;
        return;
    }
    const bool double_edge = profile >= SPM_DOUBLE_FORWARD;
    const bool reverse = double_edge ? profile == SPM_DOUBLE_REVERSE : profile >= SPM_REVERSE;
    const unsigned store = double_edge ? SPM_FETCH_SLOT : SPM_FIRST_STORE + (profile & 3);
    const unsigned visits = double_edge ? SPM_LONG_VISITS : SPM_VISITS;
    const int64_t rate = spa_rate(clock);
    struct local_bound edge = local_project(&SPM_FIT, spa_line(clock, TICKS_READ(), rate));
    for (unsigned i = 0; i < visits; ++i) {
        const unsigned order = reverse ? visits - 1 - i : i;
        struct spm_visit *const row = &p->rows[clock->visits++];
        struct spa_visit *const r = &row->visit;
        row->arm = (order / 2) % SPM_ARMS;
        r->slot = order / (2 * SPM_ARMS);
        r->automatic = !(order & 1);
        r->phase = SPM_PHASE;
        const unsigned age = r->slot == SPA_SLOTS ? SPM_QUIET_AGE : SPM_FIRST_AGE + r->slot;
        spm_stage(row->arm, store, double_edge);
        for (unsigned j = 0; j < 2; ++j)
            if (!spa_witness(&edge, clock, &r->witness[j], SPA_WITNESSES * i + j, rate))
                r->flags |= SPA_BAD_WITNESS;
        if (!r->flags) {
            struct spa_launch plan;
            if (spa_schedule(&plan, clock, r, &edge, rate, age))
                spa_measure(r, clock, &plan);
            else
                r->flags |= SCR_BAD_PHASE;
        }
        if (r->s.done)
            spm_verify(row, store, double_edge);
        if (!r->flags) {
            for (unsigned j = 2; j < SPA_WITNESSES; ++j)
                if (!spa_witness(&edge, clock, &r->witness[j], SPA_WITNESSES * i + j, rate))
                    r->flags |= SPA_BAD_WITNESS;
            if (!r->flags)
                spm_grade(row, clock, &edge, rate, double_edge);
        }
        if (!r->automatic && r->resume_hi)
            while (TICKS_READ() - r->resume_hi < TICKS_FROM_MS(45)) {}
        clock->flags |= r->flags;
        if (r->flags & ~(CBI_BAD_TIMING | SPA_BAD_APERTURE))
            break;
    }
    p->header.flags |= clock->flags;
    refresh_vi_restore_horizontal(&saved);
}
