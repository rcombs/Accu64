/* SRI1's single SW, ALU, SW, ALU, ALU, LW, LW group in SPL1's
   independent edge fixture. Stores and loads target different IMEM
   pairs, and the loaded registers are retained through closure. */
enum {
    SMT_MAGIC = 0x534d5431, /* SMT1 */
    SMT_FORWARD = 0xbc, SMT_LAST = 0xc5,
    SMT_FIRST_AGE = 416, SMT_AGE_STEP = 60, SMT_AGES = 66,
    SMT_STORE_FIRST = 10, SMT_STORE_SECOND = SMT_STORE_FIRST + 2,
    SMT_LOAD_FIRST = SMT_STORE_SECOND + 3, SMT_LOAD_SECOND = SMT_LOAD_FIRST + 1,
    SMT_TAP_SECOND = 22, SMT_STORE_COST = 18, SMT_LOAD_COST = 54,
    SMT_ROWS = (SMT_AGES + SCR_PHASES) * SPP_ARMS * 2,
};
enum { SMT_STORES = 1, SMT_LOADS = 2 };
extern const uint32_t smt_words[];
static volatile uint32_t *const smt_source = (void *)(SMT_SOURCE - 4);

_Static_assert((int)SMT_ROWS == (int)SPP_ROWS && SMT_STORE_FIRST > SPA_TAP_FIRST &&
               SMT_LOAD_SECOND < SMT_TAP_SECOND && SMT_TAP_SECOND < SPA_TERMINAL_SLOT &&
               SFI_IMEM + 8 < SMT_SOURCE - 4 && SMT_SOURCE + 8 < SCR_IMEM,
               "SMT1 reuses the complete SPP1 packet and keeps both data pairs outside the image");

static uint32_t smt_instruction(unsigned word, unsigned arm)
{
    if (word == 1)
        return spm_words[0]; /* Both pairs use the same prepared SP base. */
    if (word == 3 || word == 4)
        return spl_words[word - 3];
    if (word == 5)
        return smt_words[0];
    if (word == SMT_STORE_FIRST && (arm & SMT_STORES))
        return spm_words[SPM_IMEM];
    if (word == SMT_STORE_SECOND && (arm & SMT_STORES))
        return smt_words[1];
    if (word == SMT_LOAD_FIRST && (arm & SMT_LOADS))
        return smt_words[2];
    if (word == SMT_LOAD_SECOND && (arm & SMT_LOADS))
        return smt_words[3];
    if (word == SMT_TAP_SECOND)
        return spa_body[SPA_TAP_SECOND];
    if (word == SPA_TAP_SECOND)
        return spa_body[SPA_TAP_SECOND + 1];
    return spa_body[word];
}

static void smt_stage(unsigned arm)
{
    volatile uint32_t *const code = (void *)SCR_IMEM;
    for (unsigned i = 0; i < SPA_WORDS; ++i)
        code[i] = smt_instruction(i, arm);
    for (unsigned i = 0; i < 4; ++i) {
        sfi_memory[SPM_IMEM - 1][i] = scs_word(i);
        smt_source[i] = scs_word(4 + i);
    }
    __asm__ volatile("sync" ::: "memory");
}

static void smt_verify(struct spp_row *out, struct spa_visit *r, unsigned arm)
{
    for (unsigned i = 0; i < 4; ++i) {
        const uint32_t dst = sfi_memory[SPM_IMEM - 1][i];
        const uint32_t src = smt_source[i];
        uint32_t expected = scs_word(i);
        if ((arm & SMT_STORES) && (i == 1 || i == 2))
            expected = i == 1 ? SCR_PRIME_WORD : SMT_SECOND_DATA;
        if (dst != expected || src != scs_word(4 + i))
            r->flags |= SCR_BAD_WORD;
        if (i == 1 || i == 2) {
            out->words[i - 1] = dst;
            out->words[i + 1] = src;
        }
    }
    /* SCR's absolute call leaves its two BANK slots free for the
       load results, written by the caller after the closing triplet. */
    const unsigned first = arm & SMT_LOADS ? scs_word(5) : 0x6211;
    const unsigned second = arm & SMT_LOADS ? scs_word(6) : 0x6212;
    if (r->s.edge[0] != first || r->s.edge[1] != second)
        r->flags |= SCR_BAD_WORD;
    volatile const uint32_t *const code = (void *)SCR_IMEM;
    for (unsigned i = 0; i < SPA_WORDS; ++i)
        if (code[i] != smt_instruction(i, arm))
            r->flags |= SCR_BAD_CODE;
}

static void smt_run(struct accu_result *result, unsigned profile)
{
    if (!spa_selected(profile)) {
        accu_skip(result, ACCU_SKIP_BOOT_FIXTURE);
        return;
    }
    struct spp_packet *const p = &SPP_PACKET;
    accu_probe_clear_buffers(p, sizeof *p);
    p->header = (struct spa_header){.magic = SMT_MAGIC, .version = 1, .profile = profile, .groups = 1};
    if (!spa_prepare(result, &p->header, spp_capture))
        return;

    struct refresh_vi_horizontal saved;
    struct spa_clock *const g = &p->clock;
    if (!spa_train_waveform(g, &SPP_FIT, &saved, 0x7ff)) {
        p->header.flags |= g->flags;
        return;
    }
    const unsigned first_age = SMT_FIRST_AGE + (profile - SMT_FORWARD) / 2 * SMT_AGE_STEP;
    const bool reverse = (profile - SMT_FORWARD) & 1;
    const int64_t rate = spa_rate(g);
    struct local_bound edge = local_project(&SPP_FIT, spa_line(g, TICKS_READ(), rate));
    for (unsigned i = 0; i < SMT_ROWS; ++i) {
        const unsigned order = reverse ? SMT_ROWS - 1 - i : i;
        const unsigned arm = order / 2 % SPP_ARMS;
        struct spa_visit *const r = &SPP_WORK;
        *r = (struct spa_visit){.slot = order / (2 * SPP_ARMS), .automatic = !(order & 1)};
        r->phase = r->slot % SCR_PHASES;
        const unsigned age = r->slot < SMT_AGES ? first_age + r->slot : SPM_QUIET_AGE;
        struct spp_row *const out = &p->rows[g->visits++];
        smt_stage(arm);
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
            smt_verify(out, r, arm);
        if (!r->flags) {
            for (unsigned j = 2; j < SPA_WITNESSES; ++j)
                if (!spa_witness(&edge, g, &r->witness[j], SPA_WITNESSES * i + j, rate))
                    r->flags |= SPA_BAD_WITNESS;
            if (!r->flags) {
                /* SRI1's quiet single-group increments are additive.
                   VR4300 UM §4.9 permits a posted store to continue
                   while the two following independent ALUs execute. */
                const unsigned quiet_cost = (arm & SMT_STORES) * SMT_STORE_COST + (arm >> 1) * SMT_LOAD_COST;
                spp_grade_body(r, g, &edge, rate, quiet_cost, SMT_AGES, SMT_TAP_SECOND);
            }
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
