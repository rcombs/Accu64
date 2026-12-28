/* PWL1 uses the SCS1 body, caller and payload in the ordinary suite. */
enum {
    PWL_ID = 4054, PWL_MAGIC = 0x50574c31, /* PWL1 */
    PWL_TUPLES = 5, PWL_SITES = 3, PWL_MAIN_LENGTHS = 2,
    PWL_COMPACT_ARMS = 4, PWL_COMPACT_BLOCK = PWL_MAIN_LENGTHS * PWL_COMPACT_ARMS,
    PWL_MAIN_BLOCK = SCR_PHASES * PWL_MAIN_LENGTHS * SCS_ARMS,
    PWL_EXTRA_BLOCK = 2 * 3 * SCS_ARMS,
    PWL_FULL_BLOCK = PWL_MAIN_BLOCK + PWL_EXTRA_BLOCK,
    PWL_ROWS = PWL_TUPLES * PWL_SITES * PWL_FULL_BLOCK,
    PWL_SEAM = SCS_PI_PAGE - 128, PWL_BAD_TIMING = 128,
};

/* N64 Programming Manual §27.1 lists the domain timing fields.
   The aligned in-page prediction is +24 CPU clocks per word for
   either single change, derived from the isolated PST1 read. */
static const uint8_t pwl_tuple[PWL_TUPLES][4] = {
    {0x40, 0x12, 7, 3}, {0x50, 0x12, 7, 3}, {0x40, 0x1a, 7, 3},
    {0x50, 0x1a, 7, 3}, {0x41, 0x12, 7, 3},
};
static const uintptr_t pwl_sites[PWL_SITES] = {SCR_DMEM, SCR_IMEM, SCR_BODY};

struct pwl_row {
    uint32_t tuple;
    struct scs_row scs;
};

struct pwl_packet {
    uint32_t magic, version, profile, stride, expected, complete, flags, origin;
    uint32_t runner, cart, first, dest, page, compare[2], busy[2], armed, qualified;
    struct accu_cart_identity identity;
    uint32_t saved[4], observed[PWL_TUPLES][4], restored[4];
    struct pwl_row rows[PWL_ROWS];
};

#define PWL_PACKET (*(struct pwl_packet *)ACCU_SCRATCH(probe_packet))
_Static_assert(sizeof PWL_PACKET <= ACCU_probe_packet_BYTES && sizeof(struct pwl_row) == 124 &&
               ((SCS_CART_SWEEP_WORDS - SCS_WORDS) * 4 >= SCS_PI_PAGE + PWL_SEAM),
               "PWL1 guarded capture and the aligned page crossing");

static bool pwl_compact(unsigned profile)
{
    return profile == 0 || profile == ACCU_RECIPROCAL_COMPACT;
}

static unsigned pwl_block(unsigned profile)
{
    return pwl_compact(profile) ? PWL_COMPACT_BLOCK : PWL_FULL_BLOCK;
}

static struct pwl_row pwl_visit(const struct pwl_packet *p, unsigned i)
{
    const bool compact = pwl_compact(p->profile);
    const unsigned block = pwl_block(p->profile);
    const unsigned site = i / block % PWL_SITES;
    const unsigned slot = i % block;
    const unsigned arms = compact ? PWL_COMPACT_ARMS : SCS_ARMS;
    unsigned arm = slot % arms;
    if (compact && arm == SCS_INDEPENDENT)
        arm = SCS_COPY;
    unsigned words = scs_counts[1 + slot / arms % PWL_MAIN_LENGTHS];
    unsigned phase = compact ? 0 : slot / (arms * PWL_MAIN_LENGTHS);
    unsigned source = p->cart;
    if (!compact && slot >= PWL_MAIN_BLOCK) {
        const unsigned cut = (slot - PWL_MAIN_BLOCK) / SCS_ARMS;
        const unsigned case_index = cut % 3;
        phase = (cut / 3) * 3; /* Alternate Count halves at the same RCP residue. */
        words = case_index == 0 ? 1 : SCS_WORDS;
        if (case_index == 2)
            source += PWL_SEAM;
    }
    return (struct pwl_row){
        .tuple = i / (block * PWL_SITES),
        .scs = {.pc = pwl_sites[site], .phase = phase, .source = source, .count = words, .arm = arm},
    };
}

static bool pwl_wait_pi(void)
{
    const uint32_t start = TICKS_READ();
    while (*PI_STATUS & 3)
        if (TICKS_READ() - start >= TICKS_FROM_MS(4))
            return false;
    return true;
}

