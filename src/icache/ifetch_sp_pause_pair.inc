/* Keep SPM1's caller and use the same two ALU slots in every arm.
   A store reads the already prepared address and value registers. */
enum {
    SPP_MAGIC = 0x53505031, /* SPP1 */
    SPP_FORWARD = 0xa6, SPP_LAST = 0xb1,
    SPP_ARMS = 4, SPP_PLACEMENTS = 2, SPP_AGES = SPA_SLOTS + SCR_PHASES,
    SPP_PER_PLACEMENT = SPP_AGES * SPP_ARMS * 2,
    SPP_ROWS = SPP_PLACEMENTS * SPP_PER_PLACEMENT,
};

/* Training retains its full marker format. Per-visit witnesses keep
   the raw Count triples and RI words needed to project the edge and
   verify which side of the pause each witness occupied. */
struct spp_witness {
    uint32_t first, pre_hi, pre_ri, last, stamps[6], value, confirm;
};

struct spp_row {
    uint8_t visit[offsetof(struct spa_visit, witness)];
    uint32_t words[4];
    struct spp_witness witness[SPA_WITNESSES];
};

struct spp_packet {
    struct spa_header header;
    struct spa_clock clock;
    struct spp_row rows[SPP_ROWS];
};

#define SPP_PACKET (*(struct spp_packet *)ACCU_SCRATCH(probe_packet))
#define SPP_FIT (*(struct local_fit *)(&SPP_PACKET + 1))
#define SPP_WORK (*(struct spa_visit *)(&SPP_FIT + 1))

_Static_assert(SPM_FIRST_STORE > SPA_TAP_FIRST && SPM_FIRST_STORE + 3 + 2 < SPA_TAP_SECOND &&
               SFI_IMEM + 8 < SCR_IMEM && SFI_DMEM + 8 < SCR_LEDGER &&
               sizeof(struct spp_row) == 372 &&
               sizeof SPP_PACKET + sizeof SPP_FIT + sizeof SPP_WORK <= ACCU_probe_packet_BYTES - 64,
               "SPP1 slots, disjoint guarded destinations and compact witnesses");

static uint32_t spp_instruction(unsigned word, unsigned mask, unsigned first, unsigned gap, unsigned bank)
{
    if (word == 1)
        return spm_words[0];
    if (word == first && (mask & 1))
        return spm_words[bank];
    if (word == first + gap && (mask & 2))
        return spm_words[bank] + 4; /* Same SW with the next word's immediate. */
    return spa_body[word];
}

static void spp_stage(unsigned mask, unsigned first, unsigned gap, unsigned bank)
{
    volatile uint32_t *const code = (void *)SCR_IMEM;
    for (unsigned i = 0; i < SPA_WORDS; ++i)
        code[i] = spp_instruction(i, mask, first, gap, bank);
    volatile uint32_t *const data = sfi_memory[bank - 1];
    for (unsigned i = 0; i < 4; ++i)
        data[i] = scs_word(i);
    __asm__ volatile("sync" ::: "memory");
}

static void spp_verify(struct spp_row *out, struct spa_visit *r, unsigned mask, unsigned first,
                       unsigned gap, unsigned bank)
{
    volatile const uint32_t *const data = sfi_memory[bank - 1];
    for (unsigned i = 0; i < 4; ++i) {
        out->words[i] = data[i];
        if (out->words[i] != ((i == 1 && (mask & 1)) || (i == 2 && (mask & 2)) ?
                             SCR_PRIME_WORD : scs_word(i)))
            r->flags |= SCR_BAD_WORD;
    }
    volatile const uint32_t *const code = (void *)SCR_IMEM;
    for (unsigned i = 0; i < SPA_WORDS; ++i)
        if (code[i] != spp_instruction(i, mask, first, gap, bank))
            r->flags |= SCR_BAD_CODE;
}

static void spp_grade_body(struct spa_visit *r, const struct spa_clock *g, const struct local_bound *edge,
                           int64_t rate, int local_cost, unsigned crossing_slots, unsigned second_tap, bool alu_grade)
{
    if (!spa_enclose(r, g, edge, rate, 1))
        return;
    const struct scr_sample *const s = &r->s;
    static const uint8_t bias[] = {0, 2, 1};
    const unsigned phase_bias = bias[r->phase % 3];
    const unsigned start = 89 + phase_bias + r->half;
    /* VR4300 UM §6.3.3 and SPA1. Interior Count stamps retain a half
       clock of uncertainty. All substituted operations lie between the taps. */
    if (s->late - s->open[2] != start / 2 || s->seed - s->late != 15 * SPA_TAP_FIRST ||
        r->terminal - s->early != 15 * (SPA_TERMINAL_SLOT - second_tap) ||
        s->gpr - r->terminal != 150)
        r->flags |= CBI_BAD_TIMING;

    const unsigned quiet = 392 + 30 * SPA_TERMINAL_SLOT + phase_bias + local_cost;
    if (r->slot >= crossing_slots) {
        r->classification = SPA_QUIET_CLASS;
        if (r->edge[0] <= 2 * (int32_t)r->clocks + 8)
            r->flags |= LOCAL_BAD_FIT;
        if (r->clocks != quiet || s->early - s->open[2] != (start + 30 * second_tap + local_cost) / 2)
            r->flags |= CBI_BAD_TIMING;
        return;
    }

    if (r->edge[0] <= 4 * (int32_t)(s->seed - s->open[2]) + 8 ||
        r->edge[1] >= 4 * (int32_t)(s->early - s->open[2]) - 8) {
        r->flags |= LOCAL_BAD_FIT;
        return;
    }
    r->classification = SPA_CROSSING_CLASS;
    if (!local_cost && alu_grade) {
        const int excess = spa_crossing_excess(r->edge[0], r->edge[1], phase_bias);
        if (excess >= 0 && (r->clocks != quiet + (unsigned)excess ||
                           s->early - s->open[2] != (start + 30 * second_tap + (unsigned)excess) / 2))
            r->flags |= SPA_BAD_APERTURE;
    }
}

