#define RUNNING_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.50.rdp_load_pipe_running")))

enum {
    RUNNING_ID = 2428, RUNNING_MAGIC = 0x544d5231, /* TMR1 */
    RUNNING_DENSE = 1, RUNNING_LEAD = 6,
    RUNNING_PROFILES = 4, RUNNING_CONTROLS = 6,
    RUNNING_DENSE_ROWS = 2 * (37 + 33 + 65 + 90 + RUNNING_PROFILES * RUNNING_CONTROLS),
    RUNNING_COMPACT_ROWS = 2 * (24 + RUNNING_PROFILES * RUNNING_CONTROLS),
    BAD_RUNNING_TIME = 0x200,
    RUNNING_CMD_BUSY = 0x40,
};
_Static_assert(RUNNING_DENSE_ROWS <= (unsigned)SHORT_ROWS_TOTAL, "Running clock packet capacity");

/* SGI RSP Programmer's Guide, Table 4-4: GCLK, TMEM_BUSY and CMD_BUSY
 * are distinct STATUS bits. The guide does not specify their pulse timing.
 * Nintendo Programming Manual 13.9.3: DXT advances the LoadBlock line.
 * Retain the TMS1 RGBA16 32-texel line and DXT 256 in every active list. */
static const struct running_profile {
    uint16_t bytes, first, last, early_control, irq_lo, irq_hi;
    uint8_t compact[12], compact_count;
} running_profiles[RUNNING_PROFILES] = {
    {512, 8, 80, 36, 62, 95, {8, 36, 72, 80}, 4}, /* LoadSync / NoOp / FullSync */
    {128, 52, 116, 96, 110, 155, {52, 84, 104, 116}, 4},
    {256, 52, 180, 120, 165, 210, {52, 84, 128, 164}, 4},
    {512, 52, 228, 120, 242, 273, {52, 84, 120, 152, 180, 190, 197, 204, 210, 216, 220, 228}, 12},
};

extern const uint32_t accu_rdp_short_tmem_phase[];

RUNNING_CODE static unsigned running_status_count(const struct running_profile *profile, unsigned index, bool dense)
{
    return dense ? (profile->last - profile->first) / 2 + 1 + (index == 3) : profile->compact_count;
}

RUNNING_CODE static bool running_trial(struct short_row *row, unsigned pass, unsigned key, bool dense)
{
    unsigned profile = 0, count;
    while (key >= (count = running_status_count(&running_profiles[profile], profile, dense)) + RUNNING_CONTROLS) {
        key -= count + RUNNING_CONTROLS;
        ++profile;
    }
    const struct running_profile *const geometry = &running_profiles[profile];
    row->visit = pass;
    row->profile = profile;
    row->load = profile != 0;

    unsigned age = 0;
    if (key < count) {
        row->observer = SHORT_TAP_STATUS;
        if (!dense)
            age = geometry->compact[key];
        else if (profile == 3 && key >= (197 - 52) / 2 + 1)
            age = key == (197 - 52) / 2 + 1 ? 197 : geometry->first + 2 * (key - 1);
        else
            age = geometry->first + 2 * key;
    } else {
        const unsigned control = key - count;

        if (control < 4) {
            row->observer = control < 2 ? SHORT_TAP_CURRENT : SHORT_TAP_TMEM;
            age = control & 1 ? 197 : geometry->early_control;
        } else {
            row->observer = control == 4 ? SHORT_CURRENT : SHORT_IRQ;
        }
    }
    fullsync_live = (struct fullsync_refresh){
        .resume = (uintptr_t)ACCU_SCRATCH(rdp_short_tmem_code) +
                  (accu_rdp_short_tmem_clock - accu_rdp_short_tmem + 2) * sizeof(uint32_t),
    };

    if (!short_trial(row, (struct short_geometry){geometry->bytes, 0}, age ? age - RUNNING_LEAD : 0))
        return false;

    const unsigned refresh_age = row->plan.offer.lo - fullsync_live.edge;
    if (!(fullsync_live.phase & SFR_REFRESH_ENABLE) ||
        refresh_age < SHORT_REFRESH_AGE || refresh_age > SHORT_REFRESH_LATEST)
        row->flags |= BAD_PACE;
    /* Single-cut visits leave the second observation available for the
       refresh witness. The sampler does not read RI during RDP work. */
    row->plan.second.before = (struct short_read){
        .lo = fullsync_live.edge, .value = fullsync_live.phase, .hi = fullsync_live.edge,
    };

    const struct short_read tap = row->plan.first.after;
    if (age && ((uint32_t)(tap.lo - row->plan.offer.lo + 2 - age) > 6 ||
                tap.hi - tap.lo > 64))
        row->flags |= BAD_PACE;
    if (row->observer == SHORT_TAP_STATUS &&
        ((tap.value & 7) || (!row->load && (tap.value & SHORT_TMEM_BUSY))))
        row->flags |= BAD_SHORT_OWNER;
    if (row->observer == SHORT_TAP_CURRENT &&
        ((tap.value - short_packet.base > SHORT_BYTES) || (tap.value & 7)))
        row->flags |= BAD_DP;

    if (row->observer == SHORT_TAP_TMEM &&
        ((tap.value - row->before.tmem) & SHORT_MASK) > ((row->after.tmem - row->before.tmem) & SHORT_MASK))
        row->flags |= BAD_SHORT_COUNTER;
    return true;
}