static void pwl_restore(void)
{
    struct pwl_packet *const p = &PWL_PACKET;
    if (p->armed) {
        if (pwl_wait_pi()) {
            for (unsigned i = 0; i < 4; ++i)
                scs_pi[i] = p->saved[i];
        } else {
            p->flags |= SCR_BAD_RESTORE;
        }
        for (unsigned i = 0; i < 4; ++i) {
            p->restored[i] = scs_pi[i];
            if (p->restored[i] != p->saved[i])
                p->flags |= SCR_BAD_RESTORE;
        }
    }
    accu_probe_restore_rdp_sp_video();
}

static void pwl_capture(struct accu_result *result)
{
    struct pwl_packet *const p = &PWL_PACKET;
    p->compare[1] = C0_COMPARE();
    if (p->compare[0] != p->compare[1])
        p->flags |= SCR_BAD_RESTORE;
    if ((p->flags & ~PWL_BAD_TIMING) && result->kind != ACCU_FAULT)
        accu_exact(result, p->flags & ~PWL_BAD_TIMING, 0);
    accu_probe_capture(PWL_ID, p, offsetof(struct pwl_packet, rows) + p->complete * sizeof p->rows[0]);
}

static bool pwl_set_tuple(struct pwl_packet *p, unsigned tuple)
{
    if (!pwl_wait_pi() || (*PI_STATUS & 12))
        return false;
    for (unsigned i = 0; i < 4; ++i)
        scs_pi[i] = pwl_tuple[tuple][i];
    bool match = true;
    for (unsigned i = 0; i < 4; ++i) {
        p->observed[tuple][i] = scs_pi[i];
        match &= p->observed[tuple][i] == pwl_tuple[tuple][i];
    }
    return match && !(*PI_STATUS & 15);
}

static bool pwl_cart_window(struct pwl_packet *p)
{
    const unsigned bytes = SCS_CART_SWEEP_WORDS * sizeof scs_cart_words[0];
    const unsigned physical = accu_overlay_rom_span(scs_cart_words, bytes);
    if (!physical || (physical & 3))
        return false;
    const unsigned aligned = (physical + SCS_PI_PAGE - 1) & ~(SCS_PI_PAGE - 1);
    p->cart = aligned | 0xa0000000u;
    p->first = (aligned - physical) / sizeof scs_cart_words[0];
    const volatile uint32_t *const cart = (void *)(uintptr_t)p->cart;
    for (unsigned i = 0; i < PWL_SEAM / 4 + SCS_WORDS; ++i)
        if (cart[i] != SCS_CART_FIRST + (p->first + i) * SCS_CART_STEP)
            return false;
    return !(*PI_STATUS & 15);
}

static bool pwl_match(const struct pwl_packet *p)
{
    /* All visits at a given site and phase, including the different
       tuples and lengths, must share a feasible rising-BANK age. */
    uint32_t lo[PWL_SITES][SCR_PHASES] = {{0}};
    uint32_t hi[PWL_SITES][SCR_PHASES] = {{0}};
    for (unsigned i = 0; i < p->complete; ++i) {
        const struct scs_row *const row = &p->rows[i].scs;
        const unsigned site = row->pc == SCR_DMEM ? 0 : row->pc == SCR_IMEM ? 1 : 2;
        const unsigned phase = row->phase;
        const uint32_t lower = row->s.open[2] - row->s.edge[1];
        const uint32_t upper = row->s.open[2] - row->s.edge[0];
        if (!hi[site][phase] || upper < hi[site][phase])
            hi[site][phase] = upper;
        if (lower > lo[site][phase])
            lo[site][phase] = lower;
        if (lo[site][phase] > hi[site][phase])
            return false;
    }
    return true;
}