static void spp_grade(struct spa_visit *r, const struct spa_clock *g, const struct local_bound *edge,
                      int64_t rate, unsigned mask, unsigned bank)
{
    const unsigned stores = (mask & 1) + (mask >> 1);
    spp_grade_body(r, g, edge, rate, stores * (bank == SPM_IMEM ? 9 : 3), SPA_SLOTS, SPA_TAP_SECOND, true);
}

static void spp_record(struct spp_row *out, const struct spa_visit *r)
{
    memcpy(out->visit, r, sizeof out->visit);
    for (unsigned j = 0; j < SPA_WITNESSES; ++j) {
        const struct dsr_clock_marker *const m = &r->witness[j];
        struct spp_witness *const w = &out->witness[j];
        w->first = m->pre[0].lo;
        w->pre_hi = m->pre[RCS_PRE_COUNT - 1].hi;
        w->pre_ri = m->pre[RCS_PRE_COUNT - 1].ri;
        w->last = m->post[RCS_POST_COUNT - 1].hi;
        memcpy(w->stamps, m->stamp, sizeof w->stamps);
        w->value = m->value;
        w->confirm = m->confirm[0].ri;
    }
}

static void spp_capture(struct accu_result *result)
{
    struct spp_packet *const p = &SPP_PACKET;
    spa_finish(&p->header, result);
    accu_probe_capture(PROBE_ID, p, offsetof(struct spp_packet, rows) + p->clock.visits * sizeof p->rows[0]);
}

static void spp_run(struct accu_result *result, unsigned profile)
{
    if (!spa_selected(profile)) {
        accu_skip(result, ACCU_SKIP_BOOT_FIXTURE);
        return;
    }
    struct spp_packet *const p = &SPP_PACKET;
    accu_probe_clear_buffers(p, sizeof *p);
    p->header = (struct spa_header){.magic = SPP_MAGIC, .version = 1, .profile = profile, .groups = 1};
    if (!spa_prepare(result, &p->header, spp_capture))
        return;

    struct refresh_vi_horizontal saved;
    struct spa_clock *const g = &p->clock;
    if (!spa_train_waveform(g, &SPP_FIT, &saved, 0x7ff)) {
        p->header.flags |= g->flags;
        return;
    }
    const unsigned variant = (profile - SPP_FORWARD) / 2;
    const unsigned bank = variant < 4 ? SPM_IMEM : SPM_DMEM;
    const unsigned gap = 1 + (variant < 4 ? variant / 2 : variant - 4);
    const unsigned base_slot = SPM_FIRST_STORE + (variant < 4 ? SPP_PLACEMENTS * (variant % 2) : 1);
    const bool reverse = (profile - SPP_FORWARD) & 1;
    const int64_t rate = spa_rate(g);
    struct local_bound edge = local_project(&SPP_FIT, spa_line(g, TICKS_READ(), rate));
    for (unsigned i = 0; i < SPP_ROWS; ++i) {
        const unsigned order = reverse ? SPP_ROWS - 1 - i : i;
        const unsigned first = base_slot + order / SPP_PER_PLACEMENT;
        const unsigned mask = order / 2 % SPP_ARMS;
        struct spa_visit *const r = &SPP_WORK;
        *r = (struct spa_visit){.slot = order / (SPP_ARMS * 2) % SPP_AGES, .automatic = !(order & 1)};
        r->phase = r->slot % SCR_PHASES;
        const unsigned age = r->slot < SPA_SLOTS ? SPM_FIRST_AGE + r->slot : SPM_QUIET_AGE;
        struct spp_row *const out = &p->rows[g->visits++];
        spp_stage(mask, first, gap, bank);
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
            spp_verify(out, r, mask, first, gap, bank);
        if (!r->flags) {
            for (unsigned j = 2; j < SPA_WITNESSES; ++j)
                if (!spa_witness(&edge, g, &r->witness[j], SPA_WITNESSES * i + j, rate))
                    r->flags |= SPA_BAD_WITNESS;
            if (!r->flags)
                spp_grade(r, g, &edge, rate, mask, bank);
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