RUNNING_CODE static void running_phase(unsigned pass)
{
    uint32_t *const slot = (uint32_t *)ACCU_SCRATCH(rdp_short_tmem_code) +
                           (accu_rdp_short_tmem_phase - accu_rdp_short_tmem);
    /* Both arms branch within the existing padding. Pass 1 executes
       two additional CPU instruction slots before the fixed END. */
    *slot = 0x10000000u | (pass ? 2u : 4u);
    data_cache_hit_writeback(slot, sizeof *slot);
    inst_cache_hit_invalidate(slot, sizeof *slot);
}

RUNNING_CODE static void running_score(unsigned first, unsigned count)
{
    unsigned owners = 0;
    bool command_released = false;
    for (unsigned i = first; i < first + count; ++i) {
        const struct short_row *const row = &short_packet.rows[i];
        const struct short_edge *const edge = &row->plan.first;
        const struct running_profile *const geometry = &running_profiles[row->profile];
        if (row->observer == SHORT_TAP_STATUS && (edge->after.value & SHORT_TMEM_BUSY)) {
            owners |= 1u << row->profile;
            if (row->profile == RUNNING_PROFILES - 1 && row->plan.age + RUNNING_LEAD >= 180 &&
                !(edge->after.value & RUNNING_CMD_BUSY))
                command_released = true;
        }

        if (row->observer == SHORT_CURRENT || row->observer == SHORT_IRQ) {
            const int32_t lower = edge->before.hi ? edge->before.lo - row->plan.offer.hi : 0;
            const int32_t upper = edge->after.hi - row->plan.offer.lo;
            const bool irq = row->observer == SHORT_IRQ;
            if (!accu_timing_overlaps(lower, upper, irq ? geometry->irq_lo : 0,
                                      irq ? geometry->irq_hi : 40))
                short_packet.flags |= BAD_RUNNING_TIME;
        }
    }
    /* Adjacent cuts can disagree about individual GCLK pulses or CMD
     * reassertion. Require a live sample per load and at least one
     * late command release while the long upload still owns TMEM. */
    if (owners != 0xe || !command_released)
        short_packet.flags |= BAD_SHORT_OWNER;
}

/* Inspect the texture load counter while work is still running. Its terminal
 * value alone cannot locate the upload within the command sequence. */
RUNNING_CODE static void running_tmem(struct accu_result *result)
{
    accu_timing_relative();
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    if (!accu_probe_claim_rdp_ai_video(result))
        return;
    accu_probe_clear_buffers(auxiliary, SOURCE + sizeof source_page - AUXILIARY);

    const bool dense = accu_test_selected_argument == RUNNING_DENSE;
    const unsigned total = dense ? RUNNING_DENSE_ROWS : RUNNING_COMPACT_ROWS;
    const unsigned count = total / SHORT_VISITS;
    const size_t packet_bytes = offsetof(struct short_report, rows) + total * sizeof(struct short_row);
    memset(&short_packet, 0, packet_bytes);
    short_packet.magic = RUNNING_MAGIC;
    short_packet.stride = sizeof(struct short_row);
    short_packet.total = total;
    short_packet.base = PhysicalAddr(commands);
    short_packet.end = short_packet.base + SHORT_BYTES;
    short_packet.code = (uintptr_t)ACCU_SCRATCH(rdp_short_tmem_code);
    short_packet.plan = (uintptr_t)&short_live;
    short_packet.frame_bus = PhysicalAddr(frame);
    short_packet.seed_bus = PhysicalAddr(short_seed);

    const uint32_t saved_sr = C0_STATUS();
    C0_WRITE_STATUS(saved_sr & ~1u);
    if (!prepare_quiet() || !install_short_refresh_sampler()) {
        short_packet.flags = BAD_SETUP;
        goto done;
    }
    short_packet.vi_control = vi[0];
    short_packet.h_start = vi[9];
    short_packet.v_start = vi[10];

    for (unsigned pass = 0; pass < SHORT_VISITS; ++pass) {
        running_phase(pass);
        for (unsigned i = 0; i < count; ++i) {
            struct short_row *const row = &short_packet.rows[short_packet.complete];
            if (!running_trial(row, pass, pass ? count - 1 - i : i, dense)) {
                short_packet.flags |= BAD_DP;
                goto done;
            }
            short_packet.flags |= row->flags;
            ++short_packet.complete;
        }
    }

    for (unsigned pass = 0; pass < SHORT_VISITS; ++pass)
        running_score(pass * count, count);
done:
    if (*mi & MI_DP)
        ack_dp();
    C0_WRITE_STATUS(saved_sr);
    data_cache_hit_writeback(&short_packet, packet_bytes);
    accu_probe_capture(RUNNING_ID, &short_packet, packet_bytes);
    accu_exact_scored(result, short_packet.flags, BAD_RUNNING_TIME);
}

static const struct accu_run_profile running_options[] = {
    {.label = "Representative cuts"},
    {.label = "Dense sweep", .base = RUNNING_DENSE},
};
const struct accu_run_schema accu_rdp_short_running_options = {
    .title = "Short TMEM running clocks",
    .profiles = running_options, .profile_count = sizeof running_options / sizeof *running_options,
};
static const uint32_t running_parameters_values[] = {RUNNING_DENSE};
static const struct accu_parameters running_parameters = {
    .values = running_parameters_values, .value_count = sizeof running_parameters_values / sizeof *running_parameters_values,
};
const struct accu_test_meta accu_meta_2428 = {.parameters = &running_parameters};