static void pwl_grade(struct pwl_packet *p, struct accu_result *result)
{
    /* In-page 4/16-trip calibration, in CPU clocks. The SP body can
       pick up one extra RCP cycle in the longer cart-load cells. Keep
       one/64 trips, the odd LAT and the crossed-page cells observational. */
    static const uint16_t sp[2][SCS_ARMS] = {
        {1472, 2324, 1484, 2336, 2336},
        {3992, 7400, 4040, 7448, 7448},
    };
    static const uint16_t warm[2][SCS_ARMS] = {
        {53, 907, 53, 911, 911},
        {137, 3553, 154, 3575, 3575},
    };
    static const uint8_t phase_bias[] = {0, 2, 1};
    static const uint8_t pi_word[] = {0, 24, 24, 48};
    for (unsigned i = 0; i < p->complete; ++i) {
        struct pwl_row *const row = &p->rows[i];
        struct scs_row *const scs = &row->scs;
        const bool cart = scs_loads(scs->arm);
        if ((scs->count != 4 && scs->count != 16) || row->tuple >= 4 ||
            (cart && !p->qualified))
            continue;

        const bool long_run = scs->count == 16;
        const unsigned phase = scs->phase % 3;
        int32_t expected, extra = 0;
        if (scs->pc == SCR_BODY) {
            expected = warm[long_run][scs->arm];
            if (scs->arm == SCS_LOAD && phase == 2)
                --expected;
            if ((scs->arm == SCS_COPY || scs->arm == SCS_INDEPENDENT) && phase == 1)
                ++expected;
            if (scs->arm == SCS_STORE && long_run && phase)
                --expected;
        } else {
            expected = sp[long_run][scs->arm] + phase_bias[phase];
            if (cart && long_run)
                extra = 3;
        }
        if (cart)
            expected += pi_word[row->tuple] * scs->count;
        const int32_t measured = scs->clocks;
        accu_timing_check(result, measured, expected, expected + extra);
        if (measured < expected || measured > expected + extra) {
            scs->flags |= PWL_BAD_TIMING;
            p->flags |= PWL_BAD_TIMING;
        }
    }
}

static void pi_word_slopes(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    struct pwl_packet *const p = &PWL_PACKET;
    memset(p, 0, offsetof(struct pwl_packet, rows));
    p->magic = PWL_MAGIC;
    p->version = 1;
    p->profile = accu_test_argument();
    p->stride = sizeof p->rows[0];
    p->expected = pwl_block(p->profile) * PWL_SITES * (pwl_compact(p->profile) ? 4 : PWL_TUPLES);
    p->runner = SCR_RUNNER;
    p->dest = SCS_DEST;
    p->page = SCS_PI_PAGE;
    p->identity = *accu_boot_cart_identity();
    p->qualified = scs_known_cart(p->identity);
    p->compare[0] = C0_COMPARE();
    accu_after_cleanup(pwl_capture);
    if (!accu_probe_claim_rdp_sp_video(result))
        return;
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    accu_on_cleanup(pwl_restore);
    if (!accu_probe_quiet_ntsc_video() || !pwl_wait_pi() || (*PI_STATUS & 12) ||
        (p->busy[0] = accu_refresh_devices_busy()) || !accu_rdp_entry_phase(&p->origin)) {
        p->flags = SCR_BAD_SETUP;
        return;
    }
    for (unsigned i = 0; i < 4; ++i)
        p->saved[i] = scs_pi[i];
    p->armed = 1;
    if (!pwl_set_tuple(p, 0) || !pwl_cart_window(p)) {
        p->flags = SCR_BAD_SETUP;
        return;
    }

    accu_install_code((void *)SCR_RUNNER, scr_runner, SCR_RUN_BYTES);
    unsigned current = 0;
    for (unsigned i = 0; i < p->expected; ++i) {
        const unsigned k = p->profile == ACCU_RECIPROCAL_REVERSE ? p->expected - 1 - i : i;
        struct pwl_row *const row = &p->rows[p->complete];
        *row = pwl_visit(p, k);
        if (current != row->tuple && !pwl_set_tuple(p, row->tuple)) {
            p->flags |= SCR_BAD_SETUP;
            break;
        }
        current = row->tuple;
        ++p->complete;
        scs_measure(&row->scs, p->origin, p->first + (row->scs.source - p->cart) / 4);
        p->flags |= row->scs.flags;
    }
    p->busy[1] = accu_refresh_devices_busy();
    if (p->busy[1] || p->complete != p->expected)
        p->flags |= SCR_BAD_SETUP;
    if (!p->flags && !pwl_match(p))
        p->flags |= SCR_BAD_MATCH;
    accu_exact(result, p->flags, 0);
    if (!p->flags)
        pwl_grade(p, result);
}

ACCU_TEST_TABLE(accu_ifetch_pi_word_slope_tests) = {
    {PWL_ID, "pi.runtime-word-slopes (CPU clocks)", pi_word_slopes,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_reciprocal_scope},
    {0},
};
